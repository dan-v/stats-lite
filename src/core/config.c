#include "config.h"

#include "metric.h"

#include <string.h>

static const struct { const char *key; metric_t metric; } kOldKey[] = {  // version 0.1
    {"mem", M_MEMORY}, {"net", M_NETWORK}, {"sensors", M_TEMPERATURE},
};
static const struct { const char *key; style_t style; } kStyle[] = {
    {"number", STYLE_NUMBER}, {"graph", STYLE_GRAPH}, {"both", STYLE_BOTH},
    {"text", STYLE_NUMBER}, {"chart", STYLE_GRAPH}, {"spark", STYLE_BOTH},  // version 0.1
};
#define STYLE_KEYS (sizeof kStyle / sizeof kStyle[0])

void config_default(config_t *c) {
    *c = (config_t){.refresh = 2};
    config_parse_tiles(c, "cpu:both,gpu:both,memory:both,disk:both");
}

static int is(const char *word, size_t n, const char *key) { return strlen(key) == n && !strncmp(word, key, n); }

int config_parse_tiles(config_t *c, const char *text) {
    const char *all = text;
    tile_choice_t tile[M_COUNT];
    int n = 0;
    unsigned seen = 0;
    while (*text) {
        size_t len = strcspn(text, ","), name = strcspn(text, ":,");
        int metric = -1, style = STYLE_NUMBER;
        for (int m = 0; m < M_COUNT; m++)
            if (is(text, name, metric_key((metric_t)m))) metric = m;
        for (size_t k = 0; k < sizeof kOldKey / sizeof kOldKey[0]; k++)
            if (is(text, name, kOldKey[k].key)) metric = (int)kOldKey[k].metric;
        for (size_t k = 0; k < STYLE_KEYS; k++)
            if (name < len && is(text + name + 1, len - name - 1, kStyle[k].key)) style = (int)kStyle[k].style;
        if (metric >= 0 && !(seen & 1u << metric)) {
            seen |= 1u << metric;
            tile[n++] = (tile_choice_t){(uint8_t)metric, (uint8_t)style};
        }
        text += len + (text[len] == ',');
    }
    if (!n && strcmp(all, "none")) return 0;
    memcpy(c->tile, tile, (size_t)n * sizeof tile[0]);
    c->tiles = n;
    return 1;
}

void config_format_tiles(const config_t *c, char *out, size_t cap) {
    strlcpy(out, c->tiles ? "" : "none", cap);
    for (int i = 0; i < c->tiles; i++) {
        if (i) strlcat(out, ",", cap);
        strlcat(out, metric_key((metric_t)c->tile[i].metric), cap);
        strlcat(out, ":", cap);
        strlcat(out, kStyle[c->tile[i].style - 1].key, cap);
    }
}
