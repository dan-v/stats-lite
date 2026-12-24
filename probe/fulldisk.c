// The history on a volume that is full. One process keeps the file open while the volume fills up
// and gets space again, as the app would. Every line says how many minutes of each part have what this
// process wrote, and of the others how many have what was there before (written with VALUE=0.1).
#include "history.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define UNIX (60.0 * 29000000)
#define PART 300  // minutes

static float g_avg[HISTORY_MINUTES], g_peak[HISTORY_MINUTES], g_value = 0.9f;

static void add(int from, int to) {
    for (int m = from; m < to; m++)
        for (int s = 0; s < H_COUNT; s++) history_add((series_t)s, m * 60.0 + 100, UNIX + m * 60.0, 60, g_value);
}

static void count(const char *when, int parts) {
    printf("%-34s", when);
    history_minutes(H_CPU, UNIX + (HISTORY_MINUTES - 1) * 60.0, HISTORY_MINUTES, g_avg, g_peak, HISTORY_MINUTES);
    for (int p = 0; p < parts; p++) {
        int n = 0, old = 0;
        for (int m = 0; m < PART; m++) n += g_avg[p * PART + m] > 0.4f, old += g_avg[p * PART + m] <= 0.4f;
        printf(old ? " %d+%d" : " %d", n, old);
    }
    printf("\n");
    fflush(stdout);
}

static void run(const char *command) {
    fflush(stdout);
    if (system(command)) printf("  (that ended with an error)\n");
}

int main(int argc, char **argv) {  // path fill empty | path - fill empty | path
    if (getenv("VALUE")) g_value = (float)atof(getenv("VALUE"));
    history_open(argv[1]);
    if (argc < 4) { count("read again", 3); return 0; }
    int full = !strcmp(argv[2], "-");  // from the start
    if (full) run(argv[3]);
    add(0, PART);
    if (!full) run(argv[2]);
    add(PART, 2 * PART);
    sync(); sleep(1);
    count("while the volume is full", 2);
    run(argv[full ? 4 : 3]);
    add(2 * PART, 3 * PART + 1);
    count("with space again", 3);
    history_close();
    return 0;
}
