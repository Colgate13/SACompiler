# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
The project has no tagged releases yet; changes accumulate under `Unreleased`.

## [Unreleased]

### Added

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

- Statements that end with `;` now require it.
- `program` and `end` are no longer keywords; `end` no longer stops parsing.
- A `}` with no open block is an error; an empty file is a valid program.
- Numbers accept at most one dot followed by a digit (`1.2.3` and `1.` are errors).
- Only `==`, `!=`, `<=` and `>=` form two-character operators, so `a=-5` is parsed as `a = -5`.
- A valid program produces no output; the AST JSON is written whenever a second argument is given.
- `example.code` moved to `utils/examples/`. Documentation and tooling are in English.
- Source code is formatted with `clang-format` (LLVM style); the build has no warnings.

### Fixed

- Blocks and `if` bodies analyzed only their first statement.
- Relational expressions checked only the first term of each side.
- Semantic error messages reported the line before the real one.
- Crash on an empty input file.
- Buffer overflow on identifiers or strings of 1000 characters or more.
- Memory leaks in the lexer line buffers, token buffers and the AST JSON output.
- Uninitialized lexer position and memory errors in AST locations and the symbol table.
- The parser depended on the evaluation order of function arguments.
