// Damaged history files: whatever is in one, opening, reading and writing it does no harm,
// and afterwards it works again.
#include "fuzz.h"
#include "history.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define UNIX (60.0 * 29000000)  // the start of a minute
#define NOW 1e6
#define HEADER 16               // bytes: magic, version, series, minutes

static char g_path[] = "/tmp/statslite-fuzz-XXXXXX", *g_good;
static size_t g_size;

static void write_good_file(void) {
    history_open(g_path);
    for (int t = -HISTORY_MINUTES * 60; t < 0; t += 30)
        for (int s = 0; s < H_COUNT; s++) history_add((series_t)s, NOW + t, UNIX + t, 30, 0.5f);
    for (int m = 1; m < 600; m++) history_set_top(UNIX - 60 * m, m % 3 ? "Compiler" : "Browser", 2);
    history_close();
    struct stat st;
    stat(g_path, &st);
    g_size = (size_t)st.st_size;
    g_good = malloc(g_size);
    int fd = open(g_path, O_RDONLY);
    CHECK(read(fd, g_good, g_size) == (ssize_t)g_size);
    close(fd);
}

static void damage(void) {
    static char junk[4096];
    for (size_t i = 0; i < sizeof junk; i++) junk[i] = (char)dice(256);
    int fd = open(g_path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    CHECK(fd >= 0 && write(fd, g_good, g_size) == (ssize_t)g_size);
    ssize_t written = 0;
    for (uint32_t k = dice(20); k; k--) written |= pwrite(fd, junk, 1 + dice(sizeof junk), HEADER + dice((uint32_t)(g_size - HEADER - sizeof junk)));
    if (!dice(4)) written |= pwrite(fd, (uint32_t[]){dice(4)}, 4, 4);                      // another version, 1 included
    if (!dice(6)) written |= pwrite(fd, junk, 1 + dice(4), dice(HEADER - 4));              // a damaged header
    if (!dice(4)) written |= ftruncate(fd, dice(3) ? dice((uint32_t)g_size) : dice(HEADER + 4));
    if (!dice(6)) written |= ftruncate(fd, (off_t)g_size + dice(100000));
    CHECK(written >= 0);
    close(fd);
}

static void read_everything(double unix_now) {
    static float avg[1024], peak[1024];
    static const int minutes[] = {5, 60, 1440, HISTORY_MINUTES}, columns[] = {1, 7, 600, 1024};
    char name[48];
    float cores;
    for (int s = 0; s < H_COUNT; s++) {
        history_stamp_t stamp = {0};
        int n = columns[dice(4)], span = minutes[dice(4)];
        history_minutes((series_t)s, unix_now, span, avg, peak, n);
        for (int i = 0; i < 2; i++) history_minutes_again((series_t)s, unix_now, span, avg, peak, n, &stamp);
        history_total((series_t)s, unix_now - 86400, unix_now);
    }
    for (int i = 0; i < 20; i++) {
        double to = unix_now - dice(HISTORY_MINUTES) * 60.0;
        if (history_top(to - dice(86400), to, name, sizeof name, &cores)) CHECK(memchr(name, 0, 22) != NULL);
    }
}

static void damaged_files(int count) {
    for (int i = 0; i < count; i++) {
        float avg[2], peak[2], cores;
        char name[48];
        damage();
        history_open(g_path);
        read_everything(UNIX);
        for (int t = 0; t < 180; t++) history_add(H_CPU, NOW + t, UNIX + 600 + t, 1, 0.25f);
        history_set_top(UNIX + 600, "Editor", 3);
        read_everything(UNIX + 779);
        history_close();

        history_open(g_path);  // the next start finds what was written since
        history_minutes(H_CPU, UNIX + 719, 2, avg, peak, 2);
        CHECK_NEAR(avg[0], 0.25, 1e-3);
        CHECK_NEAR(avg[1], 0.25, 1e-3);
        CHECK(history_top(UNIX + 600, UNIX + 600, name, sizeof name, &cores) && !strcmp(name, "Editor"));
        history_close();
    }
}

int main(int argc, char **argv) {
    int n = rounds(argc, argv, 200);
    close(mkstemp(g_path));
    g_test = "write_good_file", write_good_file();
    g_test = "damaged_files", damaged_files(n);
    unlink(g_path);
    free(g_good);
    return report();
}
