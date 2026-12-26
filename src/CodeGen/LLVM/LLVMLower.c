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

#include "./includes/LLVMInternal.h"

#include <stdint.h>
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
// Integer operations

// Comparison result (i1) as an `int` 0 / 1
static LLVMValueRef boolToInt(LLVMBackendState *state, LLVMValueRef bit) {
  return LLVMBuildZExt(state->builder, bit, state->intType, "");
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
      state->context, state->function, "div.zero");
  LLVMBasicBlockRef okBlock =
      LLVMAppendBasicBlockInContext(state->context, state->function, "div.ok");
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
  return boolToInt(state,
                   LLVMBuildICmp(state->builder, predicate, left, right, ""));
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

// ---------------------------------------------------------------------------
// Expressions

static LLVMValueRef lowerExpression(LLVMBackendState *state,
                                    Expression *expression);

// Errors use the location of the leaf node (Number, String, Identifier):
// Factor->location is taken after the factor's first token was consumed.
static LLVMValueRef lowerFactor(LLVMBackendState *state, Factor *factor) {
  if (factor->number != NULL) {
    if (factor->number->type != TYPE_INT) {
      unsupportedType(factor->number->location, "a literal",
                      factor->number->type);
      return NULL;
    }
    return intLiteral(state, factor->number);
  }
  if (factor->string != NULL) {
    unsupportedType(factor->string->location, "a literal", TYPE_STRING);
    return NULL;
  }
  if (factor->identifier != NULL) {
    unsupported(factor->identifier->location, "a variable reference");
    return NULL;
  }
  if (factor->function_call != NULL) {
    unsupported(factor->function_call->identifier->location, "a function call");
    return NULL;
  }
  if (factor->expression != NULL) {
    return lowerExpression(state, factor->expression);
  }
  if (factor->unary_operator != NULL && factor->factor != NULL) {
    // A non-int operand is reported at its own leaf
    LLVMValueRef operand = lowerFactor(state, factor->factor);
    if (operand == NULL) {
      return NULL;
    }
    switch (factor->unary_operator[0]) {
    case '-':
      // `sub 0, x` without nsw: -INT_MIN wraps to INT_MIN
      return LLVMBuildNeg(state->builder, operand, "neg");
    case '!':
      return boolToInt(state,
                       LLVMBuildICmp(state->builder, LLVMIntEQ, operand,
                                     LLVMConstInt(state->intType, 0, 0), ""));
    default: // '+'
      return operand;
    }
  }
  codegenError(factor->location, "internal compiler error: empty factor");
  return NULL;
}

static LLVMValueRef lowerTerm(LLVMBackendState *state, Term *term) {
  LLVMValueRef value = lowerFactor(state, term->factor);
  for (TermTail *tail = term->term_tail; tail != NULL && value != NULL;
       tail = tail->next) {
    LLVMValueRef right = lowerFactor(state, tail->factor);
    if (right == NULL) {
      return NULL;
    }
    if (tail->mult_operator == MULT) {
      value = LLVMBuildMul(state->builder, value, right, "mul");
    } else {
      value = lowerIntDivision(state, tail->mult_operator, value, right,
                               tail->location);
    }
  }
  return value;
}

static LLVMValueRef lowerArithmetic(LLVMBackendState *state,
                                    ArithmeticExpression *arithmetic) {
  LLVMValueRef value = lowerTerm(state, arithmetic->term);
  for (ArithmeticExpressionTail *tail = arithmetic->arithmetic_expression_tail;
       tail != NULL && value != NULL; tail = tail->next) {
    LLVMValueRef right = lowerTerm(state, tail->term);
    if (right == NULL) {
      return NULL;
    }
    value = tail->add_operator == ADD
                ? LLVMBuildAdd(state->builder, value, right, "add")
                : LLVMBuildSub(state->builder, value, right, "sub");
  }
  return value;
}

static LLVMValueRef lowerExpression(LLVMBackendState *state,
                                    Expression *expression) {
  LLVMValueRef left = lowerArithmetic(state, expression->arithmetic_expression);
  OperatorRelational *relational = expression->operator_relational;
  if (left == NULL || relational == NULL) {
    return left;
  }
  LLVMValueRef right =
      lowerArithmetic(state, relational->arithmetic_expression);
  if (right == NULL) {
    return NULL;
  }
  return lowerComparison(state, relational->relational_operator, left, right);
}

// ---------------------------------------------------------------------------
// Statements

// The runtime takes `int` as int64_t: narrower ints are sign-extended
static LLVMValueRef intToRuntime(LLVMBackendState *state, LLVMValueRef value) {
  if (state->options.config->intBits == 64) {
    return value;
  }
  return LLVMBuildSExt(state->builder, value, state->i64Type, "");
}

static NOINLINE int lowerPrint(LLVMBackendState *state, Statement *statement) {
  Expression *expression = statement->print_statement->expression;
  if (expression->inferred_type != TYPE_INT) {
    unsupportedType(statement->location, "print of a value",
                    expression->inferred_type);
    return -1;
  }
  LLVMValueRef value = lowerExpression(state, expression);
  if (value == NULL) {
    return -1;
  }
  LLVMValueRef arguments[] = {intToRuntime(state, value)};
  callRuntime(state, RUNTIME_PRINT_INT, arguments, 1);
  return 0;
}

static int lowerStatement(LLVMBackendState *state, Statement *statement) {
  setDebugLocation(state, statement->location);
  switch (statement->type) {
  case PRINT_STATEMENT:
    return lowerPrint(state, statement);
  default:
    unsupported(statement->location, statementKindName(statement));
    return -1;
  }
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
