// Whole hours of load, made up here, on Macs of several sizes.
#include "culprit.h"
#include "test.h"

#include <stdint.h>

#define UNIX (60.0 * 29000000)
#define SLOTS 4000

typedef struct { float cores; const char *app; } load_t;

static culprit_t g_c;
static double g_now, g_clock;  // the clock is unix time minus g_now
static int g_cores, g_looks, g_named;
static const char *g_top[SLOTS];  // by minute since UNIX
static uint32_t g_seed;

static float noise(void) {  // -1 .. 1
    g_seed = g_seed * 1664525 + 1013904223;
    return (float)(g_seed >> 8) / (float)(1 << 23) - 1;
}

static void start(int cores) {
    memset(&g_c, 0, sizeof g_c);
    memset(g_top, 0, sizeof g_top);
    g_now = 1000.3;
    g_clock = UNIX - 1000;
    g_cores = cores;
    g_looks = g_named = 0;
    g_seed = 1;
}

// One reading, and the look if one is due.
static void step(double span, load_t l) {
    g_now += span;
    double unix_now = g_clock + g_now;
    if (!culprit_reading(&g_c, g_now, unix_now, span, l.cores / (float)g_cores, g_cores)) return;
    g_looks++;
    CHECK(culprit_busy(&g_c, g_now) >= 0);
    char name[APP_NAME];
    float cores = culprit_busy(&g_c, g_now) * 0.8f;
    strlcpy(name, l.app, sizeof name);
    int minutes = culprit_answer(&g_c, g_now, unix_now, name, &cores);
    CHECK_STR(name, l.app);
    CHECK(minutes >= 0 && minutes <= 7);
    int64_t minute = (int64_t)(unix_now / 60) - (int64_t)(UNIX / 60);
    for (int i = 1; i <= minutes; i++) {
        g_named++;
        if (minute - i >= 0 && minute - i < SLOTS) g_top[minute - i] = l.app;
    }
}

static int run(double minutes, double every, load_t (*load)(double t)) {  // returns the looks
    int before = g_looks;
    double from = g_now;
    while (g_now < from + minutes * 60) step(every, load(g_now - from));
    return g_looks - before;
}

static load_t idle(double t) { (void)t; return (load_t){0.35f + 0.2f * noise(), "WindowServer"}; }
static load_t stuck(double t) { (void)t; return (load_t){1.05f + 0.08f * noise(), "Stuck"}; }
static load_t steady(double t) { (void)t; return (load_t){4 + 0.8f * noise(), "Export"}; }
static load_t compile(double t) {  // the linker, now and then
    return (load_t){(float)g_cores * (0.85f + 0.1f * noise()), fmod(t, 600) < 500 ? "clang" : "ld"};
}
static load_t bursty(double t) { return (load_t){fmod(t, 90) < 25 ? 6 : 0.4f, fmod(t, 180) < 90 ? "Browser" : "Mail"}; }
static load_t light_bursts(double t) { return (load_t){fmod(t, 20) < 10 ? 1.6f : 0.3f, "Browser"}; }
static load_t two_in_turn(double t) { return (load_t){1.1f + 0.1f * noise(), fmod(t, 120) < 60 ? "Music" : "Chat"}; }

static void an_idle_mac_is_left_alone(void) {
    static const int cores[] = {8, 10, 14};
    for (int i = 0; i < 3; i++) {
        start(cores[i]);
        CHECK(run(180, 2, idle) == 0);
        CHECK(run(180, 60, idle) == 0);
        CHECK(run(180, 2, light_bursts) == 0);
        CHECK(!g_c.asking);
    }
}

static void a_stuck_core_gets_a_name(void) {
    static const int cores[] = {8, 10, 14};
    static const double every[] = {1, 2, 5, 30, 60};
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 5; k++) {
            start(cores[i]);
            int looks = run(60, every[k], stuck);
            CHECK(looks >= 12 && looks <= 16);
            CHECK(g_c.asking);
            CHECK(!g_top[2] && g_top[9]);  // five minutes to be sure, one or two for the answer
            for (int m = 9; m < 53; m++) CHECK(g_top[m] && !strcmp(g_top[m], "Stuck"));
            looks = run(60, every[k], idle);
            CHECK(looks <= 2);
            CHECK(!g_c.asking);
        }
}

static void a_steady_load_is_asked_about_less_and_less(void) {
    start(10);
    double at[6];
    for (int n = 0; n < 6;) {
        int before = g_looks;
        step(2, steady(0));
        if (g_looks > before) at[n++] = g_now;
    }
    CHECK(at[1] - at[0] >= 30 && at[1] - at[0] <= 92);
    CHECK_NEAR(at[2] - at[1], 60, 2.1);
    CHECK_NEAR(at[3] - at[2], 120, 2.1);
    CHECK_NEAR(at[4] - at[3], 300, 2.1);
    CHECK_NEAR(at[5] - at[4], 300, 2.1);
    CHECK(run(60, 2, steady) <= 13);
}

static void every_minute_in_between_is_named(void) {
    start(10);
    run(60, 2, steady);
    for (int m = 0; m < 53; m++) CHECK(g_top[m]);
    CHECK(g_named <= 60);  // and none of them twice
}

static void a_change_is_noticed_within_two_minutes(void) {
    start(10);
    run(40, 2, steady);
    int minute = (int)((g_now + g_clock - UNIX) / 60);
    CHECK(run(3, 2, compile) >= 2);
    CHECK(g_top[minute + 1] && !strcmp(g_top[minute + 1], "clang"));
    CHECK(run(2, 2, idle) >= 1);  // the last answer, for the minute it ended in
    CHECK(!g_c.asking);
}

static void a_load_that_comes_and_goes(void) {
    start(10);
    int looks = run(60, 2, bursty);
    CHECK(looks > 0 && looks <= 81);
    start(10);
    looks = run(60, 2, compile);
    CHECK(looks >= 13 && looks <= 40);
    start(10);
    CHECK(run(60, 2, two_in_turn) <= 16);  // too little to ask every minute
}

static int answer(culprit_t *c, double now, const char *app, float cores, char name[APP_NAME], float *got) {
    strlcpy(name, app, APP_NAME);
    *got = cores;
    return culprit_answer(c, now, UNIX + now - 100, name, got);
}

static void who_has_quit_is_remembered_once(void) {
    culprit_t c = {0};
    char name[APP_NAME];
    float cores;
    double now = 100;
    CHECK(culprit_reading(&c, now, UNIX, 60, 0.4f, 10));
    CHECK(answer(&c, now, "Old", 9, name, &cores) == 0);
    culprit_reading(&c, now += 60, UNIX + 60, 60, 0.4f, 10);
    CHECK(answer(&c, now, "Export", 3.8f, name, &cores) == 1);
    CHECK_STR(name, "Export");
    culprit_reading(&c, now += 60, UNIX + 120, 60, 0.4f, 10);
    CHECK(answer(&c, now, "Export", 3.8f, name, &cores) == 1);
    culprit_reading(&c, now += 60, UNIX + 180, 60, 0.4f, 10);
    CHECK(culprit_reading(&c, now += 60, UNIX + 240, 60, 0.02f, 10));  // it finished and quit
    CHECK(answer(&c, now, "WindowServer", 0.2f, name, &cores) == 2);
    CHECK_STR(name, "Export");
    CHECK_NEAR(cores, 1.9, 0.01);  // of the 2.1 in use on average
    CHECK(!c.asking);

    c = (culprit_t){0};
    culprit_reading(&c, now, UNIX, 60, 0.4f, 10);
    answer(&c, now, "", 0, name, &cores);
    culprit_reading(&c, now += 60, UNIX + 60, 60, 0.4f, 10);
    answer(&c, now, "Export", 3.8f, name, &cores);
    for (int i = 0; i < 3; i++) {  // the load stays, and nobody explains it
        culprit_reading(&c, now += 60, UNIX + 120 + 60 * i, 60, 0.4f, 10);
        answer(&c, now, "WindowServer", 0.2f, name, &cores);
        CHECK_STR(name, i ? "WindowServer" : "Export");
    }
}

static void nobody_found_names_nothing(void) {
    culprit_t c = {0};
    char name[APP_NAME];
    float cores;
    CHECK(culprit_reading(&c, 100, UNIX, 60, 1, 10));
    CHECK_NEAR(culprit_busy(&c, 100), 10 * (1 - exp(-2)), 1e-3);  // smoothed, in cores
    CHECK(culprit_reading(&c, 101, UNIX + 1, 1, 1, 10) && !c.asking);  // until it has been answered
    CHECK(answer(&c, 101, "Somebody", 9, name, &cores) == 0);         // the first look only takes stock
    CHECK(c.asking);
    CHECK_NEAR(culprit_busy(&c, 101), 0, 1e-6);
    CHECK(!culprit_reading(&c, 131, UNIX + 31, 30, 1, 10));
    CHECK(culprit_reading(&c, 161, UNIX + 61, 30, 0.5f, 10));
    CHECK_NEAR(culprit_busy(&c, 161), 7.5, 1e-3);
    CHECK(answer(&c, 161, "", 0, name, &cores) == 0);
    CHECK(culprit_reading(&c, 221, UNIX + 121, 60, 0.5f, 10));  // and the next one is soon
    CHECK(answer(&c, 221, "Somebody", 5, name, &cores) == 1);
}

static void sleep_starts_over(void) {
    start(10);
    run(30, 2, steady);
    int named = g_named, minute = (int)((g_now + g_clock - UNIX) / 60);
    step(8 * 3600, (load_t){4, "Export"});
    CHECK(g_named == named);  // nobody is blamed for the night
    run(10, 2, steady);
    for (int m = minute + 1; m < minute + 480; m++) CHECK(!g_top[m]);
    CHECK(g_top[minute + 482]);

    start(10);
    run(4, 2, stuck);
    step(3600, (load_t){1.05f, "Stuck"});
    CHECK(run(4, 2, stuck) == 0);  // the time asleep does not count
    CHECK(run(3, 2, stuck) > 0);
}

static void a_clock_that_is_set(void) {
    static const double by[] = {-3600, -60, -1, 1, 60, 3600, 86400 * 30.0, -86400 * 30.0};
    for (int i = 0; i < 8; i++) {
        start(10);
        run(30, 2, steady);
        int named = g_named;
        g_clock += by[i];
        int looks = run(30, 2, steady);
        CHECK(looks >= 5 && looks <= 8);
        CHECK(g_named - named >= 25 && g_named - named <= 36);
    }
}

int main(void) {
    RUN(an_idle_mac_is_left_alone);
    RUN(a_stuck_core_gets_a_name);
    RUN(a_steady_load_is_asked_about_less_and_less);
    RUN(every_minute_in_between_is_named);
    RUN(a_change_is_noticed_within_two_minutes);
    RUN(a_load_that_comes_and_goes);
    RUN(who_has_quit_is_remembered_once);
    RUN(nobody_found_names_nothing);
    RUN(sleep_starts_over);
    RUN(a_clock_that_is_set);
    return report();
}
