// theme: every color in the app, for dark and light surroundings, and for people who asked
// macOS for more contrast. Text only ever wears ink; a metric's color is for its graphs, and
// is the same everywhere.
#pragma once
#include "gfx.h"
#include "metric.h"

typedef struct {
    color_t ink, ink2, ink3;      // text: primary, secondary, faint
    color_t panel;                // on the glass behind the panel, so that everything on it can be read
    color_t line;                 // hairlines
    color_t card, hover, active;  // surfaces on top of the panel's background
    color_t track;                // the empty part of a gauge
    color_t shade;                // what a metric's color is mixed with behind its bars in the menu bar
    color_t metric[M_COUNT];
    color_t attention[3];         // CALM is unused
    uint8_t area;                 // opacity of the area below a graph's line
} theme_t;

enum { LOOK_DARK = 1, LOOK_CONTRAST = 2 };  // together: a look
const theme_t *theme(int look);
color_t with_alpha(color_t c, float alpha);
color_t mix(color_t a, color_t b, float part, float alpha);  // part of a, the rest b
