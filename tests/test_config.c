#include "config.h"
#include "test.h"

static const char *round_trip(const char *text) {
    static char out[256];
    config_t c;
    config_default(&c);
    if (!config_parse_tiles(&c, text)) return "refused";
    config_format_tiles(&c, out, sizeof out);
    return out;
}

static void tiles_survive_a_round_trip(void) {
    const char *all = "battery:both,cpu:graph,gpu:number,memory:both,network:number,disk:graph,power:both,temperature:number";
    CHECK_STR(round_trip(all), all);
    CHECK_STR(round_trip("disk:graph"), "disk:graph");
}

static void no_tiles_is_a_choice(void) {
    config_t c;
    config_default(&c);
    CHECK(config_parse_tiles(&c, "none"));
    CHECK(c.tiles == 0);
    CHECK_STR(round_trip("none"), "none");
}

static void nonsense_leaves_the_config_alone(void) {
    config_t c;
    config_default(&c);
    const int tiles = c.tiles;
    CHECK(tiles > 0 && c.refresh == 2);
    CHECK(!config_parse_tiles(&c, ""));
    CHECK(!config_parse_tiles(&c, "clock:text,weather"));
    CHECK(!config_parse_tiles(&c, ",,:,::"));
    CHECK(c.tiles == tiles && c.tile[0].metric == M_CPU);
    CHECK_STR(round_trip("clock:text,cpu:both,,cpu:number,disk:wat,"), "cpu:both,disk:number");
}

static void old_names_are_understood(void) {
    CHECK_STR(round_trip("cpu:spark,mem:chart,net:text,sensors:number"), "cpu:both,memory:graph,network:number,temperature:number");
}

static void a_short_buffer_is_not_overrun(void) {
    config_t c;
    char out[8];
    config_default(&c);
    config_format_tiles(&c, out, sizeof out);
    CHECK_STR(out, "cpu:bot");
}

int main(void) {
    RUN(tiles_survive_a_round_trip);
    RUN(no_tiles_is_a_choice);
    RUN(nonsense_leaves_the_config_alone);
    RUN(old_names_are_understood);
    RUN(a_short_buffer_is_not_overrun);
    return report();
}
