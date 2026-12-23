#include "culprit.h"

#include <math.h>
#include <string.h>
#include <sys/param.h>

#define BUSY 0.15f       // of all cores; from here on we want to know who it is
#define QUIET 0.10f
#define STUCK 0.8f       // cores; this much without a break is worth a look on any Mac,
#define STUCK_FOR 300    // after so many seconds
#define CHANGE 0.5f      // cores more or less than at the last look, or
#define CHANGE_PART 0.3f // this part of them, if that is more: somebody came or left
#define GAP 150          // seconds without a reading: the Mac slept

static const uint8_t kMinutes[] = {1, 2, 5};  // between looks
#define LAST_STEP ((int)sizeof kMinutes - 1)

static int64_t minute_of(double unix_time) { return (int64_t)floor(unix_time / 60); }

static int stuck(const culprit_t *c, double now) { return c->floor_since > 0 && now - c->floor_since >= STUCK_FOR; }

int culprit_reading(culprit_t *c, double now, double unix_now, double span, float cpu, int cores) {
    if (span > GAP) {  // what happened before belongs to another time
        c->asking = 0;
        c->floor_since = 0;
    }
    c->cores = cores;
    c->cpu += (cpu - c->cpu) * (float)(1 - exp(-span / 30));
    c->busy += cpu * (float)cores * span;

    // Once we are sure, a short dip does not make us start over.
    float load = (stuck(c, now) ? c->cpu : cpu) * (float)cores;
    if (load < STUCK) c->floor_since = 0;
    else if (c->floor_since <= 0) c->floor_since = now;

    // Minutes are what the history keeps, so we look when one has just ended.
    int64_t minute = minute_of(unix_now);
    int ended = minute != c->minute;
    c->minute = minute;
    if (!c->asking) return c->cpu >= BUSY || stuck(c, now);
    if (fabsf(c->cpu - c->level) * (float)cores > MAX(CHANGE, c->level * (float)cores * CHANGE_PART)) c->step = 0;
    return ended && now - c->looked >= kMinutes[c->step] * 60 - 30;
}

float culprit_busy(const culprit_t *c, double now) {
    return c->asking ? (float)(c->busy / MAX(now - c->looked, 0.1)) : c->cpu * (float)c->cores;
}

int culprit_answer(culprit_t *c, double now, double unix_now, char name[APP_NAME], float *cores) {
    char last[APP_NAME];
    float last_used = c->used, load = culprit_busy(c, now);
    int first = !c->asking;  // it covers a time we know nothing about
    strlcpy(last, first ? "" : c->name, sizeof last);
    strlcpy(c->name, first ? "" : name, sizeof c->name);
    c->used = *cores;

    // Below BUSY, apps that take turns at the top are not worth a look a minute.
    if (last[0] && c->name[0] && (c->cpu < BUSY || !strcmp(last, c->name))) c->step = MIN(c->step + 1, LAST_STEP);
    else c->step = 0;

    float left = load - (name[0] ? *cores : 0);
    if (last[0] && strcmp(last, name) && left > load / 2) {
        strlcpy(name, last, APP_NAME);
        *cores = MIN(last_used, left);
    }
    int minutes = first || !name[0] ? 0 : (int)(minute_of(unix_now) - minute_of(unix_now - (now - c->looked)));

    c->asking = first || c->cpu >= QUIET || stuck(c, now);
    c->looked = now;
    c->busy = 0;
    c->level = c->cpu;
    return minutes;
}
