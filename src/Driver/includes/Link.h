#ifndef LINK_H
#define LINK_H

#include "Options.h"
#include "Phase.h"

// Path of the runtime library to link: --runtime, else $SA_RUNTIME, else
// libsa_rt.a in the directory of the running SACompiler binary. Returns a
// heap string, or NULL after printing an error when the file is not readable.
char *findRuntime(const CompilerOptions *options);

// Runs `<linker> <object> <runtime> -o <output>` (the linker driver adds libc
// and the C start files). Returns 0 or -1 after printing the error.
int linkExecutable(const char *linker, const char *objectPath,
                   const char *runtimePath, const char *outputPath,
                   const PhaseLog *log);

#endif
