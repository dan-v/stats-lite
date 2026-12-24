#include "drives.h"

#include "format.h"
#include "ioreg.h"

#include <dispatch/dispatch.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/param.h>

#define PATIENCE (50 * NSEC_PER_MSEC)  // a drive that is well answers in far less

// The kernel remembers what every volume said last, and hands that out without asking anybody.
// A volume is asked again only after something was written to its drive, which is awake then.
// That happens on another thread, as a drive that was just pulled out may never answer.
static struct { char device[32]; int64_t written; } g_known[MAX_DRIVES];  // as of the last question
static char g_path[MAX_DRIVES][MAXPATHLEN];  // whom to ask; not ours while g_asking
static int g_paths;
static int g_asking;
static dispatch_semaphore_t g_answered;

static void wait_for_answer(dispatch_time_t until) {
    if (g_asking && dispatch_semaphore_wait(g_answered, until) == 0) g_asking = 0;
}

static void ask(void) {
    if (!g_answered) g_answered = dispatch_semaphore_create(0);
    g_asking = 1;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        struct statfs unused;  // the kernel remembers it
        for (int i = 0; i < g_paths; i++) statfs(g_path[i], &unused);
        dispatch_semaphore_signal(g_answered);
    });
}

io_registry_entry_t drives_driver(const char *device) {
    io_registry_entry_t e = IOServiceGetMatchingService(kIOMainPortDefault, IOBSDNameMatching(kIOMainPortDefault, 0, device)), up;
    while (e && !IOObjectConformsTo(e, "IOBlockStorageDriver")) {
        if (IORegistryEntryGetParentEntry(e, kIOServicePlane, &up) != KERN_SUCCESS) up = 0;
        IOObjectRelease(e);
        e = up;
    }
    return e;
}

// A disk image is a "File", wherever that is. The Mac's own card reader is "Internal", but what
// is in it comes from outside.
static int is_external(const char *device, int64_t *written) {
    static const ioreg_key_t key[] = {IOREG_KEY("Bytes (Write)")};
    char location[24] = "", kind[24] = "";
    io_registry_entry_t driver = drives_driver(device);
    if (!driver) return 0;
    CFTypeRef d = IORegistryEntrySearchCFProperty(driver, kIOServicePlane, CFSTR("Protocol Characteristics"), NULL, kIORegistryIterateRecursively | kIORegistryIterateParents);
    if (d && CFGetTypeID(d) == CFDictionaryGetTypeID()) {
        CFTypeRef where = CFDictionaryGetValue(d, CFSTR("Physical Interconnect Location")), what = CFDictionaryGetValue(d, CFSTR("Physical Interconnect"));
        if (where) ioreg_text(where, location, sizeof location);
        if (what) ioreg_text(what, kind, sizeof kind);
    }
    if (d) CFRelease(d);
    *written = 0;
    ioreg_numbers(driver, "Statistics", key, 1, written);
    IOObjectRelease(driver);
    return strstr(location, "External") || !strcmp(kind, "Secure Digital");  // "Internal/External": it cannot tell
}

// "disk4s1" of "/dev/disk4s1", and of "fat://disk4s1/NO NAME": macOS 13 and 14 read other systems'
// drives outside the kernel, and call them that.
static int device_of(const struct statfs *fs, char device[32]) {
    const char *name = strstr(fs->f_mntfromname, "://");
    name = name ? name + 3 : !strncmp(fs->f_mntfromname, "/dev/", 5) ? fs->f_mntfromname + 5 : "";
    strlcpy(device, name, 32);
    device[strcspn(device, "/")] = 0;
    return !strncmp(device, "disk", 4);
}

// Those Finder shows: no network shares, no snapshots, none of the volumes macOS keeps to itself.
static int is_candidate(const struct statfs *fs, char device[32]) {
    return (fs->f_flags & (MNT_LOCAL | MNT_ROOTFS | MNT_DONTBROWSE | MNT_SNAPSHOT)) == MNT_LOCAL && device_of(fs, device);
}

static int share_space(const struct statfs *a, const struct statfs *b) {  // volumes of one APFS container
    return !strcmp(a->f_fstypename, "apfs") && !strcmp(b->f_fstypename, "apfs") && atoi(a->f_mntfromname + 9) == atoi(b->f_mntfromname + 9);
}

static void add_name(char *out, size_t cap, const struct statfs *fs) {
    const char *slash = strrchr(fs->f_mntonname, '/'), *name = slash ? slash + 1 : fs->f_mntonname;
    size_t end = strlen(out);
    if (end + 3 >= cap) return;
    if (end) strcpy(out + end, ", "), end += 2;
    fmt_name(out + end, cap - end, name, strlen(name));
    for (char *c = out + end; *c; c++)
        if (*c == ':') *c = '/';  // as Finder shows it
}

// One entry for whatever fills up on its own: a partition, or the volumes that share a container.
static int list(snapshot_t *s, int may_ask) {  // 1: there is something to ask
    int n = getfsstat(NULL, 0, MNT_NOWAIT), news = 0;
    struct statfs *fs = n > 0 ? malloc((size_t)n * sizeof *fs) : NULL;
    if (fs) n = getfsstat(fs, n * (int)sizeof *fs, MNT_NOWAIT);
    s->drives = 0;
    if (may_ask) g_paths = 0;
    for (int i = 0; fs && i < n; i++) {
        int at = 0;
        int64_t written;
        char device[32];
        if (!is_candidate(&fs[i], device)) continue;
        while (at < s->drives && !share_space(&fs[at], &fs[i])) at++;
        if (at < s->drives) {
            if (at < MAX_DRIVES) add_name(s->drive[at].name, sizeof s->drive[0].name, &fs[i]);
            continue;
        }
        if (!is_external(device, &written)) continue;
        if (i != at) fs[at] = fs[i];  // the first ones are those we keep
        s->drives++;
        if (at >= MAX_DRIVES) continue;
        s->drive[at].name[0] = 0;
        add_name(s->drive[at].name, sizeof s->drive[0].name, &fs[at]);
        s->drive[at].total = fs[at].f_blocks * fs[at].f_bsize;
        s->drive[at].free = fs[at].f_bavail * fs[at].f_bsize;
        if (!may_ask || (written == g_known[at].written && !strcmp(g_known[at].device, device))) continue;
        strlcpy(g_known[at].device, device, sizeof g_known[0].device);
        g_known[at].written = written;
        strlcpy(g_path[g_paths++], fs[at].f_mntonname, sizeof g_path[0]);
        news = 1;
    }
    for (int i = s->drives; may_ask && i < MAX_DRIVES; i++) g_known[i].device[0] = 0;  // another one may get its name
    free(fs);
    return news;
}

int drives_read(snapshot_t *s) {
    wait_for_answer(DISPATCH_TIME_NOW);  // it may have come late
    if (!list(s, !g_asking)) return 1;
    ask();
    wait_for_answer(dispatch_time(DISPATCH_TIME_NOW, PATIENCE));
    if (!g_asking) list(s, 0);
    return 1;
}
