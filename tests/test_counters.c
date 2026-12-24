// The sampler on a Mac made up here: the functions below stand in for the kernel, ioreg.c and
// power.c. test_sampler reads the real ones.
#include "sampler.h"

#include "ioreg.h"
#include "power.h"
#include "test.h"

#include <CoreServices/CoreServices.h>
#include <SystemConfiguration/SystemConfiguration.h>
#include <net/if.h>
#include <net/if_mib.h>
#include <notify.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <sys/sysctl.h>
#include <unistd.h>

enum { CPUS = 1, GPU, VOLUME, PARTITION, DRIVER, CORE };  // registry entries; CORE and up: the cores
#define CORES 6

static double g_now = 1000;
static snapshot_t g_s;
static unsigned read_after(double seconds, unsigned sources) { return sampler_collect(sources, g_now += seconds, &g_s); }

// ---- What never changes ----------------------------------------------------------------
int sysctlbyname(const char *name, void *out, size_t *size, void *unused, size_t none) {
    (void)unused, (void)none;
    if (!strcmp(name, "hw.logicalcpu")) *(int *)out = CORES;
    else if (!strcmp(name, "hw.memsize")) *(uint64_t *)out = 16ull << 30;
    else if (!strcmp(name, "hw.perflevel0.name")) strlcpy(out, "Super", *size);
    else if (!strcmp(name, "hw.perflevel1.name")) strlcpy(out, "Performance", *size);
    else if (!strcmp(name, "vm.swapusage")) ((struct xsw_usage *)out)->xsu_used = 5000;
    else return -1;  // the third kind has no name on this Mac
    return 0;
}

static int g_core;
io_registry_entry_t IORegistryEntryFromPath(mach_port_t p, const io_string_t path) { (void)p; return strcmp(path, "IODeviceTree:/cpus") ? 0 : CPUS; }
kern_return_t IORegistryEntryGetChildIterator(io_registry_entry_t e, const io_name_t plane, io_iterator_t *it) {
    CHECK(e == CPUS && !strcmp(plane, kIODeviceTreePlane));
    g_core = CORE;
    *it = 99;
    return KERN_SUCCESS;
}
io_object_t IOIteratorNext(io_iterator_t it) { (void)it; return g_core < CORE + CORES ? (io_object_t)g_core++ : 0; }
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef key, CFAllocatorRef a, IOOptionBits o) {
    (void)a, (void)o;
    int id = CORES - 1 - (int)(e - CORE);  // not in their order
    return CFEqual(key, CFSTR("cluster-type")) ? (CFTypeRef)CFDataCreate(NULL, (const UInt8 *)&"EEMMMP"[id], 1) : CFNumberCreate(NULL, kCFNumberIntType, &id);
}

// The startup volume is on a partition, and only the driver above that counts.
CFMutableDictionaryRef IOServiceMatching(const char *name) { CHECK_STR(name, "IOAccelerator"); return NULL; }
CFMutableDictionaryRef IOBSDNameMatching(mach_port_t p, uint32_t o, const char *name) { (void)p, (void)o; CHECK_STR(name, "disk3s1"); return (CFMutableDictionaryRef)(uintptr_t)kCFBooleanTrue; }
io_service_t IOServiceGetMatchingService(mach_port_t p, CFDictionaryRef d) { (void)p; return d ? VOLUME : GPU; }
boolean_t IOObjectConformsTo(io_object_t e, const io_name_t name) { return e == DRIVER && !strcmp(name, "IOBlockStorageDriver"); }
kern_return_t IORegistryEntryGetParentEntry(io_registry_entry_t e, const io_name_t plane, io_registry_entry_t *up) { (void)plane; *up = e + 1; return KERN_SUCCESS; }
kern_return_t IOObjectRelease(io_object_t o) { (void)o; return KERN_SUCCESS; }

// ---- What does -------------------------------------------------------------------------
static uint32_t g_tick[CORES][CPU_STATE_MAX];  // the host's are those of core 0
static int64_t g_gpu[2] = {50, 7000}, g_disk[2] = {0, 70000};
static uint64_t g_net[2] = {0, 3000}, g_estimate;
static const char *g_interface = "en0", *g_protocol = "IPv4";  // of the primary interface
static int g_told[2], g_pressure = 1;  // news: of the power sources and the network

static void work(int core, uint32_t user, uint32_t nice, uint32_t system, uint32_t idle) {
    g_tick[core][CPU_STATE_USER] += user, g_tick[core][CPU_STATE_NICE] += nice, g_tick[core][CPU_STATE_SYSTEM] += system, g_tick[core][CPU_STATE_IDLE] += idle;
}

kern_return_t host_statistics(host_t h, host_flavor_t what, host_info_t out, mach_msg_type_number_t *n) {
    (void)h;
    CHECK(what == HOST_CPU_LOAD_INFO && *n == HOST_CPU_LOAD_INFO_COUNT);
    memcpy(out, g_tick[0], sizeof g_tick[0]);
    return KERN_SUCCESS;
}
kern_return_t host_processor_info(host_t h, processor_flavor_t what, natural_t *n, processor_info_array_t *out, mach_msg_type_number_t *size) {
    (void)h, (void)what;
    *n = CORES, *size = sizeof g_tick / sizeof(integer_t);
    *out = malloc(sizeof g_tick);
    memcpy(*out, g_tick, sizeof g_tick);
    return KERN_SUCCESS;
}
kern_return_t vm_deallocate(vm_map_t t, vm_address_t p, vm_size_t size) { (void)t; CHECK(size == sizeof g_tick); free((void *)p); return KERN_SUCCESS; }
kern_return_t host_statistics64(host_t h, host_flavor_t what, host_info64_t out, mach_msg_type_number_t *n) {
    (void)h, (void)n;
    CHECK(what == HOST_VM_INFO64);
    *(vm_statistics64_data_t *)out = (vm_statistics64_data_t){.active_count = 500, .inactive_count = 300, .speculative_count = 20, .wire_count = 100,
                                                              .compressor_page_count = 80, .purgeable_count = 40, .external_page_count = 260};
    return KERN_SUCCESS;
}

int ioreg_numbers(io_registry_entry_t e, const char *property, const ioreg_key_t *keys, int n, int64_t *out) {
    (void)keys;
    CHECK(n == 2 && !strcmp(property, e == GPU ? "PerformanceStatistics" : "Statistics") && (e == GPU || e == DRIVER));
    memcpy(out, e == GPU ? g_gpu : g_disk, sizeof g_gpu);
    return 2;
}
void ioreg_text(CFTypeRef string, char *out, size_t cap) { CHECK(CFStringGetCString(string, out, (CFIndex)cap, kCFStringEncodingUTF8)); }

int statfs(const char *path, struct statfs *out) {
    *out = (struct statfs){.f_bsize = 4096, .f_blocks = 1000, .f_bfree = 300, .f_bavail = 200};
    strcpy(out->f_mntfromname, "/dev/disk3s1");
    return strcmp(path, "/");
}
UInt64 CSDiskSpaceGetRecoveryEstimate(CFURLRef url) { (void)url; return (UInt64)g_estimate; }

CFPropertyListRef SCDynamicStoreCopyValue(SCDynamicStoreRef store, CFStringRef key) {
    static const struct { const char *key, *entry, *value; } known[] = {
        {"State:/Network/Global/", "PrimaryInterface", NULL}, {"State:/Network/Global/", "PrimaryService", "S1"},
        {"Setup:/Network/Service/S1/Interface", "UserDefinedName", "Wi-Fi"}, {"State:/Network/Interface/en0/IPv4", "Addresses", "192.168.1.20"},
    };
    char name[128];
    (void)store;
    CFStringGetCString(key, name, sizeof name, kCFStringEncodingUTF8);
    if (!g_interface) return NULL;
    char *protocol = strstr(name, "Global/");
    if (protocol && !strcmp(protocol + 7, g_protocol)) protocol[7] = 0;
    CFMutableDictionaryRef d = NULL;
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (strcmp(known[i].key, name)) continue;
        if (!d) d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        CFStringRef entry = CFStringCreateWithCString(NULL, known[i].entry, kCFStringEncodingUTF8), value = CFStringCreateWithCString(NULL, known[i].value ?: g_interface, kCFStringEncodingUTF8);
        CFArrayRef list = CFArrayCreate(NULL, (const void **)&value, 1, &kCFTypeArrayCallBacks);
        CFDictionarySetValue(d, entry, i == 3 ? (CFTypeRef)list : value);
        CFRelease(list), CFRelease(value), CFRelease(entry);
    }
    return d;
}
unsigned if_nametoindex(const char *name) { return !strcmp(name, "en0") ? 4 : !strcmp(name, "utun3") ? 9 : 0; }

int sysctlnametomib(const char *name, int *mib, size_t *n) { CHECK_STR(name, "kern.memorystatus_vm_pressure_level"); mib[0] = 1, mib[1] = 2, *n = 2; return 0; }
int sysctl(int *mib, u_int n, void *out, size_t *size, void *unused, size_t none) {
    (void)size, (void)unused, (void)none;
    if (n == 2) { *(int *)out = g_pressure; return 0; }
    CHECK(n == 6 && mib[0] == CTL_NET && mib[4] == (int)if_nametoindex(g_interface));
    struct ifmibdata *d = out;
    d->ifmd_data.ifi_ibytes = g_net[0], d->ifmd_data.ifi_obytes = g_net[1];
    return 0;
}

uint32_t notify_register_check(const char *name, int *token) { *token = 1 + (strstr(name, "network") != NULL); return NOTIFY_STATUS_OK; }
uint32_t notify_check(int token, int *news) { *news = g_told[token - 1]; g_told[token - 1] = 0; return NOTIFY_STATUS_OK; }

static unsigned g_asked;  // which of these were called
#define STAND_IN(function, source, answer) int function(snapshot_t *s) { (void)s; g_asked |= SOURCE(source); return answer; }
STAND_IN(power_watts, SRC_WATTS, 1)
STAND_IN(power_cpu_temp, SRC_CPU_TEMP, 1)
STAND_IN(power_gpu_temp, SRC_GPU_TEMP, 0)
STAND_IN(power_fans, SRC_FANS, 0)
STAND_IN(power_battery, SRC_BATTERY, 1)
int power_detail(double now, snapshot_t *s) { (void)now, (void)s; g_asked |= SOURCE(SRC_POWER_DETAIL); return 1; }
int power_news(void) { return 0; }

// ----------------------------------------------------------------------------------------
static void cores_are_grouped_by_kind(void) {
    static const uint8_t cluster[CORES] = {2, 2, 1, 1, 1, 0};  // the fastest kind first
    CHECK(g_s.cores == CORES && g_s.clusters == 3 && !memcmp(g_s.cluster, cluster, sizeof cluster));
    CHECK_STR(g_s.cluster_name[0], "Super");
    CHECK_STR(g_s.cluster_name[1], "Performance");
    CHECK_STR(g_s.cluster_name[2], "Cores");
    CHECK(g_s.mem_total == 16ull << 30 && g_s.has_gpu && g_s.battery_minutes == -1);
}

static void the_load_is_what_ran_since_the_last_look(void) {
    const unsigned both = SOURCE(SRC_CPU) | SOURCE(SRC_CORES);
    for (int i = 0; i < CORES; i++) work(i, UINT32_MAX - 100, 5000, 5000, 5000);  // the counters will wrap
    CHECK(!read_after(0, both));
    for (int i = 0; i < CORES; i++) work(i, 150, 50, 100, 100 + 300 * (uint32_t)i);
    CHECK(read_after(2, both) == both);
    CHECK_NEAR(g_s.cpu_user, 0.5, 1e-6);  // nice is somebody's work, too
    CHECK_NEAR(g_s.cpu_system, 0.25, 1e-6);
    CHECK_NEAR(g_s.cpu, 0.75, 1e-6);
    CHECK_NEAR(g_s.core[0], 0.75, 1e-6);
    CHECK_NEAR(g_s.core[1], 300 / 700.0, 1e-6);

    CHECK(!read_after(1, SOURCE(SRC_CPU)) && g_s.cpu == 0.75f);  // the kernel says the same as before
    work(0, 10, 0, 0, 90);
    CHECK(read_after(1, SOURCE(SRC_CPU)));
    CHECK_NEAR(g_s.cpu, 0.1, 1e-6);
    work(0, 90, 0, 0, 10);
    CHECK(!read_after(0.1, SOURCE(SRC_CPU)));  // too soon: left for the next one
    CHECK(read_after(0.4, SOURCE(SRC_CPU)));
    CHECK_NEAR(g_s.cpu, 0.9, 1e-6);
    work(0, 100, 0, 0, 0);
    CHECK(!read_after(3600, both) && g_s.cpu < 0.95f);  // the Mac slept
}

static void bytes_become_rates(void) {
    CHECK(!read_after(0, SOURCE(SRC_DISK)));
    g_disk[0] += 8000, g_disk[1] += 2000;
    CHECK(read_after(2, SOURCE(SRC_DISK)) && g_s.disk_read == 4000 && g_s.disk_write == 1000);
    g_disk[0] += 600;
    CHECK(!read_after(0.1, SOURCE(SRC_DISK)) && g_s.disk_read == 4000);
    CHECK(read_after(0.9, SOURCE(SRC_DISK)));
    CHECK_NEAR(g_s.disk_read, 600, 1e-6);
    g_disk[1] -= 1000;
    CHECK(!read_after(1, SOURCE(SRC_DISK)) && g_s.disk_write == 0);
    g_disk[0] = 50;  // counts from the start again
    CHECK(!read_after(1, SOURCE(SRC_DISK)) && g_s.disk_read == 0);
    g_disk[0] += 9000;
    CHECK(!read_after(3600, SOURCE(SRC_DISK)) && g_s.disk_read == 0);
}

static void the_network_that_carries_the_traffic(void) {
    CHECK(!read_after(0, SOURCE(SRC_NETWORK)) && g_s.online);
    CHECK_STR(g_s.interface, "en0");
    CHECK_STR(g_s.network, "Wi-Fi");
    CHECK_STR(g_s.address, "192.168.1.20");
    g_net[0] += 5000000000, g_net[1] += 1000;  // more than 32 bits
    CHECK(read_after(2, SOURCE(SRC_NETWORK)) && g_s.net_in == 2500000000 && g_s.net_out == 500);
    CHECK(!read_after(0.1, SOURCE(SRC_NETWORK)) && g_s.net_in == 2500000000);  // too soon: left for the next one

    g_interface = "utun3", g_net[0] = 9000000000;
    g_protocol = "IPv6";
    g_told[1] = 1;
    CHECK(!sampler_news());  // nothing to read at once
    CHECK(!read_after(2, SOURCE(SRC_NETWORK)) && g_s.net_in == 0);  // another one's counters
    CHECK_STR(g_s.interface, "utun3");
    CHECK_STR(g_s.address, "");
    g_net[0] += 200;
    CHECK(read_after(2, SOURCE(SRC_NETWORK)) && g_s.net_in == 100);

    g_interface = NULL, g_told[1] = 1;
    sampler_news();
    CHECK(read_after(2, SOURCE(SRC_NETWORK)) && !g_s.online && g_s.net_in == 0 && !g_s.interface[0]);
}

static void levels_are_read_as_they_are(void) {
    CHECK(read_after(1, SOURCE(SRC_GPU)) && g_s.gpu == 0.5f && g_s.gpu_memory == 7000);
    g_gpu[0] = 104;
    CHECK(read_after(1, SOURCE(SRC_GPU)) && g_s.gpu == 1);
    g_gpu[0] = 0;
    CHECK(read_after(1, SOURCE(SRC_GPU)) && g_s.gpu == 0);
    g_gpu[0] = -1;
    CHECK(!read_after(1, SOURCE(SRC_GPU)));
    g_pressure = 4;
    CHECK(read_after(1, SOURCE(SRC_MEMORY) | SOURCE(SRC_SWAP)) && g_s.mem_pressure == 4 && g_s.swap_used == 5000);
    CHECK(g_s.mem_used == 700 * vm_kernel_page_size && g_s.mem_cached == 300 * vm_kernel_page_size);
}

static void what_can_be_freed_arrives_later(void) {
    const unsigned space = SOURCE(SRC_DISK_SPACE);
    CHECK(read_after(1, space) && g_s.disk_total == 4096000 && g_s.disk_free == 819200 && !g_s.disk_purgeable && g_s.disk_unsure);
    g_estimate = 100000;
    CHECK(read_after(1, SOURCE(SRC_PURGEABLE)));
    unsigned news = 0;
    for (int i = 0; i < 5000 && !news; i++) usleep(1000), news = sampler_news() & space;  // however long it takes
    CHECK(news && read_after(1, news) && g_s.disk_purgeable == 100000 && !g_s.disk_unsure);
    CHECK(!(sampler_news() & space));
}

static void every_sensor_has_its_source(void) {
    for (int i = SRC_WATTS; i <= SRC_POWER_DETAIL; i++) {
        g_asked = 0;
        unsigned found = read_after(1, SOURCE(i));
        CHECK(g_asked == SOURCE(i));
        CHECK(found == (i == SRC_GPU_TEMP || i == SRC_FANS ? 0 : SOURCE(i)));
    }
}

static void only_news_of_the_battery_is_urgent(void) {
    sampler_news();
    CHECK(!sampler_news());
    g_told[0] = 1;
    CHECK(sampler_news() == SOURCE(SRC_BATTERY) && !sampler_news());
}

int main(void) {
    sampler_init(&g_s);
    RUN(cores_are_grouped_by_kind);
    RUN(the_load_is_what_ran_since_the_last_look);
    RUN(bytes_become_rates);
    RUN(the_network_that_carries_the_traffic);
    RUN(levels_are_read_as_they_are);
    RUN(what_can_be_freed_arrives_later);
    RUN(every_sensor_has_its_source);
    RUN(only_news_of_the_battery_is_urgent);
    return report();
}
