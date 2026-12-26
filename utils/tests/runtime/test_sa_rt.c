/*
 * Unit tests for the runtime library (runtime/sa_rt.c).
 * Built and run by `make test-runtime`, with AddressSanitizer and UBSan.
 */
#include "../../../runtime/include/sa_rt.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

int main(void) {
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
  // QA (fails today): decimal exponent 16 is printed in fixed notation with
  // all 17 integer digits of the binary value, not the shortest decimal
  // (16 significant digits suffice: 2.296050312770239e16)
  expectDouble(2.296050312770239e16, "22960503127702390.0");
  expectDouble(1.0 / 0.0, "inf");
  expectDouble(-1.0 / 0.0, "-inf");

  expectOwned("sa_str_concat", sa_str_concat("a = ", "5"), "a = 5");
  expectOwned("sa_str_concat empty", sa_str_concat("", ""), "");
  expectOwned("sa_str_concat NULL", sa_str_concat(NULL, "x"), "x");

  if (failures != 0) {
    fprintf(stderr, "runtime: %d of %d checks failed\n", failures, checks);
    return 1;
  }
  printf("runtime: %d checks passed\n", checks);
  return 0;
}
