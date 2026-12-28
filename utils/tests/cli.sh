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
  (cd "$TMP/work" && sa_compile "$COMPILER" "$@" >"$STDOUT" 2>"$TMP/stderr.txt")
  code=$?
  cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
}

# trun <seconds> <args...>: like run, but a compiler that does not finish in
# time is killed (exit 124) instead of hanging the suite
trun() {
  local limit="$1"
  shift
  (cd "$TMP/work" && timeout "$limit" "$COMPILER" "$@" >"$STDOUT" 2>"$TMP/stderr.txt")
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
run missing.code;               expect "missing input names the file" 1 "cannot open input file 'missing.code': No such file or directory"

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
run --time-phases --stop-after=lex empty.code; expect "--time-phases lex only" 0 "lex" "total"
check "--time-phases lex only has no later phase" bash -c "! grep -qE '^(parse|sema|codegen|link) ' '$TMP/stderr.txt'"

echo "• QA: configuration edge cases"
for bits in 8 16 32 64; do
  run -C int.bits=$bits --print-config; expect "int.bits=$bits accepted" 0 "int.bits = $bits"
done
for level in 0 1 2 3; do
  run -C opt.level=$level -o "opt$level" empty.code; expect "opt.level=$level builds" 0
  check "opt.level=$level executable runs" "$W/opt$level"
done
echo "• -O<n> shortcut (CG6)"
for level in 0 1 2 3; do
  run -O$level --print-config;  expect "-O$level sets opt.level" 0 "opt.level = $level"
  run -O$level -o "O$level" empty.code; expect "-O$level builds" 0
  check "-O$level executable runs" "$W/O$level"
done
run -O3 -C opt.level=1 --print-config; expect "-C after -O wins" 0 "opt.level = 1"
run -C opt.level=1 -O2 --print-config; expect "-O after -C wins" 0 "opt.level = 2"
printf 'opt.level = 1\n' >"$W/o1.cfg"
run --config o1.cfg -O3 --print-config; expect "-O overrides --config" 0 "opt.level = 3"
run -O3 --config o1.cfg --print-config; expect "-O overrides a later --config" 0 "opt.level = 3"
run -O3 -O0 --print-config;            expect "last -O wins" 0 "opt.level = 0"
for bad in -O -O4 -Os -Oz -O33 -O-1 -Ofast; do
  run $bad empty.code; expect "$bad rejected" 1 "unknown optimization option '$bad' (expected -O0, -O1, -O2 or -O3)"
done
run --help;                            expect "--help lists -O" 0 "-O0 | -O1 | -O2 | -O3"
run -O3 --emit=llvm -o - empty.code;   expect "-O3 IR" 0 "define"
run -v -O2 empty.code;                 expect "-v shows the -O level" 0 "opt.level = 2"
run --time-phases -O3 empty.code;      expect "--time-phases has an optimize row after codegen" 0 "codegen" "optimize" "emit" "link"
run --time-phases -O0 empty.code;      expect "--time-phases has an optimize row at -O0" 0 "codegen" "optimize" "emit"
run -v -O0 empty.code;                 expect "-v at -O0 says no IR pass runs" 0 "[SACompiler] optimize: start" "opt.level = 0 (no IR passes)" "[SACompiler] optimize: done"
run --time-phases --stop-after=sema empty.code
check "--stop-after=sema has no optimize row" bash -c "! grep -q '^optimize ' '$TMP/stderr.txt'"
# CG6 QA: shapes of -O that must not be accepted, and -O next to other options
for bad in "-O3 " -O03 -O3x -O9 -Og; do
  run "$bad" empty.code; expect "'$bad' rejected" 1 "unknown optimization option '$bad'"
done
run empty.code -O2 --print-config;     expect "-O after the input file" 0 "opt.level = 2"
run -O9 --help;                        expect "--help with an invalid -O fails" 1 "unknown optimization option '-O9'"
run -O9 -C help;                       expect "-C help with an invalid -O fails" 1 "unknown optimization option '-O9'"
run -O2 -C help;                       expect "-C help with -O2" 0 "opt.level"
run -o -O3 --emit=llvm empty.code;     expect "-o takes '-O3' as the output path" 0
check "-o -O3 writes a file named -O3" test -f "$W/-O3"
run -O1 -O2 -C opt.level=0 -O3 --print-config; expect "mixed -O / -C: the last one wins" 0 "opt.level = 3"
printf 'opt.level = 3\n' >"$W/o3.cfg"
run --config o1.cfg --config o3.cfg -O0 --print-config; expect "-O0 overrides two --config files" 0 "opt.level = 0"
for level in 0 1 2 3; do
  run -O$level -g --emit=obj -o "g$level.o" prog.code; expect "-O$level -g object" 0
  run -O$level --emit=asm -o - prog.code;    expect "-O$level assembly to stdout" 0 "sa_main"
done

run -C double.bits=16 empty.code;      expect "double.bits=16" 1 "invalid value '16' for 'double.bits' (expected one of: 32, 64)"
run -C double.bits=128 empty.code;     expect "double.bits=128" 1 "invalid value '128' for 'double.bits'"
run -C int.bits=0 empty.code;          expect "int.bits=0" 1 "invalid value '0' for 'int.bits'"
run -C int.bits=128 empty.code;        expect "int.bits=128" 1 "invalid value '128' for 'int.bits'"
run -C int.bits=-32 empty.code;        expect "int.bits=-32" 1 "invalid value '-32' for 'int.bits'"
run -C int.bits=32x empty.code;        expect "int.bits=32x" 1 "invalid value '32x' for 'int.bits'"
run -C int.bits=99999999999999999999 empty.code; expect "int.bits overflow" 1 "invalid value '99999999999999999999'"
run -C opt.level=-1 empty.code;        expect "opt.level=-1" 1 "invalid value '-1' for 'opt.level'"
run -C checks.div_zero=TRUE empty.code; expect "bool is case sensitive" 1 "expected one of: true, false"
run -C checks.div_zero=1 empty.code;   expect "bool is not numeric" 1 "expected one of: true, false"
run -C INT.BITS=16 empty.code;         expect "keys are case sensitive" 1 "unknown key 'INT.BITS'"
run -C int.bits= empty.code;           expect "empty value" 1 "-C int.bits=: expected 'key=value'"
run -C;                                expect "-C without value" 1 "option '-C' needs a value"
run --config;                          expect "--config without value" 1 "option '--config' needs a value"
run -C int.bits=16 -C int.bits=8 --print-config; expect "last -C wins" 0 "int.bits = 8"
run -C bad=1 --print-config;           expect "--print-config still validates" 1 "unknown key 'bad'"
# Lenient integer parsing: '+32' and '032' are not in the documented value list
run -C int.bits=+32 empty.code;        expect "int.bits=+32 rejected" 1 "invalid value '+32' for 'int.bits'"
run -C int.bits=032 empty.code;        expect "int.bits=032 rejected" 1 "invalid value '032' for 'int.bits'"
printf 'int.bits = 16\r\nopt.level = 1\r\n' >"$W/crlf.cfg"
run --config crlf.cfg --print-config;  expect "CRLF config file" 0 "int.bits = 16" "opt.level = 1"
printf 'opt.level = 3' >"$W/nonl.cfg"
run --config nonl.cfg --print-config;  expect "config without final newline" 0 "opt.level = 3"
printf 'int.bits = 16\nint.bits = 64\n' >"$W/dup.cfg"
run --config dup.cfg --print-config;   expect "repeated key in a file: last wins" 0 "int.bits = 64"
: >"$W/empty.cfg"
run --config empty.cfg --print-config; expect "empty config file keeps defaults" 0 "int.bits = 32" "opt.level = 0"
printf '= 3\n' >"$W/nokey.cfg"
run --config nokey.cfg empty.code;     expect "config line without key" 1 "nokey.cfg:1: expected 'key = value'"
printf 'checks.div_zero = maybe\n' >"$W/badbool.cfg"
run --config badbool.cfg empty.code;   expect "config bad bool" 1 "badbool.cfg:1: invalid value 'maybe' for 'checks.div_zero'"
mkdir -p "$W/cfgdir"
run --config cfgdir empty.code;        expect "--config on a directory is an error" 1 "cfgdir"
printf '# %s\nint.bits = 8\n' "$(head -c 2000 /dev/zero | tr '\0' x)" >"$W/longcomment.cfg"
run --config longcomment.cfg --print-config; expect "long comment line in config" 0 "int.bits = 8"

printf '\xef\xbb\xbfint.bits = 16\n' >"$W/bom.cfg"
run --config bom.cfg --print-config;   expect "UTF-8 BOM in config file" 0 "int.bits = 16"
printf 'int.bits = 16\n\0\nopt.level = 1\n' >"$W/nul.cfg"
run --config nul.cfg --print-config;   expect "NUL byte in config file" 1 "nul.cfg:2: NUL byte"
printf 'int.bits = %s\n' "$(head -c 3000 /dev/zero | tr '\0' 1)" >"$W/longvalue.cfg"
run --config longvalue.cfg --print-config; expect "long value line is an invalid value, not a length error" 1 "longvalue.cfg:1: invalid value"
printf 'opt.level = 2\nint.bits = 16\n' >"$W/layer1.cfg"
printf 'int.bits = 8\n' >"$W/layer2.cfg"
run --config layer1.cfg --config layer2.cfg --print-config
expect "--config files are layered in order" 0 "opt.level = 2" "int.bits = 8"
run --config layer2.cfg --config layer1.cfg --print-config
expect "a later --config overrides an earlier one" 0 "int.bits = 16"
run --config layer1.cfg -C int.bits=64 --config layer2.cfg --print-config
expect "-C overrides every --config file" 0 "int.bits = 64" "opt.level = 2"
run --config layer1.cfg --config missing.cfg --print-config
expect "a missing file among several is an error" 1 "missing.cfg"
run -C int.bits=8 --print-config;      expect "int.bits=8 still accepted" 0 "int.bits = 8"
run -C opt.level=0 --print-config;     expect "a single zero is accepted" 0 "opt.level = 0"
run -C opt.level=00 empty.code;        expect "opt.level=00 rejected" 1 "invalid value '00'"
run -C "int.bits= 16" --print-config;  expect "spaces around an inline value are trimmed" 0 "int.bits = 16"

echo "• QA: diagnostics"
run -C foo=1 empty.code;               expect "unknown key reported" 1 "unknown key 'foo'"
check "no ANSI colors when stderr is not a terminal" bash -c "! grep -q $'\x1b' '$TMP/stderr.txt'"
run sema_error.code;                   expect "semantic error" 1 "Type mismatch"
check "no ANSI colors in semantic errors" bash -c "! grep -q $'\x1b' '$TMP/stderr.txt'"
(cd "$W" && CLICOLOR_FORCE=1 "$COMPILER" -C foo=1 empty.code >"$STDOUT" 2>"$TMP/stderr.txt"); code=$?
cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
expect "CLICOLOR_FORCE error" 1 "unknown key"
check "CLICOLOR_FORCE forces colors" grep -q $'\x1b\[31m' "$TMP/stderr.txt"
(cd "$W" && CLICOLOR_FORCE=1 NO_COLOR=1 "$COMPILER" -C foo=1 empty.code >"$STDOUT" 2>"$TMP/stderr.txt"); code=$?
cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
expect "NO_COLOR error" 1 "unknown key"
check "NO_COLOR wins over CLICOLOR_FORCE" bash -c "! grep -q $'\x1b' '$TMP/stderr.txt'"
run -v --stop-after=lex empty.code;    expect "-v with --stop-after=lex" 0 "stop after: lex"
check "-v --stop-after=lex does not log an emit kind" bash -c "! grep -q 'emit:' '$TMP/stderr.txt'"
run -v --emit=llvm empty.code;         expect "-v full pipeline logs the emit kind" 0 "stop after: link, emit: llvm"
printf 'var int a;\n  a = "x";\n' >"$W/col.code"
run col.code;                          expect "semantic error column is the token start" 1 "Line 2, Column 3"
printf 'var int a;\nprint(a)\nprint(a);\n' >"$W/pcol.code"
run pcol.code;                         expect "parser error column is the token start" 1 "Line 3, Column 1"
printf 'var int abc;\n' >"$W/tok.code"
run --stop-after=lex --dump=tokens tok.code
expect "--dump=tokens shows start columns" 0 $'1:1\tTOKEN_TYPE_IDENTIFIER\tvar' $'1:5\tTOKEN_TYPE_IDENTIFIER\tint' $'1:9\tTOKEN_TYPE_IDENTIFIER\tabc' $'1:12\tTOKEN_TYPE_SEMICOLON\t;'

echo "• literal ranges follow the configuration"
printf 'var int a;\na = 127;\na = -128;\n' >"$W/i8ok.code"
run -C int.bits=8 --stop-after=sema i8ok.code; expect "int.bits=8 accepts 127 and -128" 0
printf 'var int a;\na = 128;\n' >"$W/i8big.code"
run -C int.bits=8 --stop-after=sema i8big.code; expect "int.bits=8 rejects 128" 1 "does not fit in an 8-bit int (int.bits = 8, maximum 127)"
run --stop-after=sema i8big.code;      expect "128 fits the default int" 0
printf 'var int a;\na = -129;\n' >"$W/i8small.code"
run -C int.bits=8 --stop-after=sema i8small.code; expect "int.bits=8 rejects -129" 1 "minimum -128"
printf 'var int a;\na = 32768;\n' >"$W/i16big.code"
run -C int.bits=16 --stop-after=sema i16big.code; expect "int.bits=16 rejects 32768" 1 "16-bit int"
printf 'var int a;\na = 9223372036854775807;\na = -9223372036854775808;\n' >"$W/i64ok.code"
run -C int.bits=64 --stop-after=sema i64ok.code; expect "int.bits=64 accepts the i64 limits" 0
run --stop-after=sema i64ok.code;      expect "i64 limits rejected with int.bits=32" 1 "32-bit int"
printf 'var int a;\na = 9223372036854775808;\n' >"$W/i64big.code"
run -C int.bits=64 --stop-after=sema i64big.code; expect "int.bits=64 rejects 2^63" 1 "64-bit int"
printf 'var int a;\na = -9223372036854775809;\n' >"$W/i64small.code"
run -C int.bits=64 --stop-after=sema i64small.code; expect "int.bits=64 rejects -2^63-1" 1 "64-bit int"
printf 'var double d;\nd = 1000000000000000000000000000000000000000.0;\n' >"$W/f32big.code"
run --stop-after=sema f32big.code;     expect "1e39 fits a 64-bit double" 0
run -C double.bits=32 --stop-after=sema f32big.code; expect "1e39 is out of range for double.bits=32" 1 "out of range for a 32-bit double"

echo "• QA: large inputs"
python3 -c "open('$W/comments.code','w').write('// c\n'*200000)"
run --stop-after=sema comments.code;   expect "200k comment lines" 0
python3 -c "open('$W/blank.code','w').write('\n'*200000 + 'var int a;\n')"
run --stop-after=lex --dump=tokens blank.code; expect "200k blank lines keep line numbers" 0 $'200001:1\tTOKEN_TYPE_IDENTIFIER\tvar'
python3 -c "open('$W/many.code','w').write('var int a;\n' + 'a = 1;\n'*200000)"
run --stop-after=sema many.code;       expect "200k statements" 0
python3 -c "open('$W/block.code','w').write('{\n' + 'print(1);\n'*100000 + '}\n')"
run --stop-after=sema block.code;      expect "100k statements in one block" 0

echo "• QA: output paths"
printf '// keep me\n' >"$W/keep.code"
run -o keep.code keep.code;            expect "-o equal to the input is refused" 1 "keep.code"
check "-o equal to the input keeps the source" grep -q "keep me" "$W/keep.code"
printf '// keep me\n' >"$W/keep.code"
run --emit=llvm -o ./keep.code keep.code; expect "--emit=llvm -o input is refused" 1 "keep.code"
check "--emit=llvm -o input keeps the source" grep -q "keep me" "$W/keep.code"
printf '// keep me\n' >"$W/keep.code"
run --stop-after=sema keep.code keep.code; expect "AST JSON path equal to the input is refused" 1 "keep.code"
check "AST JSON path equal to the input keeps the source" grep -q "keep me" "$W/keep.code"
printf '// keep me\n' >"$W/keep.code"
ln -sf keep.code "$W/keep-link.code"
run -o keep-link.code keep.code;       expect "-o through a symlink to the input is refused" 1 "same as the input"
check "symlinked -o keeps the source" grep -q "keep me" "$W/keep.code"
cp "$W/keep.code" "$W/keep.ll"
run --emit=llvm keep.ll;               expect "default .ll output equal to the input is refused" 1 "same as the input file (use -o)"
check "default .ll output keeps the source" grep -q "keep me" "$W/keep.ll"
cp "$W/keep.code" "$W/keep.s"
run --emit=asm keep.s;                 expect "default .s output equal to the input is refused" 1 "same as the input file"
check "default .s output keeps the source" grep -q "keep me" "$W/keep.s"
run --emit=llvm -o out.ll empty.code out.ll; expect "AST JSON path equal to -o is refused" 1 "same as the output file"
run --emit=llvm -o - keep.ll;          expect "-o - never collides with the input" 0 "define i32 @sa_main()"
run --emit=exe -o - empty.code;        expect "-o - with exe" 1 "only allowed with --emit=llvm or asm"
run --emit=asm -o - empty.code;        expect "-o - with asm" 0 "sa_main:"
run --emit=obj empty.code;             expect "default .o name" 0
check "empty.o written" test -s "$W/empty.o"
run --emit=asm empty.code;             expect "default .s name" 0
check "empty.s written" test -s "$W/empty.s"
mkdir -p "$W/sub"
cp "$W/empty.code" "$W/sub/nested.code"
run sub/nested.code;                   expect "input in a subdirectory" 0
check "executable named after the input" test -x "$W/nested" -o -x "$W/sub/nested"
cp "$W/empty.code" "$W/a.b.code"
run a.b.code;                          expect "only the last extension is dropped" 0
check "a.b executable" test -x "$W/a.b"
run -o "with space" empty.code;        expect "-o with a space" 0
check "executable with a space runs" "$W/with space"
run -o /nonexistent/dir/prog empty.code; expect "-o in a missing directory" 1 "linker"
run --emit=llvm -o /nonexistent/dir/prog.ll empty.code; expect "--emit=llvm into a missing directory" 1
run --stop-after=codegen empty.code;   expect "--stop-after=codegen" 0
check "--stop-after=codegen writes no object" test ! -e "$W/empty.o.tmp"
run --stop-after=codegen --emit=llvm empty.code; expect "--emit with stop-after=codegen" 1 "produce no output with --stop-after=codegen"
run --dump=tokens, --stop-after=lex empty.code; expect "trailing comma in --dump is an empty item" 1 "empty item in --dump list"
run --dump=llvm,asm --stop-after=codegen empty.code; expect "llvm and asm dumps together" 0 "define i32 @sa_main()" "sa_main:"
run --dump=asm --emit=obj -o dump.o empty.code; expect "--dump with --emit" 0 "sa_main:"
check "--dump with --emit still writes the object" test -s "$W/dump.o"
run -g --emit=obj -o g.o empty.code;   expect "-g object" 0
check "-g object has DWARF sections" bash -c "readelf -S '$W/g.o' | grep -q debug_info"

echo "• QA: toolchain"
run --runtime=empty.code empty.code;   expect "runtime that is not an archive" 1 "linker"
SA_RUNTIME=/nonexistent/sa.a run empty.code
expect "SA_RUNTIME is honoured" 1 "(from SA_RUNTIME)"
run --linker="clang -fuse-ld=bogus" empty.code; expect "linker arguments are passed to the linker" 1 "failed"
run --linker="  cc   -Wl,-O1  " -o lk.out empty.code; expect "linker command is split into words" 0
check "the linker with arguments produced the executable" test -x "$W/lk.out"
run --linker="cc;touch pwned" empty.code; expect "linker command is not run through a shell" 1 "cannot run linker"
check "no shell injection through --linker" test ! -e "$W/pwned"
run --linker="   " empty.code;            expect "an empty linker command is refused" 1 "linker command is empty"
run -o 'x;touch pwned' empty.code;     expect "-o is not passed through a shell" 0
check "no shell injection through -o" test ! -e "$W/pwned"
(cd "$TMP/work" && TMPDIR=/nonexistent "$COMPILER" empty.code >"$STDOUT" 2>"$TMP/stderr.txt")
code=$?
cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
expect "unusable TMPDIR" 1 "temporary file"

echo "• QA round 3: inputs, write errors, literal limits"
mkdir -p "$W/dir.code"
run dir.code;                          expect "a directory as input is an error" 1 "dir.code"
check "a directory as input produces no executable" test ! -e "$W/dir"
rm -f "$W/dir"

# run_full <args...>: like run, but stdout is /dev/full (write errors)
run_full() {
  (cd "$TMP/work" && "$COMPILER" "$@" >/dev/full 2>"$TMP/stderr.txt")
  code=$?
  cat "$TMP/stderr.txt" >"$OUT"
}
run_full --emit=llvm -o - empty.code;  expect "--emit=llvm -o - reports a stdout write error" 1
run_full --emit=asm -o - empty.code;   expect "--emit=asm -o - reports a stdout write error" 1
run_full --dump=llvm --stop-after=codegen empty.code; expect "--dump=llvm reports a stdout write error" 1
run_full --dump=tokens --stop-after=lex prog.code; expect "--dump=tokens reports a stdout write error" 1
run_full --dump=typed-ast --stop-after=sema prog.code; expect "--dump=typed-ast reports a stdout write error" 1
run_full --print-config;               expect "--print-config reports a stdout write error" 1
run --stop-after=sema prog.code /dev/full; expect "AST JSON write error is reported" 1
run --emit=llvm -o /dev/full empty.code; expect "--emit=llvm into a full device fails" 1 "No space left on device"
run --emit=obj -o /dev/full empty.code;  expect "--emit=obj into a full device fails" 1 "No space left on device"
run --emit=asm -o /dev/full empty.code;  expect "--emit=asm into a full device fails" 1 "No space left on device"
# write errors are CodeGen / Driver diagnostics, never LLVM's fatal error
run --emit=obj -o /dev/full empty.code
check "--emit=obj write error is a CodeGen diagnostic" grep -qF "<SACompiler::CodeGen> Error: cannot write '/dev/full'" "$OUT"
check "--emit=obj write error is not an LLVM fatal error" bash -c "! grep -qF 'LLVM ERROR' '$OUT'"
run_full --emit=llvm -o - empty.code
check "stdout write error names standard output" grep -qF "cannot write to standard output: No space left on device" "$OUT"
check "stdout write error is reported once" test "$(grep -c "cannot write" "$OUT")" = 1
run_full --print-config
check "--print-config write error is a Driver diagnostic" grep -qF "<SACompiler::Driver> Error: cannot write to standard output" "$OUT"
run_full --help;                       expect "--help reports a stdout write error" 1 "standard output"
run_full --dump=ast --stop-after=parse prog.code; expect "--dump=ast reports a stdout write error" 1 "standard output"
run_full --stop-after=sema prog.code;  expect "no stdout output: /dev/full is harmless" 0
run --emit=obj -o - empty.code;        expect "--emit=obj -o - is refused" 1 "only allowed with --emit=llvm or asm"
run --stop-after=sema prog.code /dev/full; expect "AST JSON write error names the file" 1 "cannot write '/dev/full': No space left on device"
# input checks: name the file, refuse directories and standard input
run dir.code;                          expect "a directory as input names the problem" 1 "input file 'dir.code' is a directory"
run -;                                 expect "'-' as input is refused" 1 "standard input ('-') is not supported"
run nowhere/missing.code;              expect "missing input in a missing directory" 1 "cannot open input file 'nowhere/missing.code'"

# literal limits (SEM#018) for every int.bits, at the exact boundaries
lit() { printf 'var int a;\na = %s;\n' "$1" >"$W/lit.code"; }
for spec in "8 127 -128 128 -129" "16 32767 -32768 32768 -32769" \
            "32 2147483647 -2147483648 2147483648 -2147483649" \
            "64 9223372036854775807 -9223372036854775808 9223372036854775808 -9223372036854775809"; do
  read -r bits max min over under <<<"$spec"
  lit "$max";   run -C int.bits=$bits --stop-after=sema lit.code; expect "int.bits=$bits maximum $max accepted" 0
  lit "$min";   run -C int.bits=$bits --stop-after=sema lit.code; expect "int.bits=$bits minimum $min accepted" 0
  lit "$over";  run -C int.bits=$bits --stop-after=sema lit.code; expect "int.bits=$bits $over rejected" 1 "-bit int (int.bits = $bits, maximum $max)"
  lit "$under"; run -C int.bits=$bits --stop-after=sema lit.code; expect "int.bits=$bits $under rejected" 1 "does not fit"
  # QA: the message for a too small literal names the lower bound "minimum"
  run -C int.bits=$bits --stop-after=sema lit.code; expect "int.bits=$bits $under names the minimum" 1 "minimum $min"
done
lit "- 128";    run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 '- 128' with a space is the minimum" 0
lit "1 - 128";  run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 binary minus gives no allowance" 1 "does not fit"
lit "1-128";    run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 '1-128' binary minus gives no allowance" 1 "does not fit"
lit "00000000127"; run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 leading zeros do not count" 0
lit "0128";     run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 0128 is decimal 128" 1 "does not fit"
lit "100 + 100"; run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 checks literals, not constant expressions" 0
printf 'fn int f(int x) { return x; }\nprint(f(200));\n' >"$W/lit.code"
run -C int.bits=8 --stop-after=sema lit.code; expect "int.bits=8 literal in a call argument" 1 "does not fit"
printf 'var double d;\nd = 340282346638528859811704183484516925440.0;\n' >"$W/lit.code"
run -C double.bits=32 --stop-after=sema lit.code; expect "double.bits=32 FLT_MAX accepted" 0
printf 'var double d;\nd = 340282356779733661637539395458142568448.0;\n' >"$W/lit.code"
run -C double.bits=32 --stop-after=sema lit.code; expect "double.bits=32 beyond FLT_MAX rejected" 1 "out of range for a 32-bit double"
run -C double.bits=64 --stop-after=sema lit.code; expect "double.bits=64 accepts what float cannot" 0

# configuration corner cases
printf 'int.bits=8\n\xef\xbb\xbfdouble.bits=32\n' >"$W/bom2.cfg"
run --config bom2.cfg --print-config;  expect "a BOM after the first line is not skipped" 1 "bom2.cfg:2: unknown key"
printf 'int.bits = 8 ; comment\n' >"$W/semi.cfg"
run --config semi.cfg --print-config;  expect "';' does not start a comment" 1 "invalid value '8 ; comment'"
printf '[section]\nint.bits = 8\n' >"$W/ini.cfg"
run --config ini.cfg --print-config;   expect "INI sections are rejected" 1 "ini.cfg:1: expected 'key = value'"
run -C ' int.bits = 8 ' --print-config; expect "-C trims spaces around key and value" 0 "int.bits = 8"
run -C int.bits=64 -C int.bits=8 --print-config; expect "the last -C wins" 0 "int.bits = 8"
run --config good.cfg -C help;         expect "-C help wins over everything" 0 "int.bits"
args=(); for _ in $(seq 65); do args+=(-C int.bits=8); done
run "${args[@]}" --print-config;       expect "more than 64 -C settings" 1 "too many -C settings"
args=(); for _ in $(seq 17); do args+=(--config good.cfg); done
run "${args[@]}" --print-config;       expect "more than 16 --config files" 1 "too many --config files"

# output naming
cp "$W/empty.code" "$W/.code"
run --emit=llvm .code;                 expect "dot file input keeps its name" 0
check "'.code' gives '.code.ll'" test -s "$W/.code.ll"
run -- empty.code;                     expect "'--' ends the options" 0
check "'--' then the input links empty" test -x "$W/empty"

echo "• QA round 4: outputs that name other inputs, nesting depth, float rounding"
# An output that names the --config file or the runtime library destroys it:
# both are inputs of the compilation, like the source file that is refused.
printf 'opt.level = 1\n' >"$W/keep.cfg"
cp "$W/keep.cfg" "$W/keep.cfg.orig"
run --config keep.cfg -o keep.cfg empty.code
expect "-o naming the --config file is refused" 1 "is the same as"
check "the --config file is left intact" cmp -s "$W/keep.cfg" "$W/keep.cfg.orig"
RT_LIB="$(dirname "$COMPILER")/libsa_rt.a"
if [[ ! -f "$RT_LIB" ]]; then RT_LIB="$ROOT/bin/libsa_rt.a"; fi
cp "$RT_LIB" "$W/myrt.a"
run --runtime=myrt.a -o myrt.a empty.code
expect "-o naming the runtime library is refused by the driver" 1 "<SACompiler::Driver> Error"
check "the runtime library is not deleted by the failed link" test -s "$W/myrt.a"
run --emit=llvm -o out4.ll -- empty.code out4.ll
expect "AST JSON path equal to -o after '--' is refused" 1 "is the same as the output file"

# Deeply nested source must give a diagnostic, never a crash (stack overflow)
python3 -c "open('$W/deep_parens.code','w').write('print(' + '(' * 200000 + '1' + ')' * 200000 + ');\n')"
run --stop-after=sema deep_parens.code
expect "200000 nested parentheses do not crash the compiler" 1 "Error"
python3 -c "open('$W/deep_blocks.code','w').write('{' * 200000 + '}' * 200000 + '\n')"
run --stop-after=sema deep_blocks.code
expect "200000 nested blocks do not crash the compiler" 1 "Error"
python3 -c "open('$W/deep_unary.code','w').write('print(' + '-' * 200000 + '1);\n')"
run --stop-after=sema deep_unary.code
expect "200000 unary minus do not crash the compiler" 1 "Error"
python3 -c "open('$W/nest_ok.code','w').write('print(' + '(' * 2000 + '1' + ')' * 2000 + ');\n' + '{' * 2000 + '}' * 2000 + '\n')"
run --stop-after=sema nest_ok.code
expect "2000 nested parentheses and blocks are fine" 0

# double.bits = 32: a decimal below FLT_MAX + half an ulp rounds to FLT_MAX in
# C (strtof, clang's 'f' suffix); going through double first rounds it up to
# exactly the halfway point and then to infinity (double rounding).
printf 'var double d;\nd = 340282356779733661637539395458142568447.0;\n' >"$W/lit.code"
run -C double.bits=32 --stop-after=sema lit.code
expect "double.bits=32 rounds like strtof just below the overflow threshold" 0

# configuration file with only a BOM, CRLF comment and trailing spaces
printf '\xef\xbb\xbf# only a comment\r\n   \r\n' >"$W/bomonly.cfg"
run --config bomonly.cfg --print-config; expect "BOM + comment + blank CRLF lines are an empty config" 0 "int.bits = 32"
printf 'int.bits = 16\nint.bits = 8\n' >"$W/dupkey.cfg"
run --config dupkey.cfg --print-config;  expect "a repeated key in a file: the last line wins" 0 "int.bits = 8"
run -C int.bits=32=1 --print-config;    expect "'=' inside the value is rejected" 1 "invalid value '32=1'"
run -C opt.level=-0 --print-config;     expect "opt.level=-0 is rejected" 1 "invalid value '-0'"

# every --emit with every opt.level and -g produces its artefact
for lvl in 0 1 2 3; do
  for kind in llvm asm obj exe; do
    rm -f "$W/m4.out"
    run --emit=$kind -C opt.level=$lvl -g -o m4.out empty.code
    expect "--emit=$kind opt.level=$lvl -g" 0
    check "--emit=$kind opt.level=$lvl -g wrote m4.out" test -s "$W/m4.out"
  done
done
run --emit=llvm -C opt.level=3 -g -o - empty.code
expect "-g at opt.level=3 marks the unit optimized" 0 "isOptimized: true" "DICompileUnit"
run --emit=llvm -C opt.level=0 -g -o - empty.code
expect "-g at opt.level=0 marks the unit not optimized" 0 "isOptimized: false"

echo "• QA round 4: execution test runner (utils/tests/run_exec.sh)"
# The runner itself: directives it must not ignore
R="$W/runner"
mkdir -p "$R/empty"
runner() { # <files...>: runs the execution runner, sets $code and $OUT
  SACOMPILER="$COMPILER" bash "$ROOT/utils/tests/run_exec.sh" "$@" >"$OUT" 2>&1
  code=$?
}
printf '// expect-compile-error: Semantic\n// expect-compile-error: this text is not printed\nvar int a;\na = "x";\n' >"$R/two_errors.code"
runner "$R/two_errors.code"
expect "runner: every expect-compile-error line must match" 1 "not found (in order): this text is not printed"
printf '// expect-compile-error: Semantic\n// expect-compile-error: Position\nvar int a;\na = "x";\n' >"$R/two_errors_ok.code"
runner "$R/two_errors_ok.code"
expect "runner: two matching expect-compile-error lines pass" 0 "1 execution cases passed"
printf '// compile-flags: --stop-after=sema\n' >"$R/stop_after.code"
runner "$R/stop_after.code"
expect "runner: --stop-after in compile-flags of a run case is diagnosed" 1 "may not contain '--stop-after=sema'"
printf '// compile-flags: --emit llvm\n' >"$R/emit.code"
runner "$R/emit.code"
expect "runner: --emit in compile-flags of a run case is diagnosed" 1 "may not contain '--emit'"
printf '// expect-ouput: 1\n' >"$R/typo.code"
runner "$R/typo.code"
expect "runner: a misspelled directive is diagnosed" 1 "unknown directive(s): expect-ouput"
printf 'opt.level = 2\n' >"$R/my config.cfg"
printf '// compile-flags: --config "%s" -C int.bits=16\n' "$R/my config.cfg" >"$R/quoted.code"
runner "$R/quoted.code"
expect "runner: a quoted compile-flags value with spaces is one argument" 0 "1 execution cases passed"
printf "// compile-flags: --config 'unterminated\n" >"$R/badquote.code"
runner "$R/badquote.code"
expect "runner: an unterminated quote in compile-flags is diagnosed" 1 "compile-flags: No closing quotation"
SA_RUN_DIR="$R/empty" runner
expect "runner: no case found fails the suite" 1 "no execution case found"
runner "$R/does_not_exist.code"
expect "runner: a missing case file fails" 1 "no such case file"
# LF2 file directives: paths relative to the case file, checked before compiling
printf 'write("ab");\n' >"$R/prog.src"
printf 'ab' >"$R/ab.out"
printf '5\n' >"$R/five.in"
printf '// source: prog.src\n// expect-output-file: ab.out\n' >"$R/files_ok.code"
runner "$R/files_ok.code"
expect "runner: source and expect-output-file relative to the case pass" 0 "1 execution cases passed"
printf 'ab\n' >"$R/ab_nl.out"
printf '// source: prog.src\n// expect-output-file: ab_nl.out\n' >"$R/files_nl.code"
runner "$R/files_nl.code"
expect "runner: expect-output-file compares the final newline too" 1 "differs from the expect-output-file bytes"
printf '// stdin-file: five.in\n// expect-output: 5\nprint(read_int());\n' >"$R/stdin_ok.code"
runner "$R/stdin_ok.code"
expect "runner: stdin-file feeds the program" 0 "1 execution cases passed"
for directive in stdin-file expect-output-file source; do
  printf '// %s: missing.file\nprint(1);\n' "$directive" >"$R/missing_$directive.code"
  runner "$R/missing_$directive.code"
  expect "runner: a missing $directive path fails" 1 "$directive: no such readable file '$R/missing.file'"
  printf '// %s:\nprint(1);\n' "$directive" >"$R/empty_$directive.code"
  runner "$R/empty_$directive.code"
  expect "runner: an empty $directive path fails" 1 "$directive: missing path"
  printf '// %s: .\nprint(1);\n' "$directive" >"$R/dir_$directive.code"
  runner "$R/dir_$directive.code"
  expect "runner: a $directive naming a directory fails" 1 "$directive: no such readable file"
  printf '// %s: five.in\n// %s: five.in\nprint(1);\n' "$directive" "$directive" >"$R/twice_$directive.code"
  runner "$R/twice_$directive.code"
  expect "runner: a second $directive fails" 1 "more than one $directive directive"
done
printf '//stdin-file: five.in\nprint(1);\n' >"$R/malformed_stdin.code"
runner "$R/malformed_stdin.code"
expect "runner: a malformed stdin-file directive fails" 1 "malformed directive"
printf '// expect-output-file: ab.out\n// expect-output: ab\nwrite("ab");\n' >"$R/both_outputs.code"
runner "$R/both_outputs.code"
expect "runner: expect-output-file with expect-output fails" 1 "cannot be combined with expect-output"

# -o naming the --config file is refused before anything is written, also for
# --emit kinds that are not executables
run --config keep.cfg --emit=llvm -o keep.cfg empty.code
expect "--emit=llvm -o naming the --config file is refused" 1 "is the same as the --config file"
check "the --config file is still intact" cmp -s "$W/keep.cfg" "$W/keep.cfg.orig"
run --config keep.cfg --stop-after=sema empty.code keep.cfg
expect "an AST JSON path naming the --config file is refused" 1 "is the same as the --config file"
check "the --config file survives the AST JSON check" cmp -s "$W/keep.cfg" "$W/keep.cfg.orig"
# the runtime library found next to the compiler is protected as well
run -o "$RT_LIB" empty.code
expect "-o naming the default runtime library is refused" 1 "is the same as the runtime library"
check "the default runtime library is intact" test -s "$RT_LIB"

# Nesting limit (PARSER_MAX_DEPTH = 100000 open recursive rules, the
# top-level statement and the outermost factor included): the deepest
# accepted input works, one more level is an error
python3 -c "open('$W/depth_max.code','w').write('print(' + '(' * 99998 + '1' + ')' * 99998 + ');\n')"
run --stop-after=sema depth_max.code depth_max.json
expect "99998 nested parentheses in a print are accepted (and written as JSON)" 0
python3 -c "open('$W/depth_over.code','w').write('print(' + '(' * 99999 + '1' + ')' * 99999 + ');\n')"
run --stop-after=sema depth_over.code
expect "99999 nested parentheses exceed the nesting limit" 1 "Nesting is too deep (more than 100000 levels" "Line 1"
python3 -c "open('$W/blocks_max.code','w').write('{' * 99998 + 'print(1);' + '}' * 99998 + '\n')"
run --stop-after=sema blocks_max.code
expect "99998 nested blocks around a print are accepted" 0
python3 -c "open('$W/blocks_over.code','w').write('{' * 99999 + 'print(1);' + '}' * 99999 + '\n')"
run --stop-after=sema blocks_over.code
expect "99999 nested blocks exceed the nesting limit" 1 "Nesting is too deep"
python3 -c "open('$W/sum_max.code','w').write('print(1' + '+1' * 99998 + ');\n')"
run --stop-after=sema sum_max.code
expect "a 99999-term sum is accepted" 0
python3 -c "open('$W/long_sum.code','w').write('print(1' + '+1' * 200000 + ');\n')"
run --stop-after=sema long_sum.code
expect "a 200000-term sum is diagnosed, not a crash" 1 "Nesting is too deep"
python3 -c "open('$W/long_args.code','w').write('fn int f(int a) { return a; }\nprint(f(1' + ',1' * 200000 + '));\n')"
run --stop-after=sema long_args.code
expect "a 200000-argument call is diagnosed, not a crash" 1 "Nesting is too deep"
python3 -c "open('$W/args_10k.code','w').write('fn int f(int a) { return a; }\nprint(f(1' + ',1' * 10000 + '));\n')"
run --stop-after=sema args_10k.code
expect "a 10001-argument call reaches the semantic analysis (old limit: 4000)" 1 "expects 1 argument(s), got 10001"
python3 -c "open('$W/elif_20k.code','w').write('var int x;\n' + 'if (x) {} else ' * 20000 + 'x = 1;\n')"
trun 20 --stop-after=sema elif_20k.code
expect "an else-if chain of 20000 branches is accepted, in linear time" 0
# Without the large-stack thread (pthread_create fails under a low
# 'ulimit -v') the limit is lowered to fit the main thread's stack: an error,
# not a stack overflow. ASan needs far more address space: skipped there.
if [[ "${ASAN:-0}" != "1" ]]; then
  python3 -c "open('$W/par_3990.code','w').write('var int x;\nx = ' + '(' * 3990 + '1' + ')' * 3990 + ';\n')"
  (cd "$TMP/work" && ulimit -v 250000 && ulimit -s 512 && "$COMPILER" --stop-after=sema par_3990.code >"$STDOUT" 2>"$TMP/stderr.txt")
  code=$?
  cat "$STDOUT" "$TMP/stderr.txt" >"$OUT"
  expect "a small main-thread stack lowers the nesting limit instead of crashing" 1 "the limit was lowered to fit a small stack"
fi
python3 -c "open('$W/deep_if.code','w').write('if (1) ' * 3000 + 'print(1);\n')"
run --stop-after=sema deep_if.code
expect "3000 nested ifs without else parse" 0
# A line longer than the old 1024-byte buffer: one line, one token
python3 -c "open('$W/long_line.code','w').write('var int a;\na = 1' + ' + 1' * 2000 + ' $;\n')"
run --stop-after=sema long_line.code
expect "an error on a long line reports that line" 1 "Invalid character" "Line 2, Column 8007"
python3 -c "open('$W/long_ident.code','w').write('var int ' + ' ' * 1015 + 'abcdef;\nabcdef = 1;\n')"
run --stop-after=sema long_ident.code
expect "an identifier across the old 1024-byte boundary is one token" 0


echo "• QA round 5: lines longer than 65535 bytes, NUL bytes, compile timeouts"
# readLine has no length limit since getline, but the lexer column
# (positionCount, tokenStart) is an unsigned short: past 65535 bytes on one
# line it wraps and the lexer loops forever or re-reads the line.
python3 -c "open('$W/line_60k.code','w').write('var int a;\na = 1;' + ' ' * 60000 + 'a = 2;\n')"
trun 10 --stop-after=sema line_60k.code
expect "a 60000-byte line compiles" 0
python3 -c "open('$W/line_70k_ws.code','w').write('var int a;\na = 1;' + ' ' * 70000 + 'a = 2;\n')"
trun 10 --stop-after=sema line_70k_ws.code
expect "a 70000-byte line (blanks between statements) compiles, no hang" 0
python3 -c "open('$W/line_65528.code','w').write('var int a;\na = 1;' + ' ' * 65528 + 'a = 2;\n')"
trun 10 --stop-after=sema line_65528.code
expect "a line just over 65535 bytes is not re-lexed from its start" 0
python3 -c "open('$W/line_trailing.code','w').write('print(1);' + ' ' * 70000 + '\n')"
trun 10 --stop-after=sema line_trailing.code
expect "70000 trailing blanks on a line compile, no hang" 0
python3 -c "open('$W/line_block_comment.code','w').write('/* ' + 'c' * 70000 + ' */\nprint(1);\n')"
trun 10 --stop-after=sema line_block_comment.code
expect "a 70000-byte block comment on one line compiles, no hang" 0
python3 -c "open('$W/line_far_error.code','w').write('var int a;\n' + ' ' * 70000 + 'a = \$;\n')"
trun 10 --stop-after=sema line_far_error.code
expect "an error at column 70005 reports that column" 1 "Invalid character" "Line 2, Column 70005"
python3 -c "open('$W/line_70k_tokens.code','w').write('var int a;\n' + '{}' * 35000 + '\nprint(1);\n')"
trun 10 --stop-after=lex --dump=tokens line_70k_tokens.code
expect "tokens past column 65535 keep their column" 0 "2:70000	TOKEN_TYPE_RIGHT_BRACE"
python3 -c "open('$W/line_70k_line_comment.code','w').write('// ' + 'c' * 70000 + '\nprint(1);\n')"
trun 10 --stop-after=sema line_70k_line_comment.code
expect "a 70000-byte line comment compiles" 0

# A NUL byte in a config file is an error; in the source the rest of the line
# after it is silently dropped (here an invalid character is never seen)
printf 'var int a;\na = 1;\000 a = $;\n' >"$W/nul_byte.code"
trun 10 --stop-after=sema nul_byte.code
expect "a NUL byte in the source is diagnosed, not a silent truncation" 1 "Line 2"

# CR-only (old Mac) and CRLF line ends count lines like LF
printf 'var int x;\rx = 1;\rx = @;\r' >"$W/cr_only.code"
trun 10 --stop-after=sema cr_only.code
expect "CR-only line ends: an error on the third line reports Line 3" 1 "Line 3, Column 5"
printf 'var int x;\r\nx = 1;\r\nx = @;\r\n' >"$W/crlf.code"
trun 10 --stop-after=sema crlf.code
expect "CRLF line ends: an error on the third line reports Line 3" 1 "Line 3, Column 5"
printf 'var int x;\rx = 1;\rprint(x);\r' >"$W/cr_only_ok.code"
trun 10 --stop-after=sema cr_only_ok.code
expect "a valid program with CR-only line ends compiles" 0
printf '\000print(1);\n' >"$W/nul_first.code"
trun 10 --stop-after=sema nul_first.code
expect "a NUL byte at the start of the first line is diagnosed" 1 "NUL byte" "Line 1, Column 1"

# double.bits = 32: just below FLT_MAX + half an ulp still rounds to FLT_MAX
printf 'var double d;\nd = 340282356779733661637539395458142568447.0;\n' >"$W/flt_max_below_mid.code"
run -C double.bits=32 --stop-after=sema flt_max_below_mid.code
expect "a literal just below FLT_MAX + half an ulp is accepted with double.bits = 32" 0
printf 'var int a;\na = --128;\na = 1 * -128;\na = -0128;\n' >"$W/int8_unary_forms.code"
run -C int.bits=8 --stop-after=sema int8_unary_forms.code
expect "-128 after another operator or with leading zeros is accepted with int.bits = 8" 0

# Informational options run only when every other argument is valid
run --version --bogus; expect "--version with an unknown option fails" 1 "unknown option '--bogus'"
run --help -C int.bits=99; expect "--help with an invalid -C value fails" 1 "int.bits"
run --version -C int.bits=16; expect "--version with valid options prints the version" 0 "SACompiler"
run --dump=tokens,,ast --stop-after=parse empty.code; expect "an empty item in the --dump list is an error" 1 "empty item in --dump list"
run --dump=,tokens --stop-after=lex empty.code; expect "a leading comma in --dump is an error" 1 "empty item in --dump list"
run -o a.out -o b.out empty.code; expect "-o given twice is an error" 1 "-o given more than once"

# The runners have no time limit on compilation: one compiler hang (like the
# long-line bug above) blocks make test and CI until the job is killed
printf '#!/bin/sh\nsleep 60\n' >"$W/hanging_compiler.sh"
chmod +x "$W/hanging_compiler.sh"
printf '// expect-output: 1\nprint(1);\n' >"$R/hang.code"
SACOMPILER="$W/hanging_compiler.sh" SA_COMPILE_TIMEOUT=3 timeout 20 bash "$ROOT/utils/tests/run_exec.sh" "$R/hang.code" >"$OUT" 2>&1
code=$?
expect "runner: a hanging compilation fails the case instead of hanging the suite" 1 "timed out"


echo "• QA round 6: AST JSON vs runtime, endless lines, temporary files, paths"
# The AST JSON file is written before linking: naming the runtime library
# overwrites it (docs/codegen.md promises every output naming an input is
# refused before anything is written)
cp "$RT_LIB" "$W/rt6.a"
cp "$RT_LIB" "$W/rt6.a.orig"
run --runtime=rt6.a empty.code rt6.a
expect "AST JSON naming the --runtime library is refused" 1 "is the same as the runtime library"
check "the --runtime library is not overwritten by the AST JSON" cmp -s "$W/rt6.a" "$W/rt6.a.orig"
cp "$RT_LIB" "$W/rt6env.a"
(cd "$W" && SA_RUNTIME=rt6env.a sa_compile "$COMPILER" empty.code ./rt6env.a >"$OUT" 2>&1)
code=$?
expect "AST JSON naming the \$SA_RUNTIME library is refused" 1 "is the same as the runtime library"
check "the \$SA_RUNTIME library is not overwritten by the AST JSON" cmp -s "$W/rt6env.a" "$W/rt6.a.orig"
run --emit=llvm --runtime=rt6.a -o rt6.ll empty.code rt6.json
expect "--emit=llvm does not use the runtime library: no conflict" 0

# A source without a line end is read whole before the NUL check: /dev/zero
# grows memory without bound (about 100 MiB/s) instead of failing at 1:1
if [[ "${ASAN:-0}" != "1" ]]; then
  trun 3 --stop-after=lex /dev/zero
  expect "a NUL byte stream (/dev/zero) fails fast with 'NUL byte in source'" 1 "NUL byte in source" "Line 1, Column 1"
fi

# Unterminated string: reported at the opening quote (docs/codegen.md: the
# column is the start of the offending token), whatever the line end style
printf 'print("ab\ncd");\n' >"$W/unterm_lf.code"
printf 'print("ab\r\ncd");\n' >"$W/unterm_crlf.code"
printf 'print("ab\rcd");\n' >"$W/unterm_cr.code"
run --stop-after=lex unterm_lf.code;   expect "unterminated string, LF: column of the opening quote" 1 "Unterminated string" "Line 1, Column 7"
run --stop-after=lex unterm_crlf.code; expect "unterminated string, CRLF: same column as LF" 1 "Unterminated string" "Line 1, Column 7"
run --stop-after=lex unterm_cr.code;   expect "unterminated string, CR-only: same column as LF" 1 "Unterminated string" "Line 1, Column 7"

# Temporary object file: a missing TMPDIR is a clear error for executables,
# unused for --emit=obj, and the object is removed when the link fails
(cd "$W" && TMPDIR=/nonexistent/qa6 sa_compile "$COMPILER" empty.code >"$OUT" 2>&1)
code=$?
expect "missing TMPDIR is a driver error" 1 "cannot create a temporary file in '/nonexistent/qa6'"
(cd "$W" && TMPDIR=/nonexistent/qa6 sa_compile "$COMPILER" --emit=obj -o qa6.o empty.code >"$OUT" 2>&1)
code=$?
expect "--emit=obj needs no temporary file" 0
mkdir -p "$W/qa6tmp"
(cd "$W" && TMPDIR="$W/qa6tmp" sa_compile "$COMPILER" --linker=false empty.code >"$OUT" 2>&1)
code=$?
expect "failing linker with a private TMPDIR" 1 "linker 'false' failed"
check "the temporary object is removed after a failed link" test -z "$(ls -A "$W/qa6tmp")"
mkdir -p "$W/outdir6"
run -o outdir6 empty.code;             expect "-o naming a directory fails" 1 "linker"

# Paths: spaces, non-ASCII bytes, a leading '-' (after '--')
cp "$W/empty.code" "$W/my prog ç.code"
run "my prog ç.code";                  expect "input with spaces and UTF-8" 0
check "default output keeps spaces and UTF-8" test -x "$W/my prog ç"
cp "$W/empty.code" "$W/-dash6.code"
run -- -dash6.code;                    expect "input starting with '-' after '--'" 0
check "default output starting with '-' is linked" test -x "$W/-dash6"
run -C int.bits=8 -o 'out $(id) 6' empty.code; expect "-o with shell metacharacters is not expanded" 0
check "-o with shell metacharacters names the file literally" test -x "$W/out \$(id) 6"

# Unterminated block comment: reported where the comment opens, with that
# line as the excerpt (it used to be an empty line at the end-of-file position)
printf 'var int a;\n/* x\nabc\ndef\n' >"$W/qa6_open_comment.code"
run --stop-after=lex qa6_open_comment.code
expect "unterminated block comment shows the opening line in the excerpt" 1 "Unterminated block comment" "Line 2, Column 1" "/* x"
printf 'var int a; /* x */ var int b; /* y\n\nabc\n' >"$W/qa6_open_comment2.code"
run --stop-after=lex qa6_open_comment2.code
expect "unterminated block comment: the last opener on the line" 1 "Unterminated block comment" "Line 1, Column 31"

# Config value followed by a comment without a space
printf 'int.bits = 16# narrow\nopt.level=2#x\n' >"$W/qa6_tightcomment.cfg"
run --config qa6_tightcomment.cfg --print-config
expect "comment right after the value" 0 "int.bits = 16" "opt.level = 2"

# UTF-8 byte order marks, control bytes in diagnostics, CR-only config files
printf '\xef\xbb\xbf// x\nvar int a;\n' >"$W/qa6_bom.code"
run --stop-after=sema qa6_bom.code;   expect "a source file may start with a UTF-8 BOM" 0
printf '\xef\xbb\xbfvar int @;\n' >"$W/qa6_bom_col.code"
run --stop-after=lex qa6_bom_col.code; expect "the BOM is not a column" 1 "Invalid character '@'" "Line 1, Column 9"
printf '\xef\xbb\xbf' >"$W/qa6_bom_only.code"
run --stop-after=sema qa6_bom_only.code; expect "a source file holding only a BOM is empty" 0
printf 'var int a;\xef\n' >"$W/qa6_lone_byte.code"
run --stop-after=lex qa6_lone_byte.code
expect "an invalid non-ASCII byte is shown as \\xHH" 1 "Invalid character '\\xEF'" "Line 1, Column 11"
printf 'var int a;\x01\n' >"$W/qa6_ctrl_byte.code"
run --stop-after=lex qa6_ctrl_byte.code
expect "an invalid control byte is shown as \\xHH" 1 "Invalid character '\\x01'"
printf 'int.bits = 16\ropt.level = 2\r' >"$W/qa6_cr.cfg"
run --config qa6_cr.cfg --print-config
expect "a config file with CR-only line ends has one setting per line" 0 "int.bits = 16" "opt.level = 2"
printf 'int.bits = 1\0336\n' >"$W/qa6_esc.cfg"
run --config qa6_esc.cfg --print-config
expect "a control byte in a config value is shown as \\xHH" 1 "invalid value '1\\x1B6' for 'int.bits'"
check "no raw control byte in the config diagnostic" bash -c "! grep -q \$'\\x1b6' '$OUT'"
run -C $'int.bits=1\t6'
expect "a tab inside an inline value is shown as \\x09" 1 "invalid value '1\\x096'"
if [[ "${ASAN:-0}" != "1" ]]; then
  trun 3 --config /dev/zero --print-config
  expect "a NUL byte stream as --config fails fast" 1 "NUL byte in config file"
fi

echo "• QA round 7"
# Runner: malformed directive-like comments must fail the case, not be
# silently ignored (an ignored expect-output means "expect empty stdout", so a
# program that prints nothing passes a case that wanted output)
printf '//expect-output: hello\n' >"$R/qa7_nospace.code"
runner "$R/qa7_nospace.code"
expect "runner: '//expect-output:' without a space is diagnosed" 1
printf '// expect_output: hello\n' >"$R/qa7_underscore.code"
runner "$R/qa7_underscore.code"
expect "runner: '// expect_output:' (underscore) is diagnosed" 1
printf '// Expect-Output: hello\n' >"$R/qa7_upper.code"
runner "$R/qa7_upper.code"
expect "runner: '// Expect-Output:' (upper case) is diagnosed" 1
printf '// expect-output : hello\n' >"$R/qa7_spacecolon.code"
runner "$R/qa7_spacecolon.code"
expect "runner: '// expect-output :' (space before colon) is diagnosed" 1
printf '// expect-exit: 3\n// expect-exit: 0\n' >"$R/qa7_twoexit.code"
runner "$R/qa7_twoexit.code"
expect "runner: two expect-exit lines do not pass silently" 1

# Literals: a double literal that underflows to zero is finite, so accepted
printf 'var double d;\nd = 0.%s1;\n' "$(printf '0%.0s' $(seq 60))" >"$W/qa7_underflow.code"
run --stop-after=sema -C double.bits=32 qa7_underflow.code
expect "a float32 literal that underflows to 0 is accepted (finite)" 0

# Write errors on every stdout producer and on the AST JSON file
for spec in "tokens lex" "ast parse" "typed-ast sema" "llvm codegen" "asm codegen"; do
  set -- $spec
  (cd "$TMP/work" && "$COMPILER" --dump="$1" --stop-after="$2" empty.code >/dev/full 2>"$OUT")
  code=$?
  expect "--dump=$1 to a full device fails" 1 "cannot write to standard output"
done
run --stop-after=sema empty.code /dev/full
expect "an AST JSON file on a full device fails" 1 "cannot write '/dev/full'"

# Output and runtime checks through a symlinked directory and a hard link
cp "$ROOT/bin/libsa_rt.a" "$W/qa7_rt.a"
ln -f "$W/qa7_rt.a" "$W/qa7_rt_hard.a"
run --runtime=qa7_rt.a -o qa7_rt_hard.a empty.code
expect "-o naming a hard link of the runtime is refused" 1 "is the same as the runtime library"
mkdir -p "$W/qa7_dir"
ln -sfn "$W/qa7_dir" "$W/qa7_dirlink"
cp "$W/qa7_rt.a" "$W/qa7_dir/rt.a"
run --runtime=qa7_dir/rt.a -o qa7_dirlink/rt.a empty.code
expect "-o naming the runtime through a symlinked directory is refused" 1 "is the same as the runtime library"
check "the runtime survives" cmp -s "$W/qa7_dir/rt.a" "$W/qa7_rt.a"
run --runtime=qa7_rt.a -o qa7_out empty.code qa7_rt_hard.a
expect "an AST JSON path naming a hard link of the runtime is refused (executable build)" 1 "is the same as the runtime library"

# Default output names of unusual inputs
printf '' >"$W/.code"
run --emit=llvm .code
expect "an input named '.code' compiles" 0
check "'.code' gives '.code.ll'" test -s "$W/.code.ll"

echo "• CG1: int expressions and print"
# Generated code calls only runtime symbols (sa_*), never libc
printf 'print(1 + 2);\nprint(7 / 0);\nprint(3 %% 2 < 1);\nprint(-(!0));\n' >"$W/cg1_all.code"
run --stop-after=codegen --dump=llvm cg1_all.code
expect "CG1 program lowers" 0 "define i32 @sa_main()"
check "every declared function is a runtime symbol (sa_*)" \
  bash -c "grep '^declare' '$STDOUT' | grep -qv '@sa_' && exit 1; grep -q '^declare' '$STDOUT'"
for opt in 1 3; do
  run --stop-after=codegen --dump=llvm -C opt.level=$opt cg1_all.code
  expect "CG1 program at opt.level=$opt" 0 "@sa_panic"
  check "only runtime symbols at opt.level=$opt" bash -c "! grep '^declare' '$STDOUT' | grep -v '@sa_'"
done

# A constant divisor other than 0 and -1 needs no guard and no panic
printf 'print(7 / 2);\nprint(-7 %% 3);\n' >"$W/cg1_constdiv.code"
run --stop-after=codegen --dump=llvm cg1_constdiv.code
expect "constant divisor lowers" 0 "call void @sa_print_int(i64 3)" "call void @sa_print_int(i64 -1)"
check "no panic call for a constant non-zero divisor" bash -c "! grep -q sa_panic '$STDOUT'"

# checks.div_zero=false: no panic is emitted at all
printf 'print(7 / 0);\n' >"$W/cg1_unchecked.code"
run --stop-after=codegen --dump=llvm -C checks.div_zero=false cg1_unchecked.code
expect "checks.div_zero=false lowers a division by zero" 0 "define i32 @sa_main()"
check "checks.div_zero=false emits no sa_panic" bash -c "! grep -q sa_panic '$STDOUT'"
run --stop-after=codegen --dump=llvm -C checks.div_zero=true cg1_unchecked.code
expect "checks.div_zero=true emits the panic" 0 "call void @sa_panic("

# int.bits changes the IR type; the runtime always receives i64
for bits in 8 16 64; do
  printf 'print(3 / (1 + 1));\n' >"$W/cg1_bits.code"
  run --emit=llvm -o - -C int.bits=$bits -C opt.level=0 cg1_bits.code
  expect "int.bits=$bits lowers" 0 "declare void @sa_print_int(i64)"
done

# -g: every lowered instruction has a debug location (the verifier at O2
# would reject calls without one inside a function with a subprogram)
printf 'print(1);\nprint(2 / 1);\nprint(3 / 0);\n' >"$W/cg1_g.code"
run --stop-after=codegen --dump=llvm -g cg1_g.code
expect "-g lowers" 0 "!DILocation(line: 3, column: 1"
check "every call carries !dbg" bash -c "! grep -E '^  (call|br|unreachable)' '$STDOUT' | grep -v '!dbg'"

# The executable and --dump=asm agree on the program
run -o cg1_exe cg1_all.code --dump=asm
expect "--dump=asm with an executable build" 0 "sa_main"
(cd "$W" && ./cg1_exe >"$TMP/prog_out.txt" 2>"$TMP/prog_err.txt")
check "the program prints 3 then panics with 101" test "$?" = 101
check "stdout before the panic is flushed" grep -qx 3 "$TMP/prog_out.txt"
check "the panic names file and line" grep -qF "cg1_all.code:2: panic: division by zero" "$TMP/prog_err.txt"

# The deepest accepted nesting goes through code generation too (the
# lowering recursion is bounded by the parser's nesting limit)
python3 -c "open('$W/cg1_deep.code','w').write('print(' + '(' * 99998 + '1' + ')' * 99998 + ');\n')"
run -o cg1_deep cg1_deep.code
expect "99998 nested parentheses compile to an executable" 0
check "and the program prints 1" bash -c "[[ \"\$('$W/cg1_deep')\" == 1 ]]"
python3 -c "open('$W/cg1_deep_unary.code','w').write('print(' + '-' * 99998 + '7);\n')"
run -o cg1_deep_unary cg1_deep_unary.code
expect "99998 nested unary minus compile to an executable" 0
check "and the program prints 7" bash -c "[[ \"\$('$W/cg1_deep_unary')\" == 7 ]]"
python3 -c "open('$W/cg1_deep_div.code','w').write('print(' + '(' * 99990 + '1 / 0' + ')' * 99990 + ');\n')"
run -o cg1_deep_div -C opt.level=2 cg1_deep_div.code
expect "a division by zero 99990 parentheses deep compiles at O2" 0
(cd "$W" && ./cg1_deep_div >/dev/null 2>"$TMP/prog_err.txt")
check "and panics" test "$?" = 101

# A long program: 20000 statements
python3 -c "open('$W/cg1_long.code','w').write(''.join('print(%d %% 7);\n' % i for i in range(20000)))"
run -o cg1_long cg1_long.code
expect "20000 print statements compile" 0
check "and print 20000 lines" bash -c "[[ \$('$W/cg1_long' | wc -l) == 20000 ]]"

# QA round 8: CG1 edge cases
# A file name with printf conversions is printed verbatim in the panic message
printf 'print(1);\nprint(1 / 0);\n' >"$W/qa8 %s%n%d.code"
run -o qa8_fmt "qa8 %s%n%d.code"
expect "qa8: file name with %s%n%d compiles" 0
(cd "$W" && ./qa8_fmt >/dev/null 2>"$TMP/prog_err.txt")
check "qa8: and panics with 101" test "$?" = 101
check "qa8: the panic names the file verbatim" grep -qF "qa8 %s%n%d.code:2: panic: division by zero" "$TMP/prog_err.txt"

# --emit=obj / asm / llvm, linked by hand with the runtime, behave like --emit=exe
printf 'print(-7 / 2);\nprint(-7 %% 2);\nprint((1 < 2) + !0);\n' >"$W/qa8_emit.code"
run -C int.bits=16 -o qa8_emit_exe qa8_emit.code
expect "qa8: reference executable" 0
(cd "$W" && ./qa8_emit_exe >"$TMP/qa8_ref.txt")
for kind in obj asm llvm; do
  ext="$kind"; [[ $kind == asm ]] && ext=s; [[ $kind == llvm ]] && ext=ll
  run -C int.bits=16 --emit=$kind -o "qa8_emit.$ext" qa8_emit.code
  expect "qa8: --emit=$kind" 0
  (cd "$W" && clang -w "qa8_emit.$ext" "$ROOT/bin/libsa_rt.a" -lm -o "qa8_emit_$kind" && ./"qa8_emit_$kind" >"$TMP/qa8_$kind.txt")
  check "qa8: --emit=$kind linked by hand prints what the executable prints" cmp -s "$TMP/qa8_ref.txt" "$TMP/qa8_$kind.txt"
done

# -o naming a directory is a link error, not a crash
mkdir -p "$W/qa8_dir"
run -o qa8_dir qa8_emit.code
expect "qa8: -o naming a directory fails cleanly" 1 "Link"

# A program writing to a full device exits non-zero instead of reporting success
run -o qa8_full qa8_emit.code
(cd "$W" && ./qa8_full >/dev/full 2>/dev/null)
check "qa8: stdout on /dev/full makes the program fail" test "$?" != 0

# CG2: variables and doubles
echo "• CG2: variables, blocks, doubles"
# 99997 nested blocks (the parser limit with an assignment inside), each with
# its own local, compile to an executable and run: the block lowering stays
# within the stack budget. The sanitizer compiler takes about a minute on the
# full depth, so ASAN=1 uses 20000 blocks (still deep enough for its larger
# frames to matter); the plain build always checks the limit itself.
if [[ "${ASAN:-0}" == "1" ]]; then CG2_DEPTH=20000; else CG2_DEPTH=99997; fi
python3 -c "
n = $CG2_DEPTH
open('$W/cg2_blocks_max.code', 'w').write('var int g;\ng = 1;\n' + ''.join('{var int v%d;' % i for i in range(n)) + 'v%d = g + 41;print(v%d);' % (n - 1, n - 1) + '}' * n + '\n')
"
trun 300 -o cg2_blocks_max cg2_blocks_max.code
expect "cg2: $CG2_DEPTH nested blocks with a local each compile" 0
check "cg2: and the executable prints 42" test "$( (cd "$W" && ./cg2_blocks_max) 2>&1)" = 42

# Many globals and many sibling locals with one name: the scope table grows
python3 -c "
n = 30000
src = ''.join('var int g%d;\n' % i for i in range(n))
src += ''.join('g%d = %d;\n' % (i, i) for i in range(0, n, 997))
src += 'print(g29910 + g997);\n'
src += ''.join('{ var double t; t = %d.5; }\n' % i for i in range(2000))
src += '{ var double t; print(t); }\n'
open('$W/cg2_many_vars.code', 'w').write(src)
"
trun 300 -o cg2_many_vars cg2_many_vars.code
expect "cg2: 30000 globals and 2000 sibling locals compile" 0
check "cg2: and every variable has its own storage" test "$( (cd "$W" && ./cg2_many_vars) 2>&1 | tr '\n' ' ')" = "30907 0.0 "

# mem2reg (opt.level >= 1) promotes the locals: no alloca is left
printf 'var int g;\ng = 3;\n{\n  var int a;\n  var double d;\n  a = g * 2;\n  d = a;\n  print(d);\n}\n' >"$W/cg2_mem2reg.code"
run -C opt.level=1 --emit=llvm -o - cg2_mem2reg.code
expect "cg2: --emit=llvm at opt.level=1" 0 "sa_print_double"
check "cg2: mem2reg removes every alloca at opt.level=1" bash -c "! grep -q alloca '$STDOUT'"
run -C opt.level=0 --emit=llvm -o - cg2_mem2reg.code
expect "cg2: opt.level=0 keeps the allocas" 0 "alloca i32" "alloca double"

# Generated code still only calls sa_* runtime symbols
run --emit=llvm -o - cg2_mem2reg.code
check "cg2: only sa_* functions are declared" bash -c "! grep '^declare' '$STDOUT' | grep -v '@sa_'"

# gdb sees globals and block locals with -g (skipped when gdb is missing)
printf 'var int count;\nvar double ratio;\ncount = 7;\nratio = 0.5;\n{\n  var int inner;\n  inner = count * 2;\n  print(inner);\n}\n' >"$W/cg2_gdb.code"
run -g -o cg2_gdb cg2_gdb.code
expect "cg2: -g executable" 0
if command -v gdb >/dev/null; then
  (cd "$W" && timeout 60 gdb -nx -batch -ex 'break cg2_gdb.code:8' -ex run -ex 'print count' -ex 'print ratio' -ex 'print inner' ./cg2_gdb) >"$OUT" 2>&1
  code=0
  expect "cg2: gdb prints globals and locals" 0 "\$1 = 7" "\$2 = 0.5" "\$3 = 14"
fi

# CG3: control flow
echo "• CG3: if / else"
# Nested ifs at the parser limit, each with an else (dangling else: every
# else pairs with the nearest if), compile and run: the if lowering stays
# within the stack budget. Constant conditions keep the semantic analysis
# fast; the branches are still emitted at opt.level = 0. ASAN=1 uses 20000
# levels, like the CG2 block case.
if [[ "${ASAN:-0}" == "1" ]]; then CG3_DEPTH=20000; else CG3_DEPTH=99998; fi
python3 -c "
n = $CG3_DEPTH
open('$W/cg3_ifs_max.code', 'w').write('if (1) ' * n + 'print(42);' + ' else print(0);' * n + '\n')
"
trun 300 -o cg3_ifs_max cg3_ifs_max.code
expect "cg3: $CG3_DEPTH nested if / else compile" 0
check "cg3: and the executable prints 42" test "$( (cd "$W" && ./cg3_ifs_max) 2>&1)" = 42

# A 20000-branch else-if chain is lowered in a loop with one shared if.end;
# the last branch is the one taken
python3 -c "
n = 20000
open('$W/cg3_elif.code', 'w').write('var int x;\nx = %d;\n' % (n - 1) + ' else '.join('if (x == %d) print(%d);' % (i, i) for i in range(n)) + ' else print(-1);\n')
"
trun 120 -o cg3_elif cg3_elif.code
expect "cg3: a 20000-branch else-if chain compiles" 0
check "cg3: and takes its last branch" test "$( (cd "$W" && ./cg3_elif) 2>&1)" = 19999
run --stop-after=codegen --dump=llvm cg3_elif.code
expect "cg3: --dump=llvm of the chain" 0
check "cg3: the chain has one if.end" test "$(grep -c '^if\.end[0-9]*:' "$STDOUT")" = 1
trun 120 -C opt.level=2 -o cg3_elif_o2 cg3_elif.code
expect "cg3: the chain compiles at opt.level=2" 0
check "cg3: and still takes its last branch" test "$( (cd "$W" && ./cg3_elif_o2) 2>&1)" = 19999

# mem2reg turns a variable written in both branches into a phi. The whole
# -O1 pipeline folds this program to a constant (it has no input), so the
# opt.level=0 IR goes through LLVM's own mem2reg pass (skipped without opt)
printf 'var int g;\ng = 2;\n{\n  var int a;\n  if (g > 1) a = 10; else a = 20;\n  print(a);\n}\n' >"$W/cg3_phi.code"
run --emit=llvm -o cg3_phi.ll cg3_phi.code
expect "cg3: --emit=llvm with branches" 0
LLVM_OPT="$("${LLVM_CONFIG:-llvm-config-19}" --bindir 2>/dev/null)/opt"
if [[ -x "$LLVM_OPT" ]]; then
  "$LLVM_OPT" -S -passes=mem2reg "$W/cg3_phi.ll" -o "$W/cg3_phi_m2r.ll" >"$OUT" 2>&1
  code=$?
  expect "cg3: LLVM's mem2reg accepts the IR" 0
  check "cg3: mem2reg leaves no alloca" bash -c "! grep -q alloca '$W/cg3_phi_m2r.ll'"
  check "cg3: the variable becomes a phi of both branches" grep -Eq 'phi i32 \[ 10, %if\.then \], \[ 20, %if\.else \]' "$W/cg3_phi_m2r.ll"
fi

# gdb stops inside a branch and sees a branch local (skipped without gdb)
printf 'var int n;\nn = 4;\nif (n > 3) {\n  var int half;\n  half = n / 2;\n  print(half);\n} else {\n  print(n);\n}\n' >"$W/cg3_gdb.code"
run -g -o cg3_gdb cg3_gdb.code
expect "cg3: -g executable with branches" 0
if command -v gdb >/dev/null; then
  (cd "$W" && timeout 60 gdb -nx -batch -ex 'break cg3_gdb.code:6' -ex run -ex 'print half' -ex 'print n' ./cg3_gdb) >"$OUT" 2>&1
  code=0
  expect "cg3: gdb stops in the then branch and prints its local" 0 "\$1 = 2" "\$2 = 4"
fi

# ---------------------------------------------------------------------------
echo "• CG4: functions, strings"

# utils/examples/example.code compiles to an executable whose output is
# exactly utils/examples/example.expected, at every opt.level and with -g
for flags in "" "-C opt.level=1" "-C opt.level=3 -g" "-g"; do
  # shellcheck disable=SC2086
  run $flags -o cg4_example "$ROOT/utils/examples/example.code"
  expect "cg4: example.code compiles ($flags)" 0
  check "cg4: example.code prints example.expected ($flags)" \
    diff -u "$ROOT/utils/examples/example.expected" <( (cd "$W" && ./cg4_example) 2>&1)
done

# Nested functions are lowered in linear time: capture analysis lists each
# function's free names once, and symbols only name the innermost enclosing
# function. ASAN=1 uses 5000 levels (the semantic analysis is slower there).
if [[ "${ASAN:-0}" == "1" ]]; then CG4_DEPTH=5000; else CG4_DEPTH=20000; fi
python3 -c "
n = $CG4_DEPTH
s = ''.join('fn int f%d(int a) { ' % i for i in range(n)) + 'return a + 1;'
s += ''.join(' } return f%d(a);' % i for i in range(n - 1, 0, -1)) + ' }\n'
s += 'print(f0(7));\n'
open('$W/cg4_nested.code', 'w').write(s)
"
trun 300 -o cg4_nested cg4_nested.code
expect "cg4: $CG4_DEPTH nested functions compile" 0
check "cg4: and the innermost one runs" test "$( (cd "$W" && ./cg4_nested) 2>&1)" = 8
run --stop-after=codegen --dump=llvm cg4_nested.code
check "cg4: nested symbols stay short" grep -q 'define internal i32 @fn.f1.f2(i32 %a)' "$STDOUT"

# Calls nested to the parser's limit (two levels per call) are lowered
# within the stack budget, also under ASan
python3 -c "open('$W/cg4_calls.code','w').write('fn int f(int a) { return a + 1; }\nprint(' + 'f(' * 49999 + '0' + ')' * 49999 + ');\n')"
trun 300 -o cg4_calls cg4_calls.code
expect "cg4: 49999 nested calls compile" 0
check "cg4: and run" test "$( (cd "$W" && ./cg4_calls) 2>&1)" = 49999

# gdb breaks on a function by its source name, sees its arguments, a
# captured variable of the enclosing function, and writes through it
printf 'fn int outer(int a) {\n  var int x;\n  x = 10;\n  fn int inner(int b) {\n    x = x + b;\n    return x + a;\n  }\n  return inner(5);\n}\nprint(outer(1000));\n' >"$W/cg4_gdb.code"
run -g -o cg4_gdb cg4_gdb.code
expect "cg4: -g executable with nested functions" 0
if command -v gdb >/dev/null; then
  (cd "$W" && timeout 60 gdb -nx -batch -ex 'break inner' -ex run -ex 'bt' -ex 'print b' -ex 'print x' -ex 'set var x = 100' -ex 'continue' ./cg4_gdb) >"$OUT" 2>&1
  code=0
  expect "cg4: gdb breaks in inner with its argument and the captured x" 0 \
    "inner (b=5) at cg4_gdb.code:5" "outer (a=1000) at cg4_gdb.code:8" "\$1 = 5" "\$2 = 10" "1105"
fi

# CG5: literals with the same bytes share one constant: 20000 prints of the
# same literal and 2000 distinct ones give 2001 constants plus "" (.str.empty)
python3 -c "
lines = ['print(\"same\");'] * 20000 + ['print(\"v%d\");' % i for i in range(2000)] + ['print(\"\");']
open('$W/cg5_pool.code', 'w').write('\n'.join(lines) + '\n')"
trun 120 --stop-after=codegen --dump=llvm cg5_pool.code
expect "cg5: 22001 string literals compile" 0
check "cg5: one constant per distinct literal" test "$(grep -c '^@\.str' "$STDOUT")" = 2002
check "cg5: the repeated literal is defined once" test "$(grep -c 'c"same\\00"' "$STDOUT")" = 1

# CG5: a program linked with the sanitized runtime (make test-run-sanitized)
# reports the run-time string leaks (C1) without utils/tests/lsan_exec.supp
# and is clean with it, so the execution gate does detect runtime errors
ASAN_RT="$ROOT/bin/asan/runtime/libsa_rt.a"
if [[ -f "$ASAN_RT" ]] && command -v clang >/dev/null; then
  printf 'var string s;\ns = "n=" + 1 + 2.5;\nprint(s + "!");\n' >"$W/cg5_leak.code"
  run --linker='clang -fsanitize=address,undefined' --runtime="$ASAN_RT" -o cg5_leak cg5_leak.code
  expect "cg5: link with the sanitized runtime" 0
  (cd "$W" && ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS=print_suppressions=0 ./cg5_leak) >"$TMP/leak.txt" 2>&1
  check "cg5: unsuppressed run-time strings are reported as leaks" grep -q 'ERROR: LeakSanitizer' "$TMP/leak.txt"
  (cd "$W" && ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS="suppressions=$ROOT/utils/tests/lsan_exec.supp:print_suppressions=0" ./cg5_leak) >"$TMP/leak.txt" 2>&1
  check "cg5: lsan_exec.supp leaves the program clean" bash -c "grep -qx 'n=12.5!' '$TMP/leak.txt' && ! grep -q 'Sanitizer' '$TMP/leak.txt'"
fi

echo "• CG6: execution runner at several optimization levels"
# Every case runs at each level of SA_OPT_LEVELS (default "0 3") and the runs
# must agree. A wrapper compiler that miscompiles at opt.level=3 (it compiles
# a shifted copy of the case, so a panic reports another line) must be caught
# by the cross-level comparison even though both runs match the directives.
REAL_COMPILER="$(cd "$ROOT" && realpath "$COMPILER")"
cat >"$W/o3_shift.sh" <<SH
#!/usr/bin/env bash
args=("\$@")
case " \$* " in
*" opt.level=3 "*)
  src="\${args[\${#args[@]}-1]}"
  { echo; cat "\$src"; } >"$R/shifted.code"
  args[\${#args[@]}-1]="$R/shifted.code"
  ;;
esac
exec "$REAL_COMPILER" "\${args[@]}"
SH
chmod +x "$W/o3_shift.sh"
printf '// expect-output: 1\n// expect-exit: 101\n// expect-stderr: division by zero\nvar int z;\nprint(1);\nprint(1 / z);\n' >"$R/cg6_panic.code"
runner "$R/cg6_panic.code"
expect "cg6: a panicking case passes at opt.level 0 and 3" 0 "at opt.level 0 3" "1 execution cases passed"
SACOMPILER="$W/o3_shift.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_panic.code" >"$OUT" 2>&1
code=$?
expect "cg6: stderr differing between levels fails the case" 1 "stderr at opt.level=3 differs from opt.level=0"
# A wrapper that changes int.bits at opt.level=3 changes stdout: the O3 run
# fails its directives and is named with its level
cat >"$W/o3_bits.sh" <<SH
#!/usr/bin/env bash
case " \$* " in
*" opt.level=3 "*) exec "$REAL_COMPILER" -C int.bits=8 "\$@" ;;
esac
exec "$REAL_COMPILER" "\$@"
SH
chmod +x "$W/o3_bits.sh"
printf '// expect-output: 200\nprint(100 + 100);\n' >"$R/cg6_200.code"
SACOMPILER="$W/o3_bits.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_200.code" >"$OUT" 2>&1
code=$?
expect "cg6: a failing level is named in the report" 1 "cg6_200.code [O3]: stdout differs from the expect-output lines"
# Levels, pinned cases and invalid settings
cat >"$W/o_log.sh" <<SH
#!/usr/bin/env bash
echo "\$*" >>"$R/o_log.txt"
exec "$REAL_COMPILER" "\$@"
SH
chmod +x "$W/o_log.sh"
: >"$R/o_log.txt"
SA_OPT_LEVELS="0 1 2 3" SACOMPILER="$W/o_log.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_200.code" >"$OUT" 2>&1
code=$?
expect "cg6: SA_OPT_LEVELS selects the levels" 0 "at opt.level 0 1 2 3" "1 execution cases passed"
check "cg6: one compilation per level" test "$(grep -c 'opt.level=' "$R/o_log.txt")" = 4
printf '// expect-output: 200\n// compile-flags: -O2\nprint(100 + 100);\n' >"$R/cg6_pinned.code"
: >"$R/o_log.txt"
SACOMPILER="$W/o_log.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_pinned.code" >"$OUT" 2>&1
code=$?
expect "cg6: a case that chooses its level passes" 0 "1 execution cases passed"
check "cg6: a case that chooses its level is compiled once, without a runner level" \
  bash -c "test \$(wc -l <'$R/o_log.txt') = 1 && ! grep -q 'opt.level=' '$R/o_log.txt'"
printf '// expect-output: 200\n// compile-flags: -C opt.level=1\nprint(100 + 100);\n' >"$R/cg6_pinned_c.code"
: >"$R/o_log.txt"
SACOMPILER="$W/o_log.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_pinned_c.code" >"$OUT" 2>&1
code=$?
expect "cg6: a case with -C opt.level passes" 0 "1 execution cases passed"
check "cg6: a case with -C opt.level is compiled once" test "$(wc -l <"$R/o_log.txt")" = 1
# A --config file that sets opt.level chooses the level as well: the case is
# compiled once, with the file's level, and no runner -C opt.level overrides it
printf 'int.bits = 16\nopt.level = 2\n' >"$R/cg6_o2.cfg"
printf '// expect-output: 200\n// compile-flags: --config %s\nprint(100 + 100);\n' "$R/cg6_o2.cfg" >"$R/cg6_pinned_cfg.code"
printf '// expect-output: 200\n// compile-flags: --config=%s\nprint(100 + 100);\n' "$R/cg6_o2.cfg" >"$R/cg6_pinned_cfg_eq.code"
for form in cfg cfg_eq; do
  : >"$R/o_log.txt"
  SACOMPILER="$W/o_log.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_pinned_$form.code" >"$OUT" 2>&1
  code=$?
  expect "cg6: a case whose --config file sets opt.level passes ($form)" 0 "1 execution cases passed"
  check "cg6: a case whose --config file sets opt.level is compiled once, without a runner level ($form)" \
    bash -c "test \$(wc -l <'$R/o_log.txt') = 1 && ! grep -q 'opt.level=' '$R/o_log.txt'"
done
# A --config file without opt.level does not pin the level
printf 'int.bits = 16\n' >"$R/cg6_nolevel.cfg"
printf '// expect-output: 200\n// compile-flags: --config %s\nprint(100 + 100);\n' "$R/cg6_nolevel.cfg" >"$R/cg6_cfg_nolevel.code"
: >"$R/o_log.txt"
SACOMPILER="$W/o_log.sh" bash "$ROOT/utils/tests/run_exec.sh" "$R/cg6_cfg_nolevel.code" >"$OUT" 2>&1
code=$?
expect "cg6: a --config file without opt.level runs at every level" 0 "1 execution cases passed"
check "cg6: a --config file without opt.level is compiled once per level" test "$(grep -c 'opt.level=' "$R/o_log.txt")" = 2
SA_OPT_LEVELS="0 4" runner "$R/cg6_200.code"
expect "cg6: an invalid SA_OPT_LEVELS level is refused" 1 "SA_OPT_LEVELS: invalid level '4'"
SA_OPT_LEVELS=" " runner "$R/cg6_200.code"
expect "cg6: an empty SA_OPT_LEVELS is refused" 1 "SA_OPT_LEVELS is empty"

echo "• CG7: observability, every dump well-formed, DWARF"
# Each dump is checked with a real consumer: JSON parser, llvm-as, llvm-mc and
# llvm-dwarfdump from the LLVM the compiler is built with (required tools)
LLVM_BIN="$("${LLVM_CONFIG:-llvm-config-19}" --bindir 2>/dev/null)"
for tool in llvm-as llvm-mc llvm-dwarfdump; do
  if [[ ! -x "$LLVM_BIN/$tool" ]]; then
    code=127
    : >"$OUT"
    failed "cg7: $tool" "not found in '$LLVM_BIN' (install llvm-19 or set LLVM_CONFIG)"
  fi
done
cat >"$W/cg7.code" <<'EOF'
var int g;
g = 3;
fn int add(int a, int b) {
  return a + b;
}
var string s;
s = "x" + 1;
if (g > 2) {
  var double d;
  d = 1.5;
  print(d);
}
print(add(g, 4));
print(s);
EOF
# json_check <file> <python expression over d>: the file is one JSON document
# and the expression is true (types(d) = set of InferredType / TargetType values)
json_check() {
  python3 -c '
import json, sys
d = json.load(open(sys.argv[1]))
def types(o, acc=None):
    acc = set() if acc is None else acc
    if isinstance(o, dict):
        for k, v in o.items():
            if k in ("InferredType", "TargetType", "ReturnType"):
                acc.add(v)
            types(v, acc)
    elif isinstance(o, list):
        for v in o:
            types(v, acc)
    return acc
def lines(o, acc=None):
    acc = set() if acc is None else acc
    if isinstance(o, dict):
        if "line" in o:
            acc.add(o["line"])
        for v in o.values():
            lines(v, acc)
    return acc
sys.exit(0 if eval(sys.argv[2]) else 1)
' "$1" "$2"
}

# tokens: one "line:column<TAB>TOKEN_TYPE_X<TAB>value" line per token
run --stop-after=lex --dump=tokens cg7.code
expect "cg7: --dump=tokens" 0 "1:1	TOKEN_TYPE_IDENTIFIER	var" "3:1	TOKEN_TYPE_IDENTIFIER	fn"
check "cg7: every token line is line:column TYPE value" bash -c "! grep -vP '^[1-9][0-9]*:[1-9][0-9]*\tTOKEN_TYPE_[A-Z_]+\t' '$STDOUT'"
check "cg7: --dump=tokens prints every statement's semicolon" test "$(grep -c 'TOKEN_TYPE_SEMICOLON' "$STDOUT")" = 10
check "cg7: --stop-after=lex prints only the tokens" bash -c "test -s '$STDOUT' && ! grep -q '^{' '$STDOUT'"

# AST and typed AST: valid JSON; untyped before sema, typed after
run --stop-after=parse --dump=ast cg7.code; expect "cg7: --dump=ast" 0
cp "$STDOUT" "$W/cg7_ast.json"
check "cg7: --dump=ast is valid JSON" json_check "$W/cg7_ast.json" "True"
check "cg7: --dump=ast before sema has only unknown types" json_check "$W/cg7_ast.json" 'types(d) == {"unknown"}'
check "cg7: AST locations count lines from 1, like the tokens" json_check "$W/cg7_ast.json" 'min(lines(d)) == 1 and max(lines(d)) == 14'
run --stop-after=sema --dump=typed-ast cg7.code; expect "cg7: --dump=typed-ast" 0
cp "$STDOUT" "$W/cg7_typed.json"
check "cg7: --dump=typed-ast is valid JSON" json_check "$W/cg7_typed.json" "True"
check "cg7: --dump=typed-ast has every type and no unknown" json_check "$W/cg7_typed.json" 'types(d) == {"int", "double", "string"}'
run --stop-after=sema --dump=ast cg7.code; expect "cg7: --dump=ast after sema" 0
check "cg7: --dump=ast is printed after parse, untyped, also when sema runs" cmp -s "$STDOUT" "$W/cg7_ast.json"
run --stop-after=sema cg7.code cg7_pos.json; expect "cg7: AST JSON file" 0
check "cg7: the AST JSON file equals --dump=typed-ast" cmp -s "$W/cg7_pos.json" "$W/cg7_typed.json"

# LLVM IR: llvm-as accepts it at every level, with and without -g
for lvl in 0 1 2 3; do
  for g in "" -g; do
    run --stop-after=codegen --dump=llvm -O$lvl $g cg7.code
    expect "cg7: --dump=llvm -O$lvl $g" 0 "define"
    cp "$STDOUT" "$W/cg7.ll"
    check "cg7: llvm-as accepts --dump=llvm -O$lvl $g" "$LLVM_BIN/llvm-as" "$W/cg7.ll" -o /dev/null
  done
done
run --emit=llvm -o cg7_emit.ll cg7.code; expect "cg7: --emit=llvm" 0
check "cg7: llvm-as accepts --emit=llvm" "$LLVM_BIN/llvm-as" "$W/cg7_emit.ll" -o /dev/null
run --stop-after=codegen --dump=llvm cg7.code
check "cg7: --dump=llvm equals --emit=llvm" cmp -s "$STDOUT" "$W/cg7_emit.ll"

# assembly: llvm-mc assembles it
for lvl in 0 3; do
  for g in "" -g; do
    run --stop-after=codegen --dump=asm -O$lvl $g cg7.code
    expect "cg7: --dump=asm -O$lvl $g" 0 "sa_main"
    cp "$STDOUT" "$W/cg7.s"
    check "cg7: llvm-mc assembles --dump=asm -O$lvl $g" "$LLVM_BIN/llvm-mc" -filetype=obj "$W/cg7.s" -o /dev/null
  done
done
run --emit=asm -o cg7_emit.s cg7.code; expect "cg7: --emit=asm" 0
run --stop-after=codegen --dump=asm cg7.code
check "cg7: --dump=asm equals --emit=asm" cmp -s "$STDOUT" "$W/cg7_emit.s"

# every dump at once: stdout holds them in pipeline order, the build still links
run --dump=tokens,ast,typed-ast,llvm,asm -o cg7_all cg7.code
expect "cg7: every dump at once" 0
check "cg7: dumps in pipeline order (tokens, AST, typed AST, IR, assembly)" python3 -c '
import sys
t = open(sys.argv[1]).read()
marks = [t.index("1:1\tTOKEN_TYPE_IDENTIFIER"), t.index("\n{"), t.index("\n{", t.index("\n{") + 1),
         t.index("; ModuleID"), t.index("\t.text")]
sys.exit(0 if marks == sorted(marks) else 1)' "$STDOUT"
check "cg7: the executable is still written" "$W/cg7_all"

# --stop-after=<phase> writes no output file
for phase in lex parse sema codegen; do
  rm -f "$W/cg7" "$W/cg7.ll" "$W/cg7.s" "$W/cg7.o"
  run --stop-after=$phase cg7.code; expect "cg7: --stop-after=$phase" 0
  check "cg7: --stop-after=$phase writes no file" bash -c "cd '$W' && test ! -e cg7 && test ! -e cg7.ll && test ! -e cg7.s && test ! -e cg7.o"
  check "cg7: --stop-after=$phase prints nothing without a dump" test ! -s "$STDOUT"
  run --stop-after=$phase -o cg7_stop cg7.code
  expect "cg7: --stop-after=$phase refuses -o" 1 "-o and --emit produce no output with --stop-after=$phase"
done

# -v: every phase starts and ends, in order
run -v -o cg7_v cg7.code; expect "cg7: -v" 0
check "cg7: -v logs every phase in order" python3 -c '
import sys
log = open(sys.argv[1]).read()
pos = []
for p in ("parse", "sema", "codegen", "optimize", "emit", "link"):
    pos += [log.index("[SACompiler] %s: start" % p), log.index("[SACompiler] %s: done (" % p)]
sys.exit(0 if pos == sorted(pos) else 1)' "$TMP/stderr.txt"
check "cg7: -v keeps stdout empty" test ! -s "$STDOUT"
# --time-phases: a numeric row per phase that ran, then the total
for phase in lex parse sema codegen link; do
  case $phase in
  lex) rows="lex" ;; parse) rows="parse" ;; sema) rows="parse sema" ;;
  codegen) rows="parse sema codegen optimize" ;; link) rows="parse sema codegen optimize emit link" ;;
  esac
  stop=(--stop-after=$phase)
  [[ $phase == link ]] && stop=(-o cg7_t)
  run --time-phases "${stop[@]}" cg7.code; expect "cg7: --time-phases up to $phase" 0
  check "cg7: --time-phases up to $phase has exactly rows: $rows total" bash -c "
    test \"\$(sed -n '2,\$p' '$TMP/stderr.txt' | awk '{print \$1}' | tr '\n' ' ')\" = '$rows total ' &&
    sed -n '2,\$p' '$TMP/stderr.txt' | awk 'NF != 2 || \$2 !~ /^[0-9]+\\.[0-9]{3}\$/ {exit 1}' &&
    head -1 '$TMP/stderr.txt' | grep -q '^phase *time (ms)\$'"
  check "cg7: --time-phases keeps stdout empty" test ! -s "$STDOUT"
done

# -g: DWARF in the IR, the object and the executable
run --stop-after=codegen --dump=llvm -g cg7.code; expect "cg7: -g IR" 0 \
  "!llvm.dbg.cu" "distinct !DICompileUnit(language: DW_LANG_C" "producer: \"SACompiler" \
  "!DIFile(filename: \"cg7.code\"" "\"Dwarf Version\", i32 5" "\"Debug Info Version\", i32 3" \
  "!DISubprogram(name: \"add\"" "!DISubprogram(name: \"sa_main\"" "!DILocation(line: 4," \
  "!DIGlobalVariable(name: \"g\"" "!DILocalVariable(name: \"a\", arg: 1" "!DILocalVariable(name: \"d\"" "!DILexicalBlock("
check "cg7: -g IR attaches a !dbg location to the calls" grep -Eq 'call .*, !dbg ![0-9]+' "$STDOUT"
run --stop-after=codegen --dump=llvm cg7.code; expect "cg7: IR without -g" 0
check "cg7: no debug metadata without -g" bash -c "! grep -qE 'DICompileUnit|!dbg|DILocation' '$STDOUT'"
for lvl in 0 2; do
  run -g -O$lvl --emit=obj -o cg7_g$lvl.o cg7.code; expect "cg7: -g -O$lvl object" 0
  "$LLVM_BIN/llvm-dwarfdump" --verify "$W/cg7_g$lvl.o" >"$OUT" 2>&1
  code=$?
  expect "cg7: llvm-dwarfdump --verify accepts the -g -O$lvl object" 0 "No errors."
done
run --emit=obj -o cg7_nog.o cg7.code; expect "cg7: object without -g" 0
check "cg7: no .debug_info without -g" bash -c "! '$LLVM_BIN/llvm-dwarfdump' --debug-info '$W/cg7_nog.o' | grep -q DW_TAG_compile_unit"
# The executable: GNU ld merges string suffixes across units, which
# llvm-dwarfdump --verify reports in .debug_str_offsets, so the linked file is
# checked by contents (the object above is verified)
run -g -o cg7_dbg cg7.code; expect "cg7: -g executable" 0
"$LLVM_BIN/llvm-dwarfdump" --debug-info "$W/cg7_dbg" >"$OUT" 2>&1
code=$?
expect "cg7: DWARF of the executable has the unit, functions and variables" 0 \
  'DW_AT_name	("cg7.code")' 'DW_AT_producer	("SACompiler' 'DW_AT_name	("sa_main")' 'DW_AT_name	("add")' \
  'DW_AT_name	("a")' 'DW_AT_name	("g")' 'DW_AT_name	("d")' "DW_TAG_lexical_block"
"$LLVM_BIN/llvm-dwarfdump" --debug-line "$W/cg7_dbg" >"$OUT" 2>&1
code=$?
expect "cg7: the executable has a line table for the source" 0 'name: "cg7.code"'
check "cg7: the line table has rows for source lines 4 and 14" bash -c "
  awk '/name: \"cg7.code\"/ {f=1} f && /^0x/ {print \$2}' '$OUT' | grep -qx 4 &&
  awk '/name: \"cg7.code\"/ {f=1} f && /^0x/ {print \$2}' '$OUT' | grep -qx 14"


echo "• CG7 QA: dump and debug info edge cases"
# empty source: the token dump is only the end token, every dump stays valid
: >"$W/cg7q_empty.code"
run --stop-after=lex --dump=tokens cg7q_empty.code
expect "cg7 QA: --dump=tokens of an empty file" 0
check "cg7 QA: an empty file's tokens are exactly '1:1 END <eof>'" test "$(cat "$STDOUT")" = "1:1	TOKEN_TYPE_END	<eof>"
run --stop-after=sema --dump=ast,typed-ast cg7q_empty.code; expect "cg7 QA: AST dumps of an empty file" 0
check "cg7 QA: an empty file's AST dumps are two JSON documents" python3 -c '
import json, sys
t = open(sys.argv[1]).read(); dec = json.JSONDecoder(); docs = []; i = 0
while i < len(t):
    if t[i].isspace(): i += 1; continue
    o, i = dec.raw_decode(t, i); docs.append(o)
sys.exit(0 if len(docs) == 2 else 1)' "$STDOUT"
run --stop-after=parse --dump=ast cg7q_empty.code; cp "$STDOUT" "$W/cg7q_empty.json"
# the root (program) Location is created at 1:1 and must print as line 1
check "cg7 QA: an empty file's AST root location is line 1, not past the file" json_check "$W/cg7q_empty.json" 'lines(d) == {1}'
printf 'var int x;\nx = 1;\n' >"$W/cg7q_root.code"
run --stop-after=parse --dump=ast cg7q_root.code; cp "$STDOUT" "$W/cg7q_root.json"
check "cg7 QA: the AST root Location is 1:1" json_check "$W/cg7q_root.json" 'd["Location"]["line"] == 1 and d["Location"]["column"] == 1'
run --stop-after=codegen --dump=llvm -g cg7q_empty.code; expect "cg7 QA: -g IR of an empty file" 0 "!DICompileUnit(" "!DISubprogram(name: \"sa_main\""
cp "$STDOUT" "$W/cg7q_empty.ll"
check "cg7 QA: llvm-as accepts the -g IR of an empty file" "$LLVM_BIN/llvm-as" "$W/cg7q_empty.ll" -o /dev/null

# CRLF line endings count lines like LF in the tokens, the AST and the DWARF lines
printf 'var int x;\r\nx = 1;\r\nprint(x);\r\n' >"$W/cg7q_crlf.code"
run --stop-after=lex --dump=tokens cg7q_crlf.code
expect "cg7 QA: CRLF tokens count lines from 1" 0 "2:1	TOKEN_TYPE_IDENTIFIER	x" "3:1	TOKEN_TYPE_IDENTIFIER	print"
run --stop-after=parse --dump=ast cg7q_crlf.code; cp "$STDOUT" "$W/cg7q_crlf.json"
check "cg7 QA: CRLF AST lines are 1..3" json_check "$W/cg7q_crlf.json" 'min(lines(d)) == 1 and {2, 3} <= lines(d)'
run --stop-after=codegen --dump=llvm -g cg7q_crlf.code
check "cg7 QA: CRLF -g IR has DILocations for lines 2 and 3 only past 1" bash -c "
  test \"\$(grep -o 'DILocation(line: [0-9]*' '$STDOUT' | sort -u | tr '\n' ' ')\" = 'DILocation(line: 1 DILocation(line: 2 DILocation(line: 3 '"

# a string with a tab: the value field keeps the bytes after the second tab
printf 'var string s;\ns = "a\tb";\nprint(s);\n' >"$W/cg7q_tab.code"
run --stop-after=lex --dump=tokens cg7q_tab.code; expect "cg7 QA: --dump=tokens with a tab in a string" 0
check "cg7 QA: a tab inside a string is kept verbatim in the value field" bash -c "grep -qxF '2:5	TOKEN_TYPE_STRING	\"a	b\"' '$STDOUT'"

# failing phases: dumps of the phases that succeeded only
printf 'var int x;\nx = 1 $ 2;\n' >"$W/cg7q_lerr.code"
run --stop-after=lex --dump=tokens cg7q_lerr.code
expect "cg7 QA: a lexical error stops --dump=tokens" 1 "Invalid character '\$'"
check "cg7 QA: tokens before a lexical error are printed, no END token" bash -c "grep -qx '2:5	TOKEN_TYPE_NUMBER	1' '$STDOUT' && ! grep -q TOKEN_TYPE_END '$STDOUT'"
printf 'var int x;\nx = ;\n' >"$W/cg7q_perr.code"
run --stop-after=sema --dump=ast,typed-ast cg7q_perr.code; expect "cg7 QA: a parse error with AST dumps" 1 "Expected number"
check "cg7 QA: a parse error prints no AST" test ! -s "$STDOUT"
printf 'var int x;\ny = 1;\n' >"$W/cg7q_serr.code"
run --stop-after=sema --dump=ast,typed-ast cg7q_serr.code; expect "cg7 QA: a semantic error with AST dumps" 1 "Variable 'y' not declared"
cp "$STDOUT" "$W/cg7q_serr.json"
check "cg7 QA: a semantic error prints the untyped AST only (one JSON document)" json_check "$W/cg7q_serr.json" 'types(d) <= {"unknown"}'
run --stop-after=codegen --dump=llvm,asm cg7q_serr.code; expect "cg7 QA: a semantic error with IR dumps" 1
check "cg7 QA: a semantic error prints no IR or assembly" test ! -s "$STDOUT"

# -g in a subdirectory: DIFile is the base name plus the absolute directory
mkdir -p "$W/cg7q_dir"
cat >"$W/cg7q_dir/f.code" <<'EOF'
var int g;
fn int sq(int v) {
  var int r;
  r = v * v;
  return r;
}
g = sq(5);
print(g);
EOF
run --stop-after=codegen --dump=llvm -g cg7q_dir/f.code
expect "cg7 QA: -g DIFile in a subdirectory" 0 "!DIFile(filename: \"f.code\", directory: \"$W/cg7q_dir\")" \
  "!DILocalVariable(name: \"r\", scope:" "!DISubprogram(name: \"sq\", scope:"
cp "$STDOUT" "$W/cg7q_f.ll"
check "cg7 QA: -g the multiply in sq carries a line-4 location" python3 -c '
import re, sys
t = open(sys.argv[1]).read()
m = re.search(r"= mul [^\n]*!dbg (![0-9]+)", t)
sys.exit(0 if m and re.search("^%s = !DILocation\\(line: 4," % re.escape(m.group(1)), t, re.M) else 1)' "$W/cg7q_f.ll"
run -g --emit=llvm -o cg7q_f_emit.ll cg7q_dir/f.code; expect "cg7 QA: -g --emit=llvm" 0
check "cg7 QA: -g --emit=llvm equals -g --dump=llvm" cmp -s "$W/cg7q_f_emit.ll" "$W/cg7q_f.ll"
run -g --emit=asm -o cg7q_f.s cg7q_dir/f.code; expect "cg7 QA: -g --emit=asm" 0
check "cg7 QA: -g assembly has .file 0 and .loc rows for line 4" bash -c "grep -q '^	\.file	0 \"$W/cg7q_dir\" \"f.code\"' '$W/cg7q_f.s' && grep -qE '^	\.loc	0 4 ' '$W/cg7q_f.s'"
check "cg7 QA: llvm-mc assembles the -g assembly" "$LLVM_BIN/llvm-mc" -filetype=obj "$W/cg7q_f.s" -o /dev/null
run -g -O3 --emit=obj -o cg7q_f3.o cg7q_dir/f.code; expect "cg7 QA: -g -O3 object" 0
"$LLVM_BIN/llvm-dwarfdump" --verify "$W/cg7q_f3.o" >"$OUT" 2>&1
code=$?
expect "cg7 QA: llvm-dwarfdump --verify accepts the -g -O3 object" 0 "No errors."

# option spellings: repeated --dump equals the comma list; -v and --time-phases together
run --stop-after=codegen --dump=llvm --dump=asm cg7q_dir/f.code; cp "$STDOUT" "$W/cg7q_rep.txt"
run --stop-after=codegen --dump=llvm,asm cg7q_dir/f.code
check "cg7 QA: repeated --dump equals the comma list" cmp -s "$STDOUT" "$W/cg7q_rep.txt"
run --stop-after=parse cg7q_dir/f.code cg7q_p.json; expect "cg7 QA: AST JSON file at --stop-after=parse" 0
run --stop-after=parse --dump=ast cg7q_dir/f.code
check "cg7 QA: the AST JSON file at --stop-after=parse equals --dump=ast" cmp -s "$STDOUT" "$W/cg7q_p.json"
run -v --time-phases --stop-after=sema cg7q_dir/f.code; expect "cg7 QA: -v with --time-phases" 0 "[SACompiler] sema: done (" "phase         time (ms)"
check "cg7 QA: the timing table comes after the last -v line" python3 -c '
import sys
t = open(sys.argv[1]).read()
sys.exit(0 if t.index("[SACompiler] sema: done") < t.index("phase         time") < t.index("total") else 1)' "$TMP/stderr.txt"
echo "• CG7 QA2: option validation, nested debug info, positions"
# malformed option values are rejected before any phase runs
printf 'var int x;\nx = 1;\n' >"$W/cg7r.code"
run --dump=foo cg7r.code; expect "cg7 QA2: an unknown --dump value is rejected" 1 "invalid value 'foo' for --dump"
run --dump= cg7r.code; expect "cg7 QA2: an empty --dump value is rejected" 1 "option '--dump=' needs a value"
run --stop-after=lex --dump=tokens, cg7r.code; expect "cg7 QA2: a trailing comma in --dump is rejected" 1 "empty item in --dump list"
run --stop-after=link cg7r.code; expect "cg7 QA2: --stop-after=link is rejected" 1 "invalid value 'link' for --stop-after"
run --stop-after=parse --dump=llvm cg7r.code; expect "cg7 QA2: --dump=llvm before codegen is rejected" 1 "need --stop-after=codegen or later"
run --stop-after=lex --dump=typed-ast cg7r.code; expect "cg7 QA2: --dump=typed-ast before sema is rejected" 1 "needs --stop-after=sema or later"
run --stop-after=lex --dump=tokens cg7r.code; cp "$STDOUT" "$W/cg7r_tok.txt"
run --stop-after=lex --dump=tokens,tokens cg7r.code
check "cg7 QA2: a repeated --dump item prints its dump once" cmp -s "$STDOUT" "$W/cg7r_tok.txt"

# nested functions: positions and debug info
cat >"$W/cg7r_n.code" <<'EOF2'
var int g;
g = 2;
fn int outer(int a) {
  fn int inner(int b) {
    return b + g + a;
  }
  return inner(a * 2);
}
if (g > 1) {
  print(outer(3));
} else {
  print(0);
}
EOF2
run --stop-after=lex --dump=tokens cg7r_n.code; cp "$STDOUT" "$W/cg7r_n.tok"
run --stop-after=parse --dump=ast cg7r_n.code; cp "$STDOUT" "$W/cg7r_n.json"
check "cg7 QA2: every AST Location (line, column) is the position of a token" python3 -c '
import json, sys
toks = {tuple(map(int, l.split("\t")[0].split(":"))) for l in open(sys.argv[2]) if l.strip()}
locs = set()
def walk(o):
    if isinstance(o, dict):
        if "line" in o: locs.add((o["line"], o["column"]))
        for v in o.values(): walk(v)
    elif isinstance(o, list):
        for v in o: walk(v)
walk(json.load(open(sys.argv[1])))
sys.exit(0 if locs and locs <= toks else 1)' "$W/cg7r_n.json" "$W/cg7r_n.tok"
run --stop-after=codegen --dump=llvm -g cg7r_n.code
expect "cg7 QA2: -g nested functions each get a DISubprogram at their line" 0 \
  "!DISubprogram(name: \"outer\", scope: !3, file: !3, line: 3" "!DISubprogram(name: \"inner\", scope: !3, file: !3, line: 4"
cp "$STDOUT" "$W/cg7r_n.ll"
check "cg7 QA2: llvm-as accepts the -g IR of nested functions" "$LLVM_BIN/llvm-as" "$W/cg7r_n.ll" -o /dev/null
check "cg7 QA2: -g DILocations cover every statement line and stay inside the file" python3 -c '
import re, sys
got = {int(x) for x in re.findall(r"DILocation\(line: ([0-9]+)", open(sys.argv[1]).read())}
sys.exit(0 if {2, 5, 7, 10, 12} <= got and max(got) <= 13 and min(got) >= 1 else 1)' "$W/cg7r_n.ll"
run -g -O1 --emit=obj -o cg7r_n1.o cg7r_n.code; expect "cg7 QA2: -g -O1 object with nested functions" 0
"$LLVM_BIN/llvm-dwarfdump" --verify "$W/cg7r_n1.o" >"$OUT" 2>&1
code=$?
expect "cg7 QA2: llvm-dwarfdump --verify accepts the -g -O1 nested functions object" 0 "No errors."
run --stop-after=sema --dump=typed-ast -O3 cg7r_n.code; cp "$STDOUT" "$W/cg7r_n3.json"
run --stop-after=sema --dump=typed-ast -O0 cg7r_n.code
check "cg7 QA2: --dump=typed-ast does not depend on -O" cmp -s "$STDOUT" "$W/cg7r_n3.json"

# a tab counts as one column in the tokens, the AST and the DWARF
printf 'var int x;\n\tx = 1;\nprint(x);\n' >"$W/cg7r_tab.code"
run --stop-after=lex --dump=tokens cg7r_tab.code; expect "cg7 QA2: a tab-indented token is at column 2" 0 "2:2	TOKEN_TYPE_IDENTIFIER	x"
run --stop-after=parse --dump=ast cg7r_tab.code; cp "$STDOUT" "$W/cg7r_tab.json"
check "cg7 QA2: line 2 of the tab-indented AST starts at column 2" python3 -c '
import json, sys
cols = []
def walk(o):
    if isinstance(o, dict):
        if o.get("line") == 2: cols.append(o["column"])
        for v in o.values(): walk(v)
    elif isinstance(o, list):
        for v in o: walk(v)
walk(json.load(open(sys.argv[1])))
sys.exit(0 if cols and min(cols) == 2 else 1)' "$W/cg7r_tab.json"
run --stop-after=codegen --dump=llvm -g cg7r_tab.code; expect "cg7 QA2: the tab-indented statement has DILocation 2:2" 0 "!DILocation(line: 2, column: 2,"

# --time-phases and -v without a link step
run --time-phases --emit=obj -o cg7r.o cg7r.code; expect "cg7 QA2: --time-phases --emit=obj" 0
check "cg7 QA2: --emit=obj times every phase up to emit, no link row" bash -c \
  "test \"\$(sed -n '2,\$p' '$TMP/stderr.txt' | awk '{print \$1}' | tr '\n' ' ')\" = 'parse sema codegen optimize emit total '"
run -v --emit=llvm -o cg7r.ll cg7r.code; expect "cg7 QA2: -v --emit=llvm" 0 "[SACompiler] emit: done ("
check "cg7 QA2: -v --emit=llvm logs no link phase" bash -c "! grep -q 'link: start' '$TMP/stderr.txt'"
run -v --stop-after=sema cg7q_perr.code; expect "cg7 QA2: -v with a parse error" 1 "[SACompiler] parse: start" "Expected number"
check "cg7 QA2: -v with a parse error never logs parse done or sema" bash -c "! grep -qE 'parse: done|sema: start' '$TMP/stderr.txt'"
echo "• LF1: loops, logical operators and void functions"
cat >"$W/lf1.code" <<'EOF2'
var int i;
fn void f(int n) {
  if (n > 1 || n < 0) return;
  print(n);
}
for (i = 0; i < 3; i = i + 1) {
  if (i == 1) continue;
  while (i && 1) { break; }
  f(i);
}
for (;;) break;
EOF2
run --stop-after=lex --dump=tokens lf1.code
expect "lf1: && and || are operator tokens" 0 "TOKEN_TYPE_OPERATOR	||" "TOKEN_TYPE_OPERATOR	&&"
cp "$STDOUT" "$W/lf1.tok"
run --stop-after=parse --dump=ast lf1.code; cp "$STDOUT" "$W/lf1.json"
check "lf1: the AST has every new node, each with a Location at a token" python3 -c '
import json, sys
toks = {tuple(map(int, l.split("\t")[0].split(":"))) for l in open(sys.argv[2]) if l.strip()}
seen, bad = set(), []
def walk(o):
    if isinstance(o, dict):
        for k, v in o.items():
            if k in ("WhileStatement", "ForStatement", "BreakStatement", "ContinueStatement", "LogicalExpression"):
                seen.add(k)
                loc = v.get("Location")
                if not loc or (loc["line"], loc["column"]) not in toks: bad.append(k)
            walk(v)
    elif isinstance(o, list):
        for v in o: walk(v)
walk(json.load(open(sys.argv[1])))
sys.exit(0 if len(seen) == 5 and not bad else 1)' "$W/lf1.json" "$W/lf1.tok"
check "lf1: a bare return and a for without parts are written without them" python3 -c '
import json, sys
text = open(sys.argv[1]).read()
sys.exit(0 if "\"Condition\":\tnull" in text and "\"Init\":\tnull" in text else 1)' "$W/lf1.json"
run --stop-after=sema --dump=typed-ast lf1.code
expect "lf1: the typed AST types logical expressions and void returns" 0 '"Operator":	"||"' '"TargetType":	"void"'
check "lf1: no unknown type in the typed AST" bash -c "! grep -q unknown '$STDOUT'"
run lf1.code -o lf1_exe; expect "lf1: the program compiles" 0
check "lf1: the program prints 0" bash -c "test \"\$('$TMP/work/lf1_exe')\" = 0"

echo
if [[ $fail -eq 0 ]]; then
  printf '\033[32m✔ %d CLI cases passed\033[0m\n' "$pass"
  exit 0
fi
printf '\033[31m✘ %d failed\033[0m, %d passed\n' "$fail" "$pass"
exit 1
