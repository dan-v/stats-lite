#import "SettingsWindow.h"

#import <UserNotifications/UserNotifications.h>

#include "Look.h"
#include "Preferences.h"
#include "engine.h"
#include "metric.h"

#define WIDTH 420
#define MARGIN 20
#define ROW 26
#define STYLES 240  // the column with the choices

static NSPasteboardType const kRow = @"dev.statslite.row";
static NSString *const kReleases = @"https://github.com/dan-v/stats-lite/releases/latest";
static NSString *const kNotificationSettings = @"x-apple.systempreferences:com.apple.Notifications-Settings.extension";

static NSColor *color_of(metric_t m) {
    return [NSColor colorWithName:nil dynamicProvider:^(NSAppearance *appearance) {
        color_t c = theme(look_of_appearance(appearance))->metric[m];
        return ns_color(c);
    }];
}

static NSTextField *label(NSString *text, CGFloat size, NSColor *color) {
    NSTextField *l = [NSTextField labelWithString:text];
    l.font = [NSFont systemFontOfSize:size];
    l.textColor = color;
    return l;
}

@interface OrderTable : NSTableView
@property (nonatomic, copy) void (^moveSelected)(int step);
@end

@implementation OrderTable
- (void)keyDown:(NSEvent *)e {  // Option with an arrow moves the selected row
    unichar key = e.charactersIgnoringModifiers.length ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    int step = key == NSUpArrowFunctionKey ? -1 : key == NSDownArrowFunctionKey ? 1 : 0;
    if (step && e.modifierFlags & NSEventModifierFlagOption) self.moveSelected(step);
    else [super keyDown:e];
}
@end

@interface SettingsWindow () <NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation SettingsWindow {
    void (^_changed)(void);
    config_t _config;
    tile_choice_t _row[M_COUNT];  // every metric this Mac has, the ones in the menu bar first; style 0: hidden
    int _rows;
    OrderTable *_table;
    NSButton *_login;
    NSTextField *_loginNote, *_alertNote;
}

- (instancetype)initWithChange:(void (^)(void))changed {
    self = [super initWithContentRect:NSMakeRect(0, 0, WIDTH, 400) styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                              backing:NSBackingStoreBuffered defer:YES];
    _changed = changed;
    self.title = @"Stats Lite Settings";
    self.releasedWhenClosed = NO;
    self.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace;
    [self loadRows];
    [self build];
    [self center];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(checkOutside) name:NSWindowDidBecomeKeyNotification object:self];
    return self;
}

- (void)loadRows {
    const state_t *s = engine_lock();
    _config = s->config;
    BOOL battery = s->snapshot.has_battery, gpu = s->snapshot.has_gpu;
    engine_unlock();
    unsigned seen = 0;
    for (int i = 0; i < _config.tiles + M_COUNT; i++) {
        tile_choice_t t = i < _config.tiles ? _config.tile[i] : (tile_choice_t){(uint8_t)(i - _config.tiles), 0};
        BOOL missing = (t.metric == M_BATTERY && !battery) || (t.metric == M_GPU && !gpu);
        if (seen & 1u << t.metric || (missing && !t.style)) continue;  // one that was chosen stays: it may only be silent for now
        seen |= 1u << t.metric;
        _row[_rows++] = t;
    }
}

- (void)apply {
    _config.tiles = 0;
    for (int i = 0; i < _rows; i++)
        if (_row[i].style) _config.tile[_config.tiles++] = _row[i];
    preferences_save(&_config);
    engine_configure(&_config);
    _changed();
}

// ---- The form ------------------------------------------------------------------------
- (NSButton *)checkbox:(NSString *)title on:(BOOL)on tag:(NSInteger)tag action:(SEL)action {
    NSButton *b = [NSButton checkboxWithTitle:title target:self action:action];
    b.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    b.tag = tag;
    return b;
}

- (NSSegmentedControl *)choice:(NSArray<NSString *> *)titles selected:(NSInteger)selected name:(NSString *)name action:(SEL)action {
    NSSegmentedControl *c = [NSSegmentedControl segmentedControlWithLabels:titles trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:action];
    c.selectedSegment = selected;
    c.accessibilityLabel = name;
    return c;
}

- (NSTextField *)note {  // says something only when there is something to say
    NSTextField *l = [NSTextField wrappingLabelWithString:@""];
    l.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    l.textColor = NSColor.secondaryLabelColor;
    // Wraps before the column would have to grow and push the labels out of the window.
    l.preferredMaxLayoutWidth = 200;
    l.hidden = YES;
    return l;
}

static void say(NSTextField *note, NSString *text) {
    note.stringValue = text ?: @"";
    note.hidden = !text;
}

- (NSView *)table {
    _table = [OrderTable new];
    _table.dataSource = self;
    _table.delegate = self;
    _table.rowHeight = ROW;
    _table.intercellSpacing = NSMakeSize(0, 0);
    _table.usesAlternatingRowBackgroundColors = YES;
    _table.style = NSTableViewStyleFullWidth;
    _table.columnAutoresizingStyle = NSTableViewFirstColumnOnlyAutoresizingStyle;
    _table.headerView = nil;
    _table.accessibilityLabel = @"Menu bar tiles";
    const struct { NSString *id; CGFloat width; } column[] = {{@"metric", WIDTH - 2 * MARGIN - STYLES}, {@"style", STYLES}};
    for (int i = 0; i < 2; i++) {
        NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:column[i].id];
        c.width = column[i].width;
        [_table addTableColumn:c];
    }
    __weak SettingsWindow *weak = self;
    _table.moveSelected = ^(int step) { [weak moveSelected:step]; };
    [_table registerForDraggedTypes:@[kRow]];
    _table.menu = [NSMenu new];
    [_table.menu addItemWithTitle:@"Move Up" action:@selector(moveRow:) keyEquivalent:@""].tag = -1;
    [_table.menu addItemWithTitle:@"Move Down" action:@selector(moveRow:) keyEquivalent:@""].tag = 1;
    for (NSMenuItem *item in _table.menu.itemArray) item.target = self;

    NSScrollView *scroll = [NSScrollView new];
    scroll.documentView = _table;
    scroll.borderType = NSBezelBorder;
    scroll.verticalScrollElasticity = NSScrollElasticityNone;
    [scroll.widthAnchor constraintEqualToConstant:WIDTH - 2 * MARGIN].active = YES;
    [scroll.heightAnchor constraintEqualToConstant:_rows * ROW + 2].active = YES;
    return scroll;
}

- (void)build {
    static NSString *const alerts[A_COUNT] = {
        [A_CPU] = @"The CPU is busy for 5 minutes", [A_MEMORY] = @"Memory runs out", [A_DISK] = @"The disk is almost full",
        [A_BATTERY] = @"The battery is at 20%", [A_HEAT] = @"The Mac runs hot",
    };
    NSMutableArray *alert = [NSMutableArray array];
    for (int i = 0; i < A_COUNT; i++) {
        BOOL battery = NO;
        for (int k = 0; k < _rows; k++) battery |= _row[k].metric == M_BATTERY;
        if (i != A_BATTERY || battery) [alert addObject:[self checkbox:alerts[i] on:_config.alerts >> i & 1 tag:i action:@selector(alertChanged:)]];
    }
    [alert addObject:_alertNote = [self note]];
    _login = [self checkbox:@"Open at login" on:login_item_enabled() tag:0 action:@selector(loginChanged:)];
    NSStackView *login = [NSStackView stackViewWithViews:@[_login, _loginNote = [self note]]];
    NSStackView *alertList = [NSStackView stackViewWithViews:alert];
    login.orientation = alertList.orientation = NSUserInterfaceLayoutOrientationVertical;
    login.alignment = alertList.alignment = NSLayoutAttributeLeading;
    login.spacing = alertList.spacing = 6;

    NSGridView *form = [NSGridView gridViewWithViews:@[
        @[label(@"Update every:", 13, NSColor.labelColor),
          [self choice:@[@"1 s", @"2 s", @"5 s"] selected:_config.refresh == 1 ? 0 : _config.refresh == 5 ? 2 : 1 name:@"Update every" action:@selector(refreshChanged:)]],
        @[label(@"Bars:", 13, NSColor.labelColor), [self choice:@[@"Color", @"Plain"] selected:_config.monochrome name:@"Bars" action:@selector(colorChanged:)]],
        @[label(@"Temperature:", 13, NSColor.labelColor), [self choice:@[@"°C", @"°F"] selected:_config.fahrenheit name:@"Temperature" action:@selector(unitChanged:)]],
        @[label(@"Notify when:", 13, NSColor.labelColor), alertList],
        @[NSGridCell.emptyContentView, login],
    ]];
    form.rowSpacing = 12;
    form.columnSpacing = 10;
    form.rowAlignment = NSGridRowAlignmentFirstBaseline;
    [form columnAtIndex:0].xPlacement = NSGridCellPlacementTrailing;

    NSString *version = [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"];
    NSTextField *about = label([@"Version " stringByAppendingString:version ?: @"?"], NSFont.smallSystemFontSize, NSColor.secondaryLabelColor);
    NSButton *update = [NSButton buttonWithTitle:@"Check for Updates" target:self action:@selector(checkForUpdates)];
    NSButton *quit = [NSButton buttonWithTitle:@"Quit" target:NSApp action:@selector(terminate:)];
    update.toolTip = @"Opens the latest release in your browser";
    NSStackView *footer = [NSStackView stackViewWithViews:@[about, [NSView new], update, quit]];
    [footer.widthAnchor constraintEqualToConstant:WIDTH - 2 * MARGIN].active = YES;

    NSStackView *all = [NSStackView stackViewWithViews:@[
        [self table], label(@"Tiles in the menu bar. Drag to reorder, or press Option with an arrow key.", NSFont.smallSystemFontSize, NSColor.secondaryLabelColor), form, footer]];
    all.orientation = NSUserInterfaceLayoutOrientationVertical;
    all.alignment = NSLayoutAttributeLeading;
    all.spacing = 18;
    [all setCustomSpacing:6 afterView:all.views[0]];
    all.edgeInsets = NSEdgeInsetsMake(MARGIN, MARGIN, MARGIN, MARGIN);
    self.contentView = all;
}

// ---- The table -----------------------------------------------------------------------
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t { return _rows; }

- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)c row:(NSInteger)row {
    metric_t m = (metric_t)_row[row].metric;
    NSString *name = @(metric_name(m));
    NSTableCellView *cell = [NSTableCellView new];
    NSView *content;
    if ([c.identifier isEqualToString:@"metric"]) {
        NSImageView *dot = [NSImageView imageViewWithImage:[NSImage imageWithSystemSymbolName:@"circle.fill" accessibilityDescription:nil]];
        dot.symbolConfiguration = [NSImageSymbolConfiguration configurationWithPointSize:8 weight:NSFontWeightRegular];
        dot.contentTintColor = color_of(m);
        content = [NSStackView stackViewWithViews:@[dot, label(name, 13, NSColor.labelColor)]];
    } else {  // the segments are the values of style_t, after "Off"
        NSSegmentedControl *style = [self choice:@[@"Off", @"Number", metric_has_graph(m) ? @"Bars" : @"Bar", @"Both"]
                                        selected:_row[row].style name:name action:@selector(styleChanged:)];
        style.controlSize = NSControlSizeSmall;
        style.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
        for (int i = 0; i < 4; i++) [style setWidth:54 forSegment:i];
        style.tag = m;
        content = style;
    }
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [cell addSubview:content];
    [content.centerYAnchor constraintEqualToAnchor:cell.centerYAnchor].active = YES;
    if ([c.identifier isEqualToString:@"metric"]) [content.leadingAnchor constraintEqualToAnchor:cell.leadingAnchor constant:8].active = YES;
    else [content.centerXAnchor constraintEqualToAnchor:cell.centerXAnchor].active = YES;
    return cell;
}

- (void)move:(NSInteger)from to:(NSInteger)to {
    if (from == to || from < 0 || to < 0 || from >= _rows || to >= _rows) return;
    tile_choice_t moved = _row[from];
    if (from < to) memmove(&_row[from], &_row[from + 1], (size_t)(to - from) * sizeof moved);
    else memmove(&_row[to + 1], &_row[to], (size_t)(from - to) * sizeof moved);
    _row[to] = moved;
    [_table moveRowAtIndex:from toIndex:to];
    [self apply];
}

- (void)moveSelected:(int)step { [self move:_table.selectedRow to:_table.selectedRow + step]; }
- (void)moveRow:(NSMenuItem *)item { [self move:_table.clickedRow to:_table.clickedRow + item.tag]; }

- (id<NSPasteboardWriting>)tableView:(NSTableView *)t pasteboardWriterForRow:(NSInteger)row {
    NSPasteboardItem *item = [NSPasteboardItem new];
    [item setString:@(row).stringValue forType:kRow];
    return item;
}

- (NSDragOperation)tableView:(NSTableView *)t validateDrop:(id<NSDraggingInfo>)info proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)op {
    return info.draggingSource == t && op == NSTableViewDropAbove ? NSDragOperationMove : NSDragOperationNone;
}

- (BOOL)tableView:(NSTableView *)t acceptDrop:(id<NSDraggingInfo>)info row:(NSInteger)row dropOperation:(NSTableViewDropOperation)op {
    NSInteger from = [info.draggingPasteboard stringForType:kRow].integerValue;
    [self move:from to:row > from ? row - 1 : row];
    return YES;
}

// ---- Changes -------------------------------------------------------------------------
- (void)styleChanged:(NSSegmentedControl *)c {
    for (int i = 0; i < _rows; i++)
        if (_row[i].metric == c.tag) _row[i].style = (uint8_t)c.selectedSegment;
    [self apply];
}

- (void)refreshChanged:(NSSegmentedControl *)c { _config.refresh = (int[]){1, 2, 5}[c.selectedSegment]; [self apply]; }
- (void)colorChanged:(NSSegmentedControl *)c { _config.monochrome = (int)c.selectedSegment; [self apply]; }
- (void)unitChanged:(NSSegmentedControl *)c { _config.fahrenheit = (int)c.selectedSegment; [self apply]; }

- (void)alertChanged:(NSButton *)b {
    _config.alerts ^= 1u << b.tag;
    [self apply];
    if (!_config.alerts) say(_alertNote, nil);
    if (b.state != NSControlStateValueOn) return;  // nothing to ask for
    __weak SettingsWindow *weak = self;
    [UNUserNotificationCenter.currentNotificationCenter requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound completionHandler:^(BOOL granted, NSError *error) {
        dispatch_async(dispatch_get_main_queue(), ^{
            [weak showRefusal:!granted];
            if (!granted && !error) [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:kNotificationSettings]];
        });
    }];
}

- (void)showRefusal:(BOOL)refused {
    say(_alertNote, refused ? @"macOS does not let Stats Lite notify you. Allow it under Notifications in System Settings." : nil);
}

- (void)loginChanged:(NSButton *)b {
    say(_loginNote, login_item_set(b.state == NSControlStateValueOn));
    b.state = login_item_enabled() ? NSControlStateValueOn : NSControlStateValueOff;
}

// What System Settings may have changed while this window was in the back.
- (void)checkOutside {
    BOOL login = login_item_enabled();
    _login.state = login ? NSControlStateValueOn : NSControlStateValueOff;
    if (login) say(_loginNote, nil);
    if (!_config.alerts) return;
    __weak SettingsWindow *weak = self;
    [UNUserNotificationCenter.currentNotificationCenter getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *s) {
        BOOL refused = s.authorizationStatus == UNAuthorizationStatusDenied;
        dispatch_async(dispatch_get_main_queue(), ^{ [weak showRefusal:refused]; });
    }];
}

- (void)checkForUpdates { [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:kReleases]]; }
@end
