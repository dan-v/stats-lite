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

// In points. The tiles and the big number are laid out from the top, the footer, the apps
// and the facts from the bottom, and the chart gets what is left between them. So nothing
// but the chart's height differs from page to page.
#define PAD 12.0f
#define CONTENT (PANEL_WIDTH - 2 * PAD)
#define TILE_W 96.0f
#define TILE_H 50.0f
#define TILE_GAP 6.0f
#define HERO_BASELINE 152.0f
#define CAPTION_BASELINE 169.0f
#define CHART_TOP 180.0f
#define FOOTER_TOP (PANEL_HEIGHT - 28)
#define ROW_H 20.0f
#define APPS_TOP (FOOTER_TOP - 8 - APP_ROWS * ROW_H - 16)
#define FACT_H 18.0f
#define SECTION_GAP 8.0f

#define MAX_CHART_COLUMNS 1024

typedef struct { const char *label; char value[40]; color_t key; } fact_t;  // key: the color it has in the bar below
#define FACTS 6

typedef struct {
    int n, series;
    float avg[2][MAX_CHART_COLUMNS], peak[2][MAX_CHART_COLUMNS];  // the peak only where minutes are shown
    history_stamp_t stamp[2];
    int cursor;  // column under the mouse, -1: none
} chart_t;

typedef struct {
    const canvas_t *c;
    const view_t *v;
    const state_t *s;
    const theme_t *t;
    region_t *region;
    int regions;
    float chart_h, facts_top, extra_top;
    chart_t *chart;
    fact_t fact[FACTS];
    int facts;
    panel_held_t *held;
    const canvas_t *shown;
    const panel_held_t *shown_held;
} draw_t;

// ---- Parts ---------------------------------------------------------------------------
// The panel consists of parts that do not touch each other. Each is drawn blind first, which
// only takes its fingerprint; where the frame already shows the same, that is all.
enum { PART_TILE, PART_HEAD = PAGE_COUNT, PART_GRAPH = 2 * PAGE_COUNT, PART_HERO = 3 * PAGE_COUNT, PART_CHART, PART_FACTS, PART_EXTRA, PART_APPS, PART_ROW, PART_FOOTER = PART_ROW + APP_ROWS };
_Static_assert(PART_FOOTER < PANEL_PARTS, "more parts than fingerprints");

static int part(draw_t *d, int id, int i, void (*draw)(draw_t *, int), float x, float y, float w, float h, color_t ground) {  // 1: drawn
    if (d->held) {
        const float at[5] = {x, y, w, h, d->c->scale};
        uint64_t print = gfx_mix(ground, at, sizeof at);
        canvas_t blind = *d->c;
        const canvas_t *real = d->c;
        int regions = d->regions;
        blind.print = &print;
        d->c = &blind;
        draw(d, i);
        d->c = real;
        if (d->held->print[id] == print) return 0;
        d->held->print[id] = print;
        if (d->shown_held && d->shown_held->print[id] == print) {
            gfx_copy(d->c, d->shown, x, y, w, h);
            return 1;
        }
        d->regions = regions;
    }
    if (ground) gfx_set(d->c, x, y, w, h, ground);
    else gfx_clear(d->c, x, y, w, h);
    draw(d, i);
    return 1;
}

static int region(draw_t *d, region_kind_t kind, int index, float x, float y, float w, float h) {  // 1: under the mouse
    if (d->regions < MAX_REGIONS) d->region[d->regions++] = (region_t){kind, index, x, y, w, h};
    return d->v->hover == kind && d->v->hover_index == index;
}

// Words, any language, and numbers: ASCII that changes all the time. Both return their width.
static float text(draw_t *d, font_t f, float x, float y, align_t a, float max, const char *s, color_t color) {
    return gfx_text(d->c, f, x, y, a, max, s, color);
}

static float number(draw_t *d, font_t f, float x, float y, align_t a, const char *s, color_t color) {
    gfx_number(d->c, f, x, y, a, s, color);
    return gfx_number_width(f, d->c->scale, s);
}

static int is_ascii(const char *s) {
    while (*s > 0) s++;
    return !*s;
}

// ---- Tiles ---------------------------------------------------------------------------
static void draw_gauge(draw_t *d, float x, float y, float w, float h, float fraction, color_t color) {
    gfx_round(d->c, x, y, w, h, h / 2, d->t->track);
    if (fraction > 0) gfx_round(d->c, x, y, fmaxf(w * fminf(fraction, 1), h), h, h / 2, color);
}

typedef struct {
    int n, series;
    level_t level[2][MAX_CHART_COLUMNS];
} small_t;

static void prepare_series(metric_t m, float (*v)[MAX_CHART_COLUMNS], int n, int series, small_t *out) {
    float peak = 0, bottom = metric_floor(m);
    for (int i = 0; i < series * n; i++) peak = fmaxf(peak, v[i / n][i % n]);  // fmaxf ignores NaN
    float top = metric_scale(m, peak);
    for (int i = 0; i < n && bottom != 0; i++) v[0][i] = fmaxf(v[0][i] - bottom, 0) + (isnan(v[0][i]) ? NAN : 0);
    for (int i = 0; i < series; i++) gfx_levels(out->level[i], v[i], n, top - bottom);
    out->n = n;
    out->series = series;
}

static float tile_x(int i) { return PAD + (float)(i % 3) * (TILE_W + TILE_GAP); }
static float tile_y(int i) { return PAD + (float)(i / 3) * (TILE_H + TILE_GAP); }

static color_t tile_color(const draw_t *d, metric_t m) {
    attention_t attention = metric_attention(m, &d->s->snapshot);
    return attention ? d->t->attention[attention] : d->t->metric[m];
}

static color_t tile_ground(const draw_t *d, int i) {
    return d->v->page == i ? d->t->active : d->v->hover == R_TILE && d->v->hover_index == i ? d->t->hover : d->t->card;
}

static void draw_tile_graph(draw_t *d, int i) {
    static small_t g[PAGE_COUNT];
    static float v[2][MAX_CHART_COLUMNS];
    metric_t m = (metric_t)i;
    float x = tile_x(i) + 8, y = tile_y(i) + 22, w = TILE_W - 16, h = 20;
    if (d->c->print || !d->held) {  // drawing comes right after the fingerprint
        series_t series[2];
        int count = metric_series(m, series), n = gfx_columns(d->c, w);
        for (int k = 0; k < count; k++) history_live(series[k], d->s->now, 2, v[k], n);
        prepare_series(m, v, n, count, &g[i]);
    }
    color_t color = tile_color(d, m);
    gfx_graph(d->c, x, y, w, h, g[i].level[0], 1, color, with_alpha(color, (float)d->t->area / 255));
    if (g[i].series > 1) gfx_graph(d->c, x, y, w, h, g[i].level[1], 1, d->t->ink2, 0);
}

static void draw_tile_head(draw_t *d, int i) {
    metric_t m = (metric_t)i;
    float x = tile_x(i), y = tile_y(i);
    char value[FMT_CAP];
    metric_value(m, &d->s->snapshot, &d->s->config, value);
    text(d, F_CAPTION, x + 8, y + 15, ALIGN_LEFT, 48, metric_name(m), d->v->page == i ? d->t->ink : d->t->ink2);
    number(d, F_BODY_STRONG, x + TILE_W - 8, y + 15, ALIGN_RIGHT, value, d->t->ink);
}

static void draw_tile(draw_t *d, int i) {  // the card
    metric_t m = (metric_t)i;
    float x = tile_x(i), y = tile_y(i);
    const snapshot_t *s = &d->s->snapshot;
    region(d, R_TILE, i, x, y, TILE_W, TILE_H);
    gfx_card(d->c, x, y, TILE_W, TILE_H, 8, tile_ground(d, i));

    if (!metric_has_graph(m)) draw_gauge(d, x + 8, y + 30, TILE_W - 16, 6, metric_fraction(m, s), tile_color(d, m));
}

// ---- Chart ---------------------------------------------------------------------------
static const struct { const char *name, *key; int minutes; } kRange[RANGE_COUNT] = {
    [RANGE_LIVE] = {"5 minutes", "5m", 5}, [RANGE_HOUR] = {"1 hour", "1h", 60}, [RANGE_DAY] = {"24 hours", "24h", 24 * 60}, [RANGE_WEEK] = {"7 days", "7d", HISTORY_MINUTES},
};

static void load_chart(draw_t *d, chart_t *k) {
    series_t series[2];
    int minutes = kRange[d->v->range].minutes;
    k->series = metric_series((metric_t)d->v->page, series);
    k->n = MIN(gfx_columns(d->c, CONTENT), MAX_CHART_COLUMNS);
    for (int i = 0; i < k->series; i++)
        if (d->v->range == RANGE_LIVE) {
            history_live(series[i], d->s->now, minutes * 60.0 / k->n, k->avg[i], k->n);
            k->stamp[i] = (history_stamp_t){0};
        }
        else history_minutes_again(series[i], d->s->unix_now, minutes, k->avg[i], k->peak[i], k->n, &k->stamp[i]);
    k->cursor = d->v->hover == R_CHART ? MAX(0, MIN((int)(d->v->hover_x * d->c->scale), k->n - 1)) : -1;
}

static double column_time(const draw_t *d, const chart_t *k, int column) {  // its middle, unix time
    double seconds = kRange[d->v->range].minutes * 60.0;
    return d->s->unix_now - seconds * (k->n - 1 - column) / k->n;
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

static void axis_value(metric_t m, const config_t *c, float v, char *out) {
    switch (m) {
    case M_NETWORK: case M_DISK: fmt_rate(out, v); break;
    case M_POWER: snprintf(out, FMT_CAP, "%.0f W", (double)v); break;
    case M_TEMPERATURE: fmt_temperature(out, v, c->fahrenheit); break;
    default: fmt_percent(out, v);
    }
}

static void draw_scale(draw_t *d, float top) {  // on top of the graph, which may well reach that high
    char label[FMT_CAP];
    for (int i = 0; i < 2; i++) {
        axis_value((metric_t)d->v->page, &d->s->config, top * (i ? 0.5f : 1), label);
        text(d, F_CAPTION, PAD + CONTENT - 3, CHART_TOP + d->chart_h / 2 * (float)i + 11, ALIGN_RIGHT, 0, label, d->t->ink2);
    }
}

static void draw_axis(draw_t *d) {
    char label[32];
    for (int i = 0; i < 2; i++) gfx_fill(d->c, PAD, CHART_TOP + d->chart_h / 2 * (float)i, CONTENT, 0.5f, d->t->line);
    gfx_fill(d->c, PAD, CHART_TOP + d->chart_h, CONTENT, 0.5f, d->t->line);

    // Marks at round times, as many as there is room for.
    static const int step[RANGE_COUNT] = {60, 15 * 60, 6 * 3600, 24 * 3600};
    double span = kRange[d->v->range].minutes * 60.0, now = d->s->unix_now;
    struct tm tm;
    time_t t = (time_t)now;
    localtime_r(&t, &tm);
    double local = now + (double)tm.tm_gmtoff;
    for (double mark = floor(local / step[d->v->range]) * step[d->v->range]; mark > local - span; mark -= step[d->v->range]) {
        float x = PAD + CONTENT * (float)(1 - (local - mark) / span);
        if (d->v->range == RANGE_LIVE) x = PAD + CONTENT * (float)(1 - (floor(local / 60) * 60 - mark) / span);  // stands still
        if (x < PAD + 16 || x > PAD + CONTENT - 16) continue;
        t = (time_t)(mark - (double)tm.tm_gmtoff);
        if (d->v->range == RANGE_LIVE) snprintf(label, sizeof label, "%.0f min", (floor(local / 60) * 60 - mark) / 60);
        else if (d->v->range == RANGE_WEEK) { struct tm day; localtime_r(&t, &day); strftime(label, sizeof label, "%a", &day); }
        else clock_text(d, (double)t, label);
        gfx_fill(d->c, x, CHART_TOP, 0.5f, d->chart_h, d->t->line);
        text(d, F_CAPTION, x, CHART_TOP + d->chart_h + 12, ALIGN_CENTER, 0, label, d->t->ink3);
    }
}

static void draw_chart(draw_t *d, int unused) {
    (void)unused;
    static level_t level[3][MAX_CHART_COLUMNS];  // drawing comes right after the fingerprint
    static float top;
    const chart_t *k = d->chart;
    int fresh = d->c->print || !d->held, live = d->v->range == RANGE_LIVE;
    metric_t m = (metric_t)d->v->page;
    color_t color = d->t->metric[m];
    float peak = -1;
    for (int i = 0; i < k->series; i++)
        for (int j = 0; j < k->n; j++) peak = fmaxf(peak, live ? k->avg[i][j] : k->peak[i][j]);
    if (fresh) {
        top = metric_scale(m, peak);
        for (int i = 0; i < k->series; i++) gfx_levels(level[i], k->avg[i], k->n, top);
        if (!live) gfx_levels(level[2], k->peak[0], k->n, top);
    }
    draw_axis(d);
    if (peak < 0) text(d, F_BODY, PAD + CONTENT / 2, CHART_TOP + d->chart_h / 2 + 4, ALIGN_CENTER, 0, "No history yet", d->t->ink3);
    // Behind it, faintly, the peaks of what is averaged.
    if (!live) gfx_graph(d->c, PAD, CHART_TOP, CONTENT, d->chart_h, level[2], 0, 0, with_alpha(color, 0.22f));
    gfx_graph(d->c, PAD, CHART_TOP, CONTENT, d->chart_h, level[0], 1.5f, color, with_alpha(color, (float)d->t->area / 255 * 0.8f));
    if (k->series > 1) gfx_graph(d->c, PAD, CHART_TOP, CONTENT, d->chart_h, level[1], 1.5f, d->t->ink2, 0);
    draw_scale(d, top);
    region(d, R_CHART, 0, PAD, CHART_TOP, CONTENT, d->chart_h);
    if (k->cursor < 0) return;
    float x = PAD + (float)k->cursor / d->c->scale;
    gfx_fill(d->c, x, CHART_TOP, 1, d->chart_h, d->t->ink2);
    for (int i = 0; i < k->series; i++) {
        float v = k->avg[i][k->cursor];
        if (isnan(v)) continue;
        float y = CHART_TOP + d->chart_h * (1 - fminf(v / top, 1));
        gfx_round(d->c, x - 3, y - 3, 7, 7, 3.5f, d->t->ink | 0xff000000);
        gfx_round(d->c, x - 2, y - 2, 5, 5, 2.5f, i ? 0xff808080 : color);
    }
}

// ---- The number above the chart --------------------------------------------------------
static void hero_text(metric_t m, float v, char *out) {
    if (isnan(v)) strlcpy(out, "No data", FMT_CAP);
    else if (m == M_NETWORK || m == M_DISK) fmt_rate(out, v);
    else if (m == M_POWER) fmt_watts(out, v);
    else fmt_percent(out, v);
}

static void cursor_caption(const draw_t *d, const chart_t *k, char *out, size_t cap) {
    if (d->v->range == RANGE_LIVE) {
        int ago = (int)(300.0 * (k->n - 1 - k->cursor) / k->n);
        if (ago < 60) snprintf(out, cap, "%d s ago", ago);
        else snprintf(out, cap, "%d min %d s ago", ago / 60, ago % 60);
        return;
    }
    char when[32], peak[FMT_CAP], top[APP_NAME];
    double t = column_time(d, k, k->cursor), half = kRange[d->v->range].minutes * 30.0 / k->n;
    float cores, high = k->peak[0][k->cursor];
    clock_text(d, t, when);
    strlcpy(out, when, cap);
    if (k->series == 1 && !isnan(high)) {
        hero_text((metric_t)d->v->page, high, peak);
        snprintf(out, cap, "%s, peak %s", when, peak);
    }
    if (d->v->page == M_CPU && history_top(t - half, t + half, top, sizeof top, &cores)) {
        strlcat(out, ", mostly ", cap);
        strlcat(out, top, cap);
    }
}

// What the chart's end shows, or the point under the mouse. With two series each has a line
// of its own, and the dots in front are the key to the chart.
static void draw_hero(draw_t *d, int unused) {
    (void)unused;
    const chart_t *k = d->chart;
    metric_t m = (metric_t)d->v->page;
    const snapshot_t *s = &d->s->snapshot;
    static const char *const kind[M_COUNT][2] = {[M_NETWORK] = {"in", "out"}, [M_DISK] = {"read", "write"}};
    float now[2] = {metric_fraction(m, s), 0};
    char value[FMT_CAP], caption[96] = "";
    if (m == M_NETWORK) now[0] = (float)s->net_in, now[1] = (float)s->net_out;
    if (m == M_DISK) now[0] = (float)s->disk_read, now[1] = (float)s->disk_write;
    if (m == M_POWER) now[0] = s->watts;

    for (int i = 0; i < k->series; i++) {
        float x = PAD, y = i ? CAPTION_BASELINE : HERO_BASELINE;
        hero_text(m, k->cursor < 0 ? now[i] : k->avg[i][k->cursor], value);
        if (k->series > 1) {
            gfx_round(d->c, x, y - (i ? 7.5f : 11), 7, 7, 3.5f, i ? d->t->ink2 : d->t->metric[m]);
            x += 12;
        }
        x += number(d, i ? F_BODY_STRONG : F_HERO, x, y, ALIGN_LEFT, value, d->t->ink) + 4;
        if (k->series > 1) text(d, F_BODY, x, y, ALIGN_LEFT, 0, kind[m][i], d->t->ink2);
    }
    if (k->cursor >= 0) cursor_caption(d, k, caption, sizeof caption);
    else if (k->series == 1) metric_sentence(m, s, caption, sizeof caption);
    text(d, F_BODY, k->series > 1 ? PAD + CONTENT : PAD, CAPTION_BASELINE, k->series > 1 ? ALIGN_RIGHT : ALIGN_LEFT, CONTENT, caption, d->t->ink2);

    float w = 27, y = HERO_BASELINE - 16;
    for (int i = 0; i < RANGE_COUNT; i++) {
        float x = PAD + CONTENT - w * (float)(RANGE_COUNT - i);
        int hover = region(d, R_RANGE, i, x, y, w, 18), on = (int)d->v->range == i;
        if (on || hover) gfx_round(d->c, x, y, w, 18, 5, on ? d->t->active : d->t->card);
        text(d, F_CAPTION, x + w / 2, y + 12.5f, ALIGN_CENTER, 0, kRange[i].key, on ? d->t->ink : d->t->ink2);
    }
}

// ---- Facts ---------------------------------------------------------------------------
static double midnight(double unix_now) {
    time_t t = (time_t)unix_now;
    struct tm tm;
    localtime_r(&t, &tm);
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
    return (double)mktime(&tm);
}

static void temperature(char *out, const config_t *c, float v) {
    if (v > 0) fmt_temperature(out, v, c->fahrenheit);
}

static int collect_facts(draw_t *d, const chart_t *k, fact_t f[FACTS]) {
    const snapshot_t *s = &d->s->snapshot;
    static const char *const heat[] = {"Normal", "Warm", "Hot", "Critical"};
    color_t color = d->t->metric[d->v->page];
    attention_t attention = metric_attention((metric_t)d->v->page, s);
    double today = midnight(d->s->unix_now), now = d->s->unix_now;
    float sum = 0, peak = 0, highest[2] = {0};
    int n = 0;
#define FACT(name, color) (f[n].label = (name), f[n].key = (color), strlcpy(f[n].value, "--", sizeof f[n].value), f[n++].value)
    switch (d->v->page) {
    case M_CPU:
        fmt_percent(FACT("User", 0), s->cpu_user);
        fmt_percent(FACT("System", 0), s->cpu_system);
        temperature(FACT("Temperature", 0), &d->s->config, s->cpu_temp);
        strlcpy(FACT("Thermal state", 0), heat[MIN(MAX(d->s->heat, 0), 3)], 40);
        snprintf(FACT("Load average", 0), 40, "%.2f", (double)s->load);
        fmt_duration(FACT("Uptime", 0), (int64_t)now - s->boot_time);
        break;
    case M_GPU:
        for (int i = 0; i < k->n; i++)
            if (!isnan(k->avg[0][i])) sum += k->avg[0][i], n++, peak = fmaxf(peak, d->v->range == RANGE_LIVE ? k->avg[0][i] : k->peak[0][i]);
        sum = n ? sum / (float)n : 0;
        n = 0;
        fmt_percent(FACT("Average", 0), sum);
        fmt_percent(FACT("Peak", 0), peak);
        temperature(FACT("Temperature", 0), &d->s->config, s->gpu_temp);
        strlcpy(FACT("Thermal state", 0), heat[MIN(MAX(d->s->heat, 0), 3)], 40);
        break;
    case M_MEMORY:
        fmt_memory(FACT("App memory", color), (double)s->mem_app);
        fmt_memory(FACT("Cached files", d->t->track), (double)s->mem_cached);
        fmt_memory(FACT("Wired", with_alpha(color, 0.7f)), (double)s->mem_wired);
        fmt_memory(FACT("Swap", 0), (double)s->swap_used);
        fmt_memory(FACT("Compressed", with_alpha(color, 0.45f)), (double)s->mem_compressed);
        strlcpy(FACT("Pressure", d->t->attention[attention]), s->mem_pressure >= 4 ? "Critical" : s->mem_pressure >= 2 ? "High" : "Normal", 40);
        break;
    case M_NETWORK:
        fmt_bytes(FACT("Received today", 0), history_total(H_NET_IN, today, now));
        fmt_bytes(FACT("Sent today", 0), history_total(H_NET_OUT, today, now));
        for (int i = 0; i < k->n; i++)
            for (int j = 0; j < 2; j++) highest[j] = fmaxf(highest[j], d->v->range == RANGE_LIVE ? k->avg[j][i] : k->peak[j][i]);
        fmt_rate(FACT("Peak in", 0), highest[0]);
        fmt_rate(FACT("Peak out", 0), highest[1]);
        if (s->online) snprintf(FACT("Connection", 0), 40, s->network[0] ? "%.24s" : "%s", s->network[0] ? s->network : s->interface);
        else strlcpy(FACT("Connection", 0), "None", 40);
        strlcpy(FACT("Address", 0), s->address[0] ? s->address : "--", 40);
        break;
    case M_DISK:
        fmt_bytes(FACT("Used", color), (double)(s->disk_total - s->disk_free - s->disk_purgeable));
        fmt_bytes(FACT("Read today", 0), history_total(H_DISK_READ, today, now));
        if (s->disk_purgeable) fmt_bytes(FACT("Purgeable", with_alpha(color, 0.45f)), (double)s->disk_purgeable);
        else (void)FACT("Purgeable", with_alpha(color, 0.45f));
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
                snprintf(battery + strlen(battery), 40 - strlen(battery), ", %s", time);
            }
            strlcpy(FACT("Source", 0), s->charging ? "Charging" : s->plugged_in ? "Adapter" : "Battery", 40);
            if (s->battery_health > 0) fmt_percent(FACT("Health", 0), s->battery_health);
            if (s->battery_cycles > 0) snprintf(FACT("Cycles", 0), 40, "%d", s->battery_cycles);
        }
        if (s->fans && s->fan_rpm[0] + s->fan_rpm[1] < 1) strlcpy(FACT(s->fans > 1 ? "Fans" : "Fan", 0), "Off", 40);
        else if (s->fans == 1) snprintf(FACT("Fan", 0), 40, "%.0f rpm", (double)s->fan_rpm[0]);
        else if (s->fans > 1) snprintf(FACT("Fans", 0), 40, "%.0f, %.0f rpm", (double)s->fan_rpm[0], (double)s->fan_rpm[1]);
        if (n < FACTS) temperature(FACT("CPU", 0), &d->s->config, s->cpu_temp);
        break;
    }
#undef FACT
    return n;
}

static void draw_facts(draw_t *d, int unused) {
    (void)unused;
    const fact_t *f = d->fact;
    int n = d->facts;
    float w = (CONTENT - 16) / 2;
    for (int i = 0; i < n; i++) {
        float x = PAD + (float)(i % 2) * (w + 16), y = d->facts_top + 13 + FACT_H * (float)(i / 2), indent = 0;
        if (f[i].key) gfx_round(d->c, x, y - 7, 7, 7, 2, f[i].key), indent = 11;
        text(d, F_BODY, x + indent, y, ALIGN_LEFT, 0, f[i].label, d->t->ink2);
        if (is_ascii(f[i].value)) number(d, F_BODY, x + w, y, ALIGN_RIGHT, f[i].value, d->t->ink);
        else text(d, F_BODY, x + w, y, ALIGN_RIGHT, 0, f[i].value, d->t->ink);
    }
}

// ---- Between the facts and the apps ----------------------------------------------------
#define CORES_H 26.0f

static void draw_cores(draw_t *d) {
    const snapshot_t *s = &d->s->snapshot;
    float gap = 2, group_gap = 12, x = PAD, y = d->extra_top;
    float w = (CONTENT - group_gap * (float)(s->clusters - 1) - gap * (float)(s->cores - s->clusters)) / (float)MAX(s->cores, 1);
    for (int k = 0; k < s->clusters; k++) {
        float left = x, sum = 0;
        int n = 0;
        for (int i = 0; i < s->cores; i++) {
            if (s->cluster[i] != k) continue;
            float fill = roundf(CORES_H * s->core[i] * 2) / 2;
            gfx_card(d->c, x, y, w, CORES_H, 2, d->t->card);
            if (fill > 0) gfx_round(d->c, x, y + CORES_H - fill, w, fill, fminf(2, fill / 2), d->t->metric[M_CPU]);
            sum += s->core[i];
            n++;
            x += w + gap;
        }
        char label[48], use[FMT_CAP];
        fmt_percent(use, n ? sum / (float)n : 0);
        snprintf(label, sizeof label, "%d %s, %s", n, s->cluster_name[k], use);
        left = fminf(left, PAD + CONTENT - gfx_number_width(F_CAPTION, d->c->scale, label));
        number(d, F_CAPTION, left, y + CORES_H + 12, ALIGN_LEFT, label, d->t->ink2);
        x += group_gap - gap;
    }
}

typedef struct { double size; color_t color; } part_t;

static void draw_parts(draw_t *d, const part_t *p, int n, double total) {
    float x = PAD, y = d->extra_top, h = 14;
    if (total <= 0) return;
    for (int i = 0; i < n; i++) {
        float w = roundf((float)(p[i].size / total) * CONTENT * 2) / 2;
        w = fminf(w, PAD + CONTENT - x);
        if (w >= 1.5f) gfx_fill(d->c, x, y, w - 1, h, p[i].color);  // a gap between neighbors
        x += w;
    }
    gfx_round_corners(d->c, PAD, y, CONTENT, h, 4);
}

static void draw_extra(draw_t *d, int unused) {
    (void)unused;
    const snapshot_t *s = &d->s->snapshot;
    color_t color = d->t->metric[d->v->page], rest = d->t->track;
    switch (d->v->page) {
    case M_CPU: draw_cores(d); break;
    case M_MEMORY: {
        double used = (double)(s->mem_app + s->mem_wired + s->mem_compressed), total = (double)s->mem_total;
        double cached = MIN((double)s->mem_cached, total - used);
        draw_parts(d, (part_t[]){{(double)s->mem_app, color}, {(double)s->mem_wired, with_alpha(color, 0.7f)}, {(double)s->mem_compressed, with_alpha(color, 0.45f)}, {cached, rest}, {total - used - cached, d->t->card}}, 5, total);
        break;
    }
    case M_DISK: {
        double free = (double)s->disk_free, purgeable = (double)s->disk_purgeable, total = (double)s->disk_total;
        draw_parts(d, (part_t[]){{total - free - purgeable, color}, {purgeable, with_alpha(color, 0.45f)}, {free, rest}}, 3, total);
        break;
    }
    case M_POWER:
        for (int i = 0; i < MIN(s->accessories, 4); i++) {
            char level[FMT_CAP];
            float w = (CONTENT - 16) / 2, x = PAD + (float)(i % 2) * (w + 16), y = d->extra_top + (float)(i / 2) * 22;
            fmt_percent(level, s->accessory[i].level);
            text(d, F_CAPTION, x, y + 10, ALIGN_LEFT, w - 34, s->accessory[i].name, d->t->ink2);
            number(d, F_CAPTION, x + w, y + 10, ALIGN_RIGHT, level, d->t->ink);
            draw_gauge(d, x, y + 14, w, 3, s->accessory[i].level, s->accessory[i].level <= 0.2f ? d->t->attention[CRITICAL] : color);
        }
        break;
    }
}

static float extra_height(const view_t *v, const snapshot_t *s) {
    switch (v->page) {
    case M_CPU: return CORES_H + 14;
    case M_MEMORY: case M_DISK: return 14;
    case M_POWER: return 22 * (float)((MIN(s->accessories, 4) + 1) / 2);
    default: return 0;
    }
}

// ---- Apps ----------------------------------------------------------------------------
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

static int two_values(const draw_t *d) { return d->v->page == M_NETWORK || d->v->page == M_DISK; }
#define APPS_RIGHT (PAD + CONTENT - 6)
#define APPS_COLUMN 66.0f

static void draw_apps(draw_t *d, int unused) {  // all but the rows
    (void)unused;
    static const char *const title[PAGE_COUNT][3] = {
        [M_CPU] = {"Apps", "100% = one core"}, [M_GPU] = {"Apps", "of the GPU"}, [M_MEMORY] = {"Apps", "in memory"},
        [M_NETWORK] = {"Apps", "in", "out"},   [M_DISK] = {"Apps", "read", "write"}, [M_POWER] = {"Apps", "CPU power"},
    };
    const state_t *s = d->s;
    int page = d->v->page, two = two_values(d);
    float y = APPS_TOP, right = APPS_RIGHT, column = APPS_COLUMN;
    text(d, F_CAPTION, PAD, y + 10, ALIGN_LEFT, 0, title[page][0], d->t->ink2);
    text(d, F_CAPTION, two ? right - column : right, y + 10, ALIGN_RIGHT, 0, title[page][1], d->t->ink3);
    if (two) text(d, F_CAPTION, right, y + 10, ALIGN_RIGHT, 0, title[page][2], d->t->ink3);
    y += 16;
    if (!s->apps)
        text(d, F_BODY, PAD + CONTENT / 2, y + 44, ALIGN_CENTER, 0, s->apps_ready ? "Nothing to see right now" : "Measuring", d->t->ink3);
}

static float row_y(int i) { return APPS_TOP + 16 + ROW_H * (float)i; }

static void draw_row(draw_t *d, int i) {
    const state_t *s = d->s;
    if (i >= s->apps) return;
    int page = d->v->page, two = two_values(d);
    float y = row_y(i), right = APPS_RIGHT, column = APPS_COLUMN, largest = fmaxf(s->app[0].value + s->app[0].second, 1e-9f);
    const app_t *a = &s->app[i];
    char first[FMT_CAP], second[FMT_CAP];
    int hover = region(d, R_APP, i, PAD, y, CONTENT, ROW_H);
    if (hover) gfx_card(d->c, PAD, y + 0.5f, CONTENT, ROW_H - 1, 5, d->t->card);
    float w = CONTENT * (a->value + a->second) / largest;
    if (w >= 2) gfx_round(d->c, PAD, y + 0.5f, w, ROW_H - 1, fminf(5, w / 2), with_alpha(d->t->metric[page], 0.2f));
    float end = PAD + 12 + text(d, F_BODY, PAD + 6, y + 14, ALIGN_LEFT, CONTENT - (two ? 2 : 1) * column - 12, a->name, d->t->ink);
    if (hover && a->processes > 1 && end < 130) {
        snprintf(second, sizeof second, "%d processes", a->processes);
        number(d, F_CAPTION, end, y + 14, ALIGN_LEFT, second, d->t->ink3);
    }
    app_values(page, a, first, second);
    number(d, F_BODY, two ? right - column : right, y + 14, ALIGN_RIGHT, first, d->t->ink);
    if (two) number(d, F_BODY, right, y + 14, ALIGN_RIGHT, second, d->t->ink);
}

// ---- The whole panel -------------------------------------------------------------------
static void draw_footer(draw_t *d, int unused) {
    (void)unused;
    static const struct { region_kind_t kind; const char *name; } button[] = {{R_ACTIVITY_MONITOR, "Activity Monitor"}, {R_SETTINGS, "Settings"}};
    gfx_fill(d->c, PAD, FOOTER_TOP, CONTENT, 0.5f, d->t->line);
    for (int i = 0; i < 2; i++) {
        float w = gfx_text_width(F_BODY, d->c->scale, button[i].name) + 14, x = i ? PAD + CONTENT - w + 7 : PAD - 7, y = FOOTER_TOP + 4;
        if (region(d, button[i].kind, 0, x, y, w, 20)) gfx_round(d->c, x, y, w, 20, 5, d->t->hover);
        text(d, F_BODY, x + w / 2, y + 14, ALIGN_CENTER, 0, button[i].name, d->t->ink2);
    }
}

int panel_draw(const canvas_t *c, const view_t *v, const state_t *s, region_t out[MAX_REGIONS], panel_held_t *held,
               const canvas_t *shown, const panel_held_t *shown_held) {
    static chart_t chart;
    draw_t d = {.c = c, .v = v, .s = s, .t = theme(v->look), .region = out, .chart = &chart, .held = held, .shown = shown, .shown_held = shown_held};
    load_chart(&d, &chart);
    d.facts = collect_facts(&d, &chart, d.fact);
    float extra = extra_height(v, &s->snapshot), apps_end = row_y(APP_ROWS);
    d.extra_top = APPS_TOP - SECTION_GAP - extra;
    d.facts_top = d.extra_top - (extra > 0 ? SECTION_GAP : 0) - FACT_H * (float)((d.facts + 1) / 2);
    d.chart_h = d.facts_top - 22 - CHART_TOP;

    for (int i = 0; i < PAGE_COUNT; i++) {
        float x = tile_x(i), y = tile_y(i);
        int whole = part(&d, PART_TILE + i, i, draw_tile, x, y, TILE_W, TILE_H, 0);
        if (whole && held) held->print[PART_HEAD + i] = held->print[PART_GRAPH + i] = 0;
        part(&d, PART_HEAD + i, i, draw_tile_head, x + 7, y + 4, TILE_W - 14, 16, tile_ground(&d, i));
        if (!metric_has_graph((metric_t)i)) continue;
        part(&d, PART_GRAPH + i, i, draw_tile_graph, x + 8, y + 22, TILE_W - 16, 20, tile_ground(&d, i));
    }
    // From the tiles to the footer every part takes the full width and begins where the one above ends.
    const float tiles_end = PAD + 2 * TILE_H + TILE_GAP, chart_at = CHART_TOP - 6;
    part(&d, PART_HERO, 0, draw_hero, 0, tiles_end, PANEL_WIDTH, chart_at - tiles_end, 0);
    part(&d, PART_CHART, 0, draw_chart, 0, chart_at, PANEL_WIDTH, d.facts_top - chart_at, 0);
    part(&d, PART_FACTS, 0, draw_facts, 0, d.facts_top, PANEL_WIDTH, d.extra_top - d.facts_top, 0);
    part(&d, PART_EXTRA, 0, draw_extra, 0, d.extra_top, PANEL_WIDTH, APPS_TOP - d.extra_top, 0);
    // Without rows there is a word in their place.
    int whole = part(&d, PART_APPS, 0, draw_apps, 0, APPS_TOP, PANEL_WIDTH, s->apps ? 16 : apps_end - APPS_TOP, 0);
    for (int i = 0; i < APP_ROWS; i++) {
        if (whole && held) held->print[PART_ROW + i] = 0;
        if (s->apps) part(&d, PART_ROW + i, i, draw_row, 0, row_y(i), PANEL_WIDTH, ROW_H, 0);
    }
    part(&d, PART_FOOTER, 0, draw_footer, 0, apps_end, PANEL_WIDTH, PANEL_HEIGHT - apps_end, 0);
    return d.regions;
}

const region_t *panel_hit(const region_t *r, int n, float x, float y) {
    for (int i = 0; i < n; i++)
        if (x >= r[i].x && x < r[i].x + r[i].w && y >= r[i].y && y < r[i].y + r[i].h) return &r[i];
    return NULL;
}

void panel_describe(const region_t *r, const view_t *v, const state_t *s, char label[64], char value[64]) {
    char second[FMT_CAP] = "";
    label[0] = value[0] = 0;
    switch (r->kind) {
    case R_TILE:
        strlcpy(label, metric_name((metric_t)r->index), 64);
        metric_value((metric_t)r->index, &s->snapshot, &s->config, value);
        break;
    case R_RANGE: strlcpy(label, kRange[r->index].name, 64); break;
    case R_CHART:
        snprintf(label, 64, "%s, last %s", metric_name((metric_t)v->page), kRange[v->range].name);
        break;
    case R_APP:
        if (r->index >= s->apps) break;
        strlcpy(label, s->app[r->index].name, 64);
        app_values(v->page, &s->app[r->index], value, second);
        if (second[0]) snprintf(value + strlen(value), 64 - strlen(value), ", %s", second);
        break;
    case R_ACTIVITY_MONITOR: strlcpy(label, "Open Activity Monitor", 64); break;
    case R_SETTINGS: strlcpy(label, "Settings", 64); break;
    default: break;
    }
}
