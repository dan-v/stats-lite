// What the panel writes, and where: panel.c again, with drawing calls that take notes.
#include "gfx.h"

#include <string.h>

typedef struct { char s[128]; font_t font; float x, y, w; } note_t;
static note_t g_note[128];
static int g_notes;
static struct { float x, y; } g_dot[4];
static int g_dots;

static void take(font_t f, float x, float y, align_t a, float w, const char *s) {
    note_t *n = &g_note[g_notes++ % 128];
    *n = (note_t){.font = f, .x = a == ALIGN_LEFT ? x : a == ALIGN_RIGHT ? x - w : x - w / 2, .y = y, .w = w};
    strlcpy(n->s, s, sizeof n->s);
}

static float noted_text(const canvas_t *c, font_t f, float x, float y, align_t a, float max_w, const char *s, color_t color) {
    float w = gfx_text(c, f, x, y, a, max_w, s, color);
    take(f, x, y, a, w, s);
    return w;
}

static void noted_number(const canvas_t *c, font_t f, float x, float y, align_t a, const char *s, color_t color) {
    gfx_number(c, f, x, y, a, s, color);
    take(f, x, y, a, gfx_number_width(f, c->scale, s), s);
}

static void noted_round(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color) {
    if (w == 5 && h == 5 && g_dots < 4) g_dot[g_dots].x = x + 2.5f, g_dot[g_dots++].y = y + 2.5f;
    gfx_round(c, x, y, w, h, radius, color);
}

#define gfx_text noted_text
#define gfx_number noted_number
#define gfx_round noted_round
#include "panel.c"

#include "demo.h"
#include "test.h"
#include <stdlib.h>

static state_t g_state;
static canvas_t g_canvas;
static region_t g_region[MAX_REGIONS];
static int g_regions;

static void draw(view_t v) {
    g_notes = g_dots = 0;
    g_state.page = v.page;
    g_regions = panel_draw(&g_canvas, &v, &g_state, g_region, NULL, NULL, NULL);
}

static const note_t *hero(void) {
    for (int i = 0; i < g_notes; i++) if (g_note[i].font == F_HERO) return &g_note[i];
    return NULL;
}

static int wrote(const char *s) {
    for (int i = 0; i < g_notes; i++) if (!strcmp(g_note[i].s, s)) return 1;
    return 0;
}

static void nothing_overlaps(void) {
    CHECK(g_notes <= 128 && hero());
    for (int i = 0; i < g_notes; i++) {
        const note_t *a = &g_note[i];
        CHECK(a->x >= PAD - 0.01f && a->x + a->w <= PAD + CONTENT + 0.01f);
        for (int k = 0; k < i; k++) {
            const note_t *b = &g_note[k];
            if (fabsf(a->y - b->y) < 7 && a->x < b->x + b->w - 0.01f && b->x < a->x + a->w - 0.01f) {
                CHECK_STR(a->s, b->s);
                return;
            }
        }
    }
    for (int i = 0; i < g_regions; i++)
        for (int k = 0; k < i; k++) {
            const region_t *a = &g_region[i], *b = &g_region[k];
            CHECK(a->x + 0.01f >= b->x + b->w || b->x + 0.01f >= a->x + a->w || a->y + 0.01f >= b->y + b->h || b->y + 0.01f >= a->y + a->h);
        }
}

static void fill(float v) {  // the same all the time
    history_open(NULL);
    for (int s = 0; s < H_COUNT; s++) {
        float x = s == H_POWER ? v * 200 : s >= H_NET_IN && s <= H_DISK_WRITE ? v * 99.9e6f : v;
        for (int ago = HISTORY_MINUTES - 1; ago > 5; ago--) history_add((series_t)s, DEMO_NOW - ago * 60, DEMO_UNIX - ago * 60, 60, x);
        for (int ago = 359; ago >= 0; ago--) history_add((series_t)s, DEMO_NOW - ago, DEMO_UNIX - ago, 1, x);
    }
}

static void set_now(float v) {
    snapshot_t *s = &g_state.snapshot;
    s->cpu = s->gpu = v;
    s->mem_used = (uint64_t)(v * (float)s->mem_total);
    s->net_in = s->net_out = s->disk_read = s->disk_write = (double)v * 99.9e6;
    s->watts = v * 200;
}

static void the_number_stays_inside(void) {
    float most_off = 0;
    for (int wide = 0; wide < 2; wide++) {
        fill(wide ? 1 : 0.001f);
        set_now(wide ? 1 : 0.001f);
        for (int page = 0; page < PAGE_COUNT; page++)
            for (int range = 0; range < RANGE_COUNT; range++) {
                draw((view_t){.page = page, .range = (range_t)range});
                nothing_overlaps();
                int columns = (int)(PLOT_W * g_canvas.scale), before = 1;
                for (int i = 0; i < columns; i += range ? 13 : 3) {
                    draw((view_t){.page = page, .range = (range_t)range, .hover = R_CHART, .hover_x = ((float)i + 0.5f) / g_canvas.scale});
                    nothing_overlaps();
                    const note_t *n = hero();
                    float x = PLOT_X + ((float)i + 0.5f) / g_canvas.scale;
                    int right = n->x + n->w / 2 > x;
                    float off = right ? n->x - x : x - n->x - n->w;  // it stands on the stem
                    if (page == M_NETWORK || page == M_DISK) most_off = fmaxf(most_off, fabsf(off));
                    else CHECK(fabsf(off) <= 1);
                    CHECK(right <= before);  // changes sides once
                    before = right;
                }
            }
    }
    CHECK(most_off <= 14);  // two wide rates and their words need nearly the whole width
}

static void the_dot_is_as_high_as_the_number_says(void) {
    fill(0.25f);
    const float now[] = {0, 0.25f, 0.8f, 1};
    for (int i = 0; i < 4; i++) {
        set_now(now[i]);
        for (int page = 0; page < PAGE_COUNT; page++)
            for (int range = 0; range < RANGE_COUNT; range++)
                for (int hover = 0; hover < 2; hover++) {
                    draw((view_t){.page = page, .range = (range_t)range, .hover = hover ? R_CHART : R_NONE, .hover_x = 100});
                    int two = page == M_NETWORK || page == M_DISK;
                    if (page == M_POWER && now[i] == 0 && !hover) { CHECK(g_dots == 0); continue; }
                    CHECK(g_dots == 1 + two);
                    float v = hover ? 0.25f : now[i], most = fmaxf(now[i], 0.25f);
                    float top = two ? metric_scale((metric_t)page, most * 99.9e6f) / 99.9e6f : page == M_POWER ? metric_scale(M_POWER, most * 200) / 200 : 1;
                    const region_t *chart = NULL;
                    for (int k = 0; k < g_regions; k++) if (g_region[k].kind == R_CHART) chart = &g_region[k];
                    for (int k = 0; k < g_dots; k++) {
                        CHECK_NEAR(g_dot[k].y, chart->y + chart->h * (1 - fminf(v / top, 1)), 0.5);
                        CHECK_NEAR(g_dot[k].x, hover ? PLOT_X + 100.25f : PAD + CONTENT - 0.25f, 0.01);
                    }
                }
    }
}

static void columns_without_data(void) {
    history_open(NULL);
    set_now(0.5f);
    draw((view_t){0});
    CHECK(wrote("No history yet") && wrote("50%") && g_dots == 0);
    for (int i = 0; i < 60; i++) for (int s = 0; s < H_COUNT; s++) history_add((series_t)s, DEMO_NOW - 59 + i, DEMO_UNIX - 59 + i, 1, 0.5f);
    for (int page = 0; page < PAGE_COUNT; page++)
        for (int range = 0; range < RANGE_COUNT; range++) {
            draw((view_t){.page = page, .range = (range_t)range});
            CHECK(!wrote("No history yet") && g_dots > 0);
            draw((view_t){.page = page, .range = (range_t)range, .hover = R_CHART, .hover_x = 20});
            CHECK(wrote("No data") && g_dots == 0);
            nothing_overlaps();
        }
}

static void every_page_says_what_it_should(void) {
    static const char *const text[PAGE_COUNT][8] = {
        [M_CPU] = {"39%", "now", "5.5 of 14 cores busy", "Uptime", "10 Performance, 39%", "100% = one core", "Xcode", "284%"},
        [M_GPU] = {"12%", "now", "1.9 GB of memory in use", "Average", "Peak", "of the GPU", "WindowServer", "5.2%"},
        [M_MEMORY] = {"63%", "now", "22.6 GB of 36.0 GB used", "Compressed", "4.8 GB", "in memory", "Safari", "3.4 GB"},
        [M_NETWORK] = {"1.2 MB/s", "84 KB/s", "in", "Wi-Fi", "Received today", "in", "1.1 MB/s", "52 KB/s"},
        [M_DISK] = {"6.4 MB/s", "2.1 MB/s", "read", "78% used, 219 GB free", "Capacity", "write", "2.9 MB/s", "1.4 MB/s"},
        [M_POWER] = {"18.3 W", "now", "Used by the whole Mac", "Cycles", "Magic Trackpad", "CPU power", "Xcode", "4.1 W"},
    };
    demo_snapshot(&g_state.snapshot);
    demo_history();
    for (int page = 0; page < PAGE_COUNT; page++) {
        g_state.apps = demo_apps((usage_t)page, g_state.app, APP_ROWS);
        draw((view_t){.page = page});
        nothing_overlaps();
        for (int i = 0; i < 8; i++) if (!wrote(text[page][i])) CHECK_STR("missing", text[page][i]);
    }
    g_state.apps = 0;
}

static void long_names_are_cut(void) {
    static const char *const network[] = {"Thunderbolt Bridge", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "Caf\u00e9 G\u00e4ste WLAN im 3. Stock links"};
    for (int i = 0; i < 3; i++) {
        strlcpy(g_state.snapshot.network, network[i], sizeof g_state.snapshot.network);
        for (int page = 0; page < PAGE_COUNT; page++) {
            g_state.apps = demo_apps((usage_t)page, g_state.app, APP_ROWS);
            for (int k = 0; k < g_state.apps; k++) memset(g_state.app[k].name, 'W', 47), g_state.app[k].name[47] = 0;
            draw((view_t){.page = page});
            nothing_overlaps();
        }
    }
    history_set_top(DEMO_UNIX - 3600, "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", 3);
    for (int range = 1; range < RANGE_COUNT; range++)
        for (int x = 0; x < (int)PLOT_W; x += 3) {
            draw((view_t){.range = (range_t)range, .hover = R_CHART, .hover_x = (float)x, .clock_12h = 1});
            nothing_overlaps();
        }
    g_state.apps = 0;
}

int main(void) {
    const float scale = 2;
    int w = (int)(PANEL_WIDTH * scale), h = (int)(PANEL_HEIGHT * scale);
    g_canvas = (canvas_t){calloc((size_t)w * (size_t)h, 4), w, w, h, scale};
    config_default(&g_state.config);
    demo_snapshot(&g_state.snapshot);
    g_state.now = DEMO_NOW;
    g_state.unix_now = DEMO_UNIX;
    RUN(every_page_says_what_it_should);
    RUN(long_names_are_cut);
    RUN(the_number_stays_inside);
    RUN(the_dot_is_as_high_as_the_number_says);
    RUN(columns_without_data);
    free(g_canvas.px);
    return report();
}
