#include "./includes/Link.h"
#include "../Error/includes/Error.h"

#include <errno.h>
#include <limits.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define LINK_COMPONENT "Link"
#define RUNTIME_LIBRARY "libsa_rt.a"

extern char **environ;

static char *copyOrDie(const char *text) {
  char *copy = strdup(text);
  if (copy == NULL) {
    fatalError(LINK_COMPONENT, "out of memory");
  }
  return copy;
}

char *findRuntime(const CompilerOptions *options) {
  const char *source = "--runtime";
  char *path = NULL;

  if (options->runtimePath != NULL) {
    path = copyOrDie(options->runtimePath);
  } else if (getenv("SA_RUNTIME") != NULL && *getenv("SA_RUNTIME") != '\0') {
    source = "SA_RUNTIME";
    path = copyOrDie(getenv("SA_RUNTIME"));
  } else {
    source = "the SACompiler directory";
    char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof self - 1);
    if (length < 0) {
      reportError(LINK_COMPONENT,
                  "cannot locate the runtime library: %s (use --runtime)",
                  strerror(errno));
      return NULL;
    }
    self[length] = '\0';
    char *slash = strrchr(self, '/');
    if (slash != NULL) {
      slash[1] = '\0';
    }
    size_t size = strlen(self) + sizeof RUNTIME_LIBRARY;
    path = malloc(size);
    if (path == NULL) {
      fatalError(LINK_COMPONENT, "out of memory");
    }
    snprintf(path, size, "%s%s", self, RUNTIME_LIBRARY);
  }

  if (access(path, R_OK) != 0) {
    reportError(LINK_COMPONENT,
                "runtime library '%s' (from %s) is not readable: %s (build it "
                "with 'make' or pass --runtime=<path>)",
                path, source, strerror(errno));
    free(path);
    return NULL;
  }
  return path;
}

int linkExecutable(const char *linker, const char *objectPath,
                   const char *runtimePath, const char *outputPath,
                   const PhaseLog *log) {
  char *argv[] = {copyOrDie(linker),      copyOrDie(objectPath),
                  copyOrDie(runtimePath), copyOrDie("-o"),
                  copyOrDie(outputPath),  NULL};

  phaseNote(log, "link command: %s %s %s %s %s", argv[0], argv[1], argv[2],
            argv[3], argv[4]);

  int status = -1;
  pid_t pid = 0;
  int spawnError = posix_spawnp(&pid, linker, NULL, NULL, argv, environ);
  if (spawnError != 0) {
    reportError(LINK_COMPONENT, "cannot run linker '%s': %s (use --linker)",
                linker, strerror(spawnError));
  } else {
    int waitStatus = 0;
    while (waitpid(pid, &waitStatus, 0) < 0) {
      if (errno != EINTR) {
        reportError(LINK_COMPONENT, "waiting for the linker failed: %s",
                    strerror(errno));
        waitStatus = -1;
        break;
      }
    }
    if (waitStatus != -1 && WIFEXITED(waitStatus) &&
        WEXITSTATUS(waitStatus) == 0) {
      status = 0;
    } else if (waitStatus != -1) {
      reportError(LINK_COMPONENT, "linker '%s' failed (%s %d)", linker,
                  WIFEXITED(waitStatus) ? "exit status" : "signal",
                  WIFEXITED(waitStatus) ? WEXITSTATUS(waitStatus)
                                        : WTERMSIG(waitStatus));
    }
  }

  for (int i = 0; argv[i] != NULL; i++) {
    free(argv[i]);
  }
  return status;
}
