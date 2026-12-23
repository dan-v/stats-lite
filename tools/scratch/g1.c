#include "gfx.h"
#include "png.h"
#include <libproc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>
static uint64_t ins(void) { struct rusage_info_v6 r; proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&r); return r.ri_instructions; }
#define COST(name, n, stmt) do { stmt; uint64_t a_ = ins(); for (int i_ = 0; i_ < (n); i_++) { stmt; } uint64_t b_ = ins(); printf("  %-44s %8.2f k\n", name, ((double)(b_ - a_) - 5000) / 1e3 / (n)); } while (0)
int main(void) { sheet_t s = {0}; sheet_resize(&s, 260, 22, 2, 2); level_t v[4][200]; float f[200]; srand48(3);
  for (int k = 0; k < 4; k++) { float x = .3f; for (int i = 0; i < 200; i++) { x += (.3f - x) * .15f + (float)(drand48() - .5) * .2f; if (k == 1 && i % 37 == 5) x += .6f; if (k == 2) x = .62f + .01f * sinf(i / 9.f); f[i] = fminf(1, fmaxf(0, x)); } gfx_levels(v[k], f, 200, 1); }
  const char *L[] = {"CPU", "GPU", "RAM", "SSD"}, *V[] = {"39%", "12%", "62%", "78%"}; color_t D[] = {0xff338ced, 0xffe76624, 0xff00a888, 0xffe24d8b}, Lt[] = {0xff257de0, 0xfff47230, 0xff00b894, 0xffee7fac};
  for (int dark = 1; dark >= 0; dark--) { canvas_t c = sheet_begin(&s); gfx_clear(&c, 0, 0, 260, 22); color_t ink = dark ? 0xffffffff : 0xe0000000, dim = dark ? 0xa6ffffff : 0x99000000; color_t *C = dark ? D : Lt;
    for (int k = 0; k < 4; k++) { float x = 2 + 58.f * k; gfx_text(&c, F_TILE_LABEL, x, 9.5f, ALIGN_LEFT, 0, L[k], dim); gfx_number(&c, F_TILE_VALUE, x + 48, 9.5f, ALIGN_RIGHT, V[k], ink); gfx_graph(&c, x, 11.5f, 48, 9, v[k], 1, C[k], (C[k] & 0xffffff) | 0x73000000); }
    write_png(&c, dark ? "g-dark.png" : "g-light.png", dark ? 0xff1d2430 : 0xffe6eaf0, 5); sheet_end(&s); }
  canvas_t c = sheet_begin(&s); printf("cache %zu bytes\n", gfx_cache_bytes());
  COST("number '39%' (3 glyphs)", 2000, gfx_number(&c, F_TILE_VALUE, 50, 9.5f, ALIGN_RIGHT, "39%", 0xffffffff)); COST("cached label", 2000, gfx_text(&c, F_TILE_LABEL, 2, 9.5f, ALIGN_LEFT, 0, "CPU", 0xa6ffffff));
  for (int k = 0; k < 3; k++) COST(k == 0 ? "graph 48 x 9 pt, noisy" : k == 1 ? "graph 48 x 9 pt, spiky" : "graph 48 x 9 pt, flat", 2000, gfx_graph(&c, 2, 11.5f, 48, 9, v[k], 1, D[k], 0x73338ced));
  COST("clear 48 x 11 pt", 2000, gfx_clear(&c, 2, 0, 48, 11)); COST("round rect 96 x 20 r6", 500, gfx_round(&c, 2, 1, 96, 20, 6, 0x20ffffff)); COST("levels (96)", 2000, gfx_levels(v[0], f, 96, 1)); sheet_end(&s); }
