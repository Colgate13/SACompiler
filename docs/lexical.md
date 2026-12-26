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
- Cada token guarda uma cópia do tamanho exato do texto. O buffer de trabalho tem `MAX_TERM_SIZE` (1000) e um token maior dá `Token too long`.

## Tokens

| Token (`Token.h`) | id | Reconhece | Exemplo |
|---|---|---|---|
| `TOKEN_TYPE_IDENTIFIER` | 0 | `[a-zA-Z_][a-zA-Z0-9_]*`, **inclusive palavras-chave** | `num1`, `my_var`, `print` |
| `TOKEN_TYPE_NUMBER` | 1 | `[0-9]+` ou `[0-9]+.[0-9]+` (no máximo um ponto, seguido de dígito) | `42`, `3.14` |
| `TOKEN_TYPE_OPERATOR` | 2 | um de `= < > ! + - * / %`, ou um dos pares `==` `!=` `<=` `>=` | `+`, `==`, `-` |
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

Espaço, `\t` e `\r` são ignorados.

## Erros léxicos

| Mensagem | Quando |
|---|---|
| `Invalid character 'c'` | caractere fora do alfabeto (`.` solto, `[`, `:`, `'`, `@`…). `1.2.3` e `1.` caem aqui no `.` |
| `Unterminated string` | a linha acaba antes de fechar `"` |
| `Unterminated block comment (missing */)` | o arquivo acaba dentro de `/* ... */` |
| `Token too long` | identificador, número ou string com 1000 caracteres ou mais |

## Palavras-chave

O léxico **não** separa palavras-chave de identificadores. O parser compara o texto do token com
`keywords[]` em `src/Parser/Parser.c`:

`var` · `print` · `if` · `int` · `double` · `string` · `else` · `fn` · `return`

(`program` e `end`, da gramática v1, deixaram de ser palavras-chave e são identificadores comuns.)

## Comentários

São descartados **pelo léxico**, no estado 0, então o parser nunca os vê e eles valem em qualquer lugar:

- `//`: ignora o resto da linha.
- `/* … */`: ignora tudo até `*/`, inclusive várias linhas (flag `inBlockComment` no `LexicalAnalyzer`).
  O conteúdo **não** é tokenizado.
- Dentro de uma string (`"a // b"`) não são comentários.
- `a / b` continua sendo divisão: só `/` seguido de `/` ou `*` abre comentário.

## Limitações conhecidas

| # | Limitação | Onde |
|---|---|---|
| L7 | Linhas com mais de 1023 caracteres são lidas em pedaços pelo `fgets`, e cada pedaço conta como uma linha nova | `readLine` |

<!-- Ao corrigir uma limitação: remova a linha aqui E a nota em utils/docgen/diagrams/lexer.dot -->
