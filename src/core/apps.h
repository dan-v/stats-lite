// apps: who is using the machine. Adds up processes by the app they belong to and ranks the
// apps. Reading every process takes millions of instructions, so idle ones only get their
// turn now and then, or when the machine does work that those read so far don't explain.
#pragma once
#include <stddef.h>
#include <sys/types.h>

typedef enum { BY_CPU, BY_GPU, BY_MEMORY, BY_NETWORK, BY_DISK, BY_POWER } usage_t;  // as the panel's pages

#define APP_NAME 48

typedef struct {
    char name[APP_NAME];
    float value;    // cores; share of the GPU; bytes; bytes/s received; bytes/s read; watts
    float second;   // bytes/s sent; bytes/s written
    pid_t pid;      // the app itself, or its process that uses the most
    int processes;
    int own;        // runs as this user, who may quit it
} app_t;

// Ranks by one kind of use and returns the number of rows. Everything but memory is a rate,
// so the first call after opening (or for another kind) finds little. busy: cores in use on
// the whole machine, on average since the previous call. gpu: share of the GPU in use.
int apps_top(usage_t by, double now, float busy, float gpu, app_t *out, int max);

// The app that used the most CPU since the previous call, and how many cores that was on
// average. The first call only takes stock and returns 0. busy: as above.
int apps_busiest(double now, float busy, char *name, size_t cap, float *cores);

void apps_pause(void);  // nobody looks at the ranking: stop what runs on its own
void apps_close(void);  // forget everything
size_t apps_bytes(void);  // memory held
