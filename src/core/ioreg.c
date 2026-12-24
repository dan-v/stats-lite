#include "ioreg.h"

#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>
#include <mach/mig.h>
#include <mach/ndr.h>
#include <stddef.h>
#include <string.h>

// Exported by libsystem_kernel; this is what MIG stubs call on current macOS.
extern mach_msg_return_t mach_msg2_internal(void *data, uint64_t option64, uint64_t bits_and_send_size,
                                            uint64_t remote_and_local, uint64_t voucher_and_id,
                                            uint64_t desc_count_and_rcv_name, uint64_t rcv_size_and_priority,
                                            uint64_t timeout);

#define IOKIT_GET_PROPERTY_BIN_BUF 2889
#define MACH64_SEND_MSG_ 0x1ull
#define MACH64_RCV_MSG_ 0x2ull
#define MACH64_SEND_KOBJECT_CALL_ 0x200000000ull  // required for kernel-object ports

typedef struct {
    mach_msg_header_t hdr;
    NDR_record_t ndr;
    // plane c_string, property c_string (offset, count, data[<=128]), options, buf, bufsize
    uint8_t var[2 * (8 + 128) + 4 + 8 + 8];
} req_t;

typedef struct __attribute__((packed)) {
    mach_msg_header_t hdr;            // 0x00
    mach_msg_body_t body;             // 0x18
    mach_msg_ool_descriptor64_t ool;  // 0x1c
    NDR_record_t ndr;                 // 0x2c
    uint64_t bufsize;                 // 0x34
    uint32_t cnt;                     // 0x3c
    uint8_t trailer[68];              // room for the max receive trailer
} rep_t;

static int g_fast = 1;
static uint32_t g_buf[1024];  // larger replies arrive out of line

int ioreg_fast(void) { return g_fast; }

static size_t put_cstr(uint8_t *p, const char *s) {
    size_t n = strlen(s) + 1;  // MIG c_string count includes the NUL
    if (n > 128) n = 128;
    uint32_t off = 0, cnt = (uint32_t)n;
    size_t padded = (n + 3) & ~(size_t)3;
    memcpy(p, &off, 4);
    memcpy(p + 4, &cnt, 4);
    memset(p + 8, 0, padded);
    memcpy(p + 8, s, n - 1);
    return 8 + padded;
}

typedef struct {
    const uint32_t *words;  // NULL: no such property, or an error
    size_t count;
    vm_offset_t ool;        // memory the kernel mapped for us, to be released
    vm_size_t ool_size;
} reply_t;

static reply_t request(io_registry_entry_t entry, const char *prop) {
    union {
        req_t req;
        rep_t rep;
    } m;
    uint8_t *p = m.req.var;
    p += put_cstr(p, kIOServicePlane);
    p += put_cstr(p, prop);
    uint32_t options = 0;
    uint64_t buf = (uint64_t)(uintptr_t)g_buf, bufsize = sizeof(g_buf);
    memcpy(p, &options, 4); p += 4;
    memcpy(p, &buf, 8); p += 8;
    memcpy(p, &bufsize, 8); p += 8;
    m.req.ndr = NDR_record;
    uint32_t size = (uint32_t)offsetof(req_t, var) + (uint32_t)(p - m.req.var);

    mach_port_t reply = mig_get_reply_port();
    mach_msg_return_t kr = mach_msg2_internal(
        &m, MACH64_SEND_MSG_ | MACH64_RCV_MSG_ | MACH64_SEND_KOBJECT_CALL_,
        (uint64_t)MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE) | ((uint64_t)size << 32),
        (uint64_t)entry | ((uint64_t)reply << 32), (uint64_t)IOKIT_GET_PROPERTY_BIN_BUF << 32,
        (uint64_t)reply << 32, sizeof(m.rep), 0);
    if (kr != MACH_MSG_SUCCESS) {
        // Same reply-port policy as IOKit's generated stub: keep the port only for
        // send errors that never reached the reply port, otherwise discard it.
        uint32_t d = (uint32_t)kr - (uint32_t)MACH_SEND_INVALID_DATA;
        if (d <= 14 && ((1u << d) & 0x4003u)) mig_put_reply_port(reply);
        else mig_dealloc_reply_port(reply);
        return (reply_t){0};
    }
    if (m.rep.hdr.msgh_id != IOKIT_GET_PROPERTY_BIN_BUF + 100) {  // reply mismatch / server died
        mach_msg_destroy(&m.rep.hdr);
        if (m.rep.hdr.msgh_id != MACH_NOTIFY_SEND_ONCE) g_fast = 0;
        return (reply_t){0};
    }
    if (!(m.rep.hdr.msgh_bits & MACH_MSGH_BITS_COMPLEX)) {
        // Simple reply: exactly header + NDR + RetCode, carrying a non-zero error
        // (e.g. property not found). Anything else is a layout we don't know.
        kern_return_t rc;
        memcpy(&rc, (uint8_t *)&m.rep + 0x20, 4);
        if (m.rep.hdr.msgh_size != 0x24 || m.rep.hdr.msgh_remote_port != MACH_PORT_NULL || rc == KERN_SUCCESS) g_fast = 0;
        return (reply_t){0};
    }
    if (m.rep.hdr.msgh_size != 0x40 || m.rep.hdr.msgh_remote_port != MACH_PORT_NULL ||
        m.rep.body.msgh_descriptor_count != 1 || m.rep.ool.type != MACH_MSG_OOL_DESCRIPTOR || m.rep.ool.size != m.rep.cnt) {
        mach_msg_destroy(&m.rep.hdr);
        g_fast = 0;  // the ABI changed: use the public API from now on
        return (reply_t){0};
    }
    if (m.rep.cnt)
        return (reply_t){(const uint32_t *)m.rep.ool.address, m.rep.cnt / 4, (vm_offset_t)m.rep.ool.address, m.rep.cnt};
    if (m.rep.bufsize > sizeof(g_buf)) { g_fast = 0; return (reply_t){0}; }
    return (reply_t){g_buf, (size_t)m.rep.bufsize / 4, 0, 0};
}

// ---- The reply: OSSerializeBinary, as libkern writes it ------------------------------
// Each object starts with a word: type, length, and a top bit that marks the last object
// of its collection. An object that occurs again is a reference to its first occurrence,
// counted in serialization order; repeated dictionary keys arrive that way.
enum { kDict = 1, kArray = 2, kSet = 3, kNumber = 4, kSymbol = 8, kString = 9, kData = 10, kBool = 11, kObject = 12 };
#define SIGNATURE 0x000000d3u
#define MAX_DEPTH 32

static int match(const ioreg_key_t *keys, int n, const void *text, uint32_t len) {
    for (int k = 0; k < n; k++)
        if (len == keys[k].len + 1 && !memcmp(text, keys[k].name, keys[k].len)) return k;
    return -1;
}

int ioreg_scan(const uint32_t *w, size_t count, const ioreg_key_t *keys, int n, int anywhere, int64_t *out) {
    if (count < 2 || w[0] != SIGNATURE || n > IOREG_MAX_KEYS || (w[1] >> 24 & 0x7f) != (anywhere ? (w[1] >> 24 & 0x7f) : kDict)) return -1;
    struct { uint8_t dict, last; uint32_t items; } open[MAX_DEPTH];
    uint32_t objects = 0, first[IOREG_MAX_KEYS];  // where each key first occurred
    memset(first, 0xff, sizeof first);
    int depth = 0, found = 0, want = -1;
    size_t i = 1;
    do {
        if (i >= count) return -1;
        uint32_t h = w[i++], type = h >> 24 & 0x7f, len = h & 0xffffff, last = h >> 31;
        int is_key = depth && open[depth - 1].dict && open[depth - 1].items % 2 == 0, opened = 0;
        if (depth) open[depth - 1].items++;
        else last = 1;  // the root object
        switch (type) {
        case kNumber:
            if (i + 2 > count) return -1;
            if (want >= 0) {
                int64_t v = (int64_t)((uint64_t)w[i] | (uint64_t)w[i + 1] << 32);
                out[want] = anywhere ? (int64_t)((uint64_t)out[want] + (uint64_t)v) : v;  // damaged numbers may wrap
                found++;
            }
            i += 2;
            break;
        case kSymbol: case kString: case kData:
            if (i + (len + 3) / 4 > count) return -1;
            if (is_key) {
                want = type == kSymbol ? match(keys, n, &w[i], len) : -1;
                if (want >= 0 && first[want] == UINT32_MAX) first[want] = objects;
            }
            i += (len + 3) / 4;
            break;
        case kBool: break;
        case kObject:
            if (is_key) {
                want = -1;
                for (int k = 0; k < n; k++)
                    if (first[k] == len) want = k;
            } else if (want >= 0) {
                return -1;  // a shared value: leave it to the public API
            }
            break;
        case kDict: case kArray: case kSet:
            if (!len) break;
            if (depth == MAX_DEPTH) return -1;
            open[depth].dict = type == kDict;
            open[depth].last = (uint8_t)last;
            open[depth++].items = 0;
            opened = 1;
            break;
        default: return -1;
        }
        if (type != kObject) objects++;
        if (!is_key || (!anywhere && depth != 1)) want = -1;
        if (!opened && last)  // closes its collection, and every one that was last in its own
            while (depth > 0 && open[--depth].last) {}
    } while (depth > 0);
    return found;
}

// ---- The public API ------------------------------------------------------------------
static int cf_scan(CFTypeRef v, const CFStringRef *keys, int n, int anywhere, int64_t *out) {
    int found = 0;
    if (CFGetTypeID(v) == CFDictionaryGetTypeID()) {
        for (int k = 0; k < n; k++) {
            CFTypeRef num = CFDictionaryGetValue(v, keys[k]);
            int64_t x;
            if (!num || CFGetTypeID(num) != CFNumberGetTypeID() || !CFNumberGetValue(num, kCFNumberSInt64Type, &x)) continue;
            out[k] = anywhere ? out[k] + x : x;
            found++;
        }
        CFIndex c = CFDictionaryGetCount(v);
        const void *values[64];
        if (!anywhere || c > 64) return found;
        CFDictionaryGetKeysAndValues(v, NULL, values);
        for (CFIndex i = 0; i < c; i++) found += cf_scan(values[i], keys, n, anywhere, out);
    } else if (anywhere && CFGetTypeID(v) == CFArrayGetTypeID()) {
        for (CFIndex i = 0; i < CFArrayGetCount(v); i++) found += cf_scan(CFArrayGetValueAtIndex(v, i), keys, n, anywhere, out);
    }
    return found;
}

static int cf_read(io_registry_entry_t entry, const char *prop, const ioreg_key_t *keys, int n, int anywhere, int64_t *out) {
    CFStringRef name = CFStringCreateWithCString(NULL, prop, kCFStringEncodingUTF8), key[IOREG_MAX_KEYS];
    CFTypeRef v = IORegistryEntryCreateCFProperty(entry, name, NULL, 0);
    CFRelease(name);
    if (!v) return -1;
    for (int k = 0; k < n; k++) key[k] = CFStringCreateWithCString(NULL, keys[k].name, kCFStringEncodingUTF8);
    int found = cf_scan(v, key, n, anywhere, out);
    for (int k = 0; k < n; k++) CFRelease(key[k]);
    CFRelease(v);
    return found;
}

// ---- Entry points --------------------------------------------------------------------
static int collect(io_registry_entry_t entry, const char *prop, const ioreg_key_t *keys, int n, int anywhere, int64_t *out) {
    if (!entry || n > IOREG_MAX_KEYS) return -1;
    if (g_fast) {
        int64_t v[IOREG_MAX_KEYS];
        memcpy(v, out, (size_t)n * sizeof v[0]);
        reply_t r = request(entry, prop);
        int found = r.words ? ioreg_scan(r.words, r.count, keys, n, anywhere, v) : -1;
        if (r.ool_size) vm_deallocate(mach_task_self(), r.ool, r.ool_size);
        if (found >= 0) memcpy(out, v, (size_t)n * sizeof v[0]);
        if (found >= 0 || (!r.words && g_fast)) return found;  // done, or no such property
        g_fast = 0;
    }
    return cf_read(entry, prop, keys, n, anywhere, out);
}

int ioreg_numbers(io_registry_entry_t entry, const char *prop, const ioreg_key_t *keys, int n, int64_t *out) {
    return collect(entry, prop, keys, n, 0, out);
}

int ioreg_sum(io_registry_entry_t entry, const char *prop, ioreg_key_t key, int64_t *sum) {
    *sum = 0;
    return collect(entry, prop, &key, 1, 1, sum);
}

void ioreg_text(CFTypeRef v, char *out, size_t cap) {  // CFStringGetCString gives nothing at all when it is too long
    CFIndex used = 0;
    if (v && CFGetTypeID(v) == CFStringGetTypeID())
        CFStringGetBytes(v, CFRangeMake(0, CFStringGetLength(v)), kCFStringEncodingUTF8, 0, false, (UInt8 *)out, (CFIndex)cap - 1, &used);
    out[used] = 0;
}
