#include "sampler.h"

#include "ioreg.h"
#include "power.h"

#include <CoreServices/CoreServices.h>
#include <IOKit/IOKitLib.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <dispatch/dispatch.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <net/if.h>
#include <net/if_mib.h>
#include <notify.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/sysctl.h>

#define MAX_GAP 150  // seconds; the average over a longer pause says nothing about now

static host_t g_host;

// Two counters that only grow, turned into rates.
typedef struct { uint64_t last[2]; double t; } counter_t;

#define TOO_SOON 0.2  // seconds; over less than that a rate says little, and its peak would stay in the history
static int rate(counter_t *c, double now, uint64_t a, uint64_t b, double *per_s_a, double *per_s_b) {
    double dt = now - c->t;
    if (c->t > 0 && dt >= 0 && dt < TOO_SOON) return 0;
    int ok = c->t > 0 && dt > 0 && dt < MAX_GAP && a >= c->last[0] && b >= c->last[1];
    *per_s_a = ok ? (double)(a - c->last[0]) / dt : 0;
    *per_s_b = ok ? (double)(b - c->last[1]) / dt : 0;
    *c = (counter_t){{a, b}, now};
    return ok;
}

static int read_sysctl(const char *name, void *out, size_t size) { return sysctlbyname(name, out, &size, NULL, 0) == 0; }

// ---- CPU -----------------------------------------------------------------------------
// The device tree knows which type every core has, fastest last in the alphabet: E, M, P.
// The kernel lists the same types fastest first, with the names macOS uses for them.
static void find_clusters(snapshot_t *s) {
    char type[MAX_CORES] = {0};
    read_sysctl("hw.logicalcpu", &s->cores, sizeof s->cores);
    s->cores = MIN(s->cores, MAX_CORES);
    io_registry_entry_t cpus = IORegistryEntryFromPath(kIOMainPortDefault, "IODeviceTree:/cpus"), cpu;
    io_iterator_t it = 0;
    if (cpus && IORegistryEntryGetChildIterator(cpus, kIODeviceTreePlane, &it) == KERN_SUCCESS) {
        while ((cpu = IOIteratorNext(it))) {
            CFTypeRef id = IORegistryEntryCreateCFProperty(cpu, CFSTR("logical-cpu-id"), NULL, 0);
            CFTypeRef kind = IORegistryEntryCreateCFProperty(cpu, CFSTR("cluster-type"), NULL, 0);
            int n = -1;
            if (id && CFGetTypeID(id) == CFNumberGetTypeID()) CFNumberGetValue(id, kCFNumberIntType, &n);
            if (n >= 0 && n < MAX_CORES && kind && CFGetTypeID(kind) == CFDataGetTypeID() && CFDataGetLength(kind) > 0)
                type[n] = (char)CFDataGetBytePtr(kind)[0];
            if (id) CFRelease(id);
            if (kind) CFRelease(kind);
            IOObjectRelease(cpu);
        }
        IOObjectRelease(it);
    }
    if (cpus) IOObjectRelease(cpus);

    for (const char *t = "PME"; *t; t++) {
        int count = 0;
        for (int i = 0; i < s->cores; i++)
            if (type[i] == *t) s->cluster[i] = (uint8_t)s->clusters, count++;
        if (!count) continue;
        char key[32];
        snprintf(key, sizeof key, "hw.perflevel%d.name", s->clusters);
        if (!read_sysctl(key, s->cluster_name[s->clusters], sizeof s->cluster_name[0]))
            strlcpy(s->cluster_name[s->clusters], "Cores", sizeof s->cluster_name[0]);
        s->clusters++;
    }
    if (!s->clusters) strlcpy(s->cluster_name[s->clusters++], "Cores", sizeof s->cluster_name[0]);
}

typedef struct { uint32_t tick[CPU_STATE_MAX]; } ticks_t;

// Shares of the time between two readings, 0 if there was none: when many ask, the kernel
// answers with what it told somebody else up to a second ago.
static int shares(const ticks_t *now, ticks_t *last, float *user, float *system) {
    uint32_t d[CPU_STATE_MAX];
    for (int i = 0; i < CPU_STATE_MAX; i++) d[i] = now->tick[i] - last->tick[i];  // right even when a counter wraps
    double all = (double)d[CPU_STATE_USER] + d[CPU_STATE_NICE] + d[CPU_STATE_SYSTEM] + d[CPU_STATE_IDLE];
    if (all <= 0) return 0;
    *user = (float)((d[CPU_STATE_USER] + d[CPU_STATE_NICE]) / all);
    *system = (float)(d[CPU_STATE_SYSTEM] / all);
    *last = *now;
    return 1;
}

static int read_cpu(double now, snapshot_t *s) {
    static ticks_t last;
    static double last_t;
    ticks_t t;
    float user, system;
    if (last_t > 0 && now - last_t < TOO_SOON) return 0;
    mach_msg_type_number_t n = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(g_host, HOST_CPU_LOAD_INFO, (host_info_t)&t, &n) != KERN_SUCCESS || !shares(&t, &last, &user, &system)) return 0;
    int ok = last_t > 0 && now - last_t < MAX_GAP;
    if (ok) s->cpu_user = user, s->cpu_system = system, s->cpu = user + system;
    last_t = now;
    return ok;
}

static int read_cores(double now, snapshot_t *s) {
    static ticks_t last[MAX_CORES];
    static double last_t;
    natural_t n = 0;
    processor_info_array_t info = NULL;
    mach_msg_type_number_t size = 0;
    if (host_processor_info(g_host, PROCESSOR_CPU_LOAD_INFO, &n, &info, &size) != KERN_SUCCESS) return 0;
    const ticks_t *t = (const ticks_t *)info;
    int ok = last_t > 0 && now - last_t < MAX_GAP;
    float user, system;
    for (int i = 0; i < MIN((int)n, s->cores); i++)
        if (shares(&t[i], &last[i], &user, &system) && ok) s->core[i] = user + system;
    last_t = now;
    vm_deallocate(mach_task_self(), (vm_address_t)info, size * sizeof(integer_t));
    double load = 0;
    getloadavg(&load, 1);
    s->load = (float)load;
    return ok;
}

// ---- Memory --------------------------------------------------------------------------
// "Used" is what Activity Monitor calls it: app memory, wired and compressed. File caches
// and purgeable memory are handed over as soon as somebody needs them, so they count as free.
void sampler_memory(const pages_t *p, uint64_t page, snapshot_t *s) {
    uint64_t all = p->active + p->inactive + p->speculative + p->wired + p->compressed, cached = p->purgeable + p->file_backed;
    uint64_t used = all > cached ? all - cached : 0, fixed = p->wired + p->compressed;
    s->mem_used = used * page;
    s->mem_wired = p->wired * page;
    s->mem_compressed = p->compressed * page;
    s->mem_app = (used > fixed ? used - fixed : 0) * page;
    s->mem_cached = cached * page;
}

static int read_memory(snapshot_t *s) {
    vm_statistics64_data_t v;
    mach_msg_type_number_t n = HOST_VM_INFO64_REV1_COUNT;  // all we need; an older kernel complains about sizes it does not know
    if (host_statistics64(g_host, HOST_VM_INFO64, (host_info64_t)&v, &n) != KERN_SUCCESS) return 0;
    sampler_memory(&(pages_t){v.active_count, v.inactive_count, v.speculative_count, v.wire_count, v.compressor_page_count,
                              v.purgeable_count, v.external_page_count}, vm_kernel_page_size, s);
    static int mib[4];
    static size_t len = 4;
    size_t size = sizeof s->mem_pressure;
    if (!mib[0] && sysctlnametomib("kern.memorystatus_vm_pressure_level", mib, &len) != 0) return 1;
    sysctl(mib, (u_int)len, &s->mem_pressure, &size, NULL, 0);
    return 1;
}

static int read_swap(snapshot_t *s) {
    struct xsw_usage x;
    if (!read_sysctl("vm.swapusage", &x, sizeof x)) return 0;
    s->swap_used = x.xsu_used;
    return 1;
}

// ---- GPU -----------------------------------------------------------------------------
static io_service_t g_gpu;

static int read_gpu(snapshot_t *s) {
    static const ioreg_key_t keys[] = {IOREG_KEY("Device Utilization %"), IOREG_KEY("In use system memory")};
    int64_t v[2] = {-1, 0};
    if (ioreg_numbers(g_gpu, "PerformanceStatistics", keys, 2, v) < 1 || v[0] < 0) return 0;
    s->gpu = (float)MIN(v[0], 100) / 100;
    s->gpu_memory = (uint64_t)v[1];
    return 1;
}

// ---- Disk ----------------------------------------------------------------------------
static io_registry_entry_t g_disk;          // the driver that counts the startup disk's bytes
static _Atomic uint64_t g_purgeable;

static void find_disk(void) {
    struct statfs fs;
    if (statfs("/", &fs) != 0 || strncmp(fs.f_mntfromname, "/dev/", 5)) return;
    io_registry_entry_t e = IOServiceGetMatchingService(kIOMainPortDefault, IOBSDNameMatching(kIOMainPortDefault, 0, fs.f_mntfromname + 5)), up;
    while (e && !IOObjectConformsTo(e, "IOBlockStorageDriver")) {
        if (IORegistryEntryGetParentEntry(e, kIOServicePlane, &up) != KERN_SUCCESS) up = 0;
        IOObjectRelease(e);
        e = up;
    }
    g_disk = e;
}

static int read_disk(double now, snapshot_t *s) {
    static const ioreg_key_t keys[] = {IOREG_KEY("Bytes (Read)"), IOREG_KEY("Bytes (Write)")};
    static counter_t last;
    int64_t v[2];
    return ioreg_numbers(g_disk, "Statistics", keys, 2, v) == 2 && rate(&last, now, (uint64_t)v[0], (uint64_t)v[1], &s->disk_read, &s->disk_write);
}

static int read_disk_space(snapshot_t *s) {
    struct statfs fs;
    if (statfs("/", &fs) != 0) return 0;
    uint64_t purgeable = g_purgeable;
    s->disk_total = fs.f_blocks * fs.f_bsize;
    s->disk_free = fs.f_bavail * fs.f_bsize;
    s->disk_purgeable = s->disk_free + purgeable <= s->disk_total ? purgeable : 0;
    return 1;
}

static int estimate_purgeable(void) {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        CFURLRef root = CFURLCreateWithFileSystemPath(NULL, CFSTR("/"), kCFURLPOSIXPathStyle, true);
        g_purgeable = CSDiskSpaceGetRecoveryEstimate(root);
        CFRelease(root);
    });
    return 1;
}

// ---- Network -------------------------------------------------------------------------
static int g_network_changed = 1;

static void copy_string(CFTypeRef v, char *out, size_t cap) {
    if (!v || CFGetTypeID(v) != CFStringGetTypeID() || !CFStringGetCString(v, out, (CFIndex)cap, kCFStringEncodingUTF8)) out[0] = 0;
}

static CFDictionaryRef network_state(const char *before, const char *id, const char *after) {
    CFStringRef key = CFStringCreateWithFormat(NULL, NULL, CFSTR("%s%s%s"), before, id, after);
    CFPropertyListRef v = SCDynamicStoreCopyValue(NULL, key);
    CFRelease(key);
    if (!v || CFGetTypeID(v) == CFDictionaryGetTypeID()) return v;
    CFRelease(v);
    return NULL;
}

static unsigned find_interface(snapshot_t *s) {
    char service[64] = "";
    s->interface[0] = s->network[0] = s->address[0] = 0;
    CFDictionaryRef d = network_state("State:/Network/Global/", "", "IPv4");
    if (!d) d = network_state("State:/Network/Global/", "", "IPv6");
    if (!d) return 0;
    copy_string(CFDictionaryGetValue(d, CFSTR("PrimaryInterface")), s->interface, sizeof s->interface);
    copy_string(CFDictionaryGetValue(d, CFSTR("PrimaryService")), service, sizeof service);
    CFRelease(d);
    if ((d = network_state("Setup:/Network/Service/", service, "/Interface"))) {
        copy_string(CFDictionaryGetValue(d, CFSTR("UserDefinedName")), s->network, sizeof s->network);
        CFRelease(d);
    }
    if ((d = network_state("State:/Network/Interface/", s->interface, "/IPv4"))) {
        CFArrayRef list = CFDictionaryGetValue(d, CFSTR("Addresses"));
        if (list && CFGetTypeID(list) == CFArrayGetTypeID() && CFArrayGetCount(list)) copy_string(CFArrayGetValueAtIndex(list, 0), s->address, sizeof s->address);
        CFRelease(d);
    }
    return if_nametoindex(s->interface);
}

static int read_network(double now, snapshot_t *s) {
    static unsigned interface;
    static counter_t last;
    if (g_network_changed) {
        g_network_changed = 0;
        interface = find_interface(s);
        last.t = 0;
    }
    int mib[] = {CTL_NET, PF_LINK, NETLINK_GENERIC, IFMIB_IFDATA, (int)interface, IFDATA_GENERAL};
    struct ifmibdata d;
    size_t size = sizeof d;
    s->online = interface && sysctl(mib, 6, &d, &size, NULL, 0) == 0;
    s->net_in = s->net_out = 0;
    if (!s->online) return 1;  // no connection, no traffic
    return rate(&last, now, d.ifmd_data.ifi_ibytes, d.ifmd_data.ifi_obytes, &s->net_in, &s->net_out);
}

// ---- Entry points --------------------------------------------------------------------
static int announced(const char *name, int *token) {
    int news = 0;
    if (!*token && notify_register_check(name, token) != NOTIFY_STATUS_OK) *token = -1;
    return *token > 0 && notify_check(*token, &news) == NOTIFY_STATUS_OK && news;  // the first time counts as news
}

unsigned sampler_news(void) {
    static int power, network;
    g_network_changed |= announced("com.apple.system.config.network_change", &network);
    return announced("com.apple.system.powersources", &power) ? SOURCE(SRC_BATTERY) : 0;
}

void sampler_init(snapshot_t *s) {
    memset(s, 0, sizeof *s);
    s->mem_pressure = 1;
    s->battery_minutes = -1;
    g_host = mach_host_self();
    find_clusters(s);
    find_disk();
    g_gpu = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOAccelerator"));
    s->has_gpu = g_gpu != 0;
    read_sysctl("hw.memsize", &s->mem_total, sizeof s->mem_total);
    struct timeval boot = {0};
    read_sysctl("kern.boottime", &boot, sizeof boot);
    s->boot_time = boot.tv_sec;
}

unsigned sampler_collect(unsigned sources, double now, snapshot_t *s) {
    unsigned done = 0;
#define READ(source, call) if (sources & SOURCE(source) && (call)) done |= SOURCE(source)
    READ(SRC_CPU, read_cpu(now, s));
    READ(SRC_CORES, read_cores(now, s));
    READ(SRC_GPU, read_gpu(s));
    READ(SRC_MEMORY, read_memory(s));
    READ(SRC_SWAP, read_swap(s));
    READ(SRC_NETWORK, read_network(now, s));
    READ(SRC_DISK, read_disk(now, s));
    READ(SRC_DISK_SPACE, read_disk_space(s));
    READ(SRC_PURGEABLE, estimate_purgeable());
    READ(SRC_WATTS, power_watts(s));
    READ(SRC_CPU_TEMP, power_cpu_temp(s));
    READ(SRC_GPU_TEMP, power_gpu_temp(s));
    READ(SRC_FANS, power_fans(s));
    READ(SRC_BATTERY, power_battery(s));
    READ(SRC_POWER_DETAIL, power_detail(s));
#undef READ
    return done;
}
