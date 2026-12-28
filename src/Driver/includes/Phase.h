#ifndef PHASE_H
#define PHASE_H

// Phase log for observability: -v prints when each phase starts and ends,
// --time-phases prints a table with the wall time of each phase at the end.
// Everything goes to stderr so stdout stays clean for --dump.

#include <time.h>

#define PHASE_MAX 16

typedef struct PhaseLog {
  int verbose;
  int timing;
  int count;
  const char *names[PHASE_MAX];
  double milliseconds[PHASE_MAX];
  const char *current;
  struct timespec started;
  struct timespec created;
} PhaseLog;

void phaseLogInit(PhaseLog *log, int verbose, int timing);
void phaseBegin(PhaseLog *log, const char *name);
void phaseEnd(PhaseLog *log);
// Prints "[SACompiler] message" to stderr when -v is on
void phaseNote(const PhaseLog *log, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
// Prints the --time-phases table (no-op without it)
void phaseReport(const PhaseLog *log);

#endif
