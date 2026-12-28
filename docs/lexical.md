# Lexical analysis

> Mirrors `src/Lexical/` (`lexicalAnalyzer.c`, `Scanners.c`, `Token.h`).
> Diagram: [`lexer.svg`](images/lexer.svg).

![lexer automaton](images/lexer.svg)

## How it works

- The file is read **line by line** (`readLine`): a line has no length limit (the column, `positionCount`, is a
  `size_t`) and ends at `\n`, `\r\n` or a lone `\r` (old Mac line ends), so line numbers are right for all three.
- `nextToken()` calls `nextStageState()`, which scans the line from `positionCount`
  running the automaton above and returns **one** `Token { type, value, line, column }`; `line` counts from 0 and
  `column` is the first character of the token, counted from 1 (for `END`, the end of the last line).
- `END_LINE` (end of line) makes `nextToken` read the next line and continue, in a loop (no recursion, so blank and
  comment lines are not limited by the stack). The parser never sees this token.
- Accepting states marked with ↩ (2, 4, 6) **step back one position**: the character that ended the token is read again.
- Each token keeps an exact-size copy of its text. The work buffer holds `MAX_TERM_SIZE` (1000) characters; a longer token is `Token too long`.

## Tokens

| Token (`Token.h`) | id | Matches | Example |
|---|---|---|---|
| `TOKEN_TYPE_IDENTIFIER` | 0 | `[a-zA-Z_][a-zA-Z0-9_]*`, **keywords included** | `num1`, `my_var`, `print` |
| `TOKEN_TYPE_NUMBER` | 1 | `[0-9]+` or `[0-9]+.[0-9]+` (at most one dot, followed by a digit) | `42`, `3.14` |
| `TOKEN_TYPE_OPERATOR` | 2 | one of `= < > ! + - * / %`, or one of the pairs `==` `!=` `<=` `>=` `&&` `\|\|` | `+`, `==`, `&&` |
| `TOKEN_TYPE_SEMICOLON` | 3 | `;` | |
| `TOKEN_TYPE_STRING` | 6 | `"` … `"` (the value **includes** the quotes) | `"Hello"` |
| `TOKEN_TYPE_RIGHT_PARENTHESIS` | 7 | `)` | |
| `TOKEN_TYPE_LEFT_PARENTHESIS` | 8 | `(` | |
| `TOKEN_TYPE_LEFT_BRACES` | 9 | `{` | |
| `TOKEN_TYPE_RIGHT_BRACES` | 10 | `}` | |
| `TOKEN_TYPE_COMMA` | 11 | `,` | |
| `TOKEN_TYPE_END_LINE` | 1002 | `\n` or `\0` (internal) | |
| `TOKEN_TYPE_END` | 1001 | end of file | |
| `TOKEN_TYPE_ASSIGN`, `TOKEN_TYPE_KEYWORDS` | 4, 5 | *defined but never emitted* | |

Space, `\t` and `\r` are skipped. Lines end at LF, CRLF or a lone CR. A UTF-8 byte order mark at the start of the
file is dropped and does not count as a column.

## Lexical errors

| Message | When |
|---|---|
| `Invalid character 'c'` | a character outside the alphabet (a lone `.`, `[`, `:`, `'`, `@`…). `1.2.3` and `1.` stop here at the `.`. A control or non-ASCII byte is shown as `'\xHH'` |
| `Invalid character '&' (did you mean '&&'?)` | a lone `&` or `\|` (state 18): only `&&` and `\|\|` are operators; reported at the character |
| `Unterminated string` | the line ends before the closing `"`; reported at the opening `"` |
| `Unterminated block comment (missing */)` | the file ends inside `/* ... */`; reported at the `/*`, with its line as the excerpt |
| `NUL byte in source` | a NUL byte in a line (reported at its position; otherwise it would hide the rest of the line). Reading stops at the first NUL byte, so a NUL stream such as `/dev/zero` fails at once |
| `Token too long` | an identifier, number or string of 1000 characters or more |

## Keywords

The lexer does **not** tell keywords from identifiers. The parser compares the token text with
`keywords[]` in `src/Parser/Parser.c`:

`var` · `print` · `if` · `int` · `double` · `string` · `else` · `fn` · `return` · `while` · `for` · `break` ·
`continue` · `void`

A keyword cannot name a variable, a function or a parameter: `var int if;` is the parser error
`Keyword 'if' cannot be used as a name` (such a name could never be used). Identifiers that only contain a
keyword (`iff`, `printer`) are ordinary names.

(`program` and `end`, from the first version of the grammar, are no longer keywords and are ordinary identifiers.)

## Comments

They are discarded **by the lexer**, in state 0, so the parser never sees them and they are valid anywhere:

- `//`: skips the rest of the line.
- `/* … */`: skips everything up to `*/`, across lines (`inBlockComment` flag in `LexicalAnalyzer`).
  The content is **not** tokenized.
- Inside a string (`"a // b"`) they are not comments.
- `a / b` is still a division: only `/` followed by `/` or `*` opens a comment.

## Known limitations

None at the moment (L7, lines longer than 1023 characters read in chunks, was fixed: `readLine` uses `getline`).

| # | Limitation | Where |
|---|---|---|

<!-- When a limitation is fixed: remove its row here AND the note in utils/docgen/diagrams/lexer.dot -->
