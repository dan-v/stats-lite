#include "alerts.h"
#include "test.h"

static int run(alert_state_t *a, double from, double to, int on, int off, double hold) {  // how often it fires
    int fired = 0;
    for (double t = from; t < to; t++) fired += alert_update(a, on, off, hold, t);
    return fired;
}

static void fires_once_after_the_hold(void) {
    alert_state_t a = {0};
    CHECK(run(&a, 100, 400, 1, 0, 300) == 0);
    CHECK(run(&a, 400, 401, 1, 0, 300) == 1);
    CHECK(run(&a, 401, 5000, 1, 0, 300) == 0);
}

static void an_interruption_starts_over(void) {
    alert_state_t a = {0};
    run(&a, 100, 390, 1, 0, 300);
    run(&a, 390, 391, 0, 1, 300);
    CHECK(run(&a, 391, 690, 1, 0, 300) == 0);
    CHECK(run(&a, 690, 700, 1, 0, 300) == 1);
}

static void hovering_at_the_limit_stays_quiet(void) {
    alert_state_t a = {0};
    CHECK(alert_update(&a, 1, 0, 0, 1) == 1);
    int fired = 0;
    for (int t = 2; t < 2000; t++) fired += alert_update(&a, t % 2, 0, 0, t);  // on, or neither on nor off
    CHECK(fired == 0);
}

static void fires_again_after_a_calm_minute(void) {
    alert_state_t a = {0};
    CHECK(run(&a, 1, 2, 1, 0, 0) == 1);
    run(&a, 2, 32, 0, 1, 0);  // too short
    CHECK(run(&a, 32, 40, 1, 0, 0) == 0);
    run(&a, 40, 102, 0, 1, 0);
    CHECK(run(&a, 102, 110, 1, 0, 0) == 1);
}

int main(void) {
    RUN(fires_once_after_the_hold);
    RUN(an_interruption_starts_over);
    RUN(hovering_at_the_limit_stays_quiet);
    RUN(fires_again_after_a_calm_minute);
    return report();
}
