<!-- ARQUIVO GERADO. NÃO EDITE. Fonte: utils/docgen/grammar.ebnf
     Regenerar: python3 utils/docgen/build.py -->

# Gramática do SACompiler

Gramática **real** implementada em `src/Parser/Parser.c`.
Folha completa: [`grammar.png`](images/grammar.png).

Legenda dos diagramas: 🟨 terminal literal · 🟦 regra (clicável no SVG) · 🟩 token do léxico · ⬜ tracejado = planejado · linha azul = repetição · linha tracejada = pode pular.

## Índice

- [`program`](#program)
- [`statement`](#statement)
- [`block`](#block)
- [`variable_declaration`](#variable_declaration)
- [`assignment`](#assignment)
- [`call_statement`](#call_statement)
- [`print_statement`](#print_statement)
- [`if_statement`](#if_statement)
- [`function_declaration`](#function_declaration)
- [`parameter_list`](#parameter_list)
- [`parameter`](#parameter)
- [`return_statement`](#return_statement)
- [`expression`](#expression)
- [`arithmetic_expression`](#arithmetic_expression)
- [`term`](#term)
- [`factor`](#factor)
- [`function_call`](#function_call)
- [`argument_list`](#argument_list)
- [`relational_operator`](#relational_operator)
- [`add_operator`](#add_operator)
- [`mult_operator`](#mult_operator)
- [`unary_operator`](#unary_operator)
- [`type`](#type)

## Programa

<a id="program"></a>
### `program`

Sequência de statements até EOF (um arquivo vazio é um programa válido). "program" e "end" não são palavras-chave. Um "}" sem bloco aberto é erro.

**AST:** `Program -> StatementTail (lista ligada)`

```ebnf
program = { statement } EOF ;
```

![program](images/grammar/program.svg)

<a id="statement"></a>
### `statement`

O parser decide pelo primeiro token: palavra-chave ("fn", "if", "print", "var", "return"), IDENTIFIER ou "{" (bloco). Depois de um IDENTIFIER, "=" é atribuição e "(" é chamada. Comentários são removidos pelo léxico. Statements terminados em ";" exigem o ";" ("Expected ; after ...").

**AST:** `Statement (campo type = EStatementsType)`

```ebnf
statement = variable_declaration
          | assignment
          | call_statement
          | print_statement
          | if_statement
          | block
          | function_declaration
          | return_statement ;
```

![statement](images/grammar/statement.svg)

<a id="block"></a>
### `block`

**AST:** `Block`

```ebnf
block = "{" { statement } "}" ;
```

![block](images/grammar/block.svg)

## Statements

<a id="variable_declaration"></a>
### `variable_declaration`

**AST:** `VariableDeclaration`

```ebnf
variable_declaration = "var" type IDENTIFIER ";" ;
```

![variable_declaration](images/grammar/variable_declaration.svg)

<a id="assignment"></a>
### `assignment`

**AST:** `Assignment`

```ebnf
assignment = IDENTIFIER "=" expression ";" ;
```

![assignment](images/grammar/assignment.svg)

<a id="call_statement"></a>
### `call_statement`

Chamada solta: o valor de retorno é descartado. Só chamadas podem ficar sozinhas: "1 + 2;" ou "a;" são erro de sintaxe.

**AST:** `Statement.function_call (type = CALL_STATEMENT)`

```ebnf
call_statement = function_call ";" ;
```

![call_statement](images/grammar/call_statement.svg)

<a id="print_statement"></a>
### `print_statement`

**AST:** `PrintStatement`

```ebnf
print_statement = "print" "(" expression ")" ";" ;
```

![print_statement](images/grammar/print_statement.svg)

<a id="if_statement"></a>
### `if_statement`

then/else podem ser qualquer statement (inline ou bloco). "else if" funciona porque o else recebe um if_statement.

**AST:** `IfStatement (then_statement / else_statement)`

```ebnf
if_statement = "if" "(" expression ")" statement [ "else" statement ] ;
```

![if_statement](images/grammar/if_statement.svg)

<a id="function_declaration"></a>
### `function_declaration`

Precisa ser declarada antes de ser chamada (recursão funciona). Todo caminho do corpo precisa terminar em return (SEM#016).

**AST:** `FunctionDeclarationStatement`

```ebnf
function_declaration = "fn" type IDENTIFIER "(" [ parameter_list ] ")" block ;
```

![function_declaration](images/grammar/function_declaration.svg)

<a id="parameter_list"></a>
### `parameter_list`

**AST:** `ParameterTail (lista ligada)`

```ebnf
parameter_list = parameter { "," parameter } ;
```

![parameter_list](images/grammar/parameter_list.svg)

<a id="parameter"></a>
### `parameter`

**AST:** `Parameter`

```ebnf
parameter = type IDENTIFIER ;
```

![parameter](images/grammar/parameter.svg)

<a id="return_statement"></a>
### `return_statement`

**AST:** `Return`

```ebnf
return_statement = "return" expression ";" ;
```

![return_statement](images/grammar/return_statement.svg)

## Expressões

<a id="expression"></a>
### `expression`

No máximo UM operador relacional por expressão (sem && / ||).

**AST:** `Expression (arithmetic_expression + operator_relational?)`

```ebnf
expression = arithmetic_expression [ relational_operator arithmetic_expression ] ;
```

![expression](images/grammar/expression.svg)

<a id="arithmetic_expression"></a>
### `arithmetic_expression`

+ e - (menor precedência, associativo à esquerda).

**AST:** `ArithmeticExpression -> ArithmeticExpressionTail (lista ligada)`

```ebnf
arithmetic_expression = term { add_operator term } ;
```

![arithmetic_expression](images/grammar/arithmetic_expression.svg)

<a id="term"></a>
### `term`

*, / e % (maior precedência).

**AST:** `Term -> TermTail (lista ligada)`

```ebnf
term = factor { mult_operator factor } ;
```

![term](images/grammar/term.svg)

<a id="factor"></a>
### `factor`

IDENTIFIER seguido de "(" é chamada de função; sem "(" é variável.

**AST:** `Factor (number | identifier | string | expression | unary_operator+factor | function_call)`

```ebnf
factor = NUMBER
       | function_call
       | IDENTIFIER
       | STRING
       | "(" expression ")"
       | unary_operator factor ;
```

![factor](images/grammar/factor.svg)

<a id="function_call"></a>
### `function_call`

Chamada de função dentro de expressões (x = f(1); print(f(2)); if (f(3) > 0) ...). Argumentos vazios usam lookahead: ParserFunctionCall espia o token depois de "(". Semântico: SEM#012–#015 (função existe, aridade, tipos dos argumentos, função não é valor).

**AST:** `FunctionCall`

```ebnf
function_call = IDENTIFIER "(" [ argument_list ] ")" ;
```

![function_call](images/grammar/function_call.svg)

<a id="argument_list"></a>
### `argument_list`

**AST:** `ArgumentTail (lista ligada, um nó por argumento)`

```ebnf
argument_list = expression { "," expression } ;
```

![argument_list](images/grammar/argument_list.svg)

## Operadores e tipos

<a id="relational_operator"></a>
### `relational_operator`

**AST:** `RelationalOperators (enum)`

```ebnf
relational_operator = "=="
                    | "!="
                    | "<"
                    | "<="
                    | ">"
                    | ">=" ;
```

![relational_operator](images/grammar/relational_operator.svg)

<a id="add_operator"></a>
### `add_operator`

**AST:** `AddOperator (enum)`

```ebnf
add_operator = "+" | "-" ;
```

![add_operator](images/grammar/add_operator.svg)

<a id="mult_operator"></a>
### `mult_operator`

**AST:** `MultOperator (enum)`

```ebnf
mult_operator = "*" | "/" | "%" ;
```

![mult_operator](images/grammar/mult_operator.svg)

<a id="unary_operator"></a>
### `unary_operator`

**AST:** `Factor.unary_operator (char*)`

```ebnf
unary_operator = "+" | "-" | "!" ;
```

![unary_operator](images/grammar/unary_operator.svg)

<a id="type"></a>
### `type`

**AST:** `Type (enum)`

```ebnf
type = "int" | "double" | "string" ;
```

![type](images/grammar/type.svg)
