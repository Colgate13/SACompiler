# Documentação do SACompiler

Como o compilador funciona hoje: fases, tokens, gramática, AST e regras semânticas.

![pipeline](images/pipeline.svg)

| Fase | Documento | Diagrama |
|---|---|---|
| Visão geral | este arquivo | [`pipeline.svg`](images/pipeline.svg) · [pôster completo](images/overview.png) |
| 1. Léxico | [`lexical.md`](lexical.md) | [`lexer.svg`](images/lexer.svg) |
| 2. Gramática / parser | [`grammar.md`](grammar.md) | [`grammar.png`](images/grammar.png) · [uma por regra](images/grammar/) |
| 3. AST | [`grammar.md`](grammar.md) (linhas **AST:**) | [`ast.svg`](images/ast.svg) |
| 4. Semântico | [`semantic.md`](semantic.md) | [`semantic.svg`](images/semantic.svg) |
| 5. CodeGen | *ainda não implementado* | |

## Legenda de cores

| Cor | Significado |
|---|---|
| 🟨 amarelo | terminal literal (`"if"`, `"("`) |
| 🟦 azul | regra / não-terminal / ponto de entrada |
| 🟩 verde | token do léxico · fase ou regra funcional |
| 🟧 laranja | parcial / com gaps |
| ⬜ cinza tracejado | planejado / não implementado |
| 🟥 vermelho | erro |

<sub>As imagens e o `grammar.md` são gerados a partir de `utils/docgen/`. Veja `utils/README.md`.</sub>
