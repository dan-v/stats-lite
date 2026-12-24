// gone <seconds>: a menu bar item with one green square, as our app makes it. Signals try to bring
// it back when macOS does not show it: USR1 hides and shows it, USR2 changes its width, INFO makes a
// new one, WINCH has the button drawn again, CONT brings the window to the front.
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#include <signal.h>
static NSStatusItem *g_item;
static NSMutableArray *g_keep;
static void make(void) {
    g_item = [NSStatusBar.systemStatusBar statusItemWithLength:60];
    g_item.autosaveName = @"gone";
    NSView *v = [[NSView alloc] initWithFrame:g_item.button.bounds];
    v.wantsLayer = YES;
    v.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [g_item.button addSubview:v];
    CALayer *l = [CALayer layer];
    l.frame = CGRectMake(2, 3, 56, 16);
    l.backgroundColor = CGColorCreateSRGB(0.2, 0.8, 0.2, 1);
    [v.layer addSublayer:l];
    [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *t) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        l.opacity = l.opacity == 1 ? 0.9 : 1;
        [CATransaction commit];
    }];
}
static void tell(void) {
    for (NSWindow *w in NSApp.windows)
        printf("    %s %ld at %.0f %.0f, %.0fx%.0f, screen %s, alpha %g, visible %d, seen %d\n", w.className.UTF8String, w.windowNumber, w.frame.origin.x, w.frame.origin.y, w.frame.size.width, w.frame.size.height,
               w.screen ? w.screen.localizedName.UTF8String : "none", w.alphaValue, w.visible, (w.occlusionState & NSWindowOcclusionStateVisible) != 0);
}
static void on(int sig, void (^what)(void)) {
    signal(sig, SIG_IGN);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, sig, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(s, what);
    dispatch_resume(s);
    [g_keep addObject:s];
}
int main(int argc, char **argv) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        g_keep = [NSMutableArray array];
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        make();
        on(SIGHUP, ^{ tell(); });
        on(SIGUSR1, ^{ g_item.visible = NO; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), ^{ g_item.visible = YES; }); });
        on(SIGUSR2, ^{ g_item.length = 61; dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), ^{ g_item.length = 60; }); });
        on(SIGINFO, ^{ [NSStatusBar.systemStatusBar removeStatusItem:g_item]; make(); });
        on(SIGWINCH, ^{ g_item.button.needsDisplay = YES; });
        on(SIGPROF, ^{ [g_item.button.window orderFrontRegardless]; });
        [NSTimer scheduledTimerWithTimeInterval:argc > 1 ? atof(argv[1]) : 60 repeats:NO block:^(NSTimer *t) { exit(0); }];
        [NSApp run];
    }
    return 0;
}
