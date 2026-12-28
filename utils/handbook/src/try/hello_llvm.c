/* hello_llvm.c: o menor "compilador" possível com a API C do LLVM.
 * Gera um módulo com main() que chama printf("%d\n", 6 * 7) e grava hello.o
 * Build: clang hello_llvm.c $(llvm-config-19 --cflags --ldflags --libs core analysis target native) -o hello_llvm
 * Uso:   ./hello_llvm && clang hello.o -o hello && ./hello   → 42            */
#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <stdio.h>
#include <stdlib.h>

int main(void) {
  LLVMContextRef ctx = LLVMContextCreate();
  LLVMModuleRef mod = LLVMModuleCreateWithNameInContext("hello", ctx);
  LLVMBuilderRef b = LLVMCreateBuilderInContext(ctx);

  LLVMTypeRef i32 = LLVMInt32TypeInContext(ctx);
  LLVMTypeRef ptr = LLVMPointerTypeInContext(ctx, 0);

  /* declare i32 @printf(ptr, ...) */
  LLVMTypeRef printf_ty = LLVMFunctionType(i32, (LLVMTypeRef[]){ptr}, 1, /*vararg*/ 1);
  LLVMValueRef printf_fn = LLVMAddFunction(mod, "printf", printf_ty);

  /* define i32 @main() { entry: ... } */
  LLVMTypeRef main_ty = LLVMFunctionType(i32, NULL, 0, 0);
  LLVMValueRef main_fn = LLVMAddFunction(mod, "main", main_ty);
  LLVMBasicBlockRef entry = LLVMAppendBasicBlockInContext(ctx, main_fn, "entry");
  LLVMPositionBuilderAtEnd(b, entry);

  LLVMValueRef six = LLVMConstInt(i32, 6, /*signed*/ 1);
  LLVMValueRef seven = LLVMConstInt(i32, 7, 1);
  LLVMValueRef prod = LLVMBuildMul(b, six, seven, "prod"); /* constante: o builder já dobra para 42 */
  LLVMValueRef fmt = LLVMBuildGlobalStringPtr(b, "%d\n", "fmt");
  LLVMBuildCall2(b, printf_ty, printf_fn, (LLVMValueRef[]){fmt, prod}, 2, "");
  LLVMBuildRet(b, LLVMConstInt(i32, 0, 0));

  /* 1. verificar */
  char *err = NULL;
  if (LLVMVerifyModule(mod, LLVMReturnStatusAction, &err)) {
    fprintf(stderr, "verify: %s\n", err);
    return 1;
  }
  LLVMDisposeMessage(err);

  /* 2. mostrar o IR */
  char *ir = LLVMPrintModuleToString(mod);
  fputs(ir, stdout);
  LLVMDisposeMessage(ir);

  /* 3. emitir objeto para a máquina atual */
  LLVMInitializeNativeTarget();
  LLVMInitializeNativeAsmPrinter();
  char *triple = LLVMGetDefaultTargetTriple();
  LLVMTargetRef target;
  if (LLVMGetTargetFromTriple(triple, &target, &err)) {
    fprintf(stderr, "target: %s\n", err);
    return 1;
  }
  LLVMTargetMachineRef tm = LLVMCreateTargetMachine(
      target, triple, "generic", "", LLVMCodeGenLevelDefault, LLVMRelocPIC, LLVMCodeModelDefault);
  LLVMTargetDataRef dl = LLVMCreateTargetDataLayout(tm);
  LLVMSetTarget(mod, triple);
  LLVMSetModuleDataLayout(mod, dl);
  if (LLVMTargetMachineEmitToFile(tm, mod, "hello.o", LLVMObjectFile, &err)) {
    fprintf(stderr, "emit: %s\n", err);
    return 1;
  }

  /* 4. liberar na ordem inversa */
  LLVMDisposeTargetData(dl);
  LLVMDisposeTargetMachine(tm);
  LLVMDisposeMessage(triple);
  LLVMDisposeBuilder(b);
  LLVMDisposeModule(mod);
  LLVMContextDispose(ctx);
  return 0;
}
