#import <AppKit/AppKit.h>
#import "SettingsWindow.h"
#import "Preferences.h"
#include "engine.h"
#include "config.h"
static config_t g_saved;
void preferences_save(const config_t *c) { g_saved = *c; }  // nothing is written on this Mac
void preferences_load(config_t *c) { config_default(c); }
BOOL login_item_enabled(void) { return NO; }
NSString *login_item_set(BOOL e) { return nil; }
@interface SettingsWindow (Test) - (void)unitChanged:(NSSegmentedControl *)c; @end
int main(void) { @autoreleasepool {
    [NSApplication sharedApplication];
    config_t c; config_default(&c); config_parse_tiles(&c, "cpu:both,battery:number");
    engine_init(&c, NULL, (engine_events_t){0});  // not started: no battery is known
    SettingsWindow *w = [[SettingsWindow alloc] initWithChange:^{}];
    NSSegmentedControl *s = [NSSegmentedControl segmentedControlWithLabels:@[@"C", @"F"] trackingMode:NSSegmentSwitchTrackingSelectOne target:nil action:nil];
    s.selectedSegment = 1; [w unitChanged:s];
    char was[256], is[256]; config_format_tiles(&c, was, 256); config_format_tiles(&g_saved, is, 256);
    printf("Settings: tiles were %s, after a click on F: %s\n", was, is);
} return 0; }
