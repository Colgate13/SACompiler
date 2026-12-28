#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../Error/includes/Error.h"
#include "./includes/Scanners.h"
#include "./includes/Token.h"
#include "./includes/Utils.h"
#include "./includes/lexicalAnalyzer.h"

static void throwInvalidCharacter(LexicalAnalyzer *lexicalAnalyzer, char c) {
  static char message[64];
  unsigned char byte = (unsigned char)c;
  // A control or non-ASCII byte is shown as \xHH: printed raw it would be a
  // lone invalid UTF-8 byte or move the terminal cursor
  if (byte < 0x20 || byte >= 0x7F) {
    snprintf(message, sizeof(message), "Error: Invalid character '\\x%02X'",
             byte);
  } else {
    snprintf(message, sizeof(message), "Error: Invalid character '%c'", c);
  }
  throwLexicalError(1, message, lexicalAnalyzer->lineCount,
                    lexicalAnalyzer->positionCount, lexicalAnalyzer->line);
  exit(1);
}

// Appends one character to the token being built, refusing to overflow it
static void appendChar(LexicalAnalyzer *lexicalAnalyzer, char *term, char c) {
  size_t length = strlen(term);
  if (length + 1 >= MAX_TERM_SIZE) {
    throwLexicalError(1, "Error: Token too long", lexicalAnalyzer->lineCount,
                      lexicalAnalyzer->positionCount, lexicalAnalyzer->line);
    exit(1);
  }
  term[length] = c;
  term[length + 1] = '\0';
}

// The token keeps an exact-size copy; the MAX_TERM_SIZE work buffer is freed
static Token emitToken(unsigned short int type, char *term) {
  char *value = strdup(term);
  free(term);
  if (value == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }
  return constructToken(type, value);
}

// A NUL byte would end the line early and silently hide everything after it
static void rejectNulByte(const char *line, size_t length,
                          unsigned int lineIndex) {
  size_t visible = strlen(line);
  if (visible != length) {
    throwLexicalError(1, "Error: NUL byte in source", (int)lineIndex,
                      (int)visible, (char *)line);
  }
}

// A UTF-8 byte order mark at the start of the file is not source text (config
// files accept it too): it is dropped and does not count as a column
static void skipByteOrderMark(LexicalAnalyzer *lexicalAnalyzer) {
  char *line = lexicalAnalyzer->line;
  if (lexicalAnalyzer->lineLength >= 3 &&
      memcmp(line, "\xEF\xBB\xBF", 3) == 0) {
    memmove(line, line + 3, lexicalAnalyzer->lineLength - 3 + 1);
    lexicalAnalyzer->lineLength -= 3;
  }
}

Token nextStageState(LexicalAnalyzer *lexicalAnalyzer) {
  if (lexicalAnalyzer->newLine) {
    lexicalAnalyzer->positionCount = 0;
    lexicalAnalyzer->lineCount++;
  }

  char *term = calloc(MAX_TERM_SIZE, sizeof(char));

  if (term == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  unsigned short int currentState = INITIAL_STATE;
  unsigned short int numberHasDot = 0;
  const char *line = lexicalAnalyzer->line;
  // Set once per line by readLine: strlen() here would make each token cost
  // the length of the line. rejectNulByte() made the two lengths agree.
  size_t lineLength = lexicalAnalyzer->lineLength;

  // Goes one position past the '\0' so a token ending at the end of the line
  // still reaches its "emit" state (2, 4, 6).
  while (lexicalAnalyzer->positionCount <= lineLength + 1) {
    char currentChar = lexicalAnalyzer->positionCount <= lineLength
                           ? line[lexicalAnalyzer->positionCount]
                           : '\0';
    char nextChar = lexicalAnalyzer->positionCount < lineLength
                        ? line[lexicalAnalyzer->positionCount + 1]
                        : '\0';

    // Inside /* ... */: skip everything until "*/" (the comment may span lines)
    if (lexicalAnalyzer->inBlockComment) {
      if (currentChar == '*' && nextChar == '/') {
        lexicalAnalyzer->inBlockComment = 0;
        lexicalAnalyzer->positionCount += 2;
        continue;
      }
      if (isNewLine(currentChar) || isEOF(currentChar)) {
        free(term);
        return constructToken(TOKEN_TYPE_END_LINE, NULL);
      }
      lexicalAnalyzer->positionCount++;
      continue;
    }

    switch (currentState) {
    case INITIAL_STATE:
      lexicalAnalyzer->tokenStart = lexicalAnalyzer->positionCount;
      // Comments are skipped here, so the parser never sees them
      if (currentChar == '/' && nextChar == '/') {
        // "//": ignore the rest of the line
        free(term);
        return constructToken(TOKEN_TYPE_END_LINE, NULL);
      }
      if (currentChar == '/' && nextChar == '*') {
        lexicalAnalyzer->inBlockComment = 1;
        lexicalAnalyzer->commentLine = lexicalAnalyzer->lineCount;
        lexicalAnalyzer->commentColumn = lexicalAnalyzer->positionCount;
        free(lexicalAnalyzer->commentText);
        lexicalAnalyzer->commentText = strdup(line);
        if (lexicalAnalyzer->commentText == NULL) {
          fprintf(stderr, "Memory allocation error\n");
          exit(1);
        }
        lexicalAnalyzer->positionCount += 2;
        continue;
      }

      if (isIdentifierStart(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 1;
      } else if (isDigit(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 3;
      } else if (isOperator(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 5;
      } else if (isLogicalOperatorStart(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 18;
      } else if (isSemicolon(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 8;
      } else if (isComma(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 17;
      } else if (isSpace(currentChar)) {
        currentState = 0;
      } else if (isNewLine(currentChar)) {
        currentState = 9;
      } else if (isString(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 11;
      } else if (isRightParenthesis(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);

        currentState = 13;
      } else if (isLeftParenthesis(currentChar))

      {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 14;
      } else if (isRightBrace(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 15;
      } else if (isLeftBrace(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);
        currentState = 16;
      } else if (isEOF(currentChar)) {
        currentState = 9;
      } else {
        throwInvalidCharacter(lexicalAnalyzer, currentChar);
      }
      break;
    case 1:
      if (isIdentifierPart(currentChar)) {
        currentState = 1;
        appendChar(lexicalAnalyzer, term, currentChar);
      } else {
        currentState = 2;
      }
      break;
    case 3:
      // [0-9]+ ( "." [0-9]+ )? : at most one dot, and only if a digit follows
      if (isDigit(currentChar)) {
        currentState = 3;
        appendChar(lexicalAnalyzer, term, currentChar);
      } else if (currentChar == '.' && !numberHasDot && isDigit(nextChar)) {
        numberHasDot = 1;
        currentState = 3;
        appendChar(lexicalAnalyzer, term, currentChar);
      } else {
        currentState = 4;
      }
      break;
    case 5:
      // Two-character operators: only == != <= >=
      if (currentChar == '=' && (term[0] == '=' || term[0] == '!' ||
                                 term[0] == '<' || term[0] == '>')) {
        currentState = 7;
        appendChar(lexicalAnalyzer, term, currentChar);
      } else {
        currentState = 6;
      }
      break;
    case 18:
      // && and ||: a lone & or | is not an operator
      if (currentChar == term[0]) {
        currentState = 7;
        appendChar(lexicalAnalyzer, term, currentChar);
      } else {
        static char message[64];
        snprintf(message, sizeof(message),
                 "Error: Invalid character '%c' (did you mean '%c%c'?)",
                 term[0], term[0], term[0]);
        throwLexicalError(1, message, lexicalAnalyzer->lineCount,
                          (int)lexicalAnalyzer->tokenStart,
                          lexicalAnalyzer->line);
        exit(1);
      }
      break;
    case 11:
      if (isString(currentChar)) {
        appendChar(lexicalAnalyzer, term, currentChar);

        currentState = 12;
      } else if (isNewLine(currentChar) || isEOF(currentChar)) {
        // Reported at the opening quote, so the line end style (LF, CRLF,
        // CR) does not change the column
        throwLexicalError(
            1, "Error: Unterminated string", lexicalAnalyzer->lineCount,
            (int)lexicalAnalyzer->tokenStart, lexicalAnalyzer->line);
        exit(1);
      } else {
        currentState = 11;
        appendChar(lexicalAnalyzer, term, currentChar);
      }
      break;
    case 2:
      lexicalAnalyzer->positionCount--;
      return emitToken(TOKEN_TYPE_IDENTIFIER, term);
      break;
    case 4:
      lexicalAnalyzer->positionCount--;
      return emitToken(TOKEN_TYPE_NUMBER, term);
      break;
    case 6:
      lexicalAnalyzer->positionCount--;
      return emitToken(TOKEN_TYPE_OPERATOR, term);
      break;
    case 7:
      return emitToken(TOKEN_TYPE_OPERATOR, term);
      break;
    case 8:
      return emitToken(TOKEN_TYPE_SEMICOLON, term);
      break;
    case 9:
      free(term);
      return constructToken(TOKEN_TYPE_END_LINE, NULL);
      break;
    case 12:
      return emitToken(TOKEN_TYPE_STRING, term);
      break;
    case 13:
      return emitToken(TOKEN_TYPE_RIGHT_PARENTHESIS, term);
      break;
    case 14:
      return emitToken(TOKEN_TYPE_LEFT_PARENTHESIS, term);
      break;
    case 15:
      return emitToken(TOKEN_TYPE_RIGHT_BRACES, term);
      break;
    case 16:
      return emitToken(TOKEN_TYPE_LEFT_BRACES, term);
      break;
    case 17:
      return emitToken(TOKEN_TYPE_COMMA, term);
      break;
    default:
      throwInvalidCharacter(lexicalAnalyzer, currentChar);
    }

    lexicalAnalyzer->positionCount++;
  }

  free(term);
  return constructToken(TOKEN_TYPE_END_LINE, NULL);
}

// Returns the next token, never TOKEN_TYPE_END_LINE: blank lines, comment
// lines and line ends are consumed in a loop (not by recursion, so the number
// of lines is not bounded by the stack).
Token nextToken(LexicalAnalyzer *lexicalAnalyzer) {
  if (lexicalAnalyzer->globalTokensCount == 0 && !lexicalAnalyzer->line &&
      !lexicalAnalyzer->isEOF) {
    lexicalAnalyzer->line =
        readLine(lexicalAnalyzer->file, &lexicalAnalyzer->lineLength);

    // Empty file: no line to scan
    if (lexicalAnalyzer->line == NULL) {
      lexicalAnalyzer->isEOF = 1;
    } else {
      skipByteOrderMark(lexicalAnalyzer);
      rejectNulByte(lexicalAnalyzer->line, lexicalAnalyzer->lineLength,
                    lexicalAnalyzer->lineCount);
    }
  }

  for (;;) {
    if (lexicalAnalyzer->isEOF) {
      Token token = constructToken(TOKEN_TYPE_END, NULL);
      token.line = lexicalAnalyzer->lineCount;
      const char *last = lexicalAnalyzer->line;
      token.column = last != NULL ? (unsigned int)strcspn(last, "\r\n") + 1 : 1;
      return token;
    }

    Token token = nextStageState(lexicalAnalyzer);

    if (token.type != TOKEN_TYPE_END_LINE) {
      lexicalAnalyzer->newLine = 0;
      lexicalAnalyzer->globalTokensCount++;
      token.line = lexicalAnalyzer->lineCount;
      token.column = (unsigned int)lexicalAnalyzer->tokenStart + 1;
      return token;
    }

    size_t lineLength = 0;
    char *line = readLine(lexicalAnalyzer->file, &lineLength);

    if (line == NULL) {
      lexicalAnalyzer->isEOF = 1;

      if (lexicalAnalyzer->inBlockComment) {
        // Reported where the comment opens, with that line as the excerpt
        throwLexicalError(1, "Error: Unterminated block comment (missing */)",
                          (int)lexicalAnalyzer->commentLine,
                          (int)lexicalAnalyzer->commentColumn,
                          lexicalAnalyzer->commentText);
        exit(1);
      }
      // Keep the last line: END reports its position on it
      continue;
    }

    // lineCount is incremented when this line is scanned
    rejectNulByte(line, lineLength, lexicalAnalyzer->lineCount + 1);

    free(lexicalAnalyzer->line); // nothing else points to the previous line
    lexicalAnalyzer->line = line;
    lexicalAnalyzer->lineLength = lineLength;
    lexicalAnalyzer->newLine = 1;
  }
}

LexicalAnalyzer *createLexicalAnalyzer(const char *filePath) {
  FILE *attachFile = fopen(filePath, "r");

  if (attachFile == NULL) {
    fatalError("Lexical", "cannot open input file '%s': %s", filePath,
               strerror(errno));
  }

  LexicalAnalyzer *lexicalAnalyzer =
      (LexicalAnalyzer *)malloc(sizeof(LexicalAnalyzer));

  if (lexicalAnalyzer == NULL) {
    fprintf(stderr, "Memory allocation error\n");
    exit(1);
  }

  lexicalAnalyzer->filePath = strdup(filePath);
  lexicalAnalyzer->file = attachFile;
  lexicalAnalyzer->newLine = 0;
  lexicalAnalyzer->globalTokensCount = 0;
  lexicalAnalyzer->line = NULL;
  lexicalAnalyzer->lineLength = 0;
  lexicalAnalyzer->isEOF = 0;
  lexicalAnalyzer->lineCount = 0;
  lexicalAnalyzer->positionCount = 0;
  lexicalAnalyzer->inBlockComment = 0;
  lexicalAnalyzer->tokenStart = 0;
  lexicalAnalyzer->commentLine = 0;
  lexicalAnalyzer->commentColumn = 0;
  lexicalAnalyzer->commentText = NULL;

  return lexicalAnalyzer;
}

void destroyLexicalAnalyzer(LexicalAnalyzer *lexicalAnalyzer) {
  fclose(lexicalAnalyzer->file);
  free(lexicalAnalyzer->line);
  free(lexicalAnalyzer->commentText);
  free(lexicalAnalyzer);
}
