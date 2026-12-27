# Context: SACompiler documentation

This file tells AI agents (and humans) how to keep the documentation **in sync with `src/`**.

- `utils/docgen/`: **sources** and the generator (`build.py`, `grammar.ebnf`, `diagrams/*.dot`)
- `/docs` (repository root): **rendered output**, markdown and images only, no code or diagram sources

The documentation describes what the code **does today**, not what it should do. Divergences
(bugs, gaps) are listed as ⚠ / "known limitations" / "known gaps", never presented as correct behavior.
Everything outside `utils/oldder/` is written in English.

## Golden rule

Whenever a change in `src/` alters the grammar, tokens, AST structs, semantic rules
or the flow of `main.c`, update the sources **in the same change** and run:

```bash
python3 utils/docgen/build.py
```

Then **open the generated PNGs** (`docs/images/*.png`) and check that the layout is readable.

## Sources vs. generated files

- **Sources (edit):** `utils/docgen/grammar.ebnf`, `utils/docgen/diagrams/*.dot`, `utils/docgen/build.py`,
  and the hand-written texts in `/docs`: `README.md`, `lexical.md`, `semantic.md`, `codegen.md`
- **Generated (never edit by hand):** `docs/grammar.md` and everything in `docs/images/`
- Do not put code, `.dot`, `.ebnf` or scripts in `/docs`. It holds rendered output only.

## Code → documentation map

| Code | Documentation source | What to keep in sync |
|---|---|---|
| `src/Parser/Parser.c` | `utils/docgen/grammar.ebnf` | each `Parser*` function = one rule; `# @ast` tags name the struct |
| `src/Parser/includes/Parser.h` | `utils/docgen/diagrams/ast.dot` | structs, fields (including the typed-AST fields), enums |
| `src/Lexical/lexicalAnalyzer.c` (`nextStageState`) | `utils/docgen/diagrams/lexer.dot`, `docs/lexical.md` | state numbers = `currentState`; transitions; token table; lexical errors |
| `src/Lexical/Scanners.c` | `utils/docgen/diagrams/lexer.dot`, `docs/lexical.md` | character classes (`op`, letters, spaces) |
| `src/Lexical/includes/Token.h` | `docs/lexical.md` | token table (name + id) |
| `src/Semantic/Semantic.c` | `utils/docgen/diagrams/semantic.dot`, `docs/semantic.md` | `SEM#xxx` IDs = those in `logSemantic()`; type tables; scopes; typed AST; gaps |
| `src/main.c`, `src/CodeGen/`, `src/Driver/` | `utils/docgen/diagrams/pipeline.dot`, `docs/codegen.md` | order and status (colors) of the phases; status table of code generation |
| `src/CodeGen/LLVM/LLVMBackend.c`, `src/CodeGen/LLVM/LLVMLower.c` | `docs/codegen.md` | lowering status, lowering notes (variables, control flow, functions and captures, strings), semantics table, requirements for the lowering tickets, known limitations (C…) |
| `src/Driver/Options.c`, `src/Driver/Config.c` | `docs/codegen.md`, `README.md` | CLI options, configuration keys and defaults |
| `runtime/` | `docs/codegen.md` | runtime symbols, ABI, double format |
| new / removed feature, build or CLI change | `README.md` (root), `CHANGELOG.md` | language example, *Features*, *Roadmap*, build/run commands |

## Conventions

- **grammar.ebnf**: EBNF with `{}` repetition, `[]` optional, `"x"` terminal, `UPPERCASE` lexer token.
  Lines `## Section`, `# description`, `# @ast Struct`, `# @planned` (rule not implemented: drawn gray / dashed).
  `build.py --check` fails on undefined rules and warns about rules unreachable from `program`.
- **Semantic IDs**: never renumber. A new rule takes the next free number (the last one is SEM#018),
  and the same ID goes into the `logSemantic()` call in the code.
- **Status**: ✅ implemented · 🟠 partial · ⬜ not implemented. In the `.dot` files: green = working, orange = partial,
  dashed gray = not implemented (palette in `utils/README.md` and `docs/README.md`).
- **Gaps / limitations** live in TWO places: the table in the `.md` (G…, L…) and the `⚠` note in the `.dot`.
  When one is fixed, remove it from both. Never reuse an ID (next free: G10, L8, C9).
- Diagrams use the `DejaVu Sans` / `DejaVu Sans Mono` fonts and `rankdir=LR`.

## Layout of utils/

- `examples/example.code` is used by CI (`.github/workflows`) and by `.vscode/launch.json`: update both if it moves.
  Its exact output is `examples/example.expected` (checked by `utils/tests/cli.sh` and CI): regenerate it when the
  example changes, and review the diff.
- `parsing-overview.png` is the cover image of the root `README.md` (relative path): do not move it.
- `utils/proposals/`: design notes for future features (`grammar-next.txt`, `memory-management.md`).
  When a proposal is implemented, move its content into `utils/docgen/grammar.ebnf` / `docs/semantic.md` and the note into `oldder/`.
- `oldder/`: historical material. Do not update it; only read it. New obsolete items go there, in the matching subfolder.

## Tests

`make test` (and `make test-asan`) run every suite in CI: `utils/tests/run.sh` (front-end),
`utils/tests/cli.sh` (command line, configuration), `make test-runtime` and `utils/tests/run_exec.sh` (execution);
`make test-asan` also runs the execution cases linked with a sanitized runtime (`make test-run-sanitized`).
Every fix or feature gets cases in `utils/tests/valid/`, `utils/tests/invalid/` (first line `// expect: <part of the message>`),
`utils/tests/types/` (first line `// expect-types: <types>`), `utils/tests/run/` (`// expect-output:` and the other
directives in `docs/codegen.md`) or `utils/tests/cli.sh`. `make check` must pass before committing.

## Checklist

0. [ ] `make check` passes (or at least `make test` and `make test-asan`), with new cases for the change
1. [ ] I edited the right source (map above)
2. [ ] `python3 utils/docgen/build.py` ran without errors
3. [ ] I checked the generated PNGs
4. [ ] I updated status / gaps in the `.md` **and** the `.dot`
5. [ ] If a feature changed, I updated *Features* / *Roadmap* in the root `README.md` (its example must compile) and `CHANGELOG.md`
6. [ ] If I changed the layout of `utils/` or `/docs`, I updated `utils/README.md`, `docs/README.md` and this file
