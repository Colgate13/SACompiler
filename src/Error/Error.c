#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unistd.h>

#include "./includes/Error.h"

// Colors only when stderr is a terminal. NO_COLOR (any value) disables them,
// CLICOLOR_FORCE (not "0") forces them.
static int useColor(void) {
  static int cached = -1;
  if (cached < 0) {
    const char *force = getenv("CLICOLOR_FORCE");
    if (getenv("NO_COLOR") != NULL) {
      cached = 0;
    } else if (force != NULL && *force != '\0' && strcmp(force, "0") != 0) {
      cached = 1;
    } else {
      cached = isatty(STDERR_FILENO) ? 1 : 0;
    }
  }
  return cached;
}

const char *errorColorStart(void) { return useColor() ? "\x1b[31m" : ""; }

const char *errorColorEnd(void) { return useColor() ? "\x1b[0m" : ""; }

void removeNewline(char *str) {
  if (str == NULL) {
    return;
  }
  // Strips "\n", "\r\n" or a lone "\r". Writes only when there is one:
  // callers may pass a string literal ("" at end of file)
  size_t end = strcspn(str, "\r\n");
  if (str[end] != '\0') {
    str[end] = '\0';
  }
}

void printArrow(int column) {
  for (int i = 0; i < column; i++) {
    fprintf(stderr, " ");
  }
  fprintf(stderr, "%s^%s\n", errorColorStart(), errorColorEnd());
}

_Noreturn void throwError(int code, char *message) {

  Error Error = {.code = code, .message = message};

  fprintf(stderr, "<SACompiler> Error: %d with message: %s\n", Error.code,
          Error.message);
  exit(Error.code);
}

_Noreturn void throwParserError(int code, char *message, int line, int column,
                                char *contentLine) {
  removeNewline(contentLine);
  ErrorMetadata errorMetadata = {
      .column = column, .line = line, .lexeme = contentLine};

  ParserError Error = {
      .code = code, .message = message, .metadata = errorMetadata};

  // Messages may end with their own '\n'; print exactly one
  int length = (int)strlen(Error.message);
  if (length > 0 && Error.message[length - 1] == '\n') {
    length--;
  }
  fprintf(stderr, "%s<SACompiler::Parser> Error (%d): %.*s\n",
          errorColorStart(), Error.code, length, Error.message);
  fprintf(stderr, "%sPosition: Line %d, Column %d\n", errorColorEnd(),
          Error.metadata.line + 1, Error.metadata.column);
  if (contentLine != NULL) {
    fprintf(stderr, "%s\n", contentLine);
    printArrow(Error.metadata.column - 1);
  } else {
    fprintf(stderr, "<end of file>\n");
  }

  exit(Error.code);
}

_Noreturn void throwLexicalError(int code, char *message, int line, int column,
                                 char *contentLine) {
  removeNewline(contentLine);
  ErrorMetadata errorMetadata = {
      .column = column, .line = line, .lexeme = contentLine};

  LexicalError Error = {
      .code = code, .message = message, .metadata = errorMetadata};

  fprintf(stderr, "%s<SACompiler::Lexical> Error (%d): %s\n", errorColorStart(),
          Error.code, Error.message);
  fprintf(stderr, "%sPosition: Line %d, Column %d\n", errorColorEnd(),
          Error.metadata.line + 1, Error.metadata.column + 1);
  fprintf(stderr, "%s\n", contentLine ? contentLine : "<end of file>");
  printArrow(Error.metadata.column);

  exit(Error.code);
}

static void vreportError(const char *component, const char *format,
                         va_list args) {
  fprintf(stderr, "%s<SACompiler::%s> Error: ", errorColorStart(), component);
  vfprintf(stderr, format, args);
  fprintf(stderr, "%s\n", errorColorEnd());
}

void reportError(const char *component, const char *format, ...) {
  va_list args;
  va_start(args, format);
  vreportError(component, format, args);
  va_end(args);
}

_Noreturn void fatalError(const char *component, const char *format, ...) {
  va_list args;
  va_start(args, format);
  vreportError(component, format, args);
  va_end(args);
  exit(1);
}
