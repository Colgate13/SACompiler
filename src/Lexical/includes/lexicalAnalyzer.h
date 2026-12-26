#ifndef LEXICALANALYZER_H
#define LEXICALANALYZER_H

#include "Token.h"
#include <stdio.h>

#define INITIAL_STATE 0
#define MAX_LINE_SIZE 1024
#define MAX_TERM_SIZE 1000

typedef struct {
  char *filePath;
  FILE *file;
  char *line;
  unsigned long globalTokensCount;
  int newLine;
  unsigned short int positionCount;
  unsigned int lineCount;
  unsigned short int isEOF;
  unsigned short int inBlockComment; // inside /* ... */ (may span lines)
  unsigned short int tokenStart;     // column (from 0) of the token being built
} LexicalAnalyzer;

LexicalAnalyzer *createLexicalAnalyzer(const char *filePath);
void destroyLexicalAnalyzer(LexicalAnalyzer *lexicalAnalyzer);
Token nextToken(LexicalAnalyzer *lexicalAnalyzer);

#endif
