#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "../Lexical/includes/lexicalAnalyzer.h"

#include "../Error/includes/Error.h"
#include "./includes/Ast.h"
#include "./includes/Parser.h"
#include "./includes/Utils.h"

const char *keywords[] = {
  "program",
  "end",
  "var",
  "print",
  "if",
  "int",
  "double",
  "string",
  "else",
  "fn",
  "return"
};

Parser *createParser(LexicalAnalyzer *lexicalAnalyzer) {
  Parser *parser = (Parser *)malloc(sizeof(Parser));

  if (parser == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  parser->lexicalAnalyzer = lexicalAnalyzer;
  parser->ast = (Ast *)malloc(sizeof(Ast));
  parser->hasSavedToken = 0;

  if (parser->ast == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  return parser;
}

void destroyParser(Parser *parser) {
  free(parser->ast);
  free(parser);
}

void controlNextToken(Parser *parser) {
  // Check if there is a saved token. Restore it if exists. **LOOKAHEAD**
  if (parser->hasSavedToken) {
    parser->token = parser->savedToken;
    parser->hasSavedToken = 0;
    return;
  }

  parser->token = nextToken(parser->lexicalAnalyzer);

  if (checkToken(parser, "TOKEN_TYPE_END_LINE") == 0)
    parser->token = nextToken(parser->lexicalAnalyzer);
}

void lookaheadNextToken(Parser *parser) {
  if (parser->hasSavedToken) {
    throwParserError(
        1, "Lookahead error: cannot perform lookahead because there is an unconsumed saved token.\n", parser->lexicalAnalyzer->lineCount,
        parser->lexicalAnalyzer->positionCount, parser->lexicalAnalyzer->line);
    exit(1);
  }

  parser->token = nextToken(parser->lexicalAnalyzer);

  if (checkToken(parser, "TOKEN_TYPE_END_LINE") == 0)
    parser->token = nextToken(parser->lexicalAnalyzer);

  parser->savedToken = parser->token;
  parser->hasSavedToken = 1;
}

void lookaheadClear(Parser *parser) {
  parser->hasSavedToken = 0;
}

void controlNextTokenToIgnoreEndLine(Parser *parser) {
  unsigned int currentLine = parser->lexicalAnalyzer->lineCount;

  while (currentLine == parser->lexicalAnalyzer->lineCount)
  {
    parser->token = nextToken(parser->lexicalAnalyzer);
  };
}

void controlNextTokenToIgnoreToNextMatch(Parser *parser, char *match) {
  while (strcmp(parser->token.value, match) != 0)
  {
    parser->token = nextToken(parser->lexicalAnalyzer);
  };
}

/**
 * @details Implements <program>
 *
 * Rules -> Terminals initialize with lowercase
 *       -> Non-terminals initialize with uppercase
 */
void ParserProgram(Parser *parser) {
  parser->ast->program = createProgram(createLocation(parser->lexicalAnalyzer->filePath, 1, 1));

  /**
   * @note Using LookHead to get the first token without consuming it. I can found other easy ways to do it.
   */
  // parser->token = nextToken(parser->lexicalAnalyzer);
  lookaheadNextToken(parser);
  logToken(parser);
  parser->ast->program->statement_tail = ParserStatementTail(parser);
}

/**
 * @details Implements <statement_tail>
 */
StatementTail *ParserStatementTail(Parser *parser) {
  StatementTail *statementTail =
      createStatementTail(cl(parser), ParserStatement(parser, 0));

  if (statementTail->statement == NULL) {
    return statementTail;
  } else {
    statementTail->next = ParserStatementTail(parser);
    return statementTail;
  }
}

/**
 * @details Implements <block>
 */
Block *ParserBlock(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_LEFT_BRACES") == 0) {
    StatementTail *statementTail = ParserStatementTail(parser);

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_BRACES") == 0) {
      return createBlock(cl(parser), statementTail);
    } else {
      throwParserError(1, "Expected }\n", parser->lexicalAnalyzer->lineCount,
                       parser->lexicalAnalyzer->positionCount,
                       parser->lexicalAnalyzer->line);
      exit(1);
    }
  } else {
    throwParserError(1, "Expected {\n", parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }
}

/**
 * @details Implements <statement>
 */
Statement *ParserStatement(Parser *parser, unsigned int notNextToken) {
  if (!notNextToken) {
    controlNextToken(parser);
    logToken(parser);
  }

  // Exit condition for <statement_tail> if the token is "end"
  if ((parser->token.value && strcmp(parser->token.value, keywords[END]) == 0) || checkToken(parser, "TOKEN_TYPE_END") == 0) {
    return NULL;
  }

  // Exit condition for <statement_tail> if the token is "}"
  if (checkToken(parser, "TOKEN_TYPE_RIGHT_BRACES") == 0) {
    return NULL;
  }

  if (strcmp(parser->token.value, keywords[FN]) == 0) {
    return createStatement_FunctionDeclarationStatement(cl(parser), ParserFunctionDeclarationStatement(parser));
  }

  if (strcmp(parser->token.value, keywords[IF]) == 0) {
    return createStatement_IfStatement(cl(parser), ParserIfStatement(parser));
  }

  else if (strcmp(parser->token.value, keywords[PRINT]) == 0) {
    return createStatement_PrintStatement(cl(parser), ParserPrintStatement(parser));
  }

  else if (strcmp(parser->token.value, keywords[VAR]) == 0) {
    return createStatement_VariableDeclaration(cl(parser), ParserVariableDeclaration(parser));
  }

  else if (strcmp(parser->token.value, keywords[RETURN]) == 0) {
    return createStatement_ReturnStatement(cl(parser), ParserReturnStatement(parser));
  }

  else if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    return createStatement_Assignment(cl(parser), ParserAssignment(parser));
  }

  else if (checkToken(parser, "TOKEN_TYPE_LEFT_BRACES") == 0) {
    return createStatement_BlockStatement(cl(parser), ParserBlock(parser));
  }

  else if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 && strcmp(parser->token.value, "//") == 0) {
    // Skip comment
    controlNextTokenToIgnoreEndLine(parser);
    logToken(parser);
    return ParserStatement(parser, 1);
  } if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 && strcmp(parser->token.value, "/*") == 0) {
    // Skip comment
    controlNextTokenToIgnoreToNextMatch(parser, "*/");
    logToken(parser);
    return ParserStatement(parser, 0);
  }
  else {
    throwParserError(
        1, "Expected print_statement , variable_declaration or assignment\n",
        parser->lexicalAnalyzer->lineCount,
        parser->lexicalAnalyzer->positionCount, parser->lexicalAnalyzer->line);
    exit(1);
  }
}

/**
 * @details Implements <print_statement>
 */
PrintStatement *ParserPrintStatement(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {

    PrintStatement *printStatement =
        createPrintStatement(cl(parser), ParserExpression(parser));

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);
      return printStatement;
    } else {
      throwParserError(1, "Expected )\n", parser->lexicalAnalyzer->lineCount,
                       parser->lexicalAnalyzer->positionCount,
                       parser->lexicalAnalyzer->line);
      exit(1);
    }
  } else {
    throwParserError(
        1, "Expected identifier\n", parser->lexicalAnalyzer->lineCount,
        parser->lexicalAnalyzer->positionCount, parser->lexicalAnalyzer->line);
    exit(1);
  }
}

/**
 * @details Implements <variable_declaration>
 */
VariableDeclaration *ParserVariableDeclaration(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  unsigned short int type;
  if (strcmp(parser->token.value, keywords[INT]) == 0) {
    type = TYPE_INT;
  } else if (strcmp(parser->token.value, keywords[DOUBLE]) == 0) {
    type = TYPE_DOUBLE;
  } else if (strcmp(parser->token.value, keywords[STRING]) == 0) {
    type = TYPE_STRING;
  } else {
    throwParserError(1, "Expected type\n", parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }

  controlNextToken(parser);
  logToken(parser);

  Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

  VariableDeclaration *variableDeclaration =
      createVariableDeclaration(cl(parser), type, identifier);

  controlNextToken(parser);
  logToken(parser);

  return variableDeclaration;
}

/**
 * @details Implements <assignment>
 */
Assignment *ParserAssignment(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

    controlNextToken(parser);
    logToken(parser);

    if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
        strcmp(parser->token.value, "=") == 0) {
      Expression *expr = ParserExpression(parser);

      return createAssignment(cl(parser), identifier, expr);
    }
  }

  throwParserError(
      1, "Expected TOKEN_TYPE_IDENTIFIER\n", parser->lexicalAnalyzer->lineCount,
      parser->lexicalAnalyzer->positionCount, parser->lexicalAnalyzer->line);
  exit(1);
}

/**
 * @details Implements <if_statement>
 */
IfStatement *ParserIfStatement(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
    Expression *expr = ParserExpression(parser);

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);

      Statement *statement = ParserStatement(parser, 1);

      lookaheadNextToken(parser);
      logToken(parser);

      if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0 && strcmp(parser->token.value, keywords[ELSE]) == 0) {
        lookaheadClear(parser);
        controlNextToken(parser);
        logToken(parser);

        Statement *elseStatement = ParserStatement(parser, 1);

        return createIfStatement(cl(parser), expr, statement, elseStatement);
      }

      return createIfStatement(cl(parser), expr, statement, NULL);
    } else {
      throwParserError(1, "Expected )\n", parser->lexicalAnalyzer->lineCount,
                       parser->lexicalAnalyzer->positionCount,
                       parser->lexicalAnalyzer->line);
      exit(1);
    }
  } else {
    throwParserError(1, "Expected (\n", parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }
}

/**
 * @details Implements <function_declaration>
 */
FunctionDeclarationStatement *ParserFunctionDeclarationStatement(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  unsigned short int type;
  if (strcmp(parser->token.value, keywords[INT]) == 0) {
    type = TYPE_INT;
  } else if (strcmp(parser->token.value, keywords[DOUBLE]) == 0) {
    type = TYPE_DOUBLE;
  } else if (strcmp(parser->token.value, keywords[STRING]) == 0) {
    type = TYPE_STRING;
  } else {
    throwParserError(1, "Expected type on ParserFunctionDeclarationStatement\n", parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }

  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

    controlNextToken(parser);
    logToken(parser);

    if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);

      ParameterTail *parameterTail = ParserParameterTail(parser);

      if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
        controlNextToken(parser);
        logToken(parser);
      } else {
        throwParserError(1, "Expected ) on ParserFunctionDeclarationStatement\n", parser->lexicalAnalyzer->lineCount,
                        parser->lexicalAnalyzer->positionCount,
                        parser->lexicalAnalyzer->line);
        exit(1);
      }

      if (checkToken(parser, "TOKEN_TYPE_LEFT_BRACES") == 0) {
        // GET Function Body (Block)
        Block *functionBody = ParserBlock(parser);

        return createFunctionDeclaration(cl(parser), type, identifier, parameterTail, functionBody);
      } else {
        throwParserError(1, "Expected { on ParserFunctionDeclarationStatement\n", parser->lexicalAnalyzer->lineCount,
                        parser->lexicalAnalyzer->positionCount,
                        parser->lexicalAnalyzer->line);
        exit(1);
      }
    } else {
      throwParserError(1, "Expected ( on ParserFunctionDeclarationStatement\n", parser->lexicalAnalyzer->lineCount,
                      parser->lexicalAnalyzer->positionCount,
                      parser->lexicalAnalyzer->line);
      exit(1);
    }
  }

  throwParserError(1, "Expected identifier on ParserFunctionDeclarationStatement\n", parser->lexicalAnalyzer->lineCount,
                    parser->lexicalAnalyzer->positionCount,
                    parser->lexicalAnalyzer->line);
  exit(1);
}

Return *ParserReturnStatement(Parser *parser) {
  Expression *expr = ParserExpression(parser);

  return createReturn(cl(parser), expr);
}

Expression *ParserExpression(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  return createExpression(cl(parser), ParserArithmeticExpression(parser),
                          ParserOperatorRelational(parser));
}

OperatorRelational *ParserOperatorRelational(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (strcmp(parser->token.value, "==") == 0 ||
       strcmp(parser->token.value, "!=") == 0 ||
       strcmp(parser->token.value, ">") == 0 ||
       strcmp(parser->token.value, "<") == 0 ||
       strcmp(parser->token.value, ">=") == 0 ||
       strcmp(parser->token.value, "<=") == 0)) {
    char *operator = parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    return createOperatorRelational(cl(parser), operator,
                                    ParserArithmeticExpression(parser));
  }

  return NULL;
}

ArithmeticExpression *ParserArithmeticExpression(Parser *parser) {
  return createArithmeticExpression(cl(parser), ParserTerm(parser),
                                    ParserArithmeticExpressionTail(parser));
}

ArithmeticExpressionTail *ParserArithmeticExpressionTail(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (strcmp(parser->token.value, "+") == 0 ||
       strcmp(parser->token.value, "-") == 0)) {
    char *operator = parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    return createArithmeticExpressionTail(
        cl(parser), operator, ParserTerm(parser),
        ParserArithmeticExpressionTail(parser));
  }

  return NULL;
}

Term *ParserTerm(Parser *parser) {
  return createTerm(cl(parser), ParserFactor(parser), ParserTermTail(parser));
}

Factor *ParserFactor(Parser *parser) {
  // "(" <expression> ")"
  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
    Expression *expr = ParserExpression(parser);

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);

      return createFactor_Expression(cl(parser), expr);
    } else {
      throwParserError(1, "Expected )\n", parser->lexicalAnalyzer->lineCount,
                       parser->lexicalAnalyzer->positionCount,
                       parser->lexicalAnalyzer->line);
      exit(1);
    }
  }
  // <number>
  else if (checkToken(parser, "TOKEN_TYPE_NUMBER") == 0) {
    Number *number = createNumber(cl(parser), parser->token.value);

    controlNextToken(parser);
    logToken(parser);

    return createFactor_Number(cl(parser), number);
  }
  // <identifier>
  else if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

    controlNextToken(parser);
    logToken(parser);

    // <function_call>: an identifier immediately followed by "("
    if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
      return createFactor_FunctionCall(cl(parser),
                                       ParserFunctionCall(parser, identifier));
    }

    return createFactor_Identifier(cl(parser), identifier);
  }
  // <string>
  else if (checkToken(parser, "TOKEN_TYPE_STRING") == 0) {
    String *string = createString(cl(parser), parser->token.value);
    controlNextToken(parser);
    logToken(parser);

    return createFactor_String(cl(parser), string);
  } else if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 && 
    (
      strcmp(parser->token.value, "+") == 0 ||
      strcmp(parser->token.value, "-") == 0 ||
      strcmp(parser->token.value, "!") == 0
    )
  ) { 
    char *unary_operator = strdup(parser->token.value);
    controlNextToken(parser);
    logToken(parser);

    return createFactor_UnaryOperator(cl(parser), unary_operator, ParserFactor(parser));
  } 
  // Error
  else {
    throwParserError(1, "Expected number, identifier or string\n",
                     parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }
}

TermTail *ParserTermTail(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (strcmp(parser->token.value, "*") == 0 ||
       strcmp(parser->token.value, "/") == 0 ||
       strcmp(parser->token.value, "%") == 0)) {
    char *operator = parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    return createTermTail(cl(parser), operator, ParserFactor(parser),
                          ParserTermTail(parser));
  }

  return NULL;
}

Parameter *ParserParameter(Parser *parser) {
  unsigned short int type;
  if (strcmp(parser->token.value, keywords[INT]) == 0) {
    type = TYPE_INT;
  } else if (strcmp(parser->token.value, keywords[DOUBLE]) == 0) {
    type = TYPE_DOUBLE;
  } else if (strcmp(parser->token.value, keywords[STRING]) == 0) {
    type = TYPE_STRING;
  } else {
    throwParserError(1, "Expected type on ParserParameter\n", parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }
  
  printf("Parameter type: %d\n", type);

  controlNextToken(parser);
  logToken(parser);

  Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

  printf("Parameter name: %s\n", identifier->name);

  return createParameter(cl(parser), type, identifier);
}

ParameterTail *ParserParameterTail(Parser *parser) {
  printf("value of token in ParameterTail: %s\n", parser->token.value);
  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    Parameter *parameter = ParserParameter(parser);

    printf("Parameter parsed in ParameterTail: %s\n", parameter->identifier->name);
    printf("Parameter parsed in ParameterTail: %s\n", parameter->type == TYPE_INT ? "int" : parameter->type == TYPE_DOUBLE ? "double" : "string");

    controlNextToken(parser);
    logToken(parser);

    if (checkToken(parser, "TOKEN_TYPE_COMMA") == 0) {
      controlNextToken(parser);
      logToken(parser);
      return createParameterTail(cl(parser), parameter, ParserParameterTail(parser));
    } else {
      // If there is no comma, we assume the parameter list has ended.
      return createParameterTail(cl(parser), parameter, NULL);
    }
  }

  return NULL;
}

/**
 * @details Implements <function_call> --> <identifier> "(" [ <argument_list> ] ")"
 *
 * Called by ParserFactor with the identifier already consumed and the current
 * token being "(". Leaves the current token on the first token AFTER ")",
 * like every other factor.
 */
FunctionCall *ParserFunctionCall(Parser *parser, Identifier *identifier) {
  Location *location = cl(parser);
  ArgumentTail *argumentTail = NULL;

  // Peek at the token after "(" without consuming it: ParserExpression always
  // advances one token before parsing, so for "f()" it would skip the ")".
  lookaheadNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
    // f(): no arguments. Mark the peeked ")" as consumed.
    lookaheadClear(parser);
  } else {
    // The peeked token stays saved, so ParserExpression's controlNextToken
    // gets it back as the first token of the first argument.
    argumentTail = ParserArgumentTail(parser);
  }

  if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") != 0) {
    throwParserError(1, "Expected ) on function call\n",
                     parser->lexicalAnalyzer->lineCount,
                     parser->lexicalAnalyzer->positionCount,
                     parser->lexicalAnalyzer->line);
    exit(1);
  }

  // Move past ")"
  controlNextToken(parser);
  logToken(parser);

  return createFunctionCall(location, identifier, argumentTail);
}

/**
 * @details Implements <argument_list> --> <expression> { "," <expression> }
 *
 * Each call parses one argument and, if a "," follows, recurses for the rest.
 * Leaves the current token on the token after the last argument (")" if valid).
 */
ArgumentTail *ParserArgumentTail(Parser *parser) {
  Location *location = cl(parser);
  Expression *expression = ParserExpression(parser);

  if (checkToken(parser, "TOKEN_TYPE_COMMA") == 0) {
    // ParserExpression advances past the "," by itself
    ArgumentTail *next = ParserArgumentTail(parser);
    return createArgumentTail(location, expression, next);
  }

  return createArgumentTail(location, expression, NULL);
}
