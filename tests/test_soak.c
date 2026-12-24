// A month in the life of the engine, in seconds: the real engine, history, ranking and
// alerts on a clock and a machine made up here. The machine knows the truth, so whatever the
// engine tells can be checked against it. Longer or different months, by hand:
//
//   build/tests/test_soak [days] [seed]
#include "engine.h"
#include "gpuclients.h"
#include "history.h"
#include "netclients.h"
#include "processes.h"
#include "test.h"

#include <stdlib.h>
#include <sys/param.h>
#include <unistd.h>

#if __has_feature(address_sanitizer)
size_t __sanitizer_get_current_allocated_bytes(void);
#else  // in `make leaks`, which looks at the memory in its own way
static size_t __sanitizer_get_current_allocated_bytes(void) { return 0; }
#endif

#define DAY 86400.0
#define FIRST_DAY (20000 * DAY)  // a midnight
#define CORES 10
#define SHORT 150  // a sleep that the readings may span
#define SLACK 150  // seconds after waking up or a new time of day, until every minute has to have its reading

// ---- Checks that hold at any time ------------------------------------------------------
static double g_now = 3.5e6 + 0.3, g_unix = FIRST_DAY + 8 * 3600;
static uint32_t g_seed = 1;

// Reports the first failure only: what goes wrong once goes wrong all month.
#define ALWAYS(c) do { \
    static int failed; \
    int ok = (c) != 0; \
    if (!failed) check(ok, __FILE__, __LINE__, #c); \
    if (!ok && !failed) printf("  on day %.4f\n", (g_unix - FIRST_DAY) / DAY); \
    failed |= !ok; \
} while (0)

static uint32_t dice(uint32_t n) {  // 0 .. n - 1
    g_seed ^= g_seed << 13, g_seed ^= g_seed >> 17, g_seed ^= g_seed << 5;
    return g_seed % n;
}
static double between(double a, double b) { return a + (b - a) * dice(1 << 20) / (1 << 20); }

// ---- The machine -----------------------------------------------------------------------
static struct {
    double load, disk_free;  // shares
    int pressure, heat, plugged_in;
    double battery;
    double awake, busy;      // seconds since the start: of being awake, and of all cores being busy
} g_mac = {.load = 0.02, .disk_free = 0.5, .pressure = 1, .plugged_in = 1, .battery = 1};
#define PURGEABLE 0.06

static int g_asleep, g_visible = 1, g_page = -1;
static double g_furthest;      // the latest time of day the clock has been set back from
static double g_steady;        // seconds without sleep or a new time of day
static config_t g_config;

#define PIDS 100000
#define NAMES 200
static struct { double cpu, cores, since; uint8_t name, system; } g_process[PIDS];  // cpu: seconds used by g_mac.awake == since
static pid_t g_pid[1000];      // who is running, ascending
static int g_pids, g_next = 90000, g_hog;
static char g_name[NAMES][APP_NAME];

static double cpu_of(int pid) { return g_process[pid].cpu + g_process[pid].cores * (g_mac.awake - g_process[pid].since); }

static void set_cores(int pid, double cores) {
    g_process[pid].cpu = cpu_of(pid);
    g_process[pid].since = g_mac.awake;
    g_process[pid].cores = cores;
}

static int index_of(int pid) {
    int i = 0;
    while (i < g_pids && g_pid[i] < pid) i++;
    return i;
}

static int start_process(void) {
    int i;
    do {
        if (++g_next == PIDS) g_next = 100;  // numbers are used again
        i = index_of(g_next);
    } while (i < g_pids && g_pid[i] == g_next);
    memmove(&g_pid[i + 1], &g_pid[i], (size_t)(g_pids++ - i) * sizeof *g_pid);
    g_pid[i] = g_next;
    g_process[g_next].cpu = 0;
    g_process[g_next].cores = 0.0004;
    g_process[g_next].since = g_mac.awake;
    g_process[g_next].name = (uint8_t)dice(NAMES);
    g_process[g_next].system = dice(3) == 0;
    return g_next;
}

static void end_process(void) {
    int i = (int)dice((uint32_t)g_pids);
    if (g_pid[i] != g_hog) memmove(&g_pid[i], &g_pid[i + 1], (size_t)(--g_pids - i) * sizeof *g_pid);
}

static void set_load(double load) {  // one process, new or old, is the reason for it
    if (g_hog) set_cores(g_hog, 0.0004);
    g_hog = dice(2) ? start_process() : g_pid[dice((uint32_t)g_pids)];
    set_cores(g_hog, load * CORES);
    g_mac.load = load;
}

int processes_list(pid_t *out, int max) {
    memcpy(out, g_pid, (size_t)MIN(g_pids, max) * sizeof *out);
    return MIN(g_pids, max);
}
job_t process_job(pid_t pid) { return g_process[pid].system ? (job_t)pid : JOB_OWN; }
int process_use(pid_t pid, job_t job, int energy, use_t *out) {
    (void)job;
    double cpu = cpu_of(pid);
    *out = (use_t){.cpu = cpu, .energy = energy ? 1 + cpu * 2 : 0, .read = cpu * 1e6, .memory = 1e6};
    return 1;
}
int process_name(pid_t pid, char *out, size_t cap) {
    strlcpy(out, g_name[g_process[pid].name], cap);
    return !g_process[pid].system;
}
pid_t process_responsible(pid_t pid) { return pid; }
int gpu_clients(double now, float use, gpu_client_t *out, int max) { (void)now, (void)max; out[0] = (gpu_client_t){g_hog, use}; return 1; }
void gpu_clients_close(void) {}
int net_clients(double now, net_client_t *out, int max) { (void)now, (void)max; out[0] = (net_client_t){g_hog, 1e5f, 1e4f}; return 1; }
void net_clients_close(void) {}

// ---- What there is to know about every minute ------------------------------------------
typedef struct { float awake, low, high; uint8_t unsettled, empty; } minute_t;  // empty: 1 slept through or skipped by the clock, 2 or maybe not
static minute_t *g_minute;
static int64_t g_minutes;
static minute_t *minute(double unix_time) {
    int64_t i = (int64_t)((unix_time - FIRST_DAY) / 60);
    return i >= 0 && i < g_minutes ? &g_minute[i] : g_minute;
}

// ---- Alerts: what is true, against what is said ----------------------------------------
static const double kHold[A_COUNT] = {[A_CPU] = 300, [A_MEMORY] = 10, [A_DISK] = 120, [A_BATTERY] = 30, [A_HEAT] = 60};
static const double kLatest[A_COUNT] = {[A_CPU] = 600, [A_MEMORY] = 130, [A_DISK] = 400, [A_BATTERY] = 125, [A_HEAT] = 125};
static struct {
    double held, ended;  // seconds awake: how long it has been true, and since when it is not
    double steady;       // the same as held, but starts over after a sleep
    double calm;         // how long it has been over
    int fired, over;     // over: at some moment since it fired
} g_truth[A_COUNT];
static int g_fired[A_COUNT];

static void follow_alerts(double seconds) {
    double percent = floor(g_mac.battery * 100);
    const struct { int on, off; } is[A_COUNT] = {
        [A_CPU] = {g_mac.load > 0.95, g_mac.load < 0.6},
        [A_MEMORY] = {g_mac.pressure == 4, g_mac.pressure == 1},
        [A_DISK] = {g_mac.disk_free + PURGEABLE < 0.1, g_mac.disk_free + PURGEABLE > 0.12},
        [A_BATTERY] = {!g_mac.plugged_in && percent <= 20, g_mac.plugged_in || percent > 25},
        [A_HEAT] = {g_mac.heat >= 2, g_mac.heat < 1},
    };
    for (int i = 0; i < A_COUNT; i++) {
        if (is[i].on) {
            // A short break can fall between two readings.
            g_truth[i].held = g_truth[i].ended > 61 ? 0 : g_truth[i].held + g_truth[i].ended;
            g_truth[i].ended = 0;
            g_truth[i].held += seconds;
            g_truth[i].steady += seconds;
            ALWAYS(g_truth[i].fired || g_truth[i].steady < kLatest[i]);
        } else {
            g_truth[i].ended += seconds;
            g_truth[i].steady = 0;
        }
        g_truth[i].calm = is[i].off ? g_truth[i].calm + seconds : 0;
        g_truth[i].over |= is[i].off;
        if (g_truth[i].calm > 200) g_truth[i].fired = 0;
    }
}

static void alert(alert_t kind, const char *title, const char *text) {
    if (getenv("SOAK_VERBOSE")) printf("  day %.4f: %s. %s\n", (g_unix - FIRST_DAY) / DAY, title, text);
    int once = !g_truth[kind].fired || g_truth[kind].over;
    int long_enough = g_truth[kind].held >= kHold[kind] && g_truth[kind].ended < 61;  // it takes a reading to know that it ended
    if (kind == A_CPU) ALWAYS(once && long_enough);
    else if (kind == A_MEMORY) ALWAYS(once && long_enough);
    else if (kind == A_DISK) ALWAYS(once && long_enough);
    else if (kind == A_BATTERY) ALWAYS(once && long_enough);
    else ALWAYS(once && long_enough);
    g_truth[kind].fired = 1;
    g_truth[kind].over = 0;
    g_fired[kind]++;
}

// ---- Time passes -----------------------------------------------------------------------
static unsigned g_news;

static void pass(double seconds) {
    if (!g_asleep) {
        g_steady += seconds;
        g_mac.awake += seconds;
        g_mac.busy += g_mac.load * seconds;
        for (double left = seconds, at = g_unix; left > 0;) {
            double part = MIN(left, (floor(at / 60) + 1) * 60 - at);
            minute_t *m = minute(at);
            m->awake += (float)part;
            m->unsettled |= g_steady < SLACK;
            at += MAX(part, 1e-6), left -= part;
        }
        double before = g_mac.battery;
        g_mac.battery = MIN(MAX(before + (g_mac.plugged_in ? 1 : -0.5) * seconds / 7200, 0.03), 1);
        if (floor(before * 100) != floor(g_mac.battery * 100)) g_news |= SOURCE(SRC_BATTERY);
        follow_alerts(seconds);
    }
    g_now += seconds;
    g_unix += seconds * (1 + 1e-5);  // no two clocks agree
}

// ---- The readings ----------------------------------------------------------------------
static double g_asked[SRC_COUNT];  // when, by the engine's clock

void sampler_init(snapshot_t *s) {
    *s = (snapshot_t){.cores = CORES, .has_gpu = 1, .mem_total = 100, .mem_pressure = 1, .disk_total = 1000000, .has_battery = 1, .battery = 1, .plugged_in = 1};
}

unsigned sampler_news(void) {
    unsigned n = g_news;
    g_news = 0;
    return n;
}

unsigned sampler_collect(unsigned sources, double now, snapshot_t *s) {
    static double awake, busy, purgeable;
    unsigned done = sources;
    for (int i = 0; i < SRC_COUNT; i++) {
        if (!(sources & SOURCE(i))) continue;
        int rate = i == SRC_CPU || i == SRC_CORES || i == SRC_NETWORK || i == SRC_DISK;
        if (rate && (g_asked[i] == 0 || now - g_asked[i] >= 150 || now <= g_asked[i])) done &= ~SOURCE(i);  // like the real ones
        g_asked[i] = now;
    }
    if (sources & SOURCE(SRC_CPU)) {
        if (done & SOURCE(SRC_CPU)) {
            s->cpu = g_mac.awake > awake ? (float)((g_mac.busy - busy) / (g_mac.awake - awake)) : (float)g_mac.load;
            minute_t *m = minute(g_unix);
            m->low = m->high > 0 ? MIN(m->low, s->cpu) : s->cpu;
            m->high = MAX(m->high, s->cpu);
        }
        awake = g_mac.awake, busy = g_mac.busy;
    }
    s->gpu = g_mac.load < 0.1 ? 0 : (float)g_mac.load;
    s->mem_used = 60;
    s->net_in = 1e5, s->disk_read = 1e6, s->watts = 9, s->cpu_temp = 50;
    if (sources & SOURCE(SRC_MEMORY)) s->mem_pressure = g_mac.pressure;
    if (sources & SOURCE(SRC_DISK_SPACE)) s->disk_free = (uint64_t)(g_mac.disk_free * 1e6), s->disk_purgeable = (uint64_t)(purgeable * 1e6);
    if (sources & SOURCE(SRC_PURGEABLE)) purgeable = PURGEABLE;  // arrives with the next SRC_DISK_SPACE
    if (sources & SOURCE(SRC_BATTERY)) s->battery = (float)(floor(g_mac.battery * 100) / 100), s->plugged_in = g_mac.plugged_in;
    return done;
}

// ---- The engine runs -------------------------------------------------------------------
static size_t g_most;  // memory held by the ranking

static void look(void) {  // what holds after every step
    static const source_t always[] = {SRC_CPU, SRC_GPU, SRC_MEMORY, SRC_NETWORK, SRC_DISK, SRC_WATTS, SRC_CPU_TEMP};
    for (size_t i = 0; i < sizeof always / sizeof always[0]; i++) ALWAYS(g_now - g_asked[always[i]] < (g_visible ? 31 : 61));
    ALWAYS(g_now - g_asked[SRC_DISK_SPACE] < 61);
    const state_t *s = engine_lock();
    ALWAYS(s->page == g_page && s->now == g_now && s->heat >= 0);
    for (int i = 0; i < s->apps; i++) ALWAYS(s->app[i].name[0] && (!i || s->app[i].value + s->app[i].second <= s->app[i - 1].value + s->app[i - 1].second));
    engine_unlock();
    g_most = MAX(g_most, apps_bytes());
}

static void stay(double seconds) {  // nothing changes for a while
    int steps = 0;
    follow_alerts(0);
    for (double end = g_now + seconds; g_now < end; steps++) {
        double wait = engine_step(g_now, g_unix);
        ALWAYS(wait >= 0 && wait <= 60);
        look();
        pass(MIN(wait + between(1e-6, g_page < 0 ? 0.08 : 0.002), end - g_now + 1e-6));  // the kernel is allowed to be late
    }
    double a_second = !g_visible ? 1 / 60.0 : g_page >= 0 ? 1.5 : 1.0 / g_config.refresh + 0.2;  // 0.2: temperatures
    ALWAYS(steps <= seconds * a_second + seconds / 60 + 5);
}

static void show(int visible, int page) {
    g_visible = visible;
    g_page = page;
    engine_watch(visible, page);
}

// ---- What the history has to say about it ----------------------------------------------
static int starts_with(const char *name, const char *cut) {
    return !strcmp(name, cut) || (strlen(cut) >= 18 && !strncmp(name, cut, strlen(cut)));
}

static int is_utf8(const char *s) {
    for (; *s; s++) {
        int more = (*s & 0xe0) == 0xc0 ? 1 : (*s & 0xf0) == 0xe0 ? 2 : (*s & 0xf8) == 0xf0 ? 3 : (*s & 0x80) ? -1 : 0;
        if (more < 0) return 0;
        while (more--)
            if ((*++s & 0xc0) != 0x80) return 0;
    }
    return 1;
}

static void look_back(double seconds) {
    static float avg[H_COUNT][HISTORY_MINUTES], peak[HISTORY_MINUTES];
    static const series_t all[] = {H_CPU, H_GPU, H_MEMORY, H_NET_IN, H_DISK_READ, H_POWER, H_TEMPERATURE};
    int n = MIN((int)(seconds / 60), HISTORY_MINUTES);
    engine_lock();
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) history_minutes(all[i], g_unix, n, avg[all[i]], peak, n);
    for (int i = 0; i < n - 1; i++) {
        double t = g_unix - (n - 1 - i) * 60.0;
        const minute_t *m = minute(t), *next = m + 1;
        char name[APP_NAME];
        float cpu = avg[H_CPU][i], cores;
        if (t < FIRST_DAY) continue;
        for (size_t k = 0; k < sizeof all / sizeof all[0]; k++) {
            if (m->awake > 59.9f && !m->unsettled) ALWAYS(!isnan(avg[all[k]][i]));  // no false gaps
            if (m->empty == 1 && m->awake == 0) ALWAYS(isnan(avg[all[k]][i]));                          // and nothing made up
        }
        if (!isnan(cpu) && m->high > 0 && next->high > 0)
            ALWAYS(cpu > MIN(m->low, next->low) - 0.002f && cpu < MAX(m->high, next->high) + 0.002f);
        if (m->empty == 1 && m->awake == 0) ALWAYS(!history_top(t, t, name, sizeof name, &cores));
        else if (history_top(t, t, name, sizeof name, &cores)) ALWAYS(is_utf8(name) && cores <= CORES + 0.1f);
    }
    engine_unlock();
}

static void look_closer(double seconds) {  // after nothing changed for so long
    const char *hog = g_name[g_process[g_hog].name];
    char name[APP_NAME];
    float live[120], cores;
    const state_t *s = engine_lock();
    if (g_page == M_CPU && seconds > 9 && g_mac.load >= 0.2) ALWAYS(s->apps && !strcmp(s->app[0].name, hog));
    if (g_page >= 0 && seconds > 4) ALWAYS(s->apps_ready);
    if (g_page < 0 && seconds > 1000 && g_mac.load >= 0.2 && g_unix - 900 > g_furthest)  // a name can take 5 minutes to arrive
        ALWAYS(history_top(g_unix - 800, g_unix - 420, name, sizeof name, &cores) && starts_with(hog, name));
    if (g_visible && seconds > 500) {
        history_live(H_CPU, s->now, 1, live, 120);
        for (int i = 0; i < 120 - 31; i++) ALWAYS(!isnan(live[i]));
    }
    engine_unlock();
}

// ---- What happens in a month -----------------------------------------------------------
static void something_changes(void) {
    static const double load[] = {0.01, 0.03, 0.05, 0.12, 0.2, 0.5, 1}, disk[] = {0.5, 0.5, 0.08, 0.05, 0.03};
    static const int pressure[] = {1, 1, 1, 2, 4}, heat[] = {0, 0, 0, 1, 2, 3};
    for (uint32_t i = dice(20); i; i--) g_pids > 250 && dice(2) ? end_process() : g_pids < 450 ? (void)start_process() : end_process();
    if (dice(2)) set_load(load[dice(7)]);
    if (!dice(5)) g_mac.pressure = pressure[dice(5)];
    if (!dice(10)) g_mac.disk_free = disk[dice(5)];
    if (!dice(5)) g_mac.plugged_in = dice(2), g_news |= SOURCE(SRC_BATTERY);
    if (!dice(5)) g_mac.heat = heat[dice(6)];
}

static void tell_conditions(void) { engine_conditions(!g_mac.plugged_in && g_mac.battery < 0.3, g_mac.heat); }

static void live_on(double seconds) {
    for (double left = seconds; left > 0;) {
        double part = MIN(left, g_page < 0 ? between(20, 1500) : between(2, 60));
        something_changes();
        tell_conditions();
        if (!dice(10) && g_mac.pressure == 1) {  // too short to mention
            g_mac.pressure = 4;
            stay(3);
            g_mac.pressure = 1;
        }
        stay(part);
        look_closer(part);
        left -= part;
    }
}

static void leave_out(double seconds) {
    int brief = seconds < SHORT;
    for (double t = brief ? 0 : 60; t < seconds - (brief ? 0 : 60); t += 60)
        if (brief || !minute(g_unix + t)->empty) minute(g_unix + t)->empty = brief ? 2 : 1;
}

static void sleep_for(double seconds) {
    show(0, -1);
    stay(0.5);
    for (double left = seconds; left > 0;) {
        double part = MIN(left, between(600, 7200));
        g_asleep = 1;
        for (int i = 0; i < A_COUNT; i++) {
            g_truth[i].steady = 0;
            if (part < SHORT) g_truth[i].held += part;
        }
        leave_out(part);
        pass(part);
        g_asleep = 0;
        g_steady = 0;
        left -= part;
        if (left > 0) stay(between(5, 45));  // macOS checks the mail, and nobody tells us
    }
    something_changes();
    stay(1);  // we are running before we are told anything
    tell_conditions();
    show(1, -1);
}

static void set_clock(double by) {
    if (by > 0) leave_out(by);
    g_furthest = MAX(g_furthest, g_unix);
    g_unix += by;
    for (int i = 1; i <= 6; i++) minute(g_unix - 60 * i)->empty = 2;  // the busiest app of the last minutes may land there
    g_steady = 0;
}

static void change_settings(void) {
    static const char *const tiles[] = {"cpu:both,gpu:both,memory:both", "none", "network:graph,temperature:number", "battery:both,disk:number,power:graph,cpu:graph"};
    static const int refresh[] = {1, 2, 5};
    config_parse_tiles(&g_config, tiles[dice(4)]);
    g_config.refresh = refresh[dice(3)];
    engine_configure(&g_config);
}

static char g_path[] = "/tmp/statslite-soak-XXXXXX";
static void updated(void) {}

static void start_engine(void) {
    engine_init(&g_config, g_path, (engine_events_t){updated, alert});
    g_news |= SOURCE(SRC_BATTERY);
}

static void live_a_while(void) {
    double hour = fmod(g_unix, DAY) / 3600;
    uint32_t what = dice(100);
    if (hour < 7 || hour > 23) {
        if (what < 70) sleep_for(between(3600, 7 * 3600));
        else show(0, -1), live_on(between(3600, 3 * 3600)), show(1, -1);
    } else if (what < 50) {
        live_on(between(300, 3600));
    } else if (what < 65) {
        for (uint32_t i = 1 + dice(4); i; i--) show(1, (int)dice(PAGE_COUNT)), live_on(between(1, 200));
        show(1, -1);
    } else if (what < 75) {  // displays off
        show(0, -1), live_on(between(60, 2400)), show(1, -1);
    } else if (what < 85) {
        sleep_for(between(20, 7200));
    } else if (what < 90) {
        set_clock(dice(2) ? between(-30, 30) : between(-7200, 7200));
    } else if (what < 95) {
        change_settings();
    } else {
        engine_close();
        start_engine();
    }
}

static void rest(void) {  // the state to compare between days
    show(1, -1);
    g_mac.pressure = 1, g_mac.heat = 0, g_mac.disk_free = 0.5;
    tell_conditions();
    set_load(0.02);
    stay(900);
}

static void a_month(double days) {
    size_t first = 0, early = 0;
    for (int day = 1; day <= days; day++) {
        double from = g_unix;
        while (g_unix < FIRST_DAY + day * DAY) live_a_while();
        rest();
        look_back(g_unix - from);
        ALWAYS(apps_bytes() == 0);  // nobody looks, and nobody is busy
        size_t held = __sanitizer_get_current_allocated_bytes();
        if (day == 1) first = held;
        ALWAYS(held <= first);
        if (day == (int)days / 3) early = g_most, g_most = 0;
    }
    look_back(7 * DAY);
    if (days < 10) return;
    CHECK(g_most < early * 1.3 && g_most < 200e3);
    for (int i = 0; i < A_COUNT; i++) CHECK(g_fired[i] > 0);
}

// With one reading a minute, and every one of them right at the turn of a minute.
static void hidden_minutes_are_complete(void) {
    rest();
    set_clock(59.96 - fmod(g_unix, 60) + fmod(g_now, 60));
    show(0, -1);
    stay(SLACK + 60);
    double from = g_unix;
    stay(3 * 3600);
    look_back(g_unix - from);
    show(1, -1);
}

// An empty clock battery, or a typo in the year.
static void a_wrong_year_does_no_harm(void) {
    static float avg[60], peak[60];
    static const double year[] = {60, 0.5 * 365 * DAY, 80 * 365.25 * DAY, 400 * 365.25 * DAY};
    rest();
    stay(3600);
    double right = g_unix - g_now;
    for (size_t i = 0; i < sizeof year / sizeof year[0]; i++) {
        g_unix = year[i];
        stay(600);
        engine_lock();
        history_minutes(H_CPU, g_unix, 60, avg, peak, 60);
        engine_unlock();
        CHECK(!isnan(avg[58]) && !isnan(avg[53]) && isnan(avg[40]));
        g_unix = right + g_now;
        stay(600);
    }
    engine_lock();
    history_minutes(H_CPU, g_unix, 60, avg, peak, 60);
    engine_unlock();
    for (int i = 52; i < 59; i++) CHECK(!isnan(avg[i]));
}

int main(int argc, char **argv) {
    static char line[BUFSIZ];
    setvbuf(stdout, line, _IOLBF, sizeof line);  // not on the heap, which is being watched
    double days = argc > 1 ? atof(argv[1]) : 30;
    if (argc > 2) g_seed = (uint32_t)atoi(argv[2]) * 2654435761u | 1;
    g_minutes = (int64_t)(days + 5) * 1440;
    g_minute = calloc((size_t)g_minutes + 1, sizeof *g_minute);
    for (int i = 0; i < NAMES; i++) snprintf(g_name[i], APP_NAME, i % 10 ? "App %d" : "%d Bildschirm\xc3\xbc\xc3\xbc\xc3\xbc\xc3\xbc\xc3\xbc\xc3\xbc", i);
    while (g_pids < 350) start_process();
    close(mkstemp(g_path));
    config_default(&g_config);
    config_parse_tiles(&g_config, "cpu:both,gpu:both,memory:both");
    g_config.alerts = (1u << A_COUNT) - 1;
    start_engine();
    RUN(hidden_minutes_are_complete);
    g_test = "a_month";
    a_month(days);
    RUN(a_wrong_year_does_no_harm);
    engine_close();
    unlink(g_path);
    free(g_minute);
    return report();
}
