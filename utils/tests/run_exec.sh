#!/usr/bin/env bash
# SACompiler execution test runner: compiles every utils/tests/run/*.code to a
# native executable, runs it and checks what it does.
#
#   bash utils/tests/run_exec.sh             # uses ./bin/SACompiler (run `make` first)
#   bash utils/tests/run_exec.sh -v          # prints details of failing cases
#   bash utils/tests/run_exec.sh <file>...   # only the given cases
#   ASAN=1 bash utils/tests/run_exec.sh      # sanitizer compiler, see utils/tests/lib.sh
#
# Directives are comment lines anywhere in the case (they are valid source, so
# line numbers are not shifted):
#   // expect-output: <line>     one line of the expected stdout, in order; no
#                                directive means stdout must be empty;
#                                "// expect-output:" alone is an empty line
#   // expect-exit: <N>          expected exit status (default 0)
#   // expect-stderr: <text>     stderr of the program must contain <text>
#   // compile-flags: <flags>    extra compiler flags (e.g. -C int.bits=16 -g)
#   // check-ir: <text>          the LLVM IR (--dump=llvm with the same flags) must
#                                contain each <text>, in this order
#   // expect-compile-error: <text>
#                                compilation must fail with exit 1 and print <text>;
#                                nothing is run
# A program that runs longer than 10 seconds fails.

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

# Values of a directive, one per line, in source order
directives() { # file name
  sed -n "s|^[[:space:]]*// $2: \{0,1\}||p" "$1" | grep -v '^$' || true
}
has_directive() { grep -qE "^[[:space:]]*// $2:" "$1"; }

# Expected stdout: every expect-output line, keeping empty ones
expected_output() { # file
  sed -n -E 's|^[[:space:]]*// expect-output:( (.*))?$|\2|p' "$1"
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

run_case() { # file
  local f="$1" name="${1#utils/tests/}"
  local exe="$TMP/program" compile_out="$TMP/compile.txt"
  local flags=()
  read -r -a flags <<<"$(directives "$f" compile-flags | tr '\n' ' ')"

  rm -f "$exe"
  "$COMPILER" "${flags[@]}" -o "$exe" "$f" >"$compile_out" 2>&1
  local compile_code=$?

  if sanitizer_failed "$compile_out"; then
    report_fail "$name" "sanitizer report while compiling" "$compile_out"
    return
  fi

  if has_directive "$f" expect-compile-error; then
    local message
    message="$(directives "$f" expect-compile-error | head -n1)"
    if [[ $compile_code -ne 1 ]]; then
      report_fail "$name" "expected compilation to fail with exit 1, got $compile_code" "$compile_out"
    elif ! grep -aqF -- "$message" "$compile_out"; then
      report_fail "$name" "compile error \"$message\" not found" "$compile_out"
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
    if ! "$COMPILER" "${flags[@]}" --stop-after=codegen --dump=llvm "$f" >"$ir" 2>"$compile_out"; then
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
  timeout 10 "$exe" >"$stdout" 2>"$stderr"
  local code=$?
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
if [[ $# -gt 0 ]]; then
  cases=("$@")
else
  cases=(utils/tests/run/*.code)
fi
for f in "${cases[@]}"; do
  [[ -e "$f" ]] && run_case "$f"
done

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d execution cases passed\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d failed\033[0m, %d passed\n' "$fail" "$pass"
exit 1
