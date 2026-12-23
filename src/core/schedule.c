#include "schedule.h"

#include <math.h>

#define NEVER INT64_MIN

static int64_t slot(double now, int period) { return (int64_t)floor(now / period); }

void schedule_init(schedule_t *s) {
    *s = (schedule_t){0};
    schedule_force(s);
}

void schedule_set(schedule_t *s, int source, int period) {
    if (s->period[source] == period) return;
    s->period[source] = (uint16_t)period;
    s->done[source] = NEVER;
}

void schedule_force(schedule_t *s) {
    for (int i = 0; i < SCHEDULE_MAX; i++) s->done[i] = NEVER;
}

unsigned schedule_due(schedule_t *s, double now) {
    unsigned due = 0;
    for (int i = 0; i < SCHEDULE_MAX; i++) {
        if (!s->period[i]) continue;
        int64_t k = slot(now, s->period[i]);
        if (k == s->done[i]) continue;  // "different", not "later": a clock set back must not stall us
        s->done[i] = k;
        due |= 1u << i;
    }
    return due;
}

double schedule_wait(const schedule_t *s, double now) {
    double next = INFINITY;
    for (int i = 0; i < SCHEDULE_MAX; i++) {
        if (!s->period[i]) continue;
        int64_t k = slot(now, s->period[i]);
        if (k != s->done[i]) return 0;
        next = fmin(next, (double)(k + 1) * s->period[i]);
    }
    return isinf(next) ? -1 : next - now;
}
