#include "./includes/AstJson.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

// Types filled in by the semantic analysis (G7); "unknown" if it did not run
static void addType(cJSON *object, const char *key, Type type) {
  cJSON_AddItemToObject(object, key, cJSON_CreateString(typeName(type)));
}

cJSON *checkLocation(Location *Location) {
  if (Location == NULL) {
    printf("Location without Location\n");
    exit(1);
  }

  if (Location->fileName == NULL) {
    printf("Location without fileName\n");
    exit(1);
  }

  // if (Location->line == NULL)
  // {
  //   printf("Location without line\n");
  //   exit(1);
  // }

  if (Location->column == 0) {
    printf("Location without column\n");
    exit(1);
  }

  cJSON *jsonLocation = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonLocation, "FileName",
                        cJSON_CreateString(Location->fileName));
  // Location.line counts from 0 (like the lexer); the JSON counts from 1, like
  // the diagnostics and --dump=tokens
  cJSON_AddItemToObject(jsonLocation, "line",
                        cJSON_CreateNumber((double)Location->line + 1));
  cJSON_AddItemToObject(jsonLocation, "column",
                        cJSON_CreateNumber(Location->column));

  return jsonLocation;
}

cJSON *AstConsumerFactor(Factor *factor) {
  if (factor == NULL) {
    printf("Factor without factor\n");
    exit(1);
  }

  cJSON *jsonFactor = cJSON_CreateObject();

  if (factor->expression != NULL) {
    cJSON_AddItemToObject(jsonFactor, "Expression",
                          AstConsumerExpression(factor->expression));
  } else if (factor->number != NULL) {
    if (factor->number->type == TYPE_INT)
      cJSON_AddItemToObject(jsonFactor, "Number",
                            cJSON_CreateNumber(factor->number->int_value));
    else if (factor->number->type == TYPE_DOUBLE)
      cJSON_AddItemToObject(jsonFactor, "Number",
                            cJSON_CreateNumber(factor->number->double_value));
    else {
      printf("Factor with number of unknown type\n");
      exit(1);
    }
  } else if (factor->identifier != NULL) {
    cJSON_AddItemToObject(jsonFactor, "Identifier",
                          AstConsumerIdentifier(factor->identifier));
  } else if (factor->string != NULL) {
    cJSON_AddItemToObject(jsonFactor, "String",
                          cJSON_CreateString(factor->string->value));
  } else if (factor->unary_operator != NULL && factor->factor != NULL) {
    cJSON_AddItemToObject(jsonFactor, "UnaryOperator",
                          cJSON_CreateString(factor->unary_operator));
    cJSON_AddItemToObject(jsonFactor, "Factor",
                          AstConsumerFactor(factor->factor));
  } else if (factor->function_call != NULL) {
    cJSON_AddItemToObject(jsonFactor, "FunctionCall",
                          AstConsumerFunctionCall(factor->function_call));
  } else {
    printf("Factor without factor\n");
    exit(1);
  }

  addType(jsonFactor, "InferredType", factor->inferred_type);
  cJSON_AddItemToObject(jsonFactor, "Location",
                        checkLocation(factor->location));

  return jsonFactor;
}

cJSON *AstConsumerArgumentTail(ArgumentTail *at) {
  if (at == NULL) {
    printf("ArgumentTail without argument_tail\n");
    exit(1);
  }

  cJSON *jsonAt = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonAt, "Expression",
                        AstConsumerExpression(at->expression));
  if (at->next != NULL) {
    cJSON_AddItemToObject(jsonAt, "ArgumentTail",
                          AstConsumerArgumentTail(at->next));
  }
  cJSON_AddItemToObject(jsonAt, "Location", checkLocation(at->location));

  return jsonAt;
}

// Return type of a builtin function (the table lives in Semantic.c)
static Type builtinReturnType(BuiltinFunction builtin) {
  switch (builtin) {
  case BUILTIN_READ_INT:
  case BUILTIN_LEN:
  case BUILTIN_CHAR_AT:
    return TYPE_INT;
  case BUILTIN_SQRT:
    return TYPE_DOUBLE;
  case BUILTIN_READ_ALL:
  case BUILTIN_FMT_FIXED:
  case BUILTIN_SUBSTR:
  case BUILTIN_CHR:
    return TYPE_STRING;
  case BUILTIN_EXIT:
  case BUILTIN_NONE:
  default:
    return TYPE_VOID;
  }
}

cJSON *AstConsumerFunctionCall(FunctionCall *fc) {
  if (fc == NULL) {
    printf("FunctionCall without function_call\n");
    exit(1);
  }

  cJSON *jsonFc = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonFc, "Identifier",
                        AstConsumerIdentifier(fc->identifier));
  if (fc->argument_tail != NULL) {
    cJSON_AddItemToObject(jsonFc, "ArgumentTail",
                          AstConsumerArgumentTail(fc->argument_tail));
  }
  if (fc->declaration != NULL) {
    addType(jsonFc, "ReturnType", fc->declaration->type);
  } else if (fc->builtin != BUILTIN_NONE) {
    cJSON_AddBoolToObject(jsonFc, "Builtin", 1);
    addType(jsonFc, "ReturnType", builtinReturnType(fc->builtin));
  }
  cJSON_AddItemToObject(jsonFc, "Location", checkLocation(fc->location));

  return jsonFc;
}

cJSON *AstConsumerTermTail(TermTail *tt) {
  if (tt == NULL) {
    printf("TermTail without term_tail\n");
    exit(1);
  }

  cJSON *jsonTt = cJSON_CreateObject();

  if (tt->factor == NULL) {
    printf("TermTail without factor\n");
    exit(1);
  }

  cJSON_AddItemToObject(jsonTt, "MultOperator",
                        cJSON_CreateNumber(tt->mult_operator));
  cJSON_AddItemToObject(jsonTt, "Factor", AstConsumerFactor(tt->factor));
  if (tt->next != NULL) {
    cJSON_AddItemToObject(jsonTt, "TermTail", AstConsumerTermTail(tt->next));
  }

  addType(jsonTt, "InferredType", tt->inferred_type);
  cJSON_AddItemToObject(jsonTt, "Location", checkLocation(tt->location));

  return jsonTt;
}

cJSON *AstConsumerTerm(Term *term) {
  if (term == NULL) {
    printf("Term without term\n");
    exit(1);
  }

  cJSON *jsonTerm = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonTerm, "Factor", AstConsumerFactor(term->factor));
  if (term->term_tail != NULL)
    cJSON_AddItemToObject(jsonTerm, "TermTail",
                          AstConsumerTermTail(term->term_tail));
  addType(jsonTerm, "InferredType", term->inferred_type);
  cJSON_AddItemToObject(jsonTerm, "Location", checkLocation(term->location));

  return jsonTerm;
}

cJSON *AstConsumerIdentifier(Identifier *identifier) {
  if (identifier == NULL) {
    printf("Identifier without identifier\n");
    exit(1);
  }

  cJSON *jsonIdentifier = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonIdentifier, "Name",
                        cJSON_CreateString(identifier->name));
  cJSON_AddItemToObject(jsonIdentifier, "Location",
                        checkLocation(identifier->location));

  return jsonIdentifier;
}

cJSON *AstConsumerArithmeticExpressionTail(ArithmeticExpressionTail *aet) {
  if (aet == NULL) {
    printf("ArithmeticExpressionTail without arithmetic_expression_tail\n");
    exit(1);
  }

  cJSON *jsonAet = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonAet, "AddOperator",
                        cJSON_CreateNumber(aet->add_operator));
  cJSON_AddItemToObject(jsonAet, "Term", AstConsumerTerm(aet->term));
  if (aet->next != NULL)
    cJSON_AddItemToObject(jsonAet, "ArithmeticExpressionTail",
                          AstConsumerArithmeticExpressionTail(aet->next));
  addType(jsonAet, "InferredType", aet->inferred_type);
  cJSON_AddItemToObject(jsonAet, "Location", checkLocation(aet->location));

  return jsonAet;
}

cJSON *AstConsumerArithmeticExpression(ArithmeticExpression *ae) {
  if (ae == NULL) {
    printf("ArithmeticExpression without arithmetic_expression\n");
    exit(1);
  }

  cJSON *jsonAe = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonAe, "Term", AstConsumerTerm(ae->term));

  if (ae->arithmetic_expression_tail != NULL) {
    cJSON_AddItemToObject(
        jsonAe, "ArithmeticExpressionTail",
        AstConsumerArithmeticExpressionTail(ae->arithmetic_expression_tail));
  }

  addType(jsonAe, "InferredType", ae->inferred_type);
  cJSON_AddItemToObject(jsonAe, "Location", checkLocation(ae->location));

  return jsonAe;
}

cJSON *AstConsumerOperatorRelational(OperatorRelational * or) {
  if (or == NULL) {
    printf("OperatorRelational without operator_relational\n");
    exit(1);
  }

  cJSON *jsonOr = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonOr, "Operator",
                        cJSON_CreateNumber(or->relational_operator));
  cJSON_AddItemToObject(
      jsonOr, "ArithmeticExpression",
      AstConsumerArithmeticExpression(or->arithmetic_expression));
  cJSON_AddItemToObject(jsonOr, "Location", checkLocation(or->location));

  return jsonOr;
}

cJSON *AstConsumerExpression(Expression *expr) {
  if (expr == NULL) {
    printf("Expression without expression\n");
    exit(1);
  }

  cJSON *jsonExpr = cJSON_CreateObject();
  if (expr->logical != NULL) {
    LogicalExpression *logical = expr->logical;
    cJSON *jsonLogical = cJSON_CreateObject();
    cJSON_AddItemToObject(
        jsonLogical, "Operator",
        cJSON_CreateString(logical->logical_operator == LOGICAL_AND ? "&&"
                                                                    : "||"));
    cJSON_AddItemToObject(jsonLogical, "Left",
                          AstConsumerExpression(logical->left));
    cJSON_AddItemToObject(jsonLogical, "Right",
                          AstConsumerExpression(logical->right));
    cJSON_AddItemToObject(jsonLogical, "Location",
                          checkLocation(logical->location));
    cJSON_AddItemToObject(jsonExpr, "LogicalExpression", jsonLogical);
    addType(jsonExpr, "InferredType", expr->inferred_type);
    cJSON_AddItemToObject(jsonExpr, "Location", checkLocation(expr->location));
    return jsonExpr;
  }
  cJSON_AddItemToObject(
      jsonExpr, "ArithmeticExpression",
      AstConsumerArithmeticExpression(expr->arithmetic_expression));
  if (expr->operator_relational != NULL)
    cJSON_AddItemToObject(
        jsonExpr, "OperatorRelational",
        AstConsumerOperatorRelational(expr->operator_relational));
  addType(jsonExpr, "InferredType", expr->inferred_type);
  cJSON_AddItemToObject(jsonExpr, "Location", checkLocation(expr->location));

  return jsonExpr;
}

cJSON *AstConsumerPrintStatement(PrintStatement *ps) {
  if (ps == NULL) {
    printf("PrintStatement without print_statement2\n");
    exit(1);
  }

  cJSON *jsonPs = cJSON_CreateObject();
  cJSON_AddStringToObject(jsonPs, "Keyword",
                          ps->kind == PRINT_KIND_WRITE    ? "write"
                          : ps->kind == PRINT_KIND_EPRINT ? "eprint"
                                                          : "print");
  cJSON_AddItemToObject(jsonPs, "Expression",
                        AstConsumerExpression(ps->expression));
  cJSON_AddItemToObject(jsonPs, "Location", checkLocation(ps->location));

  return jsonPs;
}

cJSON *AstConsumerVariableDeclarationStatement(VariableDeclaration *vd) {
  if (vd == NULL) {
    printf("VariableDeclarationStatement without variable_declaration\n");
    exit(1);
  }

  cJSON *jsonVd = cJSON_CreateObject();
  cJSON_AddNumberToObject(jsonVd, "Type", vd->type);
  cJSON_AddItemToObject(jsonVd, "Identifier",
                        AstConsumerIdentifier(vd->identifier));
  cJSON_AddItemToObject(jsonVd, "Location", checkLocation(vd->location));

  return jsonVd;
}

cJSON *AstConsumerAssignmentStatement(Assignment *ag) {
  if (ag == NULL) {
    printf("AssignmentStatement without assignment\n");
    exit(1);
  }

  cJSON *jsonAg = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonAg, "Identifier",
                        AstConsumerIdentifier(ag->identifier));
  cJSON_AddItemToObject(jsonAg, "Expression",
                        AstConsumerExpression(ag->expression));
  addType(jsonAg, "TargetType", ag->target_type);
  cJSON_AddItemToObject(jsonAg, "Location", checkLocation(ag->location));

  return jsonAg;
}

cJSON *AstConsumerIfStatement(IfStatement *is) {
  if (is == NULL) {
    printf("IfStatement without if_statement\n");
    exit(1);
  }

  cJSON *jsonIs = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonIs, "Expression",
                        AstConsumerExpression(is->expression));
  cJSON_AddItemToObject(jsonIs, "ThenStatement",
                        AstConsumerStatement(is->then_statement));
  cJSON_AddItemToObject(jsonIs, "ElseStatement",
                        AstConsumerStatement(is->else_statement));
  cJSON_AddItemToObject(jsonIs, "Location", checkLocation(is->location));

  return jsonIs;
}

cJSON *AstConsumerReturnStatement(Return *rn) {
  if (rn == NULL) {
    printf("AstConsumerReturnStatement without return\n");
    exit(1);
  }

  cJSON *jsonRn = cJSON_CreateObject();
  if (rn->expression != NULL) {
    cJSON_AddItemToObject(jsonRn, "Expression",
                          AstConsumerExpression(rn->expression));
  }
  addType(jsonRn, "TargetType", rn->target_type);
  cJSON_AddItemToObject(jsonRn, "Location", checkLocation(rn->location));

  return jsonRn;
}

static cJSON *AstConsumerAssignmentOrNull(Assignment *ag) {
  return ag != NULL ? AstConsumerAssignmentStatement(ag) : cJSON_CreateNull();
}

cJSON *AstConsumerWhileStatement(WhileStatement *ws) {
  cJSON *jsonWs = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonWs, "Expression",
                        AstConsumerExpression(ws->expression));
  cJSON_AddItemToObject(jsonWs, "Body", AstConsumerStatement(ws->body));
  cJSON_AddItemToObject(jsonWs, "Location", checkLocation(ws->location));
  return jsonWs;
}

// A missing part is null (a for without a condition loops until a break)
cJSON *AstConsumerForStatement(ForStatement *fs) {
  cJSON *jsonFs = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonFs, "Init", AstConsumerAssignmentOrNull(fs->init));
  cJSON_AddItemToObject(jsonFs, "Condition",
                        fs->condition != NULL
                            ? AstConsumerExpression(fs->condition)
                            : cJSON_CreateNull());
  cJSON_AddItemToObject(jsonFs, "Step", AstConsumerAssignmentOrNull(fs->step));
  cJSON_AddItemToObject(jsonFs, "Body", AstConsumerStatement(fs->body));
  cJSON_AddItemToObject(jsonFs, "Location", checkLocation(fs->location));
  return jsonFs;
}

cJSON *
AstConsumeFunctionDeclarationStatement(FunctionDeclarationStatement *fn) {
  if (fn == NULL) {
    printf("AstConsumeFunctionDeclarationStatement without function\n");
    exit(1);
  }

  cJSON *jsonFn = cJSON_CreateObject();
  cJSON_AddNumberToObject(jsonFn, "Type", fn->type);
  cJSON_AddItemToObject(jsonFn, "Identifier",
                        AstConsumerIdentifier(fn->identifier));

  if (fn->parameter_tail != NULL) {
    cJSON_AddItemToObject(jsonFn, "ParameterTail",
                          AstConsumerParameterTail(fn->parameter_tail));
  }

  cJSON_AddItemToObject(jsonFn, "Block", AstConsumerBlock(fn->block));
  cJSON_AddItemToObject(jsonFn, "Location", checkLocation(fn->location));

  return jsonFn;
}

cJSON *AstConsumerStatement(Statement *st) {
  if (st == NULL) {
    return NULL;
  }

  cJSON *jsonSt = cJSON_CreateObject();

  switch (st->type) {
  case PRINT_STATEMENT:
    if (st->print_statement == NULL) {
      printf("PrintStatement without print_statement3\n");
      exit(1);
    }

    cJSON *jsonPrintStatement = AstConsumerPrintStatement(st->print_statement);
    cJSON_AddItemToObject(jsonSt, "PrintStatement", jsonPrintStatement);
    break;

  case VARIABLE_DECLARATION_STATEMENT:
    if (st->variable_declaration == NULL) {
      printf("VariableDeclarationStatement without variable_declaration\n");
      exit(1);
    }

    cJSON *jsonVariableDeclaration =
        AstConsumerVariableDeclarationStatement(st->variable_declaration);
    cJSON_AddItemToObject(jsonSt, "VariableDeclaration",
                          jsonVariableDeclaration);
    break;

  case ASSIGNMENT_STATEMENT:
    if (st->assignment == NULL) {
      printf("AssignmentStatement without assignment\n");
      exit(1);
    }

    cJSON *jsonAssignment = AstConsumerAssignmentStatement(st->assignment);
    cJSON_AddItemToObject(jsonSt, "Assignment", jsonAssignment);
    break;

  case IF_STATEMENT:
    if (st->if_statement == NULL) {
      printf("IfStatement without if_statement\n");
      exit(1);
    }

    cJSON *jsonIfStatement = AstConsumerIfStatement(st->if_statement);
    cJSON_AddItemToObject(jsonSt, "IfStatement", jsonIfStatement);
    break;
  case BLOCK:
    if (st->block == NULL) {
      printf("BlockStatement without block\n");
      exit(1);
    }

    cJSON *jsonBlock = AstConsumerBlock(st->block);
    cJSON_AddItemToObject(jsonSt, "Block", jsonBlock);
    break;
  case FUNCTION_DECLARATION_STATEMENT:
    if (st->function_declaration == NULL) {
      printf("FunctionDeclarationStatement without function_declaration\n");
      exit(1);
    }

    cJSON *jsonFunctionDeclaration =
        AstConsumeFunctionDeclarationStatement(st->function_declaration);
    cJSON_AddItemToObject(jsonSt, "FunctionDeclarationStatement",
                          jsonFunctionDeclaration);
    break;
  case RETURN_STATEMENT:
    if (st->return_statement == NULL) {
      printf("ReturnStatement without return_statement\n");
      exit(1);
    }

    cJSON *jsonReturnStatement =
        AstConsumerReturnStatement(st->return_statement);
    cJSON_AddItemToObject(jsonSt, "ReturnStatement", jsonReturnStatement);
    break;
  case CALL_STATEMENT:
    cJSON_AddItemToObject(jsonSt, "CallStatement",
                          AstConsumerFunctionCall(st->function_call));
    break;
  case WHILE_STATEMENT:
    cJSON_AddItemToObject(jsonSt, "WhileStatement",
                          AstConsumerWhileStatement(st->while_statement));
    break;
  case FOR_STATEMENT:
    cJSON_AddItemToObject(jsonSt, "ForStatement",
                          AstConsumerForStatement(st->for_statement));
    break;
  case BREAK_STATEMENT:
  case CONTINUE_STATEMENT: {
    cJSON *jump = cJSON_CreateObject();
    cJSON_AddItemToObject(jump, "Location", checkLocation(st->location));
    cJSON_AddItemToObject(jsonSt,
                          st->type == BREAK_STATEMENT ? "BreakStatement"
                                                      : "ContinueStatement",
                          jump);
    break;
  }
  default:
    printf("Statement type unknow: %d\n", st->type);
    exit(1);
    break;
  }

  cJSON_AddItemToObject(jsonSt, "Location", checkLocation(st->location));

  return jsonSt;
}

cJSON *AstConsumerStatementTail(StatementTail *st) {
  if (st == NULL) {
    printf("StatementTail without statement_tail\n");
    exit(1);
  }

  cJSON *jsonStatement = AstConsumerStatement(st->statement);

  if (jsonStatement == NULL) {
    return NULL;
  }

  cJSON *jsonSt = cJSON_CreateObject();

  cJSON_AddItemToObject(jsonSt, "Statement", jsonStatement);
  if (st->next != NULL && st->next->statement != NULL) {
    cJSON_AddItemToObject(jsonSt, "StatementTail",
                          AstConsumerStatementTail(st->next));
  }

  cJSON_AddItemToObject(jsonSt, "Location", checkLocation(st->location));

  return jsonSt;
}

cJSON *AstConsumerParameter(Parameter *param) {
  if (param == NULL) {
    printf("Parameter without parameter\n");
    exit(1);
  }

  cJSON *jsonParam = cJSON_CreateObject();
  cJSON_AddNumberToObject(jsonParam, "Type", param->type);
  cJSON_AddItemToObject(jsonParam, "Identifier",
                        AstConsumerIdentifier(param->identifier));
  cJSON_AddItemToObject(jsonParam, "Location", checkLocation(param->location));

  return jsonParam;
}

cJSON *AstConsumerParameterTail(ParameterTail *pt) {
  if (pt == NULL) {
    printf("ParameterTail without parameter_tail\n");
    exit(1);
  }

  cJSON *jsonPt = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonPt, "Parameter",
                        AstConsumerParameter(pt->parameter));
  if (pt->next != NULL) {
    cJSON_AddItemToObject(jsonPt, "ParameterTail",
                          AstConsumerParameterTail(pt->next));
  }

  cJSON_AddItemToObject(jsonPt, "Location", checkLocation(pt->location));

  return jsonPt;
}

cJSON *AstConsumerBlock(Block *block) {
  if (block == NULL) {
    printf("Block without block\n");
    exit(1);
  }

  cJSON *jsonBlock = cJSON_CreateObject();
  cJSON_AddItemToObject(jsonBlock, "StatementTail",
                        AstConsumerStatementTail(block->statement_tail));
  cJSON_AddItemToObject(jsonBlock, "Location", checkLocation(block->location));

  return jsonBlock;
}

static cJSON *programToJson(Program program) {
  cJSON *jsonProgram = cJSON_CreateObject();
  cJSON *jsonStatementTail = AstConsumerStatementTail(program.statement_tail);

  // An empty program (empty file or only comments) has no statements
  if (jsonStatementTail != NULL) {
    cJSON_AddItemToObject(jsonProgram, "StatementTail", jsonStatementTail);
  }
  cJSON *jsonLocation = checkLocation(program.location);
  cJSON_AddItemToObject(jsonProgram, "Location", jsonLocation);
  return jsonProgram;
}

void AstJsonWrite(Program program, FILE *out) {
  cJSON *jsonProgram = programToJson(program);
  char *text = cJSON_Print(jsonProgram);
  fprintf(out, "%s\n", text);
  cJSON_free(text);
  cJSON_Delete(jsonProgram);
}

void AstJsonConsumer(Program program, char *fileOutputAst) {
  FILE *file = fopen(fileOutputAst, "w");
  if (file == NULL) {
    fprintf(stderr, "<SACompiler> Error: cannot open '%s' for writing\n",
            fileOutputAst);
    exit(1);
  }
  errno = 0;
  AstJsonWrite(program, file);
  int failed = fflush(file) != 0 || ferror(file);
  int savedErrno = errno;
  if (fclose(file) != 0 && !failed) {
    failed = 1;
    savedErrno = errno;
  }
  if (failed) {
    fprintf(stderr, "<SACompiler> Error: cannot write '%s': %s\n",
            fileOutputAst,
            savedErrno != 0 ? strerror(savedErrno) : "write error");
    exit(1);
  }
  if (LOGS == 1) {
    printf("File output: %s\n", fileOutputAst);
  }
}
