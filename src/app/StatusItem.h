// StatusItem: the tiles in the menu bar.
#import <AppKit/AppKit.h>

@class StatusItem;

@protocol StatusItemDelegate <NSObject>
- (void)statusItem:(StatusItem *)item clickedMetric:(int)metric;
- (NSMenu *)menuForStatusItem:(StatusItem *)item;
- (void)statusItemVisibilityChanged:(StatusItem *)item;
@end

@interface StatusItem : NSObject
@property (nonatomic, weak) id<StatusItemDelegate> delegate;
@property (nonatomic, readonly) NSStatusBarButton *button;
@property (nonatomic, readonly) BOOL visible;  // the menu bar may be hidden or covered
@property (nonatomic) BOOL pressed;            // look held down, as long as the panel is open
- (void)rebuild;  // the tiles are different ones now
- (void)draw;     // show the latest readings; may be called from any thread
@end
