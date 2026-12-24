// The sensors of other Macs: a made-up system controller stands in for this one's.
#include "test.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <sys/sysctl.h>

static kern_return_t fake_call(io_connect_t c, uint32_t selector, const void *in, size_t in_size, void *out, size_t *out_size);
static int fake_sysctl(const char *name, void *out, size_t *size, void *new, size_t new_size);
static kern_return_t fake_open(io_service_t service, unsigned task, uint32_t type, io_connect_t *connection) { return *connection = 1, KERN_SUCCESS; }
#define IOServiceOpen fake_open
#define IOConnectCallStructMethod fake_call
#define sysctlbyname fake_sysctl
#include "power.c"
#undef sysctlbyname

static const char *g_brand;
static struct { char key[5]; float value; } g_sensor[16];
static int g_sensors, g_calls;

static void set(const char *key, float value) {
    int i = 0;
    while (i < g_sensors && strcmp(g_sensor[i].key, key)) i++;
    if (i == g_sensors) strlcpy(g_sensor[g_sensors++].key, key, 5);
    g_sensor[i].value = value;
}

static kern_return_t fake_call(io_connect_t c, uint32_t selector, const void *in, size_t in_size, void *out, size_t *out_size) {
    const smc_t *ask = in;
    smc_t *answer = out;
    CHECK(selector == 2 && in_size == 80 && (ask->command == 5 || ask->command == 9));  // read, and what kind of value
    g_calls++;
    for (int i = 0; i < g_sensors; i++) {
        const char *k = g_sensor[i].key;
        if (ask->key != ((uint32_t)k[0] << 24 | (uint32_t)k[1] << 16 | (uint32_t)k[2] << 8 | (uint32_t)k[3])) continue;
        answer->info.type = SMC_FLOAT;
        memcpy(answer->bytes, &g_sensor[i].value, sizeof(float));
        return KERN_SUCCESS;
    }
    answer->result = 0x84;  // no such key
    return KERN_SUCCESS;
}

static int fake_sysctl(const char *name, void *out, size_t *size, void *new, size_t new_size) {
    strlcpy(out, g_brand, *size);
    return 0;
}

static void a_sensor_that_wakes_up_joins(void) {
    probe_t p = {0};
    g_brand = "Apple M3 Pro", g_sensors = 0;
    set("Te05", 40), set("Tf0A", 0), set("Tf44", 0), set("Tf4B", 0);
    CHECK_NEAR(temperature(&p, kCpuKeys, 4), 40, 0.01);
    set("Tf0A", 80), set("Tf44", 80), set("Tf4B", 80);
    CHECK_NEAR(temperature(&p, kCpuKeys, 4), 70, 0.01);
    set("Tf44", 0), set("Te05", 0);  // asleep again: the others go on
    CHECK_NEAR(temperature(&p, kCpuKeys, 4), 80, 0.01);
    CHECK(p.n == 4);

    p = (probe_t){0};
    g_brand = "Apple M1", g_sensors = 0;
    set("Tg05", 0), set("Tg0L", 50);  // the first of two sleeps, not the last
    CHECK_NEAR(temperature(&p, kGpuKeys, 2), 50, 0.01);
    set("Tg05", 70);
    CHECK_NEAR(temperature(&p, kGpuKeys, 2), 60, 0.01);
}

static void a_long_sleep_is_not_the_end(void) {
    probe_t p = {0};
    g_brand = "Apple M1", g_sensors = 0;
    set("Tg05", 0), set("Tg0L", 0);
    for (int i = 0; i < 100; i++) CHECK(temperature(&p, kGpuKeys, 2) == 0);
    g_calls = 0;
    for (int i = 0; i < 2 * TRY_AGAIN; i++) temperature(&p, kGpuKeys, 2);
    CHECK(g_calls < 20);  // asking all the time would be a waste
    set("Tg05", 50), set("Tg0L", 60);
    float v = 0;
    for (int i = 0; i < TRY_AGAIN; i++) v = temperature(&p, kGpuKeys, 2);
    CHECK_NEAR(v, 55, 0.01);
}

static void a_sensor_the_chip_lacks_is_not_searched_again(void) {
    probe_t p = {0};
    g_brand = "Apple M1 Pro", g_sensors = 0;
    set("Tg0D", 50);  // nothing in the other half of the list
    CHECK_NEAR(temperature(&p, kGpuKeys, 2), 50, 0.01);
    g_calls = 0;
    for (int i = 0; i < 2 * TRY_AGAIN; i++) temperature(&p, kGpuKeys, 2);
    CHECK(g_calls == 2 * TRY_AGAIN);  // the one reading each time
}

static void an_unknown_chip_keeps_what_fits(void) {
    static const char *const brand[] = {"Apple A18 Pro", "Apple M7", "Apple M10 Max"};
    for (int i = 0; i < 3; i++) {
        probe_t p = {0};
        g_brand = brand[i], g_sensors = 0;
        set("Tg1c", 45);  // in one of the lists, and nothing in the older ones
        CHECK_NEAR(temperature(&p, kGpuKeys, 2), 45, 0.01);
    }
}

static void one_zero_does_not_change_the_meaning_of_watts(void) {
    snapshot_t s = {0};
    g_sensors = 0;
    set("PSTR", 12), set("PDTR", 20), set("PD0R", 0);
    CHECK(power_watts(&s) && s.watts == 12);
    set("PSTR", 0);
    CHECK(power_watts(&s) && s.watts == 20);  // a desktop where the first one says nothing
    set("PSTR", 13);
    CHECK(power_watts(&s) && s.watts == 13);
    set("PSTR", 0);
    s.has_battery = 1;
    CHECK(!power_watts(&s) && s.watts == 0);  // the other one would include charging
}

static void without_a_sensor_there_is_no_temperature(void) {
    snapshot_t s = {.cpu_temp = 50, .gpu_temp = 50};
    g_brand = "Apple M1", g_sensors = 0;
    CHECK(!power_cpu_temp(&s) && s.cpu_temp == 0 && !power_gpu_temp(&s) && s.gpu_temp == 0);
    set("Tp01", 61), set("Tg05", 47);
    CHECK(power_cpu_temp(&s) && s.cpu_temp == 61 && power_gpu_temp(&s) && s.gpu_temp == 47);
}

static void every_fan_with_its_limit(void) {
    snapshot_t s = {0};
    g_sensors = 0;
    set("F0Ac", 0), set("F0Mx", 5777), set("F1Ac", 2400), set("F1Mx", 6200);
    CHECK(power_fans(&s));  // one that stands still is there, too
    CHECK(s.fans == 2 && s.fan_rpm[0] == 0 && s.fan_max[0] == 5777 && s.fan_rpm[1] == 2400 && s.fan_max[1] == 6200);
    set("F0Ac", 1350);
    power_fans(&s);
    CHECK(s.fan_rpm[0] == 1350);
}

static void long_names_are_cut(void) {
    snapshot_t s = {0};
    add_accessory(&s, CFSTR("Magic Keyboard with Touch ID and Numeric Keypad"), 0.5f);
    CHECK(s.accessories == 1);
    CHECK_STR(s.accessory[0].name, "Magic Keyboard with Touch ID and Numeri");
    add_accessory(&s, NULL, 0.5f);
    CHECK(s.accessories == 1);
}

int main(void) {
    g_smc = 1;  // even where there is none, as in a virtual machine
    RUN(a_sensor_that_wakes_up_joins);
    RUN(a_long_sleep_is_not_the_end);
    RUN(a_sensor_the_chip_lacks_is_not_searched_again);
    RUN(an_unknown_chip_keeps_what_fits);
    RUN(one_zero_does_not_change_the_meaning_of_watts);
    RUN(without_a_sensor_there_is_no_temperature);
    RUN(every_fan_with_its_limit);
    RUN(long_names_are_cut);
    return report();
}
