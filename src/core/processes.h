// processes: what the kernel knows about running processes.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    double cpu;            // seconds of one core, since the start
    double children;       // the same for children that have exited
    double energy;         // joules spent by the CPU cores, 0 unless asked for
    double read, written;  // bytes from and to disks
    double memory;         // bytes in use now
} use_t;

int processes_list(pid_t *out, int max);  // every process, in ascending order

// Processes of this user are read one by one. Others can only be read as part of the launchd
// job they belong to, which this returns; the figures then cover the whole job.
typedef uint64_t job_t;
#define JOB_OWN 0       // not a job: a process of this user
#define JOB_NONE (~0ull)  // neither can be read
job_t process_job(pid_t pid);

int process_use(pid_t pid, job_t job, int energy, use_t *out);  // 0: nothing to read

pid_t process_responsible(pid_t pid);  // the app it works for as macOS sees it, itself, or 0

// The name people know it by: the app a helper belongs to, or the command. Returns 1 for
// the main process of an app.
int process_name(pid_t pid, char *out, size_t cap);

// The part of the above that only looks at the path, for tests.
typedef enum { PATH_COMMAND, PATH_SERVICE, PATH_APP_HELPER, PATH_APP } path_kind_t;
path_kind_t name_from_path(const char *path, char *out, size_t cap);
size_t app_in_path(const char *path);  // up to the end of the outermost ".app", 0: not inside an app
int looks_like_version(const char *name);  // "2.1.357", "v18.2": says nothing about the program
