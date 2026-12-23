// For the fuzz programs: numbers that are the same on every machine, and the arguments of
// a longer run by hand: build/tests/fuzz_x [rounds] [seed]
#pragma once
#include "test.h"

#include <stdint.h>
#include <stdlib.h>
#include <sys/param.h>

static uint32_t g_seed = 1;

static inline uint32_t dice(uint32_t n) {  // 0 .. n - 1
    g_seed ^= g_seed << 13, g_seed ^= g_seed >> 17, g_seed ^= g_seed << 5;
    return g_seed % n;
}

static inline int rounds(int argc, char **argv, int usual) {
    if (argc > 2) g_seed = (uint32_t)atoi(argv[2]) * 2654435761u | 1;
    return argc > 1 ? atoi(argv[1]) : usual;
}
