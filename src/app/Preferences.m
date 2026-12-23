#import "Preferences.h"

#import <ServiceManagement/ServiceManagement.h>

#include "alerts.h"

static NSString *const kTiles = @"tiles", *const kRefresh = @"refresh", *const kMonochrome = @"monochrome", *const kFahrenheit = @"fahrenheit", *const kAlerts = @"alerts";

// Version 0.1 had "modules" = "cpu,gpu,mem" and a "style.cpu" and so on for each of them.
static NSString *tiles_of_old_version(NSUserDefaults *d) {
    NSMutableArray *tiles = [NSMutableArray array];
    for (NSString *name in [[d stringForKey:@"modules"] componentsSeparatedByString:@","])
        [tiles addObject:[NSString stringWithFormat:@"%@:%@", name, [d stringForKey:[@"style." stringByAppendingString:name]] ?: @"number"]];
    return [tiles componentsJoinedByString:@","];
}

void preferences_load(config_t *c) {
    NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
    config_default(c);
    NSString *tiles = [d stringForKey:kTiles];
    config_parse_tiles(c, (tiles ?: tiles_of_old_version(d)).UTF8String);
    NSInteger refresh = [d integerForKey:kRefresh];
    if (refresh == 1 || refresh == 5) c->refresh = (int)refresh;
    c->monochrome = [d boolForKey:tiles ? kMonochrome : @"monochromeCharts"];
    c->fahrenheit = [d objectForKey:kFahrenheit] ? [d boolForKey:kFahrenheit]
                                                 : [[NSLocale.currentLocale objectForKey:@"kCFLocaleTemperatureUnitKey"] isEqual:@"Fahrenheit"];
    c->alerts = (unsigned)[d integerForKey:kAlerts];
    static NSString *const old[A_COUNT] = {@"alert.cpu", @"alert.memory", @"alert.disk", @"alert.battery"};
    for (int i = 0; i < A_COUNT && !tiles; i++)
        if (old[i] && [d boolForKey:old[i]]) c->alerts |= 1u << i;
}

void preferences_save(const config_t *c) {
    NSUserDefaults *d = NSUserDefaults.standardUserDefaults;
    char tiles[256];
    config_format_tiles(c, tiles, sizeof tiles);
    [d setObject:@(tiles) forKey:kTiles];
    [d setInteger:c->refresh forKey:kRefresh];
    [d setBool:c->monochrome forKey:kMonochrome];
    [d setBool:c->fahrenheit forKey:kFahrenheit];
    [d setInteger:c->alerts forKey:kAlerts];
}

// ---- Starting at login ---------------------------------------------------------------
BOOL login_item_enabled(void) { return SMAppService.mainAppService.status == SMAppServiceStatusEnabled; }

NSString *login_item_set(BOOL enabled) {
    SMAppService *service = SMAppService.mainAppService;
    NSError *error = nil;
    // A downloaded app that was never moved runs from a random, temporary folder.
    if (enabled && [NSBundle.mainBundle.bundlePath containsString:@"/AppTranslocation/"])
        return @"macOS runs Stats Lite from a temporary place because it is still where it was downloaded. Quit it, move it to the Applications folder, and open it from there.";
    BOOL done = enabled ? [service registerAndReturnError:&error] : [service unregisterAndReturnError:&error];
    if (enabled && service.status == SMAppServiceStatusRequiresApproval) {  // even where registering went well
        [SMAppService openSystemSettingsLoginItems];
        return @"Allow Stats Lite under Login Items in System Settings, which is open now.";
    }
    return done ? nil : error.localizedDescription;
}
