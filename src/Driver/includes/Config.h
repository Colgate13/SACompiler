#ifndef CONFIG_H
#define CONFIG_H

#include <stdio.h>

// Compiler configuration (the equivalent of `rustc -C key=value`).
//
// Values come, in increasing priority, from the built-in defaults, a config
// file (`--config <file>`, one `key = value` per line, `#` starts a comment)
// and inline settings (`-C key=value`). Every key is described by one entry of
// the table in Config.c: adding a key means adding a field here and a row
// there. docs/codegen.md lists the keys.

typedef struct CompilerConfig {
  int intBits;      // int.bits: width of `int` (8, 16, 32, 64)
  int doubleBits;   // double.bits: width of `double` (32 = float, 64)
  int checkDivZero; // checks.div_zero: panic on integer division by zero
  int optLevel;     // opt.level: LLVM optimization level (0-3)
} CompilerConfig;

// Fills `config` with the defaults (int = i32, double = f64, checks on, O0).
void configDefaults(CompilerConfig *config);

// Sets one key. `origin` names where the setting came from (for example
// "-C int.bits=7" or "build.cfg:3") and prefixes the error message.
// Returns 0 on success; on error prints the message and returns -1.
int configSet(CompilerConfig *config, const char *key, const char *value,
              const char *origin);

// Parses "key=value" (an inline -C setting). Returns 0 or -1 (error printed).
int configApplyInline(CompilerConfig *config, const char *setting);

// Reads a config file. Returns 0 or -1 after printing every error found.
int configLoadFile(CompilerConfig *config, const char *path);

// Prints every key with its value (`--print-config`), in config file syntax.
void configPrint(const CompilerConfig *config, FILE *out);

// Prints every key with its allowed values and description (`-C help`).
void configPrintHelp(FILE *out);

#endif
