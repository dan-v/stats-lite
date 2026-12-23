// What Apple's tools print, in their layout and with invented numbers. No macOS needed.
#include "readings.c"
#include "test.h"

#define GIB (1024.0 * 1024 * 1024)

static void numbers_after_labels(void) {
    CHECK_NEAR(number_after("a: 12\n", "a"), 12, 0);
    CHECK_NEAR(number_after("\"use\"=7,\"user\"=8", "\"use\""), 7, 0);
    CHECK_NEAR(number_after("{\"maximum\" : \"91%\"}", "maximum"), 91, 0);
    CHECK_NEAR(number_after("used by nobody, used = 1.5G", "used"), 1.5 * GIB, 0);  // the first that is a number
    CHECK_NEAR(number_after("t = -3", "t"), -3, 0);
    CHECK(isnan(number_after("a: none", "a")) && isnan(number_after("a: inf", "a")) && isnan(number_after("a: 0x12", "a")));
    CHECK(isnan(number_after("", "a")) && isnan(number_after("a", "a")) && isnan(number_after("a: -", "a")));
    char w[8];
    CHECK(word_after("  interface: utun4\n", "interface:", w, sizeof w));
    CHECK_STR(w, "utun4");
    CHECK(!word_after("interface: much too long", "interface:", w, 4) && !word_after("interface:\n", "interface:", w, sizeof w) && !word_after("", "interface:", w, sizeof w));
}

static void top(void) {
    const char *text =
        "Processes: 512 total, 3 running, 509 sleeping, 2600 threads \n2026/01/02 03:04:05\nLoad Avg: 2.10, 2.20, 2.30 \n"
        "CPU usage: 50.0% user, 25.0% sys, 25.0% idle \nPhysMem: 15G used (2000M wired, 900M compressor), 1000M unused.\n\n"
        "PID   %CPU MEM\n4321  0.0  1024K\n"
        "Processes: 512 total, 5 running, 507 sleeping, 2601 threads \n2026/01/02 03:04:15\nLoad Avg: 3.25, 2.40, 2.35 \n"
        "CPU usage: 30.25% user, 4.75% sys, 65.0% idle \nPhysMem: 15G used (2000M wired, 900M compressor), 990M unused.\n\n"
        "PID   %CPU  MEM   \n432   1.0   5M    \n4321  298.5 257M+ \n";
    top_t t = read_top(text, 4321);
    CHECK_NEAR(t.busy, 0.35, 1e-9);
    CHECK_NEAR(t.load, 3.25, 1e-9);
    CHECK_NEAR(t.cores, 2.985, 1e-9);
    CHECK_NEAR(t.memory, 257 * 1024 * 1024, 0);
    t = read_top(text, 99);
    CHECK(isnan(t.cores) && isnan(t.memory) && !isnan(t.busy));
    t = read_top("top: invalid option", 1);
    CHECK(isnan(t.cores) && isnan(t.memory) && isnan(t.busy) && isnan(t.load));
}

static void memory(void) {
    const char *text =
        "Mach Virtual Memory Statistics: (page size of 16384 bytes)\nPages free:                                3000.\n"
        "Pages active:                            300000.\nPages inactive:                          290000.\nPages speculative:                         1000.\n"
        "Pages throttled:                              0.\nPages wired down:                        110000.\nPages purgeable:                           9000.\n"
        "\"Translation faults\":                 123456789.\nPages copy-on-write:                    1234567.\nFile-backed pages:                       191000.\n"
        "Anonymous pages:                         400000.\nPages stored in compressor:              500000.\nPages occupied by compressor:            200000.\n";
    CHECK_NEAR(read_vm_stat(text, "Pages wired down"), 110000 * 16384.0, 0);
    CHECK_NEAR(read_vm_stat_used(text), 701000 * 16384.0, 0);
    CHECK(isnan(read_vm_stat_used("vm_stat: not found")));
    CHECK_NEAR(number_after("vm.swapusage: total = 2048.00M  used = 1000.25M  free = 1047.75M  (encrypted)\n", "used"), 1000.25 * 1024 * 1024, 0);
    CHECK_NEAR(number_after("The system has 17179869184 (1048576 pages with a page size of 16384).\n", "The system has"), 16 * GIB, 0);
}

static void registry(void) {
    const char *gpu = "+-o Driver  <class Driver, id 0x1, registered>\n    {\n      \"PerformanceStatistics\" = {\"In use system memory (driver)\"=0,"
                      "\"Alloc system memory\"=900,\"Device Utilization %\"=37,\"In use system memory\"=123456789}\n    }\n";
    CHECK_NEAR(number_after(gpu, "\"Device Utilization %\""), 37, 0);
    CHECK_NEAR(number_after(gpu, "\"In use system memory\""), 123456789, 0);
    CHECK_NEAR(number_after("\"PowerTelemetryData\" = {\"SystemLoad\"=8250,\"SystemPowerIn\"=0}", "\"SystemLoad\""), 8250, 0);
}

static void disk(void) {
    CHECK_NEAR(read_iostat("              disk0 \n    KB/t  tps  MB/s \n   20.00   35  0.70 \n  128.00  160 20.50 \n"), 20.5 * 1024 * 1024, 0);
    CHECK(isnan(read_iostat("              disk0 \n    KB/t  tps  MB/s \n   20.00   35  0.70 \n")));  // only the average since the start
    CHECK(isnan(read_iostat("")));
    double total, available;
    CHECK(read_df("Filesystem     1024-blocks     Used Available Capacity iused ifree %iused  Mounted on\n"
                  "/dev/disk3s1s1   500000000 10000000 120000000     8%  400000 1200000000    0%   /\n", &total, &available));
    CHECK(total == 500000000 * 1024.0 && available == 120000000 * 1024.0);
    CHECK(!read_df("df: /: Permission denied", &total, &available) && isnan(total) && !read_df("a\nb c\n", &total, &available));
}

static void network(void) {
    const char *head = "Name       Mtu   Network       Address            Ipkts Ierrs     Ibytes    Opkts Oerrs     Obytes  Coll\n";
    char text[512];
    double in, out;
    snprintf(text, sizeof text, "%sen0        1500  <Link#11>    02:00:00:00:00:01  5000     0    6000000     4000     0     700000     0\n"
                                "en0        1500  192.0.2       192.0.2.7          5000     -    1     4000     -     2     -\n", head);
    CHECK(read_netstat(text, &in, &out) && in == 6000000 && out == 700000);
    snprintf(text, sizeof text, "%sutun4      1380  <Link#22>                         50     0      61000       40     0       7100     0\n", head);
    CHECK(read_netstat(text, &in, &out) && in == 61000 && out == 7100);  // no address
    CHECK(!read_netstat(head, &in, &out) && isnan(in) && !read_netstat("", &in, &out));
    CHECK(netstat_grown(1000, 5000) == 4000 && netstat_grown(4294967000.0, 704) == 1000 && isnan(netstat_grown(5e9, 1)));
}

static void battery(void) {
    pmset_t b = read_pmset("Now drawing from 'Battery Power'\n -InternalBattery-0 (id=1234567)\t85%; discharging; 4:32 remaining present: true\n");
    CHECK(b.plugged_in == 0 && b.charging == 0 && b.minutes == 272);
    CHECK_NEAR(b.level, 0.85, 1e-9);
    b = read_pmset("Now drawing from 'AC Power'\n -InternalBattery-0 (id=1234567)\t40%; charging; 1:05 remaining present: true\n");
    CHECK(b.plugged_in == 1 && b.charging == 1 && b.minutes == 65);
    b = read_pmset("Now drawing from 'AC Power'\n -InternalBattery-0 (id=1234567)\t100%; charged; 0:00 remaining present: true\n");
    CHECK(b.level == 1 && b.charging == 0 && isnan(b.minutes));
    b = read_pmset("Now drawing from 'AC Power'\n -InternalBattery-0 (id=1234567)\t80%; AC attached; not charging present: true\n");
    CHECK(b.plugged_in == 1 && b.charging == 0 && isnan(b.minutes));
    b = read_pmset("Now drawing from 'AC Power'\n -InternalBattery-0 (id=1234567)\t99%; finishing charge; 0:10 remaining present: true\n");
    CHECK(isnan(b.charging) && isnan(b.minutes));
    b = read_pmset("Now drawing from 'Battery Power'\n -InternalBattery-0 (id=1234567)\t85%; discharging; (no estimate) present: true\n");
    CHECK(isnan(b.minutes));
    b = read_pmset("Now drawing from 'AC Power'\n");  // a desktop
    CHECK(isnan(b.level) && isnan(b.plugged_in));
    const char *report = "{\"SPPowerDataType\" : [{\"sppower_battery_health_info\" : {\"sppower_battery_cycle_count\" : 123,\n"
                         "\"sppower_battery_health\" : \"Good\",\n\"sppower_battery_health_maximum_capacity\" : \"91%\"}}]}";
    CHECK(number_after(report, "sppower_battery_cycle_count") == 123 && number_after(report, "sppower_battery_health_maximum_capacity") == 91);
}

static void sensors(void) {
    double v;
    float f = 45.5f;
    uint8_t b[8] = {0};
    memcpy(b, &f, 4);
    CHECK(smc_number("flt ", b, 4, &v) && v == 45.5);
    f = INFINITY;
    memcpy(b, &f, 4);
    CHECK(!smc_number("flt ", b, 4, &v));
    CHECK(smc_number("ioft", (uint8_t[8]){0, 0x80, 3}, 8, &v) && v == 3.5);
    CHECK(smc_number("sp78", (uint8_t[2]){0x2a, 0x80}, 2, &v) && v == 42.5);
    CHECK(smc_number("ui16", (uint8_t[2]){0x10, 0x27}, 2, &v) && v == 10000);
    CHECK(smc_number("si16", (uint8_t[2]){0xfe, 0xff}, 2, &v) && v == -2);
    CHECK(smc_number("si8 ", (uint8_t[1]){0x80}, 1, &v) && v == -128);
    CHECK(!smc_number("ch8*", b, 8, &v) && !smc_number("hex_", b, 4, &v) && !smc_number("ui8 ", b, 0, &v) && !smc_number("ui8 ", b, 32, &v));
}

static verdict_t verdict(double ours, double apple, double allowed, int must) { return judge(&(row_t){"", U_GB, ours, apple, allowed, must, ""}); }

static void verdicts(void) {
    CHECK(verdict(10, 10.5, 1, 1) == V_OK && verdict(10, 12, 1, 1) == V_WRONG && verdict(16, 16, 0, 1) == V_OK && verdict(16, 17, 0, 1) == V_WRONG);
    CHECK(verdict(0, 0.5, 1, 1) == V_LOW && verdict(0.5, 0.5, 1, 1) == V_LOW);  // nothing going on proves nothing
    CHECK(verdict(0, 5, 1, 1) == V_WRONG && verdict(5, 0, 1, 1) == V_WRONG);
    CHECK(verdict(NAN, 5, 1, 0) == V_MISSING && verdict(NAN, NAN, 1, 1) == V_MISSING && verdict(NAN, NAN, 1, 0) == V_ABSENT);
    CHECK(verdict(5, NAN, 1, 1) == V_NO_REFERENCE && verdict(5, 5, NAN, 1) == V_WRONG);
    CHECK(judge(&(row_t){"", U_YES_NO, 0, 0, 0, 0, ""}) == V_OK && judge(&(row_t){"", U_YES_NO, 1, 0, 0, 0, ""}) == V_WRONG);
    CHECK(closer(10, 14, 11) == 10 && closer(10, 14, 13) == 14 && closer(NAN, 14, 1) == 14 && closer(10, 14, NAN) == 14 && closer(10, NAN, 11) == 10);
}

static void table(void) {
    const row_t r[] = {
        {"Memory", U_GB, 9.5e9, 9.6e9, 2e8, 1, "vm_stat."}, {"CPU", U_PERCENT, 0, 0.35, 0.05, 1, "top."},
        {"Plugged in", U_YES_NO, 1, 1, 0, 0, "pmset."},     {"CPU temperature", U_CELSIUS, NAN, NAN, 0, 1, "none."},
        {"Battery", U_PERCENT, NAN, NAN, 0, 0, "pmset."},
    };
    char *text = NULL;
    size_t size;
    FILE *f = open_memstream(&text, &size);
    CHECK(print_table(f, r, 5) == 2);
    fclose(f);
    CHECK_STR(text,
        "                                   ours      Apple's   difference      allowed\n"
        "Memory                          9.50 GB      9.60 GB     -0.10 GB      0.20 GB  ok\n"
        "CPU                                0.0%        35.0%       -35.0%         5.0%  WRONG\n"
        "Plugged in                          yes          yes                            ok\n"
        "CPU temperature                       -            -                            MISSING\n"
        "\nWhere Apple's number comes from, and why it may differ:\n"
        "  Memory: vm_stat.\n  CPU: top.\n  Plugged in: pmset.\n  CPU temperature: none.\n");
    free(text);
}

// Whatever a tool prints one day: no parser may read past the end.
static void cut_and_broken_text(void) {
    static const char *const sample[] = {
        "Load Avg: 1, 2, 3\nCPU usage: 1% user, 2% sys, 97% idle\n\nPID %CPU MEM\n7 1.0 5M\n", "a b c\n1 2 3\n4 5 6\n",
        "h\nen0 1 <Link#1> 2 3 4 5 6 7 8 9\n", "Now 'AC Power'\n-InternalBattery-0\t85%; charging; 1:32 remaining\n", "page size of 16384 bytes\nAnonymous pages: 5.\n",
    };
    srandom(7);
    for (int round = 0; round < 50000; round++) {
        const char *s = sample[round % 5];
        size_t n = (size_t)random() % (strlen(s) + 1);
        char *cut = malloc(n + 1);
        memcpy(cut, s, n);
        cut[n] = 0;
        if (n) cut[(size_t)random() % n] = (char)(1 + random() % 126);
        double a, b;
        char w[8];
        read_top(cut, 7), read_iostat(cut), read_netstat(cut, &a, &b), read_df(cut, &a, &b), read_pmset(cut), read_vm_stat_used(cut), word_after(cut, "a", w, sizeof w);
        free(cut);
    }
    CHECK(1);
}

int main(void) {
    RUN(numbers_after_labels);
    RUN(top);
    RUN(memory);
    RUN(registry);
    RUN(disk);
    RUN(network);
    RUN(battery);
    RUN(sensors);
    RUN(verdicts);
    RUN(table);
    RUN(cut_and_broken_text);
    return report();
}
