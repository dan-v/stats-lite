#include "alerts.h"

#define CALM 60  // seconds a condition must be over before it may fire again

int alert_update(alert_state_t *a, int on, int off, double hold, double now) {
    if (a->fired ? !off : !on) { a->since = 0; return 0; }
    if (!a->since) a->since = now;
    if (now - a->since < (a->fired ? CALM : hold)) return 0;
    a->since = 0;
    a->fired = !a->fired;
    return a->fired;
}
