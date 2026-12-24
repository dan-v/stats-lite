// early <width> <changes> <gap ms> <from ms> [variable]: a layer item, <width> wide, that is changed
// <changes> times, <gap> apart, beginning <from> after it was made. Does a change while macOS 27 lets
// the item appear leave it missing? With "variable" the width is set only then, as our app does.
//   what may change, by bits in WHAT: 1 the frame shown  2 the surface  4 the width, to the same  8 the
//   tooltip  16 the width, by one point back and forth
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#define H 22
#define FRAMES 4
static NSStatusItem *g_item;
static CALayer *g_layer;
static NSView *g_view;
static double g_width;
static int g_what, g_frame;

static IOSurfaceRef surface(void) {
    size_t w = g_width * 2 * FRAMES, h = H * 2;
    IOSurfaceRef s = IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
    IOSurfaceLock(s, 0, NULL);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(IOSurfaceGetBaseAddress(s), w, h, 8, IOSurfaceGetBytesPerRow(s), srgb, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGContextClearRect(c, CGRectMake(0, 0, w, h));
    for (int i = 0; i < FRAMES; i++) CGContextSetRGBFillColor(c, 0.1, 0.3 + 0.15 * i, 0.9, 1), CGContextFillRect(c, CGRectMake((i * g_width + 2) * 2, 6, (g_width - 4) * 2, h - 12));
    CGContextRelease(c), CGColorSpaceRelease(srgb);
    IOSurfaceUnlock(s, 0, NULL);
    return s;
}
static void change(int what) {
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    if (what & 4) g_item.length = g_width;
    if (what & 16) g_item.length = g_width + (g_frame & 1);
    if (what & 2) {
        IOSurfaceRef s = surface();
        g_layer.contents = (__bridge id)s;
        CFRelease(s);
    }
    if (what & 1) g_layer.contentsRect = CGRectMake(++g_frame % FRAMES / (double)FRAMES, 0, 1.0 / FRAMES, 1);
    [CATransaction commit];
    if (what & 8) [g_item.button removeAllToolTips], [g_item.button addToolTipRect:g_item.button.bounds owner:g_view userData:NULL];
}
int main(int argc, char **argv) {
    @autoreleasepool {
        g_width = argc > 1 ? atof(argv[1]) : 60;
        int n = argc > 2 ? atoi(argv[2]) : 0;
        double gap = argc > 3 ? atof(argv[3]) / 1000 : 0.1, from = argc > 4 ? atof(argv[4]) / 1000 : 0.1;
        g_what = getenv("WHAT") ? atoi(getenv("WHAT")) : 1;
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:argc > 5 ? NSVariableStatusItemLength : g_width];
        g_item.autosaveName = @"early";
        g_view = [[NSView alloc] initWithFrame:g_item.button.bounds];
        g_view.wantsLayer = YES;
        g_view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [g_item.button addSubview:g_view];
        g_layer = [CALayer layer];
        g_layer.contentsScale = 2;
        g_layer.frame = CGRectMake(0, 0, g_width, H);
        [g_view.layer addSublayer:g_layer];
        change(argc > 5 ? 7 : 3);
        for (int i = 0; i < n; i++) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (from + i * gap) * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ change(g_what); });
        [NSTimer scheduledTimerWithTimeInterval:60 repeats:NO block:^(NSTimer *t) { exit(0); }];
        [NSApp run];
    }
    return 0;
}
