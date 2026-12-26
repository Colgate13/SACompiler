<!-- GENERATED FILE. DO NOT EDIT. Source: utils/docgen/grammar.ebnf
     Regenerate: python3 utils/docgen/build.py -->

# SACompiler grammar

The grammar **actually** implemented by `src/Parser/Parser.c`.
Full sheet: [`grammar.png`](images/grammar.png).

Diagram legend: 🟨 literal terminal · 🟦 rule (clickable in the SVG) · 🟩 lexer token · ⬜ dashed = planned · blue line = repetition · dashed line = may be skipped.

## Contents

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

## Program

<a id="program"></a>
### `program`

Sequence of statements up to EOF (an empty file is a valid program). "program" and "end" are not keywords. A "}" with no open block is an error.

**AST:** `Program -> StatementTail (linked list)`

```ebnf
program = { statement } EOF ;
```

![program](images/grammar/program.svg)

<a id="statement"></a>
### `statement`

The parser decides on the first token: a keyword ("fn", "if", "print", "var", "return"), IDENTIFIER or "{" (block). After an IDENTIFIER, "=" means assignment and "(" means a call. Comments are removed by the lexer. Statements ending in ";" require it ("Expected ; after ...").

**AST:** `Statement (field type = EStatementsType)`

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

A call used as a statement: the return value is discarded. Only calls can stand alone: "1 + 2;" or "a;" are syntax errors.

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

then/else can be any statement (inline or block). "else if" works because the else branch takes an if_statement.

**AST:** `IfStatement (then_statement / else_statement)`

```ebnf
if_statement = "if" "(" expression ")" statement [ "else" statement ] ;
```

![if_statement](images/grammar/if_statement.svg)

<a id="function_declaration"></a>
### `function_declaration`

Must be declared before it is called (recursion works). Every path through the body must end in a return (SEM#016).

**AST:** `FunctionDeclarationStatement`

```ebnf
function_declaration = "fn" type IDENTIFIER "(" [ parameter_list ] ")" block ;
```

![function_declaration](images/grammar/function_declaration.svg)

<a id="parameter_list"></a>
### `parameter_list`

**AST:** `ParameterTail (linked list)`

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

## Expressions

<a id="expression"></a>
### `expression`

At most ONE relational operator per expression (no && / ||).

**AST:** `Expression (arithmetic_expression + operator_relational?)`

```ebnf
expression = arithmetic_expression [ relational_operator arithmetic_expression ] ;
```

![expression](images/grammar/expression.svg)

<a id="arithmetic_expression"></a>
### `arithmetic_expression`

+ and - (lowest precedence, left-associative).

**AST:** `ArithmeticExpression -> ArithmeticExpressionTail (linked list)`

```ebnf
arithmetic_expression = term { add_operator term } ;
```

![arithmetic_expression](images/grammar/arithmetic_expression.svg)

<a id="term"></a>
### `term`

*, / and % (higher precedence).

**AST:** `Term -> TermTail (linked list)`

```ebnf
term = factor { mult_operator factor } ;
```

![term](images/grammar/term.svg)

<a id="factor"></a>
### `factor`

IDENTIFIER followed by "(" is a function call; without "(" it is a variable.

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

Function call inside expressions (x = f(1); print(f(2)); if (f(3) > 0) ...). Empty argument lists use lookahead: ParserFunctionCall peeks at the token after "(". Semantics: SEM#012-#015 (function exists, arity, argument types, a function is not a value).

**AST:** `FunctionCall`

```ebnf
function_call = IDENTIFIER "(" [ argument_list ] ")" ;
```

![function_call](images/grammar/function_call.svg)

<a id="argument_list"></a>
### `argument_list`

**AST:** `ArgumentTail (linked list, one node per argument)`

```ebnf
argument_list = expression { "," expression } ;
```

![argument_list](images/grammar/argument_list.svg)

## Operators and types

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

+ and - need a number, ! needs an int (SEM#017).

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
