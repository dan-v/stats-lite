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

static NSString *string_of(const char *s) {  // names can be cut in the middle of a character, or be no text at all
    return @(s) ?: [[NSString alloc] initWithCString:s encoding:NSISOLatin1StringEncoding];
}

// ---- Accessibility -------------------------------------------------------------------
// VoiceOver and friends see every region as an element of its own, the tiles as tabs and
// the ranges as radio buttons.
static BOOL can_press(region_kind_t kind) { return kind != R_NONE && kind != R_CHART && kind != R_TEXT; }

@interface RegionElement : NSAccessibilityElement
@property (nonatomic, weak) PanelView *view;
@property (nonatomic) region_t region;
@end

static BOOL is_choice(region_kind_t kind) { return kind == R_TILE || kind == R_RANGE; }

@implementation RegionElement
- (NSString *)describe:(BOOL)value {
    char label[64], text[MAX_SPOKEN];
    region_t r = self.region;
    const state_t *s = engine_lock();
    panel_describe(&r, self.view.state, s, label, text);
    engine_unlock();
    NSString *said = string_of(value ? text : label);
    if (r.kind == R_TEXT) said = value ? [NSString stringWithFormat:@"%@, %@", string_of(label), string_of(text)] : nil;  // of a text only the value is read out
    return [said stringByReplacingOccurrencesOfString:@CH_DEGREE withString:@"°"];
}
- (NSAccessibilityRole)accessibilityRole {
    region_kind_t kind = self.region.kind;
    if (is_choice(kind)) return NSAccessibilityRadioButtonRole;
    return kind == R_CHART ? NSAccessibilityImageRole : kind == R_TEXT ? NSAccessibilityStaticTextRole : NSAccessibilityButtonRole;
}
- (NSAccessibilitySubrole)accessibilitySubrole { return self.region.kind == R_TILE ? NSAccessibilityTabButtonSubrole : nil; }
- (NSString *)accessibilityLabel {
    NSString *label = [self describe:NO];
    return self.region.kind == R_TILE ? [NSString stringWithFormat:@"%@, %@", label, [self describe:YES]] : label;
}
- (id)accessibilityValue {  // of a choice: whether it is the one
    return is_choice(self.region.kind) ? @(self.isAccessibilitySelected) : [self describe:YES];
}
- (BOOL)isAccessibilitySelected {
    region_t r = self.region;
    return (r.kind == R_TILE && r.index == self.view.state->page) || (r.kind == R_RANGE && r.index == (int)self.view.state->range);
}
- (BOOL)isAccessibilityFocused {
    return self.view.state->focus == self.region.kind && self.view.state->focus_index == self.region.index;
}
- (NSRect)accessibilityFrame {
    region_t r = self.region;
    return [self.view.window convertRectToScreen:[self.view convertRect:NSMakeRect(r.x, r.y, r.w, r.h) toView:nil]];
}
- (BOOL)accessibilityPerformPress {
    if (!can_press(self.region.kind) || self.view.state->page < 0) return NO;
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
    int _regions, _look;
    region_t _pressed;  // waits for the mouse button to come up
    NSPoint _mouse;
    NSMutableDictionary<NSNumber *, RegionElement *> *_elements;
    NSAccessibilityElement *_tabs, *_ranges;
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
    int look = look_of_view(self);
    if (look != _look || !self.layer.backgroundColor) self.layer.backgroundColor = ns_color(theme(look)->panel).CGColor;
    self.state->look = _look = look;
    if (sheet_resize(&_sheet, PANEL_WIDTH, (float)self.bounds.size.height, (float)scale, FRAMES)) {
        memset(_held, 0, sizeof _held);
        self.layer.contents = (__bridge id)_sheet.surface;
    }
    canvas_t c = sheet_begin(&_sheet);
    if (!c.px) return;
    canvas_t shown = sheet_shown(&_sheet, &c);
    panel_held_t *held = &_held[(_sheet.front + 1) % FRAMES], *shown_held = &_held[_sheet.front];
    const state_t *s = engine_lock();
    _regions = panel_draw(&c, self.state, s, _region, held, &shown, shown_held);
    if (self.state->hover == R_APP) {  // another app may have moved under the mouse
        const region_t *r = panel_hit(_region, _regions, (float)_mouse.x, (float)_mouse.y);
        if ([self setHover:r x:0]) _regions = panel_draw(&c, self.state, s, _region, held, &shown, shown_held);
    }
    engine_unlock();
    sheet_end(&_sheet);
    self.layer.contentsScale = scale;
    self.layer.contentsRect = sheet_front(&_sheet);
}

- (void)close {  // the picture is by far the largest thing the app holds
    self.layer.contents = nil;
    sheet_free(&_sheet);
    _regions = 0;
    _pressed = (region_t){0};
    _elements = nil;
}

// ---- Mouse and keyboard --------------------------------------------------------------
- (BOOL)setHover:(const region_t *)r x:(float)x {  // YES: it changed
    view_t *v = self.state;
    region_kind_t kind = r ? r->kind : R_NONE;
    int index = r ? r->index : 0;
    if (kind == v->hover && index == v->hover_index && (kind != R_CHART || x == v->hover_x)) return NO;
    v->hover = kind;
    v->hover_index = index;
    v->hover_x = x;
    return YES;
}

- (const region_t *)regionAt:(NSEvent *)e {
    _mouse = [self convertPoint:e.locationInWindow fromView:nil];
    return panel_hit(_region, _regions, (float)_mouse.x, (float)_mouse.y);
}

- (void)mouseMoved:(NSEvent *)e {
    const region_t *r = [self regionAt:e];
    if ([self setHover:r x:r ? (float)_mouse.x - r->x : 0]) self.needsDisplay = YES;
}
- (void)mouseEntered:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseDragged:(NSEvent *)e { [self mouseMoved:e]; }
- (void)mouseExited:(NSEvent *)e { if ([self setHover:NULL x:0]) self.needsDisplay = YES; }
// Tiles and apps answer at once; the rest are buttons, which let go of outside do nothing.
- (void)mouseDown:(NSEvent *)e {
    const region_t *r = [self regionAt:e];
    _pressed = r ? *r : (region_t){0};
    if (self.state->focus) {  // the keyboard's ring has served its purpose
        self.state->focus = R_NONE;
        self.needsDisplay = YES;
    }
    if (_pressed.kind == R_TILE || _pressed.kind == R_APP) [(PanelWindow *)self.window press:_pressed];
}
- (void)mouseUp:(NSEvent *)e {
    const region_t *r = [self regionAt:e];
    region_t pressed = _pressed;
    _pressed = (region_t){0};
    if (!r || r->kind != pressed.kind || r->index != pressed.index || r->kind == R_TILE || r->kind == R_APP) return;
    [(PanelWindow *)self.window press:pressed];
}
- (void)rightMouseDown:(NSEvent *)e {
    const region_t *r = [self regionAt:e];
    if (r && r->kind == R_APP) [(PanelWindow *)self.window press:*r];
}

- (int)focusedRegion {  // -1: none
    for (int i = 0; i < _regions; i++)
        if (_region[i].kind == self.state->focus && _region[i].index == self.state->focus_index) return i;
    return -1;
}

- (void)moveFocus:(int)step appsOnly:(BOOL)apps {
    int at = [self focusedRegion];
    if (at < 0 && step < 0) at = 0;
    for (int i = 0; i < _regions; i++) {
        at = (at + step + _regions) % _regions;
        if (apps ? _region[at].kind != R_APP : !can_press(_region[at].kind)) continue;
        self.state->focus = _region[at].kind;
        self.state->focus_index = _region[at].index;
        self.needsDisplay = YES;
        NSAccessibilityPostNotification([self elementOf:&_region[at]], NSAccessibilityFocusedUIElementChangedNotification);
        return;
    }
}

- (void)keyDown:(NSEvent *)e {
    PanelWindow *window = (PanelWindow *)self.window;
    int page = self.state->page, focus;
    switch (e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0) {
    case 27: [window dismiss]; break;
    case NSLeftArrowFunctionKey: [window press:(region_t){.kind = R_TILE, .index = (page + PAGE_COUNT - 1) % PAGE_COUNT}]; break;
    case NSRightArrowFunctionKey: [window press:(region_t){.kind = R_TILE, .index = (page + 1) % PAGE_COUNT}]; break;
    case NSUpArrowFunctionKey: [self moveFocus:-1 appsOnly:YES]; break;
    case NSDownArrowFunctionKey: [self moveFocus:1 appsOnly:YES]; break;
    case NSBackTabCharacter: [self moveFocus:-1 appsOnly:NO]; break;
    case NSTabCharacter: [self moveFocus:1 appsOnly:NO]; break;
    case NSCarriageReturnCharacter: case NSEnterCharacter: case ' ':
        if ((focus = [self focusedRegion]) >= 0) [window press:_region[focus]];
        break;
    default: [super keyDown:e];
    }
}

// ---- Accessibility -------------------------------------------------------------------
- (NSAccessibilityElement *)groupOf:(region_kind_t)kind {  // nil: stands alone
    if (!_tabs) {
        _tabs = [NSAccessibilityElement accessibilityElementWithRole:NSAccessibilityTabGroupRole frame:NSZeroRect label:@"Pages" parent:self];
        _ranges = [NSAccessibilityElement accessibilityElementWithRole:NSAccessibilityRadioGroupRole frame:NSZeroRect label:@"Time range" parent:self];
    }
    return kind == R_TILE ? _tabs : kind == R_RANGE ? _ranges : nil;
}

- (RegionElement *)elementOf:(const region_t *)r {  // the same for the same region every time, or VoiceOver loses its place
    NSNumber *key = @(((int64_t)r->kind << 32) + r->index);
    if (!_elements) _elements = [NSMutableDictionary dictionary];
    RegionElement *e = _elements[key];
    if (!e) {
        e = _elements[key] = [RegionElement new];
        e.view = self;
        e.accessibilityParent = [self groupOf:r->kind] ?: self;
    }
    e.region = *r;
    return e;
}

- (NSArray *)accessibilityChildren {
    NSMutableArray *children = [NSMutableArray array];
    if (_elements.count > 4 * MAX_REGIONS) _elements = nil;  // mostly apps that are gone
    for (int i = 0; i < _regions; i++) {
        RegionElement *e = [self elementOf:&_region[i]];
        NSAccessibilityElement *group = [self groupOf:_region[i].kind];
        if (!group) { [children addObject:e]; continue; }
        BOOL first = ![children containsObject:group];
        if (first) [children addObject:group];
        group.accessibilityChildren = first ? @[e] : [group.accessibilityChildren arrayByAddingObject:e];
        group.accessibilityFrame = first ? e.accessibilityFrame : NSUnionRect(group.accessibilityFrame, e.accessibilityFrame);
    }
    return children;
}

- (id)accessibilityFocusedUIElement {
    int focus = [self focusedRegion];
    return focus < 0 ? self : [self elementOf:&_region[focus]];
}
@end

// ---- What can be done about an app ---------------------------------------------------
// The app behind a row, whose process may be one of its helpers. Rows go by the outermost
// app on disk, so that is the one to look for. If it does not run (the Simulator lives inside
// Xcode and does without it), the process is an app itself, or nil: a program without one.
static NSRunningApplication *app_of(pid_t pid) {
    NSRunningApplication *itself = [NSRunningApplication runningApplicationWithProcessIdentifier:pid], *found = nil;
    char path[PROC_PIDPATHINFO_MAXSIZE], name[APP_NAME];
    size_t n = proc_pidpath(pid, path, sizeof path) > 0 ? app_in_path(path) : 0;
    if (!n) return itself;
    NSString *bundle = [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:n];
    if ([itself.bundleURL.path isEqualToString:bundle]) return itself;
    pid_t owner = process_responsible(pid);
    BOOL helper = name_from_path(path, name, sizeof name) == PATH_APP_HELPER;
    for (NSRunningApplication *app in NSWorkspace.sharedWorkspace.runningApplications) {
        if (![app.bundleURL.path isEqualToString:bundle]) continue;
        if (app.processIdentifier == owner) return app;  // of several copies the right one
        if (helper && !found) found = app;
    }
    return found ?: itself;
}

static NSString *path_of(pid_t pid) {
    char path[PROC_PIDPATHINFO_MAXSIZE];
    return proc_pidpath(pid, path, sizeof path) > 0 ? [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:strlen(path)] : nil;
}

static BOOL still_is(pid_t pid, const char *name) {  // or the number belongs to another process by now
    char now[APP_NAME];
    process_name(pid, now, sizeof now);
    return !strcmp(now, name);
}

// Quitting loginwindow would log the user out, and other parts of macOS come right back or
// take something down with them. What the user started, and nothing else, can be quit here.
static BOOL may_quit(const app_t *a, NSRunningApplication *app, NSString *path) {
    if (!a->own || a->pid <= 1 || !path || !still_is(a->pid, a->name)) return NO;
    if (app && app.activationPolicy == NSApplicationActivationPolicyRegular) return YES;
    for (NSString *system in @[@"/System/", @"/usr/libexec/", @"/usr/sbin/", @"/sbin/"])
        if ([path hasPrefix:system]) return NO;
    return YES;
}

static void quit(NSRunningApplication *app, pid_t pid, const char *name, BOOL force) {
    if (app) force ? [app forceTerminate] : [app terminate];  // does nothing once it is gone
    else if (still_is(pid, name)) kill(pid, force ? SIGKILL : SIGTERM);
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
    _view.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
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
        glass.wantsLayer = YES;  // or the window's shadow has square corners behind the round ones
        glass.layer.cornerRadius = glass.cornerRadius;
        glass.layer.masksToBounds = YES;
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

- (void)place {  // under the item, inside the screen; over the Dock rather than without apps
    NSRect item = _anchor.window.frame;
    NSScreen *on = _anchor.window.screen;
    if (!on) {  // the item is hidden: in the corner where it would be
        for (NSScreen *s in NSScreen.screens)
            if (NSMouseInRect(NSEvent.mouseLocation, s.frame, NO)) on = s;
        on = on ?: NSScreen.mainScreen;
        item = NSMakeRect(NSMaxX(on.visibleFrame), NSMaxY(on.visibleFrame), 0, 0);
    }
    NSRect screen = on.visibleFrame;
    CGFloat top = MIN(NSMinY(item), NSMaxY(screen)) - 4, room = floor(top - NSMinY(on.frame) - 6);
    CGFloat height = MIN(MAX(room, PANEL_MIN_HEIGHT), PANEL_HEIGHT);
    CGFloat x = MIN(MAX(NSMidX(item) - PANEL_WIDTH / 2, NSMinX(screen) + 6), NSMaxX(screen) - PANEL_WIDTH - 6);
    [self setFrame:NSMakeRect(round(x), top - height, PANEL_WIDTH, height) display:NO];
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
    const app_t *found = panel_app(&_state, engine_lock(), r.index);
    if (found) app = *found;
    engine_unlock();
    if (!found) return;
    NSRunningApplication *running = app.pid > 0 ? app_of(app.pid) : nil;
    NSString *path = running.bundleURL.path ?: app.pid > 0 ? path_of(app.pid) : nil;
    NSString *name = running.localizedName ?: string_of(app.name);  // what will be quit, whatever the row says
    pid_t pid = running ? running.processIdentifier : app.pid;
    NSMenu *menu = [NSMenu new];
    menu.autoenablesItems = NO;
    [menu addItemWithTitle:[NSString stringWithFormat:@"%@, process %d", name, pid] action:nil keyEquivalent:@""].enabled = NO;
    if (path) [menu addItemWithTitle:@"Show in Finder" action:@selector(showInFinder:) keyEquivalent:@""];
    if (may_quit(&app, running, path)) {
        [menu addItemWithTitle:[@"Quit " stringByAppendingString:name] action:@selector(quitApp:) keyEquivalent:@""].keyEquivalentModifierMask = 0;
        NSMenuItem *force = [menu addItemWithTitle:[@"Force Quit " stringByAppendingString:name] action:@selector(quitApp:) keyEquivalent:@""];
        force.tag = 1;
        force.keyEquivalentModifierMask = NSEventModifierFlagOption;  // in place of Quit while Option is down, as in the Dock
        force.alternate = YES;
    }
    for (NSMenuItem *item in menu.itemArray) {
        item.target = self;
        item.representedObject = path ? @[@(app.pid), [NSData dataWithBytes:app.name length:sizeof app.name], path, running ?: (id)NSNull.null] : nil;
    }
    [menu popUpMenuPositioningItem:nil atLocation:NSMakePoint(r.x + 6, r.y + r.h) inView:_view];
}

- (void)quitApp:(NSMenuItem *)item {
    NSArray *app = item.representedObject;
    quit(app[3] == NSNull.null ? nil : app[3], [app[0] intValue], [app[1] bytes], item.tag == 1);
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
    case R_SETTINGS: [self.pageDelegate panelWantsSettings:self]; break;  // which closes the panel
    default: break;
    }
}
@end
