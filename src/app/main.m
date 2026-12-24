// Stats Lite: puts the engine, the menu bar item, the panel and the settings together, and
// tells the engine when nobody can see them.
#import <AppKit/AppKit.h>
#import <UserNotifications/UserNotifications.h>

#include <libkern/OSThermalNotification.h>
#include <notify.h>
#include <stdatomic.h>
#include <sys/sysctl.h>
#include <sys/time.h>

#import "PanelWindow.h"
#import "Preferences.h"
#import "SettingsWindow.h"
#import "StatusItem.h"
#include "engine.h"

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate, StatusItemDelegate, PanelWindowDelegate, UNUserNotificationCenterDelegate>
@end

static StatusItem *g_item;
static PanelWindow *g_panel;
static _Atomic int g_seen, g_open;  // for the engine's thread: is the item visible, is the panel open

// ---- What the engine has to say, on its thread -----------------------------------------
static int open_page(void) { return g_panel ? g_panel.page : -1; }

static void updated(void) {
    @autoreleasepool {
        if (g_seen) [g_item draw];
        if (g_open) dispatch_async(dispatch_get_main_queue(), ^{ [g_panel refresh]; });
    }
}

static int page_of_alert(alert_t a) {
    static const int page[A_COUNT] = {[A_CPU] = M_CPU, [A_MEMORY] = M_MEMORY, [A_DISK] = M_DISK, [A_BATTERY] = M_POWER, [A_HEAT] = M_CPU};
    return page[a];
}

static void alert(alert_t kind, const char *title, const char *text) {
    @autoreleasepool {
        UNMutableNotificationContent *c = [UNMutableNotificationContent new];
        c.title = @(title);
        c.body = @(text) ?: @"";
        c.sound = UNNotificationSound.defaultSound;
        c.userInfo = @{@"page": @(page_of_alert(kind))};
        // One of a kind: a new one replaces what is still in Notification Center.
        UNNotificationRequest *r = [UNNotificationRequest requestWithIdentifier:[NSString stringWithFormat:@"alert.%d", (int)kind] content:c trigger:nil];
        [UNUserNotificationCenter.currentNotificationCenter addNotificationRequest:r withCompletionHandler:nil];
    }
}

// ----------------------------------------------------------------------------------------
@implementation AppDelegate {
    SettingsWindow *_settings;
    int _pressure;  // token
    BOOL _screensAsleep, _systemAsleep, _inactive, _locked, _barHidden;
}

static NSString *history_path(void) {  // by bundle ID, so that a test build keeps its own
    NSString *folder = [[NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES).firstObject
        stringByAppendingPathComponent:NSBundle.mainBundle.bundleIdentifier ?: @"dev.statslite.app"] copy];
    if (!folder) return nil;  // the history stays in memory
    [NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
    return [folder stringByAppendingPathComponent:@"history"];
}

static struct timeval started(pid_t pid) {
    struct kinfo_proc p = {0};
    size_t size = sizeof p;
    sysctl((int[]){CTL_KERN, KERN_PROC, KERN_PROC_PID, pid}, 4, &p, &size, NULL, 0);
    return p.kp_proc.p_starttime;
}

// An older copy that still runs, mostly the last version when a new one was opened right from the
// download, makes way: two would mean two items, and only the first can write the history.
static void take_over(void) {
    pid_t me = getpid();
    struct timeval mine = started(me);
    for (NSRunningApplication *other in [NSRunningApplication runningApplicationsWithBundleIdentifier:NSBundle.mainBundle.bundleIdentifier ?: @""]) {
        pid_t pid = other.processIdentifier;
        if (pid == me || pid <= 0) continue;
        // From the kernel: AppKit has no date for a copy started from a shell. Of two that began
        // together only one may go, or both would.
        struct timeval its = started(pid);
        if (timercmp(&its, &mine, >) || (timercmp(&its, &mine, ==) && pid > me)) continue;
        [other terminate];
        for (int i = 0; i < 60 && kill(pid, 0) == 0; i++) usleep(50000);  // three seconds at most
    }
}

- (void)applicationDidFinishLaunching:(NSNotification *)n {
    config_t config;
    take_over();
    preferences_load(&config);
    engine_init(&config, history_path().fileSystemRepresentation, (engine_events_t){updated, alert});
    g_item = [StatusItem new];
    g_item.delegate = self;
    [self observe];
    [self conditionsChanged:nil];
    [self tellEngine];
    engine_start();
    if (config.alerts) {  // asks only once ever, and mostly the settings have done so
        UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
        center.delegate = self;
        [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound completionHandler:^(BOOL granted, NSError *error) {}];
    }
}

- (void)applicationWillTerminate:(NSNotification *)n { engine_close(); }

// Opened again while it runs: the way in when the notch hides the item.
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    [self showSettings:nil];
    return NO;
}

// Never on screen, but without it the keyboard shortcuts do nothing in the settings. Not at
// launch: a main menu makes AppKit load Writing Tools, SwiftUI and 400 other libraries.
- (void)addMenu {
    if (NSApp.mainMenu) return;
    NSMenu *bar = [NSMenu new], *app = [NSMenu new];
    [app addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","];
    [app addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    [app addItemWithTitle:@"Quit Stats Lite" action:@selector(terminate:) keyEquivalent:@"q"];
    [bar addItemWithTitle:@"" action:nil keyEquivalent:@""].submenu = app;
    NSApp.mainMenu = bar;
}

// ---- Who can see us --------------------------------------------------------------------
- (void)observe {
    NSNotificationCenter *workspace = NSWorkspace.sharedWorkspace.notificationCenter, *local = NSNotificationCenter.defaultCenter;
    for (NSNotificationName name in @[NSWorkspaceScreensDidSleepNotification, NSWorkspaceScreensDidWakeNotification, NSWorkspaceWillSleepNotification,
                                      NSWorkspaceDidWakeNotification, NSWorkspaceSessionDidResignActiveNotification, NSWorkspaceSessionDidBecomeActiveNotification])
        [workspace addObserver:self selector:@selector(surroundingsChanged:) name:name object:nil];
    for (NSNotificationName name in @[@"com.apple.screenIsLocked", @"com.apple.screenIsUnlocked"])
        // At once: by default these wait while another app is active, and "unlocked" would be missing.
        [NSDistributedNotificationCenter.defaultCenter addObserver:self selector:@selector(surroundingsChanged:) name:name object:nil
                                                suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
    [workspace addObserver:self selector:@selector(displayOptionsChanged:) name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
    [local addObserver:self selector:@selector(screensRearranged:) name:NSApplicationDidChangeScreenParametersNotification object:nil];
    if (@available(macOS 27, *)) {
        [workspace addObserver:self selector:@selector(spaceChanged:) name:NSWorkspaceActiveSpaceDidChangeNotification object:nil];
        [self lookForMenuBarIn:30];  // when opened at login we may be here before it is
    }
    // Unlike NSProcessInfo's thermal state this tells "warm" from "macOS slows it down".
    notify_register_dispatch(kOSThermalNotificationPressureLevelName, &_pressure, dispatch_get_main_queue(), ^(int token) { [self conditionsChanged:nil]; });
    [local addObserver:self selector:@selector(conditionsChanged:) name:NSProcessInfoPowerStateDidChangeNotification object:nil];
}

- (void)surroundingsChanged:(NSNotification *)n {
    NSString *name = n.name;
    if ([name isEqual:NSWorkspaceScreensDidSleepNotification]) _screensAsleep = YES;
    else if ([name isEqual:NSWorkspaceScreensDidWakeNotification]) _screensAsleep = NO;
    else if ([name isEqual:NSWorkspaceWillSleepNotification]) _systemAsleep = YES;
    else if ([name isEqual:NSWorkspaceDidWakeNotification]) _systemAsleep = NO;
    else if ([name isEqual:NSWorkspaceSessionDidResignActiveNotification]) _inactive = YES;
    else if ([name isEqual:NSWorkspaceSessionDidBecomeActiveNotification]) _inactive = NO;
    else _locked = [name isEqual:@"com.apple.screenIsLocked"];
    if (_inactive || _locked) [g_panel dismiss];
    if (@available(macOS 27, *)) [self lookForMenuBarIn:2];
    [self tellEngine];
}

- (void)tellEngine {
    BOOL away = _screensAsleep || _systemAsleep || _inactive || _locked;
    g_open = open_page() >= 0;
    g_seen = !away && g_item.visible;
    engine_watch(!away && (g_item.visible || open_page() >= 0), away ? -1 : open_page());
}

// Since macOS 27 an item is not told that the menu bar hides, in full screen or always.
// Its window is missing from the screen then. Nothing says when it shows again for a moment, under
// the mouse, so the tiles do not stop: they take their time, as in Low Power Mode.
- (void)spaceChanged:(NSNotification *)n { [self lookForMenuBarIn:2]; }  // once it has moved in or out

- (void)lookForMenuBarIn:(NSTimeInterval)delay {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(lookForMenuBar) object:nil];
    [self performSelector:@selector(lookForMenuBar) withObject:nil afterDelay:delay];
}

- (void)lookForMenuBar {
    if (_screensAsleep || _systemAsleep || _inactive || _locked) return;  // looks again when somebody is back
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
    BOOL there = !list;
    for (NSDictionary *w in (__bridge NSArray *)list) there |= [w[(__bridge id)kCGWindowLayer] intValue] == kCGMainMenuWindowLevel;
    if (list) CFRelease(list);
    if (!there) [self lookForMenuBarIn:60];  // the setting that hides it can be turned off, and nothing says that either
    if (there != _barHidden) return;
    _barHidden = !there;
    [self conditionsChanged:nil];
}

- (void)conditionsChanged:(NSNotification *)n {
    uint64_t pressure = 0;
    if (_pressure) notify_get_state(_pressure, &pressure);
    engine_conditions(_barHidden || NSProcessInfo.processInfo.lowPowerModeEnabled, (int)MIN(pressure, 3));
}

- (void)displayOptionsChanged:(NSNotification *)n {
    [g_item rebuild];
    [g_panel refresh];
}

- (void)screensRearranged:(NSNotification *)n {
    [g_panel dismiss];
    // A new display gets its menu bar, and with it a copy of the item, a moment later.
    [NSObject cancelPreviousPerformRequestsWithTarget:g_item selector:@selector(rebuild) object:nil];
    [g_item performSelector:@selector(rebuild) withObject:nil afterDelay:2];
}

// ---- The menu bar item -----------------------------------------------------------------
- (void)statusItemVisibilityChanged:(StatusItem *)item { [self tellEngine]; }

- (void)statusItem:(StatusItem *)item clickedMetric:(int)metric {
    // Whoever clicks is there. Notices about locking are not an official part of macOS, and
    // without this one that went missing would leave the tiles standing still.
    _screensAsleep = _systemAsleep = _inactive = _locked = NO;
    int page = metric == M_TEMPERATURE ? M_CPU : metric == M_BATTERY ? M_POWER : metric;
    if (open_page() == page) [g_panel dismiss];
    else [self openPage:page];
}

- (NSMenu *)menuForStatusItem:(StatusItem *)item {
    [g_panel dismiss];
    NSMenu *menu = [NSMenu new];
    [menu addItemWithTitle:@"Settings…" action:@selector(showSettings:) keyEquivalent:@","].target = self;
    [menu addItem:NSMenuItem.separatorItem];
    [menu addItemWithTitle:@"Quit Stats Lite" action:@selector(terminate:) keyEquivalent:@"q"].target = NSApp;
    return menu;
}

// ---- The panel -------------------------------------------------------------------------
// Made when it is first wanted: its glass background brings in SwiftUI and hundreds of other
// libraries, more than a megabyte that a menu bar item can do without.
- (void)openPage:(int)page {
    if (!g_panel) {
        g_panel = [PanelWindow new];
        g_panel.pageDelegate = self;
    }
    [g_panel openPage:page under:g_item.button];
}

- (void)panelTurnedPage:(PanelWindow *)panel {
    [self tellEngine];
    [self showHighlight];
    // A click highlights the button only while the mouse is down, and its tracking loop has
    // the last word. This waits for the loop to be over.
    [self performSelector:@selector(showHighlight) withObject:nil afterDelay:0 inModes:@[NSDefaultRunLoopMode]];
}

- (void)showHighlight { g_item.pressed = open_page() >= 0; }

- (void)panelWantsSettings:(PanelWindow *)panel { [self showSettings:nil]; }

// ---- Settings --------------------------------------------------------------------------
- (void)showSettings:(id)sender {
    [g_panel dismiss];
    [self addMenu];
    if (!_settings) {
        _settings = [[SettingsWindow alloc] initWithChange:^{
            [g_item rebuild];
            config_t c = engine_lock()->config;
            engine_unlock();
            if (c.alerts) UNUserNotificationCenter.currentNotificationCenter.delegate = self;
        }];
        _settings.delegate = self;
    }
    [NSApp activateIgnoringOtherApps:YES];
    [_settings makeKeyAndOrderFront:nil];
}

- (void)windowWillClose:(NSNotification *)n {  // rarely needed, so not kept
    dispatch_async(dispatch_get_main_queue(), ^{ self->_settings = nil; });
}

// ---- Notifications ---------------------------------------------------------------------
- (void)userNotificationCenter:(UNUserNotificationCenter *)center willPresentNotification:(UNNotification *)n
         withCompletionHandler:(void (^)(UNNotificationPresentationOptions))done {
    done(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList | UNNotificationPresentationOptionSound);
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center didReceiveNotificationResponse:(UNNotificationResponse *)response
         withCompletionHandler:(void (^)(void))done {
    int page = [response.notification.request.content.userInfo[@"page"] intValue];
    dispatch_async(dispatch_get_main_queue(), ^{
        [self openPage:page];
        done();
    });
}
@end

int main(void) {
    @autoreleasepool {
        AppDelegate *delegate = [AppDelegate new];
        NSApplication.sharedApplication.delegate = delegate;
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp run];
    }
    return 0;
}
