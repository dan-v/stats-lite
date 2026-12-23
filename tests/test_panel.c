#include "demo.h"
#include "history.h"
#include "panel.h"
#include "test.h"

#include <stdlib.h>

static state_t g_state;
static region_t g_region[MAX_REGIONS];
static canvas_t g_canvas;

static int draw(view_t v) {
    g_state.page = v.page;
    return panel_draw(&g_canvas, &v, &g_state, g_region);
}

static int count(int n, region_kind_t kind) {
    int found = 0;
    for (int i = 0; i < n; i++) found += g_region[i].kind == kind;
    return found;
}

static void check_page(view_t v) {
    int n = draw(v);
    CHECK(count(n, R_TILE) == PAGE_COUNT && count(n, R_RANGE) == RANGE_COUNT && count(n, R_CHART) == 1);
    CHECK(count(n, R_SETTINGS) == 1 && count(n, R_ACTIVITY_MONITOR) == 1 && count(n, R_APP) == g_state.apps);
    for (int i = 0; i < n; i++) {
        const region_t *r = &g_region[i];
        CHECK(r->x >= 0 && r->y >= 0 && r->x + r->w <= PANEL_WIDTH && r->y + r->h <= PANEL_HEIGHT && r->w > 10 && r->h > 10);
        CHECK(panel_hit(g_region, n, r->x + r->w / 2, r->y + r->h / 2) == r);  // so no two overlap
        char label[64], value[64];
        panel_describe(r, &v, &g_state, label, value);
        CHECK(label[0]);
        CHECK(value[0] || (r->kind != R_TILE && r->kind != R_APP));
    }
}

static void every_page_in_every_look(void) {
    for (int page = 0; page < PAGE_COUNT; page++) {
        g_state.apps = demo_apps((usage_t)page, g_state.app, APP_ROWS);
        for (int range = 0; range < RANGE_COUNT; range++)
            for (int look = 0; look < 4; look++) check_page((view_t){.page = page, .range = (range_t)range, .look = look, .clock_12h = look & 1});
    }
}

static void pointing_at_anything_works(void) {
    g_state.apps = demo_apps(BY_CPU, g_state.app, APP_ROWS);
    int n = draw((view_t){0});
    region_t before[MAX_REGIONS];
    memcpy(before, g_region, sizeof before);
    for (int i = 0; i < n; i++)
        for (int range = 0; range < RANGE_COUNT; range++) {
            draw((view_t){.range = (range_t)range, .hover = before[i].kind, .hover_index = before[i].index, .hover_x = before[i].w});
            CHECK(!memcmp(&before[i], &g_region[i], sizeof(region_t)));  // nothing moves away under the mouse
        }
    draw((view_t){.hover = R_CHART, .hover_x = -5});
    draw((view_t){.hover = R_CHART, .hover_x = 5000});
    CHECK(!panel_hit(g_region, n, -1, 5) && !panel_hit(g_region, n, 1, 1));
}

static void extreme_machines(void) {
    snapshot_t normal = g_state.snapshot;
    snapshot_t *s = &g_state.snapshot;
    const int cores[] = {1, 8, 32, MAX_CORES};
    for (int i = 0; i < 4; i++) {
        s->cores = cores[i];
        s->clusters = i ? 2 : 1;
        for (int k = 0; k < s->cores; k++) s->core[k] = 1, s->cluster[k] = k >= s->cores / 2 && i;
        check_page((view_t){.page = M_CPU});
    }
    *s = (snapshot_t){0};
    for (int page = 0; page < PAGE_COUNT; page++) check_page((view_t){.page = page});
    *s = normal;
    s->accessories = MAX_ACCESSORIES;
    for (int i = 0; i < MAX_ACCESSORIES; i++) memset(s->accessory[i].name, 'W', sizeof s->accessory[i].name - 1);
    s->fans = 1;
    memset(s->network, 'W', sizeof s->network - 1);
    g_state.apps = APP_ROWS;
    for (int i = 0; i < APP_ROWS; i++) memset(g_state.app[i].name, 'W', APP_NAME - 1), g_state.app[i].value = 1e12f;
    for (int page = 0; page < PAGE_COUNT; page++) check_page((view_t){.page = page});
    *s = normal;
    g_state.apps = 0;
}

static void an_app_that_left_is_described_as_nothing(void) {
    char label[64], value[64];
    view_t v = {0};
    g_state.apps = 1;
    panel_describe(&(region_t){.kind = R_APP, .index = 4}, &v, &g_state, label, value);
    CHECK(!label[0] && !value[0]);
}

static void no_history_yet(void) {
    history_open(NULL);
    g_state.apps = 0;
    for (int page = 0; page < PAGE_COUNT; page++)
        for (int range = 0; range < RANGE_COUNT; range++) check_page((view_t){.page = page, .range = (range_t)range, .hover = R_CHART, .hover_x = 100});
}

int main(void) {
    const float scale = 2;
    int w = (int)(PANEL_WIDTH * scale), h = (int)(PANEL_HEIGHT * scale);
    g_canvas = (canvas_t){calloc((size_t)w * (size_t)h, 4), w, w, h, scale};
    config_default(&g_state.config);
    demo_snapshot(&g_state.snapshot);
    demo_history();
    g_state.now = DEMO_NOW;
    g_state.unix_now = DEMO_UNIX;
    RUN(every_page_in_every_look);
    RUN(pointing_at_anything_works);
    RUN(extreme_machines);
    RUN(an_app_that_left_is_described_as_nothing);
    RUN(no_history_yet);
    free(g_canvas.px);
    return report();
}
