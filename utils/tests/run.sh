#!/usr/bin/env bash
# SACompiler test runner
#
#   bash utils/tests/run.sh            # uses ./bin/SACompiler (run `make` first)
#   ASAN=1 bash utils/tests/run.sh     # builds and uses an AddressSanitizer/UBSan binary
#   bash utils/tests/run.sh -v         # prints the compiler output of failing cases
#
# Cases:
#   utils/tests/valid/*.code      must exit 0, and every expression node in the AST
#   utils/examples/*.code         must have a type ("unknown" means the semantic
#                                 analysis skipped it)
#   utils/tests/invalid/*.code    must exit 1 and print the text given in the first line:
#                                     // expect: <text>
#   utils/tests/types/*.code      must exit 0 and the inferred type of each print(...)
#                                 expression, in source order, must match the first line:
#                                     // expect-types: int double string
# The directive line is removed before compiling, so reported line numbers match the
# rest of the file. With ASAN=1 any sanitizer report fails the case (leaks are ignored).

set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"

VERBOSE=0
[[ "${1:-}" == "-v" ]] && VERBOSE=1

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

COMPILER="./bin/SACompiler"
if [[ "${ASAN:-0}" == "1" ]]; then
  COMPILER="$TMP/SACompiler-asan"
  echo "• building with AddressSanitizer..."
  clang -g -fsanitize=address,undefined -fno-omit-frame-pointer -o "$COMPILER" \
    src/Error/Error.c src/Lexical/*.c src/Parser/*.c src/Semantic/Semantic.c \
    src/CodeGen/CodeGen.c src/main.c -Ilibs/includes -Llibs -lcjson || exit 1
  export ASAN_OPTIONS="detect_leaks=0:abort_on_error=0"
  export UBSAN_OPTIONS="print_stacktrace=1"
fi

if [[ ! -x "$COMPILER" ]]; then
  echo "compiler not found at $COMPILER (run 'make')" >&2
  exit 1
fi

pass=0
fail=0

report_fail() { # name reason output_file
  fail=$((fail + 1))
  printf '  \033[31mFAIL\033[0m %s: %s\n' "$1" "$2"
  if [[ $VERBOSE == 1 ]]; then
    sed 's/^/        | /' "$3" | tail -15
  fi
}

first_error() { grep -a -m1 -E 'Error' "$1" | sed 's/\x1b\[[0-9;]*m//g' | cut -c1-100; }
sanitizer_failed() { grep -qE 'ERROR: AddressSanitizer|runtime error:' "$1"; }

# Reads the AST JSON. Mode "unknown": paths of nodes left untyped.
# Mode "prints": the inferred type of every print expression, in source order.
ast_types() { # mode json
  python3 - "$1" "$2" <<'PY'
import json, sys
mode, path = sys.argv[1], sys.argv[2]
ast = json.load(open(path))
out = []
def walk(node, where):
    if isinstance(node, dict):
        for key, value in node.items():
            if mode == "unknown" and key in ("InferredType", "TargetType", "ReturnType") and value == "unknown":
                out.append(where + "/" + key)
            if mode == "prints" and key == "PrintStatement":
                out.append(value["Expression"]["InferredType"])
            walk(value, where + "/" + key)
walk(ast, "")
print(" ".join(out))
PY
}

run_valid() { # file
  local f="$1" name="${1#utils/}" out="$TMP/out.txt" json="$TMP/ast.json"
  rm -f "$json"
  "$COMPILER" "$f" "$json" >"$out" 2>&1
  local code=$?
  if [[ $code -ne 0 ]]; then
    report_fail "$name" "expected exit 0, got $code ($(first_error "$out"))" "$out"
  elif sanitizer_failed "$out"; then
    report_fail "$name" "sanitizer report" "$out"
  elif [[ -s "$json" && -n "$(ast_types unknown "$json")" ]]; then
    report_fail "$name" "untyped AST nodes: $(ast_types unknown "$json" | cut -c1-120)" "$out"
  else
    pass=$((pass + 1))
  fi
}

directive() { head -n1 "$1" | sed -n "s|^// $2: *||p"; }

run_invalid() { # file
  local f="$1" name="${1#utils/}" out="$TMP/out.txt" src="$TMP/case.code" expect
  expect="$(directive "$f" expect)"
  if [[ -z "$expect" ]]; then
    report_fail "$name" "missing first line '// expect: <text>'" /dev/null
    return
  fi
  tail -n +2 "$f" >"$src"
  "$COMPILER" "$src" "$TMP/ast.json" >"$out" 2>&1
  local code=$?
  if [[ $code -ne 1 ]]; then
    report_fail "$name" "expected exit 1, got $code" "$out"
  elif ! grep -aqF -- "$expect" "$out"; then
    report_fail "$name" "expected message not found: \"$expect\" (got: $(first_error "$out"))" "$out"
  elif sanitizer_failed "$out"; then
    report_fail "$name" "sanitizer report" "$out"
  else
    pass=$((pass + 1))
  fi
}

run_types() { # file
  local f="$1" name="${1#utils/}" out="$TMP/out.txt" src="$TMP/case.code" json="$TMP/ast.json" expect got
  expect="$(directive "$f" expect-types)"
  if [[ -z "$expect" ]]; then
    report_fail "$name" "missing first line '// expect-types: <types>'" /dev/null
    return
  fi
  tail -n +2 "$f" >"$src"
  "$COMPILER" "$src" "$json" >"$out" 2>&1
  local code=$?
  if [[ $code -ne 0 ]]; then
    report_fail "$name" "expected exit 0, got $code ($(first_error "$out"))" "$out"
    return
  fi
  got="$(ast_types prints "$json")"
  if [[ "$got" != "$expect" ]]; then
    report_fail "$name" "print types: expected \"$expect\", got \"$got\"" "$out"
  elif sanitizer_failed "$out"; then
    report_fail "$name" "sanitizer report" "$out"
  else
    pass=$((pass + 1))
  fi
}

echo "• valid programs (exit 0, fully typed AST)"
for f in utils/tests/valid/*.code utils/examples/*.code; do
  [[ -e "$f" ]] && run_valid "$f"
done

echo "• invalid programs (exit 1 + message)"
for f in utils/tests/invalid/*.code; do
  [[ -e "$f" ]] && run_invalid "$f"
done

echo "• inferred types"
for f in utils/tests/types/*.code; do
  [[ -e "$f" ]] && run_types "$f"
done

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d cases passed\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d failed\033[0m, %d passed\n' "$fail" "$pass"
exit 1
