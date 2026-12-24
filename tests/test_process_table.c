// Processes of a Mac made up here: the functions below stand in for the kernel. test_processes
// asks the real one about itself.
#include "processes.h"

#include "test.h"

#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <unistd.h>

static const struct { pid_t pid, parent, responsible; int own; const char *path, *title; } g_process[] = {
    {10, 1, 10, 1, "/Applications/Safari.app/Contents/MacOS/Safari", "Safari"},
    {11, 1, 10, 1, "/System/Library/WebKit.framework/XPCServices/com.apple.WebKit.WebContent.xpc/Contents/MacOS/com.apple.WebKit.WebContent", "x"},
    {12, 1, 12, 1, "/System/Library/Y.framework/XPCServices/com.apple.Helper.xpc/Contents/MacOS/com.apple.Helper", "x"},
    {13, 1, 20, 1, "/System/Library/Y.framework/XPCServices/com.apple.Helper.xpc/Contents/MacOS/com.apple.Helper", "x"},
    {20, 1, 20, 0, "/usr/libexec/backupd", "backupd"},
    {21, 20, 20, 0, "/usr/libexec/backupd-helper", "backupd-helper"},
    {30, 1, 30, 1, "/opt/tool/versions/2.1.357", "2.1.357"},
    {31, 1, 31, 1, "/usr/local/bin/node", "my-server"},
    {32, 1, 32, 1, "/usr/bin/a-command-with-a-long-name", "a-command-with-"},
    {33, 1, 33, 1, "", ""},
};
#define PROCESSES (int)(sizeof g_process / sizeof g_process[0])

static int at(pid_t pid) {
    for (int i = 0; i < PROCESSES; i++)
        if (g_process[i].pid == pid) return i;
    return -1;
}

int proc_listpids(uint32_t type, uint32_t info, void *out, int size) {
    (void)type, (void)info, (void)size;
    pid_t *pid = out;
    for (int i = 0; i < PROCESSES; i++) pid[PROCESSES - 1 - i] = g_process[i].pid;  // the newest first
    pid[PROCESSES] = 0;
    return (PROCESSES + 1) * (int)sizeof *pid;
}

int proc_pidinfo(int pid, int what, uint64_t arg, void *out, int size) {
    int i = at(pid);
    (void)arg;
    if (i < 0) return 0;
    memset(out, 0, (size_t)size);
    if (what == PROC_PIDT_SHORTBSDINFO) {
        struct proc_bsdshortinfo *info = out;
        info->pbsi_ppid = (uint32_t)g_process[i].parent;
        info->pbsi_uid = getuid() + !g_process[i].own;
    } else {
        *(uint64_t *)out = 500 + (uint64_t)pid;  // its job
    }
    return size;
}

static int g_flavor;
int proc_pid_rusage(int pid, int flavor, rusage_info_t *out) {
    struct rusage_info_v6 *r = (struct rusage_info_v6 *)out;
    if (at(pid) < 0) return -1;
    g_flavor = flavor;
    r->ri_user_time = 1000, r->ri_system_time = 500, r->ri_child_user_time = 20, r->ri_child_system_time = 10;
    r->ri_diskio_bytesread = 7, r->ri_diskio_byteswritten = 8, r->ri_phys_footprint = 9;
    if (flavor >= RUSAGE_INFO_V6) r->ri_energy_nj = 2000000000;
    return 0;
}
int mach_timebase_info(mach_timebase_info_t t) { t->numer = 1000000000, t->denom = 1; return 0; }  // one tick a second

int coalition_info_resource_usage(uint64_t id, void *out, size_t size);
int coalition_info_resource_usage(uint64_t id, void *out, size_t size) {
    uint64_t *field = out;
    if (id != 520) return -1;
    for (size_t i = 0; i < size / 8; i++) field[i] = i;
    return 0;
}
pid_t responsibility_get_pid_responsible_for_pid(pid_t pid);
pid_t responsibility_get_pid_responsible_for_pid(pid_t pid) { return at(pid) < 0 ? -1 : g_process[at(pid)].responsible; }

int proc_pidpath(int pid, void *out, uint32_t size) { int i = at(pid); return i < 0 ? 0 : (int)strlcpy(out, g_process[i].path, size); }
int proc_name(int pid, void *out, uint32_t size) { int i = at(pid); return i < 0 ? 0 : (int)strlcpy(out, g_process[i].title, size); }

// ----------------------------------------------------------------------------------------
static void the_list_is_in_order(void) {
    pid_t pid[32];
    for (int again = 0; again < 2; again++) {
        CHECK(processes_list(pid, 32) == PROCESSES + 1 && pid[0] == 0);
        for (int i = 0; i < PROCESSES; i++) CHECK(pid[i + 1] == g_process[i].pid);
    }
}

static void names_people_know(void) {
    static const struct { pid_t pid; const char *name; int app; } c[] = {
        {0, "kernel_task", 0}, {10, "Safari", 1},
        {11, "Safari", 0},          // works for it
        {12, "Helper", 0},          // for nobody else
        {13, "Helper", 0},          // for something that is no app
        {30, "tool", 0}, {31, "my-server", 0}, {32, "a-command-with-a-long-name", 0}, {33, "Unknown", 0}, {99, "Unknown", 0},
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        char name[48];
        CHECK(process_name(c[i].pid, name, sizeof name) == c[i].app);
        CHECK_STR(name, c[i].name);
    }
}

static void whose_figures_can_be_read(void) {
    CHECK(process_job(10) == JOB_OWN);
    CHECK(process_job(20) == 520);       // somebody else's: by its job
    CHECK(process_job(21) == JOB_NONE);  // started by another one, so it counts there
    CHECK(process_job(99) == JOB_NONE);  // has quit
}

static void figures_have_the_right_units(void) {
    use_t u;
    CHECK(process_use(10, JOB_OWN, 0, &u) && g_flavor == RUSAGE_INFO_V2);  // energy is expensive
    CHECK(u.cpu == 1500 && u.children == 30 && u.energy == 0 && u.read == 7 && u.written == 8 && u.memory == 9);
    CHECK(process_use(10, JOB_OWN, 1, &u) && u.energy == 2);
    CHECK(process_use(20, 520, 0, &u));  // the kernel's field numbers
    CHECK(u.cpu == 3 && u.children == 0 && u.read == 6 && u.written == 7 && u.memory == 40);
    CHECK_NEAR(u.energy, 11e-9, 1e-15);
    CHECK(!process_use(99, JOB_OWN, 0, &u) && !process_use(20, 521, 0, &u) && !process_use(21, JOB_NONE, 0, &u));
}

int main(void) {
    RUN(the_list_is_in_order);
    RUN(names_people_know);
    RUN(whose_figures_can_be_read);
    RUN(figures_have_the_right_units);
    return report();
}
