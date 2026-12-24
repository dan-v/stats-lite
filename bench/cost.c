// Whether the core has become dearer: `make cost` compares it with bench/cost.txt, and CI does so
// on every push. The Macs there are virtual and shared, so nothing is measured. The real engine,
// history, ranking and drawing run on a clock and a machine made up here, and what they do is
// counted, which gives the same numbers every time:
//
//   blocks     of our own code that ran. The compiler puts a call at the start of each, see
//              COSTFLAGS in the Makefile.
//   readings   what the questions to the kernel cost on an M1 Pro, in thousands of
//              instructions, by the table in BENCHMARKS.md. How many there are is counted.
//   processes  that were asked for what they use.
//
// All per second. What it cannot see is what one question costs, and AppKit: for those there are
// `make bench` and bench/rivals.py.
//
//   cost bench/cost.txt           exits with 1 if something costs a tenth more than it says there
//   cost bench/cost.txt --accept  writes down what it costs now
#include "app.h"
#include "demo.h"
#include "gpuclients.h"
#include "history.h"
#include "metric.h"
#include "netclients.h"
#include "processes.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/param.h>

// ---- Counting --------------------------------------------------------------------------
static double g_blocks, g_readings, g_processes;

void __sanitizer_cov_trace_pc_guard_init(uint32_t *start, uint32_t *stop);  // no header has these
void __sanitizer_cov_trace_pc_guard(uint32_t *guard);
void __sanitizer_cov_trace_pc_guard_init(uint32_t *start, uint32_t *stop) { (void)start, (void)stop; }
void __sanitizer_cov_trace_pc_guard(uint32_t *guard) { (void)guard, g_blocks++; }

// ---- The machine, in place of sampler.c, processes.c, gpuclients.c and netclients.c ------
#define PROCESSES 500
#define BUSY 20         // so many of them do something all the time
#define CORES_EACH 0.05
static const double kReading[SRC_COUNT] = {
    [SRC_CPU] = 8, [SRC_CORES] = 41, [SRC_GPU] = 181, [SRC_MEMORY] = 16, [SRC_SWAP] = 2, [SRC_NETWORK] = 7, [SRC_DISK] = 53, [SRC_DISK_SPACE] = 10,
    [SRC_PURGEABLE] = 90000, [SRC_DRIVES] = 83, [SRC_WATTS] = 34, [SRC_CPU_TEMP] = 136, [SRC_GPU_TEMP] = 34, [SRC_FANS] = 68, [SRC_BATTERY] = 111, [SRC_POWER_DETAIL] = 111,
};
static double g_now = DEMO_NOW;
static double g_hog, g_hog_cpu;  // cores the last process uses, and what it has used
static int g_still;              // nothing changes, and the GPU has nothing to do

static float wobble(void) {  // 0.8 .. 1.2, the same ones in every run
    static uint32_t seed = 1;
    if (g_still) return 1;
    seed = seed * 1664525u + 1013904223u;
    return 0.8f + 0.4f * (float)(seed >> 8) / (float)(1 << 24);
}

void sampler_init(snapshot_t *s) { demo_snapshot(s); }
unsigned sampler_news(void) { return 0; }
unsigned sampler_collect(unsigned sources, double now, snapshot_t *s) {  // every number moves, so every picture changes
    (void)now;
    for (int i = 0; i < SRC_COUNT; i++) g_readings += sources >> i & 1 ? kReading[i] : 0;
    demo_snapshot(s);
    s->cpu = (float)(BUSY * CORES_EACH + g_hog) / (float)s->cores * (1 + (wobble() - 1) / 4);
    float *const part[] = {&s->gpu, &s->watts, &s->cpu_temp, &s->gpu_temp, &s->fan_rpm[0], &s->fan_rpm[1]};
    for (size_t i = 0; i < sizeof part / sizeof part[0]; i++) *part[i] *= wobble();
    for (int i = 0; i < s->cores; i++) s->core[i] *= wobble();
    double *const rate[] = {&s->net_in, &s->net_out, &s->disk_read, &s->disk_write};
    for (size_t i = 0; i < sizeof rate / sizeof rate[0]; i++) *rate[i] *= wobble();
    s->mem_used = (uint64_t)((double)s->mem_used * (3 + wobble()) / 4);
    if (g_still) s->gpu = 0;
    return sources;
}

int processes_list(pid_t *out, int max) {
    int n = MIN(PROCESSES, max);
    for (int i = 0; i < n; i++) out[i] = 100 + i;
    return n;
}
job_t process_job(pid_t pid) { return pid % 4 ? JOB_OWN : (job_t)pid; }
int process_use(pid_t pid, job_t job, int energy, use_t *out) {
    (void)job;
    int i = pid - 100;
    double cpu = i < BUSY ? CORES_EACH * g_now : i == PROCESSES - 1 ? g_hog_cpu : 0;
    g_processes++;
    *out = (use_t){.cpu = cpu, .energy = energy ? 1 + cpu * 2 : 0, .read = cpu * 1e6, .memory = 1e7 + 1e6 * i};
    return 1;
}
int process_name(pid_t pid, char *out, size_t cap) {  // some have helpers
    snprintf(out, cap, "App %d", (pid - 100) % 300);
    return pid < 400;
}
pid_t process_responsible(pid_t pid) { return 100 + (pid - 100) % 300; }

int gpu_clients(double now, float use, gpu_client_t *out, int max) {
    (void)now, (void)max;
    for (int i = 0; i < 8; i++) out[i] = (gpu_client_t){100 + i, use / 8};
    return 8;
}
void gpu_clients_close(void) {}
int net_clients(double now, net_client_t *out, int max) {
    (void)now, (void)max;
    for (int i = 0; i < 8; i++) out[i] = (net_client_t){100 + i, 1e5f * wobble(), 1e4f};
    return 8;
}
void net_clients_close(void) {}

// ---- What is counted -------------------------------------------------------------------
static void run(double seconds) {
    for (double end = g_now + seconds; g_now < end;) {
        double wait = MAX(engine_step(g_now, DEMO_UNIX + g_now - DEMO_NOW), 0) + 0.002;
        g_now += wait;
        g_hog_cpu += g_hog * wait;
    }
}

typedef struct { char name[32]; double cost[3]; } row_t;  // blocks, readings, processes
#define MAX_ROWS 16
static row_t g_row[MAX_ROWS];
static int g_rows;

static void count(const char *name, int visible, int page, double settle, double seconds) {
    row_t *r = &g_row[g_rows++];
    engine_watch(visible, page);
    run(settle);  // the first time costs more: text is drawn, processes are named
    g_blocks = g_readings = g_processes = 0;
    run(seconds);
    strlcpy(r->name, name, sizeof r->name);
    const double cost[] = {g_blocks, g_readings, g_processes};
    for (int i = 0; i < 3; i++) r->cost[i] = cost[i] / seconds;
}

static void count_all(void) {
    config_t c;
    config_default(&c);
    config_parse_tiles(&c, "cpu:both,gpu:both,memory:both");
    engine_init(&c, NULL, (engine_events_t){draw_app, NULL});
    demo_history();
    count("menu-bar", 1, -1, 600, 3600);
    count("hidden", 0, -1, 600, 3600);
    for (int page = 0; page < PAGE_COUNT; page++) {
        char name[32];
        snprintf(name, sizeof name, "panel-%s", metric_key((metric_t)page));
        count(name, 1, page, 120, 120);
    }
    g_still = 1;
    count("panel-still", 1, M_DISK, 600, 120);  // the graphs move on, and nothing else is drawn
    count("menu-bar-still", 1, -1, 600, 3600);
    g_still = 0;
    g_hog = 12.5;  // an app keeps most of the cores busy, and the history wants to know who
    count("menu-bar-busy", 1, -1, 600, 3600);
}

// ---- Against what is written down --------------------------------------------------------
#define MORE 1.1
static const char *const kKind[] = {"blocks", "readings", "processes"};

static int compare(const char *path) {
    row_t was;
    int seen = 0, dearer = 0, cheaper = 0;
    char line[256];
    FILE *f = fopen(path, "r");
    if (!f) return perror(path), 1;
    printf("%-16s %10s %10s %10s   per second\n", "", kKind[0], kKind[1], kKind[2]);
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || sscanf(line, "%31s %lf %lf %lf", was.name, &was.cost[0], &was.cost[1], &was.cost[2]) != 4) continue;
        const row_t *r = g_row;
        while (r < g_row + g_rows && strcmp(r->name, was.name)) r++;
        if (r == g_row + g_rows) { printf("%-16s is not counted any more\n", was.name), dearer++; continue; }
        seen++;
        printf("%-16s %10.0f %10.1f %10.2f\n", r->name, r->cost[0], r->cost[1], r->cost[2]);
        for (int i = 0; i < 3; i++) {
            if (fabs(r->cost[i] - was.cost[i]) < 0.02) continue;  // rounding
            int more = r->cost[i] > was.cost[i] * MORE, less = r->cost[i] * MORE < was.cost[i];
            if (more || less) printf("%-16s %s: %s, %.2f instead of %.2f\n", "", more ? "DEARER" : "cheaper", kKind[i], r->cost[i], was.cost[i]);
            dearer += more, cheaper += less;
        }
    }
    fclose(f);
    if (seen < g_rows) printf("%d of %d are not in %s\n", g_rows - seen, g_rows, path), dearer++;
    if (dearer || cheaper) printf("If that is meant to be so, write it down: make cost-accept\n");
    return dearer > 0;
}

static int accept_all(const char *path) {
    FILE *f = fopen(path, "w");
    if (!f) return perror(path), 1;
    fprintf(f, "# What the core costs per second, counted by bench/cost.c. Written by `make cost-accept`.\n# %-14s %10s %10s %10s\n", "", kKind[0], kKind[1], kKind[2]);
    for (const row_t *r = g_row; r < g_row + g_rows; r++) fprintf(f, "%-16s %10.0f %10.1f %10.2f\n", r->name, r->cost[0], r->cost[1], r->cost[2]);
    return fclose(f) != 0;
}

int main(int argc, char **argv) {
    if (argc < 2) return fprintf(stderr, "usage: cost bench/cost.txt [--accept]\n"), 2;
    setenv("TZ", "UTC", 1);
    count_all();
    return argc > 2 ? accept_all(argv[1]) : compare(argv[1]);
}
