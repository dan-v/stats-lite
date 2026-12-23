#include "demo.h"

#include "history.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

void demo_snapshot(snapshot_t *s) {
    *s = (snapshot_t){
        .cpu = 0.39f, .cpu_user = 0.28f, .cpu_system = 0.11f, .load = 5.42f, .cores = 14, .clusters = 2,
        .cluster_name = {"Performance", "Efficiency"},
        .has_gpu = 1, .gpu = 0.12f, .gpu_memory = 1900ull << 20,
        .mem_total = 36ull << 30, .mem_used = 23100ull << 20, .mem_app = 13900ull << 20, .mem_wired = 4300ull << 20,
        .mem_compressed = 4900ull << 20, .mem_cached = 9800ull << 20, .swap_used = 1200ull << 20, .mem_pressure = 1,
        .online = 1, .net_in = 1.24e6, .net_out = 84e3, .interface = "en0", .network = "Wi-Fi", .address = "192.168.1.20",
        .disk_total = 994662584320, .disk_free = 218700000000, .disk_purgeable = 31400000000, .disk_read = 6.4e6, .disk_write = 2.1e6,
        .watts = 18.3f, .cpu_temp = 62, .gpu_temp = 54, .fans = 2, .fan_rpm = {1350, 1455},
        .has_battery = 1, .battery = 0.82f, .battery_minutes = 312, .battery_health = 0.94f, .battery_cycles = 214,
        .accessories = 2, .accessory = {{"Magic Trackpad", 0.76f}, {"AirPods Pro", 0.45f}},
        .boot_time = (int64_t)DEMO_UNIX - 3 * 86400 - 4 * 3600 - 700,
    };
    for (int i = 0; i < s->cores; i++) {
        static const float use[] = {0.82f, 0.64f, 0.71f, 0.35f, 0.28f, 0.44f, 0.19f, 0.09f, 0.31f, 0.12f, 0.58f, 0.49f, 0.41f, 0.33f};
        s->core[i] = use[i];
        s->cluster[i] = i >= 10;
    }
}

static float noise(uint32_t *seed) {  // -1 .. 1
    *seed = *seed * 1664525u + 1013904223u;
    return (float)(*seed >> 8) / (float)(1 << 23) - 1;
}

// A slow drift with bursts on top, the way real machines look.
static float wave(uint32_t *seed, float *state, float base, float swing, float burst) {
    *state += (base - *state) * 0.08f + noise(seed) * swing;
    if (noise(seed) > 1 - 2 * burst) *state += base * 1.6f;
    return fmaxf(*state, 0);
}

void demo_history(void) {
    static const struct { float base, swing, burst, max; } shape[H_COUNT] = {
        [H_CPU] = {0.24f, 0.035f, 0.02f, 1},           [H_CPU_SYSTEM] = {0.08f, 0.01f, 0.01f, 0.4f}, [H_GPU] = {0.12f, 0.02f, 0.03f, 1},
        [H_MEMORY] = {0.62f, 0.002f, 0, 1},            [H_NET_IN] = {6e5f, 1.6e5f, 0.03f, 4e6f},     [H_NET_OUT] = {1.2e5f, 3e4f, 0.02f, 1e6f},
        [H_DISK_READ] = {4e6f, 9e5f, 0.03f, 4e7f},     [H_DISK_WRITE] = {2e6f, 6e5f, 0.02f, 3e7f},   [H_POWER] = {15, 1.2f, 0.02f, 60},
        [H_TEMPERATURE] = {58, 0.7f, 0, 98},
    };
    snapshot_t m;
    demo_snapshot(&m);
    const float now[H_COUNT] = {
        [H_CPU] = m.cpu, [H_CPU_SYSTEM] = m.cpu_system, [H_GPU] = m.gpu, [H_MEMORY] = (float)m.mem_used / (float)m.mem_total,
        [H_NET_IN] = (float)m.net_in, [H_NET_OUT] = (float)m.net_out, [H_DISK_READ] = (float)m.disk_read, [H_DISK_WRITE] = (float)m.disk_write,
        [H_POWER] = m.watts, [H_TEMPERATURE] = m.cpu_temp,
    };
    history_open(NULL);
    for (int s = 0; s < H_COUNT; s++) {
        uint32_t seed = 77 + (uint32_t)s * 13;
        float v = shape[s].base;
        for (int ago = HISTORY_MINUTES - 1; ago > 0; ago--) {
            double t = DEMO_UNIX - ago * 60, hour = fmod(t / 3600, 24);
            float day = s == H_MEMORY ? 1 : 0.35f + 0.9f * expf(-powf(((float)hour - 14) / 5, 2));
            history_add((series_t)s, DEMO_NOW - ago * 60, t, 60, fminf(wave(&seed, &v, shape[s].base * day, shape[s].swing, shape[s].burst), shape[s].max));
        }
        for (int k = LIVE_SECONDS; k >= 0; k--) {
            float y = fminf(wave(&seed, &v, shape[s].base, shape[s].swing * 0.6f, shape[s].burst * 0.6f), shape[s].max);
            float late = k < 40 ? 1 - (float)k / 40 : 0;  // the graphs end at the numbers above them
            late *= late * (3 - 2 * late);
            history_add((series_t)s, DEMO_NOW - k, DEMO_UNIX - k, 1, y + (now[s] - y) * late);
        }
    }
    static const char *const names[] = {"Xcode", "Safari", "Final Cut Pro", "Docker", "Blender"};
    for (int ago = 1; ago < HISTORY_MINUTES; ago += 7) history_set_top(DEMO_UNIX - ago * 60, names[ago / 7 % 5], 2.5f);
}

int demo_apps(usage_t by, app_t *out, int max) {
    static const struct { const char *name; float cpu, gpu, memory, in, out, read, written, watts; int processes, own; } app[] = {
        {"Xcode", 2.84f, 0.012f, 5.2e9f, 0, 0, 2.9e6f, 1.4e6f, 4.1f, 14, 1},
        {"Safari", 0.91f, 0.031f, 3.7e9f, 1.1e6f, 5.2e4f, 1.1e6f, 2.4e5f, 1.6f, 23, 1},
        {"WindowServer", 0.34f, 0.052f, 8.1e8f, 0, 0, 0, 0, 0.7f, 1, 0},
        {"Docker", 0.29f, 0, 2.9e9f, 9.4e4f, 1.2e4f, 1.9e6f, 3.1e5f, 0.5f, 6, 1},
        {"Music", 0.12f, 0.002f, 4.1e8f, 3.2e4f, 1.1e3f, 9e4f, 0, 0.2f, 2, 1},
        {"mds_stores", 0.09f, 0, 3.3e8f, 0, 0, 4.2e5f, 1.6e5f, 0.1f, 1, 0},
        {"Übersicht", 0.06f, 0.004f, 2.6e8f, 0, 0, 0, 0, 0.1f, 3, 1},
        {"kernel_task", 0.05f, 0, 5.4e8f, 0, 0, 0, 0, 0.1f, 1, 0},
        {"Mail", 0.03f, 0, 6.2e8f, 8e3f, 6e2f, 2e4f, 1e4f, 0.05f, 4, 1},
    };
    int n = 0;
    for (size_t i = 0; i < sizeof app / sizeof app[0]; i++) {
        app_t a = {.processes = app[i].processes, .own = app[i].own, .pid = 500 + (int)i};
        strlcpy(a.name, app[i].name, sizeof a.name);
        switch (by) {
        case BY_CPU: a.value = app[i].cpu; break;
        case BY_GPU: a.value = app[i].gpu; break;
        case BY_MEMORY: a.value = app[i].memory; break;
        case BY_NETWORK: a.value = app[i].in, a.second = app[i].out; break;
        case BY_DISK: a.value = app[i].read, a.second = app[i].written; break;
        case BY_POWER: a.value = app[i].watts; break;
        }
        if (a.value + a.second <= 0) continue;
        int at = n;
        while (at > 0 && out[at - 1].value + out[at - 1].second < a.value + a.second) at--;
        if (at == max) continue;
        if (n < max) n++;
        memmove(&out[at + 1], &out[at], (size_t)(n - 1 - at) * sizeof *out);
        out[at] = a;
    }
    return n;
}
