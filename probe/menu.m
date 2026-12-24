// menu: a menu bar item whose menu pops up from its action, as the app's does. What is left when the
// menu goes away without a click?
//   menu <way> <seconds>   0 as in the app   1 highlight off right after   2 the same a little later
//                          3 the same when the default mode is back        4 a mouse button that comes up
//                          5 macOS shows the menu itself: item.menu, performClick:
#import <AppKit/AppKit.h>
static NSStatusItem *g_item;
static int g_way;
static double g_start;
static NSString *g_mode = @"";
@interface T : NSObject
@end
@implementation T
- (void)say:(NSString *)s { printf("  %5.1f  %s\n", CACurrentMediaTime() - g_start, s.UTF8String); }
- (void)off { [g_item.button highlight:NO]; [self say:@"highlight off"]; }
- (void)chosen:(id)sender { [self say:@"One was chosen"]; }
- (void)clicked:(id)sender {
    NSEvent *e = NSApp.currentEvent;
    BOOL right = e.type == NSEventTypeRightMouseDown || NSEvent.pressedMouseButtons & 2;
    [self say:[NSString stringWithFormat:@"clicked, %s, event %lu", right ? "right" : "left", (unsigned long)e.type]];
    if (!right) return;
    NSMenu *m = [NSMenu new];
    [m addItemWithTitle:@"One" action:@selector(chosen:) keyEquivalent:@""].target = self;
    if (g_way == 5) {
        g_item.menu = m;
        [g_item.button performClick:nil];
        g_item.menu = nil;
        [self say:@"menu over"];
        return;
    }
    [m popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSHeight(g_item.button.bounds) + 4) inView:g_item.button];
    [self say:@"menu over"];
    if (g_way == 1) [self off];
    if (g_way == 2) dispatch_async(dispatch_get_main_queue(), ^{ [self off]; });
    if (g_way == 3) [self performSelector:@selector(off) withObject:nil afterDelay:0 inModes:@[NSDefaultRunLoopMode]];
    if (g_way == 4) [NSApp postEvent:[NSEvent mouseEventWithType:NSEventTypeRightMouseUp location:e.locationInWindow modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                                   windowNumber:g_item.button.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0] atStart:YES];
}
@end
extern double CACurrentMediaTime(void);
int main(int argc, char **argv) {
    @autoreleasepool {
        g_way = atoi(argv[1]);
        setvbuf(stdout, NULL, _IOLBF, 0);
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        [NSApp finishLaunching];
        g_start = CACurrentMediaTime();
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:70];
        T *t = [T new];
        g_item.button.title = [NSString stringWithFormat:@"way %d", g_way];
        g_item.button.target = t;
        g_item.button.action = @selector(clicked:);
        [g_item.button sendActionOn:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown];
        NSTimer *timer = [NSTimer timerWithTimeInterval:0.25 repeats:YES block:^(NSTimer *x) {
            NSString *now = [NSString stringWithFormat:@"%@, highlighted %d", NSRunLoop.currentRunLoop.currentMode, g_item.button.isHighlighted];
            if (![now isEqual:g_mode]) [t say:g_mode = now];
            if (CACurrentMediaTime() - g_start > atof(argv[2])) exit(0);
        }];
        [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
        [NSRunLoop.mainRunLoop addTimer:timer forMode:NSEventTrackingRunLoopMode];
        [NSApp run];
    }
    return 0;
}
