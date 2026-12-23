// SettingsWindow: what the menu bar shows, and the few other choices. Every change applies
// at once; there is nothing to confirm.
#import <AppKit/AppKit.h>

@interface SettingsWindow : NSWindow
- (instancetype)initWithChange:(void (^)(void))changed;  // called after the engine has the new config
@end
