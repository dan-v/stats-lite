#include "format.h"

#include <math.h>
#include <string.h>

void fmt_name(char *out, size_t cap, const char *s, size_t n) {
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

static char *put_text(char *p, const char *s) {
    while (*s) *p++ = *s++;
    *p = 0;
    return p;
}

static char *put_int(char *p, uint64_t v) {
    char digits[20];
    int n = 0;
    do digits[n++] = (char)('0' + v % 10);
    while (v /= 10);
    while (n) *p++ = digits[--n];
    *p = 0;
    return p;
}

static char *put_tenths(char *p, double v) {
    uint64_t t = (uint64_t)(v * 10 + 0.5);
    p = put_int(p, t / 10);
    *p++ = '.';
    return put_int(p, t % 10);
}

static double positive(double v) { return v > 0 ? fmin(v, 1e18) : 0; }  // also turns NaN into 0, and fits an integer

// The value in the largest unit that keeps it at or above 1, with one decimal below
// `whole_from`. Rounding is considered first, so 999.6 KB is "1.0 MB", never "1000 KB".
static char *put_scaled(char *p, double v, double base, const char *const unit[], int units, double whole_from) {
    int u = 0;
    v = positive(v);
    while (u + 1 < units && v >= base - 0.5) { v /= base; u++; }
    p = u == 0 || v >= whole_from - 0.05 ? put_int(p, (uint64_t)(v + 0.5)) : put_tenths(p, v);
    return put_text(p, unit[u]);
}

void fmt_percent(char *out, float f) {
    double v = positive(f) * 100 + 0.5;
    put_text(put_int(out, v > 100 ? 100 : (uint64_t)v), "%");
}

void fmt_percent_fine(char *out, float f) {
    double v = positive(f) * 100;
    put_text(v >= 99.95 ? put_int(out, (uint64_t)(v + 0.5)) : put_tenths(out, v), "%");
}

void fmt_rate(char *out, double b) {
    static const char *const unit[] = {" KB/s", " MB/s", " GB/s"};
    put_scaled(out, positive(b) / 1e3, 1000, unit, 3, 10);
}

void fmt_rate_short(char *out, double b) {
    static const char *const unit[] = {"K", "M", "G"};
    put_scaled(out, positive(b) / 1e3, 1000, unit, 3, 10);
}

void fmt_bytes(char *out, double b) {
    static const char *const unit[] = {" KB", " MB", " GB", " TB", " PB"};
    put_scaled(out, positive(b) / 1e3, 1000, unit, 5, 100);
}

void fmt_memory(char *out, double b) {
    static const char *const unit[] = {" KB", " MB", " GB", " TB"};
    double kb = positive(b) / 1024;
    put_scaled(out, kb, 1024, unit, 4, kb < 1023.5 * 1024 ? 1 : 100);  // whole megabytes, tenths of gigabytes
}

void fmt_watts(char *out, float w) {
    double v = positive(w);
    if (v > 0 && v < 0.9995) { put_text(put_int(out, (uint64_t)(v * 1000 + 0.5)), " mW"); return; }
    put_text(v >= 99.95 ? put_int(out, (uint64_t)(v + 0.5)) : put_tenths(out, v), " W");
}

void fmt_temperature(char *out, float c, int fahrenheit) {
    double v = fahrenheit ? c * 1.8 + 32 : c;
    if (v < 0) *out++ = '-';
    put_text(put_int(out, (uint64_t)(fabs(v) + 0.5)), "\x01");
}

void fmt_duration(char *out, int64_t s) {
    uint64_t m = s > 0 ? (uint64_t)s / 60 : 0, h = m / 60, d = h / 24;
    if (d) out = put_text(put_int(out, d), "d "), put_text(put_int(out, h % 24), "h");
    else if (h) out = put_text(put_int(out, h), "h "), put_text(put_int(out, m % 60), "m");
    else put_text(put_int(out, m), "m");
}
