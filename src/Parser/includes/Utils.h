#ifndef PARSER_UTILS_H
#define PARSER_UTILS_H

#include "../../Lexical/includes/lexicalAnalyzer.h"
#include "./Ast.h"
#include "./Parser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned short int checkToken(Parser *parser, char *tokenType);
unsigned short int checkValue(Parser *parser, char *value);
// 1 when the current token's text is `value`; NULL-safe (end of file).
int tokenValueIs(Parser *parser, const char *value);
// Reports a syntax error at the start of the current token and exits.
_Noreturn void parserError(Parser *parser, const char *message);
char *removeQuotes(char *str);
void logToken(Parser *parser);
// Location of the current token (line from 0, start column from 1).
Location *cl(Parser *parser);

#endif
