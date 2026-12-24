// gfx: the few drawing operations the app needs, written straight into premultiplied
// BGRA pixels. Coordinates are points from the top left; edges snap to device pixels.
// Text is rasterized by CoreText once and then reused as coverage masks.
#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <IOSurface/IOSurfaceRef.h>
#include <stddef.h>
#include <stdint.h>

typedef uint32_t color_t;  // 0xAARRGGBB, not premultiplied

typedef struct {
    uint32_t *px;  // top row first
    int stride;    // pixels per row
    int w, h;      // pixels
    float scale;   // pixels per point
    uint64_t *print;  // not NULL: draw nothing, but add what would be drawn to this fingerprint
    int top;       // text is cut off above this row
} canvas_t;

uint64_t gfx_mix(uint64_t print, const void *p, size_t n);  // adds n bytes

// ---- Sheets ------------------------------------------------------------------------
// One IOSurface holding several frames side by side. Drawing goes to a hidden frame and
// showing it is a change of the layer's contentsRect, which costs about a third less
// than handing the window server another surface.
typedef struct {
    IOSurfaceRef surface;
    int w, h, frames, front;  // frame size in pixels; the frame on screen
    float scale;
    void *held;               // for who draws: what each frame holds; from malloc, freed with the sheet
} sheet_t;

int sheet_resize(sheet_t *s, float w, float h, float scale, int frames);  // 1: reallocated and blank
void sheet_free(sheet_t *s);
canvas_t sheet_begin(sheet_t *s);  // locks the surface; the frame shown longest ago
canvas_t sheet_shown(const sheet_t *s, const canvas_t *back);  // the front frame, between begin and end
void sheet_end(sheet_t *s);        // unlocks it and makes that frame the front one
CGRect sheet_front(const sheet_t *s);  // the front frame as a contentsRect

// ---- Text --------------------------------------------------------------------------
typedef enum {
    F_TILE_LABEL,   // menu bar
    F_TILE_VALUE,
    F_TILE_NUMBER,
    F_TILE_RATE,
    F_CAPTION,      // panel
    F_BODY,
    F_BODY_STRONG,
    F_HERO,
    F_COUNT
} font_t;

typedef enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT } align_t;

// Characters gfx_number draws beyond ASCII.
#define CH_DEGREE "\x01"
#define CH_UP "\x02"
#define CH_DOWN "\x03"

// Values that change all the time: cached per character, digits all equally wide.
void gfx_number(const canvas_t *c, font_t f, float x, float baseline, align_t a, const char *s, color_t color);
float gfx_number_width(font_t f, float scale, const char *s);

// Labels and names, any script: the whole line is shaped and cached. Cut with an
// ellipsis when it would be wider than max_w (0: no limit). Returns the width drawn.
float gfx_text(const canvas_t *c, font_t f, float x, float baseline, align_t a, float max_w, const char *utf8, color_t color);
float gfx_text_width(font_t f, float scale, const char *utf8);

void gfx_drop_caches(void);     // frees every cached line and glyph
size_t gfx_cache_bytes(void);

// ---- Shapes ------------------------------------------------------------------------
canvas_t gfx_rows(const canvas_t *c, float y, float h);  // the same canvas, but nothing is drawn above or below these rows
// The same rectangle of another canvas of the same size and scale.
void gfx_copy(const canvas_t *c, const canvas_t *from, float x, float y, float w, float h);
void gfx_set(const canvas_t *c, float x, float y, float w, float h, color_t color);  // replaces what is there
void gfx_clear(const canvas_t *c, float x, float y, float w, float h);
void gfx_fill(const canvas_t *c, float x, float y, float w, float h, color_t color);
void gfx_round(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color);
void gfx_card(const canvas_t *c, float x, float y, float w, float h, float radius, color_t color);  // on blank ground
// Only the outermost `width` points of the same shape.
void gfx_ring(const canvas_t *c, float x, float y, float w, float h, float radius, float width, color_t color);
// Cuts what is already drawn to a rounded rectangle (its four corners are erased).
void gfx_round_corners(const canvas_t *c, float x, float y, float w, float h, float radius);

// ---- Graphs ------------------------------------------------------------------------
typedef uint16_t level_t;  // a graph value: 0 .. LEVEL_MAX, or LEVEL_NONE for "no data"
#define LEVEL_MAX 65280
#define LEVEL_NONE 65535

int gfx_columns(const canvas_t *c, float w);  // graph columns (device pixels) in w points
void gfx_levels(level_t *out, const float *v, int n, float full_scale);  // NaN: LEVEL_NONE

// An anti-aliased line of `width` points with the area below it filled. One level per
// column, exactly gfx_columns(c, w) of them, oldest first.
void gfx_graph(const canvas_t *c, float x, float y, float w, float h, const level_t *v, float width, color_t line,
               color_t fill);
