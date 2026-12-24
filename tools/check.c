// Our readings next to those of Apple's own tools. Run it with check.sh.
//
// What stands still for a moment is read before and after Apple's tool, and the closer of the
// two counts. What is a rate is measured over the same ten seconds, under a load of our own.
#include "power.c"  // for its keys, and for the connection to the system controller

#include "apps.h"
#include "readings.h"
#include "sampler.h"

#include <CoreServices/CoreServices.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/param.h>
#include <time.h>
#include <unistd.h>

#define SECONDS 10
#define HELD (256 << 20)     // memory this program fills, to find it in the ranking
#define CHUNK (4 << 20)
#define CHUNK_PERIOD 200000  // microseconds: 20 MB/s
#define FILE_SIZE (64 << 20)
#define MAX_ROWS 40
#define MB 1e6

static double seconds_now(void) { return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1e9; }

static void read_text(const char *name, char *out, size_t cap) {
    size_t size = cap;
    if (sysctlbyname(name, out, &size, NULL, 0) != 0) strlcpy(out, "unknown", cap);
}

// ---- Apple's tools -------------------------------------------------------------------
__attribute__((format(printf, 1, 2))) static FILE *start(const char *format, ...) {
    char command[256];
    va_list args;
    va_start(args, format);
    vsnprintf(command, sizeof command, format, args);
    va_end(args);
    return popen(command, "r");
}

static const char *finish(FILE *pipe) {  // what it printed. Never freed: this program ends soon
    size_t size = 0, cap = 1 << 16;
    char *text = malloc(cap);
    for (size_t n; pipe && (n = fread(text + size, 1, cap - size - 1, pipe)) > 0;)
        if ((size += n) == cap - 1) text = realloc(text, cap *= 2);
    text[size] = 0;
    if (pipe) pclose(pipe);
    return text;
}

// ---- The table -----------------------------------------------------------------------
static row_t g_row[MAX_ROWS];
static int g_rows;

static void row(const char *name, unit_t unit, double ours, double apple, double allowed, int must, const char *why) {
    if (g_rows < MAX_ROWS) g_row[g_rows++] = (row_t){name, unit, ours, apple, allowed, must, why};
}

typedef struct { snapshot_t s; unsigned done; } reading_t;

static double got(const reading_t *r, source_t source, double v) { return r->done & SOURCE(source) ? v : NAN; }

// ---- What stands still ---------------------------------------------------------------
#define STILL (SOURCE(SRC_GPU) | SOURCE(SRC_MEMORY) | SOURCE(SRC_SWAP) | SOURCE(SRC_DISK_SPACE) | SOURCE(SRC_WATTS) | \
               SOURCE(SRC_CPU_TEMP) | SOURCE(SRC_GPU_TEMP) | SOURCE(SRC_FANS))

static void read_still(reading_t *r) { r->done = sampler_collect(STILL, seconds_now(), &r->s); }

#define BOTH(source, field, apple) closer(got(&a, source, (double)a.s.field), got(&b, source, (double)b.s.field), apple)

static void check_still(reading_t a) {
    reading_t b = a;
    read_still(&a);
    const char *vm = finish(start("vm_stat"));
    const char *swap = finish(start("sysctl vm.swapusage kern.memorystatus_vm_pressure_level"));
    const char *gpu = finish(start("ioreg -r -d 1 -w 0 -c IOAccelerator"));
    const char *disk = finish(start("df -k /"));
    read_still(&b);
    const char *size = finish(start("memory_pressure"));

    double total = (double)a.s.mem_total, v = number_after(size, "The system has");
    row("Memory, installed", U_GB, total, v, 0, 1, "memory_pressure. Must be the same.");
    v = read_vm_stat_used(vm);
    row("Memory, used", U_GB, BOTH(SRC_MEMORY, mem_used, v), v, 0.02 * total, 1,
        "vm_stat: anonymous - purgeable + wired + compressor. We take all pages minus the caches, so this checks the arithmetic too. "
        "2% of the memory, for pages in between lists. Activity Monitor has no command line: compare by eye, on macOS 27 others report it 1 to 1.5 GB higher.");
    v = read_vm_stat(vm, "Pages wired down");
    row("Memory, wired", U_GB, BOTH(SRC_MEMORY, mem_wired, v), v, 0.01 * total, 1, "vm_stat. 1% of the memory, it changes all the time.");
    v = read_vm_stat(vm, "Pages occupied by compressor");
    row("Memory, compressed", U_GB, BOTH(SRC_MEMORY, mem_compressed, v), v, 0.01 * total, 1, "vm_stat. 1% of the memory. Nothing is compressed while there is plenty.");
    v = read_vm_stat(vm, "File-backed pages") + read_vm_stat(vm, "Pages purgeable");
    row("Memory, cached", U_GB, BOTH(SRC_MEMORY, mem_cached, v), v, 0.02 * total, 1, "vm_stat: file-backed + purgeable. 2% of the memory, starting a tool reads files.");
    v = number_after(swap, "kern.memorystatus_vm_pressure_level");
    row("Memory pressure", U_NUMBER, BOTH(SRC_MEMORY, mem_pressure, v), v, 0, 1, "sysctl: 1 normal, 2 warning, 4 critical. Must be the same.");
    v = number_after(swap, "used");
    row("Swap", U_GB, BOTH(SRC_SWAP, swap_used, v), v, 50 * MB, 1, "sysctl vm.swapusage. 50 MB, it may be swapping right now.");

    v = number_after(gpu, "\"Device Utilization %\"") / 100;
    row("GPU use", U_PERCENT, BOTH(SRC_GPU, gpu, v), v, 0.1, 1,
        "ioreg. 10 points, because it covers a moment only. Play a video meanwhile, or it is too low to tell.");
    v = number_after(gpu, "\"In use system memory\"");
    row("GPU memory", U_GB, BOTH(SRC_GPU, gpu_memory, v), v, fmax(0.1 * v, 50 * MB), 1, "ioreg. 10%, or 50 MB.");

    double all, available;
    read_df(disk, &all, &available);
    row("Disk, size", U_GB, BOTH(SRC_DISK_SPACE, disk_total, all), all, 1 * MB, 1, "df -k /. The same but for rounding.");
    row("Disk, free", U_GB, BOTH(SRC_DISK_SPACE, disk_free, available), available, 200 * MB, 1,
        "df -k /, without what macOS could delete. 200 MB, other programs write as well.");

    row("CPU temperature", U_CELSIUS, got(&b, SRC_CPU_TEMP, b.s.cpu_temp), NAN, 0, 1, "Apple has no tool for it. If it is missing, run --sensors.");
    row("GPU temperature", U_CELSIUS, got(&b, SRC_GPU_TEMP, b.s.gpu_temp), NAN, 0, 1, "Apple has no tool for it. If it is missing, run --sensors.");
    static const char *const fan[MAX_FANS] = {"Fan 1", "Fan 2", "Fan 3", "Fan 4"};
    for (int i = 0; i < b.s.fans; i++) row(fan[i], U_RPM, b.s.fan_rpm[i], NAN, 0, 0, "Apple has no tool for it. 0 is normal while the Mac is cool.");
}

// The estimate that Finder's "available" is made of arrives when macOS is done with it.
static void check_purgeable(reading_t r) {
    double t = seconds_now();
    sampler_collect(SOURCE(SRC_PURGEABLE), t, &r.s);
    do {
        usleep(200000);
        r.done = sampler_collect(SOURCE(SRC_DISK_SPACE), seconds_now(), &r.s);
    } while (!r.s.disk_purgeable && seconds_now() - t < SECONDS);
    int64_t v = 0;
    CFNumberRef n = NULL;
    CFURLRef root = CFURLCreateWithFileSystemPath(NULL, CFSTR("/"), kCFURLPOSIXPathStyle, true);
    if (CFURLCopyResourcePropertyForKey(root, kCFURLVolumeAvailableCapacityForImportantUsageKey, &n, NULL) && n) CFNumberGetValue(n, kCFNumberSInt64Type, &v), CFRelease(n);
    CFRelease(root);
    row("Disk, free as in Finder", U_GB, got(&r, SRC_DISK_SPACE, (double)(r.s.disk_free + r.s.disk_purgeable)), v > 0 ? (double)v : NAN,
        0.01 * (double)r.s.disk_total + 1e9, 1, "NSURL's capacity for important usage, with what macOS could delete. 1% of the disk and 1 GB: both are estimates, made one after the other.");
}

static void check_battery(reading_t r) {
    double t = seconds_now();
    r.done = sampler_collect(SOURCE(SRC_BATTERY) | SOURCE(SRC_POWER_DETAIL), t, &r.s);
    while (r.s.has_battery && !(sampler_news() & SOURCE(SRC_POWER_DETAIL)) && seconds_now() - t < SECONDS) usleep(100000);  // the health comes later
    r.done |= sampler_collect(SOURCE(SRC_POWER_DETAIL), seconds_now(), &r.s);
    pmset_t p = read_pmset(finish(start("pmset -g batt")));
    const char *report = finish(start("system_profiler -json SPPowerDataType"));
    const snapshot_t *s = &r.s;
    int has = s->has_battery;
    row("Battery", U_PERCENT, has ? s->battery : NAN, p.level, 0.01, 0, "pmset -g batt. 1 point, it may change in between.");
    row("Plugged in", U_YES_NO, has ? s->plugged_in : NAN, p.plugged_in, 0, 0, "pmset -g batt.");
    row("Charging", U_YES_NO, has && !isnan(p.charging) ? s->charging : NAN, p.charging, 0, 0, "pmset -g batt.");
    row("Battery, time left", U_MINUTES, has && s->battery_minutes > 0 ? s->battery_minutes : NAN, p.minutes, 5, 0, "pmset -g batt. 5 minutes, macOS estimates it anew every minute.");
    row("Battery health", U_PERCENT, has && s->battery_health > 0 ? s->battery_health : NAN, number_after(report, "sppower_battery_health_maximum_capacity") / 100, 0.001, 0, "system_profiler. Must be the same, it is where we ask.");
    row("Battery cycles", U_NUMBER, has ? s->battery_cycles : NAN, number_after(report, "sppower_battery_cycle_count"), 0, 0, "system_profiler. Must be the same.");
}

// The battery notes what the Mac uses once a minute, so we wait for the next note and compare
// it with the seconds before.
static void *watch_power(void *result) {
    enum { HALVES = 6, WAIT = 65 };
    static snapshot_t s;
    double before[HALVES], first = NAN, *out = result;
    for (int i = 0; i < 2 * WAIT; i++, usleep(500000)) {
        double noted = number_after(finish(start("ioreg -r -d 1 -w 0 -c AppleSmartBattery")), "\"SystemLoad\"") / 1000;
        before[i % HALVES] = sampler_collect(SOURCE(SRC_WATTS), seconds_now(), &s) & SOURCE(SRC_WATTS) ? s.watts : NAN;
        out[0] = before[i % HALVES];
        if (!(noted > 0)) return NULL;  // a desktop
        if (!i) first = noted;
        if (i < HALVES || noted == first) continue;
        for (int k = 0; k < HALVES; k++) out[0] = closer(out[0], before[k], noted);
        out[1] = noted;
        return NULL;
    }
    return NULL;
}

// ---- Rates, under a load of our own --------------------------------------------------
static atomic_int g_stop;
static _Atomic int64_t g_written;
static char *g_held;

static void *burn(void *unused) {
    (void)unused;
    while (!atomic_load_explicit(&g_stop, memory_order_relaxed)) {}
    return NULL;
}

static void *write_file(void *unused) {
    (void)unused;
    char path[1024];
    const char *directory = getenv("TMPDIR");
    snprintf(path, sizeof path, "%s/stats-lite-check.XXXXXX", directory ? directory : "/tmp");
    int file = mkstemp(path);
    if (file < 0) return NULL;
    unlink(path);
    fcntl(file, F_NOCACHE, 1);
    for (off_t at = 0; !g_stop; at = (at + CHUNK) % FILE_SIZE) {
        ssize_t n = pwrite(file, g_held + at, CHUNK, at);
        if (n > 0) g_written += n;
        usleep(CHUNK_PERIOD);
    }
    close(file);
    return NULL;
}

static app_t find_self(usage_t by, double now, const snapshot_t *s) {
    static app_t app[1024];
    for (int i = 0, n = apps_top(by, now, s->cpu * (float)s->cores, s->gpu, app, 1024); i < n; i++)
        if (app[i].pid == getpid()) return app[i];
    return (app_t){.value = NAN, .second = NAN};
}

static void check_rates(reading_t r) {
    snapshot_t *s = &r.s;
    const unsigned rates = SOURCE(SRC_CPU) | SOURCE(SRC_CORES) | SOURCE(SRC_NETWORK) | SOURCE(SRC_DISK);
    int burners = (s->cores + 3) / 4;
    pthread_t thread[MAX_CORES / 4 + 2];
    char store[32] = "disk0", primary[32] = "";
    word_after(finish(start("diskutil info /")), "APFS Physical Store:", store, sizeof store);
    if (strncmp(store, "disk", 4)) strlcpy(store, "disk0", sizeof store);
    store[4 + strspn(store + 4, "0123456789")] = 0;  // the disk, not the partition

    g_held = malloc(HELD);
    arc4random_buf(g_held, HELD);  // so that it cannot be compressed
    pthread_create(&thread[0], NULL, write_file, NULL);
    for (int i = 1; i <= burners; i++) pthread_create(&thread[i], NULL, burn, NULL);
    sleep(1);

    double from = seconds_now();
    int64_t written = g_written;
    sampler_collect(rates, from, s);
    find_self(BY_CPU, from, s);
    double net_from = seconds_now(), in[2], out[2];
    const char *before = finish(start("netstat -ibn -I '%s'", s->interface));
    FILE *top = start("top -l 2 -s %d -pid %d -stats pid,cpu,mem", SECONDS, getpid()), *iostat = start("iostat -d -w %d -c 2 %s", SECONDS, store);
    const char *top_text = finish(top), *iostat_text = finish(iostat);
    double net_to = seconds_now();
    const char *after = finish(start("netstat -ibn -I '%s'", s->interface));
    double to = seconds_now();
    r.done = sampler_collect(rates, to, s);
    app_t cpu = find_self(BY_CPU, to, s), memory = find_self(BY_MEMORY, to, s), disk = find_self(BY_DISK, to, s);
    written = g_written - written;
    g_stop = 1;
    for (int i = 0; i <= burners; i++) pthread_join(thread[i], NULL);

    top_t t = read_top(top_text, getpid());
    row("CPU", U_PERCENT, got(&r, SRC_CPU, s->cpu), t.busy, 0.05, 1, "top, over the same 10 seconds. 5 points: it starts a moment later than we do.");
    double sum = 0;
    for (int i = 0; i < s->cores; i++) sum += s->core[i];
    row("CPU, average of the cores", U_PERCENT, got(&r, SRC_CORES, sum / s->cores), t.busy, 0.05, 1, "top, as above. Every core is read from a counter of its own.");
    row("CPU of this program", U_CORES, cpu.value, t.cores, 0.1 * burners, 1, "top. A tenth of the load.");
    row("Memory of this program", U_MB, memory.value, t.memory, 0.05 * HELD, 1, "top, the footprint. 5%, top rounds to 1 MB.");
    double v = read_iostat(iostat_text);
    row("Disk activity", U_MB_S, got(&r, SRC_DISK, s->disk_read + s->disk_write), v, 0.15 * v + 2 * MB, 1,
        "iostat, reading and writing together. 15% and 2 MB/s: writes come in bursts and iostat starts a moment later.");
    v = (double)written / (to - from);
    row("Writing by this program", U_MB_S, disk.second, v, 0.15 * v, 1, "What this program knows it wrote. 15%, macOS counts a write when it reaches the disk.");

    int found = read_netstat(before, &in[0], &out[0]) && read_netstat(after, &in[1], &out[1]);
    double net_in = found ? netstat_grown(in[0], in[1]) / (net_to - net_from) : NAN, net_out = found ? netstat_grown(out[0], out[1]) / (net_to - net_from) : NAN;
    const char *vpn = "netstat -ib, only the interface of the default route: a VPN's traffic passes two interfaces, adding them up would count it twice. "
                      "10% and 20 KB/s, for the moments before and after. Download something meanwhile, or it is too low to tell.";
    int online = s->online;
    row("Network, received", U_KB_S, online ? got(&r, SRC_NETWORK, s->net_in) : NAN, net_in, 0.1 * net_in + 2e4, 0, vpn);
    row("Network, sent", U_KB_S, online ? got(&r, SRC_NETWORK, s->net_out) : NAN, net_out, 0.1 * net_out + 2e4, 0, "As above.");
    int known = word_after(finish(start("route -n get default 2>/dev/null || route -n get -inet6 default 2>/dev/null")), "interface:", primary, sizeof primary);
    row("Network, same interface", U_YES_NO, known ? online && !strcmp(primary, s->interface) : online ? 1 : NAN, known ? 1 : NAN, 0, 0,
        "route get default. \"no\" if we watch another interface than the one that carries the default route.");
}

// ---- Sensors -------------------------------------------------------------------------
static int smc_ask(uint8_t command, uint32_t key, uint32_t size, uint32_t index, smc_t *out) {
    smc_t in = {.key = key, .command = command, .info.size = size, .data = index};
    size_t length = sizeof *out;
    memset(out, 0, sizeof *out);
    return IOConnectCallStructMethod(g_smc, SMC_SELECTOR, &in, sizeof in, out, &length) == KERN_SUCCESS && !out->result;
}

static void letters(char out[5], uint32_t code) {
    for (int i = 0; i < 4; i++) {
        char c = (char)(code >> (24 - 8 * i));
        out[i] = c >= ' ' && c <= '~' ? c : '?';
    }
    out[4] = 0;
}

static void print_uses(const char *name) {
    for (int g = 0; g < GENERATIONS; g++) {
        for (const char *k = kCpuKeys[g]; *k; k += 4) if (!strncmp(k, name, 4)) printf("  CPU of M%d", g + 1);
        for (const char *k = kGpuKeys[g]; *k; k += 4) if (!strncmp(k, name, 4)) printf("  GPU of M%d", g + 1);
    }
    if (!strcmp(name, "PSTR")) printf("  whole Mac");
}

static int print_sensors(void) {
    enum { SMC_KEY_AT = 8, SMC_LIMIT = 16384 };
    int shown = 0, failed = 0;
    smc_find("#KEY");  // connects
    if (!g_smc) return fprintf(stderr, "no connection to the system controller\n"), 1;
    printf("key   type       value  used by Stats Lite for\n");
    for (uint32_t i = 0; i < SMC_LIMIT && failed < 8; i++) {  // past the last key it only fails
        smc_t at, info, value;
        char name[5], type[5];
        double v;
        if (!smc_ask(SMC_KEY_AT, 0, 0, i, &at)) { failed++; continue; }
        failed = 0;
        letters(name, at.key);
        if (!strchr("TPF", name[0]) || !smc_ask(SMC_INFO, at.key, 0, 0, &info)) continue;
        letters(type, info.info.type);
        // Only numbers: a text could name something that is nobody's business.
        if (!smc_ask(SMC_READ, at.key, info.info.size, 0, &value) || !smc_number(type, value.bytes, MIN(info.info.size, sizeof value.bytes), &v)) continue;
        printf("%s  %s  %10.3f", name, type, v);
        print_uses(name);
        printf("\n");
        shown++;
    }
    printf("%d sensors\n", shown);
    return !shown;
}

int main(int argc, char **argv) {
    int sensors = argc == 2 && !strcmp(argv[1], "--sensors");
    if (argc > 1 && !sensors) return fprintf(stderr, "usage: check.sh [--sensors]\n"), 2;
    setenv("PATH", "/usr/bin:/bin:/usr/sbin:/sbin", 1);  // Apple's tools, not others of the same name
    setenv("LC_ALL", "C", 1);
    char chip[64], version[32];
    read_text("machdep.cpu.brand_string", chip, sizeof chip);
    read_text("kern.osproductversion", version, sizeof version);
    printf("%s, macOS %s\n\n", chip, version);
    if (sensors) return print_sensors();

    static reading_t r;
    sampler_init(&r.s);
    fprintf(stderr, "Reading, for up to a minute...\n\n");
    double power[2] = {NAN, NAN};
    pthread_t power_thread;
    pthread_create(&power_thread, NULL, watch_power, power);
    check_still(r);
    check_purgeable(r);
    check_battery(r);
    check_rates(r);
    pthread_join(power_thread, NULL);
    row("Power, whole Mac", U_WATTS, power[0], power[1], 0.3 * power[1] + 2, 1,
        "ioreg, SystemLoad of the battery, so only on laptops. 30% and 2 W: it changes from one moment to the next. "
        "If ours is missing, run --sensors: PSTR, which we read, is said to be 0 on some desktops.");
    int bad = print_table(stdout, g_row, g_rows);
    if (bad) printf("\n%d wrong or missing.\n", bad);
    else printf("\nNothing wrong.\n");
    return bad != 0;
}
