#ifndef LLVM_INTERNAL_H
#define LLVM_INTERNAL_H

// State shared by the files of the LLVM back-end (not part of the Backend
// interface): LLVMBackend.c owns the module, target and emission,
// LLVMLower.c lowers the typed AST into the module.

#include "../../includes/Backend.h"

#include <llvm-c/Core.h>
#include <llvm-c/DebugInfo.h>
#include <llvm-c/TargetMachine.h>

// Runtime functions the generated code may call (runtime/include/sa_rt.h).
// Declared in the module on first use.
typedef enum {
  RUNTIME_PRINT_INT = 0,
  RUNTIME_PRINT_DOUBLE, // sa_print_double (double.bits = 64)
  RUNTIME_PRINT_FLOAT,  // sa_print_float (double.bits = 32)
  RUNTIME_PRINT_STRING,
  RUNTIME_INT_TO_STR,
  RUNTIME_DOUBLE_TO_STR, // sa_double_to_str (double.bits = 64)
  RUNTIME_FLOAT_TO_STR,  // sa_float_to_str (double.bits = 32)
  RUNTIME_STR_CONCAT,
  RUNTIME_STR_COMPARE,
  RUNTIME_WRITE_INT, // write(...): no newline
  RUNTIME_WRITE_DOUBLE,
  RUNTIME_WRITE_FLOAT,
  RUNTIME_WRITE_STRING,
  RUNTIME_EPRINT_INT, // eprint(...): stderr, newline
  RUNTIME_EPRINT_DOUBLE,
  RUNTIME_EPRINT_FLOAT,
  RUNTIME_EPRINT_STRING,
  RUNTIME_READ_INT,
  RUNTIME_READ_ALL,
  RUNTIME_EXIT,
  RUNTIME_FMT_FIXED, // LF3 string and number builtins
  RUNTIME_SQRT,      // sa_sqrt (double.bits = 64)
  RUNTIME_SQRTF,     // sa_sqrtf (double.bits = 32)
  RUNTIME_STR_LEN,
  RUNTIME_STR_CHAR_AT,
  RUNTIME_SUBSTR,
  RUNTIME_CHR,
  RUNTIME_PANIC,
  RUNTIME_FUNCTION_COUNT
} RuntimeFunction;

struct FunctionInfo;

// A name visible at the point being lowered: a variable or a function.
//
// A variable is a global (LLVM global), a local (alloca in the entry block of
// the function being lowered) or a captured variable of an enclosing function
// (a hidden pointer parameter, see FunctionInfo). `storage` is the pointer the
// current function reads and writes; `origin` identifies the variable itself
// whatever function is being lowered: the global or the alloca of the
// function that declared it.
//
// Bindings form a stack: entering a block remembers its height, leaving it
// pops the block's names. Lookups go through a hash table whose bucket chains
// link bindings with `previous`, innermost first, so popping restores the
// outer binding of a name.
typedef struct VariableBinding {
  const char *name;
  Type type;
  LLVMTypeRef llvmType;
  LLVMValueRef storage; // pointer to the variable (NULL for a function)
  LLVMValueRef origin;  // global or alloca of the declaring function
  struct FunctionInfo *function; // non-NULL when the name is a function
  const void *callee; // capture analysis: callee declaration of a free name
  int previous;       // previous binding in the same bucket, or -1
} VariableBinding;

typedef struct VariableScope {
  VariableBinding *bindings;
  int count;
  int capacity;
  int *buckets;    // index of the innermost binding of the bucket, or -1
  int bucketCount; // power of two
} VariableScope;

// A variable of an enclosing function that a function reads or writes,
// directly, from a nested function, or through a call to a function that
// captures it. Passed by address, so writes are shared with the enclosing
// frame.
typedef struct Capture {
  const char *name;
  Type type;
  LLVMTypeRef llvmType;
  LLVMValueRef origin; // VariableBinding.origin of the captured variable
  int direct; // used by name in the body (or a nested body); 0 when only
              // inherited from a callee, to be passed on to it
} Capture;

// A user function (lambda lifted): an internal LLVM function whose parameters
// are the declared ones followed by one pointer per capture
typedef struct FunctionInfo {
  FunctionDeclarationStatement *declaration;
  LLVMValueRef value;
  LLVMTypeRef type;
  char *symbol; // LLVM name: fn.<name>, or <enclosing symbol>.<name>
  unsigned parameterCount;
  Capture *captures;
  unsigned captureCount;
  unsigned captureCapacity;
} FunctionInfo;

// The names a function body uses without declaring them (see the capture
// analysis in LLVMLower.c): variables (`callee` NULL) and called functions
typedef struct FreeName {
  const char *name;
  FunctionDeclarationStatement *callee;
} FreeName;

typedef struct FreeNameList {
  FunctionDeclarationStatement *function;
  FreeName *names;
  unsigned count;
  unsigned capacity;
} FreeNameList;

// Per-function lowering state. Every function (sa_main, and user functions
// once they are lowered) is entered with llvmEnterFunction, which saves the
// enclosing context and starts a fresh one, and left with llvmLeaveFunction,
// which pops the function's variables and restores the enclosing context.
// Allocas therefore always go to the entry block of the function being
// lowered, and only sa_main's top level declares globals.
typedef struct FunctionContext {
  LLVMValueRef function;
  LLVMBasicBlockRef entryBlock; // entry block of `function` (allocas)
  LLVMValueRef lastAlloca;      // allocas are kept in declaration order
  int blockDepth;          // nesting of blocks / branches inside `function`
  int globalScope;         // 1 for sa_main: declarations at depth 0 are globals
  int scopeHeight;         // variables.count when the function was entered
  LLVMMetadataRef diScope; // enclosing DWARF scope, restored on leave
  FunctionInfo *info;      // user function being lowered (NULL for sa_main)
} FunctionContext;

// Where break and continue go in a loop being lowered
typedef struct LoopTarget {
  LLVMBasicBlockRef breakBlock;    // while.end / for.end
  LLVMBasicBlockRef continueBlock; // while.cond / for.step
} LoopTarget;

// One entry of the string literal pool: the bytes between the quotes and
// the private constant that holds them (NULL marks a free slot)
typedef struct StringLiteral {
  char *text; // owned copy, NUL-terminated
  size_t length;
  LLVMValueRef global;
} StringLiteral;

typedef struct LLVMBackendState {
  CodeGenOptions options;
  char *triple;
  LLVMContextRef context;
  LLVMModuleRef module;
  LLVMBuilderRef builder;
  LLVMTargetMachineRef targetMachine;

  // Language types, sized by the configuration (int.bits, double.bits)
  LLVMTypeRef intType;
  LLVMTypeRef doubleType;
  LLVMTypeRef stringType;
  LLVMTypeRef i32Type;
  LLVMTypeRef i64Type;  // runtime ABI type of `int` (int64_t)
  unsigned pointerBits; // size of a pointer on the target (debug info)

  // Function being lowered (sa_main for top-level statements). Only
  // llvmEnterFunction / llvmLeaveFunction change it.
  FunctionContext current;
  LLVMBuilderRef allocaBuilder; // positioned among the entry block allocas

  // Variables in scope at the point being lowered
  VariableScope variables;

  // Loops around the statement being lowered, innermost last (owned). A
  // function nested in a loop never uses its entries (SEM#019).
  LoopTarget *loops;
  int loopCount;
  int loopCapacity;

  // Every user function lowered so far (owned; freed by llvmLowerDispose)
  FunctionInfo **functions;
  int functionCount;
  int functionCapacity;

  // Free-name lists, computed once per function declaration (hash table
  // keyed by the declaration, open addressing; owned)
  FreeNameList **freeNames;
  unsigned freeNameCapacity; // power of two
  unsigned freeNameCount;

  // Runtime declarations (NULL until used) and their function types
  LLVMValueRef runtime[RUNTIME_FUNCTION_COUNT];
  LLVMTypeRef runtimeType[RUNTIME_FUNCTION_COUNT];

  // String literal pool: one private constant per distinct literal text
  // (hash table keyed by the bytes, open addressing; owned)
  StringLiteral *literals;
  unsigned literalCapacity; // power of two
  unsigned literalCount;

  // Constant strings for sa_panic (NULL until used)
  LLVMValueRef sourceFileString;
  LLVMValueRef divZeroMessage;
  LLVMValueRef emptyString; // "" (initial value of string variables)

  // Debug information (-g); NULL otherwise
  LLVMDIBuilderRef diBuilder;
  LLVMMetadataRef diFile;
  LLVMMetadataRef diCompileUnit;
  LLVMMetadataRef diScope; // innermost scope: subprogram or lexical block
  LLVMMetadataRef diTypes[TYPE_UNKNOWN]; // int, double, string (on first use)
} LLVMBackendState;

// Lowers the statements of the program into the function the builder is
// positioned in (sa_main). Returns 0, or -1 after reporting the first error.
int llvmLowerStatements(LLVMBackendState *state, Program *program);

// Starts lowering `function`, whose builder is positioned at the end of
// `entry`. `diScope` is its DISubprogram (NULL without -g). `globalScope` is
// 1 only for sa_main. The enclosing context is saved in `saved`.
void llvmEnterFunction(LLVMBackendState *state, LLVMValueRef function,
                       LLVMBasicBlockRef entry, LLVMMetadataRef diScope,
                       int globalScope, FunctionContext *saved);

// Ends the function entered with the matching llvmEnterFunction: pops its
// variables and restores the enclosing context and DWARF scope
void llvmLeaveFunction(LLVMBackendState *state, const FunctionContext *saved);

// Frees the lowering state (variable scopes, alloca builder)
void llvmLowerDispose(LLVMBackendState *state);

#endif
