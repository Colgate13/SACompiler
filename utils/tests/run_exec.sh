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
#   // stdin-file: <path>        the program reads <path> as its stdin (default:
#                                /dev/null)
#   // expect-output-file: <path>
#                                stdout must be byte for byte the content of <path>
#                                (compared with cmp, a missing final newline
#                                included); not together with expect-output
#   // source: <path>            compile <path> instead of the case file; the
#                                directives stay in the case file
# A <path> is relative to the directory of the case file (or absolute). A path
# that is missing or not a readable file, an empty path, and a second
# directive of the same name fail the case.
# Optimization levels: every case is compiled and run once per level of
# SA_OPT_LEVELS (default "0 3"; the runner passes "-C opt.level=<n>" before the
# case's own flags). Each run must match the directives, and the runs must
# agree with each other: identical stdout, stderr and exit status. A case whose
# compile-flags choose the level itself (-O<n>, -C opt.level=<n>, or a
# --config file with an opt.level line) runs once, with its level; check-ir
# and expect-compile-error cases are checked once, with the case's own flags.
#   SA_OPT_LEVELS="0 1 2 3" bash utils/tests/run_exec.sh   # every level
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
OPT_LEVELS=()
read -r -a OPT_LEVELS <<<"${SA_OPT_LEVELS:-0 3}"
if [[ ${#OPT_LEVELS[@]} -eq 0 ]]; then
  echo "SA_OPT_LEVELS is empty (expected levels 0..3, e.g. \"0 3\")" >&2
  exit 1
fi
for level in "${OPT_LEVELS[@]}"; do
  if [[ ! $level =~ ^[0-3]$ ]]; then
    echo "SA_OPT_LEVELS: invalid level '$level' (expected 0..3)" >&2
    exit 1
  fi
done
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

KNOWN_DIRECTIVES="expect-output expect-exit expect-stderr compile-flags check-ir expect-compile-error stdin-file expect-output-file source"

# Directive-like comments ("// expect-...:", "// check-...:", "// compile-...:",
# "// stdin...:", "// source...:") whose name is not a known directive
unknown_directives() { # file
  local name
  while IFS= read -r name; do
    [[ " $KNOWN_DIRECTIVES " == *" $name "* ]] || echo "$name"
  done < <(sed -n -E 's#^[[:space:]]*// ((expect|check|compile|stdin|source)[a-z-]*):.*#\1#p' "$1")
}

# Directive-like comments that do not have the exact shape "// <name>:"
# followed by a space or the line end ("//expect-output:", "// Expect-Output:",
# "// expect_output:", "// expect-output :", "// expect-output:1"). They would
# otherwise be ignored, and an ignored expect-output means "empty stdout".
malformed_directives() { # file
  sed -e 's/\r$//' "$1" |
    grep -aiE '^[[:space:]]*//[[:space:]]*(expect|check|compile|stdin|source)[[:alnum:]_ -]*:' |
    grep -avE '^[[:space:]]*// (expect|check|compile|stdin|source)[a-z-]*:( |$)' || true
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

# Resolves the path of a file directive (stdin-file, expect-output-file,
# source) into CASE_PATH ("" when the directive is absent). Prints the reason
# and returns 1 when the directive is repeated, empty, or names no readable
# file.
CASE_PATH=""
directive_path() { # file name
  local f="$1" name="$2" value count
  CASE_PATH=""
  has_directive "$f" "$name" || return 0
  count="$(grep -cE "^[[:space:]]*// $name:" "$f")"
  if [[ $count -gt 1 ]]; then
    echo "more than one $name directive"
    return 1
  fi
  value="$(directives "$f" "$name" | head -n1 | sed 's/[[:space:]]*$//')"
  if [[ -z "$value" ]]; then
    echo "$name: missing path"
    return 1
  fi
  [[ "$value" == /* ]] || value="$(dirname "$f")/$value"
  if [[ ! -f "$value" || ! -r "$value" ]]; then
    echo "$name: no such readable file '$value'"
    return 1
  fi
  CASE_PATH="$value"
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
  local directive
  for directive in stdin-file source expect-output-file; do
    if ! directive_path "$f" "$directive" >"$TMP/reason.txt"; then
      report_fail "$name" "$(cat "$TMP/reason.txt")"
      return
    fi
    case "$directive" in
    stdin-file) CASE_STDIN="${CASE_PATH:-/dev/null}" ;;
    source) CASE_SOURCE="${CASE_PATH:-$f}" ;;
    expect-output-file) CASE_OUTPUT_FILE="$CASE_PATH" ;;
    esac
  done
  if [[ -n "$CASE_OUTPUT_FILE" ]] && has_directive "$f" expect-output; then
    report_fail "$name" "expect-output-file cannot be combined with expect-output"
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

  # Cases that are only compiled, or that choose their level, run once
  local levels=("${OPT_LEVELS[@]}")
  if has_directive "$f" expect-compile-error; then
    levels=("")
  else
    local index config
    for ((index = 0; index < ${#flags[@]}; index++)); do
      flag="${flags[index]}"
      config=""
      case "$flag" in
      -O* | opt.level=* | -Copt.level=*) levels=("") ;;
      --config) config="${flags[index + 1]:-}" ;;
      --config=*) config="${flag#--config=}" ;;
      esac
      # A config file that sets opt.level chooses the level too: the -C
      # opt.level=<n> the runner adds would silently override it
      if [[ -n "$config" && -f "$config" ]] &&
        grep -qE '^[[:space:]]*opt\.level[[:space:]]*=' "$config"; then
        levels=("")
      fi
    done
  fi

  local level first="" label kind
  for level in "${levels[@]}"; do
    label="$name"
    [[ -n "$level" && ${#levels[@]} -gt 1 ]] && label="$name [O$level]"
    run_case_at "$f" "$label" "$level" "$first" || return
    if [[ -z "$first" && -n "$level" ]]; then
      first="$level"
      for kind in stdout stderr code; do
        cp "$TMP/$kind.txt" "$TMP/first_$kind.txt"
      done
    elif [[ -n "$first" ]]; then
      for kind in code stdout stderr; do
        if ! diff -u "$TMP/first_$kind.txt" "$TMP/$kind.txt" >"$TMP/diff.txt"; then
          report_fail "$name" "$kind at opt.level=$level differs from opt.level=$first" "$TMP/diff.txt"
          return
        fi
      done
    fi
  done
  pass=$((pass + 1))
}

# Compiles and runs one case at one optimization level ("" = the case's own
# flags only). Returns 0 when the run matches the directives; reports the
# failure and returns 1 otherwise. `checked` is non-empty when an earlier level
# already ran the IR check.
run_case_at() { # file label level checked
  local f="$1" name="$2" level="$3" checked="$4"
  local exe="$TMP/program" compile_out="$TMP/compile.txt"
  local level_flags=() flags=()
  [[ -n "$level" ]] && level_flags=(-C "opt.level=$level")
  mapfile -d '' -t flags <"$TMP/flags.bin"

  rm -f "$exe"
  sa_compile "$COMPILER" "${EXEC_FLAGS[@]}" "${level_flags[@]}" "${flags[@]}" -o "$exe" "$CASE_SOURCE" >"$compile_out" 2>&1
  local compile_code=$?

  if compile_timed_out "$compile_code"; then
    report_fail "$name" "compilation timed out after $SA_COMPILE_TIMEOUT s" "$compile_out"
    return 1
  fi

  if sanitizer_failed "$compile_out"; then
    report_fail "$name" "sanitizer report while compiling" "$compile_out"
    return 1
  fi

  if has_directive "$f" expect-compile-error; then
    local patterns="$TMP/patterns.txt" result="$TMP/error_result.txt"
    directives "$f" expect-compile-error >"$patterns"
    if [[ $compile_code -ne 1 ]]; then
      report_fail "$name" "expected compilation to fail with exit 1, got $compile_code" "$compile_out"
      return 1
    elif ! in_order "$compile_out" "$patterns" >"$result"; then
      report_fail "$name" "compile error $(head -n1 "$result")" "$compile_out"
      return 1
    fi
    # Nothing to run: the stdout, stderr and status of the run are empty
    : >"$TMP/stdout.txt"
    : >"$TMP/stderr.txt"
    : >"$TMP/code.txt"
    return 0
  fi

  if [[ $compile_code -ne 0 ]]; then
    report_fail "$name" "compilation failed with exit $compile_code ($(grep -a -m1 Error "$compile_out" | sed 's/\x1b\[[0-9;]*m//g' | cut -c1-100))" "$compile_out"
    return 1
  fi

  if [[ -z "$checked" ]] && has_directive "$f" check-ir; then
    local ir="$TMP/ir.ll" patterns="$TMP/patterns.txt" ir_out="$TMP/ir_result.txt"
    directives "$f" check-ir >"$patterns"
    if ! sa_compile "$COMPILER" "${flags[@]}" --stop-after=codegen --dump=llvm "$CASE_SOURCE" >"$ir" 2>"$compile_out"; then
      report_fail "$name" "--dump=llvm failed" "$compile_out"
      return 1
    fi
    if ! in_order "$ir" "$patterns" >"$ir_out"; then
      cat "$ir" >>"$ir_out"
      report_fail "$name" "IR check: $(head -n1 "$ir_out")" "$ir_out"
      return 1
    fi
  fi

  local stdout="$TMP/stdout.txt" stderr="$TMP/stderr.txt" expected="$TMP/expected.txt"
  if [[ $EXEC_SANITIZE == 1 ]]; then
    ASAN_OPTIONS="detect_leaks=1:abort_on_error=0:malloc_context_size=30" \
      LSAN_OPTIONS="suppressions=$ROOT/utils/tests/lsan_exec.supp:print_suppressions=0" \
      UBSAN_OPTIONS="print_stacktrace=1" \
      timeout 10 "$exe" <"$CASE_STDIN" >"$stdout" 2>"$stderr"
  else
    timeout 10 "$exe" <"$CASE_STDIN" >"$stdout" 2>"$stderr"
  fi
  local code=$?
  echo "$code" >"$TMP/code.txt"
  if [[ $EXEC_SANITIZE == 1 ]] && sanitizer_failed "$stderr"; then
    report_fail "$name" "sanitizer report while running the program" "$stderr"
    return 1
  fi
  local expect_exit
  expect_exit="$(directives "$f" expect-exit | head -n1)"
  expect_exit="${expect_exit:-0}"

  if [[ -n "$CASE_OUTPUT_FILE" ]]; then
    cp "$CASE_OUTPUT_FILE" "$expected"
  else
    expected_output "$f" >"$expected"
  fi
  if [[ $code -eq 124 ]]; then
    report_fail "$name" "timed out after 10 s" "$stderr"
    return 1
  elif [[ "$code" != "$expect_exit" ]]; then
    report_fail "$name" "expected exit $expect_exit, got $code" "$stderr"
    return 1
  elif [[ -n "$CASE_OUTPUT_FILE" ]] && ! cmp "$expected" "$stdout" >"$TMP/diff.txt" 2>&1; then
    diff -u "$expected" "$stdout" >>"$TMP/diff.txt"
    report_fail "$name" "stdout differs from the expect-output-file bytes" "$TMP/diff.txt"
    return 1
  elif [[ -z "$CASE_OUTPUT_FILE" ]] && ! diff -u "$expected" "$stdout" >"$TMP/diff.txt"; then
    report_fail "$name" "stdout differs from the expect-output lines" "$TMP/diff.txt"
    return 1
  fi
  local missing="" text
  while IFS= read -r text; do
    if ! grep -aqF -- "$text" "$stderr"; then
      missing="$text"
      break
    fi
  done < <(directives "$f" expect-stderr)
  if [[ -n "$missing" ]]; then
    report_fail "$name" "stderr does not contain \"$missing\"" "$stderr"
    return 1
  fi
  return 0
}

echo "• execution tests (compile, run, compare) at opt.level ${OPT_LEVELS[*]}"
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
