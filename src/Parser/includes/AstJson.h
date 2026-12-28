#ifndef AST_JSON_H
#define AST_JSON_H

#include "../../../libs/includes/cJSON.h"
#include "./Parser.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// AST to JSON conversion functions
cJSON *AstConsumerTerm(Term *term);
cJSON *AstConsumerIdentifier(Identifier *identifier);
cJSON *AstConsumerExpression(Expression *expr);
cJSON *AstConsumerArithmeticExpression(ArithmeticExpression *ae);
cJSON *AstConsumerOperatorRelational(OperatorRelational * or);
cJSON *AstConsumerFactor(Factor *factor);
cJSON *AstConsumerFunctionCall(FunctionCall *fc);
cJSON *AstConsumerArgumentTail(ArgumentTail *at);
cJSON *AstConsumerTermTail(TermTail *tt);
cJSON *AstConsumerArithmeticExpressionTail(ArithmeticExpressionTail *aet);
cJSON *AstConsumerParameter(Parameter *param);
cJSON *AstConsumerParameterTail(ParameterTail *pt);
cJSON *AstConsumerPrintStatement(PrintStatement *ps);
cJSON *AstConsumerVariableDeclarationStatement(VariableDeclaration *vd);
cJSON *AstConsumerAssignmentStatement(Assignment *ag);
cJSON *AstConsumerIfStatement(IfStatement *is);
cJSON *AstConsumerReturnStatement(Return *rn);
cJSON *AstConsumerWhileStatement(WhileStatement *ws);
cJSON *AstConsumerForStatement(ForStatement *fs);
cJSON *AstConsumeFunctionDeclarationStatement(FunctionDeclarationStatement *fn);
cJSON *AstConsumerBlock(Block *block);
cJSON *AstConsumerStatement(Statement *st);
// Writes the AST (typed when the semantic analysis ran) as JSON
void AstJsonWrite(Program program, FILE *out);
void AstJsonConsumer(Program program, char *fileOutputAst);

#endif // AST_JSON_H
