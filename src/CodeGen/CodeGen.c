#include "./LLVM/includes/LLVMBackend.h"
#include "./includes/Backend.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const Backend *const backends[] = {&llvmBackend};

#define BACKEND_COUNT (sizeof backends / sizeof backends[0])

const Backend *backendDefault(void) { return backends[0]; }

const Backend *backendFind(const char *name) {
  for (size_t i = 0; i < BACKEND_COUNT; i++) {
    if (strcmp(backends[i]->name, name) == 0) {
      return backends[i];
    }
  }
  return NULL;
}

void codegenError(const Location *location, const char *format, ...) {
  va_list args;
  va_start(args, format);
  fprintf(stderr, "\033[31m<SACompiler::CodeGen> Error: ");
  vfprintf(stderr, format, args);
  fprintf(stderr, "\033[0m\n");
  va_end(args);

  if (location != NULL) {
    fprintf(stderr, "Position: %s, Line %zu, Column %zu\n",
            location->fileName ? location->fileName : "?", location->line + 1,
            location->column);
  }
}
