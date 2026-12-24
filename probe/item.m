// item: what macOS tells the owner of a menu bar item about being seen.
//   item watch <seconds> [width]    an item of its own; prints what it is told whenever that changes
//   item cover hide|full <seconds>  a window in front, with a menu bar that hides itself, or in full screen
//   item api                        what NSStatusItem offers here
#import <AppKit/AppKit.h>
#import <objc/runtime.h>

static NSStatusItem *g_item;
static double g_start;

static NSString *state(void) {
    NSWindow *w = g_item.button.window;
    NSScreen *s = w.screen;
    NSRect f = w.frame, on = s ? s.frame : NSZeroRect;
    return [NSString stringWithFormat:@"seen=%d raw=0x%lx window.visible=%d item.visible=%d screen=%d right=%.0f top=%.0f size=%.0fx%.0f options=0x%lx menubar=%d %@",
        (w.occlusionState & NSWindowOcclusionStateVisible) != 0, (unsigned long)w.occlusionState, w.visible, g_item.visible, s != nil,
        NSMaxX(on) - NSMaxX(f), NSMaxY(on) - NSMaxY(f), f.size.width, f.size.height,
        (unsigned long)NSApp.currentSystemPresentationOptions, NSMenu.menuBarVisible, w.className];
}

static void watch(double seconds, double width) {
    NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
    g_item = [NSStatusBar.systemStatusBar statusItemWithLength:width];
    g_item.button.title = @"•";
    for (NSScreen *s in NSScreen.screens)
        printf("screen: notch=%d, room right of it %.0f, menu bar %.0f high\n", s.safeAreaInsets.top > 0, s.auxiliaryTopRightArea.size.width, NSMaxY(s.frame) - NSMaxY(s.visibleFrame));
    [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidChangeOcclusionStateNotification object:g_item.button.window queue:nil
        usingBlock:^(NSNotification *n) { printf("%5.1f  told: %s\n", CACurrentMediaTime() - g_start, state().UTF8String); }];
    __block NSString *last = @"";
    [NSTimer scheduledTimerWithTimeInterval:0.1 repeats:YES block:^(NSTimer *t) {
        NSString *is = state();
        if (![is isEqual:last]) printf("%5.1f  %s\n", CACurrentMediaTime() - g_start, is.UTF8String);
        last = is;
        if (CACurrentMediaTime() - g_start > seconds) exit(0);
    }];
}

static void cover(BOOL full, double seconds) {
    NSApp.activationPolicy = NSApplicationActivationPolicyRegular;
    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(300, 300, 500, 200) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskResizable backing:NSBackingStoreBuffered defer:NO];
    w.title = @"A test for Stats Lite. It closes by itself.";
    w.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
    w.releasedWhenClosed = NO;
    [NSApp activateIgnoringOtherApps:YES];
    [w makeKeyAndOrderFront:nil];
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        printf("       cover: %s, active=%d\n", full ? "full screen" : "menu bar hides itself", NSApp.active);
        if (full) [w toggleFullScreen:nil];
        else NSApp.presentationOptions = NSApplicationPresentationAutoHideMenuBar | NSApplicationPresentationAutoHideDock;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(seconds * 1e9)), dispatch_get_main_queue(), ^{
            printf("       cover: over\n");
            if (full) [w toggleFullScreen:nil];
            else NSApp.presentationOptions = NSApplicationPresentationDefault;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ exit(0); });
        });
    });
}

static void api(void) {
    printf("expandedInterfaceDelegate: %d\n", [NSStatusItem instancesRespondToSelector:NSSelectorFromString(@"setExpandedInterfaceDelegate:")]);
    printf("expandedInterfaceSession: %d\n", [NSStatusItem instancesRespondToSelector:NSSelectorFromString(@"expandedInterfaceSession")]);
    unsigned n = 0;
    Method *m = class_copyMethodList(NSStatusItem.class, &n);
    for (unsigned i = 0; i < n; i++) {
        const char *name = sel_getName(method_getName(m[i]));
        if (strcasestr(name, "expanded") || strcasestr(name, "visib") || strcasestr(name, "occlu") || strcasestr(name, "overflow") || strcasestr(name, "highlight") || strcasestr(name, "hidden")) printf("  -%s\n", name);
    }
    Protocol *p = objc_getProtocol("NSStatusItemExpandedInterfaceDelegate");
    printf("protocol: %s\n", p ? "there" : "not registered");
    for (int required = 0; p && required < 2; required++) {
        struct objc_method_description *d = protocol_copyMethodDescriptionList(p, required, YES, &n);
        for (unsigned i = 0; i < n; i++) printf("  -%s %s\n", sel_getName(d[i].name), required ? "(required)" : "");
    }
    Class c = NSClassFromString(@"NSStatusItemExpandedInterfaceSession");
    m = class_copyMethodList(c, &n);
    for (unsigned i = 0; c && i < n; i++) printf("  session -%s\n", sel_getName(method_getName(m[i])));
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        g_start = CACurrentMediaTime();
        [NSApplication sharedApplication];
        NSString *what = argc > 1 ? @(argv[1]) : @"";
        if ([what isEqual:@"api"]) return api(), 0;
        if ([what isEqual:@"watch"] && argc > 2) watch(atof(argv[2]), argc > 3 ? atof(argv[3]) : 24);
        else if ([what isEqual:@"cover"] && argc > 3) cover(!strcmp(argv[2], "full"), atof(argv[3]));
        else return 2;
        [NSApp run];
    }
    return 0;
}
