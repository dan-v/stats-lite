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

static uint32_t corner(const sheet_t *s, const strip_layout_t *l) {  // where the first tile's graph reaches 100% now
    IOSurfaceLock(s->surface, kIOSurfaceLockReadOnly, NULL);
    size_t x = (size_t)(sheet_front(s).origin.x * (double)IOSurfaceGetWidth(s->surface) + 0.5) + (size_t)((l->tile[0].x + l->tile[0].w) * s->scale) - 1;
    uint32_t px = ((const uint32_t *)IOSurfaceGetBaseAddress(s->surface))[(size_t)(11.5f * s->scale) * IOSurfaceGetBytesPerRow(s->surface) / 4 + x];
    IOSurfaceUnlock(s->surface, kIOSurfaceLockReadOnly, NULL);
    return px;
}

// Changes far below a pixel do not count; the top of a graph and its gaps do.
static void what_nobody_can_see_is_not_drawn(void) {
    sheet_t s = {0};
    strip_layout_t l = layout("memory:graph");
    double now = DEMO_NOW;
    history_open(NULL);
    history_add(H_MEMORY, now, DEMO_UNIX, 400, 0.6f);
    strip_reset(&s, &l, 2);
    CHECK(draw(&s, &l, now));
    for (int i = 0; i < 10; i++) {
        history_add(H_MEMORY, now += 2, DEMO_UNIX, 2, 0.6f + 0.0004f * (float)(i % 3));
        CHECK(!draw(&s, &l, now));
    }
    history_add(H_MEMORY, now += 2, DEMO_UNIX, 2, 0.62f);
    CHECK(draw(&s, &l, now));

    history_open(NULL);
    history_add(H_MEMORY, now, DEMO_UNIX, 400, 1);
    CHECK(draw(&s, &l, now));
    uint32_t top = corner(&s, &l);
    CHECK(top >> 24 > 250);
    history_open(NULL);
    history_add(H_MEMORY, now, DEMO_UNIX, 400, 0.99f);
    CHECK(draw(&s, &l, now));
    CHECK(corner(&s, &l) != top);
    CHECK(draw(&s, &l, now + 20));  // nothing for so long
    CHECK(corner(&s, &l) == 0);
    sheet_free(&s);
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
    RUN(updates_add_up_to_the_whole_picture);
    RUN(what_nobody_can_see_is_not_drawn);
    RUN(full_is_shown_without_a_unit);
    RUN(an_icon_when_there_are_no_tiles);
    return report();
}
