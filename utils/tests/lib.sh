# Shared helpers for the SACompiler test scripts (sourced, not executed).
#
# Environment:
#   SACOMPILER  compiler binary (default: bin/SACompiler, or bin/asan/SACompiler with ASAN=1)
#   SA_RUNTIME  runtime library used to link executables (default: next to the binary;
#               the ASan binary in bin/asan/ needs SA_RUNTIME=bin/libsa_rt.a)
#   SA_COMPILE_TIMEOUT  seconds one compilation may take before it is killed and
#               the case fails (default 60): a hanging compiler must not block the suite
#   ASAN=1      fail a case on any AddressSanitizer / UBSan / LeakSanitizer report;
#               front-end leaks are suppressed by utils/tests/lsan.supp (by entry point)

# Prints the compiler path, or fails with a hint when it is missing.
sacompiler_path() {
  local compiler="${SACOMPILER:-}"
  if [[ -z "$compiler" ]]; then
    if [[ "${ASAN:-0}" == "1" ]]; then
      compiler="./bin/asan/SACompiler"
    else
      compiler="./bin/SACompiler"
    fi
  fi
  if [[ ! -x "$compiler" ]]; then
    echo "compiler not found at $compiler (run 'make', or 'make asan' for ASAN=1)" >&2
    return 1
  fi
  echo "$compiler"
}

if [[ "${ASAN:-0}" == "1" ]]; then
  # lsan.supp matches the front-end entry points (ParserProgram, ...), so the
  # allocation stacks must be deep enough to contain them: the recursive
  # descent parser easily exceeds the default of 30 frames. A truncated stack
  # makes the leak reported, never hidden.
  export ASAN_OPTIONS="detect_leaks=1:abort_on_error=0:malloc_context_size=255"
  export LSAN_OPTIONS="suppressions=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/lsan.supp:print_suppressions=0"
  export UBSAN_OPTIONS="print_stacktrace=1"
  if [[ -z "${SA_RUNTIME:-}" ]]; then
    export SA_RUNTIME="$PWD/bin/libsa_rt.a"
  fi
fi

sanitizer_failed() { grep -qE 'ERROR: (AddressSanitizer|LeakSanitizer)|runtime error:' "$1"; }

# sa_compile <command...>: runs a compilation with a time limit. Exit 124 means
# it was killed (see compile_timed_out).
SA_COMPILE_TIMEOUT="${SA_COMPILE_TIMEOUT:-60}"
sa_compile() { timeout -k 5 "$SA_COMPILE_TIMEOUT" "$@"; }
compile_timed_out() { [[ "$1" -eq 124 || "$1" -eq 137 ]]; }
