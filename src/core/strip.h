// strip: the picture in the menu bar. Every metric has a tile: its label and number, and
// beside them, in the same capsule, bars with the history of exactly that number.
#pragma once
#include "gfx.h"
#include "metric.h"

#define STRIP_HEIGHT 22.0f  // points

typedef struct { metric_t metric; style_t style; float x, w; } tile_t;

typedef struct {
    tile_t tile[M_COUNT];
    int tiles;
    float width;
} strip_layout_t;

void strip_layout(const config_t *c, const snapshot_t *s, strip_layout_t *out);
int strip_hit(const strip_layout_t *l, float x);  // the metric whose tile is there, or the nearest

// Prepares an empty sheet for a new layout. Returns 1 if it has a new surface.
int strip_reset(sheet_t *sheet, const strip_layout_t *l, float scale);

// look: see theme.h. Draws what is different from the frame on screen and makes the result the front frame.
// Returns 0 if nothing is, which means there is nothing to show either.
int strip_draw(sheet_t *sheet, const strip_layout_t *l, const config_t *c, const snapshot_t *s, double now, int look);
