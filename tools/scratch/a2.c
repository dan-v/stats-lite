#include "apps.h"
#include "sampler.h"
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }
int main(void) { static snapshot_t s; sampler_init(&s); app_t a[8]; char name[48]; float cores;
  sampler_collect(SOURCE(SRC_CPU) | SOURCE(SRC_GPU), now(), &s); usleep(500000);
  for (int i = 0; i < 6; i++) { if (i == 2) system("(cd mk && make -j6 >/dev/null 2>&1) &"); double t = now(); sampler_collect(SOURCE(SRC_CPU), t, &s); uint64_t x = ins(); int k = apps_busiest(t, s.cpu * s.cores, name, sizeof name, &cores); printf("busiest %d: %5.2f M instr, busy %.2f cores: %s %.2f\n", i, (ins() - x) / 1e6, s.cpu * s.cores, k ? name : "-", k ? cores : 0); usleep(2000000); }
  for (int i = 0; i < 6; i++) { double t = now(); sampler_collect(SOURCE(SRC_CPU) | SOURCE(SRC_GPU), t, &s); uint64_t x = ins(); int n = apps_top(BY_GPU, t, s.cpu * s.cores, s.gpu, a, 8); printf("GPU use %.2f, %d rows, %.2f M:", s.gpu, n, (ins() - x) / 1e6); for (int k = 0; k < n; k++) printf(" %s %.3f", a[k].name, a[k].value); printf("\n"); usleep(1000000); } apps_close(); }
