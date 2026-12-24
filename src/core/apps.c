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
#define STALE 30            // seconds without a look (the Mac slept): the rates say nothing about now
#define NOTICED 0.05f       // cores; who used that much
#define RECENT 900          // this many seconds ago or less is asked first when load is missing
#define UNEXPLAINED 0.5f    // cores of new load that make us look for who it is,
#define UNEXPLAINED_PART 0.1f  // or this part of all the load, if that is more

typedef enum { UNKNOWN, SINGLE, LEADER, FOLLOWER } kind_t;  // a leader stands for its whole job

typedef struct {
    pid_t pid;
    uint8_t kind, main : 1;  // main: the app's own process, not a helper
    uint8_t shown : 1;   // belongs to a row of the memory page
    int16_t name;        // index into g_name, -1: to be looked up
    job_t job;
    use_t last;          // the reading before the next one
    double t;            // when that was, 0: never
    float noticed;       // when it was last seen to use much, 0: never
    float cores, watts, in, out;  // rates between the last two readings
    float used, children;         // seconds of CPU since apps_busiest
    float late;          // more of both that may be older
} process_t;

static process_t *g_process;  // ascending by pid
static int g_count, g_capacity;
static char (*g_name)[APP_NAME];
static int g_names, g_name_capacity;

static double g_listed;   // time of the previous list, 0: none
static unsigned g_round;
static int g_by = -1;     // what apps_top ranks by, -1: nobody looks
static int g_looks;       // since it does
static double g_looked;   // time of the last one
static float g_gap;       // busy cores apps_top finds no process for, normally
static int g_asked;       // everybody, in vain, at the previous look
static double g_since;    // of apps_busiest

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
    for (int i = kept - 1, k = n - 1; k > i; k--)  // NOLINTNEXTLINE(*ArrayBound): a list is never longer than was asked for
        g_process[k] = i >= 0 && g_process[i].pid == pid[k] ? g_process[i--] : (process_t){.pid = pid[k], .name = -1, .t = g_listed};
    g_count = n;
    for (int i = 0; leader_left && i < n; i++)
        if (g_process[i].kind == FOLLOWER) g_process[i].kind = UNKNOWN;  // one of them takes over
}

static int has_turn(const process_t *p) { return (g_round + (unsigned)p->pid) % TURN == 0; }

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

// Returns the cores it used since the previous look, if it was idle until then.
static float read_process(process_t *p, double now) {
    use_t u;
    float cores = 0;
    if (p->kind == UNKNOWN) {
        classify(p);
        if (p->kind == LEADER) p->t = 0;  // the job may be older than the process: only take stock
    }
    if (p->kind == FOLLOWER) return 0;
    if (!process_use(p->pid, p->job, g_by == BY_POWER, &u)) { p->cores = p->watts = p->in = p->out = 0; return 0; }
    double dt = now - p->t;
    if (p->t > 0 && dt > 0) {
        double cpu = MAX(u.cpu - p->last.cpu, 0), children = MAX(u.children - p->last.children, 0);
        p->cores = (float)(cpu / dt);
        if (p->t >= g_since) p->used += (float)cpu, p->children += (float)children;
        // Collected over several looks, of which this one had at most a few times its part.
        else p->late += (float)((cpu + children) * MIN(4 * (now - g_since) / dt, 1));
        if (cpu + children >= NOTICED * dt) p->noticed = (float)now;
        cores = (float)(cpu / MIN(dt, now - g_looked));
        p->watts = p->last.energy > 0 ? (float)(MAX(u.energy - p->last.energy, 0) / dt) : 0;
        p->in = (float)(MAX(u.read - p->last.read, 0) / dt);
        p->out = (float)(MAX(u.written - p->last.written, 0) / dt);
    }
    // A script that starts a program in its own place becomes somebody else, and keeps its number.
    if (p->cores >= NOTICED && has_turn(p)) p->name = -1;
    p->last = u;
    p->t = now;
    return cores;
}

static int is_recent(const process_t *p, double now) { return p->noticed > 0 && now - p->noticed < RECENT; }

static void update_list(double now) {
    static pid_t pid[MAX_PROCESSES];
    merge(pid, processes_list(pid, MAX_PROCESSES));
    g_listed = now;
}

static int is_interesting(const process_t *p) {  // for this page, so it is read every time
    if (g_by == BY_MEMORY) return p->shown;
    return p->cores >= ACTIVE || (g_by == BY_DISK && p->in + p->out > 0);
}

// Reads who was not read yet, those that were busy lately first, until no more than `normal`
// is missing. Returns what is.
static float search(double now, float gap, float normal) {
    for (int everybody = 0; everybody < 2; everybody++)
        for (process_t *p = g_process; p < g_process + g_count && gap > normal; p++) {
            if (p->t >= now || !(everybody || is_recent(p, now))) continue;
            float cores = read_process(p, now);
            if (cores >= NOTICED) gap -= cores;  // many small ones since long ago explain nothing
        }
    return gap;
}

static void look(double now, float busy) {
    int memory = g_by == BY_MEMORY;
    if (now - g_looked > STALE) g_looks = 0;
    int all = g_looks++ < (memory ? 1 : 2);  // first take stock, then see who does what
    float gap = busy;
    for (process_t *p = g_process; p < g_process + g_count; p++)
        if (all || p->kind == UNKNOWN || is_interesting(p) || has_turn(p)) gap -= read_process(p, now);
    g_round++;
    float more = MAX(UNEXPLAINED, busy * UNEXPLAINED_PART), limit = g_gap + more, normal = g_gap + more / 2;
    if (all) g_asked = 0, g_gap = MAX(gap, 0);
    else if (!memory && gap <= limit) g_asked = 0, g_gap = MAX(g_gap + 0.2f * (gap - g_gap), 0);
    else if (!memory) {
        gap = search(now, gap, normal);
        // Nobody can tell. It may have been short-lived ones, with somebody else going on from
        // here, so ask once more, and then not again before more is missing.
        if (gap <= normal) g_asked = 0;
        else if (g_asked++) g_gap = gap, g_asked = 0;
    }
    g_looked = now;
}

// ---- Names ---------------------------------------------------------------------------
static int name_of(process_t *p) {
    if (p->name >= 0) return p->name;
    char name[APP_NAME];
    p->main = (uint8_t)process_name(p->pid, name, sizeof name);
    int i = 0;
    while (i < g_names && (g_name[i][0] != name[0] || strcmp(g_name[i], name))) i++;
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
        out[at] = (app_t){.value = g->value, .second = g->second, .pid = g->pid, .own = g->own};
        memcpy(out[at].name, g_name[i], APP_NAME);
    }
    for (int i = 0; i < n; i++)
        if (!g_group[name[i]].main) find_app(&out[i], name[i]);
    return n;
}

static void add_everybody(usage_t by, double now, float gpu) {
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
}

int apps_top(usage_t by, double now, float busy, float gpu, app_t *out, int max) {
    if (by != BY_GPU) gpu_clients_close();
    if (by != BY_NETWORK) net_clients_close();
    if ((int)by != g_by) g_looks = 0;  // not everybody's rates are up to date, and energy is only read for its page
    g_by = (int)by;
    update_list(now);
    if (by != BY_GPU && by != BY_NETWORK) look(now, busy);
    clear_groups();
    add_everybody(by, now, gpu);
    int n = rank(out, max);
    for (process_t *p = g_process; by == BY_MEMORY && n && p < g_process + g_count; p++)
        p->shown = p->name >= 0 && p->name < g_group_capacity && g_group[p->name].value >= out[n - 1].value;
    return n;
}

// Ranks by the time used since the last apps_busiest, all of it being `load`. Returns the
// seconds that may be somebody else's.
static float tally(float load, app_t *top) {
    float used = 0, children = 0, late = 0;
    for (process_t *p = g_process; p < g_process + g_count; p++) used += p->used, children += p->children, late += p->late;
    // Compilers come and go between two looks. Their time shows up with the process that
    // waited for them. It counts as far as nobody else explains it, and so does the time of
    // a process that was not read at the last look.
    float left = MAX(load - used, 0), part = children + late > 0 ? MIN(left / (children + late), 1) : 0;
    clear_groups();
    for (process_t *p = g_process; p < g_process + g_count; p++) {
        float share = p->used + (p->children + p->late) * part;
        if (share <= 0.01f * load) continue;
        p->name = -1;  // the last look was minutes ago, see read_process
        add(p, share, 0);
    }
    memset(top, 0, sizeof *top);
    rank(top, 1);
    return left - children * part;
}

int apps_busiest(double now, float busy, char *name, size_t cap, float *cores) {
    app_t top = {0};
    int known = g_since > 0 && now > g_since;
    float dt = (float)(now - g_since);
    update_list(now);
    // First the active ones (a build waits for its compilers and is active only through them)
    // and those whose turn it is. Then everybody, unless what is missing is less than the
    // first one used: whoever that is, it was not busier.
    for (int all = !known; all < 2; all++) {
        for (process_t *p = g_process; p < g_process + g_count; p++)
            if (p->t < now && (all || p->kind == UNKNOWN || p->cores >= ACTIVE || is_recent(p, now) || has_turn(p))) read_process(p, now);
        float missing = known ? tally(busy * dt, &top) : 0;
        if (missing < top.value) break;
    }
    for (process_t *p = g_process; p < g_process + g_count; p++) p->used = p->children = p->late = 0;
    g_round++;
    g_since = now;
    if (!known || top.value <= 0) return 0;
    strlcpy(name, top.name, cap);
    *cores = top.value / dt;
    return 1;
}

void apps_pause(void) {
    gpu_clients_close();
    net_clients_close();
    g_by = -1;
}

void apps_close(void) {
    apps_pause();
    free(g_process);
    free(g_name);
    free(g_group);
    g_process = NULL, g_name = NULL, g_group = NULL;
    g_count = g_capacity = g_names = g_name_capacity = g_group_capacity = 0;
    g_listed = g_since = g_looked = 0;
    g_gap = 0;
    g_round = 0;
}

size_t apps_bytes(void) {
    return (size_t)g_capacity * sizeof *g_process + (size_t)g_name_capacity * sizeof *g_name + (size_t)g_group_capacity * sizeof *g_group;
}
