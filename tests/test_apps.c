// The ranking, on a machine made up here: the functions below stand in for processes.c,
// gpuclients.c and netclients.c.
#include "apps.h"
#include "gpuclients.h"
#include "netclients.h"
#include "processes.h"
#include "test.h"

typedef struct { pid_t pid; const char *name; int main; job_t job; use_t use; int reads, gone; } fake_t;
static fake_t g_fake[80];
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
static int g_gpu_open, g_net_open;
int gpu_clients(double now, float use, gpu_client_t *out, int max) { (void)now, (void)use, (void)max; g_gpu_open = 1; memcpy(out, g_gpu, sizeof g_gpu); return g_gpus; }
void gpu_clients_close(void) { g_gpu_open = 0; }
int net_clients(double now, net_client_t *out, int max) { (void)now, (void)max; g_net_open = 1; memcpy(out, g_net, sizeof g_net); return g_nets; }
void net_clients_close(void) { g_net_open = 0; }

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
    CHECK(g_app[0].pid == 10 && g_app[0].own);  // the app itself, not its busiest helper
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

    // Load that nobody known explains: ask one after the other, but only until it is found.
    // (This used to demand that all 32 are read, which is what makes a sweep expensive.)
    idle[5]->use.cpu += 6, busy->use.cpu += 2;
    CHECK(top(BY_CPU, 4) == 2);  // found, though as an average since it was last looked at
    for (int i = 0; i < 32; i++) after -= idle[i]->reads;
    CHECK(after == -10);  // the first six, and four whose turn it was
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

static int all_reads(void) {
    int n = 0;
    for (int i = 0; i < g_fakes; i++) n += g_fake[i].reads;
    return n;
}

static void load_nobody_can_read_is_looked_for_twice(void) {
    start();
    fake_t *busy = add(8, "Busy", JOB_OWN);
    for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
    for (int i = 0; i < 3; i++) busy->use.cpu += 2, top(BY_CPU, 1);
    int before = all_reads();
    busy->use.cpu += 2, top(BY_CPU, 4);  // three cores of a process that we may not read
    CHECK(all_reads() - before == 41);
    busy->use.cpu += 2, top(BY_CPU, 4);
    CHECK(all_reads() - before == 2 * 41);
    before = all_reads();
    for (int i = 0; i < 8; i++) busy->use.cpu += 2, top(BY_CPU, 4);
    CHECK(all_reads() - before == 8 + 40);  // everybody idle has had one turn
}

static void who_follows_short_lived_ones_is_found(void) {
    start();
    fake_t *a = add(301, "A", JOB_OWN);  // its turn is not soon
    for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
    for (int i = 0; i < 5; i++) top(BY_CPU, 0);
    top(BY_CPU, 4);  // whoever that was has left already
    a->use.cpu += 8;
    CHECK(top(BY_CPU, 4) == 1);
    CHECK(!strcmp(g_app[0].name, "A"));
}

// The last one that was busy is asked first when load is missing.
static void whoever_was_busy_lately_is_asked_first(void) {
    start();
    fake_t *late = add(110, "Late", JOB_OWN);
    for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
    top(BY_CPU, 0);
    late->use.cpu += 4, top(BY_CPU, 2);
    top(BY_CPU, 0);
    int before = all_reads(), its = late->reads;
    late->use.cpu += 4;
    CHECK(top(BY_CPU, 2) == 1);
    CHECK_STR(g_app[0].name, "Late");
    CHECK(late->reads == its + 1 && all_reads() - before == 1 + 5);  // and those whose turn it was
}

static void memory_page_reads_its_rows(void) {
    start();
    fake_t *small[40], *big[8];
    for (int i = 0; i < 40; i++) small[i] = add(40 + i, "Small", JOB_OWN), small[i]->use.memory = 1;
    static const char *name[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
    for (int i = 0; i < 8; i++) big[i] = add(200 + i, name[i], JOB_OWN), big[i]->use.memory = 1e9 - i;
    CHECK(top(BY_MEMORY, 0) == 8);
    CHECK(all_reads() == 48);  // one full look
    for (int i = 0; i < 8; i++) {
        big[7]->use.memory += 1e6, small[3]->use.cpu += 20;
        top(BY_MEMORY, 10);  // a busy process is of no interest here, and neither is missing load
        CHECK_STR(g_app[0].name, "H");
        CHECK_NEAR(g_app[0].value, 1e9 - 7 + 1e6 * (i + 1), 200);
    }
    CHECK(all_reads() == 48 + 8 * 8 + 40);
    int before = all_reads();
    top(BY_CPU, 10), top(BY_CPU, 10);  // rates need two looks at everybody again
    CHECK(all_reads() == before + 2 * 48);
}

static void watts_are_there_after_switching(void) {
    start();
    fake_t *idle = add(41, "Idle", JOB_OWN);
    idle->use.energy = 100;
    for (int i = 0; i < 3; i++) top(BY_CPU, 0);
    idle->use.energy += 1, top(BY_POWER, 0);
    idle->use.energy += 1;
    CHECK(top(BY_POWER, 0) == 1);
    CHECK_NEAR(g_app[0].value, 0.5, 1e-5);
    char name[APP_NAME];
    float c;
    apps_busiest(g_now + 1, 0, name, sizeof name, &c);  // the minute ends while the page is open
    int rows = 0;
    for (int i = 0; i < 8; i++) idle->use.energy += 1, rows = top(BY_POWER, 0);
    CHECK(rows == 1);  // it had its turn once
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

static float g_cores;

// What a look costs, in reads. minutes: since the previous one.
static int look(double minutes, float busy, const char *want) {
    char name[APP_NAME] = "";
    int before = all_reads();
    g_now += minutes * 60, g_cores = 0;
    CHECK(apps_busiest(g_now, busy, name, sizeof name, &g_cores));
    CHECK_STR(name, want);
    return all_reads() - before;
}

static void take_stock(void) {
    char name[APP_NAME] = "nobody";
    float c = -1;
    CHECK(!apps_busiest(g_now, 1, name, sizeof name, &c));
    CHECK_STR(name, "nobody");
}

static void everybody_is_asked_only_if_it_could_matter(void) {
    start();
    fake_t *a = add(300, "A", JOB_OWN), *b = add(301, "B", JOB_OWN);
    for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
    take_stock();
    a->use.cpu += 120, look(1, 2, "A");
    a->use.cpu += 120;
    CHECK(look(1, 3.9f, "A") <= 7);  // 114 seconds are missing, fewer than A has used
    CHECK_NEAR(g_cores, 2, 1e-4);
    a->use.cpu += 60, b->use.cpu += 120;
    CHECK(look(1, 3, "B") == 42);
}

static void time_collected_over_minutes_is_not_from_the_last(void) {
    start();
    fake_t *a = add(300, "A", JOB_OWN), *slow = add(41, "Slow", JOB_OWN);
    take_stock();
    a->use.cpu += 120, look(1, 2, "A");
    for (int i = 0; i < 5; i++) a->use.cpu += 120, slow->use.cpu += 2, look(1, 122.0f / 60, "A");
    CHECK(slow->reads == 2);  // when taking stock, and when A was new
    a->use.cpu += 9, slow->use.cpu += 2;  // it has collected 12 seconds, of which 8 could be new
    look(1, 23.0f / 60, "A");
    CHECK(slow->reads == 3);
    CHECK_NEAR(g_cores, 9.0 / 60, 1e-4);
}

// Looks are 30 seconds to 5 minutes apart, and an answer is the average over all of it.
static void any_span_is_averaged(void) {
    static const double minutes[] = {0.5, 1, 2, 5};
    for (int k = 0; k < 4; k++) {
        double s = minutes[k] * 60;
        start();
        fake_t *a = add(300, "A", JOB_OWN), *late = add(41, "Late", JOB_OWN);
        for (int i = 0; i < 40; i++) add(100 + i, "Idle", JOB_OWN);
        take_stock();
        for (int i = 0; i < 5; i++) {
            a->use.cpu += 2 * s;
            look(minutes[k], 2, "A");
            CHECK_NEAR(g_cores, 2, 1e-3);
        }
        CHECK(late->reads == 2);
        late->use.cpu += 1.5 * s;  // not read for four looks, or 20 minutes
        look(minutes[k], 1.5f, "Late");
        CHECK(g_cores > 0.95f && g_cores < 1.501f);
        late->use.cpu += 1.5 * s;
        look(minutes[k], 1.5f, "Late");
        CHECK_NEAR(g_cores, 1.5, 1e-3);

        g_now += s / 2, a->use.cpu += s / 2;  // the panel is opened in between, and closed again
        apps_top(BY_CPU, g_now, 1, 0, g_app, 8);
        for (int i = 0; i < 3; i++) top(BY_CPU, 1);
        apps_pause();
        a->use.cpu += s / 2;
        look(minutes[k] / 2, (float)(s / (s + 6)), "A");
        CHECK_NEAR(g_cores, s / (s + 6), 1e-3);
    }
}

static void closing_starts_over(void) {
    start();
    fake_t *a = add(300, "A", JOB_OWN);
    take_stock();
    a->use.cpu += 60, look(1, 1, "A");
    apps_close();
    a->use.cpu += 5000, g_now += 60;
    take_stock();
    a->use.cpu += 300, look(5, 1, "A");
    CHECK_NEAR(g_cores, 1, 1e-4);
}

// Nobody else is active, so there is little to go by.
static void one_stuck_core_is_found(void) {
    static const double minutes[] = {1, 5};
    for (int k = 0; k < 2; k++)
        for (int unreadable = 0; unreadable <= 6; unreadable += 3) {
            double s = minutes[k] * 60;
            start();
            fake_t *small = add(300, "Small", JOB_OWN);
            for (int i = 0; i < 40; i++) add(40 + i, i == 5 ? "Stuck" : "Idle", JOB_OWN);
            fake_t *stuck = &g_fake[6];
            take_stock();
            for (int i = 0; i < 12; i++) small->use.cpu += 0.1 * s, look(minutes[k], 0.1f + (float)unreadable, "Small");
            small->use.cpu += 0.1 * s, stuck->use.cpu += 0.7 * s;
            look(minutes[k], 0.8f, "Stuck");
            CHECK(g_cores > 0.25f && g_cores < 0.8f);
            small->use.cpu += 0.1 * s, stuck->use.cpu += 0.7 * s;
            look(minutes[k], 0.8f, "Stuck");
            CHECK_NEAR(g_cores, 0.7, 1e-3);
        }
}

// A process that waits for others uses nothing itself, but is asked every time.
static void a_build_costs_no_full_looks(void) {
    static const double minutes[] = {1, 5};
    for (int k = 0; k < 2; k++) {
        start();
        fake_t *make = add(302, "make", JOB_OWN);
        for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
        take_stock();
        for (int i = 0; i < 6; i++) {
            make->use.children += 8 * 60 * minutes[k];
            int reads = look(minutes[k], 8.2f, "make");
            CHECK(i ? reads <= 7 : reads == 41);
            CHECK_NEAR(g_cores, 8, 1e-3);
        }
    }
}

static void an_old_job_only_takes_stock_in_a_look(void) {
    start();
    fake_t *a = add(300, "A", JOB_OWN);
    take_stock();
    a->use.cpu += 60, look(1, 1, "A");
    fake_t *job = add(50, "daemon", 77);
    job->use.cpu = 5000, a->use.cpu += 60;
    look(1, 2, "A");
    CHECK_NEAR(g_cores, 1, 1e-4);
    job->use.cpu += 90, a->use.cpu += 60;
    look(1, 2.5f, "daemon");
    CHECK_NEAR(g_cores, 1.5, 1e-4);
}

static void disk_rates_end_after_opening_the_page(void) {
    start();
    fake_t *a = add(12, "A", JOB_OWN);
    for (int i = 0; i < 4; i++) top(BY_CPU, 0);
    a->use.written += 4e6;  // seen by the page of the disk, or by nobody
    int shown = 0;
    for (int i = 0; i < 6; i++) shown += top(BY_DISK, 0);
    CHECK(shown <= 1 && !top(BY_DISK, 0));
}

static void only_the_answer_after_a_sleep_is_lost(void) {
    start();
    fake_t *a = add(300, "A", JOB_OWN), *b = add(41, "B", JOB_OWN);
    take_stock();
    a->use.cpu += 60, look(1, 1, "A");
    char name[APP_NAME];
    float c;
    a->use.cpu += 100, b->use.cpu += 5;
    apps_busiest(g_now += 8 * 3600, 2, name, sizeof name, &c);  // with a load that is not the average
    b->use.cpu += 60;
    look(1, 1, "B");
    CHECK_NEAR(g_cores, 1, 1e-3);
}

static void only_the_open_page_is_followed(void) {  // both cost something for as long as they run
    app_t app[3];
    start();
    add(10, "App", JOB_OWN);
    apps_top(BY_GPU, g_now, 0, 0, app, 3);
    CHECK(g_gpu_open && !g_net_open);
    apps_top(BY_NETWORK, g_now + 2, 0, 0, app, 3);
    CHECK(!g_gpu_open && g_net_open);
    apps_top(BY_CPU, g_now + 4, 0, 0, app, 3);
    CHECK(!g_gpu_open && !g_net_open);
}

static void nothing_is_left_after_closing(void) {
    CHECK(apps_bytes() > 0);
    apps_close();
    CHECK(apps_bytes() == 0);
}

// The owner of a helper cannot be read, so its name comes up only after the rows were added up.
static void a_name_may_come_last(void) {
    for (int names = 60; names < 70; names++) {
        start();
        static char name[80][8];
        for (int i = 0; i < names; i++) snprintf(name[i], sizeof name[i], "n%d", i), add(100 + i, name[i], JOB_OWN);
        add(10, "Owner", JOB_NONE);
        g_responsible = 10;
        CHECK(top(BY_MEMORY, 0) == 8);
        CHECK(g_app[0].pid == 100 + names - 1);
        g_responsible = 0;
    }
}

// The panel stays open while the Mac sleeps. Averages over a night make everybody look idle.
static void rates_are_back_soon_after_a_sleep(void) {
    start();
    fake_t *a = add(301, "A", JOB_OWN);  // its turn is not soon
    for (int i = 0; i < 40; i++) add(40 + i, "Idle", JOB_OWN);
    for (int i = 0; i < 5; i++) a->use.cpu += 6, top(BY_CPU, 3);
    g_now += 8 * 3600;
    a->use.cpu += 6, top(BY_CPU, 3);
    a->use.cpu += 6;
    CHECK(top(BY_CPU, 3) == 1);
    CHECK_NEAR(g_app[0].value, 3, 1e-3);
}

static void a_process_that_becomes_another_gets_its_name(void) {
    start();
    char name[APP_NAME];
    float cores;
    fake_t *f = add(50, "bash", JOB_OWN);
    top(BY_CPU, 0);
    f->use.cpu += 2;
    top(BY_CPU, 1);
    CHECK_STR(g_app[0].name, "bash");
    f->name = "java";
    for (int i = 0; i < 8; i++) f->use.cpu += 2, top(BY_CPU, 1);
    CHECK_STR(g_app[0].name, "java");

    start();  // the same for the history's captions
    f = add(50, "bash", JOB_OWN);
    apps_busiest(g_now, 1, name, sizeof name, &cores);
    f->use.cpu += 60;
    CHECK(apps_busiest(g_now += 60, 1, name, sizeof name, &cores));
    CHECK_STR(name, "bash");
    f->name = "java", f->use.cpu += 60;
    CHECK(apps_busiest(g_now += 60, 1, name, sizeof name, &cores));
    CHECK_STR(name, "java");
}

int main(void) {
    RUN(a_process_that_becomes_another_gets_its_name);
    RUN(rates_are_back_soon_after_a_sleep);
    RUN(a_name_may_come_last);
    RUN(helpers_count_for_their_app);
    RUN(a_job_is_counted_once);
    RUN(newcomers_count_from_the_start);
    RUN(idle_ones_wait_for_their_turn);
    RUN(small_changes_on_a_busy_machine_cause_no_sweep);
    RUN(load_nobody_can_read_is_looked_for_twice);
    RUN(who_follows_short_lived_ones_is_found);
    RUN(whoever_was_busy_lately_is_asked_first);
    RUN(memory_page_reads_its_rows);
    RUN(watts_are_there_after_switching);
    RUN(every_kind_of_use);
    RUN(an_old_job_does_not_count_at_once);
    RUN(a_helpers_row_stands_for_its_app);
    RUN(naming_the_busiest_keeps_the_watts);
    RUN(exited_children_count_for_who_started_them);
    RUN(nobody_uses_more_than_the_whole_machine);
    RUN(a_burst_on_the_disk_ends);
    RUN(everybody_is_asked_only_if_it_could_matter);
    RUN(time_collected_over_minutes_is_not_from_the_last);
    RUN(any_span_is_averaged);
    RUN(closing_starts_over);
    RUN(one_stuck_core_is_found);
    RUN(a_build_costs_no_full_looks);
    RUN(an_old_job_only_takes_stock_in_a_look);
    RUN(disk_rates_end_after_opening_the_page);
    RUN(only_the_answer_after_a_sleep_is_lost);
    RUN(only_the_open_page_is_followed);
    RUN(nothing_is_left_after_closing);
    return report();
}
