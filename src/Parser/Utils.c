#include "./includes/Utils.h"
#include "../Error/includes/Error.h"

unsigned short int checkToken(Parser *parser, char *tokenType) {
  return strcmp(tokenTypeName(parser->token.type), tokenType);
}

unsigned short int checkValue(Parser *parser, char *value) {
  return tokenValueIs(parser, value) ? 0 : 1;
}

int tokenValueIs(Parser *parser, const char *value) {
  return parser->token.value != NULL && strcmp(parser->token.value, value) == 0;
}

void parserError(Parser *parser, const char *message) {
  const LexicalAnalyzer *lexer = parser->lexicalAnalyzer;
  // The current token is always the last one the lexer read, so the lexer's
  // line is the token's line; at end of file there is no line to show.
  char *content = NULL;
  if (parser->token.type != TOKEN_TYPE_END &&
      parser->token.line == lexer->lineCount) {
    content = lexer->line;
  }
  throwParserError(1, (char *)message, (int)parser->token.line,
                   (int)parser->token.column, content);
}

char *removeQuotes(char *str) {
  int i, j;
  for (i = 0, j = 0; str[i] != '\0'; i++) {
    if (str[i] != '\"') {
      str[j++] = str[i];
    }
  }
  str[j] = '\0';
  return str;
}

void logToken(Parser *parser) {
  if (LOGS == 1) {
    printf("Token: %s, value: %s\n", tokenTypeName(parser->token.type),
           parser->token.value);
  }
}

Location *cl(Parser *parser) {
  return createLocation(parser->lexicalAnalyzer->filePath, parser->token.line,
                        parser->token.column);
}
