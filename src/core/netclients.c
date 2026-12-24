#include "netclients.h"

#include <CoreFoundation/CoreFoundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <stdlib.h>
#include <sys/param.h>

typedef struct NStatManager *manager_t;
typedef struct NStatSource *source_t;
typedef void (^info_block_t)(CFDictionaryRef);

static struct {
    manager_t (*create)(CFAllocatorRef, dispatch_queue_t, void (^)(source_t));
    void (*destroy)(manager_t);
    void (*add_tcp)(manager_t), (*add_udp)(manager_t);
    void (*on_description)(source_t, info_block_t), (*on_counts)(source_t, info_block_t);
    void (*on_removed)(source_t, dispatch_block_t);
    void (*describe)(source_t);
    void (*query)(manager_t, dispatch_block_t);
} NS;

// One connection. Everything below happens on the queue.
typedef struct flow {
    struct flow *next;
    pid_t pid;
    double in, out;          // bytes so far
    double new_in, new_out;  // of those, not reported yet
    int known, closed;
} flow_t;

static dispatch_queue_t g_queue;
static manager_t g_manager;
static flow_t *g_flows;
static int g_started;     // connections from here on are new, so all their traffic counts
static double g_reported;

static int load(void) {
    static int state;  // -1: not available
    if (state) return state > 0;
    void *h = dlopen("/System/Library/PrivateFrameworks/NetworkStatistics.framework/NetworkStatistics", RTLD_LAZY);
    const struct { void *slot; const char *name; } symbol[] = {
        {&NS.create, "NStatManagerCreate"}, {&NS.destroy, "NStatManagerDestroy"},
        {&NS.add_tcp, "NStatManagerAddAllTCP"}, {&NS.add_udp, "NStatManagerAddAllUDP"},
        {&NS.on_description, "NStatSourceSetDescriptionBlock"}, {&NS.on_counts, "NStatSourceSetCountsBlock"},
        {&NS.on_removed, "NStatSourceSetRemovedBlock"}, {&NS.describe, "NStatSourceQueryDescription"},
        {&NS.query, "NStatManagerQueryAllSources"},
    };
    state = h ? 1 : -1;
    for (size_t i = 0; h && i < sizeof symbol / sizeof symbol[0]; i++)
        if (!(*(void **)symbol[i].slot = dlsym(h, symbol[i].name))) state = -1;
    return state > 0;
}

static double number(CFDictionaryRef d, CFStringRef key) {
    CFTypeRef v = CFDictionaryGetValue(d, key);
    double n = 0;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberDoubleType, &n);
    return n;
}

static void add_flow(source_t source) {
    flow_t *f = calloc(1, sizeof *f);
    f->known = g_started;
    f->next = g_flows;
    g_flows = f;
    NS.on_description(source, ^(CFDictionaryRef d) { f->pid = (pid_t)number(d, CFSTR("processID")); });
    NS.on_counts(source, ^(CFDictionaryRef d) {
        double in = number(d, CFSTR("rxBytes")), out = number(d, CFSTR("txBytes"));
        if (f->known) f->new_in += MAX(in - f->in, 0), f->new_out += MAX(out - f->out, 0);
        f->in = in;
        f->out = out;
        f->known = 1;
    });
    NS.on_removed(source, ^{ f->closed = 1; });
    NS.describe(source);
}

static void ask(void) {
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_retain(done);  // the answer may come after we stopped waiting
    NS.query(g_manager, ^{
        if (g_manager) g_started = 1;
        dispatch_semaphore_signal(done);
        dispatch_release(done);
    });
    // NOLINTNEXTLINE(*GCDAntipattern): there is no other way to ask
    dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 250 * NSEC_PER_MSEC));
    dispatch_release(done);
}

static int report(double dt, net_client_t *out, int max) {
    int n = 0;
    for (flow_t **at = &g_flows; *at;) {
        flow_t *f = *at;
        if (f->pid && f->new_in + f->new_out > 0) {
            int i = 0;
            while (i < n && out[i].pid != f->pid) i++;
            if (i == n && n < max) out[n++] = (net_client_t){.pid = f->pid};
            if (i < n) out[i].in += (float)(f->new_in / dt), out[i].out += (float)(f->new_out / dt);
        }
        f->new_in = f->new_out = 0;
        if (f->closed) *at = f->next, free(f);
        else at = &f->next;
    }
    return n;
}

int net_clients(double now, net_client_t *out, int max) {
    if (!load()) return 0;
    if (!g_manager) {
        g_queue = dispatch_queue_create("netclients", DISPATCH_QUEUE_SERIAL);
        g_manager = NS.create(NULL, g_queue, ^(source_t s) { add_flow(s); });
        NS.add_tcp(g_manager);
        NS.add_udp(g_manager);
        ask();
        g_reported = now;
        return 0;
    }
    ask();
    __block int n;
    double dt = MAX(now - g_reported, 0.1);
    dispatch_sync(g_queue, ^{ n = report(dt, out, max); });
    g_reported = now;
    return n;
}

void net_clients_close(void) {
    if (!g_manager) return;
    manager_t manager = g_manager;
    dispatch_sync(g_queue, ^{
        NS.destroy(manager);
        g_manager = NULL;
    });
    dispatch_sync(g_queue, ^{  // after whatever was still on its way
        CFRelease(manager);
        for (flow_t *f; (f = g_flows); free(f)) g_flows = f->next;
        g_started = 0;
    });
    dispatch_release(g_queue);
}
