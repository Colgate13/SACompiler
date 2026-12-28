#include "./includes/Options.h"
#include "../Error/includes/Error.h"
#include "./includes/Link.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define DRIVER_COMPONENT "Driver"

// Set by the Makefile to the C compiler used for the build
#ifndef SA_DEFAULT_LINKER
#define SA_DEFAULT_LINKER "clang"
#endif
#define MAX_INLINE_SETTINGS 64

typedef struct NamedValue {
  const char *name;
  int value;
} NamedValue;

static const NamedValue stopPhases[] = {{"lex", PHASE_LEX},
                                        {"parse", PHASE_PARSE},
                                        {"sema", PHASE_SEMA},
                                        {"codegen", PHASE_CODEGEN}};

static const NamedValue emitKinds[] = {{"llvm", EMIT_LLVM},
                                       {"asm", EMIT_ASM},
                                       {"obj", EMIT_OBJ},
                                       {"exe", EMIT_EXE}};

static const NamedValue dumpKinds[] = {{"tokens", DUMP_TOKENS},
                                       {"ast", DUMP_AST},
                                       {"typed-ast", DUMP_TYPED_AST},
                                       {"llvm", DUMP_LLVM},
                                       {"asm", DUMP_ASM}};

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

void printUsage(FILE *out) {
  fprintf(
      out,
      "Usage: SACompiler [options] <file.code> [ast.json]\n"
      "\n"
      "Compiles a .code program to a native executable through LLVM.\n"
      "\n"
      "Output:\n"
      "  -o <path>              output file (default: input name without\n"
      "                         extension, plus .ll/.s/.o for --emit)\n"
      "  --emit=<kind>          llvm | asm | obj | exe (default: exe)\n"
      "  --stop-after=<phase>   lex | parse | sema | codegen\n"
      "\n"
      "Observability:\n"
      "  --dump=<what>[,...]    print to stdout: tokens, ast, typed-ast,\n"
      "                         llvm, asm (may be repeated)\n"
      "  --time-phases          print the time of each phase to stderr\n"
      "  -v, --verbose          log every phase, the configuration and the\n"
      "                         link command to stderr\n"
      "  -g                     emit DWARF debug information\n"
      "\n"
      "Configuration (defaults < --config file < -C settings):\n"
      "  --config <file>        read 'key = value' lines ('#' comments)\n"
      "  -C <key>=<value>       set one key; '-C help' lists the keys\n"
      "  -O0 | -O1 | -O2 | -O3  shortcut for -C opt.level=<n>\n"
      "  --print-config         print the effective configuration and exit\n"
      "\n"
      "Toolchain:\n"
      "  --runtime=<path>       runtime library to link (default: "
      "$SA_RUNTIME,\n"
      "                         or libsa_rt.a next to the SACompiler binary)\n"
      "  --linker=<command>     linker driver (default: " SA_DEFAULT_LINKER
      ")\n"
      "\n"
      "  -h, --help             show this help and exit\n"
      "  --version              show the version and exit\n"
      "\n"
      "The optional second positional argument writes the AST as JSON (typed\n"
      "when semantic analysis ran); it is kept for compatibility.\n"
      "Exit status: 0 on success, 1 on any error.\n");
}

const char *stopPhaseName(StopPhase phase) {
  for (size_t i = 0; i < COUNT(stopPhases); i++) {
    if (stopPhases[i].value == (int)phase) {
      return stopPhases[i].name;
    }
  }
  return "link";
}

const char *emitKindName(EmitKind kind) {
  for (size_t i = 0; i < COUNT(emitKinds); i++) {
    if (emitKinds[i].value == (int)kind) {
      return emitKinds[i].name;
    }
  }
  return "?";
}

static void joinNames(const NamedValue *values, size_t count, char *out,
                      size_t size) {
  size_t used = 0;
  out[0] = '\0';
  for (size_t i = 0; i < count && used < size; i++) {
    used += (size_t)snprintf(out + used, size - used, "%s%s", i ? ", " : "",
                             values[i].name);
  }
}

static int lookupName(const NamedValue *values, size_t count, const char *name,
                      const char *option, int *out) {
  for (size_t i = 0; i < count; i++) {
    if (strcmp(values[i].name, name) == 0) {
      *out = values[i].value;
      return 0;
    }
  }
  char names[128];
  joinNames(values, count, names, sizeof names);
  reportError(DRIVER_COMPONENT,
              "invalid value '%s' for %s (expected one of: %s)", name, option,
              names);
  return -1;
}

// Comma-separated list; an empty item ("tokens,,ast", "ast,") is an error
static int parseDumpList(const char *list, unsigned int *dumps) {
  if (*list == '\0') {
    reportError(DRIVER_COMPONENT, "--dump needs a value");
    return -1;
  }
  char *copy = strdup(list);
  if (copy == NULL) {
    fatalError(DRIVER_COMPONENT, "out of memory");
  }
  int status = 0;
  char *item = copy;
  for (;;) {
    char *comma = strchr(item, ',');
    if (comma != NULL) {
      *comma = '\0';
    }
    int value = 0;
    if (*item == '\0') {
      reportError(DRIVER_COMPONENT, "empty item in --dump list '%s'", list);
      status = -1;
      break;
    }
    if (lookupName(dumpKinds, COUNT(dumpKinds), item, "--dump", &value) != 0) {
      status = -1;
      break;
    }
    *dumps |= (unsigned int)value;
    if (comma == NULL) {
      break;
    }
    item = comma + 1;
  }
  free(copy);
  return status;
}

// Matches "--name=value", "--name value" (consuming the next argument) and,
// when `shortForm` is set, "-Xvalue" / "-X value". Returns 1 when argv[*index]
// is this option (value stored or error printed in *value == NULL), 0 when not.
static int optionValue(int argc, char **argv, int *index, const char *longName,
                       const char *shortName, const char **value) {
  const char *arg = argv[*index];
  const char *rest = NULL;

  if (longName != NULL) {
    size_t length = strlen(longName);
    if (strncmp(arg, longName, length) == 0) {
      if (arg[length] == '=') {
        rest = arg + length + 1;
      } else if (arg[length] == '\0') {
        rest = "";
      }
    }
  }
  if (rest == NULL && shortName != NULL) {
    size_t length = strlen(shortName);
    if (strncmp(arg, shortName, length) == 0) {
      rest = arg + length;
    }
  }
  if (rest == NULL) {
    return 0;
  }

  if (*rest == '\0' && strchr(arg, '=') == NULL) {
    if (*index + 1 >= argc) {
      reportError(DRIVER_COMPONENT, "option '%s' needs a value", arg);
      *value = NULL;
      return 1;
    }
    *index += 1;
    rest = argv[*index];
  }
  if (*rest == '\0') {
    reportError(DRIVER_COMPONENT, "option '%s' needs a value", arg);
    *value = NULL;
    return 1;
  }
  *value = rest;
  return 1;
}

// The input must be a readable file that is not a directory (like gcc's
// "Is a directory"). '-' (standard input) is not supported.
static int checkInputPath(const char *path) {
  if (strcmp(path, "-") == 0) {
    reportError(DRIVER_COMPONENT,
                "reading the program from standard input ('-') is not "
                "supported; give the path of a .code file");
    return -1;
  }
  struct stat info;
  if (stat(path, &info) != 0) {
    reportError(DRIVER_COMPONENT, "cannot open input file '%s': %s", path,
                strerror(errno));
    return -1;
  }
  if (S_ISDIR(info.st_mode)) {
    reportError(DRIVER_COMPONENT, "input file '%s' is a directory", path);
    return -1;
  }
  return 0;
}

// 1 when `a` and `b` name the same file: same device and inode when both
// exist (catches "./x.code", hard links and symlinks), same text otherwise.
int pathsSameFile(const char *a, const char *b) {
  struct stat infoA;
  struct stat infoB;
  if (stat(a, &infoA) == 0 && stat(b, &infoB) == 0) {
    return infoA.st_dev == infoB.st_dev && infoA.st_ino == infoB.st_ino;
  }
  return strcmp(a, b) == 0;
}

// Refuses outputs that would overwrite the input (or each other), like
// gcc's "input file is the same as output file".
static int checkOutputPaths(const CompilerOptions *options) {
  int status = 0;
  if (options->stopAfter == PHASE_LINK &&
      !(options->outputPath != NULL && strcmp(options->outputPath, "-") == 0)) {
    char *output = defaultOutputPath(options);
    if (pathsSameFile(output, options->inputPath)) {
      reportError(DRIVER_COMPONENT,
                  "output file '%s' is the same as the input file%s", output,
                  options->outputPath == NULL ? " (use -o)" : "");
      status = -1;
    } else if (options->astJsonPath != NULL &&
               pathsSameFile(output, options->astJsonPath)) {
      reportError(DRIVER_COMPONENT,
                  "the AST JSON file '%s' is the same as the output file",
                  options->astJsonPath);
      status = -1;
    }
    // The runtime library is an input of the link: neither the executable
    // nor the AST JSON file (written before the link) may overwrite it
    if (options->emit == EMIT_EXE) {
      const char *source = NULL;
      char *runtime = runtimeCandidate(options, &source);
      if (runtime != NULL && pathsSameFile(output, runtime)) {
        reportError(DRIVER_COMPONENT,
                    "output file '%s' is the same as the runtime library '%s'",
                    output, runtime);
        status = -1;
      }
      if (runtime != NULL && options->astJsonPath != NULL &&
          pathsSameFile(options->astJsonPath, runtime)) {
        reportError(DRIVER_COMPONENT,
                    "the AST JSON file '%s' is the same as the runtime "
                    "library '%s' (from %s)",
                    options->astJsonPath, runtime, source);
        status = -1;
      }
      free(runtime);
    }
    // --config files are inputs too
    for (int i = 0; i < options->configCount; i++) {
      if (pathsSameFile(output, options->configPaths[i])) {
        reportError(DRIVER_COMPONENT,
                    "output file '%s' is the same as the --config file '%s'",
                    output, options->configPaths[i]);
        status = -1;
      }
    }
    free(output);
  }
  if (options->astJsonPath != NULL &&
      pathsSameFile(options->astJsonPath, options->inputPath)) {
    reportError(DRIVER_COMPONENT,
                "the AST JSON file '%s' is the same as the input file",
                options->astJsonPath);
    status = -1;
  }
  for (int i = 0; options->astJsonPath != NULL && i < options->configCount;
       i++) {
    if (pathsSameFile(options->astJsonPath, options->configPaths[i])) {
      reportError(DRIVER_COMPONENT,
                  "the AST JSON file '%s' is the same as the --config file",
                  options->astJsonPath);
      status = -1;
    }
  }
  return status;
}

static OptionsResult usageError(void) {
  fprintf(stderr, "Run 'SACompiler --help' for usage.\n");
  return OPTIONS_EXIT_ERROR;
}

OptionsResult parseOptions(int argc, char **argv, CompilerOptions *options) {
  memset(options, 0, sizeof *options);
  options->emit = EMIT_EXE;
  options->stopAfter = PHASE_LINK;
  options->linker = SA_DEFAULT_LINKER;
  configDefaults(&options->config);

  const char *inlineSettings[MAX_INLINE_SETTINGS];
  int inlineCount = 0;
  int printConfig = 0;
  int configHelp = 0;
  int showHelp = 0;
  int showVersion = 0;
  int emitGiven = 0;
  int positional = 0;
  int endOfOptions = 0;

  for (int i = 1; i < argc; i++) {
    const char *arg = argv[i];
    const char *value = NULL;

    if (endOfOptions || arg[0] != '-' || arg[1] == '\0') {
      if (positional == 0) {
        options->inputPath = arg;
      } else if (positional == 1) {
        options->astJsonPath = arg;
      } else {
        reportError(DRIVER_COMPONENT, "unexpected argument '%s'", arg);
        return usageError();
      }
      positional++;
      continue;
    }

    if (strcmp(arg, "--") == 0) {
      endOfOptions = 1;
    } else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
      showHelp = 1; // after every argument is checked
    } else if (strcmp(arg, "--version") == 0) {
      showVersion = 1;
    } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--verbose") == 0) {
      options->verbose = 1;
    } else if (strcmp(arg, "-g") == 0) {
      options->debugInfo = 1;
    } else if (strcmp(arg, "--time-phases") == 0) {
      options->timePhases = 1;
    } else if (strcmp(arg, "--print-config") == 0) {
      printConfig = 1;
    } else if (optionValue(argc, argv, &i, NULL, "-o", &value)) {
      if (value == NULL) {
        return usageError();
      }
      if (options->outputPath != NULL) {
        reportError(DRIVER_COMPONENT, "-o given more than once ('%s', '%s')",
                    options->outputPath, value);
        return usageError();
      }
      options->outputPath = value;
    } else if (optionValue(argc, argv, &i, NULL, "-C", &value)) {
      if (value == NULL) {
        return usageError();
      }
      if (strcmp(value, "help") == 0) {
        configHelp = 1;
      } else if (inlineCount == MAX_INLINE_SETTINGS) {
        reportError(DRIVER_COMPONENT, "too many -C settings (max %d)",
                    MAX_INLINE_SETTINGS);
        return usageError();
      } else {
        inlineSettings[inlineCount++] = value;
      }
    } else if (optionValue(argc, argv, &i, "--emit", NULL, &value)) {
      int kind = 0;
      if (value == NULL ||
          lookupName(emitKinds, COUNT(emitKinds), value, "--emit", &kind)) {
        return usageError();
      }
      options->emit = (EmitKind)kind;
      emitGiven = 1;
    } else if (optionValue(argc, argv, &i, "--stop-after", NULL, &value)) {
      int phase = 0;
      if (value == NULL || lookupName(stopPhases, COUNT(stopPhases), value,
                                      "--stop-after", &phase)) {
        return usageError();
      }
      options->stopAfter = (StopPhase)phase;
    } else if (optionValue(argc, argv, &i, "--dump", NULL, &value)) {
      if (value == NULL || parseDumpList(value, &options->dumps) != 0) {
        return usageError();
      }
    } else if (optionValue(argc, argv, &i, "--config", NULL, &value)) {
      if (value == NULL) {
        return usageError();
      }
      if (options->configCount == OPTIONS_MAX_CONFIG_FILES) {
        reportError(DRIVER_COMPONENT, "too many --config files (max %d)",
                    OPTIONS_MAX_CONFIG_FILES);
        return usageError();
      }
      options->configPaths[options->configCount++] = value;
    } else if (optionValue(argc, argv, &i, "--runtime", NULL, &value)) {
      if (value == NULL) {
        return usageError();
      }
      options->runtimePath = value;
    } else if (optionValue(argc, argv, &i, "--linker", NULL, &value)) {
      if (value == NULL) {
        return usageError();
      }
      options->linker = value;
    } else if (strncmp(arg, "-O", 2) == 0) {
      // -O<n> is '-C opt.level=<n>', in command line order with the -C
      // settings (the last one wins)
      static const char *const optSettings[] = {"opt.level=0", "opt.level=1",
                                                "opt.level=2", "opt.level=3"};
      if (arg[2] < '0' || arg[2] > '3' || arg[3] != '\0') {
        reportError(DRIVER_COMPONENT,
                    "unknown optimization option '%s' (expected -O0, -O1, "
                    "-O2 or -O3)",
                    arg);
        return usageError();
      }
      if (inlineCount == MAX_INLINE_SETTINGS) {
        reportError(DRIVER_COMPONENT, "too many -C settings (max %d)",
                    MAX_INLINE_SETTINGS);
        return usageError();
      }
      inlineSettings[inlineCount++] = optSettings[arg[2] - '0'];
    } else {
      reportError(DRIVER_COMPONENT, "unknown option '%s'", arg);
      return usageError();
    }
  }

  // Files are layered in command line order (a later file overrides an
  // earlier one); inline settings override every file whatever their order
  int configFailed = 0;
  for (int i = 0; i < options->configCount; i++) {
    if (configLoadFile(&options->config, options->configPaths[i]) != 0) {
      configFailed = 1;
    }
  }
  for (int i = 0; i < inlineCount; i++) {
    if (configApplyInline(&options->config, inlineSettings[i]) != 0) {
      configFailed = 1;
    }
  }
  if (configFailed) {
    return OPTIONS_EXIT_ERROR;
  }

  // Informational options run only when every argument is valid
  if (showHelp) {
    printUsage(stdout);
    return OPTIONS_EXIT_OK;
  }
  if (showVersion) {
    printf("SACompiler %s\n", SACOMPILER_VERSION);
    return OPTIONS_EXIT_OK;
  }
  if (configHelp) {
    configPrintHelp(stdout);
    return OPTIONS_EXIT_OK;
  }

  if (printConfig) {
    configPrint(&options->config, stdout);
    return OPTIONS_EXIT_OK;
  }

  if (options->inputPath == NULL) {
    reportError(DRIVER_COMPONENT, "no input file");
    return usageError();
  }
  if (checkInputPath(options->inputPath) != 0) {
    return OPTIONS_EXIT_ERROR;
  }

  // Combinations that cannot do what was asked
  const StopPhase stop = options->stopAfter;
  if ((options->dumps & DUMP_AST) && stop < PHASE_PARSE) {
    reportError(DRIVER_COMPONENT,
                "--dump=ast needs --stop-after=parse or later");
    return usageError();
  }
  if ((options->dumps & DUMP_TYPED_AST) && stop < PHASE_SEMA) {
    reportError(DRIVER_COMPONENT,
                "--dump=typed-ast needs --stop-after=sema or later");
    return usageError();
  }
  if ((options->dumps & (DUMP_LLVM | DUMP_ASM)) && stop < PHASE_CODEGEN) {
    reportError(
        DRIVER_COMPONENT,
        "--dump=llvm and --dump=asm need --stop-after=codegen or later");
    return usageError();
  }
  if (options->astJsonPath != NULL && stop < PHASE_PARSE) {
    reportError(DRIVER_COMPONENT,
                "the AST JSON argument needs --stop-after=parse or later");
    return usageError();
  }
  if (stop != PHASE_LINK && (options->outputPath != NULL || emitGiven)) {
    reportError(DRIVER_COMPONENT,
                "-o and --emit produce no output with --stop-after=%s",
                stopPhaseName(stop));
    return usageError();
  }
  if (options->outputPath != NULL && strcmp(options->outputPath, "-") == 0 &&
      (options->emit == EMIT_OBJ || options->emit == EMIT_EXE)) {
    reportError(DRIVER_COMPONENT,
                "'-o -' (stdout) is only allowed with --emit=llvm or asm");
    return usageError();
  }
  if (checkOutputPaths(options) != 0) {
    return usageError();
  }
  return OPTIONS_RUN;
}

char *defaultOutputPath(const CompilerOptions *options) {
  if (options->outputPath != NULL) {
    char *copy = strdup(options->outputPath);
    if (copy == NULL) {
      fatalError(DRIVER_COMPONENT, "out of memory");
    }
    return copy;
  }

  const char *base = strrchr(options->inputPath, '/');
  base = base != NULL ? base + 1 : options->inputPath;
  size_t length = strlen(base);
  const char *dot = strrchr(base, '.');
  int stripped = 0;
  if (dot != NULL && dot != base) {
    length = (size_t)(dot - base);
    stripped = 1;
  }

  static const char *const extensions[] = {".ll", ".s", ".o", ""};
  const char *extension = extensions[options->emit];
  // An input without extension would be overwritten by the executable
  if (options->emit == EMIT_EXE && !stripped) {
    extension = ".out";
  }

  size_t size = length + strlen(extension) + 1;
  char *path = malloc(size);
  if (path == NULL) {
    fatalError(DRIVER_COMPONENT, "out of memory");
  }
  snprintf(path, size, "%.*s%s", (int)length, base, extension);
  return path;
}
