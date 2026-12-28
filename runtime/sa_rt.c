/*
 * SACompiler runtime: the only library generated programs call into.
 * See include/sa_rt.h for the ABI and docs/codegen.md for the design.
 */
#include "include/sa_rt.h"

#include <ctype.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SA_NUMBER_BUFFER 64

static const char *orEmpty(const char *value) {
  return value != NULL ? value : "";
}

static void *checkedMalloc(size_t size) {
  void *memory = malloc(size);
  if (memory == NULL) {
    sa_panic("out of memory", "<runtime>", 0);
  }
  return memory;
}

static char *copyString(const char *text) {
  size_t length = strlen(text);
  char *copy = checkedMalloc(length + 1);
  memcpy(copy, text, length + 1);
  return copy;
}

/*
 * Formats a floating point value as the shortest decimal that reads back to
 * the same value in its own precision (double, or float when isFloat):
 *   - fixed notation when the decimal exponent is in [-5, 16], always with at
 *     least one fractional digit (2.0, 0.1, -3.25, 0.00001);
 *   - scientific notation otherwise (1e+20, 1.5e-07);
 *   - inf, -inf and nan for the special values.
 * Fixed notation is laid out from the shortest digits, never reformatted with
 * %f: above 2^53 %f would print the exact binary digits (22960503127702392.0
 * instead of 22960503127702390.0).
 */
static void formatShortest(double value, int isFloat, char *out, size_t size) {
  if (isnan(value)) {
    snprintf(out, size, "nan");
    return;
  }
  if (isinf(value)) {
    snprintf(out, size, value < 0 ? "-inf" : "inf");
    return;
  }

  int maxDigits = isFloat ? 9 : 17;
  char scientific[SA_NUMBER_BUFFER];
  for (int digits = 1; digits <= maxDigits; digits++) {
    snprintf(scientific, sizeof scientific, "%.*e", digits - 1, value);
    int roundTrips = isFloat ? strtof(scientific, NULL) == (float)value
                             : strtod(scientific, NULL) == value;
    if (roundTrips) {
      break;
    }
  }

  const char *exponentText = strchr(scientific, 'e');
  int exponent = exponentText != NULL ? atoi(exponentText + 1) : 0;

  if (exponent < -5 || exponent > 16) {
    snprintf(out, size, "%s", scientific);
    return;
  }

  /* Significant digits of the mantissa, without sign and decimal point. */
  char digitText[SA_NUMBER_BUFFER];
  size_t digitCount = 0;
  for (const char *cursor = scientific; cursor != exponentText; cursor++) {
    if (*cursor >= '0' && *cursor <= '9') {
      digitText[digitCount++] = *cursor;
    }
  }
  /* Trailing zeros are not significant (%.0e of 0.0 still yields "0"). */
  while (digitCount > 1 && digitText[digitCount - 1] == '0') {
    digitCount--;
  }

  size_t length = 0;
  char buffer[SA_NUMBER_BUFFER];
  if (scientific[0] == '-') {
    buffer[length++] = '-';
  }
  if (exponent < 0) {
    buffer[length++] = '0';
    buffer[length++] = '.';
    for (int zero = 0; zero < -exponent - 1; zero++) {
      buffer[length++] = '0';
    }
    memcpy(buffer + length, digitText, digitCount);
    length += digitCount;
  } else {
    size_t integerDigits = (size_t)exponent + 1;
    for (size_t index = 0; index < integerDigits; index++) {
      buffer[length++] = index < digitCount ? digitText[index] : '0';
    }
    buffer[length++] = '.';
    if (digitCount > integerDigits) {
      memcpy(buffer + length, digitText + integerDigits,
             digitCount - integerDigits);
      length += digitCount - integerDigits;
    } else {
      buffer[length++] = '0';
    }
  }
  buffer[length] = '\0';
  snprintf(out, size, "%s", buffer);
}

void sa_print_int(int64_t value) { printf("%" PRId64 "\n", value); }

void sa_print_double(double value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 0, buffer, sizeof buffer);
  puts(buffer);
}

void sa_print_float(float value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 1, buffer, sizeof buffer);
  puts(buffer);
}

void sa_print_string(const char *value) { puts(orEmpty(value)); }

void sa_write_int(int64_t value) { printf("%" PRId64, value); }

void sa_write_double(double value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 0, buffer, sizeof buffer);
  fputs(buffer, stdout);
}

void sa_write_float(float value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 1, buffer, sizeof buffer);
  fputs(buffer, stdout);
}

void sa_write_string(const char *value) { fputs(orEmpty(value), stdout); }

/* stderr lines come after everything printed to stdout before them. */
static void eprintText(const char *text) {
  fflush(stdout);
  fprintf(stderr, "%s\n", text);
}

void sa_eprint_int(int64_t value) {
  char buffer[SA_NUMBER_BUFFER];
  snprintf(buffer, sizeof buffer, "%" PRId64, value);
  eprintText(buffer);
}

void sa_eprint_double(double value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 0, buffer, sizeof buffer);
  eprintText(buffer);
}

void sa_eprint_float(float value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 1, buffer, sizeof buffer);
  eprintText(buffer);
}

void sa_eprint_string(const char *value) { eprintText(orEmpty(value)); }

int64_t sa_read_int(void) {
  int c;
  do {
    c = getchar();
  } while (c != EOF && isspace(c));
  int negative = 0;
  if (c == '+' || c == '-') {
    int sign = c;
    c = getchar();
    if (c == EOF || !isdigit(c)) {
      /* A sign without digits is not a number: only one character can be
       * pushed back, so the sign stays consumed (like scanf) */
      if (c != EOF) {
        ungetc(c, stdin);
      }
      return 0;
    }
    negative = sign == '-';
  }
  if (c == EOF || !isdigit(c)) {
    if (c != EOF) {
      ungetc(c, stdin);
    }
    return 0;
  }
  /* Accumulated as a negative number, so INT64_MIN fits; saturates */
  int64_t value = 0;
  while (c != EOF && isdigit(c)) {
    int digit = c - '0';
    if (value < (INT64_MIN + digit) / 10) {
      value = INT64_MIN;
    } else {
      value = value * 10 - digit;
    }
    c = getchar();
  }
  if (c != EOF) {
    ungetc(c, stdin);
  }
  if (negative) {
    return value;
  }
  return value == INT64_MIN ? INT64_MAX : -value;
}

char *sa_read_all(void) {
  size_t capacity = 256;
  size_t length = 0;
  char *buffer = checkedMalloc(capacity);
  size_t count;
  while ((count = fread(buffer + length, 1, capacity - 1 - length, stdin)) >
         0) {
    length += count;
    if (length == capacity - 1) {
      char *grown = realloc(buffer, capacity * 2);
      if (grown == NULL) {
        free(buffer);
        sa_panic("out of memory", "<runtime>", 0);
      }
      buffer = grown;
      capacity *= 2;
    }
  }
  buffer[length] = '\0';
  return buffer;
}

_Noreturn void sa_exit(int64_t status) {
  fflush(stdout);
  exit((int)status);
}

char *sa_int_to_str(int64_t value) {
  char buffer[SA_NUMBER_BUFFER];
  snprintf(buffer, sizeof buffer, "%" PRId64, value);
  return copyString(buffer);
}

char *sa_double_to_str(double value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 0, buffer, sizeof buffer);
  return copyString(buffer);
}

char *sa_float_to_str(float value) {
  char buffer[SA_NUMBER_BUFFER];
  formatShortest(value, 1, buffer, sizeof buffer);
  return copyString(buffer);
}

char *sa_str_concat(const char *left, const char *right) {
  left = orEmpty(left);
  right = orEmpty(right);
  size_t leftLength = strlen(left);
  size_t rightLength = strlen(right);
  char *result = checkedMalloc(leftLength + rightLength + 1);
  memcpy(result, left, leftLength);
  memcpy(result + leftLength, right, rightLength + 1);
  return result;
}

int64_t sa_str_compare(const char *left, const char *right) {
  int order = strcmp(orEmpty(left), orEmpty(right));
  return (order > 0) - (order < 0);
}

// sa_panic with a printf-formatted message
static _Noreturn void panicf(const char *file, int64_t line, const char *format,
                             ...) __attribute__((format(printf, 3, 4)));

static _Noreturn void panicf(const char *file, int64_t line, const char *format,
                             ...) {
  char message[256];
  va_list arguments;
  va_start(arguments, format);
  vsnprintf(message, sizeof message, format, arguments);
  va_end(arguments);
  sa_panic(message, file, line);
}

char *sa_fmt_fixed(double value, int64_t digits, const char *file,
                   int64_t line) {
  if (digits < 0 || digits > INT_MAX) {
    panicf(file, line, "fmt_fixed: digits %" PRId64 " out of range", digits);
  }
  int length = snprintf(NULL, 0, "%.*f", (int)digits, value);
  if (length < 0) {
    sa_panic("out of memory", "<runtime>", 0);
  }
  char *result = checkedMalloc((size_t)length + 1);
  snprintf(result, (size_t)length + 1, "%.*f", (int)digits, value);
  return result;
}

double sa_sqrt(double value) { return sqrt(value); }

float sa_sqrtf(float value) { return sqrtf(value); }

int64_t sa_str_len(const char *value) {
  return (int64_t)strlen(orEmpty(value));
}

int64_t sa_str_char_at(const char *value, int64_t index, const char *file,
                       int64_t line) {
  value = orEmpty(value);
  int64_t length = (int64_t)strlen(value);
  if (index < 0 || index >= length) {
    panicf(file, line,
           "char_at: index %" PRId64 " out of range for length %" PRId64, index,
           length);
  }
  return (unsigned char)value[index];
}

char *sa_substr(const char *value, int64_t start, int64_t count,
                const char *file, int64_t line) {
  value = orEmpty(value);
  int64_t length = (int64_t)strlen(value);
  // count > length - start, not start + count > length: no overflow
  if (start < 0 || count < 0 || start > length || count > length - start) {
    panicf(file, line,
           "substr: start %" PRId64 " and count %" PRId64
           " out of range for length %" PRId64,
           start, count, length);
  }
  char *result = checkedMalloc((size_t)count + 1);
  memcpy(result, value + start, (size_t)count);
  result[count] = '\0';
  return result;
}

char *sa_chr(int64_t byte, const char *file, int64_t line) {
  if (byte < 1 || byte > 255) {
    panicf(file, line, "chr: byte %" PRId64 " out of range 1..255", byte);
  }
  char *result = checkedMalloc(2);
  result[0] = (char)(unsigned char)byte;
  result[1] = '\0';
  return result;
}

_Noreturn void sa_panic(const char *message, const char *file, int64_t line) {
  fflush(stdout);
  // The location is printed only when it is known: no file -> no location,
  // no line (<= 0) -> the file alone
  if (file == NULL || *file == '\0') {
    fprintf(stderr, "panic: %s\n", orEmpty(message));
  } else if (line <= 0) {
    fprintf(stderr, "%s: panic: %s\n", file, orEmpty(message));
  } else {
    fprintf(stderr, "%s:%" PRId64 ": panic: %s\n", file, line,
            orEmpty(message));
  }
  exit(SA_RT_PANIC_EXIT);
}
