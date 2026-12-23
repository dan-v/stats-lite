#include "ioreg.h"
#include "test.h"

#include <CoreFoundation/CoreFoundation.h>
#include <stdlib.h>

// ---- Replies as the kernel writes them -------------------------------------------------
typedef struct { uint32_t w[256]; size_t n; } reply_t;
enum { DICT = 1, ARRAY = 2, NUMBER = 4, SYMBOL = 8, STRING = 9, BOOL = 11, OBJECT = 12 };

static void word(reply_t *r, uint32_t type, uint32_t len, int last) { r->w[r->n++] = (last ? 1u << 31 : 0) | type << 24 | len; }
static void text(reply_t *r, uint32_t type, const char *s, int last) {
    size_t len = strlen(s) + (type == SYMBOL);
    word(r, type, (uint32_t)len, last);
    memcpy(&r->w[r->n], s, len);
    r->n += (len + 3) / 4;
}
static void number(reply_t *r, uint64_t v, int last) {
    word(r, NUMBER, 64, last);
    r->w[r->n++] = (uint32_t)v;
    r->w[r->n++] = (uint32_t)(v >> 32);
}

static const ioreg_key_t kKeys[] = {IOREG_KEY("use"), IOREG_KEY("memory")};

static reply_t gpu(void) {
    reply_t r = {{0xd3}, 1};
    word(&r, DICT, 4, 1);
    text(&r, SYMBOL, "memory", 0), number(&r, 0x123456789ull, 0);
    text(&r, SYMBOL, "model", 0), text(&r, STRING, "use", 0);  // a value that looks like a key
    text(&r, SYMBOL, "inner", 0), word(&r, DICT, 1, 0), text(&r, SYMBOL, "use", 0), number(&r, 99, 1);
    text(&r, SYMBOL, "use", 0), number(&r, 42, 1);
    return r;
}

static void top_level_numbers(void) {
    reply_t r = gpu();
    int64_t v[2] = {-1, -1};
    CHECK(ioreg_scan(r.w, r.n, kKeys, 2, 0, v) == 2);
    CHECK(v[0] == 42 && v[1] == 0x123456789ll);
}

static void sums_at_any_depth(void) {
    reply_t r = {{0xd3}, 1};
    word(&r, ARRAY, 2, 1);
    word(&r, DICT, 2, 0), text(&r, SYMBOL, "api", 0), text(&r, STRING, "Metal", 0), text(&r, SYMBOL, "use", 0), number(&r, 10, 1);
    word(&r, DICT, 1, 1), word(&r, OBJECT, 5, 0), number(&r, 32, 1);  // the key again, by reference: array 0, dict 1, api 2, Metal 3, use 4
    int64_t sum = 0;
    r.w[r.n - 4] = (uint32_t)OBJECT << 24 | 4;
    CHECK(ioreg_scan(r.w, r.n, kKeys, 1, 1, &sum) == 2);
    CHECK(sum == 42);
    CHECK(ioreg_scan(r.w, r.n, kKeys, 1, 0, &sum) == -1);  // not a dictionary
}

static void malformed_replies_are_refused_or_survived(void) {
    reply_t good = gpu();
    int64_t v[2] = {0};
    for (size_t n = 0; n < good.n; n++) {  // an exact copy, so that the sanitizer sees any step past the end
        uint32_t *cut = malloc(n * 4 + 1);
        memcpy(cut, good.w, n * 4);
        CHECK(ioreg_scan(cut, n, kKeys, 2, 0, v) == -1);
        free(cut);
    }
    srandom(7);
    for (int round = 0; round < 200000; round++) {
        reply_t r = good;
        for (int k = 0; k < 1 + round % 4; k++) r.w[1 + (size_t)random() % (r.n - 1)] ^= 1u << random() % 32;
        ioreg_scan(r.w, r.n, kKeys, 2, round % 2, v);
        v[0] = v[1] = 0;
    }
    reply_t deep = {{0xd3}, 1};
    for (int i = 0; i < 40; i++) word(&deep, ARRAY, 1, 1);
    CHECK(ioreg_scan(deep.w, deep.n, kKeys, 2, 1, v) == -1);
    reply_t other = good;
    other.w[0] = 0xd4;
    CHECK(ioreg_scan(other.w, other.n, kKeys, 2, 0, v) == -1);
}

static void agrees_with_the_public_api(void) {
    io_service_t disk = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("IOBlockStorageDriver"));
    if (!disk) { printf("no disk driver here, skipped\n"); return; }
    static const ioreg_key_t key[] = {IOREG_KEY("Bytes (Read)")};
    int64_t before = 0, after = 0, public = 0;
    CHECK(ioreg_numbers(disk, "Statistics", key, 1, &before) == 1);
    CFDictionaryRef d = IORegistryEntryCreateCFProperty(disk, CFSTR("Statistics"), NULL, 0);
    CFNumberGetValue(CFDictionaryGetValue(d, CFSTR("Bytes (Read)")), kCFNumberSInt64Type, &public);
    CFRelease(d);
    CHECK(ioreg_numbers(disk, "Statistics", key, 1, &after) == 1);
    CHECK(before <= public && public <= after);
    CHECK(ioreg_numbers(disk, "No such property", key, 1, &after) == -1);
    CHECK(ioreg_fast());
    IOObjectRelease(disk);
}

int main(void) {
    RUN(top_level_numbers);
    RUN(sums_at_any_depth);
    RUN(malformed_replies_are_refused_or_survived);
    RUN(agrees_with_the_public_api);
    return report();
}
