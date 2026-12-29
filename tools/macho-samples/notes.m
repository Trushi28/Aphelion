#include "appkit.h"

static void say(NSString *f) { printf("%s\n", f.UTF8String); }

@interface Notes : NSObject <NSApplicationDelegate, NSWindowDelegate> {
    NSWindow *window;
    NSTextView *text;
    NSTextField *status;
    NSString *path;
    BOOL wraps;
}
@end
@implementation Notes
- (void)show {
    NSString *all = text.string;
    NSRange r = text.selectedRange;
    NSUInteger line = [[all substringToIndex:r.location] componentsSeparatedByString:@"\n"].count;
    status.stringValue = [NSString stringWithFormat:@"%lu letters, line %lu", all.length, line];
}
- (void)rename {
    window.title = path ? path.lastPathComponent : @"Untitled";
}
- (void)applicationDidFinishLaunching:(NSNotification *)n {
    (void)n;
    window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 520, 360) styleMask:15 backing:2 defer:NO];
    window.delegate = self;
    window.contentMinSize = NSMakeSize(300, 200);
    NSView *v = window.contentView;
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 24, 520, 336)];
    scroll.hasVerticalScroller = YES;
    scroll.autohidesScrollers = YES;
    scroll.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 520, 336)];
    text.minSize = NSMakeSize(0, 336);
    text.maxSize = NSMakeSize(1e7, 1e7);
    text.verticallyResizable = YES;
    text.autoresizingMask = NSViewWidthSizable;
    text.allowsUndo = YES;
    text.richText = NO;
    text.font = [NSFont userFixedPitchFontOfSize:13];
    text.delegate = self;
    scroll.documentView = text;
    [v addSubview:scroll];
    status = [NSTextField labelWithString:@""];
    status.frame = NSMakeRect(10, 4, 500, 16);
    status.autoresizingMask = NSViewWidthSizable;
    status.textColor = NSColor.secondaryLabelColor;
    status.font = [NSFont systemFontOfSize:11];
    [v addSubview:status];
    [self rename];
    [self show];
    [window center];
    [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:text];
}
- (void)textDidChange:(NSNotification *)n {
    (void)n;
    window.documentEdited = YES;
    [self show];
}
- (void)textViewDidChangeSelection:(NSNotification *)n {
    (void)n;
    [self show];
}
- (void)newDocument:(id)s {
    (void)s;
    text.string = @"";
    path = nil;
    window.documentEdited = NO;
    [self rename];
    [self show];
}
- (void)openDocument:(id)s {
    (void)s;
    NSOpenPanel *p = [NSOpenPanel openPanel];
    p.directoryURL = [NSURL fileURLWithPath:NSTemporaryDirectory()];
    if ([p runModal] != 1) return say(@"no file chosen");
    NSError *e = nil;
    NSString *all = [NSString stringWithContentsOfFile:p.URL.path encoding:NSUTF8StringEncoding error:&e];
    if (!all) return say(e.localizedDescription);
    path = p.URL.path;
    text.string = all;
    window.documentEdited = NO;
    [self rename];
    [self show];
    say([NSString stringWithFormat:@"opened %@", path.lastPathComponent]);
}
- (void)saveDocument:(id)s {
    (void)s;
    if (!path) {
        NSSavePanel *p = [NSSavePanel savePanel];
        p.directoryURL = [NSURL fileURLWithPath:NSTemporaryDirectory()];
        p.nameFieldStringValue = @"note";
        p.allowedFileTypes = [NSArray arrayWithObject:@"txt"];
        if ([p runModal] != 1) return say(@"not saved");
        path = p.URL.path;
    }
    NSError *e = nil;
    if (![text.string writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:&e]) return say(e.localizedDescription);
    window.documentEdited = NO;
    [self rename];
    say([NSString stringWithFormat:@"saved %@ with %lu letters", path.lastPathComponent, text.string.length]);
}
- (void)count:(id)s {
    (void)s;
    NSAlert *a = [NSAlert new];
    a.messageText = [NSString stringWithFormat:@"%lu letters", text.string.length];
    a.informativeText = @"Every sign counts, spaces and line ends too.";
    [a addButtonWithTitle:@"Good"];
    [a addButtonWithTitle:@"Cancel"];
    [a beginSheetModalForWindow:window completionHandler:^(NSInteger code) { say([NSString stringWithFormat:@"sheet gave %ld", code]); }];
}
- (void)shout:(id)s {
    (void)s;
    NSRange r = text.selectedRange;
    [text insertText:[text.string substringWithRange:r].uppercaseString replacementRange:r];
}
- (void)wrap:(NSMenuItem *)i {
    wraps = !wraps;
    say([NSString stringWithFormat:@"%@ %d", i.title, wraps]);
}
- (BOOL)validateMenuItem:(NSMenuItem *)i {
    if (i.action == @selector(shout:)) return text.selectedRange.length != 0;
    if (i.action == @selector(wrap:)) i.state = wraps;
    return YES;
}
- (BOOL)windowShouldClose:(NSWindow *)w {
    if (!w.isDocumentEdited) return YES;
    NSAlert *a = [NSAlert new];
    a.messageText = @"Leave without saving?";
    [a addButtonWithTitle:@"Leave"];
    [a addButtonWithTitle:@"Cancel"];
    NSInteger code = [a runModal];
    say([NSString stringWithFormat:@"leaving %ld", code]);
    return code == 1000;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a {
    (void)a;
    return YES;
}
@end

static NSMenu *under(NSMenu *bar, NSString *title) {
    NSMenuItem *i = [NSMenuItem new];
    [bar addItem:i];
    NSMenu *m = [[NSMenu alloc] initWithTitle:title];
    i.submenu = m;
    return m;
}

int main(void) {
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:0];
        Notes *notes = [Notes new];
        app.delegate = notes;
        NSMenu *bar = [NSMenu new];
        NSMenu *own = under(bar, @"Notes");
        [own addItemWithTitle:@"About Notes" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
        [own addItem:NSMenuItem.separatorItem];
        [own addItemWithTitle:@"Quit Notes" action:@selector(terminate:) keyEquivalent:@"q"];
        NSMenu *file = under(bar, @"File");
        [file addItemWithTitle:@"New" action:@selector(newDocument:) keyEquivalent:@"n"];
        [file addItemWithTitle:@"Open..." action:@selector(openDocument:) keyEquivalent:@"o"];
        [file addItem:NSMenuItem.separatorItem];
        [file addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
        [file addItemWithTitle:@"Save..." action:@selector(saveDocument:) keyEquivalent:@"s"];
        NSMenu *edit = under(bar, @"Edit");
        [edit addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
        [edit addItemWithTitle:@"Redo" action:@selector(redo:) keyEquivalent:@"Z"];
        [edit addItem:NSMenuItem.separatorItem];
        [edit addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
        [edit addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
        [edit addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
        [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
        [edit addItem:NSMenuItem.separatorItem];
        [edit addItemWithTitle:@"Shout" action:@selector(shout:) keyEquivalent:@""];
        NSMenu *view = under(bar, @"View");
        [view addItemWithTitle:@"Wrap Lines" action:@selector(wrap:) keyEquivalent:@""];
        [view addItemWithTitle:@"Count Letters" action:@selector(count:) keyEquivalent:@"L"];
        app.mainMenu = bar;
        [app run];
    }
    return 0;
}
