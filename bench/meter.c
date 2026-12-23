// meter <seconds> <pid>   what a process costs per second. Printed are the median and the mean of
// steps of four seconds, in which everything has its turn: the median is what an update costs,
// the mean has the rare things in it too.
#include "meter.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define STEP 4
#define MAX_STEPS 300

static int ascending(const void *a, const void *b) {
    double d = *(const double *)a - *(const double *)b;
    return (d > 0) - (d < 0);
}

int main(int argc, char **argv) {
    static double cost[MAX_STEPS];
    if (argc != 3) return fprintf(stderr, "usage: meter <seconds> <pid>\n"), 2;
    int pid = atoi(argv[2]), steps = atoi(argv[1]) / STEP;
    steps = steps < 1 ? 1 : steps > MAX_STEPS ? MAX_STEPS : steps;
    meter_t first, last, m;
    if (!meter_read(pid, &first)) return fprintf(stderr, "cannot read process %d\n", pid), 1;
    last = first;
    for (int i = 0; i < steps; i++, last = m) {
        sleep(STEP);
        if (!meter_read(pid, &m)) return fprintf(stderr, "process %d is gone\n", pid), 1;
        cost[i] = (m.instructions - last.instructions) / 1e3 / (m.t - last.t);
    }
    qsort(cost, (size_t)steps, sizeof cost[0], ascending);
    double dt = last.t - first.t;  // thousand instructions (median, mean), wake-ups and milliwatts per second, megabytes, percent of one core
    printf("%.0f %.0f %.2f %.3f %.1f %.3f\n", cost[steps / 2], (last.instructions - first.instructions) / 1e3 / dt,
           (last.wakeups - first.wakeups) / dt, (last.joules - first.joules) * 1e3 / dt, last.megabytes,
           (last.cpu - first.cpu) * 100 / dt);
    return 0;
}
