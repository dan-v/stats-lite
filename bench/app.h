// What the app draws after every update, without AppKit and Core Animation.
#pragma once
#include "engine.h"
#include "panel.h"
#include "strip.h"
#include "theme.h"

#include <string.h>

#define FRAMES 3  // take turns, and each catches up on what it lacks, as in PanelWindow.m

static sheet_t g_strip, g_panel;
static strip_layout_t g_layout;
static panel_held_t g_held[FRAMES];
static region_t g_region[MAX_REGIONS];

static void draw_strip(const state_t *s) {
    if (!g_strip.surface) {
        strip_layout(&s->config, &s->snapshot, &g_layout);
        strip_reset(&g_strip, &g_layout, 2);
    }
    strip_draw(&g_strip, &g_layout, &s->config, &s->snapshot, s->now, LOOK_DARK);
}

static void draw_panel(const state_t *s, int whole) {  // or only what changed
    const view_t v = {.page = s->page, .look = LOOK_DARK};
    if (sheet_resize(&g_panel, PANEL_WIDTH, PANEL_HEIGHT, 2, FRAMES) || whole) memset(g_held, 0, sizeof g_held);
    canvas_t c = sheet_begin(&g_panel);
    if (!c.px) return;
    canvas_t shown = sheet_shown(&g_panel, &c);
    if (whole) panel_draw(&c, &v, s, g_region, NULL, NULL, NULL);
    else panel_draw(&c, &v, s, g_region, &g_held[(g_panel.front + 1) % FRAMES], &shown, &g_held[g_panel.front]);
    sheet_end(&g_panel);
}

static inline void draw_app(unsigned sources) {  // for engine_events_t
    (void)sources;
    const state_t *s = engine_lock();
    draw_strip(s);
    if (s->page >= 0) draw_panel(s, 0);
    else sheet_free(&g_panel);
    engine_unlock();
}
