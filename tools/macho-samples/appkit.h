#pragma once
#include "cocoa.h"

@class NSWindow, NSView, NSMenu, NSMenuItem, NSColor, NSFont, NSImage, NSEvent, NSTextView, NSTextField, NSButton, NSTableView, NSTableColumn, NSTextStorage, NSCursor, NSTrackingArea, NSScreen, NSPasteboard;

@interface NSColor : NSObject
@property(class, readonly) NSColor *blackColor, *whiteColor, *redColor, *greenColor, *blueColor, *grayColor, *orangeColor, *clearColor, *labelColor, *secondaryLabelColor, *textColor, *windowBackgroundColor, *controlBackgroundColor, *controlAccentColor;
+ (NSColor *)colorWithSRGBRed:(CGFloat)r green:(CGFloat)g blue:(CGFloat)b alpha:(CGFloat)a;
+ (NSColor *)colorWithCalibratedWhite:(CGFloat)w alpha:(CGFloat)a;
- (NSColor *)colorWithAlphaComponent:(CGFloat)a;
@property(readonly) CGFloat redComponent, greenComponent, blueComponent, alphaComponent;
@property(readonly) struct CGColor *CGColor;
- (void)set;
- (void)setFill;
- (void)setStroke;
@end
@interface NSFont : NSObject
@property(readonly) CGFloat pointSize, ascender, descender;
@property(readonly) NSString *fontName;
+ (NSFont *)systemFontOfSize:(CGFloat)s;
+ (NSFont *)boldSystemFontOfSize:(CGFloat)s;
+ (NSFont *)userFixedPitchFontOfSize:(CGFloat)s;
+ (NSFont *)fontWithName:(NSString *)n size:(CGFloat)s;
@end
@interface NSParagraphStyle : NSObject
@end
@interface NSMutableParagraphStyle : NSParagraphStyle
@property NSInteger alignment;
@property NSUInteger lineBreakMode;
@property CGFloat lineSpacing;
@end
enum { NSTextAlignmentLeft = 0, NSTextAlignmentRight = 1, NSTextAlignmentCenter = 2 };
extern NSString *const NSFontAttributeName, *const NSForegroundColorAttributeName, *const NSBackgroundColorAttributeName, *const NSParagraphStyleAttributeName, *const NSUnderlineStyleAttributeName;
@interface NSString (Drawing)
- (void)drawAtPoint:(NSPoint)p withAttributes:(NSDictionary *)d;
- (void)drawInRect:(NSRect)r withAttributes:(NSDictionary *)d;
- (NSSize)sizeWithAttributes:(NSDictionary *)d;
@end

typedef struct { CGFloat m11, m12, m21, m22, tX, tY; } NSAffineTransformStruct;
@interface NSAffineTransform : NSObject
+ (NSAffineTransform *)transform;
- (void)translateXBy:(CGFloat)x yBy:(CGFloat)y;
- (void)rotateByDegrees:(CGFloat)d;
- (void)scaleBy:(CGFloat)k;
- (void)concat;
- (NSPoint)transformPoint:(NSPoint)p;
@end
@interface NSBezierPath : NSObject
@property CGFloat lineWidth;
@property NSUInteger lineCapStyle, lineJoinStyle, windingRule;
@property(readonly) NSRect bounds;
@property(readonly) BOOL isEmpty;
+ (instancetype)bezierPath;
+ (instancetype)bezierPathWithRect:(NSRect)r;
+ (instancetype)bezierPathWithOvalInRect:(NSRect)r;
+ (instancetype)bezierPathWithRoundedRect:(NSRect)r xRadius:(CGFloat)x yRadius:(CGFloat)y;
+ (void)fillRect:(NSRect)r;
+ (void)strokeLineFromPoint:(NSPoint)a toPoint:(NSPoint)b;
- (void)moveToPoint:(NSPoint)p;
- (void)lineToPoint:(NSPoint)p;
- (void)curveToPoint:(NSPoint)p controlPoint1:(NSPoint)a controlPoint2:(NSPoint)b;
- (void)appendBezierPathWithArcWithCenter:(NSPoint)c radius:(CGFloat)r startAngle:(CGFloat)a endAngle:(CGFloat)b;
- (void)closePath;
- (void)fill;
- (void)stroke;
- (void)addClip;
- (BOOL)containsPoint:(NSPoint)p;
- (void)setLineDash:(const CGFloat *)d count:(NSInteger)n phase:(CGFloat)f;
@end
@interface NSGradient : NSObject
- (instancetype)initWithStartingColor:(NSColor *)a endingColor:(NSColor *)b;
- (void)drawInRect:(NSRect)r angle:(CGFloat)a;
- (void)drawInBezierPath:(NSBezierPath *)p angle:(CGFloat)a;
@end
typedef struct CGContext *CGContextRef;
typedef struct CGImage *CGImageRef;
typedef struct CGColor *CGColorRef;
typedef struct CGColorSpace *CGColorSpaceRef;
typedef struct CGPath *CGMutablePathRef;
typedef struct CGGradient *CGGradientRef;
typedef struct { CGFloat a, b, c, d, tx, ty; } CGAffineTransform;
@interface NSGraphicsContext : NSObject
@property(class, strong) NSGraphicsContext *currentContext;
@property(readonly) CGContextRef CGContext;
@property(readonly) BOOL isFlipped;
+ (void)saveGraphicsState;
+ (void)restoreGraphicsState;
+ (NSGraphicsContext *)graphicsContextWithCGContext:(CGContextRef)c flipped:(BOOL)f;
@end
@interface NSImage : NSObject
@property NSSize size;
@property(readonly) BOOL isValid;
- (instancetype)initWithSize:(NSSize)s;
- (instancetype)initWithData:(NSData *)d;
- (instancetype)initWithContentsOfFile:(NSString *)p;
+ (NSImage *)imageWithSize:(NSSize)s flipped:(BOOL)f drawingHandler:(BOOL (^)(NSRect r))b;
- (void)lockFocus;
- (void)unlockFocus;
- (void)drawInRect:(NSRect)r;
- (void)drawInRect:(NSRect)r fromRect:(NSRect)f operation:(NSUInteger)o fraction:(CGFloat)a;
@end

CGColorSpaceRef CGColorSpaceCreateDeviceRGB(void);
void CGColorSpaceRelease(CGColorSpaceRef s);
CGContextRef CGBitmapContextCreate(void *at, size_t w, size_t h, size_t bits, size_t row, CGColorSpaceRef s, unsigned how);
void *CGBitmapContextGetData(CGContextRef c);
CGImageRef CGBitmapContextCreateImage(CGContextRef c);
void CGImageRelease(CGImageRef i);
size_t CGImageGetWidth(CGImageRef i);
void CGContextRelease(CGContextRef c);
void CGContextSaveGState(CGContextRef c);
void CGContextRestoreGState(CGContextRef c);
void CGContextSetRGBFillColor(CGContextRef c, CGFloat r, CGFloat g, CGFloat b, CGFloat a);
void CGContextSetRGBStrokeColor(CGContextRef c, CGFloat r, CGFloat g, CGFloat b, CGFloat a);
void CGContextSetLineWidth(CGContextRef c, CGFloat w);
void CGContextFillRect(CGContextRef c, CGRect r);
void CGContextStrokeRect(CGContextRef c, CGRect r);
void CGContextFillEllipseInRect(CGContextRef c, CGRect r);
void CGContextClearRect(CGContextRef c, CGRect r);
void CGContextBeginPath(CGContextRef c);
void CGContextMoveToPoint(CGContextRef c, CGFloat x, CGFloat y);
void CGContextAddLineToPoint(CGContextRef c, CGFloat x, CGFloat y);
void CGContextAddArc(CGContextRef c, CGFloat x, CGFloat y, CGFloat r, CGFloat a, CGFloat b, int clockwise);
void CGContextClosePath(CGContextRef c);
void CGContextFillPath(CGContextRef c);
void CGContextStrokePath(CGContextRef c);
void CGContextClipToRect(CGContextRef c, CGRect r);
void CGContextTranslateCTM(CGContextRef c, CGFloat x, CGFloat y);
void CGContextScaleCTM(CGContextRef c, CGFloat x, CGFloat y);
void CGContextRotateCTM(CGContextRef c, CGFloat a);
void CGContextSetAlpha(CGContextRef c, CGFloat a);
void CGContextDrawImage(CGContextRef c, CGRect r, CGImageRef i);
CGAffineTransform CGContextGetCTM(CGContextRef c);
void NSRectFill(NSRect r);
void NSFrameRect(NSRect r);
void NSBeep(void);

typedef NSUInteger NSEventModifierFlags;
enum { NSEventModifierFlagShift = 1 << 17, NSEventModifierFlagControl = 1 << 18, NSEventModifierFlagOption = 1 << 19, NSEventModifierFlagCommand = 1 << 20 };
@interface NSEvent : NSObject
@property(readonly) NSUInteger type;
@property(readonly) NSEventModifierFlags modifierFlags;
@property(readonly) NSPoint locationInWindow;
@property(readonly) NSString *characters, *charactersIgnoringModifiers;
@property(readonly) unsigned short keyCode;
@property(readonly) NSInteger clickCount, buttonNumber;
@property(readonly) CGFloat scrollingDeltaX, scrollingDeltaY, deltaY;
@property(readonly) BOOL isARepeat;
@property(readonly) NSWindow *window;
@end
@interface NSResponder : NSObject
@property(readonly) BOOL acceptsFirstResponder;
@property(assign) NSResponder *nextResponder;
@property(readonly) NSUndoManager *undoManager;
- (BOOL)becomeFirstResponder;
- (BOOL)resignFirstResponder;
- (void)mouseDown:(NSEvent *)e;
- (void)mouseDragged:(NSEvent *)e;
- (void)mouseUp:(NSEvent *)e;
- (void)mouseMoved:(NSEvent *)e;
- (void)mouseEntered:(NSEvent *)e;
- (void)mouseExited:(NSEvent *)e;
- (void)rightMouseDown:(NSEvent *)e;
- (void)scrollWheel:(NSEvent *)e;
- (void)keyDown:(NSEvent *)e;
- (void)keyUp:(NSEvent *)e;
- (void)flagsChanged:(NSEvent *)e;
- (void)interpretKeyEvents:(NSArray *)a;
@end
@interface NSCursor : NSObject
@property(class, readonly) NSCursor *arrowCursor, *pointingHandCursor, *crosshairCursor, *IBeamCursor;
- (void)set;
@end
@interface NSTrackingArea : NSObject
- (instancetype)initWithRect:(NSRect)r options:(NSUInteger)how owner:(id)o userInfo:(NSDictionary *)d;
@end
enum { NSTrackingMouseEnteredAndExited = 1, NSTrackingMouseMoved = 2, NSTrackingActiveInKeyWindow = 0x20, NSTrackingActiveAlways = 0x80, NSTrackingInVisibleRect = 0x200 };
enum { NSViewMinXMargin = 1, NSViewWidthSizable = 2, NSViewMaxXMargin = 4, NSViewMinYMargin = 8, NSViewHeightSizable = 16, NSViewMaxYMargin = 32 };
@interface NSView : NSResponder
@property NSRect frame, bounds;
@property(readonly) NSWindow *window;
@property(readonly) NSView *superview;
@property(readonly, copy) NSArray *subviews;
@property NSUInteger autoresizingMask;
@property(getter=isHidden) BOOL hidden;
@property(readonly) BOOL isFlipped;
@property BOOL needsDisplay, wantsLayer;
@property(copy) NSString *toolTip;
@property(strong) NSMenu *menu;
@property(readonly) NSRect visibleRect;
- (instancetype)initWithFrame:(NSRect)r;
- (void)addSubview:(NSView *)v;
- (void)removeFromSuperview;
- (void)drawRect:(NSRect)r;
- (void)setNeedsDisplayInRect:(NSRect)r;
- (NSPoint)convertPoint:(NSPoint)p fromView:(NSView *)v;
- (NSPoint)convertPoint:(NSPoint)p toView:(NSView *)v;
- (NSRect)convertRect:(NSRect)r toView:(NSView *)v;
- (NSView *)hitTest:(NSPoint)p;
- (NSView *)viewWithTag:(NSInteger)t;
- (void)addTrackingArea:(NSTrackingArea *)t;
- (void)updateTrackingAreas;
- (void)setFrameSize:(NSSize)s;
- (void)setFrameOrigin:(NSPoint)p;
- (void)viewDidMoveToWindow;
- (void)resetCursorRects;
- (void)addCursorRect:(NSRect)r cursor:(NSCursor *)c;
- (void)scrollPoint:(NSPoint)p;
- (BOOL)scrollRectToVisible:(NSRect)r;
@end
enum { NSWindowStyleMaskTitled = 1, NSWindowStyleMaskClosable = 2, NSWindowStyleMaskMiniaturizable = 4, NSWindowStyleMaskResizable = 8 };
@protocol NSWindowDelegate
@end
@interface NSWindow : NSResponder
@property(copy) NSString *title;
@property(strong) NSView *contentView;
@property(assign) id delegate;
@property NSSize contentMinSize, minSize;
@property(readonly) NSRect frame;
@property(readonly) BOOL isVisible, isKeyWindow;
@property(getter=isReleasedWhenClosed) BOOL releasedWhenClosed;
@property BOOL acceptsMouseMovedEvents;
@property(getter=isDocumentEdited) BOOL documentEdited;
@property(readonly) NSResponder *firstResponder;
@property(strong) NSColor *backgroundColor;
@property(assign) NSView *initialFirstResponder;
- (instancetype)initWithContentRect:(NSRect)r styleMask:(NSUInteger)m backing:(NSUInteger)b defer:(BOOL)d;
- (void)makeKeyAndOrderFront:(id)s;
- (void)orderOut:(id)s;
- (void)center;
- (void)close;
- (void)performClose:(id)s;
- (BOOL)makeFirstResponder:(NSResponder *)r;
- (void)setContentSize:(NSSize)s;
- (void)beginSheet:(NSWindow *)w completionHandler:(void (^)(NSInteger code))b;
- (void)endSheet:(NSWindow *)w returnCode:(NSInteger)code;
@end
@interface NSPanel : NSWindow
@end
@interface NSMenuItem : NSObject
@property(copy) NSString *title, *keyEquivalent;
@property NSUInteger keyEquivalentModifierMask;
@property(assign) id target;
@property SEL action;
@property NSInteger tag, state;
@property(getter=isEnabled) BOOL enabled;
@property(getter=isHidden) BOOL hidden;
@property(strong) NSMenu *submenu;
@property(strong) id representedObject;
+ (NSMenuItem *)separatorItem;
- (instancetype)initWithTitle:(NSString *)t action:(SEL)a keyEquivalent:(NSString *)k;
@end
@interface NSMenu : NSObject
@property(copy) NSString *title;
@property(readonly) NSArray<NSMenuItem *> *itemArray;
@property BOOL autoenablesItems;
@property(assign) id delegate;
- (instancetype)initWithTitle:(NSString *)t;
- (void)addItem:(NSMenuItem *)i;
- (NSMenuItem *)addItemWithTitle:(NSString *)t action:(SEL)a keyEquivalent:(NSString *)k;
- (void)removeAllItems;
- (NSMenuItem *)itemWithTag:(NSInteger)t;
+ (void)popUpContextMenu:(NSMenu *)m withEvent:(NSEvent *)e forView:(NSView *)v;
@end
@protocol NSApplicationDelegate
@end
@interface NSApplication : NSResponder
@property(class, readonly) NSApplication *sharedApplication;
@property(assign) id delegate;
@property(strong) NSMenu *mainMenu;
@property(readonly) NSWindow *keyWindow, *mainWindow;
@property(readonly) NSArray<NSWindow *> *windows;
- (BOOL)setActivationPolicy:(NSInteger)p;
- (void)activateIgnoringOtherApps:(BOOL)f;
- (void)run;
- (void)stop:(id)s;
- (void)terminate:(id)s;
- (NSInteger)runModalForWindow:(NSWindow *)w;
- (void)stopModalWithCode:(NSInteger)c;
@end
extern NSApplication *NSApp;
int NSApplicationMain(int argc, const char **argv);

@interface NSControl : NSView
@property(assign) id target;
@property SEL action;
@property NSInteger tag;
@property(getter=isEnabled) BOOL enabled;
@property(getter=isContinuous) BOOL continuous;
@property(copy) NSString *stringValue;
@property int intValue;
@property NSInteger integerValue;
@property double doubleValue;
@property(copy) id objectValue;
@property(strong) NSFont *font;
@property NSInteger alignment;
@property(strong) id formatter;
- (void)sizeToFit;
- (void)performClick:(id)s;
@end
@interface NSButton : NSControl
@property(copy) NSString *title, *keyEquivalent;
@property NSInteger state;
@property NSUInteger bezelStyle;
@property(strong) NSImage *image;
@property NSUInteger imagePosition;
@property(getter=isBordered) BOOL bordered;
@property BOOL allowsMixedState;
+ (instancetype)buttonWithTitle:(NSString *)t target:(id)o action:(SEL)a;
+ (instancetype)checkboxWithTitle:(NSString *)t target:(id)o action:(SEL)a;
+ (instancetype)radioButtonWithTitle:(NSString *)t target:(id)o action:(SEL)a;
- (void)setButtonType:(NSUInteger)t;
@end
@interface NSTextField : NSControl
@property(copy) NSString *placeholderString;
@property(strong) NSColor *textColor, *backgroundColor;
@property BOOL drawsBackground;
@property(getter=isEditable) BOOL editable;
@property(getter=isSelectable) BOOL selectable;
@property(getter=isBezeled) BOOL bezeled;
@property(getter=isBordered) BOOL bordered;
@property(assign) id delegate;
+ (instancetype)labelWithString:(NSString *)s;
+ (instancetype)wrappingLabelWithString:(NSString *)s;
+ (instancetype)textFieldWithString:(NSString *)s;
@end
@interface NSSecureTextField : NSTextField
@end
@interface NSSearchField : NSTextField
@end
@interface NSSlider : NSControl
@property double minValue, maxValue;
@property NSInteger numberOfTickMarks;
@property BOOL allowsTickMarkValuesOnly;
+ (instancetype)sliderWithValue:(double)v minValue:(double)a maxValue:(double)b target:(id)o action:(SEL)s;
@end
@interface NSStepper : NSControl
@property double minValue, maxValue, increment;
@end
@interface NSProgressIndicator : NSView
@property double minValue, maxValue, doubleValue;
@property(getter=isIndeterminate) BOOL indeterminate;
@property NSUInteger style;
- (void)startAnimation:(id)s;
- (void)stopAnimation:(id)s;
@end
@interface NSPopUpButton : NSButton
@property(readonly) NSInteger indexOfSelectedItem, numberOfItems;
@property(readonly) NSString *titleOfSelectedItem;
- (instancetype)initWithFrame:(NSRect)r pullsDown:(BOOL)p;
- (void)addItemWithTitle:(NSString *)t;
- (void)addItemsWithTitles:(NSArray *)a;
- (void)selectItemAtIndex:(NSInteger)i;
- (void)selectItemWithTitle:(NSString *)t;
@end
@interface NSSegmentedControl : NSControl
@property NSInteger selectedSegment, segmentCount;
+ (instancetype)segmentedControlWithLabels:(NSArray *)a trackingMode:(NSUInteger)m target:(id)o action:(SEL)s;
@end
@interface NSSwitch : NSControl
@property NSInteger state;
@end
@interface NSBox : NSView
@property(copy) NSString *title;
@property NSUInteger boxType, titlePosition;
@property(strong) NSView *contentView;
@property(strong) NSColor *fillColor, *borderColor;
@property CGFloat cornerRadius;
@end
@interface NSImageView : NSControl
@property(strong) NSImage *image;
@property NSUInteger imageScaling;
@end
@interface NSClipView : NSView
@end
@interface NSScrollView : NSView
@property(strong) NSView *documentView;
@property(readonly) NSClipView *contentView;
@property(readonly) NSSize contentSize;
@property(readonly) NSRect documentVisibleRect;
@property BOOL hasVerticalScroller, hasHorizontalScroller, autohidesScrollers, drawsBackground;
@property NSUInteger borderType;
@end
@interface NSTextStorage : NSMutableAttributedString
@end
@interface NSText : NSView
@property(copy) NSString *string;
@property NSRange selectedRange;
@property(getter=isEditable) BOOL editable;
@property(strong) NSFont *font;
@property(strong) NSColor *textColor;
@property(assign) id delegate;
@property(getter=isVerticallyResizable) BOOL verticallyResizable;
@property(getter=isHorizontallyResizable) BOOL horizontallyResizable;
@property NSSize minSize, maxSize;
- (void)selectAll:(id)s;
- (void)replaceCharactersInRange:(NSRange)r withString:(NSString *)s;
@end
@interface NSTextView : NSText
@property(readonly) NSTextStorage *textStorage;
@property BOOL allowsUndo;
@property(getter=isRichText) BOOL richText;
- (void)insertText:(id)s replacementRange:(NSRange)r;
@end
@interface NSTableColumn : NSObject
@property(copy) NSString *identifier, *title;
@property CGFloat width, minWidth;
- (instancetype)initWithIdentifier:(NSString *)n;
@end
@interface NSTableView : NSControl
@property(assign) id dataSource, delegate;
@property CGFloat rowHeight;
@property(readonly) NSInteger selectedRow, clickedRow, numberOfRows;
@property SEL doubleAction;
@property BOOL allowsMultipleSelection, usesAlternatingRowBackgroundColors;
@property(readonly) NSIndexSet *selectedRowIndexes;
- (void)addTableColumn:(NSTableColumn *)c;
- (void)reloadData;
- (void)selectRowIndexes:(NSIndexSet *)i byExtendingSelection:(BOOL)more;
@end
@interface NSTabViewItem : NSObject
@property(copy) NSString *label;
@property(strong) NSView *view;
- (instancetype)initWithIdentifier:(id)i;
@end
@interface NSTabView : NSView
- (void)addTabViewItem:(NSTabViewItem *)i;
- (void)selectTabViewItemAtIndex:(NSInteger)i;
@end
@interface NSStackView : NSView
@property NSInteger orientation, alignment, distribution;
@property CGFloat spacing;
+ (instancetype)stackViewWithViews:(NSArray *)a;
- (void)addArrangedSubview:(NSView *)v;
@end
@interface NSSplitView : NSView
@property(getter=isVertical) BOOL vertical;
@property NSInteger dividerStyle;
- (void)setPosition:(CGFloat)p ofDividerAtIndex:(NSInteger)i;
@end
@interface NSAlert : NSObject
@property(copy) NSString *messageText, *informativeText;
@property NSUInteger alertStyle;
- (NSButton *)addButtonWithTitle:(NSString *)t;
- (NSInteger)runModal;
- (void)beginSheetModalForWindow:(NSWindow *)w completionHandler:(void (^)(NSInteger code))b;
@end
@interface NSSavePanel : NSPanel
@property(readonly) NSURL *URL;
@property(copy) NSURL *directoryURL;
@property(copy) NSString *nameFieldStringValue;
@property(copy) NSArray *allowedFileTypes;
+ (instancetype)savePanel;
- (NSInteger)runModal;
@end
@interface NSOpenPanel : NSSavePanel
@property BOOL canChooseFiles, canChooseDirectories, allowsMultipleSelection;
@property(readonly) NSArray<NSURL *> *URLs;
+ (instancetype)openPanel;
@end
@interface NSPasteboard : NSObject
@property(class, readonly) NSPasteboard *generalPasteboard;
- (NSInteger)clearContents;
- (BOOL)setString:(NSString *)s forType:(NSString *)t;
- (NSString *)stringForType:(NSString *)t;
@end
extern NSString *const NSPasteboardTypeString;
