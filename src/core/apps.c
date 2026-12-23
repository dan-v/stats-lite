#include "apps.h"

#include "gpuclients.h"
#include "netclients.h"
#include "processes.h"

#include <stdlib.h>
#include <string.h>
#include <sys/param.h>

#define MAX_PROCESSES 16384
#define MAX_CLIENTS 512
#define TURN 8              // refreshes between looks at an idle process
#define ACTIVE 0.002f       // cores; busier processes are read every time
#define UNEXPLAINED 0.5f    // cores of new load that make us look at everybody,
#define UNEXPLAINED_PART 0.1f  // or this part of all the load, if that is more

typedef enum { UNKNOWN, SINGLE, LEADER, FOLLOWER } kind_t;  // a leader stands for its whole job

typedef struct {
    pid_t pid;
    uint8_t kind, main;  // main: the app's own process, not a helper
    int16_t name;        // index into g_name, -1: not looked up yet
    job_t job;
    use_t last;          // the reading before the next one
    double t;            // when that was, 0: never
    float cores, watts, in, out;  // rates between the last two readings
    float used, children;         // seconds of CPU since apps_busiest
} process_t;

static process_t *g_process;  // ascending by pid
static int g_count, g_capacity;
static char (*g_name)[APP_NAME];
static int g_names, g_name_capacity;

static double g_listed;   // time of the previous refresh, 0: none
static unsigned g_round;
static float g_gap;       // busy cores no process accounts for, normally
static double g_since;    // of apps_busiest
static int g_energy;      // the ranking is by energy, so every reading needs it

// ---- The table -----------------------------------------------------------------------
static void *grow(void *p, int *capacity, int need, size_t size) {
    if (need <= *capacity) return p;
    *capacity = need + need / 4 + 64;
    return reallocf(p, (size_t)*capacity * size);
}

// Makes the table match the list: both are sorted, so one pass drops who left, and one
// from the back moves the others up and fills in who is new.
static void merge(const pid_t *pid, int n) {
    int kept = 0, leader_left = 0;
    for (int i = 0, k = 0; i < g_count; i++) {
        while (k < n && pid[k] < g_process[i].pid) k++;
        if (k == n || pid[k] != g_process[i].pid) { leader_left |= g_process[i].kind == LEADER; continue; }
        if (kept != i) g_process[kept] = g_process[i];
        kept++;
    }
    g_process = grow(g_process, &g_capacity, n, sizeof *g_process);
    // Who is new since the previous refresh had used nothing by then.
    for (int i = kept - 1, k = n - 1; k > i; k--)
        g_process[k] = i >= 0 && g_process[i].pid == pid[k] ? g_process[i--] : (process_t){.pid = pid[k], .name = -1, .t = g_listed};
    g_count = n;
    for (int i = 0; leader_left && i < n; i++)
        if (g_process[i].kind == FOLLOWER) g_process[i].kind = UNKNOWN;  // one of them takes over
}

static process_t *find(pid_t pid) {
    int lo = 0, hi = g_count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (g_process[mid].pid < pid) lo = mid + 1;
        else hi = mid;
    }
    return lo < g_count && g_process[lo].pid == pid ? &g_process[lo] : NULL;
}

static void classify(process_t *p) {
    p->job = process_job(p->pid);
    p->kind = p->job == JOB_OWN ? SINGLE : p->job == JOB_NONE ? FOLLOWER : LEADER;
    for (int i = 0; p->kind == LEADER && i < g_count; i++)
        if (g_process[i].kind == LEADER && g_process[i].job == p->job && &g_process[i] != p) p->kind = FOLLOWER;
}

static void read_process(process_t *p, double now, int energy) {
    use_t u;
    if (p->kind == UNKNOWN) {
        classify(p);
        if (p->kind == LEADER) p->t = 0;  // the job may be older than the process: only take stock
    }
    if (p->kind == FOLLOWER) return;
    if (!process_use(p->pid, p->job, energy, &u)) { p->cores = p->watts = p->in = p->out = 0; return; }
    double dt = now - p->t;
    if (p->t > 0 && dt > 0) {
        double cpu = MAX(u.cpu - p->last.cpu, 0);
        p->cores = (float)(cpu / dt);
        double part = g_since > 0 ? MIN((now - g_since) / dt, 1) : 1;  // of it since apps_busiest
        p->used += (float)(cpu * part);
        p->children += (float)(MAX(u.children - p->last.children, 0) * part);
        p->watts = p->last.energy > 0 ? (float)(MAX(u.energy - p->last.energy, 0) / dt) : 0;
        p->in = (float)(MAX(u.read - p->last.read, 0) / dt);
        p->out = (float)(MAX(u.written - p->last.written, 0) / dt);
    }
    p->last = u;
    p->t = now;
}

static float unexplained(float busy) {
    for (int i = 0; i < g_count; i++) busy -= g_process[i].cores;
    return busy;
}

static void refresh(double now, float busy, int read, int energy) {
    static pid_t pid[MAX_PROCESSES];
    merge(pid, processes_list(pid, MAX_PROCESSES));
    int all = g_round < 2;  // first take stock, then see who does what
    if (read) {
        for (int i = 0; i < g_count; i++) {
            process_t *p = &g_process[i];
            if (all || p->kind == UNKNOWN || p->cores >= ACTIVE || p->in + p->out > 0 || (g_round + (unsigned)p->pid) % TURN == 0) read_process(p, now, energy);
        }
        float gap = unexplained(busy);
        if (!all && gap > g_gap + MAX(UNEXPLAINED, busy * UNEXPLAINED_PART)) {
            for (int i = 0; i < g_count; i++)
                if (g_process[i].t < now) read_process(&g_process[i], now, energy);
            gap = unexplained(busy);
        }
        g_gap = all ? gap : g_gap + 0.2f * (gap - g_gap);
        g_round++;
    }
    g_listed = now;
}

// ---- Names ---------------------------------------------------------------------------
static int name_of(process_t *p) {
    if (p->name >= 0) return p->name;
    char name[APP_NAME];
    p->main = (uint8_t)process_name(p->pid, name, sizeof name);
    int i = 0;
    while (i < g_names && strcmp(g_name[i], name)) i++;
    if (i == g_names) {
        if (g_names == INT16_MAX) return 0;
        g_name = grow(g_name, &g_name_capacity, ++g_names, sizeof *g_name);
        memcpy(g_name[i], name, sizeof name);
    }
    p->name = (int16_t)i;
    return i;
}

// ---- Ranking -------------------------------------------------------------------------
typedef struct { float value, second, largest; pid_t pid; int processes; uint8_t own, main; } group_t;

static group_t *g_group;  // by name
static int g_group_capacity;

static void clear_groups(void) {
    if (g_group) memset(g_group, 0, (size_t)g_group_capacity * sizeof *g_group);
}

static void add(process_t *p, float value, float second) {
    int name = name_of(p), had = g_group_capacity;
    g_group = grow(g_group, &g_group_capacity, name + 1, sizeof *g_group);
    if (g_group_capacity > had) memset(g_group + had, 0, (size_t)(g_group_capacity - had) * sizeof *g_group);
    group_t *g = &g_group[name];
    float size = value + second;
    if (!g->processes || (p->main && !g->main) || (p->main == g->main && size > g->largest)) {
        g->pid = p->pid;
        g->main = p->main;
        g->own = p->kind == UNKNOWN ? process_job(p->pid) == JOB_OWN : p->kind == SINGLE;
        g->largest = size;
    }
    g->value += value;
    g->second += second;
    g->processes++;
}

// Where only helpers were busy, the row still stands for the app: that is who can be quit.
static void find_app(app_t *a, int name) {
    pid_t owner = process_responsible(a->pid);
    process_t *p = owner > 0 && owner != a->pid ? find(owner) : NULL;
    if (p && name_of(p) == name && p->main) a->pid = owner;
}

static int rank(app_t *out, int max) {
    int n = 0, name[max];
    for (int i = 0; i < MIN(g_names, g_group_capacity); i++) {
        const group_t *g = &g_group[i];
        if (!g->processes) continue;
        int at = n;
        while (at > 0 && out[at - 1].value + out[at - 1].second < g->value + g->second) at--;
        if (at == max) continue;
        n = MIN(n + 1, max);
        memmove(&out[at + 1], &out[at], (size_t)(n - 1 - at) * sizeof *out);
        memmove(&name[at + 1], &name[at], (size_t)(n - 1 - at) * sizeof *name);
        name[at] = i;
        out[at] = (app_t){.value = g->value, .second = g->second, .pid = g->pid, .processes = g->processes, .own = g->own};
        memcpy(out[at].name, g_name[i], APP_NAME);
    }
    for (int i = 0; i < n; i++)
        if (!g_group[name[i]].main) find_app(&out[i], name[i]);
    return n;
}

int apps_top(usage_t by, double now, float busy, float gpu, app_t *out, int max) {
    if (by != BY_GPU) gpu_clients_close();
    if (by != BY_NETWORK) net_clients_close();
    g_energy = by == BY_POWER;
    refresh(now, busy, by != BY_GPU && by != BY_NETWORK, g_energy);
    clear_groups();
    process_t *p;
    if (by == BY_GPU) {
        gpu_client_t c[MAX_CLIENTS];
        for (int i = 0, n = gpu_clients(now, gpu, c, MAX_CLIENTS); i < n; i++)
            if ((p = find(c[i].pid))) add(p, c[i].share, 0);
    } else if (by == BY_NETWORK) {
        net_client_t c[MAX_CLIENTS];
        for (int i = 0, n = net_clients(now, c, MAX_CLIENTS); i < n; i++)
            if ((p = find(c[i].pid))) add(p, c[i].in, c[i].out);
    } else {
        for (p = g_process; p < g_process + g_count; p++) {
            float value = by == BY_CPU ? p->cores : by == BY_MEMORY ? (float)p->last.memory : by == BY_DISK ? p->in : p->watts;
            float second = by == BY_DISK ? p->out : 0;
            if (value + second > 0) add(p, value, second);
        }
    }
    return rank(out, max);
}

int apps_busiest(double now, float busy, char *name, size_t cap, float *cores) {
    refresh(now, busy, 1, g_energy);
    double dt = now - g_since;
    float used = 0, children = 0;
    for (process_t *p = g_process; p < g_process + g_count; p++) used += p->used, children += p->children;
    // Compilers come and go between two looks. Their time shows up with the process that
    // waited for them, as far as nobody else explains it.
    float left = MAX(busy * (float)dt - used, 0), part = children > 0 ? MIN(left / children, 1) : 0;
    clear_groups();
    for (process_t *p = g_process; p < g_process + g_count; p++) {
        float share = p->used + p->children * part;
        if (share > 0.01f * busy * (float)dt) add(p, share, 0);
        p->used = p->children = 0;
    }
    app_t top;
    int found = g_since > 0 && dt > 0 && rank(&top, 1);
    g_since = now;
    if (!found) return 0;
    strlcpy(name, top.name, cap);
    *cores = top.value / (float)dt;
    return 1;
}

void apps_pause(void) {
    g_energy = 0;
    gpu_clients_close();
    net_clients_close();
}

void apps_close(void) {
    apps_pause();
    free(g_process);
    free(g_name);
    free(g_group);
    g_process = NULL, g_name = NULL, g_group = NULL;
    g_count = g_capacity = g_names = g_name_capacity = g_group_capacity = 0;
    g_listed = g_since = 0;
    g_round = 0;
}

size_t apps_bytes(void) {
    return (size_t)g_capacity * sizeof *g_process + (size_t)g_name_capacity * sizeof *g_name + (size_t)g_group_capacity * sizeof *g_group;
}
