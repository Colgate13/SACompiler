/*
 * Unit tests for the runtime library (runtime/sa_rt.c).
 * Built and run by `make test-runtime`, with AddressSanitizer and UBSan.
 */
#include "../../../runtime/include/sa_rt.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures = 0;
static int checks = 0;

static void expectOwned(const char *what, char *got, const char *expected) {
  checks++;
  if (got == NULL || strcmp(got, expected) != 0) {
    failures++;
    fprintf(stderr, "FAIL %s: expected \"%s\", got \"%s\"\n", what, expected,
            got != NULL ? got : "(null)");
  }
  free(got);
}

static void expectDouble(double value, const char *expected) {
  char what[64];
  snprintf(what, sizeof what, "sa_double_to_str(%.17g)", value);
  expectOwned(what, sa_double_to_str(value), expected);
}

static void expectFloat(float value, const char *expected) {
  char what[64];
  snprintf(what, sizeof what, "sa_float_to_str(%.9g)", (double)value);
  expectOwned(what, sa_float_to_str(value), expected);
}

static void expectCompare(const char *left, const char *right,
                          int64_t expected) {
  checks++;
  int64_t got = sa_str_compare(left, right);
  if (got != expected) {
    failures++;
    fprintf(stderr,
            "FAIL sa_str_compare(\"%s\", \"%s\"): expected %lld, got %lld\n",
            left != NULL ? left : "(null)", right != NULL ? right : "(null)",
            (long long)expected, (long long)got);
  }
}

// Runs sa_panic in a child process and checks its stderr and exit status
static void expectPanic(const char *message, const char *file, int64_t line,
                        const char *expected) {
  checks++;
  int pipeFds[2];
  if (pipe(pipeFds) != 0) {
    failures++;
    perror("pipe");
    return;
  }
  fflush(NULL);
  pid_t pid = fork();
  if (pid == 0) {
    close(pipeFds[0]);
    dup2(pipeFds[1], STDERR_FILENO);
    sa_panic(message, file, line);
  }
  close(pipeFds[1]);
  char got[256];
  size_t length = 0;
  ssize_t count;
  while ((count = read(pipeFds[0], got + length, sizeof got - 1 - length)) >
         0) {
    length += (size_t)count;
  }
  got[length] = '\0';
  close(pipeFds[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  if (!WIFEXITED(status) || WEXITSTATUS(status) != SA_RT_PANIC_EXIT ||
      strcmp(got, expected) != 0) {
    failures++;
    fprintf(stderr, "FAIL sa_panic: expected \"%s\" (exit %d), got \"%s\"\n",
            expected, SA_RT_PANIC_EXIT, got);
  }
}

// Runs `body` in a child process with `input` as stdin and both stdout and
// stderr going to one pipe (so their order is visible); returns the exit
// status and the combined output in `got`
static int runChild(void (*body)(void), const char *input, char *got,
                    size_t size) {
  int inFds[2], outFds[2];
  if (pipe(inFds) != 0 || pipe(outFds) != 0) {
    perror("pipe");
    exit(1);
  }
  // Small inputs fit in the pipe buffer: written before the child starts
  if (write(inFds[1], input, strlen(input)) < 0) {
    perror("write");
    exit(1);
  }
  close(inFds[1]);
  fflush(NULL);
  pid_t pid = fork();
  if (pid == 0) {
    close(outFds[0]);
    dup2(inFds[0], STDIN_FILENO);
    dup2(outFds[1], STDOUT_FILENO);
    dup2(outFds[1], STDERR_FILENO);
    body();
    fflush(stdout);
    _exit(0);
  }
  close(inFds[0]);
  close(outFds[1]);
  size_t length = 0;
  ssize_t count;
  while ((count = read(outFds[0], got + length, size - 1 - length)) > 0) {
    length += (size_t)count;
  }
  got[length] = '\0';
  close(outFds[0]);
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void expectChild(const char *what, void (*body)(void), const char *input,
                        const char *expected, int expectedStatus) {
  checks++;
  char got[512];
  int status = runChild(body, input, got, sizeof got);
  if (status != expectedStatus || strcmp(got, expected) != 0) {
    failures++;
    fprintf(stderr,
            "FAIL %s: expected \"%s\" (exit %d), got \"%s\" (exit %d)\n", what,
            expected, expectedStatus, got, status);
  }
}

static void writeValues(void) {
  sa_write_int(-5);
  sa_write_double(2.5);
  sa_write_float(0.1f);
  sa_write_string("|");
  sa_write_string(NULL);
}

// eprint flushes stdout first: "a" comes before "e" on the shared pipe
static void eprintValues(void) {
  sa_write_string("a");
  sa_eprint_string("e");
  sa_eprint_int(7);
  sa_eprint_double(0.5);
  sa_eprint_float(0.1f);
  sa_eprint_string(NULL);
}

static void printReadInts(void) {
  for (int i = 0; i < 7; i++) {
    sa_write_int(sa_read_int());
    sa_write_string(",");
  }
  sa_write_string(sa_read_all());
}

static void readAllTwice(void) {
  char *first = sa_read_all();
  char *second = sa_read_all();
  sa_write_string("[");
  sa_write_string(first);
  sa_write_string("][");
  sa_write_string(second);
  sa_write_string("]");
  free(first);
  free(second);
}

static void readLargeInput(void) {
  char *all = sa_read_all();
  sa_write_int((int64_t)strlen(all));
  free(all);
}

static void readExtremes(void) {
  sa_write_int(sa_read_int());
  sa_write_string(" ");
  sa_write_int(sa_read_int());
  sa_write_string(" ");
  sa_write_int(sa_read_int());
}

static void exitAfterWrite(void) {
  sa_write_string("kept");
  sa_exit(3);
}

static void panicAfterWrite(void) {
  sa_write_string("w");
  sa_panic("boom", NULL, 0);
}

static void expectInt(const char *what, int64_t got, int64_t expected) {
  checks++;
  if (got != expected) {
    failures++;
    fprintf(stderr, "FAIL %s: expected %lld, got %lld\n", what,
            (long long)expected, (long long)got);
  }
}

// Each runs one failing LF3 builtin in a child process
static void charAtPastEnd(void) { sa_str_char_at("a", 5, "a.code", 2); }
static void charAtNegative(void) { sa_str_char_at("a", -1, "a.code", 2); }
static void substrTooLong(void) { sa_substr("abc", 2, 2, "a.code", 4); }
static void substrNegativeCount(void) { sa_substr("abc", 0, -1, "a.code", 4); }
static void substrHugeCount(void) {
  sa_substr("abc", 1, INT64_MAX, "a.code", 4);
}
static void chrZero(void) { sa_chr(0, "a.code", 6); }
static void chr256(void) { sa_chr(256, "a.code", 6); }
static void fmtFixedNegative(void) { sa_fmt_fixed(1.0, -1, "a.code", 8); }

int main(void) {
  expectChild("sa_write_*", writeValues, "", "-52.50.1|", 0);
  expectChild("sa_eprint_* flushes stdout first", eprintValues, "",
              "ae\n7\n0.5\n0.1\n\n", 0);
  expectChild("sa_read_int", printReadInts, "  10 -2\n+3 -0 12abc",
              "10,-2,3,0,12,0,0,abc", 0);
  expectChild("sa_read_int: a sign without digits", printReadInts, "- 4",
              "0,4,0,0,0,0,0,", 0);
  expectChild("sa_read_all at end of input", readAllTwice, "x\ny", "[x\ny][]",
              0);
  expectChild("sa_read_int saturates", readExtremes,
              "9223372036854775807 -9223372036854775808 99999999999999999999",
              "9223372036854775807 -9223372036854775808 9223372036854775807",
              0);
  expectChild("sa_exit flushes stdout", exitAfterWrite, "", "kept", 3);
  expectChild("sa_panic flushes write output", panicAfterWrite, "",
              "wpanic: boom\n", SA_RT_PANIC_EXIT);
  // Larger than the first read_all buffer (256 bytes): it grows
  char large[1001];
  memset(large, 'z', 1000);
  large[1000] = '\0';
  expectChild("sa_read_all grows its buffer", readLargeInput, large, "1000", 0);

  expectOwned("sa_int_to_str(0)", sa_int_to_str(0), "0");
  expectOwned("sa_int_to_str(-42)", sa_int_to_str(-42), "-42");
  expectOwned("sa_int_to_str(INT64_MAX)", sa_int_to_str(INT64_MAX),
              "9223372036854775807");
  expectOwned("sa_int_to_str(INT64_MIN)", sa_int_to_str(INT64_MIN),
              "-9223372036854775808");

  expectDouble(0.0, "0.0");
  expectDouble(-0.0, "-0.0");
  expectDouble(2.0, "2.0");
  expectDouble(3.14, "3.14");
  expectDouble(-3.25, "-3.25");
  expectDouble(0.1, "0.1");
  expectDouble(0.1 + 0.2, "0.30000000000000004");
  expectDouble(100.0, "100.0");
  expectDouble(1.0 / 3.0, "0.3333333333333333");
  expectDouble(0.00001, "0.00001");
  expectDouble(1.5e-7, "1.5e-07");
  expectDouble(1e16, "10000000000000000.0");
  expectDouble(1e20, "1e+20");
  // QA: boundaries of the double format
  expectDouble(5e-324, "5e-324");
  expectDouble(1.7976931348623157e308, "1.7976931348623157e+308");
  expectDouble(9.999999999999999e-6, "9.999999999999999e-06");
  expectDouble(123456.789, "123456.789");
  expectDouble(1e17, "1e+17");
  // QA: decimal exponent 16 must use the shortest digits, not the 17 integer
  // digits of the binary value (16 significant digits suffice)
  expectDouble(2.296050312770239e16, "22960503127702390.0");
  expectDouble(-2.296050312770239e16, "-22960503127702390.0");
  expectDouble(9007199254740993.0, "9007199254740992.0");
  expectDouble(1234567.0, "1234567.0");
  expectDouble(12.5, "12.5");
  expectDouble(0.000123, "0.000123");
  expectDouble(-0.00001, "-0.00001");
  expectDouble(1.0 / 0.0, "inf");
  expectDouble(-1.0 / 0.0, "-inf");

  // double.bits = 32: shortest digits of the float, not of its double value
  expectFloat(0.1f, "0.1");
  expectFloat(0.0f, "0.0");
  expectFloat(-2.5f, "-2.5");
  expectFloat(1.0f / 3.0f, "0.33333334");
  expectFloat(16777217.0f, "16777216.0");
  expectFloat(3.4028235e38f, "3.4028235e+38");
  expectFloat(1e-7f, "1e-07");
  expectFloat(1.0f / 0.0f, "inf");

  expectOwned("sa_str_concat", sa_str_concat("a = ", "5"), "a = 5");
  expectOwned("sa_str_concat empty", sa_str_concat("", ""), "");
  expectOwned("sa_str_concat NULL", sa_str_concat(NULL, "x"), "x");

  expectCompare("a", "b", -1);
  expectCompare("b", "a", 1);
  expectCompare("abc", "abc", 0);
  expectCompare("ab", "abc", -1);
  expectCompare("", "", 0);
  expectCompare(NULL, "", 0);
  expectCompare("x", NULL, 1);
  expectCompare("Z", "a", -1);
  expectCompare("\xC3\xA9", "z", 1); // unsigned bytes: UTF-8 sorts after ASCII

  expectOwned("sa_fmt_fixed(14.285714, 2)", sa_fmt_fixed(14.285714, 2, "", 0),
              "14.29");
  expectOwned("sa_fmt_fixed(1.0, 0)", sa_fmt_fixed(1.0, 0, "", 0), "1");
  expectOwned("sa_fmt_fixed keeps 6 decimals",
              sa_fmt_fixed(2070414682157.233154, 6, "", 0),
              "2070414682157.233154");
  expectOwned("sa_fmt_fixed(-0.001, 2)", sa_fmt_fixed(-0.001, 2, "", 0),
              "-0.00");
  expectOwned("sa_fmt_fixed(inf, 2)", sa_fmt_fixed(1.0 / 0.0, 2, "", 0), "inf");
  expectOwned("sa_fmt_fixed(2.5, 0)", sa_fmt_fixed(2.5, 0, "", 0), "2");
  expectOwned("sa_fmt_fixed(sqrt(2), 15)",
              sa_fmt_fixed(sa_sqrt(2.0), 15, "", 0), "1.414213562373095");
  expectInt("sa_sqrt(16)", (int64_t)sa_sqrt(16.0), 4);
  expectInt("sa_sqrt(-1) is NaN", isnan(sa_sqrt(-1.0)), 1);
  expectInt("sa_sqrtf(2.25f) * 100", (int64_t)(sa_sqrtf(2.25f) * 100.0f), 150);
  expectInt("sa_str_len(\"\")", sa_str_len(""), 0);
  expectInt("sa_str_len(NULL)", sa_str_len(NULL), 0);
  expectInt("sa_str_len UTF-8",
            sa_str_len("\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80"), 9);
  expectInt("sa_str_char_at(\"A\", 0)", sa_str_char_at("A", 0, "", 0), 65);
  expectInt("sa_str_char_at unsigned", sa_str_char_at("\xE2", 0, "", 0), 226);
  expectOwned("sa_substr", sa_substr("file:///x", 0, 8, "", 0), "file:///");
  expectOwned("sa_substr empty at end", sa_substr("abc", 3, 0, "", 0), "");
  expectOwned("sa_substr middle", sa_substr("abcdef", 2, 3, "", 0), "cde");
  expectOwned("sa_chr(65)", sa_chr(65, "", 0), "A");
  expectOwned("sa_chr(255)", sa_chr(255, "", 0), "\xFF");
  expectChild("sa_str_char_at past the end", charAtPastEnd, "",
              "a.code:2: panic: char_at: index 5 out of range for length 1\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_str_char_at negative", charAtNegative, "",
              "a.code:2: panic: char_at: index -1 out of range for length 1\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_substr past the end", substrTooLong, "",
              "a.code:4: panic: substr: start 2 and count 2 out of range for "
              "length 3\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_substr negative count", substrNegativeCount, "",
              "a.code:4: panic: substr: start 0 and count -1 out of range for "
              "length 3\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_substr count overflow", substrHugeCount, "",
              "a.code:4: panic: substr: start 1 and count 9223372036854775807 "
              "out of range for length 3\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_chr(0)", chrZero, "",
              "a.code:6: panic: chr: byte 0 out of range 1..255\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_chr(256)", chr256, "",
              "a.code:6: panic: chr: byte 256 out of range 1..255\n",
              SA_RT_PANIC_EXIT);
  expectChild("sa_fmt_fixed negative digits", fmtFixedNegative, "",
              "a.code:8: panic: fmt_fixed: digits -1 out of range\n",
              SA_RT_PANIC_EXIT);

  expectPanic("division by zero", "a.code", 3,
              "a.code:3: panic: division by zero\n");
  expectPanic("boom", NULL, 7, "panic: boom\n");
  expectPanic("boom", "", 7, "panic: boom\n");
  expectPanic("boom", "a.code", 0, "a.code: panic: boom\n");
  expectPanic(NULL, "a.code", 1, "a.code:1: panic: \n");

  if (failures != 0) {
    fprintf(stderr, "runtime: %d of %d checks failed\n", failures, checks);
    return 1;
  }
  printf("runtime: %d checks passed\n", checks);
  return 0;
}
