<h1 align="center">SACompiler</h1>

<p align="center">
  A compiler for a small statically typed language, written in C, with an LLVM back-end.
</p>

<p align="center">
  <img src="utils/parsing-overview.png" alt="SACompiler" width="800"/>
</p>

<p align="center">
  <a href="https://github.com/Colgate13/SACompiler/actions/workflows/build-and-test.yml">
    <img alt="CI" src="https://github.com/Colgate13/SACompiler/actions/workflows/build-and-test.yml/badge.svg">
  </a>
  <a href="LICENSE">
    <img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-8257E5">
  </a>
  <img alt="Language: C" src="https://img.shields.io/badge/language-C-774DD6">
  <a href="https://github.com/Colgate13/SACompiler/commits">
    <img alt="Last commit" src="https://img.shields.io/github/last-commit/Colgate13/SACompiler?color=774DD6">
  </a>
</p>

<p align="center">
  <a href="#overview">Overview</a> ·
  <a href="#language">Language</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="#roadmap">Roadmap</a> ·
  <a href="#contributing">Contributing</a> ·
  <a href="#license">License</a>
</p>

## Overview

SACompiler implements the front-end of a compiler from scratch, with no parser generators:

- a **lexical analyzer** driven by a hand-written state machine;
- a **recursive-descent parser** with one token of lookahead that builds an abstract syntax tree;
- a **semantic analyzer** with nested scopes, type inference and type checking, which annotates the AST with the type of every expression.

Every error, lexical, syntactic or semantic, is reported with its position, and the compiler exits with `1`.

Code generation goes through **LLVM** (LLVM-C API) behind a small back-end interface, and executables link against
`libsa_rt.a`, the project's own runtime (`sa_*` symbols). The infrastructure is in place (driver, `-C` configuration,
dumps of every layer, IR verification, emission of `.ll` / `.s` / `.o`, linking). Lowering is in progress: global and
local variables, assignments, blocks, `if` / `else`, loops, `int`, `double` and string expressions, logical operators,
functions (nested, recursive, `void`) and console I/O (`print`, `write`, `eprint`, `read_int`, `read_all`, `exit`) and string / number builtins (`fmt_fixed`, `sqrt`, `len`, `char_at`, `substr`, `chr`) compile to a working executable. See
[`docs/codegen.md`](docs/codegen.md).
The project is meant as a readable, tested reference for how a compiler works.

<p align="center">
  <img src="docs/images/pipeline.svg" alt="SACompiler pipeline" width="900"/>
</p>

## Language

```c
var int a;
var double pi;
var string msg;

a = 5;
pi = 3.14;
msg = "a = " + a;      // string + int -> string
print(msg);

if (a > 3) {
  print("a is greater than 3");
} else print("a is small");

fn int square(int n) {
  return n * n;
}

var double area;
area = square(a) * pi;  // function call; int is promoted to double
print(area);

square(2);              /* a call can also stand alone; the value is discarded */

fn void countdown(int from) {   // void: no value, may fall off its end
  var int i;
  for (i = from; i > 0; i = i - 1) {
    if (i == 2) continue;
    print(i);
  }
}
countdown(3);

while (a > 0 && 10 / a > 1) a = a - 1;   // && short-circuits

write("sum: ");                          // no newline
print(read_int() + read_int());          // reads two ints from stdin
eprint("done");                          // stderr
exit(0);
```

| Area | Supported |
|---|---|
| Types | `int`, `double`, `string`; static checking, `int` → `double` promotion, string concatenation with `+` |
| Statements | `var`, assignment, `print`, `write` (no newline), `eprint` (stderr), `if` / `else` (block or inline, `else if`), `while`, `for`, `break`, `continue`, `{ }` blocks, `fn`, `return`, call statements. Simple statements end with `;` |
| Expressions | `+ - * / %`, relational `== != < <= > >=`, short-circuit `&&` and `\|\|`, unary `+ - !`, parentheses, function calls |
| Functions | typed parameters, `void` functions, nested and recursive calls, a return required on every path of a non-void function |
| Builtins | `read_int()` and `read_all()` read stdin, `exit(n)` ends the program; `fmt_fixed(x, digits)` (C `%.*f`), `sqrt(x)`, `len(s)`, `char_at(s, i)`, `substr(s, start, count)` and `chr(b)` work on numbers and string bytes (out-of-range indexes panic); their names cannot be redeclared |
| Lexical | identifiers `[a-zA-Z_][a-zA-Z0-9_]*`, `//` and multi-line `/* */` comments |

The full grammar, with a syntax diagram for every rule, is in [`docs/grammar.md`](docs/grammar.md).
The type rules are in [`docs/semantic.md`](docs/semantic.md).

### Error reporting

```c
fn string greet(string name) {
  return "Hello, " + name;
}

var string s;
s = greet(42);
```

```
$ ./bin/SACompiler greet.code
<SACompiler::Semantic> Error: Argument 1 of 'greet' ('name') expects 'string', got 'int'
Position: greet.code, Line 6, Column 11
```

## Getting started

### Requirements

- `clang` and `make`
- LLVM 19 development files (`llvm-19-dev`, providing `llvm-config-19`); set `LLVM_CONFIG` to use another path
- `bash` and `python3` for the test suite
- optional: `graphviz` and `imagemagick` to regenerate the documentation images

### Build and run

```sh
git clone https://github.com/Colgate13/SACompiler.git
cd SACompiler
make

# check a program and write its typed AST
./bin/SACompiler --stop-after=sema utils/examples/example.code ast.json

# compile to a native executable (bin/libsa_rt.a is the runtime)
./bin/SACompiler -o prog prog.code && ./prog

# the example program compiles and runs; its expected output is checked by the tests
./bin/SACompiler -o example utils/examples/example.code && ./example
```

| Option | Meaning |
|---|---|
| `-o <path>` | output file (default: input name without extension) |
| `--emit=llvm\|asm\|obj\|exe` | artifact to produce (default `exe`) |
| `--stop-after=lex\|parse\|sema\|codegen` | stop after a phase |
| `--dump=tokens,ast,typed-ast,llvm,asm` | print intermediate representations to stdout |
| `-v`, `--time-phases` | phase log and phase timing table (stderr) |
| `-g` | DWARF 5 debug info (`gdb ./prog`, `llvm-dwarfdump`) |
| `--config <file>`, `-C key=value` | configuration: `int.bits`, `double.bits`, `checks.div_zero`, `opt.level` (`-C help`) |
| `-O0` .. `-O3` | optimization level (shortcut for `-C opt.level=<n>`, LLVM `default<On>` pipeline) |
| 2nd positional (optional) | path where the AST is written as JSON (typed when semantic analysis ran) |

Every layer can be inspected: `--stop-after=lex --dump=tokens`, `--stop-after=parse --dump=ast` (JSON),
`--stop-after=sema --dump=typed-ast` (JSON), `--stop-after=codegen --dump=llvm` (IR) and `--dump=asm`.

`SACompiler --help` lists every option; [`docs/codegen.md`](docs/codegen.md) describes them.
A successful compilation prints nothing on stdout. An invalid program prints the error with its position and exits with `1`.

### Tests

```sh
make test         # front-end, command line, runtime and execution suites
make test-asan    # the same suites with an AddressSanitizer + UBSan compiler, and the
                  # execution suite linked with an ASan + UBSan runtime
make check        # the full quality gate (-Werror, every suite, sanitizers, formatting, grammar)
```

The suites check exit codes, error messages, the inferred type of expressions, the command line and configuration,
and the output of compiled programs. See [`utils/README.md`](utils/README.md#tests) to add a case.

### Make targets

| Target | Description |
|---|---|
| `make` | build `bin/SACompiler` and the runtime `bin/libsa_rt.a` |
| `make test` / `make test-asan` | run every suite / with sanitizers |
| `make test-frontend`, `test-cli`, `test-runtime`, `test-run` | run one suite (`test-run` runs every program at `-O0` and `-O3` and compares the runs) |
| `make test-run-levels` | execution suite at every optimization level (`-O0` .. `-O3`) |
| `make test-run-sanitized` | execution suite linked with the runtime built with ASan + UBSan |
| `make check` | full quality gate, as in CI |
| `make docs` / `make docs-check` | regenerate the documentation / validate the grammar |
| `make format` / `make format-check` | format `src/` with `clang-format` / check the formatting |
| `make clean` | remove the build output |

## Documentation

| Phase | Document | Diagram |
|---|---|---|
| Lexical analysis | [`docs/lexical.md`](docs/lexical.md) | [lexer automaton](docs/images/lexer.svg) |
| Grammar / parser | [`docs/grammar.md`](docs/grammar.md) | [all rules](docs/images/grammar.png) |
| AST | [`docs/grammar.md`](docs/grammar.md) | [AST structs](docs/images/ast.svg) |
| Semantic analysis | [`docs/semantic.md`](docs/semantic.md) | [rules and types](docs/images/semantic.svg) |
| Code generation, runtime, CLI, configuration | [`docs/codegen.md`](docs/codegen.md) | [pipeline](docs/images/pipeline.svg) |

Everything on one page: [`docs/images/overview.png`](docs/images/overview.png).
The documentation is generated from [`utils/docgen/`](utils/docgen/) and kept in sync with the code in every change.

### Project structure

```
src/
  Lexical/      state-machine lexer
  Parser/       recursive-descent parser, AST, AST-to-JSON
  Semantic/     scopes, type inference and checks
  CodeGen/      back-end interface and the LLVM back-end
  Driver/       command line, configuration, phase log, linking
  Error/        error reporting
runtime/        runtime library (libsa_rt.a): the sa_* symbols generated code calls
libs/           cJSON (third-party, MIT)
docs/           rendered documentation
utils/
  docgen/       documentation sources and generator
  tests/        test suites (front-end, CLI, runtime, execution)
  examples/     sample programs
  proposals/    design notes for future features
```

## Roadmap

- [x] Lexer, parser and AST
- [x] Semantic analysis with scopes and static types
- [x] Functions: declarations, calls, recursion, return-path checking
- [x] Typed AST, ready for code generation
- [x] Test suite in CI, with sanitizers
- [x] Code generation infrastructure: LLVM back-end, runtime, configuration, observability
- [x] Code generation: every statement and expression compiles to a native executable (`print`, variables, blocks,
  `if` / `else`, `int` / `double` arithmetic, strings, functions with recursion and nested functions)
- [x] Control flow and logic: `while`, `for`, `break` / `continue`, short-circuit `&&` / `||`, `void` functions
- [x] Console I/O: `write`, `eprint`, `read_int()`, `read_all()`, `exit(n)`
- [x] String and number builtins: `fmt_fixed`, `sqrt`, `len`, `char_at`, `substr`, `chr`
- [ ] Variable declaration with an initializer: `var int x = 1;`
- [ ] Arrays
- [ ] Source line and caret in semantic error messages
- [ ] Constant folding and other AST optimizations

Design notes for upcoming features are in [`utils/proposals/`](utils/proposals/).

## Contributing

Contributions are welcome. Read [`CONTRIBUTING.md`](CONTRIBUTING.md) for the workflow, tests and code style,
and the [Code of Conduct](CODE_OF_CONDUCT.md). Security issues: see [`SECURITY.md`](SECURITY.md).
Changes are recorded in [`CHANGELOG.md`](CHANGELOG.md).

## License

SACompiler is released under the [MIT License](LICENSE).
Bundled third-party software is listed in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
