#include <stdio.h>
#include <stdlib.h>

size_t charCount(FILE *attachFile) {
  size_t count = 0;
  char c;

  while ((c = fgetc(attachFile)) != EOF) {
    count++;
  }

  fseek(attachFile, 0, SEEK_SET);
  return count;
}

// Reads a whole line, whatever its length (a fixed buffer would split a long
// line in two: wrong line numbers, and a token cut at the split). A line ends
// at "\n", "\r\n" or a lone "\r" (old Mac line ends); the terminator is kept.
// *length receives the number of bytes read, which is larger than strlen()
// when the line holds a NUL byte; reading stops after the first NUL byte.
// Returns NULL at end of file.
char *readLine(FILE *file, size_t *length) {
  size_t capacity = 128;
  size_t used = 0;
  char *line = malloc(capacity);
  if (line == NULL) {
    fprintf(stderr, "Error: Memory allocation failed\n");
    exit(1);
  }

  int c;
  while ((c = getc(file)) != EOF) {
    // Room for this byte, a possible "\n" after "\r", and the terminator
    if (used + 3 > capacity) {
      capacity *= 2;
      char *grown = realloc(line, capacity);
      if (grown == NULL) {
        free(line);
        fprintf(stderr, "Error: Memory allocation failed\n");
        exit(1);
      }
      line = grown;
    }
    line[used++] = (char)c;
    // A NUL byte is an error anyway (the caller rejects it): stop here, so a
    // NUL stream without line ends (/dev/zero) is not read without bound
    if (c == '\0' || c == '\n') {
      break;
    }
    if (c == '\r') {
      int next = getc(file);
      if (next == '\n') {
        line[used++] = '\n';
      } else if (next != EOF) {
        ungetc(next, file);
      }
      break;
    }
  }

  if (used == 0) {
    free(line);
    return NULL;
  }
  line[used] = '\0';
  *length = used;
  return line;
}
