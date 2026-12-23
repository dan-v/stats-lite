// readings: what Apple's command line tools print, turned into numbers, and the table that
// compares them with ours. Plain C without any macOS in it, so its tests run anywhere.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

// A number that is not there is NAN, here and in every function below.

// The first number that directly follows `label`, or follows it after spaces, a colon, an equals
// sign or a quote. "257M" is 257 * 1024 * 1024.
double number_after(const char *text, const char *label);
int word_after(const char *text, const char *label, char *out, size_t cap);  // 0: not there

typedef struct { double busy, load, cores, memory; } top_t;  // fraction, one minute, of one process: cores and bytes
top_t read_top(const char *text, int pid);  // the last sample in the text
double read_vm_stat(const char *text, const char *label);  // in bytes
double read_vm_stat_used(const char *text);  // in bytes, from what belongs to apps instead of what does not
double read_iostat(const char *text);       // bytes per second in the last line
int read_netstat(const char *text, double *in, double *out);  // of the first interface. 0: not there
double netstat_grown(double from, double to);  // its counters may start again at 4 GB
int read_df(const char *text, double *total, double *available);  // of the first volume, from df -k

typedef struct { double level, plugged_in, charging, minutes; } pmset_t;
pmset_t read_pmset(const char *text);

// A value of the system controller. 0: not a kind of number we know.
int smc_number(const char type[4], const uint8_t *bytes, uint32_t size, double *out);

// ---- The table -----------------------------------------------------------------------
typedef enum { U_PERCENT, U_GB, U_MB, U_MB_S, U_KB_S, U_CORES, U_NUMBER, U_MINUTES, U_YES_NO, U_WATTS, U_CELSIUS, U_RPM } unit_t;

typedef struct {
    const char *name;
    unit_t unit;
    double ours, apple, allowed;  // bytes, bytes per second, fractions
    int must;         // every Mac has it, so it is an error if we have nothing
    const char *why;  // the source, and where the allowed difference comes from
} row_t;

typedef enum {
    V_OK,
    V_LOW,           // close enough, but a reading that is always 0 would be too
    V_NO_REFERENCE,  // Apple has no tool for it, or not on this Mac
    V_ABSENT,        // neither side has it
    V_WRONG,
    V_MISSING,       // we have nothing and should
} verdict_t;

verdict_t judge(const row_t *r);
double closer(double before, double after, double apple);  // of two readings around Apple's
int print_table(FILE *f, const row_t *r, int n);           // returns how many are wrong or missing
