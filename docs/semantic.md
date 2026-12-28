# Semantic rules

> Mirrors `src/Semantic/Semantic.c`. The `SEM#xxx` IDs are **the same** ones passed to `logSemantic()` in the code.
> Diagram: [`semantic.svg`](images/semantic.svg).
> Syntax rules: [`grammar.md`](grammar.md).

![semantic analysis](images/semantic.svg)

**Status legend:** ✅ implemented · 🟠 partial · ⬜ not implemented

## Overview

`SemanticAnalysis()` creates the global scope and calls `analyzeStatement()` for every statement in the program.
Each statement type has its own `analyze*` function. Expressions are typed by
`inferExpressionType → inferArithmeticExpressionType → inferTermType → inferFactorType` (the same hierarchy as the grammar),
and every node visited records its type in the AST (see [Typed AST](#typed-ast)).

Every semantic error goes through `semanticError(location, format, ...)`, which prints the message and the position and calls `exit(1)`:

```
<SACompiler::Semantic> Error: Variable 'b' not declared
Position: example.code, Line 4, Column 1
```

Lines are printed 1-based (the lexer counts from 0), like lexical and syntax errors. The column is the start of the
token the node begins with, counted from 1 (`a = "x";` indented by two spaces reports `Column 3`).

## Rules

| ID | Construct | Check | Status |
|---|---|---|---|
| SEM#001 | `var T x;` | ❌ `x` already exists in **any** visible scope. ➕ inserts `x` (VARIABLE, `T`) in the current scope | ✅ |
| SEM#002 | `x = expr;` | ❌ `x` not declared. ❌ `x` is a function. ❌ the expression type does not fit `x` (`isAssignable`: same type, or int → double). Marks `x` as used | ✅ |
| SEM#003 | `if (cond) S [else S]` | ❌ `cond` is not `int`. Opens a new scope for `then` and another for `else` (none for an `else if`: the inner `if` opens its own) | ✅ |
| SEM#003 | `while (cond) S`, `for (init; cond; step) S` | ❌ `cond` is not `int` (same rule and message shape as `if`; a `for` without a condition is always true). `init` and `step` are assignments checked by SEM#002 in the enclosing scope. The body has a scope of its own and is inside the loop (SEM#019) | ✅ |
| SEM#003 | expression | the left side (and the right side, when there is a relational operator) is inferred **entirely** by `inferArithmeticExpressionType` | ✅ |
| SEM#004 | relational operator | ❌ string compared with a non-string. Result: `int`. Applies everywhere (if, assignment, print, return, arguments) | ✅ |
| SEM#005 | arithmetic operators | tables below. ❌ string with `- * / %`. ❌ `%` with double | ✅ |
| SEM#006 | identifier in an expression | ❌ not declared. Yields the symbol type and marks it as used | ✅ |
| SEM#007 | `print(expr);`, `write(expr);`, `eprint(expr);` | infers the expression type (`int`, `double` or `string`; a `void` call is rejected by SEM#022) | ✅ |
| SEM#008 | `fn T f(...) {...}` | ❌ `f` already exists. ➕ inserts `f` (FUNCTION, return type `T`) | ✅ |
| SEM#009 | parameters | ❌ duplicate parameter name. Parameters enter the function scope | ✅ |
| SEM#010 | function body | analyzes the statements in their own scope (with the parameters) | ✅ |
| SEM#011 | `return expr;` | ❌ outside a function. ❌ type does not fit the function return type (`isAssignable`, int → double ok) | ✅ |
| SEM#012 | `f(...)` | ❌ `f` not declared. ❌ `f` is not a function (`x(1)` with `x` a variable) | ✅ |
| SEM#013 | `f(...)` | ❌ number of arguments ≠ number of parameters | ✅ |
| SEM#014 | `f(...)` | ❌ an argument does not fit its parameter (`isAssignable`, int → double ok). The call has the return type of `f` | ✅ |
| SEM#015 | `f` used as a value | ❌ `r = f;` (function not called) | ✅ |
| SEM#016 | function body | ❌ some path ends without `return` (`blockAlwaysReturns`): `return` returns; a block returns if any of its statements returns; an `if` returns only with an `else` and both branches returning; a `while` / `for` never counts as returning. Not checked for a `void` function, which may fall off its end | ✅ |
| SEM#017 | unary `-x`, `+x`, `!x` | ❌ `-` / `+` on a string. ❌ `!` on anything but `int`. `-` / `+` keep the operand type, `!` yields `int` | ✅ |
| SEM#018 | numeric literal | ❌ an `int` literal above `2^(int.bits-1) - 1` (`2^(int.bits-1)` when it is the operand of a unary `-`, so the minimum is writable). ❌ a `double` literal that is not finite in `double.bits` (with `double.bits = 32` the source text is rounded once to a float, like `strtof` and C's `f` suffix, so a literal just below `FLT_MAX` + half an ulp is accepted and becomes `FLT_MAX`; the parser keeps this value in `Number.float_value`). The widths come from the configuration (`Semantic.intBits` / `doubleBits`, set by the driver; default 32 / 64). The message names the maximum, or the minimum for a negated literal. An `int` literal is checked as an `int` before any promotion, so `d = 200;` with `int.bits = 8` is rejected even when `d` is a `double`; the message suggests the double spelling (`200.0`) | ✅ |
| SEM#019 | `break;`, `continue;` | ❌ not inside a loop. Only loops of the same function count: a function body declared inside a loop starts outside any loop | ✅ |
| SEM#020 | `a && b`, `a \|\| b` | ❌ an operand is not `int`. Result: `int` (0 or 1) | ✅ |
| SEM#021 | `return` and `void` | ❌ `return expr;` in a `void` function. ❌ a bare `return;` in a non-void function. Sets `target_type` (`void` for a void function) | ✅ |
| SEM#022 | call used as a value | ❌ a call to a `void` function in an expression, a `print`, an assignment, an argument or a condition (`x = f();`). A void call is only a call statement | ✅ |
| SEM#023 | builtin names | ❌ a variable, function or parameter named like a builtin (`read_int`, `read_all`, `exit`, `fmt_fixed`, `sqrt`, `len`, `char_at`, `substr`, `chr`; see [Builtin functions](#builtin-functions)) | ✅ |
| (call statement) | `f(...);` | same rules as SEM#012 to #014; the return value is discarded | ✅ |
| (block) | `{ ... }` | opens a scope, analyzes every statement of the block and closes the scope | ✅ |
| ⬜ | unused variable | the `isUsed` field exists, but no warning is emitted | ⬜ |

## Builtin functions

Predeclared in every program. They are names, not keywords: a call goes through the ordinary call rules
(SEM#013 argument count, SEM#014 argument types, SEM#015 a builtin used without a call, SEM#022 a `void` builtin used
as a value), and a declaration of the same name is an error (SEM#023). The call node gets `builtin` set instead of
`declaration`.

| Builtin | Type | Runtime | Behavior |
|---|---|---|---|
| `read_int()` | `int` | `sa_read_int` | skips white space, reads an optional sign and decimal digits from stdin (like `scanf("%d")`); returns 0 at end of input or when no digit follows, leaving the non-digit unread |
| `read_all()` | `string` | `sa_read_all` | the rest of stdin (`""` at end of input) |
| `exit(int)` | `void` | `sa_exit` | flushes stdout and ends the program with that status |
| `fmt_fixed(double x, int digits)` | `string` | `sa_fmt_fixed` | exactly C `printf("%.*f", digits, x)` (glibc rounding, `-nan`, `inf`, `-0.00`); with `double.bits = 32` the float is widened to double first, as C does for printf. A negative `digits` panics |
| `sqrt(double)` | `double` | `sa_sqrt` / `sa_sqrtf` | IEEE square root (libm); `sqrt(-1)` is NaN, not a panic. `sa_sqrtf` with `double.bits = 32` |
| `len(string)` | `int` | `sa_str_len` | byte length (`len("└──")` is 9) |
| `char_at(string s, int i)` | `int` | `sa_str_char_at` | the byte at `i` as 0..255; panics (exit 101, with the line) when `i` is outside `[0, len)` |
| `substr(string s, int start, int count)` | `string` | `sa_substr` | a new string of `count` bytes from `start`; panics when `start < 0`, `count < 0` or `start + count > len` |
| `chr(int b)` | `string` | `sa_chr` | a 1-byte string; panics outside 1..255 (`chr(0)` too: strings are NUL-terminated) |

An `int` argument of a `double` parameter (`x` of `fmt_fixed`, `sqrt`) is promoted (`sqrt(2)` is valid). The panics go
through `sa_panic`, like a division by zero: `<file>:<line>: panic: <message>` on stderr and exit status 101.

## Type tables

**`+` and `-`** (`inferArithmeticExpressionType`)

| | int | double | string |
|---|---|---|---|
| **int** | int | double | string *(`+` only)* |
| **double** | double | double | string *(`+` only)* |
| **string** | string *(`+` only)* | string *(`+` only)* | string *(`+` only)* |

**`*`, `/` and `%`** (`inferTermType`)

| | int | double | string |
|---|---|---|---|
| **int** | int | double *(❌ `%`)* | ❌ |
| **double** | double *(❌ `%`)* | double *(❌ `%`)* | ❌ |
| **string** | ❌ | ❌ | ❌ |

**Relational** `== != < <= > >=` (`inferExpressionType`, SEM#004): int and double can be mixed,
string only with string, and the result is always `int` (there is no bool type).

**Logical** `&& ||` (SEM#020): both operands `int`, the result is `int` (0 or 1). `&&` binds tighter than `||`,
both are looser than the relational operators, and both are left-associative.

**`void`**: only the return type of a function (the parser rejects `var void x;` and a `void` parameter). A call to a
void function has type `void` and is accepted only as a call statement (SEM#022).

**Unary** (SEM#017): `-` and `+` accept `int` and `double` and keep the type; `!` accepts only `int` and yields `int`.

**Literals:** a number with `.` is `double`, without `.` is `int`. `"..."` is `string`.

**Assignment, `return` and arguments** (`isAssignable`): the type must match the expected one, with one exception:
`int` is promoted to `double` (`var double d; d = 1;`, `multiply(3, 2.0)`). The reverse (`double` → `int`) is an error.

## Scopes

- Linked stack of `SymbolTable` (`next` points to the enclosing scope). The global scope has `scopeLevel 0`.
- `pushScope` happens for: the body of a `while` / `for`, `then` and `else` of an if (not for an `else` that is itself an `if`, so a long else-if
  chain does not make the scope chain, and every lookup, as long as the chain), a `{}` block and a function body.
- `lookupSymbol` walks **every** scope. As a consequence:
  - **shadowing is not allowed**: redeclaring in an inner scope a name from an outer scope is an error;
  - variables and functions share one namespace (`fn int f` + `var int f` is an error).
- **Exception:** a parameter may have the name of a global (`fn int max(int a, int b)` with globals `a`/`b`).
  Parameters enter the function scope without a check against the outer scopes, and inside the function the parameter hides the global.
- Functions must be declared **before** they are called. Recursion works because the symbol is inserted before the body is analyzed.
- Variables with the same name in **sibling** scopes are allowed (e.g. `test` in the three branches of an if in `example.code`).

## Typed AST

The semantic analysis writes its results into the AST, so code generation never has to infer types again:

| Node | Field | Value |
|---|---|---|
| `Expression` | `inferred_type` | type of the expression (`int` for relational and logical expressions) |
| `ArithmeticExpression`, `Term` | `inferred_type` | type of the whole sum / product |
| `ArithmeticExpressionTail`, `TermTail` | `inferred_type` | type of the **partial** result up to that node, e.g. `"a" + 1 + 2.5` is `string` from the first `+` on |
| `Factor` | `inferred_type` | type of the factor (literal, variable, call, parenthesized expression, unary) |
| `Assignment` | `target_type` | declared type of the variable |
| `Return` | `target_type` | return type of the enclosing function |
| `FunctionCall` | `declaration` | the `FunctionDeclarationStatement` called (parameter types, return type) |
| `FunctionCall` | `builtin` | `BUILTIN_READ_INT` / `BUILTIN_READ_ALL` / `BUILTIN_EXIT` for a builtin call (`declaration` stays `NULL`), `BUILTIN_NONE` otherwise |

Every field starts as `TYPE_UNKNOWN` (or `NULL`) and is filled in by the analysis. An `int` expression in a place whose
target is `double` (`target_type`, or the parameter type through `declaration`) is where the generator inserts the
int → double promotion. The AST JSON written by the compiler shows the same information as `InferredType`, `TargetType`
and `ReturnType`, and the test suite fails if any of them is left `unknown` in a valid program.

## Known gaps

| # | Gap | Effect | Where |
|---|---|---|---|
| — | none open | | |

<!-- When a gap is found: add a row (next free ID is G10), set the Status column and add a note in utils/docgen/diagrams/semantic.dot -->

## For code generation

What is ready and what is still to be decided:

1. ✅ every expression node is typed (see [Typed AST](#typed-ast)): print format, int → double promotion and number-to-string
   conversion in `"str" + n` can be decided from the AST alone;
2. ✅ names: shadowing is forbidden, but sibling scopes may reuse a name with different types (the three `test` in
   `example.code`); the LLVM lowering keeps its own block-scoped variable table, so each declaration has its own storage
   ([`codegen.md`](codegen.md#lowering-srccodegenllvmllvmlowerc));
3. ✅ decided in [`codegen.md`](codegen.md#language-semantics-in-generated-code): `/` between ints truncates toward
   zero, `!x` is `x == 0`, `if (x)` / `while (x)` test `x != 0`, `&&` / `||` short-circuit.
