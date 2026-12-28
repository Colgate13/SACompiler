#ifndef AST_H
#define AST_H

#include "../../../libs/includes/cJSON.h"
#include "./Parser.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Program *createProgram(Location *location);
Location *createLocation(char *fileName, size_t line, size_t column);
StatementTail *createStatementTail(Location *location, Statement *statement);
Block *createBlock(Location *location, StatementTail *statementTail);
Statement *createStatement_IfStatement(Location *location,
                                       IfStatement *ifStatement);
Statement *createStatement_FunctionDeclarationStatement(Location *location,
                                                        FunctionStatement *fn);
Statement *createStatement_ReturnStatement(Location *location, Return *rn);
Statement *createStatement_BlockStatement(Location *location, Block *block);
Statement *createStatement_CallStatement(Location *location,
                                         FunctionCall *call);
Statement *createStatement_PrintStatement(Location *location,
                                          PrintStatement *ps);
Statement *createStatement_VariableDeclaration(Location *Location,
                                               VariableDeclaration *vd);
Statement *createStatement_Assignment(Location *location,
                                      Assignment *assignment);
VariableDeclaration *createVariableDeclaration(Location *location, Type type,
                                               Identifier *identifier);
Assignment *createAssignment(Location *location, Identifier *identifier,
                             Expression *expression);
PrintStatement *createPrintStatement(Location *location, PrintKind kind,
                                     Expression *expression);
IfStatement *createIfStatement(Location *location, Expression *expression,
                               Statement *statement, Statement *elseStatement);

Parameter *createParameter(Location *location, Type type,
                           Identifier *identifier);
ParameterTail *createParameterTail(Location *location, Parameter *parameter,
                                   ParameterTail *tail);
Expression *createExpression(Location *location,
                             ArithmeticExpression *arithmeticExpression,
                             OperatorRelational *operatorRelational);
FunctionDeclarationStatement *
createFunctionDeclaration(Location *location, Type type, Identifier *identifier,
                          ParameterTail *parameterTail, Block *block);
Return *createReturn(Location *location, Expression *expression);
OperatorRelational *createOperatorRelational(Location *location, char *operator,
                                             ArithmeticExpression *
                                             arithmeticExpression);
ArithmeticExpression *
createArithmeticExpression(Location *location, Term *term,
                           ArithmeticExpressionTail *tail);
ArithmeticExpressionTail *
createArithmeticExpressionTail(Location *location, char *op, Term *term,
                               ArithmeticExpressionTail *tail);
Term *createTerm(Location *location, Factor *factor, TermTail *tail);
Factor *createFactor_Expression(Location *location, Expression *expression);
Factor *createFactor_Number(Location *location, Number *number);
Factor *createFactor_Identifier(Location *location, Identifier *identifier);
Factor *createFactor_String(Location *location, String *string);
Factor *createFactor_UnaryOperator(Location *location, char *unary_operator,
                                   Factor *factor);
Factor *createFactor_FunctionCall(Location *location,
                                  FunctionCall *functionCall);
FunctionCall *createFunctionCall(Location *location, Identifier *identifier,
                                 ArgumentTail *argumentTail);
ArgumentTail *createArgumentTail(Location *location, Expression *expression,
                                 ArgumentTail *next);

TermTail *createTermTail(Location *location, char *op, Factor *factor,
                         TermTail *tail);

String *createString(Location *location, char *value);
Number *createNumber(Location *location, char *value);
Identifier *createIdentifier(Location *location, char *name);
Type getLiteralType(char *searchType);

// type: WHILE_STATEMENT (whileStatement), FOR_STATEMENT (forStatement),
// BREAK_STATEMENT or CONTINUE_STATEMENT (both NULL)
Statement *createStatement_Loop(Location *location, unsigned short int type,
                                WhileStatement *whileStatement,
                                ForStatement *forStatement);
WhileStatement *createWhileStatement(Location *location, Expression *expression,
                                     Statement *body);
ForStatement *createForStatement(Location *location, Assignment *init,
                                 Expression *condition, Assignment *step,
                                 Statement *body);
// `left op right`; location is the start of `left`, operatorLocation the
// operator's
Expression *createExpression_Logical(Location *location,
                                     Location *operatorLocation,
                                     LogicalOperator op, Expression *left,
                                     Expression *right);

#endif
