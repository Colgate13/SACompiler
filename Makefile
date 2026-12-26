# SACompiler build
#
#   make              build bin/SACompiler
#   make test         run the test suite
#   make test-asan    run the test suite with AddressSanitizer + UBSan
#   make docs         regenerate docs/ (needs python3, graphviz, imagemagick)
#   make docs-check   validate the grammar only (needs python3)
#   make format       format src/ with clang-format
#   make format-check fail if src/ is not formatted
#   make clean        remove build output

CC      = clang
CFLAGS  ?= -g -Wall -Wextra
LDLIBS   = -Llibs -lcjson
CPPFLAGS = -Ilibs/includes

BIN_DIR = bin
TARGET  = $(BIN_DIR)/SACompiler

SOURCES = src/Error/Error.c \
          src/Lexical/Scanners.c src/Lexical/Token.c src/Lexical/Utils.c src/Lexical/lexicalAnalyzer.c \
          src/Parser/Parser.c src/Parser/Ast.c src/Parser/AstJson.c src/Parser/Utils.c \
          src/Semantic/Semantic.c \
          src/CodeGen/CodeGen.c \
          src/main.c
HEADERS = $(wildcard src/*/includes/*.h)
FORMAT_FILES = $(SOURCES) $(HEADERS)

.PHONY: all test test-asan docs docs-check format format-check clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS) | $(BIN_DIR)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(SOURCES) $(LDLIBS)

$(BIN_DIR):
	mkdir -p $@

test: $(TARGET)
	bash utils/tests/run.sh

test-asan:
	ASAN=1 bash utils/tests/run.sh

docs:
	python3 utils/docgen/build.py

docs-check:
	python3 utils/docgen/build.py --check

format:
	clang-format -i $(FORMAT_FILES)

format-check:
	clang-format --dry-run --Werror $(FORMAT_FILES)

clean:
	rm -rf $(BIN_DIR)
