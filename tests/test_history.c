#include "history.h"
#include "test.h"

#include <stdlib.h>
#include <sys/file.h>
#include <unistd.h>

#define NOW 5000.0
#define UNIX (60.0 * 29000000)  // the start of a minute

static char g_path[] = "/tmp/statslite-test-XXXXXX";

static void add_seconds(series_t s, int from, int to, float v) {
    for (int t = from; t < to; t++) history_add(s, NOW + t, UNIX + t, 1, v);
}

static void live_values_line_up(void) {
    float out[5];
    history_open(NULL);
    for (int t = 0; t < 10; t++) history_add(H_CPU, NOW + t, UNIX + t, 1, (float)t / 10);
    history_live(H_CPU, NOW + 9, 1, out, 5);
    for (int i = 0; i < 5; i++) CHECK_NEAR(out[i], (5 + i) / 10.0, 1e-6);
    history_live(H_GPU, NOW + 9, 1, out, 5);
    CHECK(isnan(out[0]) && isnan(out[4]));
}

static void a_slow_reading_fills_its_span(void) {
    float out[8];
    history_open(NULL);
    history_add(H_CPU, NOW, UNIX, 1, 0.2f);
    history_add(H_CPU, NOW + 5, UNIX + 5, 5, 0.6f);
    history_live(H_CPU, NOW + 5, 1, out, 8);
    CHECK(isnan(out[0]) && isnan(out[1]));
    CHECK_NEAR(out[2], 0.2, 1e-6);
    for (int i = 3; i < 8; i++) CHECK_NEAR(out[i], 0.6, 1e-6);
}

static void a_pause_is_a_gap(void) {
    float out[10];
    history_open(NULL);
    history_add(H_CPU, NOW, UNIX, 1, 0.5f);
    history_add(H_CPU, NOW + 6, UNIX + 6, 1, 0.5f);
    history_live(H_CPU, NOW + 6, 1, out, 10);
    CHECK(!isnan(out[9]) && !isnan(out[3]));
    for (int i = 4; i < 9; i++) CHECK(isnan(out[i]));
    history_add(H_CPU, NOW + 1e6, UNIX + 1e6, 1, 0.5f);  // longer than the buffer
    history_live(H_CPU, NOW + 1e6, 1, out, 10);
    CHECK(isnan(out[0]) && !isnan(out[9]));
}

static void minutes_have_average_and_peak(void) {
    float avg[3], peak[3];
    history_open(NULL);
    add_seconds(H_NET_IN, 0, 30, 1e6f);
    add_seconds(H_NET_IN, 30, 60, 3e6f);
    add_seconds(H_NET_IN, 60, 70, 5e6f);
    history_minutes(H_NET_IN, UNIX + 69, 3, avg, peak, 3);
    CHECK(isnan(avg[0]));
    CHECK_NEAR(avg[1], 2e6, 5e3);
    CHECK_NEAR(peak[1], 3e6, 5e3);
    CHECK_NEAR(avg[2], 5e6, 1);  // still in progress
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 69), 120e6 + 50e6, 5e5);
}

static void columns_never_read_outside(void) {
    static float avg[1024], peak[1024];
    history_open(NULL);
    add_seconds(H_CPU, 0, 200, 0.5f);
    const int minutes[] = {1, 5, 60, 1440, HISTORY_MINUTES}, columns[] = {1, 7, 600, 1024};
    for (int i = 0; i < 5; i++)
        for (int k = 0; k < 4; k++) {
            history_minutes(H_CPU, UNIX + 199, minutes[i], avg, peak, columns[k]);
            CHECK_NEAR(avg[columns[k] - 1], 0.5, 1e-3);
            history_live(H_CPU, NOW + 199, minutes[i] * 60.0 / columns[k], avg, columns[k]);
        }
}

static void a_restart_keeps_the_past(void) {
    float avg[2], peak[2], cores;
    char name[32];
    history_open(g_path);
    add_seconds(H_CPU, 0, 60, 0.25f);
    add_seconds(H_CPU, 60, 90, 0.75f);
    history_set_top(UNIX + 5, "Xcode", 3.5f);
    history_close();
    history_open(g_path);
    history_minutes(H_CPU, UNIX + 119, 2, avg, peak, 2);
    CHECK_NEAR(avg[0], 0.25, 1e-3);
    CHECK_NEAR(avg[1], 0.75, 1e-3);  // the unfinished minute was written when closing
    CHECK(history_top(UNIX, UNIX + 119, name, sizeof name, &cores));
    CHECK_STR(name, "Xcode");
    CHECK_NEAR(cores, 3.5, 1e-3);
    CHECK(!history_top(UNIX + 60, UNIX + 119, name, sizeof name, &cores));
    history_close();
}

static void a_second_copy_gets_memory_only(void) {  // flock belongs to the open file, so this process can play both
    float avg[1], peak[1];
    FILE *other = fopen(g_path, "r+");
    CHECK(other && !flock(fileno(other), LOCK_EX | LOCK_NB));
    history_open(g_path);
    history_minutes(H_CPU, UNIX + 59, 1, avg, peak, 1);
    CHECK(isnan(avg[0]));
    add_seconds(H_CPU, 0, 5, 0.9f);
    history_minutes(H_CPU, UNIX + 4, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], 0.9, 1e-3);
    history_close();
    if (other) fclose(other);
}

static void a_damaged_file_starts_over(void) {
    float avg[1], peak[1];
    FILE *f = fopen(g_path, "w");
    fputs("this is not a history", f);
    fclose(f);
    history_open(g_path);
    history_minutes(H_CPU, UNIX + 59, 1, avg, peak, 1);
    CHECK(isnan(avg[0]));
    add_seconds(H_CPU, 0, 61, 0.5f);
    history_close();
    history_open(g_path);
    history_minutes(H_CPU, UNIX + 59, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], 0.5, 1e-3);
    history_open("/nonexistent/folder/history");
    history_add(H_CPU, NOW, UNIX, 1, 1);
    history_close();
}

static void long_names_are_cut(void) {
    char name[64];
    float cores;
    history_open(NULL);
    history_set_top(UNIX, "A name that is much longer than the file has room for", 1);
    CHECK(history_top(UNIX, UNIX, name, sizeof name, &cores) && strlen(name) == 21);
    history_add(H_CPU, NOW, UNIX, 1, NAN);
    history_add(H_CPU, NOW, UNIX, 1, INFINITY);
    history_close();
    history_add(H_CPU, NOW, UNIX, 1, 1);  // closed: ignored
}

int main(void) {
    close(mkstemp(g_path));
    RUN(live_values_line_up);
    RUN(a_slow_reading_fills_its_span);
    RUN(a_pause_is_a_gap);
    RUN(minutes_have_average_and_peak);
    RUN(columns_never_read_outside);
    RUN(a_restart_keeps_the_past);
    RUN(a_second_copy_gets_memory_only);
    RUN(a_damaged_file_starts_over);
    RUN(long_names_are_cut);
    unlink(g_path);
    return report();
}
