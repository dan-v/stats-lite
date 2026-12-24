// mode: display modes. mode list | mode set <width> <height> <scale>, until the login ends
#include <ApplicationServices/ApplicationServices.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    CGDirectDisplayID d = CGMainDisplayID();
    const void *k[] = {kCGDisplayShowDuplicateLowResolutionModes}, *v[] = {kCFBooleanTrue};
    CFDictionaryRef o = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFArrayRef all = CGDisplayCopyAllDisplayModes(d, o);
    CGDisplayModeRef now = CGDisplayCopyDisplayMode(d);
    printf("now %zux%zu at %.0fx, %ld modes\n", CGDisplayModeGetWidth(now), CGDisplayModeGetHeight(now), (double)CGDisplayModeGetPixelWidth(now) / CGDisplayModeGetWidth(now), CFArrayGetCount(all));
    for (CFIndex i = 0; i < CFArrayGetCount(all); i++) {
        CGDisplayModeRef m = (CGDisplayModeRef)CFArrayGetValueAtIndex(all, i);
        size_t w = CGDisplayModeGetWidth(m), h = CGDisplayModeGetHeight(m), s = CGDisplayModeGetPixelWidth(m) / w;
        if (argc < 3) printf("  %zux%zu at %zux\n", w, h, s);
        else if (w == strtoul(argv[2], NULL, 10) && h == strtoul(argv[3], NULL, 10) && s == strtoul(argv[4], NULL, 10)) {
            CGDisplayConfigRef c;
            CGBeginDisplayConfiguration(&c);
            CGConfigureDisplayWithDisplayMode(c, d, m, NULL);
            return printf("set: %d\n", CGCompleteDisplayConfiguration(c, kCGConfigureForSession)), 0;
        }
    }
    return argc > 2;
}
