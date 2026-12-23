// What the core costs, without the app: every operation in instructions, and the engine in
// every state on the real clock.
//
//   bench ops               one reading of every source, one drawing of everything
//   bench engine [seconds]  the engine, so many seconds in each state (8), more in the quiet ones
#include "demo.h"
#include "engine.h"
#include "history.h"
#include "meter.h"
#include "panel.h"
#include "strip.h"
#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static double instructions(void) {
    meter_t m;
    meter_read(getpid(), &m);
    return m.instructions;
}

static int ascending(const void *a, const void *b) { return *(const double *)a < *(const double *)b ? -1 : 1; }

// The median cost of a statement. Asking what it cost is itself taken off.
#define ROUNDS 21
#define COST(name, statement) do { \
    double cost_[ROUNDS]; \
    for (int i_ = 0; i_ < ROUNDS; i_++) { \
        double zero_ = instructions(), start_ = instructions(); \
        { statement; } \
        cost_[i_] = instructions() - start_ - (start_ - zero_); \
    } \
    qsort(cost_, ROUNDS, sizeof cost_[0], ascending); \
    printf("  %-28s %8.1f k\n", name, cost_[ROUNDS / 2] / 1e3); \
} while (0)

// ---- Single operations -----------------------------------------------------------------
static void sources(void) {
    static const char *const name[SRC_COUNT] = {
        [SRC_CPU] = "CPU", [SRC_CORES] = "cores", [SRC_GPU] = "GPU", [SRC_MEMORY] = "memory", [SRC_SWAP] = "swap", [SRC_NETWORK] = "network",
        [SRC_DISK] = "disk", [SRC_DISK_SPACE] = "disk space", [SRC_WATTS] = "watts", [SRC_CPU_TEMP] = "CPU temperature",
        [SRC_GPU_TEMP] = "GPU temperature", [SRC_FANS] = "fans", [SRC_BATTERY] = "battery", [SRC_POWER_DETAIL] = "battery health and accessories",
    };
    snapshot_t s;
    sampler_init(&s);
    printf("One reading, in thousands of instructions\n");
    for (int i = 0; i < SRC_COUNT; i++) {
        if (!name[i]) continue;  // the estimate of purgeable space happens in the background
        double now = meter_clock();
        sampler_collect(SOURCE(i), now, &s);
        COST(name[i], sampler_collect(SOURCE(i), now += 1, &s));  // a rate needs time to have passed
    }
}

static void drawing(void) {
    static state_t s;
    static region_t region[MAX_REGIONS];
    config_default(&s.config);
    demo_snapshot(&s.snapshot);
    demo_history();
    s.now = DEMO_NOW;
    s.unix_now = DEMO_UNIX;

    printf("One drawing, in thousands of instructions\n");
    strip_layout_t layout;
    sheet_t sheet = {0};
    strip_layout(&s.config, &s.snapshot, &layout);
    strip_reset(&sheet, &layout, 2);
    int k = 0;
#define NEXT (k++, s.now += 2, s.snapshot.cpu = 0.2f + (float)(k % 7) * 0.03f, s.snapshot.gpu = 0.1f + (float)(k % 5) * 0.02f, \
              history_add(H_CPU, s.now, DEMO_UNIX, 2, s.snapshot.cpu), history_add(H_GPU, s.now, DEMO_UNIX, 2, s.snapshot.gpu), history_add(H_MEMORY, s.now, DEMO_UNIX, 2, 0.6f))
    for (int i = 0; i < 20; i++) NEXT, strip_draw(&sheet, &layout, &s.config, &s.snapshot, s.now, LOOK_DARK);
    COST("menu bar, 3 tiles", NEXT; strip_draw(&sheet, &layout, &s.config, &s.snapshot, s.now, LOOK_DARK));
    sheet_free(&sheet);

    int w = (int)PANEL_WIDTH * 2, h = (int)PANEL_HEIGHT * 2;
    canvas_t c = {calloc((size_t)w * (size_t)h, 4), w, w, h, 2};
    for (int page = 0; page < PAGE_COUNT; page++) {
        char name[32];
        view_t v = {.page = page, .look = LOOK_DARK};
        s.page = page;
        s.apps = demo_apps((usage_t)page, s.app, APP_ROWS);
        snprintf(name, sizeof name, "panel, %s", metric_name((metric_t)page));
        panel_draw(&c, &v, &s, region, NULL, NULL, NULL);
        COST(name, panel_draw(&c, &v, &s, region, NULL, NULL, NULL));
    }
    free(c.px);
    printf("  %-28s %8.1f KB\n", "text caches", (double)gfx_cache_bytes() / 1024);
}

// ---- The engine --------------------------------------------------------------------------
static sheet_t g_sheet;
static strip_layout_t g_layout;

static void updated(unsigned sources) {  // what the app does, up to handing the picture to Core Animation
    (void)sources;
    const state_t *s = engine_lock();
    strip_draw(&g_sheet, &g_layout, &s->config, &s->snapshot, s->now, LOOK_DARK);
    engine_unlock();
}

static void measure(const char *name, int visible, int page, double seconds) {
    meter_t a, b;
    engine_watch(visible, page);
    usleep(2500000);  // opening a page costs more than keeping it open
    meter_read(getpid(), &a);
    usleep((useconds_t)(seconds * 1e6));
    meter_read(getpid(), &b);
    double dt = b.t - a.t;
    printf("  %-28s %8.0f k/s   %5.2f wake-ups/s   %5.1f MB\n", name, (b.instructions - a.instructions) / 1e3 / dt, (b.wakeups - a.wakeups) / dt, b.megabytes);
    fflush(stdout);
}

static void engine(double seconds) {
    config_t c;
    config_default(&c);
    engine_init(&c, NULL, (engine_events_t){updated, NULL});
    const state_t *s = engine_lock();
    strip_layout(&c, &s->snapshot, &g_layout);
    strip_reset(&g_sheet, &g_layout, 2);
    engine_unlock();
    engine_start();
    printf("The engine, in thousands of instructions per second\n");
    measure("menu bar", 1, -1, seconds * 2);
    for (int page = 0; page < PAGE_COUNT; page++) {
        char name[32];
        snprintf(name, sizeof name, "panel, %s", metric_name((metric_t)page));
        measure(name, 1, page, seconds);
    }
    measure("menu bar hidden", 0, -1, seconds * 15);  // it reads once a minute
}

int main(int argc, char **argv) {
    const char *what = argc > 1 ? argv[1] : "";
    if (!strcmp(what, "ops")) return sources(), drawing(), 0;
    if (!strcmp(what, "engine")) return engine(argc > 2 ? atof(argv[2]) : 8), 0;
    return fprintf(stderr, "usage: bench ops | bench engine [seconds]\n"), 2;
}
