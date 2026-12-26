#!/usr/bin/env bash
# SACompiler command line tests: options, configuration, dumps, emission and
# linking. Each case runs the compiler and checks its exit status and output.
#
#   bash utils/tests/cli.sh        # uses ./bin/SACompiler (run `make` first)
#   bash utils/tests/cli.sh -v     # prints the output of failing cases
#   ASAN=1 bash utils/tests/cli.sh # sanitizer compiler, see utils/tests/lib.sh

set -u
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
source "$ROOT/utils/tests/lib.sh"

VERBOSE=0
[[ "${1:-}" == "-v" ]] && VERBOSE=1

COMPILER="$(sacompiler_path)" || exit 1
COMPILER="$(cd "$(dirname "$COMPILER")" && pwd)/$(basename "$COMPILER")"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

pass=0
fail=0
OUT="$TMP/out.txt"   # stdout + stderr of the last run
STDOUT="$TMP/stdout.txt"

# run <args...>: runs the compiler in $TMP/work, sets $code
run() {
  (cd "$TMP/work" && "$COMPILER" "$@" >"$STDOUT" 2>"$TMP/stderr.txt")
  code=$?
  cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
}

failed() { # name reason
  fail=$((fail + 1))
  printf '  \033[31mFAIL\033[0m %s: %s\n' "$1" "$2"
  if [[ $VERBOSE == 1 ]]; then
    sed 's/^/        | /' "$OUT" | tail -15
  fi
}

# expect <name> <exit> [<text>...]: last run exited with <exit> and printed
# every <text> (stdout or stderr), with no sanitizer report
expect() {
  local name="$1" exit_code="$2"
  shift 2
  if [[ "$code" != "$exit_code" ]]; then
    failed "$name" "expected exit $exit_code, got $code"
    return
  fi
  if sanitizer_failed "$OUT"; then
    failed "$name" "sanitizer report"
    return
  fi
  local text
  for text in "$@"; do
    if ! grep -aqF -- "$text" "$OUT"; then
      failed "$name" "output does not contain \"$text\""
      return
    fi
  done
  pass=$((pass + 1))
}

# check <name> <condition...>: a shell test about the last run's files
check() {
  local name="$1"
  shift
  if "$@"; then
    pass=$((pass + 1))
  else
    failed "$name" "check failed: $*"
  fi
}

mkdir -p "$TMP/work"
W="$TMP/work"
: >"$W/empty.code"
printf 'var int a;\na = 1 + 2;\nprint(a);\n' >"$W/prog.code"
printf 'var int a;\na = "x";\n' >"$W/sema_error.code"
printf 'var int a;\na = 1 $ 2;\n' >"$W/lex_error.code"
cp "$W/empty.code" "$W/noext"

echo "• usage"
run --help;                     expect "--help" 0 "Usage: SACompiler" "--emit=<kind>" "-C <key>=<value>"
run -h;                         expect "-h" 0 "Usage: SACompiler"
run --version;                  expect "--version" 0 "SACompiler "
run;                            expect "no input file" 1 "no input file" "SACompiler --help"
run --bogus empty.code;         expect "unknown option" 1 "unknown option '--bogus'"
run --emit=wasm empty.code;     expect "--emit invalid" 1 "invalid value 'wasm' for --emit (expected one of: llvm, asm, obj, exe)"
run --emit= empty.code;         expect "--emit empty" 1 "needs a value"
run --stop-after=link empty.code; expect "--stop-after invalid" 1 "invalid value 'link' for --stop-after"
run --dump=foo empty.code;      expect "--dump invalid" 1 "invalid value 'foo' for --dump"
run empty.code -o;              expect "-o without value" 1 "option '-o' needs a value"
run empty.code a.json extra;    expect "extra positional" 1 "unexpected argument 'extra'"
run missing.code;               expect "missing input" 1 "File not found"

echo "• configuration"
run -C help;                    expect "-C help" 0 "int.bits" "double.bits" "checks.div_zero" "opt.level"
run --print-config;             expect "defaults" 0 "int.bits = 32" "double.bits = 64" "checks.div_zero = true" "opt.level = 0"
run -C int.bits=16 --print-config;  expect "-C int.bits=16" 0 "int.bits = 16"
run -Cint.bits=64 --print-config;   expect "-Ckey=value" 0 "int.bits = 64"
run -C double.bits=32 -C checks.div_zero=false -C opt.level=3 --print-config
expect "-C several keys" 0 "double.bits = 32" "checks.div_zero = false" "opt.level = 3"
run -C int.bits=12 empty.code;  expect "int.bits=12" 1 "-C int.bits=12: invalid value '12' for 'int.bits' (expected one of: 8, 16, 32, 64)"
run -C int.bits=abc empty.code; expect "int.bits=abc" 1 "invalid value 'abc' for 'int.bits'"
run -C opt.level=4 empty.code;  expect "opt.level=4" 1 "invalid value '4' for 'opt.level' (expected one of: 0..3)"
run -C checks.div_zero=yes empty.code; expect "bool value" 1 "expected one of: true, false"
run -C foo=1 empty.code;        expect "unknown key" 1 "unknown key 'foo' (valid keys: int.bits, double.bits, checks.div_zero, opt.level)"
run -C int.bits empty.code;     expect "no '='" 1 "-C int.bits: expected 'key=value'"
run -C =3 empty.code;           expect "empty key" 1 "expected 'key=value'"

cat >"$W/good.cfg" <<'EOF'
# SACompiler configuration
int.bits = 16      # narrow ints

double.bits=32
  opt.level = 2
EOF
run --config good.cfg --print-config
expect "config file" 0 "int.bits = 16" "double.bits = 32" "opt.level = 2" "checks.div_zero = true"
run -C int.bits=64 --config good.cfg --print-config
expect "inline overrides file" 0 "int.bits = 64" "double.bits = 32"
run --config=good.cfg --print-config; expect "--config=file" 0 "int.bits = 16"
printf 'int.bits = 16\n\nfoo.bar = 1\nopt.level = 9\n' >"$W/bad.cfg"
run --config bad.cfg empty.code
expect "config errors" 1 "bad.cfg:3: unknown key 'foo.bar'" "bad.cfg:4: invalid value '9' for 'opt.level'"
printf 'int.bits\n' >"$W/noeq.cfg"
run --config noeq.cfg empty.code;  expect "config without =" 1 "noeq.cfg:1: expected 'key = value'"
run --config nowhere.cfg empty.code; expect "missing config" 1 "cannot open config file 'nowhere.cfg'"

echo "• dumps and --stop-after"
run --stop-after=lex --dump=tokens prog.code
expect "tokens" 0 "TOKEN_TYPE_IDENTIFIER	var" "TOKEN_TYPE_NUMBER	2" "TOKEN_TYPE_END	<eof>"
run --stop-after=lex lex_error.code; expect "lex error" 1 "Lexical"
run --stop-after=parse --dump=ast prog.code
expect "ast" 0 '"PrintStatement"' '"InferredType":	"unknown"'
run --stop-after=sema --dump=typed-ast prog.code
expect "typed-ast" 0 '"PrintStatement"' '"InferredType":	"int"'
check "typed-ast has no untyped node" bash -c "! grep -q '\"unknown\"' '$STDOUT'"
run --stop-after=sema --dump=tokens,typed-ast prog.code
expect "comma list" 0 "TOKEN_TYPE_SEMICOLON" '"InferredType":	"int"'
run --stop-after=codegen --dump=llvm empty.code
expect "llvm dump" 0 "define i32 @sa_main()" "target triple"
run --stop-after=codegen --dump=asm empty.code; expect "asm dump" 0 "sa_main:"
run --stop-after=parse --dump=typed-ast prog.code; expect "typed-ast needs sema" 1 "--dump=typed-ast needs --stop-after=sema"
run --stop-after=sema --dump=llvm prog.code; expect "llvm needs codegen" 1 "--dump=llvm and --dump=asm need"
run --stop-after=lex --dump=ast prog.code; expect "ast needs parse" 1 "--dump=ast needs"
run --stop-after=sema -o out prog.code; expect "-o with stop-after" 1 "-o and --emit produce no output with --stop-after=sema"
run --stop-after=sema sema_error.code; expect "sema error" 1 "<SACompiler::Semantic> Error"
run sema_error.code;                expect "sema error full pipeline" 1 "<SACompiler::Semantic> Error"
run --stop-after=sema prog.code legacy.json
expect "legacy AST JSON" 0
check "legacy AST JSON is typed" grep -q '"InferredType":	"int"' "$W/legacy.json"

echo "• emission and linking"
run --emit=llvm -o out.ll empty.code; expect "--emit=llvm" 0
check "out.ll has sa_main" grep -q "define i32 @sa_main()" "$W/out.ll"
run --emit=asm -o out.s empty.code;   expect "--emit=asm" 0
check "out.s has sa_main" grep -q "^sa_main:" "$W/out.s"
run --emit=obj -o out.o empty.code;   expect "--emit=obj" 0
check "out.o is ELF" bash -c "head -c4 '$W/out.o' | grep -q ELF"
run --emit=llvm -o - empty.code;      expect "-o - (stdout)" 0 "define i32 @sa_main()"
run --emit=obj -o - empty.code;       expect "-o - with obj" 1 "only allowed with --emit=llvm or asm"
run --emit=llvm empty.code;           expect "default .ll name" 0
check "empty.ll written" test -s "$W/empty.ll"
run empty.code;                       expect "default executable" 0
check "stdout of a successful compile is empty" test ! -s "$STDOUT"
check "executable 'empty' written" test -x "$W/empty"
check "executable runs and exits 0" "$W/empty"
run noext;                            expect "input without extension" 0
check "a.out-style name keeps the input" test -x "$W/noext.out"
run -o custom empty.code;             expect "-o executable" 0
check "custom executable runs" "$W/custom"
run -g -C opt.level=2 -o dbg empty.code; expect "-g -O2 executable" 0
check "-g executable runs" "$W/dbg"
run --runtime=/nonexistent/libsa_rt.a empty.code
expect "missing runtime" 1 "runtime library '/nonexistent/libsa_rt.a' (from --runtime) is not readable"
run --linker=/nonexistent/linker empty.code
expect "missing linker" 1 "cannot run linker '/nonexistent/linker'"
run --linker=false empty.code;        expect "failing linker" 1 "linker 'false' failed (exit status 1)"

echo "• observability"
run --time-phases empty.code
expect "--time-phases" 0 "phase" "parse" "sema" "codegen" "emit" "link" "total"
run -v empty.code
expect "-v" 0 "[SACompiler] parse: start" "[SACompiler] configuration:" "int.bits = 32" "link command:" "back-end: llvm"
run -v --stop-after=lex --dump=tokens empty.code; expect "-v lex only" 0 "[SACompiler] lex: done"

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d CLI cases passed\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d failed\033[0m, %d passed\n' "$fail" "$pass"
exit 1
