#ifndef PARSER_H
#define PARSER_H

#pragma once

#include "../../Lexical/includes/lexicalAnalyzer.h"
// 1 = debug logs on stdout (every token, file names). The AST JSON does not
// depend on it.
#define LOGS 0

enum EKeywords {
  VAR = 0,
  PRINT,
  IF,
  INT,
  DOUBLE,
  STRING,
  ELSE,
  FN,
  RETURN,
  WHILE,
  FOR,
  BREAK,
  CONTINUE,
  VOID,
  WRITE,
  EPRINT
};

// Which output statement a PrintStatement is: same operand rules, different
// stream and line ending (print: stdout + newline, write: stdout only,
// eprint: stderr + newline)
typedef enum {
  PRINT_KIND_PRINT = 0,
  PRINT_KIND_WRITE,
  PRINT_KIND_EPRINT
} PrintKind;

// Builtin function a call resolves to (set by the semantic analysis):
// predeclared names that are not keywords and cannot be redeclared (SEM#023)
typedef enum {
  BUILTIN_NONE = 0,
  BUILTIN_READ_INT,  // read_int() -> int
  BUILTIN_READ_ALL,  // read_all() -> string
  BUILTIN_EXIT,      // exit(int) -> void
  BUILTIN_FMT_FIXED, // fmt_fixed(double, int) -> string
  BUILTIN_SQRT,      // sqrt(double) -> double
  BUILTIN_LEN,       // len(string) -> int
  BUILTIN_CHAR_AT,   // char_at(string, int) -> int
  BUILTIN_SUBSTR,    // substr(string, int, int) -> string
  BUILTIN_CHR        // chr(int) -> string
} BuiltinFunction;

enum EStatementsType {
  PRINT_STATEMENT = 0,
  ASSIGNMENT_STATEMENT,
  VARIABLE_DECLARATION_STATEMENT,
  IF_STATEMENT,
  BLOCK,
  FUNCTION_DECLARATION_STATEMENT,
  RETURN_STATEMENT,
  CALL_STATEMENT,
  WHILE_STATEMENT,
  FOR_STATEMENT,
  BREAK_STATEMENT,
  CONTINUE_STATEMENT
};

// TYPE_VOID: only the return type of a function (and of a call to it).
// TYPE_UNKNOWN: an expression node not yet typed by the semantic analysis
typedef enum {
  TYPE_INT = 0,
  TYPE_DOUBLE,
  TYPE_STRING,
  TYPE_VOID,
  TYPE_UNKNOWN
} Type;

// <add_operator> --> "+" | "-"
typedef enum {
  ADD = 0, // +
  SUB      // -
} AddOperator;

// <mult_operator> --> "*" | "/" | "%"
typedef enum {
  MULT = 0, // *
  DIV,      // /
  MOD       // %
} MultOperator;

// <relational_operator> --> "==" | "!=" | "<" | "<=" | ">" | ">="
typedef enum {
  EQUALS = 0,
  DIFFERENT,
  LESS,
  LESS_EQUALS,
  GREATER,
  GREATER_EQUALS
} RelationalOperators;

// <or_expr> / <and_expr> --> "||" | "&&"
typedef enum {
  LOGICAL_AND = 0, // &&
  LOGICAL_OR       // ||
} LogicalOperator;

// FORWARD DECLARATIONS
typedef struct StatementTail StatementTail;
typedef struct Statement Statement;
typedef struct Expression Expression;
typedef struct OperatorRelational OperatorRelational;
typedef struct ArithmeticExpression ArithmeticExpression;
typedef struct ArithmeticExpressionTail ArithmeticExpressionTail;
typedef struct Term Term;
typedef struct TermTail TermTail;
typedef struct Factor Factor;
typedef struct ParameterTail ParameterTail;
typedef struct Parameter Parameter;
typedef struct Block Block;
typedef struct IfStatement IfStatement;
typedef struct WhileStatement WhileStatement;
typedef struct ForStatement ForStatement;
typedef struct LogicalExpression LogicalExpression;
typedef struct PrintStatement PrintStatement;
typedef struct VariableDeclaration VariableDeclaration;
typedef struct Assignment Assignment;
typedef struct FunctionDeclarationStatement FunctionDeclarationStatement;
typedef struct Return Return;
typedef struct Program Program;
typedef struct Ast Ast;
typedef struct Parser Parser;

// Structs Definitions

// Location = { start: 0, end: 0, fileName: "test.txt" }
typedef struct Location {
  size_t line;   // Line
  size_t column; // Column
  char *fileName;
} Location;

// <block> --> "{" <statement_tail> "}"
typedef struct Block {
  StatementTail *statement_tail;
  Location *location;
} Block;

// <identifier> --> [a-zA-Z_][a-zA-Z0-9_]*
typedef struct Identifier {
  char *name;
  Location *location;
} Identifier;

// <number> --> <int_literal> | <double_literal>
typedef struct Number {
  Type type;
  union {
    // Literals have no sign (`-1` is unary minus applied to 1). The
    // semantic analysis checks the value fits `int.bits` (SEM#018).
    unsigned long long int_value;
    double double_value;
  };
  // double literals only: the text rounded once to a 32-bit float (strtof),
  // for double.bits = 32. Converting double_value instead would round twice.
  float float_value;
  int out_of_range; // int: does not fit 64 bits; double: not finite
  Location *location;
} Number;

// <string> --> '"' [a-zA-Z0-9_]* '"'
typedef struct String {
  char *value;
  Location *location;
} String;

// <argument_list> --> <expression> { "," <expression> }
// Linked list: one node per argument, in call order
typedef struct ArgumentTail {
  Expression *expression;
  struct ArgumentTail *next;
  Location *location;
} ArgumentTail;

// <function_call> --> <identifier> "(" [ <argument_list> ] ")"
typedef struct FunctionCall {
  Identifier *identifier;
  ArgumentTail *argument_tail; // NULL when called with no arguments
  FunctionDeclarationStatement
      *declaration;        // resolved callee (set by the semantic analysis)
  BuiltinFunction builtin; // BUILTIN_NONE for a user function (sema)
  Location *location;
} FunctionCall;

// Factor = "(" <expression> ")" | <number> | <identifier> | <string>
//        | <unary_operator> <factor> | <function_call>
typedef struct Factor {
  Expression *expression;
  // |
  Number *number;
  // |
  Identifier *identifier;
  // |
  String *string;
  // |
  char *unary_operator;
  Factor *factor;
  // |
  FunctionCall *function_call;

  Type inferred_type; // set by the semantic analysis (TYPE_UNKNOWN before it)
  Location *location;
} Factor;

// <term_tail> --> <mult_operator> <factor> <term_tail> | ε
typedef struct TermTail {
  MultOperator mult_operator;
  Factor *factor;
  struct TermTail *next;
  Type inferred_type; // type of the partial result up to this factor
  Location *location;
} TermTail;

// Term = <factor> <term_tail>
typedef struct Term {
  Factor *factor;
  TermTail *term_tail;
  Type inferred_type; // set by the semantic analysis (TYPE_UNKNOWN before it)
  Location *location;
} Term;

// <parameter>         --> <type> <identifier>
typedef struct Parameter {
  Type type;
  Identifier *identifier;
  Location *location;
} Parameter;

// <parameter_tail>    --> <parameter> | <parameter_tail> "," <parameter> | ε
typedef struct ParameterTail {
  Parameter *parameter;
  struct ParameterTail *next;
  Location *location;
} ParameterTail;

// <arithmetic_expression_tail> --> <add_operator> <term>
// <arithmetic_expression_tail> | ε
typedef struct ArithmeticExpressionTail {
  AddOperator add_operator;
  Term *term;
  struct ArithmeticExpressionTail *next;
  Type inferred_type; // type of the partial result up to this term
  Location *location;
} ArithmeticExpressionTail;

// <arithmetic_expression> --> <term> <arithmetic_expression_tail>
typedef struct ArithmeticExpression {
  Term *term;
  ArithmeticExpressionTail *arithmetic_expression_tail;
  Type inferred_type; // set by the semantic analysis (TYPE_UNKNOWN before it)
  Location *location;
} ArithmeticExpression;

// <operator_relational> --> <relational_operator> <arithmetic_expression> | ε
typedef struct OperatorRelational {
  RelationalOperators relational_operator;
  ArithmeticExpression *arithmetic_expression;
  Location *location;
} OperatorRelational;

// <comparison> --> <arithmetic_expression> <operator_relational>
// or, when `logical` is set, `left && right` / `left || right` (and then
// arithmetic_expression and operator_relational are NULL)
typedef struct Expression {
  ArithmeticExpression *arithmetic_expression;
  OperatorRelational *operator_relational;
  LogicalExpression *logical;
  Type inferred_type; // int for relational and logical expressions
  Location *location;
} Expression;

// <or_expr> --> <and_expr> { "||" <and_expr> }
// <and_expr> --> <comparison> { "&&" <comparison> }
// Left-associative: `a || b || c` is (a || b) || c. `&&` binds tighter.
typedef struct LogicalExpression {
  LogicalOperator logical_operator;
  Expression *left;
  Expression *right;
  Location *location; // the operator
} LogicalExpression;

// <if_statement>      --> "if" "(" <expression> ")" <statement> | "if" "("
// <expression> ")" <statement> "else" <statement>
typedef struct IfStatement {
  Expression *expression;
  Statement *then_statement;
  Statement *else_statement; // (for else branch)

  Location *location;
} IfStatement;

// <while_statement> --> "while" "(" <expression> ")" <statement>
typedef struct WhileStatement {
  Expression *expression;
  Statement *body;
  Location *location;
} WhileStatement;

// <for_statement> --> "for" "(" [ <simple_assignment> ] ";" [ <expression> ]
// ";" [ <simple_assignment> ] ")" <statement>
// Every part may be NULL; no condition means always true.
typedef struct ForStatement {
  Assignment *init;
  Expression *condition;
  Assignment *step;
  Statement *body;
  Location *location;
} ForStatement;

// <print_statement> --> ( "print" | "write" | "eprint" ) "(" <expression> ")"
typedef struct PrintStatement {
  PrintKind kind;
  Expression *expression;
  Location *location;
} PrintStatement;

// <variable_declaration> --> "var" <type> <identifier> ";"
typedef struct VariableDeclaration {
  Type type;
  Identifier *identifier;
  Location *location;
} VariableDeclaration;

// <assignment> --> <identifier> "=" <expression> ";"
typedef struct Assignment {
  Identifier *identifier;
  Expression *expression;
  Type target_type; // declared type of the variable (int -> double promotion
                    // when different)
  Location *location;
} Assignment;

typedef struct FunctionDeclarationStatement {
  Type type;
  Identifier *identifier;
  ParameterTail *parameter_tail;

  Block *block;

  Location *location;
} FunctionStatement;

typedef struct Return {
  Expression *expression; // NULL for `return;` (void functions only)
  Type target_type;       // return type of the enclosing function
  Location *location;
} Return;

// <statement> -> <assignment> | <variable_declaration> | <print_statement> |
// <if_statement>
typedef struct Statement {
  Assignment *assignment;
  // |
  VariableDeclaration *variable_declaration;
  // |
  PrintStatement *print_statement;
  // |
  IfStatement *if_statement;
  // |
  Block *block;
  // |
  FunctionDeclarationStatement *function_declaration;
  // |
  Return *return_statement;
  // |
  FunctionCall *function_call; // call used as a statement: f(1);
  // |
  WhileStatement *while_statement;
  // |
  ForStatement *for_statement;
  // break / continue: no node, only the statement type and location

  struct Statement *next;
  Location *location;
  unsigned short int type;
} Statement;

// <statement_tail> -> <statement> <statement_tail> | ε
typedef struct StatementTail {
  Statement *statement;
  struct StatementTail *next;
  Location *location;
} StatementTail;

// <program> -> "program" <statement_tail> "end;"
typedef struct Program {
  StatementTail *statement_tail;
  Location *location;
} Program;

typedef struct Ast {
  Program *program;
} Ast;

typedef struct Parser {
  LexicalAnalyzer *lexicalAnalyzer;
  Ast *ast;
  Token token;
  Token savedToken;
  unsigned short int hasSavedToken;
  int depth;    // current nesting of recursive rules (see PARSER_MAX_DEPTH)
  int maxDepth; // limit for this run: PARSER_MAX_DEPTH, or lower on a small
                // stack (parserDepthLimitForStack)
} Parser;

// Deepest nesting of recursive rules the parser accepts. Each nested
// statement, parenthesis or unary operator, and each element of an operator
// chain, argument list or parameter list counts one level (the top-level
// statement and the outermost factor count too). The parser, the semantic
// analysis, the AST JSON writer and code generation all recurse over the
// tree, so the limit is what keeps them from overflowing the stack: a level
// costs at most PARSER_STACK_PER_LEVEL bytes over all phases (measured: about
// 1.7 KiB for nested parentheses in an ASan build, much less without ASan).
// The driver runs the compiler on a thread with COMPILER_STACK_SIZE bytes of
// stack (main.c), which holds PARSER_MAX_DEPTH levels with a margin; when that
// thread cannot be created, parserDepthLimitForStack lowers the limit to what
// the main thread's stack holds.
#ifndef PARSER_MAX_DEPTH
#define PARSER_MAX_DEPTH 100000
#endif
#define PARSER_STACK_PER_LEVEL 2048

// Largest depth limit that fits in a stack of stackBytes bytes (a reserve is
// kept for the frames outside the recursion), at most PARSER_MAX_DEPTH
int parserDepthLimitForStack(size_t stackBytes);

// FUNCTIONS DECLARATIONS
void controlNextToken(Parser *parser);
void ParserProgram(Parser *parser);

Parser *createParser(LexicalAnalyzer *lexicalAnalyzer);
void destroyParser(Parser *parser);

Block *ParserBlock(Parser *parser);
StatementTail *ParserStatementTail(Parser *parser);
Statement *ParserStatement(Parser *parser, unsigned int notNextToken);
IfStatement *ParserIfStatement(Parser *parser);
WhileStatement *ParserWhileStatement(Parser *parser);
ForStatement *ParserForStatement(Parser *parser);
FunctionDeclarationStatement *
ParserFunctionDeclarationStatement(Parser *parser);
PrintStatement *ParserPrintStatement(Parser *parser);
VariableDeclaration *ParserVariableDeclaration(Parser *parser);
Assignment *ParserAssignment(Parser *parser, Identifier *identifier);

Parameter *ParserParameter(Parser *parser);
Return *ParserReturnStatement(Parser *parser);
ParameterTail *ParserParameterTail(Parser *parser);
Expression *ParserExpression(Parser *parser);
ArithmeticExpression *ParserArithmeticExpression(Parser *parser);
Term *ParserTerm(Parser *parser);
Factor *ParserFactor(Parser *parser);
TermTail *ParserTermTail(Parser *parser);
ArithmeticExpressionTail *ParserArithmeticExpressionTail(Parser *parser);
OperatorRelational *ParserOperatorRelational(Parser *parser);
FunctionCall *ParserFunctionCall(Parser *parser, Identifier *identifier);
ArgumentTail *ParserArgumentTail(Parser *parser);

Location *cl(Parser *parser);
// void ParserParenthesis(Parser *parser); !TODO!

#endif // PARSER_H
