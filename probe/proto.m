// proto: an item like ours, to see what macOS makes of it.
//   proto label <0-6>      ways to give it a name for VoiceOver
//   proto light <0-4>      ways to look pressed
//   proto tip <0-2>        ways to have a tooltip
//   proto track              says when the mouse comes, moves and goes, and shows a tooltip of its own kind
//   proto session          macOS 27's own way: says when a session begins and ends
//   proto signals <s>      everything that might tell whether the menu bar can be seen
#import <AppKit/AppKit.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#include <dlfcn.h>

static void say(NSString *s);
@interface Inner : NSView <NSViewToolTipOwner>
@property int says;
@end
@implementation Inner
- (NSView *)hitTest:(NSPoint)p { return nil; }
- (BOOL)isAccessibilityElement { return YES; }
- (NSAccessibilityRole)accessibilityRole { return NSAccessibilityStaticTextRole; }
- (id)accessibilityValue { return @"INNER VALUE"; }
- (void)mouseEntered:(NSEvent *)e { say(@"mouse entered"); }
- (void)mouseMoved:(NSEvent *)e { static int n; if (n++ < 3) say(@"mouse moved"); }
- (void)mouseExited:(NSEvent *)e { say(@"mouse left"); }
- (void)drawRect:(NSRect)r { [NSColor.systemBlueColor setFill]; NSRectFill(NSInsetRect(self.bounds, 6, 6)); }
- (NSString *)view:(NSView *)v stringForToolTip:(NSToolTipTag)t point:(NSPoint)p userData:(void *)d { return @"TOOLTIP BY RECT"; }
@end

@interface Owner : NSObject
@end
static NSStatusItem *g_item;
static Inner *g_inner;
static double g_start;
static NSPanel *g_panel;
static void say(NSString *s) { printf("%6.1f  %s\n", CACurrentMediaTime() - g_start, s.UTF8String); }

@implementation Owner
- (BOOL)respondsToSelector:(SEL)a {  // so that the log says which methods macOS looks for
    static NSMutableSet *asked; if (!asked) asked = [NSMutableSet set];
    NSString *n = NSStringFromSelector(a);
    BOOL yes = [super respondsToSelector:a];
    if (([n containsString:@"xpanded"] || [n containsString:@"ession"]) && ![asked containsObject:n]) { [asked addObject:n]; say([NSString stringWithFormat:@"macOS asks for -%@: %d", n, yes]); }
    return yes;
}
- (void)clicked:(id)sender { say([NSString stringWithFormat:@"clicked, event %ld", (long)NSApp.currentEvent.type]); }
- (void)show { 
    g_panel = [[NSPanel alloc] initWithContentRect:NSMakeRect(500, 400, 200, 200) styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:NO];
    g_panel.level = NSPopUpMenuWindowLevel; g_panel.backgroundColor = NSColor.systemOrangeColor; [g_panel makeKeyAndOrderFront:nil];
}
- (void)statusItem:(NSStatusItem *)i didBeginExpandedInterfaceSession:(id)s { say(@"session began"); [self show]; }
- (void)statusItemDidEndExpandedInterfaceSession:(NSStatusItem *)i animated:(BOOL)a { say(@"session ended"); [g_panel orderOut:nil]; }
@end

static NSString *windows(void) {
    NSArray *list = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
    NSMutableString *s = [NSMutableString string];
    for (NSDictionary *w in list) {
        int layer = [w[@"kCGWindowLayer"] intValue];
        if (layer != 24 && layer != 25) continue;
        NSDictionary *b = w[@"kCGWindowBounds"];
        [s appendFormat:@" %@/%@@%d,%d,%dx%d", w[@"kCGWindowOwnerName"], w[@"kCGWindowName"], [b[@"X"] intValue], [b[@"Y"] intValue], [b[@"Width"] intValue], [b[@"Height"] intValue]];
    }
    return s;
}

static NSString *signals(void) {
    NSWindow *w = g_item.button.window;
    NSScreen *s = NSScreen.screens[0];
    typedef int (*conn_t)(void); typedef uint64_t (*space_t)(int); typedef int (*type_t)(int, uint64_t);
    static conn_t conn; static space_t active; static type_t type;
    if (!conn) { conn = (conn_t)dlsym(RTLD_DEFAULT, "CGSMainConnectionID"); active = (space_t)dlsym(RTLD_DEFAULT, "CGSGetActiveSpace"); type = (type_t)dlsym(RTLD_DEFAULT, "CGSSpaceGetType"); }
    return [NSString stringWithFormat:@"seen=%d screen=%d active-space=%d frame=%.0f,%.0f top-free=%.0f options=0x%lx space-type=%d%@",
        (w.occlusionState & NSWindowOcclusionStateVisible) != 0, w.screen != nil, w.onActiveSpace, w.frame.origin.x, w.frame.origin.y, NSMaxY(s.frame) - NSMaxY(s.visibleFrame),
        (unsigned long)NSApp.currentSystemPresentationOptions, conn && active && type ? type(conn(), active(conn())) : -1, windows()];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        setvbuf(stdout, NULL, _IOLBF, 0);
        g_start = CACurrentMediaTime();
        [NSApplication sharedApplication];
        NSApp.activationPolicy = NSApplicationActivationPolicyAccessory;
        NSString *what = argc > 1 ? @(argv[1]) : @"";
        int mode = argc > 2 ? atoi(argv[2]) : 0;
        static Owner *owner;
        owner = [Owner new];
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:80];
        NSStatusBarButton *b = g_item.button;
        g_inner = [[Inner alloc] initWithFrame:b.bounds];
        g_inner.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        [b addSubview:g_inner];
        b.target = owner;
        b.action = @selector(clicked:);
        double life = 12;
        if ([what isEqual:@"label"]) {
            if (mode == 1) b.accessibilityLabel = @"LABEL";
            if (mode == 2) b.accessibilityLabel = @"LABEL", b.accessibilityValue = @"VALUE";
            if (mode == 3) b.accessibilityTitle = @"TITLE";
            if (mode == 4) b.accessibilityHelp = @"HELP";
            if (mode == 5) b.accessibilityChildren = @[g_inner];
            if (mode == 6) b.cell.accessibilityLabel = @"CELL LABEL", b.cell.accessibilityValue = @"CELL VALUE";
        } else if ([what isEqual:@"light"]) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                if (mode == 0) [b highlight:YES];
                if (mode == 1) b.state = NSControlStateValueOn;
                if (mode == 2 || mode == 3) if (![g_item respondsToSelector:NSSelectorFromString(mode == 2 ? @"setButtonHighlighted:" : @"_setNavigationHighlight:")]) { puts("no such method"); return; }
                if (mode == 2) ((void (*)(id, SEL, BOOL))objc_msgSend)(g_item, NSSelectorFromString(@"setButtonHighlighted:"), YES);
                if (mode == 3) ((void (*)(id, SEL, BOOL))objc_msgSend)(g_item, NSSelectorFromString(@"_setNavigationHighlight:"), YES);
                if (mode == 4) {
                    b.wantsLayer = YES;
                    CALayer *l = [CALayer layer];
                    l.frame = NSInsetRect(b.bounds, 0, 2); l.cornerRadius = 9; l.backgroundColor = [NSColor colorWithWhite:0 alpha:0.18].CGColor;
                    g_inner.wantsLayer = YES;
                    [g_inner.layer insertSublayer:l atIndex:0];
                }
                say([NSString stringWithFormat:@"light %d is on", mode]);
            });
        } else if ([what isEqual:@"tip"]) {
            if (mode == 0) [b addToolTipRect:b.bounds owner:g_inner userData:NULL];
            if (mode == 1) b.toolTip = @"TOOLTIP OF THE BUTTON";
            if (mode == 2) g_inner.toolTip = @"TOOLTIP INSIDE";
            life = 14;
        } else if ([what isEqual:@"track"]) {
            [g_inner addTrackingArea:[[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:g_inner userInfo:nil]];
            b.toolTip = @"TOOLTIP OF THE BUTTON";
            life = 20;
        } else if ([what isEqual:@"session"]) {
            if ([g_item respondsToSelector:NSSelectorFromString(@"setExpandedInterfaceDelegate:")]) [g_item setValue:owner forKey:@"expandedInterfaceDelegate"];
            else puts("not on this macOS");
            life = 20;
        } else if ([what isEqual:@"signals"]) {
            life = mode;
            for (NSNotificationName n in @[NSWorkspaceActiveSpaceDidChangeNotification, NSWorkspaceDidActivateApplicationNotification])
                [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:n object:nil queue:nil usingBlock:^(NSNotification *x) { say([n stringByAppendingFormat:@": %@", signals()]); }];
            [NSNotificationCenter.defaultCenter addObserverForName:NSApplicationDidChangeScreenParametersNotification object:nil queue:nil usingBlock:^(NSNotification *x) { say(@"screen parameters"); }];
            [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidChangeOcclusionStateNotification object:b.window queue:nil usingBlock:^(NSNotification *x) { say(@"occlusion"); }];
            [NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidMoveNotification object:b.window queue:nil usingBlock:^(NSNotification *x) { say(@"moved"); }];
            __block NSString *last = @"";
            [NSTimer scheduledTimerWithTimeInterval:0.25 repeats:YES block:^(NSTimer *t) {
                NSString *is = signals();
                if (![is isEqual:last]) say(is);
                last = is;
            }];
        }
        [NSTimer scheduledTimerWithTimeInterval:life repeats:NO block:^(NSTimer *t) { exit(0); }];
        [NSApp run];
    }
    return 0;
}
