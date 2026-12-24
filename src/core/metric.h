// metric: what is the same about a metric in the menu bar and in the panel: its names, its
// number as text, its history, and when it deserves attention.
#pragma once
#include "config.h"
#include "history.h"
#include "stats.h"

const char *metric_key(metric_t m);    // "memory", in the preferences
const char *metric_name(metric_t m);   // "Memory"
const char *metric_label(metric_t m);  // "RAM"

// The metric's number as text of at most five characters: "39%", "104\x01", "1.2M", "--" if unknown.
void metric_value(metric_t m, const snapshot_t *s, const config_t *c, char *out);

// The same in words: "5.5 of 14 cores busy", "22.6 GB of 36.0 GB used".
void metric_sentence(metric_t m, const snapshot_t *s, char *out, size_t cap);

typedef enum { CALM, WARNING, CRITICAL } attention_t;
attention_t metric_attention(metric_t m, const snapshot_t *s);
const char *metric_warning(metric_t m, const snapshot_t *s);  // what VoiceOver says for the "!", or ""
// The share that is free or can be freed, 1 if unknown. Of a larger disk a smaller part is enough,
// so there it is the share of this many bytes.
#define LARGE_DISK 500e9
double metric_disk_free(const snapshot_t *s);

// How the number is pictured: as a graph of its history, or, where that would only be a
// flat line, as a gauge.
int metric_has_graph(metric_t m);
float metric_fraction(metric_t m, const snapshot_t *s);  // for the gauge
int metric_series(metric_t m, series_t out[2]);          // returns how many: 1 or 2
float metric_scale(metric_t m, float peak);              // the value at the top of the graph
float metric_floor(metric_t m);                          // the value at the bottom

// The height of a bar in the menu bar, 0 .. 1. What has no maximum gets a fixed scale on which
// equal steps are equal factors: a bar means the same at any time, and never looks full up.
float metric_share(metric_t m, float v);
