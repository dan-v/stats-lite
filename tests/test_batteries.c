// Batteries made up here: the functions below stand in for IOKit and ioreg.c.
#include "power.h"

#include "ioreg.h"
#include "test.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/ps/IOPSKeys.h>
#include <IOKit/ps/IOPowerSources.h>

enum { BATTERY = 1, HID, KEYBOARD, TRACKPAD, CABLE };  // registry entries

static const char *g_wanted;
static int g_next;                         // of the HID devices
static int g_design, g_nominal, g_older;   // battery capacities; g_older: where macOS had the second one before
static CFMutableArrayRef g_sources;

CFMutableDictionaryRef IOServiceMatching(const char *name) { g_wanted = name; return NULL; }
io_service_t IOServiceGetMatchingService(mach_port_t p, CFDictionaryRef d) {
    (void)p, (void)d;
    CHECK_STR(g_wanted, "AppleSmartBattery");
    return g_design ? BATTERY : 0;
}
kern_return_t IOServiceGetMatchingServices(mach_port_t p, CFDictionaryRef d, io_iterator_t *it) {
    (void)p, (void)d;
    CHECK_STR(g_wanted, "AppleDeviceManagementHIDEventService");
    g_next = KEYBOARD;
    *it = HID;
    return KERN_SUCCESS;
}
io_object_t IOIteratorNext(io_iterator_t it) { (void)it; return g_next <= CABLE ? (io_object_t)g_next++ : 0; }
kern_return_t IOObjectRelease(io_object_t o) { (void)o; return KERN_SUCCESS; }

static CFNumberRef number(int n) { return CFNumberCreate(NULL, kCFNumberIntType, &n); }
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef key, CFAllocatorRef a, IOOptionBits o) {
    (void)a, (void)o;
    if (CFEqual(key, CFSTR("BatteryPercent"))) return e == CABLE ? NULL : number(e == KEYBOARD ? 70 : 35);
    if (CFEqual(key, CFSTR("Product"))) return CFRetain(e == KEYBOARD ? CFSTR("Magic Keyboard") : CFSTR("Trackpad"));
    if (CFEqual(key, CFSTR("CycleCount"))) return number(123);
    return CFEqual(key, CFSTR("NominalChargeCapacity")) && g_older ? number(g_older) : NULL;
}
int ioreg_numbers(io_registry_entry_t e, const char *property, const ioreg_key_t *keys, int n, int64_t *out) {
    CHECK(e == BATTERY && n == 2 && !strcmp(property, "BatteryData") && !strcmp(keys[0].name, "DesignCapacity"));
    out[0] = g_design;
    if (g_nominal) out[1] = g_nominal;
    return 1 + (g_nominal > 0);
}
void ioreg_text(CFTypeRef string, char *out, size_t cap) { CHECK(CFStringGetCString(string, out, (CFIndex)cap, kCFStringEncodingUTF8)); }

CFTypeRef IOPSCopyPowerSourcesInfo(void) { return CFRetain(g_sources); }
CFArrayRef IOPSCopyPowerSourcesList(CFTypeRef info) { return CFRetain(info); }
CFDictionaryRef IOPSGetPowerSourceDescription(CFTypeRef info, CFTypeRef source) { (void)info; return source; }

static CFMutableDictionaryRef add_source(CFStringRef type, CFStringRef name, int now) {
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFNumberRef charge = number(now);
    CFDictionarySetValue(d, CFSTR(kIOPSTypeKey), type);
    CFDictionarySetValue(d, CFSTR(kIOPSNameKey), name);
    CFDictionarySetValue(d, CFSTR(kIOPSCurrentCapacityKey), charge);  // out of 100, unless it says otherwise
    CFRelease(charge);
    CFArrayAppendValue(g_sources, d);
    CFRelease(d);
    return d;  // the list holds it
}

static void set_number(CFMutableDictionaryRef d, CFStringRef key, int n) {
    CFNumberRef v = number(n);
    CFDictionarySetValue(d, key, v);
    CFRelease(v);
}

// ----------------------------------------------------------------------------------------
static void the_battery_and_its_time_left(void) {
    snapshot_t s = {.has_battery = 1};
    CFArrayRemoveAllValues(g_sources);
    add_source(CFSTR(kIOPSUPSType), CFSTR("UPS"), 50);
    CHECK(!power_battery(&s) && !s.has_battery);
    CFMutableDictionaryRef d = add_source(CFSTR(kIOPSInternalBatteryType), CFSTR("InternalBattery-0"), 40);
    set_number(d, CFSTR(kIOPSMaxCapacityKey), 80);
    set_number(d, CFSTR(kIOPSTimeToEmptyKey), 312);
    set_number(d, CFSTR(kIOPSTimeToFullChargeKey), 45);
    CFDictionarySetValue(d, CFSTR(kIOPSIsChargingKey), kCFBooleanFalse);
    CFDictionarySetValue(d, CFSTR(kIOPSPowerSourceStateKey), CFSTR(kIOPSBatteryPowerValue));
    CHECK(power_battery(&s) && s.has_battery && s.battery == 0.5f);
    CHECK(!s.charging && !s.plugged_in && s.battery_minutes == 312);
    CFDictionarySetValue(d, CFSTR(kIOPSPowerSourceStateKey), CFSTR(kIOPSACPowerValue));
    CHECK(power_battery(&s) && !s.charging && s.plugged_in && s.battery_minutes == -1);  // full, or held at 80%
    CFDictionarySetValue(d, CFSTR(kIOPSIsChargingKey), kCFBooleanTrue);
    CHECK(power_battery(&s) && s.charging && s.plugged_in && s.battery_minutes == 45);
    set_number(d, CFSTR(kIOPSCurrentCapacityKey), 81);  // more than full: a reading gone wrong
    CHECK(!power_battery(&s));
}

static void accessories_are_listed_once(void) {
    snapshot_t s = {0};
    CFArrayRemoveAllValues(g_sources);
    add_source(CFSTR(kIOPSInternalBatteryType), CFSTR("InternalBattery-0"), 80);
    add_source(CFSTR(kIOPSUPSType), CFSTR("UPS"), 50);
    add_source(CFSTR("Accessory Source"), CFSTR("Magic Keyboard"), 71);
    add_source(CFSTR("Accessory Source"), CFSTR("Headphones"), 20);
    add_source(CFSTR("Accessory Source"), CFSTR("Mouse"), -1);  // it does not know
    for (int again = 0; again < 2; again++) {
        CHECK(power_detail(&s) && s.accessories == 3);
        CHECK_STR(s.accessory[0].name, "Magic Keyboard");
        CHECK_STR(s.accessory[1].name, "Headphones");
        CHECK_STR(s.accessory[2].name, "Trackpad");
        CHECK(s.accessory[0].level == 0.71f && s.accessory[1].level == 0.2f && s.accessory[2].level == 0.35f);
    }
    add_source(CFSTR("Accessory Source"), CFSTR("Pencil"), 1), add_source(CFSTR("Accessory Source"), CFSTR("Mouse"), 2);
    CHECK(power_detail(&s) && s.accessories == MAX_ACCESSORIES);
}

static void health_is_what_is_left_of_the_design(void) {
    snapshot_t s = {0};
    power_detail(&s);
    CHECK(s.battery_health == 0 && !s.battery_cycles);  // no battery
    g_design = 6000, g_nominal = 5400;
    power_detail(&s);
    CHECK_NEAR(s.battery_health, 0.9, 1e-6);
    CHECK(s.battery_cycles == 123);
    g_nominal = 6100;  // a new one
    power_detail(&s);
    CHECK(s.battery_health == 1);
    g_nominal = 0, g_older = 3000;
    power_detail(&s);
    CHECK_NEAR(s.battery_health, 0.5, 1e-6);
}

int main(void) {
    g_sources = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    RUN(the_battery_and_its_time_left);
    RUN(accessories_are_listed_once);
    RUN(health_is_what_is_left_of_the_design);
    CFRelease(g_sources);
    return report();
}
