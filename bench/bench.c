// What the core costs, without the app: every operation in instructions, and the engine in
// every state on the real clock.
//
//   bench ops               one reading of every source and of a process, one drawing of everything
//   bench engine [seconds]  the engine and what it has drawn, so many seconds in each state (8),
//                           more in the quiet ones
#include "app.h"
#include "demo.h"
#include "history.h"
#include "meter.h"
#include "metric.h"
#include "processes.h"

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

// The cost of a statement. Asking what it cost is itself taken off.
#define ONCE(statement) ({ \
    double zero_ = instructions(), start_ = instructions(); \
    { statement; } \
    instructions() - start_ - (start_ - zero_); \
})

// And its median.
#define ROUNDS 21
#define COST(name, statement) do { \
    double cost_[ROUNDS]; \
    for (int i_ = 0; i_ < ROUNDS; i_++) cost_[i_] = ONCE(statement); \
    qsort(cost_, ROUNDS, sizeof cost_[0], ascending); \
    printf("  %-28s %8.1f k\n", name, cost_[ROUNDS / 2] / 1e3); \
} while (0)

// ---- Single operations -----------------------------------------------------------------
#define SETTLE 40  // a sensor that does not answer is searched for in the first 20 readings, and then only now and then

static void sources(void) {
    static const char *const name[SRC_COUNT] = {
        [SRC_CPU] = "CPU", [SRC_CORES] = "cores", [SRC_GPU] = "GPU", [SRC_MEMORY] = "memory", [SRC_SWAP] = "swap", [SRC_NETWORK] = "network",
        [SRC_DISK] = "disk", [SRC_DISK_SPACE] = "disk space", [SRC_DRIVES] = "external drives", [SRC_WATTS] = "watts", [SRC_CPU_TEMP] = "CPU temperature",
        [SRC_GPU_TEMP] = "GPU temperature", [SRC_FANS] = "fans", [SRC_BATTERY] = "battery", [SRC_POWER_DETAIL] = "battery health and accessories",
    };
    snapshot_t s;
    sampler_init(&s);
    double first[SRC_COUNT] = {0};
    printf("One reading, in thousands of instructions\n");
    for (int i = 0; i < SRC_COUNT; i++) {
        if (!name[i]) continue;  // the estimate of purgeable space happens in the background
        double now = meter_clock();
        first[i] = ONCE(sampler_collect(SOURCE(i), now, &s));
        for (int k = 0; k < SETTLE; k++) sampler_collect(SOURCE(i), now += 1, &s);
        COST(name[i], sampler_collect(SOURCE(i), now += 1, &s));  // a rate needs time to have passed
    }
    printf("The first one, which looks for what it reads later\n");
    for (int i = 0; i < SRC_COUNT; i++)
        if (name[i]) printf("  %-28s %8.1f k\n", name[i], first[i] / 1e3);
}

static void processes(void) {
    static pid_t pid[16384];
    int n = processes_list(pid, 16384), mine = 0, others = 0, of_job = 0;
    job_t job = JOB_NONE;
    use_t use;
    for (int i = 0; i < n; i++) {
        job_t j = process_job(pid[i]);
        if (!process_use(pid[i], j, 0, &use)) continue;
        if (j == JOB_OWN) mine++;
        else others++, of_job = pid[i], job = j;
    }
    printf("Processes: %d, %d can be read by themselves, %d as part of a job\n", n, mine, others);
    COST("list of all", processes_list(pid, 16384));
    COST("one by itself", process_use(getpid(), JOB_OWN, 0, &use));
    if (of_job) COST("one as part of its job", process_use(of_job, job, 0, &use));
}

static void drawing(void) {
    static state_t s;
    config_default(&s.config);
    config_parse_tiles(&s.config, "cpu:both,gpu:both,memory:both");
    demo_snapshot(&s.snapshot);
    demo_history();
    s.now = DEMO_NOW;
    s.unix_now = DEMO_UNIX;

    printf("One drawing, in thousands of instructions\n");
    int k = 0;
#define NEXT (k++, s.now += 2, s.snapshot.cpu = 0.2f + (float)(k % 7) * 0.03f, s.snapshot.gpu = 0.1f + (float)(k % 5) * 0.02f, \
              history_add(H_CPU, s.now, DEMO_UNIX, 2, s.snapshot.cpu), history_add(H_GPU, s.now, DEMO_UNIX, 2, s.snapshot.gpu), history_add(H_MEMORY, s.now, DEMO_UNIX, 2, 0.6f))
    for (int i = 0; i < 20; i++) NEXT, draw_strip(&s);
    COST("menu bar, 3 tiles", NEXT; draw_strip(&s));
    for (s.page = 0; s.page < PAGE_COUNT; s.page++) {
        char name[32];
        s.apps = demo_apps((usage_t)s.page, s.app, APP_ROWS);
        snprintf(name, sizeof name, "panel, %s", metric_name((metric_t)s.page));
        for (int i = 0; i < 20; i++) NEXT, draw_panel(&s, 1);
        COST(name, NEXT; draw_panel(&s, 1));
        for (int i = 0; i < FRAMES; i++) NEXT, draw_panel(&s, 0);
        COST("  only what changed", NEXT; draw_panel(&s, 0));
    }
    printf("  %-28s %8.1f KB\n", "text caches", (double)gfx_cache_bytes() / 1024);
}

// ---- The engine --------------------------------------------------------------------------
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
    config_parse_tiles(&c, "cpu:both,gpu:both,memory:both");
    engine_init(&c, NULL, (engine_events_t){draw_app, NULL});
    engine_start();
    printf("The engine and its drawings, in thousands of instructions per second\n");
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
    if (!strcmp(what, "ops")) return sources(), processes(), drawing(), 0;
    if (!strcmp(what, "engine")) return engine(argc > 2 ? atof(argv[2]) : 8), 0;
    return fprintf(stderr, "usage: bench ops | bench engine [seconds]\n"), 2;
}
