#ifndef LLVM_INTERNAL_H
#define LLVM_INTERNAL_H

// State shared by the files of the LLVM back-end (not part of the Backend
// interface): LLVMBackend.c owns the module, target and emission,
// LLVMLower.c lowers the typed AST into the module.

#include "../../includes/Backend.h"

#include <llvm-c/Core.h>
#include <llvm-c/DebugInfo.h>
#include <llvm-c/TargetMachine.h>

// Runtime functions the generated code may call (runtime/include/sa_rt.h).
// Declared in the module on first use.
typedef enum {
  RUNTIME_PRINT_INT = 0,
  RUNTIME_PRINT_DOUBLE, // sa_print_double (double.bits = 64)
  RUNTIME_PRINT_FLOAT,  // sa_print_float (double.bits = 32)
  RUNTIME_PANIC,
  RUNTIME_FUNCTION_COUNT
} RuntimeFunction;

// A variable visible at the point being lowered: a global (LLVM global) or a
// local (alloca in the entry block). Bindings form a stack: entering a block
// remembers its height, leaving it pops the block's variables. Lookups go
// through a hash table whose bucket chains link bindings with `previous`,
// innermost first, so popping restores the outer binding of a name.
typedef struct VariableBinding {
  const char *name;
  Type type;
  LLVMTypeRef llvmType;
  LLVMValueRef storage; // pointer to the variable (global or alloca)
  int previous;         // previous binding in the same bucket, or -1
} VariableBinding;

typedef struct VariableScope {
  VariableBinding *bindings;
  int count;
  int capacity;
  int *buckets;    // index of the innermost binding of the bucket, or -1
  int bucketCount; // power of two
} VariableScope;

// Per-function lowering state. Every function (sa_main, and user functions
// once they are lowered) is entered with llvmEnterFunction, which saves the
// enclosing context and starts a fresh one, and left with llvmLeaveFunction,
// which pops the function's variables and restores the enclosing context.
// Allocas therefore always go to the entry block of the function being
// lowered, and only sa_main's top level declares globals.
typedef struct FunctionContext {
  LLVMValueRef function;
  LLVMBasicBlockRef entryBlock; // entry block of `function` (allocas)
  LLVMValueRef lastAlloca;      // allocas are kept in declaration order
  int blockDepth;          // nesting of blocks / branches inside `function`
  int globalScope;         // 1 for sa_main: declarations at depth 0 are globals
  int scopeHeight;         // variables.count when the function was entered
  LLVMMetadataRef diScope; // enclosing DWARF scope, restored on leave
} FunctionContext;

typedef struct LLVMBackendState {
  CodeGenOptions options;
  char *triple;
  LLVMContextRef context;
  LLVMModuleRef module;
  LLVMBuilderRef builder;
  LLVMTargetMachineRef targetMachine;

  // Language types, sized by the configuration (int.bits, double.bits)
  LLVMTypeRef intType;
  LLVMTypeRef doubleType;
  LLVMTypeRef stringType;
  LLVMTypeRef i32Type;
  LLVMTypeRef i64Type;  // runtime ABI type of `int` (int64_t)
  unsigned pointerBits; // size of a pointer on the target (debug info)

  // Function being lowered (sa_main for top-level statements). Only
  // llvmEnterFunction / llvmLeaveFunction change it.
  FunctionContext current;
  LLVMBuilderRef allocaBuilder; // positioned among the entry block allocas

  // Variables in scope at the point being lowered
  VariableScope variables;

  // Runtime declarations (NULL until used) and their function types
  LLVMValueRef runtime[RUNTIME_FUNCTION_COUNT];
  LLVMTypeRef runtimeType[RUNTIME_FUNCTION_COUNT];

  // Constant strings for sa_panic (NULL until used)
  LLVMValueRef sourceFileString;
  LLVMValueRef divZeroMessage;
  LLVMValueRef emptyString; // "" (initial value of string variables)

  // Debug information (-g); NULL otherwise
  LLVMDIBuilderRef diBuilder;
  LLVMMetadataRef diFile;
  LLVMMetadataRef diCompileUnit;
  LLVMMetadataRef diScope; // innermost scope: subprogram or lexical block
  LLVMMetadataRef diTypes[TYPE_UNKNOWN]; // int, double, string (on first use)
} LLVMBackendState;

// Lowers the statements of the program into the function the builder is
// positioned in (sa_main). Returns 0, or -1 after reporting the first error.
int llvmLowerStatements(LLVMBackendState *state, Program *program);

// Starts lowering `function`, whose builder is positioned at the end of
// `entry`. `diScope` is its DISubprogram (NULL without -g). `globalScope` is
// 1 only for sa_main. The enclosing context is saved in `saved`.
void llvmEnterFunction(LLVMBackendState *state, LLVMValueRef function,
                       LLVMBasicBlockRef entry, LLVMMetadataRef diScope,
                       int globalScope, FunctionContext *saved);

// Ends the function entered with the matching llvmEnterFunction: pops its
// variables and restores the enclosing context and DWARF scope
void llvmLeaveFunction(LLVMBackendState *state, const FunctionContext *saved);

// Frees the lowering state (variable scopes, alloca builder)
void llvmLowerDispose(LLVMBackendState *state);

#endif
