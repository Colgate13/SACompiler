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
  RUNTIME_PANIC,
  RUNTIME_FUNCTION_COUNT
} RuntimeFunction;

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
  LLVMTypeRef i64Type; // runtime ABI type of `int` (int64_t)

  // Function being lowered (sa_main for top-level statements)
  LLVMValueRef function;

  // Runtime declarations (NULL until used) and their function types
  LLVMValueRef runtime[RUNTIME_FUNCTION_COUNT];
  LLVMTypeRef runtimeType[RUNTIME_FUNCTION_COUNT];

  // Constant strings for sa_panic (NULL until used)
  LLVMValueRef sourceFileString;
  LLVMValueRef divZeroMessage;

  // Debug information (-g); NULL otherwise
  LLVMDIBuilderRef diBuilder;
  LLVMMetadataRef diFile;
  LLVMMetadataRef diCompileUnit;
  LLVMMetadataRef diScope; // subprogram of the function being lowered
} LLVMBackendState;

// Lowers the statements of the program into the function the builder is
// positioned in (sa_main). Returns 0, or -1 after reporting the first error.
int llvmLowerStatements(LLVMBackendState *state, Program *program);

#endif
