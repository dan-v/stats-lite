// PanelWindow: the window that opens under the menu bar item. What it shows comes from
// panel.c; this is about where it sits, when it closes, and what a click or key does.
#import <AppKit/AppKit.h>

@class PanelWindow;

@protocol PanelWindowDelegate <NSObject>
- (void)panelTurnedPage:(PanelWindow *)panel;  // also when it opens and closes
- (void)panelWantsSettings:(PanelWindow *)panel;
@end

@interface PanelWindow : NSPanel
@property (nonatomic, weak) id<PanelWindowDelegate> pageDelegate;
@property (nonatomic, readonly) int page;  // -1: closed
- (void)openPage:(int)page under:(NSView *)view;
- (void)dismiss;
- (void)refresh;  // there are new readings
@end
