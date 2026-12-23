// history: what the graphs show. Every series is kept twice:
//   live     one value per second for the last few minutes, in memory
//   minutes  average, peak and measured seconds of every minute for a week, in a memory-mapped file
// Finishing a minute is one small store into the mapping; the kernel writes the page to
// disk when it suits it, and pages nobody looks at take no memory.
#pragma once
#include <stddef.h>

typedef enum {
    H_CPU, H_CPU_SYSTEM, H_GPU, H_MEMORY, H_NET_IN, H_NET_OUT, H_DISK_READ, H_DISK_WRITE, H_POWER, H_TEMPERATURE,
    H_COUNT
} series_t;

#define LIVE_SECONDS 512
#define HISTORY_MINUTES (7 * 24 * 60)

// NULL, or a file that cannot be used or belongs to another running copy: memory only.
// A file of the version before is converted; until that works it is read but not changed.
void history_open(const char *path);
void history_close(void);

// The clocks every call shares: `now` never jumps and keeps running during sleep, `unix_now`
// is the time of day.
//
// v: the average of a series over the last `span` seconds.
void history_add(series_t s, double now, double unix_now, double span, float v);

// Fills n columns, oldest first, the last one being the newest. NaN: no data.
void history_live(series_t s, double now, double seconds_per_column, float *out, int n);
void history_minutes(series_t s, double unix_now, int minutes, float *avg, float *peak, int n);


// The same for columns that are kept: recomputes only those that can have changed since the
// call that filled them. `stamp` says when that was; all zero: never.
typedef struct { long long minute; unsigned version; int series, minutes, n; } history_stamp_t;
void history_minutes_again(series_t s, double unix_now, int minutes, float *avg, float *peak, int n, history_stamp_t *stamp);

// Average times measured seconds over whole minutes, e.g. bytes from bytes per second.
double history_total(series_t s, double from_unix, double to_unix);

// The app that used the most CPU in a minute, and how many cores it kept busy.
void history_set_top(double unix_time, const char *name, float cores);

// The app that used the most over a span, as far as minutes have one, and how many cores it
// kept busy in the minutes that were its own.
int history_top(double from_unix, double to_unix, char *name, size_t cap, float *cores);  // 0: none known
