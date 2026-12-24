// What the panel and the menu bar say: words, numbers and units, and what stands next to
// what. The functions below stand in for gfx.c and keep a list of what is on screen instead
// of drawing it. Nothing here knows a coordinate, so a new layout passes as long as it says
// the same: a fact's value is what follows its label on the line, a tile's number is what is
// written inside the tile's region.
#include "engine.h"
#include "format.h"
#include "history.h"
#include "panel.h"
#include "strip.h"
#include "test.h"
#include "theme.h"

#include <stdlib.h>
#include <sys/param.h>
#include <time.h>

// ---- A screen that remembers -----------------------------------------------------------
typedef enum { TEXT, BOX, RING, GRAPH } what_t;
#define SAMPLES 33  // of a graph's columns, the first and the last included

typedef struct {
    what_t what;
    float x0, y0, x1, y1, base;  // base: a text's baseline
    color_t color, fill;
    font_t font;
    int cut;  // wider than allowed
    char s[128];
    float level[SAMPLES];  // 0 .. 1 of the height, NaN: nothing there
} mark_t;

typedef struct { mark_t mark[512]; int n, torn; } screen_t;  // torn: texts of which only a part was erased

static screen_t *screen_of(const canvas_t *c) { return (screen_t *)(void *)c->px; }

static mark_t *add(const canvas_t *c, what_t what, float x, float y, float w, float h, color_t color) {
    static mark_t spare;
    screen_t *k = screen_of(c);
    mark_t *m = k->n < (int)(sizeof k->mark / sizeof k->mark[0]) ? &k->mark[k->n++] : &spare;
    CHECK(m != &spare);
    *m = (mark_t){.what = what, .x0 = x, .y0 = y, .x1 = x + w, .y1 = y + h, .color = color};
    return m;
}

static int inside(const mark_t *m, float x, float y, float w, float h) {  // its middle
    float mx = (m->x0 + m->x1) / 2, my = (m->y0 + m->y1) / 2;
    return mx >= x && mx <= x + w && my >= y && my <= y + h;
}

canvas_t gfx_rows(const canvas_t *c, float y, float h) { (void)y, (void)h; return *c; }

uint64_t gfx_mix(uint64_t print, const void *p, size_t n) {
    for (const uint8_t *b = p; n--; b++) print = (print ^ *b) * 0x100000001b3u;
    return print ^ print >> 29;
}

static int blind(const canvas_t *c, int what, const float at[4], const void *more, size_t n, color_t color) {
    if (!c->print) return 0;
    *c->print = gfx_mix(gfx_mix(gfx_mix(gfx_mix(*c->print, &what, sizeof what), at, 4 * sizeof *at), more, n), &color, sizeof color);
    return 1;
}
#define AT(a, b, c, d) (const float[4]){a, b, c, d}

static const float kSize[F_COUNT] = {
    [F_TILE_LABEL] = 8, [F_TILE_VALUE] = 10.5f, [F_TILE_NUMBER] = 12, [F_TILE_RATE] = 9, [F_CAPTION] = 10, [F_BODY] = 11, [F_BODY_STRONG] = 11, [F_HERO] = 22,
};

static float width(font_t f, const char *s) {  // about that of San Francisco
    float em = 0;
    for (; *s; s++) {
        if ((*s & 0xc0) == 0x80) continue;  // the rest of a character
        em += strchr(" .,:;'!|ijltfI", *s) ? 0.3f : strchr("MWmw%", *s) ? 0.85f : *s >= 'A' && *s <= 'Z' ? 0.66f : *s >= '0' && *s <= '9' ? 0.62f : 0.55f;
    }
    return em * kSize[f];
}

static float write_text(const canvas_t *c, font_t f, float x, float base, align_t a, float max, const char *s, color_t color) {
    float w = width(f, s), size = kSize[f];
    int cut = max > 0 && w > max;
    if (cut) w = max;
    if (a != ALIGN_LEFT) x -= a == ALIGN_CENTER ? w / 2 : w;
    if (blind(c, (int)f, AT(x, base, w, 0), s, strlen(s), color) || !*s) return w;
    mark_t *m = add(c, TEXT, x, base - size * 0.72f, w, size * 0.72f, color);
    m->base = base;
    m->font = f;
    m->cut = cut;
    strlcpy(m->s, s, sizeof m->s);
    return w;
}

float gfx_text(const canvas_t *c, font_t f, float x, float base, align_t a, float max, const char *s, color_t color) { return write_text(c, f, x, base, a, max, s, color); }
void gfx_number(const canvas_t *c, font_t f, float x, float base, align_t a, const char *s, color_t color) { write_text(c, f, x, base, a, 0, s, color); }
float gfx_text_width(font_t f, float scale, const char *s) { (void)scale; return width(f, s); }
float gfx_number_width(font_t f, float scale, const char *s) { (void)scale; return width(f, s); }

void gfx_clear(const canvas_t *c, float x, float y, float w, float h) {
    screen_t *k = screen_of(c);
    int n = 0;
    for (int i = 0; i < k->n; i++) {
        mark_t m = k->mark[i];
        int across = m.x0 >= x - 0.5f && m.x1 <= x + w + 0.5f, whole = across && m.y0 >= y - 0.5f && m.y1 <= y + h + 0.5f;
        if (whole) continue;
        if (m.what == TEXT) {
            if (inside(&m, x, y, w, h)) { k->torn++; continue; }
        } else if (across) {  // a part above or below may take the rest; what lies all around stays
            if (y <= m.y0) m.y0 = fmaxf(m.y0, fminf(y + h, m.y1));
            if (y + h >= m.y1) m.y1 = fminf(m.y1, fmaxf(y, m.y0));
            if (m.y1 - m.y0 < 0.01f) continue;
        }
        k->mark[n++] = m;
    }
    k->n = n;
}
void gfx_copy(const canvas_t *c, const canvas_t *from, float x, float y, float w, float h) {
    gfx_clear(c, x, y, w, h);
    const screen_t *k = screen_of(from);
    for (int i = 0; i < k->n; i++)
        if (inside(&k->mark[i], x, y, w, h) && k->mark[i].x1 - k->mark[i].x0 <= w + 1 && k->mark[i].y1 - k->mark[i].y0 <= h + 1) *add(c, BOX, 0, 0, 0, 0, 0) = k->mark[i];
}

static void box(const canvas_t *c, int what, float x, float y, float w, float h, float radius, color_t color) {
    if (!blind(c, what, AT(x, y, w, h), &radius, sizeof radius, color)) add(c, BOX, x, y, w, h, color);
}
void gfx_fill(const canvas_t *c, float x, float y, float w, float h, color_t color) { box(c, 20, x, y, w, h, 0, color); }
void gfx_set(const canvas_t *c, float x, float y, float w, float h, color_t color) {
    gfx_clear(c, x, y, w, h);
    if (w > 0 && h > 0) gfx_fill(c, x, y, w, h, color);
}
void gfx_round(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color) { box(c, 21, x, y, w, h, radius, color); }
void gfx_card(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color) { box(c, 21, x, y, w, h, radius, color); }
void gfx_ring(const canvas_t *c, float x, float y, float w, float h, float radius, float thick, color_t color) {
    if (!blind(c, 24, AT(x, y, w, h), &radius, sizeof radius, color ^ (color_t)(thick * 8))) add(c, RING, x, y, w, h, color);
}
void gfx_round_corners(const canvas_t *c, float x, float y, float w, float h, float radius) { blind(c, 22, AT(x, y, w, h), &radius, sizeof radius, 0); }

int gfx_columns(const canvas_t *c, float w) { return (int)(w * c->scale + 0.5f); }
void gfx_levels(level_t *out, const float *v, int n, float full) {
    for (int i = 0; i < n; i++) out[i] = isnan(v[i]) ? LEVEL_NONE : (level_t)(fminf(fmaxf(v[i] / full, 0), 1) * LEVEL_MAX + 0.5f);
}
void gfx_graph(const canvas_t *c, float x, float y, float w, float h, const level_t *v, float thick, color_t line, color_t fill) {
    int n = gfx_columns(c, w);
    if (blind(c, 23, AT(x, y, w, h), v, (size_t)n * sizeof *v, line ^ fill ^ (color_t)(thick * 8))) return;
    mark_t *m = add(c, GRAPH, x, y, w, h, line);
    m->fill = fill;
    for (int i = 0; i < SAMPLES; i++) {
        level_t l = v[i * (n - 1) / (SAMPLES - 1)];
        m->level[i] = l == LEVEL_NONE ? NAN : (float)l / LEVEL_MAX;
    }
}

int sheet_resize(sheet_t *s, float w, float h, float scale, int frames) {
    if (s->surface) return 0;
    s->surface = calloc((size_t)frames, sizeof(screen_t));
    s->w = (int)(w * scale), s->h = (int)(h * scale), s->frames = frames, s->scale = scale;
    return 1;
}
void sheet_free(sheet_t *s) { free((void *)s->surface); free(s->held); memset(s, 0, sizeof *s); }
static canvas_t frame(const sheet_t *s, int i) { return (canvas_t){(uint32_t *)(void *)((screen_t *)(void *)s->surface + i), s->w, s->w, s->h, s->scale, NULL}; }
canvas_t sheet_begin(sheet_t *s) { return frame(s, (s->front + 1) % s->frames); }
canvas_t sheet_shown(const sheet_t *s, const canvas_t *back) { (void)back; return frame(s, s->front); }
void sheet_end(sheet_t *s) { s->front = (s->front + 1) % s->frames; }
CGRect sheet_front(const sheet_t *s) { (void)s; return (CGRect){{0, 0}, {1, 1}}; }
void gfx_drop_caches(void) {}
size_t gfx_cache_bytes(void) { return 0; }

// ---- Reading it -------------------------------------------------------------------------
static screen_t g_screen;
static state_t g_state;
static region_t g_region[MAX_REGIONS];
static int g_regions;

static int by_line(const void *a, const void *b) {
    const mark_t *p = *(const mark_t *const *)a, *q = *(const mark_t *const *)b;
    if (fabsf(p->base - q->base) > 1) return p->base < q->base ? -1 : 1;
    return p->x0 < q->x0 ? -1 : p->x0 > q->x0;
}

// The texts in a rectangle, line by line, with a space between them.
static const char *read_box(const screen_t *k, float x, float y, float w, float h) {
    static char out[4][4096];
    static int turn;
    const mark_t *found[512];
    char *s = out[turn++ % 4];
    int n = 0;
    for (int i = 0; i < k->n; i++)
        if (k->mark[i].what == TEXT && inside(&k->mark[i], x, y, w, h)) found[n++] = &k->mark[i];
    qsort(found, (size_t)n, sizeof *found, by_line);
    s[0] = 0;
    for (int i = 0; i < n; i++) {
        if (i) strlcat(s, " ", sizeof out[0]);
        strlcat(s, found[i]->s, sizeof out[0]);
    }
    return s;
}
static const char *read_region(const region_t *r) { return read_box(&g_screen, r->x, r->y, r->w, r->h); }

static const region_t *region(region_kind_t kind, int index) {
    static const region_t none;
    for (int i = 0; i < g_regions; i++)
        if (g_region[i].kind == kind && g_region[i].index == index) return &g_region[i];
    return &none;
}

static const mark_t *text_below(float y, const char *s) {
    for (int i = 0; i < g_screen.n; i++)
        if (g_screen.mark[i].what == TEXT && g_screen.mark[i].base > y && !strcmp(g_screen.mark[i].s, s)) return &g_screen.mark[i];
    return NULL;
}
static float chart_end(void) { const region_t *r = region(R_CHART, 0); return r->y + r->h; }

// What follows a label on its line. "" if the label is not there.
static const char *fact(const char *label) {
    const mark_t *l = text_below(chart_end(), label), *best = NULL;
    for (int i = 0; l && i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == TEXT && fabsf(m->base - l->base) < 1 && m->x0 > l->x0 && (!best || m->x0 < best->x0)) best = m;
    }
    return best ? best->s : "";
}

// Between the tiles and the chart, without the buttons for the range.
static const char *head(void) {
    static screen_t rest;
    const region_t *tile = region(R_TILE, PAGE_COUNT - 1);
    float top = tile->y + tile->h, bottom = region(R_CHART, 0)->y;
    rest = g_screen;
    for (int i = 0; i < RANGE_COUNT; i++) {
        const region_t *r = region(R_RANGE, i);
        gfx_clear(&(canvas_t){.px = (uint32_t *)(void *)&rest}, r->x, r->y, r->w, r->h);
    }
    return read_box(&rest, 0, top, PANEL_WIDTH, bottom - top);
}
static int head_has(const char *s) { return strstr(head(), s) != NULL; }

static const char *hero(void) {  // the one big number
    const char *found = "";
    int n = 0;
    for (int i = 0; i < g_screen.n; i++)
        if (g_screen.mark[i].what == TEXT && g_screen.mark[i].font == F_HERO) found = g_screen.mark[i].s, n++;
    CHECK(n == 1);
    return found;
}

static const mark_t *text_above_chart(const char *s) {  // the lowest
    const mark_t *found = NULL;
    for (int i = 0; i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == TEXT && m->y1 <= region(R_CHART, 0)->y && !strcmp(m->s, s) && (!found || m->base > found->base)) found = m;
    }
    return found;
}

// On pages with two series: each word is closer to its own number than to the other one.
static void check_pair(const char *word, const char *value, const char *other_word, const char *other_value) {
    const mark_t *w[] = {text_above_chart(word), text_above_chart(other_word)}, *v[] = {text_above_chart(value), text_above_chart(other_value)};
    CHECK(w[0] && w[1] && v[0] && v[1]);
    for (int i = 0; i < 2 && w[0] && w[1] && v[0] && v[1]; i++) {
        float gap[2];
        for (int k = 0; k < 2; k++) gap[k] = fmaxf(w[i]->x0 - v[k]->x1, v[k]->x0 - w[i]->x1);
        CHECK(fabsf(w[i]->base - v[i]->base) < 1 && gap[i] < gap[1 - i]);
    }
}

// Nothing is written over anything else, nor off the panel.
static void check_tidy(const screen_t *k, float w, float h) {
    CHECK(!k->torn);
    for (int i = 0; i < k->n; i++) {
        const mark_t *a = &k->mark[i];
        if (a->what != TEXT) continue;
        if (a->x0 < 0 || a->x1 > w || a->y0 < 0 || a->base > h) check(0, __FILE__, __LINE__, a->s);
        for (int j = 0; j < i; j++) {
            const mark_t *b = &k->mark[j];
            if (b->what != TEXT || fminf(a->x1, b->x1) - fmaxf(a->x0, b->x0) < 0.5f || fminf(a->y1, b->y1) - fmaxf(a->y0, b->y0) < 0.5f) continue;
            char both[300];
            snprintf(both, sizeof both, "\"%s\" is written over \"%s\"", a->s, b->s);
            check(0, __FILE__, __LINE__, both);
        }
    }
    CHECK(k->n > 0);
}

static canvas_t canvas(screen_t *k) { return (canvas_t){(uint32_t *)(void *)k, (int)PANEL_WIDTH * 2, (int)PANEL_WIDTH * 2, (int)PANEL_HEIGHT * 2, 2, NULL}; }

static void draw(view_t v) {
    canvas_t c = canvas(&g_screen);
    memset(&g_screen, 0, sizeof g_screen);
    g_state.page = v.page;
    g_regions = panel_draw(&c, &v, &g_state, g_region, NULL, NULL, NULL);
    check_tidy(&g_screen, PANEL_WIDTH, PANEL_HEIGHT);
}

// ---- A machine whose every number is different --------------------------------------------
#define NOW 1000000.0      // since the Mac started: 11 days and almost 14 hours
#define UNIX 1767256530.0  // Thursday, 1 January 2026, 14:05:30 where the clocks are 5:30 ahead
#define SINCE_MIDNIGHT (14 * 3600 + 5 * 60 + 30)

static const snapshot_t kMac = {
    .cpu = 0.39f, .cpu_user = 0.28f, .cpu_system = 0.11f, .cores = 10, .clusters = 2,
    .core = {0.8f, 0.6f, 0.4f, 0.2f, 0.1f, 0.1f, 0.1f, 0.1f, 0.1f, 0.4f}, .cluster = {0, 0, 0, 0, 1, 1, 1, 1, 1, 1},
    .cluster_name = {"Performance", "Efficiency"},
    .has_gpu = 1, .gpu = 0.12f, .gpu_memory = 2ull << 30,
    .mem_total = 32ull << 30, .mem_used = 24ull << 30, .mem_app = 14ull << 30, .mem_wired = 4ull << 30, .mem_compressed = 6ull << 30,
    .mem_cached = 5ull << 30, .swap_used = 1536ull << 20, .mem_pressure = 1,
    .online = 1, .net_in = 1.24e6, .net_out = 84e3, .interface = "en0", .network = "Wi-Fi", .address = "192.168.1.20",
    .disk_total = 1000000000000, .disk_free = 300000000000, .disk_read = 6.4e6, .disk_write = 2.1e6,
    .watts = 18.3f, .cpu_temp = 62, .gpu_temp = 54, .fans = 2, .fan_rpm = {1350, 1455}, .fan_max = {4296, 4744},
    .has_battery = 1, .battery = 0.83f, .battery_minutes = 312, .battery_health = 0.94f, .battery_cycles = 214,
    .accessories = 2, .accessory = {{"Trackpad", 0.76f}, {"Mouse", 0.15f}},
};

// The older half of what a graph shows, and the newer half.
static const struct { float old, young, swing; } kPast[H_COUNT] = {
    [H_CPU] = {0.2f, 0.6f, 0.1f},     [H_CPU_SYSTEM] = {0.01f, 0.01f, 0},   [H_GPU] = {0.3f, 0.5f, 0.1f},       [H_MEMORY] = {0.4f, 0.7f, 0.1f},
    [H_NET_IN] = {2e6f, 6e6f, 1e6f},  [H_NET_OUT] = {1e6f, 3e6f, 5e5f},     [H_DISK_READ] = {2e7f, 6e7f, 1e7f}, [H_DISK_WRITE] = {1e7f, 3e7f, 5e6f},
    [H_POWER] = {30, 45, 3},          [H_TEMPERATURE] = {50, 60, 1},
};
static const int kMinutes[RANGE_COUNT] = {5, 60, 24 * 60, HISTORY_MINUTES};

static void past(range_t range) {
    history_open(NULL);
    double minute = floor(UNIX / 60) * 60;
    for (int s = 0; s < H_COUNT; s++) {
        if (range == RANGE_LIVE) {
            for (int ago = 400; ago >= 0; ago--) history_add((series_t)s, NOW - ago, UNIX - ago, 1, ago >= 150 ? kPast[s].old : kPast[s].young);
            continue;
        }
        for (int ago = kMinutes[range] - 1; ago >= 0; ago--) {
            float v = ago >= kMinutes[range] / 2 ? kPast[s].old : kPast[s].young;
            double t = minute - ago * 60;
            history_add((series_t)s, NOW + (t - UNIX) + 10, t + 10, 10, v - kPast[s].swing);
            history_add((series_t)s, NOW + (t - UNIX) + 20, t + 20, 10, v + kPast[s].swing);
        }
    }
    for (int ago = 0; ago < kMinutes[range]; ago++) history_set_top(minute - ago * 60, ago >= kMinutes[range] / 2 ? "Older" : "Younger", 2);
}

static void apps(int n) {
    static const app_t some[] = {
        {"Xcode", 0, 0, 501, 1}, {"Safari", 0, 0, 502, 1}, {"\xc3\x9c" "bersicht", 0, 0, 503, 1}, {"kernel_task", 0, 0, 0, 0},
        {"Mail", 0, 0, 505, 1}, {"Music", 0, 0, 506, 1}, {"Notes", 0, 0, 507, 1}, {"Maps", 0, 0, 508, 1}, {"Clock", 0, 0, 509, 1},
    };
    static const float share[] = {1, 0.5f, 0.25f, 0.2f, 0.15f, 0.1f, 0.08f, 0.06f, 0.05f};
    static const struct { float first, second; } most[PAGE_COUNT] = {
        [M_CPU] = {2.84f}, [M_GPU] = {0.4f}, [M_MEMORY] = {8.0f * (1 << 30)}, [M_NETWORK] = {4e6f, 2e5f}, [M_DISK] = {3e7f, 4e6f}, [M_POWER] = {4},
    };
    g_state.apps = MIN(n, APP_ROWS);
    g_state.apps_ready = 1;
    for (int i = 0; i < g_state.apps; i++) {
        g_state.app[i] = some[i];
        g_state.app[i].value = most[g_state.page].first * share[i];
        g_state.app[i].second = most[g_state.page].second * share[i];
    }
}

static void usual(void) {
    config_default(&g_state.config);
    g_state.snapshot = kMac;
    g_state.now = NOW;
    g_state.unix_now = UNIX;
    g_state.heat = 1;
    g_state.apps = 0;
    g_state.apps_ready = 1;
}

static void show(int page) {
    g_state.page = page;
    apps(APP_ROWS);
    draw((view_t){.page = page});
}

// ---- The panel ------------------------------------------------------------------------------
static void tiles_say_their_metric_and_number(void) {
    static const char *const want[PAGE_COUNT] = {"CPU 39%", "GPU 12%", "Memory 75%", "Network 1.2M", "Disk 70%", "Power 18W"};
    usual();
    past(RANGE_LIVE);
    for (int page = 0; page < PAGE_COUNT; page++) {
        show(page);
        for (int i = 0; i < PAGE_COUNT; i++) CHECK_STR(read_region(region(R_TILE, i)), want[i]);
    }
}

// The dot, bar or line of a color inside a region. n: which one.
static const mark_t *shape(what_t what, const region_t *r, color_t color, int n) {
    for (int i = 0; i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == what && (m->color == color || (what == GRAPH && !m->color && m->fill == color)) && inside(m, r->x, r->y, r->w, r->h) && !n--) return m;
    }
    return NULL;
}
static float across(const mark_t *m) { return m ? m->x1 - m->x0 : 0; }
static float high(const mark_t *m) { return m ? m->y1 - m->y0 : 0; }

static void tiles_picture_their_number(void) {
    const theme_t *t = theme(0);
    usual();
    past(RANGE_LIVE);
    show(M_CPU);
    static const struct { metric_t m; float old, young; } want[] = {{M_CPU, 0.2f, 0.6f}, {M_GPU, 0.3f, 0.5f}, {M_MEMORY, 0.4f, 0.7f}, {M_NETWORK, 0.2f, 0.6f}, {M_POWER, 0.6f, 0.9f}};
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++) {
        const mark_t *g = shape(GRAPH, region(R_TILE, want[i].m), t->metric[want[i].m], 0);
        CHECK(g != NULL);
        if (!g) continue;
        CHECK_NEAR(g->level[0], want[i].old, 0.01);
        CHECK_NEAR(g->level[SAMPLES - 1], want[i].young, 0.01);
    }
    const mark_t *out = shape(GRAPH, region(R_TILE, M_NETWORK), t->ink2, 0);
    CHECK(out && fabsf(out->level[SAMPLES - 1] - 0.3f) < 0.01f);
    const region_t *disk = region(R_TILE, M_DISK);
    CHECK_NEAR(across(shape(BOX, disk, t->metric[M_DISK], 0)) / across(shape(BOX, disk, t->track, 0)), 0.7, 0.01);
    for (int page = 0; page < PAGE_COUNT; page++) {  // the chosen one wears a ring
        show(page);
        for (int i = 0; i < PAGE_COUNT; i++) CHECK((shape(RING, region(R_TILE, i), t->metric[i], 0) != NULL) == (i == page));
    }
    // In need of attention both change color, and say so.
    g_state.snapshot.mem_pressure = 2;
    g_state.snapshot.disk_free = 20000000000;
    show(M_CPU);
    CHECK_STR(read_region(region(R_TILE, M_MEMORY)), "Memory! 75%");
    CHECK_STR(read_region(region(R_TILE, M_DISK)), "Disk! 98%");
    CHECK(shape(GRAPH, region(R_TILE, M_MEMORY), t->attention[WARNING], 0) != NULL);
    CHECK(shape(BOX, region(R_TILE, M_DISK), t->attention[CRITICAL], 0) != NULL);
}

static void the_big_number_is_the_page_s(void) {
    static const char *const want[PAGE_COUNT] = {"39%", "12%", "75%", "1.2 MB/s", "6.4 MB/s", "18.3 W"};
    usual();
    for (int range = 0; range < RANGE_COUNT; range++) {
        past((range_t)range);
        for (int page = 0; page < PAGE_COUNT; page++) {
            draw((view_t){.page = page, .range = (range_t)range});
            CHECK_STR(hero(), want[page]);  // what is true now, whatever the graph covers
            CHECK(head_has(metric_name((metric_t)page)));
            if (page == M_CPU) CHECK(head_has("3.9 of 10 cores busy"));
            if (page == M_GPU) CHECK(head_has("2.0 GB of memory in use"));
            if (page == M_MEMORY) CHECK(head_has("24.0 GB of 32.0 GB used"));
            if (page == M_NETWORK) CHECK(head_has("Wi-Fi")), check_pair("in", "1.2 MB/s", "out", "84 KB/s");
            if (page == M_DISK) CHECK(head_has("70% used, 300 GB free")), check_pair("read", "6.4 MB/s", "write", "2.1 MB/s");
        }
    }
}

static void ranges_say_what_they_choose(void) {
    static const char *const want[RANGE_COUNT] = {"5m", "1h", "24h", "7d"};
    usual();
    draw((view_t){0});
    for (int i = 0; i < RANGE_COUNT; i++) CHECK_STR(read_region(region(R_RANGE, i)), want[i]);
    CHECK_STR(read_region(region(R_SETTINGS, 0)), "Settings");
    CHECK_STR(read_region(region(R_ACTIVITY_MONITOR, 0)), "Activity Monitor");
}

static void the_chart_and_its_scale_agree(void) {
    static const struct { const char *full, *half, *full_short, *half_short; float top, top_live; series_t series; } want[PAGE_COUNT] = {
        [M_CPU] = {"100%", "50%", "", "", 1, 1, H_CPU}, [M_GPU] = {"100%", "50%", "", "", 1, 1, H_GPU}, [M_MEMORY] = {"100%", "50%", "", "", 1, 1, H_MEMORY},
        [M_NETWORK] = {"10 MB/s", "5.0 MB/s", "10M", "5.0M", 1e7f, 1e7f, H_NET_IN}, [M_DISK] = {"100 MB/s", "50 MB/s", "100M", "50M", 1e8f, 1e8f, H_DISK_READ},
        [M_POWER] = {"50 W", "25 W", "", "", 50, 50, H_POWER},
    };
    const theme_t *t = theme(0);
    usual();
    for (int range = 0; range < RANGE_COUNT; range++) {
        past((range_t)range);
        for (int page = 0; page < PAGE_COUNT; page++) {
            draw((view_t){.page = page, .range = (range_t)range});
            const region_t *r = region(R_CHART, 0);
            char full[64], brief[64];
            snprintf(full, sizeof full, "%s %s", want[page].full, want[page].half);
            snprintf(brief, sizeof brief, "%s %s", want[page].full_short, want[page].half_short);
            const char *scale = read_box(&g_screen, 0, r->y - 5, PANEL_WIDTH, r->h);  // the full height above the half
            CHECK_STR(scale, want[page].full_short[0] && !strcmp(scale, brief) ? brief : full);

            for (int k = 0; k < (page == M_NETWORK || page == M_DISK ? 2 : 1); k++) {
                const mark_t *g = shape(GRAPH, r, k ? t->ink2 : t->metric[page], 0);
                CHECK(g != NULL);
                if (!g) continue;
                CHECK_NEAR(g->x0, r->x, 1);
                CHECK_NEAR(g->x1, r->x + r->w, 1);
                CHECK_NEAR(g->y1, r->y + r->h, 1);
                CHECK_NEAR(g->level[8], kPast[want[page].series + k].old / want[page].top, 0.01);
                CHECK_NEAR(g->level[24], kPast[want[page].series + k].young / want[page].top, 0.01);
            }
            if (range == RANGE_LIVE) continue;
            int peaks = 0;  // behind it
            for (int i = 0; i < g_screen.n; i++) {
                const mark_t *g = &g_screen.mark[i];
                float want_peak = (kPast[want[page].series].young + kPast[want[page].series].swing) / want[page].top;
                if (g->what == GRAPH && inside(g, r->x, r->y, r->w, r->h)) peaks += fabsf(g->level[24] - want_peak) < 0.01f;
            }
            CHECK(peaks == 1);
        }
    }
}

// Of a clock in the text: minutes since midnight, -1: there is none.
static int clock_in(const char *s) {
    for (; *s; s++) {
        int h, m;
        if (s[0] < '0' || s[0] > '9' || sscanf(s, "%d:%2d", &h, &m) != 2) continue;
        if (strstr(s, "PM") && h < 12) h += 12;
        if (strstr(s, "AM") && h == 12) h = 0;
        return h * 60 + m;
    }
    return -1;
}

static void check_time(const char *said, double unix_time, double slack, int with_day) {
    time_t t = (time_t)unix_time;
    struct tm tm;
    localtime_r(&t, &tm);
    double off = fabs(clock_in(said) * 60.0 - (tm.tm_hour * 3600 + tm.tm_min * 60 + tm.tm_sec));
    if (fmin(off, 86400 - off) > slack + 60) {
        char what[200];
        snprintf(what, sizeof what, "\"%s\" at %02d:%02d", said, tm.tm_hour, tm.tm_min);
        check(0, __FILE__, __LINE__, what);
    }
    char day[8];
    strftime(day, sizeof day, "%a", &tm);
    CHECK(!with_day || strstr(said, day));
}

static void pointing_reads_that_moment(void) {
    static const struct { const char *old, *young, *old_second, *young_second, *old_peak, *young_peak; } want[PAGE_COUNT] = {
        [M_CPU] = {"20%", "60%", "", "", "peak 30%", "peak 70%"}, [M_GPU] = {"30%", "50%", "", "", "peak 40%", "peak 60%"},
        [M_MEMORY] = {"40%", "70%", "", "", "peak 50%", "peak 80%"}, [M_NETWORK] = {"2.0 MB/s", "6.0 MB/s", "1.0 MB/s", "3.0 MB/s", "", ""},
        [M_DISK] = {"20 MB/s", "60 MB/s", "10 MB/s", "30 MB/s", "", ""}, [M_POWER] = {"30.0 W", "45.0 W", "", "", "peak 33.0 W", "peak 48.0 W"},
    };
    usual();
    for (int range = 0; range < RANGE_COUNT; range++) {
        past((range_t)range);
        for (int i = 0; i < 2 * PAGE_COUNT; i++) {
            int page = i / 2, young = i % 2;
            view_t v = {.page = page, .range = (range_t)range};
            draw(v);
            v.hover = R_CHART;
            v.hover_x = region(R_CHART, 0)->w * (young ? 0.75f : 0.25f);
            draw(v);
            double seconds = kMinutes[range] * 60.0, ago = seconds * (young ? 0.25 : 0.75);
            CHECK_STR(hero(), young ? want[page].young : want[page].old);
            if (want[page].old_second[0]) check_pair(page == M_DISK ? "read" : "in", hero(), page == M_DISK ? "write" : "out", young ? want[page].young_second : want[page].old_second);
            CHECK(!head_has("cores busy") && !head_has("in use") && !head_has("used"));  // that is about now
            if (range == RANGE_LIVE) {
                int m = 0, s = 0;
                const char *said = head(), *at = strstr(said, " min ");
                while (at && at > said && at[-1] >= '0' && at[-1] <= '9') at--;
                CHECK(at && sscanf(at, "%d min %d s ago", &m, &s) == 2);
                CHECK_NEAR(m * 60 + s, ago, 3);
                continue;
            }
            check_time(head(), UNIX - ago, seconds / 250, range == RANGE_WEEK);
            CHECK(head_has(young ? want[page].young_peak : want[page].old_peak));
            CHECK(head_has(young ? "Younger" : "Older") == (page == M_CPU));
            CHECK(!head_has(young ? "Older" : "Younger"));
        }
    }
    draw((view_t){.hover = R_CHART, .hover_x = 1e4f});  // the newest column
    past(RANGE_LIVE);
    draw((view_t){.hover = R_CHART, .hover_x = 1e4f});
    CHECK(head_has("0 s ago"));
    past(RANGE_HOUR);
    draw((view_t){.range = RANGE_HOUR, .clock_12h = 1, .hover = R_CHART, .hover_x = region(R_CHART, 0)->w * 0.75f});
    CHECK(head_has(":") && head_has(" PM"));
}

// One busy minute among idle ones: its column, its time and its app belong together.
static void a_minute_keeps_its_time_and_its_app(void) {
    usual();
    history_open(NULL);
    double minute = floor(UNIX / 60) * 60;
    for (int ago = 59; ago >= 0; ago--) history_add(H_CPU, NOW - ago * 60, minute - ago * 60 + 20, 20, ago == 20 ? 1 : 0.1f);
    for (int ago = 0; ago < 60; ago++) history_set_top(minute - ago * 60, ago == 20 ? "Busy" : "Idle", ago == 20 ? 10 : 1);
    draw((view_t){.range = RANGE_HOUR});
    float w = region(R_CHART, 0)->w;
    for (int ago = 19; ago <= 21; ago++) {
        draw((view_t){.range = RANGE_HOUR, .hover = R_CHART, .hover_x = w * (1 - ((float)ago + 0.5f) / 60)});
        CHECK(head_has(ago == 20 ? "Busy" : "Idle"));
        CHECK((atoi(hero()) > 90) == (ago == 20));
        CHECK(clock_in(head()) == 14 * 60 + 5 - ago);
    }
}

static void times_stand_where_they_belong(void) {
    usual();
    for (int range = 0; range < RANGE_COUNT; range++) {
        past((range_t)range);
        draw((view_t){.range = (range_t)range});
        const region_t *r = region(R_CHART, 0);
        double seconds = kMinutes[range] * 60.0;
        int marks = 0;
        for (int i = 0; i < g_screen.n; i++) {
            const mark_t *m = &g_screen.mark[i];
            if (m->what != TEXT || m->base <= r->y + r->h || m->base > r->y + r->h + 16) continue;
            double ago = seconds * (1 - ((m->x0 + m->x1) / 2 - r->x) / r->w);
            marks++;
            if (range == RANGE_LIVE) {
                CHECK_NEAR(atoi(m->s) * 60, ago, 3);
                CHECK(strstr(m->s, " min") != NULL);
            } else if (range == RANGE_WEEK) {  // stands at the start of its day
                time_t t = (time_t)(UNIX - ago + seconds / 100);
                char day[8];
                struct tm tm;
                strftime(day, sizeof day, "%a", localtime_r(&t, &tm));
                CHECK_STR(m->s, day);
                CHECK(tm.tm_hour * 3600 + tm.tm_min * 60 < seconds / 50);
            } else {
                check_time(m->s, UNIX - ago, seconds / 100, 0);
                CHECK(clock_in(m->s) % (range == RANGE_HOUR ? 15 : 360) == 0);
            }
        }
        CHECK(marks >= 3);
    }
}

static void every_fact_has_its_value(void) {
    usual();
    past(RANGE_LIVE);
    show(M_CPU);
    CHECK_STR(fact("User"), "28%");
    CHECK_STR(fact("System"), "11%");
    CHECK_STR(fact("Temperature"), "62" CH_DEGREE);
    CHECK_STR(fact("Thermal state"), "Warm");
    CHECK_STR(fact("Uptime"), "11d 13h");
    show(M_GPU);
    CHECK_STR(fact("Average"), "40%");
    CHECK_STR(fact("Peak"), "50%");
    CHECK_STR(fact("Temperature"), "54" CH_DEGREE);
    show(M_MEMORY);
    CHECK_STR(fact("App memory"), "14.0 GB");
    CHECK_STR(fact("Wired"), "4.0 GB");
    CHECK_STR(fact("Compressed"), "6.0 GB");
    CHECK_STR(fact("Cached files"), "5.0 GB");
    CHECK_STR(fact("Swap"), "1.5 GB");
    CHECK_STR(fact("Pressure"), "Normal");
    show(M_NETWORK);
    CHECK_STR(fact("Address"), "192.168.1.20");
    show(M_DISK);
    CHECK_STR(fact("Used"), "700 GB");
    CHECK_STR(fact("Free"), "300 GB");
    CHECK_STR(fact("Can be freed"), "--");
    CHECK_STR(fact("Capacity"), "1.0 TB");
    show(M_POWER);
    CHECK_STR(fact("Battery"), "83%, 5h 12m");
    CHECK_STR(fact("Source"), "Battery");
    CHECK_STR(fact("Health"), "94%");
    CHECK_STR(fact("Cycles"), "214");
    CHECK_STR(fact("Fans"), "1350 of 4296, 1455 of 4744 rpm");
    g_state.snapshot.battery_cycles = 0;  // now it shares a row
    show(M_POWER);
    CHECK_STR(fact("Fans"), "1350, 1455 rpm");

    g_state.config.fahrenheit = 1;
    show(M_CPU);
    CHECK_STR(fact("Temperature"), "144" CH_DEGREE);
    past(RANGE_HOUR);  // of the graph, and of its peaks
    g_state.page = M_GPU;
    draw((view_t){.page = M_GPU, .range = RANGE_HOUR});
    CHECK_STR(fact("Average"), "40%");
    CHECK_STR(fact("Peak"), "60%");
}

static void facts_follow_the_state(void) {
    static const char *const heat[] = {"Normal", "Warm", "Limited", "Critical"};
    snapshot_t *s = &g_state.snapshot;
    usual();
    for (g_state.heat = 0; g_state.heat < 4; g_state.heat++) {
        show(M_CPU);
        CHECK_STR(fact("Thermal state"), heat[g_state.heat]);
    }
    s->mem_pressure = 2;
    show(M_MEMORY);
    CHECK_STR(fact("Pressure"), "High");
    s->mem_pressure = 4;
    show(M_MEMORY);
    CHECK_STR(fact("Pressure"), "Critical");
    s->plugged_in = 1;
    show(M_POWER);
    CHECK_STR(fact("Source"), "Adapter");
    s->charging = 1, s->battery_minutes = -1;
    show(M_POWER);
    CHECK_STR(fact("Source"), "Charging");
    CHECK_STR(fact("Battery"), "83%");
    s->fan_rpm[0] = s->fan_rpm[1] = 0;
    show(M_POWER);
    CHECK_STR(fact("Fans"), "Off");
    s->fans = 4, s->fan_rpm[2] = 1210, s->fan_rpm[3] = 900;  // the first two are off, the others are not
    show(M_POWER);
    CHECK_STR(fact("Fans"), "0 to 1210 rpm");
    s->fan_rpm[2] = s->fan_rpm[3] = 0;
    s->fans = 1, s->fan_rpm[0] = 2000;
    show(M_POWER);
    CHECK_STR(fact("Fan"), "2000 of 4296 rpm");
    s->fan_max[0] = 0;
    show(M_POWER);
    CHECK_STR(fact("Fan"), "2000 rpm");
    s->network[0] = 0;
    show(M_NETWORK);
    CHECK(head_has("en0"));
    s->online = 0, s->address[0] = 0;
    show(M_NETWORK);
    CHECK(head_has("Not connected"));
    CHECK_STR(fact("Address"), "--");
}

static void today_begins_at_midnight(void) {
    static const struct { series_t s; float rate; } use[] = {{H_NET_IN, 2e6f}, {H_NET_OUT, 5e5f}, {H_DISK_READ, 4e6f}, {H_DISK_WRITE, 1e5f}};
    usual();
    history_open(NULL);
    for (size_t i = 0; i < sizeof use / sizeof use[0]; i++) {
        for (int ago = SINCE_MIDNIGHT + 6 * 3600; ago > 30; ago -= 60)  // more yesterday than today
            history_add(use[i].s, NOW - ago + 60, UNIX - ago + 59, 60, ago > SINCE_MIDNIGHT ? 5 * use[i].rate : use[i].rate);
        history_add(use[i].s, NOW, UNIX, 30, use[i].rate);
    }
    show(M_NETWORK);
    CHECK_STR(fact("Received today"), "101 GB");
    CHECK_STR(fact("Sent today"), "25.4 GB");
    show(M_DISK);
    CHECK_STR(fact("Read today"), "203 GB");
    CHECK_STR(fact("Written today"), "5.1 GB");
}

// The small square in front of a fact is the key to the bar: same color, and as much of it.
static void check_share(const char *label, double share) {
    const mark_t *l = text_below(chart_end(), label), *key = NULL, *part = NULL;
    float full = region(R_CHART, 0)->w;
    for (int i = 0; l && i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == BOX && m->x1 <= l->x0 && l->x0 - m->x1 < 8 && across(m) < 10 && m->y0 < l->base && m->y1 > l->y0) key = m;
    }
    for (int i = 0; key && i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == BOX && m != key && m->color == key->color && m->y0 > l->base) part = !part || m->y0 < part->y0 ? m : part;
    }
    CHECK(part != NULL);
    float left = PANEL_WIDTH, right = 0;  // of the whole bar
    for (int i = 0; part && i < g_screen.n; i++) {
        const mark_t *m = &g_screen.mark[i];
        if (m->what == BOX && fabsf(m->y0 - part->y0) < 0.1f && fabsf(m->y1 - part->y1) < 0.1f) left = fminf(left, m->x0), right = fmaxf(right, m->x1);
    }
    full = right - left;
    if (part) CHECK_NEAR(across(part) / full, share, 0.012);
}

static void bars_match_their_facts(void) {
    usual();
    show(M_MEMORY);
    check_share("App memory", 14 / 32.0);
    check_share("Wired", 4 / 32.0);
    check_share("Compressed", 6 / 32.0);
    check_share("Cached files", 5 / 32.0);
    g_state.snapshot.disk_purgeable = 100000000000;
    show(M_DISK);
    CHECK_STR(fact("Can be freed"), "100 GB");
    check_share("Used", 0.6);  // the part that cannot
    check_share("Can be freed", 0.1);
    check_share("Free", 0.3);
}

static void every_core_has_its_bar(void) {
    const theme_t *t = theme(0);
    usual();
    show(M_CPU);
    const mark_t *card[MAX_CORES];
    int n = 0;
    for (int i = 0; i < g_screen.n; i++) {  // cards that cannot be clicked
        const mark_t *m = &g_screen.mark[i];
        if (m->what == BOX && m->color == t->card && !panel_hit(g_region, g_regions, (m->x0 + m->x1) / 2, (m->y0 + m->y1) / 2) && n < MAX_CORES) card[n++] = m;
    }
    CHECK(n == kMac.cores);
    for (int k = 0; k < n && k < kMac.cores; k++) {
        const region_t r = {R_NONE, 0, card[k]->x0, card[k]->y0, across(card[k]), high(card[k])};
        const mark_t *use = shape(BOX, &r, t->metric[M_CPU], 0);
        CHECK_NEAR(high(use) / high(card[k]), kMac.core[k], 0.03);
        CHECK(use && fabsf(use->y1 - card[k]->y1) < 0.1f);  // grows from the bottom
    }
    CHECK(text_below(chart_end(), "4 Performance, 50%") != NULL);
    CHECK(text_below(chart_end(), "6 Efficiency, 15%") != NULL);
}

static void accessories_show_their_charge(void) {
    const theme_t *t = theme(0);
    usual();
    show(M_POWER);
    CHECK_STR(fact("Trackpad"), "76%");
    CHECK_STR(fact("Mouse"), "15%");
    static const struct { const char *name; float level; int low; } want[] = {{"Trackpad", 0.76f, 0}, {"Mouse", 0.15f, 1}};
    for (int i = 0; i < 2; i++) {
        const mark_t *name = text_below(chart_end(), want[i].name);
        if (!name) continue;
        const region_t below = {R_NONE, 0, name->x0, name->base, PANEL_WIDTH / 2 - 16, 10};
        CHECK_NEAR(across(shape(BOX, &below, want[i].low ? t->attention[CRITICAL] : t->metric[M_POWER], 0)) / across(shape(BOX, &below, t->track, 0)), want[i].level, 0.01);
    }
}

static void drives_show_what_is_free(void) {
    const theme_t *t = theme(0);
    usual();
    show(M_DISK);
    float without = region(R_CHART, 0)->h;
    snapshot_t *s = &g_state.snapshot;
    for (int i = 0; i < MAX_DRIVES; i++) snprintf(s->drive[i].name, sizeof s->drive[i].name, "Drive %d", i + 1), s->drive[i].total = 1000000000000, s->drive[i].free = 100000000000ull * (unsigned)(i + 1);
    for (s->drives = 1; s->drives <= MAX_DRIVES + 2; s->drives++) {
        int shown = s->drives > MAX_DRIVES ? MAX_DRIVES - 1 : s->drives;
        show(M_DISK);
        CHECK(region(R_CHART, 0)->h < without);
        for (int i = 0; i < MAX_DRIVES; i++) {
            char name[16], left[16];
            snprintf(name, sizeof name, "Drive %d", i + 1), snprintf(left, sizeof left, "%d00 GB free", i + 1);
            const mark_t *m = text_below(chart_end(), name);
            CHECK((m != NULL) == (i < shown));
            if (!m) continue;
            CHECK_STR(fact(name), left);
            const region_t below = {R_NONE, 0, m->x0, m->base, s->drives == 1 ? PANEL_WIDTH - 24 : PANEL_WIDTH / 2 - 16, 10};
            CHECK_NEAR(across(shape(BOX, &below, t->metric[M_DISK], 0)) / across(shape(BOX, &below, t->track, 0)), 0.9 - 0.1 * i, 0.01);
        }
        CHECK((text_below(chart_end(), "2 more drives") != NULL) == (s->drives == MAX_DRIVES + 1));
        char label[64], value[MAX_SPOKEN];
        panel_describe(&g_region[g_regions - g_state.apps - 3], &(view_t){.page = M_DISK}, &g_state, label, value);  // the last one before the apps
        CHECK_STR(label, s->drives > MAX_DRIVES ? "More drives" : s->drive[s->drives - 1].name);
        if (s->drives == MAX_DRIVES + 1) CHECK_STR(value, "2");
    }
    s->drives = 0;
    show(M_DISK);
    CHECK(region(R_CHART, 0)->h == without);
    s->drives = 1, s->drive[0].total = s->drive[0].free = 0;  // a volume that does not say
    show(M_DISK);
    CHECK(text_below(chart_end(), "Drive 1") != NULL);
}

static void rows_say_who_uses_how_much(void) {
    static const struct { const char *first, *second, *title, *more; } want[PAGE_COUNT] = {
        [M_CPU] = {"Xcode 284%", "Safari 142%", "100% = one core", ""}, [M_GPU] = {"Xcode 40.0%", "Safari 20.0%", "of the GPU", ""},
        [M_MEMORY] = {"Xcode 8.0 GB", "Safari 4.0 GB", "in memory", ""}, [M_NETWORK] = {"Xcode 4.0 MB/s 200 KB/s", "Safari 2.0 MB/s 100 KB/s", "in", "out"},
        [M_DISK] = {"Xcode 30 MB/s 4.0 MB/s", "Safari 15 MB/s 2.0 MB/s", "read", "write"}, [M_POWER] = {"Xcode 4.0 W", "Safari 2.0 W", "CPU power", ""},
    };
    usual();
    for (int page = 0; page < PAGE_COUNT; page++) {
        show(page);
        CHECK_STR(read_region(region(R_APP, g_state.app[0].pid)), want[page].first);
        CHECK_STR(read_region(region(R_APP, g_state.app[1].pid)), want[page].second);
        const mark_t *title = text_below(chart_end(), want[page].title), *more = text_below(chart_end(), want[page].more);
        CHECK(title != NULL && (more != NULL || !want[page].more[0]));
        for (int i = 0; i < g_state.apps; i++) {
            const region_t *r = region(R_APP, g_state.app[i].pid);
            CHECK(!strncmp(read_region(r), g_state.app[i].name, strlen(g_state.app[i].name)));  // a click means who is written there
            float bar = 0, column[2] = {0};
            int n = 0;
            for (int k = 0; k < g_screen.n; k++) {
                const mark_t *m = &g_screen.mark[k];
                if (!inside(m, r->x, r->y, r->w, r->h)) continue;
                if (m->what == BOX) bar = across(m);
                if (m->what == TEXT && strcmp(m->s, g_state.app[i].name) && n < 2) column[n++] = m->x1;
            }
            CHECK_NEAR(bar / r->w, g_state.app[i].value / g_state.app[0].value, 0.02);
            if (title) CHECK_NEAR(title->x1, fminf(column[0], n > 1 ? column[1] : column[0]), 1);  // each column stands below its title
            if (more) CHECK_NEAR(more->x1, fmaxf(column[0], column[1]), 1);
        }
    }
}

static void without_apps_it_says_why(void) {
    usual();
    for (int page = 0; page < PAGE_COUNT; page++) {
        apps(APP_ROWS);
        g_state.apps = g_state.apps_ready = 0;  // the rows of the last page are still in the state
        draw((view_t){.page = page});
        CHECK(text_below(chart_end(), "Measuring") && !text_below(chart_end(), "Xcode") && !region(R_APP, g_state.app[0].pid)->kind);
        g_state.apps_ready = 1;
        draw((view_t){.page = page});
        CHECK(text_below(chart_end(), "Nothing to see right now") && !text_below(chart_end(), "Xcode"));
    }
}

static void a_missing_sensor_is_not_a_zero(void) {
    usual();
    snapshot_t *s = &g_state.snapshot;
    s->cpu_temp = s->gpu_temp = 0;
    s->watts = 0;
    s->fans = 0;
    s->has_battery = 0;
    s->accessories = 0;
    show(M_CPU);
    CHECK_STR(fact("Temperature"), "--");
    show(M_GPU);
    CHECK_STR(fact("Temperature"), "--");
    show(M_POWER);
    CHECK_STR(hero(), "--");
    CHECK(head_has("Not available"));
    CHECK_STR(read_region(region(R_TILE, M_POWER)), "Power --");
    CHECK(!text_below(chart_end(), "Battery") && !text_below(chart_end(), "Fan") && !text_below(chart_end(), "Fans") && !text_below(chart_end(), "Health"));
}

static void no_history_is_said_too(void) {
    usual();
    history_open(NULL);
    for (int page = 0; page < PAGE_COUNT; page++)
        for (int range = 0; range < RANGE_COUNT; range++) {
            view_t v = {.page = page, .range = (range_t)range};
            draw(v);
            const region_t *r = region(R_CHART, 0);
            CHECK(strstr(read_region(r), "No history yet") != NULL);
            v.hover = R_CHART, v.hover_x = r->w / 2;
            draw(v);
            CHECK_STR(hero(), "No data");
        }
}

static void the_largest_numbers_fit(void) {
    usual();
    past(RANGE_LIVE);
    snapshot_t *s = &g_state.snapshot;
    s->cpu = s->gpu = s->cpu_user = s->cpu_system = s->battery = s->battery_health = 1;
    for (int i = 0; i < s->cores; i++) s->core[i] = 1;
    s->net_in = s->net_out = s->disk_read = s->disk_write = 999e9;
    s->mem_total = s->mem_used = 1536ull << 30, s->mem_app = s->mem_cached = 1000ull << 30;
    s->disk_total = 16000000000000, s->disk_free = 0;
    s->watts = 412, s->fans = MAX_FANS, s->fan_rpm[0] = s->fan_rpm[1] = s->fan_rpm[2] = s->fan_rpm[3] = 12000, s->battery_cycles = 10000;
    s->accessories = MAX_ACCESSORIES;
    for (int i = 0; i < MAX_ACCESSORIES; i++) memset(s->accessory[i].name, 'W', sizeof s->accessory[i].name - 1);
    s->drives = MAX_DRIVES;
    for (int i = 0; i < MAX_DRIVES; i++) memset(s->drive[i].name, 'W', sizeof s->drive[i].name - 1), s->drive[i].total = 16000000000000, s->drive[i].free = 999000000000;
    strcpy(s->address, "255.255.255.255");
    static const float most[PAGE_COUNT] = {[M_CPU] = 64, [M_GPU] = 1, [M_MEMORY] = 1.5e12f, [M_NETWORK] = 999e6f, [M_DISK] = 999e6f, [M_POWER] = 400};
    for (int page = 0; page < PAGE_COUNT; page++) {
        g_state.page = page;
        apps(APP_ROWS);
        for (int i = 0; i < g_state.apps; i++) memset(g_state.app[i].name, 'W', APP_NAME - 1), g_state.app[i].value = most[page];
        for (int range = 0; range < RANGE_COUNT; range++) draw((view_t){.page = page, .range = (range_t)range});  // draw() finds what overlaps
    }
    show(M_CPU);
    CHECK_STR(read_region(region(R_TILE, M_POWER)), "Power 412W");
}

// Frames in turns, as in the app: words of an earlier page or state never stay behind.
static void nothing_old_stays_on_screen(void) {
    static screen_t frame[3];
    static panel_held_t held[3];
    memset(frame, 0, sizeof frame);
    memset(held, 0, sizeof held);
    usual();
    past(RANGE_LIVE);
    for (int k = 0; k < 90; k++) {
        view_t v = {.page = k / 4 % PAGE_COUNT, .range = (range_t)(k / 9 % RANGE_COUNT)};
        if (k % 5 == 3) v.hover = R_CHART, v.hover_x = 40;
        g_state.page = v.page;
        apps(k % 7 == 0 ? 0 : 1 + k % APP_ROWS);
        g_state.snapshot.cpu = (float)(k % 11) / 11;
        g_state.snapshot.accessories = k % 3;
        g_state.snapshot.drives = k / 5 % (MAX_DRIVES + 2);
        g_state.snapshot.online = k % 13 != 0;
        canvas_t at = canvas(&frame[k % 3]), was = canvas(&frame[(k + 2) % 3]);
        region_t r[MAX_REGIONS];
        panel_draw(&at, &v, &g_state, r, &held[k % 3], &was, &held[(k + 2) % 3]);
        draw(v);
        CHECK_STR(read_box(&frame[k % 3], 0, 0, PANEL_WIDTH, PANEL_HEIGHT), read_box(&g_screen, 0, 0, PANEL_WIDTH, PANEL_HEIGHT));
        CHECK(frame[k % 3].n == g_screen.n);
    }
}

static void drop(char *text, const char *words) {
    char *at = strstr(text, words);
    CHECK(at != NULL);
    if (at) memmove(at, at + strlen(words), strlen(at + strlen(words)) + 1);
}

static void spoken_as_written(void) {
    char label[64], value[MAX_SPOKEN];
    usual();
    past(RANGE_LIVE);
    for (int page = 0; page < PAGE_COUNT; page++) {
        show(page);
        view_t v = {.page = page};
        for (int i = 0; i < g_regions; i++) {
            const region_t *r = &g_region[i];
            if (r->kind != R_TILE && r->kind != R_APP) continue;
            char spoken[224];
            panel_describe(r, &v, &g_state, label, value);
            snprintf(spoken, sizeof spoken, "%s %s", label, value);
            if (r->kind == R_APP && page == M_NETWORK) drop(spoken, " in,"), drop(spoken, " out");  // on screen the titles say it
            if (r->kind == R_APP && page == M_DISK) drop(spoken, " read,"), drop(spoken, " write");
            CHECK_STR(spoken, read_region(r));
        }
        panel_describe(region(R_CHART, 0), &v, &g_state, label, value);
        CHECK(strstr(label, metric_name((metric_t)page)) && strstr(label, "5 minutes"));
        panel_describe(region(R_RANGE, RANGE_DAY), &v, &g_state, label, value);
        CHECK_STR(label, "24 hours");
    }
    g_state.snapshot.mem_pressure = 2;
    show(M_CPU);
    CHECK_STR(read_region(region(R_TILE, M_MEMORY)), "Memory! 75%");
    panel_describe(region(R_TILE, M_MEMORY), &(view_t){.page = M_CPU}, &g_state, label, value);
    CHECK_STR(value, "75%, needs attention");
}

// ---- The menu bar ---------------------------------------------------------------------------
static sheet_t g_sheet;
static strip_layout_t g_layout;

static const char *tile(int i) { return read_box(screen_of(&(canvas_t){.px = frame(&g_sheet, g_sheet.front).px}), g_layout.tile[i].x, 0, g_layout.tile[i].w, STRIP_HEIGHT); }

// How high the bar that is `back` from the newest is filled, as a share of its track. -1: it has not this color.
static float bar(int i, float y, float h, int back, color_t color) {
    const screen_t *k = screen_of(&(canvas_t){.px = frame(&g_sheet, g_sheet.front).px});
    const tile_t *t = &g_layout.tile[i];
    float x = t->x + t->w - 4 - (t->style == STYLE_GRAPH && t->metric == M_NETWORK ? 4 : 3) * (float)back, low = 100, high = 0, fill = -1;
    for (int j = 0; j < k->n; j++) {
        const mark_t *m = &k->mark[j];
        if (m->what != BOX || m->x0 > x || m->x1 < x || m->x1 - m->x0 > 7 || m->y0 < y || m->y1 > y + h) continue;
        low = fminf(low, m->y0), high = fmaxf(high, m->y1);
        if (m->color == color) fill = m->y1 - m->y0;
    }
    return fill < 0 ? -1 : fill / (high - low);
}

static void menu_bar(const char *tiles) {
    CHECK(config_parse_tiles(&g_state.config, tiles));
    strip_layout(&g_state.config, &g_state.snapshot, &g_layout);
    sheet_free(&g_sheet);
    strip_reset(&g_sheet, &g_layout, 2);
    strip_draw(&g_sheet, &g_layout, &g_state.config, &g_state.snapshot, NOW, 0);
    check_tidy(screen_of(&(canvas_t){.px = frame(&g_sheet, g_sheet.front).px}), g_layout.width, STRIP_HEIGHT);
}

static void the_menu_bar_says_the_same(void) {
    static const char *const both[] = {"CPU 39%", "GPU 12%", "RAM 75%", "NET " CH_DOWN " 1.2M", "SSD 70%", "PWR 18W", ("TMP 62" CH_DEGREE), "BAT 83%"};
    static const char *const graph[] = {"CPU", "GPU", "RAM", CH_DOWN "1.2M", "SSD", "PWR", "TMP", "BAT"};
    usual();
    past(RANGE_LIVE);
    menu_bar("cpu:both,gpu:both,memory:both,network:both,disk:both,power:both,temperature:both,battery:both");
    for (int i = 0; i < M_COUNT; i++) CHECK_STR(tile(i), both[i]);
    menu_bar("cpu:graph,gpu:graph,memory:graph,network:graph,disk:graph,power:graph,temperature:graph,battery:graph");
    for (int i = 0; i < M_COUNT; i++) CHECK_STR(tile(i), graph[i]);
    menu_bar("battery:number,network:number,cpu:number");  // in the order chosen, up above down
    CHECK_STR(tile(0), "BAT 83%");
    CHECK_STR(tile(1), CH_UP " 84K " CH_DOWN " 1.2M");
    CHECK_STR(tile(2), "CPU 39%");
    g_state.snapshot.net_out = 88e6;  // now out is faster
    menu_bar("network:both,cpu:both");
    CHECK_STR(tile(0), "NET " CH_UP " 88M");
    CHECK(fabsf(g_layout.tile[0].w - g_layout.tile[1].w) < 0.01f);  // no wider than the others
    menu_bar("network:graph");
    CHECK_STR(tile(0), CH_UP "88M");
}

static int capsules(int i) {  // boxes as large as the tile
    const screen_t *k = screen_of(&(canvas_t){.px = frame(&g_sheet, g_sheet.front).px});
    const tile_t *t = &g_layout.tile[i];
    int n = 0;
    for (int j = 0; j < k->n; j++) n += k->mark[j].what == BOX && fabsf(k->mark[j].x0 - t->x) < 0.1f && fabsf(k->mark[j].x1 - t->x - t->w) < 0.1f && k->mark[j].y1 - k->mark[j].y0 >= STRIP_HEIGHT;
    return n;
}

static void the_menu_bar_draws_the_same(void) {
    const theme_t *t = theme(0);
    usual();
    past(RANGE_LIVE);
    menu_bar("cpu:both,network:both,disk:both,battery:graph,temperature:graph");
    for (int i = 0; i < 5; i++) CHECK(capsules(i) == 1);
    CHECK_NEAR(bar(0, 0, 22, 0, t->metric[M_CPU]), 0.6, 0.04);
    CHECK_NEAR(bar(0, 0, 22, 7, t->metric[M_CPU]), 0.2, 0.04);  // three minutes ago
    CHECK_NEAR(bar(1, 0, 22, 0, t->metric[M_NETWORK]), log10(6e6 / 1e3) / 6, 0.04);  // in was faster
    CHECK_NEAR(bar(2, 0, 22, 0, t->metric[M_DISK]), 0.7, 0.04);
    CHECK_NEAR(bar(3, 0, 22, 0, t->metric[M_BATTERY]), 0.83, 0.04);
    CHECK_NEAR(bar(4, 0, 22, 0, t->metric[M_TEMPERATURE]), (60 - 30) / 80.0, 0.06);
}

static void the_menu_bar_warns(void) {
    const theme_t *t = theme(0);
    usual();
    past(RANGE_LIVE);
    g_state.snapshot.battery = 0.15f;
    g_state.snapshot.mem_pressure = 4;
    menu_bar("battery:both,memory:both,cpu:both");
    CHECK_STR(tile(0), "BAT! 15%");
    CHECK_STR(tile(1), "RAM! 75%");
    CHECK(bar(0, 0, 22, 0, t->attention[WARNING]) > 0 && bar(1, 0, 22, 0, t->attention[CRITICAL]) > 0);
    g_state.config.monochrome = 1;  // color only where it is needed
    menu_bar("cpu:both,memory:both");
    CHECK(bar(0, 0, 22, 0, t->ink) > 0 && bar(1, 0, 22, 0, t->attention[CRITICAL]) > 0);
    g_state.snapshot = kMac;
    g_state.snapshot.cpu_temp = 0;
    menu_bar("temperature:both");
    CHECK_STR(tile(0), "TMP --");
    sheet_free(&g_sheet);
}

int main(void) {
    setenv("TZ", "TST-5:30", 1);
    tzset();
    RUN(tiles_say_their_metric_and_number);
    RUN(tiles_picture_their_number);
    RUN(the_big_number_is_the_page_s);
    RUN(ranges_say_what_they_choose);
    RUN(the_chart_and_its_scale_agree);
    RUN(pointing_reads_that_moment);
    RUN(a_minute_keeps_its_time_and_its_app);
    RUN(times_stand_where_they_belong);
    RUN(every_fact_has_its_value);
    RUN(facts_follow_the_state);
    RUN(today_begins_at_midnight);
    RUN(bars_match_their_facts);
    RUN(every_core_has_its_bar);
    RUN(accessories_show_their_charge);
    RUN(drives_show_what_is_free);
    RUN(rows_say_who_uses_how_much);
    RUN(without_apps_it_says_why);
    RUN(a_missing_sensor_is_not_a_zero);
    RUN(no_history_is_said_too);
    RUN(the_largest_numbers_fit);
    RUN(nothing_old_stays_on_screen);
    RUN(spoken_as_written);
    RUN(the_menu_bar_says_the_same);
    RUN(the_menu_bar_draws_the_same);
    RUN(the_menu_bar_warns);
    history_close();
    return report();
}
