#include "gfx.h"
#include "test.h"

#include <sys/param.h>

#define W 200
#define H 60
#define GUARD 0x12345678u
static uint32_t g_px[(H + 2) * (W + 8)];  // with a margin that nothing may touch
static canvas_t g_canvas = {g_px + (W + 8) + 4, W + 8, W, H, 2};

static uint32_t at(int x, int y) { return g_canvas.px[y * g_canvas.stride + x]; }

static void blank(void) {
    for (size_t i = 0; i < sizeof g_px / 4; i++) g_px[i] = GUARD;
    gfx_clear(&g_canvas, 0, 0, W / 2, H / 2);
}

static void margin_is_untouched(void) {
    int bad = 0;
    for (int y = -1; y <= H; y++)
        for (int x = -4; x < W + 4; x++)
            if (x < 0 || x >= W || y < 0 || y >= H) bad += at(x, y) != GUARD;
    CHECK(!bad);
}

static void fills_and_blends(void) {
    blank();
    gfx_fill(&g_canvas, 1, 1, 10, 5, 0xff336699);
    CHECK(at(2, 2) == 0xff336699 && at(21, 11) == 0xff336699 && at(22, 11) == 0 && at(1, 2) == 0);
    gfx_fill(&g_canvas, 1, 1, 10, 5, 0x80ffffff);
    CHECK(at(2, 2) >> 24 == 0xff);
    CHECK_NEAR(at(2, 2) >> 16 & 255, 0x33 * 127 / 255.0 + 128, 1);
    gfx_fill(&g_canvas, 50, 20, 10, 5, 0x80ff0000);
    CHECK(at(100, 40) == 0x80800000);  // premultiplied
    margin_is_untouched();
}

static void shapes_stay_inside(void) {
    blank();
    for (float x = -20; x < 120; x += 7.3f)
        for (float y = -20; y < 50; y += 6.1f) {
            gfx_fill(&g_canvas, x, y, 33.3f, 17.7f, 0x40ff00ff);
            gfx_round(&g_canvas, x, y, 33.3f, 17.7f, 6, 0x4000ff00);
            gfx_round_corners(&g_canvas, x, y, 33.3f, 17.7f, 6);
            gfx_text(&g_canvas, F_BODY, x, y, ALIGN_LEFT, 0, "Übersicht", 0xffffffff);
            gfx_number(&g_canvas, F_HERO, x, y, ALIGN_RIGHT, "39.5" CH_DEGREE, 0xff000000);
        }
    margin_is_untouched();
}

static void rounding(void) {
    blank();
    gfx_round(&g_canvas, 10, 5, 20, 10, 4, 0xffffffff);
    CHECK(at(20, 10) >> 24 < 60 && at(40, 20) == 0xffffffff && at(20, 20) == 0xffffffff);
    CHECK(at(20, 10) == at(59, 29) && at(22, 11) == at(57, 11));  // the same in every corner
    gfx_fill(&g_canvas, 50, 5, 20, 10, 0xffffffff);
    gfx_round_corners(&g_canvas, 50, 5, 20, 10, 4);
    CHECK(at(100, 10) >> 24 < 60 && at(120, 20) == 0xffffffff);
}

static void rings(void) {
    blank();
    gfx_ring(&g_canvas, 10, 5, 20, 10, 4, 1, 0xffffffff);
    CHECK(at(40, 10) == 0xffffffff && at(40, 11) == 0xffffffff && at(40, 12) == 0);  // two pixels, and nothing inside
    CHECK(at(20, 20) == 0xffffffff && at(21, 20) == 0xffffffff && at(22, 20) == 0);
    CHECK(at(20, 10) >> 24 < 60 && at(20, 10) == at(59, 29) && at(22, 11) == at(57, 11));
    for (float x = -20; x < 120; x += 7.3f)
        for (float y = -20; y < 50; y += 6.1f) gfx_ring(&g_canvas, x, y, 33.3f, 17.7f, 6, 2, 0x4000ff00);
    margin_is_untouched();
    uint64_t print[3] = {0};
    for (int i = 0; i < 3; i++) {  // takes part in fingerprints, as does clearing
        canvas_t blind = g_canvas;
        blind.print = &print[i];
        gfx_ring(&blind, 10, 5, 20, 10, 4, 1 + (float)(i % 2), 0xffffffff);
        if (i < 2) gfx_clear(&blind, 10, 5, 20, 10);
    }
    CHECK(print[0] != print[1] && print[0] != print[2]);
    CHECK(at(0, 0) == at(0, 1));
}

static void levels(void) {
    const float v[] = {0, 0.5f, 1, 2, -1, NAN};
    level_t out[6];
    gfx_levels(out, v, 6, 1);
    CHECK(out[0] == 0 && out[1] == LEVEL_MAX / 2 && out[2] == LEVEL_MAX && out[3] == LEVEL_MAX && out[4] == 0 && out[5] == LEVEL_NONE);
    gfx_levels(out, v, 6, 0);
    CHECK(out[2] == 0);
}

static void graphs(void) {
    level_t v[W];
    for (int i = 0; i < W; i++) v[i] = i < 100 ? LEVEL_MAX / 2 : i < 150 ? LEVEL_NONE : LEVEL_MAX;
    blank();
    CHECK(gfx_columns(&g_canvas, W / 2) == W);
    gfx_graph(&g_canvas, 0, 0, W / 2, H / 2, v, 1, 0xffffffff, 0xff0000ff);
    CHECK(at(50, H - 1) == 0xff0000ff && at(50, 5) == 0);          // area below, nothing above
    CHECK(at(50, H / 2 - 1) >> 16 & 255 && at(120, H - 1) == 0);  // the line in the middle, and the gap
    CHECK(at(180, 0) >> 24 > 250);                                // full scale touches the top
    margin_is_untouched();
    for (int h = 1; h <= H / 2; h++) gfx_graph(&g_canvas, 0, 0, W / 2, (float)h, v, 1.5f, 0x80ffffff, 0x40ffffff);
    margin_is_untouched();
}

// ---- The same shapes, one pixel after the other ------------------------------------------
// Slow and simple, to compare with: no blocks of 16, no spans, no whole numbers.
static float g_want[H][W][4];

static void over_simply(int x, int y, color_t a, float share_a, color_t b, float share_b) {
    float s[4], alpha_a = (float)(a >> 24) / 255 * share_a, alpha_b = (float)(b >> 24) / 255 * share_b;
    for (int k = 0; k < 4; k++) s[k] = k == 3 ? alpha_a + alpha_b : (float)(a >> 8 * k & 255) / 255 * alpha_a + (float)(b >> 8 * k & 255) / 255 * alpha_b;
    for (int k = 0; k < 4; k++) g_want[y][x][k] = s[k] + g_want[y][x][k] * (1 - s[3]);
}

static float between(float v, float low, float high) { return fminf(fmaxf(v, low), high); }

typedef struct { int x, y, w, h; float r; } round_t;  // in pixels

static float inside(round_t s, int px, int py) {
    float x = (float)px + 0.5f - (float)s.x, y = (float)py + 0.5f - (float)s.y, w = (float)s.w, h = (float)s.h, r = fmaxf(s.r, 0.5f);
    if (x < 0 || y < 0 || x > w || y > h) return 0;
    float dx = fmaxf(r - x, x - (w - r)), dy = fmaxf(r - y, y - (h - r));
    return dx <= 0 || dy <= 0 ? 1 : between(r + 0.5f - hypotf(dx, dy), 0, 1);
}

static void ground(void) {  // something to draw over, and something blank
    blank();
    gfx_fill(&g_canvas, 20, 0, 30, H / 2, 0xff336699);
    memset(g_want, 0, sizeof g_want);
    for (int y = 0; y < H; y++)
        for (int x = 40; x < 100; x++) over_simply(x, y, 0xff336699, 1, 0, 0);
}

static int differ(void) {  // pixels off by more than rounding
    int n = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            for (int k = 0; k < 4; k++)
                if (fabsf((float)(at(x, y) >> 8 * k & 255) - g_want[y][x][k] * 255) > 2) { n++; break; }
    return n;
}

static void shapes_are_what_they_should_be(void) {
    enum { FILL, SET, CARD, ROUND, RING, CORNERS, SHAPES };
    for (int shape = 0; shape < SHAPES; shape++)
        for (int w = 1; w <= W; w += w < 70 ? 1 : 13) {
            round_t s = {w * 3 % (w < 150 ? 50 : 1), w % 7, w, 20 + w % 13, shape < CARD ? 0 : (float)(w % 4) * 4 + 1};
            if (shape >= CARD) s.r = fminf(s.r, fminf((float)s.w, (float)s.h) / 2);
            const color_t color = shape == SET || shape == CARD ? 0xffe0a010 : w % 3 ? 0x90e0a010 : 0xffffffff;
            const float x = (float)s.x / 2, y = (float)s.y / 2, width = (float)s.w / 2, height = (float)s.h / 2, r = s.r / 2;
            if (shape == RING && w <= 6) continue;
            ground();
            switch (shape) {
            case FILL: gfx_fill(&g_canvas, x, y, width, height, color); break;
            case SET: gfx_set(&g_canvas, x, y, width, height, color); break;
            case CARD: gfx_card(&g_canvas, x, y, width, height, r, color); break;
            case ROUND: gfx_round(&g_canvas, x, y, width, height, r, color); break;
            case RING: gfx_ring(&g_canvas, x, y, width, height, r, 1.5f, color); break;
            case CORNERS: gfx_round_corners(&g_canvas, x, y, width, height, r); break;
            }
            for (int py = s.y; py < s.y + s.h; py++)
                for (int px = s.x; px < s.x + s.w; px++) {
                    float share = shape < CARD ? 1 : inside(s, px, py);
                    if (shape == RING) share -= inside((round_t){s.x + 3, s.y + 3, s.w - 6, s.h - 6, s.r - 3}, px, py);
                    if (shape != CORNERS) over_simply(px, py, color, fmaxf(share, 0), 0, 0);
                    else for (int k = 0; k < 4; k++) g_want[py][px][k] *= share;
                }
            int off = differ();
            CHECK(!off);
            if (off) printf("  shape %d, %d pixels wide: %d differ\n", shape, w, off);
        }
    margin_is_untouched();
}

static void graphs_are_what_they_should_be(void) {
    const color_t line = 0xc0e0a010, area = 0x4020c0ff;
    for (int n = 1; n <= W; n += n < 40 ? 1 : 23)
        for (int style = 0; style < 2; style++) {  // steep, with gaps; and flat, where whole blocks are the same
            level_t v[W];
            float mid[W], stroke = 3;
            for (int i = 0; i < n; i++) {
                v[i] = style ? (level_t)(LEVEL_MAX / 4 + i / 40 * 9000) : i % 23 == 7 ? LEVEL_NONE : (level_t)((unsigned)i * 7919 % 97 * (LEVEL_MAX / 97));
                mid[i] = v[i] == LEVEL_NONE ? NAN : (float)v[i] / LEVEL_MAX * (H - stroke);
            }
            ground();
            gfx_graph(&g_canvas, 0, 0, (float)n / 2, H / 2, v, stroke / 2, line, area);
            for (int i = 0; i < n; i++) {
                if (isnan(mid[i])) continue;
                float a = i && !isnan(mid[i - 1]) ? (mid[i - 1] + mid[i]) / 2 : mid[i], b = i < n - 1 && !isnan(mid[i + 1]) ? (mid[i + 1] + mid[i]) / 2 : mid[i];
                float low = fminf(fminf(a, b), mid[i]), high = fmaxf(fmaxf(a, b), mid[i]) + stroke;
                for (int y = 0; y < H; y++) {
                    float from = (float)(H - 1 - y), below = between(low - from, 0, 1);
                    over_simply(i, y, line, between(high - from, 0, 1) - below, area, below);
                }
            }
            CHECK(!differ());
        }
    margin_is_untouched();
}

static void text_is_measured_and_cut(void) {
    float whole = gfx_text_width(F_BODY, 2, "A rather long name of an app"), max = whole / 2;
    blank();
    float drawn = gfx_text(&g_canvas, F_BODY, 2, 20, ALIGN_LEFT, max, "A rather long name of an app", 0xffffffff);
    CHECK(drawn > max / 2 && drawn <= max + 0.5f);
    CHECK_NEAR(gfx_number_width(F_BODY, 2, "111"), gfx_number_width(F_BODY, 2, "888"), 0.01);
    CHECK(gfx_text_width(F_BODY, 2, "\xff\xfe broken") > 0);  // not UTF-8
    CHECK(gfx_text_width(F_BODY, 2, "") == 0);
    for (int i = 0; i < 2000; i++) {  // far more lines than the cache holds
        char name[32];
        snprintf(name, sizeof name, "Name %d", i);
        gfx_text(&g_canvas, F_BODY, 2, 20, ALIGN_LEFT, 0, name, 0xffffffff);
    }
    CHECK(gfx_cache_bytes() < 1 << 20);
    gfx_drop_caches();
    CHECK(gfx_cache_bytes() == 0);
}

static void ink(int *left, int *right, int *top, int *bottom) {
    *left = W, *right = 0, *top = H, *bottom = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (at(x, y) >> 24 > 64) *left = MIN(*left, x), *right = MAX(*right, x + 1), *top = MIN(*top, y), *bottom = MAX(*bottom, y + 1);
}

static void text_stands_where_it_should(void) {
    static const float before[] = {[ALIGN_LEFT] = 0, [ALIGN_CENTER] = 0.5f, [ALIGN_RIGHT] = 1};  // how much of it is left of x
    for (int a = ALIGN_LEFT; a <= ALIGN_RIGHT; a++)
        for (int number = 0; number < 2; number++) {
            int left, right, top, bottom;
            blank();
            float w = number ? gfx_number_width(F_BODY, 2, "888") : gfx_text_width(F_BODY, 2, "HHH");
            if (number) gfx_number(&g_canvas, F_BODY, 50, 20, (align_t)a, "888", 0xffffffff);
            else gfx_text(&g_canvas, F_BODY, 50, 20, (align_t)a, 0, "HHH", 0xffffffff);
            ink(&left, &right, &top, &bottom);
            CHECK_NEAR(left, 100 - before[a] * w * 2, 3.5);
            CHECK_NEAR(right - left, w * 2, 6);
            CHECK_NEAR(bottom, 40, 1.5);  // on the base line
            CHECK(bottom - top > 8 && bottom - top < 26);
        }
}

static void a_line_is_not_mistaken_for_another(void) {
    static uint32_t first[8][sizeof g_px / 4];
    static const struct { font_t font; float max; const char *s; } line[8] = {
        {F_BODY, 0, "Safari and more"}, {F_BODY, 0, "Safari und mehr"}, {F_CAPTION, 0, "Safari and more"}, {F_BODY, 40, "Safari and more"},
        {F_BODY, 60, "Safari and more"}, {F_BODY, 0, ""}, {F_BODY, 0, "S"}, {F_HERO, 0, "S"},
    };
    gfx_drop_caches();
    for (int again = 0; again < 3; again++)
        for (int i = 0; i < 8; i++) {
            blank();
            gfx_text(&g_canvas, line[i].font, 2, 24, ALIGN_LEFT, line[i].max, line[i].s, 0xffffffff);
            if (!again) memcpy(first[i], g_px, sizeof g_px);
            CHECK(!memcmp(first[i], g_px, sizeof g_px));
            for (int j = 0; j < i && !again; j++) CHECK(memcmp(first[i], first[j], sizeof g_px) != 0);
        }
}

static void measuring_adds_no_masks(void) {  // whichever ink the text has
    static const color_t ink[] = {0xff000000, 0xffffffff};
    for (int i = 0; i < 2; i++) {
        gfx_drop_caches();
        gfx_number(&g_canvas, F_BODY, 2, 20, ALIGN_LEFT, "42%", ink[i]);
        gfx_text(&g_canvas, F_BODY, 2, 20, ALIGN_LEFT, 0, "now", ink[i]);
        size_t bytes = gfx_cache_bytes();
        CHECK(gfx_number_width(F_BODY, 2, "42%") > 0 && gfx_text_width(F_BODY, 2, "now") > 0);
        CHECK(gfx_cache_bytes() == bytes);
    }
    gfx_drop_caches();
}

static void sheets_flip(void) {
    sheet_t s = {0};
    CHECK(!sheet_begin(&s).px);
    CHECK(sheet_resize(&s, 50, 22, 2, 2) == 1 && sheet_resize(&s, 50, 22, 2, 2) == 0);
    double first = sheet_front(&s).origin.x;
    canvas_t c = sheet_begin(&s);
    CHECK(c.w == 100 && c.h == 44);
    gfx_fill(&c, 0, 0, 50, 22, 0xffffffff);
    sheet_end(&s);
    CHECK(sheet_front(&s).origin.x != first);
    c = sheet_begin(&s);
    CHECK(c.px[0] == 0);  // the other frame
    sheet_end(&s);
    CHECK(sheet_front(&s).origin.x == first);
    CHECK(sheet_resize(&s, 50, 22, 1, 2) == 1);
    sheet_free(&s);
}

int main(void) {
    RUN(fills_and_blends);
    RUN(shapes_stay_inside);
    RUN(rounding);
    RUN(rings);
    RUN(levels);
    RUN(graphs);
    RUN(shapes_are_what_they_should_be);
    RUN(graphs_are_what_they_should_be);
    RUN(text_is_measured_and_cut);
    RUN(text_stands_where_it_should);
    RUN(a_line_is_not_mistaken_for_another);
    RUN(measuring_adds_no_masks);
    RUN(sheets_flip);
    return report();
}
