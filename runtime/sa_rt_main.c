/*
 * SACompiler runtime entry point: the C `main` of every generated program.
 * Kept in its own object file so the rest of the runtime can be linked into
 * unit tests that have their own main.
 *
 * The language has no loops: recursion is the only way to iterate, so a
 * recursion a million calls deep is an ordinary program. The default 8 MiB
 * process stack would make such a program depend on the optimization level
 * (opt.level 3 turns many recursions into loops, opt.level 0 keeps every
 * frame). main therefore runs sa_main on its own thread with a large stack
 * (SA_RT_STACK_SIZE, reserved lazily: only the pages a program touches use
 * memory) and turns an overflow of that stack into a deterministic panic
 * ("panic: stack overflow", exit SA_RT_PANIC_EXIT) instead of a SIGSEGV.
 * See docs/codegen.md, "Program stack".
 */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE

#include "include/sa_rt.h"

#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef MAP_NORESERVE
#define MAP_NORESERVE 0
#endif
#ifndef MAP_STACK
#define MAP_STACK 0
#endif

/*
 * The overflow handler runs on the alternate stack and never returns to the
 * program: AddressSanitizer instrumentation of its _exit call would only warn
 * about the size of the program stack.
 */
#if defined(__has_attribute)
#if __has_attribute(no_sanitize)
#define SA_RT_NO_SANITIZE __attribute__((no_sanitize("address")))
#endif
#endif
#ifndef SA_RT_NO_SANITIZE
#define SA_RT_NO_SANITIZE
#endif

/*
 * Inaccessible region below the stack. Larger than any frame the compiler
 * emits, so an overflowing call always faults inside it rather than jumping
 * over it into unrelated memory.
 */
#define SA_RT_GUARD_SIZE ((size_t)1 << 20)

/* Stack the overflow handler runs on: the program stack is exhausted. */
#define SA_RT_SIGNAL_STACK_SIZE ((size_t)64 << 10)

static uintptr_t guardStart;
static uintptr_t stackEnd;
static int32_t programStatus;
static unsigned char signalStack[SA_RT_SIGNAL_STACK_SIZE];

static void writeAll(int fd, const char *text) {
  size_t length = strlen(text);
  while (length > 0) {
    ssize_t written = write(fd, text, length);
    if (written <= 0) {
      return;
    }
    text += written;
    length -= (size_t)written;
  }
}

/*
 * SIGSEGV handler. A fault inside the program stack mapping (guard region
 * included) is a stack overflow: flush what the program printed, report it
 * like sa_panic and exit with SA_RT_PANIC_EXIT. fflush is not
 * async-signal-safe; the process is about to exit and the overflow can only
 * interrupt generated code or a runtime call on the same thread, so this is a
 * best effort that in practice keeps the output written so far. Any other
 * fault is not ours: restore the default action and let the faulting
 * instruction run again, so the process dies with SIGSEGV as before.
 */
SA_RT_NO_SANITIZE
static void onSegmentationFault(int signal, siginfo_t *info, void *context) {
  (void)context;
  uintptr_t address = (uintptr_t)info->si_addr;
  if (address >= guardStart && address < stackEnd) {
    fflush(stdout);
    writeAll(STDERR_FILENO, "panic: stack overflow\n");
    _exit(SA_RT_PANIC_EXIT);
  }
  struct sigaction action;
  memset(&action, 0, sizeof action);
  action.sa_handler = SIG_DFL;
  sigemptyset(&action.sa_mask);
  sigaction(signal, &action, NULL);
}

static void installOverflowHandler(void) {
  // Keep an alternate stack that is already installed (AddressSanitizer
  // installs and later frees its own on every thread); add ours otherwise
  stack_t current;
  if (sigaltstack(NULL, &current) != 0) {
    return;
  }
  if ((current.ss_flags & SS_DISABLE) != 0) {
    stack_t alternate;
    memset(&alternate, 0, sizeof alternate);
    alternate.ss_sp = signalStack;
    alternate.ss_size = sizeof signalStack;
    if (sigaltstack(&alternate, NULL) != 0) {
      return;
    }
  }
  struct sigaction action;
  memset(&action, 0, sizeof action);
  action.sa_sigaction = onSegmentationFault;
  action.sa_flags = SA_SIGINFO | SA_ONSTACK;
  sigemptyset(&action.sa_mask);
  sigaction(SIGSEGV, &action, NULL);
}

static void *runProgram(void *unused) {
  (void)unused;
  // The alternate signal stack is per thread: install it on the thread that
  // runs the program
  installOverflowHandler();
  programStatus = sa_main();
  return NULL;
}

int main(void) {
  size_t mappingSize = SA_RT_GUARD_SIZE + SA_RT_STACK_SIZE;
  void *mapping =
      mmap(NULL, mappingSize, PROT_READ | PROT_WRITE,
           MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
  if (mapping == MAP_FAILED) {
    sa_panic("cannot reserve the program stack", "<runtime>", 0);
  }
  if (mprotect(mapping, SA_RT_GUARD_SIZE, PROT_NONE) != 0) {
    sa_panic("cannot protect the program stack guard", "<runtime>", 0);
  }
  guardStart = (uintptr_t)mapping;
  stackEnd = guardStart + mappingSize;

  pthread_attr_t attributes;
  pthread_t thread;
  if (pthread_attr_init(&attributes) != 0 ||
      pthread_attr_setstack(&attributes, (char *)mapping + SA_RT_GUARD_SIZE,
                            SA_RT_STACK_SIZE) != 0 ||
      pthread_create(&thread, &attributes, runProgram, NULL) != 0) {
    sa_panic("cannot start the program thread", "<runtime>", 0);
  }
  pthread_attr_destroy(&attributes);
  if (pthread_join(thread, NULL) != 0) {
    sa_panic("cannot wait for the program thread", "<runtime>", 0);
  }

  if (fflush(stdout) != 0) {
    return 1;
  }
  return (int)programStatus;
}
