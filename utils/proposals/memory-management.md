# Automatic memory management (proposal)

> Status: design note, not implemented. It depends on code generation.

This document describes an architecture for automatic memory management inspired by Rust, where variables are released automatically after their last use.

## Overview

The goal is to insert `free()` automatically in the generated code, releasing memory as soon as a variable is no longer needed.

```
Source Code → Lexer → Parser → Semantic → Liveness Analysis → CodeGen (with frees)
```

---

## 1. Extending the symbol table

### Current structure

```c
typedef struct Symbol {
  char *name;
  SymbolKind kind;
  Type type;
  unsigned short int isUsed;
  Location *location;
  struct Symbol *next;
} Symbol;
```

### Proposed structure

```c
typedef struct UsePoint {
  Location *location;           // where it was used
  unsigned int statementIndex;  // statement index
  struct UsePoint *next;
} UsePoint;

typedef struct Symbol {
  char *name;
  SymbolKind kind;
  Type type;

  // === NEW: use tracking ===
  UsePoint *uses;               // list of every use
  UsePoint *lastUse;            // pointer to the last use
  unsigned int useCount;        // how many times it was used
  unsigned short int isUsed;

  // === NEW: memory management ===
  unsigned short int needsFree; // whether it needs free (heap allocated)
  unsigned short int wasFreed;  // whether it was already freed

  Location *location;           // where it was declared
  struct Symbol *next;
} Symbol;
```

---

## 2. Collecting uses during semantic analysis

### Recording a use

```c
void recordUse(Symbol *symbol, Location *loc, unsigned int stmtIndex) {
  UsePoint *use = malloc(sizeof(UsePoint));
  use->location = malloc(sizeof(Location));
  use->location->line = loc->line;
  use->location->column = loc->column;
  use->location->fileName = strdup(loc->fileName);
  use->statementIndex = stmtIndex;
  use->next = NULL;

  // Append to the end of the list
  if (symbol->uses == NULL) {
    symbol->uses = use;
  } else {
    UsePoint *current = symbol->uses;
    while (current->next != NULL) {
      current = current->next;
    }
    current->next = use;
  }

  symbol->useCount++;
  symbol->lastUse = use;  // always points to the most recent one
}
```

### Change in `inferFactorType`

```c
Type inferFactorType(SymbolTable *stack, Factor *factor, unsigned int stmtIndex) {
  // ... existing code ...

  if (factor->identifier != NULL) {
    Symbol *symbol = lookupSymbol(stack, factor->identifier->name);
    if (!symbol) {
      fprintf(stderr, "Error: variable '%s' not declared\n",
              factor->identifier->name);
      exit(1);
    }

    // NEW: record the use
    recordUse(symbol, factor->location, stmtIndex);

    symbol->isUsed = 1;
    return symbol->type;
  }

  // ... rest of the code ...
}
```

---

## 3. Deciding the allocation (heap vs stack)

| Type | Allocation in C | Needs `free()`? |
|------|---------------|-------------------|
| `int` | Stack: `int x;` | No |
| `double` | Stack: `double x;` | No |
| `string` | Heap: `char *s = strdup(...);` | **Yes** |

### Deciding whether a symbol needs free

```c
void determineNeedsFree(Symbol *symbol) {
  switch (symbol->type) {
    case TYPE_STRING:
      symbol->needsFree = 1;
      break;
    case TYPE_INT:
    case TYPE_DOUBLE:
    default:
      symbol->needsFree = 0;
      break;
  }
}
```

---

## 4. Liveness analysis (new phase)

### Structure

```c
typedef struct LivenessAnalyzer {
  SymbolTable *symbolTable;
  Ast *ast;
} LivenessAnalyzer;

LivenessAnalyzer *createLivenessAnalyzer(SymbolTable *st, Ast *ast);
void analyzeLiveness(LivenessAnalyzer *analyzer);
void destroyLivenessAnalyzer(LivenessAnalyzer *analyzer);
```

### Basic algorithm

```c
void analyzeLiveness(LivenessAnalyzer *analyzer) {
  // For each symbol in the table
  SymbolTable *scope = analyzer->symbolTable;

  while (scope != NULL) {
    Symbol *sym = scope->symbols;

    while (sym != NULL) {
      // lastUse was already computed during the semantic analysis
      // Additional checks can be done here

      if (sym->useCount == 0 && sym->isUsed == 0) {
        printf("Warning: variable '%s' declared but never used\n", sym->name);
      }

      determineNeedsFree(sym);

      sym = sym->next;
    }

    scope = scope->next;
  }
}
```

---

## 5. Code generation with automatic frees

### Approach 1: free after the last use (aggressive)

```c
void codegen_statement(FILE *out, Statement *stmt, SymbolTable *symbols,
                       unsigned int stmtIndex) {
  // Emit the statement code
  switch (stmt->type) {
    case ASSIGNMENT_STATEMENT:
      codegen_assignment(out, stmt->assignment);
      break;
    case PRINT_STATEMENT:
      codegen_print(out, stmt->print_statement);
      break;
    // ...
  }

  // Check whether any variable had its last use in this statement
  emit_frees_for_statement(out, symbols, stmtIndex);
}

void emit_frees_for_statement(FILE *out, SymbolTable *symbols,
                               unsigned int stmtIndex) {
  SymbolTable *scope = symbols;

  while (scope != NULL) {
    Symbol *sym = scope->symbols;

    while (sym != NULL) {
      if (sym->needsFree &&
          !sym->wasFreed &&
          sym->lastUse != NULL &&
          sym->lastUse->statementIndex == stmtIndex) {

        fprintf(out, "    free(%s); // auto-free after last use\n", sym->name);
        sym->wasFreed = 1;
      }

      sym = sym->next;
    }

    scope = scope->next;
  }
}
```

### Approach 2: free at the end of the scope (simpler)

Similar to C++ RAII. Safer and easier to implement:

```c
void codegen_block_end(FILE *out, SymbolTable *scope) {
  Symbol *sym = scope->symbols;

  // Free every variable declared in this scope
  while (sym != NULL) {
    if (sym->needsFree && !sym->wasFreed) {
      fprintf(out, "    free(%s); // auto-free at end of scope\n", sym->name);
      sym->wasFreed = 1;
    }
    sym = sym->next;
  }

  fprintf(out, "}\n");
}
```

---

## 6. Control flow

### Problem

With `if` statements, the last use can depend on the execution path:

```c
var string msg;
msg = "hello";

if (x) {
    print(msg);  // last use IF x == true
}

print(msg);      // last use IF x == false
```

### Solution: use the worst-case last use

The free must come **after the last possible use on every path**:

```c
// Generated code:
char *msg = strdup("hello");

if (x) {
    printf("%s\n", msg);
}

printf("%s\n", msg);
free(msg);  // free after the last possible use
```

### Control-flow algorithm

```c
unsigned int findLastPossibleUse(Symbol *sym, Ast *ast) {
  unsigned int maxIndex = 0;
  UsePoint *use = sym->uses;

  while (use != NULL) {
    if (use->statementIndex > maxIndex) {
      maxIndex = use->statementIndex;
    }
    use = use->next;
  }

  return maxIndex;
}
```

---

## 7. Complete example

### Input (SACompiler language)

```
var string name;
var int age;

name = "Ada";
age = 36;

print(name);
print(age);
```

### Output (generated C with memory management)

```c
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main() {
    char *name;
    int age;

    name = strdup("Ada");
    age = 36;

    printf("%s\n", name);
    printf("%d\n", age);

    free(name);  // auto-free: last use was the print above
    // age does not need free (stack allocated)

    return 0;
}
```

---

## 8. Full compiler pipeline

```
┌─────────────────────────────────────┐
│  1. Lexical Analysis                │
│     Input: Source code              │
│     Output: Token stream            │
└─────────────────────────────────────┘
                 ↓
┌─────────────────────────────────────┐
│  2. Syntax Analysis (Parser)        │
│     Input: Tokens                   │
│     Output: AST                     │
└─────────────────────────────────────┘
                 ↓
┌─────────────────────────────────────┐
│  3. Semantic Analysis               │
│     Input: AST                      │
│     Output: AST + Symbol Table      │
│     - Type checking                 │
│     - Collects every use            │
│     - Records lastUse               │
└─────────────────────────────────────┘
                 ↓
┌─────────────────────────────────────┐
│  4. Liveness Analysis (NEW)         │
│     Input: AST + Symbol Table       │
│     Output: Liveness info           │
│     - Computes the real last use    │
│     - Takes control flow into account│
│     - Marks needsFree               │
└─────────────────────────────────────┘
                 ↓
┌─────────────────────────────────────┐
│  5. Code Generation                 │
│     Input: AST + Symbol Table       │
│            + Liveness info          │
│     Output: Target code (C/ASM)     │
│     - Emits declarations            │
│     - Emits statements              │
│     - Inserts automatic free()      │
└─────────────────────────────────────┘
```

---

## 9. Files to create / change

| File | Action | Description |
|---------|------|-----------|
| `src/Semantic/includes/Semantic.h` | Change | Add `UsePoint`, extend `Symbol` |
| `src/Semantic/Semantic.c` | Change | Implement `recordUse()` |
| `src/Liveness/Liveness.h` | **Create** | Liveness analysis header |
| `src/Liveness/Liveness.c` | **Create** | Liveness analysis implementation |
| `src/CodeGen/CodeGen.c` | Change | Use the liveness information to emit frees |

---

## 10. References

- **Liveness Analysis**: https://en.wikipedia.org/wiki/Live_variable_analysis
- **Rust Ownership**: https://doc.rust-lang.org/book/ch04-00-understanding-ownership.html
- **RAII Pattern**: https://en.wikipedia.org/wiki/Resource_acquisition_is_initialization
