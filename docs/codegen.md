# Code generation

How SACompiler turns the typed AST into a native executable, the configuration that controls it,
the runtime library generated programs link against, and the observability built into every phase.

Status legend: ✅ implemented · 🟠 partial · ⬜ not implemented.

## Pipeline

```
file.code ─► lex ─► parse ─► sema ─► typed AST ─► Backend (LLVM) ─► LLVM IR ─► verify ─► optimize
                                                                                            │
           executable ◄── link (clang driver + libsa_rt.a + libm + libc) ◄── object file ◄─ LLVMTargetMachine
```

| Phase | Code | Status | Notes |
|---|---|---|---|
| Driver (CLI, config, phase log) | `src/main.c`, `src/Driver/` | ✅ | options, `-C` / `--config`, dumps, `--stop-after`, `-v`, `--time-phases` |
| Back-end interface | `src/CodeGen/includes/Backend.h`, `src/CodeGen/CodeGen.c` | ✅ | `create` / `lower` / `optimize` / `emit` / `destroy` |
| LLVM back-end: module, target, `sa_main`, verify, optimize, emit | `src/CodeGen/LLVM/LLVMBackend.c` | ✅ | `.ll`, `.s`, `.o`; `LLVMVerifyModule` after lowering and after optimization |
| LLVM back-end: debug info (`-g`) | `src/CodeGen/LLVM/LLVMBackend.c`, `src/CodeGen/LLVM/LLVMLower.c` | ✅ | compile unit, file, `sa_main` subprogram (line 1), a `DISubprogram` per user function (source name, line, return and parameter types), a `DILocation` with the statement's line and column on every lowered instruction, `DIGlobalVariable`s for globals, `DILocalVariable`s (`#dbg_declare`) for locals, parameters (with their argument number) and captured variables, a `DILexicalBlock` per `{}` block and per `if` branch that is not a block |
| LLVM back-end: statement and expression lowering | `src/CodeGen/LLVM/LLVMLower.c` | ✅ | every statement and expression of the language: `print` of every type (CG1, CG2, CG4); variable declarations, assignments and blocks (CG2); `if` / `else` and else-if chains (CG3); `while`, `for`, `break`, `continue`, short-circuit `&&` / `\|\|` and `void` functions (LF1); function declarations (nested ones lambda lifted), `return`, calls as expressions and statements (CG4); literals of every type, variable reads, `+ - * / %`, string concatenation, the six comparisons (strings by contents), unary `- + !`, int → double promotion, division-by-zero panic. The only `CodeGen` errors left are internal compiler errors |
| Linking | `src/Driver/Link.c` | ✅ | `<linker words> obj libsa_rt.a -lm -o out`, linker = the C compiler the Makefile built SACompiler with (`$(CC)`, `clang` by default); the command is split into words on blanks and run without a shell |
| Runtime library | `runtime/` | ✅ | `sa_print_*`, `sa_write_*`, `sa_eprint_*`, `sa_read_int`, `sa_read_all`, `sa_exit`, the LF3 builtins (`sa_fmt_fixed`, `sa_sqrt`, `sa_str_len`, ...), conversions, `sa_str_concat`, `sa_str_compare`, `sa_panic`, C `main` |

The C-emitting stub that used to live in `src/CodeGen/` was removed.

### Back-end interface

The front-end only sees `Backend` (`src/CodeGen/includes/Backend.h`): it hands over the typed AST and asks for
artifacts. A future SACompiler IR ("SIR") with its own passes, or any other target, is a new `Backend`
added to the table in `src/CodeGen/CodeGen.c`; the lexer, parser and semantic analysis do not change.
Linking belongs to the driver, not to the back-end.

| Function | Contract |
|---|---|
| `create(options)` | allocate the back-end state for a source file, configuration and `-g` |
| `lower(state, program)` | typed AST → back-end module, then verify it |
| `optimize(state)` | run the pipeline for `opt.level` (none at 0, `default<On>` otherwise), then verify (see [Optimization levels](#optimization-levels)) |
| `emit(state, artifact, path)` | write textual IR, assembly or an object file; path `-` = stdout (IR, assembly) |
| `destroy(state)` | free everything |

### Lowering (`src/CodeGen/LLVM/LLVMLower.c`)

`LLVMBackend.c` owns the module, the target machine, verification, optimization and emission; `LLVMLower.c` walks the
typed AST and builds IR into the current function (state shared through `includes/LLVMInternal.h`). The lowering
never infers types: it reads `inferred_type` / `target_type` set by the semantic analysis. Runtime functions are
declared on first use (`nounwind`; `sa_panic` also `noreturn cold`). Integer `/` and `%` are lowered as
`icmp eq d, 0` → `br` to a block that calls `sa_panic` and ends in `unreachable` (when `checks.div_zero` is on), then
`select (d == -1), 1, d` as the divisor and, for `/`, `select (d == -1), (0 - n), quotient`, so no undefined `sdiv` /
`srem` is ever emitted; a constant divisor other than `0` and `-1` gets a plain `sdiv` / `srem`. The expression
functions recurse once per nesting level and keep small frames (helpers that need arrays are `noinline`).

Variables are resolved by the lowering's own scope table (`VariableScope` in `includes/LLVMInternal.h`): a stack of
bindings (name, type, storage) with a hash table whose bucket chains run innermost first. A block remembers the stack
height and pops back to it at its closing brace, so a name declared in sibling blocks, possibly with different types,
gets separate storage, and a top-level declaration after a block may reuse a name the block used. The semantic
analysis has already rejected undeclared names and shadowing, so a failed lookup is an internal compiler error.
Top-level declarations (block depth 0 in `sa_main`) become globals; every other declaration becomes an `alloca`
placed after the previous one at the start of the entry block (one slot per declaration, whatever loop or branch it
is in later). A binary operator whose partial result is `double` (`TermTail` / `ArithmeticExpressionTail`
`inferred_type`) converts each `int` operand with `sitofp` first, so `1 / 2 + 0.5` divides integers and `1 / 2.0`
does not. One helper (`convertValue`) performs every implicit conversion from the AST types; assignments call it with
`target_type`, calls with the parameter type of each argument, and returns with their `target_type`.

**Functions.** Each `fn` is lowered when its declaration is reached, into an `internal` LLVM function, between
`llvmEnterFunction(..., globalScope = 0, ...)` and `llvmLeaveFunction`; the builder's block and debug location in the
enclosing function are restored afterwards, so a function declared in the middle of a block does not disturb the code
around it. Its symbol is `fn.<name>`, or `fn.<enclosing>.<name>` for a function nested in another (only the innermost
enclosing function is named, so symbols stay short at any depth; LLVM appends a number to a repeated symbol, for
example two `f` declared in sibling blocks become `fn.f` and `fn.f.1`). `.` cannot appear in an identifier, so no user
function clashes with a runtime symbol, `main`, `sa_main` or a global. Functions are `nounwind` (nothing unwinds:
the runtime is C without exceptions). The name is bound in the lowering's scope table before the body is lowered
(recursion) and stays visible until the end of the enclosing scope, like in the semantic analysis.

```
define internal i32 @fn.add(i32 %x, i32 %y) #0 {
entry:
  %x.addr = alloca i32          ; parameters are locals: alloca + store (mem2reg promotes them)
  %y.addr = alloca i32
  store i32 %x, ptr %x.addr
  store i32 %y, ptr %y.addr
  ...
  ret i32 %add
}
```

A call lowers each argument, converts it to its parameter type (`convertValue`, int → double), appends the callee's
captures and emits `call`. Arguments and the operands of every operator are evaluated left to right. A call statement
discards the value. `return e;` converts the value to the function's return type (`target_type`) and emits `ret`.
A `void` function has LLVM return type `void`; `return;` is `ret void`, a call to it has no name (`call void
@fn.f()`), and with `-g` its `DISubprogram` has no return type. A
statement that follows a terminator in the same block (code after a `return`) is lowered into a new block
`after.return` without predecessors, which is valid IR. When the body ends without a terminator (an `if.end` that no
branch reaches, or dead code after a return; SEM#016 guarantees no live path gets there) the block ends in
`unreachable`, except in a `void` function, which may fall off its end: there it ends in `ret void`.

**Nested functions** are lambda lifted. A function's captures are the variables of enclosing functions (locals and
parameters, never globals, which every function reaches directly) that it reads or writes, directly, from a function
nested in it, or through a call to a function declared outside it that has captures of its own (the call must pass
them on). They are appended to the LLVM parameters as `ptr nonnull` values, so writes are shared with the enclosing
frame in both directions:

```
fn int outer(int a) {               define internal i32 @fn.outer(i32 %a)
  var int x;                          ...  call i32 @fn.outer.inner(i32 5, ptr %x, ptr %a.addr)
  fn int inner(int b) {             define internal i32 @fn.outer.inner(i32 %b, ptr nonnull %x, ptr nonnull %a)
    x = x + b; return x + a;
  }
  return inner(5);
}
```

Captures are found before the body is lowered, so the function type is known for recursive calls. The analysis runs
in two steps and is linear in the size of the program, even for 20000 nested functions: (1) `freeNames` lists, once
per function and cached by declaration, the names its body uses without declaring them (variables, and called
functions other than itself; deduplicated by the pair name and callee declaration); a nested function contributes its own list, checked against the names declared before
it, instead of being scanned again; (2) at the declaration, the list is resolved in the scope table: a variable that
is not a global is captured, and a called function inherits its captures. Inside a lifted function each capture is a
binding whose storage is the pointer parameter; bindings also record the variable's *origin* (the global or `alloca`
of the function that declared it), so a call passes the right pointer for every capture of the callee: the caller's
own `alloca`, or the pointer the caller received the capture in. Only *direct* captures (variables the body, or a
body nested in it, uses by name) are bound by name; a capture inherited from a callee is reached by origin only, as it
may share its name with a different variable: in `fn int mid(int x) { fn int f() { return x + h(); } ... }`, `f`
uses `mid`'s parameter `x` and passes on `h`'s capture of an enclosing `x`, and `x` in `f` is `mid`'s. Captures are
bound before the parameters, so a parameter with the name of an enclosing local (the semantic analysis does not check
parameters against enclosing scopes) hides it, while calls to siblings that capture that local still receive it.
With `-g` only direct captures are described as variables.

With `-g` each function gets a `DISubprogram` with its source name and line (no linkage name, like a C function, so
`gdb` shows and breaks on `inner`, not `fn.outer.inner`), parameters are `DILocalVariable`s with `arg:`, and a captured
variable is a `DILocalVariable` declared on its pointer parameter, so `gdb` prints and writes the enclosing frame's
variable. The stores of the parameters carry no line, like clang's, so `break f` stops at the first statement with
the arguments in place.

**Strings.** A string literal is a private `unnamed_addr` constant with the bytes between the quotes (the lexer has
no escapes: a backslash is an ordinary byte, and a string cannot contain `"`). Literals are pooled by contents (CG5): every
use of the same text, in any function, refers to one `@.str…` constant, and `""` is the `@.str.empty` constant that
string variables start with, so the module does not rely on the optimizer to merge duplicates. `print` calls `sa_print_string`. `+` with a `string` partial result (`ArithmeticExpressionTail
inferred_type`) converts each operand that is not a string (`sa_int_to_str` after sign-extension to `int64_t`,
`sa_double_to_str`, or `sa_float_to_str` with `double.bits = 32`) and calls `sa_str_concat`; the result is a new heap
string that is never freed (C1). A comparison of two strings is `icmp <op> i64 (sa_str_compare(a, b)), 0`.

**Console I/O.** `print`, `write` and `eprint` share one lowering (`lowerPrint`, keyed by `PrintStatement.kind`): the
value goes to the `_int`, `_double` / `_float` (with `double.bits = 32`) or `_string` entry point of `sa_print_*`,
`sa_write_*` or `sa_eprint_*`. A builtin call (`FunctionCall.builtin`) is a runtime call: `read_int()` calls
`sa_read_int` and truncates its `int64_t` to `int.bits`, `read_all()` calls `sa_read_all` (a run-time string, C1),
and `exit(n)` sign-extends `n`, calls `sa_exit` (declared `noreturn`) and ends the block with `unreachable`; code
after it is dead and lowered into a block without predecessors, like code after a `return`. A builtin is not a free
name of the capture analysis.

**String and number builtins (LF3).** `fmt_fixed`, `sqrt`, `len`, `char_at`, `substr` and `chr` lower their
arguments in order: an `int` argument of a `double` parameter is promoted (`sitofp`), the other `int` arguments are
sign-extended to `int64_t`, and an `int64_t` result is truncated to `int.bits`. With `double.bits = 32`, `fmt_fixed`
widens its float to double (`fpext`, as C does for a float passed to printf) and `sqrt` calls `sa_sqrtf`. The functions
that can fail (`sa_fmt_fixed`, `sa_str_char_at`, `sa_substr`, `sa_chr`) take the source file and the call's line as
their last two arguments and panic through `sa_panic` themselves. `fmt_fixed`, `substr` and `chr` return run-time
strings (C1).

**Control flow.** `if` is lowered to basic blocks named after their role:

```
  <condition>                       ; may branch to div.zero panic blocks
  br i1 %cond, label %if.then, label %if.else   ; %if.end when there is no else
if.then:  <then statement>   br label %if.end
if.else:  <else statement>   br label %if.end   ; an else-if repeats the pattern here
if.end:   <statements after the if>
```

The condition is an `i1`: a comparison (`a < b`, `x == 0.5`) is branched on directly, without the `zext` to `int`
and the compare with 0 an expression would get; any other `int` condition is `icmp ne x, 0` in `int.bits`, so with
`int.bits = 8` a value that wraps to 0 is false. Each branch is a scope, as in the semantic analysis (SEM#003): a
declaration that is the whole then or else statement (`if (c) var int t; else var double t;`) is a local, even at
the top level of the program, and is popped after its branch; with `-g` such a branch gets a `DILexicalBlock` of its
own. An else-if chain is lowered in a loop, not by recursion, and all its branches fall through to one shared
`if.end`. Each block is moved to the end of the function when the lowering enters it, so the blocks of a nested `if`
appear inside their branch and `if.end` after the whole chain. A branch only gets its `br` to `if.end` when its last
block has no terminator yet, so a branch that ends in `return` stays valid. `if.end` is kept even when no branch
reaches it: the statements after the `if` are then dead code in a block without predecessors, which is valid IR, and
the function lowering ends it in `unreachable` when nothing else terminates it.
Branches never produce `phi` nodes themselves: variables live in memory and `mem2reg` builds the `phi`s
(`opt.level ≥ 1`). `LLVMVerifyModule` checks every module after lowering and after optimization, so a block without
terminator or a branch to a missing block is an internal compiler error, never a silent miscompilation.

**Loops.** `while` and `for` are lowered to basic blocks in the order of the source:

```
  br label %while.cond                     <init>  br label %for.cond
while.cond: <cond>                       for.cond: <cond>   ; no condition: br label %for.body
  br i1 %c, %while.body, %while.end        br i1 %c, %for.body, %for.end
while.body: <body>  br %while.cond       for.body: <body>   br label %for.step
while.end:                               for.step: <step>   br label %for.cond
                                         for.end:
```

The condition is an `i1`, exactly like an `if` condition. The body is a scope of its own, like an `if` branch (a
declaration in it is one `alloca` in the entry block, reset to its zero value on every iteration). `break` and
`continue` branch to the innermost loop's targets, kept on a stack (`LoopTarget` in `LLVMInternal.h`): `break` to
`while.end` / `for.end`, `continue` to `while.cond` / `for.step` (so a `for` runs its step). The statements after a
`break` or `continue` in the same block are dead code in an `after.return` block without predecessors. A function
declared inside a loop body never sees the enclosing loop's entries (SEM#019 rejects a `break` there). A loop with no
exit (`while (1) {}` without `break`) leaves `while.end` without predecessors, which is valid IR.

**Logical operators.** `a && b` and `a || b` short-circuit through branches and a `phi`, so the right side (and its
calls, division-by-zero checks, ...) runs only when the left side does not decide the result:

```
  <left as i1>   br i1 %l, label %logic.rhs, label %logic.end   ; || swaps the two targets
logic.rhs:  <right as i1>   br label %logic.end
logic.end:  %logic = phi i1 [ false, <left block> ], [ %r, <right block> ]   ; true for ||
```

Each side is converted to `i1` like a condition (a comparison directly, any other `int` as `icmp ne x, 0`). As a
condition the `phi` is branched on directly; as a value it is `zext` to an `int` 0 / 1.

The per-function state (function, entry block, last `alloca`, block depth, whether depth 0 declares globals, the
height of the variable stack and the enclosing DWARF scope) is one `FunctionContext` (`LLVMInternal.h`). Only
`llvmEnterFunction` / `llvmLeaveFunction` change it: entering saves the enclosing context and starts a fresh one,
leaving pops the function's variables and restores it. `sa_main` is entered with `globalScope = 1`; any other function
is entered with 0 (and its `FunctionInfo`), so its parameters and top-level declarations are always locals in its own
entry block.

With `-g`, a local's `#dbg_declare` record is inserted before the `store` that sets it to its zero value, never at the
end of the current block: it then always sits before any terminator a later statement adds, and it belongs to that
instruction's marker, which LLVM frees with the instruction. A record appended to a block that never gets a terminator
(lowering stops at an error) is not freed when the module is disposed.

## Language semantics in generated code

These rules are the contract for the lowering. Each one is covered by execution tests as it is implemented.

| Rule | Decision |
|---|---|
| Entry point | the program's top-level statements become `i32 @sa_main()`, returning 0; the runtime defines the C `main` |
| `int` | signed integer of `int.bits` bits (default `i32`) |
| `double` | IEEE `double` (`f64`), or `float` with `double.bits = 32` |
| Literals | checked by the semantic analysis against the configuration (SEM#018): an `int` literal must be at most `2^(int.bits-1) - 1`, or `2^(int.bits-1)` directly after a unary `-` (so `-128` is valid with `int.bits = 8`); a `double` literal must be finite in `double.bits`. Out-of-range literals are compile errors, never silently wrapped |
| `string` | pointer to a NUL-terminated byte string (`ptr`) |
| Globals | top-level variables are `internal` LLVM globals named `g.<name>` (`.` cannot appear in an identifier, so a variable called `sa_print_int`, `sa_main` or `main` never clashes with a runtime or C symbol), zero-initialized (`0`, `0.0`, `""`, the last a pointer to a private empty string) |
| Locals and parameters | `alloca` in the entry block plus `load` / `store`; `mem2reg` (from `opt.level ≥ 1`) promotes them to registers. A local is set to its zero value (`0`, `0.0`, `""`) where it is declared, every time the declaration runs, so reading it before an assignment is defined |
| Blocks | `{ ... }` opens a scope: its variables are visible to the statements and nested blocks after their declaration and disappear at `}`. The language forbids shadowing (SEM#001), but sibling blocks may declare the same name, even with different types; each declaration has its own storage |
| `int` → `double` | `sitofp`, guided by the typed AST: `target_type` in assignments and returns, the parameter type of arguments, the partial result type of `+ - * /` and the operand types of comparisons. With `int.bits = 64` the conversion rounds to nearest like C (`2^53 + 1` → `9007199254740992.0`); with `double.bits = 32` it converts straight to `float` |
| `double` arithmetic | `fadd`, `fsub`, `fmul`, `fdiv`, `fneg` on `double` (`float` with `double.bits = 32`), IEEE 754 round-to-nearest, no fast-math flags. `x / 0.0` is `inf`, `-inf` or `nan`, never a panic; `%` on `double` is a semantic error (SEM#005). Unary `-` is `fneg`, so `-0.0` keeps its sign |
| `double` comparisons | like C: `fcmp oeq / olt / ole / ogt / oge` (false when an operand is NaN) and `fcmp une` for `!=` (true when an operand is NaN), then `zext` to `int` 0 / 1 |
| `double` literals | `LLVMConstReal` of `Number.double_value`; with `double.bits = 32`, of `Number.float_value` (the text rounded once by `strtof`), so a literal just below `FLT_MAX` + half an ulp is `FLT_MAX`, not infinity |
| Integer overflow | two's-complement wrapping in `int.bits`, like `-fwrapv`: `+`, `-`, `*` and unary `-` are emitted without `nsw` / `nuw`, so `-(-128)` with `int.bits = 8` is `-128` at run time, and the optimizer may not assume overflow away. Constant expressions follow the same rule (no compile error); only literals are range-checked (SEM#018) |
| `/` on `int` | truncates toward zero (`sdiv`); `%` is `srem` (sign of the dividend) |
| Division by zero | with `checks.div_zero = true` (default), integer `/` and `%` by zero call `sa_panic("division by zero", file, line)`; `file` is the source path as given on the command line and `line` the line where the divisor starts. With `checks.div_zero = false` the result is undefined (plain `sdiv` / `srem`, no check) |
| `INT_MIN / -1`, `INT_MIN % -1` | follow the wrapping rule: `INT_MIN / -1` is `INT_MIN` and `INT_MIN % -1` is `0`, never a trap. `sdiv` / `srem` on these operands are undefined in LLVM (and raise `SIGFPE` on x86), so the lowering guards them whatever `checks.div_zero` says: a divisor of `-1` is lowered as a wrapping negation (`/`) or `0` (`%`). A constant divisor other than `-1` and `0` needs no guard |
| String comparisons | `<`, `<=`, `>`, `>=`, `==`, `!=` on two `string` operands compare the **contents** byte by byte (unsigned, like `strcmp`), never the pointers: `icmp <op> (sa_str_compare(a, b)), 0`, yielding `int` 0 / 1 like any comparison |
| Functions | `internal` LLVM functions `fn.<name>`; parameters are passed by value (assigning a parameter does not change the caller's variable) and live in `alloca`s; every type can be passed and returned (`string` as `ptr`). Arguments are evaluated left to right |
| Nested functions | a function declared inside another (or inside a block of the program) may read and write the enclosing function's locals and parameters (the semantic analysis accepts it). It is lowered by lambda lifting: an `internal` LLVM function named `fn.outer.inner`, with one hidden `ptr nonnull` parameter per captured variable (after the declared ones), so writes are shared with the enclosing frame in both directions. Functions are not values, so no closure outlives its frame and no heap environment is needed. Captures are passed through every call in scope, including recursive calls and calls from sibling nested functions |
| `"a" + 1` | the number is converted to a string directly, `int` in decimal (`sa_int_to_str`) and `double` with the format below (`sa_double_to_str`), then `sa_str_concat` |
| Comparisons | yield `int` 0 / 1 (`icmp` / `fcmp` + `zext`) |
| `!x` | same as `x == 0` |
| `if (x)` | the condition (`int`, SEM#003) is true when `x != 0` in `int.bits`; a comparison is branched on directly. Exactly one branch runs; the conditions of an else-if chain are evaluated in order and stop at the first true one, so a division by zero in a later condition or in a branch that does not run never panics. Each branch is a scope: a declaration that is the whole then or else statement is a local, even at the top level |
| Calls | call statements discard the value; nested and recursive calls are ordinary LLVM calls |
| `while (x)`, `for (i; x; s)` | the condition is tested like an `if` condition before every iteration; a `for` without a condition loops until a `break` (or a `return`). `continue` in a `for` runs the step, then the condition. `break` / `continue` act on the innermost loop |
| `&&`, `\|\|` | short-circuit, left to right: the right side is not evaluated when the left side is 0 (`&&`) or not 0 (`\|\|`), so `0 && 1/0` never panics. The result is `int` 0 / 1 |
| `void` functions | return nothing (`ret void`); `return;` returns early and the end of the body returns too. A void call is only a statement (SEM#022) |

### Runtime library (`runtime/`)

Generated code never calls libc directly. Every service goes through an `sa_*` symbol declared in
[`runtime/include/sa_rt.h`](../runtime/include/sa_rt.h), so the runtime can be replaced by another standard
library that implements the same symbols: `SACompiler --runtime=<path/to/lib.a>`.

| Symbol | Purpose |
|---|---|
| `int32_t sa_main(void)` | defined by the generated code; its value is the exit status |
| `main` | defined by the runtime (`sa_rt_main.c`): runs `sa_main` on a thread with a large stack (below), flushes stdout |
| `sa_print_int(int64_t)` | `print` of an `int`, followed by a newline |
| `sa_print_double(double)` | `print` of a `double` (format below), followed by a newline |
| `sa_print_float(float)` | same as `sa_print_double`, used with `double.bits = 32` |
| `sa_print_string(const char *)` | `print` of a `string`, followed by a newline |
| `sa_write_int/double/float/string` | `write`: same formats as `sa_print_*`, without a newline |
| `sa_eprint_int/double/float/string` | `eprint`: flushes stdout, then writes the value and a newline to stderr |
| `int64_t sa_read_int(void)` | `read_int()`: skips white space, reads an optional sign and decimal digits from stdin (saturated to the `int64_t` range; the code truncates to `int.bits`). At end of input or without a digit returns 0 and leaves the non-digit unread (a sign with no digit after it stays consumed, like `scanf`) |
| `char *sa_read_all(void)` | `read_all()`: the rest of stdin as a new heap string (`""` at end of input; a NUL byte in the input ends the string) |
| `sa_exit(int64_t)` | `exit(n)`: flushes stdout and exits with status `n` (`noreturn`) |
| `char *sa_fmt_fixed(double, int64_t digits, file, line)` | `fmt_fixed(x, digits)`: new heap string, exactly `printf("%.*f", digits, x)`; panics when `digits < 0` (or above `INT_MAX`) |
| `double sa_sqrt(double)`, `float sa_sqrtf(float)` | `sqrt(x)`: IEEE square root from libm (programs are linked with `-lm`); `sa_sqrtf` with `double.bits = 32` |
| `int64_t sa_str_len(const char *)` | `len(s)`: byte length |
| `int64_t sa_str_char_at(s, int64_t i, file, line)` | `char_at(s, i)`: the byte at `i` (0..255); panics outside `[0, len)` |
| `char *sa_substr(s, int64_t start, int64_t count, file, line)` | `substr(s, start, count)`: new heap string; panics when `start < 0`, `count < 0` or `start + count > len` |
| `char *sa_chr(int64_t b, file, line)` | `chr(b)`: new 1-byte heap string; panics outside 1..255 |
| `sa_int_to_str(int64_t)` | decimal representation (new heap string) |
| `sa_double_to_str(double)` | double format below (new heap string) |
| `sa_float_to_str(float)` | same as `sa_double_to_str`, used with `double.bits = 32` |
| `sa_str_concat(a, b)` | new heap string `a` followed by `b` |
| `sa_str_compare(a, b)` | `int64_t` -1 / 0 / 1: byte-wise comparison of the contents (unsigned, like `strcmp`); used by the string comparison operators |
| `sa_panic(msg, file, line)` | flushes stdout, prints `<file>:<line>: panic: <msg>` to stderr, exits with **101** |

ABI: `int` values are passed as `int64_t` (narrower ints are sign-extended), `double` values as C `double`
with `double.bits = 64` and as C `float` to the `_float` entry points with `double.bits = 32` (never widened, so
the digits printed are those of the configured width), `NULL` strings are treated as `""`.

**Double format.** The shortest decimal that reads back to the same value in the configured width (`0.1` prints
as `0.1` with both `double.bits = 64` and `32`); fixed notation when the decimal
exponent is in [-5, 16], always with at least one fractional digit (`2.0`, `0.1`, `-3.25`, `0.00001`);
scientific notation otherwise (`1e+20`, `1.5e-07`); `inf`, `-inf`, `nan`. Fixed notation is laid out from the
shortest digits, padded with zeros: `2.296050312770239e16` prints as `22960503127702390.0`, not as the 17 digits of
the binary value. The format is checked against Python's `repr` digits by a differential test during development
and by the cases in `utils/tests/runtime/test_sa_rt.c`.

**Program stack.** The language has no loops, so recursion is how a program iterates, and a recursion a million calls
deep is an ordinary program. On the default 8 MiB process stack such a program would depend on the optimization level:
`opt.level = 3` turns tail recursion and accumulator recursion (`return 1 + f(n - 1);`) into loops, while
`opt.level = 0` keeps every frame and crashed with `SIGSEGV`. The runtime's `main` therefore runs `sa_main` on its own
thread with a stack of `SA_RT_STACK_SIZE` (1 GiB on 64-bit targets, 256 MiB on 32-bit ones; the size Go allows a
goroutine). The stack is reserved with `mmap(MAP_NORESERVE)`: only the pages a program touches use memory. Below it
lies a 1 MiB inaccessible guard region, larger than any frame the compiler emits. A fault in the guard (an overflow)
is caught by a `SIGSEGV` handler running on an alternate signal stack: it flushes stdout, prints
`panic: stack overflow` to stderr and exits with **101**, like `sa_panic`, so the output printed before the overflow
is kept also when stdout is a pipe or a file. A fault anywhere else keeps the default action (`SIGSEGV`). Under
AddressSanitizer the handler reuses the alternate stack ASan installs on the thread. The flush in the handler is not
async-signal-safe; the process exits right after it and the overflow can only interrupt code on the program thread,
so it is a best effort. With `-O0` a frame of a small function is about 16 bytes, so 10 million nested calls fit
(`cg6qa_deep_tail_recursion_10m`, `deep_recursion_nontail_5m`); unbounded recursion that no level turns into a loop
overflows at every level after touching up to 1 GiB (`stack_overflow_panic`). If the stack cannot be reserved
(a low `ulimit -v`) the program stops with `<runtime>: panic: cannot reserve the program stack`. On glibc older
than 2.34 the program must be linked with `-pthread` (`--linker='cc -pthread'`).

Output order: stdout is flushed before every stderr write of the runtime (`sa_eprint_*`, `sa_panic`, the stack
overflow handler) and by `sa_exit`, so a program's two streams keep their order when both go to one file or pipe.

**Memory.** Strings produced by conversions, concatenation, `read_all`, `fmt_fixed`, `substr` and `chr` are never freed by the generated code yet: a
program that concatenates in a loop grows its memory. This is a known limitation (C1) until the memory model in
[`utils/proposals/memory-management.md`](../utils/proposals/memory-management.md) is implemented.

## Configuration

Like `rustc -C`, every code generation choice is a configuration key. Priority, lowest first: built-in defaults,
then the files given with `--config <file>` (repeatable: files are applied in command line order, so a later file
overrides an earlier one), then inline `-C key=value` settings (in any position on the command line).

| Key | Values | Default | Meaning |
|---|---|---|---|
| `int.bits` | `8`, `16`, `32`, `64` | `32` | width of `int` |
| `double.bits` | `32`, `64` | `64` | width of `double` (32 = IEEE single) |
| `checks.div_zero` | `true`, `false` | `true` | panic on integer division or modulo by zero |
| `opt.level` | `0`..`3` | `0` | LLVM optimization level (IR pipeline and code generator); `-O<n>` is a shortcut, see [Optimization levels](#optimization-levels) |

```ini
# sacompiler.cfg
int.bits = 16        # comments start with '#'
opt.level = 2
```

```sh
SACompiler --config sacompiler.cfg -C opt.level=3 prog.code   # opt.level = 3 wins
SACompiler -C help                                            # list the keys
SACompiler --config sacompiler.cfg --print-config             # effective configuration
```

Unknown keys, malformed lines and out-of-range values are errors that name their origin
(`sacompiler.cfg:3: unknown key 'foo'`, `-C int.bits=12: invalid value '12' for 'int.bits' (expected one of: 8, 16, 32, 64)`).
Every error in a file is reported before the compiler stops. Values are spelled exactly as listed: numbers are plain
decimal digits (`+32`, `032` are invalid), booleans are `true` / `false`. Config files may use LF, CRLF or CR-only line ends
(the same line reader as source files), may start with a UTF-8 byte order mark and have no line length limit; a NUL
byte (reading stops there) or a directory is an error. Control bytes in a key or value are shown as `\xHH` in
diagnostics.
Keys are rows of a table in `src/Driver/Config.c`: a new key (for example the future explicit types such as
`int16`) is one field in `CompilerConfig` and one row in that table.

## Optimization levels

`opt.level` (or its shortcut `-O0` .. `-O3`) selects two things in the LLVM back-end (`llvmOptimize` and
`codegenOptLevel` in `src/CodeGen/LLVM/LLVMBackend.c`):

| `opt.level` | IR passes (new pass manager, `LLVMRunPasses`) | Code generator (`LLVMCodeGenOptLevel`) |
|---|---|---|
| `0` | none: the module is emitted as lowered (`alloca` slots, no inlining) | `None` |
| `1` | `default<O1>` | `Less` |
| `2` | `default<O2>` | `Default` |
| `3` | `default<O3>` | `Aggressive` |

The pipeline runs with the module's `LLVMTargetMachine`, so target-specific cost models apply, and
`LLVMVerifyModule` checks the module again after it (a pipeline that produces invalid IR is an internal compiler
error). `--dump=llvm` and `--emit=llvm` print the optimized module. In the phase log the pipeline is its own phase,
`optimize`, after `codegen` (lowering): `-v` prints `optimize: start`, the level (`opt.level = 0 (no IR passes)` at
0) and `optimize: done`; `--time-phases` has an `optimize` row at every level.

`-O<n>` is exactly `-C opt.level=<n>`: it takes part in the inline settings in command line order, so the last of
`-O<n>` and `-C opt.level=<n>` wins, and both override every `--config` file. Only `-O0`, `-O1`, `-O2` and `-O3` exist;
`-O`, `-Os`, `-Oz`, `-Ofast` and `-O4` are errors (`unknown optimization option '-Os' (expected -O0, -O1, -O2 or
-O3)`).

With the default configuration the language has no undefined behavior for the optimizer to exploit: integer
overflow wraps (no `nsw` / `nuw` flags), `INT_MIN / -1` is guarded, and the division-by-zero check is a call to
`sa_panic`, a side effect that the optimizer may neither drop when the quotient is unused nor hoist out of a branch
that does not run (`cg6_div_zero_not_speculated`). Deep recursion runs on the large program stack and an overflow is
a deterministic panic ([Program stack](#runtime-library-runtime)). So every program that terminates prints the same
output, the same stderr and exits with the same status at every level: the execution suite runs every case at
`opt.level = 0` and `3` and compares the runs (see [Quality gate](#quality-gate)). Two exceptions (C8):

- with `checks.div_zero = false`, an integer division or modulo by zero is undefined (plain `sdiv` / `srem`); what it
  does may differ between levels (a `SIGFPE` at one level, an arbitrary value or a removed computation at another);
- a program that never terminates may stop in different ways: unbounded tail recursion (`return f(n + 1);`)
  overflows the stack at `opt.level = 0` (`panic: stack overflow`, exit 101, `stack_overflow_tail_o0`) but is a loop
  that never ends at `opt.level >= 1`, where tail calls are eliminated. Unbounded recursion that cannot become a loop
  panics with the same message at every level (`stack_overflow_panic`).

## Command line

```
SACompiler [options] <file.code> [ast.json]
```

| Option | Meaning |
|---|---|
| `-o <path>` | output file (at most once); default: input name without directory and extension (`prog.code` → `prog`, `prog.ll`, `prog.s`, `prog.o`); an input without extension gives `<name>.out`; `-o -` writes IR or assembly to stdout. An output (given or default) or AST JSON path that names an input of the compilation (the source file, a `--config` file, or for executables the runtime library; same file, also through `./`, a symlink or a hard link) is refused before anything is written, like gcc's "input file is the same as output file" (GNU ld would delete the runtime library before failing) |
| `--emit=llvm\|asm\|obj\|exe` | artifact to produce (default `exe`) |
| `--stop-after=lex\|parse\|sema\|codegen` | last phase to run; no output file is written. `codegen` includes the `optimize` phase (the IR passes of `opt.level`), so `--stop-after=codegen --dump=llvm` prints the optimized module; only emission and linking are skipped |
| `--dump=tokens,ast,typed-ast,llvm,asm` | print intermediate representations to stdout (comma list without empty items, repeatable) |
| `--time-phases` | phase timing table on stderr |
| `-v`, `--verbose` | phase log, configuration, back-end and link command on stderr |
| `-g` | DWARF debug information |
| `--config <file>`, `-C key=value`, `--print-config`, `-C help` | configuration (above) |
| `-O0`, `-O1`, `-O2`, `-O3` | shortcut for `-C opt.level=<n>` (last one wins); see [Optimization levels](#optimization-levels) |
| `--runtime=<path>` | runtime library; default `$SA_RUNTIME`, else `libsa_rt.a` next to the `SACompiler` binary |
| `--linker=<command>` | linker driver (default: the C compiler SACompiler was built with, `SA_LINKER` / `CC` in the Makefile). Split into words on blanks, with no shell and no quoting, so `--linker='clang -fuse-ld=lld'` passes `-fuse-ld=lld`; a path with spaces cannot be given |
| `-h`, `--help`, `--version` | usage and version; printed only when every other argument (options, `-C` values, `--config` files) is valid |
| 2nd positional argument | write the AST as JSON to that file (typed when sema ran); kept for compatibility |

Every error exits with status 1. A successful compilation prints nothing on stdout unless a dump is requested.
The input must be an existing file that is not a directory; `-` (standard input) is not supported. Output files are
written by the driver itself (the back-end emits into memory): a write error is a `CodeGen` diagnostic naming the
file, and a partially written file is removed. Anything written to stdout (dumps, `-o -`, `--print-config`,
`--help`) is flushed and checked before exiting, so a write error there (`> /dev/full`, a closed pipe) exits with 1.
Diagnostics are colored only when stderr is a terminal; `NO_COLOR` disables colors, `CLICOLOR_FORCE=1` forces them.
Positions are `Line L, Column C` with both counted from 1; the column is the **start** of the offending token.

## Observability

Each layer can be inspected on its own:

| Layer | How |
|---|---|
| tokens | `--stop-after=lex --dump=tokens`: one line per token, `line:column<TAB>TOKEN_TYPE_<NAME><TAB>value`, the start of the token, both counted from 1, ending with `TOKEN_TYPE_END <eof>` (a separate lexer pass; during parsing the parser pulls tokens on demand) |
| AST | `--stop-after=parse --dump=ast`: one JSON document, printed right after parsing, so every `InferredType` is `unknown` even when later phases run. Each `Location` has `FileName`, `line` and `column`, both counted from 1 like the diagnostics and the tokens |
| typed AST | `--stop-after=sema --dump=typed-ast`: the same JSON after semantic analysis, with `InferredType`, `TargetType`, `ReturnType` filled in (`int`, `double`, `string`); the 2nd positional argument writes the same document to a file |
| LLVM IR | `--stop-after=codegen --dump=llvm`, or `--emit=llvm` (identical text); the IR printed is the verified (and optimized) module, accepted by `llvm-as` |
| assembly | `--stop-after=codegen --dump=asm`, or `--emit=asm` (identical text), accepted by `llvm-mc` |
| phases | `-v` (`<phase>: start` / `<phase>: done (<ms> ms)` for `parse`, `sema`, `codegen`, `optimize`, `emit`, `link` in that order, the configuration, `opt.level`, back-end and link command), `--time-phases` (table on stderr: a `phase time (ms)` header, one row per phase that ran with 3 decimals, then `total`; `codegen` is the lowering, `optimize` the IR pipeline) |
| debug information | `-g`: DWARF 5 (see below) |
| debugging the executable | `-g`, then `gdb ./prog` (with `int.bits = 8`, gdb's C printer shows every 1-byte integer as a number and a character, `3 '\003'`, as it does for C's own `_BitInt(8)`; `print/d` prints the number only) |

Several dumps can be combined (`--dump=tokens,ast,typed-ast,llvm,asm`); they go to stdout in pipeline order and the
requested artifact is still written. A dump needs its phase to run: `--dump=typed-ast` needs `--stop-after=sema` or
later and `--dump=llvm` / `--dump=asm` need `--stop-after=codegen` or later (driver error otherwise). With
`--stop-after=<phase>` no file is written and `-o` / `--emit` are refused. Diagnostics, `-v` and `--time-phases` use
stderr only, so stdout carries nothing but the dumps.

### Debug information (`-g`)

`-g` builds DWARF 5 metadata through LLVM's `DIBuilder`: the module gets `!llvm.dbg.cu` with a `DICompileUnit`
(`language: DW_LANG_C`, `producer: "SACompiler <version>"`, `isOptimized` = `opt.level > 0`), a `DIFile` for the
source, the `Dwarf Version` and `Debug Info Version` module flags, a `DISubprogram` for `sa_main` and for each user
function, `DIGlobalVariable`s, `DILocalVariable`s (parameters with their argument number), a `DILexicalBlock` per
block and a `!dbg` `DILocation` (line, column) on every lowered instruction. Without `-g` the module has no debug
metadata and the object no `.debug_info`. The CLI suite checks this with the LLVM tools: the IR contains the nodes
above, `llvm-dwarfdump --verify` accepts the object at `-O0` and `-O2`, and the executable's `.debug_info` lists the
unit, functions and variables and its line table has rows for the source lines. (`llvm-dwarfdump --verify` on the
linked executable reports `.debug_str_offsets` entries: GNU ld merges string suffixes across compile units, here the
runtime's; the DWARF is read correctly by `gdb` and `llvm-dwarfdump`.)

An invalid LLVM module is an internal compiler error: the verifier message is printed, and with `-v` the whole module too.

The parser pulls tokens from the lexer on demand, so lexing is timed inside `parse`; a separate `lex` row
appears only with `--dump=tokens` or `--stop-after=lex`, which run an extra lexing pass.

```
$ SACompiler --time-phases prog.code
phase         time (ms)
parse             0.024
sema              0.007
codegen           0.210
optimize          0.004
emit              0.796
link             25.501
total            26.709
```

## Quality gate

`make check` runs everything below; CI (`.github/workflows/build-and-test.yml`) runs the same steps with the same
flags (`CFLAGS` and `ASAN_CFLAGS` are set to `-g -Wall -Wextra -Werror` for the whole job). Every compilation in the
test runners is killed after `SA_COMPILE_TIMEOUT` seconds (default 60) and fails its case, so a compiler that hangs
cannot block the suite.

| Gate | Command |
|---|---|
| build with `-Wall -Wextra -Werror` | `make CFLAGS="-g -Wall -Wextra -Werror"` |
| front-end suite (valid / invalid / types) | `make test-frontend` |
| command line, configuration, dumps, emission, linking | `make test-cli` |
| runtime unit tests, with ASan + UBSan | `make test-runtime` |
| execution tests: compile, run, compare stdout / exit / stderr, IR checks; every case at `opt.level = 0` and `3`, and both runs must agree | `make test-run` |
| the execution suite at every `opt.level` (`0 1 2 3`) | `make test-run-levels` (CI step; not part of `make check`) |
| execution tests linked with the runtime built with ASan + UBSan (`bin/asan/runtime/libsa_rt.a`, through `--linker='$(CC) -fsanitize=address,undefined'`): a sanitizer report of a program fails its case; the run-time string leaks (C1) are suppressed by allocation site in `utils/tests/lsan_exec.supp`, any other leak fails. `cli.sh` checks that the leaks are reported without the suppressions | `make test-run-sanitized` (part of `make test-asan`) |
| all suites with an ASan + UBSan compiler, LeakSanitizer on (front-end leaks suppressed by entry point (`ParserProgram`, `SemanticAnalysis`, ...) in `utils/tests/lsan.supp` (debt C5), so a leak in the driver, configuration or back-end fails even when its stack goes through AST helpers; token values are matched at their allocation site `emitToken`, because in deeply nested source their stack is longer than the 255 frames LeakSanitizer keeps) | `make test-asan` |
| the sanitizer compiler and the runtime unit tests with `-Werror` | `make check` passes `ASAN_CFLAGS="-g -Wall -Wextra -Werror"` |
| build and test with gcc (catches code that depends on clang's evaluation order) | CI only: `make CC=gcc ...` then `make CC=gcc test-frontend test-cli test-run` |
| formatting | `make format-check` |
| grammar | `make docs-check` |

Execution tests live in `utils/tests/run/*.code`; their directives are comments, so line numbers are not shifted:

```c
// expect-output: 42            one line of stdout, in order (none = empty stdout)
// expect-exit: 101             exit status (default 0)
// expect-stderr: panic         text the program's stderr must contain
// compile-flags: -C int.bits=16 -g
// check-ir: sdiv i32           text the --dump=llvm output must contain, in order
// expect-compile-error: msg    compilation must fail with this message
// stdin-file: data/in.txt      the program reads this file as stdin (default /dev/null)
// expect-output-file: out.txt  stdout must equal this file byte for byte (cmp)
// source: ../prog.code         compile this file instead of the case file
```

- Every case is compiled and run once per level of `SA_OPT_LEVELS` (default `0 3`; `make test-run-levels` uses
  `0 1 2 3`): the runner passes `-C opt.level=<n>` before the case's own flags. Each run must match the directives,
  and the runs must agree with each other (identical stdout, stderr and exit status, so a level that changes a panic
  message fails even when `expect-stderr` only checks part of it). A failing run is reported with its level
  (`run/x.code [O3]: ...`). A case whose `compile-flags` choose the level (`-C opt.level=<n>`, `-O<n>`, or a `--config` file
  with an `opt.level` line) runs once, with that level, and the runner adds no `-C opt.level` (which would override
  the file); `expect-compile-error` cases compile once, and `check-ir` is checked once, against the IR built
  with the case's own flags (so a check-ir case that does not choose a level checks the `opt.level = 0` IR).
- `compile-flags` is split like a POSIX shell does (`'...'` and `"..."` quote a value with spaces; no expansion). A
  case that runs the program may not set `-o`, `--emit` or `--stop-after` (the runner needs the executable); a case
  with `expect-compile-error` may.
- Every `expect-compile-error` line must be found in the compiler output, in order.
- `stdin-file`, `expect-output-file` and `source` take a path relative to the directory of the case file (or an
  absolute one); the data files of `utils/tests/run/` live in `utils/tests/run_data/`. Without `stdin-file` the
  program's stdin is `/dev/null`. `expect-output-file` compares with `cmp`, so a missing or extra final newline
  fails (the way to check `write` output), and it cannot be combined with `expect-output`. `source` compiles another
  file (also outside `utils/tests/run/`) while the directives stay in the case file. A missing, empty or unreadable
  path, a directory, or a second directive of the same name fails the case with the reason. All three work at every
  level, in the cross-level comparison and in `make test-run-sanitized`.
- A directive-like comment (`// expect-...:`, `// check-...:`, `// compile-...:`, `// stdin...:`, `// source...:`) with an unknown name fails the case,
  so a typo cannot disable a check; so does one of another shape (`//expect-output:` without the space,
  `// Expect-Output:`, `// expect_output:`, `// expect-output :`, `// expect-output:1`), and a second `expect-exit`. A run that finds no case fails (`SA_RUN_DIR=<dir>` selects another directory).

### Requirements for the lowering tickets

- ✅ (CG1) With `-g`, every lowered instruction carries a `DILocation` with the statement's line and column. ✅ (CG4)
  Each user function gets its own `DISubprogram` with its real line (`sa_main` keeps line 1; the unit uses
  `DW_LANG_C`); every call is built inside a statement, so it has a debug location and inlining at `opt.level > 0`
  verifies (`cg4_recursion_o3`, `cg4_matrix_i64_d32_o3`).
- ✅ (CG2) With `double.bits = 32`, literals are emitted from `Number.float_value` (the text rounded once with
  `strtof`), not from `double_value` converted to float, which rounds twice (`cg2_double32_literal_rounded_once`).
- ✅ (CG1) Integer overflow wraps: execution tests at every `int.bits` (`-(-128)` with `int.bits = 8`, `INT_MAX + 1`,
  `INT_MIN - 1`, products that overflow) at `opt.level = 0` and `3` (`cg1_overflow_wraps_*`); division and modulo by
  zero (panic, exit 101, `file:line` on stderr, also at `opt.level = 1..3` and with `-g`); `INT_MIN / -1` and
  `INT_MIN % -1` at every `int.bits`, `opt.level = 0` and `3`, `checks.div_zero` on and off
  (`cg1_int_min_div_minus1_*`). CG1 has no variables, so every operand is a constant and LLVM's IR builder folds the
  operations: the run-time paths (zero check, `-1` guard) are emitted for non-constant divisors but only exercised
  once variables exist. ✅ (CG2) The division, modulo, overflow and `INT_MIN / -1` cases are repeated with operands
  held in variables, at every `int.bits`, `opt.level = 0` and `3` and `checks.div_zero` on and off
  (`cg2_runtime_*`); at `opt.level = 0` the guards run (`cg2_runtime_guards_emitted` checks they are emitted). At
  `opt.level = 3` the optimizer may still fold values stored in internal globals; those cases check that it does not
  exploit undefined behavior.
- ✅ (CG3) `if` / `else`: execution tests for every branch shape (with and without else, inline and block branches,
  else-if chains with and without a final else, nested ifs and the dangling else, empty branches), every condition
  shape (non-zero and negative ints, the six comparisons, `!`, arithmetic, `double` and mixed comparisons with NaN),
  conditions in `int.bits = 8` and `64`, branch scopes, panics in conditions and branches (and none in branches that do
  not run), `-g` lexical blocks, IR shape (`cg3_ir_shape`) and a configuration matrix (`cg3_matrix_*`). `cli.sh`
  compiles and runs 99998 nested if / else (20000 under ASan) and a 20000-branch else-if chain (one `if.end`),
  checks that LLVM's `mem2reg` turns a variable written in both branches into a `phi`, and stops `gdb` in a branch.
- ✅ (CG4) Functions: the last block of a body without terminator ends in `unreachable` (`cg4_returns_in_branches`);
  arguments and returns call `convertValue` (`cg4_promotion_arguments`, `cg4_promotion_return`, also with
  `int.bits = 8` and `double.bits = 32`); each function is lowered between `llvmEnterFunction(..., globalScope = 0,
  ...)` and `llvmLeaveFunction` (parameters hide a global of the same name: `cg4_params_are_locals`). Recursion
  (fibonacci, factorial, 10000 calls deep), nested calls, call statements of every type, argument order, panics inside
  functions, IR shape, debug info and a configuration matrix have execution tests; `utils/examples/example.code` runs
  and its output is compared with `utils/examples/example.expected` at `opt.level = 0, 1, 3` and with `-g` (CLI suite,
  and CI). `cli.sh` compiles 20000 nested functions (5000 under ASan), 49999 nested calls (the parser's limit, also
  under ASan) and stops `gdb` in a nested function to read and write a captured variable.
- ✅ (CG4) String comparisons (`cg4_string_compare_*`: equal prefixes, empty strings, non-ASCII bytes) and nested
  functions with captures (`cg4_nested_captures`: a nested function that writes a captured local, recursion inside a
  nested function, two nesting levels, captures inherited through sibling calls; `cg4_nested_param_hides_capture`,
  `cg4_function_in_block_captures`, `cg4_inherited_capture_name_clash`: a direct capture and an inherited capture of
  different variables with the same name) have execution tests.
- ✅ (CG5) Strings: literals pooled by contents (`cg5_literal_pool`; `cli.sh` checks one constant per distinct text
  on 22001 literals), globals, parameters and returns (`cg5_string_globals_functions`), concatenation shapes and
  conversions (`cg5_string_concat_shapes`, `cg5_string_int64_extremes`), literal bytes without escapes
  (`cg5_string_contents`), byte-wise ordering (`cg5_string_compare_order`), panics inside a concatenation, recursion,
  block-local strings and a configuration matrix. Every execution case also runs linked with the sanitized runtime
  (`make test-run-sanitized`).
- ✅ (CG6) Optimization levels: `-O0` .. `-O3` (CLI suite: levels, precedence with `-C` and `--config`, invalid
  forms, the `optimize` phase in `-v` and `--time-phases`); every execution case runs at `opt.level = 0` and `3` with
  a cross-level comparison (`cli.sh` checks with wrapper compilers that a difference in stdout or stderr between the
  levels fails the case); IR checks that `-O3` inlines and folds (`cg6_o3_folds_and_inlines`), that `-O0` keeps
  `alloca` slots and calls (`cg6_o0_keeps_memory`) and that `-O1` promotes parameters (`cg6_o1_promotes_locals`);
  recursion the optimizer transforms (`cg6_recursion_mix`: tail and accumulator recursion 20000 deep, Ackermann,
  Collatz), evaluation order of side effects (`cg6_side_effect_order`), division checks that must not be speculated
  or dropped (`cg6_div_zero_not_speculated`) and strings and doubles (`cg6_strings_doubles`).
- ✅ (CG7) Observability: the CLI suite (`cg7:` cases) checks each dump with a real consumer: `--dump=tokens` line
  format, `--dump=ast` / `--dump=typed-ast` parsed as JSON (untyped vs. fully typed, lines counted from 1),
  `--dump=llvm` through `llvm-as` at `-O0` .. `-O3` with and without `-g`, `--dump=asm` through `llvm-mc`, the dumps
  equal to `--emit=llvm` / `--emit=asm`, every dump at once in pipeline order, `--stop-after` writing nothing, the
  phase order of `-v` and the rows of `--time-phases`, and DWARF (`-g` metadata in the IR, `llvm-dwarfdump --verify`
  on the object, functions, variables and line table of the executable). `llvm-as`, `llvm-mc` and `llvm-dwarfdump`
  from `llvm-config --bindir` are required by the suite.
- The recursive lowering is bounded by the parser's nesting limit (`PARSER_MAX_DEPTH`, 100000); the compiler runs on a
  thread with a 256 MiB stack, and every level must stay within `PARSER_STACK_PER_LEVEL` (2 KiB) over all phases in
  an ASan build, so it needs no separate limit. A lowering that uses more stack per level must raise that constant
  (a `_Static_assert` in `main.c` checks that the thread still holds the limit).

## Known limitations

| ID | Limitation |
|---|---|
| C1 | strings created at run time (conversions, concatenation, `read_all`, `fmt_fixed`, `substr`, `chr`) are never freed. `utils/tests/lsan_exec.supp` suppresses their leaks in `make test-run-sanitized` by the eight allocating runtime functions; remove it when the memory model frees them |
| C4 | nesting is limited to 100000 levels (`PARSER_MAX_DEPTH`): nested statements, parentheses and unary operators, and the elements of one operator chain (`1 + 1 + ...`), argument list or parameter list each count one level, and so do the top-level statement and the outermost factor (so `print(` accepts 99998 nested parentheses, and 99998 nested blocks fit around a statement). An else-if chain is nested statements. Deeper source is a parser error, never a crash. When the 256 MiB compiler thread cannot be created (a low `ulimit -v`), the compiler runs on the main thread and lowers the limit to fit `RLIMIT_STACK` (2 KiB a level after a 256 KiB reserve; `-v` reports it), so deep source is still an error, not a stack overflow |
| C5 | the front-end never frees the AST, the tokens or the symbol tables (the process exits after compiling). `utils/tests/lsan.supp` suppresses those leaks by entry point and token values at `emitToken`, so a token leaked outside the parser would be hidden too. Follow-up ticket: the parser owns and frees the tokens it consumes, and the AST is freed after code generation; then the suppressions go away |
| C6 | front-end limits that restrict how `double` values can be written: there are no exponent literals (`1e300` is a parser error; write the digits, or compute the value), and a literal of 1000 characters or more is `Token too long` (`MAX_TERM_SIZE`, see [lexical.md](lexical.md)) |
| C7 | the semantic analysis looks names up through every enclosing scope, so its time grows with the square of the nesting depth of functions and blocks (20000 nested functions take about 1.4 s in `sema`, against 60 ms in `codegen`). Code generation is linear |
| C8 | the cross-level guarantee of [Optimization levels](#optimization-levels) covers programs that terminate, with `checks.div_zero = true`: a division by zero with `checks.div_zero = false` is undefined, and a program that never terminates may overflow the stack at `opt.level = 0` (exit 101) but loop forever at higher levels, where tail calls become loops |
