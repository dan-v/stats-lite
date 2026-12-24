#include "alerts.h"

#include "format.h"

#include <stdio.h>
#include <string.h>

#define CALM 60  // seconds a condition must be over before it may fire again

int alert_update(alert_state_t *a, int on, int off, double hold, double now) {
    if (a->fired ? !off : !on) { a->since = 0; return 0; }
    if (a->since == 0) a->since = now;
    if (now - a->since < (a->fired ? CALM : hold)) return 0;
    a->since = 0;
    a->fired = !a->fired;
    return a->fired;
}

void alert_text(alert_t kind, const snapshot_t *s, const char *top, float cores, char title[64], char text[128]) {
    char a[FMT_CAP], b[FMT_CAP];
    switch (kind) {
    case A_CPU:
        strlcpy(title, "The CPU has been busy for 5 minutes", 64);
        if (top[0]) snprintf(text, 128, "%s is using %.1f of %d cores.", top, (double)cores, s->cores);
        else strlcpy(text, "Click to see which apps use it.", 128);
        break;
    case A_MEMORY:
        strlcpy(title, "Memory is running out", 64);
        strlcpy(text, "Apps may slow down. Click to see which ones use the most.", 128);
        break;
    case A_DISK:
        fmt_bytes(a, (double)(s->disk_free + s->disk_purgeable));
        strlcpy(title, "The startup disk is almost full", 64);
        snprintf(text, 128, "%s left.", a);
        break;
    case A_BATTERY:
        fmt_percent(a, s->battery);
        snprintf(title, 64, "Battery at %s", a);
        if (s->battery_minutes > 0) fmt_duration(b, s->battery_minutes * 60);
        snprintf(text, 128, s->battery_minutes > 0 ? "About %s left." : "Time to plug in.", b);
        break;
    default:
        strlcpy(title, "Your Mac is running hot", 64);
        strlcpy(text, "macOS is slowing it down until it has cooled off.", 128);
    }
}
