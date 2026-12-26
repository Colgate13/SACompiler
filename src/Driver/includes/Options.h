#ifndef OPTIONS_H
#define OPTIONS_H

#include "Config.h"

#define SACOMPILER_VERSION "0.2.0-dev"

// --config may be repeated; files are applied in command line order
#define OPTIONS_MAX_CONFIG_FILES 16

// Last phase to run (--stop-after). PHASE_LINK runs the whole pipeline.
typedef enum {
  PHASE_LEX = 0,
  PHASE_PARSE,
  PHASE_SEMA,
  PHASE_CODEGEN,
  PHASE_LINK
} StopPhase;

// Output artifact (--emit)
typedef enum { EMIT_LLVM = 0, EMIT_ASM, EMIT_OBJ, EMIT_EXE } EmitKind;

// Intermediate representations printed to stdout (--dump, a bit set)
enum {
  DUMP_TOKENS = 1u << 0,
  DUMP_AST = 1u << 1,
  DUMP_TYPED_AST = 1u << 2,
  DUMP_LLVM = 1u << 3,
  DUMP_ASM = 1u << 4
};

typedef struct CompilerOptions {
  const char *inputPath;
  const char *astJsonPath; // legacy 2nd positional argument: AST JSON file
  const char *outputPath;  // -o; NULL = derived from the input name
  const char *configPaths[OPTIONS_MAX_CONFIG_FILES]; // --config, in order
  int configCount;
  const char *runtimePath; // --runtime; NULL = SA_RUNTIME or next to the binary
  const char *linker;      // --linker; default SA_DEFAULT_LINKER (build CC)
  EmitKind emit;
  unsigned int dumps;
  StopPhase stopAfter;
  int timePhases;
  int verbose;
  int debugInfo;
  CompilerConfig config; // defaults < --config file < -C settings
} CompilerOptions;

typedef enum {
  OPTIONS_RUN = 0,   // compile
  OPTIONS_EXIT_OK,   // --help, --version, -C help, --print-config: done
  OPTIONS_EXIT_ERROR // usage or configuration error (already printed)
} OptionsResult;

OptionsResult parseOptions(int argc, char **argv, CompilerOptions *options);
void printUsage(FILE *out);

// 1 when `a` and `b` name the same file: same device and inode when both
// exist (catches "./x", hard links and symlinks), same text otherwise.
int pathsSameFile(const char *a, const char *b);

const char *stopPhaseName(StopPhase phase);
const char *emitKindName(EmitKind kind);

// Output path for the selected --emit (parseOptions already refused paths
// that would overwrite the input): -o if given, otherwise the input file
// name without directory and extension plus .ll / .s / .o / nothing (exe).
// Returns a heap string.
char *defaultOutputPath(const CompilerOptions *options);

#endif
