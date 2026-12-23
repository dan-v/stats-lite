#include "engine.h"

#include "format.h"
#include "history.h"
#include "metric.h"
#include "schedule.h"

#include <mach/mach.h>
#include <math.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/param.h>
#include <time.h>

#define BUSY 0.15f          // of all cores; from here on we want to know who it is
#define QUIET 0.10f
#define STUCK 0.8f          // cores; as much as one busy program, which matters if it goes on
#define STUCK_SECONDS 300
#define LONG_GAP 150         // seconds between two steps: the Mac has slept
#define APPS_PERIOD 2       // seconds
#define GPU_IDLE 0.03f
#define SECOND_LOOK 0.25    // the first reading of a rate is only a start; do not make people wait for the second

static os_unfair_lock g_lock = OS_UNFAIR_LOCK_INIT;
static state_t g_state;     // guarded by the lock

// Set by other threads, guarded by the lock as well.
static struct { config_t config; int visible, page, low_power, heat, changed; } g_wish = {.visible = 1, .page = -1};

// Everything below belongs to the engine's thread.
static engine_events_t g_events;
static snapshot_t g_latest;
static schedule_t g_schedule;
static double g_read[SRC_COUNT];  // when each source was last read, 0: never
static int g_page = -1, g_heat;
static unsigned g_alerts;         // the ones the user wants
static int g_gpu_rested, g_disk_low;
static double g_stepped;          // the previous step
static double g_apps_at;
static int g_apps_round;
static alert_state_t g_alert[A_COUNT];
static float g_cpu;               // smoothed over half a minute
static double g_calm;             // when it was last less than one busy program
static double g_busy;             // seconds of CPU used since g_busy_since
static double g_busy_since;
static int64_t g_asked;           // minute in which we last asked who that was, 0: not asking

// ---- What to read, and how often -----------------------------------------------------
static const uint8_t kSource[M_COUNT] = {
    [M_CPU] = SRC_CPU,       [M_GPU] = SRC_GPU,         [M_MEMORY] = SRC_MEMORY,        [M_NETWORK] = SRC_NETWORK,
    [M_DISK] = SRC_DISK_SPACE, [M_POWER] = SRC_WATTS,   [M_TEMPERATURE] = SRC_CPU_TEMP, [M_BATTERY] = SRC_COUNT,
};

static void at_least(uint16_t *period, int seconds) {
    if (!*period || *period > seconds) *period = (uint16_t)seconds;
}

void engine_plan(const config_t *c, int visible, int page, int low_power, uint16_t period[SRC_COUNT]) {
    memset(period, 0, SRC_COUNT * sizeof *period);
    // The history has no gaps, whatever is on screen, and the alerts keep watching.
    static const uint8_t always[] = {SRC_CPU, SRC_GPU, SRC_MEMORY, SRC_NETWORK, SRC_DISK, SRC_WATTS, SRC_CPU_TEMP};
    for (size_t i = 0; i < sizeof always; i++) period[always[i]] = visible ? 30 : 60;
    period[SRC_DISK_SPACE] = 60;
    if (!visible) return;

    int beat = low_power ? MAX(c->refresh, 5) : c->refresh;
    for (int i = 0; i < c->tiles; i++) {
        metric_t m = c->tile[i].metric;
        if (m == M_BATTERY || m == M_DISK) continue;  // macOS tells us; and it changes slowly
        at_least(&period[kSource[m]], m == M_TEMPERATURE ? MAX(beat, 5) : beat);
    }
    if (page < 0) return;
    // The panel shows every metric at the top, and one of them in detail.
    at_least(&period[SRC_CPU], 1);
    at_least(&period[SRC_GPU], 1);
    at_least(&period[SRC_MEMORY], 1);
    at_least(&period[SRC_NETWORK], 1);
    at_least(&period[SRC_DISK], 1);
    at_least(&period[SRC_WATTS], 2);
    at_least(&period[SRC_DISK_SPACE], 2);
    switch (page) {
    case M_CPU: period[SRC_CORES] = 1; at_least(&period[SRC_CPU_TEMP], 2); break;
    case M_GPU: period[SRC_GPU_TEMP] = 2; break;
    case M_MEMORY: period[SRC_SWAP] = 2; break;
    case M_DISK: period[SRC_PURGEABLE] = 600; break;
    case M_POWER: period[SRC_FANS] = 4; period[SRC_POWER_DETAIL] = 60; break;
    default: break;
    }
}

// Asking for the GPU's load costs more than everything else the tiles need. While it has
// nothing to do, every other beat will do.
int engine_gpu_may_rest(float load, int period, double since_read) {
    return period <= 5 && load < GPU_IDLE && since_read < 1.5 * period;
}

static int disk_low(void) { return g_latest.disk_total && (double)g_latest.disk_free < 0.12 * (double)g_latest.disk_total; }

static void replan(double now) {
    uint16_t period[SRC_COUNT];
    engine_plan(&g_state.config, g_wish.visible, g_wish.page, g_wish.low_power, period);
    g_disk_low = disk_low();
    if (g_disk_low) at_least(&period[SRC_PURGEABLE], 3600);  // before we worry anybody
    for (int i = 0; i < SRC_COUNT; i++) schedule_set(&g_schedule, i, period[i]);
    if (g_wish.page != g_page) {
        g_page = g_wish.page;
        g_apps_round = 0;
        g_apps_at = now;
        g_state.apps = g_state.apps_ready = 0;
    }
    g_alerts = g_state.config.alerts;
    g_state.page = g_page;
    g_state.heat = g_heat = g_wish.heat;
    g_wish.changed = 0;
}

// ---- History -------------------------------------------------------------------------
static void record(unsigned done, double now, double unix_now) {
    const snapshot_t *s = &g_latest;
    const struct { source_t source; series_t series; double value; } r[] = {
        {SRC_CPU, H_CPU, s->cpu},           {SRC_CPU, H_CPU_SYSTEM, s->cpu_system}, {SRC_GPU, H_GPU, s->gpu},
        {SRC_MEMORY, H_MEMORY, metric_fraction(M_MEMORY, s)},
        {SRC_NETWORK, H_NET_IN, s->net_in}, {SRC_NETWORK, H_NET_OUT, s->net_out},   {SRC_DISK, H_DISK_READ, s->disk_read},
        {SRC_DISK, H_DISK_WRITE, s->disk_write}, {SRC_WATTS, H_POWER, s->watts},    {SRC_CPU_TEMP, H_TEMPERATURE, s->cpu_temp},
    };
    for (size_t i = 0; i < sizeof r / sizeof r[0]; i++) {
        if (!(done & SOURCE(r[i].source))) continue;
        double span = now - g_read[r[i].source];  // a reading stands for the time since the last one
        history_add(r[i].series, now, unix_now, g_read[r[i].source] > 0 && span < LONG_GAP ? span : 1, (float)r[i].value);
    }
}

static void note_cpu(double now) {
    double span = g_read[SRC_CPU] > 0 ? now - g_read[SRC_CPU] : 1;
    g_cpu += (g_latest.cpu - g_cpu) * (float)(1 - exp(-span / 30));
    if (g_cpu * (float)g_latest.cores < STUCK) g_calm = now;
    g_busy += g_latest.cpu * g_latest.cores * MIN(span, LONG_GAP);
}

// While the machine is busy, or one program has been for minutes, ask once a minute who it
// was, for the graph's captions.
static void attribute(double now, double unix_now) {
    char name[APP_NAME];
    float cores;
    int64_t minute = (int64_t)(unix_now / 60);
    int stuck = now - g_calm >= STUCK_SECONDS;
    if (!g_asked && g_cpu < BUSY && !stuck) return;
    if (g_asked == minute) return;
    double dt = now - g_busy_since;
    int known = apps_busiest(now, (float)(g_busy / MAX(dt, 0.1)), name, sizeof name, &cores) && g_asked;
    if (known) {  // the minute that has just ended
        os_unfair_lock_lock(&g_lock);
        history_set_top(unix_now - 60, name, cores);
        os_unfair_lock_unlock(&g_lock);
    }
    g_busy = 0;
    g_busy_since = now;
    g_asked = g_cpu < QUIET && !stuck ? 0 : minute;
}

// ---- Alerts --------------------------------------------------------------------------
void alert_text(alert_t kind, const snapshot_t *s, const char *top, float cores, char title[64], char text[128]) {
    char a[FMT_CAP], b[FMT_CAP];
    switch (kind) {
    case A_CPU:
        strlcpy(title, "The CPU has been busy for 5 minutes", 64);
        if (top[0]) snprintf(text, 128, "%s is using %.1f of %d cores.", top, (double)cores, s->cores);
        else strlcpy(text, "Open the panel to see who uses it.", 128);
        break;
    case A_MEMORY:
        strlcpy(title, "Memory is running out", 64);
        strlcpy(text, "Apps may slow down. Open the panel to see who uses the most.", 128);
        break;
    case A_DISK:
        fmt_bytes(a, (double)(s->disk_free + s->disk_purgeable));
        strlcpy(title, "The startup disk is almost full", 64);
        snprintf(text, 128, "%s left.", a);
        break;
    case A_BATTERY:
        fmt_percent(a, s->battery);
        snprintf(title, 64, "Battery at %s", a);
        if (s->battery_minutes > 0) fmt_duration(b, s->battery_minutes * 60);
        snprintf(text, 128, s->battery_minutes > 0 ? "About %s left." : "Time to plug in.", b);
        break;
    default:
        strlcpy(title, "Your Mac is running hot", 64);
        strlcpy(text, "macOS is slowing it down until it has cooled off.", 128);
    }
}

static void watch(unsigned done, double now, double unix_now) {
    const snapshot_t *s = &g_latest;
    double free = s->disk_total ? (double)(s->disk_free + s->disk_purgeable) / (double)s->disk_total : 1;
    // A rule waits for its reading. The disk's waits for the first estimate of what can be freed, too.
    const struct { int on, off; double hold; unsigned source; } rule[A_COUNT] = {
        [A_CPU] = {g_cpu > 0.9f, g_cpu < 0.7f, 300, SOURCE(SRC_CPU)},
        [A_MEMORY] = {s->mem_pressure >= 4, s->mem_pressure < 2, 10, SOURCE(SRC_MEMORY)},
        [A_DISK] = {free < 0.1 && g_read[SRC_PURGEABLE] > 0, free > 0.12, 120, SOURCE(SRC_DISK_SPACE)},
        [A_BATTERY] = {s->has_battery && !s->plugged_in && s->battery <= 0.2f, s->plugged_in || s->battery > 0.25f, 0},
        [A_HEAT] = {g_heat >= 2, g_heat < 1, 60},
    };
    for (int i = 0; i < A_COUNT; i++) {
        if (!(g_alerts & 1u << i)) { g_alert[i] = (alert_state_t){0}; continue; }  // switched on later, it starts afresh
        if (rule[i].source && !(done & rule[i].source)) continue;
        if (!alert_update(&g_alert[i], rule[i].on, rule[i].off, rule[i].hold, now)) continue;
        if (!g_events.alert) continue;
        char title[64], text[128], top[APP_NAME] = "";
        float cores = 0;
        if (i == A_CPU) history_top(unix_now - 300, unix_now, top, sizeof top, &cores);
        alert_text((alert_t)i, s, top, cores, title, text);
        g_events.alert((alert_t)i, title, text);
    }
}

// ---- The beat ------------------------------------------------------------------------
// After a sleep nothing that went on before it counts any more.
static void wake_up(double now) {
    for (int i = 0; i < A_COUNT; i++) g_alert[i].since = 0;
    g_cpu = 0;
    g_calm = now;
    g_asked = 0;
}

double engine_step(double now, double unix_now) {
    if (now - g_stepped > LONG_GAP) wake_up(now);
    g_stepped = now;
    os_unfair_lock_lock(&g_lock);
    if (g_wish.changed) replan(now);
    os_unfair_lock_unlock(&g_lock);

    unsigned due = schedule_due(&g_schedule, now) | sampler_news();
    // A resting GPU keeps its last value, or its graph would have a gap at the end.
    g_gpu_rested = !g_gpu_rested && g_page < 0 && due & SOURCE(SRC_GPU) && engine_gpu_may_rest(g_latest.gpu, g_schedule.period[SRC_GPU], now - g_read[SRC_GPU]);
    if (g_gpu_rested) due &= ~SOURCE(SRC_GPU);
    int apps_due = g_page >= 0 && now >= g_apps_at;
    if (apps_due && g_apps_round == 1 && g_page == M_CPU) due |= SOURCE(SRC_CORES);
    unsigned done = due ? sampler_collect(due, now, &g_latest) : 0;
    if (g_gpu_rested) due |= SOURCE(SRC_GPU), done |= SOURCE(SRC_GPU);
    if (done & SOURCE(SRC_CPU)) note_cpu(now);

    app_t app[APP_ROWS];
    int apps = 0;
    if (apps_due) {
        apps = apps_top((usage_t)g_page, now, g_latest.cpu * (float)g_latest.cores, g_latest.gpu, app, APP_ROWS);
        g_apps_at = g_apps_round++ == 0 ? now + SECOND_LOOK : (floor(now / APPS_PERIOD) + 1) * APPS_PERIOD;
    }

    os_unfair_lock_lock(&g_lock);
    if (disk_low() != g_disk_low) g_wish.changed = 1;  // time to ask what could be freed
    record(done, now, unix_now);
    g_state.now = now;
    g_state.unix_now = unix_now;
    g_state.snapshot = g_latest;
    if (apps_due) {
        memcpy(g_state.app, app, (size_t)apps * sizeof *app);
        g_state.apps = apps;
        g_state.apps_ready = apps > 0 || g_apps_round > 1;
    }
    os_unfair_lock_unlock(&g_lock);
    for (int i = 0; i < SRC_COUNT; i++)
        if (due & SOURCE(i)) g_read[i] = now;

    if (done & SOURCE(SRC_CPU)) attribute(now, unix_now);
    if (g_page < 0) g_asked ? apps_pause() : apps_close();
    watch(done, now, unix_now);
    if ((done || apps_due) && g_events.updated) g_events.updated(done);

    double wait = schedule_wait(&g_schedule, now);
    if (g_page >= 0) wait = MIN(wait, MAX(g_apps_at - now, 0));
    return wait;
}

// ---- The thread ----------------------------------------------------------------------
static semaphore_t g_wake;

static double clock_seconds(void) { return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }  // runs during sleep
static double unix_seconds(void) { return (double)clock_gettime_nsec_np(CLOCK_REALTIME) / 1e9; }

// In the background the kernel may let us wait up to some 80 ms, so that we wake up with
// others instead of waking the machine. With the panel open somebody is watching.
static void set_urgency(int urgent) {
    pthread_set_qos_class_self_np(urgent ? QOS_CLASS_USER_INITIATED : QOS_CLASS_BACKGROUND, 0);
    thread_latency_qos_policy_data_t latency = {urgent ? LATENCY_QOS_TIER_1 : LATENCY_QOS_TIER_3};
    thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_LATENCY_QOS_POLICY, (thread_policy_t)&latency, THREAD_LATENCY_QOS_POLICY_COUNT);
}

static void *run(void *unused) {
    (void)unused;
    pthread_setname_np("engine");
    set_urgency(0);
    for (int urgent = 0;;) {
        double wait = engine_step(clock_seconds(), unix_seconds());
        if ((g_page >= 0) != urgent) set_urgency(urgent = !urgent);
        if (wait < 0) semaphore_wait(g_wake);
        else if (wait > 0) semaphore_timedwait(g_wake, (mach_timespec_t){(unsigned)wait, (clock_res_t)(fmod(wait, 1) * 1e9)});
    }
    return NULL;
}

void engine_init(const config_t *c, const char *history_path, engine_events_t events) {
    g_events = events;
    schedule_init(&g_schedule);
    sampler_init(&g_latest);
    history_open(history_path);
    g_state = (state_t){.snapshot = g_latest, .config = *c, .page = -1};
    g_wish.changed = 1;
}

void engine_start(void) {
    pthread_t thread;
    semaphore_create(mach_task_self(), &g_wake, SYNC_POLICY_FIFO, 0);
    pthread_create(&thread, NULL, run, NULL);
    pthread_detach(thread);
}

void engine_close(void) {
    os_unfair_lock_lock(&g_lock);
    history_close();
    os_unfair_lock_unlock(&g_lock);
}

const state_t *engine_lock(void) {
    os_unfair_lock_lock(&g_lock);
    return &g_state;
}

void engine_unlock(void) { os_unfair_lock_unlock(&g_lock); }

static void changed(void) {  // unlocks
    g_wish.changed = 1;
    os_unfair_lock_unlock(&g_lock);
    if (g_wake) semaphore_signal(g_wake);
}

void engine_configure(const config_t *c) {
    os_unfair_lock_lock(&g_lock);
    g_state.config = *c;
    changed();
}

void engine_watch(int visible, int page) {
    os_unfair_lock_lock(&g_lock);
    g_wish.visible = visible;
    g_wish.page = page;
    changed();
}

void engine_conditions(int low_power_mode, int heat) {
    os_unfair_lock_lock(&g_lock);
    g_wish.low_power = low_power_mode;
    g_wish.heat = heat;
    changed();
}
