// A test program: CHECKs in functions, RUN from main, and `return report();`.
#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_checks, g_failures;

#define CHECK(c) check((c) != 0, __FILE__, __LINE__, #c)
#define CHECK_STR(got, want) check_str(got, want, __FILE__, __LINE__)
#define CHECK_NEAR(got, want, by) check_near((double)(got), (double)(want), by, __FILE__, __LINE__, #got)
#define RUN(test) (g_test = #test, test())

static const char *g_test = "";

static inline void check(int ok, const char *file, int line, const char *what) {
    g_checks++;
    if (ok) return;
    g_failures++;
    printf("%s:%d: %s: %s\n", file, line, g_test, what);
}

static inline void check_str(const char *got, const char *want, const char *file, int line) {
    g_checks++;
    if (!strcmp(got, want)) return;
    g_failures++;
    printf("%s:%d: %s: \"%s\", not \"%s\"\n", file, line, g_test, got, want);
}

static inline void check_near(double got, double want, double by, const char *file, int line, const char *what) {
    g_checks++;
    if (fabs(got - want) <= by) return;
    g_failures++;
    printf("%s:%d: %s: %s is %g, not %g\n", file, line, g_test, what, got, want);
}

static inline int report(void) {
    printf("%s, %d checks\n", g_failures ? "FAILED" : "ok", g_checks);
    return g_failures != 0;
}
