#include "schedule.h"
#include "test.h"

// Version 0.1 compared "seconds modulo period" with 0 on a step that could be odd forever:
// a source with a 2 s period was then never read again.
static void odd_steps_do_not_freeze_a_source(void) {
    schedule_t s;
    schedule_init(&s);
    schedule_set(&s, 0, 2);
    int reads = 0;
    for (int i = 0; i < 30; i++) reads += schedule_due(&s, 1001 + 2 * i) & 1;
    CHECK(reads == 30);
}

static void every_period_is_kept(void) {
    schedule_t s;
    schedule_init(&s);
    const int period[] = {1, 2, 5, 30};
    int reads[4] = {0}, steps = 0;
    for (int i = 0; i < 4; i++) schedule_set(&s, i, period[i]);
    schedule_due(&s, 600.4);
    for (double now = 600.4; now < 900;) {
        double wait = schedule_wait(&s, now);
        CHECK(wait > 0 && wait <= 1);
        now += wait + 0.03;  // the kernel is always a little late
        unsigned due = schedule_due(&s, now);
        for (int i = 0; i < 4; i++) reads[i] += due >> i & 1;
        steps++;
    }
    CHECK(reads[0] == 300 && reads[1] == 150 && reads[2] == 60 && reads[3] == 10);
    CHECK(steps == 300);  // the slower ones share the wake-ups of the fastest
}

static void changes_apply_at_once(void) {
    schedule_t s;
    schedule_init(&s);
    CHECK(schedule_wait(&s, 5) == -1);  // nothing to do, ever
    schedule_set(&s, 3, 60);
    CHECK(schedule_wait(&s, 5) == 0);
    CHECK(schedule_due(&s, 5) == 1u << 3);
    CHECK(schedule_due(&s, 6) == 0);
    schedule_set(&s, 3, 60);  // no change
    CHECK(schedule_due(&s, 7) == 0);
    schedule_set(&s, 3, 1);
    CHECK(schedule_due(&s, 7) == 1u << 3);
    schedule_force(&s);
    CHECK(schedule_due(&s, 7) == 1u << 3);
    schedule_set(&s, 3, 0);
    CHECK(schedule_due(&s, 100) == 0);
}

static void a_clock_set_back_does_not_stall(void) {
    schedule_t s;
    schedule_init(&s);
    schedule_set(&s, 0, 2);
    schedule_due(&s, 1000);
    CHECK(schedule_due(&s, 500) == 1);
}

int main(void) {
    RUN(odd_steps_do_not_freeze_a_source);
    RUN(every_period_is_kept);
    RUN(changes_apply_at_once);
    RUN(a_clock_set_back_does_not_stall);
    return report();
}
