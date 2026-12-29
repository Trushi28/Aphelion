#include "appkit.h"
#include "pictures.h"

static int checks, failed;
static void check(BOOL fine, const char *what) {
    ++checks;
    if (fine) return;
    ++failed;
    printf("FAIL %s\n", what);
}

enum { SIDE = 32 };
static unsigned char board[SIDE * SIDE * 4];
static unsigned at(int x, int y) {
    const unsigned char *p = board + ((SIDE - 1 - y) * SIDE + x) * 4;
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static BOOL near(unsigned a, unsigned b, int by) {
    for (int i = 0; i < 32; i += 8) {
        int d = (int)(a >> i & 255) - (int)(b >> i & 255);
        if (d > by || d < -by) return NO;
    }
    return YES;
}
static int inked(int x, int y, int w, int h) {
    int n = 0;
    for (int j = y; j < y + h; ++j)
        for (int i = x; i < x + w; ++i) n += (at(i, j) & 255) != 0;
    return n;
}
static CGContextRef fresh(void) {
    memset(board, 0, sizeof(board));
    CGColorSpaceRef s = CGColorSpaceCreateDeviceRGB();
    CGContextRef c = CGBitmapContextCreate(board, SIDE, SIDE, 8, SIDE * 4, s, 1);
    CGColorSpaceRelease(s);
    return c;
}

static void plain_drawing(void) {
    CGContextRef c = fresh();
    check(c != NULL && CGBitmapContextGetData(c) == board, "a context draws where it is told");
    CGContextSetRGBFillColor(c, 1, 0, 0, 1);
    CGContextFillRect(c, CGRectMake(2, 3, 10, 5));
    check(at(2, 3) == 0xFF0000FF && at(11, 7) == 0xFF0000FF, "a box starts at the lower left");
    check(!at(1, 3) && !at(12, 3) && !at(2, 2) && !at(2, 8), "and ends where it should");
    check(inked(0, 0, SIDE, SIDE) == 50, "fifty points are red");
    CGContextSetRGBFillColor(c, 0, 0, 1, 0.5);
    CGContextFillRect(c, CGRectMake(4, 4, 2, 2));
    check(near(at(4, 4), 0x7F0080FF, 2), "half a blue lies over the red");
    CGContextFillRect(c, CGRectMake(20, 20, 2, 2));
    check(near(at(20, 20), 0x00008080, 2), "colours are kept already dimmed");
    CGContextClearRect(c, CGRectMake(4, 4, 2, 2));
    check(!at(4, 4) && at(3, 4) == 0xFF0000FF, "a cleared box is empty");
    CGContextRelease(c);

    c = fresh();
    CGContextSetRGBFillColor(c, 0, 1, 0, 1);
    CGContextSaveGState(c);
    CGContextTranslateCTM(c, 10, 6);
    CGContextScaleCTM(c, 2, 3);
    CGContextFillRect(c, CGRectMake(0, 0, 4, 2));
    CGAffineTransform m = CGContextGetCTM(c);
    check(m.a == 2 && m.d == 3 && m.tx == 10 && m.ty == 6, "the scale is as set");
    CGContextRestoreGState(c);
    check(inked(10, 6, 8, 6) == 48 && inked(0, 0, SIDE, SIDE) == 48, "a scaled box is as large as its scale");
    CGContextSaveGState(c);
    CGContextClipToRect(c, CGRectMake(20, 0, 4, SIDE));
    CGContextFillRect(c, CGRectMake(0, 20, SIDE, 2));
    CGContextRestoreGState(c);
    check(inked(0, 20, SIDE, 2) == 8, "a clip holds the paint back");
    CGContextFillRect(c, CGRectMake(0, 24, SIDE, 1));
    check(inked(0, 24, SIDE, 1) == SIDE, "and is gone when the old state is back");
    CGContextRelease(c);

    c = fresh();
    CGContextSetRGBFillColor(c, 0, 0, 0, 1);
    CGContextFillEllipseInRect(c, CGRectMake(6, 6, 20, 20));
    int n = inked(0, 0, SIDE, SIDE);
    check(n > 314 && n < 360 && at(16, 16) == 0xFF && !at(7, 7) && !at(24, 24), "a circle is round");
    CGContextRelease(c);

    c = fresh();
    CGContextSetRGBStrokeColor(c, 0, 0, 0, 1);
    CGContextSetLineWidth(c, 2);
    CGContextStrokeRect(c, CGRectMake(5, 5, 10, 10));
    check(at(4, 4) == 0xFF && at(5, 5) == 0xFF && !at(6, 6) && !at(3, 3) && inked(0, 0, SIDE, SIDE) == 80, "a stroked box has its line half inside");
    CGContextRotateCTM(c, 3.14159265358979 / 2);
    CGContextSetRGBFillColor(c, 1, 0, 1, 1);
    CGContextFillRect(c, CGRectMake(20, -30, 4, 8));
    check(near(at(25, 22), 0xFF00FFFF, 1) && !at(25, 26) && inked(18, 16, 14, 16) >= 32, "a quarter turn puts a box on its side");
    CGContextRelease(c);

    c = fresh();
    CGContextBeginPath(c);
    CGContextMoveToPoint(c, 4, 4);
    CGContextAddLineToPoint(c, 28, 4);
    CGContextAddLineToPoint(c, 4, 28);
    CGContextClosePath(c);
    CGContextFillPath(c);
    n = inked(0, 0, SIDE, SIDE);
    check(n > 270 && n < 325 && at(6, 6) && !at(26, 26), "a triangle is half a box");
    CGImageRef copy = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    check(copy && CGImageGetWidth(copy) == SIDE, "a picture can be taken of it");
    c = fresh();
    CGContextDrawImage(c, CGRectMake(0, 0, 16, 16), copy);
    check(at(3, 3) && !at(13, 13) && !at(20, 4) && inked(0, 0, SIDE, SIDE) < 100, "and drawn at half its size, the same way up");
    CGImageRelease(copy);
    CGContextRelease(c);
}

static void rich_drawing(void) {
    CGContextRef c = fresh();
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext *g = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    NSGraphicsContext.currentContext = g;
    check(NSGraphicsContext.currentContext == g && g.CGContext == c, "the context is the one that was set");
    [[NSColor colorWithSRGBRed:0 green:0.5 blue:1 alpha:1] set];
    NSRectFill(NSMakeRect(0, 0, 4, 4));
    check(near(at(1, 1), 0x0080FFFF, 1), "a colour made of parts comes out as such");
    NSBezierPath *ring = [NSBezierPath bezierPathWithRect:NSMakeRect(8, 8, 16, 16)];
    [ring moveToPoint:NSMakePoint(12, 12)];
    [ring lineToPoint:NSMakePoint(20, 12)];
    [ring lineToPoint:NSMakePoint(20, 20)];
    [ring lineToPoint:NSMakePoint(12, 20)];
    [ring closePath];
    ring.windingRule = 1;
    [ring fill];
    check(at(9, 9) && !at(15, 15) && inked(8, 8, 16, 16) == 192, "a box with a hole has one");
    check([ring containsPoint:NSMakePoint(9, 9)] && ![ring containsPoint:NSMakePoint(15, 15)], "and knows what is inside");
    check(NSStringFromRect(ring.bounds).length && ring.bounds.origin.x == 8 && ring.bounds.size.width == 16, "and how large it is");
    CGContextClearRect(c, CGRectMake(0, 0, SIDE, SIDE));
    NSGradient *fade = [[NSGradient alloc] initWithStartingColor:NSColor.blackColor endingColor:NSColor.whiteColor];
    [fade drawInRect:NSMakeRect(0, 0, SIDE, 8) angle:0];
    check(near(at(0, 4), 0x000000FF, 12) && near(at(31, 4), 0xFFFFFFFF, 12) && near(at(16, 4), 0x808080FF, 20), "a fade goes from one side to the other");
    CGContextClearRect(c, CGRectMake(0, 0, SIDE, SIDE));
    NSAffineTransform *t = [NSAffineTransform transform];
    [t translateXBy:16 yBy:16];
    [t rotateByDegrees:180];
    NSPoint p = [t transformPoint:NSMakePoint(4, 2)];
    check(p.x > 11.99 && p.x < 12.01 && p.y > 13.99 && p.y < 14.01, "half a turn sends a point across");
    [NSGraphicsContext saveGraphicsState];
    [t concat];
    NSRectFill(NSMakeRect(2, 2, 6, 6));
    [NSGraphicsContext restoreGraphicsState];
    check(inked(8, 8, 6, 6) == 36 && inked(0, 0, SIDE, SIDE) == 36, "and a box with it");

    CGContextClearRect(c, CGRectMake(0, 0, SIDE, SIDE));
    NSDictionary *small = [NSDictionary dictionaryWithObjects:(const id[]){ [NSFont systemFontOfSize:12] } forKeys:(const id[]){ NSFontAttributeName } count:1];
    NSSize a = [@"iii" sizeWithAttributes:small], b = [@"WWW" sizeWithAttributes:small];
    check(a.width > 3 && b.width > a.width * 2 && a.height == b.height && a.height > 11 && a.height < 20, "wide letters take more room");
    [@"H" drawAtPoint:NSMakePoint(4, 4) withAttributes:small];
    int n = inked(0, 0, SIDE, SIDE);
    check(n > 15 && n < 80 && inked(4, 4, 14, 18) == n, "a letter stays in its box");
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(c);
}

static NSImage *picture(const unsigned char *b, unsigned long n) { return [[NSImage alloc] initWithData:[NSData dataWithBytes:b length:n]]; }
static void show(NSImage *i) {
    CGContextRef c = fresh();
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    [i drawInRect:NSMakeRect(0, 0, PICTURE_WIDE, PICTURE_HIGH)];
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(c);
}
static unsigned dot(int x, int y) { return at(x, PICTURE_HIGH - 1 - y); }
static unsigned expected(int x, int y, BOOL alpha) {
    unsigned a = alpha && x >= 9 ? 85u * (unsigned)(x - 9) : 255;
    return (unsigned)(x * 20) * a / 255 << 24 | (unsigned)(y * 25) * a / 255 << 16 | (unsigned)((x ^ y) * 16) * a / 255 << 8 | a;
}
static BOOL same_all(BOOL alpha) {
    for (int y = 0; y < PICTURE_HIGH; ++y)
        for (int x = 0; x < PICTURE_WIDE; ++x)
            if (!near(dot(x, y), expected(x, y, alpha), 2)) return NO;
    return YES;
}
#define PICTURE(NAME) picture(PICTURE_##NAME, sizeof(PICTURE_##NAME))
static void pictures(void) {
    NSImage *i = PICTURE(RGBA);
    check(i && i.size.width == PICTURE_WIDE && i.size.height == PICTURE_HIGH, "a picture knows its size");
    show(i);
    check(same_all(YES), "colours with clearness");
    show(PICTURE(RGBA_LACED));
    check(same_all(YES), "the same in seven passes");
    show(PICTURE(RGB));
    check(same_all(NO), "colours alone, packed with the fixed table");
    show(PICTURE(RGB16));
    check(same_all(NO), "sixteen bits each, not packed");
    show(PICTURE(GRAY_ALPHA));
    check(near(dot(6, 10 - 1), 0x6A6A6AE1, 2) && !(dot(5, 0) & 255), "grey with clearness");
    show(PICTURE(GRAY1));
    check(dot(0, 0) == 0xFF && dot(1, 0) == 0xFFFFFFFF && dot(1, 1) == 0xFF, "black and white");
    show(PICTURE(GRAY4));
    check(dot(3, 0) == 0x333333FF && dot(11, 9) == 0x444444FF, "sixteen greys");
    show(PICTURE(PALETTE4));
    check(dot(0, 0) == 0x0000FFFF && near(dot(1, 0), 0x1E087880, 2) && !(dot(2, 0) & 255) && dot(3, 1) == 0xF044C3FF, "a table of colours, some of them clear");

    int opened = 0;
    static const struct { const unsigned char *at; unsigned long size; } ALL[] = { { PICTURE_RGBA, sizeof(PICTURE_RGBA) }, { PICTURE_RGBA_LACED, sizeof(PICTURE_RGBA_LACED) }, { PICTURE_RGB, sizeof(PICTURE_RGB) }, { PICTURE_PALETTE4, sizeof(PICTURE_PALETTE4) } };
    for (int k = 0; k < 4; ++k) {
        unsigned char b[1024];
        for (unsigned long n = 0; n < ALL[k].size; ++n) @autoreleasepool { opened += picture(ALL[k].at, n) != nil; }
        for (unsigned long n = 0; n < ALL[k].size; ++n)
            for (int how = 0; how < 3; ++how) @autoreleasepool {
                memcpy(b, ALL[k].at, ALL[k].size);
                b[n] = how == 0 ? 0xFF : how == 1 ? 0 : (unsigned char)(b[n] ^ 1 << n % 8);
                NSImage *bad = picture(b, ALL[k].size);
                if (bad && bad.size.width * bad.size.height < 1e6) show(bad);
            }
    }
    check(opened < 64, "a picture that breaks off early is none");
    printf("broken pictures are survived\n");

    NSImage *own = [[NSImage alloc] initWithSize:NSMakeSize(8, 8)];
    [own lockFocus];
    [NSColor.redColor set];
    NSRectFill(NSMakeRect(0, 0, 8, 4));
    [own unlockFocus];
    CGContextRef c = fresh();
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext = [NSGraphicsContext graphicsContextWithCGContext:c flipped:NO];
    [own drawInRect:NSMakeRect(0, 0, 16, 16)];
    [own drawInRect:NSMakeRect(20, 0, 4, 4) fromRect:NSMakeRect(0, 0, 4, 4) operation:2 fraction:0.5];
    [NSGraphicsContext restoreGraphicsState];
    CGContextRelease(c);
    check(at(4, 2) == 0xFF0000FF && !at(4, 12), "a picture drawn by hand has its colour below");
    check(near(at(21, 1), 0x80000080, 2), "and can be drawn half clear");
}

@interface Page : NSView
@end
@implementation Page
- (BOOL)isFlipped { return YES; }
- (NSDictionary *)style:(CGFloat)size colour:(NSColor *)c align:(NSInteger)a {
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
    p.alignment = a;
    return [NSDictionary dictionaryWithObjects:(const id[]){ [NSFont systemFontOfSize:size], c, p } forKeys:(const id[]){ NSFontAttributeName, NSForegroundColorAttributeName, NSParagraphStyleAttributeName } count:3];
}
- (void)drawRect:(NSRect)r {
    (void)r;
    [NSColor.whiteColor set];
    NSRectFill(self.bounds);
    NSBezierPath *star = [NSBezierPath bezierPath];
    for (int i = 0; i < 5; ++i) {
        static const double X[] = { 0, 0.5878, -0.9511, 0.9511, -0.5878 }, Y[] = { -1, 0.8090, -0.3090, -0.3090, 0.8090 };
        NSPoint p = NSMakePoint(70 + 50 * X[i], 70 + 50 * Y[i]);
        if (i) [star lineToPoint:p];
        else [star moveToPoint:p];
    }
    [star closePath];
    [NSColor.orangeColor setFill];
    [star fill];
    [NSColor.blackColor setStroke];
    star.lineWidth = 2;
    star.lineJoinStyle = 1;
    [star stroke];
    NSBezierPath *pill = [NSBezierPath bezierPathWithRoundedRect:NSMakeRect(150, 30, 150, 50) xRadius:25 yRadius:25];
    [[[NSGradient alloc] initWithStartingColor:[NSColor colorWithSRGBRed:0.4 green:0.7 blue:1 alpha:1] endingColor:[NSColor colorWithSRGBRed:0.2 green:0.3 blue:0.8 alpha:1]] drawInBezierPath:pill angle:90];
    [@"Aphelion" drawInRect:NSMakeRect(150, 44, 150, 24) withAttributes:[self style:17 colour:NSColor.whiteColor align:NSTextAlignmentCenter]];
    NSBezierPath *dash = [NSBezierPath bezierPath];
    [dash moveToPoint:NSMakePoint(150, 100)];
    [dash curveToPoint:NSMakePoint(300, 100) controlPoint1:NSMakePoint(200, 150) controlPoint2:NSMakePoint(250, 50)];
    static const CGFloat GAPS[] = { 8, 5 };
    [dash setLineDash:GAPS count:2 phase:0];
    dash.lineWidth = 3;
    [NSColor.redColor setStroke];
    [dash stroke];
    NSString *words = @"The far point of a path around the sun is where a world moves slowest.";
    [NSColor.grayColor setStroke];
    for (int i = 0; i < 3; ++i) {
        NSRect box = NSMakeRect(20 + 100 * i, 150, 90, 100);
        [[NSBezierPath bezierPathWithRect:NSInsetRect(box, -2.5, -2.5)] stroke];
        [words drawInRect:box withAttributes:[self style:11 colour:NSColor.blackColor align:i]];
    }
    NSImage *i = PICTURE(RGBA);
    [i drawInRect:NSMakeRect(20, 270, 96, 80)];
    [NSGraphicsContext saveGraphicsState];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(130, 270, 80, 80)] addClip];
    [i drawInRect:NSMakeRect(130, 270, 80, 80)];
    [NSGraphicsContext restoreGraphicsState];
    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform *t = [NSAffineTransform transform];
    [t translateXBy:240 yBy:340];
    [t rotateByDegrees:-35];
    [t concat];
    [@"slanted" drawAtPoint:NSMakePoint(0, 0) withAttributes:[self style:20 colour:[NSColor.blueColor colorWithAlphaComponent:0.6] align:0]];
    [NSGraphicsContext restoreGraphicsState];
}
@end

int main(void) {
    @autoreleasepool {
        plain_drawing();
        rich_drawing();
        pictures();
        printf("drawing: %d checks, %d failed\n", checks, failed);
        NSApplication *app = NSApplication.sharedApplication;
        NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 330, 370) styleMask:3 backing:2 defer:NO];
        w.title = @"Drawing";
        w.contentView = [[Page alloc] initWithFrame:NSMakeRect(0, 0, 330, 370)];
        [w makeKeyAndOrderFront:nil];
        [app run];
    }
    return failed != 0;
}
