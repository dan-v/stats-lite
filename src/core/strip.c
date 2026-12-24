#include "strip.h"

#include "format.h"
#include "theme.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>

// A tile with a history is a capsule, so that nobody has to guess what belongs together:
//
//   ╭──────────────╮
//   │ CPU  ▏▏▏▏▏▏▏▏ │   eight bars, each the highest reading of its 24 seconds. A faint track
//   │ 39%  ▏▏▏▏▏▏▏▏ │   behind each shows how far it could go: a full one is 100%.
//   ╰──────────────╯
//
// What hardly changes has a single bar: how full it is now. Without the number the label
// stands above the bars, and a tile that is only a number has no capsule. The network tile
// shows the faster direction, with its arrow; only as a number it has room for both.
#define BARS 8
#define SECONDS_PER_BAR 24
#define BAR 2.0f
#define RATE_BAR 3.0f  // below a rate, which is wider than a label
#define BAR_GAP 1.0f
#define ONE_BAR 6.0f
#define INSET 3.0f     // above and below the bars
#define PAD_LEFT 4.0f
#define PAD_RIGHT 3.0f
#define TEXT_GAP 2.0f  // between the number and the bars
#define RADIUS 5.0f
#define LABEL_TOP 9.5f  // below a label that stands above its bars

static int stacked(metric_t m, style_t style) { return style == STYLE_GRAPH && metric_has_graph(m); }

static float bar_width(metric_t m, style_t style) { return !metric_has_graph(m) ? ONE_BAR : stacked(m, style) && m == M_NETWORK ? RATE_BAR : BAR; }

static float bars_width(metric_t m, style_t style) { return metric_has_graph(m) ? BARS * (bar_width(m, style) + BAR_GAP) - BAR_GAP : ONE_BAR; }

static float text_width(style_t style) { return style == STYLE_GRAPH ? 18 : 25; }

static float tile_width(metric_t m, style_t style) {
    if (style == STYLE_NUMBER) return m == M_NETWORK ? 38 : 30;
    float text = stacked(m, style) ? 0 : text_width(style) + TEXT_GAP;
    return PAD_LEFT + text + bars_width(m, style) + PAD_RIGHT;
}

static float space(style_t style) { return style == STYLE_NUMBER ? 5 : 1.5f; }  // on both sides of a tile

void strip_layout(const config_t *c, const snapshot_t *s, strip_layout_t *out) {
    float x = 0;
    memset(out, 0, sizeof *out);  // layouts are compared as a whole
    for (int i = 0; i < c->tiles; i++) {
        metric_t m = c->tile[i].metric;
        style_t style = c->tile[i].style;
        if ((m == M_BATTERY && !s->has_battery) || (m == M_GPU && !s->has_gpu)) continue;
        tile_t t = {m, style, x + space(style), tile_width(m, style)};
        out->tile[out->tiles++] = t;
        x = t.x + t.w + space(style);
    }
    out->width = out->tiles ? x : 24;
}

int strip_hit(const strip_layout_t *l, float x) {
    for (int i = 0; i < l->tiles; i++)
        if (x < l->tile[i].x + l->tile[i].w + space(l->tile[i].style) || i == l->tiles - 1) return (int)l->tile[i].metric;
    return M_CPU;
}

// ---- Tiles ---------------------------------------------------------------------------
typedef struct {
    char label[8], value[FMT_CAP], out[FMT_CAP];  // out: only for the number of the network
    char arrow[2];                                // the direction that value has
    color_t ink, ink2;
} header_t;

typedef struct {
    color_t ground, track, fill;
    int bars;
    int8_t level[BARS];  // in pixels, < 0: nothing is known
} picture_t;

typedef struct { header_t header; picture_t picture; } face_t;

typedef face_t faces_t[M_COUNT];  // what one frame of a sheet holds

int strip_reset(sheet_t *sheet, const strip_layout_t *l, float scale) {
    int reallocated = sheet_resize(sheet, l->width, STRIP_HEIGHT, scale, 2);
    for (int i = 0; i < 2 && !reallocated; i++) {
        canvas_t c = sheet_begin(sheet);
        gfx_clear(&c, 0, 0, l->width, STRIP_HEIGHT);
        sheet_end(sheet);
    }
    free(sheet->held);
    sheet->held = calloc(2, sizeof(faces_t));
    return reallocated;
}

static void draw_text(const canvas_t *c, const tile_t *t, const header_t *h, color_t ground) {
    int above = stacked(t->metric, t->style);  // the text is, not beside the bars
    float left = t->x, right = t->x + t->w, middle = t->x + t->w / 2;
    if (t->style == STYLE_NUMBER) {
        gfx_clear(c, t->x, 0, t->w, STRIP_HEIGHT);
    } else {
        left += PAD_LEFT;
        right = above ? right - PAD_RIGHT : left + text_width(t->style);
        gfx_set(c, left, 0, right - left + (above ? 0 : TEXT_GAP), above ? LABEL_TOP : STRIP_HEIGHT, ground);
    }
    if (t->metric == M_NETWORK && t->style == STYLE_NUMBER) {  // up above down, like the arrows
        gfx_number(c, F_TILE_RATE, left, 9.5f, ALIGN_LEFT, CH_UP, h->ink2);
        gfx_number(c, F_TILE_RATE, right, 9.5f, ALIGN_RIGHT, h->out, h->ink);
        gfx_number(c, F_TILE_RATE, left, 19.5f, ALIGN_LEFT, CH_DOWN, h->ink2);
        gfx_number(c, F_TILE_RATE, right, 19.5f, ALIGN_RIGHT, h->value, h->ink);
    } else if (t->metric == M_NETWORK && above) {
        char text[sizeof h->arrow + FMT_CAP];
        gfx_number(c, F_TILE_RATE, middle, 8.5f, ALIGN_CENTER, strcat(strcpy(text, h->arrow), h->value), h->ink);
    } else if (t->style == STYLE_NUMBER) {
        gfx_text(c, F_TILE_LABEL, middle, 8, ALIGN_CENTER, t->w, h->label, h->ink2);
        gfx_number(c, F_TILE_NUMBER, middle, 19, ALIGN_CENTER, h->value, h->ink);
    } else if (t->style == STYLE_GRAPH) {
        gfx_text(c, F_TILE_LABEL, left, above ? 8 : 14, ALIGN_LEFT, 0, h->label, h->ink2);
    } else {
        gfx_text(c, F_TILE_LABEL, left, 8.5f, ALIGN_LEFT, 0, h->label, h->ink2);
        if (h->arrow[0]) gfx_number(c, F_TILE_LABEL, right, 8.5f, ALIGN_RIGHT, h->arrow, h->ink2);
        gfx_number(c, h->arrow[0] ? F_TILE_RATE : F_TILE_VALUE, left, 18.5f, ALIGN_LEFT, h->value, h->ink);
    }
}

static float bars_top(const tile_t *t) { return stacked(t->metric, t->style) ? LABEL_TOP : INSET; }

static void draw_bar(const canvas_t *c, const tile_t *t, const picture_t *p, int i) {
    float w = bar_width(t->metric, t->style), x = t->x + t->w - PAD_RIGHT - bars_width(t->metric, t->style) + (float)i * (w + BAR_GAP);
    float y = bars_top(t), h = STRIP_HEIGHT - INSET - y, filled = fmaxf((float)p->level[i], 0) / c->scale;
    gfx_set(c, x, y, w, h - filled, p->track);
    gfx_set(c, x, y + h - filled, w, filled, p->fill);
}

static void draw_tile(const canvas_t *c, const tile_t *t, const face_t *f, const face_t *old) {
    const picture_t *p = &f->picture, *q = &old->picture;
    int ground = p->ground != q->ground, colors = ground || p->fill != q->fill || p->track != q->track;
    if (ground) {
        gfx_clear(c, t->x, 0, t->w, STRIP_HEIGHT);
        gfx_round(c, t->x, 0, t->w, STRIP_HEIGHT, RADIUS, p->ground);
    }
    if (ground || memcmp(&f->header, &old->header, sizeof(header_t))) draw_text(c, t, &f->header, p->ground);
    for (int i = 0; i < p->bars; i++)
        if (colors || p->level[i] != q->level[i]) draw_bar(c, t, p, i);
}

// The highest reading of every bar. Bars begin at fixed times, so only the last one grows, and
// they move on together when the next one begins. Adds to what is in `out`: NaN, or a higher reading.
static void highest(series_t s, double now, float *out) {
    float v[BARS * SECONDS_PER_BAR];
    int64_t end = llround(now);
    int n = (BARS - 1) * SECONDS_PER_BAR + (int)((end - 1) % SECONDS_PER_BAR) + 1;
    history_live(s, now, 1, v, n);
    for (int bar = 0; bar < BARS; bar++) {
        float high = -1;  // nothing is known
        for (int i = bar * SECONDS_PER_BAR; i < MIN(n, (bar + 1) * SECONDS_PER_BAR); i++) high = v[i] > high ? v[i] : high;
        if (high >= 0) out[bar] = fmaxf(out[bar], high);  // a number wins over NaN
    }
}

// Only a reading that is shown as 100% fills a bar, and only nothing at all leaves it empty.
static int8_t pixels(float share, float height) {
    if (isnan(share)) return -1;
    if (share >= 0.995f) return (int8_t)height;
    return (int8_t)fminf(fmaxf(floorf(share * height), share > 0 ? 1 : 0), height - 1);
}

static void describe(const tile_t *t, float scale, const config_t *c, const snapshot_t *s, double now, int look, face_t *out) {
    header_t *h = &out->header;
    picture_t *p = &out->picture;
    const theme_t *k = theme(look);
    attention_t attention = metric_attention(t->metric, s);
    memset(out, 0, sizeof *out);  // compared byte by byte
    h->ink = k->ink;
    h->ink2 = k->ink2;
    strlcpy(h->label, metric_label(t->metric), sizeof h->label);
    if (attention) strlcat(h->label, "!", sizeof h->label);
    metric_value(t->metric, s, c, h->value);
    size_t unit = strcspn(h->value, "%W");
    if (unit >= 3) h->value[unit] = 0;  // "100%": no room, and no doubt
    if (t->metric == M_NETWORK && t->style == STYLE_NUMBER) {
        fmt_rate_short(h->out, s->net_out);
    } else if (t->metric == M_NETWORK) {
        strlcpy(h->arrow, s->net_out > s->net_in ? CH_UP : CH_DOWN, sizeof h->arrow);
        fmt_rate_short(h->value, fmax(s->net_in, s->net_out));
    }
    if (t->style == STYLE_NUMBER) return;

    p->fill = attention ? k->attention[attention] : c->monochrome ? k->ink : k->metric[t->metric];
    p->ground = mix(p->fill, k->shade, 0.3f, 0.5f);
    p->track = mix(p->fill, k->shade, 0.45f, 0.7f);
    p->bars = metric_has_graph(t->metric) ? BARS : 1;
    float height = floorf((STRIP_HEIGHT - INSET - bars_top(t)) * scale), v[BARS];
    if (p->bars == 1) {
        p->level[0] = pixels(metric_fraction(t->metric, s), height);
        return;
    }
    series_t series[2];
    for (int i = 0; i < BARS; i++) v[i] = NAN;
    int count = metric_series(t->metric, series);
    for (int i = 0; i < count; i++) highest(series[i], now, v);  // of both directions: the faster one
    for (int i = 0; i < BARS; i++) p->level[i] = pixels(metric_share(t->metric, v[i]), height);
}

// With no tiles to show there is still something to click.
static int draw_icon(sheet_t *sheet, color_t ink) {
    static const float bar[] = {5, 11, 8};
    faces_t *held = sheet->held;
    if (!held || held[sheet->front][0].header.ink == ink) return 0;
    canvas_t c = sheet_begin(sheet);
    if (!c.px) return 0;
    gfx_clear(&c, 0, 0, (float)c.w / c.scale, STRIP_HEIGHT);
    for (int i = 0; i < 3; i++) gfx_round(&c, 6 + 4.5f * (float)i, 17 - bar[i], 3, bar[i], 1, ink);
    sheet_end(sheet);
    held[sheet->front][0].header.ink = ink;
    return 1;
}

int strip_draw(sheet_t *sheet, const strip_layout_t *l, const config_t *c, const snapshot_t *s, double now, int look) {
    static face_t face[M_COUNT];
    if (!l->tiles) return draw_icon(sheet, theme(look)->ink);
    faces_t *held = sheet->held;
    if (!held) return 0;
    const face_t *front = held[sheet->front];
    face_t *back = held[1 - sheet->front];
    int changed = 0;
    for (int i = 0; i < l->tiles; i++) {
        describe(&l->tile[i], sheet->scale, c, s, now, look, &face[i]);
        changed |= memcmp(&face[i], &front[i], sizeof(face_t)) != 0;
    }
    if (!changed) return 0;
    canvas_t canvas = sheet_begin(sheet);
    if (!canvas.px) return 0;
    for (int i = 0; i < l->tiles; i++) {
        if (memcmp(&face[i], &back[i], sizeof(face_t))) draw_tile(&canvas, &l->tile[i], &face[i], &back[i]);
        back[i] = face[i];
    }
    sheet_end(sheet);
    return 1;
}
