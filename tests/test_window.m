// The panel's window without anybody seeing it: clicks, keys and what VoiceOver is told. It is
// drawn, but never put on screen.
#import "PanelWindow.m"

#import <objc/runtime.h>

#include "demo.h"
#include "test.h"

@interface Listener : NSObject <PanelWindowDelegate>
@property (nonatomic) int turned, settings;
@end
@implementation Listener
- (void)panelTurnedPage:(PanelWindow *)panel { self.turned++; }
- (void)panelWantsSettings:(PanelWindow *)panel { self.settings++; }
@end

static PanelWindow *g_panel;
static PanelView *g_view;
static Listener *g_listener;

static void show(int page) {
    state_t *s = (state_t *)(uintptr_t)engine_lock();  // only a test may write to it
    demo_snapshot(&s->snapshot);
    s->now = DEMO_NOW, s->unix_now = DEMO_UNIX, s->page = page;
    s->apps = demo_apps((usage_t)page, s->app, APP_ROWS);
    engine_unlock();
    *g_view.state = (view_t){.page = page};
    [g_view updateLayer];
    g_listener.turned = g_listener.settings = 0;
}

static NSArray<RegionElement *> *elements(void) {  // out of their groups
    NSMutableArray *all = [NSMutableArray array];
    for (NSAccessibilityElement *e in g_view.accessibilityChildren)
        [all addObjectsFromArray:[e isKindOfClass:RegionElement.class] ? @[e] : e.accessibilityChildren];
    return all;
}

static RegionElement *element(region_kind_t kind, int index) {
    for (RegionElement *e in elements())
        if (e.region.kind == kind && (e.region.index == index || index < 0)) return e;
    CHECK(0 && "there is such a region");
    return nil;
}

static NSEvent *mouse(NSEventType type, region_t r) {
    NSPoint p = [g_view convertPoint:NSMakePoint(r.x + r.w / 2, r.y + r.h / 2) toView:nil];
    return [NSEvent mouseEventWithType:type location:p modifierFlags:0 timestamp:0 windowNumber:g_panel.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
}

static void press_and_let_go(region_t on, region_t at) {
    [g_view mouseDown:mouse(NSEventTypeLeftMouseDown, on)];
    [g_view mouseUp:mouse(NSEventTypeLeftMouseUp, at)];
    if (g_panel.page >= 0) [g_view updateLayer];
}

static void type(unichar c) {
    NSString *s = [NSString stringWithCharacters:&c length:1];
    [g_view keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:g_panel.windowNumber
                                      context:nil characters:s charactersIgnoringModifiers:s isARepeat:NO keyCode:0]];
    if (g_panel.page >= 0) [g_view updateLayer];
}

static void a_click_does_what_it_is_on(void) {
    show(M_CPU);
    region_t disk = element(R_TILE, M_DISK).region, day = element(R_RANGE, RANGE_DAY).region, settings = element(R_SETTINGS, -1).region;
    press_and_let_go(disk, disk);
    CHECK(g_panel.page == M_DISK && g_listener.turned == 1);
    press_and_let_go(day, disk);  // changed their mind
    CHECK(g_view.state->range != RANGE_DAY && g_panel.page == M_DISK);
    press_and_let_go(day, day);
    CHECK(g_view.state->range == RANGE_DAY);
    press_and_let_go(settings, settings);
    CHECK(g_listener.settings == 1);
}

static void the_keyboard_reaches_everything(void) {
    show(M_POWER);
    type(NSRightArrowFunctionKey);
    CHECK(g_panel.page == M_CPU);
    type(NSLeftArrowFunctionKey);
    CHECK(g_panel.page == M_POWER);

    show(M_CPU);
    type(NSDownArrowFunctionKey);
    CHECK(g_view.state->focus == R_APP);
    int first = g_view.state->focus_index;
    type(NSDownArrowFunctionKey);
    CHECK(g_view.state->focus == R_APP && g_view.state->focus_index != first);
    type(NSUpArrowFunctionKey);
    CHECK(g_view.state->focus_index == first);

    show(M_CPU);
    unsigned seen = 0;
    for (NSUInteger i = 0; i < elements().count; i++) type(NSTabCharacter), seen |= 1u << g_view.state->focus;
    CHECK(seen == (1u << R_TILE | 1u << R_RANGE | 1u << R_APP | 1u << R_ACTIVITY_MONITOR | 1u << R_SETTINGS));
    for (int i = 0; i < MAX_REGIONS && (g_view.state->focus != R_RANGE || g_view.state->focus_index != RANGE_WEEK); i++) type(NSTabCharacter);
    type(' ');
    CHECK(g_view.state->range == RANGE_WEEK);
    type(27);
    CHECK(g_panel.page == -1);
}

static void voiceover_is_told_the_same(void) {
    show(M_MEMORY);
    int chosen = 0;
    for (RegionElement *e in elements()) {
        region_kind_t kind = e.region.kind;
        CHECK(kind == R_TEXT ? [e.accessibilityValue length] > 2 : e.accessibilityLabel.length > 0);
        CHECK(!NSIsEmptyRect(e.accessibilityFrame));
        if (is_choice(kind)) chosen += e.isAccessibilitySelected;
    }
    CHECK(chosen == 2);  // a page and a range
    RegionElement *tile = element(R_TILE, M_MEMORY);
    CHECK(tile.isAccessibilitySelected && [tile.accessibilityLabel hasPrefix:@"Memory, "]);
    CHECK(element(R_TILE, M_MEMORY) == tile);  // the same one, or VoiceOver loses its place
    CHECK(!element(R_CHART, -1).accessibilityPerformPress);
    CHECK(element(R_TILE, M_GPU).accessibilityPerformPress && g_panel.page == M_GPU);
}

static void only_what_the_user_started_can_be_quit(void) {
    app_t a = {.name = "test_window", .pid = getpid(), .own = 1}, other = a, system = a, first = a;
    CHECK(may_quit(&a, nil, @"/opt/tool/bin/tool"));
    CHECK(!may_quit(&a, nil, nil));
    for (NSString *path in @[@"/System/Library/CoreServices/loginwindow.app/Contents/MacOS/loginwindow", @"/usr/libexec/tool", @"/usr/sbin/tool", @"/sbin/tool"])
        CHECK(!may_quit(&a, nil, path));
    strlcpy(other.name, "Another", sizeof other.name);  // had this number before
    system.own = 0;
    first.pid = 1;
    CHECK(!may_quit(&other, nil, @"/opt/x") && !may_quit(&system, nil, @"/opt/x") && !may_quit(&first, nil, @"/opt/x"));
}

int main(void) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        config_t c;
        config_default(&c);
        engine_init(&c, NULL, (engine_events_t){0});
        demo_history();
        g_listener = [Listener new];
        g_panel = [PanelWindow new];
        g_panel.pageDelegate = g_listener;
        g_view = object_getIvar(g_panel, class_getInstanceVariable(PanelWindow.class, "_view"));
        RUN(a_click_does_what_it_is_on);
        RUN(the_keyboard_reaches_everything);
        RUN(voiceover_is_told_the_same);
        RUN(only_what_the_user_started_can_be_quit);
        engine_close();
    }
    return report();
}
