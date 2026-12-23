// engine: decides what to read when, feeds the history, watches for trouble, and keeps the
// latest of everything for whoever draws it. It has one thread of its own; the functions
// below may be called from any other.
#pragma once
#include "alerts.h"
#include "apps.h"
#include "config.h"
#include "sampler.h"

#define APP_ROWS 6

typedef struct {
    double now, unix_now;  // when this was true
    snapshot_t snapshot;
    config_t config;
    int heat;              // 0 normal, 1 warm, 2 macOS limits the speed, 3 critical
    int page;              // the panel's page, -1: closed
    app_t app[APP_ROWS];   // who uses most of what the page is about
    int apps;
    int apps_ready;        // 0: still measuring
} state_t;

typedef struct {
    void (*updated)(unsigned sources);  // after every step that read something, on the engine's thread
    void (*alert)(alert_t kind, const char *title, const char *text);
} engine_events_t;

void engine_init(const config_t *c, const char *history_path, engine_events_t events);
void engine_start(void);  // the thread
void engine_close(void);  // writes the minute in progress to the history

const state_t *engine_lock(void);  // guards the state, the history and the drawing caches
void engine_unlock(void);

void engine_configure(const config_t *c);
void engine_watch(int visible, int page);  // can the menu bar item be seen, and which page is open
void engine_conditions(int low_power_mode, int heat);

// ---- For tests and benchmarks --------------------------------------------------------
double engine_step(double now, double unix_now);  // does what is due; returns the seconds until more is
void engine_plan(const config_t *c, int visible, int page, int low_power, uint16_t period[SRC_COUNT]);
int engine_gpu_may_rest(int idle, int period, double since_read);  // idle: readings in a row without any load
void alert_text(alert_t kind, const snapshot_t *s, const char *top, float cores, char title[64], char text[128]);
