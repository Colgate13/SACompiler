// LLVM back-end: typed AST -> LLVM IR (LLVM-C API) -> .ll / .s / .o
//
// The generated program defines `i32 @sa_main()`; the runtime (runtime/)
// provides the C `main` that calls it. Generated code only calls sa_*
// runtime symbols, never libc. See docs/codegen.md.

#include "./includes/LLVMBackend.h"
#include "../../Driver/includes/Options.h"
#include "../../Error/includes/Error.h"

#include <llvm-c/Analysis.h>
#include <llvm-c/Core.h>
#include <llvm-c/DebugInfo.h>
#include <llvm-c/Error.h>
#include <llvm-c/Target.h>
#include <llvm-c/TargetMachine.h>
#include <llvm-c/Transforms/PassBuilder.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define COMPONENT "CodeGen"
#define ENTRY_SYMBOL "sa_main"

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

  // Debug information (-g); NULL otherwise
  LLVMDIBuilderRef diBuilder;
  LLVMMetadataRef diFile;
  LLVMMetadataRef diCompileUnit;
} LLVMBackendState;

static int nativeTargetReady = 0;

static int initializeNativeTarget(void) {
  if (nativeTargetReady) {
    return 0;
  }
  if (LLVMInitializeNativeTarget() != 0 ||
      LLVMInitializeNativeAsmPrinter() != 0 ||
      LLVMInitializeNativeAsmParser() != 0) {
    reportError(COMPONENT, "LLVM has no support for the host target");
    return -1;
  }
  nativeTargetReady = 1;
  return 0;
}

static LLVMCodeGenOptLevel codegenOptLevel(int level) {
  switch (level) {
  case 0:
    return LLVMCodeGenLevelNone;
  case 1:
    return LLVMCodeGenLevelLess;
  case 2:
    return LLVMCodeGenLevelDefault;
  default:
    return LLVMCodeGenLevelAggressive;
  }
}

static const char *statementKindName(const Statement *statement) {
  switch (statement->type) {
  case PRINT_STATEMENT:
    return "print statement";
  case ASSIGNMENT_STATEMENT:
    return "assignment";
  case VARIABLE_DECLARATION_STATEMENT:
    return "variable declaration";
  case IF_STATEMENT:
    return "if statement";
  case BLOCK:
    return "block";
  case FUNCTION_DECLARATION_STATEMENT:
    return "function declaration";
  case RETURN_STATEMENT:
    return "return statement";
  case CALL_STATEMENT:
    return "call statement";
  default:
    return "statement";
  }
}

// ---------------------------------------------------------------------------
// Debug information

static void setupDebugInfo(LLVMBackendState *state) {
  const char *path = state->options.sourcePath;
  const char *slash = strrchr(path, '/');
  const char *fileName = slash != NULL ? slash + 1 : path;

  char directory[PATH_MAX];
  if (slash != NULL && path[0] == '/') {
    snprintf(directory, sizeof directory, "%.*s", (int)(slash - path), path);
  } else if (getcwd(directory, sizeof directory) == NULL) {
    snprintf(directory, sizeof directory, ".");
  }
  if (slash != NULL && path[0] != '/') {
    size_t used = strlen(directory);
    snprintf(directory + used, sizeof directory - used, "/%.*s",
             (int)(slash - path), path);
  }

  state->diBuilder = LLVMCreateDIBuilder(state->module);
  state->diFile =
      LLVMDIBuilderCreateFile(state->diBuilder, fileName, strlen(fileName),
                              directory, strlen(directory));
  const char *producer = "SACompiler " SACOMPILER_VERSION;
  state->diCompileUnit = LLVMDIBuilderCreateCompileUnit(
      state->diBuilder, LLVMDWARFSourceLanguageC, state->diFile, producer,
      strlen(producer), state->options.config->optLevel > 0, "", 0, 0, "", 0,
      LLVMDWARFEmissionFull, 0, 1, 0, "", 0, "", 0);

  LLVMAddModuleFlag(state->module, LLVMModuleFlagBehaviorWarning,
                    "Debug Info Version", strlen("Debug Info Version"),
                    LLVMValueAsMetadata(LLVMConstInt(
                        state->i32Type, LLVMDebugMetadataVersion(), 0)));
  LLVMAddModuleFlag(state->module, LLVMModuleFlagBehaviorWarning,
                    "Dwarf Version", strlen("Dwarf Version"),
                    LLVMValueAsMetadata(LLVMConstInt(state->i32Type, 5, 0)));
}

static LLVMMetadataRef debugFunction(LLVMBackendState *state,
                                     LLVMValueRef function, const char *name,
                                     unsigned line) {
  LLVMMetadataRef type = LLVMDIBuilderCreateSubroutineType(
      state->diBuilder, state->diFile, NULL, 0, LLVMDIFlagZero);
  LLVMMetadataRef subprogram = LLVMDIBuilderCreateFunction(
      state->diBuilder, state->diFile, name, strlen(name), name, strlen(name),
      state->diFile, line, type, 0, 1, line, LLVMDIFlagZero,
      state->options.config->optLevel > 0);
  LLVMSetSubprogram(function, subprogram);
  return subprogram;
}

// ---------------------------------------------------------------------------
// Verification

static int verifyModule(LLVMBackendState *state, const char *when) {
  char *message = NULL;
  if (LLVMVerifyModule(state->module, LLVMReturnStatusAction, &message) != 0) {
    reportError(COMPONENT,
                "internal compiler error: invalid LLVM module %s:\n%s", when,
                message != NULL ? message : "(no details)");
    if (state->options.verbose) {
      char *ir = LLVMPrintModuleToString(state->module);
      fprintf(stderr, "%s", ir);
      LLVMDisposeMessage(ir);
    }
    LLVMDisposeMessage(message);
    return -1;
  }
  LLVMDisposeMessage(message);
  return 0;
}

// ---------------------------------------------------------------------------
// Back-end interface

static void llvmDestroy(void *opaque) {
  LLVMBackendState *state = opaque;
  if (state == NULL) {
    return;
  }
  if (state->diBuilder != NULL) {
    LLVMDisposeDIBuilder(state->diBuilder);
  }
  if (state->builder != NULL) {
    LLVMDisposeBuilder(state->builder);
  }
  if (state->module != NULL) {
    LLVMDisposeModule(state->module);
  }
  if (state->targetMachine != NULL) {
    LLVMDisposeTargetMachine(state->targetMachine);
  }
  if (state->context != NULL) {
    LLVMContextDispose(state->context);
  }
  LLVMDisposeMessage(state->triple);
  free(state);
}

static void *llvmCreate(const CodeGenOptions *options) {
  if (initializeNativeTarget() != 0) {
    return NULL;
  }

  LLVMBackendState *state = calloc(1, sizeof *state);
  if (state == NULL) {
    fatalError(COMPONENT, "out of memory");
  }
  state->options = *options;
  state->triple = LLVMGetDefaultTargetTriple();

  LLVMTargetRef target = NULL;
  char *message = NULL;
  if (LLVMGetTargetFromTriple(state->triple, &target, &message) != 0) {
    reportError(COMPONENT, "unknown target '%s': %s", state->triple, message);
    LLVMDisposeMessage(message);
    llvmDestroy(state);
    return NULL;
  }

  // "generic" CPU: the executable runs on any machine of the same arch
  state->targetMachine =
      LLVMCreateTargetMachine(target, state->triple, "generic", "",
                              codegenOptLevel(options->config->optLevel),
                              LLVMRelocPIC, LLVMCodeModelDefault);
  if (state->targetMachine == NULL) {
    reportError(COMPONENT, "cannot create a target machine for '%s'",
                state->triple);
    llvmDestroy(state);
    return NULL;
  }

  state->context = LLVMContextCreate();
  state->module =
      LLVMModuleCreateWithNameInContext(options->sourcePath, state->context);
  LLVMSetSourceFileName(state->module, options->sourcePath,
                        strlen(options->sourcePath));
  LLVMSetTarget(state->module, state->triple);
  LLVMTargetDataRef dataLayout =
      LLVMCreateTargetDataLayout(state->targetMachine);
  char *layout = LLVMCopyStringRepOfTargetData(dataLayout);
  LLVMSetDataLayout(state->module, layout);
  LLVMDisposeMessage(layout);
  LLVMDisposeTargetData(dataLayout);

  state->builder = LLVMCreateBuilderInContext(state->context);
  state->i32Type = LLVMInt32TypeInContext(state->context);
  state->intType =
      LLVMIntTypeInContext(state->context, (unsigned)options->config->intBits);
  state->doubleType = options->config->doubleBits == 32
                          ? LLVMFloatTypeInContext(state->context)
                          : LLVMDoubleTypeInContext(state->context);
  state->stringType = LLVMPointerTypeInContext(state->context, 0);

  if (options->debugInfo) {
    setupDebugInfo(state);
  }
  return state;
}

static int lowerStatement(LLVMBackendState *state, Statement *statement) {
  (void)state;
  // CG0 skeleton: statement lowering is added by the following tickets
  codegenError(statement->location,
               "%s is not supported by the LLVM back-end yet",
               statementKindName(statement));
  return -1;
}

static int llvmLower(void *opaque, Program *program) {
  LLVMBackendState *state = opaque;

  LLVMTypeRef entryType = LLVMFunctionType(state->i32Type, NULL, 0, 0);
  LLVMValueRef entry = LLVMAddFunction(state->module, ENTRY_SYMBOL, entryType);
  LLVMBasicBlockRef body =
      LLVMAppendBasicBlockInContext(state->context, entry, "entry");
  LLVMPositionBuilderAtEnd(state->builder, body);

  LLVMMetadataRef scope = NULL;
  if (state->diBuilder != NULL) {
    scope = debugFunction(state, entry, ENTRY_SYMBOL, 1);
  }

  for (StatementTail *tail = program->statement_tail; tail != NULL;
       tail = tail->next) {
    if (tail->statement == NULL) {
      break;
    }
    if (lowerStatement(state, tail->statement) != 0) {
      return -1;
    }
  }

  if (scope != NULL) {
    LLVMMetadataRef location =
        LLVMDIBuilderCreateDebugLocation(state->context, 1, 0, scope, NULL);
    LLVMSetCurrentDebugLocation2(state->builder, location);
  }
  LLVMBuildRet(state->builder, LLVMConstInt(state->i32Type, 0, 0));

  if (state->diBuilder != NULL) {
    LLVMDIBuilderFinalize(state->diBuilder);
  }
  return verifyModule(state, "after lowering");
}

static int llvmOptimize(void *opaque) {
  LLVMBackendState *state = opaque;
  int level = state->options.config->optLevel;
  if (level == 0) {
    return 0;
  }

  char pipeline[32];
  snprintf(pipeline, sizeof pipeline, "default<O%d>", level);
  LLVMPassBuilderOptionsRef passOptions = LLVMCreatePassBuilderOptions();
  LLVMErrorRef error =
      LLVMRunPasses(state->module, pipeline, state->targetMachine, passOptions);
  LLVMDisposePassBuilderOptions(passOptions);
  if (error != NULL) {
    char *message = LLVMGetErrorMessage(error);
    reportError(COMPONENT, "optimization pipeline '%s' failed: %s", pipeline,
                message);
    LLVMDisposeErrorMessage(message);
    return -1;
  }
  return verifyModule(state, "after optimization");
}

// Writes `size` bytes to `path` ("-" = stdout). LLVM's own file streams are
// not used: they abort with "LLVM ERROR: IO failure" on a write error instead
// of returning it. A partially written file is removed.
static int writeOutput(const char *path, const char *data, size_t size) {
  if (strcmp(path, "-") == 0) {
    errno = 0;
    size_t written = fwrite(data, 1, size, stdout);
    int failed = written != size || fflush(stdout) != 0 || ferror(stdout);
    if (failed) {
      reportError(COMPONENT, "cannot write to standard output: %s",
                  errno != 0 ? strerror(errno) : "write error");
      return -1;
    }
    return 0;
  }

  FILE *file = fopen(path, "wb");
  if (file == NULL) {
    reportError(COMPONENT, "cannot write '%s': %s", path, strerror(errno));
    return -1;
  }
  errno = 0;
  size_t written = fwrite(data, 1, size, file);
  int failed = written != size || fflush(file) != 0 || ferror(file);
  int savedErrno = errno;
  if (fclose(file) != 0 && !failed) {
    failed = 1;
    savedErrno = errno;
  }
  if (failed) {
    reportError(COMPONENT, "cannot write '%s': %s", path,
                savedErrno != 0 ? strerror(savedErrno) : "write error");
    unlink(path);
    return -1;
  }
  return 0;
}

static int llvmEmit(void *opaque, BackendArtifact artifact, const char *path) {
  LLVMBackendState *state = opaque;

  if (artifact == BACKEND_ARTIFACT_IR) {
    char *ir = LLVMPrintModuleToString(state->module);
    int status = writeOutput(path, ir, strlen(ir));
    LLVMDisposeMessage(ir);
    return status;
  }

  if (artifact == BACKEND_ARTIFACT_OBJECT && strcmp(path, "-") == 0) {
    reportError(COMPONENT, "object files cannot be written to stdout");
    return -1;
  }

  char *message = NULL;
  LLVMMemoryBufferRef buffer = NULL;
  LLVMCodeGenFileType type =
      artifact == BACKEND_ARTIFACT_ASM ? LLVMAssemblyFile : LLVMObjectFile;
  if (LLVMTargetMachineEmitToMemoryBuffer(state->targetMachine, state->module,
                                          type, &message, &buffer) != 0) {
    reportError(COMPONENT, "cannot generate %s: %s",
                artifact == BACKEND_ARTIFACT_ASM ? "assembly" : "object code",
                message);
    LLVMDisposeMessage(message);
    return -1;
  }
  int status =
      writeOutput(path, LLVMGetBufferStart(buffer), LLVMGetBufferSize(buffer));
  LLVMDisposeMemoryBuffer(buffer);
  return status;
}

const Backend llvmBackend = {
    .name = "llvm",
    .description = "LLVM IR through the LLVM-C API, native code via "
                   "LLVMTargetMachine",
    .create = llvmCreate,
    .lower = llvmLower,
    .optimize = llvmOptimize,
    .emit = llvmEmit,
    .destroy = llvmDestroy,
};
