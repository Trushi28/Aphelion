#include "appkit.h"

static void say(NSString *f) { printf("%s\n", f.UTF8String); }
static NSString *shape(NSRect r) { return NSStringFromRect(r); }

@interface Sketch : NSView {
    NSPoint at;
    BOOL inside;
    int clicks;
}
@end
@implementation Sketch
- (void)drawRect:(NSRect)r {
    (void)r;
    [[NSColor colorWithSRGBRed:0.90 green:0.94 blue:1 alpha:1] setFill];
    NSRectFill(self.bounds);
    [[NSColor colorWithSRGBRed:0.23 green:0.45 blue:0.91 alpha:1] set];
    NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(at.x - 8, at.y - 8, 16, 16)];
    [p fill];
    [[NSColor orangeColor] setStroke];
    NSBezierPath *line = [NSBezierPath bezierPath];
    [line moveToPoint:NSMakePoint(4, 4)];
    [line lineToPoint:NSMakePoint(self.bounds.size.width - 4, self.bounds.size.height - 4)];
    line.lineWidth = 2;
    [line stroke];
    [[NSString stringWithFormat:@"%d", clicks] drawAtPoint:NSMakePoint(6, self.bounds.size.height - 18) withAttributes:[NSDictionary dictionaryWithObjects:(const id[]){ [NSFont boldSystemFontOfSize:12] } forKeys:(const id[]){ NSFontAttributeName } count:1]];
}
- (BOOL)acceptsFirstResponder { return YES; }
- (void)mouseDown:(NSEvent *)e {
    at = [self convertPoint:e.locationInWindow fromView:nil];
    ++clicks;
    printf("sketch down %.0f %.0f clicks %ld\n", at.x, at.y, e.clickCount);
    [self.window makeFirstResponder:self];
    self.needsDisplay = YES;
}
- (void)mouseDragged:(NSEvent *)e {
    at = [self convertPoint:e.locationInWindow fromView:nil];
    self.needsDisplay = YES;
}
- (void)mouseUp:(NSEvent *)e {
    (void)e;
    printf("sketch up %.0f %.0f\n", at.x, at.y);
}
- (void)scrollWheel:(NSEvent *)e { printf("sketch wheel %.0f\n", e.scrollingDeltaY); }
- (void)keyDown:(NSEvent *)e { printf("sketch key %s code %d flags %lx\n", e.characters.UTF8String, e.keyCode, (e.modifierFlags >> 16) & 0xFE); }
@end

@interface Master : NSObject <NSApplicationDelegate> {
    NSWindow *window;
    NSTextField *name, *greeting, *secret;
    NSSlider *slider;
    NSProgressIndicator *bar;
    NSPopUpButton *fruit;
    NSTextField *amount;
    NSArray *rows;
    NSTableView *table;
}
@end
@implementation Master
- (NSTextField *)label:(NSString *)s at:(NSRect)r {
    NSTextField *t = [NSTextField labelWithString:s];
    t.frame = r;
    [window.contentView addSubview:t];
    return t;
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    say([NSString stringWithFormat:@"launched %@", n.name]);
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(100, 100, 560, 420) styleMask:15 backing:2 defer:NO];
    window.title = @"Controls";
    window.delegate = self;
    NSView *v = window.contentView;
    [self label:@"Your name:" at:NSMakeRect(20, 380, 80, 18)];
    name = [[NSTextField alloc] initWithFrame:NSMakeRect(104, 376, 180, 24)];
    name.placeholderString = @"nobody yet";
    name.delegate = self;
    [v addSubview:name];
    secret = [[NSSecureTextField alloc] initWithFrame:NSMakeRect(104, 344, 180, 24)];
    secret.target = self;
    secret.action = @selector(told:);
    [self label:@"Secret:" at:NSMakeRect(20, 348, 80, 18)];
    [v addSubview:secret];
    NSButton *greet = [NSButton buttonWithTitle:@"Greet" target:self action:@selector(greet:)];
    greet.frame = NSMakeRect(290, 372, 90, 32);
    greet.keyEquivalent = @"\r";
    [v addSubview:greet];
    greeting = [self label:@"Hello." at:NSMakeRect(390, 380, 160, 18)];
    greeting.font = [NSFont boldSystemFontOfSize:13];
    NSButton *check = [NSButton checkboxWithTitle:@"With sugar" target:self action:@selector(checked:)];
    check.frame = NSMakeRect(20, 312, 120, 18);
    [v addSubview:check];
    for (int i = 0; i < 3; ++i) {
        NSButton *r = [NSButton radioButtonWithTitle:(i == 0 ? @"Small" : i == 1 ? @"Medium" : @"Large") target:self action:@selector(sized:)];
        r.frame = NSMakeRect(150 + 85 * i, 312, 80, 18);
        r.tag = i;
        r.state = i == 1;
        [v addSubview:r];
    }
    slider = [NSSlider sliderWithValue:25 minValue:0 maxValue:100 target:self action:@selector(slid:)];
    slider.frame = NSMakeRect(20, 280, 200, 24);
    [v addSubview:slider];
    amount = [self label:@"25" at:NSMakeRect(228, 283, 40, 18)];
    bar = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(280, 282, 260, 18)];
    bar.indeterminate = NO;
    bar.doubleValue = 25;
    [v addSubview:bar];
    fruit = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(14, 240, 150, 32) pullsDown:NO];
    [fruit addItemsWithTitles:[NSArray arrayWithObjects:@"Apple", @"Pear", @"Plum", nil]];
    fruit.target = self;
    fruit.action = @selector(picked:);
    [v addSubview:fruit];
    NSSegmentedControl *seg = [NSSegmentedControl segmentedControlWithLabels:[NSArray arrayWithObjects:@"Day", @"Week", @"Month", nil] trackingMode:0 target:self action:@selector(spanned:)];
    seg.frame = NSMakeRect(180, 244, 180, 24);
    seg.selectedSegment = 0;
    [v addSubview:seg];
    NSStepper *step = [[NSStepper alloc] initWithFrame:NSMakeRect(380, 242, 19, 28)];
    step.maxValue = 9;
    step.target = self;
    step.action = @selector(stepped:);
    [v addSubview:step];
    NSSwitch *sw = [[NSSwitch alloc] initWithFrame:NSMakeRect(420, 244, 38, 24)];
    sw.target = self;
    sw.action = @selector(switched:);
    [v addSubview:sw];
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(20, 20, 300, 200)];
    scroll.hasVerticalScroller = YES;
    scroll.borderType = 1;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    table = [[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 300, 200)];
    NSTableColumn *a = [[NSTableColumn alloc] initWithIdentifier:@"name"], *b = [[NSTableColumn alloc] initWithIdentifier:@"size"];
    a.title = @"Planet";
    a.width = 140;
    b.title = @"Kilometres across";
    b.width = 120;
    [table addTableColumn:a];
    [table addTableColumn:b];
    rows = [@"Mercury 4879,Venus 12104,Earth 12742,Mars 6779,Jupiter 139820,Saturn 116460,Uranus 50724,Neptune 49244,Pluto 2377,Ceres 939,Eris 2326" componentsSeparatedByString:@","];
    table.dataSource = self;
    table.delegate = self;
    table.usesAlternatingRowBackgroundColors = YES;
    scroll.documentView = table;
    [v addSubview:scroll];
    NSBox *box = [[NSBox alloc] initWithFrame:NSMakeRect(336, 20, 204, 206)];
    box.title = @"Sketch";
    box.autoresizingMask = NSViewMinXMargin | NSViewHeightSizable;
    [v addSubview:box];
    Sketch *s = [[Sketch alloc] initWithFrame:NSInsetRect(box.contentView.bounds, 4, 4)];
    s.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    s.toolTip = @"Click to move the dot";
    [box.contentView addSubview:s];
    for (NSView *u in v.subviews)
        if (!u.autoresizingMask) u.autoresizingMask = NSViewMinYMargin;
    [window center];
    [window makeKeyAndOrderFront:nil];
    say([NSString stringWithFormat:@"window %d key %d frame %@", window.isVisible, window.isKeyWindow, shape(v.frame)]);
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t {
    (void)t;
    return (NSInteger)rows.count;
}
- (id)tableView:(NSTableView *)t objectValueForTableColumn:(NSTableColumn *)c row:(NSInteger)r {
    (void)t;
    return [[[rows objectAtIndex:(NSUInteger)r] componentsSeparatedByString:@" "] objectAtIndex:[c.identifier isEqualToString:@"name"] ? 0 : 1];
}
- (void)tableViewSelectionDidChange:(NSNotification *)n {
    (void)n;
    say([NSString stringWithFormat:@"row %ld", table.selectedRow]);
}
- (void)controlTextDidChange:(NSNotification *)n { say([NSString stringWithFormat:@"typing %@", ((NSTextField *)n.object).stringValue]); }
- (void)controlTextDidEndEditing:(NSNotification *)n { say([NSString stringWithFormat:@"typed %@", ((NSTextField *)n.object).stringValue]); }
- (void)greet:(id)s {
    (void)s;
    greeting.stringValue = [NSString stringWithFormat:@"Hello, %@!", name.stringValue];
    say(greeting.stringValue);
}
- (void)told:(NSTextField *)s { say([NSString stringWithFormat:@"secret has %lu letters", s.stringValue.length]); }
- (void)checked:(NSButton *)s { say([NSString stringWithFormat:@"%@ %ld", s.title, s.state]); }
- (void)sized:(NSButton *)s { say([NSString stringWithFormat:@"%@ %ld", s.title, s.tag]); }
- (void)slid:(NSSlider *)s {
    amount.stringValue = [NSString stringWithFormat:@"%.0f", s.doubleValue];
    bar.doubleValue = s.doubleValue;
    say([NSString stringWithFormat:@"slid %.0f", s.doubleValue]);
}
- (void)picked:(NSPopUpButton *)s { say([NSString stringWithFormat:@"picked %@ %ld", s.titleOfSelectedItem, s.indexOfSelectedItem]); }
- (void)spanned:(NSSegmentedControl *)s { say([NSString stringWithFormat:@"segment %ld", s.selectedSegment]); }
- (void)stepped:(NSStepper *)s { say([NSString stringWithFormat:@"step %ld", s.integerValue]); }
- (void)switched:(NSSwitch *)s { say([NSString stringWithFormat:@"switch %ld", s.state]); }
- (BOOL)windowShouldClose:(NSWindow *)w {
    say([NSString stringWithFormat:@"closing %@", w.title]);
    return YES;
}
- (void)windowDidResize:(NSNotification *)n {
    (void)n;
    say([NSString stringWithFormat:@"now %@", shape(window.contentView.frame)]);
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a {
    (void)a;
    return YES;
}
- (void)applicationWillTerminate:(NSNotification *)n {
    (void)n;
    say(@"goodbye");
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:0];
        static Master *master;
        master = [Master new];
        app.delegate = master;
        NSMenu *bar = [NSMenu new];
        NSMenuItem *first = [NSMenuItem new];
        [bar addItem:first];
        NSMenu *own = [[NSMenu alloc] initWithTitle:@"Controls"];
        [own addItemWithTitle:@"Quit Controls" action:@selector(terminate:) keyEquivalent:@"q"];
        first.submenu = own;
        app.mainMenu = bar;
        [app run];
    }
    return 0;
}
