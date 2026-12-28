// SACompiler driver: parses the command line, then runs
//   lex -> parse -> sema (typed AST) -> codegen (back-end) -> emit -> link
// stopping where --stop-after says, printing what --dump asks for and
// logging / timing every phase (-v, --time-phases). See docs/codegen.md.

#include "./CodeGen/includes/Backend.h"
#include "./Driver/includes/Config.h"
#include "./Driver/includes/Link.h"
#include "./Driver/includes/Options.h"
#include "./Driver/includes/Phase.h"
#include "./Error/includes/Error.h"
#include "./Lexical/includes/lexicalAnalyzer.h"
#include "./Parser/includes/Ast.h"
#include "./Parser/includes/AstJson.h"
#include "./Parser/includes/Parser.h"
#include "./Semantic/includes/Semantic.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#define DRIVER_COMPONENT "Driver"

// --dump=tokens / --stop-after=lex: a separate pass over the file, since the
// parser pulls tokens on demand. Lexical errors stop the compiler as usual.
// Depth limit of the parser for this run: PARSER_MAX_DEPTH on the compiler
// thread, lower on the main thread (see compileOnLargeStack)
static int parserDepthLimit = PARSER_MAX_DEPTH;

static void lexOnly(const char *path, int print) {
  LexicalAnalyzer *lexer = createLexicalAnalyzer(path);
  for (;;) {
    Token token = nextToken(lexer); // never TOKEN_TYPE_END_LINE
    if (print) {
      printf("%u:%u\t%s\t%s\n", token.line + 1, token.column,
             tokenTypeName(token.type),
             token.type == TOKEN_TYPE_END ? "<eof>" : token.value);
    }
    free(token.value);
    if (token.type == TOKEN_TYPE_END) {
      break;
    }
  }
  destroyLexicalAnalyzer(lexer);
}

// The temporary object file, removed at exit if a fatal error (which calls
// exit) happens between its creation and the normal cleanup
static char *pendingObjectPath = NULL;

static void removePendingObject(void) {
  if (pendingObjectPath != NULL) {
    unlink(pendingObjectPath);
  }
}

static char *temporaryObjectPath(void) {
  const char *directory = getenv("TMPDIR");
  if (directory == NULL || *directory == '\0') {
    directory = "/tmp";
  }
  size_t size = strlen(directory) + sizeof "/sacompiler-XXXXXX.o";
  char *path = malloc(size);
  if (path == NULL) {
    fatalError(DRIVER_COMPONENT, "out of memory");
  }
  snprintf(path, size, "%s/sacompiler-XXXXXX.o", directory);
  int fd = mkstemps(path, 2);
  if (fd < 0) {
    fatalError(DRIVER_COMPONENT, "cannot create a temporary file in '%s'",
               directory);
  }
  close(fd);
  static int registered = 0;
  if (!registered) {
    atexit(removePendingObject);
    registered = 1;
  }
  pendingObjectPath = path;
  return path;
}

static const BackendArtifact emitArtifact[] = {
    [EMIT_LLVM] = BACKEND_ARTIFACT_IR,
    [EMIT_ASM] = BACKEND_ARTIFACT_ASM,
    [EMIT_OBJ] = BACKEND_ARTIFACT_OBJECT,
};

// Code generation, emission and linking. Returns the process exit code.
static int runBackEnd(const CompilerOptions *options, Program *program,
                      PhaseLog *log) {
  const Backend *backend = backendDefault();
  CodeGenOptions codegenOptions = {.sourcePath = options->inputPath,
                                   .config = &options->config,
                                   .debugInfo = options->debugInfo,
                                   .verbose = options->verbose};

  phaseBegin(log, "codegen");
  phaseNote(log, "back-end: %s (%s)", backend->name, backend->description);
  void *state = backend->create(&codegenOptions);
  if (state == NULL) {
    return 1;
  }
  if (backend->lower(state, program) != 0) {
    backend->destroy(state);
    return 1;
  }
  phaseEnd(log);

  phaseBegin(log, "optimize");
  phaseNote(log, "opt.level = %d%s", options->config.optLevel,
            options->config.optLevel == 0 ? " (no IR passes)" : "");
  if (backend->optimize(state) != 0) {
    backend->destroy(state);
    return 1;
  }
  phaseEnd(log);

  if ((options->dumps & DUMP_LLVM) &&
      backend->emit(state, BACKEND_ARTIFACT_IR, "-") != 0) {
    backend->destroy(state);
    return 1;
  }
  if ((options->dumps & DUMP_ASM) &&
      backend->emit(state, BACKEND_ARTIFACT_ASM, "-") != 0) {
    backend->destroy(state);
    return 1;
  }
  if (options->stopAfter == PHASE_CODEGEN) {
    backend->destroy(state);
    return 0;
  }

  char *outputPath = defaultOutputPath(options);
  int status = 0;

  if (options->emit != EMIT_EXE) {
    phaseBegin(log, "emit");
    phaseNote(log, "writing %s to %s", emitKindName(options->emit), outputPath);
    status = backend->emit(state, emitArtifact[options->emit], outputPath);
    phaseEnd(log);
    backend->destroy(state);
    free(outputPath);
    return status == 0 ? 0 : 1;
  }

  char *runtimePath = findRuntime(options);
  if (runtimePath == NULL) {
    backend->destroy(state);
    free(outputPath);
    return 1;
  }

  // GNU ld deletes its output before it reports "input file is the same as
  // output file": refuse it here so the runtime library survives
  if (pathsSameFile(outputPath, runtimePath)) {
    reportError(DRIVER_COMPONENT,
                "output file '%s' is the same as the runtime library '%s'",
                outputPath, runtimePath);
    backend->destroy(state);
    free(runtimePath);
    free(outputPath);
    return 1;
  }

  char *objectPath = temporaryObjectPath();
  phaseBegin(log, "emit");
  phaseNote(log, "writing object file %s", objectPath);
  status = backend->emit(state, BACKEND_ARTIFACT_OBJECT, objectPath);
  phaseEnd(log);
  backend->destroy(state);

  if (status == 0) {
    phaseBegin(log, "link");
    status = linkExecutable(options->linker, objectPath, runtimePath,
                            outputPath, log);
    phaseEnd(log);
  }
  if (status == 0) {
    phaseNote(log, "wrote executable %s", outputPath);
  }

  unlink(objectPath);
  pendingObjectPath = NULL;
  free(objectPath);
  free(runtimePath);
  free(outputPath);
  return status == 0 ? 0 : 1;
}

// Everything main does except the final check of stdout.
static int compile(int argc, char *argv[]) {
  CompilerOptions options;
  switch (parseOptions(argc, argv, &options)) {
  case OPTIONS_EXIT_OK:
    return 0;
  case OPTIONS_EXIT_ERROR:
    return 1;
  case OPTIONS_RUN:
    break;
  }

  PhaseLog log;
  phaseLogInit(&log, options.verbose, options.timePhases);
  phaseNote(&log, "input: %s", options.inputPath);
  if (options.stopAfter == PHASE_LINK) {
    phaseNote(&log, "stop after: link, emit: %s", emitKindName(options.emit));
  } else {
    phaseNote(&log, "stop after: %s", stopPhaseName(options.stopAfter));
  }
  if (parserDepthLimit < PARSER_MAX_DEPTH) {
    phaseNote(&log, "no large-stack thread: nesting limit lowered to %d",
              parserDepthLimit);
  }
  if (options.verbose) {
    fprintf(stderr, "[SACompiler] configuration:\n");
    configPrint(&options.config, stderr);
  }

  if ((options.dumps & DUMP_TOKENS) || options.stopAfter == PHASE_LEX) {
    phaseBegin(&log, "lex");
    lexOnly(options.inputPath, (options.dumps & DUMP_TOKENS) != 0);
    phaseEnd(&log);
    if (options.stopAfter == PHASE_LEX) {
      phaseReport(&log);
      return 0;
    }
  }

  // The parser drives the lexer, so "parse" includes lexing
  phaseBegin(&log, "parse");
  LexicalAnalyzer *lexicalAnalyzer = createLexicalAnalyzer(options.inputPath);
  Parser *parser = createParser(lexicalAnalyzer);
  parser->maxDepth = parserDepthLimit;
  ParserProgram(parser);
  phaseEnd(&log);
  Program *program = parser->ast->program;

  if (options.dumps & DUMP_AST) {
    AstJsonWrite(*program, stdout);
  }

  Semantic *semantic = NULL;
  int status = 0;
  if (options.stopAfter >= PHASE_SEMA) {
    phaseBegin(&log, "sema");
    semantic = createSemantic(parser);
    semantic->intBits = options.config.intBits;
    semantic->doubleBits = options.config.doubleBits;
    SemanticAnalysis(semantic);
    phaseEnd(&log);
    if (options.dumps & DUMP_TYPED_AST) {
      AstJsonWrite(*program, stdout);
    }
  }

  // Legacy 2nd argument: the AST as JSON, typed when sema ran
  if (options.astJsonPath != NULL) {
    AstJsonConsumer(*program, (char *)options.astJsonPath);
  }

  if (options.stopAfter >= PHASE_CODEGEN) {
    status = runBackEnd(&options, program, &log);
  }

  if (semantic != NULL) {
    destroySemantic(semantic);
  }
  destroyParser(parser);
  destroyLexicalAnalyzer(lexicalAnalyzer);

  if (status == 0) {
    phaseReport(&log);
  }
  return status;
}

// Dumps, --print-config and `-o -` go to stdout. A write error there (a full
// disk, a closed pipe) must not end with exit status 0, so the buffered data
// is flushed and the error state checked before exiting.
static int finishStandardOutput(void) {
  errno = 0;
  int failed = fflush(stdout) != 0;
  int savedErrno = errno;
  if (failed || ferror(stdout)) {
    reportError(DRIVER_COMPONENT, "cannot write to standard output: %s",
                savedErrno != 0 ? strerror(savedErrno) : "write error");
    return -1;
  }
  return 0;
}

// The compiler runs on a thread with a large stack: the parser, the semantic
// analysis and the back-end recurse over the tree, and PARSER_MAX_DEPTH
// levels of PARSER_STACK_PER_LEVEL bytes must fit, also in sanitizer builds
// (larger frames). rustc does the same. When the thread cannot be created
// (a low 'ulimit -v'), the compiler runs on the main thread with a depth
// limit lowered to fit its stack (getrlimit).
#define COMPILER_STACK_SIZE ((size_t)256 << 20)
_Static_assert((size_t)PARSER_MAX_DEPTH *PARSER_STACK_PER_LEVEL <
                   COMPILER_STACK_SIZE,
               "the compiler thread stack must hold PARSER_MAX_DEPTH levels");

typedef struct CompileJob {
  int argc;
  char **argv;
  int status;
} CompileJob;

static void *compileThread(void *argument) {
  CompileJob *job = argument;
  job->status = compile(job->argc, job->argv);
  return NULL;
}

static int compileOnLargeStack(int argc, char *argv[]) {
  CompileJob job = {.argc = argc, .argv = argv, .status = 1};
  pthread_attr_t attributes;
  pthread_t thread;
  if (pthread_attr_init(&attributes) == 0) {
    int created =
        pthread_attr_setstacksize(&attributes, COMPILER_STACK_SIZE) == 0 &&
        pthread_create(&thread, &attributes, compileThread, &job) == 0;
    pthread_attr_destroy(&attributes);
    if (created && pthread_join(thread, NULL) == 0) {
      return job.status;
    }
    if (created) {
      fatalError(DRIVER_COMPONENT, "cannot wait for the compiler thread");
    }
  }
  // Main thread: its stack is RLIMIT_STACK bytes (when unlimited, the
  // compiler thread size is assumed: the stack grows on demand)
  struct rlimit limit;
  size_t stackBytes = COMPILER_STACK_SIZE;
  if (getrlimit(RLIMIT_STACK, &limit) == 0 && limit.rlim_cur != RLIM_INFINITY &&
      limit.rlim_cur < stackBytes) {
    stackBytes = (size_t)limit.rlim_cur;
  }
  parserDepthLimit = parserDepthLimitForStack(stackBytes);
  return compile(argc, argv);
}

int main(int argc, char *argv[]) {
  int status = compileOnLargeStack(argc, argv);
  if (status != 0) {
    fflush(stdout); // already failed and reported: no second message
    return status;
  }
  return finishStandardOutput() == 0 ? 0 : 1;
}
