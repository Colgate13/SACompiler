/*
 * SACompiler runtime entry point: the C `main` of every generated program.
 * Kept in its own object file so the rest of the runtime can be linked into
 * unit tests that have their own main.
 */
#include "include/sa_rt.h"

#include <stdio.h>

int main(void) {
  int32_t status = sa_main();
  if (fflush(stdout) != 0) {
    return 1;
  }
  return (int)status;
}
