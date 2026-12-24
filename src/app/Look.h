// Look: which of the themes fits a view right now.
#pragma once
#import <AppKit/AppKit.h>
#include "theme.h"

static inline int look_of_appearance(NSAppearance *appearance) {
    NSAppearanceName best = [appearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]];
    int dark = [best isEqualToString:NSAppearanceNameDarkAqua] ? LOOK_DARK : 0;
    return dark | (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast ? LOOK_CONTRAST : 0);
}

static inline int look_of_view(NSView *view) { return look_of_appearance(view.effectiveAppearance); }

static inline NSColor *ns_color(color_t c) {
    return [NSColor colorWithSRGBRed:(c >> 16 & 255) / 255.0 green:(c >> 8 & 255) / 255.0 blue:(c & 255) / 255.0 alpha:(c >> 24) / 255.0];
}
