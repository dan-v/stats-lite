#include "history.h"

#include "format.h"

#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

// ---- The file ----------------------------------------------------------------------
#define MAGIC 0x53544c48u  // "STLH"
#define VERSION 2      // 1 had no `seconds`; the rest is the same
#define MAX_SECONDS 255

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
    // How long each average was measured. More than 60 when a slow reading reaches back into
    // the minute before. 0: not known (version 1), counts as a whole minute.
    uint8_t seconds[HISTORY_MINUTES][H_COUNT];
} file_t;
#define V1_SIZE offsetof(file_t, seconds)

// Half floats reach 65504, so rates are stored in MB/s.
static const float kUnit[H_COUNT] = {[H_CPU] = 1,         [H_CPU_SYSTEM] = 1,   [H_GPU] = 1,          [H_MEMORY] = 1,
                                     [H_NET_IN] = 1e6f,   [H_NET_OUT] = 1e6f,   [H_DISK_READ] = 1e6f, [H_DISK_WRITE] = 1e6f,
                                     [H_POWER] = 1,       [H_TEMPERATURE] = 1};

static file_t *g_file;
static int g_fd = -1;

// Writes a complete new file beside the old one, then puts it in its place, so that there is
// a good one at any time. Returns the new file, locked, or -1: nothing has changed.
static int replace_file(const char *path, const file_t *f) {
    char beside[PATH_MAX];
    if (snprintf(beside, sizeof beside, "%s.new", path) >= (int)sizeof beside) return -1;
    int fd = open(beside, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0 && write(fd, f, sizeof *f) == sizeof *f &&
        (fcntl(fd, F_FULLFSYNC) == 0 || fsync(fd) == 0) && rename(beside, path) == 0) return fd;
    unlink(beside);
    close(fd);
    return -1;
}

// A version 1 file is replaced by its copy in the new format. If that fails the copy is only
// kept in memory (g_fd is -1); the file stays as it is, and the next start tries again.
static file_t *map_file(const char *path) {
    static const uint32_t v1[] = {MAGIC, 1, H_COUNT, HISTORY_MINUTES};
    uint32_t head[4];
    struct stat st, named;
    g_fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (g_fd < 0) return NULL;
    // By the time we have the lock, another copy may have put a new file in this one's place.
    int ours = flock(g_fd, LOCK_EX | LOCK_NB) == 0 && fstat(g_fd, &st) == 0 && stat(path, &named) == 0 && st.st_ino == named.st_ino;
    if (ours && pread(g_fd, head, sizeof head, 0) == sizeof head && !memcmp(head, v1, sizeof v1)) {
        file_t *f = calloc(1, sizeof *f);
        ssize_t size = MIN(st.st_size, (off_t)V1_SIZE);
        int fd = -1;
        if (f && pread(g_fd, f, (size_t)size, 0) == size) {
            f->version = VERSION;
            fd = replace_file(path, f);
        }
        close(g_fd);
        g_fd = fd;
        if (fd < 0) return f;
        free(f);
        st.st_size = sizeof(file_t);
    }
    if (ours && (st.st_size == sizeof(file_t) || ftruncate(g_fd, sizeof(file_t)) == 0)) {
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
        memset(g_file->seconds[minute % HISTORY_MINUTES], 0, H_COUNT);
        for (int i = 0; i < H_COUNT; i++) s->avg[i] = s->peak[i] = (half_t)NAN;
        s->minute = minute;
    }
    return s;
}

// Average, peak and measured seconds of a minute: what is stored, and for the minute in progress
// what came since. Both exist when the app was started again within a minute.
static float minute_at(series_t s, int64_t minute, float *peak, float *seconds) {
    float avg = NAN;
    *peak = NAN;
    *seconds = 0;
    const slot_t *m = minute > 0 && g_file ? &g_file->slot[minute % HISTORY_MINUTES] : NULL;
    if (m && m->minute == minute && !isnan((float)m->avg[s])) {
        int known = g_file->seconds[minute % HISTORY_MINUTES][s];
        avg = (float)m->avg[s] * kUnit[s];
        *peak = (float)m->peak[s] * kUnit[s];
        *seconds = known ? (float)known : 60;
    }
    if (minute != g_minute || g_part[s].weight <= 0) return avg;
    double sum = g_part[s].sum + (*seconds > 0 ? (double)avg * *seconds : 0), weight = g_part[s].weight + *seconds;
    *peak = fmaxf(*peak, g_part[s].peak);
    *seconds = (float)weight;
    return (float)(sum / weight);
}

static void finish_minute(void) {
    g_version++;
    for (int i = 0; i < H_COUNT; i++) {
        if (g_part[i].weight <= 0) continue;
        float peak, seconds, avg = minute_at((series_t)i, g_minute, &peak, &seconds);
        slot_t *s = slot_for(g_minute);
        s->avg[i] = (half_t)(avg / kUnit[i]);
        s->peak[i] = (half_t)(peak / kUnit[i]);
        g_file->seconds[g_minute % HISTORY_MINUTES][i] = (uint8_t)MAX(1, MIN(lroundf(seconds), MAX_SECONDS));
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
    // With one reading a minute, a few milliseconds decide which minute it falls into. One that
    // covers all of a minute that got none counts for that minute as well.
    slot_t *before = &g_file->slot[(minute - 1) % HISTORY_MINUTES];
    if (span > unix_now - minute * 60.0 + 59 && (before->minute != minute - 1 || isnan((float)before->avg[s]))) {
        before = slot_for(minute - 1);
        before->avg[s] = before->peak[s] = (half_t)(v / kUnit[s]);
        g_file->seconds[(minute - 1) % HISTORY_MINUTES][s] = 60;
        span -= 60;
    }
    double weight = MAX(MIN(span, MAX_SECONDS), 0.001);
    g_part[s].peak = g_part[s].weight > 0 ? MAX(g_part[s].peak, v) : v;
    g_part[s].sum += v * weight;
    g_part[s].weight += weight;
}

// ---- Reading -------------------------------------------------------------------------
static float live_at(series_t s, int64_t second) {
    return second < 0 || second >= g_live[s].end || second < g_live[s].end - LIVE_SECONDS ? NAN : g_live[s].bin[second % LIVE_SECONDS];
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

// The width of the panel's tiles has a loop of its own, which the compiler turns into vectors.
static void pairs(const float *v, float *out, int n) {  // one column per two seconds
    for (int i = 0; i < n; i++) {
        float a = v[2 * i], b = v[2 * i + 1], mean = (a + b) / 2;
        a = isnan(a) ? b : a;
        out[i] = isnan(mean) ? a : mean;
    }
}

void history_live(series_t s, double now, double width, float *out, int n) {
    float v[2 * LIVE_SECONDS];
    int64_t end = llround(now);
    if (width == 1) {  // the seconds themselves
        live_copy(s, end - n, n, out);
        return;
    }
    if (width == 2 && n <= LIVE_SECONDS) {
        live_copy(s, (((end - 1) >> 1) - (n - 1)) * 2, 2 * n, v);
        pairs(v, out, n);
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
            float second = live_at(s, k);
            if (!isnan(second)) sum += second, count++;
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
            float pa, pb, w, a = minute_at(s, start + MAX(k, 0), &pa, &w), b = minute_at(s, MIN(start + k + 1, end - 1), &pb, &w);
            avg[i] = between(a, b, (float)(at - (double)k));
            peak[i] = between(pa, pb, (float)(at - (double)k));
            continue;
        }
        float sum = 0, seconds = 0, high = NAN, p, w;
        for (int64_t k = start + (int64_t)(i * width); k < start + (int64_t)((i + 1) * width); k++) {
            float v = minute_at(s, k, &p, &w);
            if (isnan(v)) continue;
            sum += v * w;
            high = seconds > 0 ? MAX(high, p) : p;
            seconds += w;
        }
        avg[i] = seconds > 0 ? sum / seconds : NAN;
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
            float peak, seconds = 0, v = k == g_minute ? NAN : minute_at(s, k, &peak, &seconds);
            if (!isnan(v)) sum += (double)v * seconds;
        }
        known[s].from = from, known[s].to = to, known[s].minute = g_minute, known[s].version = g_version;
        known[s].sum = sum;
    }
    float peak, seconds = 0, v = g_minute >= from && g_minute <= to ? minute_at(s, g_minute, &peak, &seconds) : NAN;
    return known[s].sum + (isnan(v) ? 0 : (double)v * seconds);
}

// ---- Who did it ------------------------------------------------------------------------
void history_set_top(double unix_time, const char *name, float cores) {
    if (!g_file) return;
    slot_t *s = slot_for((uint32_t)(unix_time / 60));
    fmt_name(s->top, sizeof s->top, name, strlen(name));
    s->top_cores = (half_t)cores;
}

int history_top(double from_unix, double to_unix, char *name, size_t cap, float *cores) {
    struct { const slot_t *slot; float sum; int minutes; } app[32], *best = NULL;
    int n = 0;
    int64_t to = (int64_t)(to_unix / 60);
    for (int64_t k = MAX(MAX((int64_t)(from_unix / 60), 1), to - HISTORY_MINUTES + 1); k <= to && g_file; k++) {
        const slot_t *s = &g_file->slot[k % HISTORY_MINUTES];
        if (s->minute != k || !s->top[0]) continue;
        int i = 0, least = 0;
        for (; i < n && strcmp(app[i].slot->top, s->top); i++)
            if (app[i].sum < app[least].sum) least = i;
        if (i == n) {
            if (n < (int)(sizeof app / sizeof app[0])) n++;
            else i = least;  // so many apps: the one that did least makes room
            app[i].slot = s, app[i].sum = 0, app[i].minutes = 0;
        }
        app[i].sum += (float)s->top_cores;
        app[i].minutes++;
    }
    for (int i = 0; i < n; i++)
        if (!best || app[i].sum > best->sum) best = &app[i];
    if (!best) return 0;
    strlcpy(name, best->slot->top, MIN(cap, sizeof best->slot->top));
    *cores = best->sum / (float)best->minutes;
    return 1;
}
