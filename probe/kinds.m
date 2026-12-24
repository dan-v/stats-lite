// kinds <kind> <seconds>: one menu bar item of a kind. Which of them does macOS 27 leave out of the
// menu bar, with a window server that never comes to rest?
//   0 a text that stays    1 a picture that stays    2 a text that changes every 2 seconds
//   3 a layer that stays   4 a layer over an IOSurface whose frame changes every 2 seconds, as in our app
//   5 as 4, from another thread   6 a picture that changes every 2 seconds
// Signals try to help: USR1 hides and shows it, USR2 changes its width, INFO makes a new one, WINCH
// has the button drawn again, PROF brings its window to the front.
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#include <signal.h>
#define W 60
#define H 22
#define FRAMES 4
static NSStatusItem *g_item;
static NSMutableArray *g_keep;
static int g_kind, g_frame;
static CALayer *g_layer;

static IOSurfaceRef surface(void) {
    size_t w = W * 2 * FRAMES, h = H * 2;
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
    IOSurfaceLock(s, 0, NULL);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(IOSurfaceGetBaseAddress(s), w, h, 8, IOSurfaceGetBytesPerRow(s), srgb, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGContextClearRect(c, CGRectMake(0, 0, w, h));
    for (int i = 0; i < FRAMES; i++) CGContextSetRGBFillColor(c, 0.1, 0.3 + 0.15 * i, 0.9, 1), CGContextFillRect(c, CGRectMake((i * W + 2) * 2, 6, (W - 4) * 2, h - 12));
    CGContextRelease(c), CGColorSpaceRelease(srgb);
    IOSurfaceUnlock(s, 0, NULL);
    return s;
}
static NSImage *image(int n) {
    return [NSImage imageWithSize:NSMakeSize(W - 4, 16) flipped:NO drawingHandler:^BOOL(NSRect r) { [[NSColor colorWithSRGBRed:0.1 green:0.3 + 0.15 * (n % 4) blue:0.9 alpha:1] set]; NSRectFill(r); return YES; }];
}
static NSAttributedString *text(int n) {
    return [[NSAttributedString alloc] initWithString:[NSString stringWithFormat:@"%d%%", 40 + n % 50] attributes:@{NSForegroundColorAttributeName: NSColor.systemBlueColor, NSFontAttributeName: [NSFont boldSystemFontOfSize:15]}];
}
static void step(void) {
    g_frame++;
    if (g_kind == 2) g_item.button.attributedTitle = text(g_frame);
    if (g_kind == 6) g_item.button.image = image(g_frame);
    if (g_kind != 4 && g_kind != 5) return;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    g_layer.contentsRect = CGRectMake(g_frame % FRAMES / (double)FRAMES, 0, 1.0 / FRAMES, 1);
    [CATransaction commit];
}
static void make(void) {
    g_item = [NSStatusBar.systemStatusBar statusItemWithLength:W];
    g_item.autosaveName = [NSString stringWithFormat:@"kind%d", g_kind];
    if (g_kind == 0 || g_kind == 2) g_item.button.attributedTitle = text(0);
    else if (g_kind == 1 || g_kind == 6) g_item.button.image = image(1);
    else {
        NSView *v = [[NSView alloc] initWithFrame:g_item.button.bounds];
        v.wantsLayer = YES;
        v.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [g_item.button addSubview:v];
        g_layer = [CALayer layer];
        g_layer.contents = (__bridge id)surface();
        g_layer.contentsScale = 2;
        g_layer.contentsRect = CGRectMake(0, 0, 1.0 / FRAMES, 1);
        g_layer.frame = CGRectMake(0, 0, W, H);
        [v.layer addSublayer:g_layer];
    }
}
static void on(int sig, void (^what)(void)) {
    signal(sig, SIG_IGN);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, sig, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(s, what);
    dispatch_resume(s);
    [g_keep addObject:s];
}
static void later(void (^what)(void)) { dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), what); }
int main(int argc, char **argv) {
    @autoreleasepool {
        g_kind = argc > 1 ? atoi(argv[1]) : 0;
        g_keep = [NSMutableArray array];
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        make();
        if (g_kind == 5) {
            dispatch_source_t t = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_global_queue(0, 0));
            dispatch_source_set_timer(t, DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC, 0);
            dispatch_source_set_event_handler(t, ^{ step(); });
            dispatch_resume(t);
            [g_keep addObject:t];
        } else [NSTimer scheduledTimerWithTimeInterval:2 repeats:YES block:^(NSTimer *t) { step(); }];
        on(SIGUSR1, ^{ g_item.visible = NO; later(^{ g_item.visible = YES; }); });
        on(SIGUSR2, ^{ g_item.length = W + 1; later(^{ g_item.length = W; }); });
        on(SIGINFO, ^{ [NSStatusBar.systemStatusBar removeStatusItem:g_item]; make(); });
        on(SIGWINCH, ^{ g_item.button.needsDisplay = YES; });
        on(SIGPROF, ^{ [g_item.button.window orderFrontRegardless]; });
        [NSTimer scheduledTimerWithTimeInterval:argc > 2 ? atof(argv[2]) : 60 repeats:NO block:^(NSTimer *t) { exit(0); }];
        [NSApp run];
    }
    return 0;
}
