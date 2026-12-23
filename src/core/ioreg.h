// ioreg: reads numbers out of IORegistry properties without creating CF objects, which
// would cost several times as much as the read itself. The request goes to the kernel
// directly and the reply is scanned in place. If a reply ever looks unfamiliar, this
// switches to the public API for good.
#pragma once
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    uint32_t len;
} ioreg_key_t;

#define IOREG_KEY(s) {s, sizeof(s) - 1}
#define IOREG_MAX_KEYS 8

// Reads the numbers stored under `keys` at the top level of a dictionary property.
// Missing ones are left untouched. Returns how many were found, -1 on error.
int ioreg_numbers(io_registry_entry_t entry, const char *property, const ioreg_key_t *keys, int n, int64_t *out);

// Adds up every number stored under `key` in the property, at any depth. Returns how many
// there were, -1 on error.
int ioreg_sum(io_registry_entry_t entry, const char *property, ioreg_key_t key, int64_t *sum);

// The string, or as many of its characters as fit. Empty if it is none.
void ioreg_text(CFTypeRef string, char *out, size_t cap);

int ioreg_fast(void);  // 0 after falling back to the public API

// The parser, for tests. anywhere: add up at any depth instead of reading the top level.
int ioreg_scan(const uint32_t *words, size_t count, const ioreg_key_t *keys, int n, int anywhere, int64_t *out);
