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

char *runtimeCandidate(const CompilerOptions *options, const char **source) {
  char *path = NULL;
  *source = "--runtime";

  if (options->runtimePath != NULL) {
    path = copyOrDie(options->runtimePath);
  } else if (getenv("SA_RUNTIME") != NULL && *getenv("SA_RUNTIME") != '\0') {
    *source = "SA_RUNTIME";
    path = copyOrDie(getenv("SA_RUNTIME"));
  } else {
    *source = "the SACompiler directory";
    char self[PATH_MAX];
    ssize_t length = readlink("/proc/self/exe", self, sizeof self - 1);
    if (length < 0) {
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
  return path;
}

char *findRuntime(const CompilerOptions *options) {
  const char *source = NULL;
  char *path = runtimeCandidate(options, &source);
  if (path == NULL) {
    reportError(LINK_COMPONENT,
                "cannot locate the runtime library: %s (use --runtime)",
                strerror(errno));
    return NULL;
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
  // The linker command is split into words on blanks (no shell quoting), so
  // --linker='clang -fuse-ld=lld' passes extra arguments to the driver.
  char *words = copyOrDie(linker);
  size_t wordCount = 0;
  for (char *p = words; *p != '\0';) {
    while (*p == ' ' || *p == '\t') {
      p++;
    }
    if (*p == '\0') {
      break;
    }
    wordCount++;
    while (*p != '\0' && *p != ' ' && *p != '\t') {
      p++;
    }
  }
  if (wordCount == 0) {
    reportError(LINK_COMPONENT, "the linker command is empty (use --linker)");
    free(words);
    return -1;
  }

  char **argv = malloc((wordCount + 6) * sizeof *argv);
  if (argv == NULL) {
    fatalError(LINK_COMPONENT, "out of memory");
  }
  size_t argc = 0;
  for (char *word = strtok(words, " \t"); word != NULL;
       word = strtok(NULL, " \t")) {
    argv[argc++] = word;
  }
  argv[argc++] = (char *)objectPath;
  argv[argc++] = (char *)runtimePath;
  argv[argc++] = "-lm"; // sa_sqrt, sa_sqrtf
  argv[argc++] = "-o";
  argv[argc++] = (char *)outputPath;
  argv[argc] = NULL;

  if (log != NULL && log->verbose) {
    size_t length = 1;
    for (size_t i = 0; i < argc; i++) {
      length += strlen(argv[i]) + 1;
    }
    char *command = malloc(length);
    if (command == NULL) {
      fatalError(LINK_COMPONENT, "out of memory");
    }
    command[0] = '\0';
    for (size_t i = 0; i < argc; i++) {
      strcat(command, argv[i]);
      if (i + 1 < argc) {
        strcat(command, " ");
      }
    }
    phaseNote(log, "link command: %s", command);
    free(command);
  }

  const char *program = argv[0];
  int status = -1;
  pid_t pid = 0;
  int spawnError = posix_spawnp(&pid, program, NULL, NULL, argv, environ);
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

  free(argv);
  free(words);
  return status;
}
