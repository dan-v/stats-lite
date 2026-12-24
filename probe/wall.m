// wall <screen> <white 0..1>: gives that screen a wallpaper of one gray, and says what it had
#import <AppKit/AppKit.h>
int main(int argc, char **argv) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSArray<NSScreen *> *screens = NSScreen.screens;
        unsigned long i = argc > 1 ? strtoul(argv[1], NULL, 10) : 0;
        if (argc < 3 || i >= screens.count) return printf("%lu screens\n", screens.count), 1;
        double gray = atof(argv[2]);
        NSBitmapImageRep *r = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:640 pixelsHigh:400 bitsPerSample:8 samplesPerPixel:3 hasAlpha:NO isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithBitmapImageRep:r];
        [[NSColor colorWithDeviceWhite:gray alpha:1] set];
        NSRectFill(NSMakeRect(0, 0, 640, 400));
        [NSGraphicsContext restoreGraphicsState];
        NSString *path = [NSString stringWithFormat:@"%@/wall-%lu-%.0f.png", NSTemporaryDirectory(), i, gray * 100];
        [[r representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
        NSError *e = nil;
        NSURL *was = [NSWorkspace.sharedWorkspace desktopImageURLForScreen:screens[i]];
        BOOL ok = [NSWorkspace.sharedWorkspace setDesktopImageURL:[NSURL fileURLWithPath:path] forScreen:screens[i] options:@{} error:&e];
        printf("screen %lu at %.0f %.0f: %s, was %s%s\n", i, screens[i].frame.origin.x, screens[i].frame.origin.y, ok ? "set" : "not set", was.lastPathComponent.UTF8String ?: "-", e ? e.localizedDescription.UTF8String : "");
        [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
    }
    return 0;
}
