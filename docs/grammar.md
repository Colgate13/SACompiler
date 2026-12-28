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
- [`while_statement`](#while_statement)
- [`for_statement`](#for_statement)
- [`simple_assignment`](#simple_assignment)
- [`break_statement`](#break_statement)
- [`continue_statement`](#continue_statement)
- [`function_declaration`](#function_declaration)
- [`parameter_list`](#parameter_list)
- [`parameter`](#parameter)
- [`return_statement`](#return_statement)
- [`expression`](#expression)
- [`or_expr`](#or_expr)
- [`and_expr`](#and_expr)
- [`comparison`](#comparison)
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
- [`return_type`](#return_type)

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

The parser decides on the first token: a keyword ("fn", "if", "while", "for", "break", "continue", "print", "write", "eprint", "var", "return"), IDENTIFIER or "{" (block). After an IDENTIFIER, "=" means assignment and "(" means a call. Comments are removed by the lexer. Statements ending in ";" require it ("Expected ; after ...").

**AST:** `Statement (field type = EStatementsType)`

```ebnf
statement = variable_declaration
          | assignment
          | call_statement
          | print_statement
          | if_statement
          | while_statement
          | for_statement
          | break_statement
          | continue_statement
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

print: stdout with a newline · write: stdout, no newline · eprint: stderr with a newline (stdout is flushed first). Same operand rules (SEM#007).

**AST:** `PrintStatement (kind = PrintKind)`

```ebnf
print_statement = ( "print" | "write" | "eprint" ) "(" expression ")" ";" ;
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

<a id="while_statement"></a>
### `while_statement`

The condition must be an int (SEM#003); the body is a scope of its own.

**AST:** `WhileStatement (expression / body)`

```ebnf
while_statement = "while" "(" expression ")" statement ;
```

![while_statement](images/grammar/while_statement.svg)

<a id="for_statement"></a>
### `for_statement`

Every part is optional: no condition means always true. init and step are assignments without ";" (no declarations: declare the variable before the loop). continue runs the step.

**AST:** `ForStatement (init / condition / step / body)`

```ebnf
for_statement = "for" "(" [ simple_assignment ] ";" [ expression ] ";" [ simple_assignment ] ")" statement ;
```

![for_statement](images/grammar/for_statement.svg)

<a id="simple_assignment"></a>
### `simple_assignment`

**AST:** `Assignment`

```ebnf
simple_assignment = IDENTIFIER "=" expression ;
```

![simple_assignment](images/grammar/simple_assignment.svg)

<a id="break_statement"></a>
### `break_statement`

Leaves the innermost loop; only inside a loop of the same function (SEM#019).

**AST:** `Statement (type = BREAK_STATEMENT)`

```ebnf
break_statement = "break" ";" ;
```

![break_statement](images/grammar/break_statement.svg)

<a id="continue_statement"></a>
### `continue_statement`

Goes to the next iteration (the step of a for); only inside a loop (SEM#019).

**AST:** `Statement (type = CONTINUE_STATEMENT)`

```ebnf
continue_statement = "continue" ";" ;
```

![continue_statement](images/grammar/continue_statement.svg)

<a id="function_declaration"></a>
### `function_declaration`

Must be declared before it is called (recursion works). Every path through the body must end in a return (SEM#016), except in a void function, which may fall off its end.

**AST:** `FunctionDeclarationStatement`

```ebnf
function_declaration = "fn" return_type IDENTIFIER "(" [ parameter_list ] ")" block ;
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

"return;" only in a void function, "return expression;" only in the others (SEM#021).

**AST:** `Return (expression may be NULL)`

```ebnf
return_statement = "return" [ expression ] ";" ;
```

![return_statement](images/grammar/return_statement.svg)

## Expressions

<a id="expression"></a>
### `expression`

**AST:** `Expression`

```ebnf
expression = or_expr ;
```

![expression](images/grammar/expression.svg)

<a id="or_expr"></a>
### `or_expr`

Left-associative; the right side is evaluated only when the left side is 0. Operands must be int, the result is 0 or 1 (SEM#020).

**AST:** `Expression.logical (LogicalExpression, operator LOGICAL_OR)`

```ebnf
or_expr = and_expr { "||" and_expr } ;
```

![or_expr](images/grammar/or_expr.svg)

<a id="and_expr"></a>
### `and_expr`

Binds tighter than "||"; the right side is evaluated only when the left side is not 0.

**AST:** `Expression.logical (LogicalExpression, operator LOGICAL_AND)`

```ebnf
and_expr = comparison { "&&" comparison } ;
```

![and_expr](images/grammar/and_expr.svg)

<a id="comparison"></a>
### `comparison`

At most ONE relational operator per comparison: "a < b < c" is an error.

**AST:** `Expression (arithmetic_expression + operator_relational?)`

```ebnf
comparison = arithmetic_expression [ relational_operator arithmetic_expression ] ;
```

![comparison](images/grammar/comparison.svg)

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

Function call inside expressions (x = f(1); print(f(2)); if (f(3) > 0) ...). Empty argument lists use lookahead: ParserFunctionCall peeks at the token after "(". Semantics: SEM#012-#015 (function exists, arity, argument types, a function is not a value). The builtins read_int(), read_all(), exit(int), fmt_fixed, sqrt, len, char_at, substr and chr are called with this rule too: they are names, not keywords, and cannot be redeclared (SEM#023).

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

<a id="return_type"></a>
### `return_type`

"void" only as the return type of a function: "var void x;" and a void parameter are syntax errors. A void call is a statement, never a value (SEM#022).

**AST:** `FunctionDeclarationStatement.type`

```ebnf
return_type = type | "void" ;
```

![return_type](images/grammar/return_type.svg)
