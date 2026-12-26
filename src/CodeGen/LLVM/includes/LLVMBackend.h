#ifndef LLVM_BACKEND_H
#define LLVM_BACKEND_H

#include "../../includes/Backend.h"

// Back-end that lowers the typed AST to LLVM IR with the LLVM-C API and emits
// IR, assembly or object files through an LLVMTargetMachine.
extern const Backend llvmBackend;

#endif
