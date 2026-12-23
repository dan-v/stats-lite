// Look: which of the themes fits a view right now.
#import <AppKit/AppKit.h>
#include "theme.h"

static inline int look_of_view(NSView *view) {
    NSAppearanceName best = [view.effectiveAppearance bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]];
    int dark = [best isEqualToString:NSAppearanceNameDarkAqua] ? LOOK_DARK : 0;
    return dark | (NSWorkspace.sharedWorkspace.accessibilityDisplayShouldIncreaseContrast ? LOOK_CONTRAST : 0);
}
