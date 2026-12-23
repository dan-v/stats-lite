#include "gfx.h"
#include "test.h"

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
    RUN(text_is_measured_and_cut);
    RUN(measuring_adds_no_masks);
    RUN(sheets_flip);
    return report();
}
