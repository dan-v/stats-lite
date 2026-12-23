// The ranking, on a machine made up here: the functions below stand in for processes.c,
// gpuclients.c and netclients.c.
#include "apps.h"
#include "gpuclients.h"
#include "netclients.h"
#include "processes.h"
#include "test.h"

typedef struct { pid_t pid; const char *name; int main; job_t job; use_t use; int reads, gone; } fake_t;
static fake_t g_fake[64];
static int g_fakes;

static fake_t *who(pid_t pid) {
    for (int i = 0; i < g_fakes; i++)
        if (g_fake[i].pid == pid && !g_fake[i].gone) return &g_fake[i];
    return NULL;
}

int processes_list(pid_t *out, int max) {
    int n = 0;
    for (int pid = 0; pid < 1000 && n < max; pid++)
        if (who(pid)) out[n++] = pid;
    return n;
}
job_t process_job(pid_t pid) { return who(pid) ? who(pid)->job : JOB_NONE; }
int process_use(pid_t pid, job_t job, int energy, use_t *out) {
    fake_t *f = who(pid);
    if (!f || job == JOB_NONE) return 0;
    f->reads++;
    *out = f->use;
    if (!energy) out->energy = 0;
    return 1;
}
int process_name(pid_t pid, char *out, size_t cap) {
    fake_t *f = who(pid);
    strlcpy(out, f ? f->name : "Unknown", cap);
    return f && f->main;
}
static pid_t g_responsible;
pid_t process_responsible(pid_t pid) { return g_responsible ? g_responsible : pid; }
static gpu_client_t g_gpu[4];
static net_client_t g_net[4];
static int g_gpus, g_nets;
int gpu_clients(double now, float use, gpu_client_t *out, int max) { (void)now, (void)use, (void)max; memcpy(out, g_gpu, sizeof g_gpu); return g_gpus; }
void gpu_clients_close(void) {}
int net_clients(double now, net_client_t *out, int max) { (void)now, (void)max; memcpy(out, g_net, sizeof g_net); return g_nets; }
void net_clients_close(void) {}

// ----------------------------------------------------------------------------------------
static double g_now;
static app_t g_app[8];

static fake_t *add(pid_t pid, const char *name, job_t job) {
    g_fake[g_fakes] = (fake_t){.pid = pid, .name = name, .job = job, .use.memory = 1e6 * pid};
    return &g_fake[g_fakes++];
}

static void start(void) {
    apps_close();
    g_fakes = 0;
    g_now = 1000;
}

static int top(usage_t by, float busy) { g_now += 2; return apps_top(by, g_now, busy, 0, g_app, 8); }

static void helpers_count_for_their_app(void) {
    start();
    fake_t *app = add(10, "Browser", JOB_OWN), *a = add(11, "Browser", JOB_OWN), *b = add(12, "Browser", JOB_OWN), *other = add(20, "Editor", JOB_OWN);
    app->main = 1;
    CHECK(top(BY_CPU, 0) == 0);  // only took stock
    app->use.cpu += 0.2, a->use.cpu += 2, b->use.cpu += 1, other->use.cpu += 2;
    CHECK(top(BY_CPU, 2.6f) == 2);
    CHECK_STR(g_app[0].name, "Browser");
    CHECK_NEAR(g_app[0].value, 1.6, 1e-5);
    CHECK(g_app[0].pid == 10 && g_app[0].processes == 3 && g_app[0].own);  // the app itself, not its busiest helper
    CHECK_NEAR(g_app[1].value, 1, 1e-5);
}

static void a_job_is_counted_once(void) {
    start();
    fake_t *a = add(100, "daemon", 77), *b = add(101, "daemon", 77);
    add(102, "secret", JOB_NONE)->use.cpu = 50;
    top(BY_CPU, 0);
    a->use.cpu = b->use.cpu = 4;  // both answer for the whole job
    CHECK(top(BY_CPU, 2) == 1);
    CHECK_NEAR(g_app[0].value, 2, 1e-5);
    CHECK(!g_app[0].own);
    a->gone = 1;  // whoever spoke for the job left: the other one takes over
    top(BY_CPU, 2);
    b->use.cpu += 2;
    top(BY_CPU, 1);
    b->use.cpu += 2;
    CHECK(top(BY_CPU, 1) == 1 && g_app[0].pid == 101);
    CHECK_NEAR(g_app[0].value, 1, 1e-5);
}

static void newcomers_count_from_the_start(void) {
    start();
    add(10, "Old", JOB_OWN);
    top(BY_CPU, 0);
    top(BY_CPU, 0);
    top(BY_CPU, 0);
    add(30, "New", JOB_OWN)->use.cpu = 1;
    CHECK(top(BY_CPU, 0.5f) == 1);
    CHECK_STR(g_app[0].name, "New");
    CHECK_NEAR(g_app[0].value, 0.5, 1e-5);
}

static void idle_ones_wait_for_their_turn(void) {
    start();
    fake_t *busy = add(8, "Busy", JOB_OWN), *idle[32];
    for (int i = 0; i < 32; i++) idle[i] = add(40 + i, "Idle", JOB_OWN);
    for (int i = 0; i < 2; i++) busy->use.cpu += 2, top(BY_CPU, 1);
    int before = 0, after = 0, rounds = 16;
    for (int i = 0; i < 32; i++) before += idle[i]->reads;
    for (int i = 0; i < rounds; i++) busy->use.cpu += 2, top(BY_CPU, 1);
    for (int i = 0; i < 32; i++) after += idle[i]->reads;
    CHECK(after - before == 32 * rounds / 8);
    CHECK(busy->reads == rounds + 2);

    idle[5]->use.cpu += 6, busy->use.cpu += 2;  // load that nobody known explains: look at everybody
    CHECK(top(BY_CPU, 4) == 2);  // found, though as an average since it was last looked at
    for (int i = 0; i < 32; i++) after -= idle[i]->reads;
    CHECK(after == -32);
    idle[5]->use.cpu += 6, busy->use.cpu += 2;
    top(BY_CPU, 4);
    CHECK_STR(g_app[0].name, "Idle");
    CHECK_NEAR(g_app[0].value, 3, 1e-5);
}

static void small_changes_on_a_busy_machine_cause_no_sweep(void) {
    start();
    fake_t *busy = add(8, "Busy", JOB_OWN), *idle = add(41, "Idle", JOB_OWN);  // its turn never comes below
    for (int i = 0; i < 2; i++) busy->use.cpu += 20, top(BY_CPU, 10);
    int before = idle->reads;
    busy->use.cpu += 20;
    top(BY_CPU, 10.9f);  // 0.9 cores more is less than a tenth of the load
    CHECK(idle->reads == before);
    busy->use.cpu += 20;
    top(BY_CPU, 12);
    CHECK(idle->reads == before + 1);
}

static void every_kind_of_use(void) {
    start();
    fake_t *a = add(10, "A", JOB_OWN), *b = add(20, "B", JOB_OWN);
    a->use.energy = b->use.energy = 1;
    top(BY_POWER, 0);
    a->use.energy += 6, b->use.read += 4e6, b->use.written += 2e6;
    CHECK(top(BY_POWER, 0) == 1);
    CHECK_NEAR(g_app[0].value, 3, 1e-5);
    b->use.read += 4e6, b->use.written += 2e6;
    apps_close();
    top(BY_DISK, 0);
    b->use.read += 4e6, b->use.written += 2e6;
    CHECK(top(BY_DISK, 0) == 1);
    CHECK_NEAR(g_app[0].value, 2e6, 1);
    CHECK_NEAR(g_app[0].second, 1e6, 1);
    CHECK(top(BY_MEMORY, 0) == 2);
    CHECK_STR(g_app[0].name, "B");
    g_gpu[0] = (gpu_client_t){10, 0.2f}, g_gpu[1] = (gpu_client_t){10, 0.1f}, g_gpu[2] = (gpu_client_t){999, 0.5f}, g_gpus = 3;
    CHECK(top(BY_GPU, 0) == 1);  // 999 is gone already
    CHECK_NEAR(g_app[0].value, 0.3, 1e-5);
    g_net[0] = (net_client_t){20, 5, 7}, g_nets = 1;
    CHECK(top(BY_NETWORK, 0) == 1 && g_app[0].second == 7);
}

static void busiest(float busy, const char *want, float cores) {
    char name[APP_NAME] = "";
    float c = 0;
    g_now += 60;
    CHECK(apps_busiest(g_now, busy, name, sizeof name, &c));
    CHECK_STR(name, want);
    CHECK_NEAR(c, cores, 0.02);
}

// A build: compilers live for a second, between two looks. What they used shows up only as
// time of exited children of the process that waited for them.
static void an_old_job_does_not_count_at_once(void) {
    start();
    add(1, "a", JOB_OWN);
    top(BY_CPU, 0);
    top(BY_CPU, 0);
    fake_t *d = add(50, "daemon", 77);
    d->use.cpu = 5000;
    CHECK(top(BY_CPU, 0) == 0);
    d->use.cpu += 2;
    CHECK(top(BY_CPU, 1) == 1);
    CHECK_NEAR(g_app[0].value, 1, 1e-5);
}

static void a_helpers_row_stands_for_its_app(void) {
    start();
    add(10, "Browser", JOB_OWN)->main = 1;
    add(11, "Browser", JOB_OWN);
    g_nets = 1, g_net[0] = (net_client_t){.pid = 11, .in = 100};
    g_responsible = 10;
    CHECK(top(BY_NETWORK, 0) == 1);
    CHECK(g_app[0].pid == 10);
    g_fake[0].name = "Terminal";
    start();
    add(10, "Terminal", JOB_OWN)->main = 1;
    add(11, "curl", JOB_OWN);
    CHECK(top(BY_NETWORK, 0) == 1);
    CHECK(g_app[0].pid == 11);
    g_nets = 0, g_responsible = 0;
}

static void naming_the_busiest_keeps_the_watts(void) {
    char name[APP_NAME];
    float cores;
    start();
    fake_t *a = add(1, "a", JOB_OWN);
    a->use.energy = 1;
    top(BY_POWER, 0);
    a->use.energy += 6;
    CHECK(top(BY_POWER, 0) == 1);
    a->use.energy += 6;
    apps_busiest(g_now + 1, 1, name, sizeof name, &cores);  // once a minute, in between
    a->use.energy += 6;
    CHECK(top(BY_POWER, 0) == 1);
    CHECK(g_app[0].value > 2);
}

static void exited_children_count_for_who_started_them(void) {
    start();
    char name[APP_NAME];
    float c;
    fake_t *build = add(10, "Builder", JOB_OWN), *music = add(20, "Music", JOB_OWN);
    build->use.children = 500;  // from long ago
    CHECK(!apps_busiest(g_now, 0, name, sizeof name, &c));
    build->use.cpu += 1, build->use.children += 300, music->use.cpu += 60;
    busiest(362.0f / 60, "Builder", 301.0f / 60);

    fake_t *child = add(11, "cc", JOB_OWN);  // this one is seen while it runs, and then exits
    child->use.cpu = 90, music->use.cpu += 30;
    busiest(2, "cc", 1.5f);
    child->gone = 1, build->use.children += 100, music->use.cpu += 60;  // 90 of these 100 s were counted already
    busiest(70.0f / 60, "Music", 1);
}

static void nobody_uses_more_than_the_whole_machine(void) {
    start();
    char name[APP_NAME];
    float c = 0, most = 0;
    fake_t *steady = add(8, "Steady", JOB_OWN), *late = add(41, "Late", JOB_OWN);
    for (int i = 0; i < 24; i++) {  // the second one starts working while it is not looked at
        g_now += 60;
        steady->use.cpu += 60, late->use.cpu += i >= 9 ? 24 : 0;
        if (apps_busiest(g_now, i >= 9 ? 1.4f : 1, name, sizeof name, &c)) most = fmaxf(most, c);
    }
    CHECK(most <= 1.41f);
}

static void a_burst_on_the_disk_ends(void) {
    start();
    fake_t *a = add(10, "A", JOB_OWN);
    for (int i = 0; i < 4; i++) top(BY_DISK, 0);
    int shown = 0;
    a->use.read += 4e6;
    for (int i = 0; i < 16; i++) shown += top(BY_DISK, 0);
    CHECK(shown <= 1);
}

static void nothing_is_left_after_closing(void) {
    CHECK(apps_bytes() > 0);
    apps_close();
    CHECK(apps_bytes() == 0);
}

int main(void) {
    RUN(helpers_count_for_their_app);
    RUN(a_job_is_counted_once);
    RUN(newcomers_count_from_the_start);
    RUN(idle_ones_wait_for_their_turn);
    RUN(small_changes_on_a_busy_machine_cause_no_sweep);
    RUN(every_kind_of_use);
    RUN(an_old_job_does_not_count_at_once);
    RUN(a_helpers_row_stands_for_its_app);
    RUN(naming_the_busiest_keeps_the_watts);
    RUN(exited_children_count_for_who_started_them);
    RUN(nobody_uses_more_than_the_whole_machine);
    RUN(a_burst_on_the_disk_ends);
    RUN(nothing_is_left_after_closing);
    return report();
}
