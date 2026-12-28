#include "./includes/Config.h"
#include "../Error/includes/Error.h"
#include "../Lexical/includes/Utils.h"

#include <ctype.h>
#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#define CONFIG_COMPONENT "Config"
#define CONFIG_MAX_CHOICES 8

typedef enum { CONFIG_INT, CONFIG_BOOL } ConfigKind;

typedef struct ConfigKey {
  const char *name;
  ConfigKind kind;
  size_t offset; // offset of the int field in CompilerConfig
  int defaultValue;
  // CONFIG_INT: allowed values, either listed (choiceCount > 0) or a range
  int choices[CONFIG_MAX_CHOICES];
  int choiceCount;
  int min;
  int max;
  const char *description;
} ConfigKey;

static const ConfigKey configKeys[] = {
    {"int.bits",
     CONFIG_INT,
     offsetof(CompilerConfig, intBits),
     32,
     {8, 16, 32, 64},
     4,
     0,
     0,
     "width in bits of the `int` type"},
    {"double.bits",
     CONFIG_INT,
     offsetof(CompilerConfig, doubleBits),
     64,
     {32, 64},
     2,
     0,
     0,
     "width in bits of the `double` type (32 = IEEE single, 64 = IEEE double)"},
    {"checks.div_zero",
     CONFIG_BOOL,
     offsetof(CompilerConfig, checkDivZero),
     1,
     {0},
     0,
     0,
     1,
     "panic with file:line on integer division or modulo by zero"},
    {"opt.level",
     CONFIG_INT,
     offsetof(CompilerConfig, optLevel),
     0,
     {0},
     0,
     0,
     3,
     "LLVM optimization level"},
};

#define CONFIG_KEY_COUNT (sizeof configKeys / sizeof configKeys[0])

static int *field(CompilerConfig *config, const ConfigKey *key) {
  return (int *)((char *)config + key->offset);
}

static const int *constField(const CompilerConfig *config,
                             const ConfigKey *key) {
  return (const int *)((const char *)config + key->offset);
}

void configDefaults(CompilerConfig *config) {
  memset(config, 0, sizeof *config);
  for (size_t i = 0; i < CONFIG_KEY_COUNT; i++) {
    *field(config, &configKeys[i]) = configKeys[i].defaultValue;
  }
}

static const ConfigKey *findKey(const char *name) {
  for (size_t i = 0; i < CONFIG_KEY_COUNT; i++) {
    if (strcmp(configKeys[i].name, name) == 0) {
      return &configKeys[i];
    }
  }
  return NULL;
}

// Writes the allowed values of `key` ("8, 16, 32, 64", "0..3", "true, false")
static void describeValues(const ConfigKey *key, char *out, size_t size) {
  if (key->kind == CONFIG_BOOL) {
    snprintf(out, size, "true, false");
    return;
  }
  if (key->choiceCount == 0) {
    snprintf(out, size, "%d..%d", key->min, key->max);
    return;
  }
  size_t used = 0;
  out[0] = '\0';
  for (int i = 0; i < key->choiceCount && used < size; i++) {
    used += (size_t)snprintf(out + used, size - used, "%s%d", i ? ", " : "",
                             key->choices[i]);
  }
}

static void describeKeys(char *out, size_t size) {
  size_t used = 0;
  out[0] = '\0';
  for (size_t i = 0; i < CONFIG_KEY_COUNT && used < size; i++) {
    used += (size_t)snprintf(out + used, size - used, "%s%s", i ? ", " : "",
                             configKeys[i].name);
  }
}

// Accepts plain decimal digits only: no sign, no leading zeros ("0" itself is
// fine), so "+32", "032" and " 32" are rejected like any other spelling that
// is not in the documented list.
static int parseInt(const char *text, int *out) {
  size_t length = strlen(text);
  if (length == 0 || length > 7 || (text[0] == '0' && length > 1)) {
    return -1;
  }
  int value = 0;
  for (size_t i = 0; i < length; i++) {
    if (!isdigit((unsigned char)text[i])) {
      return -1;
    }
    value = value * 10 + (text[i] - '0');
  }
  *out = value;
  return 0;
}

static int valueAllowed(const ConfigKey *key, int value) {
  if (key->choiceCount == 0) {
    return value >= key->min && value <= key->max;
  }
  for (int i = 0; i < key->choiceCount; i++) {
    if (key->choices[i] == value) {
      return 1;
    }
  }
  return 0;
}

// Copy of `text` for a diagnostic: control bytes (a CR inside a value, an
// escape sequence) become \xHH instead of moving the terminal cursor
static char *escapeControl(const char *text) {
  char *out = malloc(strlen(text) * 4 + 1);
  if (out == NULL) {
    fatalError(CONFIG_COMPONENT, "out of memory");
  }
  char *p = out;
  for (const unsigned char *c = (const unsigned char *)text; *c != '\0'; c++) {
    if (*c < 0x20 || *c == 0x7F) {
      p += sprintf(p, "\\x%02X", *c);
    } else {
      *p++ = (char)*c;
    }
  }
  *p = '\0';
  return out;
}

static void reportInvalidValue(const char *origin, const char *value,
                               const char *name, const char *allowed) {
  char *shownValue = escapeControl(value);
  char *shownName = escapeControl(name);
  reportError(CONFIG_COMPONENT,
              "%s: invalid value '%s' for '%s' (expected one of: %s)", origin,
              shownValue, shownName, allowed);
  free(shownValue);
  free(shownName);
}

int configSet(CompilerConfig *config, const char *name, const char *value,
              const char *origin) {
  const ConfigKey *key = findKey(name);
  if (key == NULL) {
    char keys[256];
    describeKeys(keys, sizeof keys);
    char *shownName = escapeControl(name);
    reportError(CONFIG_COMPONENT, "%s: unknown key '%s' (valid keys: %s)",
                origin, shownName, keys);
    free(shownName);
    return -1;
  }

  char allowed[128];
  describeValues(key, allowed, sizeof allowed);

  int parsed = 0;
  if (key->kind == CONFIG_BOOL) {
    if (strcmp(value, "true") == 0) {
      parsed = 1;
    } else if (strcmp(value, "false") == 0) {
      parsed = 0;
    } else {
      reportInvalidValue(origin, value, name, allowed);
      return -1;
    }
  } else if (parseInt(value, &parsed) != 0 || !valueAllowed(key, parsed)) {
    reportInvalidValue(origin, value, name, allowed);
    return -1;
  }

  *field(config, key) = parsed;
  return 0;
}

static char *trim(char *text) {
  while (isspace((unsigned char)*text)) {
    text++;
  }
  char *end = text + strlen(text);
  while (end > text && isspace((unsigned char)end[-1])) {
    *--end = '\0';
  }
  return text;
}

// Splits "key = value" in place. Returns -1 when there is no '=' or a side is
// empty.
static int splitSetting(char *text, char **key, char **value) {
  char *equals = strchr(text, '=');
  if (equals == NULL) {
    return -1;
  }
  *equals = '\0';
  *key = trim(text);
  *value = trim(equals + 1);
  return (**key == '\0' || **value == '\0') ? -1 : 0;
}

int configApplyInline(CompilerConfig *config, const char *setting) {
  size_t originSize = strlen(setting) + 4;
  char *origin = malloc(originSize);
  if (origin == NULL) {
    fatalError(CONFIG_COMPONENT, "out of memory");
  }
  snprintf(origin, originSize, "-C %s", setting);

  char *copy = strdup(setting);
  if (copy == NULL) {
    fatalError(CONFIG_COMPONENT, "out of memory");
  }
  char *key = NULL;
  char *value = NULL;
  int status = 0;
  if (splitSetting(copy, &key, &value) != 0) {
    reportError(CONFIG_COMPONENT,
                "%s: expected 'key=value' (run 'SACompiler -C help' for the "
                "list of keys)",
                origin);
    status = -1;
  } else {
    status = configSet(config, key, value, origin);
  }
  free(copy);
  free(origin);
  return status;
}

int configLoadFile(CompilerConfig *config, const char *path) {
  FILE *file = fopen(path, "r");
  if (file == NULL) {
    reportError(CONFIG_COMPONENT, "cannot open config file '%s': %s", path,
                strerror(errno));
    return -1;
  }
  struct stat info;
  if (fstat(fileno(file), &info) == 0 && S_ISDIR(info.st_mode)) {
    reportError(CONFIG_COMPONENT, "config file '%s' is a directory", path);
    fclose(file);
    return -1;
  }

  // Lines have no length limit; the origin ("file:line") is built per line
  size_t originSize = strlen(path) + 24;
  char *origin = malloc(originSize);
  if (origin == NULL) {
    fatalError(CONFIG_COMPONENT, "out of memory");
  }

  // Same line reader as source files: LF, CRLF and CR-only line ends, and
  // reading stops at a NUL byte (so /dev/zero fails at once)
  char *buffer = NULL;
  size_t length = 0;
  int lineNumber = 0;
  int status = 0;
  while ((buffer = readLine(file, &length)) != NULL) {
    lineNumber++;
    snprintf(origin, originSize, "%s:%d", path, lineNumber);

    if (memchr(buffer, '\0', length) != NULL) {
      reportError(CONFIG_COMPONENT, "%s: NUL byte in config file", origin);
      status = -1;
      free(buffer);
      buffer = NULL;
      break;
    }

    char *line = buffer;
    // A UTF-8 byte order mark at the start of the file is not part of a key
    if (lineNumber == 1 && strncmp(line, "\xEF\xBB\xBF", 3) == 0) {
      line += 3;
    }

    char *comment = strchr(line, '#');
    if (comment != NULL) {
      *comment = '\0';
    }
    char *text = trim(line);
    if (*text == '\0') {
      free(buffer);
      continue;
    }

    char *key = NULL;
    char *value = NULL;
    if (splitSetting(text, &key, &value) != 0) {
      reportError(CONFIG_COMPONENT, "%s: expected 'key = value'", origin);
      status = -1;
      free(buffer);
      continue;
    }
    if (configSet(config, key, value, origin) != 0) {
      status = -1;
    }
    free(buffer);
  }
  if (ferror(file)) {
    reportError(CONFIG_COMPONENT, "cannot read config file '%s': %s", path,
                strerror(errno));
    status = -1;
  }

  free(buffer);
  free(origin);
  fclose(file);
  return status;
}

static void formatValue(const ConfigKey *key, int value, char *out,
                        size_t size) {
  if (key->kind == CONFIG_BOOL) {
    snprintf(out, size, "%s", value ? "true" : "false");
  } else {
    snprintf(out, size, "%d", value);
  }
}

void configPrint(const CompilerConfig *config, FILE *out) {
  char value[32];
  for (size_t i = 0; i < CONFIG_KEY_COUNT; i++) {
    formatValue(&configKeys[i], *constField(config, &configKeys[i]), value,
                sizeof value);
    fprintf(out, "%s = %s\n", configKeys[i].name, value);
  }
}

void configPrintHelp(FILE *out) {
  char allowed[128];
  char value[32];
  fprintf(out, "Configuration keys (-C key=value, or 'key = value' lines in "
               "--config <file>):\n\n");
  for (size_t i = 0; i < CONFIG_KEY_COUNT; i++) {
    describeValues(&configKeys[i], allowed, sizeof allowed);
    formatValue(&configKeys[i], configKeys[i].defaultValue, value,
                sizeof value);
    fprintf(out, "  %-16s %s\n  %-16s values: %s; default: %s\n\n",
            configKeys[i].name, configKeys[i].description, "", allowed, value);
  }
}
