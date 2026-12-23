// What a process has cost so far. Retired instructions hardly depend on what else the
// machine is doing, unlike time and CPU percent, so they are what builds are compared by.
#pragma once
#include <libproc.h>
#include <stdint.h>
#include <sys/resource.h>
#include <time.h>

typedef struct { double t, instructions, wakeups, joules, megabytes; } meter_t;

static inline double meter_clock(void) { return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }

static inline int meter_read(pid_t pid, meter_t *m) {
    struct rusage_info_v6 r;
    if (proc_pid_rusage(pid, RUSAGE_INFO_V6, (rusage_info_t *)&r) != 0) return 0;
    *m = (meter_t){meter_clock(), (double)r.ri_instructions, (double)(r.ri_pkg_idle_wkups + r.ri_interrupt_wkups),
                   (double)r.ri_energy_nj / 1e9, (double)r.ri_phys_footprint / 1048576};
    return 1;
}
