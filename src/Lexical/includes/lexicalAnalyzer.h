#ifndef LEXICALANALYZER_H
#define LEXICALANALYZER_H

#include "Token.h"
#include <stdio.h>

#define INITIAL_STATE 0
#define MAX_TERM_SIZE 1000

typedef struct {
  char *filePath;
  FILE *file;
  char *line;
  size_t lineLength; // bytes read for line (more than strlen with a NUL)
  unsigned long globalTokensCount;
  int newLine;
  size_t positionCount; // column (from 0); lines have no length limit
  unsigned int lineCount;
  unsigned short int isEOF;
  unsigned short int inBlockComment; // inside /* ... */ (may span lines)
  size_t tokenStart;                 // column (from 0) of the token being built
  // Where the open /* ... */ starts, for "Unterminated block comment"
  unsigned int commentLine;
  size_t commentColumn;
  char *commentText; // copy of the line holding the "/*"
} LexicalAnalyzer;

LexicalAnalyzer *createLexicalAnalyzer(const char *filePath);
void destroyLexicalAnalyzer(LexicalAnalyzer *lexicalAnalyzer);
Token nextToken(LexicalAnalyzer *lexicalAnalyzer);

#endif
