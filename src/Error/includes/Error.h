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

_Noreturn void throwError(int code, char *message);

// Driver, configuration and back-end errors: prints
// "<SACompiler::component> Error: message" to stderr. fatalError exits with 1.
void reportError(const char *component, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
_Noreturn void fatalError(const char *component, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
// Escape codes that start / end the red diagnostic header, or "" when stderr
// is not a terminal (or NO_COLOR is set; CLICOLOR_FORCE forces colors).
const char *errorColorStart(void);
const char *errorColorEnd(void);

// `line` counts from 0; `column` is the start of the offending token,
// counted from 1. `contentLine` NULL means end of file.
_Noreturn void throwParserError(int code, char *message, int line, int column,
                                char *contentLine);
// `line` counts from 0; `column` is the offending character, from 0.
_Noreturn void throwLexicalError(int code, char *message, int line, int column,
                                 char *lexeme);

#endif
