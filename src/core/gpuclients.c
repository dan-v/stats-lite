#include "gpuclients.h"

#include "ioreg.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stdio.h>
#include <string.h>

// The driver keeps a registry entry for everyone who opened the GPU, with the time used so
// far. Reading one is expensive, so idle ones only get their turn now and then, or all at
// once, new ones included, when the GPU does work that the busy ones do not explain.
#define MAX_CLIENTS 512
#define TURN 15          // refreshes between looks at an idle client, and for new ones
#define UNEXPLAINED 0.1f

typedef struct {
    io_object_t entry;   // identifies the client for as long as we hold it
    pid_t pid;
    int64_t used;        // nanoseconds
    double t;            // when that was read, 0: never
    float share;
    uint8_t seen;
} client_t;

static client_t *g_client;
static int g_clients, g_refreshes;
static float g_gap;  // use that belongs to no client, normally
static double g_listed;  // when we last looked for new ones, 0: never
static io_service_t g_gpu;

static pid_t creator(io_object_t entry) {
    CFTypeRef v = IORegistryEntryCreateCFProperty(entry, CFSTR("IOUserClientCreator"), NULL, 0);
    char text[64] = "";
    int pid = 0;
    if (v && CFGetTypeID(v) == CFStringGetTypeID()) CFStringGetCString(v, text, sizeof text, kCFStringEncodingUTF8);
    if (v) CFRelease(v);
    return sscanf(text, "pid %d", &pid) == 1 ? pid : 0;
}

static void find_clients(double now) {
    io_iterator_t it;
    if (IORegistryEntryGetChildIterator(g_gpu, kIOServicePlane, &it) != KERN_SUCCESS) return;
    for (int i = 0; i < g_clients; i++) g_client[i].seen = 0;
    for (io_object_t entry; (entry = IOIteratorNext(it));) {
        int i = 0;
        while (i < g_clients && g_client[i].entry != entry) i++;
        pid_t pid = i < g_clients ? 0 : creator(entry);
        if (i == g_clients && pid && g_clients < MAX_CLIENTS)
            // It had used nothing when we last looked. The share makes it one to read at once. If
            // that was in this very look there is no time to divide by, so it only takes stock.
            g_client[g_clients++] = (client_t){.entry = entry, .pid = pid, .t = g_listed < now ? g_listed : 0, .share = 1};
        else IOObjectRelease(entry);
        if (i < g_clients) g_client[i].seen = 1;
    }
    if (IOIteratorIsValid(it))
        for (int i = 0; i < g_clients; i++)
            if (!g_client[i].seen) {
                IOObjectRelease(g_client[i].entry);
                g_client[i--] = g_client[--g_clients];
            }
    IOObjectRelease(it);
    g_listed = now;
}

static void read_client(client_t *c, double now) {
    int64_t used;
    int ok = ioreg_sum(c->entry, "AppUsage", (ioreg_key_t)IOREG_KEY("accumulatedGPUTime"), &used) >= 0;
    c->share = ok && c->t > 0 && now > c->t && used > c->used ? (float)((double)(used - c->used) / 1e9 / (now - c->t)) : 0;
    if (!ok && c->used) return;  // the next look covers this time too
    c->used = ok ? used : 0;
    c->t = now;
}

static float total(void) {
    float sum = 0;
    for (int i = 0; i < g_clients; i++) sum += g_client[i].share;
    return sum;
}

int gpu_clients(double now, float use, gpu_client_t *out, int max) {
    if (!g_client) {
        g_client = calloc(MAX_CLIENTS, sizeof *g_client);
        g_gpu = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOAccelerator"));
        g_refreshes = 0;
        g_listed = 0;
    }
    int all = g_refreshes < 2;
    if (all || g_refreshes % TURN == 0) find_clients(now);
    for (int i = 0; i < g_clients; i++)
        if (all || g_client[i].share > 0 || (g_refreshes + i) % TURN == 0) read_client(&g_client[i], now);
    float gap = use - total();
    if (!all && gap > g_gap + UNEXPLAINED) {
        find_clients(now);  // it may be somebody new
        for (int i = 0; i < g_clients; i++)
            if (g_client[i].t < now) read_client(&g_client[i], now);
        gap = use - total();
    }
    g_gap = all ? gap : g_gap + 0.2f * (gap - g_gap);
    g_refreshes++;

    int n = 0;
    for (int i = 0; i < g_clients && n < max; i++)
        if (g_client[i].share > 0) out[n++] = (gpu_client_t){g_client[i].pid, g_client[i].share};
    return n;
}

void gpu_clients_close(void) {
    if (!g_client) return;
    for (int i = 0; i < g_clients; i++) IOObjectRelease(g_client[i].entry);
    IOObjectRelease(g_gpu);
    free(g_client);
    g_client = NULL;
    g_clients = 0;
}
