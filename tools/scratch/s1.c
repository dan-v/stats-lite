#include "sampler.h"
#include "ioreg.h"
#include <libproc.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }
static const char *N[] = {"cpu","cores","gpu","memory","swap","network","disk","disk space","purgeable","watts","cpu temp","gpu temp","fans","battery","power detail"};
int main(void) { static snapshot_t s; uint64_t a = ins(); sampler_init(&s); printf("init %.0f k\n", (ins() - a) / 1e3); double cost[SRC_COUNT] = {0};
  for (int round = 0; round < 6; round++) { double t = now(); unsigned done = 0; for (int i = 0; i < SRC_COUNT; i++) { a = ins(); done |= sampler_collect(SOURCE(i), t, &s); uint64_t e = ins(); if (round == 0 || round == 5) printf("%s%-13s %7.1f k", i % 5 ? "  " : "\n", N[i], (e - a) / 1e3); } printf("\nround %d delivered %x\n", round, done); usleep(1000000); }
  printf("cpu %.3f user %.3f sys %.3f load %.2f | clusters %d: %s, %s | gpu %.2f mem %.2f GB\n", s.cpu, s.cpu_user, s.cpu_system, s.load, s.clusters, s.cluster_name[0], s.cluster_name[1], s.gpu, s.gpu_memory / 1073741824.0);
  for (int i = 0; i < s.cores; i++) printf("%d:%.2f ", s.cluster[i], s.core[i]); printf("\n");
  double g = 1073741824.0; printf("mem used %.2f of %.2f app %.2f wired %.2f compressed %.2f cached %.2f swap %.2f pressure %d\n", s.mem_used / g, s.mem_total / g, s.mem_app / g, s.mem_wired / g, s.mem_compressed / g, s.mem_cached / g, s.swap_used / g, s.mem_pressure);
  printf("net %d %s '%s' addr-len %zu in %.0f out %.0f | disk %.0f / %.0f free %.1f of %.1f GB, purgeable %.1f\n", s.online, s.interface, s.network, __builtin_strlen(s.address), s.net_in, s.net_out, s.disk_read, s.disk_write, s.disk_free / 1e9, s.disk_total / 1e9, s.disk_purgeable / 1e9);
  printf("%.1f W cpu %.1f C gpu %.1f C fans %d: %.0f %.0f | battery %d %.2f charging %d ac %d min %d health %.3f cycles %d adapter %d W, accessories %d | fast ioreg %d\n", s.watts, s.cpu_temp, s.gpu_temp, s.fans, s.fan_rpm[0], s.fan_rpm[1], s.has_battery, s.battery, s.charging, s.plugged_in, s.battery_minutes, s.battery_health, s.battery_cycles, s.adapter_watts, s.accessories, ioreg_fast()); }
