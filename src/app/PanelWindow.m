#import "PanelWindow.h"

#import <QuartzCore/QuartzCore.h>
#include <libproc.h>
#include <signal.h>

#include "Look.h"
#include "panel.h"
#include "processes.h"

@interface PanelView : NSView
@property (nonatomic) view_t *state;  // the window's
- (void)close;
@end

@interface PanelWindow ()
- (void)press:(region_t)r;
@end

// ---- Accessibility -------------------------------------------------------------------
// VoiceOver and friends see every region as a button of its own.
@interface RegionElement : NSAccessibilityElement
@property (nonatomic, weak) PanelView *view;
@property (nonatomic) region_t region;
@end

@implementation RegionElement
- (NSString *)describe:(BOOL)value {
    char label[64], text[64];
    region_t r = self.region;
    const state_t *s = engine_lock();
    panel_describe(&r, self.view.state, s, label, text);
    engine_unlock();
    return [@(value ? text : label) stringByReplacingOccurrencesOfString:@CH_DEGREE withString:@"°"];
}
- (NSAccessibilityRole)accessibilityRole { return self.region.kind == R_CHART ? NSAccessibilityImageRole : NSAccessibilityButtonRole; }
- (NSString *)accessibilityLabel { return [self describe:NO]; }
- (id)accessibilityValue { return [self describe:YES]; }
- (BOOL)isAccessibilitySelected {
    region_t r = self.region;
    return (r.kind == R_TILE && r.index == self.view.state->page) || (r.kind == R_RANGE && r.index == (int)self.view.state->range);
}
- (NSRect)accessibilityFrame {
    region_t r = self.region;
    return [self.view.window convertRectToScreen:[self.view convertRect:NSMakeRect(r.x, r.y, r.w, r.h) toView:nil]];
}
- (BOOL)accessibilityPerformPress {
    [(PanelWindow *)self.view.window press:self.region];
    return YES;
}
@end

// Three: the mouse can ask for new ones faster than the screen shows them.
#define FRAMES 3

// ---- The view ------------------------------------------------------------------------
@implementation PanelView {
    sheet_t _sheet;
    panel_held_t _held[FRAMES];  // what each frame of the sheet shows
    region_t _region[MAX_REGIONS];
    int _regions;
    NSMutableDictionary<NSNumber *, RegionElement *> *_elements;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)wantsUpdateLayer { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }
- (NSViewLayerContentsRedrawPolicy)layerContentsRedrawPolicy { return NSViewLayerContentsRedrawOnSetNeedsDisplay; }

- (void)updateTrackingAreas {
    for (NSTrackingArea *area in self.trackingAreas) [self removeTrackingArea:area];
    NSTrackingAreaOptions options = NSTrackingMouseMoved | NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways;
    [self addTrackingArea:[[NSTrackingArea alloc] initWithRect:self.bounds options:options owner:self userInfo:nil]];
    [super updateTrackingAreas];
}

- (void)updateLayer {
    if (self.state->page < 0) return;
    CGFloat scale = self.window.backingScaleFactor;
    self.state->look = look_of_view(self);
    if (sheet_resize(&_sheet, PANEL_WIDTH, PANEL_HEIGHT, (float)scale, FRAMES)) {
        memset(_held, 0, sizeof _held);
        self.layer.contents = (__bridge id)_sheet.surface;
    }
    canvas_t c = sheet_begin(&_sheet);
    if (!c.px) return;
    canvas_t shown = sheet_shown(&_sheet, &c);
    _regions = panel_draw(&c, self.state, engine_lock(), _region, &_held[(_sheet.front + 1) % FRAMES], &shown, &_held[_sheet.front]);
    engine_unlock();
    sheet_end(&_sheet);
    self.layer.contentsScale = scale;
    self.layer.contentsRect = sheet_front(&_sheet);
}

- (void)close {  // the picture is by far the largest thing the app holds
    self.layer.contents = nil;
    sheet_free(&_sheet);
    _regions = 0;
    _elements = nil;
}

// ---- Mouse and keyboard --------------------------------------------------------------
- (void)hover:(const region_t *)r x:(float)x {
    view_t *v = self.state;
    region_kind_t kind = r ? r->kind : R_NONE;
    int index = r ? r->index : 0;
    if (kind == v->hover && index == v->hover_index && (kind != R_CHART || x == v->hover_x)) return;
    v->hover = kind;
    v->hover_index = index;
    v->hover_x = x;
    self.needsDisplay = YES;
}

- (void)mouseMoved:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const region_t *r = panel_hit(_region, _regions, (float)p.x, (float)p.y);
    [self hover:r x:r ? (float)p.x - r->x : 0];
}
- (void)mouseEntered:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseDragged:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseExited:(NSEvent *)e { [self hover:NULL x:0]; }
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const region_t *r = panel_hit(_region, _regions, (float)p.x, (float)p.y);
    if (r) [(PanelWindow *)self.window press:*r];
}
- (void)rightMouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const region_t *r = panel_hit(_region, _regions, (float)p.x, (float)p.y);
    if (r && r->kind == R_APP) [(PanelWindow *)self.window press:*r];
}

- (void)moveFocus:(int)step appsOnly:(BOOL)apps {
    int at = -1;
    for (int i = 0; i < _regions; i++)
        if (_region[i].kind == self.state->hover && _region[i].index == self.state->hover_index) at = i;
    if (at < 0 && step < 0) at = 0;
    for (int i = 0; i < _regions; i++) {
        at = (at + step + _regions) % _regions;
        if (apps ? _region[at].kind != R_APP : _region[at].kind == R_CHART) continue;
        [self hover:&_region[at] x:0];
        return;
    }
}

- (void)keyDown:(NSEvent *)e {
    PanelWindow *window = (PanelWindow *)self.window;
    int page = self.state->page;
    switch (e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0) {
    case 27: [window dismiss]; break;
    case NSLeftArrowFunctionKey: [window press:(region_t){.kind = R_TILE, .index = (page + PAGE_COUNT - 1) % PAGE_COUNT}]; break;
    case NSRightArrowFunctionKey: [window press:(region_t){.kind = R_TILE, .index = (page + 1) % PAGE_COUNT}]; break;
    case NSUpArrowFunctionKey: [self moveFocus:-1 appsOnly:YES]; break;
    case NSDownArrowFunctionKey: [self moveFocus:1 appsOnly:YES]; break;
    case NSBackTabCharacter: [self moveFocus:-1 appsOnly:NO]; break;
    case NSTabCharacter: [self moveFocus:1 appsOnly:NO]; break;
    case NSCarriageReturnCharacter: case NSEnterCharacter: case ' ':
        for (int i = 0; i < _regions; i++) {
            if (_region[i].kind != self.state->hover || _region[i].index != self.state->hover_index) continue;
            [window press:_region[i]];
            break;
        }
        break;
    default: [super keyDown:e];
    }
}

// ---- Accessibility -------------------------------------------------------------------
- (NSArray *)accessibilityChildren {  // the same element for the same region every time, or VoiceOver loses its place
    NSMutableArray *children = [NSMutableArray array];
    if (!_elements) _elements = [NSMutableDictionary dictionary];
    for (int i = 0; i < _regions; i++) {
        NSNumber *key = @((int)_region[i].kind * 100 + _region[i].index);
        RegionElement *e = _elements[key];
        if (!e) {
            e = _elements[key] = [RegionElement new];
            e.view = self;
            e.accessibilityParent = self;
        }
        e.region = _region[i];
        [children addObject:e];
    }
    return children;
}
@end

// ---- What can be done about an app ---------------------------------------------------
static NSString *path_of(pid_t pid) {
    NSURL *bundle = [NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleURL;
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return bundle.path ?: proc_pidpath(pid, path, sizeof path) > 0 ? @(path) : nil;
}

// Quitting loginwindow would log the user out, and other parts of macOS come right back or
// take something down with them. What the user started, and nothing else, can be quit here.
static BOOL may_quit(const app_t *a, NSString *path) {
    if (!a->own || a->pid <= 1 || !path) return NO;
    NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:a->pid];
    if (app.activationPolicy == NSApplicationActivationPolicyRegular && app) return YES;
    for (NSString *system in @[@"/System/", @"/usr/libexec/", @"/usr/sbin/", @"/sbin/"])
        if ([path hasPrefix:system]) return NO;
    return YES;
}

static void quit(pid_t pid, const char *name, BOOL force) {
    char now[APP_NAME];
    process_name(pid, now, sizeof now);
    if (strcmp(now, name)) return;  // gone, and the number belongs to another process by now
    NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    if (app) force ? [app forceTerminate] : [app terminate];
    else kill(pid, force ? SIGKILL : SIGTERM);
}

// ---- The window ----------------------------------------------------------------------
@implementation PanelWindow {
    PanelView *_view;
    view_t _state;
    id _monitor;
    NSView *_anchor;
}

- (instancetype)init {
    NSRect frame = NSMakeRect(0, 0, PANEL_WIDTH, PANEL_HEIGHT);
    self = [super initWithContentRect:frame styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel backing:NSBackingStoreBuffered defer:YES];
    _state.page = -1;
    self.releasedWhenClosed = NO;
    self.level = NSPopUpMenuWindowLevel;
    self.opaque = NO;
    self.backgroundColor = NSColor.clearColor;
    self.hasShadow = YES;
    self.hidesOnDeactivate = NO;
    self.animationBehavior = NSWindowAnimationBehaviorNone;
    self.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorTransient | NSWindowCollectionBehaviorFullScreenAuxiliary;
    self.accessibilityTitle = @"Stats Lite";

    _view = [[PanelView alloc] initWithFrame:frame];
    _view.wantsLayer = YES;
    _view.state = &_state;
    self.contentView = background(_view);
    return self;
}

static NSView *background(NSView *content) {
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 260000
    if (@available(macOS 26.0, *)) {
        NSGlassEffectView *glass = [[NSGlassEffectView alloc] initWithFrame:content.frame];
        glass.cornerRadius = 18;
        glass.contentView = content;
        return glass;
    }
#endif
    NSVisualEffectView *material = [[NSVisualEffectView alloc] initWithFrame:content.frame];
    material.material = NSVisualEffectMaterialPopover;
    material.state = NSVisualEffectStateActive;
    material.wantsLayer = YES;
    material.layer.cornerRadius = 12;
    material.layer.masksToBounds = YES;
    [material addSubview:content];
    return material;
}

- (BOOL)canBecomeKeyWindow { return YES; }
- (int)page { return _state.page; }
- (void)refresh { _view.needsDisplay = YES; }

- (void)openPage:(int)page under:(NSView *)view {
    _anchor = view;
    _state = (view_t){.page = page};
    _state.clock_12h = [[NSDateFormatter dateFormatFromTemplate:@"j" options:0 locale:NSLocale.currentLocale] containsString:@"a"];
    [self place];
    [self.pageDelegate panelTurnedPage:self];
    [self refresh];
    [self makeKeyAndOrderFront:nil];
    [self makeFirstResponder:_view];
    // A click on the item itself is not a click elsewhere: the item decides what it means.
    if (_monitor) return;
    _monitor = [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskLeftMouseDown | NSEventMaskRightMouseDown handler:^(NSEvent *e) {
        if (!NSPointInRect(NSEvent.mouseLocation, self->_anchor.window.frame)) [self dismiss];
    }];
}

- (void)place {  // under the item, inside the screen
    NSRect item = _anchor.window.frame, screen = _anchor.window.screen.visibleFrame;
    CGFloat x = MIN(MAX(NSMidX(item) - PANEL_WIDTH / 2, NSMinX(screen) + 6), NSMaxX(screen) - PANEL_WIDTH - 6);
    [self setFrame:NSMakeRect(round(x), NSMinY(item) - PANEL_HEIGHT - 4, PANEL_WIDTH, PANEL_HEIGHT) display:NO];
}

- (void)dismiss {
    if (_state.page < 0) return;
    _state.page = -1;
    if (_monitor) [NSEvent removeMonitor:_monitor];
    _monitor = nil;
    [self orderOut:nil];
    [_view close];
    [self.pageDelegate panelTurnedPage:self];
}

- (void)resignKeyWindow {
    [super resignKeyWindow];
    if (!NSPointInRect(NSEvent.mouseLocation, _anchor.window.frame)) [self dismiss];
}

- (BOOL)performKeyEquivalent:(NSEvent *)e {
    if ((e.modifierFlags & NSEventModifierFlagDeviceIndependentFlagsMask) != NSEventModifierFlagCommand) return [super performKeyEquivalent:e];
    if ([e.charactersIgnoringModifiers isEqualToString:@","]) [self press:(region_t){.kind = R_SETTINGS}];
    else if ([e.charactersIgnoringModifiers isEqualToString:@"w"]) [self dismiss];
    else if ([e.charactersIgnoringModifiers isEqualToString:@"q"]) [NSApp terminate:nil];
    else return [super performKeyEquivalent:e];
    return YES;
}

- (void)openMenu:(region_t)r {
    app_t app = {0};
    const state_t *s = engine_lock();
    if (r.index < s->apps) app = s->app[r.index];
    engine_unlock();
    NSString *name = @(app.name), *path = app.pid > 0 ? path_of(app.pid) : nil;
    if (!path) return;
    NSMenu *menu = [NSMenu new];
    menu.autoenablesItems = NO;
    [menu addItemWithTitle:[NSString stringWithFormat:@"%@, process %d", name, app.pid] action:nil keyEquivalent:@""].enabled = NO;
    if (may_quit(&app, path)) {
        [menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(quitApp:) keyEquivalent:@""];
        [menu addItemWithTitle:[@"Force Quit " stringByAppendingString:name] action:@selector(quitApp:) keyEquivalent:@""].tag = 1;
    }
    [menu addItemWithTitle:@"Show in Finder" action:@selector(showInFinder:) keyEquivalent:@""];
    for (NSMenuItem *item in menu.itemArray) {
        item.target = self;
        item.representedObject = @[@(app.pid), name, path];
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(r.x + 6, r.y + r.h) inView:_view];
}

- (void)quitApp:(NSMenuItem *)item {
    NSArray *app = item.representedObject;
    quit([app[0] intValue], [app[1] UTF8String], item.tag == 1);
}

- (void)showInFinder:(NSMenuItem *)item {
    [self dismiss];
    [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:item.representedObject[2]]]];
}

- (void)press:(region_t)r {
    switch (r.kind) {
    case R_TILE:
        _state.page = r.index;
        [self.pageDelegate panelTurnedPage:self];
        [self refresh];
        NSAccessibilityPostNotification(_view, NSAccessibilityLayoutChangedNotification);
        break;
    case R_RANGE:
        _state.range = (range_t)r.index;
        [self refresh];
        break;
    case R_APP: [self openMenu:r]; break;
    case R_ACTIVITY_MONITOR:
        [self dismiss];
        [NSWorkspace.sharedWorkspace openApplicationAtURL:[NSURL fileURLWithPath:@"/System/Applications/Utilities/Activity Monitor.app"]
                                            configuration:[NSWorkspaceOpenConfiguration configuration] completionHandler:nil];
        break;
    case R_SETTINGS:
        [self dismiss];
        [self.pageDelegate panelWantsSettings:self];
        break;
    default: break;
    }
}
@end
