#define _POSIX_C_SOURCE 200809L
#include <errno.h>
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
// line in two: wrong line numbers, and a token cut at the split)
char *readLine(FILE *file) {
  char *line = NULL;
  size_t capacity = 0;
  errno = 0;
  if (getline(&line, &capacity, file) < 0) {
    free(line);
    if (errno == ENOMEM) {
      fprintf(stderr, "Error: Memory allocation failed\n");
      exit(1);
    }
    return NULL;
  }
  return line;
}
