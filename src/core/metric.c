#include "metric.h"

#include "format.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/param.h>

static const struct { const char *key, *name, *label; } kMetric[M_COUNT] = {
    [M_CPU] = {"cpu", "CPU", "CPU"},
    [M_GPU] = {"gpu", "GPU", "GPU"},
    [M_MEMORY] = {"memory", "Memory", "RAM"},
    [M_NETWORK] = {"network", "Network", "NET"},
    [M_DISK] = {"disk", "Disk", "SSD"},
    [M_POWER] = {"power", "Power", "PWR"},
    [M_TEMPERATURE] = {"temperature", "Temperature", "TMP"},
    [M_BATTERY] = {"battery", "Battery", "BAT"},
};

const char *metric_key(metric_t m) { return kMetric[m].key; }
const char *metric_name(metric_t m) { return kMetric[m].name; }
const char *metric_label(metric_t m) { return kMetric[m].label; }

float metric_fraction(metric_t m, const snapshot_t *s) {
    switch (m) {
    case M_CPU: return s->cpu;
    case M_GPU: return s->gpu;
    case M_MEMORY: return s->mem_total ? (float)((double)s->mem_used / (double)s->mem_total) : 0;
    case M_DISK: return s->disk_total ? 1 - (float)((double)s->disk_free / (double)s->disk_total) : 0;
    case M_BATTERY: return s->battery;
    default: return 0;
    }
}

void metric_value(metric_t m, const snapshot_t *s, const config_t *c, char *out) {
    switch (m) {
    case M_NETWORK: fmt_rate_short(out, s->net_in); return;
    case M_TEMPERATURE:
        if (s->cpu_temp > 0) fmt_temperature(out, s->cpu_temp, c->fahrenheit);
        else strcpy(out, "--");
        return;
    case M_POWER:
        if (s->watts > 0) {
            fmt_watts(out, roundf(s->watts));
            strcpy(out + strspn(out, "0123456789"), "W");  // whole watts
        } else strcpy(out, "--");
        return;
    default: fmt_percent(out, metric_fraction(m, s));
    }
}

void metric_sentence(metric_t m, const snapshot_t *s, char *out, size_t cap) {
    char a[FMT_CAP], b[FMT_CAP];
    switch (m) {
    case M_CPU: snprintf(out, cap, "%.1f of %d cores busy", (double)(s->cpu * (float)s->cores), s->cores); break;
    case M_GPU:
        fmt_memory(a, (double)s->gpu_memory);
        snprintf(out, cap, "%s of memory in use", a);
        break;
    case M_MEMORY:
        fmt_memory(a, (double)s->mem_used);
        fmt_memory(b, (double)s->mem_total);
        snprintf(out, cap, "%s of %s used", a, b);
        break;
    case M_NETWORK:
        fmt_rate(a, s->net_in);
        fmt_rate(b, s->net_out);
        if (s->online) snprintf(out, cap, "%s in, %s out", a, b);
        else strlcpy(out, "Not connected", cap);
        break;
    case M_DISK:
        fmt_bytes(a, (double)s->disk_free);
        fmt_bytes(b, (double)s->disk_total);
        snprintf(out, cap, "%s of %s free", a, b);
        break;
    case M_BATTERY:
        if (s->battery_minutes > 0) fmt_duration(a, s->battery_minutes * 60);
        if (s->battery_minutes > 0) snprintf(out, cap, s->charging ? "Full in %s" : "%s left", a);
        else strlcpy(out, s->charging ? "Charging" : s->plugged_in ? "Plugged in" : "On battery", cap);
        break;
    case M_TEMPERATURE: strlcpy(out, "Average of the CPU cores", cap); break;
    default: strlcpy(out, s->watts > 0 ? "Used by the whole Mac" : "Not available", cap);
    }
}

double metric_disk_free(const snapshot_t *s) {
    return s->disk_total ? (double)(s->disk_free + s->disk_purgeable) / MIN((double)s->disk_total, LARGE_DISK) : 1;
}

attention_t metric_attention(metric_t m, const snapshot_t *s) {
    double free = metric_disk_free(s);
    switch (m) {
    case M_MEMORY: return s->mem_pressure >= 4 ? CRITICAL : s->mem_pressure >= 2 ? WARNING : CALM;
    case M_DISK: return s->disk_unsure ? CALM : free < 0.05 ? CRITICAL : free < 0.1 ? WARNING : CALM;
    case M_BATTERY: return s->plugged_in ? CALM : s->battery <= 0.1f ? CRITICAL : s->battery <= 0.2f ? WARNING : CALM;
    default: return CALM;
    }
}

const char *metric_warning(metric_t m, const snapshot_t *s) { return metric_attention(m, s) ? ", needs attention" : ""; }

int metric_has_graph(metric_t m) { return m != M_DISK && m != M_BATTERY; }

int metric_series(metric_t m, series_t out[2]) {
    static const struct { series_t first, second; int n; } series[M_COUNT] = {
        [M_CPU] = {H_CPU, 0, 1}, [M_GPU] = {H_GPU, 0, 1}, [M_MEMORY] = {H_MEMORY, 0, 1},
        [M_NETWORK] = {H_NET_IN, H_NET_OUT, 2}, [M_DISK] = {H_DISK_READ, H_DISK_WRITE, 2},
        [M_POWER] = {H_POWER, 0, 1}, [M_TEMPERATURE] = {H_TEMPERATURE, 0, 1}, [M_BATTERY] = {H_POWER, 0, 1},
    };
    out[0] = series[m].first;
    out[1] = series[m].second;
    return series[m].n;
}

static float round_up(float v) {  // to 1, 2 or 5 times a power of ten
    float power = powf(10, floorf(log10f(v))), lead = v / power;
    return (lead <= 1.001f ? 1 : lead <= 2.001f ? 2 : lead <= 5.001f ? 5 : 10) * power;
}

float metric_scale(metric_t m, float peak) {
    switch (m) {
    case M_NETWORK: return round_up(fmaxf(peak, 100e3f));  // below that it is only noise
    case M_DISK: return round_up(fmaxf(peak, 1e6f));
    case M_POWER: case M_BATTERY: return round_up(fmaxf(peak, 20));
    case M_TEMPERATURE: return 110;
    default: return 1;
    }
}

float metric_floor(metric_t m) { return m == M_TEMPERATURE ? 30 : 0; }

float metric_share(metric_t m, float v) {
    switch (m) {
    case M_NETWORK: return v < 1e3f ? 0 : log10f(v / 1e3f) / 6;  // 1 KB/s to 1 GB/s
    case M_POWER: return v < 2 ? 0 : log10f(v / 2) / 2.5f;       // 2 to 630 W
    default: return (v - metric_floor(m)) / (metric_scale(m, 0) - metric_floor(m));
    }
}
