// sampler: reads the machine's counters into a snapshot. Every source is read separately,
// so only what somebody looks at costs anything.
#pragma once
#include "stats.h"

typedef enum {
    SRC_CPU,         // total, user, system
    SRC_CORES,       // every core
    SRC_GPU,         // use, memory
    SRC_MEMORY,      // use by kind, pressure
    SRC_SWAP,
    SRC_NETWORK,     // rates of the interface that carries the default route
    SRC_DISK,        // rates of the startup disk
    SRC_DISK_SPACE,
    SRC_PURGEABLE,   // asks for an estimate that SRC_DISK_SPACE has as soon as it is news. 90 M instructions!
    SRC_DRIVES,      // space on external ones
    SRC_WATTS,
    SRC_CPU_TEMP,
    SRC_GPU_TEMP,
    SRC_FANS,
    SRC_BATTERY,     // level, state, time left
    SRC_POWER_DETAIL,  // battery health, batteries of accessories
    SRC_COUNT
} source_t;

#define SOURCE(s) (1u << (s))

void sampler_init(snapshot_t *s);  // fills in what never changes

// Reads the given sources. `now` is in seconds, on a clock that keeps running during sleep.
// Returns the sources that have a value: those that count need two reads, not too far apart.
unsigned sampler_collect(unsigned sources, double now, snapshot_t *s);

// What macOS has announced since the last call: returns the sources to read again now. Asking
// costs next to nothing, unlike being called back.
unsigned sampler_news(void);

// The memory arithmetic, for tests. In pages.
typedef struct { uint64_t active, inactive, speculative, wired, compressed, purgeable, file_backed; } pages_t;
void sampler_memory(const pages_t *p, uint64_t page_size, snapshot_t *s);
