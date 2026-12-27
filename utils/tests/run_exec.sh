#!/usr/bin/env bash
# SACompiler execution test runner: compiles every utils/tests/run/*.code to a
# native executable, runs it and checks what it does.
#
#   bash utils/tests/run_exec.sh             # uses ./bin/SACompiler (run `make` first)
#   bash utils/tests/run_exec.sh -v          # prints details of failing cases
#   bash utils/tests/run_exec.sh <file>...   # only the given cases
#   SA_RUN_DIR=<dir> bash utils/tests/run_exec.sh   # the cases in <dir>
#   ASAN=1 bash utils/tests/run_exec.sh      # sanitizer compiler, see utils/tests/lib.sh
#   SA_EXEC_SANITIZE=1 SA_RUNTIME=bin/asan/runtime/libsa_rt.a bash utils/tests/run_exec.sh
#                                            # sanitized programs (make test-run-sanitized):
#                                            # links with --linker="$SA_EXEC_LINKER" (default
#                                            # 'clang -fsanitize=address,undefined') and fails a
#                                            # case on any sanitizer report of the program; the
#                                            # run-time string leaks (C1) are suppressed by
#                                            # utils/tests/lsan_exec.supp
#
# Directives are comment lines anywhere in the case (they are valid source, so
# line numbers are not shifted):
#   // expect-output: <line>     one line of the expected stdout, in order; no
#                                directive means stdout must be empty;
#                                "// expect-output:" alone is an empty line
#   // expect-exit: <N>          expected exit status (default 0)
#   // expect-stderr: <text>     stderr of the program must contain <text>
#   // compile-flags: <flags>    extra compiler flags (e.g. -C int.bits=16 -g),
#                                split like a POSIX shell does ('...' and "..."
#                                quote a value with spaces; no expansion). They
#                                may not choose the output (-o, --emit,
#                                --stop-after) of a case that runs the program
#   // check-ir: <text>          the LLVM IR (--dump=llvm with the same flags) must
#                                contain each <text>, in this order
#   // expect-compile-error: <text>
#                                compilation must fail with exit 1 and print <text>
#                                (every such line, in this order); nothing is run
# A program that runs longer than 10 seconds fails, and so does a compilation
# that takes longer than SA_COMPILE_TIMEOUT seconds (default 60). A directive whose name is
# not one of the above (a typo such as "// expect-ouput:") fails the case, and
# so do a directive-like comment of another shape ("//expect-output:",
# "// Expect-Output:", "// expect_output:", "// expect-output :"), a second
# expect-exit, and a run that finds no case at all.

set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
source "$ROOT/utils/tests/lib.sh"

VERBOSE=0
if [[ "${1:-}" == "-v" ]]; then
  VERBOSE=1
  shift
fi

COMPILER="$(sacompiler_path)" || exit 1
EXEC_SANITIZE="${SA_EXEC_SANITIZE:-0}"
EXEC_FLAGS=()
if [[ $EXEC_SANITIZE == 1 ]]; then
  # Before the case's own flags, so a case that chooses its linker keeps it
  EXEC_FLAGS=("--linker=${SA_EXEC_LINKER:-clang -fsanitize=address,undefined}")
fi
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

pass=0
fail=0

report_fail() { # name reason [detail_file]
  fail=$((fail + 1))
  printf '  \033[31mFAIL\033[0m %s: %s\n' "$1" "$2"
  if [[ $VERBOSE == 1 && -n "${3:-}" && -s "$3" ]]; then
    sed 's/^/        | /' "$3" | tail -25
  fi
}

# Values of a directive, one per line, in source order. A trailing CR (a case
# file with CRLF line ends, from a Windows or autocrlf checkout) is dropped.
directives() { # file name
  sed -e 's/\r$//' "$1" | sed -n "s|^[[:space:]]*// $2: \{0,1\}||p" | grep -v '^$' || true
}
has_directive() { grep -qE "^[[:space:]]*// $2:" "$1"; }

# Expected stdout: every expect-output line, keeping empty ones
expected_output() { # file
  sed -e 's/\r$//' "$1" | sed -n -E 's|^[[:space:]]*// expect-output:( (.*))?$|\2|p'
}

# Checks that every pattern of $2 (one per line) occurs in $1 in order
in_order() { # text_file patterns_file
  python3 - "$1" "$2" <<'PY'
import sys
text = open(sys.argv[1], encoding="utf-8", errors="replace").read()
pos = 0
for pattern in open(sys.argv[2], encoding="utf-8").read().splitlines():
    found = text.find(pattern, pos)
    if found < 0:
        print(f"not found (in order): {pattern}")
        sys.exit(1)
    pos = found + len(pattern)
PY
}

KNOWN_DIRECTIVES="expect-output expect-exit expect-stderr compile-flags check-ir expect-compile-error"

# Directive-like comments ("// expect-...:", "// check-...:", "// compile-...:")
# whose name is not a known directive
unknown_directives() { # file
  local name
  while IFS= read -r name; do
    [[ " $KNOWN_DIRECTIVES " == *" $name "* ]] || echo "$name"
  done < <(sed -n -E 's#^[[:space:]]*// ((expect|check|compile)[a-z-]*):.*#\1#p' "$1")
}

# Directive-like comments that do not have the exact shape "// <name>:"
# followed by a space or the line end ("//expect-output:", "// Expect-Output:",
# "// expect_output:", "// expect-output :", "// expect-output:1"). They would
# otherwise be ignored, and an ignored expect-output means "empty stdout".
malformed_directives() { # file
  sed -e 's/\r$//' "$1" |
    grep -aiE '^[[:space:]]*//[[:space:]]*(expect|check|compile)[[:alnum:]_ -]*:' |
    grep -avE '^[[:space:]]*// (expect|check|compile)[a-z-]*:( |$)' || true
}

# Prints the compile-flags words NUL-separated, split with POSIX shell rules
split_flags() { # file
  directives "$1" compile-flags | python3 -c '
import shlex, sys
try:
    words = shlex.split(sys.stdin.read().replace("\n", " "))
except ValueError as error:
    sys.stderr.write(f"compile-flags: {error}\n")
    sys.exit(1)
sys.stdout.write("".join(word + "\0" for word in words))
'
}

run_case() { # file
  local f="$1" name="${1#utils/tests/}"
  local exe="$TMP/program" compile_out="$TMP/compile.txt"
  local flags=() unknown malformed
  malformed="$(malformed_directives "$f" | head -n1)"
  if [[ -n "$malformed" ]]; then
    report_fail "$name" "malformed directive: '$malformed' (expected '// <name>: <value>' with a lower-case name)"
    return
  fi
  if [[ "$(directives "$f" expect-exit | wc -l)" -gt 1 ]]; then
    report_fail "$name" "more than one expect-exit directive"
    return
  fi
  unknown="$(unknown_directives "$f" | tr '\n' ' ')"
  if [[ -n "$unknown" ]]; then
    report_fail "$name" "unknown directive(s): $unknown(known: $KNOWN_DIRECTIVES)"
    return
  fi
  if ! split_flags "$f" >"$TMP/flags.bin" 2>"$compile_out"; then
    report_fail "$name" "$(cat "$compile_out")"
    return
  fi
  mapfile -d '' -t flags <"$TMP/flags.bin"
  if ! has_directive "$f" expect-compile-error; then
    local flag
    for flag in "${flags[@]}"; do
      case "$flag" in
      -o | -o* | --emit | --emit=* | --stop-after | --stop-after=*)
        report_fail "$name" "compile-flags may not contain '$flag': the runner builds and runs an executable"
        return
        ;;
      esac
    done
  fi

  rm -f "$exe"
  sa_compile "$COMPILER" "${EXEC_FLAGS[@]}" "${flags[@]}" -o "$exe" "$f" >"$compile_out" 2>&1
  local compile_code=$?

  if compile_timed_out "$compile_code"; then
    report_fail "$name" "compilation timed out after $SA_COMPILE_TIMEOUT s" "$compile_out"
    return
  fi

  if sanitizer_failed "$compile_out"; then
    report_fail "$name" "sanitizer report while compiling" "$compile_out"
    return
  fi

  if has_directive "$f" expect-compile-error; then
    local patterns="$TMP/patterns.txt" result="$TMP/error_result.txt"
    directives "$f" expect-compile-error >"$patterns"
    if [[ $compile_code -ne 1 ]]; then
      report_fail "$name" "expected compilation to fail with exit 1, got $compile_code" "$compile_out"
    elif ! in_order "$compile_out" "$patterns" >"$result"; then
      report_fail "$name" "compile error $(head -n1 "$result")" "$compile_out"
    else
      pass=$((pass + 1))
    fi
    return
  fi

  if [[ $compile_code -ne 0 ]]; then
    report_fail "$name" "compilation failed with exit $compile_code ($(grep -a -m1 Error "$compile_out" | sed 's/\x1b\[[0-9;]*m//g' | cut -c1-100))" "$compile_out"
    return
  fi

  if has_directive "$f" check-ir; then
    local ir="$TMP/ir.ll" patterns="$TMP/patterns.txt" ir_out="$TMP/ir_result.txt"
    directives "$f" check-ir >"$patterns"
    if ! sa_compile "$COMPILER" "${flags[@]}" --stop-after=codegen --dump=llvm "$f" >"$ir" 2>"$compile_out"; then
      report_fail "$name" "--dump=llvm failed" "$compile_out"
      return
    fi
    if ! in_order "$ir" "$patterns" >"$ir_out"; then
      cat "$ir" >>"$ir_out"
      report_fail "$name" "IR check: $(head -n1 "$ir_out")" "$ir_out"
      return
    fi
  fi

  local stdout="$TMP/stdout.txt" stderr="$TMP/stderr.txt" expected="$TMP/expected.txt"
  if [[ $EXEC_SANITIZE == 1 ]]; then
    ASAN_OPTIONS="detect_leaks=1:abort_on_error=0:malloc_context_size=30" \
      LSAN_OPTIONS="suppressions=$ROOT/utils/tests/lsan_exec.supp:print_suppressions=0" \
      UBSAN_OPTIONS="print_stacktrace=1" \
      timeout 10 "$exe" >"$stdout" 2>"$stderr"
  else
    timeout 10 "$exe" >"$stdout" 2>"$stderr"
  fi
  local code=$?
  if [[ $EXEC_SANITIZE == 1 ]] && sanitizer_failed "$stderr"; then
    report_fail "$name" "sanitizer report while running the program" "$stderr"
    return
  fi
  local expect_exit
  expect_exit="$(directives "$f" expect-exit | head -n1)"
  expect_exit="${expect_exit:-0}"

  expected_output "$f" >"$expected"
  if [[ $code -eq 124 ]]; then
    report_fail "$name" "timed out after 10 s" "$stderr"
  elif [[ "$code" != "$expect_exit" ]]; then
    report_fail "$name" "expected exit $expect_exit, got $code" "$stderr"
  elif ! diff -u "$expected" "$stdout" >"$TMP/diff.txt"; then
    report_fail "$name" "stdout differs from the expect-output lines" "$TMP/diff.txt"
  else
    local missing=""
    while IFS= read -r text; do
      if ! grep -aqF -- "$text" "$stderr"; then
        missing="$text"
        break
      fi
    done < <(directives "$f" expect-stderr)
    if [[ -n "$missing" ]]; then
      report_fail "$name" "stderr does not contain \"$missing\"" "$stderr"
    else
      pass=$((pass + 1))
    fi
  fi
}

echo "• execution tests (compile, run, compare)"
shopt -s nullglob
if [[ $# -gt 0 ]]; then
  cases=("$@")
else
  cases=("${SA_RUN_DIR:-utils/tests/run}"/*.code)
fi
shopt -u nullglob
for f in "${cases[@]}"; do
  if [[ -f "$f" ]]; then
    run_case "$f"
  else
    report_fail "$f" "no such case file"
  fi
done
if [[ $((pass + fail)) -eq 0 ]]; then
  report_fail "${SA_RUN_DIR:-utils/tests/run}" "no execution case found"
fi

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d execution cases passed\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d failed\033[0m, %d passed\n' "$fail" "$pass"
exit 1
