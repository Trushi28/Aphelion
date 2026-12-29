#include "appkit.h"

static int checks, failed;
static void check(BOOL fine, const char *what) {
    ++checks;
    if (fine) return;
    ++failed;
    printf("FAIL %s\n", what);
}
static BOOL near(double a, double b) { return a - b < 0.01 && b - a < 0.01; }
static BOOL same(NSString *a, NSString *b) { return a == b || [a isEqualToString:b]; }
static BOOL box(NSRect r, double x, double y, double w, double h) { return near(r.origin.x, x) && near(r.origin.y, y) && near(r.size.width, w) && near(r.size.height, h); }
static BOOL raises(void (^b)(void)) {
    @try {
        b();
    } @catch (NSException *e) {
        return e.name != nil;
    }
    return NO;
}

@interface NSView (Parts)
@property(readonly) NSInteger tag;
@property(readonly) NSSize intrinsicContentSize, fittingSize;
@property(getter=isDescendantOf) BOOL none;
- (void)addSubview:(NSView *)v positioned:(NSInteger)how relativeTo:(NSView *)o;
- (void)replaceSubview:(NSView *)a with:(NSView *)b;
- (BOOL)isDescendantOf:(NSView *)v;
- (NSView *)ancestorSharedWithView:(NSView *)v;
- (void)setBoundsOrigin:(NSPoint)p;
- (void)setBoundsSize:(NSSize)s;
- (BOOL)isHiddenOrHasHiddenAncestor;
- (NSRect)convertRect:(NSRect)r fromView:(NSView *)v;
- (NSView *)nextKeyView;
- (void)setNextKeyView:(NSView *)v;
- (NSView *)nextValidKeyView;
- (void)viewWillMoveToSuperview:(NSView *)v;
- (void)viewDidMoveToSuperview;
- (void)viewDidHide;
- (void)viewDidUnhide;
- (void)setPostsFrameChangedNotifications:(BOOL)f;
- (void)layout;
- (void)setNeedsLayout:(BOOL)f;
- (void)layoutSubtreeIfNeeded;
- (NSScrollView *)enclosingScrollView;
- (void)scaleUnitSquareToSize:(NSSize)s;
@end
@interface NSImage (Parts)
- (BOOL)setName:(NSString *)n;
+ (NSImage *)imageNamed:(NSString *)n;
@end
@interface NSControl (Parts)
@property float floatValue;
@property(copy) NSAttributedString *attributedStringValue;
- (void)takeStringValueFrom:(id)o;
- (BOOL)sendAction:(SEL)a to:(id)t;
@end
@interface NSButton (Parts)
@property(copy) NSString *alternateTitle;
- (void)setNextState;
- (BOOL)performKeyEquivalent:(NSEvent *)e;
@end
@interface NSSlider (Parts)
- (double)tickMarkValueAtIndex:(NSInteger)i;
- (double)closestTickMarkValueToValue:(double)v;
@property(readonly) BOOL isVertical;
@end
@interface NSStepper (Parts)
@property BOOL valueWraps, autorepeat;
@end
@interface NSProgressIndicator (Parts)
- (void)incrementBy:(double)d;
@end
@interface NSPopUpButton (Parts)
@property BOOL pullsDown;
@property(readonly) NSArray *itemTitles;
@property(readonly) NSMenuItem *selectedItem, *lastItem;
- (NSString *)itemTitleAtIndex:(NSInteger)i;
- (NSMenuItem *)itemAtIndex:(NSInteger)i;
- (NSMenuItem *)itemWithTitle:(NSString *)t;
- (NSInteger)indexOfItemWithTitle:(NSString *)t;
- (NSInteger)indexOfItemWithTag:(NSInteger)t;
- (void)insertItemWithTitle:(NSString *)t atIndex:(NSInteger)i;
- (void)removeItemAtIndex:(NSInteger)i;
- (void)removeItemWithTitle:(NSString *)t;
- (void)removeAllItems;
- (BOOL)selectItemWithTag:(NSInteger)t;
@end
@interface NSSegmentedControl (Parts)
- (void)setLabel:(NSString *)l forSegment:(NSInteger)i;
- (NSString *)labelForSegment:(NSInteger)i;
- (void)setEnabled:(BOOL)f forSegment:(NSInteger)i;
- (BOOL)isEnabledForSegment:(NSInteger)i;
- (void)setSelected:(BOOL)f forSegment:(NSInteger)i;
- (BOOL)isSelectedForSegment:(NSInteger)i;
@end
@interface NSTabViewItem (Parts)
@property(readonly) id identifier;
@end
@interface NSTabView (Parts)
@property(readonly) NSInteger numberOfTabViewItems;
@property(readonly) NSTabViewItem *selectedTabViewItem;
@property(assign) id delegate;
- (NSInteger)indexOfTabViewItem:(NSTabViewItem *)i;
- (NSInteger)indexOfTabViewItemWithIdentifier:(id)i;
- (void)selectTabViewItemWithIdentifier:(id)i;
- (void)selectNextTabViewItem:(id)s;
- (void)insertTabViewItem:(NSTabViewItem *)i atIndex:(NSInteger)n;
- (void)removeTabViewItem:(NSTabViewItem *)i;
- (NSTabViewItem *)tabViewItemAtIndex:(NSInteger)i;
@end
@interface NSStackView (Parts)
@property(readonly) NSArray *arrangedSubviews;
- (void)insertArrangedSubview:(NSView *)v atIndex:(NSInteger)i;
- (void)removeArrangedSubview:(NSView *)v;
@end
@interface NSText (Parts)
- (void)copy:(id)s;
- (void)paste:(id)s;
- (void)cut:(id)s;
- (void)delete:(id)s;
@end
@interface NSResponder (Parts)
- (void)moveLeft:(id)s;
- (void)moveRight:(id)s;
- (void)moveUp:(id)s;
- (void)moveDown:(id)s;
- (void)moveWordRight:(id)s;
- (void)moveWordLeft:(id)s;
- (void)moveWordRightAndModifySelection:(id)s;
- (void)moveRightAndModifySelection:(id)s;
- (void)moveToBeginningOfLine:(id)s;
- (void)moveToEndOfLine:(id)s;
- (void)moveToBeginningOfDocument:(id)s;
- (void)moveToEndOfDocument:(id)s;
- (void)deleteBackward:(id)s;
- (void)deleteForward:(id)s;
- (void)deleteWordBackward:(id)s;
- (void)deleteToEndOfLine:(id)s;
- (void)insertNewline:(id)s;
- (void)insertTab:(id)s;
- (void)selectWord:(id)s;
- (void)selectLine:(id)s;
- (BOOL)tryToPerform:(SEL)a with:(id)o;
@end
@interface NSTextView (Parts)
@property(copy) NSArray *selectedRanges;
@property(readonly) NSUInteger selectionAffinity;
- (NSRange)rangeForUserTextChange;
- (void)scrollRangeToVisible:(NSRange)r;
@end
@interface NSTableColumn (Parts)
@property(getter=isHidden) BOOL hidden;
@property CGFloat maxWidth;
@property(readonly) NSTableView *tableView;
@end
@interface NSTableView (Parts)
@property(readonly) NSInteger numberOfColumns, numberOfSelectedRows;
@property(readonly) NSArray *tableColumns;
@property NSSize intercellSpacing;
@property BOOL allowsEmptySelection;
- (NSRect)rectOfRow:(NSInteger)r;
- (NSRect)rectOfColumn:(NSInteger)c;
- (NSRect)frameOfCellAtColumn:(NSInteger)c row:(NSInteger)r;
- (NSInteger)rowAtPoint:(NSPoint)p;
- (NSInteger)columnAtPoint:(NSPoint)p;
- (NSRange)rowsInRect:(NSRect)r;
- (NSInteger)columnWithIdentifier:(NSString *)n;
- (NSTableColumn *)tableColumnWithIdentifier:(NSString *)n;
- (void)removeTableColumn:(NSTableColumn *)c;
- (void)moveColumn:(NSInteger)a toColumn:(NSInteger)b;
- (void)selectAll:(id)s;
- (void)deselectAll:(id)s;
- (void)deselectRow:(NSInteger)r;
- (BOOL)isRowSelected:(NSInteger)r;
- (void)noteNumberOfRowsChanged;
@end
@interface NSMenuItem (Parts)
@property(readonly, getter=isSeparatorItem) BOOL separatorItem;
@property(readonly) NSMenu *menu;
@property(readonly) BOOL hasSubmenu;
@property(copy) NSString *toolTip;
@property NSInteger indentationLevel;
@end
@interface NSMenu (Parts)
@property(readonly) NSInteger numberOfItems;
@property(readonly) NSMenu *supermenu;
- (void)insertItem:(NSMenuItem *)i atIndex:(NSInteger)n;
- (NSMenuItem *)insertItemWithTitle:(NSString *)t action:(SEL)a keyEquivalent:(NSString *)k atIndex:(NSInteger)n;
- (void)removeItem:(NSMenuItem *)i;
- (void)removeItemAtIndex:(NSInteger)i;
- (NSMenuItem *)itemAtIndex:(NSInteger)i;
- (NSMenuItem *)itemWithTitle:(NSString *)t;
- (NSInteger)indexOfItem:(NSMenuItem *)i;
- (NSInteger)indexOfItemWithTitle:(NSString *)t;
- (NSInteger)indexOfItemWithTag:(NSInteger)t;
- (NSInteger)indexOfItemWithSubmenu:(NSMenu *)m;
- (NSInteger)indexOfItemWithTarget:(id)t andAction:(SEL)a;
- (void)update;
- (void)performActionForItemAtIndex:(NSInteger)i;
- (BOOL)performKeyEquivalent:(NSEvent *)e;
@end
@interface NSEvent (Parts)
+ (NSEvent *)keyEventWithType:(NSUInteger)t location:(NSPoint)p modifierFlags:(NSUInteger)f timestamp:(double)s windowNumber:(NSInteger)n context:(id)c characters:(NSString *)a charactersIgnoringModifiers:(NSString *)b isARepeat:(BOOL)r keyCode:(unsigned short)k;
+ (NSEvent *)mouseEventWithType:(NSUInteger)t location:(NSPoint)p modifierFlags:(NSUInteger)f timestamp:(double)s windowNumber:(NSInteger)n context:(id)c eventNumber:(NSInteger)e clickCount:(NSInteger)k pressure:(float)r;
+ (id)addLocalMonitorForEventsMatchingMask:(unsigned long long)m handler:(NSEvent * (^)(NSEvent *e))b;
+ (void)removeMonitor:(id)m;
@end
@interface NSColor (Parts)
+ (NSColor *)colorWithHue:(CGFloat)h saturation:(CGFloat)s brightness:(CGFloat)b alpha:(CGFloat)a;
@property(readonly) CGFloat hueComponent, saturationComponent, brightnessComponent, whiteComponent;
- (NSColor *)blendedColorWithFraction:(CGFloat)f ofColor:(NSColor *)c;
- (void)getRed:(CGFloat *)r green:(CGFloat *)g blue:(CGFloat *)b alpha:(CGFloat *)a;
- (void)getHue:(CGFloat *)h saturation:(CGFloat *)s brightness:(CGFloat *)b alpha:(CGFloat *)a;
@end
@interface NSBezierPath (Parts)
@property(readonly) NSInteger elementCount;
@property(readonly) NSPoint currentPoint;
@property CGFloat flatness, miterLimit;
- (void)appendBezierPath:(NSBezierPath *)p;
- (void)appendBezierPathWithRect:(NSRect)r;
- (void)appendBezierPathWithOvalInRect:(NSRect)r;
- (void)relativeLineToPoint:(NSPoint)p;
- (void)relativeMoveToPoint:(NSPoint)p;
- (void)removeAllPoints;
- (void)transformUsingAffineTransform:(NSAffineTransform *)t;
- (NSBezierPath *)bezierPathByReversingPath;
@end
@interface NSAffineTransform (Parts)
@property NSAffineTransformStruct transformStruct;
- (void)invert;
- (void)appendTransform:(NSAffineTransform *)t;
- (void)prependTransform:(NSAffineTransform *)t;
- (void)scaleXBy:(CGFloat)x yBy:(CGFloat)y;
- (NSSize)transformSize:(NSSize)s;
@end
@interface NSWindow (Parts)
@property NSUInteger styleMask;
@property NSSize maxSize, contentMaxSize;
@property(readonly) NSArray *childWindows;
@property(readonly) NSWindow *parentWindow, *attachedSheet;
@property(copy) NSString *miniwindowTitle;
@property(readonly) BOOL canBecomeKeyWindow, canBecomeMainWindow;
@property NSInteger level;
@property(readonly) NSInteger windowNumber;
+ (NSRect)frameRectForContentRect:(NSRect)r styleMask:(NSUInteger)m;
+ (NSRect)contentRectForFrameRect:(NSRect)r styleMask:(NSUInteger)m;
- (NSRect)contentRectForFrameRect:(NSRect)r;
- (void)setFrame:(NSRect)r display:(BOOL)d;
- (void)setFrameOrigin:(NSPoint)p;
- (void)setFrameTopLeftPoint:(NSPoint)p;
- (NSRect)convertRectToScreen:(NSRect)r;
- (NSRect)convertRectFromScreen:(NSRect)r;
- (void)sendEvent:(NSEvent *)e;
- (void)selectNextKeyView:(id)s;
- (NSText *)fieldEditor:(BOOL)make forObject:(id)o;
- (void)endEditingFor:(id)o;
@end
@interface NSApplication (Parts)
- (BOOL)sendAction:(SEL)a to:(id)t from:(id)s;
- (id)targetForAction:(SEL)a;
- (void)postEvent:(NSEvent *)e atStart:(BOOL)f;
- (NSEvent *)nextEventMatchingMask:(unsigned long long)m untilDate:(NSDate *)d inMode:(NSString *)n dequeue:(BOOL)f;
@end
@interface NSCursor (Parts)
@property(class, readonly) NSCursor *currentCursor;
- (void)push;
- (void)pop;
@end
@interface NSAlert (Parts)
@property(readonly) NSArray<NSButton *> *buttons;
@end
@interface NSPasteboard (Parts)
@property(readonly) NSArray *types;
@property(readonly) NSInteger changeCount;
+ (NSPasteboard *)pasteboardWithName:(NSString *)n;
- (NSString *)availableTypeFromArray:(NSArray *)a;
@end
@interface NSBox (Parts)
- (void)setContentViewMargins:(NSSize)s;
@end

@interface Ear : NSObject {
  @public
    int heard, asked;
    id from;
    BOOL answer;
    NSRange wish;
    NSTabViewItem *shown;
}
@end
@implementation Ear
- (void)hear:(id)s {
    ++heard;
    from = s;
}
- (void)deaf:(id)s {
    (void)s;
    --heard;
}
- (BOOL)validateMenuItem:(NSMenuItem *)i {
    ++asked;
    (void)i;
    return answer;
}
- (void)note:(NSNotification *)n {
    ++heard;
    from = n.object;
}
- (NSRange)textView:(NSTextView *)v willChangeSelectionFromCharacterRange:(NSRange)a toCharacterRange:(NSRange)b {
    (void)v;
    (void)a;
    return wish.length ? wish : b;
}
- (BOOL)textView:(NSTextView *)v shouldChangeTextInRange:(NSRange)r replacementString:(NSString *)s {
    (void)v;
    (void)r;
    ++asked;
    return ![s isEqualToString:@"no"];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)t {
    (void)t;
    return 5;
}
- (id)tableView:(NSTableView *)t objectValueForTableColumn:(NSTableColumn *)c row:(NSInteger)r {
    (void)t;
    return [NSString stringWithFormat:@"%@%ld", c.identifier, (long)r];
}
- (void)tableViewSelectionDidChange:(NSNotification *)n {
    (void)n;
    ++heard;
}
- (void)tabView:(NSTabView *)t didSelectTabViewItem:(NSTabViewItem *)i {
    (void)t;
    ++heard;
    shown = i;
}
- (BOOL)tabView:(NSTabView *)t shouldSelectTabViewItem:(NSTabViewItem *)i {
    (void)t;
    return ![i.identifier isEqual:@"shut"];
}
@end

@interface Upside : NSView {
  @public
    int moves, hides, lays, windows;
}
@end
@implementation Upside
- (BOOL)isFlipped { return YES; }
- (void)viewDidMoveToSuperview { ++moves; }
- (void)viewDidHide { ++hides; }
- (void)viewDidUnhide { hides += 10; }
- (void)viewDidMoveToWindow { ++windows; }
- (void)layout {
    [super layout];
    ++lays;
}
@end
@interface Firm : NSView {
  @public
    BOOL takes, leaves;
    int keys;
    NSString *said;
}
@end
@implementation Firm
- (BOOL)acceptsFirstResponder { return takes; }
- (BOOL)becomeFirstResponder { return takes; }
- (BOOL)resignFirstResponder { return leaves; }
- (void)keyDown:(NSEvent *)e {
    ++keys;
    said = e.characters;
}
@end

static NSView *plain(double x, double y, double w, double h) { return [[NSView alloc] initWithFrame:NSMakeRect(x, y, w, h)]; }

static void views(void) {
    NSView *top = plain(0, 0, 200, 100), *a = plain(10, 10, 50, 50), *b = plain(30, 30, 50, 50), *c = plain(5, 5, 10, 10);
    [top addSubview:a];
    [top addSubview:b];
    [a addSubview:c];
    check(top.subviews.count == 2 && top.subviews[1] == b && a.superview == top && c.superview == a, "views know those above and below them");
    check([c isDescendantOf:top] && [c isDescendantOf:c] && ![b isDescendantOf:a], "and from whom they descend");
    check([c ancestorSharedWithView:b] == top && [c ancestorSharedWithView:plain(0, 0, 1, 1)] == nil, "two views share an ancestor or none");
    check([top hitTest:NSMakePoint(40, 40)] == b, "the later view is hit first");
    check([top hitTest:NSMakePoint(16, 16)] == c && [top hitTest:NSMakePoint(12, 12)] == a && [top hitTest:NSMakePoint(150, 50)] == top, "the deepest view is hit");
    check([top hitTest:NSMakePoint(201, 50)] == nil, "nothing is hit outside");
    b.hidden = YES;
    check([top hitTest:NSMakePoint(40, 40)] == a && b.hidden && [b isHiddenOrHasHiddenAncestor], "a hidden view is not hit");
    a.hidden = YES;
    check(!c.hidden && [c isHiddenOrHasHiddenAncestor], "a view under a hidden one counts as hidden");
    a.hidden = b.hidden = NO;
    [top addSubview:a positioned:1 relativeTo:nil];
    check(top.subviews[1] == a && top.subviews.count == 2, "a view can be put on top of the others");
    [top addSubview:a positioned:-1 relativeTo:b];
    check(top.subviews[0] == a, "or below one of them");
    NSView *d = plain(0, 0, 5, 5);
    [top replaceSubview:a with:d];
    check(top.subviews[0] == d && a.superview == nil && top.subviews.count == 2, "a view takes the place of another");
    [b addSubview:d];
    check(top.subviews.count == 1 && d.superview == b, "a view has one place only");
    [d removeFromSuperview];
    check(d.superview == nil && b.subviews.count == 0, "and can leave it");
    check([top viewWithTag:7] == nil && top.tag == -1, "a plain view has no tag");
    NSButton *t = [NSButton buttonWithTitle:@"x" target:nil action:NULL];
    t.tag = 7;
    [b addSubview:t];
    check([top viewWithTag:7] == t, "a control is found by its tag");

    NSView *up = [[Upside alloc] initWithFrame:NSMakeRect(20, 10, 100, 50)];
    [top addSubview:up];
    NSPoint p = [up convertPoint:NSMakePoint(5, 5) toView:top];
    check(near(p.x, 25) && near(p.y, 55), "a flipped view counts from its top");
    p = [up convertPoint:NSMakePoint(25, 55) fromView:top];
    check(near(p.x, 5) && near(p.y, 5), "and back");
    check(box([up convertRect:NSMakeRect(0, 0, 10, 20) toView:top], 20, 40, 10, 20), "a box keeps its size on the way");
    [up setBoundsOrigin:NSMakePoint(100, 200)];
    p = [up convertPoint:NSMakePoint(100, 200) toView:top];
    check(near(p.x, 20) && near(p.y, 60), "the bounds can begin elsewhere");
    [up setBoundsOrigin:NSMakePoint(0, 0)];
    [up setBoundsSize:NSMakeSize(200, 100)];
    p = [up convertPoint:NSMakePoint(200, 100) toView:top];
    check(near(p.x, 120) && near(p.y, 10) && near(up.frame.size.width, 100), "and have another scale");

    NSView *k = plain(0, 0, 100, 100);
    [k scaleUnitSquareToSize:NSMakeSize(2, 4)];
    check(box(k.bounds, 0, 0, 50, 25), "a finer measure makes the bounds smaller");

    NSView *room = plain(0, 0, 100, 100), *w = plain(10, 10, 50, 20), *e = plain(60, 60, 20, 20);
    w.autoresizingMask = NSViewWidthSizable;
    e.autoresizingMask = NSViewMinXMargin | NSViewMinYMargin;
    [room addSubview:w];
    [room addSubview:e];
    [room setFrameSize:NSMakeSize(160, 130)];
    check(box(w.frame, 10, 10, 110, 20), "a stretching view takes the new room");
    check(box(e.frame, 120, 90, 20, 20), "another keeps its distance to the far corner");
    w.autoresizingMask = 0;
    [room setFrameSize:NSMakeSize(100, 100)];
    check(box(w.frame, 10, 10, 110, 20), "a stiff view stays");
    check(box([w visibleRect], 0, 0, 90, 20), "only what lies inside the view above is seen");

    Upside *o = [[Upside alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)];
    [room addSubview:o];
    [o removeFromSuperview];
    check(o->moves == 2, "a view is told that it was moved");
    [room addSubview:o];
    room.hidden = YES;
    room.hidden = NO;
    check(o->hides == 11, "and that it cannot be seen for a while");
    Ear *ear = [Ear new];
    [[NSNotificationCenter defaultCenter] addObserver:ear selector:@selector(note:) name:@"NSViewFrameDidChangeNotification" object:o];
    [o setFrameSize:NSMakeSize(20, 20)];
    check(ear->heard == 1 && ear->from == o, "a changed frame is announced");
    [o setPostsFrameChangedNotifications:NO];
    [o setFrameSize:NSMakeSize(30, 20)];
    check(ear->heard == 1, "unless the view keeps quiet");
    [[NSNotificationCenter defaultCenter] removeObserver:ear];
    int lays = o->lays;
    [o setNeedsLayout:YES];
    [o layoutSubtreeIfNeeded];
    check(o->lays == lays + 1, "a view lays out its parts when asked");
    [o layoutSubtreeIfNeeded];
    check(o->lays == lays + 1, "and not again without need");
    check([top enclosingScrollView] == nil, "a view need not lie in a scroll view");
}

static void controls(void) {
    NSTextField *f = [NSTextField textFieldWithString:@"42.5"];
    check(f.intValue == 42 && near(f.doubleValue, 42.5) && near(f.floatValue, 42.5) && f.integerValue == 42, "a text is a number too");
    f.integerValue = 7;
    check(same(f.stringValue, @"7"), "and a number a text");
    f.doubleValue = 1.5;
    check(same(f.stringValue, @"1.5"), "with a fraction");
    f.stringValue = @"word";
    check(f.intValue == 0 && f.editable && f.selectable && f.bezeled, "a word counts as nothing, a field can be edited");
    NSTextField *l = [NSTextField labelWithString:@"Label"];
    check(!l.editable && !l.selectable && !l.drawsBackground && !l.bezeled && same(l.stringValue, @"Label"), "a label cannot");
    check(l.frame.size.width > 20 && l.frame.size.width < 60 && l.frame.size.height > 10, "a label is as wide as its text");
    [f takeStringValueFrom:l];
    check(same(f.stringValue, @"Label"), "a control takes the value of another");
    check(raises(^{ f.stringValue = (NSString *)nil; }), "no value at all is refused");

    Ear *ear = [Ear new];
    NSButton *b = [NSButton buttonWithTitle:@"Go" target:ear action:@selector(hear:)];
    [b performClick:nil];
    check(ear->heard == 1 && ear->from == b, "a click sends the action");
    b.enabled = NO;
    [b performClick:nil];
    check(ear->heard == 1, "not from a button that is off");
    check(![b sendAction:NULL to:ear], "no action, nothing sent");
    NSButton *c = [NSButton checkboxWithTitle:@"Check" target:ear action:@selector(hear:)];
    check(c.state == 0, "a box begins empty");
    [c performClick:nil];
    check(c.state == 1 && ear->heard == 2, "a click ticks it and tells");
    [c performClick:nil];
    check(c.state == 0, "another empties it");
    c.state = -1;
    check(c.state == 1, "without a third state everything else is on");
    c.allowsMixedState = YES;
    c.state = -1;
    check(c.state == -1, "with one it can be in between");
    NSView *room = plain(0, 0, 100, 100);
    NSButton *r[3];
    for (int i = 0; i < 3; ++i) {
        r[i] = [NSButton radioButtonWithTitle:@"r" target:ear action:i < 2 ? @selector(hear:) : @selector(deaf:)];
        [room addSubview:r[i]];
        [r[i] performClick:nil];
    }
    check(!r[0].state && r[1].state && r[2].state, "one of those with the same action is chosen");
    [r[1] performClick:nil];
    check(r[1].state == 1, "a click does not empty a chosen one");

    NSSlider *s = [NSSlider sliderWithValue:5 minValue:0 maxValue:10 target:ear action:@selector(hear:)];
    s.doubleValue = 20;
    check(near(s.doubleValue, 10), "a slider ends at its most");
    s.doubleValue = -3;
    check(near(s.doubleValue, 0), "and at its least");
    s.numberOfTickMarks = 5;
    check(near([s tickMarkValueAtIndex:1], 2.5) && near([s closestTickMarkValueToValue:3.9], 5) && near([s closestTickMarkValueToValue:3.6], 2.5), "marks lie evenly");
    s.maxValue = 4;
    s.doubleValue = 9;
    check(near(s.doubleValue, 4), "new bounds count at once");
    NSStepper *p = [[NSStepper alloc] initWithFrame:NSMakeRect(0, 0, 19, 27)];
    check(near(p.minValue, 0) && near(p.maxValue, 59) && near(p.increment, 1) && p.valueWraps && p.autorepeat, "a stepper goes from 0 to 59 and around");
    p.doubleValue = 70;
    check(near(p.doubleValue, 59), "but is set within its bounds");
    NSProgressIndicator *g = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(0, 0, 100, 20)];
    check(near(g.minValue, 0) && near(g.maxValue, 100) && g.indeterminate, "progress goes to a hundred and begins without a measure");
    g.doubleValue = 40;
    [g incrementBy:15];
    check(near(g.doubleValue, 55), "it can be moved on");
    NSSwitch *w = [[NSSwitch alloc] initWithFrame:NSMakeRect(0, 0, 40, 20)];
    w.target = ear;
    w.action = @selector(hear:);
    ear->heard = 0;
    [w performClick:nil];
    check(w.state == 1 && ear->heard == 1, "a switch is thrown and tells");
}

static void choices(void) {
    NSPopUpButton *p = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 0, 100, 25) pullsDown:NO];
    check(p.numberOfItems == 0 && p.indexOfSelectedItem == -1 && p.titleOfSelectedItem == nil && !p.pullsDown, "an empty list has nothing chosen");
    [p addItemsWithTitles:@[ @"one", @"two", @"three" ]];
    check(p.numberOfItems == 3 && p.indexOfSelectedItem == 0 && same(p.titleOfSelectedItem, @"one"), "the first one is chosen");
    [p selectItemWithTitle:@"three"];
    check(p.indexOfSelectedItem == 2 && p.selectedItem == p.lastItem, "another can be");
    [p addItemWithTitle:@"one"];
    check(p.numberOfItems == 3 && [p indexOfItemWithTitle:@"one"] == 2 && same(p.titleOfSelectedItem, @"three"), "a title comes only once");
    [p insertItemWithTitle:@"zero" atIndex:0];
    check(same([p itemTitleAtIndex:0], @"zero") && same(p.titleOfSelectedItem, @"three") && p.indexOfSelectedItem == 2, "the choice stays when others come");
    [p removeItemWithTitle:@"zero"];
    check([p indexOfItemWithTitle:@"zero"] == -1 && p.indexOfSelectedItem == 1, "and when they go");
    [p itemAtIndex:2].tag = 9;
    check([p selectItemWithTag:9] && p.indexOfSelectedItem == 2 && ![p selectItemWithTag:10] && p.indexOfSelectedItem == 2, "a tag chooses as well");
    [p selectItemAtIndex:-1];
    check(p.indexOfSelectedItem == -1 && p.selectedItem == nil, "nothing can be chosen");
    [p removeAllItems];
    check(p.numberOfItems == 0 && p.itemTitles.count == 0, "all can go");

    Ear *ear = [Ear new];
    NSSegmentedControl *s = [NSSegmentedControl segmentedControlWithLabels:@[ @"a", @"b", @"c" ] trackingMode:0 target:ear action:@selector(hear:)];
    check(s.segmentCount == 3 && s.selectedSegment == -1 && same([s labelForSegment:1], @"b"), "segments have labels");
    s.selectedSegment = 1;
    [s setSelected:YES forSegment:2];
    check(s.selectedSegment == 2 && ![s isSelectedForSegment:1], "one of them is chosen");
    [s setLabel:@"z" forSegment:0];
    [s setEnabled:NO forSegment:0];
    check(same([s labelForSegment:0], @"z") && ![s isEnabledForSegment:0] && [s isEnabledForSegment:1], "each has its own state");
    s.segmentCount = 2;
    check(s.segmentCount == 2 && s.selectedSegment == -1, "a chosen one can disappear");

    NSTabView *t = [[NSTabView alloc] initWithFrame:NSMakeRect(0, 0, 200, 100)];
    t.delegate = ear;
    check(t.selectedTabViewItem == nil && t.numberOfTabViewItems == 0, "no pages, none in front");
    NSTabViewItem *i[3];
    for (int n = 0; n < 3; ++n) {
        i[n] = [[NSTabViewItem alloc] initWithIdentifier:n == 2 ? @"shut" : [NSString stringWithFormat:@"%d", n]];
        i[n].view = plain(0, 0, 10, 10);
        [t addTabViewItem:i[n]];
    }
    check(t.numberOfTabViewItems == 3 && t.selectedTabViewItem == i[0] && i[0].view.superview != nil && i[1].view.superview == nil, "the first page is in front");
    [t selectTabViewItemAtIndex:1];
    check(ear->shown == i[1] && i[1].view.superview != nil && i[0].view.superview == nil, "the next takes its place and is announced");
    [t selectTabViewItemWithIdentifier:@"shut"];
    check(t.selectedTabViewItem == i[1], "a page can be refused");
    check([t indexOfTabViewItemWithIdentifier:@"0"] == 0 && [t indexOfTabViewItem:i[2]] == 2 && [t tabViewItemAtIndex:1] == i[1], "pages are found");
    [t removeTabViewItem:i[1]];
    check(t.numberOfTabViewItems == 2 && t.selectedTabViewItem != i[1], "a page can be taken out");

    NSView *a = plain(0, 0, 10, 10), *b = plain(0, 0, 10, 10);
    NSStackView *k = [NSStackView stackViewWithViews:@[ a, b ]];
    check(k.arrangedSubviews.count == 2 && a.superview == k, "a stack holds its views");
    [k removeArrangedSubview:a];
    check(k.arrangedSubviews.count == 1 && a.superview == k, "one that is no longer arranged is still there");
    [k insertArrangedSubview:a atIndex:0];
    check(k.arrangedSubviews[0] == a, "and can come back");
    check(k.orientation == 0 && k.alignment == 10 && near(k.spacing, 8), "it lies, and its views stand in the middle");
    k.orientation = 1;
    check(k.alignment == 9, "also when it stands");
    k.frame = NSMakeRect(0, 0, 100, 100);
    k.spacing = 5;
    [k layoutSubtreeIfNeeded];
    check(near(a.frame.origin.y - b.frame.origin.y, 15) || near(b.frame.origin.y - a.frame.origin.y, 15), "with the room between them that was asked for");
    NSBox *x = [[NSBox alloc] initWithFrame:NSMakeRect(0, 0, 100, 80)];
    x.title = @"Box";
    [x.contentView addSubview:b];
    check(b.superview == x.contentView && same(x.title, @"Box") && x.contentView.frame.size.width < 100, "a box has room for views inside");
}

static void tables(void) {
    Ear *ear = [Ear new];
    NSTableView *t = [[NSTableView alloc] initWithFrame:NSMakeRect(0, 0, 300, 200)];
    NSTableColumn *c[3];
    for (int i = 0; i < 3; ++i) {
        c[i] = [[NSTableColumn alloc] initWithIdentifier:i == 0 ? @"a" : i == 1 ? @"b" : @"c"];
        c[i].width = 50 + 10 * i;
        [t addTableColumn:c[i]];
    }
    t.rowHeight = 20;
    t.intercellSpacing = NSMakeSize(4, 2);
    t.dataSource = (id)ear;
    t.delegate = (id)ear;
    [t reloadData];
    check(t.numberOfRows == 5 && t.numberOfColumns == 3 && c[0].tableView == t, "a table asks how many rows there are");
    check(near([t rectOfRow:2].origin.y, 44) && near([t rectOfRow:2].size.height, 22), "a row is as high as it was told, and the gap");
    check(near([t rectOfColumn:1].origin.x, 54) && near([t rectOfColumn:1].size.width, 64), "columns lie side by side");
    check([t rowAtPoint:NSMakePoint(5, 45)] == 2 && [t rowAtPoint:NSMakePoint(5, 111)] == -1 && [t columnAtPoint:NSMakePoint(60, 5)] == 1, "a place leads to a row and a column");
    NSRange r = [t rowsInRect:NSMakeRect(0, 30, 10, 30)];
    check(r.location == 1 && r.length == 2, "a box touches some rows");
    c[1].hidden = YES;
    check(near([t rectOfColumn:2].origin.x, 54) && near([t rectOfColumn:1].size.width, 0) && [t columnAtPoint:NSMakePoint(60, 5)] == 2, "a hidden column takes no room");
    c[1].hidden = NO;
    check([t columnWithIdentifier:@"c"] == 2 && [t columnWithIdentifier:@"z"] == -1 && [t tableColumnWithIdentifier:@"b"] == c[1], "a column is found by its name");
    [t moveColumn:2 toColumn:0];
    check(t.tableColumns[0] == c[2] && t.tableColumns[2] == c[1], "columns change places");
    [t removeTableColumn:c[2]];
    check(t.numberOfColumns == 2 && c[2].tableView == nil, "one leaves");
    c[0].minWidth = 40;
    c[0].width = 10;
    check(near(c[0].width, 40), "a column has its least width");
    check(t.selectedRow == -1 && t.numberOfSelectedRows == 0, "no row is chosen at first");
    [t selectRowIndexes:[NSIndexSet indexSetWithIndex:3] byExtendingSelection:NO];
    check(t.selectedRow == 3 && ear->heard == 1 && [t isRowSelected:3], "a chosen row is announced");
    [t selectRowIndexes:[NSIndexSet indexSetWithIndex:3] byExtendingSelection:NO];
    check(ear->heard == 1, "but not twice");
    t.allowsMultipleSelection = YES;
    [t selectRowIndexes:[NSIndexSet indexSetWithIndex:1] byExtendingSelection:YES];
    check(t.numberOfSelectedRows == 2 && [t isRowSelected:3], "another one is added");
    [t selectAll:nil];
    check(t.numberOfSelectedRows == 5, "then all can be");
    [t deselectRow:2];
    check(t.numberOfSelectedRows == 4 && ![t isRowSelected:2], "one less");
    [t deselectAll:nil];
    check(t.numberOfSelectedRows == 0, "or none");
}

static void menus(void) {
    Ear *ear = [Ear new];
    NSMenu *m = [[NSMenu alloc] initWithTitle:@"M"];
    NSMenuItem *a = [m addItemWithTitle:@"A" action:@selector(hear:) keyEquivalent:@"a"], *b = [m addItemWithTitle:@"B" action:NULL keyEquivalent:@""];
    a.target = ear;
    a.tag = 5;
    [m insertItem:[NSMenuItem separatorItem] atIndex:1];
    check(m.numberOfItems == 3 && [m itemAtIndex:1].separatorItem && [m indexOfItem:b] == 2 && a.menu == m, "a menu keeps its order");
    check([m itemWithTag:5] == a && [m itemWithTitle:@"B"] == b && [m indexOfItemWithTitle:@"C"] == -1 && [m indexOfItemWithTag:5] == 0 && [m indexOfItemWithTarget:ear andAction:@selector(hear:)] == 0, "and finds its items");
    check(raises(^{ [[[NSMenu alloc] initWithTitle:@""] addItem:a]; }), "an item is in one menu only");
    check(raises(^{ [m itemAtIndex:3]; }), "there is no item behind the last");
    NSMenu *s = [[NSMenu alloc] initWithTitle:@"S"];
    b.submenu = s;
    check(s.supermenu == m && b.hasSubmenu && [m indexOfItemWithSubmenu:s] == 2, "a menu hangs on an item");
    check(a.keyEquivalentModifierMask == NSEventModifierFlagCommand && a.enabled && a.state == 0, "a key goes with the command key");
    ear->answer = NO;
    [m update];
    check(!a.enabled && ear->asked == 1, "the target says whether an item is on");
    ear->answer = YES;
    [m update];
    check(a.enabled, "and says so again");
    NSMenuItem *n = [m addItemWithTitle:@"N" action:NSSelectorFromString(@"nobody:") keyEquivalent:@""];
    n.target = ear;
    [m update];
    check(!n.enabled, "an item that nobody answers is off");
    m.autoenablesItems = NO;
    n.enabled = YES;
    [m update];
    check(n.enabled, "unless the program decides");
    [m performActionForItemAtIndex:0];
    check(ear->heard == 1 && ear->from == a, "an item can be chosen by the program");
    NSEvent *e = [NSEvent keyEventWithType:10 location:NSMakePoint(0, 0) modifierFlags:NSEventModifierFlagCommand timestamp:0 windowNumber:0 context:nil characters:@"a" charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
    check(e && [m performKeyEquivalent:e] && ear->heard == 2, "or by its key");
    e = [NSEvent keyEventWithType:10 location:NSMakePoint(0, 0) modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@"a" charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
    check(![m performKeyEquivalent:e] && ear->heard == 2, "but not without the command key");
    [m removeItem:a];
    check(m.numberOfItems == 3 && a.menu == nil, "an item can leave");
    [m removeAllItems];
    check(m.numberOfItems == 0 && b.menu == nil, "and all of them");
}

static void texts(void) {
    Ear *ear = [Ear new];
    NSTextView *v = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 300, 200)];
    v.delegate = ear;
    v.string = @"one two\nthree four";
    check(same(v.string, @"one two\nthree four") && v.textStorage.length == 18, "a text view holds a text");
    v.selectedRange = NSMakeRange(0, 0);
    [v moveRight:nil];
    [v moveRight:nil];
    check(v.selectedRange.location == 2, "the mark moves a sign");
    [v moveWordRight:nil];
    check(v.selectedRange.location == 3, "to the end of the word");
    [v moveWordRightAndModifySelection:nil];
    check(v.selectedRange.location == 3 && v.selectedRange.length == 4, "over the next one");
    [v moveLeft:nil];
    check(v.selectedRange.location == 3 && !v.selectedRange.length, "the mark goes to the near end of a choice");
    [v moveToEndOfLine:nil];
    check(v.selectedRange.location == 7, "to the end of the line");
    [v moveDown:nil];
    check(v.selectedRange.location > 8 && v.selectedRange.location < 18, "down");
    [v moveToBeginningOfLine:nil];
    check(v.selectedRange.location == 8, "to its beginning");
    [v selectWord:nil];
    check(v.selectedRange.location == 8 && v.selectedRange.length == 5, "a word is chosen");
    [v deleteBackward:nil];
    check(same(v.string, @"one two\n four"), "and deleted");
    [v moveToEndOfDocument:nil];
    [v deleteWordBackward:nil];
    check(same(v.string, @"one two\n "), "the word before goes");
    [v moveToBeginningOfDocument:nil];
    [v deleteForward:nil];
    [v deleteToEndOfLine:nil];
    check(same(v.string, @"\n "), "the rest of the line goes");
    v.string = @"abcdef";
    [v insertText:@"XY" replacementRange:NSMakeRange(1, 2)];
    check(same(v.string, @"aXYdef") && v.selectedRange.location == 3, "text takes the place of other text");
    ear->asked = 0;
    [v insertText:@"no" replacementRange:NSMakeRange(0, 1)];
    check(same(v.string, @"aXYdef") && ear->asked == 1, "the delegate can refuse");
    [v replaceCharactersInRange:NSMakeRange(0, 6) withString:@"no"];
    check(same(v.string, @"no") && ear->asked == 1, "but is not asked by the program's own change");
    v.string = @"abcdef";
    ear->wish = NSMakeRange(2, 2);
    v.selectedRange = NSMakeRange(0, 1);
    check(v.selectedRange.location == 2 && v.selectedRange.length == 2, "the delegate can choose something else");
    ear->wish = NSMakeRange(0, 0);
    [v selectAll:nil];
    check(v.selectedRange.length == 6, "all can be chosen");
    check(raises(^{ v.selectedRange = NSMakeRange(9, 1); }), "but nothing behind the end");
    v.editable = NO;
    [v insertText:@"q" replacementRange:NSMakeRange(0, 0)];
    check([v rangeForUserTextChange].location == NSNotFound && same(v.string, @"abcdef"), "a text can be shut");

    NSMutableAttributedString *s = [[NSMutableAttributedString alloc] initWithString:@"plain" attributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:12] }];
    NSSize small = [@"plain" sizeWithAttributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:12] }], big = [@"plain" sizeWithAttributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:24] }];
    check(near(small.width * 2, big.width) || (big.width > small.width * 1.8 && big.width < small.width * 2.2), "twice the size, twice as wide");
    NSSize two = [@"plain\nplain" sizeWithAttributes:@{ NSFontAttributeName : [NSFont systemFontOfSize:12] }];
    check(near(two.width, small.width) && two.height > small.height * 1.8, "two lines are higher, not wider");
    check(s.length == 5 && near([[s attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] pointSize], 12), "a letter knows its font");
}

static void colours(void) {
    NSColor *c = [NSColor colorWithSRGBRed:0.2 green:0.4 blue:0.6 alpha:0.5];
    CGFloat r, g, b, a;
    [c getRed:&r green:&g blue:&b alpha:&a];
    check(near(r, 0.2) && near(g, 0.4) && near(b, 0.6) && near(a, 0.5), "a colour has four parts");
    check(near(c.hueComponent, 210.0 / 360) && near(c.saturationComponent, 2.0 / 3) && near(c.brightnessComponent, 0.6), "or three others");
    NSColor *h = [NSColor colorWithHue:1.0 / 3 saturation:1 brightness:1 alpha:1];
    check(near(h.redComponent, 0) && near(h.greenComponent, 1) && near(h.blueComponent, 0), "a third of the circle is green");
    h = [NSColor colorWithHue:5.0 / 6 saturation:1 brightness:0.5 alpha:1];
    check(near(h.redComponent, 0.5) && near(h.greenComponent, 0) && near(h.blueComponent, 0.5), "five sixths are purple");
    [h getHue:&r saturation:&g brightness:&b alpha:&a];
    check(near(r, 5.0 / 6) && near(g, 1) && near(b, 0.5) && near(a, 1), "and it is told back");
    check(near([c colorWithAlphaComponent:1].alphaComponent, 1) && near(c.alphaComponent, 0.5), "a colour never changes, it gives another");
    h = [[NSColor redColor] blendedColorWithFraction:0.25 ofColor:[NSColor blueColor]];
    check(near(h.redComponent, 0.75) && near(h.blueComponent, 0.25), "two colours are mixed");
    check([[NSColor colorWithSRGBRed:0.2 green:0.4 blue:0.6 alpha:0.5] isEqual:c] && ![c isEqual:[NSColor redColor]], "equal ones are equal");
}

static void shapes(void) {
    NSBezierPath *p = [NSBezierPath bezierPath];
    check(p.isEmpty && p.elementCount == 0, "a path begins empty");
    check(raises(^{ [p lineToPoint:NSMakePoint(1, 1)]; }), "a line needs a beginning");
    [p moveToPoint:NSMakePoint(1, 2)];
    [p relativeLineToPoint:NSMakePoint(3, 4)];
    check(near(p.currentPoint.x, 4) && near(p.currentPoint.y, 6) && p.elementCount == 2, "a step from the last point");
    check(box(p.bounds, 1, 2, 3, 4), "the bounds hold all points");
    [p removeAllPoints];
    check(p.isEmpty, "all points can go");
    NSBezierPath *q = [NSBezierPath bezierPathWithRect:NSMakeRect(0, 0, 10, 10)];
    [q appendBezierPathWithRect:NSMakeRect(3, 3, 4, 4)];
    check([q containsPoint:NSMakePoint(5, 5)] && ![q containsPoint:NSMakePoint(11, 5)], "a box in a box is full");
    q.windingRule = 1;
    check(![q containsPoint:NSMakePoint(5, 5)] && [q containsPoint:NSMakePoint(1, 5)], "or has a hole");
    q = [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(0, 0, 10, 10)];
    check([q containsPoint:NSMakePoint(5, 5)] && ![q containsPoint:NSMakePoint(0.5, 0.5)], "a circle has no corners");
    NSAffineTransform *t = [NSAffineTransform transform];
    [t translateXBy:10 yBy:0];
    [t scaleBy:2];
    NSPoint a = [t transformPoint:NSMakePoint(1, 1)];
    check(near(a.x, 12) && near(a.y, 2), "what comes later works first");
    [q transformUsingAffineTransform:t];
    check(box(q.bounds, 10, 0, 20, 20), "a path is moved and grown");
    [t invert];
    a = [t transformPoint:NSMakePoint(12, 2)];
    check(near(a.x, 1) && near(a.y, 1), "and all of it backwards");
    t = [NSAffineTransform transform];
    [t rotateByDegrees:90];
    a = [t transformPoint:NSMakePoint(1, 0)];
    check(near(a.x, 0) && near(a.y, 1), "a quarter turn goes to the left");
    NSAffineTransform *u = [NSAffineTransform transform];
    [u translateXBy:5 yBy:0];
    [t appendTransform:u];
    a = [t transformPoint:NSMakePoint(1, 0)];
    check(near(a.x, 5) && near(a.y, 1), "one after the other");
    NSSize z = [t transformSize:NSMakeSize(1, 0)];
    check(near(z.width, 0) && near(z.height, 1), "a size is not moved");
}

static void windows(void) {
    NSRect in = NSMakeRect(100, 100, 300, 200);
    NSRect out = [NSWindow frameRectForContentRect:in styleMask:NSWindowStyleMaskTitled];
    check(near(out.size.width, 300) && out.size.height > 215 && near(out.origin.y, 100), "a title takes some room");
    in = [NSWindow contentRectForFrameRect:out styleMask:NSWindowStyleMaskTitled];
    check(box(in, 100, 100, 300, 200) && box([NSWindow frameRectForContentRect:in styleMask:0], 100, 100, 300, 200), "and gives it back");
    NSWindow *w = [[NSWindow alloc] initWithContentRect:in styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskResizable backing:2 defer:NO];
    w.releasedWhenClosed = NO;
    check(!w.isVisible && !w.isKeyWindow && box(w.contentView.frame, 0, 0, 300, 200) && w.canBecomeKeyWindow, "a window begins unseen");
    Upside *seen = [[Upside alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)];
    [w.contentView addSubview:seen];
    check(seen->windows == 1 && seen.window == w, "a view is told of its window");
    [seen removeFromSuperview];
    check(seen->windows == 2 && seen.window == nil, "and that it left");
    [w setContentSize:NSMakeSize(400, 250)];
    check(box(w.contentView.frame, 0, 0, 400, 250) && near(w.frame.size.height - 250, out.size.height - 200), "its inside can be sized");
    [w setFrameTopLeftPoint:NSMakePoint(50, 500)];
    check(near(w.frame.origin.x, 50) && near(w.frame.origin.y + w.frame.size.height, 500), "its upper corner placed");
    NSRect s = [w convertRectToScreen:NSMakeRect(1, 2, 3, 4)];
    check(near(s.origin.x, 51) && near(s.origin.y, w.frame.origin.y + 2) && near([w convertRectFromScreen:s].origin.x, 1), "a place in it is a place on the screen");
    Firm *a = [[Firm alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)], *b = [[Firm alloc] initWithFrame:NSMakeRect(20, 0, 10, 10)];
    a->takes = a->leaves = b->leaves = YES;
    [w.contentView addSubview:a];
    [w.contentView addSubview:b];
    check(w.firstResponder == w, "at first the window hears the keys itself");
    check([w makeFirstResponder:a] && w.firstResponder == a, "a view that wants them gets them");
    check([a tryToPerform:@selector(keyDown:) with:nil] && ![b tryToPerform:@selector(terminate:) with:nil], "a view does what it can");
    a->keys = 0;
    [w makeFirstResponder:b];
    check(w.firstResponder == w, "one that refuses leaves them to the window");
    [w makeFirstResponder:a];
    a->leaves = NO;
    b->takes = YES;
    check(![w makeFirstResponder:b] && w.firstResponder == a, "one that holds on keeps them");
    a->leaves = YES;
    a.nextKeyView = b;
    b.nextKeyView = a;
    [w selectNextKeyView:nil];
    check(w.firstResponder == b && a.nextValidKeyView == b, "they go around in a ring");
    [w sendEvent:[NSEvent keyEventWithType:10 location:NSMakePoint(0, 0) modifierFlags:0 timestamp:0 windowNumber:w.windowNumber context:nil characters:@"k" charactersIgnoringModifiers:@"k" isARepeat:NO keyCode:40]];
    check(b->keys == 1 && same(b->said, @"k"), "a key reaches the view");
    [b removeFromSuperview];
    check(w.firstResponder == w, "a view that leaves gives them back");
    NSResponder *last = a;
    while (last.nextResponder) last = last.nextResponder;
    check(a.nextResponder == w.contentView && last == w, "what a view does not want goes up to the window");
    NSView *own = plain(0, 0, 1, 1);
    w.contentView = own;
    check(own.window == w && near(own.frame.size.width, 400) && near(own.frame.size.height, 250) && a.window == nil, "a new inside fills the window");
    NSTextField *f = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 100, 22)];
    f.stringValue = @"abc";
    [own addSubview:f];
    [w makeFirstResponder:f];
    NSTextView *e = (NSTextView *)w.firstResponder;
    check([e isKindOfClass:[NSTextView class]] && [w fieldEditor:NO forObject:f] == e && same(e.string, @"abc") && e.selectedRange.length == 3, "a field is edited in the window's own text view");
    [e insertText:@"new" replacementRange:e.selectedRange];
    check(same(f.stringValue, @"new"), "the field says what is being typed");
    [w makeFirstResponder:nil];
    check(same(f.stringValue, @"new") && w.firstResponder == w && e.window == nil, "and keeps it");
    NSTextField *g = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 30, 100, 22)];
    [own addSubview:g];
    f.nextKeyView = g;
    [w makeFirstResponder:f];
    [(NSTextView *)w.firstResponder insertTab:nil];
    check([w fieldEditor:NO forObject:g] == w.firstResponder && ((NSTextView *)w.firstResponder).delegate == (id)g, "the Tab key goes on to the next field");
    g.hidden = YES;
    check(w.firstResponder == w, "a field that hides cannot be typed in");
    NSPanel *p = [[NSPanel alloc] initWithContentRect:in styleMask:1 backing:2 defer:YES];
    check(!p.releasedWhenClosed && [[NSWindow alloc] initWithContentRect:in styleMask:1 backing:2 defer:YES].releasedWhenClosed, "a panel outlives its closing");
    f.formatter = [NSNumberFormatter new];
    f.objectValue = @12;
    check(same(f.stringValue, @"12") && [f.objectValue isEqual:@12], "a formatter shows a value");
}

static void rest(void) {
    Ear *ear = [Ear new];
    check([NSApp sendAction:@selector(hear:) to:ear from:NSApp] && ear->heard == 1 && ear->from == NSApp, "the program sends an action");
    check(![NSApp sendAction:NSSelectorFromString(@"nobody:") to:nil from:nil] && [NSApp targetForAction:NSSelectorFromString(@"nobody:")] == nil, "or finds nobody for it");
    check([NSApp targetForAction:@selector(terminate:)] == NSApp && NSApp.keyWindow == nil, "it answers some itself");
    NSEvent *e = [NSEvent keyEventWithType:10 location:NSMakePoint(0, 0) modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@"a" charactersIgnoringModifiers:@"a" isARepeat:NO keyCode:0];
    [NSApp postEvent:e atStart:NO];
    check([NSApp nextEventMatchingMask:1 << 1 untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == nil, "only events of the wanted kind are given out");
    check([NSApp nextEventMatchingMask:1 << 10 untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:NO] == e && [NSApp nextEventMatchingMask:~0ull untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == e, "one can look before one takes");
    check([NSApp nextEventMatchingMask:~0ull untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == nil, "and then it is gone");
    __block int seen = 0;
    id eye = [NSEvent addLocalMonitorForEventsMatchingMask:1 << 10 handler:^NSEvent *(NSEvent *x) {
        ++seen;
        return [x.characters isEqualToString:@"q"] ? nil : x;
    }];
    [NSApp postEvent:e atStart:NO];
    check([NSApp nextEventMatchingMask:~0ull untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == e && seen == 1, "the program watches its events");
    [NSApp postEvent:[NSEvent keyEventWithType:10 location:NSMakePoint(0, 0) modifierFlags:0 timestamp:0 windowNumber:0 context:nil characters:@"q" charactersIgnoringModifiers:@"q" isARepeat:NO keyCode:12] atStart:NO];
    check([NSApp nextEventMatchingMask:~0ull untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == nil && seen == 2, "and can keep one");
    [NSEvent removeMonitor:eye];
    [NSApp postEvent:e atStart:NO];
    check([NSApp nextEventMatchingMask:~0ull untilDate:nil inMode:@"kCFRunLoopDefaultMode" dequeue:YES] == e && seen == 2, "until it looks away");
    [[NSCursor crosshairCursor] push];
    check(NSCursor.currentCursor == [NSCursor crosshairCursor], "a pointer is laid on top");
    [[NSCursor crosshairCursor] pop];
    check(NSCursor.currentCursor == [NSCursor arrowCursor], "and taken away");
    NSAlert *a = [NSAlert new];
    a.messageText = @"m";
    NSButton *yes = [a addButtonWithTitle:@"Yes"], *no = [a addButtonWithTitle:@"Cancel"];
    check(a.buttons.count == 2 && a.buttons[0] == yes && same(yes.keyEquivalent, @"\r") && same(no.keyEquivalent, @"\e"), "the first answer is Enter, Cancel is Escape");
    check(yes.tag == 1000 && no.tag == 1001, "answers are counted from a thousand");
    NSPasteboard *p = [NSPasteboard pasteboardWithName:@"parts"];
    NSInteger n = [p clearContents];
    check([p setString:@"kept" forType:NSPasteboardTypeString] && same([p stringForType:NSPasteboardTypeString], @"kept") && [p.types containsObject:NSPasteboardTypeString], "a board keeps a text");
    check([p clearContents] > n && [p stringForType:NSPasteboardTypeString] == nil && [p availableTypeFromArray:@[ NSPasteboardTypeString ]] == nil, "until it is cleared");
    NSImage *i = [[NSImage alloc] initWithSize:NSMakeSize(8, 6)];
    check([i setName:@"own"] && [NSImage imageNamed:@"own"] == i && [NSImage imageNamed:@"nobody's"] == nil, "a picture can have a name");
    check(near(i.size.width, 8) && [[NSImage alloc] initWithData:[@"no picture" dataUsingEncoding:NSUTF8StringEncoding]] == nil, "a picture has a size, other things are none");
    check([[NSFont systemFontOfSize:14] isEqual:[NSFont systemFontOfSize:14]] && ![[NSFont systemFontOfSize:14] isEqual:[NSFont boldSystemFontOfSize:14]], "fonts are compared");
}

int main(void) {
    @autoreleasepool {
        (void)[NSApplication sharedApplication];
        views();
        controls();
        choices();
        tables();
        menus();
        texts();
        colours();
        shapes();
        windows();
        rest();
        printf("parts: %d checks, %d failed\n", checks, failed);
    }
    return failed != 0;
}
