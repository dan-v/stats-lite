#include "png.h"
#include "demo.h"
#include "panel.h"
#include "history.h"
#include <stdio.h>
#include <libproc.h>
#include <sys/resource.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v4 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V4, (rusage_info_t *)&r); return r.ri_instructions; }
int main(int argc, char **argv) { static state_t s; demo_snapshot(&s.snapshot); demo_history(); config_default(&s.config); s.now = DEMO_NOW; s.unix_now = DEMO_UNIX; region_t r[MAX_REGIONS]; int z = argc > 1 ? atoi(argv[1]) : 1;
  static uint32_t px[2000 * 2000]; canvas_t c = {px, 648, 648, 1140, 2};
  for (int dark = 1; dark >= 0; dark--) for (int p = 0; p < 6; p++) { s.page = p; s.apps = demo_apps((usage_t)p, s.app, APP_ROWS); s.apps_ready = 1; view_t v = {.page = p, .range = p == 1 ? RANGE_DAY : p == 3 ? RANGE_WEEK : p == 5 ? RANGE_HOUR : RANGE_LIVE, .look = dark}; if (p == 1) { v.hover = R_CHART; v.hover_x = 210; } if (p == 4) { v.hover = R_APP; v.hover_index = 2; }
    uint64_t a = ins(); panel_draw(&c, &v, &s, r); uint64_t b = ins(); int n = panel_draw(&c, &v, &s, r); uint64_t e = ins(); char f[64]; snprintf(f, 64, "panel-%d-%d.png", dark, p); write_png(&c, f, dark ? 0x262a33 : 0xf2f3f6, z); if (dark) printf("page %d: %d regions, first %.2f M, again %.2f M instr, caches %zu KB\n", p, n, (b - a) / 1e6, (e - b) / 1e6, gfx_cache_bytes() / 1024); }
}
