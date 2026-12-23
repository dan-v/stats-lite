// demo: an invented machine for pictures and tests. Nothing in here was measured.
#pragma once
#include "apps.h"
#include "stats.h"

#define DEMO_NOW 1000000.0          // the engine's clock
#define DEMO_UNIX 1767000000.0      // time of day

void demo_snapshot(snapshot_t *s);
void demo_history(void);            // a week of it, in memory
int demo_apps(usage_t by, app_t *out, int max);
