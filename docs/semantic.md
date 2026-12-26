# Regras semânticas

> Espelho de `src/Semantic/Semantic.c`. Os IDs `SEM#xxx` são **os mesmos** usados em `logSemantic()` no código.
> Diagrama: [`semantic.svg`](images/semantic.svg).
> Regras de sintaxe: [`grammar.md`](grammar.md).

![análise semântica](images/semantic.svg)

**Legenda de status:** ✅ implementado · 🟠 parcial · ⬜ não implementado

## Visão geral

`SemanticAnalysis()` cria o escopo global e chama `analyzeStatement()` para cada statement do programa.
Cada tipo de statement tem uma função `analyze*`. Expressões são tipadas por
`inferExpressionType → inferArithmeticExpressionType → inferTermType → inferFactorType` (a mesma hierarquia da gramática).
Todo erro semântico passa por `semanticError(location, formato, ...)`, que imprime a mensagem e a posição e chama `exit(1)`:

```
<SACompiler::Semantic> Error: Variable 'b' not declared
Position: exemple.code, Line 4, Column 1
```

A linha já sai com o +1 (o léxico conta linhas a partir de 0), igual aos erros léxicos e de parser.

## Regras

| ID | Construção | Verificação | Status |
|---|---|---|---|
| SEM#001 | `var T x;` | ❌ `x` já existe em **qualquer** escopo visível. ➕ insere `x` (VARIABLE, `T`) no escopo atual | ✅ |
| SEM#002 | `x = expr;` | ❌ `x` não declarada. ❌ `x` é função. ❌ tipo da expressão não cabe em `x` (`isAssignable`: mesmo tipo, ou int → double). Marca `x` como usada | ✅ |
| SEM#003 | `if (cond) S [else S]` | ❌ `cond` não é `int`. Abre um escopo novo para `then` e outro para `else` | ✅ |
| SEM#003 | expressão | lado esquerdo (e o direito, se houver operador relacional) inferidos **por inteiro** com `inferArithmeticExpressionType` | ✅ |
| SEM#004 | operador relacional | ❌ string comparada com não-string. Resultado: `int`. Vale em qualquer lugar (if, atribuição, print, return) | ✅ |
| SEM#005 | operadores aritméticos | tabelas abaixo. ❌ string com `- * / %`. ❌ `%` com double | ✅ |
| SEM#006 | identificador em expressão | ❌ não declarado. Devolve o tipo do símbolo e marca como usado | ✅ |
| SEM#007 | `print(expr);` | infere o tipo da expressão (qualquer tipo é aceito) | ✅ |
| SEM#008 | `fn T f(...) {...}` | ❌ `f` já existe. ➕ insere `f` (FUNCTION, retorno `T`) | ✅ |
| SEM#009 | parâmetros | ❌ nome de parâmetro duplicado. Os parâmetros entram no escopo da função | ✅ |
| SEM#010 | corpo da função | analisa os statements num escopo próprio (com os parâmetros) | ✅ |
| SEM#011 | `return expr;` | ❌ fora de função. ❌ sem expressão. ❌ tipo não cabe no retorno da função (`isAssignable`, int → double ok) | ✅ |
| SEM#012 | `f(...)` | ❌ `f` não declarada. ❌ `f` não é função (`x(1)` com `x` variável) | ✅ |
| SEM#013 | `f(...)` | ❌ número de argumentos ≠ número de parâmetros | ✅ |
| SEM#014 | `f(...)` | ❌ argumento não cabe no parâmetro (`isAssignable`, int → double ok). O tipo da chamada é o tipo de retorno de `f` | ✅ |
| SEM#015 | `f` usada como valor | ❌ `r = f;` (função sem chamar) | ✅ |
| SEM#016 | corpo da função | ❌ algum caminho termina sem `return` (`blockAlwaysReturns`): `return` retorna; um bloco retorna se algum statement dele retorna; `if` só retorna com `else` e os dois ramos retornando | ✅ |
| (chamada solta) | `f(...);` | mesmas regras SEM#012 a #014; o valor de retorno é descartado | ✅ |
| (bloco) | `{ ... }` | abre um escopo, analisa todos os statements do bloco e fecha o escopo | ✅ |
| (unário) | `-x`, `+x`, `!x` | devolve o tipo do operando | 🟠 sem checagem (G3) |
| ⬜ | variável não usada | o campo `isUsed` existe, mas nenhum aviso é emitido | ⬜ |

## Tabelas de tipos

**`+` e `-`** (`inferArithmeticExpressionType`)

| | int | double | string |
|---|---|---|---|
| **int** | int | double | string *(só `+`)* |
| **double** | double | double | string *(só `+`)* |
| **string** | string *(só `+`)* | string *(só `+`)* | string *(só `+`)* |

**`*`, `/` e `%`** (`inferTermType`)

| | int | double | string |
|---|---|---|---|
| **int** | int | double *(❌ `%`)* | ❌ |
| **double** | double *(❌ `%`)* | double *(❌ `%`)* | ❌ |
| **string** | ❌ | ❌ | ❌ |

**Relacionais** `== != < <= > >=` (`inferExpressionType`, SEM#004): int e double podem ser misturados,
string só com string, e o resultado é sempre `int` (não existe tipo bool).

**Literais:** número com `.` é `double`, sem `.` é `int`. `"..."` é `string`.

**Atribuição, `return` e argumentos** (`isAssignable`): o tipo precisa ser igual ao esperado, com uma exceção: `int` é promovido para `double` (`var double d; d = 1;`, `multiply(3, 2.0)`). O caminho inverso (`double` → `int`) é erro.

## Escopos

- Pilha ligada de `SymbolTable` (`next` aponta para o escopo de fora). O global tem `scopeLevel 0`.
- `pushScope` acontece em: `then` e `else` do if, bloco `{}` e corpo de função.
- `lookupSymbol` percorre **todos** os escopos. Consequências:
  - **shadowing é proibido**: redeclarar no escopo interno um nome do escopo de fora é erro;
  - variáveis e funções dividem o mesmo namespace (`fn int f` + `var int f` dá erro).
- **Exceção:** parâmetros podem ter o mesmo nome de um global (`fn int max(int a, int b)` com globais `a`/`b`). Os parâmetros entram no escopo da função sem checagem contra os escopos de fora, e dentro da função o parâmetro esconde o global.
- Funções precisam ser declaradas **antes** da chamada. Recursão funciona porque o símbolo é inserido antes da análise do corpo.
- Variáveis com o mesmo nome em escopos **irmãos** são permitidas (ex.: `test` nos três ramos do if em `exemple.code`).

## Gaps conhecidos

| # | Gap | Efeito | Onde |
|---|---|---|---|
| G3 | o unário não valida o tipo | `-"abc"` e `!5.0` passam | `inferFactorType` |
| G7 | tipos inferidos não são gravados na AST | o codegen vai ter que re-inferir os tipos | todo o módulo |

<!-- Ao corrigir um gap: remova a linha aqui, atualize a coluna Status e a nota em utils/docgen/diagrams/semantic.dot -->

## Para o codegen

Antes de gerar código, o codegen vai precisar de:

1. o tipo de cada `Expression`, `Term` e `Factor` (G7), para escolher o formato do `print`, aplicar a promoção int → double (atribuição, `return` e argumentos) e converter números em `"str" + n`;
2. nomes únicos ou offsets por escopo (ex.: os três `test` irmãos);
3. semântica definida para `/` entre ints, `!` e a verdade de `if (int)` (≠ 0?).
