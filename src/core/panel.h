// panel: the window that opens from the menu bar. Six tiles at the top choose what the rest
// is about: a number that stands on the chart of its history, facts, and the apps behind it.
// It consists of parts, and only those that changed are drawn; the regions drawn are also
// what the mouse, the keyboard and accessibility work with.
#pragma once
#include "engine.h"
#include "gfx.h"

#define PANEL_WIDTH 324.0f
#define PANEL_HEIGHT 570.0f
#define PANEL_MIN_HEIGHT 458.0f  // for small screens: with a single app

typedef enum { RANGE_LIVE, RANGE_HOUR, RANGE_DAY, RANGE_WEEK, RANGE_COUNT } range_t;

// R_TEXT is only there to be read out: the mouse and the keyboard pass over it.
typedef enum { R_NONE, R_TILE, R_RANGE, R_CHART, R_APP, R_ACTIVITY_MONITOR, R_SETTINGS, R_TEXT } region_kind_t;
typedef struct { region_kind_t kind; int index; float x, y, w, h; } region_t;  // index of an app: its pid, as rows trade places
#define MAX_REGIONS 40
#define MAX_SPOKEN 128

typedef struct {
    int page;
    range_t range;
    region_kind_t hover, focus;  // what is under the mouse, and what has the keyboard
    int hover_index, focus_index;
    float hover_x;         // on the chart: points from its left edge
    int look, clock_12h;   // look: see theme.h
} view_t;

// Fingerprints of what a frame shows, part by part. All zero for a blank frame.
#define PANEL_PARTS 32
typedef struct { uint64_t print[PANEL_PARTS]; } panel_held_t;

// Fills the canvas, dropping apps if it is lower than PANEL_HEIGHT.
//
// Draws the parts that differ from what `held` says the canvas shows, and updates it. Parts
// that `shown`, the frame on screen, has already are copied from there. NULL for held: draws
// everything. Returns how many regions there are.
int panel_draw(const canvas_t *c, const view_t *v, const state_t *s, region_t out[MAX_REGIONS], panel_held_t *held,
               const canvas_t *shown, const panel_held_t *shown_held);
const region_t *panel_hit(const region_t *r, int n, float x, float y);
const app_t *panel_app(const view_t *v, const state_t *s, int pid);  // NULL: not in the list (any more)
void panel_describe(const region_t *r, const view_t *v, const state_t *s, char label[64], char value[MAX_SPOKEN]);  // for accessibility
double panel_mark(range_t range, double unix_now, int i);  // when the chart's i-th mark is, counted from now
