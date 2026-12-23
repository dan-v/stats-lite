#include "strip.h"

#include "format.h"
#include "theme.h"

#include <math.h>
#include <string.h>
#include <sys/param.h>

// A tile, in points from its top left corner:
//
//   CPU  39%    label and number share a baseline
//   ▁▂▅▃▂▁▂▃    the last three minutes of it, one column per two seconds
//
#define BASELINE 9.5f
#define GRAPH_TOP 11.5f
#define GRAPH_HEIGHT 9.0f
#define SECONDS_PER_COLUMN 2
#define LEVEL_STEP 512  // of LEVEL_MAX: a seventh of a pixel on a Retina display
#define MAX_TILE_COLUMNS 256
#define MARGIN 5.0f
#define GAP 10.0f

static float tile_width(metric_t m, style_t style) {
    if (m == M_NETWORK) return style == STYLE_BOTH ? 68 : 38;
    return style == STYLE_BOTH ? 48 : style == STYLE_GRAPH ? 38 : 30;
}

void strip_layout(const config_t *c, const snapshot_t *s, strip_layout_t *out) {
    float x = MARGIN;
    memset(out, 0, sizeof *out);  // layouts are compared as a whole
    for (int i = 0; i < c->tiles; i++) {
        metric_t m = c->tile[i].metric;
        if ((m == M_BATTERY && !s->has_battery) || (m == M_GPU && !s->has_gpu)) continue;
        tile_t t = {m, c->tile[i].style, x, tile_width(m, c->tile[i].style)};
        out->tile[out->tiles++] = t;
        x += t.w + GAP;
    }
    out->width = out->tiles ? x - GAP + MARGIN : 24;
}

int strip_hit(const strip_layout_t *l, float x) {
    for (int i = 0; i < l->tiles; i++)
        if (x < l->tile[i].x + l->tile[i].w + GAP / 2 || i == l->tiles - 1) return (int)l->tile[i].metric;
    return M_CPU;
}

// ---- Tiles ---------------------------------------------------------------------------
typedef struct {
    char label[8], value[FMT_CAP], second[FMT_CAP];
    color_t ink, ink2;
} header_t;

typedef struct {
    color_t line, fill, line2, fill2;
    float gauge;  // rounded to what can be seen; < 0: a graph
    int n;
    level_t first[MAX_TILE_COLUMNS], second[MAX_TILE_COLUMNS];
} picture_t;

typedef struct { header_t header; picture_t picture; } face_t;

static face_t g_shown[2][M_COUNT];  // what each frame of the sheet holds

int strip_reset(sheet_t *sheet, const strip_layout_t *l, float scale) {
    int reallocated = sheet_resize(sheet, l->width, STRIP_HEIGHT, scale, 2);
    for (int i = 0; i < 2 && !reallocated; i++) {
        canvas_t c = sheet_begin(sheet);
        gfx_clear(&c, 0, 0, l->width, STRIP_HEIGHT);
        sheet_end(sheet);
    }
    memset(g_shown, 0, sizeof g_shown);
    return reallocated;
}

static void draw_header(const canvas_t *c, const tile_t *t, const header_t *h) {
    float right = t->x + t->w;
    if (t->metric == M_NETWORK && t->style == STYLE_NUMBER) {  // up above down, like the arrows
        gfx_clear(c, t->x, 0, t->w, STRIP_HEIGHT);
        gfx_number(c, F_TILE_RATE, t->x, 9.5f, ALIGN_LEFT, CH_UP, h->ink2);
        gfx_number(c, F_TILE_RATE, right, 9.5f, ALIGN_RIGHT, h->second, h->ink);
        gfx_number(c, F_TILE_RATE, t->x, 19.5f, ALIGN_LEFT, CH_DOWN, h->ink2);
        gfx_number(c, F_TILE_RATE, right, 19.5f, ALIGN_RIGHT, h->value, h->ink);
    } else if (t->metric == M_NETWORK) {
        char text[2 * FMT_CAP];
        gfx_clear(c, t->x, 0, t->w, GRAPH_TOP);
        strcat(strcpy(text, CH_DOWN), h->value);
        gfx_number(c, F_TILE_RATE, t->x, BASELINE, ALIGN_LEFT, text, h->ink);
        strcat(strcpy(text, CH_UP), h->second);
        if (t->style == STYLE_BOTH) gfx_number(c, F_TILE_RATE, right, BASELINE, ALIGN_RIGHT, text, h->ink2);
    } else if (t->style == STYLE_NUMBER) {
        gfx_clear(c, t->x, 0, t->w, STRIP_HEIGHT);
        gfx_text(c, F_TILE_LABEL, t->x + t->w / 2, 8, ALIGN_CENTER, t->w, h->label, h->ink2);
        gfx_number(c, F_TILE_NUMBER, t->x + t->w / 2, 19, ALIGN_CENTER, h->value, h->ink);
    } else {
        gfx_clear(c, t->x, 0, t->w, GRAPH_TOP);
        gfx_text(c, F_TILE_LABEL, t->x, BASELINE, ALIGN_LEFT, t->w, h->label, h->ink2);
        if (t->style == STYLE_BOTH) gfx_number(c, F_TILE_VALUE, right, BASELINE, ALIGN_RIGHT, h->value, h->ink);
    }
}

static void draw_picture(const canvas_t *c, const tile_t *t, const picture_t *p) {
    gfx_clear(c, t->x, GRAPH_TOP, t->w, STRIP_HEIGHT - GRAPH_TOP);
    if (p->gauge >= 0) {
        float h = 4, y = GRAPH_TOP + 3;
        gfx_round(c, t->x, y, t->w, h, h / 2, p->fill);
        if (p->gauge > 0) gfx_round(c, t->x, y, fmaxf(t->w * p->gauge, h), h, h / 2, p->line);
        return;
    }
    gfx_graph(c, t->x, GRAPH_TOP, t->w, GRAPH_HEIGHT, p->first, 1, p->line, p->fill);
    if (p->line2) gfx_graph(c, t->x, GRAPH_TOP, t->w, GRAPH_HEIGHT, p->second, 1, p->line2, 0);
}

// What nobody can see is no reason to draw.
static void levels(level_t *out, const float *v, int n, float full_scale) {
    gfx_levels(out, v, n, full_scale);
    for (int i = 0; i < n; i++) out[i] = out[i] >= LEVEL_MAX ? out[i] : out[i] & ~(LEVEL_STEP - 1);  // the top and gaps stay
}

static void describe(const tile_t *t, float scale, const config_t *c, const snapshot_t *s, double now, int look, face_t *out) {
    header_t *h = &out->header;
    picture_t *p = &out->picture;
    const theme_t *k = theme(look);
    attention_t attention = metric_attention(t->metric, s);
    memset(h, 0, sizeof *h);  // compared byte by byte
    h->ink = k->ink;
    h->ink2 = k->ink2;
    strlcpy(h->label, metric_label(t->metric), sizeof h->label);
    if (attention) strlcat(h->label, "!", sizeof h->label);
    metric_value(t->metric, s, c, h->value);
    size_t unit = strcspn(h->value, "%W");
    if (unit >= 3) h->value[unit] = 0;  // "100%": no room, and no doubt
    if (t->metric == M_NETWORK) fmt_rate_short(h->second, s->net_out);

    color_t color = attention ? k->attention[attention] : c->monochrome ? k->ink : k->metric[t->metric];
    p->n = MIN(gfx_columns(&(canvas_t){.scale = scale}, t->w), MAX_TILE_COLUMNS);
    p->line = color;
    p->line2 = 0;
    p->gauge = -1;
    if (!metric_has_graph(t->metric)) {
        p->gauge = roundf(metric_fraction(t->metric, s) * (float)p->n) / (float)p->n;
        p->fill = k->track;
        return;
    }
    p->fill = with_alpha(color, (float)k->area / 255);
    series_t series[2];
    float v[2][MAX_TILE_COLUMNS], peak = 0;
    int count = metric_series(t->metric, series);
    for (int i = 0; i < count; i++) {
        history_live(series[i], now, SECONDS_PER_COLUMN, v[i], p->n);
        for (int j = 0; j < p->n; j++) peak = fmaxf(peak, v[i][j]);
    }
    float bottom = metric_floor(t->metric), range = metric_scale(t->metric, peak) - bottom;
    for (int j = 0; bottom != 0 && j < p->n; j++) v[0][j] -= bottom;
    levels(p->first, v[0], p->n, range);
    if (count > 1) {
        levels(p->second, v[1], p->n, range);
        p->line2 = k->ink2;
    }
}

static int same_picture(const picture_t *a, const picture_t *b) {
    size_t n = (size_t)a->n * sizeof(level_t);
    return a->line == b->line && a->fill == b->fill && a->line2 == b->line2 && a->gauge == b->gauge && a->n == b->n &&
           (a->gauge >= 0 || (!memcmp(a->first, b->first, n) && (!a->line2 || !memcmp(a->second, b->second, n))));
}

// With no tiles to show there is still something to click.
static int draw_icon(sheet_t *sheet, color_t ink) {
    static const float bar[] = {5, 11, 8};
    if (g_shown[sheet->front][0].header.ink == ink) return 0;
    canvas_t c = sheet_begin(sheet);
    if (!c.px) return 0;
    gfx_clear(&c, 0, 0, (float)c.w / c.scale, STRIP_HEIGHT);
    for (int i = 0; i < 3; i++) gfx_round(&c, 6 + 4.5f * (float)i, 17 - bar[i], 3, bar[i], 1, ink);
    sheet_end(sheet);
    g_shown[sheet->front][0].header.ink = ink;
    return 1;
}

int strip_draw(sheet_t *sheet, const strip_layout_t *l, const config_t *c, const snapshot_t *s, double now, int look) {
    static face_t face[M_COUNT];
    if (!l->tiles) return draw_icon(sheet, theme(look)->ink);
    const face_t *front = g_shown[sheet->front];
    face_t *back = g_shown[1 - sheet->front];
    int changed = 0;
    for (int i = 0; i < l->tiles; i++) {
        describe(&l->tile[i], sheet->scale, c, s, now, look, &face[i]);
        changed |= memcmp(&face[i].header, &front[i].header, sizeof(header_t)) != 0;
        changed |= l->tile[i].style != STYLE_NUMBER && !same_picture(&face[i].picture, &front[i].picture);
    }
    if (!changed) return 0;
    canvas_t canvas = sheet_begin(sheet);
    if (!canvas.px) return 0;
    for (int i = 0; i < l->tiles; i++) {
        const tile_t *t = &l->tile[i];
        if (memcmp(&face[i].header, &back[i].header, sizeof(header_t))) draw_header(&canvas, t, &face[i].header);
        if (t->style != STYLE_NUMBER && !same_picture(&face[i].picture, &back[i].picture)) draw_picture(&canvas, t, &face[i].picture);
        back[i] = face[i];
    }
    sheet_end(sheet);
    return 1;
}
