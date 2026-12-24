#import <Foundation/Foundation.h>

#include "Preferences.h"
#include "alerts.h"
#include "test.h"

// Settings given here hide the ones on disk, and never get there.
static config_t load(NSDictionary *settings) {
    [NSUserDefaults.standardUserDefaults setVolatileDomain:settings forName:NSArgumentDomain];
    config_t c;
    preferences_load(&c);
    return c;
}

static const char *tiles(config_t c) {
    static char text[256];
    config_format_tiles(&c, text, sizeof text);
    return text;
}

static void a_new_user_gets_the_defaults(void) {
    config_t c = load(@{});
    CHECK_STR(tiles(c), "cpu:both,gpu:both,memory:both,disk:both");
    CHECK(c.refresh == 2 && !c.monochrome && !c.alerts);
}

static void settings_are_read(void) {
    config_t c = load(@{@"tiles": @"disk:graph", @"refresh": @5, @"monochrome": @YES, @"fahrenheit": @YES, @"alerts": @(1 << A_HEAT)});
    CHECK_STR(tiles(c), "disk:graph");
    CHECK(c.refresh == 5 && c.monochrome && c.fahrenheit && c.alerts == 1u << A_HEAT);
    CHECK(load(@{@"refresh": @999}).refresh == 2);
}

static void version_0_1_is_carried_over(void) {
    config_t c = load(@{@"modules": @"cpu,mem,clock,net", @"style.cpu": @"spark", @"style.mem": @"chart", @"monochromeCharts": @YES, @"alert.disk": @YES});
    CHECK_STR(tiles(c), "cpu:both,memory:graph,network:number");
    CHECK(c.monochrome && c.alerts == 1u << A_DISK);
    c = load(@{@"modules": @"cpu", @"tiles": @"none", @"alert.disk": @YES});  // only until something was chosen here
    CHECK_STR(tiles(c), "none");
    CHECK(!c.alerts);
}

int main(void) {
    @autoreleasepool {
        RUN(a_new_user_gets_the_defaults);
        RUN(settings_are_read);
        RUN(version_0_1_is_carried_over);
    }
    return report();
}
