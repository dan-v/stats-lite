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
        [parts addObject:[NSString stringWithFormat:@"%s %s, %s", metric_name(m), value, sentence]];
    }
    engine_unlock();
    return [[parts componentsJoinedByString:@"; "] stringByReplacingOccurrencesOfString:@CH_DEGREE withString:@"°"];
}

@implementation StatusItem {
    NSStatusItem *_item;
    TilesView *_view;
    CALayer *_layer, *_pill;  // the pill only where macOS draws none
    _Atomic int _listening;   // VoiceOver is on
    os_unfair_lock _lock;  // guards what follows; taken before the engine's lock
    sheet_t _sheet;
    strip_layout_t _layout;
    int _look;
    BOOL _rebuilding;  // about to; only for the main thread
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
    _layer = [CALayer layer];
    [_view.layer addSublayer:_layer];
    [button addSubview:_view];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(occlusionChanged:) name:NSWindowDidChangeOcclusionStateNotification object:button.window];
    // Not on the view: macOS shows VoiceOver the button alone.
    button.accessibilityLabel = @"Stats Lite";
    [NSWorkspace.sharedWorkspace addObserver:self forKeyPath:@"voiceOverEnabled" options:NSKeyValueObservingOptionInitial context:NULL];
    [self rebuild];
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

- (void)rebuild {
    if (!_layer) return;
    CGFloat scale = _item.button.window ? _item.button.window.backingScaleFactor : 2, height = NSHeight(_item.button.bounds);
    os_unfair_lock_lock(&_lock);
    _look = look_of_view(_view);
    const state_t *s = engine_lock();
    strip_layout(&s->config, &s->snapshot, &_layout);
    strip_reset(&_sheet, &_layout, (float)scale);
    strip_draw(&_sheet, &_layout, &s->config, &s->snapshot, s->now, _look);
    engine_unlock();
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _item.length = _layout.width;
    _layer.contentsScale = scale;
    _layer.frame = CGRectMake(0, round((height - STRIP_HEIGHT) / 2 * scale) / scale, _layout.width, STRIP_HEIGHT);
    _layer.contents = (__bridge id)_sheet.surface;
    _layer.contentsRect = sheet_front(&_sheet);
    _pill.frame = NSInsetRect(_view.bounds, -7, 0);  // as wide as the window, as macOS's own
    _pill.cornerRadius = height / 2;
    _pill.backgroundColor = [NSColor colorWithWhite:_look & LOOK_DARK ? 1 : 0 alpha:_look & LOOK_DARK ? 0.2 : 0.12].CGColor;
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
    BOOL changed = same && strip_draw(&_sheet, &_layout, &s->config, &s->snapshot, s->now, _look);
    engine_unlock();
    if (changed) {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _layer.contentsRect = sheet_front(&_sheet);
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
    if (right || (e.modifierFlags | NSEvent.modifierFlags) & NSEventModifierFlagControl) {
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
