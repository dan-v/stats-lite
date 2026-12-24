#include "power.h"

#include "ioreg.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>

// ---- System controller ---------------------------------------------------------------
typedef struct { uint32_t size, type; uint8_t attributes; } smc_info_t;
typedef struct {
    uint32_t key;
    uint8_t version[6], limits[16];
    smc_info_t info;
    uint8_t result, status, command;
    uint32_t data;
    uint8_t bytes[32];
} smc_t;
_Static_assert(sizeof(smc_t) == 80, "the layout AppleSMC expects");
enum { SMC_READ = 5, SMC_INFO = 9, SMC_SELECTOR = 2 };
#define SMC_FLOAT 0x666c7420u  // "flt ", what every key we read holds on Apple silicon

typedef struct { uint32_t key; } sensor_t;  // 0: none

static io_connect_t g_smc;

static int smc_call(uint8_t command, uint32_t key, smc_t *out) {
    static int tried;
    if (!tried) {
        tried = 1;
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSMC"));
        if (s) {
            IOServiceOpen(s, mach_task_self(), 0, &g_smc);
            IOObjectRelease(s);
        }
    }
    if (!g_smc) return 0;
    smc_t in = {.key = key, .command = command, .info.size = sizeof(float)};
    size_t size = sizeof *out;
    return IOConnectCallStructMethod(g_smc, SMC_SELECTOR, &in, sizeof in, out, &size) == KERN_SUCCESS && !out->result;
}

static float smc_read(sensor_t s) {  // 0 when there is no value
    smc_t out = {0};
    float v = 0;
    if (s.key && smc_call(SMC_READ, s.key, &out)) memcpy(&v, out.bytes, sizeof v);
    return v;
}

static sensor_t smc_find(const char *name) {
    uint32_t key = (uint32_t)name[0] << 24 | (uint32_t)name[1] << 16 | (uint32_t)name[2] << 8 | (uint32_t)name[3];
    smc_t out = {0};
    return (sensor_t){smc_call(SMC_INFO, key, &out) && out.info.type == SMC_FLOAT ? key : 0};
}

// Temperature sensors by chip generation, M1 to M6, as collected by the Stats project.
static const char *const kCpuKeys[] = {
    "Tp01Tp05Tp09Tp0DTp0HTp0LTp0PTp0XTp0TTp0b",
    "Tp1hTp1tTp1pTp1lTp01Tp05Tp09Tp0DTp0XTp0bTp0fTp0j",
    "Te05Te0LTe0PTe0STf04Tf09Tf0ATf0BTf0DTf0ETf44Tf49Tf4ATf4BTf4DTf4E",
    "Te05Te0STe09Te0HTp01Tp05Tp09Tp0DTp0VTp0YTp0bTp0e",
    "Tp00Tp04Tp08Tp0aTp0CTp0dTp0gTp0GTp0jTp0KTp0mTp0OTp0pTp0RTp0uTp0UTp0XTp0y",
    "Te07Te08Te09Te0cTe0hTe0iTp05Tp07Tp09Tp0bTp0dTp0ETp0gTp0GTp0ITp0jTp0LTp0m",
};
static const char *const kGpuKeys[] = {
    "Tg05Tg0DTg0LTg0T",
    "Tg0fTg0j",
    "Tf14Tf18Tf19Tf1ATf24Tf28Tf29Tf2A",
    "Tg0dTg0eTg0jTg0kTg0KTg0L",
    "Tg0dTg0gTg0jTg0UTg0XTg1cTg1gTg1Y",
    "Tg07Tg09Tg0aTg0bTg0cTg0dTg1cTg1dTg1eTg1fTg1gTg1h",
};
#define GENERATIONS 6

#define PROBES 4
typedef struct { sensor_t s[PROBES]; int n, tried, asleep; } probe_t;  // asleep: there is another one, without a value yet

static int plausible(float celsius) { return celsius > 5 && celsius < 125; }

// Up to `want` sensors that work, spread evenly over the list. A handful is within a
// degree of the average of all of them, for a fraction of the round trips. What the probe
// has stays unless these are more.
static void pick(probe_t *p, const char *keys, int want) {
    int total = (int)strlen(keys) / 4, n = 0;
    sensor_t found[PROBES];
    for (int k = 0; k < want; k++) {
        int before = n, asleep = 0;
        for (int i = k * total / want; i < (k + 1) * total / want && n == before; i++) {
            sensor_t s = smc_find(keys + i * 4);
            if (s.key && plausible(smc_read(s))) found[n++] = s;
            else asleep |= s.key != 0;
        }
        p->asleep |= n == before && asleep;
    }
    if (n > p->n) memcpy(p->s, found, (size_t)n * sizeof *found), p->n = n;
}

#define TRIES 20  // in a row, and then every so often
#define TRY_AGAIN 32

static float temperature(probe_t *p, const char *const keys[], int want) {
    // A sleeping sensor reads 0. One that the chip does not have will not turn up later.
    if (p->n < want && (!p->n || p->asleep) && (p->tried++ < TRIES || p->tried % TRY_AGAIN == 0)) {
        p->asleep = 0;
        char brand[64] = "";
        size_t size = sizeof brand;
        sysctlbyname("machdep.cpu.brand_string", brand, &size, NULL, 0);
        const char *m = strstr(brand, "Apple M");
        int generation = m ? atoi(m + 7) - 1 : -1;  // an unknown chip: whatever list fits
        if (generation >= 0 && generation < GENERATIONS) pick(p, keys[generation], want);
        else for (int g = GENERATIONS - 1; g >= 0 && p->n < 2; g--) pick(p, keys[g], want);
    }
    float sum = 0;
    int n = 0;
    for (int i = 0; i < p->n; i++) {
        float v = smc_read(p->s[i]);
        if (plausible(v)) sum += v, n++;
    }
    return n ? sum / (float)n : 0;
}

int power_cpu_temp(snapshot_t *s) {
    static probe_t p;
    return (s->cpu_temp = temperature(&p, kCpuKeys, 4)) > 0;
}

int power_gpu_temp(snapshot_t *s) {
    static probe_t p;
    return (s->gpu_temp = temperature(&p, kGpuKeys, 2)) > 0;
}

int power_watts(snapshot_t *s) {
    // PSTR is the whole Mac. A Mac Studio with M5 Ultra is said to report 0 there, and in PDTR;
    // the last one includes charging, so it is not for laptops.
    static const char *const kTotal[] = {"PSTR", "PDTR", "PD0R"};
    static sensor_t total[3];
    static int looked;
    for (int i = 0; !looked && i < 3; i++) total[i] = smc_find(kTotal[i]);
    looked = 1;
    s->watts = 0;
    // From the first one every time: a single 0, on waking for example, must not switch to another for good.
    for (int i = 0; s->watts <= 0 && i < (s->has_battery ? 1 : 3); i++) s->watts = smc_read(total[i]);
    return s->watts > 0;
}

int power_fans(snapshot_t *s) {
    static sensor_t fan[MAX_FANS];
    static float most[MAX_FANS];
    static int n = -1;
    if (n < 0) {
        for (n = 0; n < MAX_FANS; n++) {
            fan[n] = smc_find((char[]){'F', (char)('0' + n), 'A', 'c', 0});
            if (!fan[n].key) break;
            most[n] = smc_read(smc_find((char[]){'F', (char)('0' + n), 'M', 'x', 0}));
        }
    }
    s->fans = n;
    for (int i = 0; i < n; i++) s->fan_rpm[i] = smc_read(fan[i]), s->fan_max[i] = most[i];
    return n > 0;
}

// ---- Batteries -----------------------------------------------------------------------
static int number(CFDictionaryRef d, CFStringRef key, int fallback) {
    CFTypeRef v = CFDictionaryGetValue(d, key);
    int n = fallback;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberIntType, &n);
    return n;
}

static int is(CFDictionaryRef d, CFStringRef key, CFStringRef value) {
    CFTypeRef v = CFDictionaryGetValue(d, key);
    return v && CFEqual(v, value);
}

static void each_source(snapshot_t *s, void (*visit)(snapshot_t *, CFDictionaryRef)) {
    CFTypeRef info = IOPSCopyPowerSourcesInfo();
    CFArrayRef list = info ? IOPSCopyPowerSourcesList(info) : NULL;
    for (CFIndex i = 0; list && i < CFArrayGetCount(list); i++) {
        CFDictionaryRef d = IOPSGetPowerSourceDescription(info, CFArrayGetValueAtIndex(list, i));
        if (d) visit(s, d);
    }
    if (list) CFRelease(list);
    if (info) CFRelease(info);
}

static float level(CFDictionaryRef d) {
    int now = number(d, CFSTR(kIOPSCurrentCapacityKey), -1), full = number(d, CFSTR(kIOPSMaxCapacityKey), 100);
    return now >= 0 && full > 0 && now <= full ? (float)now / (float)full : -1;
}

static void visit_internal(snapshot_t *s, CFDictionaryRef d) {
    if (!is(d, CFSTR(kIOPSTypeKey), CFSTR(kIOPSInternalBatteryType)) || level(d) < 0) return;
    CFTypeRef charging = CFDictionaryGetValue(d, CFSTR(kIOPSIsChargingKey));
    s->has_battery = 1;
    s->battery = level(d);
    s->charging = charging == kCFBooleanTrue;
    s->plugged_in = is(d, CFSTR(kIOPSPowerSourceStateKey), CFSTR(kIOPSACPowerValue));
    s->battery_minutes = s->charging ? number(d, CFSTR(kIOPSTimeToFullChargeKey), -1) : s->plugged_in ? -1 : number(d, CFSTR(kIOPSTimeToEmptyKey), -1);
}

int power_battery(snapshot_t *s) {
    s->has_battery = 0;
    each_source(s, visit_internal);
    return s->has_battery;
}

static void add_accessory(snapshot_t *s, CFTypeRef name, float charge) {
    char text[sizeof s->accessory[0].name];
    ioreg_text(name, text, sizeof text);
    if (!text[0] || charge < 0 || charge > 1 || s->accessories == MAX_ACCESSORIES) return;
    for (int i = 0; i < s->accessories; i++)
        if (!strcmp(s->accessory[i].name, text)) return;  // some devices are listed in both places
    strlcpy(s->accessory[s->accessories].name, text, sizeof s->accessory[0].name);
    s->accessory[s->accessories++].level = charge;
}

static void visit_accessory(snapshot_t *s, CFDictionaryRef d) {
    if (is(d, CFSTR(kIOPSTypeKey), CFSTR(kIOPSInternalBatteryType)) || is(d, CFSTR(kIOPSTypeKey), CFSTR(kIOPSUPSType))) return;
    add_accessory(s, CFDictionaryGetValue(d, CFSTR(kIOPSNameKey)), level(d));
}

static int registry_number(io_registry_entry_t entry, CFStringRef key) {  // 0: not there
    int n = 0;
    CFTypeRef v = IORegistryEntryCreateCFProperty(entry, key, NULL, 0);
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberIntType, &n);
    if (v) CFRelease(v);
    return n;
}

// The health in System Settings is macOS's own estimate, several percent from what the battery's
// counters say. Only system_profiler gives it to others. That costs as much as minutes of
// everything else, so it is asked in the background and the answer is good for a day.
#define DAY 86400
static _Atomic int g_health;        // in percent, 0: macOS does not say
static _Atomic unsigned g_answers;
static _Atomic int g_asking;        // one question at a time, should macOS never answer

static void ask_health(void) {
    g_asking = 1;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        static const char key[] = "sppower_battery_health_maximum_capacity</key>", value[] = "<string>";
        char text[65536];  // some 10 KB
        FILE *f = popen("/usr/sbin/system_profiler -nospawn -xml -detailLevel mini SPPowerDataType 2>/dev/null", "r");  // NOLINT(bugprone-command-processor): always this command
        text[f ? fread(text, 1, sizeof text - 1, f) : 0] = 0;
        if (f) pclose(f);
        const char *at = strstr(text, key);
        if (at) at += sizeof key - 1, at += strspn(at, " \t\r\n");
        int percent = at && !strncmp(at, value, sizeof value - 1) ? atoi(at + sizeof value - 1) : 0;
        if (percent > 0 && percent <= 100) g_health = percent;  // no answer today: yesterday's is still good
        g_asking = 0;
        g_answers++;
    });
}

int power_news(void) {
    static unsigned seen;
    unsigned answers = g_answers;  // read once, or one that arrives in between is lost
    int news = seen != answers;
    seen = answers;
    return news;
}

int power_detail(double now, snapshot_t *s) {
    static double asked;
    s->accessories = 0;
    each_source(s, visit_accessory);
    io_iterator_t it;  // Apple's own mice, keyboards and trackpads
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("AppleDeviceManagementHIDEventService"), &it) == KERN_SUCCESS) {
        for (io_object_t o; (o = IOIteratorNext(it)); IOObjectRelease(o)) {
            CFTypeRef percent = IORegistryEntryCreateCFProperty(o, CFSTR("BatteryPercent"), NULL, 0);
            if (!percent) continue;
            CFTypeRef name = IORegistryEntryCreateCFProperty(o, CFSTR("Product"), NULL, 0);
            int v = -1;
            if (CFGetTypeID(percent) == CFNumberGetTypeID()) CFNumberGetValue(percent, kCFNumberIntType, &v);
            add_accessory(s, name, (float)v / 100);
            CFRelease(percent);
            if (name) CFRelease(name);
        }
        IOObjectRelease(it);
    }

    io_service_t battery = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSmartBattery"));
    if (battery) {
        static const ioreg_key_t keys[] = {IOREG_KEY("DesignCapacity"), IOREG_KEY("NominalChargeCapacity")};
        int64_t capacity[2] = {0};
        ioreg_numbers(battery, "BatteryData", keys, 2, capacity);
        if (!capacity[1]) capacity[1] = registry_number(battery, CFSTR("NominalChargeCapacity"));  // where depends on the version of macOS
        if ((asked == 0 || now - asked > DAY) && !g_asking) asked = now, ask_health();
        // Until the answer is there, nothing: a number that jumps would be worse. But not for ever.
        s->battery_health = g_health ? (float)g_health / 100 : (g_answers || now - asked > 300) && capacity[0] > 0 ? fminf((float)capacity[1] / (float)capacity[0], 1) : 0;
        s->battery_cycles = registry_number(battery, CFSTR("CycleCount"));
        IOObjectRelease(battery);
    }
    return 1;
}
