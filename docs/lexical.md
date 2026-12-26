# Análise léxica

> Espelho de `src/Lexical/` (`lexicalAnalyzer.c`, `Scanners.c`, `Token.h`).
> Diagrama: [`lexer.svg`](images/lexer.svg).

![autômato léxico](images/lexer.svg)

## Como funciona

- O arquivo é lido **linha a linha** (`readLine`, até 1024 bytes por linha).
- `nextToken()` chama `nextStageState()`, que percorre a linha a partir de `positionCount`
  executando o autômato acima e devolve **um** `Token { type, value }`.
- `END_LINE` (fim de linha) faz `nextToken` ler a próxima linha e continuar. O parser nunca vê esse token.
- Estados de aceitação marcados com ↩ (2, 4, 6) **recuam uma posição**: o caractere que encerrou o token é relido.

## Tokens

| Token (`Token.h`) | id | Reconhece | Exemplo |
|---|---|---|---|
| `TOKEN_TYPE_IDENTIFIER` | 0 | `[a-zA-Z][a-zA-Z0-9]*`, **inclusive palavras-chave** | `num1`, `print`, `var` |
| `TOKEN_TYPE_NUMBER` | 1 | `[0-9][0-9.]*` | `42`, `3.14` |
| `TOKEN_TYPE_OPERATOR` | 2 | 1 ou 2 caracteres de `= < > ! + - * / %` | `+`, `==`, `//`, `/*` |
| `TOKEN_TYPE_SEMICOLON` | 3 | `;` | |
| `TOKEN_TYPE_STRING` | 6 | `"` … `"` (valor **inclui** as aspas) | `"Hello"` |
| `TOKEN_TYPE_RIGHT_PARENTHESIS` | 7 | `)` | |
| `TOKEN_TYPE_LEFT_PARENTHESIS` | 8 | `(` | |
| `TOKEN_TYPE_LEFT_BRACES` | 9 | `{` | |
| `TOKEN_TYPE_RIGHT_BRACES` | 10 | `}` | |
| `TOKEN_TYPE_COMMA` | 11 | `,` | |
| `TOKEN_TYPE_END_LINE` | 1002 | `\n` ou `\0` (interno) | |
| `TOKEN_TYPE_END` | 1001 | fim do arquivo | |
| `TOKEN_TYPE_ASSIGN`, `TOKEN_TYPE_KEYWORDS` | 4, 5 | *definidos mas nunca emitidos* | |

Espaço, `\t` e `\r` são ignorados. Qualquer outro caractere (`_`, `.` solto, `[`, `:`, `'`…) dispara
`throwLexicalError("Invalid character")`.

## Palavras-chave

O léxico **não** separa palavras-chave de identificadores. O parser compara o texto do token com
`keywords[]` em `src/Parser/Parser.c`:

`program` · `end` · `var` · `print` · `if` · `int` · `double` · `string` · `else` · `fn` · `return`

## Comentários

Também ficam a cargo do parser (`ParserStatement`):

- `//`: token OPERATOR `//`; o parser descarta tokens até a linha mudar.
- `/* … */`: token OPERATOR `/*`; o parser descarta tokens até achar `*/`.
  ⚠ O conteúdo do comentário **é tokenizado**, então um caractere inválido dentro dele quebra a compilação.
- Comentários só são reconhecidos **onde cabe um statement** (não no meio de uma expressão).

## Limitações conhecidas

| # | Limitação | Onde |
|---|---|---|
| L1 | `_` não é aceito em identificadores (`isLetter` não inclui `_`) | `Scanners.c` |
| L2 | O estado 3 aceita vários pontos: `1.2.3` vira NUMBER e o valor sai de `atof` | estado 3 |
| L3 | 5→7 junta **quaisquer** dois operadores: `a=-5` vira `=-` (use `a = -5`) | estado 5 |
| L5 | `lineCount` não é inicializado em `createLexicalAnalyzer`, então as linhas nos erros e na AST saem com lixo | `lexicalAnalyzer.c` |

<!-- Ao corrigir uma limitação: remova a linha aqui E a nota em utils/docgen/diagrams/lexer.dot -->
