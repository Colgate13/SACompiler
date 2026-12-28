# Contributing to SACompiler

Thanks for taking the time to contribute. This guide covers how to build, test and submit changes.

## Getting started

Requirements: `clang`, `make`, LLVM 19 development files (`llvm-19-dev`), `bash` and `python3`. Graphviz and ImageMagick are only needed to regenerate the documentation images.

```sh
git clone https://github.com/Colgate13/SACompiler.git
cd SACompiler
make            # builds bin/SACompiler
make test       # runs the test suite
```

## Workflow

1. Open an issue first for anything larger than a small fix, so the approach can be agreed on.
2. Create a branch from `main`.
3. Make the change, with tests (see below).
4. Run the checks:
   ```sh
   make check      # all of the following
   make CFLAGS="-g -Wall -Wextra -Werror"
   make test
   make test-asan
   make format-check
   make docs-check
   ```
5. Open a pull request and fill in the template.

## Tests

Every bug fix and every feature comes with test cases in [`utils/tests/`](utils/tests/):

| Directory | First line of the file | The case passes when |
|---|---|---|
| `valid/` | — | the compiler exits with 0 and every AST node has a type |
| `invalid/` | `// expect: <part of the error message>` | the compiler exits with 1 and prints that text |
| `types/` | `// expect-types: int double string` | the `print(...)` expressions have those types, in order |
| `run/` | `// expect-output: ...` lines (anywhere) | the compiled program prints those lines (see [`docs/codegen.md`](docs/codegen.md#quality-gate)) |

Command line and configuration behavior is tested in `utils/tests/cli.sh`, the runtime in `utils/tests/runtime/`.

Name the file after what it covers, for example `semicolon_after_print.code`.
More details in [`utils/README.md`](utils/README.md#tests).

## Code style

- C11, formatted with `clang-format` (LLVM style, see [`.clang-format`](.clang-format)). Run `make format` before committing.
- Generated code calls only `sa_*` runtime symbols, never libc directly.
- The build must not produce warnings with `-Wall -Wextra`.
- Code, comments, messages and documentation are written in English.
- Compiler errors go through the error helpers (`throwLexicalError`, `throwParserError`, `semanticError`, `codegenError`,
  `reportError`), so every message names its component and, when there is one, its position.
- `libs/` is third-party code and is not modified.

## Documentation

The documentation in [`docs/`](docs/README.md) describes what the code does today. A change to the grammar,
tokens, AST structs or semantic rules updates its sources in [`utils/docgen/`](utils/docgen/) in the same pull request.
[`utils/CLAUDE.md`](utils/CLAUDE.md) has the map from each source file to the document that mirrors it.
Regenerate with `make docs` and commit the generated files.

## Commit messages

The history follows [Conventional Commits](https://www.conventionalcommits.org/):

```
feat(Parser): require semicolons after simple statements
fix(Semantic): report the line of semantic errors
docs: translate documentation to English
test: add cases for unary operators
```

Use the imperative mood, keep the subject under about 72 characters and explain the reason in the body when it is not obvious.
User-visible changes are recorded in [`CHANGELOG.md`](CHANGELOG.md) under `Unreleased`.

## Code of conduct

This project follows the [Code of Conduct](CODE_OF_CONDUCT.md). By participating you agree to uphold it.
