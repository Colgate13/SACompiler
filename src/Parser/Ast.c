#include "./includes/Ast.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/**
 * @Program
 */
Program *createProgram(Location *location) {
  Program *program = malloc(sizeof(Program));

  if (program == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  program->location = location;
  program->statement_tail = NULL;

  return program;
}

/**
 * @Location
 */
Location *createLocation(char *fileName, size_t line, size_t column) {
  Location *location = malloc(sizeof(Location));

  if (location == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  location->fileName = strdup(fileName);
  location->line = line;
  location->column = column;
  return location;
}

StatementTail *createStatementTail(Location *location, Statement *statement) {
  StatementTail *st = malloc(sizeof(StatementTail));

  if (st == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  st->location = location;
  st->statement = statement;
  st->next = NULL;
  return st;
}

/**
 * @Block
 */
Block *createBlock(Location *location, StatementTail *statementTail) {
  Block *block = malloc(sizeof(Block));

  if (block == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  block->location = location;
  block->statement_tail = statementTail;
  return block;
}

/**
 * @Statement
 */
Statement *createStatement_Assignment(Location *location,
                                      Assignment *assignment) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = ASSIGNMENT_STATEMENT;

  s->assignment = assignment;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;
  return s;
}

/**
 * @Statement
 */
Statement *createStatement_VariableDeclaration(Location *Location,
                                               VariableDeclaration *vd) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = Location;
  s->type = VARIABLE_DECLARATION_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = vd;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;
  return s;
}

/**
 * @Statement
 */
Statement *createStatement_PrintStatement(Location *location,
                                          PrintStatement *ps) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = PRINT_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = ps;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;
  return s;
}

/**
 * @Statement
 */
Statement *createStatement_IfStatement(Location *location, IfStatement *is) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = IF_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = is;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;
  return s;
}

/**
 * @Statement
 */
Statement *createStatement_BlockStatement(Location *location, Block *block) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = BLOCK;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = block;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;
  return s;
}

/**
 * @Statement
 */
Statement *createStatement_FunctionDeclarationStatement(Location *location,
                                                        FunctionStatement *fn) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = FUNCTION_DECLARATION_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = fn;
  s->return_statement = NULL;
  s->function_call = NULL;

  s->next = NULL;

  return s;
}

/**
 * @Statement
 */
Statement *createStatement_ReturnStatement(Location *location, Return *rn) {
  Statement *s = calloc(1, sizeof(Statement));

  if (rn == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = RETURN_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = rn;
  s->function_call = NULL;

  s->next = NULL;

  return s;
}

/**
 * @FunctionDeclaration
 */
FunctionDeclarationStatement *
createFunctionDeclaration(Location *location, Type type, Identifier *identifier,
                          ParameterTail *parameterTail, Block *block) {
  FunctionDeclarationStatement *fn =
      malloc(sizeof(FunctionDeclarationStatement));

  if (fn == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  fn->location = location;

  fn->type = type;
  fn->identifier = identifier;
  fn->parameter_tail = parameterTail;
  fn->block = block;

  return fn;
}

/**
 * @Return
 */
Return *createReturn(Location *location, Expression *expression) {
  Return *rn = malloc(sizeof(Return));

  if (rn == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  rn->location = location;
  rn->expression = expression;
  rn->target_type = TYPE_UNKNOWN;

  return rn;
}

/**
 * @VariableDeclaration
 */
VariableDeclaration *createVariableDeclaration(Location *location, Type type,
                                               Identifier *identifier) {
  VariableDeclaration *vd = malloc(sizeof(VariableDeclaration));

  if (vd == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  vd->location = location;

  vd->type = type;
  vd->identifier = identifier;
  return vd;
}

/**
 * @Assignment
 */
Assignment *createAssignment(Location *location, Identifier *identifier,
                             Expression *expression) {
  Assignment *a = malloc(sizeof(Assignment));

  if (a == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  a->location = location;

  a->identifier = identifier;
  a->expression = expression;
  a->target_type = TYPE_UNKNOWN;
  return a;
}

/**
 * @IfStatement
 */
IfStatement *createIfStatement(Location *location, Expression *expression,
                               Statement *statement, Statement *elseStatement) {
  IfStatement *is = malloc(sizeof(IfStatement));

  if (is == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  is->location = location;
  is->expression = expression;
  is->then_statement = statement;
  is->else_statement = elseStatement;

  return is;
}

/**
 * @PrintStatement
 */
PrintStatement *createPrintStatement(Location *location, PrintKind kind,
                                     Expression *expression) {
  PrintStatement *ps = malloc(sizeof(PrintStatement));

  if (ps == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  ps->location = location;
  ps->kind = kind;
  ps->expression = expression;
  return ps;
}

/**
 * @Parameter
 */
Parameter *createParameter(Location *location, Type type,
                           Identifier *identifier) {
  Parameter *parameter = malloc(sizeof(Parameter));

  if (parameter == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  parameter->location = location;
  parameter->type = type;
  parameter->identifier = identifier;

  return parameter;
}

/**
 * @ParameterTail
 */
ParameterTail *createParameterTail(Location *location, Parameter *parameter,
                                   ParameterTail *tail) {
  ParameterTail *parameterTail = malloc(sizeof(ParameterTail));

  if (parameterTail == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  parameterTail->location = location;
  parameterTail->parameter = parameter;
  parameterTail->next = tail;

  return parameterTail;
}

/**
 * @Expression
 */
Expression *createExpression(Location *location,
                             ArithmeticExpression *arithmeticExpression,
                             OperatorRelational *operatorRelational) {
  Expression *expr = malloc(sizeof(Expression));

  if (expr == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  expr->location = location;
  expr->arithmetic_expression = arithmeticExpression;
  expr->operator_relational = operatorRelational;
  expr->logical = NULL;
  expr->inferred_type = TYPE_UNKNOWN;

  return expr;
}

/**
 * @OperatorRelational
 */
OperatorRelational *createOperatorRelational(Location *location, char *operator,
                                             ArithmeticExpression *
                                             arithmeticExpression) {
  OperatorRelational *or = malloc(sizeof(OperatorRelational));

  if (or == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  or->location = location;
  or->arithmetic_expression = arithmeticExpression;

  if (strcmp(operator, "==") == 0) {
    or->relational_operator = EQUALS;
  } else if (strcmp(operator, "!=") == 0) {
    or->relational_operator = DIFFERENT;
  } else if (strcmp(operator, "<") == 0) {
    or->relational_operator = LESS;
  } else if (strcmp(operator, "<=") == 0) {
    or->relational_operator = LESS_EQUALS;
  } else if (strcmp(operator, ">") == 0) {
    or->relational_operator = GREATER;
  } else if (strcmp(operator, ">=") == 0) {
    or->relational_operator = GREATER_EQUALS;
  } else {
    fprintf(stderr, "Unknown operator: %s\n", operator);
    exit(1);
  }

  return or ;
}

/**
 * @ArithmeticExpression
 */
ArithmeticExpression *
createArithmeticExpression(Location *location, Term *term,
                           ArithmeticExpressionTail *tail) {
  ArithmeticExpression *ae = malloc(sizeof(ArithmeticExpression));

  if (ae == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  ae->location = location;
  ae->term = term;
  ae->arithmetic_expression_tail = tail;
  ae->inferred_type = TYPE_UNKNOWN;
  return ae;
}

/**
 * @ArithmeticExpressionTail
 */
ArithmeticExpressionTail *
createArithmeticExpressionTail(Location *location, char *op, Term *term,
                               ArithmeticExpressionTail *tail) {
  ArithmeticExpressionTail *aeTail = malloc(sizeof(ArithmeticExpressionTail));

  if (aeTail == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  aeTail->location = location;
  aeTail->term = term;
  aeTail->next = tail;
  aeTail->inferred_type = TYPE_UNKNOWN;

  if (strcmp(op, "+") == 0) {
    aeTail->add_operator = ADD;
  } else if (strcmp(op, "-") == 0) {
    aeTail->add_operator = SUB;
  } else {
    fprintf(stderr, "Unknown operator: %s\n", op);
    exit(1);
  }

  return aeTail;
}

/**
 * @Term
 */
Term *createTerm(Location *location, Factor *factor, TermTail *tail) {
  Term *term = malloc(sizeof(Term));

  if (term == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  term->location = location;
  term->factor = factor;
  term->term_tail = tail;
  term->inferred_type = TYPE_UNKNOWN;
  return term;
}

/**
 * @Factor
 */
Factor *createFactor_Expression(Location *location, Expression *expression) {
  Factor *factor = malloc(sizeof(Factor));

  if (factor == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  factor->location = location;
  factor->expression = expression;
  factor->number = NULL;
  factor->identifier = NULL;
  factor->string = NULL;
  factor->unary_operator = NULL;
  factor->factor = NULL;
  factor->function_call = NULL;
  factor->inferred_type = TYPE_UNKNOWN;

  return factor;
}

/**
 * @Factor
 */
Factor *createFactor_Number(Location *location, Number *number) {
  Factor *factor = malloc(sizeof(Factor));

  if (factor == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  factor->location = location;
  factor->expression = NULL;
  factor->number = number;
  factor->identifier = NULL;
  factor->string = NULL;
  factor->unary_operator = NULL;
  factor->factor = NULL;
  factor->function_call = NULL;
  factor->inferred_type = TYPE_UNKNOWN;

  return factor;
}

/**
 * @Factor
 */
Factor *createFactor_Identifier(Location *location, Identifier *identifier) {
  Factor *factor = malloc(sizeof(Factor));

  if (factor == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  factor->location = location;
  factor->expression = NULL;
  factor->number = NULL;
  factor->identifier = identifier;
  factor->string = NULL;
  factor->unary_operator = NULL;
  factor->factor = NULL;
  factor->function_call = NULL;
  factor->inferred_type = TYPE_UNKNOWN;

  return factor;
}

/**
 * @Factor
 */
Factor *createFactor_String(Location *location, String *string) {
  Factor *factor = malloc(sizeof(Factor));

  if (factor == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  factor->location = location;
  factor->expression = NULL;
  factor->number = NULL;
  factor->identifier = NULL;
  factor->string = string;
  factor->unary_operator = NULL;
  factor->factor = NULL;
  factor->function_call = NULL;
  factor->inferred_type = TYPE_UNKNOWN;

  return factor;
}

Factor *createFactor_UnaryOperator(Location *location, char *unary_operator,
                                   Factor *factor) {
  Factor *f = malloc(sizeof(Factor));

  if (f == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  f->location = location;
  f->expression = NULL;
  f->number = NULL;
  f->identifier = NULL;
  f->string = NULL;
  f->unary_operator = strdup(unary_operator);
  f->factor = factor;
  f->function_call = NULL;
  f->inferred_type = TYPE_UNKNOWN;

  return f;
}

/**
 * @Factor (function call)
 */
Factor *createFactor_FunctionCall(Location *location,
                                  FunctionCall *functionCall) {
  Factor *factor = malloc(sizeof(Factor));

  if (factor == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  factor->location = location;
  factor->expression = NULL;
  factor->number = NULL;
  factor->identifier = NULL;
  factor->string = NULL;
  factor->unary_operator = NULL;
  factor->factor = NULL;
  factor->function_call = functionCall;
  factor->inferred_type = TYPE_UNKNOWN;

  return factor;
}

/**
 * @FunctionCall
 */
FunctionCall *createFunctionCall(Location *location, Identifier *identifier,
                                 ArgumentTail *argumentTail) {
  FunctionCall *functionCall = malloc(sizeof(FunctionCall));

  if (functionCall == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  functionCall->location = location;
  functionCall->identifier = identifier;
  functionCall->argument_tail = argumentTail;
  functionCall->declaration = NULL;
  functionCall->builtin = BUILTIN_NONE;

  return functionCall;
}

/**
 * @ArgumentTail
 */
ArgumentTail *createArgumentTail(Location *location, Expression *expression,
                                 ArgumentTail *next) {
  ArgumentTail *argumentTail = malloc(sizeof(ArgumentTail));

  if (argumentTail == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  argumentTail->location = location;
  argumentTail->expression = expression;
  argumentTail->next = next;

  return argumentTail;
}

/**
 * @TermTail
 */
TermTail *createTermTail(Location *location, char *op, Factor *factor,
                         TermTail *tail) {
  TermTail *termTail = malloc(sizeof(TermTail));

  if (termTail == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  termTail->location = location;
  termTail->factor = factor;
  termTail->next = tail;
  termTail->inferred_type = TYPE_UNKNOWN;

  if (strcmp(op, "*") == 0) {
    termTail->mult_operator = MULT;
  } else if (strcmp(op, "/") == 0) {
    termTail->mult_operator = DIV;
  } else if (strcmp(op, "%") == 0) {
    termTail->mult_operator = MOD;
  } else {
    fprintf(stderr, "Unknown operator: %s\n", op);
    exit(1);
  }

  return termTail;
}

/**
 * @String
 */
String *createString(Location *location, char *value) {
  String *str = malloc(sizeof(String));

  if (str == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  str->location = location;

  str->value = strdup(value);
  return str;
}

/**
 * @Number
 */
Number *createNumber(Location *location, char *value) {
  Number *number = malloc(sizeof(Number));

  if (number == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  number->location = location;

  // The lexer only produces [0-9]+ ( "." [0-9]+ )?
  errno = 0;
  if (strchr(value, '.') != NULL) {
    number->type = TYPE_DOUBLE;
    number->double_value = strtod(value, NULL);
    number->out_of_range = !isfinite(number->double_value);
    number->float_value = strtof(value, NULL);
  } else {
    number->type = TYPE_INT;
    number->int_value = strtoull(value, NULL, 10);
    number->out_of_range = errno == ERANGE;
  }

  return number;
}

/**
 * @Identifier
 */
Identifier *createIdentifier(Location *location, char *name) {
  Identifier *identifier = malloc(sizeof(Identifier));

  if (identifier == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  identifier->location = location;

  identifier->name = strdup(name);
  return identifier;
}

/**
 * @Type
 */
Type getLiteralType(char *searchType) {
  if (strcmp(searchType, "int") == 0) {
    return TYPE_INT;
  } else if (strcmp(searchType, "double") == 0) {
    return TYPE_DOUBLE;
  } else if (strcmp(searchType, "string") == 0) {
    return TYPE_STRING;
  } else {
    printf("Type unknow: %s\n", searchType);
    exit(1);
  }
}

/**
 * @Statement  <call_statement> --> <function_call> ";"
 */
Statement *createStatement_CallStatement(Location *location,
                                         FunctionCall *call) {
  Statement *s = calloc(1, sizeof(Statement));

  if (s == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  s->location = location;
  s->type = CALL_STATEMENT;

  s->assignment = NULL;
  s->variable_declaration = NULL;
  s->print_statement = NULL;
  s->if_statement = NULL;
  s->block = NULL;
  s->function_declaration = NULL;
  s->return_statement = NULL;
  s->function_call = call;

  s->next = NULL;

  return s;
}

static void *allocateNode(size_t size) {
  void *node = calloc(1, size);
  if (node == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }
  return node;
}

/**
 * @Statement  while / for / break / continue
 */
Statement *createStatement_Loop(Location *location, unsigned short int type,
                                WhileStatement *whileStatement,
                                ForStatement *forStatement) {
  Statement *s = allocateNode(sizeof(Statement));
  s->location = location;
  s->type = type;
  s->while_statement = whileStatement;
  s->for_statement = forStatement;
  return s;
}

/**
 * @WhileStatement
 */
WhileStatement *createWhileStatement(Location *location, Expression *expression,
                                     Statement *body) {
  WhileStatement *ws = allocateNode(sizeof(WhileStatement));
  ws->location = location;
  ws->expression = expression;
  ws->body = body;
  return ws;
}

/**
 * @ForStatement
 */
ForStatement *createForStatement(Location *location, Assignment *init,
                                 Expression *condition, Assignment *step,
                                 Statement *body) {
  ForStatement *fs = allocateNode(sizeof(ForStatement));
  fs->location = location;
  fs->init = init;
  fs->condition = condition;
  fs->step = step;
  fs->body = body;
  return fs;
}

/**
 * @LogicalExpression: an Expression whose value is `left op right`
 */
Expression *createExpression_Logical(Location *location,
                                     Location *operatorLocation,
                                     LogicalOperator op, Expression *left,
                                     Expression *right) {
  LogicalExpression *logical = allocateNode(sizeof(LogicalExpression));
  logical->logical_operator = op;
  logical->left = left;
  logical->right = right;
  logical->location = operatorLocation;

  Expression *expr = allocateNode(sizeof(Expression));
  expr->location = location;
  expr->logical = logical;
  expr->inferred_type = TYPE_UNKNOWN;
  return expr;
}
