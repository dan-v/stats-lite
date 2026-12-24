// External drives, on a Mac made up here: the functions below stand in for the kernel and ioreg.c.
#include "drives.h"

#include "ioreg.h"
#include "test.h"

#include <dispatch/dispatch.h>
#include <stdlib.h>
#include <sys/mount.h>
#include <unistd.h>

#define BROWSABLE MNT_LOCAL
#define MOST 12

// What is mounted. The kernel hands out `known`; `now` is what the volume says when asked.
typedef struct { const char *device, *path, *type, *kind, *location; unsigned flags; uint64_t total, now, known; int64_t written; } volume_t;
static volume_t g_volume[MOST];
static int g_volumes, g_released, g_taken;
static _Atomic int g_asked;
static _Atomic(const char *) g_stuck;  // the one that does not answer
static snapshot_t g_s;

static volume_t *mount_it(const char *device, const char *path, const char *kind, const char *location, uint64_t total, uint64_t left) {
    g_volume[g_volumes] = (volume_t){device, path, "apfs", kind, location, BROWSABLE, total, left, left, 1};
    return &g_volume[g_volumes++];
}

static void only_the_mac(void) {
    g_volumes = 0;
    mount_it("/dev/disk3s1s1", "/", "Apple Fabric", "Internal", 1000, 300)->flags |= MNT_ROOTFS | MNT_SNAPSHOT;
    mount_it("/dev/disk3s5", "/System/Volumes/Data", "Apple Fabric", "Internal", 1000, 300)->flags |= MNT_DONTBROWSE;
}

static int look(void) {
    CHECK(drives_read(&g_s));
    CHECK(g_taken == g_released);
    return g_s.drives;
}

int getfsstat(struct statfs *out, int size, int flags) {
    CHECK(flags == MNT_NOWAIT);  // anything else asks every volume, also those that never answer
    int n = out ? size / (int)sizeof *out : g_volumes;
    if (n > g_volumes) n = g_volumes;
    for (int i = 0; out && i < n; i++) {
        const volume_t *v = &g_volume[i];
        out[i] = (struct statfs){.f_bsize = 4096, .f_blocks = v->total, .f_bfree = v->known, .f_bavail = v->known, .f_flags = v->flags};
        strlcpy(out[i].f_mntfromname, v->device, sizeof out->f_mntfromname);
        strlcpy(out[i].f_mntonname, v->path, sizeof out->f_mntonname);
        strlcpy(out[i].f_fstypename, v->type, sizeof out->f_fstypename);
    }
    return n;
}

int statfs(const char *path, struct statfs *out) {
    (void)out;
    g_asked++;
    while (g_stuck && !strcmp(path, g_stuck)) usleep(1000);
    for (int i = 0; i < g_volumes; i++)
        if (!strcmp(path, g_volume[i].path)) g_volume[i].known = g_volume[i].now;
    return 0;
}

// A volume is entry 10 + its number, and what it is on is 20 higher.
static const char *g_name;
CFMutableDictionaryRef IOBSDNameMatching(mach_port_t p, uint32_t o, const char *name) { (void)p, (void)o; g_name = name; return NULL; }
io_service_t IOServiceGetMatchingService(mach_port_t p, CFDictionaryRef d) {
    (void)p, (void)d;
    for (int i = 0; i < g_volumes; i++)
        if (!strncmp(strstr(g_volume[i].device, "disk") ?: "", g_name, strlen(g_name))) return g_taken++, (io_service_t)(10 + i);
    return 0;
}
boolean_t IOObjectConformsTo(io_object_t e, const io_name_t name) { return e >= 30 && !strcmp(name, "IOBlockStorageDriver"); }
kern_return_t IORegistryEntryGetParentEntry(io_registry_entry_t e, const io_name_t plane, io_registry_entry_t *up) {
    (void)plane;
    *up = 0;
    if (!g_volume[e - 10].kind) return KERN_FAILURE;  // not on a drive at all
    g_taken++;
    *up = e + 20;
    return KERN_SUCCESS;
}
kern_return_t IOObjectRelease(io_object_t o) { CHECK(o); g_released++; return KERN_SUCCESS; }

CFTypeRef IORegistryEntrySearchCFProperty(io_registry_entry_t e, const io_name_t plane, CFStringRef key, CFAllocatorRef a, IOOptionBits o) {
    (void)plane, (void)a;
    CHECK(CFEqual(key, CFSTR("Protocol Characteristics")) && o == (kIORegistryIterateRecursively | kIORegistryIterateParents));
    const volume_t *v = &g_volume[e - 30];
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFStringRef kind = CFStringCreateWithCString(NULL, v->kind, kCFStringEncodingUTF8);
    CFDictionarySetValue(d, CFSTR("Physical Interconnect"), kind);
    CFRelease(kind);
    if (v->location) {
        CFStringRef location = CFStringCreateWithCString(NULL, v->location, kCFStringEncodingUTF8);
        CFDictionarySetValue(d, CFSTR("Physical Interconnect Location"), location);
        CFRelease(location);
    }
    return d;
}

int ioreg_numbers(io_registry_entry_t e, const char *property, const ioreg_key_t *keys, int n, int64_t *out) {
    CHECK(n == 1 && !strcmp(property, "Statistics") && !strcmp(keys[0].name, "Bytes (Write)"));
    *out = g_volume[e - 30].written;
    return 1;
}
void ioreg_text(CFTypeRef string, char *out, size_t cap) { CHECK(CFStringGetCString(string, out, (CFIndex)cap, kCFStringEncodingUTF8)); }

// ----------------------------------------------------------------------------------------
static void only_what_is_plugged_in_counts(void) {
    only_the_mac();
    CHECK(look() == 0 && g_asked == 0);
    mount_it("/dev/disk8s1", "/Volumes/Installer", "Virtual Interface", "File", 10, 1);
    mount_it("//guest@server/share", "/Volumes/share", NULL, NULL, 10, 1)->flags = 0;
    mount_it("/dev/disk9s2", "/Volumes/Backups/2026", "USB", "External", 10, 1)->flags |= MNT_DONTBROWSE;
    mount_it("com.apple.TimeMachine.2026@/dev/disk9s2", "/Volumes/.timemachine/2026", "USB", "External", 10, 1);
    mount_it("/dev/disk9s2s1", "/Volumes/Snapshot", "USB", "External", 10, 1)->flags |= MNT_SNAPSHOT;
    mount_it("/dev/disk10s1", "/Volumes/Second", "Apple Fabric", "Internal", 10, 1);
    mount_it("/dev/disk11s1", "/Volumes/Odd", NULL, NULL, 10, 1);
    CHECK(look() == 0 && g_asked == 0);

    only_the_mac();
    mount_it("/dev/disk4s1", "/Volumes/Stick", "USB", "External", 1000, 250);
    mount_it("/dev/disk5s1", "/Volumes/Fast", "PCI-Express", "External", 10, 1);
    mount_it("/dev/disk6s1", "/Volumes/CAMERA", "Secure Digital", "Internal", 10, 1);
    mount_it("/dev/disk7s1", "/Volumes/Either", "SATA", "Internal/External", 10, 1);
    CHECK(look() == 4);
    CHECK_STR(g_s.drive[0].name, "Stick");
    CHECK(g_s.drive[0].total == 4096000 && g_s.drive[0].free == 1024000);
    CHECK_STR(g_s.drive[2].name, "CAMERA");
}

static void volumes_that_share_their_space_are_one(void) {
    only_the_mac();
    mount_it("/dev/disk5s1", "/Volumes/Photos", "USB", "External", 1000, 250);
    mount_it("/dev/disk4s3", "/Volumes/Windows", "USB", "External", 500, 100)->type = "exfat";
    mount_it("/dev/disk5s2", "/Volumes/Work", "USB", "External", 1000, 250);
    mount_it("/dev/disk4s4", "/Volumes/More", "USB", "External", 600, 100)->type = "exfat";  // the same drive, but a space of its own
    mount_it("/dev/disk50s1", "/Volumes/Other", "USB", "External", 600, 100);
    CHECK(look() == 4);
    CHECK_STR(g_s.drive[0].name, "Photos, Work");
    CHECK(g_s.drive[0].total == 4096000);
    CHECK_STR(g_s.drive[1].name, "Windows");
    CHECK_STR(g_s.drive[2].name, "More");
    CHECK_STR(g_s.drive[3].name, "Other");
}

// macOS 13 and 14 say it like this for what a file system outside the kernel reads.
static void drives_of_other_systems_have_other_names(void) {
    only_the_mac();
    mount_it("fat://disk4s1/NO NAME", "/Volumes/NO NAME", "USB", "External", 1000, 250)->type = "lifs";
    mount_it("exfat://disk5s2/Card", "/Volumes/Card", "Secure Digital", "Internal", 500, 100)->type = "lifs";
    CHECK(look() == 2);
    CHECK_STR(g_s.drive[0].name, "NO NAME");
    CHECK_STR(g_s.drive[1].name, "Card");
    mount_it("smb://guest@server/share", "/Volumes/share", NULL, NULL, 10, 1)->flags = 0;
    CHECK(look() == 2);
}

static void names_are_cut_between_characters(void) {
    char name[200] = "/Volumes/";
    for (int i = 0; i < 40; i++) strcat(name, "\xc3\xa9");
    only_the_mac();
    mount_it("/dev/disk5s1", name, "USB", "External", 10, 1);
    mount_it("/dev/disk5s2", "/Volumes/No room", "USB", "External", 10, 1);
    mount_it("/dev/disk6s1", "/Volumes/2025:26", "USB", "External", 10, 1);
    CHECK(look() == 2);
    CHECK(strlen(g_s.drive[0].name) == 62 && !strncmp(g_s.drive[0].name, name + 9, 62));
    CHECK_STR(g_s.drive[1].name, "2025/26");  // as Finder shows it
}

static void those_without_room_are_counted(void) {
    static const char *const device[] = {"/dev/disk4s1", "/dev/disk5s1", "/dev/disk6s1", "/dev/disk7s1", "/dev/disk8s1", "/dev/disk9s1", "/dev/disk9s2"};
    only_the_mac();
    for (int i = 0; i < 7; i++) mount_it(device[i], device[i], "USB", "External", 10, 1);
    CHECK(look() == 6);
    CHECK_STR(g_s.drive[3].name, "disk7s1");
}

static void a_quiet_drive_is_left_alone(void) {
    only_the_mac();
    look();
    volume_t *v = mount_it("/dev/disk4s1", "/Volumes/Stick", "USB", "External", 1000, 250), *w = mount_it("/dev/disk5s1", "/Volumes/Quiet", "USB", "External", 1000, 250);
    v->now = 200;
    int before = g_asked;
    CHECK(look() == 2 && g_asked == before + 2 && g_s.drive[0].free == 200 * 4096);  // the first look has the right number at once
    v->now = 150;
    for (int i = 0; i < 10; i++) look();
    CHECK(g_asked == before + 2 && g_s.drive[0].free == 200 * 4096);
    v->written = 5000, w->now = 7;
    look();
    CHECK(g_asked == before + 3 && g_s.drive[0].free == 150 * 4096 && g_s.drive[1].free == 250 * 4096);  // only the one that is busy
    g_volumes = 2;
    CHECK(look() == 0);
    v = mount_it("/dev/disk4s1", "/Volumes/Another", "USB", "External", 1000, 250);  // may well get the same name
    v->written = 5000;
    CHECK(look() == 1 && g_asked == before + 4);
}

static void a_drive_that_never_answers_holds_nobody_up(void) {
    only_the_mac();
    look();
    volume_t *v = mount_it("/dev/disk4s1", "/Volumes/Stuck", "USB", "External", 1000, 250);
    v->now = 100;
    int before = g_asked;
    g_stuck = "/Volumes/Stuck";
    CHECK(look() == 1 && g_s.drive[0].free == 250 * 4096);  // what was known before
    for (int i = 0; i < 20; i++) v->written++, look();
    CHECK(g_asked == before + 1);  // nor do questions pile up
    g_stuck = NULL;
    for (int i = 0; i < 5000 && g_s.drive[0].free != 100 * 4096; i++) usleep(1000), look();
    CHECK(g_s.drive[0].free == 100 * 4096);
    v->now = 50, v->written++;
    for (int i = 0; i < 5000 && g_s.drive[0].free != 50 * 4096; i++) usleep(1000), look();
    CHECK(g_s.drive[0].free == 50 * 4096);  // it is asked again
}

int main(void) {
    RUN(only_what_is_plugged_in_counts);
    RUN(volumes_that_share_their_space_are_one);
    RUN(drives_of_other_systems_have_other_names);
    RUN(names_are_cut_between_characters);
    RUN(those_without_room_are_counted);
    RUN(a_quiet_drive_is_left_alone);
    RUN(a_drive_that_never_answers_holds_nobody_up);
    return report();
}
