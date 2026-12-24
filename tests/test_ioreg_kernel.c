// How ioreg.c talks to the kernel, in a way of its own, with a kernel made up here. Once an
// answer looks unfamiliar, it goes over to the public API for good.
#include "ioreg.h"
#include "test.h"

#include <CoreFoundation/CoreFoundation.h>
#include <mach/mach.h>

typedef struct __attribute__((packed)) {  // of an answer that is no refusal
    mach_msg_header_t header;
    uint32_t parts;
    uint64_t address;
    uint8_t deallocate, copy, pad, type;
    uint32_t size, ndr[2];
    uint64_t in_buffer;
    uint32_t count;
} answer_t;
_Static_assert(sizeof(answer_t) == 0x40, "the layout of the kernel's stub");

static enum { NO_SUCH_PROPERTY, SMALL, LARGE, LONGER_REFUSAL } g_kernel;
static int g_asked, g_public, g_unmapped;
static uint32_t g_answer[] = {0xd3, 1u << 31 | 1 << 24 | 1, 8 << 24 | 4, 0x00657375, 1u << 31 | 4 << 24 | 64, 0, 0};  // {use = 0}

static const uint8_t *read_string(const uint8_t *p, const char *want) {
    uint32_t n;
    memcpy(&n, p + 4, 4);
    CHECK(n == strlen(want) + 1 && !memcmp(p + 8, want, n));
    return p + 8 + (n + 3) / 4 * 4;
}

int mach_msg2_internal(void *message, uint64_t options, uint64_t bits_size, uint64_t ports, uint64_t id, uint64_t receive, uint64_t room, uint64_t timeout);
int mach_msg2_internal(void *message, uint64_t options, uint64_t bits_size, uint64_t ports, uint64_t id, uint64_t receive, uint64_t room, uint64_t timeout) {
    uint64_t buffer, buffer_size;
    const uint8_t *p = read_string(read_string((uint8_t *)message + 0x20, "IOService"), "Statistics") + 4;
    memcpy(&buffer, p, 8), memcpy(&buffer_size, p + 8, 8);
    CHECK((uint8_t *)message + (bits_size >> 32) == p + 16 && (uint32_t)ports == 1 && id == 2889ull << 32);
    CHECK((options & 3) == 3 && ports >> 32 == receive >> 32 && room >= sizeof(answer_t) + 8 && !timeout);
    g_asked++;
    if (g_kernel == NO_SUCH_PROPERTY || g_kernel == LONGER_REFUSAL) {
        *(mach_msg_header_t *)message = (mach_msg_header_t){.msgh_size = g_kernel == LONGER_REFUSAL ? 0x28 : 0x24, .msgh_id = 2989};
        const kern_return_t no = (kern_return_t)0xe00002f0;
        memcpy((uint8_t *)message + 0x20, &no, sizeof no);
        return MACH_MSG_SUCCESS;
    }
    answer_t a = {.header = {.msgh_bits = MACH_MSGH_BITS_COMPLEX, .msgh_size = sizeof a, .msgh_id = 2989}, .parts = 1, .type = MACH_MSG_OOL_DESCRIPTOR};
    if (g_kernel == LARGE) a.address = (uint64_t)(uintptr_t)g_answer, a.size = a.count = sizeof g_answer;
    else a.in_buffer = sizeof g_answer;
    if (g_kernel == SMALL && buffer_size >= sizeof g_answer) memcpy((void *)(uintptr_t)buffer, g_answer, sizeof g_answer);
    memcpy(message, &a, sizeof a);
    return MACH_MSG_SUCCESS;
}

kern_return_t vm_deallocate(vm_map_t task, vm_address_t address, vm_size_t size) {
    g_unmapped += address == (vm_address_t)(uintptr_t)g_answer && size == sizeof g_answer;
    return KERN_SUCCESS;
}

static CFNumberRef number(int64_t n) { return CFNumberCreate(NULL, kCFNumberSInt64Type, &n); }

static CFDictionaryRef dictionary(CFTypeRef use, CFTypeRef other) {  // takes over both
    CFDictionaryRef d = CFDictionaryCreate(NULL, (const void *[]){CFSTR("use"), CFSTR("other")}, (const void *[]){use, other}, 2,
                                           &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(use), CFRelease(other);
    return d;
}

CFTypeRef IORegistryEntryCreateCFProperty(io_registry_entry_t e, CFStringRef name, CFAllocatorRef a, IOOptionBits o) {
    (void)e, (void)a, (void)o;
    g_public++;
    if (!CFEqual(name, CFSTR("Statistics"))) return NULL;
    CFTypeRef inner[] = {dictionary(number(5), number(1)), dictionary(CFRetain(CFSTR("no number")), number(1)), dictionary(number(3), number(1))};
    CFArrayRef list = CFArrayCreate(NULL, inner, 3, &kCFTypeArrayCallBacks);
    for (int i = 0; i < 3; i++) CFRelease(inner[i]);
    return dictionary(number(1ll << 40), list);
}

static void answers_come_in_two_ways(void) {
    static const ioreg_key_t keys[] = {IOREG_KEY("use"), IOREG_KEY("missing")};
    int64_t v[2] = {-7, -7};
    g_kernel = NO_SUCH_PROPERTY;
    CHECK(ioreg_numbers(1, "Statistics", keys, 2, v) == -1 && v[0] == -7);
    g_kernel = SMALL, g_answer[5] = 42;
    CHECK(ioreg_numbers(1, "Statistics", keys, 2, v) == 1 && v[0] == 42 && !g_unmapped);
    g_kernel = LARGE, g_answer[5] = 43;
    CHECK(ioreg_numbers(1, "Statistics", keys, 2, v) == 1 && v[0] == 43 && g_unmapped == 1);
    CHECK(v[1] == -7 && ioreg_fast() && g_asked == 3 && !g_public);
}

static void the_public_api_takes_over(void) {
    static const ioreg_key_t keys[] = {IOREG_KEY("missing"), IOREG_KEY("use")};
    int64_t v[2] = {-7, -7}, sum;
    g_kernel = LONGER_REFUSAL, g_asked = 0;
    CHECK(ioreg_numbers(1, "Statistics", keys, 2, v) == 1);
    CHECK(v[0] == -7 && v[1] == 1ll << 40);
    CHECK(!ioreg_fast() && g_asked == 1 && g_public == 1);
    CHECK(ioreg_sum(1, "Statistics", keys[1], &sum) == 3 && sum == (1ll << 40) + 8);
    CHECK(ioreg_numbers(1, "No such property", keys, 2, v) == -1 && ioreg_sum(1, "No such property", keys[1], &sum) == -1);
    CHECK(ioreg_numbers(0, "Statistics", keys, 2, v) == -1);
    CHECK(g_asked == 1);  // for good
}

int main(void) {
    RUN(answers_come_in_two_ways);
    RUN(the_public_api_takes_over);
    return report();
}
