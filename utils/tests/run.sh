#!/usr/bin/env bash
# SACompiler: test runner
#
#   bash utils/tests/run.sh              # usa ./bin/SACompiler (rode `make` antes)
#   ASAN=1 bash utils/tests/run.sh       # compila uma versão com AddressSanitizer e usa ela
#   bash utils/tests/run.sh -v           # mostra a saída de cada falha
#
# Casos:
#   utils/tests/valid/*.code         precisam sair com exit 0
#   utils/exemples/general/*.code    idem (exemplos do projeto)
#   utils/tests/invalid/*.code       precisam sair com exit 1 E a saída precisa conter
#                                    o texto da 1ª linha:  // expect: <texto>
#                                    (essa linha é removida antes de compilar)
# Com ASAN=1, qualquer relatório do sanitizer reprova o caso (vazamentos são ignorados).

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
  echo "• compilando versão com AddressSanitizer..."
  clang -g -fsanitize=address,undefined -fno-omit-frame-pointer -o "$COMPILER" \
    src/Error/Error.c src/Lexical/*.c src/Parser/*.c src/Semantic/Semantic.c \
    src/CodeGen/CodeGen.c src/main.c -Ilibs/includes -Llibs -lcjson || exit 1
  export ASAN_OPTIONS="detect_leaks=0:abort_on_error=0"
  export UBSAN_OPTIONS="print_stacktrace=1"
fi

if [[ ! -x "$COMPILER" ]]; then
  echo "compilador não encontrado em $COMPILER (rode 'make')" >&2
  exit 1
fi

pass=0
fail=0
failed=()

report_fail() { # name reason output_file
  fail=$((fail + 1))
  failed+=("$1")
  printf '  \033[31mFAIL\033[0m %s: %s\n' "$1" "$2"
  if [[ $VERBOSE == 1 ]]; then
    sed 's/^/        | /' "$3" | grep -v '| Token:' | tail -15
  fi
}

sanitizer_failed() { grep -qE 'ERROR: AddressSanitizer|runtime error:' "$1"; }

run_valid() { # file
  local f="$1" name out
  name="${f#utils/}"
  out="$TMP/out.txt"
  "$COMPILER" "$f" "$TMP/ast.json" >"$out" 2>&1
  local code=$?
  if [[ $code -ne 0 ]]; then
    report_fail "$name" "esperado exit 0, obtido $code ($(grep -a -m1 -E 'Error' "$out" | tr -d '\033' | cut -c1-90))" "$out"
  elif sanitizer_failed "$out"; then
    report_fail "$name" "erro do sanitizer" "$out"
  else
    pass=$((pass + 1))
  fi
}

run_invalid() { # file
  local f="$1" name out expect src
  name="${f#utils/}"
  out="$TMP/out.txt"
  src="$TMP/case.code"
  expect="$(head -n1 "$f" | sed -n 's|^// expect: *||p')"
  if [[ -z "$expect" ]]; then
    report_fail "$name" "falta a 1ª linha '// expect: <texto>'" /dev/null
    return
  fi
  tail -n +2 "$f" >"$src"
  "$COMPILER" "$src" "$TMP/ast.json" >"$out" 2>&1
  local code=$?
  if [[ $code -ne 1 ]]; then
    report_fail "$name" "esperado exit 1, obtido $code" "$out"
  elif ! grep -aqF -- "$expect" "$out"; then
    report_fail "$name" "mensagem esperada não encontrada: \"$expect\" (veio: $(grep -a -m1 -E 'Error' "$out" | tr -d '\033' | cut -c1-90))" "$out"
  elif sanitizer_failed "$out"; then
    report_fail "$name" "erro do sanitizer" "$out"
  else
    pass=$((pass + 1))
  fi
}

echo "• válidos (exit 0)"
for f in utils/tests/valid/*.code utils/exemples/general/*.code; do
  [[ -e "$f" ]] && run_valid "$f"
done

echo "• inválidos (exit 1 + mensagem)"
for f in utils/tests/invalid/*.code; do
  [[ -e "$f" ]] && run_invalid "$f"
done

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d casos passaram\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d falharam\033[0m, %d passaram\n' "$fail" "$pass"
exit 1
