// Who uses the network, as told by a framework made up here. Its real counterpart is private
// and opened by name, so the functions that do that are replaced as well.
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
static void *made_up_open(const char *path, int mode);
static void *made_up_symbol(void *library, const char *name);
#define dlopen made_up_open
#define dlsym made_up_symbol
#define report report_flows  // test.h has one, too
#include "netclients.c"
#undef report

#include "test.h"

#include <Block.h>

// ---- The framework ---------------------------------------------------------------------
struct __NStatSource {
    int pid;
    double in, out;
    info_block_t on_description, on_counts;
    dispatch_block_t on_removed;
};
static struct __NStatSource g_source[4];
static int g_sources, g_udp;
static dispatch_queue_t g_theirs;  // the queue we gave them: they call back on no other
static void (^g_on_source)(source_t);

static void tell(info_block_t block, CFStringRef key_a, double a, CFStringRef key_b, double b) {
    CFNumberRef x = CFNumberCreate(NULL, kCFNumberDoubleType, &a), y = CFNumberCreate(NULL, kCFNumberDoubleType, &b);
    CFDictionaryRef d = CFDictionaryCreate(NULL, (const void *[]){key_a, key_b}, (const void *[]){x, y}, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    block(d);
    CFRelease(d), CFRelease(y), CFRelease(x);
}

static manager_t create(CFAllocatorRef a, dispatch_queue_t queue, void (^on_source)(source_t)) {
    (void)a;
    g_theirs = queue;
    g_on_source = Block_copy(on_source);
    return (manager_t)(uintptr_t)CFStringCreateWithCString(NULL, "manager", kCFStringEncodingUTF8);
}
static void add_tcp(manager_t m) { (void)m; for (int i = 0; i < g_sources; i++) { source_t s = &g_source[i]; dispatch_async(g_theirs, ^{ g_on_source(s); }); } }
static void add_udp(manager_t m) { (void)m; g_udp = 1; }
static void on_description(source_t s, info_block_t b) { s->on_description = Block_copy(b); }
static void on_counts(source_t s, info_block_t b) { s->on_counts = Block_copy(b); }
static void on_removed(source_t s, dispatch_block_t b) { s->on_removed = Block_copy(b); }
static void describe(source_t s) { tell(s->on_description, CFSTR("processID"), s->pid, CFSTR("other"), 1); }
static void query(manager_t m, dispatch_block_t done) {
    (void)m;
    dispatch_async(g_theirs, ^{
        for (int i = 0; i < g_sources; i++)
            if (g_source[i].on_counts) tell(g_source[i].on_counts, CFSTR("rxBytes"), g_source[i].in, CFSTR("txBytes"), g_source[i].out);
        done();
    });
}
static void forget(source_t s) {
    if (!s->on_counts) return;
    Block_release(s->on_description), Block_release(s->on_counts), Block_release(s->on_removed);
    s->on_description = s->on_counts = NULL, s->on_removed = NULL;
}
static void destroy(manager_t m) {
    (void)m;
    for (int i = 0; i < g_sources; i++) forget(&g_source[i]);
    Block_release(g_on_source);
    g_on_source = NULL;
}

static void *made_up_open(const char *path, int mode) { (void)mode; CHECK(strstr(path, "NetworkStatistics") != NULL); return &NS; }
static void *made_up_symbol(void *library, const char *name) {
    static const struct { const char *name; void *function; } all[] = {
        {"NStatManagerCreate", create}, {"NStatManagerDestroy", destroy}, {"NStatManagerAddAllTCP", add_tcp}, {"NStatManagerAddAllUDP", add_udp},
        {"NStatSourceSetDescriptionBlock", on_description}, {"NStatSourceSetCountsBlock", on_counts}, {"NStatSourceSetRemovedBlock", on_removed},
        {"NStatSourceQueryDescription", describe}, {"NStatManagerQueryAllSources", query},
    };
    (void)library;
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        if (!strcmp(all[i].name, name)) return all[i].function;
    return NULL;
}

static void connect_source(int pid, double in, double out) {  // while we are listening
    source_t s = &g_source[g_sources++];
    *s = (struct __NStatSource){.pid = pid, .in = in, .out = out};
    dispatch_sync(g_theirs, ^{ g_on_source(s); });
}

static void disconnect_source(int i) {
    source_t s = &g_source[i];
    dispatch_sync(g_theirs, ^{ s->on_removed(); });
}

// ----------------------------------------------------------------------------------------
static net_client_t g_out[4];

static void only_new_traffic_counts(void) {
    g_source[0] = (struct __NStatSource){.pid = 10, .in = 5e9, .out = 1e9};
    g_sources = 1;
    CHECK(net_clients(100, g_out, 4) == 0 && g_udp);  // what was there before says nothing
    CHECK(net_clients(102, g_out, 4) == 0);
    g_source[0].in += 4000, g_source[0].out += 500;
    CHECK(net_clients(104, g_out, 4) == 1);
    CHECK(g_out[0].pid == 10 && g_out[0].in == 2000 && g_out[0].out == 250);
    CHECK(net_clients(106, g_out, 4) == 0);
}

static void a_new_connection_counts_from_its_first_byte(void) {
    connect_source(10, 3000, 0);
    connect_source(20, 0, 800);
    g_source[0].in += 1000;
    CHECK(net_clients(108, g_out, 4) == 2);
    for (int i = 0; i < 2; i++) {
        if (g_out[i].pid == 10) CHECK(g_out[i].in == 2000 && g_out[i].out == 0);  // both of its connections
        else CHECK(g_out[i].pid == 20 && g_out[i].in == 0 && g_out[i].out == 400);
    }
}

static void a_closed_connection_is_reported_once_more(void) {
    g_source[2].out += 200;
    dispatch_sync(g_theirs, ^{ tell(g_source[2].on_counts, CFSTR("rxBytes"), 0, CFSTR("txBytes"), g_source[2].out); });
    disconnect_source(2);
    forget(&g_source[2]);
    CHECK(net_clients(110, g_out, 4) == 1 && g_out[0].pid == 20 && g_out[0].out == 100);
    CHECK(net_clients(112, g_out, 4) == 0);
}

static void no_more_than_there_is_room_for(void) {
    g_source[0].in += 10;
    connect_source(30, 50, 0);
    CHECK(net_clients(114, g_out, 1) == 1);
    CHECK(net_clients(116, g_out, 4) == 0);  // reported or not, that is over
}

static void closing_starts_over(void) {
    net_clients_close();
    CHECK(!g_on_source);
    net_clients_close();
    CHECK(net_clients(200, g_out, 4) == 0);
    g_source[0].in += 100;
    CHECK(net_clients(201, g_out, 4) == 1 && g_out[0].in == 100);
    net_clients_close();
}

int main(void) {
    RUN(only_new_traffic_counts);
    RUN(a_new_connection_counts_from_its_first_byte);
    RUN(a_closed_connection_is_reported_once_more);
    RUN(no_more_than_there_is_room_for);
    RUN(closing_starts_over);
    return report();
}
