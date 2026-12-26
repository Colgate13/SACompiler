#ifndef BACKEND_H
#define BACKEND_H

// Back-end interface.
//
// The front-end hands the typed AST to a Backend and asks it for artifacts;
// it knows nothing about LLVM. A new back-end (for example a future SACompiler
// IR, "SIR", with its own passes) implements this struct and is added to the
// table in CodeGen.c, without changes to the lexer, parser or semantic
// analysis. Linking is done by the driver, not by the back-end.
//
// Every function that returns int returns 0 on success and -1 after printing
// the error (through reportError / codegenError).

#include "../../Driver/includes/Config.h"
#include "../../Parser/includes/Parser.h"

typedef struct CodeGenOptions {
  const char *sourcePath;       // input file: module name and debug info
  const CompilerConfig *config; // int.bits, double.bits, checks, opt.level
  int debugInfo;                // -g: emit DWARF
  int verbose;                  // -v: extra back-end diagnostics on stderr
} CodeGenOptions;

typedef enum {
  BACKEND_ARTIFACT_IR = 0, // textual IR (LLVM: .ll)
  BACKEND_ARTIFACT_ASM,    // target assembly (.s)
  BACKEND_ARTIFACT_OBJECT  // relocatable object file (.o)
} BackendArtifact;

typedef struct Backend {
  const char *name;
  const char *description;
  // Allocates the back-end state; NULL on error (already reported)
  void *(*create)(const CodeGenOptions *options);
  // Lowers the typed AST into the back-end module and verifies it
  int (*lower)(void *state, Program *program);
  // Runs the optimization pipeline selected by opt.level, then verifies
  int (*optimize)(void *state);
  // Writes an artifact; the path "-" means stdout (IR and assembly only)
  int (*emit)(void *state, BackendArtifact artifact, const char *path);
  void (*destroy)(void *state);
} Backend;

// Back-end used when none is selected (the LLVM back-end)
const Backend *backendDefault(void);
// Looks a back-end up by name; NULL if there is none
const Backend *backendFind(const char *name);

// Diagnostics shared by back-ends: "<SACompiler::CodeGen> Error: ..." plus
// the position, in the same format as semantic errors. Does not exit.
void codegenError(const Location *location, const char *format, ...)
    __attribute__((format(printf, 2, 3)));

#endif
