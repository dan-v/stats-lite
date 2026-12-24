// The engine on a clock and a machine made up here: the functions below stand in for
// sampler.c and apps.c.
#include "engine.h"
#include "history.h"
#include "test.h"

#include <stdlib.h>
#include <sys/param.h>
#include <unistd.h>

static snapshot_t g_mac;          // what the next readings find
static int g_reads[SRC_COUNT];
static unsigned g_news, g_silent;  // what macOS announces; what returns nothing
static const char *g_busiest = "";
static int g_app_calls, g_closed, g_nobody;  // g_nobody: uses what the page is about
static float g_app_busy;

void sampler_init(snapshot_t *s) { *s = g_mac; }
unsigned sampler_collect(unsigned sources, double now, snapshot_t *s) {
    (void)now;
    for (int i = 0; i < SRC_COUNT; i++) g_reads[i] += sources >> i & 1;
    int pressure = s->mem_pressure;
    *s = g_mac;
    if (!(sources & SOURCE(SRC_MEMORY))) s->mem_pressure = pressure;
    return sources & ~g_silent;
}
unsigned sampler_news(void) { unsigned n = g_news; g_news = 0; return n; }
int apps_top(usage_t by, double now, float busy, float gpu, app_t *out, int max) {
    (void)now, (void)gpu, (void)max;
    g_app_busy = busy;
    out[0] = (app_t){.name = "App", .value = (float)by};
    return ++g_app_calls % 2 == 0 && !g_nobody;  // finds nobody the first time, like the real one
}
int apps_busiest(double now, float busy, char *name, size_t cap, float *cores) {
    (void)now;
    strlcpy(name, g_busiest, cap);
    *cores = busy;
    return g_busiest[0] != 0;
}
void apps_pause(void) {}
void apps_close(void) { g_closed++; }

// ----------------------------------------------------------------------------------------
#define UNIX (60.0 * 29000000)
static double g_now = 1000.3;
static int g_updates, g_alerts[A_COUNT];
static char g_title[64], g_text[128];

static void updated(void) { g_updates++; }
static void alert(alert_t kind, const char *title, const char *text) {
    g_alerts[kind]++;
    strlcpy(g_title, title, sizeof g_title);
    strlcpy(g_text, text, sizeof g_text);
}

static int run(double seconds) {  // returns the number of steps
    int steps = 0;
    for (double end = g_now + seconds; g_now < end; steps++) {
        double wait = engine_step(g_now, UNIX + g_now);
        CHECK(wait >= 0 && wait <= 60);
        g_now += fmax(wait, 0) + 0.02;
    }
    return steps;
}

static void reset(unsigned alerts) {
    config_t c;
    config_default(&c);
    config_parse_tiles(&c, "cpu:both,gpu:both,memory:both");
    c.alerts = alerts;
    engine_configure(&c);
    engine_watch(1, -1);
    engine_conditions(0, 0);
    run(1);
    memset(g_reads, 0, sizeof g_reads);
    memset(g_alerts, 0, sizeof g_alerts);
    g_updates = 0;
}

static void reads_only_what_is_shown(void) {
    reset(0);
    int steps = run(120);
    CHECK(steps >= 59 && steps <= 62);
    CHECK(g_reads[SRC_CPU] >= 59 && g_reads[SRC_CPU] <= 61);
    CHECK(g_reads[SRC_MEMORY] >= 59);
    CHECK(g_reads[SRC_WATTS] >= 3 && g_reads[SRC_WATTS] <= 5);  // no tile: only for the history
    CHECK(!g_reads[SRC_CORES] && !g_reads[SRC_FANS] && !g_reads[SRC_PURGEABLE] && !g_reads[SRC_BATTERY]);
    CHECK(g_updates == steps);
}

static void hidden_means_once_a_minute(void) {
    reset(0);
    engine_watch(0, -1);
    run(1);
    memset(g_reads, 0, sizeof g_reads);
    int steps = run(600);
    CHECK(steps >= 9 && steps <= 11);
    CHECK(g_reads[SRC_CPU] >= 9 && g_reads[SRC_CPU] <= 11);
}

static void low_power_mode_slows_the_beat(void) {
    reset(0);
    engine_conditions(1, 0);
    run(1);
    int before = g_reads[SRC_CPU];
    run(60);
    CHECK_NEAR(g_reads[SRC_CPU] - before, 12, 1);
    engine_conditions(0, 0);
}

static void everybody_sees_the_latest(void) {
    reset(0);
    g_mac.cpu = 0.33f;
    run(3);
    const state_t *s = engine_lock();
    CHECK(s->snapshot.cpu == 0.33f && s->unix_now == UNIX + s->now);
    engine_unlock();
    g_mac.cpu = 0.02f;
}

static void a_page_brings_its_own_sources(void) {
    static const struct { int page; source_t source; } c[] = {
        {M_CPU, SRC_CORES}, {M_GPU, SRC_GPU_TEMP}, {M_MEMORY, SRC_SWAP}, {M_DISK, SRC_PURGEABLE}, {M_DISK, SRC_DRIVES}, {M_POWER, SRC_FANS}, {M_POWER, SRC_POWER_DETAIL},
    };
    config_t config;
    uint16_t closed[SRC_COUNT], open[SRC_COUNT], hidden[SRC_COUNT];
    config_default(&config);
    config_parse_tiles(&config, "cpu:both,gpu:both,memory:both");
    engine_plan(&config, 1, -1, 0, closed);
    engine_plan(&config, 0, M_POWER, 0, hidden);
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        engine_plan(&config, 1, c[i].page, 0, open);
        CHECK(!closed[c[i].source] && !hidden[c[i].source] && open[c[i].source]);
        CHECK(open[SRC_CPU] == 1 && open[SRC_GPU] == 1 && open[SRC_MEMORY] == 1 && open[SRC_NETWORK] == 1 && open[SRC_DISK] == 1);
    }
    engine_plan(&config, 1, -1, 1, open);  // Low Power Mode
    CHECK(closed[SRC_CPU] == 2 && open[SRC_CPU] == 5);
    config.refresh = 1;
    config_parse_tiles(&config, "temperature:both");
    engine_plan(&config, 1, -1, 0, open);
    CHECK(open[SRC_CPU_TEMP] == 5 && open[SRC_CPU] == 30);
    config.refresh = 2;
    engine_plan(&config, 1, -1, 0, open);
    CHECK(open[SRC_CPU_TEMP] == 6);  // with the others, not between them
    engine_plan(&config, 1, -1, 1, open);
    CHECK(open[SRC_CPU_TEMP] == 5);
    config_parse_tiles(&config, "disk:both,battery:both");
    engine_plan(&config, 1, -1, 0, open);
    CHECK(open[SRC_DISK_SPACE] == 60 && !open[SRC_BATTERY]);  // slow, and announced by macOS
}

static void the_panel_gets_its_apps_quickly(void) {
    reset(0);
    engine_watch(1, M_GPU);
    g_app_calls = 0;
    double opened = g_now;
    for (int found = 0; !found && g_now < opened + 5;) {
        double wait = engine_step(g_now, UNIX + g_now);
        const state_t *s = engine_lock();
        CHECK(s->page == M_GPU);
        found = s->apps;
        engine_unlock();
        if (!found) g_now += wait + 0.001;
    }
    CHECK(g_now - opened < 0.6);
    CHECK(engine_lock()->app[0].value == (float)M_GPU);
    engine_unlock();
    engine_watch(1, M_CPU);
    engine_step(g_now, UNIX + g_now);
    CHECK(!engine_lock()->apps_ready);  // the old page's apps are not shown on the new one
    engine_unlock();
    g_closed = 0;
    engine_watch(1, -1);
    run(3);
    CHECK(g_closed > 0);
}

static void nobody_is_an_answer_too(void) {
    reset(0);
    g_nobody = 1;
    engine_watch(1, M_NETWORK);
    engine_step(g_now, UNIX + g_now);
    CHECK(!engine_lock()->apps_ready);  // still measuring
    engine_unlock();
    run(1);
    const state_t *s = engine_lock();
    CHECK(s->apps_ready && !s->apps);
    engine_unlock();
    g_nobody = 0;
    engine_watch(1, -1);
    run(1);
}

// The CPU is read more often than the apps are ranked, whose rates cover the time in between.
static void the_ranking_is_given_the_average_load(void) {
    reset(0);
    engine_watch(1, M_CPU);
    run(3);
    double sum = 0;
    int calls = g_app_calls, ranked = 0;
    for (int i = 0; ranked < 21; i++) {
        g_mac.cpu = i % 2 ? 0.6f : 0.2f;
        g_now += fmax(engine_step(g_now, UNIX + g_now), 0) + 0.001;
        if (g_app_calls == calls) continue;
        calls = g_app_calls;
        if (ranked++) sum += (double)g_app_busy, CHECK(g_app_busy > 2.5f && g_app_busy < 5.5f);
    }
    CHECK_NEAR(sum / 20, 4, 0.3);
    g_mac.cpu = 0.02f;
    engine_watch(1, -1);
    run(1);
}

static void news_is_read_at_once(void) {
    reset(0);
    g_news = SOURCE(SRC_BATTERY);
    engine_step(g_now, UNIX + g_now);
    CHECK(g_reads[SRC_BATTERY] == 1);
}

static void a_busy_minute_is_attributed(void) {
    char name[APP_NAME];
    float cores;
    reset(0);
    g_busiest = "Compiler";
    g_mac.cpu = 0.5f;
    double from = UNIX + g_now;
    run(200);
    CHECK(history_top(from, UNIX + g_now, name, sizeof name, &cores));
    CHECK_STR(name, "Compiler");
    CHECK_NEAR(cores, 5, 0.3);
    g_mac.cpu = 0.02f;
    g_busiest = "";
}

static void the_alert_knows_who_after_a_steady_hour(void) {
    for (int wait = 0; wait < 300; wait += 50) {  // whatever time has passed since the last look
        reset(1u << A_CPU);
        g_busiest = "Export";
        g_mac.cpu = 0.88f;
        run(3600 + wait);
        g_mac.cpu = 1;
        run(500);
        CHECK(g_alerts[A_CPU] == 1);
        CHECK(!strncmp(g_text, "Export is using ", 16));
        g_mac.cpu = 0.02f;
        g_busiest = "";
        run(900);
    }
}

static void alerts_fire_once_and_only_if_wanted(void) {
    reset(1u << A_CPU | 1u << A_BATTERY | 1u << A_HEAT);
    g_mac.mem_pressure = 4;  // nobody asked for this one
    run(90);
    CHECK(!g_alerts[A_MEMORY]);
    g_mac.mem_pressure = 1;

    g_busiest = "Compiler";
    g_mac.cpu = 1;
    run(240);
    CHECK(!g_alerts[A_CPU]);
    run(400);
    CHECK(g_alerts[A_CPU] == 1);
    CHECK_STR(g_text, "Compiler is using 10.0 of 10 cores.");
    g_mac.cpu = 0.02f;
    g_busiest = "";

    g_mac.battery = 0.19f;
    g_mac.plugged_in = 0;
    run(120);
    CHECK(g_alerts[A_BATTERY] == 1);
    CHECK_STR(g_title, "Battery at 19%");
    g_mac.plugged_in = 1;
    engine_conditions(0, 3);
    run(120);
    CHECK(g_alerts[A_HEAT] == 1);
    engine_conditions(0, 0);
}

static void an_idle_gpu_rests_longer_and_longer(void) {
    static const struct { int idle, period, beats; } c[] = {
        {0, 2, 1}, {1, 2, 2}, {2, 2, 3}, {3, 2, 4}, {9, 2, 4}, {1, 1, 2}, {3, 1, 4}, {1, 5, 2}, {3, 5, 2}, {3, 30, 1},
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        for (int beat = 1; beat < c[i].beats; beat++) {
            CHECK(engine_gpu_may_rest(c[i].idle, c[i].period, beat * c[i].period + 0.1));
            CHECK(engine_gpu_may_rest(c[i].idle, c[i].period, beat * c[i].period - 0.1));
        }
        CHECK(!engine_gpu_may_rest(c[i].idle, c[i].period, c[i].beats * c[i].period - 0.1));
    }
    CHECK(!engine_gpu_may_rest(3, 2, 1e9));  // never read so far
}

static int beats_to_gpu(void) {  // from one reading to the next
    int beats = 0;
    for (int before = g_reads[SRC_GPU]; g_reads[SRC_GPU] == before && beats < 20;) beats += run(1) > 0;
    return beats;
}

static void show_tiles(const char *tiles) {
    config_t c;
    config_default(&c);
    config_parse_tiles(&c, tiles);
    c.alerts = 0;
    engine_configure(&c);
}

static void the_gpu_is_read_when_it_may_have_work(void) {
    reset(0);
    g_mac.gpu = 0.5f;
    beats_to_gpu();
    CHECK(beats_to_gpu() == 1);
    g_mac.gpu = 0;
    CHECK(beats_to_gpu() == 1);  // finds it idle for the first time
    for (int i = 2; i < 6; i++) CHECK(beats_to_gpu() == MIN(i, 4));
    g_mac.cpu += 0.04f;
    CHECK(beats_to_gpu() == 4);
    g_mac.cpu += 0.06f;
    CHECK(beats_to_gpu() == 1);
    CHECK(beats_to_gpu() == 4);  // no more than one look at each jump
    g_mac.cpu -= 0.1f;
    CHECK(beats_to_gpu() == 4);
    show_tiles("gpu:both");
    run(1);
    beats_to_gpu();
    CHECK(beats_to_gpu() == 2);  // nobody watches the CPU
    engine_watch(0, -1);
    run(120);
    engine_watch(1, -1);
    CHECK(beats_to_gpu() == 1);  // what was true a minute ago is not repeated
}

static float column(series_t s, int back) {  // of a graph in the menu bar, 0: the newest
    float v[8];
    history_live(s, engine_lock()->now, 2, v, 8);
    engine_unlock();
    return v[7 - back];
}

static void graphs_end_in_a_value(void) {
    g_mac.cpu_temp = 50;
    for (int alone = 0; alone < 2; alone++) {
        reset(0);
        show_tiles(alone ? "gpu:both" : "cpu:both,gpu:both,temperature:both");
        for (int i = 0; i < 20; i++) {
            run(1);
            CHECK(column(H_GPU, 0) == 0);
            CHECK(alone || column(H_TEMPERATURE, 0) == 50);
        }
    }
    show_tiles("cpu:both,temperature:both");
    g_silent = SOURCE(SRC_CPU_TEMP);  // for good
    run(20);
    CHECK(isnan(column(H_TEMPERATURE, 0)));
    g_silent = 0;
}

static void a_missing_value_is_made_up_for(void) {
    reset(0);
    show_tiles("cpu:both");
    g_mac.cpu = 0.02f;
    run(20);
    g_silent = SOURCE(SRC_CPU);
    run(1);
    g_silent = 0;
    g_mac.cpu = 0.04f;
    run(1);
    CHECK(column(H_CPU, 2) == 0.02f && column(H_CPU, 1) == 0.04f && column(H_CPU, 0) == 0.04f);
    g_mac.cpu = 0.02f;
}

static void sleep_ends_what_went_on_before(void) {
    reset(1u << A_CPU);
    g_mac.cpu = 1;
    run(200);
    int before = g_alerts[A_CPU];
    g_now += 3600;
    g_mac.cpu = 0.02f;
    run(200);
    CHECK(g_alerts[A_CPU] == before);
}

static void a_filling_disk_is_asked_what_can_be_freed(void) {
    reset(1u << A_DISK);
    g_mac.disk_total = 100, g_mac.disk_free = 50;
    run(130);
    int asked = g_reads[SRC_PURGEABLE], before = g_alerts[A_DISK];
    g_mac.disk_free = 5;
    run(70);
    CHECK(g_reads[SRC_PURGEABLE] == asked + 1);
    g_mac.disk_unsure = 1;  // the answer takes its time
    run(400);
    CHECK(g_alerts[A_DISK] == before);
    g_mac.disk_purgeable = 40, g_mac.disk_unsure = 0;
    run(400);
    CHECK(g_alerts[A_DISK] == before);
    g_mac.disk_purgeable = 0;
    run(400);
    CHECK(g_alerts[A_DISK] == before + 1);
    g_mac.disk_free = 50;
    run(200);
}

static void nobody_to_tell_means_no_estimate(void) {
    reset(0);
    g_now += 7200;
    g_mac.disk_total = 100, g_mac.disk_free = 5;
    int asked = g_reads[SRC_PURGEABLE];
    run(200);
    CHECK(g_reads[SRC_PURGEABLE] == asked);
    for (int i = 0; i < 3; i++) {  // once an hour, however often the panel is opened
        engine_watch(1, M_CPU);
        run(5);
        engine_watch(1, -1);
        run(700);
        CHECK(g_reads[SRC_PURGEABLE] == asked + 1);
    }
    g_mac.disk_free = 50;
    run(200);
}

static void a_resting_gpu_leaves_no_gap(void) {
    float v[8];
    reset(0);
    g_mac.gpu = 0.01f;
    run(30);
    for (int i = 0; i < 6; i++) {
        run(1.9);
        history_live(H_GPU, g_now, 2, v, 8);
        CHECK(!isnan(v[6]));
        CHECK(!isnan(v[7]) || !isnan(v[6]));
    }
    int cpu = g_reads[SRC_CPU], gpu = g_reads[SRC_GPU];
    run(40);
    CHECK_NEAR(g_reads[SRC_GPU] - gpu, (g_reads[SRC_CPU] - cpu) / 4.0, 1.1);
}

static void one_stuck_program_is_named(void) {
    char name[APP_NAME];
    float cores;
    reset(0);
    g_busiest = "Helper";
    g_mac.cpu = 0.09f;  // of ten cores
    double from = UNIX + g_now;
    run(240);
    CHECK(!history_top(from, UNIX + g_now, name, sizeof name, &cores));  // not worth asking yet
    run(400);
    CHECK(history_top(from, UNIX + g_now, name, sizeof name, &cores));
    CHECK_STR(name, "Helper");
    g_closed = 0;
    g_mac.cpu = 0.02f;
    run(200);
    CHECK(g_closed > 0);  // nobody left to ask about
    g_busiest = "";
}

static void every_alert_has_words(void) {
    for (int i = 0; i < A_COUNT; i++) {
        char title[64] = "", text[128] = "";
        alert_text((alert_t)i, &g_mac, "", 0, title, text);
        CHECK(title[0] && text[0]);
    }
    char title[64], text[128];
    snapshot_t s = {.battery = 0.2f, .battery_minutes = 45, .disk_free = 5000000000, .disk_purgeable = 1000000000};
    alert_text(A_BATTERY, &s, "", 0, title, text);
    CHECK_STR(title, "Battery at 20%");
    CHECK_STR(text, "About 45m left.");
    alert_text(A_DISK, &s, "", 0, title, text);
    CHECK_STR(text, "6.0 GB left.");
}

// ---- What must not happen ----------------------------------------------------------------
static void one_reading_is_not_memory_running_out(void) {
    reset(1u << A_MEMORY);
    config_t c = engine_lock()->config;
    engine_unlock();
    config_parse_tiles(&c, "cpu:both");  // so memory is read every 30 s only
    engine_configure(&c);
    run(60);
    g_now = ceil(g_now / 30) * 30 - 0.5;
    g_mac.mem_pressure = 4;
    run(1);
    g_mac.mem_pressure = 1;
    run(60);
    CHECK(!g_alerts[A_MEMORY]);
}

static void an_alert_switched_on_late_still_comes(void) {
    reset(0);
    g_mac.battery = 0.1f, g_mac.plugged_in = 0;
    run(60);
    config_t c = engine_lock()->config;
    engine_unlock();
    c.alerts = 1u << A_BATTERY;
    engine_configure(&c);
    run(25);
    CHECK(!g_alerts[A_BATTERY]);  // macOS may still be asking for permission
    run(35);
    CHECK(g_alerts[A_BATTERY] == 1);
    g_mac.battery = 0.8f, g_mac.plugged_in = 1;
    run(120);
}

static void a_disk_at_the_limit_is_asked_once(void) {  // the estimate is expensive
    reset(0);
    engine_watch(1, M_CPU);
    run(10);
    g_reads[SRC_PURGEABLE] = 0;
    for (int i = 0; i < 30; i++) g_mac.disk_free = i & 1 ? 13 : 11, run(2);
    CHECK(g_reads[SRC_PURGEABLE] == 1);
    g_mac.disk_free = 50;
    for (int i = 0; i < 10; i++) engine_watch(1, i & 1 ? M_DISK : M_CPU), run(5);  // nor for every visit
    CHECK(g_reads[SRC_PURGEABLE] == 1);
    engine_watch(1, -1);
    run(120);
}

static void traffic_after_a_sleep_counts_in_full(void) {
    reset(0);
    show_tiles("cpu:both");  // so the network is read every 30 s
    g_mac.net_in = 0;
    run(70);
    g_now = ceil(g_now / 60) * 60 + 8 * 3600;
    g_silent = SOURCE(SRC_CPU) | SOURCE(SRC_NETWORK) | SOURCE(SRC_DISK);  // the first one after a pause only takes stock
    run(1);
    g_silent = 0;
    double woke = g_now;
    g_mac.net_in = 1e6f;
    run(90);
    double total = history_total(H_NET_IN, UNIX + woke - 60, UNIX + g_now);
    CHECK(total > 88e6 && total < 92e6);
    g_mac.net_in = 0;
    run(1);
}

static void a_new_network_does_not_count_twice(void) {
    reset(0);
    show_tiles("cpu:both");
    g_mac.net_in = 0;
    run(70);
    g_now = ceil(g_now / 30) * 30 - 1;
    g_silent = SOURCE(SRC_NETWORK);  // another interface: its counters start over
    run(2);
    g_silent = 0;
    double from = g_now;
    g_mac.net_in = 1e6f;
    run(30);
    double total = history_total(H_NET_IN, UNIX + from - 60, UNIX + g_now);
    CHECK(total > 25e6 && total < 33e6);
    g_mac.net_in = 0;
    run(1);
}

static void closing_writes_the_history(void) {
    char path[] = "/tmp/statslite-engine-XXXXXX";
    float avg[1], peak[1];
    close(mkstemp(path));
    config_t c;
    config_default(&c);
    engine_init(&c, path, (engine_events_t){updated, alert});
    g_now = ceil(g_now / 60) * 60;
    run(20);
    engine_close();
    history_open(path);
    history_minutes(H_CPU, UNIX + g_now, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], g_mac.cpu, 1e-3);  // of the minute it ended in
    history_close();
    unlink(path);
}

int main(void) {
    g_mac = (snapshot_t){.cores = 10, .cpu = 0.02f, .has_gpu = 1, .mem_total = 100, .mem_used = 50, .mem_pressure = 1, .disk_total = 100, .disk_free = 50,
                         .has_battery = 1, .battery = 0.8f, .plugged_in = 1, .battery_minutes = -1};
    config_t c;
    config_default(&c);
    config_parse_tiles(&c, "cpu:both,gpu:both,memory:both");
    engine_init(&c, NULL, (engine_events_t){updated, alert});
    RUN(reads_only_what_is_shown);
    RUN(hidden_means_once_a_minute);
    RUN(low_power_mode_slows_the_beat);
    RUN(everybody_sees_the_latest);
    RUN(a_page_brings_its_own_sources);
    RUN(the_panel_gets_its_apps_quickly);
    RUN(nobody_is_an_answer_too);
    RUN(news_is_read_at_once);
    RUN(a_busy_minute_is_attributed);
    RUN(the_alert_knows_who_after_a_steady_hour);
    RUN(alerts_fire_once_and_only_if_wanted);
    RUN(an_idle_gpu_rests_longer_and_longer);
    RUN(the_gpu_is_read_when_it_may_have_work);
    RUN(graphs_end_in_a_value);
    RUN(a_missing_value_is_made_up_for);
    RUN(sleep_ends_what_went_on_before);
    RUN(a_filling_disk_is_asked_what_can_be_freed);
    RUN(nobody_to_tell_means_no_estimate);
    RUN(a_resting_gpu_leaves_no_gap);
    RUN(one_stuck_program_is_named);
    RUN(every_alert_has_words);
    RUN(one_reading_is_not_memory_running_out);
    RUN(an_alert_switched_on_late_still_comes);
    RUN(a_disk_at_the_limit_is_asked_once);
    RUN(the_ranking_is_given_the_average_load);
    RUN(traffic_after_a_sleep_counts_in_full);
    RUN(a_new_network_does_not_count_twice);
    RUN(closing_writes_the_history);
    return report();
}
