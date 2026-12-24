#import "StatusItem.h"

#import <QuartzCore/QuartzCore.h>
#include <os/lock.h>

#include "Look.h"
#include "engine.h"
#include "format.h"
#include "strip.h"

// The tiles are one layer on top of the button. It shows a frame of an IOSurface that the
// engine's thread draws into; the main thread is not involved in an update.
@interface TilesView : NSView
@property (nonatomic, weak) StatusItem *item;
@end

@interface StatusItem () <NSViewToolTipOwner>
- (void)appearanceChanged;
@end

@implementation TilesView
- (NSView *)hitTest:(NSPoint)p { return nil; }  // clicks belong to the button
- (void)viewDidChangeEffectiveAppearance { [self.item appearanceChanged]; }
- (void)setFrameSize:(NSSize)size {  // menu bars differ in height from screen to screen
    BOOL higher = size.height != NSHeight(self.frame);
    [super setFrameSize:size];
    if (higher) [self.item appearanceChanged];
}
- (void)viewDidChangeBackingProperties { [self.item appearanceChanged]; }
@end

static NSString *spoken(void) {  // every tile, for VoiceOver
    NSMutableArray<NSString *> *parts = [NSMutableArray array];
    const state_t *s = engine_lock();
    strip_layout_t layout;
    strip_layout(&s->config, &s->snapshot, &layout);  // leaves out what this Mac doesn't have
    for (int i = 0; i < layout.tiles; i++) {
        metric_t m = layout.tile[i].metric;
        char value[FMT_CAP], sentence[96];
        metric_value(m, &s->snapshot, &s->config, value);
        metric_sentence(m, &s->snapshot, sentence, sizeof sentence);
        [parts addObject:[NSString stringWithFormat:@"%s %s, %s%s", metric_name(m), value, sentence, metric_warning(m, &s->snapshot)]];
    }
    engine_unlock();
    return [[parts componentsJoinedByString:@"; "] stringByReplacingOccurrencesOfString:@CH_DEGREE withString:@"°"];
}

// The tiles on one display, drawn for its scale and for the look of its menu bar.
@interface Tiles : NSObject {
@public
    __weak NSView *view;
    CALayer *layer;
    sheet_t sheet;
    int look;
}
@end

@implementation Tiles
- (instancetype)initIn:(NSView *)v {
    self = [super init];
    view = v;
    [v.layer addSublayer:layer = [CALayer layer]];
    return self;
}
- (void)dealloc {
    [layer removeFromSuperlayer];
    sheet_free(&sheet);
}
@end

// Only one display has the item. On every other one macOS shows a picture of the button, which it
// takes when AppKit draws the button, and our tiles never make it do that. This finds the view with
// the picture; nil in a macOS that does it differently, and then the picture stays as it is.
static NSView *copy_in(NSView *view) {
    if ([view isKindOfClass:NSClassFromString(@"NSStatusItemReplicantView")]) return view;
    for (NSView *v in view.subviews) {
        NSView *found = copy_in(v);
        if (found) return found;
    }
    return nil;
}

@implementation StatusItem {
    NSStatusItem *_item;
    TilesView *_view;
    CALayer *_pill;            // only where macOS draws none
    _Atomic int _listening;    // VoiceOver is on
    os_unfair_lock _lock;      // guards what follows; taken before the engine's lock
    NSArray<Tiles *> *_tiles;  // the item's own, then those of its copies on other displays
    strip_layout_t _layout;
    BOOL _rebuilding;          // about to; only for the main thread
}

- (instancetype)init {
    self = [super init];
    _lock = OS_UNFAIR_LOCK_INIT;
    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    _item.autosaveName = @"StatsLite";
    NSStatusBarButton *button = _item.button;
    button.target = self;
    button.action = @selector(clicked:);
    [button sendActionOn:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown];

    _view = [[TilesView alloc] initWithFrame:button.bounds];
    _view.item = self;
    _view.wantsLayer = YES;
    _view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    if (@available(macOS 27, *)) {  // where the button of a status item ignores highlight:
        _pill = [CALayer layer];
        _pill.hidden = YES;
        [_view.layer addSublayer:_pill];
    }
    _tiles = @[[[Tiles alloc] initIn:_view]];
    [button addSubview:_view];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(occlusionChanged:) name:NSWindowDidChangeOcclusionStateNotification object:button.window];
    // Not on the view: macOS shows VoiceOver the button alone.
    button.accessibilityLabel = @"Stats Lite";
    [NSWorkspace.sharedWorkspace addObserver:self forKeyPath:@"voiceOverEnabled" options:NSKeyValueObservingOptionInitial context:NULL];
    [self rebuild];
    // macOS 27 sometimes takes up to half a minute to show a new item, and draws at full speed until
    // it does. Another width ends that at once.
    if (@available(macOS 27, *)) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        self->_item.length = self->_layout.width + 1;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), ^{ [self rebuild]; });
    });
    return self;
}

- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change context:(void *)context {
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_listening = NSWorkspace.sharedWorkspace.voiceOverEnabled;
        [self describe];
    });
}

- (void)describe { _item.button.accessibilityValue = _listening ? spoken() : nil; }

- (void)setPressed:(BOOL)pressed {
    _pressed = pressed;
    [_item.button highlight:pressed];
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _pill.hidden = !pressed;
    [CATransaction commit];
}

- (NSStatusBarButton *)button { return _item.button; }
- (BOOL)visible { return (_item.button.window.occlusionState & NSWindowOcclusionStateVisible) != 0; }
- (void)occlusionChanged:(NSNotification *)n { [self.delegate statusItemVisibilityChanged:self]; }

// AppKit may call this while it is committing a transaction, which is no time to wait for
// the engine's thread: that may be waiting to commit one itself.
- (void)appearanceChanged {
    if (_rebuilding) return;  // macOS changes it back and forth some 30 times at launch
    _rebuilding = YES;
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_rebuilding = NO;
        [self rebuild];
    });
}

- (NSArray<Tiles *> *)everywhere {
    NSMutableArray<Tiles *> *all = [NSMutableArray arrayWithObject:_tiles[0]];
    for (NSWindow *w in NSApp.windows) {
        NSView *copy = w == _item.button.window ? nil : copy_in(w.contentView);
        if (!copy.layer) continue;
        Tiles *tiles = nil;
        for (Tiles *t in _tiles) if (t->view == copy) tiles = t;
        if (!tiles) {
            tiles = [[Tiles alloc] initIn:copy];
            tiles->layer.opacity = 0.5;  // as macOS dims its own items where nobody works
        }
        for (NSView *picture in copy.subviews) picture.hidden = YES;
        [all addObject:tiles];
    }
    return all;
}

- (void)rebuild {
    CGFloat height = NSHeight(_item.button.bounds);
    NSArray<Tiles *> *all = [self everywhere];
    os_unfair_lock_lock(&_lock);
    for (Tiles *t in all) t->look = look_of_view(t->view);
    const state_t *s = engine_lock();
    strip_layout(&s->config, &s->snapshot, &_layout);
    for (Tiles *t in all) {
        strip_reset(&t->sheet, &_layout, t->view.window ? (float)t->view.window.backingScaleFactor : 2);
        strip_draw(&t->sheet, &_layout, &s->config, &s->snapshot, s->now, t->look);
    }
    engine_unlock();
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _item.length = _layout.width;
    for (Tiles *t in all) {
        CGFloat scale = t->sheet.scale, top = round((NSHeight(t->view.bounds) - STRIP_HEIGHT) / 2 * scale) / scale;
        t->layer.contentsScale = scale;
        t->layer.frame = CGRectMake(0, top, _layout.width, STRIP_HEIGHT);
        t->layer.contents = (__bridge id)t->sheet.surface;
        t->layer.contentsRect = sheet_front(&t->sheet);
    }
    _tiles = all;
    int dark = _tiles[0]->look & LOOK_DARK;
    _pill.frame = NSInsetRect(_view.bounds, -7, 0);  // as wide as the window, as macOS's own
    _pill.cornerRadius = height / 2;
    _pill.backgroundColor = [NSColor colorWithWhite:dark ? 1 : 0 alpha:dark ? 0.2 : 0.12].CGColor;
    [CATransaction commit];
    os_unfair_lock_unlock(&_lock);
    [_item.button removeAllToolTips];
    [_item.button addToolTipRect:NSMakeRect(0, 0, _layout.width, height) owner:self userData:NULL];
}

- (void)draw {
    strip_layout_t layout;
    os_unfair_lock_lock(&_lock);
    const state_t *s = engine_lock();
    strip_layout(&s->config, &s->snapshot, &layout);
    BOOL same = !memcmp(&layout, &_layout, sizeof layout);  // a battery may have turned up
    int changed = 0;
    for (Tiles *t in _tiles) changed |= same && strip_draw(&t->sheet, &_layout, &s->config, &s->snapshot, s->now, t->look);
    engine_unlock();
    if (changed) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        for (Tiles *t in _tiles) t->layer.contentsRect = sheet_front(&t->sheet);
        [CATransaction commit];
    }
    os_unfair_lock_unlock(&_lock);
    if (!same) dispatch_async(dispatch_get_main_queue(), ^{ [self rebuild]; });
    if (_listening) dispatch_async(dispatch_get_main_queue(), ^{ [self describe]; });
}

- (int)metricAt:(NSPoint)p { return strip_hit(&_layout, (float)p.x); }

- (void)clicked:(id)sender {
    NSEvent *e = NSApp.currentEvent;
    NSStatusBarButton *button = _item.button;
    // macOS 27 may hand us a right click as if it were a left one, so ask the mouse too.
    BOOL right = e.type == NSEventTypeRightMouseDown || NSEvent.pressedMouseButtons & 2;
    NSEventModifierFlags held = e.modifierFlags | NSEvent.modifierFlags;
    // Control and Option together are how VoiceOver is told to press something.
    if (right || (held & NSEventModifierFlagControl && !(held & NSEventModifierFlagOption))) {
        NSEventType up = e.type == NSEventTypeLeftMouseDown ? NSEventTypeLeftMouseUp : NSEventTypeRightMouseUp;
        [[self.delegate menuForStatusItem:self] popUpMenuPositioningItem:nil atLocation:NSMakePoint(0, NSHeight(button.bounds) + 4) inView:button];
        // The menu took the button's way up, for which the item still waits. Without one it would
        // stay highlighted and swallow the next click.
        [NSApp postEvent:[NSEvent mouseEventWithType:up location:e.locationInWindow modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime
                                        windowNumber:button.window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:0] atStart:YES];
        return;
    }
    // The menu bar may belong to another process, and then the event only says that the button
    // was hit, not where. The mouse knows, unless this was a press by keyboard or VoiceOver.
    NSPoint mouse = NSEvent.mouseLocation;
    NSPoint p = NSPointInRect(mouse, button.window.frame) ? [button.window convertPointFromScreen:mouse] : e.locationInWindow;
    [self.delegate statusItem:self clickedMetric:[self metricAt:[button convertPoint:p fromView:nil]]];
}

- (NSString *)view:(NSView *)view stringForToolTip:(NSToolTipTag)tag point:(NSPoint)p userData:(void *)data {
    metric_t m = (metric_t)[self metricAt:p];
    char sentence[96];
    const state_t *s = engine_lock();
    metric_sentence(m, &s->snapshot, sentence, sizeof sentence);
    engine_unlock();
    return [NSString stringWithFormat:@"%s: %s", metric_name(m), sentence];
}
@end
