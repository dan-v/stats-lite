#include "format.h"
#include "test.h"

#define IS(call, want) do { char s[FMT_CAP]; call; CHECK_STR(s, want); } while (0)

static void percentages(void) {
    IS(fmt_percent(s, 0), "0%");
    IS(fmt_percent(s, 0.394f), "39%");
    IS(fmt_percent(s, 0.996f), "100%");
    IS(fmt_percent(s, 1.7f), "100%");
    IS(fmt_percent(s, -1), "0%");
    IS(fmt_percent(s, NAN), "0%");
    IS(fmt_percent_fine(s, 0.004f), "0.4%");
    IS(fmt_percent_fine(s, 0.9994f), "99.9%");
    IS(fmt_percent_fine(s, 0.9996f), "100%");
    IS(fmt_percent_fine(s, 13.8f), "1380%");
}

static void rates(void) {
    IS(fmt_rate(s, 0), "0 KB/s");
    IS(fmt_rate(s, 84e3), "84 KB/s");
    IS(fmt_rate(s, 999.4e3), "999 KB/s");
    IS(fmt_rate(s, 999.6e3), "1.0 MB/s");  // never "1000 KB/s"
    IS(fmt_rate(s, 9.94e6), "9.9 MB/s");
    IS(fmt_rate(s, 9.96e6), "10 MB/s");
    IS(fmt_rate(s, 7.3e9), "7.3 GB/s");
    IS(fmt_rate_short(s, 1.24e6), "1.2M");
    IS(fmt_rate_short(s, 999e6), "999M");
    for (double v = 1; v < 1e12; v *= 1.01) {
        char s[FMT_CAP];
        fmt_rate_short(s, v);
        CHECK(strlen(s) <= 4);
    }
}

static void sizes(void) {
    IS(fmt_bytes(s, INFINITY), "1000 PB");
    IS(fmt_bytes(s, NAN), "0 KB");
    IS(fmt_bytes(s, 412e9), "412 GB");
    IS(fmt_bytes(s, 69.94e9), "69.9 GB");
    IS(fmt_bytes(s, 1e12), "1.0 TB");
    IS(fmt_memory(s, 0), "0 KB");
    IS(fmt_memory(s, 14.2 * 1073741824), "14.2 GB");
    IS(fmt_memory(s, 335.0 * 1048576), "335 MB");
    IS(fmt_memory(s, 9.7 * 1048576), "10 MB");  // tenths only from gigabytes on
    IS(fmt_memory(s, 1023.9 * 1048576), "1.0 GB");
    IS(fmt_memory(s, 512.0 * 1073741824), "512 GB");
}

static void power_and_temperature(void) {
    IS(fmt_watts(s, 0), "0.0 W");
    IS(fmt_watts(s, 0.085f), "85 mW");
    IS(fmt_watts(s, 0.5f), "500 mW");
    IS(fmt_watts(s, 0.9999f), "1.0 W");
    IS(fmt_watts(s, 14.23f), "14.2 W");
    IS(fmt_watts(s, 99.96f), "100 W");
    IS(fmt_temperature(s, 57.6f, 0), "58\x01");
    IS(fmt_temperature(s, 100, 1), "212\x01");
    IS(fmt_temperature(s, -20, 1), "-4\x01");
}

static void durations(void) {
    IS(fmt_duration(s, -5), "0m");
    IS(fmt_duration(s, 59), "0m");
    IS(fmt_duration(s, 4 * 3600 + 12 * 60), "4h 12m");
    IS(fmt_duration(s, 86400), "1d 0h");
    IS(fmt_duration(s, 3 * 86400 + 4 * 3600 + 59), "3d 4h");
}

static void names_are_cut_between_characters(void) {
    static const char *const cut[] = {"", "C", "Ca", "Caf", "Caf", "Caf\u00e9", "Caf\u00e9"};
    char out[8];
    for (size_t cap = 1; cap <= 7; cap++) {
        fmt_name(out, cap, "Caf\u00e9, and what follows", 5);
        CHECK_STR(out, cut[cap - 1]);
    }
}

int main(void) {
    RUN(percentages);
    RUN(rates);
    RUN(sizes);
    RUN(power_and_temperature);
    RUN(durations);
    RUN(names_are_cut_between_characters);
    return report();
}
