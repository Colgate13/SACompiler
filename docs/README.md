# SACompiler documentation

How the compiler works today: phases, tokens, grammar, AST and semantic rules.

![pipeline](images/pipeline.svg)

| Phase | Document | Diagram |
|---|---|---|
| Overview | this file | [`pipeline.svg`](images/pipeline.svg) · [full poster](images/overview.png) |
| 1. Lexical analysis | [`lexical.md`](lexical.md) | [`lexer.svg`](images/lexer.svg) |
| 2. Grammar / parser | [`grammar.md`](grammar.md) | [`grammar.png`](images/grammar.png) · [one per rule](images/grammar/) |
| 3. AST | [`grammar.md`](grammar.md) (**AST:** lines) | [`ast.svg`](images/ast.svg) |
| 4. Semantic analysis | [`semantic.md`](semantic.md) | [`semantic.svg`](images/semantic.svg) |
| 5. Code generation, runtime, CLI, configuration | [`codegen.md`](codegen.md) | [`pipeline.svg`](images/pipeline.svg) |

## Color legend

| Color | Meaning |
|---|---|
| 🟨 yellow | literal terminal (`"if"`, `"("`) |
| 🟦 blue | rule / non-terminal / entry point |
| 🟩 green | lexer token · working phase or rule |
| 🟧 orange | partial / has known gaps |
| ⬜ dashed gray | planned / not implemented |
| 🟥 red | error |

<sub>The images and `grammar.md` are generated from `utils/docgen/`. See [`utils/README.md`](../utils/README.md).</sub>
