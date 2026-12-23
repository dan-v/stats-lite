#include "processes.h"

#include <libproc.h>
#include <mach/mach_time.h>
#include <string.h>
#include <sys/param.h>
#include <sys/resource.h>
#include <unistd.h>

// Not in the public headers; what Activity Monitor and powerd use.
extern int coalition_info_resource_usage(uint64_t id, void *out, size_t size) __attribute__((weak_import));
extern pid_t responsibility_get_pid_responsible_for_pid(pid_t pid) __attribute__((weak_import));
#define PROC_PIDCOALITIONINFO 20
enum { C_CPU = 3, C_READ = 6, C_WRITTEN = 7, C_ENERGY = 11, C_MEMORY = 40, C_FIELDS };

#define PID_LIMIT 131072  // the kernel stops at 99999

int processes_list(pid_t *out, int max) {
    static uint64_t present[PID_LIMIT / 64];  // sorts by setting bits and picking them up in order
    int bytes = proc_listpids(PROC_ALL_PIDS, 0, out, max * (int)sizeof(pid_t)), n = 0;
    for (int i = 0; i < bytes / (int)sizeof(pid_t); i++)
        if (out[i] >= 0 && out[i] < PID_LIMIT) present[out[i] / 64] |= 1ull << (out[i] % 64);
    for (int w = 0; w < PID_LIMIT / 64; w++)
        for (; present[w]; present[w] &= present[w] - 1) out[n++] = w * 64 + __builtin_ctzll(present[w]);
    return n;
}

static double seconds(uint64_t ticks) {
    static double tick;
    if (!tick) {
        mach_timebase_info_data_t tb;
        mach_timebase_info(&tb);
        tick = (double)tb.numer / tb.denom / 1e9;
    }
    return (double)ticks * tick;
}

// Jobs are started by launchd. What a user starts as root (sudo, login) counts towards the
// job of the app it was started from, together with processes we read one by one.
job_t process_job(pid_t pid) {
    struct proc_bsdshortinfo info;
    uint64_t id[5];
    if (proc_pidinfo(pid, PROC_PIDT_SHORTBSDINFO, 0, &info, sizeof info) <= 0) return JOB_NONE;
    if (info.pbsi_uid == getuid()) return JOB_OWN;  // asking for the rest and being refused is expensive
    if (info.pbsi_ppid > 1 || !coalition_info_resource_usage) return JOB_NONE;
    return proc_pidinfo(pid, PROC_PIDCOALITIONINFO, 0, id, sizeof id) > 0 ? id[0] : JOB_NONE;
}

int process_use(pid_t pid, job_t job, int energy, use_t *out) {
    if (job == JOB_NONE) return 0;
    if (job == JOB_OWN) {
        struct rusage_info_v6 r = {0};
        if (proc_pid_rusage(pid, energy ? RUSAGE_INFO_V6 : RUSAGE_INFO_V2, (rusage_info_t *)&r) != 0) return 0;
        *out = (use_t){seconds(r.ri_user_time + r.ri_system_time), seconds(r.ri_child_user_time + r.ri_child_system_time),
                       (double)r.ri_energy_nj / 1e9, (double)r.ri_diskio_bytesread, (double)r.ri_diskio_byteswritten,
                       (double)r.ri_phys_footprint};
        return 1;
    }
    uint64_t c[C_FIELDS] = {0};
    if (coalition_info_resource_usage(job, c, sizeof c) != 0) return 0;
    *out = (use_t){seconds(c[C_CPU]), 0, (double)c[C_ENERGY] / 1e9, (double)c[C_READ], (double)c[C_WRITTEN], (double)c[C_MEMORY]};
    return 1;
}

pid_t process_responsible(pid_t pid) {
    return responsibility_get_pid_responsible_for_pid ? responsibility_get_pid_responsible_for_pid(pid) : 0;
}

// ---- Names ---------------------------------------------------------------------------
static void copy(char *out, size_t cap, const char *s, size_t n) {  // never cuts a character in two
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

int looks_like_version(const char *s) {
    s += *s == 'v';
    return *s >= '0' && *s <= '9' && strspn(s, "0123456789.-_") == strlen(s);
}

path_kind_t name_from_path(const char *path, char *out, size_t cap) {
    const char *app = strstr(path, ".app/");
    if (app) {
        const char *name = app, *inside = app + 5;
        while (name > path && name[-1] != '/') name--;
        copy(out, cap, name, (size_t)(app - name));
        return !strncmp(inside, "Contents/MacOS/", 15) && !strchr(inside + 15, '/') ? PATH_APP : PATH_APP_HELPER;
    }
    // The file name, or, where that is only a version, the folder that says more:
    // ~/.local/share/claude/versions/2.1.357
    const char *end = path + strlen(path), *name = end;
    for (;;) {
        while (name > path && name[-1] != '/') name--;
        copy(out, cap, name, (size_t)(end - name));
        if (name <= path + 1 || !(looks_like_version(out) || !strcasecmp(out, "versions") || !strcmp(out, "bin") || !strcmp(out, "current"))) break;
        end = --name;
    }
    if (!strncmp(out, "com.apple.", 10)) memmove(out, out + 10, strlen(out + 10) + 1);
    return strstr(path, ".xpc/") || strstr(path, ".appex/") ? PATH_SERVICE : PATH_COMMAND;
}

int process_name(pid_t pid, char *out, size_t cap) {
    char path[PROC_PIDPATHINFO_MAXSIZE] = "", title[2 * MAXCOMLEN + 1] = "", app[64];
    if (pid == 0) {
        strlcpy(out, "kernel_task", cap);
        return 0;
    }
    proc_pidpath(pid, path, sizeof path);
    path_kind_t kind = name_from_path(path, out, cap);
    if (kind == PATH_SERVICE) {  // it may be working for an app
        pid_t owner = process_responsible(pid);
        if (owner > 0 && owner != pid && proc_pidpath(owner, path, sizeof path) > 0 && name_from_path(path, app, sizeof app) >= PATH_APP_HELPER)
            strlcpy(out, app, cap);
    } else if (kind == PATH_COMMAND && proc_name(pid, title, sizeof title) > 0 && !looks_like_version(title) && strncmp(out, title, strlen(title))) {
        strlcpy(out, title, cap);  // set by the process itself, unless it is the file name cut short
    }
    if (!out[0]) strlcpy(out, "Unknown", cap);
    return kind == PATH_APP;
}
