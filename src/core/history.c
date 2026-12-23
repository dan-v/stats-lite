#include "history.h"

#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

// ---- The file ----------------------------------------------------------------------
#define MAGIC 0x53544c48u  // "STLH"
#define VERSION 1

typedef _Float16 half_t;

typedef struct {
    uint32_t minute;  // unix minute, 0: never used
    half_t avg[H_COUNT], peak[H_COUNT];  // NaN: not sampled
    half_t top_cores;
    char top[22];
} slot_t;

typedef struct {
    uint32_t magic, version, series, minutes;
    slot_t slot[HISTORY_MINUTES];
} file_t;

// Half floats reach 65504, so rates are stored in MB/s.
static const float kUnit[H_COUNT] = {[H_CPU] = 1,         [H_CPU_SYSTEM] = 1,   [H_GPU] = 1,          [H_MEMORY] = 1,
                                     [H_NET_IN] = 1e6f,   [H_NET_OUT] = 1e6f,   [H_DISK_READ] = 1e6f, [H_DISK_WRITE] = 1e6f,
                                     [H_POWER] = 1,       [H_TEMPERATURE] = 1};

static file_t *g_file;
static int g_fd = -1;

static file_t *map_file(const char *path) {
    g_fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (g_fd < 0) return NULL;
    struct stat st;
    if (flock(g_fd, LOCK_EX | LOCK_NB) == 0 && fstat(g_fd, &st) == 0 &&
        (st.st_size == sizeof(file_t) || ftruncate(g_fd, sizeof(file_t)) == 0)) {
        void *p = mmap(NULL, sizeof(file_t), PROT_READ | PROT_WRITE, MAP_SHARED, g_fd, 0);
        if (p != MAP_FAILED) return p;
    }
    close(g_fd);
    g_fd = -1;
    return NULL;
}

// ---- Live values and the minute in progress ------------------------------------------
static struct {
    float bin[LIVE_SECONDS];  // value during second k in bin[k % LIVE_SECONDS]
    int64_t end;              // bins before this second are filled
} g_live[H_COUNT];

static uint32_t g_minute;
static uint32_t g_version;  // counts files and finished minutes
static struct { double sum, weight; float peak; } g_part[H_COUNT];

void history_open(const char *path) {
    g_version++;
    history_close();
    g_file = path ? map_file(path) : NULL;
    if (!g_file) g_file = calloc(1, sizeof(file_t));
    if (g_file->magic != MAGIC || g_file->version != VERSION || g_file->series != H_COUNT || g_file->minutes != HISTORY_MINUTES) {
        memset(g_file, 0, sizeof(file_t));
        g_file->magic = MAGIC;
        g_file->version = VERSION;
        g_file->series = H_COUNT;
        g_file->minutes = HISTORY_MINUTES;
    }
    memset(g_live, 0, sizeof g_live);
    memset(g_part, 0, sizeof g_part);
    g_minute = 0;
}

static slot_t *slot_for(uint32_t minute) {  // the minute's slot, started over if it holds an older one
    slot_t *s = &g_file->slot[minute % HISTORY_MINUTES];
    if (s->minute != minute) {
        memset(s, 0, sizeof *s);
        for (int i = 0; i < H_COUNT; i++) s->avg[i] = s->peak[i] = (half_t)NAN;
        s->minute = minute;
    }
    return s;
}

static void finish_minute(void) {
    g_version++;
    slot_t *s = NULL;
    for (int i = 0; i < H_COUNT; i++) {
        if (g_part[i].weight <= 0) continue;
        if (!s) s = slot_for(g_minute);
        s->avg[i] = (half_t)(g_part[i].sum / g_part[i].weight / kUnit[i]);
        s->peak[i] = (half_t)(g_part[i].peak / kUnit[i]);
    }
    memset(g_part, 0, sizeof g_part);
}

void history_close(void) {
    if (!g_file) return;
    finish_minute();
    if (g_fd >= 0) {
        munmap(g_file, sizeof(file_t));
        close(g_fd);
        g_fd = -1;
    } else {
        free(g_file);
    }
    g_file = NULL;
}

void history_add(series_t s, double now, double unix_now, double span, float v) {
    if (!isfinite(v) || !g_file) return;
    int64_t end = llround(now), start = MIN(llround(now - span), end - 1);
    for (int64_t k = MAX(g_live[s].end, end - LIVE_SECONDS); k < start; k++) g_live[s].bin[k % LIVE_SECONDS] = NAN;
    for (int64_t k = MAX(start, end - LIVE_SECONDS); k < end; k++) g_live[s].bin[k % LIVE_SECONDS] = v;
    g_live[s].end = end;

    uint32_t minute = (uint32_t)(unix_now / 60);
    if (minute != g_minute) {
        finish_minute();
        g_minute = minute;
    }
    double weight = MAX(MIN(span, 60), 0.001);
    g_part[s].peak = g_part[s].weight > 0 ? MAX(g_part[s].peak, v) : v;
    g_part[s].sum += v * weight;
    g_part[s].weight += weight;
}

// ---- Reading -------------------------------------------------------------------------
static float live_at(series_t s, int64_t second) {
    return second < 0 || second >= g_live[s].end || second < g_live[s].end - LIVE_SECONDS ? NAN : g_live[s].bin[second % LIVE_SECONDS];
}

static float minute_at(series_t s, int64_t minute, float *peak) {
    *peak = NAN;
    if (minute == g_minute && g_part[s].weight > 0) {
        *peak = g_part[s].peak;
        return (float)(g_part[s].sum / g_part[s].weight);
    }
    if (minute <= 0 || !g_file) return NAN;
    const slot_t *m = &g_file->slot[minute % HISTORY_MINUTES];
    if (m->minute != minute) return NAN;
    *peak = (float)m->peak[s] * kUnit[s];
    return (float)m->avg[s] * kUnit[s];
}

// Between two values that sit in the middle of their second or minute.
static float between(float a, float b, float t) { return isnan(a) || isnan(b) ? (t < 0.5f ? a : b) : a + (b - a) * t; }

// The seconds from `first` on, in one piece. NaN where there is no value.
static void live_copy(series_t s, int64_t first, int n, float *out) {
    int64_t from = MAX(MAX(first, 0), g_live[s].end - LIVE_SECONDS), to = MIN(first + n, g_live[s].end);
    if (from >= to) from = to = first;
    for (int i = 0; i < (int)(from - first); i++) out[i] = NAN;
    for (int64_t k = from; k < to;) {
        int at = (int)(k % LIVE_SECONDS), run = (int)MIN(to - k, LIVE_SECONDS - at);
        memcpy(out + (k - first), g_live[s].bin + at, (size_t)run * sizeof *out);
        k += run;
    }
    for (int i = (int)(to - first); i < n; i++) out[i] = NAN;
}

// The two widths in use have loops of their own, which the compiler turns into vectors.
static void pairs(const float *v, float *out, int n) {  // one column per two seconds
    for (int i = 0; i < n; i++) {
        float a = v[2 * i], b = v[2 * i + 1], mean = (a + b) / 2;
        a = isnan(a) ? b : a;
        out[i] = isnan(mean) ? a : mean;
    }
}

static void halves(const float *v, float *out, int n) {  // two columns per second, a quarter and three quarters of the way to the next
    for (int i = 0; i < n / 2; i++) {
        float a = v[i], b = v[i + 1], early = a + (b - a) * 0.25f, late = a + (b - a) * 0.75f;
        out[2 * i] = isnan(early) ? a : early;
        out[2 * i + 1] = isnan(late) ? b : late;
    }
}

void history_live(series_t s, double now, double width, float *out, int n) {
    float v[2 * LIVE_SECONDS];
    int64_t end = llround(now);
    if (width == 2 && n <= LIVE_SECONDS) {
        live_copy(s, (((end - 1) >> 1) - (n - 1)) * 2, 2 * n, v);
        pairs(v, out, n);
        return;
    }
    if (width == 0.5 && n % 2 == 0 && n <= 2 * LIVE_SECONDS) {
        live_copy(s, end - 1 - n / 2, n / 2 + 1, v);
        halves(v, out, n);
        return;
    }
    int64_t last = (int64_t)floor((double)(end - 1) / width);
    for (int i = 0; i < n; i++) {
        double from = (double)(last - (n - 1) + i) * width;
        if (width < 1) {  // several columns per second: a slope from one value to the next
            double at = from + width / 2 - 0.5;
            int64_t k = (int64_t)floor(at);
            out[i] = between(live_at(s, k), live_at(s, MIN(k + 1, end - 1)), (float)(at - (double)k));
            continue;
        }
        float sum = 0;
        int count = 0;
        for (int64_t k = (int64_t)from; k < (int64_t)(from + width); k++) {
            float v = live_at(s, k);
            if (!isnan(v)) sum += v, count++;
        }
        out[i] = count ? sum / (float)count : NAN;
    }
}

static void minutes_from(series_t s, double unix_now, int minutes, float *avg, float *peak, int n, int first) {
    int64_t end = (int64_t)(unix_now / 60) + 1, start = end - minutes;
    double width = (double)minutes / n;
    for (int i = first; i < n; i++) {
        if (width < 1) {
            double at = (i + 0.5) * width - 0.5;
            int64_t k = (int64_t)floor(at);
            float pa, pb, a = minute_at(s, start + MAX(k, 0), &pa), b = minute_at(s, MIN(start + k + 1, end - 1), &pb);
            avg[i] = between(a, b, (float)(at - (double)k));
            peak[i] = between(pa, pb, (float)(at - (double)k));
            continue;
        }
        float sum = 0, high = NAN, p;
        int count = 0;
        for (int64_t k = start + (int64_t)(i * width); k < start + (int64_t)((i + 1) * width); k++) {
            float v = minute_at(s, k, &p);
            if (isnan(v)) continue;
            sum += v;
            high = count++ ? MAX(high, p) : p;
        }
        avg[i] = count ? sum / (float)count : NAN;
        peak[i] = high;
    }
}

void history_minutes(series_t s, double unix_now, int minutes, float *avg, float *peak, int n) {
    minutes_from(s, unix_now, minutes, avg, peak, n, 0);
}

void history_minutes_again(series_t s, double unix_now, int minutes, float *avg, float *peak, int n, history_stamp_t *stamp) {
    history_stamp_t now = {(int64_t)(unix_now / 60), g_version, (int)s + 1, minutes, n};
    int same = stamp->minute == now.minute && stamp->version == now.version && stamp->series == now.series && stamp->minutes == minutes && stamp->n == n;
    // Only the minute in progress changes, and the columns that slope to it.
    minutes_from(s, unix_now, minutes, avg, peak, n, same ? MAX(0, n - 2 - 2 * n / minutes) : 0);
    *stamp = now;
}

double history_total(series_t s, double from_unix, double to_unix) {
    // All but the minute in progress stays the same until that one is over.
    static struct { int64_t from, to; uint32_t minute, version; double sum; } known[H_COUNT];
    int64_t to = (int64_t)(to_unix / 60), from = MAX((int64_t)(from_unix / 60), to - HISTORY_MINUTES + 1);
    if (known[s].from != from || known[s].to != to || known[s].minute != g_minute || known[s].version != g_version) {
        double sum = 0;
        for (int64_t k = from; k <= to; k++) {
            float peak, v = k == g_minute ? NAN : minute_at(s, k, &peak);
            if (!isnan(v)) sum += v * 60;
        }
        known[s].from = from, known[s].to = to, known[s].minute = g_minute, known[s].version = g_version;
        known[s].sum = sum;
    }
    float peak, v = g_minute >= from && g_minute <= to ? minute_at(s, g_minute, &peak) : NAN;
    return known[s].sum + (isnan(v) ? 0 : v * g_part[s].weight);
}

// ---- Who did it ------------------------------------------------------------------------
void history_set_top(double unix_time, const char *name, float cores) {
    if (!g_file) return;
    slot_t *s = slot_for((uint32_t)(unix_time / 60));
    strlcpy(s->top, name, sizeof s->top);
    s->top_cores = (half_t)cores;
}

int history_top(double from_unix, double to_unix, char *name, size_t cap, float *cores) {
    const slot_t *best = NULL;
    int64_t to = (int64_t)(to_unix / 60);
    for (int64_t k = MAX((int64_t)(from_unix / 60), to - HISTORY_MINUTES + 1); k <= to && g_file; k++) {
        const slot_t *s = &g_file->slot[k % HISTORY_MINUTES];
        if (k > 0 && s->minute == k && s->top[0] && (!best || s->top_cores > best->top_cores)) best = s;
    }
    if (!best) return 0;
    strlcpy(name, best->top, MIN(cap, sizeof best->top));
    *cores = best->top_cores;
    return 1;
}
