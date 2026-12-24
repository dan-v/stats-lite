// replica: how does the picture of a menu bar item get to a second display, and what does it take
// to keep it fresh there? An item whose tiles are a layer over an IOSurface, as in the app; the
// surface has frames side by side, of which one is shown. The frame changes every half second.
//   replica <way> <seconds>
//     0  only contentsRect moves (as the app does)
//     1  and the button is told to display itself
//     2  and the copies' own windows get a layer of the same surface
//     3  as 1, and the view can draw itself from the surface (drawRect), for a snapshot
#import <AppKit/AppKit.h>
#import <IOSurface/IOSurface.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include <sys/resource.h>

#define FRAMES 10
#define W 60
#define H 22
static IOSurfaceRef g_surface;
static int g_frame, g_way, g_drawn, g_appearance, g_scale = 2;
static CALayer *g_layer;
static NSMutableArray<CALayer *> *g_copies;
static NSStatusItem *g_item;

static CGRect rect(void) { return CGRectMake(g_frame / (double)FRAMES, 0, 1.0 / FRAMES, 1); }

@interface Tiles : NSView
@end
@implementation Tiles
- (NSView *)hitTest:(NSPoint)p { return nil; }
- (void)viewDidChangeEffectiveAppearance { g_appearance++; }
- (void)drawRect:(NSRect)r {
    g_drawn++;
    if (g_way != 3) return;
    CIImage *all = [CIImage imageWithIOSurface:g_surface];
    CGRect part = CGRectMake(g_frame * W * g_scale, 0, W * g_scale, H * g_scale);
    CGImageRef image = [[CIContext contextWithOptions:nil] createCGImage:all fromRect:part];
    if (image) CGContextDrawImage(NSGraphicsContext.currentContext.CGContext, NSMakeRect(0, (NSHeight(self.bounds) - H) / 2, W, H), image), CGImageRelease(image);
}
@end

static void paint(void) {
    size_t w = W * g_scale * FRAMES, h = H * g_scale;
    g_surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{(id)kIOSurfaceWidth: @(w), (id)kIOSurfaceHeight: @(h), (id)kIOSurfaceBytesPerElement: @4, (id)kIOSurfacePixelFormat: @((uint32_t)'BGRA')});
    IOSurfaceLock(g_surface, 0, NULL);
    CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(IOSurfaceGetBaseAddress(g_surface), w, h, 8, IOSurfaceGetBytesPerRow(g_surface), srgb, kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGContextClearRect(c, CGRectMake(0, 0, w, h));
    for (int i = 0; i < FRAMES; i++) {
        CGContextSetRGBFillColor(c, i % 3 == 0 ? 0.9 : 0.2, i % 3 == 1 ? 0.8 : 0.3, i % 3 == 2 ? 0.95 : 0.2, 1);
        CGContextFillRect(c, CGRectMake((i * W + 2) * g_scale, 2 * g_scale, (W - 4) * g_scale, (H - 4) * g_scale));
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
        [[NSString stringWithFormat:@"%d", i] drawAtPoint:NSMakePoint((i * W + 24) * g_scale, 2 * g_scale) withAttributes:@{NSFontAttributeName: [NSFont boldSystemFontOfSize:13 * g_scale], NSForegroundColorAttributeName: NSColor.whiteColor}];
    }
    CGContextRelease(c), CGColorSpaceRelease(srgb);
    IOSurfaceUnlock(g_surface, 0, NULL);
}

static void tell(NSView *v, int depth) {
    printf("%*s%s %.0fx%.0f layer %s, contents %s\n", 4 + 2 * depth, "", class_getName(v.class), v.bounds.size.width, v.bounds.size.height, v.layer ? class_getName(v.layer.class) : "-",
           v.layer.contents ? class_getName([v.layer.contents class]) : "-");
    for (NSView *s in v.subviews) if (depth < 5) tell(s, depth + 1);
}

static const char *look(NSView *v) { return v.effectiveAppearance.name.UTF8String ?: "-"; }

static void windows(void) {
    for (NSWindow *w in NSApp.windows)
        printf("  window %s at %.0f %.0f, %.0fx%.0f, screen %s, %gx, seen %d, look %s\n", class_getName(w.class), w.frame.origin.x, w.frame.origin.y, w.frame.size.width, w.frame.size.height,
               w.screen ? w.screen.localizedName.UTF8String : "none", w.backingScaleFactor, (w.occlusionState & NSWindowOcclusionStateVisible) != 0, look(w.contentView)), tell(w.contentView, 0);
    printf("  the button's look: %s\n", look(g_item.button));
}

static CALayer *layer_in(NSView *view) {
    CALayer *l = [CALayer layer];
    l.contents = (__bridge id)g_surface;
    l.contentsScale = g_scale;
    l.frame = CGRectMake(0, round((NSHeight(view.bounds) - H) / 2), W, H);
    [view.layer addSublayer:l];
    return l;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        g_way = argc > 1 ? atoi(argv[1]) : 0;
        double seconds = argc > 2 ? atof(argv[2]) : 20;
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        paint();
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:W];
        g_item.autosaveName = [NSString stringWithFormat:@"replica%d", g_way];
        Tiles *view = [[Tiles alloc] initWithFrame:g_item.button.bounds];
        view.wantsLayer = YES;
        view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [g_item.button addSubview:view];
        g_layer = layer_in(view);
        [NSTimer scheduledTimerWithTimeInterval:4 repeats:NO block:^(NSTimer *t) {
            windows();
            if (g_way != 2) return;
            g_copies = [NSMutableArray array];
            for (NSWindow *w in NSApp.windows) {
                if (w == g_item.button.window || ![NSStringFromClass(w.class) containsString:@"Status"]) continue;
                w.contentView.wantsLayer = YES;
                [g_copies addObject:layer_in(w.contentView)];
            }
            printf("  %lu copies have a layer of their own\n", g_copies.count);
        }];
        [NSTimer scheduledTimerWithTimeInterval:seconds - 1 repeats:NO block:^(NSTimer *t) { windows(); }];
        [NSTimer scheduledTimerWithTimeInterval:0.5 repeats:YES block:^(NSTimer *t) {
            g_frame = (g_frame + 1) % FRAMES;
            [CATransaction begin];
            [CATransaction setDisableActions:YES];
            g_layer.contentsRect = rect();
            for (CALayer *l in g_copies) l.contentsRect = rect();
            [CATransaction commit];
            if (g_way == 1 || g_way == 3) { g_item.button.needsDisplay = YES; view.needsDisplay = g_way == 3; }
        }];
        struct rusage a, b;
        getrusage(RUSAGE_SELF, &a);
        [NSTimer scheduledTimerWithTimeInterval:seconds repeats:NO block:^(NSTimer *t) { [NSApp stop:nil]; [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:0 data1:0 data2:0] atStart:YES]; }];
        [NSApp run];
        getrusage(RUSAGE_SELF, &b);
        printf("way %d: %d times drawn, %d times told of another appearance, %.2f%% of a core\n", g_way, g_drawn, g_appearance,
               100 * ((b.ru_utime.tv_sec - a.ru_utime.tv_sec + b.ru_stime.tv_sec - a.ru_stime.tv_sec) + (b.ru_utime.tv_usec - a.ru_utime.tv_usec + b.ru_stime.tv_usec - a.ru_stime.tv_usec) / 1e6) / seconds);
    }
    return 0;
}
