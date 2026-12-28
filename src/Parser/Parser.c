#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "../Lexical/includes/lexicalAnalyzer.h"

#include "../Error/includes/Error.h"
#include "./includes/Ast.h"
#include "./includes/Parser.h"
#include "./includes/Utils.h"

const char *keywords[] = {
    "var",    "print", "if",  "int",   "double",   "string", "else",  "fn",
    "return", "while", "for", "break", "continue", "void",   "write", "eprint"};

// Keywords are lexed as identifiers: a declaration name must not be one, or
// the name could never be used (`var int if;`, `fn int print(...)`)
static void expectDeclarationName(Parser *parser, const char *message) {
  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") != 0) {
    parserError(parser, message);
  }
  for (size_t i = 0; i < sizeof keywords / sizeof *keywords; i++) {
    if (tokenValueIs(parser, keywords[i])) {
      char text[64];
      snprintf(text, sizeof text, "Keyword '%s' cannot be used as a name\n",
               keywords[i]);
      parserError(parser, text);
    }
  }
}

// <type> at the current token. "void" is accepted only as the return type of
// a function (allowVoid); anywhere else it is a syntax error.
static Type parseType(Parser *parser, int allowVoid, const char *message) {
  if (tokenValueIs(parser, keywords[INT])) {
    return TYPE_INT;
  } else if (tokenValueIs(parser, keywords[DOUBLE])) {
    return TYPE_DOUBLE;
  } else if (tokenValueIs(parser, keywords[STRING])) {
    return TYPE_STRING;
  } else if (tokenValueIs(parser, keywords[VOID])) {
    if (!allowVoid) {
      parserError(parser,
                  "Type 'void' is only allowed as a function return type\n");
    }
    return TYPE_VOID;
  }
  parserError(parser, message);
  return TYPE_UNKNOWN; // unreachable
}

Parser *createParser(LexicalAnalyzer *lexicalAnalyzer) {
  Parser *parser = (Parser *)malloc(sizeof(Parser));

  if (parser == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  parser->lexicalAnalyzer = lexicalAnalyzer;
  parser->ast = (Ast *)malloc(sizeof(Ast));
  parser->hasSavedToken = 0;
  parser->depth = 0;
  parser->maxDepth = PARSER_MAX_DEPTH;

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
    parserError(parser,
                "Lookahead error: cannot perform lookahead because there "
                "is an unconsumed saved token.\n");
  }

  parser->token = nextToken(parser->lexicalAnalyzer);

  if (checkToken(parser, "TOKEN_TYPE_END_LINE") == 0)
    parser->token = nextToken(parser->lexicalAnalyzer);

  parser->savedToken = parser->token;
  parser->hasSavedToken = 1;
}

void lookaheadClear(Parser *parser) { parser->hasSavedToken = 0; }

/**
 * Statements that end with ";" leave the current token on it. Checks it is
 * there instead of silently skipping whatever token comes next.
 */
static void expectSemicolon(Parser *parser, const char *statementName) {
  if (checkToken(parser, "TOKEN_TYPE_SEMICOLON") == 0) {
    return;
  }

  static char message[160];
  snprintf(message, sizeof(message), "Expected ; after %s, found '%s'\n",
           statementName,
           parser->token.value ? parser->token.value : "end of file");
  parserError(parser, message);
}

// `if (...)` and `else` need a statement; ParserStatement returns NULL at end
// of file and at "}"
static void missingStatement(Parser *parser, const char *after) {
  static char message[160];
  snprintf(message, sizeof(message),
           "Unexpected '%s': expected a statement after %s\n",
           parser->token.value ? parser->token.value : "end of file", after);
  parserError(parser, message);
}

/**
 * Every recursive rule (statements, factors and the operator, argument and
 * parameter lists) counts one level of nesting. Past PARSER_MAX_DEPTH the
 * parser stops with an error instead of overflowing the stack; the later
 * phases recurse over the same tree, so the limit protects them too.
 */
static void enterNesting(Parser *parser) {
  if (++parser->depth > parser->maxDepth) {
    static char message[300];
    snprintf(message, sizeof(message),
             "Nesting is too deep (more than %d levels of nested statements, "
             "parentheses, unary operators or operator, argument and "
             "parameter lists%s)\n",
             parser->maxDepth,
             parser->maxDepth < PARSER_MAX_DEPTH
                 ? "; the limit was lowered to fit a small stack"
                 : "");
    parserError(parser, message);
  }
}

// Frames outside the recursion (driver, LLVM, libc) get this much stack
#define STACK_RESERVE ((size_t)256 << 10)

int parserDepthLimitForStack(size_t stackBytes) {
  if (stackBytes <= STACK_RESERVE + PARSER_STACK_PER_LEVEL) {
    return 1;
  }
  size_t levels = (stackBytes - STACK_RESERVE) / PARSER_STACK_PER_LEVEL;
  return levels < (size_t)PARSER_MAX_DEPTH ? (int)levels : PARSER_MAX_DEPTH;
}

/**
 * @details Implements <program>
 *
 * Rules -> Terminals initialize with lowercase
 *       -> Non-terminals initialize with uppercase
 */
void ParserProgram(Parser *parser) {
  parser->ast->program =
      createProgram(createLocation(parser->lexicalAnalyzer->filePath, 0, 1));

  /**
   * @note Using LookHead to get the first token without consuming it. I can
   * found other easy ways to do it.
   */
  // parser->token = nextToken(parser->lexicalAnalyzer);
  lookaheadNextToken(parser);
  logToken(parser);
  parser->ast->program->statement_tail = ParserStatementTail(parser);

  // The statement list also stops at "}": at the top level that is a stray
  // brace
  if (checkToken(parser, "TOKEN_TYPE_END") != 0) {
    parserError(parser, "Unexpected } (no block to close)\n");
  }
}

/**
 * @details Implements <statement_tail>
 */
StatementTail *ParserStatementTail(Parser *parser) {
  // Built in a loop, not by recursion: the number of statements in a file or
  // block is not bounded by the stack. The list ends with a node whose
  // statement is NULL (end of file or "}").
  // The location is taken before the statement is parsed. It must be held in
  // a local: C leaves the evaluation order of call arguments unspecified, and
  // gcc evaluates them right to left. Every node built from a location and a
  // sub-parse below follows the same rule.
  Location *location = cl(parser);
  StatementTail *head =
      createStatementTail(location, ParserStatement(parser, 0));
  StatementTail *last = head;

  while (last->statement != NULL) {
    location = cl(parser);
    last->next = createStatementTail(location, ParserStatement(parser, 0));
    last = last->next;
  }
  return head;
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
      parserError(parser, "Expected }\n");
    }
  } else {
    parserError(parser, "Expected {\n");
  }
}

/**
 * @details Implements <statement>
 */
static Statement *ParserStatementUnguarded(Parser *parser,
                                           unsigned int notNextToken) {
  if (!notNextToken) {
    controlNextToken(parser);
    logToken(parser);
  }

  // Exit condition for <statement_tail>: end of file
  if (checkToken(parser, "TOKEN_TYPE_END") == 0) {
    return NULL;
  }

  // Exit condition for <statement_tail> if the token is "}"
  if (checkToken(parser, "TOKEN_TYPE_RIGHT_BRACES") == 0) {
    return NULL;
  }

  // Location of the statement's first token, taken before the sub-parse
  Location *start = cl(parser);

  if (tokenValueIs(parser, keywords[FN])) {
    return createStatement_FunctionDeclarationStatement(
        start, ParserFunctionDeclarationStatement(parser));
  }

  if (tokenValueIs(parser, keywords[IF])) {
    return createStatement_IfStatement(start, ParserIfStatement(parser));
  }

  else if (tokenValueIs(parser, keywords[WHILE])) {
    return createStatement_Loop(start, WHILE_STATEMENT,
                                ParserWhileStatement(parser), NULL);
  }

  else if (tokenValueIs(parser, keywords[FOR])) {
    return createStatement_Loop(start, FOR_STATEMENT, NULL,
                                ParserForStatement(parser));
  }

  else if (tokenValueIs(parser, keywords[BREAK]) ||
           tokenValueIs(parser, keywords[CONTINUE])) {
    int isBreak = tokenValueIs(parser, keywords[BREAK]);
    controlNextToken(parser);
    logToken(parser);
    expectSemicolon(parser, isBreak ? "break" : "continue");
    return createStatement_Loop(
        start, isBreak ? BREAK_STATEMENT : CONTINUE_STATEMENT, NULL, NULL);
  }

  else if (tokenValueIs(parser, keywords[PRINT]) ||
           tokenValueIs(parser, keywords[WRITE]) ||
           tokenValueIs(parser, keywords[EPRINT])) {
    const char *keyword = tokenValueIs(parser, keywords[WRITE])    ? "write"
                          : tokenValueIs(parser, keywords[EPRINT]) ? "eprint"
                                                                   : "print";
    Statement *statement =
        createStatement_PrintStatement(start, ParserPrintStatement(parser));
    expectSemicolon(parser, keyword);
    return statement;
  }

  else if (tokenValueIs(parser, keywords[VAR])) {
    Statement *statement = createStatement_VariableDeclaration(
        start, ParserVariableDeclaration(parser));
    expectSemicolon(parser, "variable declaration");
    return statement;
  }

  else if (tokenValueIs(parser, keywords[RETURN])) {
    Statement *statement =
        createStatement_ReturnStatement(start, ParserReturnStatement(parser));
    expectSemicolon(parser, "return");
    return statement;
  }

  else if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    // <assignment> --> IDENTIFIER "=" <expression> ";"
    // <call_statement> --> <function_call> ";"
    Location *location = start;
    Identifier *identifier = createIdentifier(location, parser->token.value);

    controlNextToken(parser);
    logToken(parser);

    if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
      Statement *statement = createStatement_CallStatement(
          location, ParserFunctionCall(parser, identifier));
      expectSemicolon(parser, "function call");
      return statement;
    }

    Statement *statement = createStatement_Assignment(
        location, ParserAssignment(parser, identifier));
    expectSemicolon(parser, "assignment");
    return statement;
  }

  else if (checkToken(parser, "TOKEN_TYPE_LEFT_BRACES") == 0) {
    return createStatement_BlockStatement(start, ParserBlock(parser));
  }

  else {
    static char message[200];
    snprintf(
        message, sizeof(message),
        "Unexpected '%s': expected a statement (var, print, write, eprint, if, "
        "while, for, "
        "break, continue, fn, return, assignment, function call or block)\n",
        parser->token.value);
    parserError(parser, message);
  }
}

Statement *ParserStatement(Parser *parser, unsigned int notNextToken) {
  enterNesting(parser);
  Statement *result = ParserStatementUnguarded(parser, notNextToken);
  parser->depth--;
  return result;
}

/**
 * @details Implements <print_statement>
 */
PrintStatement *ParserPrintStatement(Parser *parser) {
  PrintKind kind = tokenValueIs(parser, keywords[WRITE])    ? PRINT_KIND_WRITE
                   : tokenValueIs(parser, keywords[EPRINT]) ? PRINT_KIND_EPRINT
                                                            : PRINT_KIND_PRINT;
  const char *keyword = kind == PRINT_KIND_WRITE    ? "write"
                        : kind == PRINT_KIND_EPRINT ? "eprint"
                                                    : "print";
  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {

    Location *location = cl(parser);
    PrintStatement *printStatement =
        createPrintStatement(location, kind, ParserExpression(parser));

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);
      return printStatement;
    } else {
      parserError(parser, "Expected )\n");
    }
  } else {
    static char message[64];
    snprintf(message, sizeof(message), "Expected ( after %s\n", keyword);
    parserError(parser, message);
  }
}

/**
 * @details Implements <variable_declaration>
 */
VariableDeclaration *ParserVariableDeclaration(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  Type type = parseType(parser, 0, "Expected type\n");

  controlNextToken(parser);
  logToken(parser);

  expectDeclarationName(parser, "Expected variable name after type\n");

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
Assignment *ParserAssignment(Parser *parser, Identifier *identifier) {
  // Called with the identifier already consumed; the current token must be "="
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      tokenValueIs(parser, "=")) {
    Expression *expr = ParserExpression(parser);

    return createAssignment(cl(parser), identifier, expr);
  }

  static char message[160];
  snprintf(message, sizeof(message), "Expected = or ( after '%s'\n",
           identifier->name);
  parserError(parser, message);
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
      if (statement == NULL) {
        missingStatement(parser, "if (...)");
      }

      // Peek for "else". A nested if without else as the then-branch
      // (`if (a) if (b) x;`) has already peeked: its token is current.
      if (!parser->hasSavedToken) {
        lookaheadNextToken(parser);
        logToken(parser);
      }

      if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0 &&
          tokenValueIs(parser, keywords[ELSE])) {
        lookaheadClear(parser);
        controlNextToken(parser);
        logToken(parser);

        Statement *elseStatement = ParserStatement(parser, 1);
        if (elseStatement == NULL) {
          missingStatement(parser, "else");
        }

        return createIfStatement(cl(parser), expr, statement, elseStatement);
      }

      return createIfStatement(cl(parser), expr, statement, NULL);
    } else {
      parserError(parser, "Expected )\n");
    }
  } else {
    parserError(parser, "Expected (\n");
  }
}

/**
 * @details Implements <while_statement>
 */
WhileStatement *ParserWhileStatement(Parser *parser) {
  Location *location = cl(parser);
  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") != 0) {
    parserError(parser, "Expected ( after while\n");
  }
  Expression *expr = ParserExpression(parser);
  if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") != 0) {
    parserError(parser, "Expected )\n");
  }
  controlNextToken(parser);
  logToken(parser);

  Statement *body = ParserStatement(parser, 1);
  if (body == NULL) {
    missingStatement(parser, "while (...)");
  }
  return createWhileStatement(location, expr, body);
}

// <simple_assignment> --> IDENTIFIER "=" <expression>, with the identifier as
// the current token. Leaves the current token after the expression.
static Assignment *ParserSimpleAssignment(Parser *parser, const char *part) {
  // A keyword is not a variable: `for (var int i = 0; ...)` declares nothing
  int isKeyword = 0;
  for (size_t i = 0; i < sizeof keywords / sizeof *keywords; i++) {
    isKeyword |= tokenValueIs(parser, keywords[i]) ? 1 : 0;
  }
  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") != 0 || isKeyword) {
    static char message[160];
    snprintf(message, sizeof(message),
             "Unexpected '%s': expected an assignment in the for %s "
             "(variables are declared before the loop)\n",
             parser->token.value ? parser->token.value : "end of file", part);
    parserError(parser, message);
  }
  Identifier *identifier = createIdentifier(cl(parser), parser->token.value);
  controlNextToken(parser);
  logToken(parser);
  return ParserAssignment(parser, identifier);
}

/**
 * @details Implements <for_statement>
 */
ForStatement *ParserForStatement(Parser *parser) {
  Location *location = cl(parser);
  controlNextToken(parser);
  logToken(parser);

  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") != 0) {
    parserError(parser, "Expected ( after for\n");
  }

  // init: empty when ";" follows "("
  Assignment *init = NULL;
  controlNextToken(parser);
  logToken(parser);
  if (checkToken(parser, "TOKEN_TYPE_SEMICOLON") != 0) {
    init = ParserSimpleAssignment(parser, "initializer");
    expectSemicolon(parser, "for initializer");
  }

  // condition: peek, as ParserExpression advances before parsing
  Expression *condition = NULL;
  lookaheadNextToken(parser);
  logToken(parser);
  if (checkToken(parser, "TOKEN_TYPE_SEMICOLON") == 0) {
    lookaheadClear(parser);
  } else {
    condition = ParserExpression(parser);
    expectSemicolon(parser, "for condition");
  }

  // step: empty when ")" follows the second ";"
  Assignment *step = NULL;
  controlNextToken(parser);
  logToken(parser);
  if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") != 0) {
    step = ParserSimpleAssignment(parser, "step");
    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") != 0) {
      parserError(parser, "Expected ) after the for step\n");
    }
  }
  controlNextToken(parser);
  logToken(parser);

  Statement *body = ParserStatement(parser, 1);
  if (body == NULL) {
    missingStatement(parser, "for (...)");
  }
  return createForStatement(location, init, condition, step, body);
}

/**
 * @details Implements <function_declaration>
 */
FunctionDeclarationStatement *
ParserFunctionDeclarationStatement(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  Type type = parseType(
      parser, 1, "Expected type on ParserFunctionDeclarationStatement\n");

  controlNextToken(parser);
  logToken(parser);

  expectDeclarationName(
      parser, "Expected identifier on ParserFunctionDeclarationStatement\n");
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
        parserError(parser,
                    "Expected ) on ParserFunctionDeclarationStatement\n");
      }

      if (checkToken(parser, "TOKEN_TYPE_LEFT_BRACES") == 0) {
        // GET Function Body (Block)
        Block *functionBody = ParserBlock(parser);

        return createFunctionDeclaration(cl(parser), type, identifier,
                                         parameterTail, functionBody);
      } else {
        parserError(parser,
                    "Expected { on ParserFunctionDeclarationStatement\n");
      }
    } else {
      parserError(parser, "Expected ( on ParserFunctionDeclarationStatement\n");
    }
  }

  parserError(parser,
              "Expected identifier on ParserFunctionDeclarationStatement\n");
}

Return *ParserReturnStatement(Parser *parser) {
  Location *location = cl(parser);
  // `return;` (void functions): peek, as ParserExpression advances first
  lookaheadNextToken(parser);
  logToken(parser);
  if (checkToken(parser, "TOKEN_TYPE_SEMICOLON") == 0) {
    lookaheadClear(parser);
    return createReturn(location, NULL);
  }
  free(location->fileName);
  free(location);
  Expression *expr = ParserExpression(parser);

  return createReturn(cl(parser), expr);
}

/**
 * @details Implements <comparison>: advances to its first token first
 */
static Expression *ParserComparison(Parser *parser) {
  controlNextToken(parser);
  logToken(parser);

  // Locals force the order: C does not define the evaluation order of arguments
  Location *location = cl(parser);
  ArithmeticExpression *arithmeticExpression =
      ParserArithmeticExpression(parser);
  OperatorRelational *operatorRelational = ParserOperatorRelational(parser);
  return createExpression(location, arithmeticExpression, operatorRelational);
}

static int tokenIsOperator(Parser *parser, const char *op) {
  return checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
         tokenValueIs(parser, op);
}

static Location *copyLocation(const Location *location) {
  return createLocation(location->fileName, location->line, location->column);
}

/**
 * @details Implements <and_expr> (level 0) and <or_expr> (level 1). A chain
 * is built in a loop, left-associative; each operator counts one level of
 * nesting, as the later phases recurse down the left operands.
 */
static Expression *ParserLogical(Parser *parser, int level) {
  const char *op = level == 1 ? "||" : "&&";
  Expression *left =
      level == 1 ? ParserLogical(parser, 0) : ParserComparison(parser);
  int levels = 0;
  while (tokenIsOperator(parser, op)) {
    enterNesting(parser);
    levels++;
    Location *operatorLocation = cl(parser);
    Expression *right =
        level == 1 ? ParserLogical(parser, 0) : ParserComparison(parser);
    left = createExpression_Logical(
        copyLocation(left->location), operatorLocation,
        level == 1 ? LOGICAL_OR : LOGICAL_AND, left, right);
  }
  parser->depth -= levels;
  return left;
}

/**
 * @details Implements <expression> --> <or_expr>. Advances to the first token
 * of the expression first.
 */
Expression *ParserExpression(Parser *parser) {
  return ParserLogical(parser, 1);
}

OperatorRelational *ParserOperatorRelational(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (tokenValueIs(parser, "==") || tokenValueIs(parser, "!=") ||
       tokenValueIs(parser, ">") || tokenValueIs(parser, "<") ||
       tokenValueIs(parser, ">=") || tokenValueIs(parser, "<="))) {
    char *operator= parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    Location *location = cl(parser);
    return createOperatorRelational(location, operator,
                                    ParserArithmeticExpression(parser));
  }

  return NULL;
}

ArithmeticExpression *ParserArithmeticExpression(Parser *parser) {
  Location *location = cl(parser);
  Term *term = ParserTerm(parser);
  ArithmeticExpressionTail *tail = ParserArithmeticExpressionTail(parser);
  return createArithmeticExpression(location, term, tail);
}

static ArithmeticExpressionTail *
ParserArithmeticExpressionTailUnguarded(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (tokenValueIs(parser, "+") || tokenValueIs(parser, "-"))) {
    char *operator= parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    Location *location = cl(parser);
    Term *term = ParserTerm(parser);
    ArithmeticExpressionTail *next = ParserArithmeticExpressionTail(parser);
    return createArithmeticExpressionTail(location, operator, term, next);
  }

  return NULL;
}

ArithmeticExpressionTail *ParserArithmeticExpressionTail(Parser *parser) {
  enterNesting(parser);
  ArithmeticExpressionTail *result =
      ParserArithmeticExpressionTailUnguarded(parser);
  parser->depth--;
  return result;
}

Term *ParserTerm(Parser *parser) {
  Location *location = cl(parser);
  Factor *factor = ParserFactor(parser);
  TermTail *tail = ParserTermTail(parser);
  return createTerm(location, factor, tail);
}

static Factor *ParserFactorUnguarded(Parser *parser) {
  // "(" <expression> ")"
  if (checkToken(parser, "TOKEN_TYPE_LEFT_PARENTHESIS") == 0) {
    Expression *expr = ParserExpression(parser);

    if (checkToken(parser, "TOKEN_TYPE_RIGHT_PARENTHESIS") == 0) {
      controlNextToken(parser);
      logToken(parser);

      return createFactor_Expression(cl(parser), expr);
    } else {
      parserError(parser, "Expected )\n");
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
      Location *location = cl(parser);
      return createFactor_FunctionCall(location,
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
             (tokenValueIs(parser, "+") || tokenValueIs(parser, "-") ||
              tokenValueIs(parser, "!"))) {
    // createFactor_UnaryOperator keeps its own copy
    char *unary_operator = parser->token.value;
    controlNextToken(parser);
    logToken(parser);

    Location *location = cl(parser);
    return createFactor_UnaryOperator(location, unary_operator,
                                      ParserFactor(parser));
  }
  // Error
  else {
    parserError(parser, "Expected number, identifier or string\n");
  }
}

Factor *ParserFactor(Parser *parser) {
  enterNesting(parser);
  Factor *result = ParserFactorUnguarded(parser);
  parser->depth--;
  return result;
}

static TermTail *ParserTermTailUnguarded(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_OPERATOR") == 0 &&
      (tokenValueIs(parser, "*") || tokenValueIs(parser, "/") ||
       tokenValueIs(parser, "%"))) {
    char *operator= parser->token.value;

    controlNextToken(parser);
    logToken(parser);

    Location *location = cl(parser);
    Factor *factor = ParserFactor(parser);
    TermTail *next = ParserTermTail(parser);
    return createTermTail(location, operator, factor, next);
  }

  return NULL;
}

TermTail *ParserTermTail(Parser *parser) {
  enterNesting(parser);
  TermTail *result = ParserTermTailUnguarded(parser);
  parser->depth--;
  return result;
}

Parameter *ParserParameter(Parser *parser) {
  Type type = parseType(parser, 0, "Expected type on ParserParameter\n");

  controlNextToken(parser);
  logToken(parser);

  expectDeclarationName(parser, "Expected parameter name after type\n");

  Identifier *identifier = createIdentifier(cl(parser), parser->token.value);

  return createParameter(cl(parser), type, identifier);
}

static ParameterTail *ParserParameterTailUnguarded(Parser *parser) {
  if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") == 0) {
    Parameter *parameter = ParserParameter(parser);

    controlNextToken(parser);
    logToken(parser);

    if (checkToken(parser, "TOKEN_TYPE_COMMA") == 0) {
      controlNextToken(parser);
      logToken(parser);
      // parameter_list = parameter { "," parameter }: no trailing comma
      if (checkToken(parser, "TOKEN_TYPE_IDENTIFIER") != 0) {
        parserError(parser, "Expected parameter after ','\n");
      }
      Location *location = cl(parser);
      return createParameterTail(location, parameter,
                                 ParserParameterTail(parser));
    } else {
      // If there is no comma, we assume the parameter list has ended.
      return createParameterTail(cl(parser), parameter, NULL);
    }
  }

  return NULL;
}

ParameterTail *ParserParameterTail(Parser *parser) {
  enterNesting(parser);
  ParameterTail *result = ParserParameterTailUnguarded(parser);
  parser->depth--;
  return result;
}

/**
 * @details Implements <function_call> --> <identifier> "(" [ <argument_list> ]
 * ")"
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
    parserError(parser, "Expected ) on function call\n");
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
static ArgumentTail *ParserArgumentTailUnguarded(Parser *parser) {
  Location *location = cl(parser);
  Expression *expression = ParserExpression(parser);

  if (checkToken(parser, "TOKEN_TYPE_COMMA") == 0) {
    // ParserExpression advances past the "," by itself
    ArgumentTail *next = ParserArgumentTail(parser);
    return createArgumentTail(location, expression, next);
  }

  return createArgumentTail(location, expression, NULL);
}

ArgumentTail *ParserArgumentTail(Parser *parser) {
  enterNesting(parser);
  ArgumentTail *result = ParserArgumentTailUnguarded(parser);
  parser->depth--;
  return result;
}
