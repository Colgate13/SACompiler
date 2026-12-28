#include <float.h>
#include <math.h>
#include <stdarg.h>

#include "../Error/includes/Error.h"
#include "./includes/Semantic.h"

// Global context to track current function during analysis
static FunctionContext *currentFunctionContext = NULL;

// Number of loops around the statement being analyzed, in the current
// function only: a function body starts again at 0 (SEM#019)
static int loopDepth = 0;

// Widths of int / double for the literal range check (SEM#018), copied from
// the Semantic object when the analysis starts
static int literalIntBits = 32;
static int literalDoubleBits = 64;

// Builtin functions, predeclared in the outermost scope of every program.
// They are not symbols: a call is resolved by name (no declaration can shadow
// them, SEM#023) and codegen lowers it to the runtime (sa_read_int, ...).
typedef struct {
  const char *name;
  BuiltinFunction which;
  Type returnType;
  int parameterCount;     // 0 to 3
  Type parameterTypes[3]; // the first parameterCount are used
} BuiltinInfo;

static const BuiltinInfo builtins[] = {
    {"read_int", BUILTIN_READ_INT, TYPE_INT, 0, {TYPE_UNKNOWN}},
    {"read_all", BUILTIN_READ_ALL, TYPE_STRING, 0, {TYPE_UNKNOWN}},
    {"exit", BUILTIN_EXIT, TYPE_VOID, 1, {TYPE_INT}},
    {"fmt_fixed", BUILTIN_FMT_FIXED, TYPE_STRING, 2, {TYPE_DOUBLE, TYPE_INT}},
    {"sqrt", BUILTIN_SQRT, TYPE_DOUBLE, 1, {TYPE_DOUBLE}},
    {"len", BUILTIN_LEN, TYPE_INT, 1, {TYPE_STRING}},
    {"char_at", BUILTIN_CHAR_AT, TYPE_INT, 2, {TYPE_STRING, TYPE_INT}},
    {"substr",
     BUILTIN_SUBSTR,
     TYPE_STRING,
     3,
     {TYPE_STRING, TYPE_INT, TYPE_INT}},
    {"chr", BUILTIN_CHR, TYPE_STRING, 1, {TYPE_INT}},
};

static const BuiltinInfo *findBuiltin(const char *name) {
  for (size_t i = 0; i < sizeof builtins / sizeof *builtins; i++) {
    if (strcmp(builtins[i].name, name) == 0) {
      return &builtins[i];
    }
  }
  return NULL;
}

// SEM#023 - a builtin function name cannot be declared again (variable,
// function or parameter)
static void checkNotBuiltin(Identifier *identifier, const char *what) {
  logSemantic("SEM#023 - Builtin name", identifier->name);
  if (findBuiltin(identifier->name) != NULL) {
    semanticError(identifier->location,
                  "'%s' is a builtin function and cannot be redeclared as a "
                  "%s",
                  identifier->name, what);
  }
}

/**
 * SEM#018 - A numeric literal must fit its type: an int literal at most
 * 2^(int.bits-1)-1, or 2^(int.bits-1) when it is the operand of a unary '-'
 * (so the minimum value is writable); a double literal must be finite in
 * double.bits. With double.bits = 32 the text is rounded once to a float
 * (strtof), like C's 'f' suffix: rounding through double first could land
 * exactly halfway past FLT_MAX and then round to infinity.
 */
static void checkNumberLiteral(Number *number, int negated) {
  logSemantic("SEM#018 - Number literal", "range");
  if (number->type == TYPE_INT) {
    unsigned long long max = (1ULL << (literalIntBits - 1)) - 1;
    if (negated) {
      max += 1;
    }
    if (number->out_of_range || number->int_value > max) {
      // A negated literal fails on the lower bound, so name the minimum. An
      // int literal is checked before any int -> double promotion, hence the
      // hint for the double spelling.
      semanticError(number->location,
                    "integer literal does not fit in %s %d-bit int "
                    "(int.bits = %d, %s %s%llu); add '.0' to write a double "
                    "literal",
                    literalIntBits == 8 ? "an" : "a", literalIntBits,
                    literalIntBits, negated ? "minimum" : "maximum",
                    negated ? "-" : "", max);
    }
    return;
  }
  if (number->out_of_range ||
      (literalDoubleBits == 32 && !isfinite(number->float_value))) {
    semanticError(number->location,
                  "double literal is out of range for a %d-bit double "
                  "(double.bits = %d)",
                  literalDoubleBits, literalDoubleBits);
  }
}

void logSemantic(const char *messageKey, const char *messageValue) {
  if (LOGS_SEMANTIC == 1) {
    printf("Semantic<[%s]> %s\n", messageKey, messageValue);
  }
}

/**
 * Prints a semantic error and stops. The lexer counts lines from 0, so the
 * position shown is line + 1 (same convention as lexical/parser errors).
 * `location` may be NULL for internal errors.
 */
static Type inferFactorTypeUncached(SymbolTable *stack, Factor *factor);

void semanticError(Location *location, const char *format, ...) {
  va_list args;
  va_start(args, format);
  fprintf(stderr, "%s<SACompiler::Semantic> Error: ", errorColorStart());
  vfprintf(stderr, format, args);
  fprintf(stderr, "%s\n", errorColorEnd());
  va_end(args);

  if (location != NULL) {
    fprintf(stderr, "Position: %s, Line %zu, Column %zu\n",
            location->fileName ? location->fileName : "?", location->line + 1,
            location->column);
  }
  exit(1);
}

Semantic *createSemantic(Parser *parser) {
  Semantic *semantic = (Semantic *)malloc(sizeof(Semantic));

  if (semantic == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  semantic->parser = parser;
  semantic->currentFunction = NULL;
  semantic->intBits = 32;
  semantic->doubleBits = 64;
  return semantic;
}

SymbolTable *createSymbolTable() {
  SymbolTable *symbolTable = (SymbolTable *)malloc(sizeof(SymbolTable));

  if (symbolTable == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  symbolTable->symbols = NULL;
  symbolTable->scopeLevel = 0;
  symbolTable->next = NULL;
  return symbolTable;
}

void SemanticAnalysis(Semantic *semantic) {
  // Initialize the symbol table. Create the first scope
  // and push it to the stack
  SymbolTable *symbolTable = createSymbolTable();
  pushScope(&symbolTable);

  if (!semantic || !semantic->parser || !semantic->parser->ast ||
      !semantic->parser->ast->program) {
    semanticError(NULL, "AST or parser is NULL");
  }
  literalIntBits = semantic->intBits;
  literalDoubleBits = semantic->doubleBits;

  StatementTail *statementTail = semantic->parser->ast->program->statement_tail;
  while (statementTail != NULL) {
    if (statementTail->statement == NULL) {
      break;
    }

    Statement *statement = statementTail->statement;

    // Analyze the statement
    analyzeStatement(symbolTable, statement);

    if (statementTail->next == NULL) {
      break;
    }

    // Move to the next statement
    statementTail = statementTail->next;
  }

  destroySymbolTable(symbolTable);
}

void analyzeStatement(SymbolTable *stack, Statement *statement) {
  if (!statement)
    return;

  switch (statement->type) {
  case VARIABLE_DECLARATION_STATEMENT:
    // Handle variable declaration statement
    analyzeVariableDeclaration(stack, statement->variable_declaration);
    break;
  case ASSIGNMENT_STATEMENT:
    // Handle assignment statement
    analyzeAssignment(stack, statement->assignment);
    break;
  case IF_STATEMENT:
    // Handle if statement
    analyzeIfStatement(stack, statement->if_statement);
    break;
  case PRINT_STATEMENT:
    // Handle print statement
    analyzePrintStatement(stack, statement->print_statement);
    break;
  case BLOCK:
    // Handle block statement
    pushScope(&stack);
    StatementTail *currentStatementTail = statement->block->statement_tail;
    while (currentStatementTail != NULL &&
           currentStatementTail->statement != NULL) {
      analyzeStatement(stack, currentStatementTail->statement);
      currentStatementTail = currentStatementTail->next;
    }
    popScope(&stack);
    break;
  case FUNCTION_DECLARATION_STATEMENT:
    // Handle function declaration statement
    analyzeFunctionDeclarationStatement(stack, statement->function_declaration);
    break;
  case RETURN_STATEMENT:
    // Handle return statement
    analyzeReturnStatement(stack, statement->return_statement);
    break;
  case CALL_STATEMENT:
    // f(...); : same checks as a call inside an expression; the value is
    // discarded (a void call is only allowed here)
    inferFunctionCallType(stack, statement->function_call);
    break;
  case WHILE_STATEMENT:
    analyzeWhileStatement(stack, statement->while_statement);
    break;
  case FOR_STATEMENT:
    analyzeForStatement(stack, statement->for_statement);
    break;
  case BREAK_STATEMENT:
  case CONTINUE_STATEMENT:
    logSemantic("SEM#019 - break / continue", "inside a loop");
    if (loopDepth == 0) {
      semanticError(statement->location, "'%s' outside of a loop",
                    statement->type == BREAK_STATEMENT ? "break" : "continue");
    }
    break;
  default:
    semanticError(statement->location, "Unknown statement type %d",
                  statement->type);
  }
}

void analyzeVariableDeclaration(SymbolTable *stack, VariableDeclaration *vd) {
  logSemantic("SEM#001 - Variable declaration", vd->identifier->name);
  checkNotBuiltin(vd->identifier, "variable");

  if (lookupSymbol(stack, vd->identifier->name) != NULL) {
    semanticError(vd->identifier->location,
                  "Variable '%s' already declared in this scope",
                  vd->identifier->name);
  }

  insertSymbol(stack, vd->identifier->name, SYMBOL_VARIABLE, vd->type,
               vd->location);
  logSemantic("SEM#001 - Variable declaration: Variable '%s' declared",
              vd->identifier->name);
}

void analyzeAssignment(SymbolTable *stack, Assignment *assignment) {
  logSemantic("SEM#002 - Assignment: %s", assignment->identifier->name);
  Symbol *symbol = lookupSymbol(stack, assignment->identifier->name);
  if (symbol == NULL) {
    semanticError(assignment->identifier->location,
                  "Variable '%s' not declared", assignment->identifier->name);
  }

  if (symbol->kind == SYMBOL_FUNCTION_DECLARATION) {
    semanticError(assignment->identifier->location,
                  "Cannot assign to function '%s'", symbol->name);
  }

  // Check if the types match (int is promoted to double)
  {
    Type expressionType = inferExpressionType(stack, assignment->expression);

    assignment->target_type =
        symbol->type; // G7: codegen promotes when different

    if (!isAssignable(symbol->type, expressionType)) {
      semanticError(
          assignment->identifier->location,
          "Type mismatch in assignment to '%s'. Expected '%s', got '%s'",
          symbol->name, typeToString(symbol->type),
          typeToString(expressionType));
    }
  }

  // Mark the variable as used
  symbol->isUsed = 1;
  logSemantic("SEM#002 - Assignment: Variable '%s' is used", symbol->name);
}

// SEM#003 - the condition of an if, while or for must be an int
static void checkCondition(SymbolTable *stack, Expression *condition,
                           const char *statementName) {
  Type conditionType = inferExpressionType(stack, condition);

  if (conditionType != TYPE_INT) {
    semanticError(condition->location,
                  "Invalid type for %s statement condition: expected 'int', "
                  "got '%s'",
                  statementName, typeToString(conditionType));
  }
}

// The body of a loop: a scope of its own (like an if branch), inside the loop
static void analyzeLoopBody(SymbolTable *stack, Statement *body) {
  loopDepth++;
  pushScope(&stack);
  analyzeStatement(stack, body);
  popScope(&stack);
  loopDepth--;
}

void analyzeWhileStatement(SymbolTable *stack, WhileStatement *whileStatement) {
  logSemantic("SEM#003 - While statement", "while");
  checkCondition(stack, whileStatement->expression, "while");
  analyzeLoopBody(stack, whileStatement->body);
}

// for (init; condition; step) body: init and step are assignments in the
// enclosing scope (SEM#002); a missing condition is always true
void analyzeForStatement(SymbolTable *stack, ForStatement *forStatement) {
  logSemantic("SEM#003 - For statement", "for");
  if (forStatement->init != NULL) {
    analyzeAssignment(stack, forStatement->init);
  }
  if (forStatement->condition != NULL) {
    checkCondition(stack, forStatement->condition, "for");
  }
  if (forStatement->step != NULL) {
    analyzeAssignment(stack, forStatement->step);
  }
  analyzeLoopBody(stack, forStatement->body);
}

void analyzeIfStatement(SymbolTable *stack, IfStatement *ifStatement) {
  logSemantic("SEM#003 - If statement", "if");

  checkCondition(stack, ifStatement->expression, "if");

  pushScope(&stack);
  analyzeStatement(stack, ifStatement->then_statement);
  popScope(&stack);

  // "else if": the inner if opens its own scopes and declares nothing
  // itself, so no scope is pushed for it. A scope per branch would make the
  // scope chain as long as the else-if chain, and every lookup linear in it.
  Statement *elseStatement = ifStatement->else_statement;
  if (elseStatement != NULL && elseStatement->type == IF_STATEMENT) {
    analyzeStatement(stack, elseStatement);
  } else if (elseStatement != NULL) {
    pushScope(&stack);
    analyzeStatement(stack, elseStatement);
    popScope(&stack);
  }

  logSemantic("SEM#003 - If statement", "analyzed");
}

void analyzePrintStatement(SymbolTable *stack, PrintStatement *printStatement) {
  logSemantic("SEM#007 - Print statement", "print");

  // Check if the expression is valid and infer its type
  Type expressionType = inferExpressionType(stack, printStatement->expression);

  logSemantic("SEM#007 - Print statement: expression type is",
              typeToString(expressionType));
}

FunctionContext *createFunctionContext(char *functionName, Type returnType) {
  FunctionContext *context = (FunctionContext *)malloc(sizeof(FunctionContext));

  if (context == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  context->functionName = strdup(functionName);
  context->returnType = returnType;
  context->parent = currentFunctionContext;

  return context;
}

void destroyFunctionContext(FunctionContext *context) {
  if (context == NULL) {
    return;
  }

  if (context->functionName) {
    free(context->functionName);
  }

  free(context);
}

void analyzeReturnStatement(SymbolTable *stack, Return *returnStmt) {
  logSemantic("SEM#011 - Return statement", "return");

  // SEM#011: Check if we are inside a function
  if (currentFunctionContext == NULL) {
    semanticError(returnStmt->location, "Return statement outside of function");
  }

  returnStmt->target_type = currentFunctionContext->returnType; // G7

  // SEM#021: a void function returns with a bare `return;`, any other
  // function with a value
  if (currentFunctionContext->returnType == TYPE_VOID) {
    logSemantic("SEM#021 - Return in a void function", "no value");
    if (returnStmt->expression != NULL) {
      semanticError(returnStmt->location,
                    "Function '%s' returns 'void': 'return' cannot have a "
                    "value",
                    currentFunctionContext->functionName);
    }
    return;
  }

  // SEM#011: Check if return expression type matches function return type
  if (returnStmt->expression != NULL) {
    Type returnExprType = inferExpressionType(stack, returnStmt->expression);

    if (!isAssignable(currentFunctionContext->returnType, returnExprType)) {
      semanticError(
          returnStmt->location,
          "Return type mismatch in function '%s'. Expected '%s', got '%s'",
          currentFunctionContext->functionName,
          typeToString(currentFunctionContext->returnType),
          typeToString(returnExprType));
    }

    logSemantic("SEM#011 - Return statement: type matches function return type",
                typeToString(returnExprType));
  } else {
    logSemantic("SEM#021 - Return without a value", "non-void function");
    semanticError(returnStmt->location,
                  "Return statement without expression in function '%s' "
                  "(it must return a '%s')",
                  currentFunctionContext->functionName,
                  typeToString(currentFunctionContext->returnType));
  }

  logSemantic("SEM#011 - Return statement validated",
              currentFunctionContext->functionName);
}

void analyzeFunctionParameters(SymbolTable *stack, ParameterTail *paramTail,
                               char *functionName) {
  (void)stack; // parameters enter the function scope later (SEM#010)
  logSemantic("SEM#009 - Analyzing function parameters", functionName);

  if (paramTail == NULL) {
    logSemantic("SEM#009 - No parameters for function", functionName);
    return;
  }

  ParameterTail *current = paramTail;

  while (current != NULL) {
    if (current->parameter != NULL) {
      checkNotBuiltin(current->parameter->identifier, "parameter");
      // SEM#009: Check for duplicate parameter names within the same function
      ParameterTail *checker = paramTail;

      while (checker != current) {
        if (checker->parameter != NULL &&
            strcmp(checker->parameter->identifier->name,
                   current->parameter->identifier->name) == 0) {
          semanticError(current->parameter->location,
                        "Duplicate parameter name '%s' in function '%s'",
                        current->parameter->identifier->name, functionName);
        }
        checker = checker->next;
      }

      logSemantic("SEM#009 - Parameter validated",
                  current->parameter->identifier->name);
    }
    current = current->next;
  }

  logSemantic("SEM#009 - All parameters validated", functionName);
}

/**
 * SEM#016 - does this statement end in a return on every path?
 *   return            -> yes
 *   { ... }           -> yes if any statement in it always returns
 *   if/else           -> yes if BOTH branches always return (if without else:
 * no) anything else     -> no
 */
int statementAlwaysReturns(Statement *statement) {
  if (statement == NULL) {
    return 0;
  }

  switch (statement->type) {
  case RETURN_STATEMENT:
    return 1;
  case BLOCK:
    return blockAlwaysReturns(statement->block);
  case IF_STATEMENT:
    return statement->if_statement->else_statement != NULL &&
           statementAlwaysReturns(statement->if_statement->then_statement) &&
           statementAlwaysReturns(statement->if_statement->else_statement);
  default:
    return 0;
  }
}

int blockAlwaysReturns(Block *block) {
  if (block == NULL) {
    return 0;
  }

  for (StatementTail *tail = block->statement_tail;
       tail != NULL && tail->statement != NULL; tail = tail->next) {
    if (statementAlwaysReturns(tail->statement)) {
      return 1;
    }
  }
  return 0;
}

void analyzeFunctionDeclarationStatement(
    SymbolTable *stack, FunctionDeclarationStatement *function) {
  logSemantic("SEM#008 - Function declaration", function->identifier->name);
  checkNotBuiltin(function->identifier, "function");

  // SEM#008: Check if function name is already declared in current scope
  if (lookupSymbol(stack, function->identifier->name) != NULL) {
    semanticError(function->identifier->location,
                  "Function '%s' already declared in this scope",
                  function->identifier->name);
  }

  // Insert function symbol in current scope
  Symbol *functionSymbol = insertSymbol(stack, function->identifier->name,
                                        SYMBOL_FUNCTION_DECLARATION,
                                        function->type, function->location);
  // Calls reach the parameter list (SEM#013/#014) through this pointer
  functionSymbol->function = function;
  logSemantic(
      "SEM#008 - Function declaration: Function '%s' declared with return type",
      function->identifier->name);

  // SEM#009: Analyze function parameters
  analyzeFunctionParameters(stack, function->parameter_tail,
                            function->identifier->name);

  // Create function context for return statement analysis. A loop around
  // the declaration does not reach into the body (SEM#019).
  int previousLoopDepth = loopDepth;
  loopDepth = 0;
  FunctionContext *previousContext = currentFunctionContext;
  currentFunctionContext =
      createFunctionContext(function->identifier->name, function->type);

  // SEM#010: Analyze function body in its own scope
  pushScope(&stack);

  // Add parameters to function scope
  ParameterTail *paramTail = function->parameter_tail;
  while (paramTail != NULL) {
    if (paramTail->parameter != NULL) {
      insertSymbol(stack, paramTail->parameter->identifier->name,
                   SYMBOL_VARIABLE, paramTail->parameter->type,
                   paramTail->parameter->location);
      logSemantic("SEM#009 - Parameter added to function scope",
                  paramTail->parameter->identifier->name);
    }
    paramTail = paramTail->next;
  }

  // Analyze function body statements
  if (function->block != NULL && function->block->statement_tail != NULL) {
    StatementTail *stmtTail = function->block->statement_tail;
    while (stmtTail != NULL) {
      if (stmtTail->statement != NULL) {
        analyzeStatement(stack, stmtTail->statement);
      }
      if (stmtTail->next == NULL) {
        break;
      }
      stmtTail = stmtTail->next;
    }
  }

  // SEM#016: every path through the body must end in a return, except in a
  // void function, which may fall off its end
  if (function->type != TYPE_VOID && !blockAlwaysReturns(function->block)) {
    semanticError(
        function->identifier->location,
        "Function '%s' must return a '%s' on every path (missing return)",
        function->identifier->name, typeToString(function->type));
  }

  popScope(&stack);

  // Restore previous function context
  destroyFunctionContext(currentFunctionContext);
  currentFunctionContext = previousContext;
  loopDepth = previousLoopDepth;

  logSemantic("SEM#010 - Function body analyzed", function->identifier->name);
}

/**
 * SEM#003 - Expression
 * <expression> --> <arithmetic_expression> [ <relational_operator>
 * <arithmetic_expression> ]
 *
 * Without a relational operator the expression has the type of its arithmetic
 * part. With one, BOTH sides are fully inferred (every term) and the result is
 * int.
 */
Type inferExpressionType(SymbolTable *stack, Expression *expr) {
  logSemantic("SEM#003 - Expression", "expression");
  if (expr != NULL && expr->logical != NULL) {
    // SEM#020 - && and ||: both operands int, result int
    LogicalExpression *logical = expr->logical;
    const char *op = logical->logical_operator == LOGICAL_AND ? "&&" : "||";
    logSemantic("SEM#020 - Logical operator", op);
    Expression *operands[] = {logical->left, logical->right};
    for (int i = 0; i < 2; i++) {
      Type type = inferExpressionType(stack, operands[i]);
      if (type != TYPE_INT) {
        semanticError(operands[i]->location,
                      "operator '%s' requires 'int' operands, got '%s'", op,
                      typeToString(type));
      }
    }
    expr->inferred_type = TYPE_INT;
    return TYPE_INT;
  }
  if (!expr || !expr->arithmetic_expression) {
    semanticError(expr ? expr->location : NULL, "invalid expression");
  }

  Type left = inferArithmeticExpressionType(stack, expr->arithmetic_expression);

  if (expr->operator_relational == NULL) {
    logSemantic("SEM#003 - Expression: type", typeToString(left));
    expr->inferred_type = left;
    return left;
  }

  // SEM#004 - Relational operators
  Type right = inferArithmeticExpressionType(
      stack, expr->operator_relational->arithmetic_expression);

  // string only compares with string; int and double can be mixed
  if ((left == TYPE_STRING) != (right == TYPE_STRING)) {
    semanticError(expr->operator_relational->location,
                  "incompatible types in relational operation ('%s' vs '%s')",
                  typeToString(left), typeToString(right));
  }

  logSemantic("SEM#004 - Relational expression: type", "int");
  expr->inferred_type =
      TYPE_INT; // relational expressions are always int (there is no bool)
  return TYPE_INT;
}

/**
 * SEM#005 - Arithmetic expressions (+ and -)
 * <arithmetic_expression> --> <term> { <add_operator> <term> }
 *
 * Walks the whole term list (term -> arithmetic_expression_tail -> next ...).
 */
Type inferArithmeticExpressionType(SymbolTable *stack,
                                   ArithmeticExpression *arithmeticExpression) {
  if (!arithmeticExpression) {
    semanticError(NULL, "invalid arithmetic expression");
  }

  Type base = inferTermType(stack, arithmeticExpression->term);
  ArithmeticExpressionTail *tail =
      arithmeticExpression->arithmetic_expression_tail;

  while (tail != NULL) {
    Type right = inferTermType(stack, tail->term);

    if (base == TYPE_STRING || right == TYPE_STRING) {
      if (tail->add_operator != ADD) {
        semanticError(tail->location, "invalid operation on strings: only '+' "
                                      "(concatenation) is allowed");
      }
      base = TYPE_STRING;
    } else if (base == TYPE_DOUBLE || right == TYPE_DOUBLE) {
      base = TYPE_DOUBLE;
    } else {
      base = TYPE_INT;
    }

    tail->inferred_type = base; // G7: partial result up to this term
    tail = tail->next;
  }

  arithmeticExpression->inferred_type = base;
  return base;
}

Type inferTermType(SymbolTable *stack, Term *term) {
  logSemantic("SEM#005 - Arithmetic Expressions", "arithmetic expression");
  if (!term || !term->factor) {
    semanticError(term ? term->location : NULL, "invalid term");
  }

  Type base = inferFactorType(stack, term->factor);
  TermTail *tail = term->term_tail;

  while (tail != NULL) {
    Type right = inferFactorType(stack, tail->factor);

    if (base == TYPE_STRING || right == TYPE_STRING) {
      semanticError(tail->location,
                    "invalid operation on string with '*' '/' or '%%'");
    }

    if (tail->mult_operator == MOD &&
        (base == TYPE_DOUBLE || right == TYPE_DOUBLE)) {
      semanticError(tail->location,
                    "modulo operator '%%' cannot be used with double");
    }

    if (base == TYPE_DOUBLE || right == TYPE_DOUBLE) {
      base = TYPE_DOUBLE;
    } else {
      base = TYPE_INT;
    }

    tail->inferred_type = base; // G7: partial result up to this factor
    tail = tail->next;
  }

  term->inferred_type = base;
  return base;
}

/**
 * SEM#006 - Factor. Stores the result in factor->inferred_type (G7).
 */
Type inferFactorType(SymbolTable *stack, Factor *factor) {
  Type type = inferFactorTypeUncached(stack, factor);
  factor->inferred_type = type;
  return type;
}

static Type inferFactorTypeUncached(SymbolTable *stack, Factor *factor) {
  logSemantic("SEM#006 - Factor", "factor");
  if (!factor) {
    semanticError(NULL, "null factor");
  }

  if (factor->number != NULL) {
    checkNumberLiteral(factor->number, 0);
    if (factor->number->type == TYPE_INT) {
      return TYPE_INT;
    } else if (factor->number->type == TYPE_DOUBLE) {
      return TYPE_DOUBLE;
    } else {
      semanticError(factor->location, "unknown number type");
    }
  }

  if (factor->string != NULL) {
    return TYPE_STRING;
  }

  if (factor->identifier != NULL) {
    Symbol *symbol = lookupSymbol(stack, factor->identifier->name);
    if (!symbol && findBuiltin(factor->identifier->name) != NULL) {
      // SEM#015 applies to builtins as well
      semanticError(factor->identifier->location,
                    "'%s' is a function; call it with '%s(...)'",
                    factor->identifier->name, factor->identifier->name);
    }
    if (!symbol) {
      semanticError(factor->identifier->location, "variable '%s' not declared",
                    factor->identifier->name);
    }
    // SEM#015 - a function name is not a value: it must be called
    if (symbol->kind == SYMBOL_FUNCTION_DECLARATION) {
      semanticError(factor->identifier->location,
                    "'%s' is a function; call it with '%s(...)'", symbol->name,
                    symbol->name);
    }
    symbol->isUsed = 1; // (SEM#006)
    return symbol->type;
  }

  if (factor->expression != NULL) {
    return inferExpressionType(stack, factor->expression);
  }

  // SEM#017 - Unary operators: + and - need a number; ! needs an int (result
  // int)
  if (factor->unary_operator != NULL && factor->factor != NULL) {
    char *op = factor->unary_operator;
    Factor *inner = factor->factor;
    // -<int literal>: the literal may be one past the int maximum (SEM#018)
    if (strcmp(op, "-") == 0 && inner->number != NULL &&
        inner->number->type == TYPE_INT) {
      checkNumberLiteral(inner->number, 1);
      inner->inferred_type = TYPE_INT;
      return TYPE_INT;
    }
    Type operand = inferFactorType(stack, inner);

    if (strcmp(op, "!") == 0) {
      if (operand != TYPE_INT) {
        semanticError(factor->location,
                      "unary '!' requires an 'int' operand, got '%s'",
                      typeToString(operand));
      }
      return TYPE_INT;
    }

    if (operand == TYPE_STRING) {
      semanticError(factor->location,
                    "unary '%s' cannot be applied to 'string'", op);
    }
    return operand;
  }

  if (factor->function_call != NULL) {
    Type type = inferFunctionCallType(stack, factor->function_call);
    // SEM#022 - a call is a value only when the function returns one
    logSemantic("SEM#022 - Call used as a value", "not void");
    if (type == TYPE_VOID) {
      semanticError(factor->function_call->identifier->location,
                    "Function '%s' returns 'void' and cannot be used as a "
                    "value",
                    factor->function_call->identifier->name);
    }
    return type;
  }

  semanticError(factor->location, "unable to infer factor type");
  return TYPE_INT; // unreachable
}

/**
 * Can a value of type `source` be stored where `target` is expected?
 * Used by assignment (SEM#002), return (SEM#011) and arguments (SEM#014).
 * Same type, or int promoted to double.
 */
int isAssignable(Type target, Type source) {
  if (target == source) {
    return 1;
  }
  return target == TYPE_DOUBLE && source == TYPE_INT;
}

static int countArguments(ArgumentTail *argumentTail) {
  int count = 0;
  for (; argumentTail != NULL; argumentTail = argumentTail->next) {
    count++;
  }
  return count;
}

static int countParameters(ParameterTail *parameterTail) {
  int count = 0;
  for (; parameterTail != NULL; parameterTail = parameterTail->next) {
    count++;
  }
  return count;
}

/**
 * <function_call> --> <identifier> "(" [ <argument_list> ] ")"
 *
 * SEM#012 the name exists and is a function
 * SEM#013 number of arguments == number of parameters
 * SEM#014 each argument is assignable to its parameter (int -> double ok)
 * The call expression has the function's return type.
 */
Type inferFunctionCallType(SymbolTable *stack, FunctionCall *functionCall) {
  char *name = functionCall->identifier->name;
  logSemantic("SEM#012 - Function call", name);

  // Builtins (SEM#023 keeps their names free of user declarations): same
  // count (SEM#013) and type (SEM#014) checks as a user function
  const BuiltinInfo *builtin = findBuiltin(name);
  if (builtin != NULL) {
    int received = countArguments(functionCall->argument_tail);
    if (received != builtin->parameterCount) {
      semanticError(functionCall->location,
                    "Function '%s' expects %d argument(s), got %d", name,
                    builtin->parameterCount, received);
    }
    int index = 0;
    for (ArgumentTail *argument = functionCall->argument_tail;
         argument != NULL && index < builtin->parameterCount;
         argument = argument->next, index++) {
      Type expected = builtin->parameterTypes[index];
      Type argumentType = inferExpressionType(stack, argument->expression);
      if (!isAssignable(expected, argumentType)) {
        semanticError(argument->location,
                      "Argument %d of '%s' expects '%s', got '%s'", index + 1,
                      name, typeToString(expected), typeToString(argumentType));
      }
    }
    functionCall->builtin = builtin->which;
    return builtin->returnType;
  }

  // SEM#012
  Symbol *symbol = lookupSymbol(stack, name);
  if (symbol == NULL) {
    semanticError(functionCall->identifier->location,
                  "Function '%s' not declared", name);
  }
  if (symbol->kind != SYMBOL_FUNCTION_DECLARATION || symbol->function == NULL) {
    semanticError(functionCall->identifier->location, "'%s' is not a function",
                  name);
  }

  // SEM#013
  ParameterTail *parameter = symbol->function->parameter_tail;
  ArgumentTail *argument = functionCall->argument_tail;
  int expected = countParameters(parameter);
  int received = countArguments(argument);
  if (expected != received) {
    semanticError(functionCall->location,
                  "Function '%s' expects %d argument(s), got %d", name,
                  expected, received);
  }

  // SEM#014: walk both lists side by side (same length, checked above)
  int position = 1;
  while (argument != NULL && parameter != NULL) {
    Type argumentType = inferExpressionType(stack, argument->expression);
    Type parameterType = parameter->parameter->type;

    if (!isAssignable(parameterType, argumentType)) {
      semanticError(argument->location,
                    "Argument %d of '%s' ('%s') expects '%s', got '%s'",
                    position, name, parameter->parameter->identifier->name,
                    typeToString(parameterType), typeToString(argumentType));
    }

    argument = argument->next;
    parameter = parameter->next;
    position++;
  }

  symbol->isUsed = 1;
  functionCall->declaration =
      symbol->function; // G7: codegen reaches the parameters
  logSemantic("SEM#012 - Function call: return type",
              typeToString(symbol->type));
  return symbol->type;
}

Symbol *lookupSymbol(SymbolTable *stack, char *name) {
  SymbolTable *currentScope = stack;
  while (currentScope != NULL) {
    Symbol *currentSymbol = currentScope->symbols;
    while (currentSymbol != NULL) {
      if (strcmp(currentSymbol->name, name) == 0) {
        return currentSymbol;
      }
      currentSymbol = currentSymbol->next;
    }

    currentScope = currentScope->next;
  }

  return NULL;
}

const char *typeToString(Type type) {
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

Symbol *insertSymbol(SymbolTable *symbolTable, char *name, SymbolKind kind,
                     Type type, Location *location) {
  Symbol *newSymbol = (Symbol *)malloc(sizeof(Symbol));

  if (newSymbol == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  newSymbol->name = strdup(name);
  newSymbol->kind = kind;
  newSymbol->type = type;
  newSymbol->isUsed = 0;
  newSymbol->function = NULL;

  Location *copiedLocation = malloc(sizeof(Location));
  copiedLocation->fileName = strdup(location->fileName);
  copiedLocation->line = location->line;
  copiedLocation->column = location->column;
  newSymbol->location = copiedLocation;

  // Swap the next symbol to the new symbol in symbolTable
  newSymbol->next = symbolTable->symbols;
  symbolTable->symbols = newSymbol;

  return newSymbol;
}

void pushScope(SymbolTable **stack) {
  // Swap the current scope
  SymbolTable *newScope = createSymbolTable();

  newScope->symbols = NULL;
  newScope->scopeLevel = *stack ? (*stack)->scopeLevel + 1 : 0;
  newScope->next = *stack;
  *stack = newScope;
}

void popScope(SymbolTable **symbolTable) {
  if (*symbolTable == NULL) {
    fprintf(stderr, "Error: No scope to pop\n");
    return;
  }

  SymbolTable *oldScope = *symbolTable;
  *symbolTable = oldScope->next;

  destroySymbolTable(oldScope);
}

void destroySymbolTable(SymbolTable *symbolTable) {
  if (!symbolTable)
    return;
  Symbol *current = symbolTable->symbols;
  Symbol *next;

  while (current != NULL) {
    next = current->next;
    if (current->name)
      free(current->name);
    if (current->location) {
      free(current->location->fileName);
      free(current->location);
    }
    free(current);
    current = next;
  }

  free(symbolTable);
}

void destroySemantic(Semantic *semantic) { free(semantic); }
