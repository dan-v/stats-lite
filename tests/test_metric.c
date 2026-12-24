#include "demo.h"
#include "format.h"
#include "metric.h"
#include "test.h"

static config_t g_config;

static const char *value(metric_t m, const snapshot_t *s) {
    static char out[FMT_CAP];
    metric_value(m, s, &g_config, out);
    return out;
}

static void numbers_fit_a_tile(void) {
    snapshot_t s;
    demo_snapshot(&s);
    CHECK_STR(value(M_CPU, &s), "39%");
    CHECK_STR(value(M_NETWORK, &s), "1.2M");
    CHECK_STR(value(M_POWER, &s), "18W");
    CHECK_STR(value(M_TEMPERATURE, &s), "62\x01");
    s.cpu = 1;
    CHECK_STR(value(M_CPU, &s), "100%");
    for (float w = 0; w < 400; w += 0.3f) {
        s.watts = w;
        CHECK(strlen(value(M_POWER, &s)) <= 4);
    }
    s.watts = 99.6f;
    CHECK_STR(value(M_POWER, &s), "100W");
    s.watts = 0;
    CHECK_STR(value(M_POWER, &s), "--");
    s.cpu_temp = 0;
    CHECK_STR(value(M_TEMPERATURE, &s), "--");
}

static void an_empty_snapshot_is_harmless(void) {
    const snapshot_t s = {0};
    char text[96];
    for (int m = 0; m < M_COUNT; m++) {
        CHECK(value((metric_t)m, &s)[0]);
        metric_sentence((metric_t)m, &s, text, sizeof text);
        CHECK(text[0]);
        CHECK(isfinite(metric_fraction((metric_t)m, &s)));
    }
}

static void sentences(void) {
    snapshot_t s;
    char text[96];
    demo_snapshot(&s);
#define SAYS(m, want) (metric_sentence(m, &s, text, sizeof text), CHECK_STR(text, want))
    SAYS(M_CPU, "5.5 of 14 cores busy");
    SAYS(M_BATTERY, "5h 12m left");
    SAYS(M_NETWORK, "1.2 MB/s in, 84 KB/s out");
    SAYS(M_DISK, "219 GB of 995 GB free");
    s.charging = s.plugged_in = 1;
    SAYS(M_BATTERY, "Full in 5h 12m");
    s.battery_minutes = -1;
    SAYS(M_BATTERY, "Charging");
    s.online = 0;
    SAYS(M_NETWORK, "Not connected");
    SAYS(M_POWER, "Used by the whole Mac");
    s.watts = 0;
    SAYS(M_POWER, "Not available");
}

static void what_deserves_attention(void) {
    snapshot_t s;
    demo_snapshot(&s);
    for (int m = 0; m < M_COUNT; m++) CHECK(metric_attention((metric_t)m, &s) == CALM);
    s.mem_pressure = 2;
    CHECK(metric_attention(M_MEMORY, &s) == WARNING);
    s.mem_pressure = 4;
    CHECK(metric_attention(M_MEMORY, &s) == CRITICAL);
    s.battery = 0.15f;
    CHECK(metric_attention(M_BATTERY, &s) == WARNING);
    s.battery = 0.2f;  // as in "Battery at 20%"
    CHECK(metric_attention(M_BATTERY, &s) == WARNING);
    s.battery = 0.21f;
    CHECK(metric_attention(M_BATTERY, &s) == CALM);
    s.battery = 0.1f;
    CHECK(metric_attention(M_BATTERY, &s) == CRITICAL);
    s.plugged_in = 1;
    CHECK(metric_attention(M_BATTERY, &s) == CALM);
    s.disk_purgeable = 0;
    s.disk_total = 400000000000;
    s.disk_free = s.disk_total * 11 / 100;
    CHECK(metric_attention(M_DISK, &s) == CALM);
    s.disk_free = s.disk_total * 9 / 100;
    CHECK(metric_attention(M_DISK, &s) == WARNING);
    s.disk_total = 4000000000000;  // where 10% would be 400 GB
    s.disk_free = 51000000000;
    CHECK(metric_attention(M_DISK, &s) == CALM);
    s.disk_free = 49000000000;
    CHECK(metric_attention(M_DISK, &s) == WARNING);
    demo_snapshot(&s);
    s.disk_free = s.disk_total / 60;
    CHECK(metric_attention(M_DISK, &s) == WARNING);  // what can be purged counts as free
    s.disk_purgeable = 0;
    CHECK(metric_attention(M_DISK, &s) == CRITICAL);
    s.disk_unsure = 1;  // macOS has not said yet what it could clear
    CHECK(metric_attention(M_DISK, &s) == CALM);
}

static void scales_are_round_and_large_enough(void) {
    for (float peak = 1; peak < 1e10f; peak *= 1.37f)
        for (int m = M_NETWORK; m <= M_POWER; m++) {
            float top = metric_scale((metric_t)m, peak), lead = top / powf(10, floorf(log10f(top) + 0.001f));
            CHECK(top >= peak * 0.998f);
            CHECK(fabsf(lead - 1) < 0.01f || fabsf(lead - 2) < 0.02f || fabsf(lead - 5) < 0.05f);
        }
    CHECK(metric_scale(M_CPU, 0.1f) == 1);
}

// In the menu bar the same height always means the same, and full means full.
static void bars_have_a_fixed_scale(void) {
    CHECK(metric_share(M_CPU, 0.4f) == 0.4f && metric_share(M_GPU, 1) == 1 && metric_share(M_MEMORY, 0) == 0);
    CHECK(fabsf(metric_share(M_TEMPERATURE, 70) - 0.5f) < 0.001f);
    CHECK_NEAR(metric_share(M_NETWORK, 1e6f), 0.5, 0.001);  // 1 KB/s, 1 MB/s, 1 GB/s
    CHECK_NEAR(metric_share(M_NETWORK, 1e9f), 1, 0.001);
    CHECK_NEAR(metric_share(M_POWER, 20), 0.4, 0.001);
    static const struct { metric_t m; float least, most; } open_ended[] = {{M_NETWORK, 1e3f, 5e8f}, {M_POWER, 2, 500}};
    for (int i = 0; i < 2; i++) {
        metric_t m = open_ended[i].m;
        CHECK(metric_share(m, 0) == 0 && isnan(metric_share(m, NAN)));
        for (float v = open_ended[i].least; v < open_ended[i].most; v *= 1.2f)
            CHECK(metric_share(m, v * 1.2f) > metric_share(m, v) && metric_share(m, v) >= 0 && metric_share(m, v * 1.1f) < 0.995f);
    }
}

int main(void) {
    config_default(&g_config);
    RUN(numbers_fit_a_tile);
    RUN(an_empty_snapshot_is_harmless);
    RUN(sentences);
    RUN(what_deserves_attention);
    RUN(scales_are_round_and_large_enough);
    RUN(bars_have_a_fixed_scale);
    return report();
}
