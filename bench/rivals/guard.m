// Loaded into every app that bench/rivals.py measures. The copies are throwaways, so they
// must not ask for permissions, add login items or leave anything else behind. Late in the
// warm-up it also reports whether the app's menu bar items are really on screen. SIGUSR1, sent
// after measuring, makes it look at them for WATCH seconds, count how often the picture
// changes, and report again.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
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

static int g_updates;

static void report(int seconds) {
    int items = 0, seen = 0, windows = 0;
    for (NSWindow *w in NSApp.windows) {
        if (getenv("GUARD_VERBOSE")) fprintf(stderr, "GUARD window %s %s visible=%d occlusion=%lx\n", w.className.UTF8String, NSStringFromRect(w.frame).UTF8String, w.visible, (long)w.occlusionState);
        if (is_item(w)) {
            items++;
            seen += (w.occlusionState & NSWindowOcclusionStateVisible) != 0;
        } else if (w.visible) windows++;
    }
    fprintf(stderr, "\nGUARD items=%d visible=%d windows=%d updates=%d seconds=%d\n", items, seen, windows, g_updates, seconds);
}

// Something that is different after every update, however the app draws: the pixels of its
// views, and for layers with a picture of their own which one that is and what part of it shows.
static NSUInteger look_at_layer(CALayer *layer) {
    CGRect part = layer.contentsRect;
    NSUInteger h = (NSUInteger)(__bridge void *)layer.contents * 31 + (NSUInteger)(part.origin.x * 1e6) * 17 + (NSUInteger)(part.origin.y * 1e6);
    for (CALayer *l in layer.sublayers) h = h * 1000003 + look_at_layer(l);
    return h;
}

static NSUInteger look(void) {
    NSUInteger h = 0;
    for (NSWindow *w in NSApp.windows) {
        NSView *view = w.contentView;
        if (!is_item(w) || NSIsEmptyRect(view.bounds)) continue;
        NSBitmapImageRep *image = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
        [view cacheDisplayInRect:view.bounds toBitmapImageRep:image];
        const unsigned char *p = image.bitmapData;
        for (NSInteger i = 0; p && i < image.bytesPerRow * image.pixelsHigh; i++) h = h * 1000003 + p[i];
        h = h * 1000003 + look_at_layer(view.layer);
    }
    return h;
}

static void watch(void) {
    static dispatch_source_t timer;
    static NSUInteger last;
    static double changed, began;
    if (timer) return;
    last = look();
    began = CACurrentMediaTime();
    timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
    dispatch_source_set_timer(timer, DISPATCH_TIME_NOW, NSEC_PER_SEC / 10, NSEC_PER_SEC / 100);
    dispatch_source_set_event_handler(timer, ^{
        double now = CACurrentMediaTime();
        NSUInteger picture = look();
        if (picture != last) {
            if (now - changed > 0.45) g_updates++;  // an animation is one update
            changed = now;
        }
        last = picture;
        if (now - began < WATCH) return;
        dispatch_source_cancel(timer);
        report(WATCH);
    });
    dispatch_resume(timer);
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
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 15 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ report(0); });
    signal(SIGUSR1, SIG_IGN);
    static dispatch_source_t asked;
    asked = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGUSR1, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(asked, ^{ watch(); });
    dispatch_resume(asked);
}
