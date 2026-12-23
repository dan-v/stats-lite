#include "sampler.h"
#include "test.h"

#include <stdlib.h>
#include <unistd.h>

static void memory_adds_up(void) {
    snapshot_t s = {0};
    sampler_memory(&(pages_t){.active = 500, .inactive = 300, .speculative = 20, .wired = 100, .compressed = 80, .purgeable = 40, .file_backed = 260}, 10, &s);
    CHECK(s.mem_used == 7000 && s.mem_cached == 3000);
    CHECK(s.mem_wired == 1000 && s.mem_compressed == 800 && s.mem_app == 5200);
    CHECK(s.mem_app + s.mem_wired + s.mem_compressed == s.mem_used);
    // The counters are not read at one moment, so they may contradict each other.
    sampler_memory(&(pages_t){.active = 10, .purgeable = 40}, 10, &s);
    CHECK(s.mem_used == 0 && s.mem_app == 0);
    sampler_memory(&(pages_t){.wired = 50, .compressed = 10, .file_backed = 30}, 10, &s);
    CHECK(s.mem_used == 300 && s.mem_app == 0);
}

// This Mac, whatever it is: nothing may be out of range.
static void real_readings_are_plausible(void) {
    snapshot_t s;
    sampler_init(&s);
    CHECK(s.cores > 0 && s.clusters > 0 && s.cluster_name[0][0] && s.mem_total > 1ull << 30);
    unsigned all = (1u << SRC_COUNT) - 1 - SOURCE(SRC_PURGEABLE);
    unsigned first = sampler_collect(all, 100, &s);
    CHECK(!(first & (SOURCE(SRC_CPU) | SOURCE(SRC_DISK))));  // one reading makes no rate
    usleep(300000);
    unsigned second = sampler_collect(all, 100.3, &s);
    CHECK(second & SOURCE(SRC_MEMORY) && second & SOURCE(SRC_DISK_SPACE) && second & SOURCE(SRC_NETWORK));
    CHECK(s.cpu >= 0 && s.cpu <= 1.001f);
    for (int i = 0; i < s.cores; i++) CHECK(s.core[i] >= 0 && s.core[i] <= 1.001f && s.cluster[i] < s.clusters);
    CHECK(s.mem_used > 0 && s.mem_used <= s.mem_total);
    CHECK(s.disk_free + s.disk_purgeable <= s.disk_total);
    CHECK(s.net_in >= 0 && s.disk_read >= 0 && s.gpu >= 0 && s.gpu <= 1);
    CHECK(s.watts >= 0 && s.watts < 500 && s.cpu_temp >= 0 && s.cpu_temp < 125);
    CHECK(!s.has_battery || (s.battery >= 0 && s.battery <= 1));
    CHECK(s.battery_health >= 0 && s.battery_health <= 1);
}

static void a_long_pause_is_no_rate(void) {
    snapshot_t s;
    sampler_init(&s);
    sampler_collect(SOURCE(SRC_CPU), 1000, &s);
    usleep(200000);
    CHECK(!(sampler_collect(SOURCE(SRC_CPU), 9000, &s) & SOURCE(SRC_CPU)));
}

static void a_very_short_interval_is_no_rate(void) {  // the panel opens right after a beat
    snapshot_t s;
    const unsigned rates = SOURCE(SRC_CPU) | SOURCE(SRC_DISK);
    sampler_init(&s);
    sampler_collect(rates, 20000, &s);
    usleep(20000);
    CHECK(!(sampler_collect(rates, 20000.02, &s) & rates));
}

int main(void) {
    RUN(memory_adds_up);
    RUN(real_readings_are_plausible);
    RUN(a_long_pause_is_no_rate);
    RUN(a_very_short_interval_is_no_rate);
    return report();
}
