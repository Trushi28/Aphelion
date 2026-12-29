#include <windows.h>
#include <stdio.h>
#include <string.h>

#define W 40
#define H 24

static HDC dc;
static HBITMAP sheet;
static unsigned *bits;
static int pictures;

static HBITMAP make(HDC d, int w, int h, int depth, void **out) {
    struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } b;
    int i;
    memset(&b, 0, sizeof(b));
    b.h.biSize = sizeof(b.h);
    b.h.biWidth = w;
    b.h.biHeight = -h;
    b.h.biPlanes = 1;
    b.h.biBitCount = (WORD)depth;
    for (i = 0; i < 256; ++i) b.c[i].rgbRed = b.c[i].rgbGreen = b.c[i].rgbBlue = (BYTE)(depth == 1 ? i * 255 : depth == 4 ? i * 17 : i);
    return CreateDIBSection(d, (BITMAPINFO *)&b, DIB_RGB_COLORS, out, 0, 0);
}

static void clean(void) {
    int i;
    for (i = 0; i < W * H; ++i) bits[i] = 0xFFFFFF;
}

static char sign(unsigned v) {
    switch (v & 0xFFFFFF) {
    case 0xFFFFFF: return '.';
    case 0x000000: return '#';
    case 0xFF0000: return 'r';
    case 0x00FF00: return 'g';
    case 0x0000FF: return 'b';
    case 0xFFFF00: return 'y';
    case 0x808080: return '8';
    case 0xC0C0C0: return 'c';
    case 0xF0F0F0: return 'f';
    default: return '?';
    }
}

static void show(const char *name) {
    int x, y, last = -1, sum = 0;
    char row[W + 1];
    GdiFlush();
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x)
            if ((bits[y * W + x] & 0xFFFFFF) != 0xFFFFFF) last = y, ++sum;
    printf("[%s] %d\n", name, sum);
    for (y = 0; y <= last; ++y) {
        for (x = 0; x < W; ++x) row[x] = sign(bits[y * W + x]);
        for (x = W; x && row[x - 1] == '.'; --x) {}
        row[x] = 0;
        printf("  %s\n", row);
    }
    ++pictures;
    clean();
}

static void row(const char *name, int y) {
    int x;
    char text[W + 1];
    GdiFlush();
    for (x = 0; x < W; ++x) text[x] = sign(bits[y * W + x]);
    text[W] = 0;
    printf("[%s] %s\n", name, text);
    clean();
}

static HGDIOBJ stock(int n) { return SelectObject(dc, GetStockObject(n)); }
static void with(HGDIOBJ o) { DeleteObject(SelectObject(dc, o)); }

static void rectangles(void) {
    RECT r = { 3, 2, 12, 8 }, s = { 30, 2, 26, 8 };
    HBRUSH red = CreateSolidBrush(RGB(255, 0, 0));
    stock(BLACK_PEN);
    stock(WHITE_BRUSH);
    Rectangle(dc, 1, 1, 10, 6);
    Rectangle(dc, 20, 9, 12, 2);
    Rectangle(dc, 25, 3, 25, 9);
    Rectangle(dc, 30, 3, 31, 9);
    show("Rectangle");
    stock(NULL_PEN);
    stock(GRAY_BRUSH);
    Rectangle(dc, 1, 1, 10, 6);
    stock(BLACK_PEN);
    stock(NULL_BRUSH);
    Rectangle(dc, 12, 1, 20, 6);
    show("Rectangle without pen, without brush");
    printf("FillRect %d", FillRect(dc, &r, red));
    printf(" %d\n", FillRect(dc, &s, red));
    show("FillRect");
    printf("FrameRect %d\n", FrameRect(dc, &r, red));
    InvertRect(dc, &r);
    show("FrameRect, InvertRect");
    SetBkColor(dc, RGB(0, 0, 255));
    ExtTextOutA(dc, 0, 0, ETO_OPAQUE, &r, "", 0, 0);
    PatBlt(dc, 15, 2, 5, 5, BLACKNESS);
    PatBlt(dc, 24, 6, -4, -4, PATINVERT);
    SelectObject(dc, red);
    PatBlt(dc, 26, 2, 5, 5, PATCOPY);
    PatBlt(dc, 33, 2, 5, 5, DSTINVERT);
    show("ExtTextOut, PatBlt");
    stock(WHITE_BRUSH);
    DeleteObject(red);
    r.left = 2; r.top = 2; r.right = 14; r.bottom = 9;
    DrawFocusRect(dc, &r);
    show("DrawFocusRect");
    SetBkColor(dc, RGB(255, 255, 255));
    RoundRect(dc, 2, 2, 12, 12, 1, 1);
    show("RoundRect with hardly a corner");
}

static void lines(void) {
    static const POINT zig[] = { { 2, 2 }, { 10, 2 }, { 10, 8 }, { 2, 8 }, { 6, 14 } };
    static const POINT more[] = { { 20, 2 }, { 26, 8 }, { 32, 2 } };
    static const DWORD counts[] = { 2, 3 };
    static const POINT many[] = { { 1, 18 }, { 9, 18 }, { 12, 16 }, { 18, 22 }, { 24, 16 } };
    POINT p;
    int i;
    stock(BLACK_PEN);
    MoveToEx(dc, 1, 1, 0);
    LineTo(dc, 10, 1);
    LineTo(dc, 10, 6);
    MoveToEx(dc, 13, 1, &p);
    printf("moved from %ld %ld\n", p.x, p.y);
    LineTo(dc, 18, 6);
    MoveToEx(dc, 25, 6, 0);
    LineTo(dc, 20, 1);
    MoveToEx(dc, 30, 5, 0);
    LineTo(dc, 30, 5);
    show("lines straight and at 45 degrees");
    MoveToEx(dc, 1, 1, 0);
    LineTo(dc, 21, 6);
    MoveToEx(dc, 1, 10, 0);
    LineTo(dc, 9, 23);
    MoveToEx(dc, 38, 2, 0);
    LineTo(dc, 23, 9);
    MoveToEx(dc, 36, 20, 0);
    LineTo(dc, 30, 5);
    show("lines at other angles");
    Polyline(dc, zig, 5);
    PolylineTo(dc, more, 3);
    PolyPolyline(dc, many, counts, 2);
    GetCurrentPositionEx(dc, &p);
    printf("position %ld %ld\n", p.x, p.y);
    show("Polyline, PolylineTo, PolyPolyline");
    MoveToEx(dc, 0, 0, 0);
    for (i = PS_DASH; i <= PS_DASHDOTDOT; ++i) {
        SelectObject(dc, CreatePen(i, 1, RGB(255, 0, 0)));
        SetBkMode(dc, i & 1 ? TRANSPARENT : OPAQUE);
        SetBkColor(dc, RGB(0, 0, 255));
        MoveToEx(dc, 1, i * 4, 0);
        LineTo(dc, 39, i * 4);
        with(GetStockObject(BLACK_PEN));
    }
    SetBkMode(dc, OPAQUE);
    SetBkColor(dc, RGB(255, 255, 255));
    show("dashes");
    SelectObject(dc, CreatePen(PS_SOLID, 3, RGB(0, 128, 0) * 0 + RGB(128, 128, 128)));
    MoveToEx(dc, 4, 4, 0);
    LineTo(dc, 4, 14);
    MoveToEx(dc, 30, 4, 0);
    LineTo(dc, 30, 4);
    Rectangle(dc, 10, 4, 22, 14);
    with(GetStockObject(BLACK_PEN));
    row("a pen three wide", 9);
    SelectObject(dc, CreatePen(PS_INSIDEFRAME, 3, 0));
    Rectangle(dc, 10, 4, 22, 14);
    with(GetStockObject(BLACK_PEN));
    row("a pen inside the frame", 9);
    SetROP2(dc, R2_NOT);
    MoveToEx(dc, 2, 2, 0);
    LineTo(dc, 12, 2);
    MoveToEx(dc, 7, 0, 0);
    LineTo(dc, 7, 6);
    printf("rop %d\n", SetROP2(dc, R2_COPYPEN));
    show("R2_NOT crosses itself");
}

static void shapes(void) {
    static const POINT star[] = { { 10, 0 }, { 16, 18 }, { 0, 7 }, { 20, 7 }, { 4, 18 } };
    static const POINT tri[] = { { 22, 2 }, { 38, 6 }, { 26, 18 } };
    static const POINT two[] = { { 2, 2 }, { 20, 2 }, { 20, 20 }, { 2, 20 }, { 6, 6 }, { 16, 6 }, { 16, 16 }, { 6, 16 } };
    static const int parts[] = { 4, 4 };
    stock(BLACK_PEN);
    stock(GRAY_BRUSH);
    Polygon(dc, star, 5);
    Polygon(dc, tri, 3);
    show("Polygon, alternate");
    printf("fill mode %d\n", SetPolyFillMode(dc, WINDING));
    Polygon(dc, star, 5);
    show("Polygon, winding");
    SetPolyFillMode(dc, ALTERNATE);
    PolyPolygon(dc, two, parts, 2);
    show("PolyPolygon");
    stock(NULL_PEN);
    Polygon(dc, tri, 3);
    show("Polygon without pen");
    stock(BLACK_PEN);
    stock(WHITE_BRUSH);
    Rectangle(dc, 3, 3, 20, 15);
    MoveToEx(dc, 3, 9, 0);
    LineTo(dc, 20, 9);
    stock(LTGRAY_BRUSH);
    printf("FloodFill %d", FloodFill(dc, 5, 5, 0));
    printf(" on the edge %d", FloodFill(dc, 3, 3, 0));
    printf(" outside %d", FloodFill(dc, 100, 5, 0));
    stock(GRAY_BRUSH);
    printf(" surface %d\n", ExtFloodFill(dc, 5, 12, RGB(255, 255, 255), FLOODFILLSURFACE));
    show("FloodFill");
}

static void curve(const char *name, int left, int top, int right, int bottom) {
    int x, y, w = right - left, h = bottom - top, odd = 0, out = 0, edges = 0;
    GdiFlush();
    for (y = 0; y < H; ++y)
        for (x = 0; x < W; ++x) {
            const int set = (bits[y * W + x] & 0xFFFFFF) != 0xFFFFFF;
            if (x < left || y < top || x >= right || y >= bottom) out += set;
            else {
                odd += bits[y * W + x] != bits[y * W + left + right - 1 - x];
                odd += bits[y * W + x] != bits[(top + bottom - 1 - y) * W + x];
            }
        }
    for (x = left; x < right; ++x) edges |= (bits[top * W + x] == 0) | (bits[(bottom - 1) * W + x] == 0) << 1;
    for (y = top; y < bottom; ++y) edges |= (bits[y * W + left] == 0) << 2 | (bits[y * W + right - 1] == 0) << 3;
    printf("[%s] %d by %d, lopsided %d, outside %d, edges %d, middle %c\n", name, w, h, odd, out, edges, sign(bits[(top + h / 2) * W + left + w / 2]));
    clean();
}

static void curves(void) {
    stock(BLACK_PEN);
    stock(GRAY_BRUSH);
    Ellipse(dc, 2, 2, 22, 22);
    curve("Ellipse", 2, 2, 22, 22);
    Ellipse(dc, 3, 4, 36, 15);
    curve("Ellipse", 3, 4, 36, 15);
    RoundRect(dc, 2, 2, 32, 20, 10, 8);
    curve("RoundRect", 2, 2, 32, 20);
    printf("arc %d pie %d chord %d\n", Arc(dc, 2, 2, 22, 22, 22, 12, 12, 2), Pie(dc, 2, 2, 22, 22, 22, 12, 12, 2), Chord(dc, 2, 2, 22, 22, 22, 12, 12, 2));
    clean();
}

static void copies(void) {
    HDC from = CreateCompatibleDC(dc);
    unsigned *p, i;
    HBITMAP b = make(dc, 8, 8, 32, (void **)&p), old = SelectObject(from, b);
    static const unsigned char picture[] = { 0x3C, 0, 0x42, 0, 0xA5, 0, 0x81, 0, 0xA5, 0, 0x99, 0, 0x42, 0, 0x3C, 0 };
    HBITMAP mono = CreateBitmap(8, 8, 1, 1, picture), was;
    BITMAP facts;
    static const DWORD rops[] = { SRCCOPY, SRCPAINT, SRCAND, SRCINVERT, NOTSRCCOPY, MERGECOPY };
    RECT all = { 0, 0, W, H };
    for (i = 0; i < 64; ++i) p[i] = i % 8 > i / 8 ? 0xFF0000 : i % 8 == i / 8 ? 0 : 0x00FF00;
    printf("BitBlt %d", BitBlt(dc, 1, 1, 8, 8, from, 0, 0, SRCCOPY));
    printf(" half outside %d", BitBlt(dc, 36, 1, 8, 8, from, 0, 0, SRCCOPY));
    printf(" source outside %d\n", BitBlt(dc, 12, 1, 8, 8, from, 4, 4, SRCCOPY));
    show("BitBlt");
    for (i = 0; i < 6; ++i) {
        RECT r = { (int)i * 6, 0, (int)i * 6 + 6, 4 };
        HBRUSH y = CreateSolidBrush(RGB(255, 255, 0));
        FillRect(dc, &r, y);
        SelectObject(dc, y);
        BitBlt(dc, i * 6, 0, 5, 8, from, 0, 0, rops[i]);
        with(GetStockObject(WHITE_BRUSH));
    }
    show("raster operations");
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchBlt(dc, 1, 1, 16, 16, from, 0, 0, 8, 8, SRCCOPY);
    StretchBlt(dc, 20, 1, 4, 4, from, 0, 0, 8, 8, SRCCOPY);
    StretchBlt(dc, 33, 1, -8, 8, from, 0, 0, 8, 8, SRCCOPY);
    show("StretchBlt bigger, smaller, mirrored");
    TransparentBlt(dc, 1, 1, 8, 8, from, 0, 0, 8, 8, RGB(255, 0, 0));
    show("TransparentBlt");
    was = SelectObject(from, mono);
    SetTextColor(dc, RGB(255, 0, 0));
    SetBkColor(dc, RGB(255, 255, 0));
    BitBlt(dc, 1, 1, 8, 8, from, 0, 0, SRCCOPY);
    SetTextColor(dc, 0);
    SetBkColor(dc, RGB(255, 255, 255));
    BitBlt(dc, 12, 1, 8, 8, from, 0, 0, SRCAND);
    show("one bit becomes two colours");
    SelectObject(from, was);
    SetBkColor(from, RGB(255, 0, 0));
    {
        HDC m = CreateCompatibleDC(dc);
        HGDIOBJ o = SelectObject(m, mono);
        BitBlt(m, 0, 0, 8, 8, from, 0, 0, SRCCOPY);
        BitBlt(dc, 1, 1, 8, 8, m, 0, 0, SRCCOPY);
        SelectObject(m, o);
        DeleteDC(m);
    }
    show("colours become one bit");
    {
        HBRUSH tile = CreatePatternBrush(mono);
        SetTextColor(dc, RGB(0, 0, 255));
        FillRect(dc, &all, tile);
        show("a brush made of a picture");
        SetBrushOrgEx(dc, 3, 2, 0);
        all.right = 16;
        all.bottom = 12;
        FillRect(dc, &all, tile);
        SetBrushOrgEx(dc, 0, 0, 0);
        SetTextColor(dc, 0);
        DeleteObject(tile);
        show("a brush that starts elsewhere");
    }
    for (i = 0; i < 6; ++i) {
        RECT r = { (int)i % 3 * 12, (int)i / 3 * 11, (int)i % 3 * 12 + 11, (int)i / 3 * 11 + 10 };
        HBRUSH h = CreateHatchBrush(i, RGB(255, 0, 0));
        FillRect(dc, &r, h);
        DeleteObject(h);
    }
    show("hatches");
    printf("GetObject %d", GetObjectA(b, sizeof(facts), &facts) == sizeof(facts));
    printf(" %ld %ld %ld %d %d", facts.bmWidth, facts.bmHeight, facts.bmWidthBytes, facts.bmPlanes, facts.bmBitsPixel);
    printf(" mono %d", GetObjectA(mono, sizeof(facts), &facts) == sizeof(facts));
    printf(" %ld %ld %ld %d %d %d\n", facts.bmWidth, facts.bmHeight, facts.bmWidthBytes, facts.bmPlanes, facts.bmBitsPixel, facts.bmBits != 0);
    SelectObject(from, old);
    DeleteDC(from);
    printf("deleted %d %d again %d\n", DeleteObject(b), DeleteObject(mono), DeleteObject(mono));
}

static void depths(void) {
    static const int all[] = { 1, 4, 8, 16, 24, 32 };
    int i, x;
    for (i = 0; i < 6; ++i) {
        void *p;
        HDC d = CreateCompatibleDC(dc);
        HBITMAP b = make(dc, 16, 2, all[i], &p);
        HGDIOBJ old = SelectObject(d, b);
        unsigned char *c = p;
        DIBSECTION s;
        SetPixel(d, 0, 0, RGB(255, 0, 0));
        SetPixel(d, 1, 0, RGB(255, 255, 255));
        SetPixel(d, 2, 0, RGB(100, 100, 100));
        SetPixel(d, 3, 1, RGB(8, 200, 77));
        GdiFlush();
        printf("depth %d:", all[i]);
        for (x = 0; x < (all[i] < 4 ? 8 : 16); ++x) printf(" %02x", c[x]);
        for (x = 0; x < 4; ++x) printf(" %06lx", GetPixel(d, x, x == 3));
        printf(" away %08lx", GetPixel(d, 40, 0));
        GetObjectA(b, sizeof(s), &s);
        printf(" row %ld size %lu\n", s.dsBm.bmWidthBytes, s.dsBmih.biSizeImage);
        SelectObject(d, old);
        DeleteObject(b);
        DeleteDC(d);
    }
}

static void pixels(void) {
    BITMAPINFO b;
    unsigned got[12], put[12];
    int i;
    HBITMAP c = CreateCompatibleBitmap(dc, 4, 3);
    memset(&b, 0, sizeof(b));
    b.bmiHeader.biSize = sizeof(b.bmiHeader);
    b.bmiHeader.biWidth = 4;
    b.bmiHeader.biHeight = 3;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    for (i = 0; i < 12; ++i) put[i] = i * 0x101010;
    printf("SetDIBits %d", SetDIBits(dc, c, 0, 3, put, &b, DIB_RGB_COLORS));
    b.bmiHeader.biHeight = -3;
    printf(" GetDIBits %d:", GetDIBits(dc, c, 0, 3, got, &b, DIB_RGB_COLORS));
    for (i = 0; i < 12; ++i) printf(" %06x", got[i] & 0xFFFFFF);
    memset(got, 0x55, sizeof(got));
    b.bmiHeader.biHeight = 3;
    printf("\npart %d:", GetDIBits(dc, c, 1, 1, got, &b, DIB_RGB_COLORS));
    for (i = 0; i < 5; ++i) printf(" %06x", got[i] & 0xFFFFFF);
    memset(&b, 0, sizeof(b));
    b.bmiHeader.biSize = sizeof(b.bmiHeader);
    printf("\nasked %d", GetDIBits(dc, c, 0, 0, 0, &b, DIB_RGB_COLORS));
    printf(" %ld %ld %d %d %lu\n", b.bmiHeader.biWidth, b.bmiHeader.biHeight, b.bmiHeader.biPlanes, b.bmiHeader.biBitCount, b.bmiHeader.biSizeImage);
    memset(&b, 0, sizeof(b));
    b.bmiHeader.biSize = sizeof(b.bmiHeader);
    b.bmiHeader.biWidth = 4;
    b.bmiHeader.biHeight = 3;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    for (i = 0; i < 12; ++i) put[i] = i < 4 ? 0xFF0000 : i < 8 ? 0x00FF00 : 0x0000FF;
    printf("SetDIBitsToDevice %d", SetDIBitsToDevice(dc, 1, 1, 4, 3, 0, 0, 0, 3, put, &b, DIB_RGB_COLORS));
    printf(" part %d", SetDIBitsToDevice(dc, 8, 1, 2, 2, 1, 1, 0, 3, put, &b, DIB_RGB_COLORS));
    printf(" StretchDIBits %d\n", StretchDIBits(dc, 14, 1, 8, 6, 0, 0, 4, 3, put, &b, DIB_RGB_COLORS, SRCCOPY));
    show("device independent pictures");
    DeleteObject(c);
}

static void regions(void) {
    HRGN a = CreateRectRgn(2, 2, 14, 10), b = CreateRectRgn(8, 6, 22, 16), c = CreateRectRgn(0, 0, 0, 0);
    static const int ways[] = { RGN_AND, RGN_OR, RGN_XOR, RGN_DIFF, RGN_COPY };
    static const POINT tri[] = { { 4, 2 }, { 30, 8 }, { 10, 20 } };
    int i;
    RECT r;
    for (i = 0; i < 5; ++i) {
        char name[32];
        const int kind = CombineRgn(c, a, b, ways[i]);
        PaintRgn(dc, c);
        GetRgnBox(c, &r);
        printf("CombineRgn %d gives %d box %ld %ld %ld %ld bytes %lu\n", ways[i], kind, r.left, r.top, r.right, r.bottom, GetRegionData(c, 0, 0));
        sprintf(name, "region %d", ways[i]);
        show(name);
    }
    printf("equal %d %d inside %d %d touches", EqualRgn(a, c), EqualRgn(a, a), PtInRegion(a, 13, 9), PtInRegion(a, 14, 9));
    SetRect(&r, 13, 9, 30, 30);
    printf(" %d", RectInRegion(a, &r));
    SetRect(&r, 14, 9, 30, 30);
    printf(" %d moved %d", RectInRegion(a, &r), OffsetRgn(a, 3, -1));
    GetRgnBox(a, &r);
    printf(" %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    printf("clip %d", SelectClipRgn(dc, a));
    printf(" less %d", ExcludeClipRect(dc, 8, 3, 11, 6));
    printf(" and %d", IntersectClipRect(dc, 0, 0, 16, 40));
    GetClipBox(dc, &r);
    printf(" box %ld %ld %ld %ld sees %d %d", r.left, r.top, r.right, r.bottom, PtVisible(dc, 6, 3), PtVisible(dc, 9, 4));
    printf(" copy %d\n", GetClipRgn(dc, c));
    PatBlt(dc, 0, 0, W, H, BLACKNESS);
    show("clipped");
    printf("free %d", SelectClipRgn(dc, 0));
    printf(" copy %d\n", GetClipRgn(dc, c));
    DeleteObject(c);
    c = CreatePolygonRgn(tri, 3, ALTERNATE);
    printf("fill %d", FillRgn(dc, c, GetStockObject(GRAY_BRUSH)));
    printf(" frame %d\n", FrameRgn(dc, c, GetStockObject(BLACK_BRUSH), 1, 1));
    show("a region with three corners");
    DeleteObject(a);
    DeleteObject(b);
    DeleteObject(c);
}

static void places(void) {
    POINT p[2] = { { 100, 50 }, { -100, -50 } };
    SIZE z;
    const int saved = SaveDC(dc);
    printf("mode %d", SetMapMode(dc, MM_ANISOTROPIC));
    SetWindowExtEx(dc, 100, 100, &z);
    printf(" ext %ld %ld", z.cx, z.cy);
    SetViewportExtEx(dc, 20, -10, &z);
    printf(" %ld %ld\n", z.cx, z.cy);
    SetViewportOrgEx(dc, 10, 12, 0);
    SetWindowOrgEx(dc, 5, 5, 0);
    LPtoDP(dc, p, 2);
    printf("to device %ld %ld %ld %ld", p[0].x, p[0].y, p[1].x, p[1].y);
    DPtoLP(dc, p, 2);
    printf(" and back %ld %ld %ld %ld\n", p[0].x, p[0].y, p[1].x, p[1].y);
    stock(GRAY_BRUSH);
    Rectangle(dc, 0, 0, 100, 100);
    show("a scaled rectangle");
    printf("restore %d", RestoreDC(dc, -1));
    printf(" saved %d again %d mode %d\n", saved, RestoreDC(dc, -1), GetMapMode(dc));
    SetMapMode(dc, MM_LOMETRIC);
    p[0].x = 254;
    p[0].y = -254;
    LPtoDP(dc, p, 1);
    printf("metric turns %d\n", p[0].x > 0 && p[0].y > 0);
    SetMapMode(dc, MM_TEXT);
    SetViewportOrgEx(dc, 3, 3, 0);
    OffsetViewportOrgEx(dc, 2, 1, p);
    printf("offset from %ld %ld\n", p[0].x, p[0].y);
    stock(BLACK_BRUSH);
    PatBlt(dc, 0, 0, 3, 3, PATCOPY);
    SetViewportOrgEx(dc, 0, 0, 0);
    show("moved origin");
}

static void objects(void) {
    LOGPEN pen;
    LOGBRUSH brush;
    LOGFONTA font;
    HPEN p = CreatePen(PS_DOT, 2, RGB(1, 2, 3));
    HBRUSH b = CreateHatchBrush(HS_CROSS, RGB(9, 8, 7));
    HFONT f = CreateFontA(-13, 0, 0, 0, FW_BOLD, 1, 0, 0, 0, 0, 0, 0, FIXED_PITCH | FF_MODERN, "Courier New");
    HGDIOBJ was;
    TEXTMETRICA t;
    printf("pen %d", GetObjectA(p, sizeof(pen), &pen));
    printf(" %u %ld %06lx", pen.lopnStyle, pen.lopnWidth.x, pen.lopnColor);
    printf(" brush %d", GetObjectA(b, sizeof(brush), &brush) == sizeof(brush));
    printf(" %u %06lx %d", brush.lbStyle, brush.lbColor, (int)brush.lbHatch);
    printf(" font %d", GetObjectA(f, sizeof(font), &font));
    printf(" %ld %ld %d %s\n", font.lfHeight, font.lfWeight, font.lfItalic, font.lfFaceName);
    printf("types %lu %lu %lu %lu %lu none %lu\n", GetObjectType(p), GetObjectType(b), GetObjectType(f), GetObjectType(dc), GetObjectType(sheet), GetObjectType((HGDIOBJ)0x1234));
    was = SelectObject(dc, f);
    printf("selected %d now %d", was == GetStockObject(SYSTEM_FONT), GetCurrentObject(dc, OBJ_FONT) == f);
    GetTextMetricsA(dc, &t);
    printf(" height %ld fixed %d heavy %d slanted %d\n", t.tmHeight - t.tmInternalLeading, !(t.tmPitchAndFamily & TMPF_FIXED_PITCH), t.tmWeight >= 600, t.tmItalic != 0);
    {
        SIZE one, ten;
        GetTextExtentPoint32A(dc, "i", 1, &one);
        GetTextExtentPoint32A(dc, "WWWWWWWWWW", 10, &ten);
        printf("fixed width %d empty %d", ten.cx == one.cx * 10, GetTextExtentPoint32A(dc, "", 0, &one));
        printf(" %ld tall %d\n", one.cx, one.cy == t.tmHeight || one.cy == 0);
    }
    SelectObject(dc, was);
    printf("deleted %d %d %d stock %d\n", DeleteObject(p), DeleteObject(b), DeleteObject(f), DeleteObject(GetStockObject(BLACK_PEN)));
    printf("wrong dc %d %d %d\n", SetTextColor((HDC)0x1234, 0) == CLR_INVALID, LineTo((HDC)0x1234, 1, 1), SelectObject(dc, (HGDIOBJ)0x1234) == 0);
    printf("caps %d %d %d\n", GetDeviceCaps(dc, BITSPIXEL), GetDeviceCaps(dc, PLANES), GetDeviceCaps(dc, LOGPIXELSX));
    printf("nearest %06lx colour %06lx then %06lx\n", GetNearestColor(dc, RGB(1, 2, 3)), SetTextColor(dc, RGB(4, 5, 6)), SetTextColor(dc, 0));
}

static void words(void) {
    RECT r = { 0, 0, 200, 100 }, box;
    SIZE a, b, ab;
    int i, dark = 0, away = 0, h;
    TEXTMETRICA t;
    HFONT f = CreateFontA(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, 0, 0, 0, NONANTIALIASED_QUALITY, 0, "Arial");
    HGDIOBJ was = SelectObject(dc, f);
    GetTextMetricsA(dc, &t);
    GetTextExtentPoint32A(dc, "Hallo", 5, &a);
    GetTextExtentPoint32A(dc, " Welt", 5, &b);
    GetTextExtentPoint32A(dc, "Hallo Welt", 10, &ab);
    printf("text adds up %d tall %d\n", ab.cx == a.cx + b.cx, a.cy == t.tmHeight);
    box = r;
    h = DrawTextA(dc, "one\ntwo\r\nthree", -1, &box, DT_CALCRECT);
    printf("three lines %d wide %d left %ld top %ld\n", h == 3 * t.tmHeight && box.bottom == h, box.right > 0 && box.right < 60, box.left, box.top);
    box = r;
    h = DrawTextA(dc, "one\ntwo", -1, &box, DT_CALCRECT | DT_SINGLELINE);
    printf("one line %d\n", h == t.tmHeight);
    GetTextExtentPoint32A(dc, "wrap", 4, &a);
    SetRect(&box, 0, 0, a.cx + 4, 5);
    h = DrawTextA(dc, "wrap wrap wrap", -1, &box, DT_CALCRECT | DT_WORDBREAK);
    printf("wrapped %ld wide enough %d\n", h / t.tmHeight, box.right >= a.cx && box.right <= a.cx + 4);
    SetRect(&box, 0, 0, W, H);
    h = DrawTextA(dc, "&Ab", -1, &box, DT_SINGLELINE | DT_CALCRECT);
    GetTextExtentPoint32A(dc, "Ab", 2, &a);
    printf("the ampersand is no letter %d", box.right == a.cx);
    SetRect(&box, 0, 0, W, H);
    DrawTextA(dc, "&Ab", -1, &box, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    printf(" but can be %d\n", box.right > a.cx);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 0, 0));
    printf("TextOut %d", TextOutA(dc, 5, 5, "H", 1));
    GdiFlush();
    GetTextExtentPoint32A(dc, "H", 1, &a);
    for (i = 0; i < W * H; ++i) {
        const int x = i % W, y = i / W;
        if ((bits[i] & 0xFFFFFF) == 0xFFFFFF) continue;
        ++dark;
        away += x < 4 || x > 5 + a.cx || y < 5 || y >= 5 + t.tmHeight;
    }
    printf(" some %d away %d\n", dark > 10 && dark < 120, away);

    clean();
    SetBkMode(dc, OPAQUE);
    SetBkColor(dc, RGB(0, 0, 255));
    SetTextColor(dc, RGB(0, 0, 255));
    SetTextAlign(dc, TA_RIGHT | TA_BOTTOM);
    TextOutA(dc, 30, 20, "H", 1);
    GdiFlush();
    for (i = dark = 0; i < W * H; ++i) dark += (bits[i] & 0xFFFFFF) == 0xFF;
    printf("a full box %d corner %c %c\n", dark == a.cx * a.cy, sign(bits[19 * W + 29]), sign(bits[20 * W + 30]));
    clean();
    SetTextAlign(dc, TA_UPDATECP);
    SetBkColor(dc, RGB(255, 255, 255));
    MoveToEx(dc, 3, 3, 0);
    TextOutA(dc, 0, 0, "HH", 2);
    {
        POINT p;
        GetCurrentPositionEx(dc, &p);
        printf("moved by %d %ld\n", p.x == 3 + 2 * a.cx, p.y);
    }
    clean();
    SetTextAlign(dc, 0);
    SetTextColor(dc, 0);
    SelectObject(dc, was);
    DeleteObject(f);
}

int main(void) {
    HGDIOBJ old;
    setvbuf(stdout, 0, _IOFBF, 4096);
    dc = CreateCompatibleDC(0);
    sheet = make(dc, W, H, 32, (void **)&bits);
    old = SelectObject(dc, sheet);
    printf("ready %d %d\n", dc != 0, old != 0);
    clean();
    rectangles();
    lines();
    shapes();
    curves();
    copies();
    depths();
    pixels();
    regions();
    places();
    objects();
    words();
    SelectObject(dc, old);
    printf("over %d %d again %d\n", DeleteDC(dc), DeleteObject(sheet), DeleteDC(dc));
    printf("drawing done pictures=%d\n", pictures);
    fflush(stdout);
    return 3;
}
