// The engine on real time, printing what it does and costs.
#include "engine.h"
#include "history.h"
#include "strip.h"
#include <libproc.h>
#include <stdio.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static struct rusage_info_v4 ru(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r; }
static double now(void) { return clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }
static int steps; static unsigned seen; static sheet_t sheet; static strip_layout_t L; static int drawn;
static void updated(unsigned s) { steps++; seen |= s; const state_t *st = engine_lock(); drawn += strip_draw(&sheet, &L, &st->config, &st->snapshot, st->now, 1); engine_unlock(); }
static void alert(alert_t k, const char *t, const char *b) { printf("ALERT %d %s: %s\n", k, t, b); }
static void measure(const char *what, int secs) { struct rusage_info_v4 a = ru(); steps = drawn = 0; seen = 0; double t = now(); sleep(secs); struct rusage_info_v4 b = ru(); t = now() - t; printf("%-24s %6.0f k instr/s, %.2f wakeups/s, %d steps, %d drawn, sources %05x, %.2f MB\n", what, (b.ri_instructions - a.ri_instructions) / 1e3 / t, (b.ri_pkg_idle_wkups + b.ri_interrupt_wkups - a.ri_pkg_idle_wkups - a.ri_interrupt_wkups) / t, steps, drawn, seen, b.ri_phys_footprint / 1048576.0); }
int main(void) { config_t c; config_default(&c); engine_init(&c, NULL, (engine_events_t){updated, alert}); const state_t *s = engine_lock(); strip_layout(&c, &s->snapshot, &L); strip_reset(&sheet, &L, 2); engine_unlock(); engine_start(); sleep(3);
  measure("menu bar only", 20);
  for (int p = 0; p < 6; p++) { engine_watch(1, p); usleep(400000); s = engine_lock(); printf("page %d after 0.4 s: %d rows ready %d, first %s\n", p, s->apps, s->apps_ready, s->apps ? s->app[0].name : "-"); engine_unlock(); sleep(2); measure("  page open", 6); }
  engine_watch(1, -1); sleep(2); measure("closed again", 10); engine_watch(0, -1); sleep(1); measure("hidden", 10); }
