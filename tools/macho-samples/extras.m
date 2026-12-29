#include "appkit.h"

static void say(NSString *f, ...) __attribute__((format(__NSString__, 1, 2)));
typedef __builtin_va_list va_list;
@interface NSString (Lists)
- (instancetype)initWithFormat:(NSString *)f arguments:(va_list)a;
@end
static void say(NSString *f, ...) {
    va_list a;
    __builtin_va_start(a, f);
    NSString *s = [[NSString alloc] initWithFormat:f arguments:a];
    __builtin_va_end(a);
    printf("%s\n", s.UTF8String);
}

@interface NSWindowController : NSResponder
@property(strong) NSWindow *window;
- (instancetype)initWithWindow:(NSWindow *)w;
- (void)showWindow:(id)s;
@end
@interface NSViewController : NSResponder
@property(strong) NSView *view;
@property(copy) NSString *title;
- (void)loadView;
- (void)viewDidLoad;
@end
@interface NSWindow (Keeper)
@property(strong) NSViewController *contentViewController;
@property(readonly) NSWindow *attachedSheet;
@end

/// Paints a square that lights up under the pointer, scrolls and opens a menu.
@interface Tile : NSView {
    BOOL lit;
    NSTrackingArea *area;
}
@end
@implementation Tile
- (BOOL)isFlipped { return YES; }
- (void)updateTrackingAreas {
    if (!area) {
        area = [[NSTrackingArea alloc] initWithRect:NSZeroRect options:NSTrackingMouseEnteredAndExited | NSTrackingActiveAlways | NSTrackingInVisibleRect owner:self userInfo:nil];
        [self addTrackingArea:area];
    }
}
- (void)mouseEntered:(NSEvent *)e {
    (void)e;
    lit = YES;
    self.needsDisplay = YES;
    say(@"in");
}
- (void)mouseExited:(NSEvent *)e {
    (void)e;
    lit = NO;
    self.needsDisplay = YES;
    say(@"out");
}
- (void)drawRect:(NSRect)r {
    for (int y = (int)(r.origin.y / 40); y * 40 < r.origin.y + r.size.height; ++y)
        for (int x = (int)(r.origin.x / 40); x * 40 < r.origin.x + r.size.width; ++x) {
            [[NSColor colorWithSRGBRed:x / 12.0 green:y / 12.0 blue:lit ? 1 : 0.5 alpha:1] set];
            NSRectFill(NSMakeRect(x * 40 + 1, y * 40 + 1, 38, 38));
        }
}
- (void)first:(NSMenuItem *)i { say(@"chose %@ with %@", i.title, i.representedObject); }
- (void)mouseDown:(NSEvent *)e {
    NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    say(@"tile %d %d", (int)p.x / 40, (int)p.y / 40);
}
@end

@interface Pane : NSViewController {
    int count;
    NSTextField *shown;
}
@end
@implementation Pane
- (void)loadView {
    self.view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 240, 100)];
}
- (void)viewDidLoad {
    say(@"pane loaded");
    shown = [NSTextField labelWithString:@"0"];
    NSButton *more = [NSButton buttonWithTitle:@"More" target:self action:@selector(more:)], *less = [NSButton buttonWithTitle:@"Less" target:self action:@selector(less:)];
    NSStackView *s = [NSStackView stackViewWithViews:[NSArray arrayWithObjects:less, shown, more, nil]];
    s.frame = NSMakeRect(20, 40, 200, 32);
    [self.view addSubview:s];
    [NSTimer scheduledTimerWithTimeInterval:0.05 repeats:YES block:^(NSTimer *t) {
        if (++self->count < 3) return;
        [t invalidate];
        self->shown.integerValue = self->count;
        say(@"counted to %d", self->count);
    }];
}
- (void)more:(id)s {
    (void)s;
    shown.integerValue = ++count;
    say(@"count %@", shown.stringValue);
}
- (void)less:(id)s {
    (void)s;
    shown.integerValue = --count;
    say(@"count %@", shown.stringValue);
}
@end

@interface Extras : NSObject <NSApplicationDelegate, NSWindowDelegate> {
    NSWindow *window, *sheet;
    NSWindowController *keeper;
    NSTabView *tabs;
    NSTableView *table;
    NSTextField *number;
}
@end
@implementation Extras
- (NSView *)tab:(NSString *)label {
    NSTabViewItem *i = [[NSTabViewItem alloc] initWithIdentifier:label];
    i.label = label;
    NSView *v = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 440, 280)];
    i.view = v;
    [tabs addTabViewItem:i];
    return v;
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    (void)n;
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 360) styleMask:15 backing:2 defer:NO];
    window.title = @"Extras";
    window.delegate = self;
    tabs = [[NSTabView alloc] initWithFrame:NSInsetRect(window.contentView.bounds, 20, 20)];
    tabs.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [window.contentView addSubview:tabs];
    NSView *one = [self tab:@"Tiles"], *two = [self tab:@"List"], *three = [self tab:@"Split"];
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSInsetRect(one.bounds, 10, 10)];
    scroll.hasVerticalScroller = scroll.hasHorizontalScroller = YES;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    Tile *tile = [[Tile alloc] initWithFrame:NSMakeRect(0, 0, 640, 640)];
    NSMenu *m = [[NSMenu alloc] initWithTitle:@""];
    for (NSString *s in [NSArray arrayWithObjects:@"Paint", @"Erase", nil]) {
        NSMenuItem *i = [m addItemWithTitle:s action:@selector(first:) keyEquivalent:@""];
        i.target = tile;
        i.representedObject = s.uppercaseString;
    }
    NSMenuItem *deeper = [m addItemWithTitle:@"More" action:NULL keyEquivalent:@""];
    deeper.submenu = [[NSMenu alloc] initWithTitle:@"More"];
    NSMenuItem *last = [deeper.submenu addItemWithTitle:@"Deep" action:@selector(first:) keyEquivalent:@""];
    last.target = tile;
    last.representedObject = [NSNumber numberWithInt:7];
    tile.menu = m;
    scroll.documentView = tile;
    [one addSubview:scroll];

    scroll = [[NSScrollView alloc] initWithFrame:NSInsetRect(two.bounds, 10, 10)];
    scroll.hasVerticalScroller = YES;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    table = [[NSTableView alloc] initWithFrame:scroll.bounds];
    table.rowHeight = 28;
    table.allowsMultipleSelection = YES;
    NSTableColumn *c = [[NSTableColumn alloc] initWithIdentifier:@"on"], *d = [[NSTableColumn alloc] initWithIdentifier:@"name"];
    c.width = 60;
    d.title = @"Name";
    [table addTableColumn:c];
    [table addTableColumn:d];
    table.delegate = self;
    table.dataSource = self;
    table.target = self;
    table.doubleAction = @selector(opened:);
    scroll.documentView = table;
    [two addSubview:scroll];

    NSSplitView *split = [[NSSplitView alloc] initWithFrame:three.bounds];
    split.vertical = YES;
    split.dividerStyle = 2;
    split.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    NSBox *left = [[NSBox alloc] initWithFrame:NSMakeRect(0, 0, 100, 280)], *right = [[NSBox alloc] initWithFrame:NSMakeRect(0, 0, 300, 280)];
    left.title = @"Left";
    right.boxType = 4;
    right.fillColor = [NSColor colorWithSRGBRed:0.8 green:0.95 blue:0.8 alpha:1];
    right.cornerRadius = 8;
    [split addSubview:left];
    [split addSubview:right];
    [three addSubview:split];
    [split setPosition:150 ofDividerAtIndex:0];
    say(@"split %@ %@", NSStringFromRect(left.frame), NSStringFromRect(right.frame));
    [window makeKeyAndOrderFront:nil];

    NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 240, 100) styleMask:3 backing:2 defer:NO];
    w.contentViewController = [Pane new];
    w.title = @"Counter";
    keeper = [[NSWindowController alloc] initWithWindow:w];
    [keeper showWindow:nil];
    say(@"%lu windows, key is %@", NSApp.windows.count, NSApp.keyWindow.title);
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t {
    (void)t;
    return 1000;
}
- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)c row:(NSInteger)r {
    (void)t;
    if ([c.identifier isEqualToString:@"on"]) {
        NSButton *b = [NSButton checkboxWithTitle:@"" target:self action:@selector(ticked:)];
        b.tag = r;
        return b;
    }
    return [NSTextField labelWithString:[NSString stringWithFormat:@"Row number %ld", r]];
}
- (void)ticked:(NSButton *)b { say(@"ticked %ld %ld", b.tag, b.state); }
- (void)opened:(NSTableView *)t { say(@"opened %ld", t.clickedRow); }
- (void)tableViewSelectionDidChange:(NSNotification *)n {
    (void)n;
    say(@"%lu chosen, last %ld", table.selectedRowIndexes.count, table.selectedRow);
}
- (void)ask:(id)s {
    (void)s;
    sheet = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 260, 90) styleMask:1 backing:2 defer:NO];
    number = [[NSTextField alloc] initWithFrame:NSMakeRect(20, 50, 220, 24)];
    NSNumberFormatter *f = [NSNumberFormatter new];
    f.numberStyle = 1;
    f.maximumFractionDigits = 2;
    number.formatter = f;
    [sheet.contentView addSubview:number];
    NSButton *b = [NSButton buttonWithTitle:@"Done" target:self action:@selector(answer:)];
    b.frame = NSMakeRect(160, 10, 80, 32);
    b.keyEquivalent = @"\r";
    [sheet.contentView addSubview:b];
    [window beginSheet:sheet completionHandler:^(NSInteger code) { say(@"sheet over with %ld", code); }];
    say(@"sheet up: %d", window.attachedSheet == sheet);
}
- (void)answer:(id)s {
    (void)s;
    say(@"number %.2f shown as %@", number.doubleValue, number.stringValue);
    [window endSheet:sheet returnCode:42];
    sheet = nil;
}
- (void)clip:(id)s {
    (void)s;
    NSPasteboard *p = NSPasteboard.generalPasteboard;
    say(@"clip holds %@", [p stringForType:NSPasteboardTypeString]);
    [p clearContents];
    [p setString:@"from a Mac" forType:NSPasteboardTypeString];
}
- (void)trouble:(id)s {
    (void)s;
    say(@"trouble ahead");
    [[NSArray array] objectAtIndex:3];
}
- (void)windowWillClose:(NSNotification *)n { say(@"%@ closes", ((NSWindow *)n.object).title); }
- (void)windowDidBecomeKey:(NSNotification *)n { say(@"%@ is key", ((NSWindow *)n.object).title); }
- (void)windowDidResignKey:(NSNotification *)n { say(@"%@ is not key", ((NSWindow *)n.object).title); }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a {
    (void)a;
    return YES;
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        Extras *e = [Extras new];
        app.delegate = e;
        NSMenu *bar = [NSMenu new];
        for (NSString *title in [NSArray arrayWithObjects:@"Extras", @"Do", nil]) {
            NSMenuItem *i = [NSMenuItem new];
            [bar addItem:i];
            i.submenu = [[NSMenu alloc] initWithTitle:title];
        }
        [((NSMenuItem *)[bar.itemArray objectAtIndex:0]).submenu addItemWithTitle:@"Quit" action:@selector(terminate:) keyEquivalent:@"q"];
        NSMenu *m = ((NSMenuItem *)[bar.itemArray objectAtIndex:1]).submenu;
        [m addItemWithTitle:@"Ask" action:@selector(ask:) keyEquivalent:@"1"];
        [m addItemWithTitle:@"Clip" action:@selector(clip:) keyEquivalent:@"2"];
        [m addItemWithTitle:@"Trouble" action:@selector(trouble:) keyEquivalent:@"3"];
        app.mainMenu = bar;
        [app run];
    }
    return 0;
}
