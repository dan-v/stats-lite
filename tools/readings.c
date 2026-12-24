#include "readings.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ---- Parsing -------------------------------------------------------------------------
static const char *skip(const char *p) { return p + strspn(p, " \t:=\""); }

static double number(const char *p, const char **end) {  // no hexadecimal, no "inf", unlike strtod
    char *e;
    if (!isdigit((unsigned char)p[*p == '-']) || !strncmp(p, "0x", 2)) return NAN;
    double v = strtod(p, &e);
    const char *unit = "KMGT", *u = *e ? strchr(unit, *e) : NULL;
    if (u) v *= pow(1024, (double)(u - unit + 1)), e++;
    if (end) *end = e;
    return v;
}

double number_after(const char *text, const char *label) {
    for (const char *p = text; (p = strstr(p, label));) {
        p += strlen(label);
        double v = number(skip(p), NULL);
        if (!isnan(v)) return v;
    }
    return NAN;
}

int word_after(const char *text, const char *label, char *out, size_t cap) {
    const char *p = strstr(text, label);
    if (!p) return 0;
    p = skip(p + strlen(label));
    size_t n = strcspn(p, " \t\r\n\"");
    if (!n || n >= cap) return 0;
    memcpy(out, p, n);
    out[n] = 0;
    return 1;
}

static const char *last(const char *text, const char *what) {
    const char *found = NULL;
    for (const char *p = text; (p = strstr(p, what)); p++) found = p;
    return found;
}

static const char *next_line(const char *p) { return (p = strchr(p, '\n')) ? p + 1 : NULL; }

// The words of a line. Returns how many there are, which may be more than max.
static int words(const char *p, const char *word[], int max) {
    int n = 0;
    for (;;) {
        p += strspn(p, " \t\r");
        if (!*p || *p == '\n') return n;
        if (n < max) word[n] = p;
        n++;
        p += strcspn(p, " \t\r\n");
    }
}

top_t read_top(const char *text, int pid) {
    top_t t = {NAN, NAN, NAN, NAN};
    const char *p = last(text, "CPU usage:"), *w[8];
    double user, sys, idle;
    if (p && sscanf(p, "CPU usage: %lf%% user, %lf%% sys, %lf%% idle", &user, &sys, &idle) == 3) t.busy = (user + sys) / 100;
    if ((p = last(text, "Load Avg:"))) t.load = number_after(p, "Load Avg:");
    for (p = last(text, "\nPID"), p = p ? next_line(p + 1) : NULL; p; p = next_line(p))
        if (words(p, w, 8) >= 3 && atoi(w[0]) == pid) t.cores = number(w[1], NULL) / 100, t.memory = number(w[2], NULL);
    return t;
}

double read_vm_stat(const char *text, const char *label) { return number_after(text, label) * number_after(text, "page size of"); }

double read_vm_stat_used(const char *text) {
    return read_vm_stat(text, "Anonymous pages") - read_vm_stat(text, "Pages purgeable") +
           read_vm_stat(text, "Pages wired down") + read_vm_stat(text, "Pages occupied by compressor");
}

double read_iostat(const char *text) {  // one disk: KB/t, tps, MB/s. The first line covers the time since the start
    double v = NAN;
    int lines = 0;
    const char *w[4];
    for (const char *p = text; p; p = next_line(p))
        if (words(p, w, 4) == 3 && !isnan(number(w[0], NULL))) v = number(w[2], NULL), lines++;
    return lines > 1 ? v * 1024 * 1024 : NAN;
}

// Counted from the end, because an interface without an address leaves that column empty.
int read_netstat(const char *text, double *in, double *out) {
    const char *w[16];
    *in = *out = NAN;
    for (const char *p = text; p; p = next_line(p)) {
        int n = words(p, w, 16);
        if (n < 10 || n > 16 || strncmp(w[2], "<Link", 5)) continue;
        *in = number(w[n - 5], NULL);
        *out = number(w[n - 2], NULL);
        return !isnan(*in) && !isnan(*out);
    }
    return 0;
}

double netstat_grown(double from, double to) { return to >= from ? to - from : from < 4294967296.0 ? to - from + 4294967296.0 : NAN; }

int read_df(const char *text, double *total, double *available) {
    const char *w[4], *p = next_line(text);
    *total = *available = NAN;
    if (!p || words(p, w, 4) < 4) return 0;
    *total = number(w[1], NULL) * 1024;
    *available = number(w[3], NULL) * 1024;
    return !isnan(*total) && !isnan(*available);
}

pmset_t read_pmset(const char *text) {
    pmset_t b = {NAN, NAN, NAN, NAN};
    const char *p = strstr(text, "-InternalBattery"), *percent = p ? strchr(p, '%') : NULL;
    int h, m;
    if (!percent) return b;
    for (p = percent; p[-1] >= '0' && p[-1] <= '9'; p--) {}
    b.level = number(p, NULL) / 100;
    b.plugged_in = strstr(text, "'AC Power'") != NULL;
    if (!strstr(percent, "finishing")) b.charging = strstr(percent, "; charging") != NULL;
    // On the charger without charging there is nothing to wait for, whatever it says.
    const char *left = strstr(percent, " remaining");
    if (left && (b.charging == 1 || b.plugged_in == 0)) {
        for (p = left; p > percent && p[-1] != ' '; p--) {}
        if (sscanf(p, "%d:%d", &h, &m) == 2 && h * 60 + m > 0) b.minutes = h * 60 + m;
    }
    return b;
}

int smc_number(const char type[4], const uint8_t *b, uint32_t size, double *out) {
    uint64_t v = 0;
    if (size < 1 || size > 8) return 0;
    for (uint32_t i = size; i--;) v = v << 8 | b[i];  // little-endian on Apple silicon
    if (!memcmp(type, "flt ", 4) && size == 4) {
        float f;
        memcpy(&f, b, 4);
        if (!isfinite(f)) return 0;
        *out = (double)f;
    } else if (!memcmp(type, "ioft", 4) && size == 8) *out = (double)(int64_t)v / 65536;
    else if (!memcmp(type, "sp78", 4) && size == 2) *out = (double)(int16_t)(b[0] << 8 | b[1]) / 256;  // from Intel's days, the other way round
    else if (!memcmp(type, "ui", 2) || !memcmp(type, "flag", 4)) *out = (double)v;
    else if (!memcmp(type, "si", 2)) *out = (double)((int64_t)(v << (64 - 8 * size)) >> (64 - 8 * size));
    else return 0;
    return 1;
}

// ---- The table -----------------------------------------------------------------------
verdict_t judge(const row_t *r) {
    if (isnan(r->ours)) return r->must || !isnan(r->apple) ? V_MISSING : V_ABSENT;
    if (isnan(r->apple)) return V_NO_REFERENCE;
    if (!(fabs(r->ours - r->apple) <= r->allowed)) return V_WRONG;
    return r->unit != U_YES_NO && fabs(r->apple) <= r->allowed ? V_LOW : V_OK;
}

double closer(double before, double after, double apple) {
    if (isnan(before) || isnan(after)) return isnan(before) ? after : before;
    return fabs(before - apple) < fabs(after - apple) ? before : after;
}

static const char *show(char out[32], unit_t unit, double v) {
    static const struct { const char *format; double scale; } kUnit[] = {
        [U_PERCENT] = {"%.1f%%", 100}, [U_GB] = {"%.2f GB", 1e-9}, [U_MB] = {"%.1f MB", 1e-6}, [U_MB_S] = {"%.1f MB/s", 1e-6},
        [U_KB_S] = {"%.1f KB/s", 1e-3}, [U_CORES] = {"%.2f cores", 1}, [U_NUMBER] = {"%.4g", 1}, [U_MINUTES] = {"%.0f min", 1},
        [U_YES_NO] = {"", 1}, [U_WATTS] = {"%.1f W", 1}, [U_CELSIUS] = {"%.1f C", 1}, [U_RPM] = {"%.0f rpm", 1},
    };
    if (isnan(v)) return "-";
    if (unit == U_YES_NO) return v != 0 ? "yes" : "no";
    snprintf(out, 32, kUnit[unit].format, v * kUnit[unit].scale);
    return out;
}

int print_table(FILE *f, const row_t *r, int n) {
    static const char *const kVerdict[] = {"ok", "too low to tell", "no reference", "", "WRONG", "MISSING"};
    char a[32], b[32], c[32], d[32];
    int bad = 0;
    fprintf(f, "%-26s %12s %12s %12s %12s\n", "", "ours", "Apple's", "difference", "allowed");
    for (int i = 0; i < n; i++) {
        verdict_t v = judge(&r[i]);
        if (v == V_ABSENT) continue;
        int both = !isnan(r[i].ours) && !isnan(r[i].apple), plain = r[i].unit == U_YES_NO;
        fprintf(f, "%-26s %12s %12s %12s %12s  %s\n", r[i].name, show(a, r[i].unit, r[i].ours), show(b, r[i].unit, r[i].apple),
                both && !plain ? show(c, r[i].unit, r[i].ours - r[i].apple) : "", both && !plain ? show(d, r[i].unit, r[i].allowed) : "", kVerdict[v]);
        bad += v >= V_WRONG;
    }
    fprintf(f, "\nWhere Apple's number comes from, and why it may differ:\n");
    for (int i = 0; i < n; i++)
        if (judge(&r[i]) != V_ABSENT) fprintf(f, "  %s: %s\n", r[i].name, r[i].why);
    return bad;
}
