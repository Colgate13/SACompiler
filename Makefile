# SACompiler build
#
#   make               build bin/SACompiler and the runtime bin/libsa_rt.a
#   make test          every suite: front-end, CLI, runtime and execution
#   make test-asan     the same suites with an AddressSanitizer + UBSan compiler
#   make test-frontend valid / invalid / type-inference cases
#   make test-cli      command line, configuration and observability
#   make test-runtime  runtime unit tests (built with ASan + UBSan)
#   make test-run      compile, run and check the output of utils/tests/run/
#                      at opt.level 0 and 3 (SA_OPT_LEVELS); both runs of a
#                      case must give the same stdout, stderr and exit status
#   make test-run-levels  the execution suite at every opt.level (0 1 2 3)
#   make test-run-sanitized  the execution suite linked with a runtime built
#                      with ASan + UBSan (part of test-asan)
#   make check         the full quality gate (warnings as errors, every suite,
#                      sanitizers, formatting and documentation)
#   make docs          regenerate docs/ (needs python3, graphviz, imagemagick)
#   make docs-check    validate the grammar only (needs python3)
#   make format        format src/, runtime/ and the C tests with clang-format
#   make format-check  fail if they are not formatted
#   make clean         remove build output

# CC may come from the environment or the command line (CI uses clang-19);
# make's built-in default 'cc' is replaced by clang
ifeq ($(origin CC),default)
CC = clang
endif
# Default linker driver of the compiler (--linker overrides it at run time)
SA_LINKER   ?= $(CC)
LLVM_CONFIG ?= llvm-config-19
CLANG_FORMAT ?= clang-format
WARNINGS     = -Wall -Wextra
CFLAGS      ?= -g $(WARNINGS)
# Flags of the sanitizer compiler and of the runtime unit tests. Like CFLAGS,
# the default has no -Werror: a plain `make test-asan` tolerates warnings;
# `make check` and CI pass -Werror for both builds.
ASAN_CFLAGS ?= -g $(WARNINGS)

# Evaluated on use, so targets that do not build the compiler need no LLVM
LLVM_CPPFLAGS = $(shell $(LLVM_CONFIG) --cppflags)
LLVM_LDFLAGS  = $(shell $(LLVM_CONFIG) --ldflags)
LLVM_LIBS     = $(shell $(LLVM_CONFIG) --libs core analysis target native passes)
LLVM_LIBDIR   = $(shell $(LLVM_CONFIG) --libdir)
LLVM_CHECK    = @command -v $(LLVM_CONFIG) >/dev/null || { \
                  echo "$(LLVM_CONFIG) not found: install LLVM 19 (llvm-19-dev) or set LLVM_CONFIG" >&2; exit 1; }

CPPFLAGS = -Ilibs/includes $(LLVM_CPPFLAGS) -DSA_DEFAULT_LINKER='"$(SA_LINKER)"'
LDLIBS   = -Llibs -lcjson $(LLVM_LDFLAGS) $(LLVM_LIBS) -lm -pthread -Wl,-rpath,$(LLVM_LIBDIR)

BIN_DIR  = bin
TARGET   = $(BIN_DIR)/SACompiler
ASAN_DIR = $(BIN_DIR)/asan
ASAN_TARGET = $(ASAN_DIR)/SACompiler
SANITIZE = -fsanitize=address,undefined -fno-omit-frame-pointer

SOURCES = src/Error/Error.c \
          src/Lexical/Scanners.c src/Lexical/Token.c src/Lexical/Utils.c src/Lexical/lexicalAnalyzer.c \
          src/Parser/Parser.c src/Parser/Ast.c src/Parser/AstJson.c src/Parser/Utils.c \
          src/Semantic/Semantic.c \
          src/Driver/Config.c src/Driver/Options.c src/Driver/Phase.c src/Driver/Link.c \
          src/CodeGen/CodeGen.c src/CodeGen/LLVM/LLVMBackend.c src/CodeGen/LLVM/LLVMLower.c \
          src/main.c
HEADERS = $(wildcard src/*/includes/*.h src/*/*/includes/*.h)

RUNTIME_SOURCES = runtime/sa_rt.c runtime/sa_rt_main.c
RUNTIME_HEADERS = runtime/include/sa_rt.h
RUNTIME_OBJECTS = $(RUNTIME_SOURCES:runtime/%.c=$(BIN_DIR)/runtime/%.o)
RUNTIME_LIB     = $(BIN_DIR)/libsa_rt.a
RUNTIME_TEST    = utils/tests/runtime/test_sa_rt.c
# The runtime built with ASan + UBSan: generated programs linked with it (by a
# sanitizing linker driver) have every runtime call checked. Not next to the
# sanitizer compiler, so it is never that compiler's default runtime.
ASAN_RUNTIME_OBJECTS = $(RUNTIME_SOURCES:runtime/%.c=$(ASAN_DIR)/runtime/%.o)
ASAN_RUNTIME_LIB     = $(ASAN_DIR)/runtime/libsa_rt.a

FORMAT_FILES = $(SOURCES) $(HEADERS) $(RUNTIME_SOURCES) $(RUNTIME_HEADERS) $(RUNTIME_TEST)

.PHONY: all asan test test-asan test-frontend test-cli test-runtime test-run \
        test-run-levels test-run-sanitized \
        check docs docs-check format format-check clean

all: $(TARGET) $(RUNTIME_LIB)

# Rebuild when the compiler or the default linker changes
$(BIN_DIR)/build-flags: FORCE | $(BIN_DIR)
	@echo '$(CC) $(SA_LINKER) $(LLVM_CONFIG)' | cmp -s - $@ || echo '$(CC) $(SA_LINKER) $(LLVM_CONFIG)' >$@

.PHONY: FORCE
FORCE:

$(TARGET): $(SOURCES) $(HEADERS) $(BIN_DIR)/build-flags | $(BIN_DIR)
	$(LLVM_CHECK)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(SOURCES) $(LDLIBS)

$(ASAN_TARGET): $(SOURCES) $(HEADERS) $(BIN_DIR)/build-flags
	$(LLVM_CHECK)
	mkdir -p $(ASAN_DIR)
	$(CC) $(ASAN_CFLAGS) $(SANITIZE) $(CPPFLAGS) -o $@ $(SOURCES) $(LDLIBS)

asan: $(ASAN_TARGET) $(RUNTIME_LIB)

$(BIN_DIR)/runtime/%.o: runtime/%.c $(RUNTIME_HEADERS)
	mkdir -p $(BIN_DIR)/runtime
	$(CC) $(CFLAGS) -std=c11 -O2 -fPIC -c -o $@ $<

$(RUNTIME_LIB): $(RUNTIME_OBJECTS)
	rm -f $@
	ar rcs $@ $^

$(ASAN_DIR)/runtime/%.o: runtime/%.c $(RUNTIME_HEADERS)
	mkdir -p $(ASAN_DIR)/runtime
	$(CC) $(ASAN_CFLAGS) $(SANITIZE) -std=c11 -O1 -fPIC -c -o $@ $<

$(ASAN_RUNTIME_LIB): $(ASAN_RUNTIME_OBJECTS)
	rm -f $@
	ar rcs $@ $^

$(BIN_DIR):
	mkdir -p $@

# Every suite uses $(SACOMPILER) and links executables with $(SA_RUNTIME)
test-frontend: all
	bash utils/tests/run.sh

test-cli: all
	bash utils/tests/cli.sh

test-runtime: $(BIN_DIR)
	$(CC) $(ASAN_CFLAGS) -std=c11 $(SANITIZE) -o $(BIN_DIR)/test_sa_rt \
	  runtime/sa_rt.c $(RUNTIME_TEST) -lm
	$(BIN_DIR)/test_sa_rt

test-run: all
	bash utils/tests/run_exec.sh

test-run-levels: all
	SA_OPT_LEVELS="0 1 2 3" bash utils/tests/run_exec.sh

# Programs are compiled by the plain compiler and linked with the sanitized
# runtime; utils/tests/run_exec.sh fails a case on any sanitizer report
test-run-sanitized: all $(ASAN_RUNTIME_LIB)
	SA_RUNTIME=$(CURDIR)/$(ASAN_RUNTIME_LIB) SA_EXEC_SANITIZE=1 \
	  SA_EXEC_LINKER='$(CC) -fsanitize=address,undefined' \
	  bash utils/tests/run_exec.sh

test: test-frontend test-cli test-runtime test-run

test-asan: asan test-run-sanitized
	SACOMPILER=$(ASAN_TARGET) SA_RUNTIME=$(CURDIR)/$(RUNTIME_LIB) ASAN=1 bash utils/tests/run.sh
	SACOMPILER=$(ASAN_TARGET) SA_RUNTIME=$(CURDIR)/$(RUNTIME_LIB) ASAN=1 bash utils/tests/cli.sh
	SACOMPILER=$(ASAN_TARGET) SA_RUNTIME=$(CURDIR)/$(RUNTIME_LIB) ASAN=1 bash utils/tests/run_exec.sh

check:
	$(MAKE) clean
	$(MAKE) all CFLAGS="-g $(WARNINGS) -Werror"
	$(MAKE) test CFLAGS="-g $(WARNINGS) -Werror" ASAN_CFLAGS="-g $(WARNINGS) -Werror"
	$(MAKE) test-asan ASAN_CFLAGS="-g $(WARNINGS) -Werror"
	$(MAKE) format-check
	$(MAKE) docs-check

docs:
	python3 utils/docgen/build.py

docs-check:
	python3 utils/docgen/build.py --check

format:
	$(CLANG_FORMAT) -i $(FORMAT_FILES)

format-check:
	$(CLANG_FORMAT) --dry-run --Werror $(FORMAT_FILES)

clean:
	rm -rf $(BIN_DIR)
