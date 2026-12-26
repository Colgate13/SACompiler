<h1 align="center">SACompiler</h1>

<p align="center">
   <img src="utils/parsing-overview.png" alt="SACompiler" width="800"/>
</p>

<p align="center">
  <img alt="Repository size" src="https://img.shields.io/github/repo-size/Colgate13/SACompiler?color=774DD6">

  <a href="https://github.com/Colgate13/SACompiler/commits">
    <img alt="GitHub last commit" src="https://img.shields.io/github/last-commit/Colgate13/SACompiler?color=774DD6">
  </a>
  <img alt="License" src="https://img.shields.io/badge/license-MIT-8257E5">
  <a href="https://github.com/Colgate13/SACompiler/stargazers">
    <img alt="Stargazers" src="https://img.shields.io/github/stars/Colgate13/SACompiler?color=8257E5&logo=github">
  </a>
</p>

<p align="center">
  <a href="#about">About</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#language">Language</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#technologies">Technologies</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#features">Features</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#docs">Docs</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#todo">TODO</a>&nbsp;&nbsp;&nbsp;|&nbsp;&nbsp;&nbsp;
  <a href="#license">License</a>
</p>

## :notebook: About

<div id="about"></div>

SACompiler is my implementation of a compiler front-end written in C (Clang): a **lexical analyzer**,
a **recursive-descent parser** that builds an Abstract Syntax Tree (AST) and a **semantic analyzer**
with scopes and type checking. Code generation is the next step. The project is aimed at students,
educators and developers who want to understand and apply the fundamental concepts of compilers.

<p align="center">
   <img src="docs/images/pipeline.svg" alt="SACompiler pipeline" width="900"/>
</p>

📚 **Full documentation:** [`docs/`](docs/README.md). It covers the lexer automaton, the grammar
(with syntax diagrams), the AST structure and the semantic rules.
There is also a [poster with everything](docs/images/overview.png).

## 🧩 Language

<div id="language"></div>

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
```

- Types: `int`, `double`, `string`
- Statements: `var`, assignment, `print`, `if` / `else` (block or inline, `else if`), `{ }` blocks, `fn`, `return`
- Functions: declaration with typed parameters, calls inside expressions (nested and recursive), `int` → `double` promotion
- Expressions: `+ - * / %`, relational `== != < <= > >=`, unary `+ - !`, parentheses
- Comments: `// line` and `/* block */`

| Phase | Docs | Diagram |
|---|---|---|
| Lexical analysis | [`docs/lexical.md`](docs/lexical.md) | [lexer automaton](docs/images/lexer.svg) |
| Grammar / parser | [`docs/grammar.md`](docs/grammar.md) | [all rules](docs/images/grammar.png) |
| AST | [`docs/grammar.md`](docs/grammar.md) | [AST structs](docs/images/ast.svg) |
| Semantic analysis | [`docs/semantic.md`](docs/semantic.md) | [rules and types](docs/images/semantic.svg) |

<p align="center">
   <img src="docs/images/grammar/statement.svg" alt="statement rule" width="420"/>
</p>

## Technologies 🐱‍🏍🎂

<div id="technologies"></div>

- [C](https://www.gnu.org/software/gnu-c-manual/) - C
- [Clang](https://clang.llvm.org/) - C/C++ Compiler
- [Make | Makefile](https://www.gnu.org/software/make/) - Make and Makefile
- [cJSON](https://github.com/DaveGamble/cJSON) - AST output in JSON (bundled in `libs/`)
- [Graphviz](https://graphviz.org/) + Python - documentation diagrams (`utils/docgen/`)

### Features

<div id="features"></div>

- [x] Lexical analyzer (state machine)
- [x] Recursive-descent parser building the AST
- [x] `int`, `double` and `string` types, negative numbers, parentheses
- [x] `if` / `else` (inline, block, `else if`, nested)
- [x] Function declarations with parameters and `return`
- [x] Function calls (arity and argument type checking, recursion)
- [x] Semantic analysis: scopes, declared-before-use, type checking, return type (partial, see [known gaps](docs/semantic.md#gaps-conhecidos))
- [x] Error handling
- [x] AST output in JSON
- [ ] Code generation

## Docs

<div id="docs"></div>

### Required

```sh
clang
make
```

### Build and Run

```sh
git clone https://github.com/Colgate13/SACompiler.git
cd SACompiler
make

./bin/SACompiler ./utils/exemples/general/exemple.code ./ast-output.json
```

The first argument is the source file. The second is the path of the AST JSON, which is written while
`LOGS` is `1` in `src/Parser/includes/Parser.h`. More sample programs live in
[`utils/exemples/general/`](utils/exemples/general/).

### Project structure

```
src/        compiler source (Lexical, Parser, Semantic, CodeGen, Error)
libs/       cJSON
docs/       documentation: final markdown and images only
utils/      doc generator, example programs, drafts and old material
```

### Updating the documentation

The images and `docs/grammar.md` are generated from the sources in [`utils/docgen/`](utils/docgen/)
(grammar in EBNF + Graphviz diagrams). Requires `python3`, `graphviz` and `imagemagick`.

```sh
python3 utils/docgen/build.py           # regenerate docs/images and docs/grammar.md
python3 utils/docgen/build.py --check   # only validate the grammar
```

See [`utils/README.md`](utils/README.md) for which file to edit when the compiler changes.

## 🚧 TODO - Funcionalidades e Bugs Encontrados

<div id="todo"></div>

Durante o desenvolvimento e os testes do SACompiler foram identificadas limitações e bugs que precisam
ser corrigidos ou implementados. As limitações do léxico e os gaps do semântico estão documentados em
[`docs/lexical.md`](docs/lexical.md#limitações-conhecidas) e [`docs/semantic.md`](docs/semantic.md#gaps-conhecidos).

### 🛠️ Funcionalidades em Falta

#### **Chamada de função como statement**
- **Status**: chamadas funcionam dentro de expressões (`x = f(1);`, `print(f(1));`), mas não sozinhas numa linha (`f(1);`)
- **Gramática Necessária**: `expression_statement = expression ";"` (ver `utils/proposals/grammar-next.txt`)
- **Prioridade**: Média

#### **Geração de Código**
- **Status**: `src/CodeGen/` ainda é um stub
- **Pré-requisito**: gravar os tipos inferidos na AST (ver [`docs/semantic.md`](docs/semantic.md#para-o-codegen))
- **Prioridade**: Alta

#### **Mensagens de Erro Mais Detalhadas**
- **Problema**: Mensagens de erro são genéricas
- **Melhoria**: Fornecer contexto mais específico sobre o erro. Principalmente no semântico, que está bem ruim
- **Prioridade**: Baixa

#### **Otimização do AST**
- **Problema**: AST pode ser otimizado para melhor performance
- **Melhoria**: Implementar folding de constantes e outras otimizações
- **Prioridade**: Baixa

#### **Loops (for, while)**
- **Funcionalidade**: Implementar estruturas de repetição
- **Gramática Necessária**:
  - `while_statement = "while" "(" expression ")" block`
  - `for_statement = "for" "(" assignment ";" expression ";" assignment ")" block`
- **Prioridade**: Baixa

#### **Transformar print em uma função em vez de statement**
- **Funcionalidade**: print como função
- **Prioridade**: Baixa

#### **Arrays/Vetores**
- **Funcionalidade**: Suporte a estruturas de dados indexadas
- **Gramática Necessária**: `array_declaration = "var" type IDENTIFIER "[" NUMBER "]" ";"`
- **Prioridade**: Baixa

#### **Declaração de variável com atribuição**
- **Funcionalidade**: Suporte a declaração de variáveis com atribuição inicial
- **Gramática Necessária**: `variable_declaration = "var" type IDENTIFIER [ "=" expression ] ";"`
- **Prioridade**: Baixa

## License

<div id="license"></div>

MIT [LICENSE](LICENSE)
