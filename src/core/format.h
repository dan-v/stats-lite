// format: numbers as short text. No locale, no allocation and no printf, because the menu
// bar goes through here on every update.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FMT_CAP 24  // enough for every function below

void fmt_percent(char *out, float fraction);     // "39%"
void fmt_percent_fine(char *out, float fraction);  // "0.4%", "12.3%", "138%": app usage, may exceed 100%
void fmt_rate(char *out, double bytes_per_s);    // "84 KB/s", "1.2 MB/s", "120 MB/s"
void fmt_rate_short(char *out, double bytes_per_s);  // "84K", "1.2M", "120M": at most four characters
void fmt_bytes(char *out, double bytes);         // decimal units, as Finder shows disks: "412 GB"
void fmt_memory(char *out, double bytes);        // binary units, as macOS shows memory: "14.2 GB"
void fmt_watts(char *out, float watts);          // "85 mW", "14.2 W", "104 W"
void fmt_temperature(char *out, float celsius, int fahrenheit);  // "58" and a degree sign (gfx.h, CH_DEGREE)
void fmt_name(char *out, size_t cap, const char *s, size_t n);  // the first n bytes; never cuts a character in two
void fmt_duration(char *out, int64_t seconds);   // "3d 4h", "4h 12m", "12m"
