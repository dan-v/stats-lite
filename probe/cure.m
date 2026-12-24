// A library that is put into our app for a test, to try from outside what brings an item back that
// macOS 27 does not show: USR1 hides and shows it, USR2 changes its width, WINCH has the button
// drawn again, PROF brings its window to the front, XCPU shows and hides the button, XFSZ gives the
// button a picture for a moment, IO moves the layer. URG does nothing, to compare with.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <signal.h>
static NSMutableArray *g_keep;
static NSWindow *window(void) {
    for (NSWindow *w in NSApp.windows) if ([w.className isEqual:@"NSStatusBarWindow"] && w.screen) return w;
    return nil;
}
static NSStatusItem *item(void) {
    @try { return [window() valueForKey:@"statusItem"]; } @catch (id e) { return nil; }
}
static NSButton *button(NSView *v) {
    if ([v isKindOfClass:NSButton.class]) return (NSButton *)v;
    for (NSView *s in v.subviews) { NSButton *b = button(s); if (b) return b; }
    return nil;
}
static void later(void (^what)(void)) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), what); }
static void on(int sig, void (^what)(void)) {
    signal(sig, SIG_IGN);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, sig, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(s, what);
    dispatch_resume(s);
    [g_keep addObject:s];
}
__attribute__((constructor)) static void begin(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        g_keep = [NSMutableArray array];
        on(SIGURG, ^{ });
        on(SIGUSR1, ^{ NSStatusItem *i = item(); i.visible = NO; later(^{ i.visible = YES; }); });
        on(SIGUSR2, ^{ NSStatusItem *i = item(); CGFloat w = i.length; i.length = w + 1; later(^{ i.length = w; }); });
        on(SIGWINCH, ^{ button(window().contentView).needsDisplay = YES; });
        on(SIGPROF, ^{ [window() orderFrontRegardless]; });
        on(SIGXCPU, ^{ NSButton *b = button(window().contentView); b.hidden = YES; later(^{ b.hidden = NO; }); });
        on(SIGXFSZ, ^{ NSButton *b = button(window().contentView); b.image = [NSImage imageWithSize:NSMakeSize(8, 8) flipped:NO drawingHandler:^BOOL(NSRect r) { [NSColor.redColor set]; NSRectFill(r); return YES; }]; later(^{ b.image = nil; }); });
        on(SIGHUP, ^{ NSLog(@"cure: item %@, length %g, button %@", item(), item().length, button(window().contentView)); });
    });
}
