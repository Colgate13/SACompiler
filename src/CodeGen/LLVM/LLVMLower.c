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
  case TYPE_VOID:
    return "void";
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
  case WHILE_STATEMENT:
    return "while statement";
  case FOR_STATEMENT:
    return "for statement";
  case BREAK_STATEMENT:
    return "break statement";
  case CONTINUE_STATEMENT:
    return "continue statement";
  default:
    return "statement";
  }
}

// A typed AST the semantic analysis should never have accepted
static NOINLINE void internalError(const Location *location, const char *what,
                                   Type type) {
  codegenError(location, "internal compiler error: %s of type '%s'", what,
               typeName(type));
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
  case RUNTIME_PRINT_STRING: {
    // void sa_print_string(const char *value)
    LLVMTypeRef parameters[] = {state->stringType};
    name = "sa_print_string";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_INT_TO_STR: {
    // char *sa_int_to_str(int64_t value)
    LLVMTypeRef parameters[] = {state->i64Type};
    name = "sa_int_to_str";
    type = LLVMFunctionType(state->stringType, parameters, 1, 0);
    break;
  }
  case RUNTIME_DOUBLE_TO_STR: {
    // char *sa_double_to_str(double value)
    LLVMTypeRef parameters[] = {LLVMDoubleTypeInContext(state->context)};
    name = "sa_double_to_str";
    type = LLVMFunctionType(state->stringType, parameters, 1, 0);
    break;
  }
  case RUNTIME_FLOAT_TO_STR: {
    // char *sa_float_to_str(float value), double.bits = 32
    LLVMTypeRef parameters[] = {LLVMFloatTypeInContext(state->context)};
    name = "sa_float_to_str";
    type = LLVMFunctionType(state->stringType, parameters, 1, 0);
    break;
  }
  case RUNTIME_STR_CONCAT: {
    // char *sa_str_concat(const char *left, const char *right)
    LLVMTypeRef parameters[] = {state->stringType, state->stringType};
    name = "sa_str_concat";
    type = LLVMFunctionType(state->stringType, parameters, 2, 0);
    break;
  }
  case RUNTIME_STR_COMPARE: {
    // int64_t sa_str_compare(const char *left, const char *right)
    LLVMTypeRef parameters[] = {state->stringType, state->stringType};
    name = "sa_str_compare";
    type = LLVMFunctionType(state->i64Type, parameters, 2, 0);
    break;
  }
  case RUNTIME_WRITE_INT:
  case RUNTIME_EPRINT_INT: {
    // void sa_write_int / sa_eprint_int(int64_t value)
    LLVMTypeRef parameters[] = {state->i64Type};
    name = which == RUNTIME_WRITE_INT ? "sa_write_int" : "sa_eprint_int";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_WRITE_DOUBLE:
  case RUNTIME_EPRINT_DOUBLE: {
    // void sa_write_double / sa_eprint_double(double value)
    LLVMTypeRef parameters[] = {LLVMDoubleTypeInContext(state->context)};
    name =
        which == RUNTIME_WRITE_DOUBLE ? "sa_write_double" : "sa_eprint_double";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_WRITE_FLOAT:
  case RUNTIME_EPRINT_FLOAT: {
    // void sa_write_float / sa_eprint_float(float value), double.bits = 32
    LLVMTypeRef parameters[] = {LLVMFloatTypeInContext(state->context)};
    name = which == RUNTIME_WRITE_FLOAT ? "sa_write_float" : "sa_eprint_float";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_WRITE_STRING:
  case RUNTIME_EPRINT_STRING: {
    // void sa_write_string / sa_eprint_string(const char *value)
    LLVMTypeRef parameters[] = {state->stringType};
    name =
        which == RUNTIME_WRITE_STRING ? "sa_write_string" : "sa_eprint_string";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    break;
  }
  case RUNTIME_READ_INT:
    // int64_t sa_read_int(void)
    name = "sa_read_int";
    type = LLVMFunctionType(state->i64Type, NULL, 0, 0);
    break;
  case RUNTIME_READ_ALL:
    // char *sa_read_all(void)
    name = "sa_read_all";
    type = LLVMFunctionType(state->stringType, NULL, 0, 0);
    break;
  case RUNTIME_EXIT: {
    // _Noreturn void sa_exit(int64_t status)
    LLVMTypeRef parameters[] = {state->i64Type};
    name = "sa_exit";
    type = LLVMFunctionType(voidType, parameters, 1, 0);
    noReturn = 1;
    break;
  }
  case RUNTIME_FMT_FIXED: {
    // char *sa_fmt_fixed(double value, int64_t digits, const char *file,
    //                    int64_t line)
    LLVMTypeRef parameters[] = {LLVMDoubleTypeInContext(state->context),
                                state->i64Type, state->stringType,
                                state->i64Type};
    name = "sa_fmt_fixed";
    type = LLVMFunctionType(state->stringType, parameters, 4, 0);
    break;
  }
  case RUNTIME_SQRT: {
    // double sa_sqrt(double value)
    LLVMTypeRef doubleType = LLVMDoubleTypeInContext(state->context);
    LLVMTypeRef parameters[] = {doubleType};
    name = "sa_sqrt";
    type = LLVMFunctionType(doubleType, parameters, 1, 0);
    break;
  }
  case RUNTIME_SQRTF: {
    // float sa_sqrtf(float value), double.bits = 32
    LLVMTypeRef floatType = LLVMFloatTypeInContext(state->context);
    LLVMTypeRef parameters[] = {floatType};
    name = "sa_sqrtf";
    type = LLVMFunctionType(floatType, parameters, 1, 0);
    break;
  }
  case RUNTIME_STR_LEN: {
    // int64_t sa_str_len(const char *value)
    LLVMTypeRef parameters[] = {state->stringType};
    name = "sa_str_len";
    type = LLVMFunctionType(state->i64Type, parameters, 1, 0);
    break;
  }
  case RUNTIME_STR_CHAR_AT: {
    // int64_t sa_str_char_at(const char *value, int64_t index,
    //                        const char *file, int64_t line)
    LLVMTypeRef parameters[] = {state->stringType, state->i64Type,
                                state->stringType, state->i64Type};
    name = "sa_str_char_at";
    type = LLVMFunctionType(state->i64Type, parameters, 4, 0);
    break;
  }
  case RUNTIME_SUBSTR: {
    // char *sa_substr(const char *value, int64_t start, int64_t count,
    //                 const char *file, int64_t line)
    LLVMTypeRef parameters[] = {state->stringType, state->i64Type,
                                state->i64Type, state->stringType,
                                state->i64Type};
    name = "sa_substr";
    type = LLVMFunctionType(state->stringType, parameters, 5, 0);
    break;
  }
  case RUNTIME_CHR: {
    // char *sa_chr(int64_t byte, const char *file, int64_t line)
    LLVMTypeRef parameters[] = {state->i64Type, state->stringType,
                                state->i64Type};
    name = "sa_chr";
    type = LLVMFunctionType(state->stringType, parameters, 3, 0);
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
    if (which == RUNTIME_PANIC) {
      addFunctionAttribute(state, function, "cold");
    }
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

#define INITIAL_BUCKETS 16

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

// Pushes a binding for `name`; the caller fills in the other fields
static NOINLINE VariableBinding *pushBinding(VariableScope *scope,
                                             const char *name) {
  if (scope->count == scope->capacity) {
    scope->capacity = scope->capacity == 0 ? 8 : scope->capacity * 2;
    scope->bindings = checkedRealloc(
        scope->bindings, (size_t)scope->capacity * sizeof(VariableBinding));
  }
  if (scope->count >= scope->bucketCount * 2) {
    growBuckets(scope);
  }
  unsigned bucket = hashName(name) & (unsigned)(scope->bucketCount - 1);
  VariableBinding *binding = &scope->bindings[scope->count];
  memset(binding, 0, sizeof *binding);
  binding->name = name;
  binding->previous = scope->buckets[bucket];
  scope->buckets[bucket] = scope->count;
  scope->count++;
  return binding;
}

static NOINLINE void pushVariable(VariableScope *scope, const char *name,
                                  Type type, LLVMTypeRef llvmType,
                                  LLVMValueRef storage, LLVMValueRef origin) {
  VariableBinding *binding = pushBinding(scope, name);
  binding->type = type;
  binding->llvmType = llvmType;
  binding->storage = storage;
  binding->origin = origin;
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
  free(state->loops);
  state->loops = NULL;
  state->loopCount = 0;
  state->loopCapacity = 0;
  for (int i = 0; i < state->functionCount; i++) {
    free(state->functions[i]->captures);
    free(state->functions[i]->symbol);
    free(state->functions[i]);
  }
  free(state->functions);
  state->functions = NULL;
  for (unsigned i = 0; i < state->freeNameCapacity; i++) {
    if (state->freeNames[i] != NULL) {
      free(state->freeNames[i]->names);
      free(state->freeNames[i]);
    }
  }
  free(state->freeNames);
  state->freeNames = NULL;
  for (unsigned i = 0; i < state->literalCapacity; i++) {
    free(state->literals[i].text);
  }
  free(state->literals);
  state->literals = NULL;
  state->literalCapacity = 0;
  state->literalCount = 0;
  state->freeNameCapacity = 0;
  state->freeNameCount = 0;
  state->functionCount = 0;
  state->functionCapacity = 0;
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
  case TYPE_VOID: // function return type only
    return LLVMVoidTypeInContext(state->context);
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
  if (type == TYPE_VOID) {
    return NULL; // a DWARF subroutine type with no return type
  }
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
// An alloca after the previous one at the start of the entry block of the
// function being lowered (allocas stay in declaration order)
static NOINLINE LLVMValueRef entryAlloca(LLVMBackendState *state,
                                         LLVMTypeRef type, const char *name) {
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
  return slot;
}

static NOINLINE LLVMValueRef declareLocal(LLVMBackendState *state,
                                          VariableDeclaration *declaration) {
  const char *name = declaration->identifier->name;
  LLVMTypeRef type = llvmType(state, declaration->type);
  LLVMValueRef slot = entryAlloca(state, type, name);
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
  pushVariable(&state->variables, declaration->identifier->name,
               declaration->type, llvmType(state, declaration->type), storage,
               storage);
  return 0;
}

static NOINLINE VariableBinding *findVariable(LLVMBackendState *state,
                                              Identifier *identifier) {
  VariableBinding *binding = lookupBinding(&state->variables, identifier->name);
  if (binding == NULL || binding->function != NULL) {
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

// The runtime takes `int` as int64_t: narrower ints are sign-extended
static LLVMValueRef intToRuntime(LLVMBackendState *state, LLVMValueRef value) {
  if (state->options.config->intBits == 64) {
    return value;
  }
  return LLVMBuildSExt(state->builder, value, state->i64Type, "");
}

// The operand of a string concatenation as a string: an `int` in decimal
// (sa_int_to_str), a `double` in the runtime's double format
// (sa_double_to_str, sa_float_to_str with double.bits = 32), a string as is
static NOINLINE LLVMValueRef toStringValue(LLVMBackendState *state,
                                           LLVMValueRef value, Type type) {
  if (type == TYPE_INT) {
    LLVMValueRef arguments[] = {intToRuntime(state, value)};
    return callRuntime(state, RUNTIME_INT_TO_STR, arguments, 1);
  }
  if (type == TYPE_DOUBLE) {
    LLVMValueRef arguments[] = {value};
    return callRuntime(state,
                       state->options.config->doubleBits == 32
                           ? RUNTIME_FLOAT_TO_STR
                           : RUNTIME_DOUBLE_TO_STR,
                       arguments, 1);
  }
  return value;
}

// ---------------------------------------------------------------------------
// Strings

#define INITIAL_LITERALS 64

static unsigned hashBytes(const char *bytes, size_t length) {
  unsigned hash = 2166136261u; // FNV-1a
  for (size_t i = 0; i < length; i++) {
    hash = (hash ^ (unsigned char)bytes[i]) * 16777619u;
  }
  return hash;
}

// Slot of `text` in the literal pool: its entry, or the free slot where it
// belongs (the table always has free slots: it grows at half load)
static StringLiteral *literalSlot(LLVMBackendState *state, const char *text,
                                  size_t length) {
  unsigned mask = state->literalCapacity - 1;
  unsigned index = hashBytes(text, length) & mask;
  while (state->literals[index].global != NULL) {
    StringLiteral *entry = &state->literals[index];
    if (entry->length == length && memcmp(entry->text, text, length) == 0) {
      return entry;
    }
    index = (index + 1) & mask;
  }
  return &state->literals[index];
}

static NOINLINE void growLiterals(LLVMBackendState *state) {
  StringLiteral *old = state->literals;
  unsigned oldCapacity = state->literalCapacity;
  state->literalCapacity =
      oldCapacity == 0 ? INITIAL_LITERALS : oldCapacity * 2;
  state->literals = calloc(state->literalCapacity, sizeof *state->literals);
  if (state->literals == NULL) {
    fatalError("CodeGen", "out of memory");
  }
  for (unsigned i = 0; i < oldCapacity; i++) {
    if (old[i].global != NULL) {
      *literalSlot(state, old[i].text, old[i].length) = old[i];
    }
  }
  free(old);
}

// A string literal: a private unnamed_addr constant array with the bytes
// between the quotes (the lexer keeps the quotes in the token; there are no
// escapes). Literals with the same bytes share one constant, and "" is the
// constant that string variables start with.
static NOINLINE LLVMValueRef stringLiteral(LLVMBackendState *state,
                                           const String *string) {
  const char *text = string->value;
  size_t length = strlen(text);
  if (length >= 2 && text[0] == '"' && text[length - 1] == '"') {
    text++;
    length -= 2;
  }
  if (length == 0) {
    return zeroValue(state, TYPE_STRING);
  }
  if (state->literalCount * 2 >= state->literalCapacity) {
    growLiterals(state);
  }
  StringLiteral *slot = literalSlot(state, text, length);
  if (slot->global != NULL) {
    return slot->global;
  }

  LLVMValueRef constant =
      LLVMConstStringInContext2(state->context, text, length, 0 /* add NUL */);
  LLVMValueRef global =
      LLVMAddGlobal(state->module, LLVMTypeOf(constant), ".str");
  LLVMSetInitializer(global, constant);
  LLVMSetGlobalConstant(global, 1);
  LLVMSetLinkage(global, LLVMPrivateLinkage);
  LLVMSetUnnamedAddress(global, LLVMGlobalUnnamedAddr);
  LLVMSetAlignment(global, 1);

  slot->text = malloc(length + 1);
  if (slot->text == NULL) {
    fatalError("CodeGen", "out of memory");
  }
  memcpy(slot->text, text, length);
  slot->text[length] = '\0';
  slot->length = length;
  slot->global = global;
  state->literalCount++;
  return global;
}

// ---------------------------------------------------------------------------
// Integer operations

// Comparison result (i1) as an `int` 0 / 1
static LLVMValueRef boolToInt(LLVMBackendState *state, LLVMValueRef bit) {
  return LLVMBuildZExt(state->builder, bit, state->intType, "bool");
}

// The source file name (a global string) and the 1-based line of `location`
// (0 when unknown): the last two arguments of sa_panic and of the runtime
// functions that can panic
static NOINLINE void panicLocation(LLVMBackendState *state,
                                   const Location *location, LLVMValueRef *file,
                                   LLVMValueRef *line) {
  if (state->sourceFileString == NULL) {
    state->sourceFileString = LLVMBuildGlobalString(
        state->builder, state->options.sourcePath, ".str.file");
  }
  long long number = location != NULL ? (long long)location->line + 1 : 0;
  *file = state->sourceFileString;
  *line = LLVMConstInt(state->i64Type, (uint64_t)number, 1);
}

// sa_panic(message, <source file>, <line of location>); the block ends there
static NOINLINE void emitPanic(LLVMBackendState *state, LLVMValueRef message,
                               const Location *location) {
  LLVMValueRef arguments[3] = {message, NULL, NULL};
  panicLocation(state, location, &arguments[1], &arguments[2]);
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
static LLVMValueRef lowerCall(LLVMBackendState *state, FunctionCall *call);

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
    return stringLiteral(state, factor->string);
  }
  if (factor->identifier != NULL) {
    return loadVariable(state, factor->identifier);
  }
  if (factor->function_call != NULL) {
    return lowerCall(state, factor->function_call);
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
    internalError(tail->location, "an operation", result);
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
  if (result == TYPE_STRING && add) {
    // "a" + 1: each operand is converted to a string, then concatenated into
    // a new heap string (never freed yet: known limitation C1)
    LLVMValueRef arguments[] = {
        toStringValue(state, left, leftType),
        toStringValue(state, right, tail->term->inferred_type)};
    return callRuntime(state, RUNTIME_STR_CONCAT, arguments, 2);
  }
  if (result == TYPE_DOUBLE) {
    left = convertValue(state, left, leftType, TYPE_DOUBLE);
    right = convertValue(state, right, tail->term->inferred_type, TYPE_DOUBLE);
    return add ? LLVMBuildFAdd(state->builder, left, right, "fadd")
               : LLVMBuildFSub(state->builder, left, right, "fsub");
  }
  if (result != TYPE_INT) {
    internalError(tail->location, "an operation", result);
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
  if (leftType == TYPE_STRING && rightType == TYPE_STRING) {
    // Contents, never pointers: sa_str_compare(a, b) <op> 0
    LLVMValueRef arguments[] = {left, right};
    LLVMValueRef order = callRuntime(state, RUNTIME_STR_COMPARE, arguments, 2);
    return lowerComparison(state, relational->relational_operator, order,
                           LLVMConstInt(state->i64Type, 0, 0));
  }
  if (leftType == TYPE_STRING || rightType == TYPE_STRING) {
    internalError(relational->location, "a comparison", TYPE_STRING);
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

static LLVMValueRef lowerCondition(LLVMBackendState *state,
                                   Expression *expression);
static LLVMBasicBlockRef appendBlock(LLVMBackendState *state, const char *name);
static void continueIn(LLVMBackendState *state, LLVMBasicBlockRef block);

// `left && right` / `left || right` as an i1, short-circuit (SEM#020: both
// sides are ints, tested against 0):
//
//   <left>   br i1 %l, %logic.rhs, %logic.end   (|| swaps the targets)
// logic.rhs: <right>  br %logic.end
// logic.end: %v = phi i1 [ false (&&) / true (||), <left> ], [ %r, <right> ]
//
// The right side is not evaluated when the left side decides the result.
static NOINLINE LLVMValueRef lowerLogicalBit(LLVMBackendState *state,
                                             LogicalExpression *logical) {
  LLVMValueRef left = lowerCondition(state, logical->left);
  if (left == NULL) {
    return NULL;
  }
  int isAnd = logical->logical_operator == LOGICAL_AND;
  LLVMBasicBlockRef leftEnd = LLVMGetInsertBlock(state->builder);
  LLVMBasicBlockRef rightBlock = appendBlock(state, "logic.rhs");
  LLVMBasicBlockRef endBlock = appendBlock(state, "logic.end");
  if (isAnd) {
    LLVMBuildCondBr(state->builder, left, rightBlock, endBlock);
  } else {
    LLVMBuildCondBr(state->builder, left, endBlock, rightBlock);
  }

  continueIn(state, rightBlock);
  LLVMValueRef right = lowerCondition(state, logical->right);
  if (right == NULL) {
    return NULL;
  }
  LLVMBasicBlockRef rightEnd = LLVMGetInsertBlock(state->builder);
  LLVMBuildBr(state->builder, endBlock);

  continueIn(state, endBlock);
  LLVMTypeRef bitType = LLVMInt1TypeInContext(state->context);
  LLVMValueRef phi = LLVMBuildPhi(state->builder, bitType, "logic");
  LLVMValueRef values[] = {LLVMConstInt(bitType, isAnd ? 0 : 1, 0), right};
  LLVMBasicBlockRef blocks[] = {leftEnd, rightEnd};
  LLVMAddIncoming(phi, values, blocks, 2);
  return phi;
}

static LLVMValueRef lowerExpression(LLVMBackendState *state,
                                    Expression *expression) {
  if (expression->logical != NULL) {
    LLVMValueRef bit = lowerLogicalBit(state, expression->logical);
    return bit != NULL ? boolToInt(state, bit) : NULL;
  }
  if (expression->operator_relational == NULL) {
    return lowerArithmetic(state, expression->arithmetic_expression);
  }
  LLVMValueRef bit = lowerRelationalBit(state, expression);
  return bit != NULL ? boolToInt(state, bit) : NULL;
}

// The condition of an `if` or a loop as an i1: a comparison or a logical
// expression is branched on directly, any other `int` expression is true
// when it is not 0 (SEM#003 guarantees the type is `int`)
static NOINLINE LLVMValueRef lowerCondition(LLVMBackendState *state,
                                            Expression *expression) {
  if (expression->logical != NULL) {
    return lowerLogicalBit(state, expression->logical);
  }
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

static NOINLINE int lowerPrint(LLVMBackendState *state, Statement *statement) {
  Expression *expression = statement->print_statement->expression;
  Type type = expression->inferred_type;
  if (type != TYPE_INT && type != TYPE_DOUBLE && type != TYPE_STRING) {
    internalError(statement->location, "print of a value", type);
    return -1;
  }
  LLVMValueRef value = lowerExpression(state, expression);
  if (value == NULL) {
    return -1;
  }
  // The int, double, float and string entry points of each statement are
  // consecutive in RuntimeFunction
  PrintKind kind = statement->print_statement->kind;
  RuntimeFunction base = kind == PRINT_KIND_WRITE    ? RUNTIME_WRITE_INT
                         : kind == PRINT_KIND_EPRINT ? RUNTIME_EPRINT_INT
                                                     : RUNTIME_PRINT_INT;
  if (type == TYPE_STRING) {
    LLVMValueRef arguments[] = {value};
    callRuntime(state, base + 3, arguments, 1);
  } else if (type == TYPE_INT) {
    LLVMValueRef arguments[] = {intToRuntime(state, value)};
    callRuntime(state, base, arguments, 1);
  } else {
    // the _float variant with double.bits = 32: never widened, so the digits
    // printed are those of the configured width
    LLVMValueRef arguments[] = {value};
    callRuntime(state, base + (state->options.config->doubleBits == 32 ? 2 : 1),
                arguments, 1);
  }
  return 0;
}

static NOINLINE int lowerAssignmentNode(LLVMBackendState *state,
                                        Assignment *assignment) {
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

static int lowerAssignment(LLVMBackendState *state, Statement *statement) {
  return lowerAssignmentNode(state, statement->assignment);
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

// Targets of break and continue in the innermost loop being lowered
static NOINLINE void pushLoop(LLVMBackendState *state,
                              LLVMBasicBlockRef breakBlock,
                              LLVMBasicBlockRef continueBlock) {
  if (state->loopCount == state->loopCapacity) {
    state->loopCapacity =
        state->loopCapacity == 0 ? 8 : state->loopCapacity * 2;
    state->loops = checkedRealloc(state->loops, (size_t)state->loopCapacity *
                                                    sizeof(LoopTarget));
  }
  state->loops[state->loopCount++] =
      (LoopTarget){.breakBlock = breakBlock, .continueBlock = continueBlock};
}

// The body of a loop: a scope of its own like an if branch, with break and
// continue bound to the loop. Falls through to `next` (the condition of a
// while, the step of a for).
static NOINLINE int lowerLoopBody(LLVMBackendState *state, Statement *body,
                                  LLVMBasicBlockRef exit,
                                  LLVMBasicBlockRef next) {
  pushLoop(state, exit, next);
  int status = lowerBranch(state, body, next);
  state->loopCount--;
  return status;
}

// while (cond) body:
//
//   br %while.cond
// while.cond: <cond>  br i1 %c, %while.body, %while.end
// while.body: <body>  br %while.cond       (continue: br %while.cond)
// while.end:                               (break: br %while.end)
static NOINLINE int lowerWhile(LLVMBackendState *state, Statement *statement) {
  WhileStatement *loop = statement->while_statement;
  LLVMBasicBlockRef condBlock = appendBlock(state, "while.cond");
  LLVMBasicBlockRef bodyBlock = appendBlock(state, "while.body");
  LLVMBasicBlockRef endBlock = appendBlock(state, "while.end");
  LLVMBuildBr(state->builder, condBlock);

  continueIn(state, condBlock);
  LLVMValueRef condition = lowerCondition(state, loop->expression);
  if (condition == NULL) {
    return -1;
  }
  LLVMBuildCondBr(state->builder, condition, bodyBlock, endBlock);

  continueIn(state, bodyBlock);
  if (lowerLoopBody(state, loop->body, endBlock, condBlock) != 0) {
    return -1;
  }
  continueIn(state, endBlock);
  return 0;
}

// for (init; cond; step) body:
//
//   <init>  br %for.cond
// for.cond: <cond>  br i1 %c, %for.body, %for.end   (no cond: br %for.body)
// for.body: <body>  br %for.step           (continue: br %for.step)
// for.step: <step>  br %for.cond
// for.end:                                 (break: br %for.end)
static NOINLINE int lowerFor(LLVMBackendState *state, Statement *statement) {
  ForStatement *loop = statement->for_statement;
  if (loop->init != NULL && lowerAssignmentNode(state, loop->init) != 0) {
    return -1;
  }
  LLVMBasicBlockRef condBlock = appendBlock(state, "for.cond");
  LLVMBasicBlockRef bodyBlock = appendBlock(state, "for.body");
  LLVMBasicBlockRef stepBlock = appendBlock(state, "for.step");
  LLVMBasicBlockRef endBlock = appendBlock(state, "for.end");
  LLVMBuildBr(state->builder, condBlock);

  continueIn(state, condBlock);
  if (loop->condition != NULL) {
    setDebugLocation(state, loop->condition->location);
    LLVMValueRef condition = lowerCondition(state, loop->condition);
    if (condition == NULL) {
      return -1;
    }
    LLVMBuildCondBr(state->builder, condition, bodyBlock, endBlock);
  } else {
    LLVMBuildBr(state->builder, bodyBlock);
  }

  continueIn(state, bodyBlock);
  if (lowerLoopBody(state, loop->body, endBlock, stepBlock) != 0) {
    return -1;
  }

  continueIn(state, stepBlock);
  if (loop->step != NULL) {
    setDebugLocation(state, statement->location);
    if (lowerAssignmentNode(state, loop->step) != 0) {
      return -1;
    }
  }
  LLVMBuildBr(state->builder, condBlock);
  continueIn(state, endBlock);
  return 0;
}

// break / continue: a branch to the innermost loop's exit or next iteration
// (SEM#019 guarantees there is one). The statements after it in the same
// block are dead code (ensureOpenBlock).
static NOINLINE int lowerJump(LLVMBackendState *state, Statement *statement) {
  if (state->loopCount == 0) {
    codegenError(statement->location,
                 "internal compiler error: %s outside of a loop",
                 statementKindName(statement));
    return -1;
  }
  const LoopTarget *loop = &state->loops[state->loopCount - 1];
  LLVMBuildBr(state->builder, statement->type == BREAK_STATEMENT
                                  ? loop->breakBlock
                                  : loop->continueBlock);
  return 0;
}

// ---------------------------------------------------------------------------
// Functions
//
// Every user function is lambda lifted into an internal LLVM function. Its
// parameters are the declared ones, followed by one pointer per captured
// variable: a local or parameter of an enclosing function that the function
// reads or writes, directly, from a function nested in it, or through a call
// to a function that captures it. Captures are found before the body is
// lowered (scanCaptures), so the LLVM function type is known for recursive
// calls. Globals are never captured: every function reaches them directly.

// Adds the variable `b` to the captures of `info`, once per variable (keyed
// by origin). `direct` marks a variable the body uses by name; a capture
// inherited from a callee and also used directly becomes direct.
static NOINLINE void addCapture(FunctionInfo *info, const VariableBinding *b,
                                int direct) {
  for (unsigned i = 0; i < info->captureCount; i++) {
    if (info->captures[i].origin == b->origin) {
      info->captures[i].direct |= direct;
      return;
    }
  }
  if (info->captureCount == info->captureCapacity) {
    info->captureCapacity =
        info->captureCapacity == 0 ? 4 : info->captureCapacity * 2;
    info->captures = checkedRealloc(
        info->captures, (size_t)info->captureCapacity * sizeof(Capture));
  }
  info->captures[info->captureCount++] = (Capture){
      .name = b->name,
      .type = b->type,
      .llvmType = b->llvmType,
      .origin = b->origin,
      .direct = direct,
  };
}

// Capture analysis runs in two steps, so its cost is linear in the size of
// the program even for deeply nested functions:
//
// 1. freeNames(function) lists, once per function, the names its body (and
//    the bodies nested in it) uses without declaring them: variables read or
//    written, and functions called other than itself. A nested function
//    contributes its own list, checked against the names visible at its
//    declaration, instead of being scanned again. `locals` holds the names
//    declared inside the function (parameters, variables, nested functions),
//    scoped like the semantic analysis scopes them.
// 2. scanCaptures resolves that list in the lowering's table at the point of
//    the declaration: a variable that is not a global is captured, and a call
//    to a function declared outside inherits that function's captures (it
//    must pass them on). Calls to functions nested inside need nothing here:
//    their own free names were part of step 1.
//
// Only direct captures (variables used by name) are bound by name in the
// body (bindCaptures). An inherited capture is reached by origin only
// (capturePointer): it may share its name with a different variable the
// function uses, e.g. a parameter of an enclosing function named like a
// variable the callee captures (SEM#009 allows it).

typedef struct FreeScan {
  LLVMBackendState *state;
  FreeNameList *list; // list being built
  VariableScope locals;
  VariableScope seen; // (name, callee) pairs already in the list
} FreeScan;

static void scanStatement(FreeScan *scan, Statement *statement);
static void scanExpression(FreeScan *scan, Expression *expression);
static FreeNameList *freeNames(LLVMBackendState *state,
                               FunctionDeclarationStatement *function);

// Whether the pair (name, callee) is in `seen`: the whole bucket chain is
// walked, as a name may appear once as a variable and once per callee
static NOINLINE int seenFreeName(VariableScope *seen, const char *name,
                                 const FunctionDeclarationStatement *callee) {
  if (seen->bucketCount == 0) {
    return 0;
  }
  int index = seen->buckets[hashName(name) & (unsigned)(seen->bucketCount - 1)];
  while (index >= 0) {
    const VariableBinding *binding = &seen->bindings[index];
    if (binding->callee == callee && strcmp(binding->name, name) == 0) {
      return 1;
    }
    index = binding->previous;
  }
  return 0;
}

static NOINLINE void addFreeName(FreeScan *scan, const char *name,
                                 FunctionDeclarationStatement *callee) {
  if (callee != NULL && callee == scan->list->function) {
    return; // recursion passes the function's own captures through
  }
  if (lookupBinding(&scan->locals, name) != NULL ||
      seenFreeName(&scan->seen, name, callee)) {
    return;
  }
  pushBinding(&scan->seen, name)->callee = callee;
  FreeNameList *list = scan->list;
  if (list->count == list->capacity) {
    list->capacity = list->capacity == 0 ? 4 : list->capacity * 2;
    list->names =
        checkedRealloc(list->names, (size_t)list->capacity * sizeof(FreeName));
  }
  list->names[list->count++] = (FreeName){.name = name, .callee = callee};
}

static NOINLINE void scanCall(FreeScan *scan, FunctionCall *call) {
  for (ArgumentTail *argument = call->argument_tail; argument != NULL;
       argument = argument->next) {
    scanExpression(scan, argument->expression);
  }
  if (call->builtin != BUILTIN_NONE) {
    return; // a runtime call: nothing to capture
  }
  addFreeName(scan, call->identifier->name, call->declaration);
}

static void scanFactor(FreeScan *scan, Factor *factor) {
  while (factor->factor != NULL && factor->unary_operator != NULL) {
    factor = factor->factor;
  }
  if (factor->identifier != NULL) {
    addFreeName(scan, factor->identifier->name, NULL);
  } else if (factor->function_call != NULL) {
    scanCall(scan, factor->function_call);
  } else if (factor->expression != NULL) {
    scanExpression(scan, factor->expression);
  }
}

static void scanTerm(FreeScan *scan, Term *term) {
  scanFactor(scan, term->factor);
  for (TermTail *tail = term->term_tail; tail != NULL; tail = tail->next) {
    scanFactor(scan, tail->factor);
  }
}

static void scanArithmetic(FreeScan *scan, ArithmeticExpression *arithmetic) {
  scanTerm(scan, arithmetic->term);
  for (ArithmeticExpressionTail *tail = arithmetic->arithmetic_expression_tail;
       tail != NULL; tail = tail->next) {
    scanTerm(scan, tail->term);
  }
}

static void scanExpression(FreeScan *scan, Expression *expression) {
  if (expression->logical != NULL) {
    scanExpression(scan, expression->logical->left);
    scanExpression(scan, expression->logical->right);
    return;
  }
  scanArithmetic(scan, expression->arithmetic_expression);
  if (expression->operator_relational != NULL) {
    scanArithmetic(scan,
                   expression->operator_relational->arithmetic_expression);
  }
}

static NOINLINE void scanStatementList(FreeScan *scan, StatementTail *tail) {
  for (; tail != NULL && tail->statement != NULL; tail = tail->next) {
    scanStatement(scan, tail->statement);
  }
}

static NOINLINE void scanParameters(FreeScan *scan,
                                    FunctionDeclarationStatement *function) {
  for (ParameterTail *tail = function->parameter_tail; tail != NULL;
       tail = tail->next) {
    pushBinding(&scan->locals, tail->parameter->identifier->name);
  }
}

// A statement in a scope of its own (if branch, block)
static NOINLINE void scanScoped(FreeScan *scan, Statement *statement) {
  int height = scan->locals.count;
  scanStatement(scan, statement);
  popBindings(&scan->locals, height);
}

static NOINLINE void scanIf(FreeScan *scan, IfStatement *ifStatement) {
  for (;;) {
    scanExpression(scan, ifStatement->expression);
    scanScoped(scan, ifStatement->then_statement);
    Statement *elseStatement = ifStatement->else_statement;
    if (elseStatement == NULL) {
      return;
    }
    if (elseStatement->type != IF_STATEMENT) {
      scanScoped(scan, elseStatement);
      return;
    }
    ifStatement = elseStatement->if_statement;
  }
}

// A nested function: its name is local from here on, and its free names are
// free here too unless they are declared in this function before it
static NOINLINE void scanNested(FreeScan *scan,
                                FunctionDeclarationStatement *function) {
  pushBinding(&scan->locals, function->identifier->name);
  FreeNameList *inner = freeNames(scan->state, function);
  for (unsigned i = 0; i < inner->count; i++) {
    addFreeName(scan, inner->names[i].name, inner->names[i].callee);
  }
}

static void scanStatement(FreeScan *scan, Statement *statement) {
  switch (statement->type) {
  case PRINT_STATEMENT:
    scanExpression(scan, statement->print_statement->expression);
    break;
  case VARIABLE_DECLARATION_STATEMENT:
    pushBinding(&scan->locals,
                statement->variable_declaration->identifier->name);
    break;
  case ASSIGNMENT_STATEMENT:
    addFreeName(scan, statement->assignment->identifier->name, NULL);
    scanExpression(scan, statement->assignment->expression);
    break;
  case IF_STATEMENT:
    scanIf(scan, statement->if_statement);
    break;
  case BLOCK: {
    int height = scan->locals.count;
    scanStatementList(scan, statement->block->statement_tail);
    popBindings(&scan->locals, height);
    break;
  }
  case FUNCTION_DECLARATION_STATEMENT:
    scanNested(scan, statement->function_declaration);
    break;
  case RETURN_STATEMENT:
    if (statement->return_statement->expression != NULL) {
      scanExpression(scan, statement->return_statement->expression);
    }
    break;
  case CALL_STATEMENT:
    scanCall(scan, statement->function_call);
    break;
  case WHILE_STATEMENT:
    scanExpression(scan, statement->while_statement->expression);
    scanScoped(scan, statement->while_statement->body);
    break;
  case FOR_STATEMENT: {
    ForStatement *loop = statement->for_statement;
    Assignment *parts[] = {loop->init, loop->step};
    for (int i = 0; i < 2; i++) {
      if (parts[i] != NULL) {
        addFreeName(scan, parts[i]->identifier->name, NULL);
        scanExpression(scan, parts[i]->expression);
      }
    }
    if (loop->condition != NULL) {
      scanExpression(scan, loop->condition);
    }
    scanScoped(scan, loop->body);
    break;
  }
  default: // break, continue
    break;
  }
}

static unsigned hashPointer(const void *pointer) {
  uintptr_t value = (uintptr_t)pointer;
  value ^= value >> 33;
  value *= 0xff51afd7ed558ccdULL;
  value ^= value >> 33;
  return (unsigned)value;
}

// The free-name list of `function` in the cache, or NULL
static NOINLINE FreeNameList **freeNameSlot(LLVMBackendState *state,
                                            FunctionDeclarationStatement *f) {
  unsigned mask = state->freeNameCapacity - 1;
  unsigned slot = hashPointer(f) & mask;
  while (state->freeNames[slot] != NULL &&
         state->freeNames[slot]->function != f) {
    slot = (slot + 1) & mask;
  }
  return &state->freeNames[slot];
}

static NOINLINE void growFreeNames(LLVMBackendState *state) {
  FreeNameList **old = state->freeNames;
  unsigned oldCapacity = state->freeNameCapacity;
  state->freeNameCapacity = oldCapacity == 0 ? 64 : oldCapacity * 2;
  state->freeNames = checkedRealloc(NULL, (size_t)state->freeNameCapacity *
                                              sizeof(FreeNameList *));
  memset(state->freeNames, 0,
         (size_t)state->freeNameCapacity * sizeof(FreeNameList *));
  for (unsigned i = 0; i < oldCapacity; i++) {
    if (old[i] != NULL) {
      *freeNameSlot(state, old[i]->function) = old[i];
    }
  }
  free(old);
}

static void disposeScope(VariableScope *scope) {
  free(scope->bindings);
  free(scope->buckets);
}

static FreeNameList *freeNames(LLVMBackendState *state,
                               FunctionDeclarationStatement *function) {
  if (state->freeNameCount * 2 >= state->freeNameCapacity) {
    growFreeNames(state);
  }
  FreeNameList **slot = freeNameSlot(state, function);
  if (*slot != NULL) {
    return *slot;
  }
  FreeNameList *list = checkedRealloc(NULL, sizeof *list);
  memset(list, 0, sizeof *list);
  list->function = function;

  FreeScan scan = {.state = state, .list = list};
  scanParameters(&scan, function);
  scanStatementList(&scan, function->block->statement_tail);
  disposeScope(&scan.locals);
  disposeScope(&scan.seen);

  // Nested lists were added while scanning: look the slot up again
  if (state->freeNameCount * 2 >= state->freeNameCapacity) {
    growFreeNames(state);
  }
  *freeNameSlot(state, function) = list;
  state->freeNameCount++;
  return list;
}

static NOINLINE void scanCaptures(LLVMBackendState *state, FunctionInfo *info) {
  FreeNameList *list = freeNames(state, info->declaration);
  for (unsigned i = 0; i < list->count; i++) {
    const FreeName *free = &list->names[i];
    VariableBinding *binding = lookupBinding(&state->variables, free->name);
    if (binding == NULL) {
      continue;
    }
    if (free->callee == NULL) {
      if (binding->function == NULL &&
          LLVMIsAGlobalVariable(binding->origin) == NULL) {
        addCapture(info, binding, 1);
      }
      continue;
    }
    FunctionInfo *callee = binding->function;
    if (callee == NULL || callee->declaration != free->callee) {
      continue;
    }
    for (unsigned j = 0; j < callee->captureCount; j++) {
      const Capture *capture = &callee->captures[j];
      VariableBinding inherited = {.name = capture->name,
                                   .type = capture->type,
                                   .llvmType = capture->llvmType,
                                   .origin = capture->origin};
      addCapture(info, &inherited, 0);
    }
  }
}

// The pointer to the variable `origin` in the function being lowered: its own
// local, or the hidden parameter it received the capture in
static NOINLINE LLVMValueRef capturePointer(LLVMBackendState *state,
                                            LLVMValueRef origin) {
  FunctionInfo *info = state->current.info;
  if (info != NULL) {
    for (unsigned i = 0; i < info->captureCount; i++) {
      if (info->captures[i].origin == origin) {
        return LLVMGetParam(state->current.function, info->parameterCount + i);
      }
    }
  }
  return origin;
}

// `f(args)`: each argument converted to its parameter type (int -> double),
// then the callee's captures as seen from the function being lowered
static LLVMValueRef lowerCall(LLVMBackendState *state, FunctionCall *call);

// int64_t from the runtime, truncated to int.bits
static LLVMValueRef intFromRuntime(LLVMBackendState *state,
                                   LLVMValueRef value) {
  return state->intType == state->i64Type
             ? value
             : LLVMBuildTrunc(state->builder, value, state->intType, "");
}

// fmt_fixed, sqrt, len, char_at, substr and chr (LF3): the arguments are
// lowered in order and converted to the builtin's parameter types (int ->
// double for fmt_fixed and sqrt), ints widened to int64_t; the functions
// that can panic also get the call's file and line.
static NOINLINE LLVMValueRef lowerStringBuiltin(LLVMBackendState *state,
                                                FunctionCall *call) {
  LLVMValueRef values[3] = {NULL, NULL, NULL};
  int count = 0;
  for (ArgumentTail *argument = call->argument_tail;
       argument != NULL && count < 3; argument = argument->next, count++) {
    LLVMValueRef value = lowerExpression(state, argument->expression);
    if (value == NULL) {
      return NULL;
    }
    Type type = argument->expression->inferred_type;
    if (type == TYPE_INT) {
      int wantsDouble = count == 0 && (call->builtin == BUILTIN_FMT_FIXED ||
                                       call->builtin == BUILTIN_SQRT);
      value = wantsDouble ? convertValue(state, value, TYPE_INT, TYPE_DOUBLE)
                          : intToRuntime(state, value);
    }
    values[count] = value;
  }
  LLVMValueRef file = NULL;
  LLVMValueRef line = NULL;
  panicLocation(state, call->location, &file, &line);
  int isFloat = state->options.config->doubleBits == 32;

  switch (call->builtin) {
  case BUILTIN_FMT_FIXED: {
    // A float is widened to double first, as C does for printf
    LLVMValueRef value =
        isFloat ? LLVMBuildFPExt(state->builder, values[0],
                                 LLVMDoubleTypeInContext(state->context), "")
                : values[0];
    LLVMValueRef arguments[] = {value, values[1], file, line};
    return callRuntime(state, RUNTIME_FMT_FIXED, arguments, 4);
  }
  case BUILTIN_SQRT: {
    LLVMValueRef arguments[] = {values[0]};
    return callRuntime(state, isFloat ? RUNTIME_SQRTF : RUNTIME_SQRT, arguments,
                       1);
  }
  case BUILTIN_LEN: {
    LLVMValueRef arguments[] = {values[0]};
    return intFromRuntime(state,
                          callRuntime(state, RUNTIME_STR_LEN, arguments, 1));
  }
  case BUILTIN_CHAR_AT: {
    LLVMValueRef arguments[] = {values[0], values[1], file, line};
    return intFromRuntime(
        state, callRuntime(state, RUNTIME_STR_CHAR_AT, arguments, 4));
  }
  case BUILTIN_SUBSTR: {
    LLVMValueRef arguments[] = {values[0], values[1], values[2], file, line};
    return callRuntime(state, RUNTIME_SUBSTR, arguments, 5);
  }
  case BUILTIN_CHR:
  default: {
    LLVMValueRef arguments[] = {values[0], file, line};
    return callRuntime(state, RUNTIME_CHR, arguments, 3);
  }
  }
}

// read_int(), read_all() and exit(n): calls into the runtime. exit (only a
// statement: it is void) ends the block with `unreachable`; code after it is
// dead and goes to a block without predecessors (ensureOpenBlock).
static NOINLINE LLVMValueRef lowerBuiltinCall(LLVMBackendState *state,
                                              FunctionCall *call) {
  switch (call->builtin) {
  case BUILTIN_FMT_FIXED:
  case BUILTIN_SQRT:
  case BUILTIN_LEN:
  case BUILTIN_CHAR_AT:
  case BUILTIN_SUBSTR:
  case BUILTIN_CHR:
    return lowerStringBuiltin(state, call);
  case BUILTIN_READ_INT: {
    return intFromRuntime(state, callRuntime(state, RUNTIME_READ_INT, NULL, 0));
  }
  case BUILTIN_READ_ALL:
    return callRuntime(state, RUNTIME_READ_ALL, NULL, 0);
  case BUILTIN_EXIT:
  default: {
    LLVMValueRef status =
        lowerExpression(state, call->argument_tail->expression);
    if (status == NULL) {
      return NULL;
    }
    LLVMValueRef arguments[] = {intToRuntime(state, status)};
    LLVMValueRef result = callRuntime(state, RUNTIME_EXIT, arguments, 1);
    LLVMBuildUnreachable(state->builder);
    return result;
  }
  }
}

static LLVMValueRef lowerCall(LLVMBackendState *state, FunctionCall *call) {
  if (call->builtin != BUILTIN_NONE) {
    return lowerBuiltinCall(state, call);
  }
  VariableBinding *binding =
      lookupBinding(&state->variables, call->identifier->name);
  if (binding == NULL || binding->function == NULL ||
      binding->function->declaration != call->declaration) {
    codegenError(call->identifier->location,
                 "internal compiler error: function '%s' has no definition",
                 call->identifier->name);
    return NULL;
  }
  FunctionInfo *callee = binding->function;
  unsigned count = callee->parameterCount + callee->captureCount;
  LLVMValueRef *arguments =
      checkedRealloc(NULL, (count > 0 ? count : 1) * sizeof(LLVMValueRef));
  unsigned index = 0;
  ParameterTail *parameter = callee->declaration->parameter_tail;
  for (ArgumentTail *argument = call->argument_tail; argument != NULL;
       argument = argument->next, parameter = parameter->next) {
    LLVMValueRef value = lowerExpression(state, argument->expression);
    if (value == NULL) {
      free(arguments);
      return NULL;
    }
    arguments[index++] =
        convertValue(state, value, argument->expression->inferred_type,
                     parameter->parameter->type);
  }
  for (unsigned i = 0; i < callee->captureCount; i++) {
    arguments[index++] = capturePointer(state, callee->captures[i].origin);
  }
  // A void call has no value, so no name
  const char *name = callee->declaration->type == TYPE_VOID ? "" : "call";
  LLVMValueRef result = LLVMBuildCall2(state->builder, callee->type,
                                       callee->value, arguments, count, name);
  free(arguments);
  return result;
}

static NOINLINE int lowerCallStatement(LLVMBackendState *state,
                                       Statement *statement) {
  return lowerCall(state, statement->function_call) != NULL ? 0 : -1;
}

// `return e;`: the value converted to the function's return type
// (target_type, int -> double)
static NOINLINE int lowerReturn(LLVMBackendState *state, Statement *statement) {
  Return *ret = statement->return_statement;
  if (ret->expression == NULL) { // `return;` in a void function (SEM#021)
    LLVMBuildRetVoid(state->builder);
    return 0;
  }
  LLVMValueRef value = lowerExpression(state, ret->expression);
  if (value == NULL) {
    return -1;
  }
  value = convertValue(state, value, ret->expression->inferred_type,
                       ret->target_type);
  LLVMBuildRet(state->builder, value);
  return 0;
}

static NOINLINE FunctionInfo *newFunctionInfo(LLVMBackendState *state,
                                              FunctionDeclarationStatement *d) {
  if (state->functionCount == state->functionCapacity) {
    state->functionCapacity =
        state->functionCapacity == 0 ? 16 : state->functionCapacity * 2;
    state->functions =
        checkedRealloc(state->functions, (size_t)state->functionCapacity *
                                             sizeof(FunctionInfo *));
  }
  FunctionInfo *info = checkedRealloc(NULL, sizeof *info);
  memset(info, 0, sizeof *info);
  info->declaration = d;
  state->functions[state->functionCount++] = info;
  for (ParameterTail *tail = d->parameter_tail; tail != NULL;
       tail = tail->next) {
    info->parameterCount++;
  }

  // fn.<name> for a function declared in the program's statements,
  // fn.<enclosing>.<name> for a function nested in another (only the
  // innermost enclosing function, so symbols stay short at any depth; LLVM
  // appends a number to a repeated symbol). '.' is not an identifier
  // character, so no user function can clash with a runtime symbol, `main`,
  // sa_main or a global (g.<name>).
  const char *outer = state->current.info != NULL
                          ? state->current.info->declaration->identifier->name
                          : NULL;
  const char *name = d->identifier->name;
  size_t outerLength = outer != NULL ? strlen(outer) + 1 : 0;
  size_t nameLength = strlen(name);
  info->symbol = checkedRealloc(NULL, 3 + outerLength + nameLength + 1);
  memcpy(info->symbol, "fn.", 3);
  if (outer != NULL) {
    memcpy(info->symbol + 3, outer, outerLength - 1);
    info->symbol[3 + outerLength - 1] = '.';
  }
  memcpy(info->symbol + 3 + outerLength, name, nameLength + 1);
  return info;
}

// Creates the LLVM function: declared parameters, then a pointer per capture
static NOINLINE void createFunction(LLVMBackendState *state,
                                    FunctionInfo *info) {
  unsigned count = info->parameterCount + info->captureCount;
  LLVMTypeRef *types =
      checkedRealloc(NULL, (count > 0 ? count : 1) * sizeof(LLVMTypeRef));
  unsigned index = 0;
  for (ParameterTail *tail = info->declaration->parameter_tail; tail != NULL;
       tail = tail->next) {
    types[index++] = llvmType(state, tail->parameter->type);
  }
  for (unsigned i = 0; i < info->captureCount; i++) {
    types[index++] = state->stringType; // ptr
  }
  info->type = LLVMFunctionType(llvmType(state, info->declaration->type), types,
                                count, 0);
  free(types);
  info->value = LLVMAddFunction(state->module, info->symbol, info->type);
  LLVMSetLinkage(info->value, LLVMInternalLinkage);
  addFunctionAttribute(state, info->value, "nounwind");

  index = 0;
  for (ParameterTail *tail = info->declaration->parameter_tail; tail != NULL;
       tail = tail->next) {
    const char *name = tail->parameter->identifier->name;
    LLVMSetValueName2(LLVMGetParam(info->value, index++), name, strlen(name));
  }
  for (unsigned i = 0; i < info->captureCount; i++) {
    const char *name = info->captures[i].name;
    LLVMValueRef parameter = LLVMGetParam(info->value, index++);
    LLVMSetValueName2(parameter, name, strlen(name));
    // The pointer always refers to a live, aligned variable of the caller
    LLVMAddAttributeAtIndex(
        info->value, index,
        LLVMCreateEnumAttribute(
            state->context,
            LLVMGetEnumAttributeKindForName("nonnull", strlen("nonnull")), 0));
  }
}

// The DISubprogram of a user function (-g): its source name, its line, and
// the return and parameter types. No linkage name: like a C function, so gdb
// shows and breaks on the source name (`break add`), not on fn.add.
static NOINLINE LLVMMetadataRef debugFunction(LLVMBackendState *state,
                                              FunctionInfo *info) {
  unsigned count = info->parameterCount + 1;
  LLVMMetadataRef *types = checkedRealloc(NULL, count * sizeof *types);
  types[0] = debugType(state, info->declaration->type);
  unsigned index = 1;
  for (ParameterTail *tail = info->declaration->parameter_tail; tail != NULL;
       tail = tail->next) {
    types[index++] = debugType(state, tail->parameter->type);
  }
  LLVMMetadataRef type = LLVMDIBuilderCreateSubroutineType(
      state->diBuilder, state->diFile, types, count, LLVMDIFlagZero);
  free(types);
  const char *name = info->declaration->identifier->name;
  unsigned line = debugLine(info->declaration->identifier->location);
  LLVMMetadataRef subprogram = LLVMDIBuilderCreateFunction(
      state->diBuilder, state->diFile, name, strlen(name), "", 0, state->diFile,
      line, type, 1, 1, line, LLVMDIFlagPrototyped,
      state->options.config->optLevel > 0);
  LLVMSetSubprogram(info->value, subprogram);
  return subprogram;
}

// Parameters are locals: an alloca set to the argument (mem2reg promotes
// it), described as DWARF parameter `number` with -g
static NOINLINE void declareParameter(LLVMBackendState *state,
                                      Parameter *parameter, unsigned number) {
  const char *name = parameter->identifier->name;
  LLVMTypeRef type = llvmType(state, parameter->type);
  LLVMValueRef value = LLVMGetParam(state->current.function, number - 1);
  // %<name> is the argument, %<name>.addr its slot (clang's naming)
  size_t length = strlen(name);
  char *slotName = checkedRealloc(NULL, length + 6);
  memcpy(slotName, name, length);
  memcpy(slotName + length, ".addr", 6);
  LLVMValueRef slot = entryAlloca(state, type, slotName);
  free(slotName);
  LLVMValueRef store = LLVMBuildStore(state->builder, value, slot);

  if (state->diBuilder != NULL) {
    const Location *where = parameter->identifier->location;
    unsigned line = debugLine(where);
    unsigned column = where != NULL ? (unsigned)where->column : 0;
    LLVMMetadataRef variable = LLVMDIBuilderCreateParameterVariable(
        state->diBuilder, state->diScope, name, strlen(name), number,
        state->diFile, line, debugType(state, parameter->type), 1,
        LLVMDIFlagZero);
    LLVMMetadataRef location = LLVMDIBuilderCreateDebugLocation(
        state->context, line, column, state->diScope, NULL);
    LLVMDIBuilderInsertDeclareRecordBefore(
        state->diBuilder, slot, variable,
        LLVMDIBuilderCreateExpression(state->diBuilder, NULL, 0), location,
        store);
  }
  pushVariable(&state->variables, name, parameter->type, type, slot, slot);
}

// Captured variables are reached through their hidden pointer parameter.
// Only direct captures get a name; inherited ones are only passed on, by
// origin. With -g each direct one is described as a variable of the function
// whose address is that pointer, so gdb shows (and writes) the enclosing
// frame's variable.
static NOINLINE void bindCaptures(LLVMBackendState *state, FunctionInfo *info) {
  for (unsigned i = 0; i < info->captureCount; i++) {
    const Capture *capture = &info->captures[i];
    if (!capture->direct) {
      continue;
    }
    LLVMValueRef pointer =
        LLVMGetParam(state->current.function, info->parameterCount + i);
    pushVariable(&state->variables, capture->name, capture->type,
                 capture->llvmType, pointer, capture->origin);
  }
}

static NOINLINE void debugCaptures(LLVMBackendState *state, FunctionInfo *info,
                                   LLVMMetadataRef subprogram,
                                   LLVMValueRef before) {
  unsigned line = debugLine(info->declaration->identifier->location);
  for (unsigned i = 0; i < info->captureCount; i++) {
    const Capture *capture = &info->captures[i];
    if (!capture->direct) {
      continue;
    }
    LLVMValueRef pointer =
        LLVMGetParam(state->current.function, info->parameterCount + i);
    LLVMMetadataRef variable = LLVMDIBuilderCreateAutoVariable(
        state->diBuilder, subprogram, capture->name, strlen(capture->name),
        state->diFile, line, debugType(state, capture->type), 1, LLVMDIFlagZero,
        0);
    LLVMMetadataRef location = LLVMDIBuilderCreateDebugLocation(
        state->context, line, 0, subprogram, NULL);
    LLVMDIBuilderInsertDeclareRecordBefore(
        state->diBuilder, pointer, variable,
        LLVMDIBuilderCreateExpression(state->diBuilder, NULL, 0), location,
        before);
  }
}

static int lowerStatementList(LLVMBackendState *state, StatementTail *tail);

// The body of a user function, lowered into its own LLVM function between
// llvmEnterFunction and llvmLeaveFunction. The builder's block and debug
// location in the enclosing function are restored afterwards.
static NOINLINE int lowerFunctionBody(LLVMBackendState *state,
                                      FunctionInfo *info) {
  LLVMBasicBlockRef resumeBlock = LLVMGetInsertBlock(state->builder);
  LLVMMetadataRef resumeLocation = LLVMGetCurrentDebugLocation2(state->builder);
  LLVMBasicBlockRef entry =
      LLVMAppendBasicBlockInContext(state->context, info->value, "entry");
  LLVMPositionBuilderAtEnd(state->builder, entry);
  LLVMMetadataRef subprogram =
      state->diBuilder != NULL ? debugFunction(state, info) : NULL;

  FunctionContext saved;
  llvmEnterFunction(state, info->value, entry, subprogram, 0, &saved);
  state->current.info = info;
  // The stores of the parameters get no line, like clang's for C: the first
  // line of the function is then its first statement, where gdb's `break f`
  // stops with the arguments already in place
  LLVMSetCurrentDebugLocation2(state->builder, NULL);

  // Captures first: a parameter may have the name of a captured variable
  // (parameters are not checked against enclosing scopes, SEM#009), and
  // then hides it
  bindCaptures(state, info);
  unsigned number = 1;
  for (ParameterTail *tail = info->declaration->parameter_tail; tail != NULL;
       tail = tail->next) {
    declareParameter(state, tail->parameter, number++);
  }

  int status =
      lowerStatementList(state, info->declaration->block->statement_tail);
  if (status == 0 && !blockIsTerminated(state)) {
    if (info->declaration->type == TYPE_VOID) {
      // A void function may fall off its end
      LLVMBuildRetVoid(state->builder);
    } else {
      // SEM#016: every path returns, so the end of the body is unreachable
      // (an if.end that no branch reaches, or code after a return)
      LLVMBuildUnreachable(state->builder);
    }
  }
  if (status == 0 && subprogram != NULL && info->captureCount > 0) {
    debugCaptures(state, info, subprogram, LLVMGetFirstInstruction(entry));
  }
  llvmLeaveFunction(state, &saved);

  LLVMPositionBuilderAtEnd(state->builder, resumeBlock);
  LLVMSetCurrentDebugLocation2(state->builder, resumeLocation);
  return status;
}

// `fn T f(params) { body }`: captures, LLVM function, then the body. The
// name is bound before the body is lowered (recursion) and stays visible
// until the end of the enclosing scope.
static NOINLINE int lowerFunctionDeclaration(LLVMBackendState *state,
                                             Statement *statement) {
  FunctionDeclarationStatement *declaration = statement->function_declaration;
  FunctionInfo *info = newFunctionInfo(state, declaration);
  scanCaptures(state, info);
  createFunction(state, info);
  VariableBinding *binding =
      pushBinding(&state->variables, declaration->identifier->name);
  binding->type = declaration->type;
  binding->function = info;
  return lowerFunctionBody(state, info);
}

// Code after a `return` in the same block is dead: it is lowered into a
// block without predecessors, so nothing follows the terminator
static NOINLINE void ensureOpenBlock(LLVMBackendState *state) {
  if (blockIsTerminated(state)) {
    continueIn(state, appendBlock(state, "after.return"));
  }
}

static int lowerStatement(LLVMBackendState *state, Statement *statement) {
  ensureOpenBlock(state);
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
  case FUNCTION_DECLARATION_STATEMENT:
    return lowerFunctionDeclaration(state, statement);
  case RETURN_STATEMENT:
    return lowerReturn(state, statement);
  case CALL_STATEMENT:
    return lowerCallStatement(state, statement);
  case WHILE_STATEMENT:
    return lowerWhile(state, statement);
  case FOR_STATEMENT:
    return lowerFor(state, statement);
  case BREAK_STATEMENT:
  case CONTINUE_STATEMENT:
    return lowerJump(state, statement);
  default:
    codegenError(statement->location, "internal compiler error: unknown %s",
                 statementKindName(statement));
    return -1;
  }
}

static int lowerStatementList(LLVMBackendState *state, StatementTail *tail) {
  for (; tail != NULL && tail->statement != NULL; tail = tail->next) {
    if (lowerStatement(state, tail->statement) != 0) {
      return -1;
    }
  }
  return 0;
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
      .info = NULL,
  };
  state->diScope = diScope;
}

void llvmLeaveFunction(LLVMBackendState *state, const FunctionContext *saved) {
  popBindings(&state->variables, state->current.scopeHeight);
  state->current = *saved;
  state->diScope = saved->diScope;
}

int llvmLowerStatements(LLVMBackendState *state, Program *program) {
  int status = lowerStatementList(state, program->statement_tail);
  // A program that ends with exit(n) leaves the block terminated: the caller
  // appends sa_main's `ret` to a (dead) open block
  if (status == 0) {
    ensureOpenBlock(state);
  }
  return status;
}
