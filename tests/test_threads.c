// The engine on a thread of its own, with the app's other threads around it: tiles are drawn
// on the engine's thread, the panel on the main one, and settings and conditions change on any.
// What is checked here is little. The thread sanitizer is the judge: see `make threads`.
#include "demo.h"
#include "engine.h"
#include "history.h"
#include "panel.h"
#include "strip.h"
#include "test.h"
#include "theme.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>

// A machine whose readings cost nothing, so that the engine is busy handing them over.
static unsigned g_seed = 1;  // of the engine's thread, like everything the sampler keeps
void sampler_init(snapshot_t *s) { demo_snapshot(s); }
unsigned sampler_collect(unsigned sources, double now, snapshot_t *s) {
    (void)now;
    s->cpu = (float)(rand_r(&g_seed) % 100) / 100;
    s->net_in = rand_r(&g_seed) % 1000000;
    return sources;
}
unsigned sampler_news(void) { return SOURCE(SRC_COUNT) - 1; }  // everything, every time
int apps_top(usage_t by, double now, float busy, float gpu, app_t *out, int max) { (void)now, (void)busy, (void)gpu; return demo_apps(by, out, max); }
int apps_busiest(double now, float busy, char *name, size_t cap, float *cores) {
    (void)now;
    strlcpy(name, "Compiler", cap);
    *cores = busy;
    return 1;
}
void apps_pause(void) {}
void apps_close(void) {}

static sheet_t g_sheet;
static strip_layout_t g_layout;
static _Atomic int g_updates, g_over, g_steps_over;

static void updated(void) {  // as StatusItem does
    const state_t *s = engine_lock();
    strip_draw(&g_sheet, &g_layout, &s->config, &s->snapshot, s->now, 0);
    engine_unlock();
    g_updates++;
}
static void alert(alert_t kind, const char *title, const char *text) { (void)kind, (void)title, (void)text; }

static void *conditions(void *unused) {  // macOS reports these on threads of its own
    for (int i = 0; !g_over; i++) engine_conditions(i & 1, i % 4), usleep(700);
    return unused;
}

static _Atomic int g_wrong_colors;

static void *colors(void *unused) {  // Increase Contrast, whose colors are worked out, for the menu bar and a window at once
    const color_t panel[] = {theme(0)->panel | 0xff000000, theme(LOOK_DARK)->panel | 0xff000000};
    for (int i = 0; i < 200000; i++) g_wrong_colors += theme(LOOK_CONTRAST | (i & 1 ? LOOK_DARK : 0))->panel != panel[i & 1];
    return unused;
}

static void colors_are_ready_for_every_thread(void) {
    pthread_t a, b;
    pthread_create(&a, NULL, colors, NULL);
    pthread_create(&b, NULL, colors, NULL);
    pthread_join(a, NULL);
    pthread_join(b, NULL);
    CHECK(g_wrong_colors == 0);
}

static void *steps(void *unused) {  // ten seconds each, so that minutes end, and now and then a sleep
    double now = 1000;
    for (int i = 0; !g_steps_over; i++, now += i % 500 ? 10 : 4000) engine_step(now, DEMO_UNIX + now);
    return unused;
}

static int g_rows;

static void open_and_draw(int times, config_t *c) {  // what the main thread does
    static uint32_t px[(int)PANEL_WIDTH * (int)PANEL_HEIGHT];
    const canvas_t canvas = {.px = px, .stride = (int)PANEL_WIDTH, .w = (int)PANEL_WIDTH, .h = (int)PANEL_HEIGHT, .scale = 1};
    region_t region[MAX_REGIONS];
    for (int i = 0; i < times; i++) {
        int page = i / 20 % (PAGE_COUNT + 1) - 1;
        if (i % 20 == 0) engine_watch(i % 3 != 0, page);
        if (i % 50 == 0) c->refresh = 1 + i % 3, engine_configure(c);
        view_t v = {.page = page < 0 ? 0 : page, .range = (range_t)(i % RANGE_COUNT), .hover = R_CHART, .hover_x = (float)(i % 300)};
        const state_t *s = engine_lock();
        panel_draw(&canvas, &v, s, region, NULL, NULL, NULL);
        g_rows += s->apps;
        engine_unlock();
        usleep(100);
    }
}

static int turns_to(int page) {  // within ten seconds, however slow this Mac is
    int found = 0;
    for (int i = 0; i < 10000 && !found; i++) {
        found = engine_lock()->page == page;
        engine_unlock();
        usleep(1000);
    }
    return found;
}

static void everybody_at_once(void) {
    config_t c;
    config_default(&c);
    config_parse_tiles(&c, "cpu:both,gpu:both,memory:both");
    c.alerts = ~0u;
    engine_init(&c, NULL, (engine_events_t){updated, alert});
    const state_t *s = engine_lock();
    strip_layout(&c, &s->snapshot, &g_layout);
    strip_reset(&g_sheet, &g_layout, 1);
    engine_unlock();
    pthread_t other, engine;
    pthread_create(&other, NULL, conditions, NULL);
    pthread_create(&engine, NULL, steps, NULL);
    open_and_draw(3000, &c);
    g_over = g_steps_over = 1;
    pthread_join(engine, NULL);
    pthread_join(other, NULL);
    CHECK(g_updates > 100);

    g_updates = g_over = 0;
    engine_start();  // now on its real thread and clock
    pthread_create(&other, NULL, conditions, NULL);
    for (int i = 0; i < 20 && g_updates <= 100; i++) open_and_draw(500, &c);  // however busy this Mac is
    g_over = 1;
    pthread_join(other, NULL);
    CHECK(g_updates > 100);
    CHECK(g_rows > 0);

    engine_watch(0, -1);  // once a minute from here, unless it is woken
    CHECK(turns_to(-1));
    engine_watch(1, M_DISK);
    CHECK(turns_to(M_DISK));
    engine_close();  // as on quitting: the engine's thread still runs
    engine_watch(1, M_CPU);
    usleep(50000);
}

int main(void) {
    RUN(colors_are_ready_for_every_thread);
    RUN(everybody_at_once);
    return report();
}
