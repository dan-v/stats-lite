#include "history.h"
#include "test.h"

#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#define NOW 5000.0
#define UNIX (60.0 * 29000000)  // the start of a minute

static char g_path[64] = "/tmp/statslite-test-XXXXXX";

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

static void between_two_seconds_is_a_slope(void) {
    float out[8];
    history_open(NULL);
    for (int t = 0; t < 10; t++) history_add(H_CPU, NOW + t, UNIX + t, 1, (float)t);
    history_live(H_CPU, NOW + 9, 0.5, out, 8);
    for (int i = 0; i < 8; i++) CHECK_NEAR(out[i], 8.75 - 0.5 * (7 - i), 1e-3);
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

static void totals_follow_the_span_asked_for(void) {  // and are not those of the call before
    history_open(NULL);
    for (int m = 0; m < 5; m++) add_seconds(H_NET_IN, 60 * m, 60 * m + 60, (float)(1 << m) * 1e6f);
    for (int again = 0; again < 2; again++)
        for (int from = 0; from < 5; from++)
            for (int to = from; to < 5; to++) CHECK_NEAR(history_total(H_NET_IN, UNIX + 60 * from, UNIX + 60 * to), 60e6 * ((2 << to) - (1 << from)), 5e5);
}

// Columns that are kept and brought up to date end up like fresh ones.
static void kept_columns_are_as_good_as_new(void) {
    static const struct { int minutes, n; } c[] = {{5, 40}, {60, 60}, {60, 25}, {600, 25}, {30, 100}};
    static float avg[100], peak[100], kept[5][2][100];
    history_stamp_t stamp[5] = {0};
    history_open(NULL);
    for (int t = 0; t < 1500; t++) {
        history_add(H_CPU, NOW + t, UNIX + t, 1, (float)(t * 7 % 100) / 100);
        if (t % 13) continue;
        for (int i = 0; i < 5; i++) {
            history_minutes_again(H_CPU, UNIX + t, c[i].minutes, kept[i][0], kept[i][1], c[i].n, &stamp[i]);
            history_minutes(H_CPU, UNIX + t, c[i].minutes, avg, peak, c[i].n);
            CHECK(!memcmp(kept[i][0], avg, (size_t)c[i].n * sizeof(float)) && !memcmp(kept[i][1], peak, (size_t)c[i].n * sizeof(float)));
        }
    }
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

static void only_measured_seconds_count(void) {
    float avg[1], peak[1];
    unlink(g_path);
    history_open(g_path);
    add_seconds(H_NET_IN, 0, 5, 100e6f);
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 5), 500e6, 1e5);
    history_close();
    history_open(g_path);  // the same after a relaunch, and in later minutes
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 5), 500e6, 1e5);
    add_seconds(H_NET_IN, 60, 120, 1e6f);
    add_seconds(H_NET_IN, 120, 121, 1e6f);
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 120), 561e6, 2e5);
    history_minutes(H_NET_IN, UNIX + 119, 2, avg, peak, 1);  // a column of both minutes
    CHECK_NEAR(avg[0], 560e6 / 65, 5e4);
    CHECK_NEAR(peak[0], 100e6, 1e5);
    history_close();
}

static void a_relaunch_continues_the_minute(void) {
    float avg[1], peak[1];
    unlink(g_path);
    history_open(g_path);
    add_seconds(H_NET_IN, 0, 20, 30e6f);
    add_seconds(H_GPU, 0, 20, 0.5f);
    history_close();
    history_open(g_path);
    add_seconds(H_NET_IN, 30, 40, 3e6f);
    for (int i = 0; i < 2; i++) {  // in progress, then stored
        history_minutes(H_NET_IN, UNIX + 40, 1, avg, peak, 1);
        CHECK_NEAR(avg[0], 21e6, 5e4);
        CHECK_NEAR(peak[0], 30e6, 5e4);
        CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 40), 630e6, 1e6);
        CHECK_NEAR(history_total(H_GPU, UNIX, UNIX + 40), 10, 0.01);  // not measured again
        history_close();
        history_open(g_path);
    }
    history_close();
}

static void slow_readings_count_in_full(void) {
    unlink(g_path);
    history_open(g_path);
    history_add(H_NET_IN, NOW + 59, UNIX + 59, 60, 1e6f);
    history_add(H_NET_IN, NOW + 180, UNIX + 180, 121, 1e6f);  // the timer was late
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 180), 181e6, 2e5);
    history_close();
    history_open(g_path);
    CHECK_NEAR(history_total(H_NET_IN, UNIX, UNIX + 180), 181e6, 2e5);
    history_close();
}

// ---- Files of version 1 ----------------------------------------------------------------
typedef struct {
    uint32_t minute;
    _Float16 avg[H_COUNT], peak[H_COUNT], top_cores;
    char top[22];
} v1_slot_t;
static struct { uint32_t head[4]; v1_slot_t slot[HISTORY_MINUTES]; } g_v1;

#define LAST ((uint32_t)(UNIX / 60) + 500)  // in the middle of the ring: it has wrapped around

static float v1_value(int s, int ago) { return (float)(1 + s + ago % 50); }

static void write_v1(size_t size) {  // a full week
    memset(&g_v1, 0, sizeof g_v1);
    memcpy(g_v1.head, (uint32_t[]){0x53544c48u, 1, H_COUNT, HISTORY_MINUTES}, sizeof g_v1.head);
    for (int ago = 0; ago < HISTORY_MINUTES; ago++) {
        v1_slot_t *m = &g_v1.slot[(LAST - (uint32_t)ago) % HISTORY_MINUTES];
        m->minute = LAST - (uint32_t)ago;
        for (int s = 0; s < H_COUNT; s++) m->avg[s] = (_Float16)v1_value(s, ago), m->peak[s] = (_Float16)(2 * v1_value(s, ago));
        if (ago % 3 == 0) snprintf(m->top, sizeof m->top, "App %d", ago), m->top_cores = 2;
        if (ago == 7) m->avg[H_GPU] = m->peak[H_GPU] = (_Float16)NAN;
    }
    FILE *f = fopen(g_path, "w");
    CHECK(f && fwrite(&g_v1, 1, size, f) == size);
    if (f) fclose(f);
}

static int still_v1(void) {
    static char now[sizeof g_v1 + 1];
    FILE *f = fopen(g_path, "r");
    size_t n = f ? fread(now, 1, sizeof now, f) : 0;
    if (f) fclose(f);
    return n == sizeof g_v1 && !memcmp(now, &g_v1, n);
}

static void check_week(void) {  // everything write_v1 wrote
    static float avg[HISTORY_MINUTES], peak[HISTORY_MINUTES];
    int wrong = 0;
    for (int s = 0; s < H_COUNT; s++) {
        double unit = s >= H_NET_IN && s <= H_DISK_WRITE ? 1e6 : 1, sum = 0;
        history_minutes((series_t)s, LAST * 60.0, HISTORY_MINUTES, avg, peak, HISTORY_MINUTES);
        for (int ago = 0; ago < HISTORY_MINUTES; ago++) {
            int i = HISTORY_MINUTES - 1 - ago;
            if (s == H_GPU && ago == 7) { wrong += !isnan(avg[i]); continue; }
            wrong += avg[i] != (float)(v1_value(s, ago) * unit) || peak[i] != (float)(2 * v1_value(s, ago) * unit);
            sum += v1_value(s, ago) * unit * 60;
        }
        CHECK_NEAR(history_total((series_t)s, (LAST - HISTORY_MINUTES + 1) * 60.0, LAST * 60.0), sum, sum * 1e-6);
    }
    for (int ago = 0; ago < HISTORY_MINUTES; ago++) {
        char name[32] = "", want[32];
        float cores;
        double t = (LAST - (uint32_t)ago) * 60.0;
        snprintf(want, sizeof want, "App %d", ago);
        int known = history_top(t, t, name, sizeof name, &cores);
        wrong += known != (ago % 3 == 0) || (known && (strcmp(name, want) || cores != 2));
    }
    CHECK(wrong == 0);
}

static char *beside(void) {
    static char path[sizeof g_path + 4];
    snprintf(path, sizeof path, "%s.new", g_path);
    return path;
}

static void version_1_is_converted(void) {
    struct stat st;
    write_v1(sizeof g_v1);
    for (int i = 0; i < 2; i++) {  // when converting, and from the new file
        history_open(g_path);
        check_week();
        history_close();
        CHECK(!still_v1() && access(beside(), F_OK) != 0);
        CHECK(stat(g_path, &st) == 0 && st.st_size == (off_t)sizeof g_v1 + HISTORY_MINUTES * H_COUNT);
    }
    // It goes on from there, and the oldest minute makes room.
    history_open(g_path);
    history_add(H_CPU, NOW, (LAST + 1) * 60.0, 1, 0.5f);
    history_close();
    history_open(g_path);
    CHECK_NEAR(history_total(H_CPU, LAST * 60.0, (LAST + 1) * 60.0), 60 * v1_value(H_CPU, 0) + 0.5, 0.01);
    history_close();
}

static void an_interrupted_conversion_is_repeated(void) {
    write_v1(sizeof g_v1);
    FILE *f = fopen(beside(), "w");  // what a crash leaves behind
    CHECK(f && fwrite(&g_v1, 1, 1000, f) == 1000);
    if (f) fclose(f);
    history_open(g_path);
    check_week();
    history_close();
    CHECK(!still_v1() && access(beside(), F_OK) != 0);
}

static void a_failed_conversion_changes_nothing(void) {
    struct rlimit old, small;
    write_v1(sizeof g_v1);
    signal(SIGXFSZ, SIG_IGN);
    getrlimit(RLIMIT_FSIZE, &old);
    small = old;
    small.rlim_cur = 300000;  // like a disk that fills up halfway
    CHECK(setrlimit(RLIMIT_FSIZE, &small) == 0);
    history_open(g_path);
    setrlimit(RLIMIT_FSIZE, &old);
    check_week();  // still there to look at
    history_add(H_CPU, NOW, (LAST + 1) * 60.0, 1, 0.5f);
    history_close();
    CHECK(still_v1() && access(beside(), F_OK) != 0);
    history_open(g_path);
    check_week();
    history_close();
    CHECK(!still_v1());
}

static void a_read_only_folder(void) {
    char file[sizeof g_path], folder[] = "/tmp/statslite-test-XXXXXX";
    float avg[1], peak[1];
    strcpy(file, g_path);
    CHECK(mkdtemp(folder) != NULL);
    snprintf(g_path, sizeof g_path, "%s/h", folder);
    write_v1(sizeof g_v1);
    chmod(folder, 0555);
    history_open(g_path);
    check_week();
    history_close();
    CHECK(still_v1());
    chmod(folder, 0755);
    unlink(g_path);
    chmod(folder, 0555);
    history_open(g_path);  // no file, and none can be made
    add_seconds(H_CPU, 0, 5, 0.5f);
    history_minutes(H_CPU, UNIX + 4, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], 0.5, 1e-3);
    history_close();
    CHECK(access(g_path, F_OK) != 0);
    chmod(folder, 0755);
    rmdir(folder);
    strcpy(g_path, file);
}

static void odd_files(void) {
    float avg[1], peak[1];
    size_t half = sizeof g_v1.head + HISTORY_MINUTES / 2 * sizeof(v1_slot_t);
    uint32_t kept = LAST - LAST % HISTORY_MINUTES;  // the first slot
    write_v1(half);  // cut short: what is left is kept
    history_open(g_path);
    history_minutes(H_CPU, kept * 60.0, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], v1_value(H_CPU, (int)(LAST - kept)), 1e-3);
    history_minutes(H_CPU, (kept - 1) * 60.0, 1, avg, peak, 1);
    CHECK(isnan(avg[0]));
    history_close();
    CHECK(truncate(g_path, (off_t)half) == 0);  // the same for the new format
    history_open(g_path);
    history_minutes(H_CPU, kept * 60.0, 1, avg, peak, 1);
    CHECK_NEAR(avg[0], v1_value(H_CPU, (int)(LAST - kept)), 1e-3);
    history_close();

    write_v1(sizeof g_v1);  // from a newer version: starts over
    FILE *f = fopen(g_path, "r+");
    uint32_t version = 99;
    fseek(f, 4, SEEK_SET);
    fwrite(&version, sizeof version, 1, f);
    fclose(f);
    history_open(g_path);
    history_minutes(H_CPU, LAST * 60.0, HISTORY_MINUTES, avg, peak, 1);
    CHECK(isnan(avg[0]));
    add_seconds(H_CPU, 0, 60, 0.5f);
    history_close();
    history_open(g_path);
    CHECK_NEAR(history_total(H_CPU, UNIX, UNIX + 59), 30, 0.01);
}

static void the_top_app_used_the_most_in_all(void) {
    char name[32], other[32];
    float cores;
    history_open(NULL);
    history_set_top(UNIX, "Burst", 8);
    for (int i = 1; i < 11; i++) history_set_top(UNIX + 60 * i, "Steady", 2);
    CHECK(history_top(UNIX, UNIX + 659, name, sizeof name, &cores));
    CHECK_STR(name, "Steady");
    CHECK_NEAR(cores, 2, 1e-3);
    CHECK(history_top(UNIX, UNIX + 179, name, sizeof name, &cores));  // 8 against 2 + 2
    CHECK_STR(name, "Burst");
    CHECK(!history_top(UNIX + 660, UNIX + 1000, name, sizeof name, &cores));
    for (int i = 0; i < 100; i++) {  // more apps than it keeps apart
        snprintf(other, sizeof other, "App %d", i);
        history_set_top(UNIX + 60 * (11 + 2 * i), other, 1);
        history_set_top(UNIX + 60 * (12 + 2 * i), "Steady", 1.5f);
    }
    CHECK(history_top(UNIX, UNIX + 60 * 211, name, sizeof name, &cores));
    CHECK_STR(name, "Steady");
    CHECK_NEAR(cores, (10 * 2 + 100 * 1.5) / 110, 1e-3);
    history_close();
}

static void nobody_before_the_first_reading(void) {  // the clock still says 0, and the range starts before that
    char name[32];
    float cores;
    history_open(NULL);
    CHECK(!history_top(-150, 150, name, sizeof name, &cores));
    CHECK(!history_top(-3600, 0, name, sizeof name, &cores));
    history_close();
}

static void names_are_cut_between_characters(void) {
    char name[64];
    float cores;
    history_open(NULL);
    history_set_top(UNIX, "\u041a\u0430\u043b\u044c\u043a\u0443\u043b\u044f\u0442\u043e\u0440", 1);  // 22 bytes, one too many
    CHECK(history_top(UNIX, UNIX, name, sizeof name, &cores));
    CHECK_STR(name, "\u041a\u0430\u043b\u044c\u043a\u0443\u043b\u044f\u0442\u043e");
    history_close();
}

int main(void) {
    close(mkstemp(g_path));
    RUN(live_values_line_up);
    RUN(a_slow_reading_fills_its_span);
    RUN(a_pause_is_a_gap);
    RUN(between_two_seconds_is_a_slope);
    RUN(minutes_have_average_and_peak);
    RUN(totals_follow_the_span_asked_for);
    RUN(kept_columns_are_as_good_as_new);
    RUN(columns_never_read_outside);
    RUN(a_restart_keeps_the_past);
    RUN(a_second_copy_gets_memory_only);
    RUN(a_damaged_file_starts_over);
    RUN(long_names_are_cut);
    RUN(names_are_cut_between_characters);
    RUN(only_measured_seconds_count);
    RUN(a_relaunch_continues_the_minute);
    RUN(slow_readings_count_in_full);
    RUN(version_1_is_converted);
    RUN(an_interrupted_conversion_is_repeated);
    RUN(a_failed_conversion_changes_nothing);
    RUN(a_read_only_folder);
    RUN(odd_files);
    RUN(the_top_app_used_the_most_in_all);
    RUN(nobody_before_the_first_reading);
    unlink(g_path);
    return report();
}
