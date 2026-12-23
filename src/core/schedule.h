// schedule: which sources are due, and how long the engine may sleep. Every period is
// anchored to the same clock, so sources with different periods share wake-ups instead of
// causing their own.
#pragma once
#include <stdint.h>

#define SCHEDULE_MAX 24

typedef struct {
    uint16_t period[SCHEDULE_MAX];  // seconds, 0: off
    int64_t done[SCHEDULE_MAX];     // the period the source was last collected in
} schedule_t;

void schedule_init(schedule_t *s);
void schedule_set(schedule_t *s, int source, int period);  // a source that is switched on is due at once
void schedule_force(schedule_t *s);                        // everything is due at once
unsigned schedule_due(schedule_t *s, double now);          // bit per source; marks them as collected
double schedule_wait(const schedule_t *s, double now);     // seconds until something is due, -1: never
