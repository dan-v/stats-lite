// ui: what a person would see and do, for a machine nobody sits at.
//   ui rights                     what macOS lets us do here
//   ui item <pid>                 x y w h of the menu bar item of a process, from the top left
//   ui tree <pid> [depth]         what VoiceOver is told: the menu bar item and the windows
//   ui windows <pid|0> [least]    windows on screen, 0: everybody's from this level on
//   ui move|click|right|hold <x> <y>
//   ui key <code>
//   ui do <pid> <action>          the first action whose name contains this, on whatever has it
#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>

static id attr(AXUIElementRef e, NSString *name) {
    CFTypeRef v = NULL;
    return AXUIElementCopyAttributeValue(e, (__bridge CFStringRef)name, &v) == kAXErrorSuccess ? CFBridgingRelease(v) : nil;
}

static CGRect frame(AXUIElementRef e) {
    CGRect r = CGRectZero;
    id p = attr(e, @"AXPosition"), s = attr(e, @"AXSize");
    if (p) AXValueGetValue((__bridge AXValueRef)p, kAXValueTypeCGPoint, &r.origin);
    if (s) AXValueGetValue((__bridge AXValueRef)s, kAXValueTypeCGSize, &r.size);
    return r;
}

static void tree(AXUIElementRef e, int depth, int most) {
    CGRect r = frame(e);
    NSMutableString *line = [NSMutableString stringWithFormat:@"%*s%@", 2 * depth, "", attr(e, @"AXRole")];
    for (NSString *name in @[@"AXSubrole", @"AXTitle", @"AXDescription", @"AXValue", @"AXHelp"]) {
        id v = attr(e, name);
        if (v && ![v isEqual:@""] && ([v isKindOfClass:NSString.class] || [v isKindOfClass:NSNumber.class])) [line appendFormat:@" %@=%@", [name substringFromIndex:2], v];
    }
    [line appendFormat:@" [%.0f %.0f %.0fx%.0f]", r.origin.x, r.origin.y, r.size.width, r.size.height];
    CFArrayRef actions = NULL;
    if (AXUIElementCopyActionNames(e, &actions) == kAXErrorSuccess && CFArrayGetCount(actions)) [line appendFormat:@" {%@}", [(__bridge NSArray *)actions componentsJoinedByString:@" "]];
    if (actions) CFRelease(actions);
    puts(line.UTF8String);
    if (depth >= most) return;
    for (id child in attr(e, @"AXChildren")) tree((__bridge AXUIElementRef)child, depth + 1, most);
}

static BOOL act(AXUIElementRef e, NSString *name, int depth) {
    CFArrayRef names = NULL;
    if (AXUIElementCopyActionNames(e, &names) == kAXErrorSuccess && names) {
        for (NSString *n in CFBridgingRelease(names))
            if ([n rangeOfString:name].location != NSNotFound) return printf("doing '%s': %d\n", n.UTF8String, AXUIElementPerformAction(e, (__bridge CFStringRef)n)), YES;
    }
    if ([attr(e, @"AXTitle") isEqual:name] || [attr(e, @"AXDescription") isEqual:name]) return printf("pressing '%s': %d\n", name.UTF8String, AXUIElementPerformAction(e, kAXPressAction)), YES;
    for (id child in attr(e, @"AXChildren")) if (depth < 14 && act((__bridge AXUIElementRef)child, name, depth + 1)) return YES;
    return NO;
}

static void post(CGEventType type, CGPoint p, CGMouseButton b) {
    CGEventRef e = CGEventCreateMouseEvent(NULL, type, p, b);
    CGEventPost(kCGHIDEventTap, e);
    CFRelease(e);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSString *what = argc > 1 ? @(argv[1]) : @"";
        if ([what isEqual:@"rights"]) {
            printf("accessibility %d, screen %d, events %d\n", AXIsProcessTrusted(), CGPreflightScreenCaptureAccess(), CGPreflightPostEventAccess());
            for (NSScreen *s in NSScreen.screens)
                printf("screen %.0fx%.0f at %.0fx, menu bar %.0f high\n", s.frame.size.width, s.frame.size.height, s.backingScaleFactor, NSMaxY(s.frame) - NSMaxY(s.visibleFrame));
        } else if ([what isEqual:@"item"] && argc > 2) {
            AXUIElementRef app = AXUIElementCreateApplication(atoi(argv[2]));
            id bar = attr(app, @"AXExtrasMenuBar");
            NSArray *items = bar ? attr((__bridge AXUIElementRef)bar, @"AXChildren") : nil;
            if (!items.count) return 1;
            CGRect r = frame((__bridge AXUIElementRef)items[0]);
            printf("%.0f %.0f %.0f %.0f\n", r.origin.x, r.origin.y, r.size.width, r.size.height);
        } else if ([what isEqual:@"tree"] && argc > 2) {
            AXUIElementRef app = AXUIElementCreateApplication(atoi(argv[2]));
            int most = argc > 3 ? atoi(argv[3]) : 4;
            id bar = attr(app, @"AXExtrasMenuBar");
            if (bar) tree((__bridge AXUIElementRef)bar, 0, most);
            else puts("no menu bar item to be seen");
            for (id w in attr(app, @"AXWindows")) tree((__bridge AXUIElementRef)w, 0, most);
        } else if ([what isEqual:@"windows"] && argc > 2) {
            NSArray *list = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
            for (NSDictionary *w in list) {
                if (atoi(argv[2]) ? [w[@"kCGWindowOwnerPID"] intValue] != atoi(argv[2]) : [w[@"kCGWindowLayer"] intValue] < (argc > 3 ? atoi(argv[3]) : 1)) continue;
                NSDictionary *b = w[@"kCGWindowBounds"];
                printf("  %s '%s' level %d at %.0f %.0f, %.0fx%.0f, alpha %.1f\n", [w[@"kCGWindowOwnerName"] UTF8String] ?: "?", [w[@"kCGWindowName"] UTF8String] ?: "", [w[@"kCGWindowLayer"] intValue],
                       [b[@"X"] doubleValue], [b[@"Y"] doubleValue], [b[@"Width"] doubleValue], [b[@"Height"] doubleValue], [w[@"kCGWindowAlpha"] doubleValue]);
            }
        } else if ([what isEqual:@"key"] && argc > 2) {
            for (int down = 1; down >= 0; down--) {
                CGEventRef e = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)atoi(argv[2]), down);
                CGEventPost(kCGHIDEventTap, e);
                CFRelease(e);
                usleep(40000);
            }
        } else if ([what isEqual:@"modifiers"] && argc > 3) {  // 1 or 0, then key codes: held or let go
            CGEventFlags flags = 0;
            for (int i = 3; i < argc; i++) {
                int key = atoi(argv[i]);
                flags |= key == 59 ? kCGEventFlagMaskControl : key == 58 ? kCGEventFlagMaskAlternate : 0;
                CGEventRef e = CGEventCreateKeyboardEvent(NULL, (CGKeyCode)key, atoi(argv[2]));
                CGEventSetFlags(e, atoi(argv[2]) ? flags : 0);
                CGEventPost(kCGHIDEventTap, e);
                CFRelease(e);
                usleep(40000);
            }
            printf("held now: %s%s\n", NSEvent.modifierFlags & NSEventModifierFlagControl ? "Control " : "", NSEvent.modifierFlags & NSEventModifierFlagOption ? "Option" : "");
        } else if ([what isEqual:@"press"] && argc > 2) {  // as VoiceOver would: the menu bar item of that process
            AXUIElementRef app = AXUIElementCreateApplication(atoi(argv[2]));
            id bar = attr(app, @"AXExtrasMenuBar");
            NSString *name = argc > 3 ? @(argv[3]) : nil;
            if (bar && name) return !act((__bridge AXUIElementRef)bar, name, 0);
            NSArray *items = bar ? attr((__bridge AXUIElementRef)bar, @"AXChildren") : nil;
            if (!items.count) return puts("nothing to press"), 1;
            printf("pressing the item: %d\n", AXUIElementPerformAction((__bridge AXUIElementRef)items[0], kAXPressAction));
        } else if ([what isEqual:@"do"] && argc > 3) {
            AXUIElementRef app = AXUIElementCreateApplication(atoi(argv[2]));
            for (id w in attr(app, @"AXWindows")) if (act((__bridge AXUIElementRef)w, @(argv[3]), 0)) return 0;
            puts("nothing to do that with");
            return 1;
        } else if (argc > 3) {
            CGPoint p = {atof(argv[2]), atof(argv[3])};
            BOOL right = [what isEqual:@"right"];
            post(kCGEventMouseMoved, (CGPoint){p.x - 3, p.y}, 0), usleep(60000);
            post(kCGEventMouseMoved, p, 0), usleep(120000);
            if ([what isEqual:@"move"]) return 0;
            post(right ? kCGEventRightMouseDown : kCGEventLeftMouseDown, p, right), usleep([what isEqual:@"hold"] ? 1500000 : 80000);
            post(right ? kCGEventRightMouseUp : kCGEventLeftMouseUp, p, right), usleep(50000);
        } else return 2;
    }
    return 0;
}
