// alerts: decides when a condition deserves a notification. One per episode: after firing,
// the condition has to be clearly over for a while before it can fire again.
#pragma once

typedef enum { A_CPU, A_MEMORY, A_DISK, A_BATTERY, A_HEAT, A_COUNT } alert_t;

typedef struct {
    double since;     // when the condition started (or, once fired, ended); 0: it has not
    int fired;
} alert_state_t;

// `on` starts an episode once it has held for `hold` seconds; `off` (not simply !on, so a
// value hovering at the limit stays quiet) ends it. Returns 1 at the moment to notify.
int alert_update(alert_state_t *a, int on, int off, double hold, double now);
