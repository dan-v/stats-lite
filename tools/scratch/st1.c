#include "png.h"
#include "demo.h"
#include "strip.h"
#include "history.h"
#include <stdio.h>
#include <libproc.h>
#include <sys/resource.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
int main(void) { static snapshot_t s; demo_snapshot(&s); demo_history(); config_t c; config_default(&c);
  const char *cfg[] = {"cpu:both,gpu:both,memory:both", "cpu:both,gpu:both,memory:both,network:both,disk:both,power:both,temperature:both,battery:both", "cpu:number,gpu:number,memory:number,network:number,disk:number,power:number,temperature:number,battery:number", "cpu:graph,gpu:graph,memory:graph,network:graph,disk:graph,battery:graph"};
  for (int dark = 1; dark >= 0; dark--) for (int k = 0; k < 5; k++) { config_parse_tiles(&c, cfg[k % 4]); snapshot_t t = s; if (k == 4) { config_parse_tiles(&c, cfg[1]); t.cpu = 1; t.mem_pressure = 2; t.disk_free = 30e9; t.disk_purgeable = 0; t.net_in = 999e6; t.net_out = 12.4e6; t.watts = 123; t.cpu_temp = 101; t.battery = 0.08f; c.fahrenheit = 1; } else c.fahrenheit = 0; c.monochrome = 0;
    strip_layout_t l; strip_layout(&c, &t, &l); sheet_t sh = {0}; strip_reset(&sh, &l, 2); int d = strip_draw(&sh, &l, &c, &t, DEMO_NOW, dark); IOSurfaceLock(sh.surface, 0, 0); canvas_t v = {(uint32_t *)IOSurfaceGetBaseAddress(sh.surface) + (size_t)(sheet_front(&sh).origin.x * IOSurfaceGetWidth(sh.surface) + 0.5), (int)IOSurfaceGetBytesPerRow(sh.surface) / 4, sh.w, sh.h, 2}; char p[64]; snprintf(p, 64, "strip-%d-%d.png", dark, k); write_png(&v, p, dark ? 0x1d2430 : 0xe6e9ef, 3); IOSurfaceUnlock(sh.surface, 0, 0); if (dark && k < 2) printf("%d tiles %.0f pt drawn %d\n", l.tiles, l.width, d); sheet_free(&sh); }
  // cost of a steady update
  config_parse_tiles(&c, cfg[0]); strip_layout_t l; strip_layout(&c, &s, &l); sheet_t sh = {0}; strip_reset(&sh, &l, 2); double now = DEMO_NOW; int drawn = 0; uint64_t tot = 0; for (int i = 0; i < 60; i++) { now += 2; s.cpu = 0.2 + i % 7 * 0.03; s.gpu = 0.1 + i % 5 * 0.02; history_add(H_CPU, now, DEMO_UNIX + 2 * i, 2, s.cpu); history_add(H_GPU, now, DEMO_UNIX + 2 * i, 2, s.gpu); history_add(H_MEMORY, now, DEMO_UNIX + 2 * i, 2, 0.62); uint64_t a = ins(); drawn += strip_draw(&sh, &l, &c, &s, now, 1); if (i >= 10) tot += ins() - a; } printf("steady: %d of 60 drawn, %.1f k instr each (incl. ~8 k of measuring)\n", drawn, tot / 50e3); }
