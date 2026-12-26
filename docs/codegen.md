# Code generation

How SACompiler turns the typed AST into a native executable, the configuration that controls it,
the runtime library generated programs link against, and the observability built into every phase.

Status legend: ✅ implemented · 🟠 partial · ⬜ not implemented.

## Pipeline

```
file.code ─► lex ─► parse ─► sema ─► typed AST ─► Backend (LLVM) ─► LLVM IR ─► verify ─► optimize
                                                                                            │
           executable ◄── link (clang driver + libsa_rt.a + libc) ◄── object file ◄─ LLVMTargetMachine
```

| Phase | Code | Status | Notes |
|---|---|---|---|
| Driver (CLI, config, phase log) | `src/main.c`, `src/Driver/` | ✅ | options, `-C` / `--config`, dumps, `--stop-after`, `-v`, `--time-phases` |
| Back-end interface | `src/CodeGen/includes/Backend.h`, `src/CodeGen/CodeGen.c` | ✅ | `create` / `lower` / `optimize` / `emit` / `destroy` |
| LLVM back-end: module, target, `sa_main`, verify, optimize, emit | `src/CodeGen/LLVM/LLVMBackend.c` | ✅ | `.ll`, `.s`, `.o`; `LLVMVerifyModule` after lowering and after optimization |
| LLVM back-end: debug info (`-g`) | `src/CodeGen/LLVM/LLVMBackend.c`, `src/CodeGen/LLVM/LLVMLower.c` | 🟠 | compile unit, file, `sa_main` subprogram (line 1), a `DILocation` with the statement's line and column on every lowered instruction, `DIGlobalVariable`s for globals, `DILocalVariable`s (`#dbg_declare`) for locals, a `DILexicalBlock` per `{}` block and per `if` branch that is not a block; subprograms of user functions come with their lowering |
| LLVM back-end: statement and expression lowering | `src/CodeGen/LLVM/LLVMLower.c` | 🟠 | `print` of `int` and `double` (CG1, CG2); variable declarations, assignments and blocks; `if` / `else` and else-if chains (CG3); `int` and `double` literals, variable reads, `+ - * / %`, the six comparisons, unary `- + !`, int → double promotion, division-by-zero panic. Functions, returns and call statements, `string` operations, string literals and calls inside expressions are rejected with a positioned `CodeGen` error |
| Linking | `src/Driver/Link.c` | ✅ | `<linker words> obj libsa_rt.a -o out`, linker = the C compiler the Makefile built SACompiler with (`$(CC)`, `clang` by default); the command is split into words on blanks and run without a shell |
| Runtime library | `runtime/` | ✅ | `sa_print_*`, conversions, `sa_str_concat`, `sa_str_compare`, `sa_panic`, C `main` |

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
| `optimize(state)` | run the pipeline for `opt.level` (none at 0, `default<On>` otherwise), then verify |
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
`target_type`, and the function ticket will call it for arguments (parameter type) and returns (`target_type`).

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
block has no terminator yet, so a branch that ends in `return` (function ticket) stays valid. `if.end` is kept even
when no branch reaches it: the statements after the `if` are then dead code in a block without predecessors, which
is valid IR, but the function lowering must still terminate that block (`unreachable`, or the `ret` it adds anyway).
Branches never produce `phi` nodes themselves: variables live in memory and `mem2reg` builds the `phi`s
(`opt.level ≥ 1`). `LLVMVerifyModule` checks every module after lowering and after optimization, so a block without
terminator or a branch to a missing block is an internal compiler error, never a silent miscompilation.

The per-function state (function, entry block, last `alloca`, block depth, whether depth 0 declares globals, the
height of the variable stack and the enclosing DWARF scope) is one `FunctionContext` (`LLVMInternal.h`). Only
`llvmEnterFunction` / `llvmLeaveFunction` change it: entering saves the enclosing context and starts a fresh one,
leaving pops the function's variables and restores it. `sa_main` is entered with `globalScope = 1`; any other function
is entered with 0, so its parameters and top-level declarations are always locals in its own entry block.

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
| `int` → `double` | `sitofp`, guided by the typed AST: `target_type` in assignments (✅), the partial result type of `+ - * /` and the operand types of comparisons (✅), `target_type` of returns and the parameter type of arguments (with the function ticket). With `int.bits = 64` the conversion rounds to nearest like C (`2^53 + 1` → `9007199254740992.0`); with `double.bits = 32` it converts straight to `float` |
| `double` arithmetic | `fadd`, `fsub`, `fmul`, `fdiv`, `fneg` on `double` (`float` with `double.bits = 32`), IEEE 754 round-to-nearest, no fast-math flags. `x / 0.0` is `inf`, `-inf` or `nan`, never a panic; `%` on `double` is a semantic error (SEM#005). Unary `-` is `fneg`, so `-0.0` keeps its sign |
| `double` comparisons | like C: `fcmp oeq / olt / ole / ogt / oge` (false when an operand is NaN) and `fcmp une` for `!=` (true when an operand is NaN), then `zext` to `int` 0 / 1 |
| `double` literals | `LLVMConstReal` of `Number.double_value`; with `double.bits = 32`, of `Number.float_value` (the text rounded once by `strtof`), so a literal just below `FLT_MAX` + half an ulp is `FLT_MAX`, not infinity |
| Integer overflow | two's-complement wrapping in `int.bits`, like `-fwrapv`: `+`, `-`, `*` and unary `-` are emitted without `nsw` / `nuw`, so `-(-128)` with `int.bits = 8` is `-128` at run time, and the optimizer may not assume overflow away. Constant expressions follow the same rule (no compile error); only literals are range-checked (SEM#018) |
| `/` on `int` | truncates toward zero (`sdiv`); `%` is `srem` (sign of the dividend) |
| Division by zero | with `checks.div_zero = true` (default), integer `/` and `%` by zero call `sa_panic("division by zero", file, line)`; `file` is the source path as given on the command line and `line` the line where the divisor starts. With `checks.div_zero = false` the result is undefined (plain `sdiv` / `srem`, no check) |
| `INT_MIN / -1`, `INT_MIN % -1` | follow the wrapping rule: `INT_MIN / -1` is `INT_MIN` and `INT_MIN % -1` is `0`, never a trap. `sdiv` / `srem` on these operands are undefined in LLVM (and raise `SIGFPE` on x86), so the lowering guards them whatever `checks.div_zero` says: a divisor of `-1` is lowered as a wrapping negation (`/`) or `0` (`%`). A constant divisor other than `-1` and `0` needs no guard |
| String comparisons | `<`, `<=`, `>`, `>=`, `==`, `!=` on two `string` operands compare the **contents** byte by byte (unsigned, like `strcmp`), never the pointers: `icmp <op> (sa_str_compare(a, b)), 0`, yielding `int` 0 / 1 like any comparison |
| Nested functions | a function declared inside another may read and write the enclosing function's locals and parameters (the semantic analysis accepts it). It is lowered by lambda lifting: an `internal` LLVM function named `outer.inner`, with one hidden pointer parameter per captured variable (after the declared ones), so writes are shared with the enclosing frame in both directions. Functions are not values, so no closure outlives its frame and no heap environment is needed. Captures are passed through every call in scope, including recursive calls and calls from sibling nested functions |
| `"a" + 1` | the number is converted to a string directly, `int` in decimal (`sa_int_to_str`) and `double` with the format below (`sa_double_to_str`), then `sa_str_concat` |
| Comparisons | yield `int` 0 / 1 (`icmp` / `fcmp` + `zext`) |
| `!x` | same as `x == 0` |
| `if (x)` | the condition (`int`, SEM#003) is true when `x != 0` in `int.bits`; a comparison is branched on directly. Exactly one branch runs; the conditions of an else-if chain are evaluated in order and stop at the first true one, so a division by zero in a later condition or in a branch that does not run never panics. Each branch is a scope: a declaration that is the whole then or else statement is a local, even at the top level |
| Calls | call statements discard the value; nested and recursive calls are ordinary LLVM calls |

### Runtime library (`runtime/`)

Generated code never calls libc directly. Every service goes through an `sa_*` symbol declared in
[`runtime/include/sa_rt.h`](../runtime/include/sa_rt.h), so the runtime can be replaced by another standard
library that implements the same symbols: `SACompiler --runtime=<path/to/lib.a>`.

| Symbol | Purpose |
|---|---|
| `int32_t sa_main(void)` | defined by the generated code; its value is the exit status |
| `main` | defined by the runtime (`sa_rt_main.c`): calls `sa_main`, flushes stdout |
| `sa_print_int(int64_t)` | `print` of an `int`, followed by a newline |
| `sa_print_double(double)` | `print` of a `double` (format below), followed by a newline |
| `sa_print_float(float)` | same as `sa_print_double`, used with `double.bits = 32` |
| `sa_print_string(const char *)` | `print` of a `string`, followed by a newline |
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

**Memory.** Strings produced by conversions and concatenation are never freed by the generated code yet: a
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
| `opt.level` | `0`..`3` | `0` | LLVM optimization level (IR pipeline and code generator) |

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

## Command line

```
SACompiler [options] <file.code> [ast.json]
```

| Option | Meaning |
|---|---|
| `-o <path>` | output file (at most once); default: input name without directory and extension (`prog.code` → `prog`, `prog.ll`, `prog.s`, `prog.o`); an input without extension gives `<name>.out`; `-o -` writes IR or assembly to stdout. An output (given or default) or AST JSON path that names an input of the compilation (the source file, a `--config` file, or for executables the runtime library; same file, also through `./`, a symlink or a hard link) is refused before anything is written, like gcc's "input file is the same as output file" (GNU ld would delete the runtime library before failing) |
| `--emit=llvm\|asm\|obj\|exe` | artifact to produce (default `exe`) |
| `--stop-after=lex\|parse\|sema\|codegen` | last phase to run; no output file is written |
| `--dump=tokens,ast,typed-ast,llvm,asm` | print intermediate representations to stdout (comma list without empty items, repeatable) |
| `--time-phases` | phase timing table on stderr |
| `-v`, `--verbose` | phase log, configuration, back-end and link command on stderr |
| `-g` | DWARF debug information |
| `--config <file>`, `-C key=value`, `--print-config`, `-C help` | configuration (above) |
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
| tokens | `--stop-after=lex --dump=tokens`: `line:column TYPE value`, the start of the token, both counted from 1 (a separate lexer pass; during parsing the parser pulls tokens on demand) |
| AST | `--stop-after=parse --dump=ast` (JSON, `InferredType` is `unknown`) |
| typed AST | `--stop-after=sema --dump=typed-ast` (JSON with `InferredType`, `TargetType`, `ReturnType`) |
| LLVM IR | `--stop-after=codegen --dump=llvm`, or `--emit=llvm`; the IR printed is the verified (and optimized) module |
| assembly | `--dump=asm`, or `--emit=asm` |
| phases | `-v` (start / end of each phase, link command), `--time-phases` (table) |
| debugging the executable | `-g`, then `gdb ./prog` (with `int.bits = 8`, gdb's C printer shows every 1-byte integer as a number and a character, `3 '\003'`, as it does for C's own `_BitInt(8)`; `print/d` prints the number only) |

An invalid LLVM module is an internal compiler error: the verifier message is printed, and with `-v` the whole module too.

The parser pulls tokens from the lexer on demand, so lexing is timed inside `parse`; a separate `lex` row
appears only with `--dump=tokens` or `--stop-after=lex`, which run an extra lexing pass.

```
$ SACompiler --time-phases prog.code
phase         time (ms)
parse             0.024
sema              0.007
codegen           0.210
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
| execution tests: compile, run, compare stdout / exit / stderr, IR checks | `make test-run` |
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
```

- `compile-flags` is split like a POSIX shell does (`'...'` and `"..."` quote a value with spaces; no expansion). A
  case that runs the program may not set `-o`, `--emit` or `--stop-after` (the runner needs the executable); a case
  with `expect-compile-error` may.
- Every `expect-compile-error` line must be found in the compiler output, in order.
- A directive-like comment (`// expect-...:`, `// check-...:`, `// compile-...:`) with an unknown name fails the case,
  so a typo cannot disable a check; so does one of another shape (`//expect-output:` without the space,
  `// Expect-Output:`, `// expect_output:`, `// expect-output :`, `// expect-output:1`), and a second `expect-exit`. A run that finds no case fails (`SA_RUN_DIR=<dir>` selects another directory).

### Requirements for the lowering tickets

- ✅ (CG1) With `-g`, every lowered instruction carries a `DILocation` with the statement's line and column. Still
  open for the function ticket: each function gets its own `DISubprogram` with its real line (today only `sa_main`
  exists, with line and scope line 1, and the unit uses `DW_LANG_C`); at `opt.level > 0` the verifier rejects
  inlinable calls without a debug location.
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
- The function ticket must terminate the last block of a function when the lowering of its body leaves it without
  terminator (an `if.end` that no branch reaches when both branches return).
- The function ticket must call `convertValue` for arguments (parameter type) and returns (`target_type`), with
  execution tests for both (an `int` argument to a `double` parameter, an `int` value returned from a function
  returning `double`), and lower each function between `llvmEnterFunction(..., globalScope = 0, ...)` and
  `llvmLeaveFunction`, which give it its own entry block for allocas, block depth and scope in the variable table
  (parameters may hide a global of the same name).
- String comparisons and nested functions with captures must each come with execution tests (equal prefixes, empty
  strings, non-ASCII bytes; a nested function that writes a captured local, recursion inside a nested function, two
  nesting levels).
- The recursive lowering is bounded by the parser's nesting limit (`PARSER_MAX_DEPTH`, 100000); the compiler runs on a
  thread with a 256 MiB stack, and every level must stay within `PARSER_STACK_PER_LEVEL` (2 KiB) over all phases in
  an ASan build, so it needs no separate limit. A lowering that uses more stack per level must raise that constant
  (a `_Static_assert` in `main.c` checks that the thread still holds the limit).

## Known limitations

| ID | Limitation |
|---|---|
| C1 | strings created at run time (conversions, concatenation) are never freed |
| C2 | function declarations, returns and call statements, string literals, `string` operations (concatenation, comparison, `print`) and calls inside expressions are `CodeGen` errors ("... is not supported by the LLVM back-end yet"). Declaring, copying and reading `string` variables works |
| C4 | nesting is limited to 100000 levels (`PARSER_MAX_DEPTH`): nested statements, parentheses and unary operators, and the elements of one operator chain (`1 + 1 + ...`), argument list or parameter list each count one level, and so do the top-level statement and the outermost factor (so `print(` accepts 99998 nested parentheses, and 99998 nested blocks fit around a statement). An else-if chain is nested statements. Deeper source is a parser error, never a crash. When the 256 MiB compiler thread cannot be created (a low `ulimit -v`), the compiler runs on the main thread and lowers the limit to fit `RLIMIT_STACK` (2 KiB a level after a 256 KiB reserve; `-v` reports it), so deep source is still an error, not a stack overflow |
| C5 | the front-end never frees the AST, the tokens or the symbol tables (the process exits after compiling). `utils/tests/lsan.supp` suppresses those leaks by entry point and token values at `emitToken`, so a token leaked outside the parser would be hidden too. Follow-up ticket: the parser owns and frees the tokens it consumes, and the AST is freed after code generation; then the suppressions go away |
| C6 | front-end limits that restrict how `double` values can be written: there are no exponent literals (`1e300` is a parser error; write the digits, or compute the value), and a literal of 1000 characters or more is `Token too long` (`MAX_TERM_SIZE`, see [lexical.md](lexical.md)) |
