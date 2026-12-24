// seen <picture> <right end in points> <width> <scale>: is there anything colored at the right end of that menu bar?
//   seen a.png 520 2   ->   how many of the pixels in the last 520 points of the top 24 are colored
#import <AppKit/AppKit.h>
int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 4) return 2;
        NSImage *image = [[NSImage alloc] initWithContentsOfFile:@(argv[1])];
        CGImageRef im = [image CGImageForProposedRect:NULL context:nil hints:nil];
        if (!im) return puts("no picture"), 1;
        size_t w = CGImageGetWidth(im), h = CGImageGetHeight(im), scale = atoi(argv[3]), part = atoi(argv[2]) * scale, top = 24 * scale;
        unsigned char *p = calloc(w * h, 4);
        CGColorSpaceRef s = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef c = CGBitmapContextCreate(p, w, h, 8, w * 4, s, kCGImageAlphaPremultipliedLast);
        CGContextDrawImage(c, CGRectMake(0, 0, w, h), im);
        long colored = 0, light = 0, n = 0;
        for (size_t y = 0; y < top && y < h; y++)
            for (size_t x = part < w ? w - part : 0; x < w - 40 * scale; x++) {  // without the dot at the very end
                unsigned char *q = p + (y * w + x) * 4;
                int hi = MAX(q[0], MAX(q[1], q[2])), lo = MIN(q[0], MIN(q[1], q[2]));
                colored += hi - lo > 24;
                light += (hi + lo) / 2, n++;
            }
        if (argc > 4) printf("%ld\n", n ? light / n : 0);  // how light it is there, 0 to 255
        else printf("%ld\n", colored / (long)(scale * scale));
    }
    return 0;
}
