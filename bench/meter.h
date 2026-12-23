// What a process has cost so far. Retired instructions hardly depend on what else the
// machine is doing, unlike time and CPU percent, so they are what builds are compared by.
#pragma once
#include <libproc.h>
#include <mach/mach_time.h>
#include <stdint.h>
#include <sys/resource.h>
#include <time.h>

typedef struct { double t, instructions, wakeups, joules, megabytes, cpu; } meter_t;

static inline double meter_clock(void) { return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }

static inline double meter_seconds(uint64_t ticks) {
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    return (double)ticks * tb.numer / tb.denom / 1e9;
}

static inline int meter_read(pid_t pid, meter_t *m) {
    struct rusage_info_v6 r;
    if (proc_pid_rusage(pid, RUSAGE_INFO_V6, (rusage_info_t *)&r) != 0) return 0;
    // Interrupt wake-ups include those that found the processor idle.
    *m = (meter_t){meter_clock(), (double)r.ri_instructions, (double)r.ri_interrupt_wkups,
                   (double)r.ri_energy_nj / 1e9, (double)r.ri_phys_footprint / 1048576, meter_seconds(r.ri_user_time + r.ri_system_time)};
    return 1;
}
