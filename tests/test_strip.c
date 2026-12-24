#include "demo.h"
#include "history.h"
#include "strip.h"
#include "test.h"
#include "theme.h"

#include <stdlib.h>

static const char kAll[] = "cpu:both,gpu:graph,memory:number,network:both,disk:both,power:graph,temperature:number,battery:both";
static config_t g_config;
static snapshot_t g_mac;

static strip_layout_t layout(const char *tiles) {
    strip_layout_t l;
    config_parse_tiles(&g_config, tiles);
    strip_layout(&g_config, &g_mac, &l);
    return l;
}

static void tiles_stand_side_by_side(void) {
    strip_layout_t l = layout(kAll);
    CHECK(l.tiles == 8);
    for (int i = 0; i < l.tiles; i++) {
        CHECK(l.tile[i].w > 0 && l.tile[i].metric == (metric_t)i);
        CHECK(l.tile[i].x >= (i ? l.tile[i - 1].x + l.tile[i - 1].w : 0));
        CHECK(strip_hit(&l, l.tile[i].x + 1) == i && strip_hit(&l, l.tile[i].x + l.tile[i].w - 1) == i);
    }
    CHECK(l.width >= l.tile[7].x + l.tile[7].w);
    CHECK(strip_hit(&l, -50) == M_CPU && strip_hit(&l, 5000) == M_BATTERY);
}

// The item is laid out again when this differs, which costs ten times an update.
static void equal_layouts_have_equal_bytes(void) {
    strip_layout_t a, b;
    config_parse_tiles(&g_config, "cpu:both,memory:number");
    memset(&a, 0x55, sizeof a);
    memset(&b, 0xaa, sizeof b);
    strip_layout(&g_config, &g_mac, &a);
    strip_layout(&g_config, &g_mac, &b);
    CHECK(!memcmp(&a, &b, sizeof a));
}

static void missing_hardware_has_no_tile(void) {
    g_mac.has_battery = g_mac.has_gpu = 0;
    CHECK(layout(kAll).tiles == 6);
    CHECK(layout("battery:both").tiles == 0);
    g_mac.has_battery = g_mac.has_gpu = 1;
}

static int draw(sheet_t *s, const strip_layout_t *l, double now) { return strip_draw(s, l, &g_config, &g_mac, now, 1); }

static void only_changes_are_drawn(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("cpu:number,memory:number,disk:both");
    CHECK(strip_reset(&s, &l, 2));
    CHECK(draw(&s, &l, DEMO_NOW));
    CHECK(!draw(&s, &l, DEMO_NOW + 2));
    g_mac.cpu += 0.001f;  // still the same number
    CHECK(!draw(&s, &l, DEMO_NOW + 4));
    g_mac.cpu += 0.1f;
    CHECK(draw(&s, &l, DEMO_NOW + 6));
    CHECK(!draw(&s, &l, DEMO_NOW + 8));
    CHECK(!strip_reset(&s, &l, 2));  // same size: cleared, not replaced
    CHECK(draw(&s, &l, DEMO_NOW + 10));
    sheet_free(&s);
}

static uint64_t picture(const sheet_t *s) {  // a hash of the front frame
    uint64_t h = 1;
    IOSurfaceLock(s->surface, kIOSurfaceLockReadOnly, NULL);
    size_t row = IOSurfaceGetBytesPerRow(s->surface) / 4, x = (size_t)(sheet_front(s).origin.x * (double)IOSurfaceGetWidth(s->surface) + 0.5);
    const uint32_t *px = (const uint32_t *)IOSurfaceGetBaseAddress(s->surface) + x;
    for (int y = 0; y < s->h; y++)
        for (int i = 0; i < s->w; i++) h = h * 31 + px[(size_t)y * row + (size_t)i];
    IOSurfaceUnlock(s->surface, kIOSurfaceLockReadOnly, NULL);
    return h;
}

// Of the first tile's bar that is `back` from the newest: how many rows are filled.
static int filled(const sheet_t *s, const strip_layout_t *l, int back, color_t color) {
    int rows = 0;
    IOSurfaceLock(s->surface, kIOSurfaceLockReadOnly, NULL);
    size_t row = IOSurfaceGetBytesPerRow(s->surface) / 4;
    size_t x = (size_t)(sheet_front(s).origin.x * (double)IOSurfaceGetWidth(s->surface) + 0.5) + (size_t)((l->tile[0].x + l->tile[0].w - 4 - 3 * (float)back) * s->scale);
    const uint32_t *px = (const uint32_t *)IOSurfaceGetBaseAddress(s->surface) + x;
    for (int y = 0; y < s->h; y++) rows += px[(size_t)y * row] == color;
    IOSurfaceUnlock(s->surface, kIOSurfaceLockReadOnly, NULL);
    return rows;
}

// Changes below a pixel do not count. Full is full, and almost full is not.
static void what_nobody_can_see_is_not_drawn(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("memory:graph");
    color_t color = theme(1)->metric[M_MEMORY];
    double now = 24 * 1000;  // a bar has just ended
    g_mac.mem_pressure = 1;
    history_open(NULL);
    history_add(H_MEMORY, now, DEMO_UNIX, 400, 0.6f);
    strip_reset(&s, &l, 2);
    CHECK(draw(&s, &l, now));
    for (int i = 0; i < 12; i++) {
        history_add(H_MEMORY, now += 2, DEMO_UNIX, 2, 0.6f + 0.0004f * (float)(i % 3));
        CHECK(!draw(&s, &l, now));
    }
    history_add(H_MEMORY, now += 2, DEMO_UNIX, 2, 0.7f);
    CHECK(draw(&s, &l, now));
    int most = 0;
    for (int i = 0; i < 4; i++) {
        static const float v[] = {1, 0.99f, 0.001f, 0};
        history_open(NULL);
        history_add(H_MEMORY, now, DEMO_UNIX, 400, v[i]);
        CHECK(draw(&s, &l, now));
        int rows = filled(&s, &l, 0, color);
        if (!i) most = rows;
        CHECK(rows == (i == 0 ? 19 : i == 1 ? most - 1 : i == 2 ? 1 : 0));
    }
    sheet_free(&s);
}

// A bar shows the highest reading of its 24 seconds, however short, and only the last one still grows.
static void bars_belong_to_fixed_times(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("cpu:graph");
    color_t color = theme(1)->metric[M_CPU];
    double now = 24 * 1000;
    history_open(NULL);
    history_add(H_CPU, now, DEMO_UNIX, 400, 0.1f);
    history_add(H_CPU, now + 1, DEMO_UNIX, 1, 1);  // the first second of a new bar
    history_add(H_CPU, now + 24, DEMO_UNIX, 23, 0.1f);
    strip_reset(&s, &l, 2);
    for (int i = 1; i <= 24 * 9; i++) {
        if (i > 24) history_add(H_CPU, now + i, DEMO_UNIX + i, 1, 0.1f);
        int moved = draw(&s, &l, now + i), at = (i - 1) / 24;
        CHECK(moved == (i == 1 || (i % 24 == 1 && i > 1)));
        for (int back = 0; back < 8; back++) CHECK(filled(&s, &l, back, color) == (back == at ? 19 : 1));
    }
    CHECK(draw(&s, &l, now + 24 * 20));  // nothing for so long
    for (int back = 0; back < 8; back++) CHECK(filled(&s, &l, back, color) == 0);
    sheet_free(&s);
}

// One row of bars for both directions of the network: whichever was faster at the time.
static void network_bars_show_the_faster_direction(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("network:both");
    color_t color = theme(1)->metric[M_NETWORK];
    double now = 24 * 1000;
    int rows[2];
    for (int i = 0; i < 2; i++) {
        history_open(NULL);
        history_add(i ? H_NET_OUT : H_NET_IN, now, DEMO_UNIX, 24, 1e6f);
        history_add(i ? H_NET_IN : H_NET_OUT, now, DEMO_UNIX, 24, 1e4f);
        strip_reset(&s, &l, 2);
        draw(&s, &l, now);
        rows[i] = filled(&s, &l, 0, color);
    }
    CHECK(rows[0] == 16 && rows[1] == rows[0]);  // 1 MB/s is half way up
    sheet_free(&s);
}

static void nothing_of_the_old_tiles_is_left(void) {
    sheet_t a = {0}, b = {0};
    strip_layout_t before = layout("cpu:both,network:both"), after = layout("network:both,cpu:both");
    CHECK(before.width == after.width);
    strip_reset(&b, &after, 2);
    draw(&b, &after, DEMO_NOW);
    config_parse_tiles(&g_config, "cpu:both,network:both");
    strip_reset(&a, &before, 2);
    for (int i = 0; i < 2; i++) g_mac.cpu += 0.1f, draw(&a, &before, DEMO_NOW);  // both frames
    g_mac.cpu -= 0.2f;
    after = layout("network:both,cpu:both");
    CHECK(!strip_reset(&a, &after, 2));
    draw(&a, &after, DEMO_NOW);
    CHECK(picture(&a) == picture(&b));
    sheet_free(&a);
    sheet_free(&b);
}

// Each frame is only brought up to date where it differs, so drawing many updates must end
// at the same picture as drawing the last one from scratch.
static void updates_add_up_to_the_whole_picture(void) {
    sheet_t a = {0}, b = {0};
    strip_layout_t l = layout(kAll);
    strip_reset(&a, &l, 2);
    double now = DEMO_NOW;
    for (int i = 0; i < 25; i++, now += 2) {
        g_mac.cpu = (float)(i % 5) / 5, g_mac.net_in = i * 77e3, g_mac.battery = 1 - (float)(i / 6) / 5, g_mac.mem_pressure = i % 7 == 3 ? 2 : 1;
        g_mac.battery = i % 2 ? 0.05f : 0.5f;
        history_add(H_CPU, now, DEMO_UNIX + i * 2, 2, g_mac.cpu);
        draw(&a, &l, now);
    }
    strip_reset(&b, &l, 2);
    draw(&b, &l, now - 2);
    CHECK(picture(&a) == picture(&b));
    sheet_free(&a);
    sheet_free(&b);
}

// Every display has a sheet of its own, for its scale and its look. Two of these are alike.
static void displays_do_not_mix_up_their_tiles(void) {
    static const struct { float scale; int look; } display[] = {{2, 1}, {2, 1}, {1, 0}};
    sheet_t s[3] = {{0}}, fresh = {0};
    strip_layout_t l = layout(kAll);
    double now = DEMO_NOW;
    for (int d = 0; d < 3; d++) strip_reset(&s[d], &l, display[d].scale);
    for (int i = 0; i < 9; i++, now += 2) {
        g_mac.cpu = (float)(i % 4) / 4;
        for (int d = 0; d < 3; d++) strip_draw(&s[d], &l, &g_config, &g_mac, now, display[d].look);
    }
    for (int d = 0; d < 3; d++) {
        strip_reset(&fresh, &l, display[d].scale);
        strip_draw(&fresh, &l, &g_config, &g_mac, now - 2, display[d].look);
        CHECK(picture(&s[d]) == picture(&fresh));
        sheet_free(&s[d]);
    }
    sheet_free(&fresh);
}

// A tile is as wide as "39%": at three digits the unit goes.
static void full_is_shown_without_a_unit(void) {
    snapshot_t normal = g_mac;
    sheet_t s = {0};
    strip_layout_t l = layout("cpu:number");
    strip_reset(&s, &l, 2);
    g_mac.cpu = 1;
    draw(&s, &l, DEMO_NOW);
    canvas_t c = {calloc((size_t)(s.w * s.h), 4), s.w, s.w, s.h, 2};
    gfx_text(&c, F_TILE_LABEL, l.tile[0].x + l.tile[0].w / 2, 8, ALIGN_CENTER, l.tile[0].w, "CPU", theme(1)->ink2);
    gfx_number(&c, F_TILE_NUMBER, l.tile[0].x + l.tile[0].w / 2, 19, ALIGN_CENTER, "100", theme(1)->ink);
    uint64_t want = 1;
    for (int i = 0; i < s.w * s.h; i++) want = want * 31 + c.px[i];
    CHECK(picture(&s) == want);
    free(c.px);
    sheet_free(&s);
    g_mac = normal;
}

static void an_icon_when_there_are_no_tiles(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("none");
    CHECK(l.tiles == 0 && l.width > 10);
    strip_reset(&s, &l, 2);
    uint64_t empty = picture(&s);
    CHECK(draw(&s, &l, DEMO_NOW));
    CHECK(picture(&s) != empty);
    CHECK(!draw(&s, &l, DEMO_NOW));
    CHECK(strip_draw(&s, &l, &g_config, &g_mac, DEMO_NOW, 0));  // light now
    CHECK(strip_draw(&s, &l, &g_config, &g_mac, DEMO_NOW, 1));
    uint64_t again = picture(&s);
    strip_reset(&s, &l, 2);
    draw(&s, &l, DEMO_NOW);
    CHECK(picture(&s) == again);  // and nothing of the dark one below it
    sheet_free(&s);
}

int main(void) {
    config_default(&g_config);
    demo_snapshot(&g_mac);
    demo_history();
    RUN(tiles_stand_side_by_side);
    RUN(equal_layouts_have_equal_bytes);
    RUN(missing_hardware_has_no_tile);
    RUN(only_changes_are_drawn);
    RUN(nothing_of_the_old_tiles_is_left);
    RUN(updates_add_up_to_the_whole_picture);
    RUN(what_nobody_can_see_is_not_drawn);
    RUN(bars_belong_to_fixed_times);
    RUN(network_bars_show_the_faster_direction);
    RUN(displays_do_not_mix_up_their_tiles);
    RUN(full_is_shown_without_a_unit);
    RUN(an_icon_when_there_are_no_tiles);
    return report();
}
