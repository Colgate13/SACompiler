// LLVM back-end: lowering of the typed AST into LLVM IR.
//
// The semantic analysis has typed every expression node (inferred_type), so
// the lowering only reads types, it never infers them. The rules (wrapping
// arithmetic, truncating division, division-by-zero panic, comparisons as
// int 0 / 1, ...) are the contract in docs/codegen.md.
//
// Every lowering function reports its own errors through codegenError and
// returns NULL (values) or -1 (statements); the caller stops at the first one.
//
// The expression functions recurse once per nesting level of the source
// (bounded by PARSER_MAX_DEPTH), so they keep their frames small: anything
// that needs arrays or many locals lives in a helper marked noinline.

#include "../../Error/includes/Error.h"
#include "./includes/LLVMInternal.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NOINLINE __attribute__((noinline))

static const char *typeName(Type type) {
  switch (type) {
  case TYPE_INT:
    return "int";
  case TYPE_DOUBLE:
    return "double";
  case TYPE_STRING:
    return "string";
  default:
    return "unknown";
  }
}

static const char *statementKindName(const Statement *statement) {
  switch (statement->type) {
  case PRINT_STATEMENT:
    return "print statement";
  case ASSIGNMENT_STATEMENT:
    return "assignment";
  case VARIABLE_DECLARATION_STATEMENT:
    return "variable declaration";
  case IF_STATEMENT:
    return "if statement";
  case BLOCK:
    return "block";
  case FUNCTION_DECLARATION_STATEMENT:
    return "function declaration";
  case RETURN_STATEMENT:
    return "return statement";
  case CALL_STATEMENT:
    return "call statement";
  default:
    return "statement";
  }
}

// A construct the following lowering tickets implement
static NOINLINE void unsupported(const Location *location, const char *what) {
  codegenError(location, "%s is not supported by the LLVM back-end yet", what);
}

static NOINLINE void unsupportedType(const Location *location, const char *what,
                                     Type type) {
  codegenError(location,
               "%s of type '%s' is not supported by the LLVM back-end yet",
               what, typeName(type));
}

// ---------------------------------------------------------------------------
// Runtime declarations

static NOINLINE void addFunctionAttribute(LLVMBackendState *state,
                                          LLVMValueRef function,
                                          const char *name) {
  unsigned kind = LLVMGetEnumAttributeKindForName(name, strlen(name));
  LLVMAddAttributeAtIndex(function, LLVMAttributeFunctionIndex,
                          LLVMCreateEnumAttribute(state->context, kind, 0));
}

// Declares a runtime function (runtime/include/sa_rt.h) on first use
static NOINLINE LLVMValueRef runtimeFunction(LLVMBackendState *state,
                                             RuntimeFunction which) {
  if (state->runtime[which] != NULL) {
    return state->runtime[which];
  }

  LLVMTypeRef voidType = LLVMVoidTypeInContext(state->context);
  const char *name = NULL;
  LLVMTypeRef type = NULL;
  int noReturn = 0;
  switch (which) {
  case RUNTIME_PRINT_INT: {
    // void sa_print_int(int64_t value)
    LLVMTypeRef parameters[] = {state->i64Type};
    name = "sa_print_int";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_PRINT_DOUBLE: {
    // void sa_print_double(double value)
    LLVMTypeRef parameters[] = {LLVMDoubleTypeInContext(state->context)};
    name = "sa_print_double";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_PRINT_FLOAT: {
    // void sa_print_float(float value), double.bits = 32
    LLVMTypeRef parameters[] = {LLVMFloatTypeInContext(state->context)};
    name = "sa_print_float";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_PANIC:
  default: {
    // _Noreturn void sa_panic(const char *message, const char *file,
    //                         int64_t line)
    LLVMTypeRef parameters[] = {state->stringType, state->stringType,
                                state->i64Type};
    name = "sa_panic";
    type = LLVMFunctionType(voidType, parameters, 3, 0);
    noReturn = 1;
    break;
  }
  }

  LLVMValueRef function = LLVMAddFunction(state->module, name, type);
  // The runtime is C compiled without exceptions
  addFunctionAttribute(state, function, "nounwind");
  if (noReturn) {
    addFunctionAttribute(state, function, "noreturn");
    addFunctionAttribute(state, function, "cold");
  }
  state->runtime[which] = function;
  state->runtimeType[which] = type;
  return function;
}

static NOINLINE LLVMValueRef callRuntime(LLVMBackendState *state,
                                         RuntimeFunction which,
                                         LLVMValueRef *arguments,
                                         unsigned count) {
  LLVMValueRef function = runtimeFunction(state, which);
  return LLVMBuildCall2(state->builder, state->runtimeType[which], function,
                        arguments, count, "");
}

// ---------------------------------------------------------------------------
// Debug locations

// With -g, every instruction built from now on carries the line and column
// of the statement being lowered
static void setDebugLocation(LLVMBackendState *state,
                             const Location *location) {
  if (state->diScope == NULL || location == NULL) {
    return;
  }
  LLVMMetadataRef debugLocation = LLVMDIBuilderCreateDebugLocation(
      state->context, (unsigned)(location->line + 1),
      (unsigned)location->column, state->diScope, NULL);
  LLVMSetCurrentDebugLocation2(state->builder, debugLocation);
}

// ---------------------------------------------------------------------------
// Variables

#define INITIAL_BUCKETS 256

static unsigned hashName(const char *name) {
  unsigned hash = 2166136261u; // FNV-1a
  for (const unsigned char *c = (const unsigned char *)name; *c != '\0'; c++) {
    hash = (hash ^ *c) * 16777619u;
  }
  return hash;
}

static NOINLINE void *checkedRealloc(void *pointer, size_t size) {
  void *result = realloc(pointer, size);
  if (result == NULL) {
    fatalError("CodeGen", "out of memory");
  }
  return result;
}

// Rebuilds the bucket chains with twice the buckets; bindings are relinked
// in push order, so each chain stays innermost first
static NOINLINE void growBuckets(VariableScope *scope) {
  int count =
      scope->bucketCount == 0 ? INITIAL_BUCKETS : scope->bucketCount * 2;
  scope->buckets = checkedRealloc(scope->buckets, (size_t)count * sizeof(int));
  scope->bucketCount = count;
  for (int i = 0; i < count; i++) {
    scope->buckets[i] = -1;
  }
  for (int i = 0; i < scope->count; i++) {
    unsigned bucket = hashName(scope->bindings[i].name) & (unsigned)(count - 1);
    scope->bindings[i].previous = scope->buckets[bucket];
    scope->buckets[bucket] = i;
  }
}

static NOINLINE void pushBinding(VariableScope *scope, const char *name,
                                 Type type, LLVMTypeRef llvmType,
                                 LLVMValueRef storage) {
  if (scope->count == scope->capacity) {
    scope->capacity = scope->capacity == 0 ? 64 : scope->capacity * 2;
    scope->bindings = checkedRealloc(
        scope->bindings, (size_t)scope->capacity * sizeof(VariableBinding));
  }
  if (scope->count >= scope->bucketCount * 2) {
    growBuckets(scope);
  }
  unsigned bucket = hashName(name) & (unsigned)(scope->bucketCount - 1);
  VariableBinding *binding = &scope->bindings[scope->count];
  binding->name = name;
  binding->type = type;
  binding->llvmType = llvmType;
  binding->storage = storage;
  binding->previous = scope->buckets[bucket];
  scope->buckets[bucket] = scope->count;
  scope->count++;
}

// Pops the bindings pushed since the scope had `height` of them
static NOINLINE void popBindings(VariableScope *scope, int height) {
  while (scope->count > height) {
    scope->count--;
    VariableBinding *binding = &scope->bindings[scope->count];
    unsigned bucket =
        hashName(binding->name) & (unsigned)(scope->bucketCount - 1);
    scope->buckets[bucket] = binding->previous;
  }
}

static NOINLINE VariableBinding *lookupBinding(VariableScope *scope,
                                               const char *name) {
  if (scope->bucketCount == 0) {
    return NULL;
  }
  int index =
      scope->buckets[hashName(name) & (unsigned)(scope->bucketCount - 1)];
  while (index >= 0) {
    VariableBinding *binding = &scope->bindings[index];
    if (strcmp(binding->name, name) == 0) {
      return binding;
    }
    index = binding->previous;
  }
  return NULL;
}

void llvmLowerDispose(LLVMBackendState *state) {
  free(state->variables.bindings);
  free(state->variables.buckets);
  memset(&state->variables, 0, sizeof state->variables);
  if (state->allocaBuilder != NULL) {
    LLVMDisposeBuilder(state->allocaBuilder);
    state->allocaBuilder = NULL;
  }
}

// LLVM type of a language type, sized by the configuration
static LLVMTypeRef llvmType(LLVMBackendState *state, Type type) {
  switch (type) {
  case TYPE_INT:
    return state->intType;
  case TYPE_DOUBLE:
    return state->doubleType;
  default:
    return state->stringType;
  }
}

// Initial value of a variable: 0, 0.0 or ""
static NOINLINE LLVMValueRef zeroValue(LLVMBackendState *state, Type type) {
  if (type != TYPE_STRING) {
    return LLVMConstNull(llvmType(state, type));
  }
  if (state->emptyString == NULL) {
    LLVMTypeRef arrayType =
        LLVMArrayType2(LLVMInt8TypeInContext(state->context), 1);
    LLVMValueRef global = LLVMAddGlobal(state->module, arrayType, ".str.empty");
    LLVMSetInitializer(global, LLVMConstNull(arrayType));
    LLVMSetGlobalConstant(global, 1);
    LLVMSetLinkage(global, LLVMPrivateLinkage);
    LLVMSetUnnamedAddress(global, LLVMGlobalUnnamedAddr);
    state->emptyString = global;
  }
  return state->emptyString;
}

// DWARF type of a language type (-g)
static NOINLINE LLVMMetadataRef debugType(LLVMBackendState *state, Type type) {
  if (state->diTypes[type] != NULL) {
    return state->diTypes[type];
  }
  // DW_ATE_float = 4, DW_ATE_signed = 5, DW_ATE_signed_char = 6
  LLVMMetadataRef result;
  if (type == TYPE_INT) {
    result = LLVMDIBuilderCreateBasicType(
        state->diBuilder, "int", 3, (uint64_t)state->options.config->intBits, 5,
        LLVMDIFlagZero);
  } else if (type == TYPE_DOUBLE) {
    result = LLVMDIBuilderCreateBasicType(
        state->diBuilder, "double", 6,
        (uint64_t)state->options.config->doubleBits, 4, LLVMDIFlagZero);
  } else {
    LLVMMetadataRef byte = LLVMDIBuilderCreateBasicType(
        state->diBuilder, "char", 4, 8, 6, LLVMDIFlagZero);
    result = LLVMDIBuilderCreatePointerType(state->diBuilder, byte,
                                            state->pointerBits, 0, 0, "", 0);
  }
  state->diTypes[type] = result;
  return result;
}

static unsigned debugLine(const Location *location) {
  return location != NULL ? (unsigned)(location->line + 1) : 0;
}

// A top-level variable: an internal LLVM global, zero-initialized. Its LLVM
// name `g.<name>` cannot clash with runtime symbols or sa_main ('.' is not
// an identifier character).
static NOINLINE LLVMValueRef declareGlobal(LLVMBackendState *state,
                                           VariableDeclaration *declaration) {
  const char *name = declaration->identifier->name;
  LLVMTypeRef type = llvmType(state, declaration->type);
  size_t length = strlen(name);
  char *symbol = checkedRealloc(NULL, length + 3);
  memcpy(symbol, "g.", 2);
  memcpy(symbol + 2, name, length + 1);
  LLVMValueRef global = LLVMAddGlobal(state->module, type, symbol);
  free(symbol);
  LLVMSetLinkage(global, LLVMInternalLinkage);
  LLVMSetInitializer(global, zeroValue(state, declaration->type));

  if (state->diBuilder != NULL) {
    LLVMMetadataRef expression =
        LLVMDIBuilderCreateExpression(state->diBuilder, NULL, 0);
    LLVMMetadataRef variable = LLVMDIBuilderCreateGlobalVariableExpression(
        state->diBuilder, state->diCompileUnit, name, length, "", 0,
        state->diFile, debugLine(declaration->identifier->location),
        debugType(state, declaration->type), 1, expression, NULL, 0);
    unsigned kind = LLVMGetMDKindIDInContext(state->context, "dbg", 3);
    LLVMGlobalSetMetadata(global, kind, variable);
  }
  return global;
}

// A local variable: an alloca in the entry block (mem2reg promotes it), set
// to its zero value where it is declared, so every execution of the
// declaration starts from 0 / 0.0 / ""
static NOINLINE LLVMValueRef declareLocal(LLVMBackendState *state,
                                          VariableDeclaration *declaration) {
  const char *name = declaration->identifier->name;
  LLVMTypeRef type = llvmType(state, declaration->type);
  if (state->allocaBuilder == NULL) {
    state->allocaBuilder = LLVMCreateBuilderInContext(state->context);
  }
  LLVMValueRef next = state->current.lastAlloca != NULL
                          ? LLVMGetNextInstruction(state->current.lastAlloca)
                          : LLVMGetFirstInstruction(state->current.entryBlock);
  if (next != NULL) {
    LLVMPositionBuilderBefore(state->allocaBuilder, next);
  } else {
    LLVMPositionBuilderAtEnd(state->allocaBuilder, state->current.entryBlock);
  }
  // Positioning before an instruction copies its location: allocas get none
  LLVMSetCurrentDebugLocation2(state->allocaBuilder, NULL);
  LLVMValueRef slot = LLVMBuildAlloca(state->allocaBuilder, type, name);
  state->current.lastAlloca = slot;
  LLVMValueRef store =
      LLVMBuildStore(state->builder, zeroValue(state, declaration->type), slot);

  if (state->diBuilder != NULL) {
    const Location *where = declaration->identifier->location;
    unsigned line = debugLine(where);
    unsigned column = where != NULL ? (unsigned)where->column : 0;
    LLVMMetadataRef variable = LLVMDIBuilderCreateAutoVariable(
        state->diBuilder, state->diScope, name, strlen(name), state->diFile,
        line, debugType(state, declaration->type), 1, LLVMDIFlagZero, 0);
    LLVMMetadataRef location = LLVMDIBuilderCreateDebugLocation(
        state->context, line, column, state->diScope, NULL);
    // Attached to the zero-initializing store, never to the end of the block:
    // the record then lives in that instruction's marker (freed with it even
    // when lowering aborts before the block is terminated) and always sits
    // before any terminator a later statement adds.
    LLVMDIBuilderInsertDeclareRecordBefore(
        state->diBuilder, slot, variable,
        LLVMDIBuilderCreateExpression(state->diBuilder, NULL, 0), location,
        store);
  }
  return slot;
}

static NOINLINE int lowerVariableDeclaration(LLVMBackendState *state,
                                             Statement *statement) {
  VariableDeclaration *declaration = statement->variable_declaration;
  LLVMValueRef storage =
      state->current.globalScope && state->current.blockDepth == 0
          ? declareGlobal(state, declaration)
          : declareLocal(state, declaration);
  pushBinding(&state->variables, declaration->identifier->name,
              declaration->type, llvmType(state, declaration->type), storage);
  return 0;
}

static NOINLINE VariableBinding *findVariable(LLVMBackendState *state,
                                              Identifier *identifier) {
  VariableBinding *binding = lookupBinding(&state->variables, identifier->name);
  if (binding == NULL) {
    codegenError(identifier->location,
                 "internal compiler error: variable '%s' has no storage",
                 identifier->name);
  }
  return binding;
}

static NOINLINE LLVMValueRef loadVariable(LLVMBackendState *state,
                                          Identifier *identifier) {
  VariableBinding *binding = findVariable(state, identifier);
  if (binding == NULL) {
    return NULL;
  }
  return LLVMBuildLoad2(state->builder, binding->llvmType, binding->storage,
                        identifier->name);
}

// ---------------------------------------------------------------------------
// Conversions

// int -> double (sitofp); the only implicit conversion of the language.
// `from` and `to` come from the typed AST (inferred_type, target_type,
// parameter types), never from the LLVM values.
static NOINLINE LLVMValueRef convertValue(LLVMBackendState *state,
                                          LLVMValueRef value, Type from,
                                          Type to) {
  if (from == TYPE_INT && to == TYPE_DOUBLE) {
    return LLVMBuildSIToFP(state->builder, value, state->doubleType, "promote");
  }
  return value;
}

// ---------------------------------------------------------------------------
// Integer operations

// Comparison result (i1) as an `int` 0 / 1
static LLVMValueRef boolToInt(LLVMBackendState *state, LLVMValueRef bit) {
  return LLVMBuildZExt(state->builder, bit, state->intType, "bool");
}

// sa_panic(message, <source file>, <line of location>); the block ends there
static NOINLINE void emitPanic(LLVMBackendState *state, LLVMValueRef message,
                               const Location *location) {
  if (state->sourceFileString == NULL) {
    state->sourceFileString = LLVMBuildGlobalString(
        state->builder, state->options.sourcePath, ".str.file");
  }
  long long line = location != NULL ? (long long)location->line + 1 : 0;
  LLVMValueRef arguments[] = {message, state->sourceFileString,
                              LLVMConstInt(state->i64Type, (uint64_t)line, 1)};
  callRuntime(state, RUNTIME_PANIC, arguments, 3);
  LLVMBuildUnreachable(state->builder);
}

// Branches to a panic block when `divisor` is zero; the builder continues in
// the block where it is not
static NOINLINE void emitDivZeroCheck(LLVMBackendState *state,
                                      LLVMValueRef divisor,
                                      const Location *location) {
  LLVMValueRef isZero =
      LLVMBuildICmp(state->builder, LLVMIntEQ, divisor,
                    LLVMConstInt(state->intType, 0, 0), "div.iszero");
  LLVMBasicBlockRef panicBlock = LLVMAppendBasicBlockInContext(
      state->context, state->current.function, "div.zero");
  LLVMBasicBlockRef okBlock = LLVMAppendBasicBlockInContext(
      state->context, state->current.function, "div.ok");
  LLVMBuildCondBr(state->builder, isZero, panicBlock, okBlock);

  LLVMPositionBuilderAtEnd(state->builder, panicBlock);
  if (state->divZeroMessage == NULL) {
    state->divZeroMessage = LLVMBuildGlobalString(
        state->builder, "division by zero", ".str.divzero");
  }
  emitPanic(state, state->divZeroMessage, location);

  LLVMPositionBuilderAtEnd(state->builder, okBlock);
}

// Integer `/` (sdiv, truncates toward zero) and `%` (srem, sign of the
// dividend). `location` is the right operand's, for the panic message.
//
// sdiv / srem are undefined for a zero divisor and for INT_MIN / -1, which
// the language defines (wrapping: INT_MIN / -1 == INT_MIN, INT_MIN % -1 ==
// 0). A divisor of -1 is replaced by 1 and the quotient negated (a wrapping
// negation), so no undefined division is ever emitted; x % 1 == x % -1 == 0
// needs no correction. A constant divisor other than 0 and -1 needs no guard.
static NOINLINE LLVMValueRef lowerIntDivision(LLVMBackendState *state,
                                              MultOperator op,
                                              LLVMValueRef left,
                                              LLVMValueRef right,
                                              const Location *location) {
  LLVMBuilderRef builder = state->builder;
  if (LLVMIsAConstantInt(right) != NULL) {
    long long divisor = LLVMConstIntGetSExtValue(right);
    if (divisor != 0 && divisor != -1) {
      return op == DIV ? LLVMBuildSDiv(builder, left, right, "div")
                       : LLVMBuildSRem(builder, left, right, "rem");
    }
  }

  if (state->options.config->checkDivZero) {
    emitDivZeroCheck(state, right, location);
  }

  LLVMValueRef isMinusOne = LLVMBuildICmp(
      builder, LLVMIntEQ, right, LLVMConstAllOnes(state->intType), "div.m1");
  LLVMValueRef divisor =
      LLVMBuildSelect(builder, isMinusOne, LLVMConstInt(state->intType, 1, 0),
                      right, "div.safe");
  if (op == MOD) {
    return LLVMBuildSRem(builder, left, divisor, "rem");
  }
  LLVMValueRef quotient = LLVMBuildSDiv(builder, left, divisor, "div");
  LLVMValueRef negated = LLVMBuildNeg(builder, left, "div.neg");
  return LLVMBuildSelect(builder, isMinusOne, negated, quotient, "div.res");
}

// Comparisons of doubles follow C: ordered predicates, except `!=`, which is
// true when either operand is NaN. Returns the i1 result.
static NOINLINE LLVMValueRef lowerDoubleComparison(LLVMBackendState *state,
                                                   RelationalOperators op,
                                                   LLVMValueRef left,
                                                   LLVMValueRef right) {
  LLVMRealPredicate predicate;
  switch (op) {
  case EQUALS:
    predicate = LLVMRealOEQ;
    break;
  case DIFFERENT:
    predicate = LLVMRealUNE;
    break;
  case LESS:
    predicate = LLVMRealOLT;
    break;
  case LESS_EQUALS:
    predicate = LLVMRealOLE;
    break;
  case GREATER:
    predicate = LLVMRealOGT;
    break;
  case GREATER_EQUALS:
  default:
    predicate = LLVMRealOGE;
    break;
  }
  return LLVMBuildFCmp(state->builder, predicate, left, right, "cmp");
}

// Signed integer comparison; returns the i1 result
static NOINLINE LLVMValueRef lowerComparison(LLVMBackendState *state,
                                             RelationalOperators op,
                                             LLVMValueRef left,
                                             LLVMValueRef right) {
  LLVMIntPredicate predicate;
  switch (op) {
  case EQUALS:
    predicate = LLVMIntEQ;
    break;
  case DIFFERENT:
    predicate = LLVMIntNE;
    break;
  case LESS:
    predicate = LLVMIntSLT;
    break;
  case LESS_EQUALS:
    predicate = LLVMIntSLE;
    break;
  case GREATER:
    predicate = LLVMIntSGT;
    break;
  case GREATER_EQUALS:
  default:
    predicate = LLVMIntSGE;
    break;
  }
  return LLVMBuildICmp(state->builder, predicate, left, right, "cmp");
}

// An int literal truncated to int.bits: SEM#018 guarantees it fits, except
// 2^(bits-1) under a unary minus, which becomes INT_MIN after negation
static LLVMValueRef intLiteral(LLVMBackendState *state, const Number *number) {
  unsigned bits = (unsigned)state->options.config->intBits;
  unsigned long long value = number->int_value;
  if (bits < 64) {
    value &= (1ULL << bits) - 1;
  }
  return LLVMConstInt(state->intType, value, 0);
}

// A double literal in double.bits: with 32 bits, the float the parser rounded
// the text to once (float_value), never double_value rounded a second time
static LLVMValueRef doubleLiteral(LLVMBackendState *state,
                                  const Number *number) {
  double value = state->options.config->doubleBits == 32
                     ? (double)number->float_value
                     : number->double_value;
  return LLVMConstReal(state->doubleType, value);
}

// ---------------------------------------------------------------------------
// Expressions
//
// Every expression function returns the value of the node in the LLVM type
// of its inferred_type. Mixed int / double operations promote the int side
// (sitofp) where the typed AST says the partial result is a double.

static LLVMValueRef lowerExpression(LLVMBackendState *state,
                                    Expression *expression);

static NOINLINE LLVMValueRef lowerUnary(LLVMBackendState *state, Factor *factor,
                                        LLVMValueRef operand) {
  Type type = factor->factor->inferred_type;
  switch (factor->unary_operator[0]) {
  case '-':
    if (type == TYPE_DOUBLE) {
      return LLVMBuildFNeg(state->builder, operand, "fneg");
    }
    // `sub 0, x` without nsw: -INT_MIN wraps to INT_MIN
    return LLVMBuildNeg(state->builder, operand, "neg");
  case '!':
    // SEM#017: the operand is an int
    return boolToInt(state,
                     LLVMBuildICmp(state->builder, LLVMIntEQ, operand,
                                   LLVMConstInt(state->intType, 0, 0), ""));
  default: // '+'
    return operand;
  }
}

// Errors use the location of the leaf node (Number, String, Identifier):
// Factor->location is taken after the factor's first token was consumed.
static LLVMValueRef lowerFactor(LLVMBackendState *state, Factor *factor) {
  if (factor->number != NULL) {
    return factor->number->type == TYPE_INT
               ? intLiteral(state, factor->number)
               : doubleLiteral(state, factor->number);
  }
  if (factor->string != NULL) {
    unsupportedType(factor->string->location, "a literal", TYPE_STRING);
    return NULL;
  }
  if (factor->identifier != NULL) {
    return loadVariable(state, factor->identifier);
  }
  if (factor->function_call != NULL) {
    unsupported(factor->function_call->identifier->location, "a function call");
    return NULL;
  }
  if (factor->expression != NULL) {
    return lowerExpression(state, factor->expression);
  }
  if (factor->unary_operator != NULL && factor->factor != NULL) {
    LLVMValueRef operand = lowerFactor(state, factor->factor);
    if (operand == NULL) {
      return NULL;
    }
    return lowerUnary(state, factor, operand);
  }
  codegenError(factor->location, "internal compiler error: empty factor");
  return NULL;
}

// `left op right` for * / %, where the partial result has type `result`
static NOINLINE LLVMValueRef lowerMultiplicative(LLVMBackendState *state,
                                                 TermTail *tail,
                                                 LLVMValueRef left,
                                                 Type leftType,
                                                 LLVMValueRef right) {
  Type result = tail->inferred_type;
  if (result == TYPE_DOUBLE) {
    left = convertValue(state, left, leftType, TYPE_DOUBLE);
    right =
        convertValue(state, right, tail->factor->inferred_type, TYPE_DOUBLE);
    // SEM#005: no % on doubles; / follows IEEE 754 (x / 0.0 is inf or nan)
    return tail->mult_operator == MULT
               ? LLVMBuildFMul(state->builder, left, right, "fmul")
               : LLVMBuildFDiv(state->builder, left, right, "fdiv");
  }
  if (result != TYPE_INT) {
    unsupportedType(tail->location, "an operation", result);
    return NULL;
  }
  if (tail->mult_operator == MULT) {
    return LLVMBuildMul(state->builder, left, right, "mul");
  }
  return lowerIntDivision(state, tail->mult_operator, left, right,
                          tail->location);
}

static LLVMValueRef lowerTerm(LLVMBackendState *state, Term *term) {
  LLVMValueRef value = lowerFactor(state, term->factor);
  Type type = term->factor->inferred_type;
  for (TermTail *tail = term->term_tail; tail != NULL && value != NULL;
       tail = tail->next) {
    LLVMValueRef right = lowerFactor(state, tail->factor);
    if (right == NULL) {
      return NULL;
    }
    value = lowerMultiplicative(state, tail, value, type, right);
    type = tail->inferred_type;
  }
  return value;
}

// `left op right` for + -, where the partial result has type `result`
static NOINLINE LLVMValueRef lowerAdditive(LLVMBackendState *state,
                                           ArithmeticExpressionTail *tail,
                                           LLVMValueRef left, Type leftType,
                                           LLVMValueRef right) {
  Type result = tail->inferred_type;
  int add = tail->add_operator == ADD;
  if (result == TYPE_DOUBLE) {
    left = convertValue(state, left, leftType, TYPE_DOUBLE);
    right = convertValue(state, right, tail->term->inferred_type, TYPE_DOUBLE);
    return add ? LLVMBuildFAdd(state->builder, left, right, "fadd")
               : LLVMBuildFSub(state->builder, left, right, "fsub");
  }
  if (result != TYPE_INT) {
    unsupportedType(tail->location, "an operation", result);
    return NULL;
  }
  return add ? LLVMBuildAdd(state->builder, left, right, "add")
             : LLVMBuildSub(state->builder, left, right, "sub");
}

static LLVMValueRef lowerArithmetic(LLVMBackendState *state,
                                    ArithmeticExpression *arithmetic) {
  LLVMValueRef value = lowerTerm(state, arithmetic->term);
  Type type = arithmetic->term->inferred_type;
  for (ArithmeticExpressionTail *tail = arithmetic->arithmetic_expression_tail;
       tail != NULL && value != NULL; tail = tail->next) {
    LLVMValueRef right = lowerTerm(state, tail->term);
    if (right == NULL) {
      return NULL;
    }
    value = lowerAdditive(state, tail, value, type, right);
    type = tail->inferred_type;
  }
  return value;
}

// `left op right` for a relational operator: the i1 result. Callers turn it
// into an `int` 0 / 1 (expressions) or branch on it directly (conditions).
static NOINLINE LLVMValueRef lowerRelational(LLVMBackendState *state,
                                             Expression *expression,
                                             LLVMValueRef left,
                                             LLVMValueRef right) {
  OperatorRelational *relational = expression->operator_relational;
  Type leftType = expression->arithmetic_expression->inferred_type;
  Type rightType = relational->arithmetic_expression->inferred_type;
  if (leftType == TYPE_STRING || rightType == TYPE_STRING) {
    unsupportedType(relational->location, "a comparison", TYPE_STRING);
    return NULL;
  }
  if (leftType == TYPE_DOUBLE || rightType == TYPE_DOUBLE) {
    left = convertValue(state, left, leftType, TYPE_DOUBLE);
    right = convertValue(state, right, rightType, TYPE_DOUBLE);
    return lowerDoubleComparison(state, relational->relational_operator, left,
                                 right);
  }
  return lowerComparison(state, relational->relational_operator, left, right);
}

// Both sides of a relational expression and the i1 result, or NULL
static NOINLINE LLVMValueRef lowerRelationalBit(LLVMBackendState *state,
                                                Expression *expression) {
  OperatorRelational *relational = expression->operator_relational;
  LLVMValueRef left = lowerArithmetic(state, expression->arithmetic_expression);
  if (left == NULL) {
    return NULL;
  }
  LLVMValueRef right =
      lowerArithmetic(state, relational->arithmetic_expression);
  if (right == NULL) {
    return NULL;
  }
  return lowerRelational(state, expression, left, right);
}

static LLVMValueRef lowerExpression(LLVMBackendState *state,
                                    Expression *expression) {
  if (expression->operator_relational == NULL) {
    return lowerArithmetic(state, expression->arithmetic_expression);
  }
  LLVMValueRef bit = lowerRelationalBit(state, expression);
  return bit != NULL ? boolToInt(state, bit) : NULL;
}

// The condition of an `if` as an i1: a comparison is branched on directly,
// any other `int` expression is true when it is not 0 (SEM#003 guarantees
// the type is `int`)
static NOINLINE LLVMValueRef lowerCondition(LLVMBackendState *state,
                                            Expression *expression) {
  if (expression->operator_relational != NULL) {
    return lowerRelationalBit(state, expression);
  }
  LLVMValueRef value =
      lowerArithmetic(state, expression->arithmetic_expression);
  if (value == NULL) {
    return NULL;
  }
  return LLVMBuildICmp(state->builder, LLVMIntNE, value,
                       LLVMConstInt(state->intType, 0, 0), "cond");
}

// ---------------------------------------------------------------------------
// Statements

static int lowerStatement(LLVMBackendState *state, Statement *statement);

// The runtime takes `int` as int64_t: narrower ints are sign-extended
static LLVMValueRef intToRuntime(LLVMBackendState *state, LLVMValueRef value) {
  if (state->options.config->intBits == 64) {
    return value;
  }
  return LLVMBuildSExt(state->builder, value, state->i64Type, "");
}

static NOINLINE int lowerPrint(LLVMBackendState *state, Statement *statement) {
  Expression *expression = statement->print_statement->expression;
  Type type = expression->inferred_type;
  if (type != TYPE_INT && type != TYPE_DOUBLE) {
    unsupportedType(statement->location, "print of a value", type);
    return -1;
  }
  LLVMValueRef value = lowerExpression(state, expression);
  if (value == NULL) {
    return -1;
  }
  if (type == TYPE_INT) {
    LLVMValueRef arguments[] = {intToRuntime(state, value)};
    callRuntime(state, RUNTIME_PRINT_INT, arguments, 1);
  } else {
    // sa_print_float with double.bits = 32: never widened, so the digits
    // printed are those of the configured width
    LLVMValueRef arguments[] = {value};
    callRuntime(state,
                state->options.config->doubleBits == 32 ? RUNTIME_PRINT_FLOAT
                                                        : RUNTIME_PRINT_DOUBLE,
                arguments, 1);
  }
  return 0;
}

static NOINLINE int lowerAssignment(LLVMBackendState *state,
                                    Statement *statement) {
  Assignment *assignment = statement->assignment;
  VariableBinding *binding = findVariable(state, assignment->identifier);
  if (binding == NULL) {
    return -1;
  }
  LLVMValueRef value = lowerExpression(state, assignment->expression);
  if (value == NULL) {
    return -1;
  }
  // int -> double promotion when the variable is a double (SEM#002)
  value = convertValue(state, value, assignment->expression->inferred_type,
                       assignment->target_type);
  LLVMBuildStore(state->builder, value, binding->storage);
  return 0;
}

// A block opens a scope: its variables are locals of the enclosing function
// and are popped at the closing brace. With -g it is a DWARF lexical block,
// so sibling blocks may declare the same name.
static NOINLINE int lowerBlock(LLVMBackendState *state, Statement *statement) {
  Block *block = statement->block;
  int height = state->variables.count;
  LLVMMetadataRef outerScope = state->diScope;
  if (state->diBuilder != NULL && statement->location != NULL) {
    state->diScope = LLVMDIBuilderCreateLexicalBlock(
        state->diBuilder, outerScope, state->diFile,
        debugLine(statement->location), (unsigned)statement->location->column);
  }
  state->current.blockDepth++;

  int status = 0;
  for (StatementTail *tail = block->statement_tail; tail != NULL;
       tail = tail->next) {
    if (tail->statement == NULL) {
      break;
    }
    if (lowerStatement(state, tail->statement) != 0) {
      status = -1;
      break;
    }
  }

  state->current.blockDepth--;
  state->diScope = outerScope;
  popBindings(&state->variables, height);
  return status;
}

// Whether the block the builder is in already ends in a terminator (a branch
// that returns, once functions are lowered); nothing may follow it
static int blockIsTerminated(LLVMBackendState *state) {
  return LLVMGetBasicBlockTerminator(LLVMGetInsertBlock(state->builder)) !=
         NULL;
}

// The then or else statement of an `if`: a scope of its own (SEM#003), so a
// declaration there is a local even at the top level of the program and is
// popped after the branch. A branch that is not a block gets a DWARF lexical
// block of its own (a block statement opens one itself). Falls through to
// `merge` unless the branch already ended in a terminator.
static NOINLINE int lowerBranch(LLVMBackendState *state, Statement *branch,
                                LLVMBasicBlockRef merge) {
  int height = state->variables.count;
  LLVMMetadataRef outerScope = state->diScope;
  if (state->diBuilder != NULL && branch->type != BLOCK &&
      branch->location != NULL) {
    state->diScope = LLVMDIBuilderCreateLexicalBlock(
        state->diBuilder, outerScope, state->diFile,
        debugLine(branch->location), (unsigned)branch->location->column);
  }
  state->current.blockDepth++;
  int status = lowerStatement(state, branch);
  state->current.blockDepth--;
  state->diScope = outerScope;
  popBindings(&state->variables, height);
  if (status == 0 && !blockIsTerminated(state)) {
    LLVMBuildBr(state->builder, merge);
  }
  return status;
}

// Appends a basic block to the function being lowered
static LLVMBasicBlockRef appendBlock(LLVMBackendState *state,
                                     const char *name) {
  return LLVMAppendBasicBlockInContext(state->context, state->current.function,
                                       name);
}

// Moves `block` after every block built so far and continues there, so the
// blocks of the IR follow the order of the source
static void continueIn(LLVMBackendState *state, LLVMBasicBlockRef block) {
  LLVMBasicBlockRef last = LLVMGetLastBasicBlock(state->current.function);
  if (last != block) {
    LLVMMoveBasicBlockAfter(block, last);
  }
  LLVMPositionBuilderAtEnd(state->builder, block);
}

// if / else, else-if chains included:
//
//   <condition>                      (may branch to div.zero panic blocks)
//   br i1 %cond, %if.then, %if.else  (%if.end when there is no else)
// if.then:  <then>  br %if.end
// if.else:  <else>  br %if.end       (an else-if repeats the pattern here)
// if.end:   <statements after the if>
//
// An else-if chain is lowered in a loop, not by recursion, and every branch
// of the chain falls through to one shared if.end. Each block is moved to the
// end of the function when the lowering enters it, so the blocks of nested
// ifs appear inside their branch. if.end stays even when no branch reaches
// it (once returns exist): the statements after the if are then dead code in
// a block without predecessors, which is valid IR; the function lowering must
// still terminate it.
static NOINLINE int lowerIf(LLVMBackendState *state, Statement *statement) {
  LLVMBasicBlockRef merge = appendBlock(state, "if.end");
  IfStatement *ifStatement = statement->if_statement;
  for (;;) {
    LLVMValueRef condition = lowerCondition(state, ifStatement->expression);
    if (condition == NULL) {
      return -1;
    }
    Statement *elseStatement = ifStatement->else_statement;
    LLVMBasicBlockRef thenBlock = appendBlock(state, "if.then");
    LLVMBasicBlockRef elseBlock =
        elseStatement != NULL ? appendBlock(state, "if.else") : merge;
    LLVMBuildCondBr(state->builder, condition, thenBlock, elseBlock);

    continueIn(state, thenBlock);
    if (lowerBranch(state, ifStatement->then_statement, merge) != 0) {
      return -1;
    }
    if (elseStatement == NULL) {
      break;
    }
    continueIn(state, elseBlock);
    if (elseStatement->type != IF_STATEMENT) {
      if (lowerBranch(state, elseStatement, merge) != 0) {
        return -1;
      }
      break;
    }
    // else if: no scope of its own (the inner if's branches have theirs)
    setDebugLocation(state, elseStatement->location);
    ifStatement = elseStatement->if_statement;
  }
  continueIn(state, merge);
  return 0;
}

static int lowerStatement(LLVMBackendState *state, Statement *statement) {
  setDebugLocation(state, statement->location);
  switch (statement->type) {
  case PRINT_STATEMENT:
    return lowerPrint(state, statement);
  case VARIABLE_DECLARATION_STATEMENT:
    return lowerVariableDeclaration(state, statement);
  case ASSIGNMENT_STATEMENT:
    return lowerAssignment(state, statement);
  case BLOCK:
    return lowerBlock(state, statement);
  case IF_STATEMENT:
    return lowerIf(state, statement);
  default:
    unsupported(statement->location, statementKindName(statement));
    return -1;
  }
}

void llvmEnterFunction(LLVMBackendState *state, LLVMValueRef function,
                       LLVMBasicBlockRef entry, LLVMMetadataRef diScope,
                       int globalScope, FunctionContext *saved) {
  *saved = state->current;
  saved->diScope = state->diScope;
  state->current = (FunctionContext){
      .function = function,
      .entryBlock = entry,
      .lastAlloca = NULL,
      .blockDepth = 0,
      .globalScope = globalScope,
      .scopeHeight = state->variables.count,
      .diScope = NULL,
  };
  state->diScope = diScope;
}

void llvmLeaveFunction(LLVMBackendState *state, const FunctionContext *saved) {
  popBindings(&state->variables, state->current.scopeHeight);
  state->current = *saved;
  state->diScope = saved->diScope;
}

int llvmLowerStatements(LLVMBackendState *state, Program *program) {
  for (StatementTail *tail = program->statement_tail; tail != NULL;
       tail = tail->next) {
    if (tail->statement == NULL) {
      break;
    }
    if (lowerStatement(state, tail->statement) != 0) {
      return -1;
    }
  }
  return 0;
}
