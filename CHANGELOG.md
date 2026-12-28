# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
The project has no tagged releases yet; changes accumulate under `Unreleased`.

## [Unreleased]

### Added

- String and number builtins (LF3): `fmt_fixed(double, int)` (exactly C `printf("%.*f")`, built on `snprintf`; a
  float is widened to double with `double.bits = 32`), `sqrt(double)` (IEEE, libm; `sqrtf` with `double.bits = 32`),
  `len(string)` (bytes), `char_at(string, int)` (byte 0..255), `substr(string, int, int)` and `chr(int)`. Out-of-range
  indexes, counts, bytes (including `chr(0)`) and negative digits panic through `sa_panic` with the call's line (exit
  101). Argument checks use SEM#013 / SEM#014 and the names are reserved by SEM#023. New runtime symbols
  `sa_fmt_fixed`, `sa_sqrt`, `sa_sqrtf`, `sa_str_len`, `sa_str_char_at`, `sa_substr` and `sa_chr`; programs are now
  linked with `-lm`. The new strings fall under C1 (suppressed in `lsan_exec.supp`).
- Console I/O (LF2): statements `write(expr);` (stdout, no newline) and `eprint(expr);` (stderr, newline), with the
  operand rules of `print` (new keywords; `PrintStatement.kind`, `"Keyword"` in the AST JSON), and the builtin
  functions `read_int()` (`scanf("%d")`-like, 0 at end of input or on a non-number), `read_all()` (rest of stdin) and
  `exit(int)` (flushes stdout). Builtins are predeclared names resolved by the call rules; declaring a variable,
  function or parameter with their name is an error (SEM#023). New runtime symbols `sa_write_*`, `sa_eprint_*`,
  `sa_read_int`, `sa_read_all` and `sa_exit`; stdout is flushed before every stderr write and before exiting.
  `read_all` strings fall under C1 (suppressed in `lsan_exec.supp`). The execution runner has three new directives:
  `// stdin-file:` (stdin of the program, `/dev/null` otherwise), `// expect-output-file:` (byte-exact stdout with
  `cmp`) and `// source:` (compile another file); paths are relative to the case, and a bad path fails the case.
- Control flow and logic (LF1): `while (cond) S`, `for ([i = e]; [cond]; [i = e]) S` (no condition means always true;
  `continue` runs the step), `break;` and `continue;`, short-circuit `&&` and `||` (new precedence levels above the
  relational operators; a chained relational stays an error) and `void` functions (`fn void f()`, `return;`, a void
  body may fall off its end). New keywords `while`, `for`, `break`, `continue`, `void`; a lone `&` or `|` is a lexical
  error; `void` is only a function return type. Loop conditions follow the `if` rule (SEM#003); new semantic rules
  SEM#019 (break / continue outside a loop), SEM#020 (`&&` / `||` operands must be `int`), SEM#021 (return value vs
  void function) and SEM#022 (a void call used as a value); SEM#016 does not apply to void functions. Loops are
  lowered to cond / body / step / end blocks with a break / continue target stack, `&&` / `||` through branches and
  a `phi`. The AST JSON has `WhileStatement`, `ForStatement`, `BreakStatement`, `ContinueStatement` and
  `LogicalExpression` nodes.
- Observability (CG7): the CLI suite checks every dump with a real consumer (`--dump=tokens` format, `--dump=ast` and
  `--dump=typed-ast` as JSON, `--dump=llvm` through `llvm-as` at every level with and without `-g`, `--dump=asm`
  through `llvm-mc`), combined dumps, `--stop-after`, the phase order of `-v`, the rows of `--time-phases`, and the
  DWARF of `-g` (`!DICompileUnit` and `!DILocation` in the IR, `llvm-dwarfdump --verify` on the object, functions,
  variables and line table of the executable). `docs/codegen.md` documents each dump's format and the debug info.
- Optimization levels (CG6): `-O0` .. `-O3`, shortcuts for `-C opt.level=<n>` (last one wins, in order with `-C`),
  run the LLVM new pass manager pipeline `default<On>`; the pipeline is its own `optimize` phase in `-v` and
  `--time-phases`. The execution suite runs every case at `opt.level = 0` and `3` (`SA_OPT_LEVELS`) and fails a case
  whose runs differ in stdout, stderr or exit status; `make test-run-levels` (also in CI) runs every level. Execution
  cases for inlining and folding, `alloca` promotion, optimized recursion, side-effect order and division checks that
  must not be speculated. The runtime runs `sa_main` on a thread with a 1 GiB lazily reserved stack
  (`SA_RT_STACK_SIZE`) behind a guard region, so deep recursion behaves the same at every level, and a stack overflow
  is a panic (`panic: stack overflow`, exit 101, stdout flushed) instead of a `SIGSEGV`. The execution runner also
  treats a `--config` file with an `opt.level` line as choosing the case's level. New limitation C8: the cross-level
  guarantee excludes non-terminating programs and division by zero with `checks.div_zero = false`.
- Code generation (CG5): string literals are pooled by contents (one private constant per distinct text, `""` shared
  with the initial value of string variables). New quality gate `make test-run-sanitized` (part of `make test-asan`):
  every execution case is linked with the runtime built with ASan + UBSan and fails on any sanitizer report; run-time
  string leaks (C1) are suppressed by allocation site (`utils/tests/lsan_exec.supp`). Execution cases for strings in
  globals, parameters and returns, concatenation shapes, literal bytes, byte-wise ordering, panics in concatenations,
  recursion, block-local strings and a configuration matrix.
- Code generation (CG4): functions and strings; every valid program now compiles to a native executable, and
  `utils/examples/example.code` runs with its output checked against `utils/examples/example.expected` (CLI suite and
  CI). Each function is an `internal` LLVM function (`@fn.<name>`, `@fn.<enclosing>.<name>` when nested) with its
  parameters in entry-block `alloca`s; arguments and returns are promoted int → double from the parameter type and the
  return's `target_type`; calls work as expressions and statements, nested and recursive. Nested functions read and
  write the enclosing function's locals and parameters through hidden pointer parameters (lambda lifting), also two
  levels deep, through sibling calls and in recursion; capture analysis is linear in the program size (each function's
  free names are listed once); only variables used by name are bound by name, so a capture inherited from a callee
  never hides a different variable with the same name. A function body that falls off its end (only dead code can, SEM#016) ends in
  `unreachable`; code after a `return` goes to a block without predecessors. Strings: literals (private constants),
  `print` (`sa_print_string`), concatenation with numbers converted directly (`sa_int_to_str`, `sa_double_to_str` /
  `sa_float_to_str`, `sa_str_concat`), comparisons of contents (`sa_str_compare`). With `-g`: a `DISubprogram` per
  function (source name, line, types), DWARF parameters, captured variables described through their pointer, so `gdb`
  breaks on `inner`, prints its arguments and writes a captured variable. Positioned "not supported yet" `CodeGen`
  errors are gone (limitation C2 closed).
- Code generation (CG3): `if` / `else`, inline or block branches, nested ifs and else-if chains, lowered to basic blocks
  (`if.then`, `if.else`, `if.end`). A comparison condition is branched on directly, any other `int` condition is tested
  against 0 in `int.bits`. Each branch is a scope (a declaration as the whole branch is a local, even at the top
  level). An else-if chain is lowered in a loop with one shared `if.end`, so 20000-branch chains compile in linear
  time; 99998 nested if / else compile within the stack budget. With `-g`, a branch that is not a block gets its own
  DWARF lexical block.
- Code generation (CG2): variables and doubles. Top-level variables are internal LLVM globals (`@g.<name>`,
  zero-initialized), variables declared in blocks are `alloca`s in the entry block set to their zero value where they
  are declared; blocks open a scope (sibling blocks may reuse a name with another type). Assignments, variable reads,
  `double` `+ - * /` (IEEE 754, no panic on `/ 0.0`), `double` comparisons (C's NaN rules), unary `-` on `double`
  (`fneg`), int → double promotion (`sitofp`) wherever the typed AST says so, `print(double)` (`sa_print_double`, or
  `sa_print_float` with `double.bits = 32`, whose literals come from the text rounded once). With `-g`: DWARF global and
  local variables and a lexical block per `{}`, so `gdb` prints them. Division, modulo, overflow and `INT_MIN / -1`
  are now tested with run-time operands at every `int.bits`.
- Code generation (CG1): `print` of `int` expressions compiles to a native executable: `int` literals sized by
  `int.bits`, `+ - *` with two's-complement wrapping, `/` truncating toward zero and `%` with the sign of the dividend,
  division and modulo by zero panic through `sa_panic` (`<file>:<line>: panic: division by zero`, exit 101) unless
  `checks.div_zero = false`, `INT_MIN / -1` and `INT_MIN % -1` never trap, comparisons yield `int` 0 / 1, unary `-`,
  `+` and `!`. With `-g` every instruction has the statement's line and column. Lowering lives in
  `src/CodeGen/LLVM/LLVMLower.c`; other statements remain positioned `CodeGen` errors.
- Execution test runner: a malformed directive (`//expect-output:`, `// Expect-Output:`, `// expect_output:`,
  `// expect-output :`) or a second `expect-exit` fails the case instead of being ignored.
- LLVM back-end skeleton behind a `Backend` interface (`src/CodeGen/`): module for the host target, `i32 @sa_main()`,
  `LLVMVerifyModule` after lowering and optimization, `default<On>` pipelines, emission of `.ll`, `.s` and `.o`,
  DWARF compile unit with `-g`. Statements are not lowered yet and are reported as `CodeGen` errors.
- Runtime library `runtime/` (`bin/libsa_rt.a`): `sa_print_int`, `sa_print_double`, `sa_print_float`,
  `sa_print_string`, `sa_int_to_str`, `sa_double_to_str`, `sa_float_to_str`, `sa_str_concat`, `sa_panic` and the C
  `main`; replaceable with `--runtime`. Floating point values print as the shortest decimal of their configured width.
- Linking of executables with the C compiler the Makefile built SACompiler with (`CC`, `clang` by default; `SA_LINKER`
  at build time or `--linker` at run time to change it).
- Command line: `-o`, `--emit`, `--stop-after`, `--dump` (tokens, ast, typed-ast, llvm, asm), `--time-phases`, `-v`,
  `-g`, `--help`, `--version`.
- Configuration: `--config <file>` and `-C key=value` with `int.bits`, `double.bits`, `checks.div_zero`, `opt.level`;
  `-C help` and `--print-config`. `--config` may be repeated (files layered in order); config files accept CRLF, a
  UTF-8 BOM and lines of any length.
- Integer and double literals must fit the configured `int.bits` / `double.bits` (SEM#018).
- The input must be an existing file that is not a directory (`-` is refused); errors name the file. Write errors
  on output files and on stdout (dumps, `-o -`, `--print-config`, `--help`, the AST JSON file) exit with 1 and a
  diagnostic, never with LLVM's fatal error.
- Diagnostics are colored only when stderr is a terminal (`NO_COLOR`, `CLICOLOR_FORCE`).
- `make test-asan` runs LeakSanitizer; front-end leaks are suppressed by entry point in `utils/tests/lsan.supp`.
- Fixed: the semantic analysis leaked the copy of the file name of every symbol when its scope closed (found by
  LeakSanitizer through 99997 nested blocks, whose stacks are too deep for the entry-point suppressions).
- Fixed: the AST JSON writer leaked the location of every `Term` and the object of an empty statement list.
- Fixed: statement positions were taken after the statement was parsed when SACompiler was built with gcc (C leaves
  the evaluation order of call arguments unspecified). CI now also builds and tests with gcc.
- Nesting is limited to 100000 levels (`PARSER_MAX_DEPTH`); deeper source, very long operator chains or argument lists
  are a parser error instead of a stack overflow. The compiler runs on a thread with a 256 MiB stack; when that thread
  cannot be created, the limit is lowered to fit the main thread's stack (`getrlimit`) instead of risking a crash.
- An `else if` no longer opens a scope of its own, so the semantic analysis of a long else-if chain is linear, not
  quadratic.
- Fixed: a nested `if` without `else` as the then-branch (`if (a) if (b) x;`) was a parser error.
- Fixed: lines longer than 1023 characters were read in chunks (wrong line numbers, tokens cut in two; L7).
- Fixed: a line longer than 65535 bytes made the lexer loop forever or re-read the line (the column was an
  `unsigned short`); columns are now `size_t` and the lexer no longer calls `strlen` once per token.
- `--help`, `--version` and `-C help` no longer ignore invalid arguments given with them; `-o` given twice and an
  empty item in a `--dump` list (`tokens,,ast`, a leading or trailing comma) are errors.
- Fixed: a NUL byte in the source silently dropped the rest of its line; it is now the lexical error
  `NUL byte in source`. CR-only (old Mac) line ends are line ends, not one long line.
- Fixed: with `double.bits = 32` a literal just below `FLT_MAX` + half an ulp was rejected (double rounding); the text
  is now rounded once with `strtof` (`Number.float_value`).
- `-o` (or the AST JSON path) naming a `--config` file or the runtime library is refused before anything is written.
- `--linker` is split into words on blanks (no shell), so `--linker='clang -fuse-ld=lld'` works.
- `sa_panic` leaves out an unknown location instead of printing `:-1:`.
- The temporary object file is removed even when the driver stops on a fatal error.
- Execution test runner: every `expect-compile-error` line is checked, `compile-flags` is split with shell quoting,
  output-changing flags in a run case, unknown directives, missing files and an empty run are errors.
- `make check` builds the sanitizer compiler and the runtime unit tests with `-Werror` (`ASAN_CFLAGS`).
- Test suites: command line (`make test-cli`), runtime unit tests (`make test-runtime`), execution tests in
  `utils/tests/run/` (`make test-run`); `make test` runs them all, `make test-asan` runs them with sanitizers,
  `make check` is the full quality gate. CI installs LLVM 19 and runs the gate, including `make format-check`.
- `docs/codegen.md`: code generation design, runtime ABI, configuration, CLI and observability. The contract fixes
  integer overflow (wrapping), `INT_MIN / -1` and `INT_MIN % -1` (no trap), string comparisons (contents, through
  `sa_str_compare`) and nested functions that capture enclosing variables (lambda lifting).
- Runtime: `sa_str_compare` (byte-wise comparison of string contents).
- Fixed: an AST JSON path naming the runtime library (`--runtime`, `$SA_RUNTIME` or the default `libsa_rt.a`)
  overwrote it before the link failed; it is now refused before anything is written.
- Fixed: a source or config file with a NUL byte and no line end (`/dev/zero`) was read without bound; reading stops
  at the first NUL byte.
- Lexical errors: `Unterminated string` is reported at the opening quote (the column no longer depends on the line
  end style), `Unterminated block comment` at the `/*` with its line as the excerpt; an invalid control or non-ASCII
  byte is shown as `'\xHH'`. A source file may start with a UTF-8 byte order mark.
- Config files accept CR-only line ends; control bytes in config diagnostics are shown as `\xHH`.
- The execution test runner drops a trailing CR from directive values (case files with CRLF line ends).

- Function calls inside expressions, nested and recursive, with arity and argument type checks (SEM#012 to SEM#015).
- Function calls as statements (`f(x);`); only calls may stand alone.
- `int` to `double` promotion in assignments, returns and arguments.
- A return is required on every path of a function body (SEM#016).
- Type checks for unary operators: `+` and `-` need a number, `!` needs an `int` (SEM#017).
- Typed AST: every expression node records its inferred type; assignments and returns record their target type and
  calls their resolved declaration. The AST JSON includes `InferredType`, `TargetType` and `ReturnType`.
- Identifiers may contain `_`.
- Comments are handled by the lexer and are valid anywhere; `/* */` may span lines.
- Lexical errors for unterminated strings, unterminated block comments and tokens that are too long.
- Every semantic error prints the file, line and column.
- Test suite (`utils/tests/`) with valid, invalid and type-inference cases, run in CI with and without AddressSanitizer.
- Generated documentation (`docs/`): lexer automaton, grammar with syntax diagrams, AST structure, semantic rules.
- `make test`, `make test-asan`, `make docs`, `make docs-check`, `make format`, `make format-check`.
- Contributor guide, code of conduct, security policy, issue and pull request templates, third-party notices.

### Changed

- The build links LLVM 19 through `llvm-config-19` (`LLVM_CONFIG` to override).
- By default the compiler now generates an executable; use `--stop-after=sema` to only check a program.
  The second positional argument (AST JSON) still works.
- The front-end suite runs with `--stop-after=sema`; `ASAN=1` uses `bin/asan/SACompiler` built by `make asan`.
- Generic errors (`throwError`) go to stderr.

- Statements that end with `;` now require it.
- `program` and `end` are no longer keywords; `end` no longer stops parsing.
- A `}` with no open block is an error; an empty file is a valid program.
- Numbers accept at most one dot followed by a digit (`1.2.3` and `1.` are errors).
- Only `==`, `!=`, `<=` and `>=` form two-character operators, so `a=-5` is parsed as `a = -5`.
- A valid program produces no output; the AST JSON is written whenever a second argument is given.
- `example.code` moved to `utils/examples/`. Documentation and tooling are in English.
- Source code is formatted with `clang-format` (LLVM style); the build has no warnings.

### Removed

- The C-emitting code generation stub.

### Fixed

- AST JSON (`--dump=ast`, `--dump=typed-ast`, the 2nd positional file): `line` counts from 1, like the diagnostics
  and `--dump=tokens` (it counted from 0). The program root is at line 1 too (it was line 2, past the end of an
  empty file).
- Parser: a keyword is no longer accepted as the name of a variable, function or parameter (`var int if;`,
  `fn int print(int x)`: `Keyword 'if' cannot be used as a name`), and a trailing comma in a parameter list
  (`fn int f(int a,)`) is a syntax error, as in an argument list.
- With `-g`, a `CodeGen` error after a block local leaked the local's debug declare record; the record is now
  attached to the local's zero-initializing store instead of the end of the block.
- Blocks and `if` bodies analyzed only their first statement.
- Relational expressions checked only the first term of each side.
- Semantic error messages reported the line before the real one.
- Crash on an empty input file.
- Buffer overflow on identifiers or strings of 1000 characters or more.
- Memory leaks in the lexer line buffers, token buffers and the AST JSON output.
- Uninitialized lexer position and memory errors in AST locations and the symbol table.
- The parser depended on the evaluation order of function arguments.
- Parser crash (null `strcmp`) when the file ends after `var`, `fn` or a parameter type.
- `if (...)` and `else` without a statement (at end of file or before `}`) were accepted.
- A parameter type not followed by a name (`fn int f(int 5)`) was accepted.
- Stack overflow on files with about 100k blank or comment lines (lexer recursion) or 100k statements (parser
  recursion); both are loops now.
- Error columns pointed at the end of the first token; positions are now the start of the token (also in
  `--dump=tokens`).
- `-o`, the default output name or the AST JSON path could overwrite the input file; they are refused.
- `-C int.bits=+32` and `032` were accepted; a directory given to `--config` was accepted; a long comment line
  in a config file was an error; only the last `--config` was applied.
