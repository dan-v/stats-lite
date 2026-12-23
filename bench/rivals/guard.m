// Loaded into every app that bench/rivals.py measures. The copies are throwaways, so they
// must not ask for permissions, add login items or leave anything else behind. Late in the
// warm-up it also reports whether the app's menu bar items are really on screen.
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

static void answer(NSString *class, NSString *selector, id block) {
    Method m = class_getInstanceMethod(NSClassFromString(class), NSSelectorFromString(selector));
    if (m) method_setImplementation(m, imp_implementationWithBlock(block));
}

static BOOL is_item(NSWindow *w) { return [w.className containsString:@"StatusBar"]; }

// Some open a window at launch; people would close it.
static void close_windows(void) {
    for (NSWindow *w in NSApp.windows)
        if (!is_item(w) && w.visible) [w close];
}

static void report(void) {
    int items = 0, seen = 0, windows = 0;
    for (NSWindow *w in NSApp.windows) {
        if (getenv("GUARD_VERBOSE")) fprintf(stderr, "GUARD window %s %s visible=%d occlusion=%lx\n", w.className.UTF8String, NSStringFromRect(w.frame).UTF8String, w.visible, (long)w.occlusionState);
        if (is_item(w)) {
            items++;
            seen += (w.occlusionState & NSWindowOcclusionStateVisible) != 0;
        } else if (w.visible) windows++;
    }
    int settings = (int)[NSUserDefaults.standardUserDefaults persistentDomainForName:NSBundle.mainBundle.bundleIdentifier].count;
    fprintf(stderr, "\nGUARD items=%d visible=%d windows=%d settings=%d\n", items, seen, windows, settings);
}

__attribute__((constructor)) static void begin(void) {
    for (NSString *s in @[@"initWithDelegate:queue:", @"initWithDelegate:queue:options:"]) answer(@"CBCentralManager", s, ^id(id me) { return nil; });
    for (NSString *s in @[@"requestWhenInUseAuthorization", @"requestAlwaysAuthorization"]) answer(@"CLLocationManager", s, ^(id me) {});
    answer(@"UNUserNotificationCenter", @"requestAuthorizationWithOptions:completionHandler:", ^(id me, NSUInteger options, void (^done)(BOOL, NSError *)) {
        if (done) done(NO, nil);
    });
    answer(@"SMAppService", @"registerAndReturnError:", ^BOOL(id me, NSError **error) {
        if (error) *error = [NSError errorWithDomain:NSCocoaErrorDomain code:NSFeatureUnsupportedError userInfo:nil];
        return NO;
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ close_windows(); });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ report(); });
}
