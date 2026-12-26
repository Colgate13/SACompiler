# oldder/: material histórico

Arquivos antigos ou **desatualizados**, guardados só para consulta. A documentação atual fica em
[`/docs`](../../docs/README.md); as fontes dela, em [`../docgen/`](../docgen/).

| Pasta | Conteúdo | Substituído por |
|---|---|---|
| `grammar-v1/` | `grammar.txt`, `Semantics Rules.md`, `MachineGraph.drawio(.png)`, `myCompiler.excalidraw` | `docs/grammar.md`, `docs/semantic.md`, `docs/images/` |
| `studies/lexical/` | anotações de estudo e o autômato antigo (`LexicalAnalizerMachine.drawio/.png`) | `docs/lexical.md` |
| `studies/parser/` | anotações de estudo e `parsing-overview.png` | `docs/images/pipeline.svg` |
| `studies/semantic/` | anotações sobre semântica e pilha de escopos | `docs/semantic.md` |
| `codegen-experiments/` | experimento manual em NASM (`programa.asm`) e script de compilação | (codegen ainda não implementado) |
| `exemples/` | exemplos da época do `program … end;` com os ASTs gerados | `../exemples/general/` |

⚠ A gramática v1 tinha `"program" … "end;"`, `float`/`bool` e outras coisas que **não existem** no compilador atual.
