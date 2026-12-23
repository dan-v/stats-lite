#include "netclients.h"
#include "gpuclients.h"
#include "processes.h"
#include <libproc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
static double mb(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_phys_footprint / 1048576.0; }
static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }
int main(void) { net_client_t c[64]; printf("%.1f MB\n", mb());
  for (int pass = 0; pass < 2; pass++) { for (int i = 0; i < 4; i++) { uint64_t a = ins(); double t = now(); int n = net_clients(now(), c, 64); printf("net %d: %d processes, %.2f M instr, %.1f ms, %.1f MB\n", i, n, (ins() - a) / 1e6, (now() - t) * 1e3, mb()); for (int k = 0; k < n; k++) { char nm[64]; process_name(c[k].pid, nm, 64); if (c[k].in + c[k].out > 2000) printf("    %-28s in %9.0f out %9.0f\n", nm, c[k].in, c[k].out); } if (i == 0 && !pass) { system("(curl -s -o /dev/null --limit-rate 3M https://speed.cloudflare.com/__down?bytes=9000000 &) ; sleep 0.2"); } usleep(1500000); } net_clients_close(); printf("closed, %.1f MB\n", mb()); }
  gpu_client_t g[256]; for (int i = 0; i < 5; i++) { uint64_t a = ins(); int n = gpu_clients(now(), 0.1f, g, 256); printf("gpu %d: %d clients busy, %.2f M instr:", i, n, (ins() - a) / 1e6); for (int k = 0; k < n; k++) { char nm[64]; process_name(g[k].pid, nm, 64); if (g[k].share > 0.002) printf(" %s %.1f%%", nm, g[k].share * 100); } printf("\n"); usleep(1000000); } gpu_clients_close(); printf("%.1f MB\n", mb()); }
