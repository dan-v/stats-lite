// second: gives this Mac another display, made of nothing, until it is killed.
//   second <width> <height> <2 for retina> <x> <y>     points; x and y: where its top left corner goes
// Private classes of CoreGraphics, asked for by name.
#import <AppKit/AppKit.h>

@interface CGVirtualDisplayDescriptor : NSObject
@property (nonatomic, retain) dispatch_queue_t queue;
@property (nonatomic, retain) NSString *name;
@property (nonatomic) CGPoint whitePoint, bluePrimary, greenPrimary, redPrimary;
@property (nonatomic) unsigned int maxPixelsHigh, maxPixelsWide, serialNum, productID, vendorID;
@property (nonatomic) CGSize sizeInMillimeters;
@end
@interface CGVirtualDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned int)w height:(unsigned int)h refreshRate:(double)r;
@end
@interface CGVirtualDisplaySettings : NSObject
@property (nonatomic) unsigned int hiDPI;
@property (nonatomic, retain) NSArray *modes;
@end
@interface CGVirtualDisplay : NSObject
@property (nonatomic, readonly) CGDirectDisplayID displayID;
- (instancetype)initWithDescriptor:(id)d;
- (BOOL)applySettings:(id)s;
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 6) return 2;
        unsigned w = atoi(argv[1]), h = atoi(argv[2]), scale = atoi(argv[3]);
        CGVirtualDisplayDescriptor *d = [NSClassFromString(@"CGVirtualDisplayDescriptor") new];
        if (!d) return puts("no such class"), 1;
        d.queue = dispatch_get_main_queue();
        d.name = @"Second";
        d.maxPixelsWide = w * scale, d.maxPixelsHigh = h * scale;
        d.sizeInMillimeters = CGSizeMake(w * 0.2, h * 0.2);
        d.whitePoint = CGPointMake(0.3125, 0.3291), d.redPrimary = CGPointMake(0.6797, 0.3203);
        d.greenPrimary = CGPointMake(0.2559, 0.6983), d.bluePrimary = CGPointMake(0.1494, 0.0557);
        d.vendorID = 0x3456, d.productID = 0x1234, d.serialNum = 1;
        CGVirtualDisplay *display = [[NSClassFromString(@"CGVirtualDisplay") alloc] initWithDescriptor:d];
        CGVirtualDisplaySettings *s = [NSClassFromString(@"CGVirtualDisplaySettings") new];
        s.hiDPI = scale == 2;
        s.modes = @[[[NSClassFromString(@"CGVirtualDisplayMode") alloc] initWithWidth:w height:h refreshRate:60]];
        printf("display %u, settings %d\n", display.displayID, [display applySettings:s]);
        if (!display.displayID) return 1;
        fflush(stdout);
        [NSThread sleepForTimeInterval:1];
        CGDisplayConfigRef c;
        CGError e = CGBeginDisplayConfiguration(&c);
        if (!e) e = CGConfigureDisplayOrigin(c, display.displayID, atoi(argv[4]), atoi(argv[5]));
        if (!e) e = CGCompleteDisplayConfiguration(c, kCGConfigureForSession);
        CGRect r = CGDisplayBounds(display.displayID);
        CGDisplayModeRef m = CGDisplayCopyDisplayMode(display.displayID);
        printf("placed %d: %.0f %.0f, %.0fx%.0f, %zu pixels wide\n", e, r.origin.x, r.origin.y, r.size.width, r.size.height, m ? CGDisplayModeGetPixelWidth(m) : 0);
        fflush(stdout);
        [NSRunLoop.mainRunLoop run];
    }
    return 0;
}
