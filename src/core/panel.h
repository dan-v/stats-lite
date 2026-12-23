// panel: the window that opens from the menu bar. Six tiles at the top choose what the rest
// is about: a number, its history right below, facts, and the apps behind it. Everything is
// drawn from scratch whenever something changes; the regions drawn are also what the mouse,
// the keyboard and accessibility work with.
#pragma once
#include "engine.h"
#include "gfx.h"

#define PANEL_WIDTH 324.0f
#define PANEL_HEIGHT 570.0f

typedef enum { RANGE_LIVE, RANGE_HOUR, RANGE_DAY, RANGE_WEEK, RANGE_COUNT } range_t;

typedef enum { R_NONE, R_TILE, R_RANGE, R_CHART, R_APP, R_ACTIVITY_MONITOR, R_SETTINGS } region_kind_t;
typedef struct { region_kind_t kind; int index; float x, y, w, h; } region_t;
#define MAX_REGIONS 24

typedef struct {
    int page;
    range_t range;
    region_kind_t hover;   // what is under the mouse, or has the keyboard
    int hover_index;
    float hover_x;         // on the chart: points from its left edge
    int look, clock_12h;   // look: see theme.h
} view_t;

int panel_draw(const canvas_t *c, const view_t *v, const state_t *s, region_t out[MAX_REGIONS]);  // returns how many
const region_t *panel_hit(const region_t *r, int n, float x, float y);
void panel_describe(const region_t *r, const view_t *v, const state_t *s, char label[64], char value[64]);  // for accessibility
