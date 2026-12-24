#include "demo.h"
#include "history.h"
#include "panel.h"
#include "test.h"

#include <stdlib.h>
#include <time.h>

static state_t g_state;
static region_t g_region[MAX_REGIONS];
static canvas_t g_canvas;

static int draw(view_t v) {
    g_state.page = v.page;
    return panel_draw(&g_canvas, &v, &g_state, g_region, NULL, NULL, NULL);
}

static int count(int n, region_kind_t kind) {
    int found = 0;
    for (int i = 0; i < n; i++) found += g_region[i].kind == kind;
    return found;
}

static void check_page(view_t v) {
    int n = draw(v);
    CHECK(count(n, R_TILE) == PAGE_COUNT && count(n, R_RANGE) == RANGE_COUNT && count(n, R_CHART) == 1);
    CHECK(count(n, R_SETTINGS) == 1 && count(n, R_ACTIVITY_MONITOR) == 1 && count(n, R_APP) <= g_state.apps);
    CHECK(count(n, R_APP) == g_state.apps || g_canvas.h < PANEL_HEIGHT * g_canvas.scale);
    CHECK(n < MAX_REGIONS);
    for (int i = 0; i < n; i++) {
        const region_t *r = &g_region[i];
        CHECK(r->x >= 0 && r->y >= 0 && r->x + r->w <= PANEL_WIDTH && (r->y + r->h) * g_canvas.scale <= (float)g_canvas.h && r->w > 10 && r->h > 10);
        const region_t *hit = panel_hit(g_region, n, r->x + r->w / 2, r->y + r->h / 2);
        CHECK(r->kind == R_TEXT ? !hit || hit->kind != R_TEXT : hit == r);  // so no two overlap
        char label[64], value[MAX_SPOKEN];
        panel_describe(r, &v, &g_state, label, value);
        CHECK(label[0]);
        CHECK(value[0] || r->kind == R_RANGE || r->kind == R_SETTINGS || r->kind == R_ACTIVITY_MONITOR);
    }
}

static void every_page_in_every_look(void) {
    for (int page = 0; page < PAGE_COUNT; page++) {
        g_state.apps = demo_apps((usage_t)page, g_state.app, APP_ROWS);
        for (int range = 0; range < RANGE_COUNT; range++)
            for (int look = 0; look < 4; look++) check_page((view_t){.page = page, .range = (range_t)range, .look = look, .clock_12h = look & 1});
    }
}

static void pointing_at_anything_works(void) {
    g_state.apps = demo_apps(BY_CPU, g_state.app, APP_ROWS);
    int n = draw((view_t){0});
    region_t before[MAX_REGIONS];
    memcpy(before, g_region, sizeof before);
    for (int i = 0; i < n; i++)
        for (int range = 0; range < RANGE_COUNT; range++) {
            draw((view_t){.range = (range_t)range, .hover = before[i].kind, .hover_index = before[i].index, .hover_x = before[i].w});
            CHECK(!memcmp(&before[i], &g_region[i], sizeof(region_t)));  // nothing moves away under the mouse
        }
    draw((view_t){.hover = R_CHART, .hover_x = -5});
    draw((view_t){.hover = R_CHART, .hover_x = 5000});
    CHECK(!panel_hit(g_region, n, -1, 5) && !panel_hit(g_region, n, 1, 1));
}

// Three frames in turns, as in the app: after any change each shows what a drawing from scratch shows.
static void held_frames_are_complete(void) {
    static panel_held_t held[3];
    canvas_t frame[3], whole = g_canvas;
    size_t size = (size_t)g_canvas.stride * (size_t)g_canvas.h * 4;
    for (int i = 0; i < 3; i++) frame[i] = g_canvas, frame[i].px = calloc(1, size);
    char tall[APP_NAME] = "A";  // with 20 accents on top of each other, which reach into the rows above
    for (int i = 0; i < 20; i++) strlcat(tall, "\u0301", sizeof tall);
    state_t normal = g_state;
    view_t v = {0};
    srand(1);
    for (int k = 0; k < 300; k++) {
        snapshot_t *s = &g_state.snapshot;
        if (rand() % 6 == 0) v.page = rand() % PAGE_COUNT, g_state.apps = demo_apps((usage_t)v.page, g_state.app, rand() % (APP_ROWS + 1));
        if (rand() % 6 == 0) v.range = (range_t)(rand() % RANGE_COUNT);
        if (rand() % 9 == 0) v.look = rand() % 4;
        if (rand() % 2) v.hover = (region_kind_t)(rand() % 7), v.hover_index = v.hover == R_APP ? 500 + rand() % 9 : rand() % 6, v.hover_x = (float)(rand() % 300);
        if (rand() % 2) v.focus = (region_kind_t)(rand() % 7), v.focus_index = v.focus == R_APP ? 500 + rand() % 9 : rand() % 6;
        if (rand() % 9 == 0) g_canvas.h = (int)((PANEL_HEIGHT - (float)(rand() % 3 * 40)) * g_canvas.scale);
        if (rand() % 4 == 0 && g_state.apps) strlcpy(g_state.app[rand() % g_state.apps].name, rand() % 2 ? "Plain" : tall, APP_NAME);
        g_state.page = rand() % 6 ? v.page : -1;  // the engine may be late
        if (rand() % 2) s->cpu = (float)(rand() % 100) / 100, s->core[rand() % s->cores] = s->cpu, s->mem_app += 1u << 24, s->net_in *= 1.1;
        if (rand() % 9 == 0) s->mem_pressure = 1 + rand() % 4, s->accessories = rand() % (MAX_ACCESSORIES + 1), s->drives = rand() % (MAX_DRIVES + 3), s->has_battery ^= 1;
        if (rand() % 2) g_state.now += 1, g_state.unix_now += 1, history_add(H_CPU, g_state.now, g_state.unix_now, 1, s->cpu);
        int at = k % 3, was = (k + 2) % 3;
        region_t region[MAX_REGIONS];
        for (int i = 0; i < 3; i++) frame[i].h = g_canvas.h;
        int n = panel_draw(&frame[at], &v, &g_state, region, &held[at], &frame[was], &held[was]);
        CHECK(panel_draw(&g_canvas, &v, &g_state, g_region, NULL, NULL, NULL) == n && !memcmp(region, g_region, (size_t)n * sizeof *region));
        CHECK(!memcmp(frame[at].px, g_canvas.px, (size_t)g_canvas.stride * (size_t)g_canvas.h * 4));
    }
    for (int i = 0; i < 3; i++) free(frame[i].px);
    g_canvas = whole;
    g_state = normal;
}

static void a_moving_pointer_draws_two_parts(void) {
    panel_held_t held = {0}, before;
    view_t v = {.page = M_NETWORK, .hover = R_CHART, .hover_x = 50};
    g_state.page = v.page;
    panel_draw(&g_canvas, &v, &g_state, g_region, &held, NULL, NULL);
    before = held;
    v.hover_x = 90;
    panel_draw(&g_canvas, &v, &g_state, g_region, &held, NULL, NULL);
    int drawn = 0;
    for (int i = 0; i < PANEL_PARTS; i++) drawn += held.print[i] != before.print[i];
    CHECK(drawn == 2);  // the number and the chart
}

static void apps_of_the_previous_page_are_not_shown(void) {
    char label[64], value[MAX_SPOKEN];
    view_t v = {.page = M_MEMORY};
    g_state.apps = demo_apps(BY_CPU, g_state.app, APP_ROWS);
    g_state.page = M_CPU;
    CHECK(count(panel_draw(&g_canvas, &v, &g_state, g_region, NULL, NULL, NULL), R_APP) == 0);
    CHECK(!panel_app(&v, &g_state, g_state.app[0].pid));
    panel_describe(&(region_t){.kind = R_APP, .index = g_state.app[0].pid}, &v, &g_state, label, value);
    CHECK(!label[0] && !value[0]);
}

static void apps_are_known_by_their_process(void) {
    view_t v = {0};
    g_state.apps = demo_apps(BY_CPU, g_state.app, APP_ROWS);
    draw(v);
    int pid = g_state.app[1].pid;
    app_t second = g_state.app[1];
    g_state.app[1] = g_state.app[2];
    g_state.app[2] = second;
    CHECK(panel_app(&v, &g_state, pid) == &g_state.app[2]);
    for (int i = 0, n = draw(v), row = 0; i < n; i++)
        if (g_region[i].kind == R_APP) CHECK(g_region[i].index == g_state.app[row++].pid);
}

static const char *said(int n, const char *what) {  // the text with this label
    static char value[MAX_SPOKEN];
    char label[64];
    for (int i = 0; i < n; i++) {
        panel_describe(&g_region[i], &(view_t){0}, &g_state, label, value);
        if (g_region[i].kind == R_TEXT && !strcmp(label, what)) return value;
    }
    return "missing";
}

static const char *chart_says(int n, metric_t page) {
    static char value[MAX_SPOKEN];
    char label[64];
    for (int i = 0; i < n; i++)
        if (g_region[i].kind == R_CHART) panel_describe(&g_region[i], &(view_t){.page = page}, &g_state, label, value);
    return value;
}

static void what_is_read_out(void) {
    snapshot_t normal = g_state.snapshot;
    demo_snapshot(&g_state.snapshot);
    int n = draw((view_t){.page = M_CPU});
    CHECK_STR(chart_says(n, M_CPU), "39%, now, 5.5 of 14 cores busy");
    CHECK_STR(said(n, "User"), "28%");
    CHECK_STR(said(n, "4 Efficiency cores"), "45%");
    CHECK_STR(chart_says(draw((view_t){.hover = R_CHART, .hover_x = 200}), M_CPU), "26%, 1 min 12 s ago");
    n = draw((view_t){.page = M_DISK});
    CHECK_STR(chart_says(n, M_DISK), "6.4 MB/s read, 2.1 MB/s write, 78% used, 219 GB free");
    CHECK_STR(said(n, "Used"), "776 GB");  // 78% of 995 GB, as the tile says
    CHECK_STR(said(n, "Can be freed"), "31.4 GB");
    CHECK_STR(said(n, "Divided into"), "in use 75%, can be freed 3%, free 22%");
    strlcpy(g_state.snapshot.network, "Caf\u00e9 with a rather long name", sizeof g_state.snapshot.network);
    n = draw((view_t){.page = M_NETWORK});
    CHECK_STR(chart_says(n, M_NETWORK), "1.2 MB/s in, 84 KB/s out, Caf\u00e9 with a rather long name");
    CHECK_STR(said(draw((view_t){.page = M_POWER}), "AirPods Pro"), "45%");
    g_state.snapshot.watts = 0;
    CHECK_STR(chart_says(draw((view_t){.page = M_POWER}), M_POWER), "--, Not available");
    g_state.snapshot = normal;
}

static void small_screens_show_fewer_apps(void) {
    canvas_t whole = g_canvas;
    int least = APP_ROWS;
    for (int h = (int)PANEL_HEIGHT; h >= (int)PANEL_MIN_HEIGHT; h--) {
        g_canvas.h = h * (int)whole.scale;
        for (int page = 0; page < PAGE_COUNT; page++) {
            g_state.apps = demo_apps((usage_t)page, g_state.app, APP_ROWS);
            view_t v = {.page = page};
            check_page(v);
            int n = draw(v);
            if (page == M_CPU) CHECK(count(n, R_APP) <= least && count(n, R_APP) >= least - 1), least = count(n, R_APP);
            for (int i = 0; i < n; i++) CHECK(g_region[i].kind != R_CHART || g_region[i].h >= 64);
        }
    }
    CHECK(least == 1);
    g_canvas = whole;
}

static void days_are_marked_by_the_calendar(void) {
    static const struct { const char *zone; double now; } at[] = {
        {"America/New_York", 1773158400},  // 2026-03-10 12:00, two days into summer time
        {"America/New_York", 1793811600},  // 2026-11-04 12:00, three days into winter time
        {"Europe/Berlin", 1774864800},     // 2026-03-30 12:00, the day after
        {"Asia/Kolkata", 1774864800},
    };
    char before[64] = "";
    if (getenv("TZ")) strlcpy(before, getenv("TZ"), sizeof before);
    for (int k = 0; k < 4; k++) {
        setenv("TZ", at[k].zone, 1);
        tzset();
        time_t now = (time_t)at[k].now;
        struct tm today, tm;
        localtime_r(&now, &today);
        for (int i = 0; i < 8; i++) {
            time_t t = (time_t)panel_mark(RANGE_WEEK, at[k].now, i);
            localtime_r(&t, &tm);
            CHECK(tm.tm_hour == 0 && tm.tm_min == 0 && tm.tm_wday == (today.tm_wday - i + 7) % 7);
            t = (time_t)panel_mark(RANGE_DAY, at[k].now, i);
            localtime_r(&t, &tm);
            CHECK(tm.tm_hour % 6 == 0 && tm.tm_min == 0 && t <= now);
            t = (time_t)panel_mark(RANGE_HOUR, at[k].now, i);
            localtime_r(&t, &tm);
            CHECK(tm.tm_min % 15 == 0 && tm.tm_sec == 0 && t <= now);
        }
    }
    before[0] ? setenv("TZ", before, 1) : unsetenv("TZ");
    tzset();
}

// Every upright hairline is one pixel wide at scale 1, wherever it falls.
static void hairlines_do_not_vanish(void) {
    canvas_t whole = g_canvas;
    g_canvas.w = (int)PANEL_WIDTH, g_canvas.h = (int)PANEL_HEIGHT, g_canvas.scale = 1;
    history_open(NULL);
    g_state.apps = 0;
    double then = g_state.unix_now;
    history_add(H_GPU, g_state.now, then, 1, 0);  // without any there is no grid
    for (int k = 0; k < 60; k++) {
        g_state.unix_now = then + k * 60;
        draw((view_t){.page = M_GPU, .range = RANGE_HOUR});
        int lines = 0, marks = 0;
        for (int x = 48; x < 308; x++) lines += g_canvas.px[200 * g_canvas.stride + x] != 0;
        for (int i = 0; i < 5; i++) {
            float x = 48 + 264 * (float)(1 - ((floor(g_state.unix_now / 60) + 1) * 60 - panel_mark(RANGE_HOUR, g_state.unix_now, i)) / 3600);
            marks += x >= 64 && x <= 296;
        }
        CHECK(lines == marks && marks >= 3);
    }
    g_state.unix_now = then;
    g_canvas = whole;
    demo_history();
}

static void extreme_machines(void) {
    snapshot_t normal = g_state.snapshot;
    snapshot_t *s = &g_state.snapshot;
    const int cores[] = {1, 8, 32, MAX_CORES};
    for (int i = 0; i < 4; i++) {
        s->cores = cores[i];
        s->clusters = i ? 2 : 1;
        for (int k = 0; k < s->cores; k++) s->core[k] = 1, s->cluster[k] = k >= s->cores / 2 && i;
        check_page((view_t){.page = M_CPU});
    }
    *s = (snapshot_t){0};
    for (int page = 0; page < PAGE_COUNT; page++) check_page((view_t){.page = page});
    *s = normal;
    s->accessories = MAX_ACCESSORIES;
    for (int i = 0; i < MAX_ACCESSORIES; i++) memset(s->accessory[i].name, 'W', sizeof s->accessory[i].name - 1);
    for (int i = 0; i < MAX_DRIVES; i++) memset(s->drive[i].name, 'W', sizeof s->drive[i].name - 1), s->drive[i].total = 16000000000000, s->drive[i].free = 999000000000;
    for (s->drives = 1; s->drives < MAX_DRIVES + 2; s->drives++) check_page((view_t){.page = M_DISK});
    s->fans = 1;
    memset(s->network, 'W', sizeof s->network - 1);
    g_state.apps = APP_ROWS;
    for (int i = 0; i < APP_ROWS; i++) memset(g_state.app[i].name, 'W', APP_NAME - 1), g_state.app[i].value = 1e12f;
    for (int page = 0; page < PAGE_COUNT; page++) check_page((view_t){.page = page});
    *s = normal;
    g_state.apps = 0;
}

static void an_app_that_left_is_described_as_nothing(void) {
    char label[64], value[MAX_SPOKEN];
    view_t v = {0};
    g_state.page = v.page;
    g_state.apps = 1;
    panel_describe(&(region_t){.kind = R_APP, .index = 4}, &v, &g_state, label, value);
    CHECK(!label[0] && !value[0]);
    for (int kind = R_NONE; kind <= R_TEXT; kind++) {  // VoiceOver may ask after the panel has closed
        panel_describe(&(region_t){.kind = (region_kind_t)kind}, &(view_t){.page = -1}, &g_state, label, value);
        CHECK(!label[0] && !value[0]);
    }
}

// One busy second or minute counts in full, though the chart has a slope there.
static void peaks_are_not_smoothed(void) {
    history_open(NULL);
    double now = g_state.now, unix_now = g_state.unix_now;
    g_state.now = 5000, g_state.unix_now = 1767000000;
    for (int i = 0; i < 1200; i++, g_state.now++, g_state.unix_now++) history_add(H_GPU, g_state.now, g_state.unix_now, 1, i == 1150 ? 1 : 0.1f);
    for (int range = 0; range < RANGE_COUNT; range++) CHECK_STR(said(draw((view_t){.page = M_GPU, .range = (range_t)range}), "Peak"), "100%");
    g_state.now = now, g_state.unix_now = unix_now;
    demo_history();
}

static void no_history_yet(void) {
    history_open(NULL);
    g_state.apps = 0;
    for (int page = 0; page < PAGE_COUNT; page++)
        for (int range = 0; range < RANGE_COUNT; range++) check_page((view_t){.page = page, .range = (range_t)range, .hover = R_CHART, .hover_x = 100});
}

int main(void) {
    const float scale = 2;
    int w = (int)(PANEL_WIDTH * scale), h = (int)(PANEL_HEIGHT * scale);
    g_canvas = (canvas_t){calloc((size_t)w * (size_t)h, 4), w, w, h, scale};
    config_default(&g_state.config);
    demo_snapshot(&g_state.snapshot);
    demo_history();
    g_state.now = DEMO_NOW;
    g_state.unix_now = DEMO_UNIX;
    RUN(every_page_in_every_look);
    RUN(pointing_at_anything_works);
    RUN(held_frames_are_complete);
    RUN(a_moving_pointer_draws_two_parts);
    RUN(apps_of_the_previous_page_are_not_shown);
    RUN(apps_are_known_by_their_process);
    RUN(what_is_read_out);
    RUN(small_screens_show_fewer_apps);
    RUN(days_are_marked_by_the_calendar);
    RUN(hairlines_do_not_vanish);
    RUN(extreme_machines);
    RUN(an_app_that_left_is_described_as_nothing);
    RUN(peaks_are_not_smoothed);
    RUN(no_history_yet);
    free(g_canvas.px);
    return report();
}
