#ifndef ERROR_H
#define ERROR_H

typedef struct {
  int line;
  int column;
  char *lexeme;
} ErrorMetadata;

typedef struct {
  int code;
  char *message;
  ErrorMetadata metadata;
} LexicalError;

typedef struct {
  int code;
  char *message;
  ErrorMetadata metadata;
} ParserError;

typedef struct {
  int code;
  char *message;
} Error;

void throwError(int code, char *message);

// Driver, configuration and back-end errors: prints
// "<SACompiler::component> Error: message" to stderr. fatalError exits with 1.
void reportError(const char *component, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
_Noreturn void fatalError(const char *component, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
void throwParserError(int code, char *message, int line, int column,
                      char *contentLine);
void throwLexicalError(int code, char *message, int line, int column,
                       char *lexeme);

#endif
