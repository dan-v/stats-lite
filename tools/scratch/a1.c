#include "apps.h"
#include "sampler.h"
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
static double mb(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_phys_footprint / 1048576.0; }
static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }
static const char *N[] = {"CPU", "GPU", "MEMORY", "NETWORK", "DISK", "POWER"};
int main(void) { static snapshot_t s; sampler_init(&s); sampler_collect(SOURCE(SRC_CPU), now(), &s); usleep(300000); app_t a[8]; printf("%.1f MB\n", mb());
  for (int by = 0; by < 6; by++) { for (int i = 0; i < 5; i++) { double t = now(); sampler_collect(SOURCE(SRC_CPU) | SOURCE(SRC_GPU), t, &s); uint64_t x = ins(); double b = now(); int n = apps_top(by, t, s.cpu * s.cores, s.gpu, a, 8); printf("%-8s %d: %d rows %6.2f M instr %5.1f ms  busy %.2f cores, %.1f MB (table %zu KB)\n", N[by], i, n, (ins() - x) / 1e6, (now() - b) * 1e3, s.cpu * s.cores, mb(), apps_bytes() / 1024);
      if (i == 4) for (int k = 0; k < n; k++) printf("     %-30s %12.3f %12.0f  pid %6d  %3d proc %s\n", a[k].name, a[k].value, a[k].second, a[k].pid, a[k].processes, a[k].own ? "" : "system"); usleep(i ? 1500000 : 250000); } }
  apps_close(); printf("closed %.1f MB\n", mb()); }
