// culprit: decides when it is worth finding out who keeps the CPU busy. A look reads every
// process and costs millions of instructions, so there are none while little goes on, and
// fewer the longer nothing changes.
#pragma once
#include "apps.h"

#include <stdint.h>

typedef struct {
    float cpu;           // share of all cores, smoothed over half a minute
    int asking;          // a look has taken stock, and the next one will have an answer
    // The rest is private.
    int cores, step;     // step: how far we have backed off
    double floor_since;  // a core's worth of load since then, 0: no
    double looked, busy; // the last look, and the seconds of CPU used since
    float level;         // cpu at the last look
    int64_t minute;      // of the last reading
    char name[APP_NAME]; // the last answer
    float used;          // and its cores
} culprit_t;             // starts as all zeros

// Takes every reading of the CPU; span: the seconds it stands for. Returns 1 when it is time
// to look. `now` never jumps, `unix_now` is the time of day.
int culprit_reading(culprit_t *c, double now, double unix_now, double span, float cpu, int cores);

// The average number of cores in use since the last look.
float culprit_busy(const culprit_t *c, double now);

// Takes the answer of a look, "" if there was none. Returns how many whole minutes before
// the current one it names, counting back; 0: none. An app that has quit is not in any
// answer: if this one explains less than half of the load, it becomes the one before.
int culprit_answer(culprit_t *c, double now, double unix_now, char name[APP_NAME], float *cores);
