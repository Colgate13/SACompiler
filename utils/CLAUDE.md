# Contexto: documentação do SACompiler

Este arquivo orienta agentes de IA (e humanos) a manter a documentação **sincronizada com `src/`**.

- `utils/docgen/`: **fontes** e o script (`build.py`, `grammar.ebnf`, `diagrams/*.dot`)
- `/docs` (raiz do repo): **resultado final**, só markdown e imagens, sem código nem fontes de diagrama

A documentação descreve o que o código **faz hoje**, não o que deveria fazer. Divergências
(bugs, gaps) entram como ⚠ / "limitações" / "gaps", nunca como se estivessem corretas.

## Regra de ouro

Sempre que uma mudança em `src/` alterar gramática, tokens, structs da AST, regras semânticas
ou o fluxo do `main.c`, atualize as fontes **na mesma tarefa** e rode:

```bash
python3 utils/docgen/build.py
```

Depois, **abra os PNGs gerados** (`docs/images/*.png`) e confira se o layout ficou legível.

## Fontes vs. gerados

- **Fontes (edite):** `utils/docgen/grammar.ebnf`, `utils/docgen/diagrams/*.dot`, `utils/docgen/build.py`,
  e os textos escritos à mão em `/docs`: `README.md`, `lexical.md`, `semantic.md`
- **Gerados (nunca edite à mão):** `docs/grammar.md` e tudo em `docs/images/`
- Não coloque código, `.dot`, `.ebnf` nem scripts em `/docs`. Lá fica só o resultado final.

## Mapa código → documentação

| Código | Fonte de doc | O que manter em sincronia |
|---|---|---|
| `src/Parser/Parser.c` | `utils/docgen/grammar.ebnf` | cada função `Parser*` = uma regra; tags `# @ast` apontam para a struct |
| `src/Parser/includes/Parser.h` | `utils/docgen/diagrams/ast.dot` | structs, campos, enums (`EStatementsType`, `Type`, operadores) |
| `src/Lexical/lexicalAnalyzer.c` (`nextStageState`) | `utils/docgen/diagrams/lexer.dot`, `docs/lexical.md` | números dos estados = `currentState`; transições; tabela de tokens |
| `src/Lexical/Scanners.c` | `utils/docgen/diagrams/lexer.dot`, `docs/lexical.md` | classes de caractere (`op`, letras, espaços) |
| `src/Lexical/includes/Token.h` | `docs/lexical.md` | tabela de tokens (nome + id) |
| `src/Semantic/Semantic.c` | `utils/docgen/diagrams/semantic.dot`, `docs/semantic.md` | IDs `SEM#xxx` = os de `logSemantic()`; tabelas de tipos; escopos; gaps |
| `src/main.c`, `src/CodeGen/` | `utils/docgen/diagrams/pipeline.dot` | ordem das fases e status (cores) |
| feature nova / removida, mudança de build ou CLI | `README.md` (raiz) | exemplo da linguagem, *Features*, *TODO*, comandos de build/run |

## Convenções

- **grammar.ebnf**: EBNF com `{}` repetição, `[]` opcional, `"x"` terminal, `MAIÚSCULO` token do léxico.
  Linhas `## Seção`, `# descrição`, `# @ast Struct`, `# @planned` (regra não implementada: aparece cinza/tracejada).
  O `build.py --check` falha em regra indefinida e avisa sobre regra inalcançável a partir de `program`.
- **IDs semânticos**: não renumere. Regra nova = próximo número livre (hoje o último é SEM#015),
  e o mesmo ID vai no `logSemantic()` do código.
- **Status**: ✅ implementado · 🟠 parcial · ⬜ não implementado. Nos `.dot`: verde = ok, laranja = parcial,
  cinza tracejado = não implementado (paleta em `utils/README.md` e `docs/README.md`).
- **Gaps/limitações** ficam em DOIS lugares: a tabela do `.md` (G1…, L1…) e a nota `⚠` do `.dot`.
  Ao corrigir, remova dos dois. Não reaproveite IDs.
- Idioma da documentação: português. Nomes de código ficam como no código.
- Diagramas usam a fonte `DejaVu Sans` / `DejaVu Sans Mono` e `rankdir=LR`.

## Estrutura de utils/

- `exemples/general/exemple.code` é usado pelo CI (`.github/workflows`) e pelo `.vscode/launch.json`: **não mova**.
- `parsing-overview.png` é a imagem de capa do `README.md` da raiz (caminho relativo): **não mova**.
- `utils/proposals/`: rascunhos de features futuras (`grammar-next.txt`, `memory-management.md`).
  Quando uma proposta for implementada, passe o conteúdo para `utils/docgen/grammar.ebnf` / `docs/semantic.md` e mova o rascunho para `oldder/`.
- `oldder/`: material histórico. Não atualize, só consulte. Novos itens obsoletos vão para lá, na subpasta temática.

## Testes

`utils/tests/run.sh` roda no CI (normal + `ASAN=1`). Toda correção ou feature ganha casos em
`utils/tests/valid/` ou `utils/tests/invalid/` (1ª linha `// expect: <trecho da mensagem>`), e a suíte precisa passar antes do commit.

## Checklist rápido

0. [ ] `make && bash utils/tests/run.sh` e `ASAN=1 bash utils/tests/run.sh` passam, com casos novos para a mudança
1. [ ] Editei a fonte certa (mapa acima)
2. [ ] `python3 utils/docgen/build.py` rodou sem erro
3. [ ] Conferi os PNGs gerados
4. [ ] Atualizei status / gaps no `.md` **e** no `.dot`
5. [ ] Se uma feature mudou, atualizei *Features* / *TODO* no `README.md` da raiz (o exemplo dele precisa compilar)
6. [ ] Se mudei a estrutura de `utils/` ou `/docs`, atualizei `utils/README.md`, `docs/README.md` e este arquivo
