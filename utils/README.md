# utils/

Ferramentas, fontes da documentação, exemplos e rascunhos do SACompiler.
A **documentação final** (imagens, gramática, regras) fica em [`/docs`](../docs/README.md).

## Estrutura

```
utils/
├── README.md               ← você está aqui
├── CLAUDE.md               contexto para IA: como manter /docs em dia
├── docgen/                 FONTES + script que geram /docs
│   ├── build.py            gera as imagens e docs/grammar.md
│   ├── grammar.ebnf        ✏️ gramática (fonte da verdade)
│   └── diagrams/           ✏️ diagramas Graphviz desenhados à mão
│       ├── pipeline.dot    fases do compilador
│       ├── lexer.dot       autômato léxico
│       ├── ast.dot         structs da AST
│       └── semantic.dot    regras semânticas e inferência de tipos
├── tests/                  suíte de testes (rodada no CI)
│   ├── run.sh              runner: bash utils/tests/run.sh [-v]  ·  ASAN=1 para AddressSanitizer
│   ├── valid/              programas que precisam compilar (exit 0)
│   └── invalid/            programas que precisam falhar com a mensagem da 1ª linha "// expect: ..."
├── proposals/              rascunhos de features futuras
│   ├── grammar-next.txt
│   └── memory-management.md
├── exemples/general/       programas de teste (exemple.code é usado pelo CI)
├── parsing-overview.png    mantido aqui porque o README da raiz aponta para ele
└── oldder/                 material antigo/desatualizado, só para consulta
```

E na raiz:

```
docs/                       📄 resultado final, sem código
├── README.md               ✏️ índice
├── lexical.md              ✏️ escrito à mão
├── semantic.md             ✏️ escrito à mão
├── grammar.md              🤖 gerado
└── images/                 🤖 gerado (svg/png, overview.png, grammar/)
```

✏️ = edite · 🤖 = gerado pelo `build.py` (não edite à mão)

## Testes

```bash
make && bash utils/tests/run.sh        # todos os casos
ASAN=1 bash utils/tests/run.sh -v      # com AddressSanitizer, mostrando a saída das falhas
```

- **Caso válido:** um arquivo `.code` em `utils/tests/valid/`. Os exemplos de `utils/exemples/general/` também entram.
- **Caso inválido:** um arquivo `.code` em `utils/tests/invalid/` cuja 1ª linha é `// expect: <trecho da mensagem de erro>`.
  O runner remove essa linha, compila e exige exit 1 com o trecho na saída.
- Todo bug corrigido ganha um caso (o nome do arquivo diz o ticket, ex.: `g1_if_body.code`).

## Como atualizar

Requisitos: `graphviz` (`dot`) e `imagemagick` (só para as folhas PNG).

```bash
python3 utils/docgen/build.py           # regenera docs/images/ e docs/grammar.md
python3 utils/docgen/build.py --check   # só valida a gramática
```

| Mudou no código… | Edite |
|---|---|
| `src/Parser/Parser.c` (regra / statement novo) | `utils/docgen/grammar.ebnf` (+ `ast.dot` se criou struct) |
| `src/Parser/includes/Parser.h` (structs) | `utils/docgen/diagrams/ast.dot` |
| `src/Lexical/*` (estado, token, caractere) | `utils/docgen/diagrams/lexer.dot` + `docs/lexical.md` |
| `src/Semantic/*` (regra, tipo, escopo) | `utils/docgen/diagrams/semantic.dot` + `docs/semantic.md` |
| `src/main.c` / fase nova / status de fase | `utils/docgen/diagrams/pipeline.dot` |
| corrigiu um bug listado como limitação ou gap | remova a linha no `docs/*.md` **e** a nota no `.dot` |

## Paleta (compartilhada entre os diagramas)

| Cor | Hex | Significado |
|---|---|---|
| 🟨 | `#FFF4CC` | terminal literal |
| 🟦 | `#DCEBFF` | regra / não-terminal / entrada |
| 🟩 | `#DFF5E1` · `#C6F6D5` | token do léxico · funcional |
| 🟧 | `#FEEBC8` | parcial / com gaps |
| ⬜ | `#EDF2F7` (tracejado) | planejado / não implementado |
| 🟥 | `#FED7D7` | erro |
