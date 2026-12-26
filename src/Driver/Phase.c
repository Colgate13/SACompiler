#include "./includes/Phase.h"

#include <stdarg.h>
#include <stdio.h>

static double elapsedMs(const struct timespec *from) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (double)(now.tv_sec - from->tv_sec) * 1e3 +
         (double)(now.tv_nsec - from->tv_nsec) / 1e6;
}

void phaseLogInit(PhaseLog *log, int verbose, int timing) {
  log->verbose = verbose;
  log->timing = timing;
  log->count = 0;
  log->current = NULL;
  clock_gettime(CLOCK_MONOTONIC, &log->created);
  log->started = log->created;
}

void phaseNote(const PhaseLog *log, const char *format, ...) {
  if (!log->verbose) {
    return;
  }
  va_list args;
  va_start(args, format);
  fprintf(stderr, "[SACompiler] ");
  vfprintf(stderr, format, args);
  fprintf(stderr, "\n");
  va_end(args);
}

void phaseBegin(PhaseLog *log, const char *name) {
  log->current = name;
  clock_gettime(CLOCK_MONOTONIC, &log->started);
  phaseNote(log, "%s: start", name);
}

void phaseEnd(PhaseLog *log) {
  if (log->current == NULL) {
    return;
  }
  double ms = elapsedMs(&log->started);
  phaseNote(log, "%s: done (%.3f ms)", log->current, ms);
  if (log->count < PHASE_MAX) {
    log->names[log->count] = log->current;
    log->milliseconds[log->count] = ms;
    log->count++;
  }
  log->current = NULL;
}

void phaseReport(const PhaseLog *log) {
  if (!log->timing) {
    return;
  }
  fprintf(stderr, "%-10s %12s\n", "phase", "time (ms)");
  for (int i = 0; i < log->count; i++) {
    fprintf(stderr, "%-10s %12.3f\n", log->names[i], log->milliseconds[i]);
  }
  fprintf(stderr, "%-10s %12.3f\n", "total", elapsedMs(&log->created));
}
