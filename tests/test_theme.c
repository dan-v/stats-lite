// What the colors promise: everything can be told from what is behind it, and with Increase
// Contrast more so. Contrast as in WCAG 2.
#include "test.h"
#include "theme.h"

#include <stdint.h>

static double channel(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }

static double luminance(color_t c, double ground) {  // of c over a gray ground, 0 .. 1
    double a = (c >> 24) / 255.0, part[] = {0.2126, 0.7152, 0.0722}, sum = 0;
    for (int i = 0; i < 3; i++) sum += part[i] * channel((c >> (16 - 8 * i) & 255) / 255.0 * a + ground * (1 - a));
    return sum;
}

static double contrast(color_t c, double ground) {
    double a = luminance(c, ground) + 0.05, b = channel(ground) + 0.05;
    return a > b ? a / b : b / a;
}

static double ground(int look) { return look & LOOK_DARK ? 0.12 : 0.96; }  // about what is behind the panel

static void everything_can_be_told_from_the_ground(void) {
    for (int look = 0; look < 4; look++) {
        const theme_t *t = theme(look);
        double g = ground(look);
        CHECK(contrast(t->ink, g) >= 7);
        CHECK(contrast(t->ink2, g) >= 4.5);
        CHECK(contrast(t->ink3, g) >= 3);
        for (int m = 0; m < M_COUNT; m++) CHECK(contrast(t->metric[m], g) >= 3);
    }
}

static void more_contrast_is_more(void) {
    for (int dark = 0; dark < 2; dark++) {
        int look = dark ? LOOK_DARK : 0;
        const theme_t *t = theme(look), *s = theme(look | LOOK_CONTRAST);
        double g = ground(look);
        CHECK(s->panel >> 24 == 255 && (s->panel & 0xffffff) == (t->panel & 0xffffff));
        CHECK(s->ink >> 24 == 255 && (s->ink & 0xffffff) == (t->ink & 0xffffff));
        CHECK(contrast(s->ink2, g) > contrast(t->ink2, g) && contrast(s->ink3, g) > contrast(t->ink3, g));
        CHECK(contrast(s->line, g) > contrast(t->line, g) && contrast(s->active, g) > contrast(t->active, g));
        CHECK(contrast(s->ink, g) > contrast(s->ink2, g) && contrast(s->ink2, g) > contrast(s->ink3, g));  // still an order
        CHECK(!memcmp(s->metric, t->metric, sizeof s->metric) && s->track == t->track && s->area == t->area);
    }
}

static void alpha_is_scaled_and_rounded(void) {
    CHECK(with_alpha(0xff123456, 0.5f) == 0x80123456 && with_alpha(0x80123456, 0.5f) == 0x40123456);
    CHECK(with_alpha(0xff123456, 1) == 0xff123456 && with_alpha(0xff123456, 0) == 0x123456);
}

static void colors_mix_part_by_part(void) {
    CHECK(mix(0xff0080ff, 0x00ff8000, 0.25f, 0.5f) == 0x80bf8040);
    CHECK(mix(0x12345678, 0xff9abcde, 1, 1) == 0xff345678 && mix(0xff345678, 0xff9abcde, 0, 0) == 0x9abcde);
}

int main(void) {
    RUN(everything_can_be_told_from_the_ground);
    RUN(more_contrast_is_more);
    RUN(alpha_is_scaled_and_rounded);
    RUN(colors_mix_part_by_part);
    return report();
}
