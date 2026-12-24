// Who uses the GPU, by the books of a driver made up here.
#include "gpuclients.h"

#include "ioreg.h"
#include "test.h"

#include <CoreFoundation/CoreFoundation.h>

#define GPU 1
#define ENTRIES 7
static struct { pid_t pid; int64_t used; int gone, reads, silent; } g_entry[ENTRIES] = {[2] = {10}, [3] = {10}, [4] = {20}, [5] = {0}, [6] = {.pid = 30, .gone = 1}};
static int g_appears;  // entry 6 does at this listing from here on, 0: not
static int g_next, g_held;  // g_held: entries and iterators we were given and have not released

io_service_t IOServiceGetMatchingService(mach_port_t p, CFDictionaryRef d) { (void)p, (void)d; g_held++; return GPU; }
CFMutableDictionaryRef IOServiceMatching(const char *name) { CHECK_STR(name, "IOAccelerator"); return NULL; }
kern_return_t IORegistryEntryGetChildIterator(io_registry_entry_t e, const io_name_t plane, io_iterator_t *it) {
    CHECK(e == GPU && !strcmp(plane, kIOServicePlane));
    if (g_appears && !--g_appears) g_entry[6].gone = 0;
    g_next = GPU + 1;
    g_held++;
    *it = 99;
    return KERN_SUCCESS;
}
io_object_t IOIteratorNext(io_iterator_t it) {
    (void)it;
    while (g_next < ENTRIES && g_entry[g_next].gone) g_next++;
    if (g_next == ENTRIES) return 0;
    g_held++;
    return (io_object_t)g_next++;
}
boolean_t IOIteratorIsValid(io_iterator_t it) { (void)it; return 1; }
kern_return_t IOObjectRelease(io_object_t o) { (void)o; g_held--; return KERN_SUCCESS; }
CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef key, CFAllocatorRef a, IOOptionBits o) {
    char text[32];
    (void)key, (void)a, (void)o;
    if (!g_entry[e].pid) return NULL;  // the window server's own
    snprintf(text, sizeof text, "pid %d, Some App", g_entry[e].pid);
    return CFStringCreateWithCString(NULL, text, kCFStringEncodingUTF8);
}
int ioreg_sum(io_registry_entry_t e, const char *property, ioreg_key_t key, int64_t *sum) {
    CHECK(!strcmp(property, "AppUsage") && !strcmp(key.name, "accumulatedGPUTime"));
    g_entry[e].reads++;
    *sum = g_entry[e].silent ? 0 : g_entry[e].used;
    return g_entry[e].silent ? -1 : 1;
}

static double g_now = 1000;
static gpu_client_t g_out[ENTRIES];

static int look(float use, float a, float b, float c) {  // two seconds in which three clients used this much
    g_now += 2;
    g_entry[2].used += (int64_t)(a * 2e9f), g_entry[3].used += (int64_t)(b * 2e9f), g_entry[4].used += (int64_t)(c * 2e9f);
    return gpu_clients(g_now, use, g_out, ENTRIES);
}

static void time_used_becomes_a_share(void) {
    g_entry[2].used = 5000000000;
    CHECK(look(0.5f, 0, 0, 0) == 0);  // the first look only takes stock
    CHECK(look(0.5f, 0.25f, 0.125f, 0) == 2);
    CHECK(g_out[0].pid == 10 && g_out[1].pid == 10);  // two clients of one app
    CHECK_NEAR(g_out[0].share, 0.25, 1e-6);
    CHECK_NEAR(g_out[1].share, 0.125, 1e-6);
    CHECK(look(0.1f, 0.1f, 0, 0) == 1);
    CHECK(look(0, 0, 0, 0) == 0);
}

static void idle_ones_are_left_alone_until_work_is_unexplained(void) {
    for (int i = 0; i < 5; i++) look(0, 0, 0, 0);
    int before = g_entry[2].reads + g_entry[3].reads + g_entry[4].reads;
    for (int i = 0; i < 15; i++) look(0, 0, 0, 0);
    CHECK(g_entry[2].reads + g_entry[3].reads + g_entry[4].reads == before + 3);  // once each
    CHECK(look(0.5f, 0, 0, 0.5f) == 1 && g_out[0].pid == 20);  // nobody we know of: everybody is asked
}

static void work_that_never_gets_a_name_is_got_used_to(void) {
    for (int i = 0; i < 20; i++) look(0.7f, 0, 0.4f, 0);
    int before = g_entry[2].reads + g_entry[4].reads;
    for (int i = 0; i < 15; i++) look(0.7f, 0, 0.4f, 0);
    CHECK(g_entry[2].reads + g_entry[4].reads == before + 2);
    before = g_entry[2].reads + g_entry[4].reads;
    look(1, 0, 0.7f, 0);  // more, by somebody we know
    CHECK(g_entry[2].reads + g_entry[4].reads <= before + 1);  // it may be the turn of one
    look(0, 0, 0, 0);
}

static int shown(pid_t pid, int n) {
    for (int i = 0; i < n; i++)
        if (g_out[i].pid == pid) return 1;
    return 0;
}

static void a_new_app_is_found_soon(void) {
    for (int phase = 0; phase < 15; phase++) {  // whenever it starts
        g_entry[6].gone = 1;
        for (int i = 0; i < 15 + phase; i++) look(0, 0, 0, 0);
        g_entry[6].gone = 0, g_entry[6].used = 0;
        int looks = 0;
        do g_entry[6].used += 1000000000;
        while (looks++ < 40 && !shown(30, look(0.5f, 0, 0, 0)));
        CHECK(looks <= 2);
        CHECK(looks != 1 || g_out[0].share <= 0.5f);  // we cannot tell when it started
        g_entry[6].used += 1000000000;
        CHECK(look(0.5f, 0, 0, 0) == 1 && g_out[0].pid == 30 && g_out[0].share == 0.5f);
    }
    g_entry[6].gone = 1;
}

static void one_that_starts_while_we_look_has_used_nothing(void) {
    for (int phase = 0; phase < 15; phase++) {  // the regular listing and the one for unexplained work fall into one look now and then
        g_entry[6].gone = 1, g_entry[6].used = 0;
        for (int i = 0; i < 15 + phase; i++) look(0, 0, 0, 0);
        g_appears = 2;
        CHECK(!shown(30, look(0.3f, 0, 0, 0)));
        g_appears = 0;
        look(0, 0, 0, 0);
    }
    g_entry[6].gone = 1;
}

static void one_that_does_not_answer_is_not_new(void) {
    look(0.5f, 0.5f, 0, 0);
    CHECK(look(0.5f, 0.5f, 0, 0) == 1 && g_out[0].pid == 10);
    g_entry[2].silent = 1;
    CHECK(look(0.5f, 0.5f, 0, 0) == 0);
    g_entry[2].silent = 0;
    int looks = 0;
    while (looks++ < 20 && !look(0.5f, 0.5f, 0, 0)) {}
    CHECK(looks <= 16);  // its turn, at the latest
    CHECK_NEAR(g_out[0].share, 0.5, 1e-6);  // of all the time since the last answer
    g_entry[6].gone = 0, g_entry[6].silent = 1, g_entry[6].used = 0;  // it has nothing to tell before its first use
    for (int i = 0; i < 40; i++) look(0, 0, 0, 0);
    g_entry[6].silent = 0, g_entry[6].used = 1000000000;
    CHECK(shown(30, look(0.5f, 0, 0, 0)));
    CHECK(g_out[0].share > 0.03f);  // one second of at most thirty
    g_entry[6].gone = 1;
}

static void nothing_piles_up(void) {
    look(0, 0, 0, 0);
    int held = g_held;
    for (int i = 0; i < 45; i++) g_entry[4].gone = i / 20 % 2, look(0, 0, 0, 0);
    g_entry[4].gone = 0;
    CHECK(g_held <= held);
}

static void closing_lets_go_of_everything(void) {
    gpu_clients_close();
    CHECK(g_held == 0);
    gpu_clients_close();
    CHECK(g_held == 0);
    CHECK(look(1, 0, 0.5f, 0) == 0);  // takes stock again
    CHECK(look(1, 0, 0.5f, 0) == 1 && g_out[0].share == 0.5f);
    gpu_clients_close();
}

int main(void) {
    RUN(time_used_becomes_a_share);
    RUN(idle_ones_are_left_alone_until_work_is_unexplained);
    RUN(work_that_never_gets_a_name_is_got_used_to);
    RUN(a_new_app_is_found_soon);
    RUN(one_that_starts_while_we_look_has_used_nothing);
    RUN(one_that_does_not_answer_is_not_new);
    RUN(nothing_piles_up);
    RUN(closing_lets_go_of_everything);
    return report();
}
