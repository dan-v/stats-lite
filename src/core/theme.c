#include "theme.h"

#include <pthread.h>

// The hues keep their distance for color-blind eyes and have at least 3:1 contrast against
// both backgrounds; dark and light have their own steps of the same hue.
static const theme_t kDark = {
    .ink = 0xf2ffffff, .ink2 = 0xa6ffffff, .ink3 = 0x7effffff,
    .panel = 0x991f2024, .line = 0x1fffffff, .card = 0x12ffffff, .hover = 0x1affffff, .active = 0x26ffffff, .track = 0x2effffff, .shade = 0xff2a2a2c,
    .metric = {[M_CPU] = 0xff338ced, [M_GPU] = 0xffe76624, [M_MEMORY] = 0xff00a888, [M_NETWORK] = 0xffd28e05, [M_DISK] = 0xffe24d8b,
               [M_POWER] = 0xff0aac23, [M_TEMPERATURE] = 0xff9887ef, [M_BATTERY] = 0xff0aac23},
    .attention = {0, 0xfffbb315, 0xffdc3c3d},
    .area = 0x66,
};
static const theme_t kLight = {
    .ink = 0xe0000000, .ink2 = 0x99000000, .ink3 = 0x8c000000,
    .panel = 0x80f3f3f5, .line = 0x1a000000, .card = 0x0a000000, .hover = 0x12000000, .active = 0x1c000000, .track = 0x24000000, .shade = 0xffffffff,
    .metric = {[M_CPU] = 0xff257de0, [M_GPU] = 0xffd5642a, [M_MEMORY] = 0xff009779, [M_NETWORK] = 0xffb27a00, [M_DISK] = 0xffe14f8a,
               [M_POWER] = 0xff008a17, [M_TEMPERATURE] = 0xff6a4ce2, [M_BATTERY] = 0xff008a17},
    .attention = {0, 0xfffbb315, 0xffdc3c3d},
    .area = 0x73,
};

color_t with_alpha(color_t c, float alpha) { return (c & 0xffffff) | (color_t)((float)(c >> 24) * alpha + 0.5f) << 24; }

color_t mix(color_t a, color_t b, float part, float alpha) {
    color_t out = (color_t)(alpha * 255 + 0.5f) << 24;
    for (int i = 0; i < 24; i += 8) out |= (color_t)((float)(a >> i & 255) * part + (float)(b >> i & 255) * (1 - part) + 0.5f) << i;
    return out;
}

static theme_t g_strong[2];  // [LOOK_DARK]

static void strengthen(int dark) {
    theme_t *s = &g_strong[dark];
    *s = dark ? kDark : kLight;
    s->ink |= 0xff000000;
    s->ink2 = with_alpha(s->ink, 0.85f);
    s->ink3 = with_alpha(s->ink, 0.7f);
    s->panel |= 0xff000000;
    s->line = with_alpha(s->ink, 0.4f);  // what is behind the graphs stays as it is: a stronger one comes closer to their colors
    s->active = with_alpha(s->ink, 0.28f);
}

static void strengthen_both(void) { strengthen(0), strengthen(1); }

const theme_t *theme(int look) {  // the menu bar is drawn on the engine's thread, the windows are on the main one
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    int dark = (look & LOOK_DARK) != 0;
    if (!(look & LOOK_CONTRAST)) return dark ? &kDark : &kLight;
    pthread_once(&once, strengthen_both);
    return &g_strong[dark];
}
