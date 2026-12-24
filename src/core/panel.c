#include "panel.h"

#include "format.h"
#include "history.h"
#include "metric.h"
#include "theme.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/param.h>
#include <time.h>

// In points. The tiles, the title and the big number are laid out from the top, the footer, the apps
// and the facts from the bottom, and the chart gets what is left between them. So nothing
// but the chart's height differs from page to page.
#define PAD 12.0f
#define CONTENT (PANEL_WIDTH - 2 * PAD)
#define TILE_W 96.0f
#define TILE_H 50.0f
#define TILE_GAP 6.0f
#define TITLE_BASELINE 141.0f
#define HERO_BASELINE 172.0f
#define PLOT_X 48.0f  // left of it is the scale
#define PLOT_W (PAD + CONTENT - PLOT_X)
#define PLOT_TOP 182.0f
#define CHART_AT (PLOT_TOP - 4)  // room for the dot at full scale
#define ROW_H 20.0f
#define CHART_SPARE 12.0f  // what the chart can do without before an app has to go
#define FACT_H 18.0f
#define HALF ((CONTENT - 16) / 2)  // two columns: facts, accessories and drives
#define CORES_H 26.0f
#define BAR_H 14.0f
#define ITEM_H 22.0f  // an accessory or a drive
#define APPS_HEAD 16.0f
#define SECTION_GAP 8.0f

#define MAX_CHART_COLUMNS 1024

#define FACT_CAP 48
typedef struct { const char *label; char value[FACT_CAP]; color_t key; } fact_t;  // key: the color it has in the bar below
#define FACTS 6

typedef struct {
    int n, series;
    float avg[2][MAX_CHART_COLUMNS], peak[2][MAX_CHART_COLUMNS];  // the peak only where minutes are shown
    history_stamp_t stamp[2];
    float now[2];  // what is measured right now, NaN: nothing
    int cursor;    // column under the mouse, -1: none
    int at;        // column the number stands on, the last one if there is no mouse
    float value[2];  // and what it says
} chart_t;

typedef struct {
    const canvas_t *c;
    const view_t *v;
    const state_t *s;
    const theme_t *t;
    region_t *region;
    int regions;
    int rows;  // room for so many apps
    int apps;  // and so many are shown
    float chart_h, facts_top, extra_top, apps_top, footer_top;
    chart_t *chart;
    fact_t fact[FACTS];
    int facts;
    panel_held_t *held;
    const canvas_t *shown;
    const panel_held_t *shown_held;
} draw_t;

// What the texts in the last picture say.
#define MAX_TEXTS 12
static struct { char label[64], value[MAX_SPOKEN]; } g_text[MAX_TEXTS];
static int g_texts;
static char g_chart[MAX_SPOKEN];  // the number, its note and the sentence

// ---- Parts ---------------------------------------------------------------------------
// The panel consists of parts that do not touch each other. Each is drawn blind first, which
// only takes its fingerprint; where the frame already shows the same, that is all.
enum {
    PART_TILE, PART_HEAD = PAGE_COUNT, PART_GRAPH = 2 * PAGE_COUNT,  // of every tile
    PART_HERO = 3 * PAGE_COUNT, PART_CHART, PART_FACTS, PART_EXTRA, PART_APPS, PART_ROW, PART_FOOTER = PART_ROW + APP_ROWS
};
_Static_assert(PART_FOOTER < PANEL_PARTS, "more parts than fingerprints");

static int part(draw_t *d, int id, int i, void (*draw)(draw_t *, int), float x, float y, float w, float h, color_t ground) {  // 1: drawn
    // A name can hold characters far taller than a line. What they left in the part above or
    // below would stay there.
    const canvas_t *whole = d->c, inside = gfx_rows(whole, y, h);
    if (d->held) {
        const float at[5] = {x, y, w, h, whole->scale};
        uint64_t print = gfx_mix(ground, at, sizeof at);
        canvas_t blind = inside;
        int regions = d->regions, texts = g_texts;
        blind.print = &print;
        d->c = &blind;
        draw(d, i);
        d->c = whole;
        if (d->held->print[id] == print) return 0;
        d->held->print[id] = print;
        if (d->shown_held && d->shown_held->print[id] == print) {
            gfx_copy(d->c, d->shown, x, y, w, h);
            return 1;
        }
        d->regions = regions;
        g_texts = texts;
    }
    if (ground) gfx_set(d->c, x, y, w, h, ground);
    else gfx_clear(d->c, x, y, w, h);
    d->c = &inside;
    draw(d, i);
    d->c = whole;
    return 1;
}

// Drawing comes right after the fingerprint: what a part works out for the one is still there
// for the other.
static int first_pass(const draw_t *d) { return d->c->print || !d->held; }

static int region(draw_t *d, region_kind_t kind, int index, float x, float y, float w, float h) {  // 1: under the mouse
    if (d->regions < MAX_REGIONS) d->region[d->regions++] = (region_t){kind, index, x, y, w, h};
    return d->v->hover == kind && d->v->hover_index == index;
}

static int two_values(const draw_t *d) { return d->v->page == M_NETWORK || d->v->page == M_DISK; }

static int focused(const draw_t *d, region_kind_t kind, int index) { return d->v->focus == kind && d->v->focus_index == index; }

static void say(draw_t *d, float x, float y, float w, float h, const char *label, const char *value) {
    if (g_texts == MAX_TEXTS) return;
    strlcpy(g_text[g_texts].label, label, sizeof g_text[0].label);
    strlcpy(g_text[g_texts].value, value, sizeof g_text[0].value);
    region(d, R_TEXT, g_texts++, x, y, w, h);
}

// Words, in any language. Returns their width.
static float text(draw_t *d, font_t f, float x, float y, align_t a, float max, const char *s, color_t color) {
    return gfx_text(d->c, f, x, y, a, max, s, color);
}

static void number(draw_t *d, font_t f, float x, float y, align_t a, const char *s, color_t color) {  // ASCII that changes all the time
    gfx_number(d->c, f, x, y, a, s, color);
}

static int is_ascii(const char *s) {
    while (*s > 0) s++;
    return !*s;
}

static void hairline(draw_t *d, float x, float y, float w, float h, color_t color) {  // 0 wide or high: one pixel, wherever it falls
    float k = d->c->scale;
    gfx_fill(d->c, roundf(x * k) / k, roundf(y * k) / k, w > 0 ? w : 1 / k, h > 0 ? h : 1 / k, color);
}

static void mark_focused(draw_t *d, region_kind_t kind, int index, float x, float y, float w, float h, float radius) {
    if (focused(d, kind, index)) gfx_ring(d->c, x, y, w, h, radius, 2, d->t->ink);
}

// Shades of a metric's color for the parts of a whole.
#define SECOND_SHADE 0.6f
#define THIRD_SHADE 0.3f

// ---- Tiles ---------------------------------------------------------------------------
static void draw_gauge(draw_t *d, float x, float y, float w, float h, float fraction, color_t color) {
    gfx_round(d->c, x, y, w, h, h / 2, d->t->track);
    if (fraction > 0) gfx_round(d->c, x, y, fmaxf(w * fminf(fraction, 1), h), h, h / 2, color);
}

static float tile_x(int i) { return PAD + (float)(i % 3) * (TILE_W + TILE_GAP); }
static float tile_y(int i) { return PAD + (float)(i / 3) * (TILE_H + TILE_GAP); }

static color_t tile_color(const draw_t *d, metric_t m) {
    attention_t attention = metric_attention(m, &d->s->snapshot);
    return attention ? d->t->attention[attention] : d->t->metric[m];
}

static color_t tile_ground(const draw_t *d, int i) {
    if (d->v->page == i) return d->t->card;
    return d->v->hover == R_TILE && d->v->hover_index == i ? d->t->hover : d->t->card;
}

static void draw_tile_graph(draw_t *d, int i) {
    static level_t level[2][MAX_CHART_COLUMNS];
    static int count;
    metric_t m = (metric_t)i;
    float x = tile_x(i) + 8, y = tile_y(i) + 22, w = TILE_W - 16, h = 20;
    if (first_pass(d)) {
        static float v[2][MAX_CHART_COLUMNS];
        series_t series[2];
        int n = gfx_columns(d->c, w);
        float peak = 0;
        count = metric_series(m, series);
        for (int k = 0; k < count; k++) {
            history_live(series[k], d->s->now, 2, v[k], n);
            for (int j = 0; j < n; j++) peak = fmaxf(peak, v[k][j]);  // fmaxf ignores NaN
        }
        for (int k = 0; k < count; k++) gfx_levels(level[k], v[k], n, metric_scale(m, peak));
    }
    color_t color = tile_color(d, m);
    gfx_graph(d->c, x, y, w, h, level[0], 1, color, with_alpha(color, (float)d->t->area / 255));
    if (count > 1) gfx_graph(d->c, x, y, w, h, level[1], 1, d->t->ink2, 0);
}

static void draw_tile_head(draw_t *d, int i) {
    metric_t m = (metric_t)i;
    float x = tile_x(i), y = tile_y(i);
    char value[FMT_CAP], name[16];
    metric_value(m, &d->s->snapshot, &d->s->config, value);
    strlcpy(name, metric_name(m), sizeof name);
    if (metric_attention(m, &d->s->snapshot)) strlcat(name, "!", sizeof name);
    text(d, F_CAPTION, x + 8, y + 15, ALIGN_LEFT, 48, name, d->v->page == i ? d->t->ink : d->t->ink2);
    number(d, F_BODY_STRONG, x + TILE_W - 8, y + 15, ALIGN_RIGHT, value, d->t->ink);
}

static void draw_tile(draw_t *d, int i) {  // the card
    metric_t m = (metric_t)i;
    float x = tile_x(i), y = tile_y(i);
    const snapshot_t *s = &d->s->snapshot;
    region(d, R_TILE, i, x, y, TILE_W, TILE_H);
    gfx_card(d->c, x, y, TILE_W, TILE_H, 8, tile_ground(d, i));
    if (d->v->page == i) {
        float in = focused(d, R_TILE, i) ? 2 : 0;  // the keyboard's ring goes around it
        gfx_ring(d->c, x + in, y + in, TILE_W - 2 * in, TILE_H - 2 * in, 8 - in, d->v->look & LOOK_CONTRAST ? 2 : 1.5f, d->t->metric[m]);
    } else if (d->v->look & LOOK_CONTRAST) gfx_ring(d->c, x, y, TILE_W, TILE_H, 8, 1, d->t->line);
    mark_focused(d, R_TILE, i, x, y, TILE_W, TILE_H, 8);
    if (!metric_has_graph(m)) draw_gauge(d, x + 8, y + 30, TILE_W - 16, 6, metric_fraction(m, s), tile_color(d, m));
}

// ---- Chart ---------------------------------------------------------------------------
static const struct { const char *name, *key; int minutes; } kRange[RANGE_COUNT] = {
    [RANGE_LIVE] = {"5 minutes", "5m", 5}, [RANGE_HOUR] = {"1 hour", "1h", 60}, [RANGE_DAY] = {"24 hours", "24h", 24 * 60}, [RANGE_WEEK] = {"7 days", "7d", HISTORY_MINUTES},
};

static float stem_x(const draw_t *d) { return PLOT_X + ((float)d->chart->at + 0.5f) / d->c->scale; }

static void load_chart(draw_t *d, chart_t *k) {
    const snapshot_t *s = &d->s->snapshot;
    series_t series[2];
    int minutes = kRange[d->v->range].minutes;
    k->series = metric_series((metric_t)d->v->page, series);
    k->n = MIN(gfx_columns(d->c, PLOT_W), MAX_CHART_COLUMNS);
    k->now[0] = metric_fraction((metric_t)d->v->page, s);
    if (d->v->page == M_NETWORK) k->now[0] = (float)s->net_in, k->now[1] = (float)s->net_out;
    if (d->v->page == M_DISK) k->now[0] = (float)s->disk_read, k->now[1] = (float)s->disk_write;
    if (d->v->page == M_POWER) k->now[0] = s->watts > 0 ? s->watts : NAN;
    for (int i = 0; i < k->series; i++) {
        if (d->v->range != RANGE_LIVE) {
            history_minutes_again(series[i], d->s->unix_now, minutes, k->avg[i], k->peak[i], k->n, &k->stamp[i]);
            continue;
        }
        history_live(series[i], d->s->now, minutes * 60.0 / k->n, k->avg[i], k->n);
        k->stamp[i] = (history_stamp_t){0};
        float *last = &k->avg[i][k->n - 1];  // part of the way to the newest value; the line ends at the dot
        if (!isnan(*last) && !isnan(k->now[i])) *last = k->now[i];
    }
    k->cursor = d->v->hover == R_CHART ? MAX(0, MIN((int)(d->v->hover_x * d->c->scale), k->n - 1)) : -1;
    k->at = k->cursor < 0 ? k->n - 1 : k->cursor;
    for (int i = 0; i < k->series; i++) k->value[i] = k->cursor < 0 ? k->now[i] : k->avg[i][k->cursor];
}

static double chart_end(const draw_t *d) {  // minutes are shown whole, the one in progress too
    return d->v->range == RANGE_LIVE ? d->s->unix_now : (floor(d->s->unix_now / 60) + 1) * 60;
}

static double column_time(const draw_t *d, const chart_t *k, int column) {  // its middle, unix time
    double seconds = kRange[d->v->range].minutes * 60.0;
    return chart_end(d) - seconds * (k->n - 0.5 - column) / k->n;
}

static void clock_text(const draw_t *d, double unix_time, char out[32]) {
    time_t t = (time_t)unix_time;
    struct tm tm;
    localtime_r(&t, &tm);
    char time[16];
    strftime(time, sizeof time, d->v->clock_12h ? "%l:%M %p" : "%H:%M", &tm);
    out[0] = 0;
    if (d->v->range == RANGE_WEEK) strftime(out, 32, "%a ", &tm);
    strlcat(out, time + (time[0] == ' '), 32);
}

static void draw_scale(draw_t *d, float top) {
    for (int i = 0; i < 2; i++) {
        char label[FMT_CAP];
        float v = top * (i ? 0.5f : 1);
        if (two_values(d)) fmt_rate_short(label, v);
        else if (d->v->page == M_POWER) snprintf(label, sizeof label, "%.0f W", (double)v);
        else fmt_percent(label, v);
        number(d, F_CAPTION, PAD, PLOT_TOP + d->chart_h / 2 * (float)i + 4, ALIGN_LEFT, label, d->t->ink3);
    }
}

static double from_utc(double unix_time) {  // the time zone's offset at that moment
    time_t t = (time_t)unix_time;
    struct tm tm;
    localtime_r(&t, &tm);
    return (double)tm.tm_gmtoff;
}

// Every minute, quarter of an hour, quarter of a day or midnight, by the clock on the wall:
// where summer time began or ended in between, days do not have 24 hours. mktime would know
// as well, but takes many times as long.
double panel_mark(range_t range, double unix_now, int i) {
    static const int step[RANGE_COUNT] = {60, 15 * 60, 6 * 3600, 24 * 3600};
    if (range == RANGE_LIVE) return unix_now - i * 60;  // these stand still
    double offset = from_utc(unix_now), wall = (floor((unix_now + offset) / step[range]) - i) * step[range];
    return wall - from_utc(wall - offset);
}

#define MAX_MARKS 10

static void draw_axis(draw_t *d) {
    char label[32];
    const color_t grid = theme(d->v->look & ~LOOK_CONTRAST)->line;  // more contrast is for the graph, not for what is behind it
    for (int i = 0; i < 3; i++) hairline(d, PLOT_X, PLOT_TOP + d->chart_h / 2 * (float)i, PLOT_W, 0, grid);
    double span = kRange[d->v->range].minutes * 60.0, end = chart_end(d);
    static double mark[MAX_MARKS];
    static int marks;
    if (first_pass(d))
        for (marks = 0; marks < MAX_MARKS && (mark[marks] = panel_mark(d->v->range, d->s->unix_now, marks)) > end - span;) marks++;
    for (int i = 0; i < marks; i++) {
        float x = PLOT_X + PLOT_W * (float)(1 - (end - mark[i]) / span);
        if (x < PLOT_X + 16 || x > PAD + CONTENT - 16) continue;
        time_t t = (time_t)mark[i];
        if (d->v->range == RANGE_LIVE) snprintf(label, sizeof label, "%d min", i);
        else if (d->v->range == RANGE_WEEK) { struct tm day; localtime_r(&t, &day); strftime(label, sizeof label, "%a", &day); }
        else clock_text(d, mark[i], label);
        hairline(d, x, PLOT_TOP, 0, d->chart_h, grid);
        text(d, F_CAPTION, x, PLOT_TOP + d->chart_h + 12, ALIGN_CENTER, 0, label, d->t->ink3);
    }
}

// What the number above stands on: a stem, and a dot on every line.
static void draw_point(draw_t *d, float top) {
    const chart_t *k = d->chart;
    float x = stem_x(d), base = PLOT_TOP + d->chart_h;
    for (int i = 0; i < k->series; i++) {
        float v = k->value[i], rise = isnan(v) ? 0 : d->chart_h * fminf(v / top, 1);
        float y = base - roundf(rise * d->c->scale) / d->c->scale;  // whole pixels: less than that is no reason to draw again
        if (!i) gfx_fill(d->c, x - 0.5f, CHART_AT, 1, y - CHART_AT, d->t->ink3);
        if (isnan(v)) continue;
        gfx_round(d->c, x - 3.5f, y - 3.5f, 7, 7, 3.5f, d->t->ink | 0xff000000);
        gfx_round(d->c, x - 2.5f, y - 2.5f, 5, 5, 2.5f, i ? d->v->look & LOOK_DARK ? 0xffb0b0b2 : 0xff616163 : d->t->metric[d->v->page]);
    }
}

static void draw_chart(draw_t *d, int unused) {
    static level_t level[3][MAX_CHART_COLUMNS];
    static float top;
    const chart_t *k = d->chart;
    int live = d->v->range == RANGE_LIVE;
    metric_t m = (metric_t)d->v->page;
    color_t color = d->t->metric[m];
    float peak = -1;
    for (int i = 0; i < k->series; i++)
        for (int j = 0; j < k->n; j++) peak = fmaxf(peak, live ? k->avg[i][j] : k->peak[i][j]);
    if (peak >= 0)
        for (int i = 0; i < k->series; i++) peak = fmaxf(peak, k->now[i]);  // may be above the last column's average
    if (first_pass(d)) {
        top = metric_scale(m, peak);
        for (int i = 0; i < k->series; i++) gfx_levels(level[i], k->avg[i], k->n, top);
        if (!live) gfx_levels(level[2], k->peak[0], k->n, top);
    }
    region(d, R_CHART, 0, PLOT_X, PLOT_TOP, PLOT_W, d->chart_h);
    if (peak < 0) {  // nothing to measure with lines and a scale
        text(d, F_BODY, PAD + CONTENT / 2, PLOT_TOP + d->chart_h / 2 + 4, ALIGN_CENTER, 0, isnan(k->now[0]) ? "No data" : "No history yet", d->t->ink3);
        return;
    }
    draw_axis(d);
    // Behind it, faintly, the peaks of what is averaged.
    if (!live) gfx_graph(d->c, PLOT_X, PLOT_TOP, PLOT_W, d->chart_h, level[2], 0, 0, with_alpha(color, 0.22f));
    gfx_graph(d->c, PLOT_X, PLOT_TOP, PLOT_W, d->chart_h, level[0], 1.5f, color, with_alpha(color, (float)d->t->area / 255 * 0.8f));
    if (k->series > 1) gfx_graph(d->c, PLOT_X, PLOT_TOP, PLOT_W, d->chart_h, level[1], 1.5f, d->t->ink2, 0);
    draw_scale(d, top);
    draw_point(d, top);
}

// ---- The title and the number ----------------------------------------------------------
// The number, and beside it a note: "now", the peak of that moment, or what the second series
// has there.
typedef struct {
    char value[FMT_CAP], more[8 + FMT_CAP];  // more: the second value or the peak
    const char *word, *name;                 // of the value, and of the second one
} hero_t;

static void hero_value(metric_t m, float v, char *out) {
    if (m == M_NETWORK || m == M_DISK) fmt_rate(out, v);
    else if (m == M_POWER) fmt_watts(out, v);
    else fmt_percent(out, v);
}

static hero_t hero_texts(const draw_t *d, const chart_t *k) {
    static const char *const kWord[2][2] = {{"in", "out"}, {"read", "write"}};  // of the network, and of the disk
    metric_t m = (metric_t)d->v->page;
    hero_t h = {.word = "", .name = ""};
    if (isnan(k->value[0])) {
        strlcpy(h.value, k->cursor < 0 ? "--" : "No data", sizeof h.value);
        return h;
    }
    hero_value(m, k->value[0], h.value);
    if (k->series > 1) {
        h.word = kWord[m == M_DISK][0], h.name = kWord[m == M_DISK][1];
        if (isnan(k->value[1])) strlcpy(h.more, "--", sizeof h.more);
        else hero_value(m, k->value[1], h.more);
    } else if (k->cursor < 0) {
        h.word = "now";
    } else if (d->v->range != RANGE_LIVE) {
        strlcpy(h.more, "peak ", sizeof h.more);
        hero_value(m, k->peak[0][k->cursor], h.more + 5);
    }
    return h;
}

static void cursor_sentence(const draw_t *d, const chart_t *k, char *out, size_t cap) {
    if (d->v->range == RANGE_LIVE) {
        int ago = (int)(300.0 * (k->n - 1 - k->cursor) / k->n);
        if (ago < 60) snprintf(out, cap, "%d s ago", ago);
        else snprintf(out, cap, "%d min %d s ago", ago / 60, ago % 60);
        return;
    }
    char when[32], top[APP_NAME];
    double t = column_time(d, k, k->cursor), half = kRange[d->v->range].minutes * 30.0 / k->n;
    float cores;
    clock_text(d, t, when);
    strlcpy(out, when, cap);
    if (d->v->page == M_CPU && history_top(t - half, t + half, top, sizeof top, &cores)) {
        strlcat(out, ", ", cap);
        strlcat(out, top, cap);
    }
}

static const char *connection(const snapshot_t *s) { return s->network[0] ? s->network : s->interface; }

static void sentence(const draw_t *d, const chart_t *k, char *out, size_t cap) {
    const snapshot_t *s = &d->s->snapshot;
    metric_t m = (metric_t)d->v->page;
    if (k->cursor >= 0) cursor_sentence(d, k, out, cap);
    else if (m == M_NETWORK) strlcpy(out, s->online ? connection(s) : "Not connected", cap);
    else if (m == M_DISK) {
        char used[FMT_CAP], free[FMT_CAP];
        fmt_percent(used, metric_fraction(m, s));
        fmt_bytes(free, (double)s->disk_free);
        snprintf(out, cap, "%s used, %s free", used, free);
    } else metric_sentence(m, s, out, cap);
}

static void draw_title(draw_t *d, const char *sentence) {
    float w = 27, y = TITLE_BASELINE - 13, ranges = PAD + CONTENT - w * (float)RANGE_COUNT;
    float x = PAD + text(d, F_BODY_STRONG, PAD, TITLE_BASELINE, ALIGN_LEFT, 0, metric_name((metric_t)d->v->page), d->t->ink) + 6;
    text(d, F_BODY, x, TITLE_BASELINE, ALIGN_LEFT, ranges - 6 - x, sentence, d->t->ink2);
    for (int i = 0; i < RANGE_COUNT; i++) {
        int hover = region(d, R_RANGE, i, x = ranges + w * (float)i, y, w, 18), on = (int)d->v->range == i;
        if (on || hover) gfx_round(d->c, x, y, w, 18, 5, on ? d->t->active : d->t->card);
        if (on && d->v->look & LOOK_CONTRAST) gfx_ring(d->c, x, y, w, 18, 5, 1, d->t->ink);  // the shade alone says too little to some
        mark_focused(d, R_RANGE, i, x, y, w, 18, 5);
        text(d, F_CAPTION, x + w / 2, y + 12.5f, ALIGN_CENTER, 0, kRange[i].key, on ? d->t->ink : d->t->ink2);
    }
}

// How far two things side by side have to move to be inside the panel.
static float into_panel(float a, float a_width, float b, float b_width) {
    float from = b_width > 0 ? fminf(a, b) : a, to = b_width > 0 ? fmaxf(a + a_width, b + b_width) : a + a_width;
    return from < PAD ? PAD - from : fminf(PAD + CONTENT - to, 0);
}

// The number stands on the point of the chart it is about: now, or what is under the mouse. It
// is on the side of the stem with more room, and keeps together with its word. The note goes
// beyond them, or across the stem if that moves them less.
static void draw_hero(draw_t *d, int unused) {
    const chart_t *k = d->chart;
    const hero_t h = hero_texts(d, k);
    char said[96];
    sentence(d, k, said, sizeof said);
    draw_title(d, said);

    int left = k->at >= k->n / 2;
    float scale = d->c->scale, x = stem_x(d), y = HERO_BASELINE;
    float w = gfx_number_width(F_HERO, scale, h.value), own = w + (h.word[0] ? 7 + gfx_text_width(F_BODY, scale, h.word) : 0);
    float name = h.name[0] ? 11 + gfx_text_width(F_BODY, scale, h.name) + 4 : 0, more = h.more[0] ? name + gfx_number_width(F_BODY, scale, h.more) : 0;
    float beyond = left ? x - own - 10 - more : x + own + 10, across = left ? x + 7 : x - 7 - more;
    float shift = into_panel(left ? x - own : x, own, beyond, more), shift_across = into_panel(left ? x - own : x, own, across, more);
    if (fabsf(shift_across) < fabsf(shift)) shift = shift_across, beyond = across;
    x += shift;
    beyond += shift;
    number(d, F_HERO, left ? x - w : x, y, ALIGN_LEFT, h.value, d->t->ink);
    if (h.word[0]) text(d, F_BODY, left ? x - own : x + w + 7, y, ALIGN_LEFT, 0, h.word, d->t->ink2);
    if (h.name[0]) {
        gfx_round(d->c, beyond, y - 7.5f, 7, 7, 3.5f, d->t->ink2);
        text(d, F_BODY, beyond + 11, y, ALIGN_LEFT, 0, h.name, d->t->ink2);
    }
    if (h.more[0]) number(d, F_BODY, beyond + name, y, ALIGN_LEFT, h.more, d->t->ink2);

    const char *note = h.more[0] ? h.more : h.word;
    if (h.name[0]) snprintf(g_chart, sizeof g_chart, "%s %s, %s %s, %s", h.value, h.word, h.more, h.name, said);
    else snprintf(g_chart, sizeof g_chart, "%s%s%s, %s", h.value, note[0] ? ", " : "", note, said);
}

// ---- Facts ---------------------------------------------------------------------------
// The highest value itself: the chart's columns may lie between two values.
static float highest(const draw_t *d, const chart_t *k, series_t s) {
    static float avg[LIVE_SECONDS], peak[LIVE_SECONDS];
    int minutes = kRange[d->v->range].minutes, live = d->v->range == RANGE_LIVE, n = live ? minutes * 60 : minutes;
    const float *v = live ? avg : peak;
    if (!live && n >= k->n) v = k->peak[0], n = k->n;
    else if (live) history_live(s, d->s->now, 1, avg, n);
    else history_minutes(s, d->s->unix_now, minutes, avg, peak, n);
    float most = 0;
    for (int i = 0; i < n; i++) most = fmaxf(most, v[i]);
    return most;
}

static void temperature(char *out, const config_t *c, float v) {
    if (v > 0) fmt_temperature(out, v, c->fahrenheit);
}

static float average(const float *v, int n) {  // of what is known, 0: nothing is
    float sum = 0;
    int known = 0;
    for (int i = 0; i < n; i++)
        if (!isnan(v[i])) sum += v[i], known++;
    return known ? sum / (float)known : 0;
}

static void fans_text(const snapshot_t *s, int whole_row, char out[FACT_CAP]) {  // with their limits, if there is room
    const float *rpm = s->fan_rpm, *most = s->fan_max;
    float low = rpm[0], high = low;
    for (int i = 1; i < s->fans; i++) low = fminf(low, rpm[i]), high = fmaxf(high, rpm[i]);
    int limits = whole_row && most[0] > 0 && (s->fans == 1 || most[1] > 0);
    if (high < 1) strlcpy(out, "Off", FACT_CAP);
    else if (s->fans > 2) snprintf(out, FACT_CAP, "%.0f to %.0f rpm", (double)low, (double)high);  // no room for each
    else if (s->fans == 2 && limits) snprintf(out, FACT_CAP, "%.0f of %.0f, %.0f of %.0f rpm", (double)rpm[0], (double)most[0], (double)rpm[1], (double)most[1]);
    else if (s->fans == 2) snprintf(out, FACT_CAP, "%.0f, %.0f rpm", (double)rpm[0], (double)rpm[1]);
    else if (limits) snprintf(out, FACT_CAP, "%.0f of %.0f rpm", (double)rpm[0], (double)most[0]);
    else snprintf(out, FACT_CAP, "%.0f rpm", (double)rpm[0]);
}

static int collect_facts(draw_t *d, const chart_t *k, fact_t f[FACTS]) {
    const snapshot_t *s = &d->s->snapshot;
    static const char *const heat[] = {"Normal", "Warm", "Limited", "Critical"};
    color_t color = d->t->metric[d->v->page];
    attention_t attention = metric_attention((metric_t)d->v->page, s);
    double today = panel_mark(RANGE_WEEK, d->s->unix_now, 0), now = d->s->unix_now;
    int n = 0;
#define FACT(name, color) (f[n].label = (name), f[n].key = (color), strlcpy(f[n].value, "--", sizeof f[n].value), f[n++].value)
    switch (d->v->page) {
    case M_CPU:
        fmt_percent(FACT("User", 0), s->cpu_user);
        fmt_percent(FACT("System", 0), s->cpu_system);
        temperature(FACT("Temperature", 0), &d->s->config, s->cpu_temp);
        strlcpy(FACT("Thermal state", 0), heat[MIN(MAX(d->s->heat, 0), 3)], FACT_CAP);
        fmt_duration(FACT("Uptime", 0), (int64_t)d->s->now);  // that clock starts with the Mac, and nobody can set it
        break;
    case M_GPU:
        fmt_percent(FACT("Average", 0), average(k->avg[0], k->n));
        fmt_percent(FACT("Peak", 0), highest(d, k, H_GPU));
        temperature(FACT("Temperature", 0), &d->s->config, s->gpu_temp);
        break;
    case M_MEMORY:
        fmt_memory(FACT("App memory", color), (double)s->mem_app);
        fmt_memory(FACT("Cached files", d->t->track), (double)s->mem_cached);
        fmt_memory(FACT("Wired", with_alpha(color, SECOND_SHADE)), (double)s->mem_wired);
        fmt_memory(FACT("Swap", 0), (double)s->swap_used);
        fmt_memory(FACT("Compressed", with_alpha(color, THIRD_SHADE)), (double)s->mem_compressed);
        strlcpy(FACT("Pressure", d->t->attention[attention]), s->mem_pressure >= 4 ? "Critical" : s->mem_pressure >= 2 ? "High" : "Normal", FACT_CAP);
        break;
    case M_NETWORK:
        fmt_bytes(FACT("Received today", 0), history_total(H_NET_IN, today, now));
        fmt_bytes(FACT("Sent today", 0), history_total(H_NET_OUT, today, now));
        strlcpy(FACT("Address", 0), s->address[0] ? s->address : "--", FACT_CAP);
        break;
    case M_DISK:
        fmt_bytes(FACT("Used", color), (double)(s->disk_total - s->disk_free));
        fmt_bytes(FACT("Read today", 0), history_total(H_DISK_READ, today, now));
        char *purgeable = FACT("Can be freed", with_alpha(color, SECOND_SHADE));  // a part of what is used
        if (s->disk_purgeable) fmt_bytes(purgeable, (double)s->disk_purgeable);
        fmt_bytes(FACT("Written today", 0), history_total(H_DISK_WRITE, today, now));
        fmt_bytes(FACT("Free", d->t->track), (double)s->disk_free);
        fmt_bytes(FACT("Capacity", 0), (double)s->disk_total);
        break;
    case M_POWER:
        if (s->has_battery) {
            char *battery = FACT("Battery", 0), time[FMT_CAP];
            fmt_percent(battery, s->battery);
            if (s->battery_minutes > 0) {
                fmt_duration(time, s->battery_minutes * 60);
                snprintf(battery + strlen(battery), FACT_CAP - strlen(battery), ", %s", time);
            }
            strlcpy(FACT("Source", 0), s->charging ? "Charging" : s->plugged_in ? "Adapter" : "Battery", FACT_CAP);
            if (s->battery_health > 0) fmt_percent(FACT("Health", 0), s->battery_health);
            if (s->battery_cycles > 0) snprintf(FACT("Cycles", 0), FACT_CAP, "%d", s->battery_cycles);
        }
        if (s->fans) {
            int alone = n % 2 == 0;  // then it has the whole row
            fans_text(s, alone, FACT(s->fans > 1 ? "Fans" : "Fan", 0));
        }
        break;
    }
#undef FACT
    return n;
}

static float half_x(int i) { return PAD + (float)(i % 2) * (HALF + 16); }

static void draw_facts(draw_t *d, int unused) {
    const fact_t *f = d->fact;
    int n = d->facts;
    for (int i = 0; i < n; i++) {
        float w = HALF, x = half_x(i), y = d->facts_top + 13 + FACT_H * (float)(i / 2), indent = 0;
        if (i == n - 1 && i % 2 == 0 && gfx_text_width(F_BODY, d->c->scale, f[i].label) + 8 + gfx_number_width(F_BODY, d->c->scale, f[i].value) > w) w = CONTENT;  // the row is its own
        if (f[i].key) gfx_round(d->c, x, y - 7, 7, 7, 2, f[i].key), indent = 11;
        float room = w - indent - text(d, F_BODY, x + indent, y, ALIGN_LEFT, 0, f[i].label, d->t->ink2) - 8;
        if (is_ascii(f[i].value) && gfx_number_width(F_BODY, d->c->scale, f[i].value) <= room) number(d, F_BODY, x + w, y, ALIGN_RIGHT, f[i].value, d->t->ink);
        else text(d, F_BODY, x + w, y, ALIGN_RIGHT, room, f[i].value, d->t->ink);
        say(d, x, y - 13, w, FACT_H, f[i].label, f[i].value);
    }
}

// ---- Between the facts and the apps ----------------------------------------------------
#define CORE_GAP 2.0f
#define GROUP_GAP 12.0f

// Under every group of cores: how many of which kind, and how busy. A group can be narrower
// than that, so where two would touch, all go without the count, or without the name too.
static void core_label(const snapshot_t *s, int cluster, int n, int brief, const char *use, char out[48]) {
    if (brief == 0) snprintf(out, 48, "%d %s, %s", n, s->cluster_name[cluster], use);
    else snprintf(out, 48, "%s%s%s", brief == 1 ? s->cluster_name[cluster] : "", brief == 1 ? " " : "", use);
}

static float label_left(const draw_t *d, float x, const char *label) {
    return fminf(x, PAD + CONTENT - gfx_number_width(F_CAPTION, d->c->scale, label));
}

static int labels_fit(const draw_t *d, const int count[MAX_CLUSTERS], float core_w, int brief) {
    const snapshot_t *s = &d->s->snapshot;
    float x = PAD, end = 0;
    for (int k = 0; k < s->clusters; k++) {
        char label[48];
        core_label(s, k, count[k], brief, "100%", label);  // whatever they are doing, or the words would come and go
        float left = label_left(d, x, label);
        if (left < end) return 0;
        end = left + gfx_number_width(F_CAPTION, d->c->scale, label) + 8;
        x += (core_w + CORE_GAP) * (float)count[k] - CORE_GAP + GROUP_GAP;
    }
    return 1;
}

static void draw_cores(draw_t *d) {
    const snapshot_t *s = &d->s->snapshot;
    float x = PAD, y = d->extra_top;
    float w = (CONTENT - GROUP_GAP * (float)(s->clusters - 1) - CORE_GAP * (float)(s->cores - s->clusters)) / (float)MAX(s->cores, 1);
    int brief = 0, count[MAX_CLUSTERS] = {0};
    for (int i = 0; i < s->cores; i++) count[s->cluster[i]]++;
    while (brief < 2 && !labels_fit(d, count, w, brief)) brief++;
    for (int k = 0; k < s->clusters; k++) {
        float left = x, sum = 0;
        int n = count[k];
        for (int i = 0; i < s->cores; i++) {
            if (s->cluster[i] != k) continue;
            float fill = roundf(CORES_H * s->core[i] * 2) / 2;
            gfx_card(d->c, x, y, w, CORES_H, 2, d->t->card);
            if (fill > 0) gfx_round(d->c, x, y + CORES_H - fill, w, fill, fminf(2, fill / 2), d->t->metric[M_CPU]);
            sum += s->core[i];
            x += w + CORE_GAP;
        }
        char label[48], use[FMT_CAP], spoken[64];
        fmt_percent(use, n ? sum / (float)n : 0);
        core_label(s, k, n, brief, use, label);
        left = label_left(d, left, label);
        number(d, F_CAPTION, left, y + CORES_H + 12, ALIGN_LEFT, label, d->t->ink2);
        snprintf(spoken, sizeof spoken, "%d %s cores", n, s->cluster_name[k]);
        say(d, left, y, fmaxf(x - CORE_GAP - left, 12), CORES_H + 14, spoken, use);
        x += GROUP_GAP - CORE_GAP;
    }
}

typedef struct { const char *name; double size; color_t color; } part_t;

static void draw_parts(draw_t *d, const part_t *p, int n, double total) {
    float x = PAD, y = d->extra_top, h = BAR_H;
    char spoken[MAX_SPOKEN] = "", share[FMT_CAP];
    if (total <= 0) return;
    for (int i = 0; i < n; i++) {
        float w = roundf((float)(p[i].size / total) * CONTENT * 2) / 2, left = PAD + CONTENT - x;
        if (i == n - 1 || w > left - 1.5f) w = left;  // up to the edge
        if (w >= 1.5f) {  // less is left to the next one
            gfx_fill(d->c, x, y, w < left ? w - 1 : w, h, p[i].color);  // a gap between neighbors
            x += w;
        }
        fmt_percent(share, (float)(p[i].size / total));
        size_t end = strlen(spoken);
        snprintf(spoken + end, sizeof spoken - end, "%s%s %s", i ? ", " : "", p[i].name, share);
    }
    gfx_round_corners(d->c, PAD, y, CONTENT, h, 4);
    say(d, PAD, y, CONTENT, h, "Divided into", spoken);
}

static void draw_item(draw_t *d, float x, float y, float w, const char *name, const char *value, float level, color_t color) {
    float room = w - gfx_number_width(F_CAPTION, d->c->scale, value) - 8;
    text(d, F_CAPTION, x, y + 10, ALIGN_LEFT, room, name, d->t->ink2);
    number(d, F_CAPTION, x + w, y + 10, ALIGN_RIGHT, value, d->t->ink);
    draw_gauge(d, x, y + 14, w, 3, level, color);
    say(d, x, y, w, 18, name, value);
}

static void draw_accessories(draw_t *d) {
    const snapshot_t *s = &d->s->snapshot;
    for (int i = 0; i < s->accessories; i++) {
        float level = s->accessory[i].level;
        char percent[FMT_CAP];
        fmt_percent(percent, level);
        draw_item(d, half_x(i), d->extra_top + (float)(i / 2) * ITEM_H, HALF, s->accessory[i].name, percent, level,
                  level <= 0.2f ? d->t->attention[CRITICAL] : d->t->metric[M_POWER]);
    }
}

// Below the bar of the startup disk. No warning color: backups fill a drive up, and that is fine.
static void draw_drives(draw_t *d) {
    const snapshot_t *s = &d->s->snapshot;
    int shown = s->drives > MAX_DRIVES ? MAX_DRIVES - 1 : s->drives;
    float top = d->extra_top + BAR_H + SECTION_GAP, w = s->drives == 1 ? CONTENT : HALF;
    char value[FMT_CAP + 8];
    for (int i = 0; i < shown; i++) {
        double total = (double)s->drive[i].total, free = (double)s->drive[i].free;
        fmt_bytes(value, free);
        strlcat(value, " free", sizeof value);
        draw_item(d, half_x(i), top + (float)(i / 2) * ITEM_H, w, s->drive[i].name, value, total > 0 ? (float)(1 - free / total) : 0, d->t->metric[M_DISK]);
    }
    if (shown == s->drives) return;
    float x = half_x(shown), y = top + (float)(shown / 2) * ITEM_H;
    snprintf(value, sizeof value, "%d more drives", s->drives - shown);
    text(d, F_CAPTION, x, y + 10, ALIGN_LEFT, w, value, d->t->ink2);
    snprintf(value, sizeof value, "%d", s->drives - shown);
    say(d, x, y, w, 18, "More drives", value);
}

static void draw_extra(draw_t *d, int unused) {
    const snapshot_t *s = &d->s->snapshot;
    color_t color = d->t->metric[d->v->page], rest = d->t->track;
    switch (d->v->page) {
    case M_CPU: draw_cores(d); break;
    case M_MEMORY: {
        double used = (double)(s->mem_app + s->mem_wired + s->mem_compressed), total = (double)s->mem_total;
        double cached = MIN((double)s->mem_cached, total - used);
        draw_parts(d, (part_t[]){{"apps", (double)s->mem_app, color}, {"wired", (double)s->mem_wired, with_alpha(color, SECOND_SHADE)},
                                 {"compressed", (double)s->mem_compressed, with_alpha(color, THIRD_SHADE)}, {"cached files", cached, rest},
                                 {"free", total - used - cached, d->t->card}}, 5, total);
        break;
    }
    case M_DISK: {
        double free = (double)s->disk_free, purgeable = (double)s->disk_purgeable, total = (double)s->disk_total;
        draw_parts(d, (part_t[]){{"in use", total - free - purgeable, color}, {"can be freed", purgeable, with_alpha(color, SECOND_SHADE)}, {"free", free, rest}}, 3, total);
        draw_drives(d);
        break;
    }
    case M_POWER: draw_accessories(d); break;
    }
}

static float extra_height(const view_t *v, const snapshot_t *s) {
    switch (v->page) {
    case M_CPU: return CORES_H + 14;
    case M_MEMORY: return BAR_H;
    case M_DISK: return BAR_H + (s->drives ? SECTION_GAP + ITEM_H * (float)((MIN(s->drives, MAX_DRIVES) + 1) / 2) : 0);
    case M_POWER: return ITEM_H * (float)((s->accessories + 1) / 2);
    default: return 0;
    }
}

// ---- Apps ----------------------------------------------------------------------------
const app_t *panel_app(const view_t *v, const state_t *s, int pid) {
    for (int i = 0; i < s->apps && s->page == v->page; i++)
        if (s->app[i].pid == pid) return &s->app[i];
    return NULL;
}

static void app_values(int page, const app_t *a, char first[FMT_CAP], char second[FMT_CAP]) {
    second[0] = 0;
    switch (page) {
    case M_MEMORY: fmt_memory(first, a->value); break;
    case M_POWER: fmt_watts(first, a->value); break;
    case M_NETWORK: case M_DISK:
        fmt_rate(first, a->value);
        fmt_rate(second, a->second);
        break;
    default: fmt_percent_fine(first, a->value);
    }
}

#define APPS_RIGHT (PAD + CONTENT - 6)
#define APPS_COLUMN 66.0f

static const char *const kColumn[PAGE_COUNT][2] = {
    [M_CPU] = {"100% = one core"}, [M_GPU] = {"of the GPU"},     [M_MEMORY] = {"in memory"},
    [M_NETWORK] = {"in", "out"},   [M_DISK] = {"read", "write"}, [M_POWER] = {"CPU power"},
};

static void draw_apps(draw_t *d, int unused) {  // all but the rows
    const state_t *s = d->s;
    int page = d->v->page, two = two_values(d);
    float y = d->apps_top, right = APPS_RIGHT, column = APPS_COLUMN;
    text(d, F_CAPTION, PAD, y + 10, ALIGN_LEFT, 0, "Apps", d->t->ink2);
    text(d, F_CAPTION, two ? right - column : right, y + 10, ALIGN_RIGHT, 0, kColumn[page][0], d->t->ink3);
    if (two) text(d, F_CAPTION, right, y + 10, ALIGN_RIGHT, 0, kColumn[page][1], d->t->ink3);
    y += APPS_HEAD;
    if (!d->apps)
        text(d, F_BODY, PAD + CONTENT / 2, y + fminf(44, ROW_H / 2 * (float)d->rows + 4), ALIGN_CENTER, 0, s->page == page && s->apps_ready ? "Nothing to see right now" : "Measuring", d->t->ink3);
}

static float row_y(const draw_t *d, int i) { return d->apps_top + APPS_HEAD + ROW_H * (float)i; }

static void draw_row(draw_t *d, int i) {
    const state_t *s = d->s;
    if (i >= d->apps) return;
    int page = d->v->page, two = two_values(d);
    float y = row_y(d, i), right = APPS_RIGHT, column = APPS_COLUMN, largest = fmaxf(s->app[0].value + s->app[0].second, 1e-9f);
    const app_t *a = &s->app[i];
    char first[FMT_CAP], second[FMT_CAP];
    int hover = region(d, R_APP, a->pid, PAD, y, CONTENT, ROW_H);
    if (hover) gfx_card(d->c, PAD, y + 0.5f, CONTENT, ROW_H - 1, 5, d->t->card);
    float w = CONTENT * (a->value + a->second) / largest;
    if (w >= 2) gfx_round(d->c, PAD, y + 0.5f, w, ROW_H - 1, fminf(5, w / 2), with_alpha(d->t->metric[page], 0.2f));
    text(d, F_BODY, PAD + 6, y + 14, ALIGN_LEFT, CONTENT - (two ? 2 : 1) * column - 12, a->name, d->t->ink);
    app_values(page, a, first, second);
    number(d, F_BODY, two ? right - column : right, y + 14, ALIGN_RIGHT, first, d->t->ink);
    if (two) number(d, F_BODY, right, y + 14, ALIGN_RIGHT, second, d->t->ink);
    mark_focused(d, R_APP, a->pid, PAD, y, CONTENT, ROW_H, 5);
}

// ---- The whole panel -------------------------------------------------------------------
static void draw_footer(draw_t *d, int unused) {
    static const struct { region_kind_t kind; const char *name; } button[] = {{R_ACTIVITY_MONITOR, "Activity Monitor"}, {R_SETTINGS, "Settings"}};
    hairline(d, PAD, d->footer_top, CONTENT, 0, d->t->line);
    for (int i = 0; i < 2; i++) {
        float w = gfx_text_width(F_BODY, d->c->scale, button[i].name) + 14, x = i ? PAD + CONTENT - w + 7 : PAD - 7, y = d->footer_top + 4;
        if (region(d, button[i].kind, 0, x, y, w, 20)) gfx_round(d->c, x, y, w, 20, 5, d->t->hover);
        mark_focused(d, button[i].kind, 0, x, y, w, 20, 5);
        text(d, F_BODY, x + w / 2, y + 14, ALIGN_CENTER, 0, button[i].name, d->t->ink2);
    }
}

static void lay_out(draw_t *d) {
    float height = (float)d->c->h / d->c->scale, missing = PANEL_HEIGHT - height, extra = extra_height(d->v, &d->s->snapshot);
    d->rows = MAX(1, APP_ROWS - MAX(0, (int)ceilf((missing - CHART_SPARE) / ROW_H)));
    d->apps = d->s->page == d->v->page ? MIN(d->s->apps, d->rows) : 0;  // the engine may still be at the previous page
    d->footer_top = height - 28;
    d->apps_top = d->footer_top - 8 - (float)d->rows * ROW_H - APPS_HEAD;
    d->extra_top = d->apps_top - SECTION_GAP - extra;
    d->facts_top = d->extra_top - (extra > 0 ? SECTION_GAP : 0) - FACT_H * (float)((d->facts + 1) / 2);
    d->chart_h = d->facts_top - 22 - PLOT_TOP;
}

int panel_draw(const canvas_t *c, const view_t *v, const state_t *s, region_t out[MAX_REGIONS], panel_held_t *held,
               const canvas_t *shown, const panel_held_t *shown_held) {
    static chart_t chart;
    draw_t d = {.c = c, .v = v, .s = s, .t = theme(v->look), .region = out, .chart = &chart, .held = held, .shown = shown, .shown_held = shown_held};
    g_texts = 0;
    load_chart(&d, &chart);
    d.facts = collect_facts(&d, &chart, d.fact);
    lay_out(&d);

    for (int i = 0; i < PAGE_COUNT; i++) {
        float x = tile_x(i), y = tile_y(i);
        int whole = part(&d, PART_TILE + i, i, draw_tile, x, y, TILE_W, TILE_H, 0);
        if (whole && held) held->print[PART_HEAD + i] = held->print[PART_GRAPH + i] = 0;
        part(&d, PART_HEAD + i, i, draw_tile_head, x + 7, y + 4, TILE_W - 14, 16, tile_ground(&d, i));
        if (!metric_has_graph((metric_t)i)) continue;
        part(&d, PART_GRAPH + i, i, draw_tile_graph, x + 8, y + 22, TILE_W - 16, 20, tile_ground(&d, i));
    }
    // From the tiles to the footer every part takes the full width and begins where the one above ends.
    const float tiles_end = PAD + 2 * TILE_H + TILE_GAP, apps_end = row_y(&d, d.rows);
    part(&d, PART_HERO, 0, draw_hero, 0, tiles_end, PANEL_WIDTH, CHART_AT - tiles_end, 0);
    part(&d, PART_CHART, 0, draw_chart, 0, CHART_AT, PANEL_WIDTH, d.facts_top - CHART_AT, 0);
    part(&d, PART_FACTS, 0, draw_facts, 0, d.facts_top, PANEL_WIDTH, d.extra_top - d.facts_top, 0);
    part(&d, PART_EXTRA, 0, draw_extra, 0, d.extra_top, PANEL_WIDTH, d.apps_top - d.extra_top, 0);
    // Without rows there is a word in their place.
    int whole = part(&d, PART_APPS, 0, draw_apps, 0, d.apps_top, PANEL_WIDTH, d.apps ? APPS_HEAD : apps_end - d.apps_top, 0);
    for (int i = 0; i < APP_ROWS; i++) {
        if (whole && held) held->print[PART_ROW + i] = 0;
        if (d.apps && i < d.rows) part(&d, PART_ROW + i, i, draw_row, 0, row_y(&d, i), PANEL_WIDTH, ROW_H, 0);
    }
    part(&d, PART_FOOTER, 0, draw_footer, 0, apps_end, PANEL_WIDTH, (float)c->h / c->scale - apps_end, 0);
    return d.regions;
}

const region_t *panel_hit(const region_t *r, int n, float x, float y) {
    for (int i = 0; i < n; i++)
        if (r[i].kind != R_TEXT && x >= r[i].x && x < r[i].x + r[i].w && y >= r[i].y && y < r[i].y + r[i].h) return &r[i];
    return NULL;
}

void panel_describe(const region_t *r, const view_t *v, const state_t *s, char label[64], char value[MAX_SPOKEN]) {
    char first[FMT_CAP], second[FMT_CAP];
    const app_t *app;
    label[0] = value[0] = 0;
    if (!v || v->page < 0) return;  // closed
    switch (r->kind) {
    case R_TILE:
        strlcpy(label, metric_name((metric_t)r->index), 64);
        metric_value((metric_t)r->index, &s->snapshot, &s->config, value);
        strlcat(value, metric_warning((metric_t)r->index, &s->snapshot), MAX_SPOKEN);
        break;
    case R_RANGE: strlcpy(label, kRange[r->index].name, 64); break;
    case R_CHART:
        snprintf(label, 64, "%s, last %s", metric_name((metric_t)v->page), kRange[v->range].name);
        strlcpy(value, g_chart, MAX_SPOKEN);
        break;
    case R_APP:
        if (!(app = panel_app(v, s, r->index))) break;
        strlcpy(label, app->name, 64);
        app_values(v->page, app, first, second);
        if (second[0]) snprintf(value, MAX_SPOKEN, "%s %s, %s %s", first, kColumn[v->page][0], second, kColumn[v->page][1]);
        else strlcpy(value, first, MAX_SPOKEN);
        break;
    case R_TEXT:
        if (r->index >= g_texts) break;
        strlcpy(label, g_text[r->index].label, 64);
        strlcpy(value, g_text[r->index].value, MAX_SPOKEN);
        break;
    case R_ACTIVITY_MONITOR: strlcpy(label, "Open Activity Monitor", 64); break;
    case R_SETTINGS: strlcpy(label, "Settings", 64); break;
    default: break;
    }
}
