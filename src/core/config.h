// config: the user's choices, and their form in the preferences.
#pragma once
#include "stats.h"

#include <stddef.h>

typedef enum { STYLE_NUMBER = 1, STYLE_GRAPH = 2, STYLE_BOTH = 3 } style_t;

typedef struct { uint8_t metric, style; } tile_choice_t;

typedef struct {
    int tiles;
    tile_choice_t tile[M_COUNT];  // menu bar, left to right
    int refresh;                  // seconds between menu bar updates
    int monochrome;               // graphs in the text color
    int fahrenheit;
    unsigned alerts;              // bit per alert_t
} config_t;

void config_default(config_t *c);

// Tiles are stored as "cpu:both,gpu:graph,disk:number", or "none". Unknown and repeated
// entries are skipped; names from version 0.1 are understood. Returns whether the text made
// sense, and leaves the config alone if it did not.
int config_parse_tiles(config_t *c, const char *text);
void config_format_tiles(const config_t *c, char *out, size_t cap);
