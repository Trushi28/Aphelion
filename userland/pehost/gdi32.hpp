#pragma once
#include "dib.hpp"

namespace pehost::gui {

struct Screen {
    i32 w = 1024, h = 720;
    i32 scale = 100;
    bool aware = false;
    bool asked = false;
};
inline Screen g_screen;

inline i32 dots_per_inch() { return g_screen.aware ? 96 * g_screen.scale / 100 : 96; }

struct Wide {
    u16* at = nullptr;
    u32 count = 0;
    bool none = false;

    explicit Wide(const char* text, i32 n = -1) {
        if (!text) {
            none = true;
            return;
        }
        const u64 bytes = n >= 0 ? static_cast<u64>(n) : detail::text_length(text);
        at = static_cast<u16*>(take((bytes + 1) * 2));
        if (!at) return;
        const i64 got = codec::utf8_to_utf16(reinterpret_cast<const u8*>(text), bytes, at, bytes, false);
        count = got > 0 ? static_cast<u32>(got) : 0;
        at[count] = 0;
    }
    Wide(const Wide&) = delete;
    Wide& operator=(const Wide&) = delete;
    ~Wide() { give(at); }
    operator const u16*() const { return at; }
};

inline const u16* lit(const char16_t* t) { return reinterpret_cast<const u16*>(t); }

inline u32 length_of(const u16* t) {
    u32 n = 0;
    while (t && t[n]) ++n;
    return n;
}

inline u32 to_bytes(const u16* text, u32 n, char* out, u32 room) {
    if (room == 0) return 0;
    const i64 got = codec::utf16_to_utf8(text, n, reinterpret_cast<u8*>(out), room - 1, false);
    if (got >= 0) {
        out[got] = 0;
        return static_cast<u32>(got);
    }
    u32 at = 0;
    for (u32 i = 0, k = 0; i < n; i += k) {
        (void)letter_at(text, n, i, &k);
        u8 one[4];
        const i64 bytes = codec::utf16_to_utf8(text + i, k, one, 4, false);
        if (bytes <= 0 || at + static_cast<u32>(bytes) >= room) break;
        for (i64 b = 0; b < bytes; ++b) out[at++] = static_cast<char>(one[b]);
    }
    out[at] = 0;
    return at;
}

inline i32 fail(u32 error) {
    set_last_error(error);
    return 0;
}

constexpr u32 ERROR_BAD_HANDLE = 6, ERROR_BAD_ARGUMENT = 87, ERROR_NO_MEMORY = 8;

inline Dc* need_dc(uptr h) {
    Dc* d = dc_of(h);
    if (!d) set_last_error(ERROR_BAD_HANDLE);
    return d;
}

struct LogFontA {
    i32 numbers[5];
    u8 bytes[8];
    char name[32];
};
static_assert(sizeof(LogFontA) == 60);

inline LogFont widened(const LogFontA& a) {
    LogFont f{};
    __builtin_memcpy(static_cast<void*>(&f), &a, 28);
    u32 n = 0;
    while (n < 32 && a.name[n]) ++n;
    const Wide name(a.name, static_cast<i32>(n));
    for (u32 i = 0; i < name.count && i < 31; ++i) f.name[i] = name.at[i];
    return f;
}
inline LogFontA narrowed(const LogFont& f) {
    LogFontA a{};
    __builtin_memcpy(static_cast<void*>(&a), &f, 28);
    (void)to_bytes(f.name, length_of(f.name), a.name, 32);
    return a;
}

struct TextMetrics {
    i32 height, ascent, descent, internal, external, average, widest, weight, overhang, aspect_x, aspect_y;
};
struct TextMetricsW {
    TextMetrics m;
    u16 first, last, none, gap;
    u8 italic, underlined, struck, pitch, charset;
};
struct TextMetricsA {
    TextMetrics m;
    u8 first, last, none, gap;
    u8 italic, underlined, struck, pitch, charset;
};
static_assert(sizeof(TextMetricsW) == 60 && sizeof(TextMetricsA) == 56);

inline TextMetrics text_metrics(const Dc& d) {
    const LogFont& f = log_font(d);
    const Metrics m = metrics_of(style_of(&d, f));
    const i32 high = log_h(d, m.ascent + m.descent), up = log_h(d, m.ascent);
    const auto plain = [](i32 v) { return v < 0 ? -v : v; };
    return { plain(high), plain(up), plain(high) - plain(up), plain(log_h(d, m.ascent + m.descent - m.em)), 0, plain(log_w(d, m.average)), plain(log_w(d, m.widest)), f.weight >= 600 ? 700 : 400, 0, 96, 96 };
}
inline u8 pitch_of_font(const LogFont& f) { return even_font(f) ? 0x36 : 0x27; }

inline void face_name(const LogFont& f, u16* out) {
    const char* const name = even_font(f) ? "Courier New" : "Segoe UI";
    u32 n = 0;
    if (f.name[0]) {
        for (; n < 31 && f.name[n]; ++n) out[n] = f.name[n];
    } else {
        for (; name[n]; ++n) out[n] = static_cast<u8>(name[n]);
    }
    out[n] = 0;
}

inline u32 object_facts(Thing& t, i32 size, void* out, bool narrow) {
    alignas(8) u8 facts[128] = {};
    u32 n = 0;
    const auto put = [&](const void* v, u32 bytes) {
        __builtin_memcpy(facts + n, v, bytes);
        n += bytes;
    };
    const auto number = [&](u32 v) { put(&v, 4); };
    const auto pointer = [&](uptr v) {
        n = (n + sizeof(uptr) - 1) & ~static_cast<u32>(sizeof(uptr) - 1);
        put(&v, sizeof(uptr));
    };
    switch (t.kind) {
        case PEN: {
            const Pen& p = static_cast<Pen&>(t);
            number(p.style);
            number(static_cast<u32>(p.width));
            number(0);
            number(p.colour);
            break;
        }
        case BRUSH: {
            const Brush& b = static_cast<Brush&>(t);
            number(b.style);
            number(b.colour);
            pointer(b.hatch);
            break;
        }
        case FONT: {
            const LogFont& f = static_cast<Font&>(t).log;
            if (narrow) {
                const LogFontA a = narrowed(f);
                put(&a, sizeof(a));
            } else {
                put(&f, sizeof(f));
            }
            if (out && size > 0 && static_cast<u32>(size) < n) n = static_cast<u32>(size);
            break;
        }
        case PALETTE: {
            const u16 count = static_cast<u16>(static_cast<Palette&>(t).count);
            put(&count, 2);
            break;
        }
        case BITMAP: {
            const Bitmap& b = static_cast<Bitmap&>(t);
            const i64 pitch = b.board.pitch < 0 ? -b.board.pitch : b.board.pitch;
            number(0);
            number(static_cast<u32>(b.board.w));
            number(static_cast<u32>(b.board.h));
            number(static_cast<u32>(b.section ? pitch : pitch_of(b.board.w, b.board.depth, 2)));
            const u16 shape[2] = { 1, b.board.depth };
            put(shape, 4);
            u8* const bits = b.board.pitch < 0 ? b.board.row(b.board.h - 1) : b.board.top;
            pointer(b.section ? reinterpret_cast<uptr>(bits) : 0);
            if (!b.section || size < static_cast<i32>(n + 40)) break;
            const InfoHeader h{ 40, b.board.w, b.upright ? b.board.h : -b.board.h, 1, b.board.depth, b.compression, static_cast<u32>(b.bytes), 0, 0, b.board.depth <= 8 ? 1u << b.board.depth : 0, 0 };
            put(&h, sizeof(h));
            for (u32 i = 0; i < 3; ++i) number(b.compression == BI_BITFIELDS ? b.board.part[i].mask : 0);
            pointer(0);
            number(0);
            break;
        }
        default: return 0;
    }
    if (!out) return n;
    if (size < static_cast<i32>(n)) return 0;
    __builtin_memcpy(out, facts, n);
    return n;
}

inline bool wear(Dc& d, uptr h, uptr* old) {
    Thing* t = g_things.find(h);
    if (!t) return false;
    uptr* slot = nullptr;
    switch (t->kind) {
        case PEN: slot = &d.s.pen; break;
        case BRUSH: slot = &d.s.brush; break;
        case FONT: slot = &d.s.font; break;
        case BITMAP: {
            Bitmap* b = static_cast<Bitmap*>(t);
            if (d.kind != MEMORY_DC || (b->worn_by && b->worn_by != d.self)) return false;
            if (Bitmap* was = bitmap_of(d.s.bitmap)) was->worn_by = 0;
            *old = d.s.bitmap;
            use(h);
            if (*old != h) wear_bitmap(d, *b);
            if (!b->stock) b->worn_by = d.self;
            unuse(*old);
            return true;
        }
        default: return false;
    }
    *old = *slot;
    use(h);
    *slot = h;
    unuse(*old);
    return true;
}

inline void new_clip(Dc& d) {
    if (d.s.clipped) return;
    d.s.clipped = true;
    const Rect b = d.visible.box();
    (void)d.s.clip.set(Rect{ 0, 0, most(d.size.w, b.right), most(d.size.h, b.bottom) }.moved(-d.origin.x, -d.origin.y));
}

inline void set_mapping(Dc& d, u32 mode) {
    d.s.mapping = mode;
    const i32 w = g_screen.w, h = g_screen.h, mw = scaled(w, 254, 960), mh = scaled(h, 254, 960);
    switch (mode) {
        case MM_TEXT: d.s.window_size = d.s.view_size = { 1, 1 }; break;
        case MM_LOMETRIC: case MM_ISOTROPIC: d.s.window_size = { mw * 10, mh * 10 }; d.s.view_size = { w, -h }; break;
        case MM_HIMETRIC: d.s.window_size = { mw * 100, mh * 100 }; d.s.view_size = { w, -h }; break;
        case MM_LOENGLISH: d.s.window_size = { scaled(w, 100, 96), scaled(h, 100, 96) }; d.s.view_size = { w, -h }; break;
        case MM_HIENGLISH: d.s.window_size = { scaled(w, 1000, 96), scaled(h, 1000, 96) }; d.s.view_size = { w, -h }; break;
        case MM_TWIPS: d.s.window_size = { scaled(w, 1440, 96), scaled(h, 1440, 96) }; d.s.view_size = { w, -h }; break;
        default: break;
    }
}

inline void even_scale(Dc& d) {
    if (d.s.mapping != MM_ISOTROPIC || !d.s.window_size.w || !d.s.window_size.h) return;
    const auto plain = [](i64 v) { return v < 0 ? -v : v; };
    const i64 x = plain(static_cast<i64>(d.s.view_size.w) * d.s.window_size.h), y = plain(static_cast<i64>(d.s.view_size.h) * d.s.window_size.w);
    if (x > y) d.s.view_size.w = static_cast<i32>(plain(static_cast<i64>(d.s.view_size.h) * d.s.window_size.w / d.s.window_size.h)) * (d.s.view_size.w < 0 ? -1 : 1);
    else if (y > x) d.s.view_size.h = static_cast<i32>(plain(static_cast<i64>(d.s.view_size.w) * d.s.window_size.h / d.s.window_size.w)) * (d.s.view_size.h < 0 ? -1 : 1);
}

inline Rect shape_rect(const Dc& d, i32 l, i32 t, i32 r, i32 b) { return board_rect(d, l, t, r, b); }

inline bool points_of(const Dc& d, const Point* p, u32 n, List<Point>& out) {
    if (!out.reserve(out.count + n)) return false;
    for (u32 i = 0; i < n; ++i) out.at[out.count++] = spot(d, p[i].x, p[i].y);
    return true;
}

inline void bend(List<Point>& out, const Point& a, const Point& b, const Point& c, const Point& e) {
    const f32 ax = static_cast<f32>(a.x), ay = static_cast<f32>(a.y), bx = static_cast<f32>(b.x), by = static_cast<f32>(b.y), cx = static_cast<f32>(c.x), cy = static_cast<f32>(c.y),
              ex = static_cast<f32>(e.x), ey = static_cast<f32>(e.y);
    const f32 dx1 = ax - 2 * bx + cx, dy1 = ay - 2 * by + cy, dx2 = bx - 2 * cx + ex, dy2 = by - 2 * cy + ey;
    const f32 far1 = root(dx1 * dx1 + dy1 * dy1), far2 = root(dx2 * dx2 + dy2 * dy2), far = far1 > far2 ? far1 : far2;
    const i32 n = within(ceil_of(root(far * 0.75f / 0.25f)), 1, 200);
    for (i32 i = 1; i <= n; ++i) {
        const f32 t = static_cast<f32>(i) / static_cast<f32>(n), u = 1 - t;
        const f32 p = u * u * u, q = 3 * u * u * t, r = 3 * u * t * t, s = t * t * t;
        (void)out.push(i == n ? e : Point{ round_of(p * ax + q * bx + r * cx + s * ex), round_of(p * ay + q * by + r * cy + s * ey) });
    }
}

inline Blit view_of(const Dc& from, i32 x, i32 y, i32 w, i32 h, const Dc& to) {
    const Point p = spot(from, x, y);
    Blit b{ &from.board, p.x, p.y, dev_w(from, w), dev_h(from, h), false, rgb_of(to.s.ink), rgb_of(to.s.paper) };
    b.two_tone = from.board.depth == 1 && to.board.depth != 1;
    b.back = rgb_of(from.s.paper);
    return b;
}

}

namespace pehost::win32 {

using namespace gui;

#define GDI(type) PEHOST_WINAPI inline type

GDI(uptr) GetStockObject(i32 which) {
    Hold hold;
    prepare_kit();
    return which >= 0 && which < static_cast<i32>(STOCK) && which != 9 ? g_kit.stock[which] : 0;
}
GDI(uptr) CreateSolidBrush(u32 colour) { Hold hold; return make_brush(BS_SOLID, colour, 0); }
GDI(uptr) CreateHatchBrush(i32 hatch, u32 colour) { Hold hold; return hatch < 0 || hatch > 5 ? 0 : make_brush(BS_HATCHED, colour, static_cast<u32>(hatch)); }
GDI(uptr) CreatePatternBrush(uptr bitmap) {
    Hold hold;
    const Bitmap* from = bitmap_of(bitmap);
    if (!from) return 0;
    Bitmap* tile = copy_of(*from);
    const uptr b = tile ? make_brush(BS_PATTERN, 0, 0) : 0;
    if (b) brush_of(b)->tile = tile;
    else if (tile) destroy(tile);
    return b;
}
GDI(uptr) CreateDIBPatternBrushPt(const void* packed, u32 usage) {
    Hold hold;
    Picture head;
    if (!read_picture_head(packed, usage, &head)) return 0;
    Given g;
    if (!g.open(packed, static_cast<const u8*>(packed) + head.head_bytes, usage)) return 0;
    Bitmap* tile = make_bitmap(g.board.w, g.board.h, 32);
    if (!tile) return 0;
    convert(g.board, 0, 0, tile->board, 0, 0, g.board.w, g.board.h);
    const uptr b = make_brush(BS_DIBPATTERNPT, 0, 0);
    if (b) brush_of(b)->tile = tile;
    else destroy(tile);
    return b;
}
struct BrushFacts {
    u32 style, colour;
    uptr hatch;
};
GDI(uptr) CreateBrushIndirect(const BrushFacts* b) {
    if (!b) return 0;
    if (b->style == BS_PATTERN) return CreatePatternBrush(b->hatch);
    if (b->style == BS_DIBPATTERNPT) return CreateDIBPatternBrushPt(reinterpret_cast<const void*>(b->hatch), b->colour);
    Hold hold;
    return b->style <= BS_HATCHED ? make_brush(b->style, b->colour, static_cast<u32>(b->hatch)) : 0;
}
GDI(uptr) GetSysColorBrush(i32 which) {
    Hold hold;
    prepare_kit();
    return which >= 0 && which < static_cast<i32>(SYSTEM_COLOURS) ? g_kit.system[which] : 0;
}
GDI(u32) GetSysColor(i32 which) { return which >= 0 && which < static_cast<i32>(SYSTEM_COLOURS) ? rgb_of(SYSTEM_RGB[which]) : 0; }
GDI(uptr) CreatePen(i32 style, i32 width, u32 colour) {
    Hold hold;
    prepare_kit();
    if (style == static_cast<i32>(PS_NULL)) return g_kit.stock[8];
    return make_pen(style < 0 || style > 6 ? PS_SOLID : static_cast<u32>(style), width, colour);
}
struct PenFacts {
    u32 style;
    Point width;
    u32 colour;
};
GDI(uptr) CreatePenIndirect(const PenFacts* p) { return p ? CreatePen(static_cast<i32>(p->style), p->width.x, p->colour) : 0; }
GDI(uptr) ExtCreatePen(u32 style, u32 width, const BrushFacts* b, u32, const u32*) { return b ? CreatePen(static_cast<i32>(style & 15), static_cast<i32>(width), b->colour) : 0; }
GDI(uptr) CreateFontIndirectW(const LogFont* f) {
    Hold hold;
    return f ? make_font(*f) : 0;
}
GDI(uptr) CreateFontIndirectA(const LogFontA* a) {
    if (!a) return 0;
    const LogFont f = widened(*a);
    return CreateFontIndirectW(&f);
}
GDI(uptr) CreateFontW(i32 h, i32 w, i32 e, i32 o, i32 weight, u32 italic, u32 underline, u32 struck, u32 charset, u32 out, u32 clip, u32 quality, u32 pitch, const u16* name) {
    LogFont f{ h, w, e, o, weight, italic != 0, underline != 0, struck != 0, static_cast<u8>(charset), static_cast<u8>(out), static_cast<u8>(clip), static_cast<u8>(quality), static_cast<u8>(pitch), {} };
    for (u32 i = 0; name && name[i] && i < 31; ++i) f.name[i] = name[i];
    return CreateFontIndirectW(&f);
}
GDI(uptr) CreateFontA(i32 h, i32 w, i32 e, i32 o, i32 weight, u32 italic, u32 underline, u32 struck, u32 charset, u32 out, u32 clip, u32 quality, u32 pitch, const char* name) {
    return CreateFontW(h, w, e, o, weight, italic, underline, struck, charset, out, clip, quality, pitch, Wide(name));
}

GDI(uptr) CreateBitmap(i32 w, i32 h, u32 planes, u32 depth, const void* bits) {
    Hold hold;
    if (w == 0 || h == 0) {
        prepare_kit();
        return g_kit.stock[9];
    }
    Bitmap* b = planes <= 1 ? make_bitmap(w, h, depth) : nullptr;
    if (!b) return 0;
    if (bits) {
        const i64 pitch = pitch_of(w, depth, 2);
        if (b->board.depth == depth) {
            for (i32 y = 0; y < h; ++y) __builtin_memcpy(b->board.row(y), static_cast<const u8*>(bits) + pitch * y, static_cast<usize>((static_cast<i64>(w) * depth + 7) / 8));
        } else {
            Board from{ static_cast<u8*>(const_cast<void*>(bits)), w, h, pitch, static_cast<u8>(depth), false, 0, nullptr, {} };
            from.usual_masks();
            if (depth == 16) from.set_masks(0xF800, 0x7E0, 0x1F);
            convert(from, 0, 0, b->board, 0, 0, w, h);
        }
    }
    return b->self;
}
struct BitmapFacts {
    i32 type, w, h, pitch;
    u16 planes, depth;
    void* bits;
};
GDI(uptr) CreateBitmapIndirect(const BitmapFacts* b) { return b ? CreateBitmap(b->w, b->h, b->planes, b->depth, b->bits) : 0; }
GDI(uptr) CreateCompatibleBitmap(uptr dc, i32 w, i32 h) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d) return 0;
    const Bitmap* b = make_bitmap(w, h, d->board.depth == 1 ? 1 : 32);
    return b ? b->self : 0;
}
GDI(uptr) CreateDIBSection(uptr, const void* info, u32 usage, void** bits, uptr share, u32 offset) {
    Hold hold;
    const Bitmap* b = make_section(info, usage, bits, share, offset);
    return b ? b->self : static_cast<uptr>(fail(ERROR_BAD_ARGUMENT));
}
GDI(uptr) CreateDIBitmap(uptr dc, const void* head, u32 init, const void* bits, const void* info, u32 usage) {
    Hold hold;
    Picture p;
    if (!read_picture_head(head, 1, &p)) return 0;
    const Dc* d = dc_of(dc);
    Bitmap* b = make_bitmap(p.board.w, p.board.h, d && d->board.depth == 1 ? 1 : 32);
    if (!b) return 0;
    if (init & 4) {
        Given g;
        if (g.open(info, bits, usage)) convert(g.board, 0, 0, b->board, 0, 0, p.board.w, p.board.h);
    }
    return b->self;
}
GDI(i32) SetBitmapDimensionEx(uptr h, i32 x, i32 y, Size* old) {
    Hold hold;
    Bitmap* b = bitmap_of(h);
    if (!b) return 0;
    if (old) *old = b->dimension;
    b->dimension = { x, y };
    return 1;
}
GDI(i32) GetBitmapBits(uptr h, i32 bytes, void* out) {
    Hold hold;
    const Bitmap* b = bitmap_of(h);
    if (!b) return 0;
    const i64 pitch = pitch_of(b->board.w, b->board.depth, 2), all = pitch * b->board.h;
    if (!out) return static_cast<i32>(all);
    i32 done = 0;
    for (i32 y = 0; y < b->board.h && done < bytes; ++y) {
        const i32 n = least(static_cast<i32>(pitch), bytes - done);
        __builtin_memcpy(static_cast<u8*>(out) + done, b->board.row(y), static_cast<u64>(n));
        done += n;
    }
    return done;
}
GDI(i32) SetBitmapBits(uptr h, u32 bytes, const void* in) {
    Hold hold;
    const Bitmap* b = bitmap_of(h);
    if (!b || !in) return 0;
    const i64 pitch = pitch_of(b->board.w, b->board.depth, 2);
    u32 done = 0;
    for (i32 y = 0; y < b->board.h && done < bytes; ++y) {
        const u32 n = static_cast<u32>(pitch) < bytes - done ? static_cast<u32>(pitch) : bytes - done;
        __builtin_memcpy(b->board.row(y), static_cast<const u8*>(in) + done, n);
        done += n;
    }
    return static_cast<i32>(done);
}

GDI(i32) DeleteObject(uptr h) {
    Hold hold;
    Thing* t = g_things.find(h);
    if (!t || t->kind == WINDOW_DC || t->kind == MEMORY_DC) return 0;
    if (t->stock) return 1;
    if (t->uses) {
        if (t->kind == BITMAP) return 0;
        t->doomed = true;
    } else {
        destroy(t);
    }
    return 1;
}
GDI(i32) GetObjectW(uptr h, i32 size, void* out) {
    Hold hold;
    Thing* t = g_things.find(h);
    return t ? static_cast<i32>(object_facts(*t, size, out, false)) : fail(ERROR_BAD_HANDLE);
}
GDI(i32) GetObjectA(uptr h, i32 size, void* out) {
    Hold hold;
    Thing* t = g_things.find(h);
    return t ? static_cast<i32>(object_facts(*t, size, out, true)) : fail(ERROR_BAD_HANDLE);
}
GDI(u32) GetObjectType(uptr h) {
    Hold hold;
    const Thing* t = g_things.find(h);
    return t ? t->kind : static_cast<u32>(fail(ERROR_BAD_HANDLE));
}

GDI(uptr) CreateCompatibleDC(uptr dc) {
    Hold hold;
    if (dc && !need_dc(dc)) return 0;
    const Dc* d = memory_dc();
    return d ? d->self : 0;
}
GDI(uptr) CreateDCW(const u16*, const u16*, const u16*, const void*) { return CreateCompatibleDC(0); }
GDI(uptr) CreateDCA(const char*, const char*, const char*, const void*) { return CreateCompatibleDC(0); }
GDI(uptr) CreateICW(const u16*, const u16*, const u16*, const void*) { return CreateCompatibleDC(0); }
GDI(uptr) CreateICA(const char*, const char*, const char*, const void*) { return CreateCompatibleDC(0); }
GDI(i32) DeleteDC(uptr dc) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || d->kind != MEMORY_DC) return 0;
    destroy(d);
    return 1;
}
GDI(i32) SaveDC(uptr dc) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    State copy = d->s;
    copy.clip = Region{};
    (void)copy.clip.copy(d->s.clip);
    if (!d->saved.push(copy)) return 0;
    for (uptr h : { d->s.pen, d->s.brush, d->s.font, d->s.bitmap }) use(h);
    return static_cast<i32>(d->saved.count);
}
GDI(i32) RestoreDC(uptr dc, i32 level) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    const i32 to = level < 0 ? static_cast<i32>(d->saved.count) + level + 1 : level;
    if (to < 1 || to > static_cast<i32>(d->saved.count)) return 0;
    while (static_cast<i32>(d->saved.count) >= to) {
        State old = d->saved.last();
        --d->saved.count;
        const uptr was = d->s.bitmap;
        if (old.bitmap != was) {
            if (Bitmap* b = bitmap_of(was)) b->worn_by = 0;
            if (Bitmap* b = bitmap_of(old.bitmap)) {
                wear_bitmap(*d, *b);
                if (!b->stock) b->worn_by = d->self;
            }
        }
        for (uptr h : { d->s.pen, d->s.brush, d->s.font, was }) unuse(h);
        d->s.clip.drop();
        d->s = old;
    }
    d->stale = true;
    return 1;
}
GDI(i32) SelectClipRgn(uptr dc, uptr region);
GDI(uptr) SelectObject(uptr dc, uptr h) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    if (region_of(h)) return static_cast<uptr>(SelectClipRgn(dc, h));
    uptr old = 0;
    return wear(*d, h, &old) ? old : 0;
}
GDI(uptr) GetCurrentObject(uptr dc, u32 type) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d) return 0;
    return type == PEN ? d->s.pen : type == BRUSH ? d->s.brush : type == FONT ? d->s.font : type == BITMAP ? d->s.bitmap : type == PALETTE ? d->s.palette : 0;
}
GDI(i32) CancelDC(uptr dc) { Hold hold; return need_dc(dc) != nullptr; }
GDI(i32) GdiFlush() { return 1; }
GDI(u32) GdiSetBatchLimit(u32) { return 1; }

GDI(i32) GetDeviceCaps(uptr dc, i32 what) {
    Hold hold;
    if (!need_dc(dc)) return 0;
    switch (what) {
        case 0: return 0x4000;
        case 2: case 14: case 36: return 1;
        case 4: return scaled(g_screen.w, 254, 960);
        case 6: return scaled(g_screen.h, 254, 960);
        case 8: case 118: return g_screen.w;
        case 10: case 117: return g_screen.h;
        case 12: return 32;
        case 16: case 18: case 24: return -1;
        case 28: return 511;
        case 30: return 254;
        case 32: return 255;
        case 34: return 0x7807;
        case 38: return 0x7E99;
        case 40: case 42: return 36;
        case 44: return 51;
        case 45: return 15;
        case 88: case 90: return dots_per_inch();
        case 106: return 20;
        case 108: return 24;
        case 116: return 60;
        default: return 0;
    }
}

#define GDI_NUMBER(set, get, field, type, allowed, wrong)            \
    GDI(type) set(uptr dc, type v) {                                 \
        Hold hold;                                                   \
        Dc* d = need_dc(dc);                                         \
        if (!d || !(allowed)) return static_cast<type>(wrong);       \
        const type old = static_cast<type>(d->s.field);              \
        d->s.field = static_cast<decltype(d->s.field)>(v);           \
        return old;                                                  \
    }                                                                \
    GDI(type) get(uptr dc) {                                         \
        Hold hold;                                                   \
        const Dc* d = need_dc(dc);                                   \
        return static_cast<type>(d ? static_cast<type>(d->s.field) : static_cast<type>(wrong)); \
    }
GDI_NUMBER(SetTextColor, GetTextColor, ink, u32, true, CLR_INVALID)
GDI_NUMBER(SetBkColor, GetBkColor, paper, u32, true, CLR_INVALID)
GDI_NUMBER(SetBkMode, GetBkMode, back, i32, v == 1 || v == 2, 0)
GDI_NUMBER(SetROP2, GetROP2, rop, i32, v >= 1 && v <= 16, 0)
GDI_NUMBER(SetPolyFillMode, GetPolyFillMode, fill, i32, v == 1 || v == 2, 0)
GDI_NUMBER(SetStretchBltMode, GetStretchBltMode, stretch, i32, v >= 1 && v <= 4, 0)
GDI_NUMBER(SetTextAlign, GetTextAlign, align, u32, true, CLR_INVALID)
GDI_NUMBER(SetTextCharacterExtra, GetTextCharacterExtra, extra, i32, true, 0x80000000u)
GDI_NUMBER(SetArcDirection, GetArcDirection, arc_way, i32, v == 1 || v == 2, 0)
GDI_NUMBER(SetLayout, GetLayout, layout, u32, true, CLR_INVALID)
GDI_NUMBER(SetDCBrushColor, GetDCBrushColor, brush_colour, u32, true, CLR_INVALID)
GDI_NUMBER(SetDCPenColor, GetDCPenColor, pen_colour, u32, true, CLR_INVALID)
#undef GDI_NUMBER
GDI(u32) SetMapperFlags(uptr, u32) { return 0; }
GDI(i32) SetGraphicsMode(uptr dc, i32 mode) { Hold hold; return need_dc(dc) && (mode == 1 || mode == 2) ? 1 : 0; }
GDI(i32) GetGraphicsMode(uptr dc) { Hold hold; return need_dc(dc) ? 1 : 0; }
GDI(i32) SetTextJustification(uptr dc, i32 extra, i32 count) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    d->s.break_extra = extra;
    d->s.break_count = count;
    return 1;
}
GDI(i32) SetBrushOrgEx(uptr dc, i32 x, i32 y, Point* old) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    if (old) *old = d->s.brush_origin;
    d->s.brush_origin = { x, y };
    return 1;
}
GDI(i32) GetBrushOrgEx(uptr dc, Point* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (d && out) *out = d->s.brush_origin;
    return d && out;
}

GDI(i32) SetMapMode(uptr dc, i32 mode) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || mode < 1 || mode > 8) return 0;
    const i32 old = static_cast<i32>(d->s.mapping);
    if (mode != old || mode == static_cast<i32>(MM_ISOTROPIC)) set_mapping(*d, static_cast<u32>(mode));
    return old;
}
GDI(i32) GetMapMode(uptr dc) { Hold hold; const Dc* d = need_dc(dc); return d ? static_cast<i32>(d->s.mapping) : 0; }
#define GDI_PLACE(set, get, move, field)                                             \
    GDI(i32) set(uptr dc, i32 x, i32 y, Point* old) {                                \
        Hold hold;                                                                   \
        Dc* d = need_dc(dc);                                                         \
        if (!d) return 0;                                                            \
        if (old) *old = d->s.field;                                                  \
        d->s.field = { x, y };                                                       \
        return 1;                                                                    \
    }                                                                                \
    GDI(i32) move(uptr dc, i32 x, i32 y, Point* old) {                               \
        Hold hold;                                                                   \
        Dc* d = need_dc(dc);                                                         \
        if (!d) return 0;                                                            \
        if (old) *old = d->s.field;                                                  \
        d->s.field = { d->s.field.x + x, d->s.field.y + y };                         \
        return 1;                                                                    \
    }                                                                                \
    GDI(i32) get(uptr dc, Point* out) {                                              \
        Hold hold;                                                                   \
        const Dc* d = need_dc(dc);                                                   \
        if (d && out) *out = d->s.field;                                             \
        return d && out;                                                             \
    }
GDI_PLACE(SetWindowOrgEx, GetWindowOrgEx, OffsetWindowOrgEx, window)
GDI_PLACE(SetViewportOrgEx, GetViewportOrgEx, OffsetViewportOrgEx, view)
#undef GDI_PLACE
#define GDI_EXTENT(set, get, field)                                                  \
    GDI(i32) set(uptr dc, i32 x, i32 y, Size* old) {                                 \
        Hold hold;                                                                   \
        Dc* d = need_dc(dc);                                                         \
        if (!d) return 0;                                                            \
        if (old) *old = d->s.field;                                                  \
        if (d->s.mapping < MM_ISOTROPIC) return 1;                                   \
        if (x == 0 || y == 0) return 0;                                              \
        d->s.field = { x, y };                                                       \
        even_scale(*d);                                                              \
        return 1;                                                                    \
    }                                                                                \
    GDI(i32) get(uptr dc, Size* out) {                                               \
        Hold hold;                                                                   \
        const Dc* d = need_dc(dc);                                                   \
        if (d && out) *out = d->s.field;                                             \
        return d && out;                                                             \
    }
GDI_EXTENT(SetWindowExtEx, GetWindowExtEx, window_size)
GDI_EXTENT(SetViewportExtEx, GetViewportExtEx, view_size)
#undef GDI_EXTENT
GDI(i32) LPtoDP(uptr dc, Point* p, i32 n) {
    Hold hold;
    const Dc* d = need_dc(dc);
    for (i32 i = 0; d && i < n; ++i) p[i] = { dev_x(*d, p[i].x), dev_y(*d, p[i].y) };
    return d != nullptr;
}
GDI(i32) DPtoLP(uptr dc, Point* p, i32 n) {
    Hold hold;
    const Dc* d = need_dc(dc);
    for (i32 i = 0; d && i < n; ++i) p[i] = { log_x(*d, p[i].x), log_y(*d, p[i].y) };
    return d != nullptr;
}
GDI(i32) MoveToEx(uptr dc, i32 x, i32 y, Point* old) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    if (old) *old = d->s.at;
    d->s.at = { x, y };
    return 1;
}
GDI(i32) GetCurrentPositionEx(uptr dc, Point* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (d && out) *out = d->s.at;
    return d && out;
}

GDI(uptr) CreateRectRgn(i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    RegionThing* g = made<RegionThing>(REGION);
    if (!g) return 0;
    (void)g->region.set({ least(l, r), least(t, b), most(l, r), most(t, b) });
    return g->self;
}
GDI(uptr) CreateRectRgnIndirect(const Rect* r) { return r ? CreateRectRgn(r->left, r->top, r->right, r->bottom) : 0; }
GDI(uptr) CreateRoundRectRgn(i32 l, i32 t, i32 r, i32 b, i32 w, i32 h) {
    Hold hold;
    RegionThing* g = made<RegionThing>(REGION);
    if (!g) return 0;
    round_region(g->region, { least(l, r), least(t, b), most(l, r) - 1, most(t, b) - 1 }, w < 0 ? -w : w, h < 0 ? -h : h);
    return g->self;
}
GDI(uptr) CreateEllipticRgn(i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    RegionThing* g = made<RegionThing>(REGION);
    if (!g) return 0;
    const Rect box = { least(l, r), least(t, b), most(l, r) - 1, most(t, b) - 1 };
    round_region(g->region, box, box.w(), box.h());
    return g->self;
}
GDI(uptr) CreateEllipticRgnIndirect(const Rect* r) { return r ? CreateEllipticRgn(r->left, r->top, r->right, r->bottom) : 0; }
GDI(uptr) CreatePolygonRgn(const Point* p, i32 n, i32 mode) {
    Hold hold;
    RegionThing* g = p && n > 0 && (mode == 1 || mode == 2) ? made<RegionThing>(REGION) : nullptr;
    if (!g) return 0;
    (void)polygon_region(g->region, p, &n, 1, static_cast<u32>(mode));
    return g->self;
}
GDI(i32) SetRectRgn(uptr h, i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    Region* g = region_of(h);
    return g && g->set({ least(l, r), least(t, b), most(l, r), most(t, b) });
}
GDI(i32) CombineRgn(uptr to, uptr a, uptr b, i32 how) {
    Hold hold;
    Region *out = region_of(to), *p = region_of(a), *q = region_of(b);
    if (!out || !p || (how != 5 && !q)) return fail(ERROR_BAD_HANDLE);
    bool fine = false;
    switch (how) {
        case 1: fine = mix(*out, *p, *q, Mix::And); break;
        case 2: fine = mix(*out, *p, *q, Mix::Or); break;
        case 3: fine = mix(*out, *p, *q, Mix::Xor); break;
        case 4: fine = mix(*out, *p, *q, Mix::Less); break;
        case 5: fine = out->copy(*p); break;
        default: return fail(ERROR_BAD_ARGUMENT);
    }
    return fine ? out->kind() : REGION_ERROR;
}
GDI(i32) EqualRgn(uptr a, uptr b) {
    Hold hold;
    const Region *p = region_of(a), *q = region_of(b);
    return p && q && p->same(*q);
}
GDI(i32) OffsetRgn(uptr h, i32 x, i32 y) {
    Hold hold;
    Region* g = region_of(h);
    if (!g) return REGION_ERROR;
    g->move(x, y);
    return g->kind();
}
GDI(i32) GetRgnBox(uptr h, Rect* out) {
    Hold hold;
    const Region* g = region_of(h);
    if (!g || !out) return REGION_ERROR;
    *out = g->box();
    return g->kind();
}
GDI(i32) PtInRegion(uptr h, i32 x, i32 y) { Hold hold; const Region* g = region_of(h); return g && g->holds(x, y); }
GDI(i32) RectInRegion(uptr h, const Rect* r) { Hold hold; const Region* g = region_of(h); return g && r && g->meets(*r); }
struct RegionData {
    u32 size, type, count, bytes;
    Rect box;
};
GDI(u32) GetRegionData(uptr h, u32 size, void* out) {
    Hold hold;
    const Region* g = region_of(h);
    if (!g) return 0;
    const u32 need = static_cast<u32>(sizeof(RegionData)) + g->parts.count * 16;
    if (!out || size < need) return need;
    const RegionData head{ sizeof(RegionData), 1, g->parts.count, g->parts.count * 16, g->box() };
    __builtin_memcpy(out, &head, sizeof(head));
    if (g->parts.count) __builtin_memcpy(static_cast<u8*>(out) + sizeof(head), g->parts.at, g->parts.count * 16);
    return need;
}
GDI(uptr) ExtCreateRegion(const void*, u32 size, const RegionData* data) {
    Hold hold;
    if (!data || size < sizeof(RegionData) || data->count > (size - sizeof(RegionData)) / 16) return 0;
    RegionThing* g = made<RegionThing>(REGION);
    const Rect* r = reinterpret_cast<const Rect*>(data + 1);
    for (u32 i = 0; g && i < data->count; ++i) (void)add(g->region, r[i]);
    return g ? g->self : 0;
}

GDI(i32) ExtSelectClipRgn(uptr dc, uptr region, i32 how) {
    Hold hold;
    Dc* d = need_dc(dc);
    const Region* g = region_of(region);
    if (!d || (region && !g) || (!g && how != 5)) return REGION_ERROR;
    d->stale = true;
    if (!g) {
        d->s.clipped = false;
        d->s.clip.clear();
        return live(*d).kind();
    }
    if (how == 5) {
        d->s.clipped = true;
        (void)d->s.clip.copy(*g);
    } else {
        new_clip(*d);
        (void)mix(d->s.clip, d->s.clip, *g, how == 1 ? Mix::And : how == 2 ? Mix::Or : how == 3 ? Mix::Xor : Mix::Less);
    }
    return live(*d).kind();
}
GDI(i32) SelectClipRgn(uptr dc, uptr region) { return ExtSelectClipRgn(dc, region, 5); }
GDI(i32) IntersectClipRect(uptr dc, i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return REGION_ERROR;
    new_clip(*d);
    (void)keep(d->s.clip, board_rect(*d, l, t, r, b).moved(-d->origin.x, -d->origin.y));
    d->stale = true;
    return live(*d).kind();
}
GDI(i32) ExcludeClipRect(uptr dc, i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return REGION_ERROR;
    new_clip(*d);
    (void)cut(d->s.clip, board_rect(*d, l, t, r, b).moved(-d->origin.x, -d->origin.y));
    d->stale = true;
    return live(*d).kind();
}
GDI(i32) OffsetClipRgn(uptr dc, i32 x, i32 y) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return REGION_ERROR;
    if (d->s.clipped) d->s.clip.move(dev_w(*d, x), dev_h(*d, y));
    d->stale = true;
    return live(*d).kind();
}
GDI(i32) GetClipBox(uptr dc, Rect* out) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !out) return REGION_ERROR;
    const Region& g = live(*d);
    const Rect b = g.box().moved(-d->origin.x, -d->origin.y);
    *out = g.empty() ? Rect{} : Rect{ log_x(*d, b.left), log_y(*d, b.top), log_x(*d, b.right), log_y(*d, b.bottom) };
    return g.kind();
}
GDI(i32) GetClipRgn(uptr dc, uptr region) {
    Hold hold;
    const Dc* d = need_dc(dc);
    Region* g = region_of(region);
    if (!d || !g) return -1;
    if (!d->s.clipped) return 0;
    return g->copy(d->s.clip) ? 1 : -1;
}
GDI(i32) PtVisible(uptr dc, i32 x, i32 y) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return -1;
    const Point p = spot(*d, x, y);
    return live(*d).holds(p.x, p.y);
}
GDI(i32) RectVisible(uptr dc, const Rect* r) {
    Hold hold;
    Dc* d = need_dc(dc);
    return d && r && live(*d).meets(board_rect(*d, r->left, r->top, r->right, r->bottom));
}

GDI(u32) SetPixel(uptr dc, i32 x, i32 y, u32 colour) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return CLR_INVALID;
    const Point p = spot(*d, x, y);
    if (!live(*d).holds(p.x, p.y)) return CLR_INVALID;
    lay(d->board, p.x, p.y, full_rop(d->s.rop), d->board.raw(rgb_of(colour)));
    mark(*d, { p.x, p.y, p.x + 1, p.y + 1 });
    return rgb_of(d->board.rgb(d->board.get(p.x, p.y)));
}
GDI(i32) SetPixelV(uptr dc, i32 x, i32 y, u32 colour) { return SetPixel(dc, x, y, colour) != CLR_INVALID; }
GDI(u32) GetPixel(uptr dc, i32 x, i32 y) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return CLR_INVALID;
    const Point p = spot(*d, x, y);
    return live(*d).holds(p.x, p.y) ? rgb_of(d->board.rgb(d->board.get(p.x, p.y))) : CLR_INVALID;
}
GDI(u32) GetNearestColor(uptr dc, u32 colour) {
    Hold hold;
    const Dc* d = need_dc(dc);
    return d ? rgb_of(d->board.rgb(d->board.raw(rgb_of(colour)))) : CLR_INVALID;
}
GDI(i32) LineTo(uptr dc, i32 x, i32 y) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    const Point p[2] = { spot(*d, d->s.at.x, d->s.at.y), spot(*d, x, y) };
    draw_path(*d, p, 2, false);
    d->s.at = { x, y };
    return 1;
}
GDI(i32) Polyline(uptr dc, const Point* p, i32 n) {
    Hold hold;
    Dc* d = need_dc(dc);
    Brief<List<Point>> at;
    if (!d || !p || n < 2 || !points_of(*d, p, static_cast<u32>(n), at)) return 0;
    draw_path(*d, at.at, at.count, false);
    return 1;
}
GDI(i32) PolylineTo(uptr dc, const Point* p, u32 n) {
    Hold hold;
    Dc* d = need_dc(dc);
    Brief<List<Point>> at;
    if (!d || !p || !at.push(spot(*d, d->s.at.x, d->s.at.y)) || !points_of(*d, p, n, at)) return 0;
    draw_path(*d, at.at, at.count, false);
    if (n) d->s.at = p[n - 1];
    return 1;
}
GDI(i32) PolyPolyline(uptr dc, const Point* p, const u32* counts, u32 n) {
    i32 fine = 1;
    for (u32 i = 0; i < n; p += counts[i++]) fine &= Polyline(dc, p, static_cast<i32>(counts[i]));
    return fine;
}
GDI(i32) PolyPolygon(uptr dc, const Point* p, const i32* counts, i32 n) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !p || !counts || n < 1) return 0;
    u32 all = 0;
    for (i32 i = 0; i < n; ++i) {
        if (counts[i] < 2) return fail(ERROR_BAD_ARGUMENT);
        all += static_cast<u32>(counts[i]);
    }
    Brief<List<Point>> at;
    Brief<Region> shape;
    if (!points_of(*d, p, all, at) || !polygon_region(shape, at.at, counts, static_cast<u32>(n), d->s.fill)) return 0;
    paint_region(*d, shape, brush_ink(*d, d->s.brush), full_rop(d->s.rop));
    u32 from = 0;
    for (i32 i = 0; i < n; from += static_cast<u32>(counts[i++])) draw_path(*d, at.at + from, static_cast<u32>(counts[i]), true);
    return 1;
}
GDI(i32) Polygon(uptr dc, const Point* p, i32 n) { return PolyPolygon(dc, p, &n, 1); }
GDI(i32) PolyBezier(uptr dc, const Point* p, u32 n) {
    Hold hold;
    Dc* d = need_dc(dc);
    Brief<List<Point>> from, at;
    if (!d || !p || n < 4 || n % 3 != 1 || !points_of(*d, p, n, from) || !at.push(from[0])) return 0;
    for (u32 i = 0; i + 3 < n; i += 3) bend(at, from[i], from[i + 1], from[i + 2], from[i + 3]);
    draw_path(*d, at.at, at.count, false);
    return 1;
}
GDI(i32) PolyBezierTo(uptr dc, const Point* p, u32 n) {
    Hold hold;
    Dc* d = need_dc(dc);
    Brief<List<Point>> all;
    if (!d || !p || n == 0 || n % 3 || !all.push(d->s.at)) return 0;
    for (u32 i = 0; i < n; ++i) (void)all.push(p[i]);
    const i32 fine = PolyBezier(dc, all.at, all.count);
    if (fine) d->s.at = p[n - 1];
    return fine;
}
GDI(i32) Rectangle(uptr dc, i32 l, i32 t, i32 r, i32 b) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (d) draw_rectangle(*d, shape_rect(*d, l, t, r, b));
    return d != nullptr;
}
inline bool rounded(uptr dc, i32 l, i32 t, i32 r, i32 b, i32 w, i32 h, bool full) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return false;
    Rect box = shape_rect(*d, l, t, r, b);
    const Stroke k = stroke_of(*d);
    if (k.none) box = { box.left, box.top, box.right - 1, box.bottom - 1 };
    if (box.empty()) return true;
    const i32 cw = full ? box.w() : least(most(dev_w(*d, w), -dev_w(*d, w)), box.w()), ch = full ? box.h() : least(most(dev_h(*d, h), -dev_h(*d, h)), box.h());
    Brief<Region> shape;
    round_region(shape, box, cw, ch);
    fill_and_edge(*d, shape, box, cw, ch);
    return true;
}
GDI(i32) RoundRect(uptr dc, i32 l, i32 t, i32 r, i32 b, i32 w, i32 h) { return rounded(dc, l, t, r, b, w, h, false); }
GDI(i32) Ellipse(uptr dc, i32 l, i32 t, i32 r, i32 b) { return rounded(dc, l, t, r, b, 0, 0, true); }
inline bool sliced(uptr dc, const i32 (&v)[8], Slice how) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (d) draw_slice(*d, shape_rect(*d, v[0], v[1], v[2], v[3]), spot(*d, v[4], v[5]), spot(*d, v[6], v[7]), how);
    return d != nullptr;
}
GDI(i32) Arc(uptr dc, i32 l, i32 t, i32 r, i32 b, i32 x1, i32 y1, i32 x2, i32 y2) { return sliced(dc, { l, t, r, b, x1, y1, x2, y2 }, Slice::Arc); }
GDI(i32) Pie(uptr dc, i32 l, i32 t, i32 r, i32 b, i32 x1, i32 y1, i32 x2, i32 y2) { return sliced(dc, { l, t, r, b, x1, y1, x2, y2 }, Slice::Pie); }
GDI(i32) Chord(uptr dc, i32 l, i32 t, i32 r, i32 b, i32 x1, i32 y1, i32 x2, i32 y2) { return sliced(dc, { l, t, r, b, x1, y1, x2, y2 }, Slice::Chord); }

inline Ink chosen_brush(const Dc& d, uptr brush) {
    prepare_kit();
    return brush_ink(d, brush > 0 && brush <= SYSTEM_COLOURS ? g_kit.system[brush - 1] : brush);
}
GDI(i32) FillRect(uptr dc, const Rect* r, uptr brush) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !r) return 0;
    paint_rect(*d, span_rect(*d, r->left, r->top, r->right, r->bottom), chosen_brush(*d, brush), 0xF0);
    return 1;
}
GDI(i32) FrameRect(uptr dc, const Rect* r, uptr brush) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !r) return 0;
    const Rect b = board_rect(*d, r->left, r->top, r->right, r->bottom);
    if (b.empty()) return 0;
    const Ink ink = chosen_brush(*d, brush);
    for (const Rect& e : { Rect{ b.left, b.top, b.right, b.top + 1 }, Rect{ b.left, b.bottom - 1, b.right, b.bottom }, Rect{ b.left, b.top, b.left + 1, b.bottom }, Rect{ b.right - 1, b.top, b.right, b.bottom } }) paint_rect(*d, e, ink, 0xF0);
    return 1;
}
GDI(i32) InvertRect(uptr dc, const Rect* r) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !r) return 0;
    paint_rect(*d, span_rect(*d, r->left, r->top, r->right, r->bottom), Ink{}, 0x55);
    return 1;
}
GDI(i32) DrawFocusRect(uptr dc, const Rect* r) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !r) return 0;
    const Rect b = board_rect(*d, r->left, r->top, r->right, r->bottom);
    const Region& clip = live(*d);
    const auto one = [&](i32 x, i32 y) {
        if (((x + y) & 1) != 0 && clip.holds(x, y)) d->board.put(x, y, ~d->board.get(x, y) & (d->board.depth == 32 ? 0xFFFFFF : d->board.all_bits()));
    };
    for (i32 x = b.left; x < b.right; ++x) {
        one(x, b.top);
        if (b.h() > 1) one(x, b.bottom - 1);
    }
    for (i32 y = b.top + 1; y < b.bottom - 1; ++y) {
        one(b.left, y);
        if (b.w() > 1) one(b.right - 1, y);
    }
    mark(*d, b);
    return 1;
}
inline bool on_region(uptr dc, uptr region, uptr brush, u32 rop) {
    Hold hold;
    Dc* d = need_dc(dc);
    const Region* g = region_of(region);
    if (!d || !g) return false;
    Brief<Region> at;
    for (const Rect& r : g->parts) (void)add(at, board_rect(*d, r.left, r.top, r.right, r.bottom));
    paint_region(*d, at, rop == 0x55 ? Ink{} : brush_ink(*d, brush ? brush : d->s.brush), rop);
    return true;
}
GDI(i32) FillRgn(uptr dc, uptr region, uptr brush) { return on_region(dc, region, brush, 0xF0); }
GDI(i32) PaintRgn(uptr dc, uptr region) { return on_region(dc, region, 0, 0xF0); }
GDI(i32) InvertRgn(uptr dc, uptr region) { return on_region(dc, region, 0, 0x55); }
GDI(i32) FrameRgn(uptr dc, uptr region, uptr brush, i32 w, i32 h) {
    Hold hold;
    Dc* d = need_dc(dc);
    const Region* g = region_of(region);
    if (!d || !g || w <= 0 || h <= 0) return 0;
    Brief<Region> inner, moved, edge;
    (void)inner.copy(*g);
    for (const Point& p : { Point{ w, 0 }, Point{ -w, 0 }, Point{ 0, h }, Point{ 0, -h } }) {
        (void)moved.copy(*g);
        moved.move(p.x, p.y);
        (void)mix(inner, inner, moved, Mix::And);
    }
    (void)mix(edge, *g, inner, Mix::Less);
    edge.move(d->origin.x + d->s.view.x - d->s.window.x, d->origin.y + d->s.view.y - d->s.window.y);
    paint_region(*d, edge, brush_ink(*d, brush), 0xF0);
    return 1;
}
GDI(i32) ExtFloodFill(uptr dc, i32 x, i32 y, u32 colour, u32 how) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || how > 1) return 0;
    const Point p = spot(*d, x, y);
    const Region& clip = live(*d);
    const u32 wanted = d->board.raw(rgb_of(colour)) & (d->board.depth == 32 ? 0xFFFFFF : ~0u);
    const Rect box = clip.box();
    if (!clip.holds(p.x, p.y)) return 0;
    const auto fits = [&](i32 cx, i32 cy) {
        if (!clip.holds(cx, cy)) return false;
        const u32 v = d->board.get(cx, cy) & (d->board.depth == 32 ? 0xFFFFFF : ~0u);
        return how == 1 ? v == wanted : v != wanted;
    };
    if (!fits(p.x, p.y)) return 0;
    const i32 w = box.w(), h = box.h();
    const u64 cells = static_cast<u64>(w) * static_cast<u64>(h);
    bool mapped = false;
    u8* done = take_pixels(cells, &mapped);
    if (!done) return 0;
    Brief<List<Point>> todo;
    Brief<Region> all;
    const auto was = [&](i32 cx, i32 cy) -> u8& { return done[static_cast<i64>(cy - box.top) * w + (cx - box.left)]; };
    (void)todo.push(p);
    while (todo.count) {
        const Point at = todo.last();
        --todo.count;
        if (was(at.x, at.y)) continue;
        i32 l = at.x, r = at.x;
        while (l > box.left && !was(l - 1, at.y) && fits(l - 1, at.y)) --l;
        while (r + 1 < box.right && !was(r + 1, at.y) && fits(r + 1, at.y)) ++r;
        for (i32 cx = l; cx <= r; ++cx) was(cx, at.y) = 1;
        for (const i32 cy : { at.y - 1, at.y + 1 }) {
            if (cy < box.top || cy >= box.bottom) continue;
            bool on = false;
            for (i32 cx = l; cx <= r; ++cx) {
                const bool now = !was(cx, cy) && fits(cx, cy);
                if (now && !on) (void)todo.push({ cx, cy });
                on = now;
            }
        }
    }
    u32 before = 0, band = 0;
    for (i32 cy = box.top; cy < box.bottom; ++cy) {
        for (i32 cx = box.left; cx < box.right; ++cx) {
            const i32 from = cx;
            while (cx < box.right && was(cx, cy)) ++cx;
            if (cx > from) (void)all.span(cy, cy + 1, from, cx, band);
        }
        all.close_band(before, band);
    }
    give_pixels(done, cells, mapped);
    paint_region(*d, all, brush_ink(*d, d->s.brush), full_rop(d->s.rop));
    return 1;
}
GDI(i32) FloodFill(uptr dc, i32 x, i32 y, u32 colour) { return ExtFloodFill(dc, x, y, colour, 0); }

GDI(i32) PatBlt(uptr dc, i32 x, i32 y, i32 w, i32 h, u32 rop) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d) return 0;
    paint_rect(*d, span_rect(*d, x, y, x + w, y + h), brush_ink(*d, d->s.brush), rop >> 16 & 0xFF);
    return 1;
}
inline bool needs_source(u32 rop) { return ((rop >> 2 ^ rop) & 0x33) != 0; }
GDI(i32) StretchBlt(uptr dc, i32 x, i32 y, i32 w, i32 h, uptr from, i32 sx, i32 sy, i32 sw, i32 sh, u32 rop) {
    const u32 code = rop >> 16 & 0xFF;
    if (!needs_source(code)) return PatBlt(dc, x, y, w, h, rop);
    Hold hold;
    Dc *d = need_dc(dc), *s = need_dc(from);
    if (!d || !s) return 0;
    const Point p = spot(*d, x, y);
    return blit(*d, p.x, p.y, dev_w(*d, w), dev_h(*d, h), view_of(*s, sx, sy, sw, sh, *d), code, brush_ink(*d, d->s.brush), CLR_INVALID, d->s.stretch);
}
GDI(i32) BitBlt(uptr dc, i32 x, i32 y, i32 w, i32 h, uptr from, i32 sx, i32 sy, u32 rop) {
    const u32 code = rop >> 16 & 0xFF;
    if (!needs_source(code)) return PatBlt(dc, x, y, w, h, rop);
    return StretchBlt(dc, x, y, w, h, from, sx, sy, w, h, rop);
}
GDI(i32) MaskBlt(uptr dc, i32 x, i32 y, i32 w, i32 h, uptr from, i32 sx, i32 sy, uptr mask, i32 mx, i32 my, u32 rop) {
    if (!mask) return BitBlt(dc, x, y, w, h, from, sx, sy, rop);
    Hold hold;
    Dc *d = need_dc(dc), *s = need_dc(from);
    const Bitmap* m = bitmap_of(mask);
    if (!d || !s || !m || m->board.depth != 1) return 0;
    const Point p = spot(*d, x, y);
    const Ink ink = brush_ink(*d, d->s.brush);
    Region kept;
    (void)kept.copy(live(*d));
    for (const u32 on : { 0u, 1u }) {
        Brief<Region> part;
        u32 before = 0, band = 0;
        for (i32 row = 0; row < h; ++row) {
            for (i32 c = 0; c < w; ++c)
                if (mx + c < m->board.w && my + row < m->board.h && m->board.get(mx + c, my + row) == on) (void)part.span(p.y + row, p.y + row + 1, p.x + c, p.x + c + 1, band);
            part.close_band(before, band);
        }
        (void)mix(d->live, kept, part, Mix::And);
        const u32 code = on ? rop >> 16 & 0xFF : rop >> 24;
        (void)blit(*d, p.x, p.y, w, h, view_of(*s, sx, sy, w, h, *d), code, ink);
    }
    (void)d->live.copy(kept);
    kept.drop();
    return 1;
}
GDI(i32) TransparentBlt(uptr dc, i32 x, i32 y, i32 w, i32 h, uptr from, i32 sx, i32 sy, i32 sw, i32 sh, u32 colour) {
    Hold hold;
    Dc *d = need_dc(dc), *s = need_dc(from);
    if (!d || !s || w < 0 || h < 0 || sw <= 0 || sh <= 0) return 0;
    const Point p = spot(*d, x, y);
    return blit(*d, p.x, p.y, dev_w(*d, w), dev_h(*d, h), view_of(*s, sx, sy, sw, sh, *d), COPY, Ink{}, rgb_of(colour));
}
GDI(i32) AlphaBlend(uptr dc, i32 x, i32 y, i32 w, i32 h, uptr from, i32 sx, i32 sy, i32 sw, i32 sh, u32 how) {
    Hold hold;
    Dc *d = need_dc(dc), *s = need_dc(from);
    if (!d || !s || w < 0 || h < 0 || sw < 0 || sh < 0 || (how & 0xFFFF)) return fail(ERROR_BAD_ARGUMENT);
    const Point p = spot(*d, x, y), q = spot(*s, sx, sy);
    const Rect part = { q.x, q.y, q.x + dev_w(*s, sw), q.y + dev_h(*s, sh) };
    if (part.left < 0 || part.top < 0 || part.right > s->board.w || part.bottom > s->board.h) return fail(ERROR_BAD_ARGUMENT);
    blend(*d, { p.x, p.y, p.x + dev_w(*d, w), p.y + dev_h(*d, h) }, s->board, part, how >> 16 & 0xFF, how >> 24 == 1 && s->board.depth == 32);
    return 1;
}
struct Corner {
    i32 x, y;
    u16 red, green, blue, alpha;
};
GDI(i32) GradientFill(uptr dc, const Corner* corners, u32 count, const void* mesh, u32 meshes, u32 how) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !corners || !mesh || how > 2) return 0;
    const u32* index = static_cast<const u32*>(mesh);
    for (u32 m = 0; m < meshes; ++m) {
        if (how == 2) {
            const u32* t = index + m * 3;
            if (t[0] >= count || t[1] >= count || t[2] >= count) return 0;
            Point p[3];
            for (u32 i = 0; i < 3; ++i) p[i] = spot(*d, corners[t[i]].x, corners[t[i]].y);
            Brief<Region> shape, both;
            const i32 three = 3;
            (void)polygon_region(shape, p, &three, 1, WINDING);
            (void)mix(both, live(*d), shape, Mix::And);
            const f32 area = static_cast<f32>(p[1].x - p[0].x) * static_cast<f32>(p[2].y - p[0].y) - static_cast<f32>(p[2].x - p[0].x) * static_cast<f32>(p[1].y - p[0].y);
            if (area == 0) continue;
            for (const Rect& r : both.parts) {
                for (i32 y = r.top; y < r.bottom; ++y) {
                    for (i32 x = r.left; x < r.right; ++x) {
                        const auto side = [&](Point a, Point b) { return static_cast<f32>(b.x - a.x) * static_cast<f32>(y - a.y) - static_cast<f32>(x - a.x) * static_cast<f32>(b.y - a.y); };
                        const f32 w0 = side(p[1], p[2]) / area, w1 = side(p[2], p[0]) / area, w2 = 1 - w0 - w1;
                        const auto part = [&](u16 a, u16 b, u16 c) { return static_cast<u32>(within(static_cast<i32>((w0 * a + w1 * b + w2 * c) / 256), 0, 255)); };
                        const Corner &a = corners[t[0]], &b = corners[t[1]], &c = corners[t[2]];
                        d->board.put(x, y, d->board.raw(part(a.red, b.red, c.red) << 16 | part(a.green, b.green, c.green) << 8 | part(a.blue, b.blue, c.blue)));
                    }
                }
            }
            mark(*d, both.box());
            continue;
        }
        const u32 *t = index + m * 2, i = t[0], j = t[1];
        if (i >= count || j >= count) return 0;
        const Rect box = board_rect(*d, corners[i].x, corners[i].y, corners[j].x, corners[j].y);
        const Point pi = spot(*d, corners[i].x, corners[i].y), pj = spot(*d, corners[j].x, corners[j].y);
        const bool turned = how == 0 ? pi.x > pj.x : pi.y > pj.y;
        const Corner &a = corners[turned ? j : i], &b = corners[turned ? i : j];
        const i32 length = how == 0 ? box.w() : box.h();
        for (i32 k = 0; k < length; ++k) {
            const auto part = [&](u16 u, u16 v) { return static_cast<u32>((static_cast<i64>(u) * (length - k) + static_cast<i64>(v) * k) / length) >> 8; };
            const u32 rgb = part(a.red, b.red) << 16 | part(a.green, b.green) << 8 | part(a.blue, b.blue);
            const Rect strip = how == 0 ? Rect{ box.left + k, box.top, box.left + k + 1, box.bottom } : Rect{ box.left, box.top + k, box.right, box.top + k + 1 };
            paint_rect(*d, strip, solid_ink(*d, rgb), 0xF0);
        }
    }
    return 1;
}

GDI(i32) StretchDIBits(uptr dc, i32 x, i32 y, i32 w, i32 h, i32 sx, i32 sy, i32 sw, i32 sh, const void* bits, const void* info, u32 usage, u32 rop) {
    Hold hold;
    Dc* d = need_dc(dc);
    Given g;
    if (!d || !g.open(info, bits, usage)) return 0;
    const i32 top = g.head.upright && sh >= 0 ? g.board.h - sy - sh : sy;
    const Point p = spot(*d, x, y);
    const Blit from{ &g.board, sx, top, sw, sh, false, 0, 0 };
    (void)blit(*d, p.x, p.y, dev_w(*d, w), dev_h(*d, h), from, rop >> 16 & 0xFF, brush_ink(*d, d->s.brush), CLR_INVALID, d->s.stretch);
    return g.board.h;
}
GDI(i32) SetDIBitsToDevice(uptr dc, i32 x, i32 y, u32 w, u32 h, i32 sx, i32 sy, u32 start, u32 lines, const void* bits, const void* info, u32 usage) {
    Hold hold;
    Dc* d = need_dc(dc);
    Given g;
    if (!d || !g.open(info, bits, usage, static_cast<i32>(lines))) return 0;
    const Point p = spot(*d, x, y);
    const i32 top = g.head.upright ? static_cast<i32>(start) + g.board.h - sy - static_cast<i32>(h) : sy - static_cast<i32>(start);
    const Blit from{ &g.board, sx, top, static_cast<i32>(w), static_cast<i32>(h), false, 0, 0 };
    (void)blit(*d, p.x, p.y, static_cast<i32>(w), static_cast<i32>(h), from, COPY, Ink{});
    return g.board.h;
}
GDI(i32) SetDIBits(uptr, uptr bitmap, u32 start, u32 lines, const void* bits, const void* info, u32 usage) {
    Hold hold;
    const Bitmap* b = bitmap_of(bitmap);
    Given g;
    if (!b || !g.open(info, bits, usage, static_cast<i32>(lines))) return 0;
    const i32 to = g.head.upright ? b->board.h - static_cast<i32>(start) - g.board.h : static_cast<i32>(start);
    convert(g.board, 0, 0, b->board, 0, to, g.board.w, g.board.h);
    return g.board.h;
}
GDI(i32) GetDIBits(uptr, uptr bitmap, u32 start, u32 lines, void* bits, void* info, u32 usage) {
    Hold hold;
    const Bitmap* b = bitmap_of(bitmap);
    if (!b || !info) return 0;
    InfoHeader* h = static_cast<InfoHeader*>(info);
    if (h->size == 40 && h->depth == 0) {
        *h = { 40, b->board.w, b->board.h, 1, b->board.depth, BI_RGB, static_cast<u32>(pitch_of(b->board.w, b->board.depth, 4) * b->board.h), 0, 0, 0, 0 };
        return b->board.h;
    }
    const u32 depth = h->size == 12 ? reinterpret_cast<CoreHeader*>(info)->depth : h->depth;
    if (depth <= 8 && usage != COLOURS_OF_PALETTE && depth) {
        u8* table = static_cast<u8*>(info) + h->size;
        const u32 each = h->size == 12 ? 3 : 4, n = 1u << depth;
        for (u32 i = 0; i < n; ++i) {
            u32 rgb = 0;
            if (b->board.depth <= 8 && b->board.depth == depth) rgb = i < b->board.colour_count ? b->board.colours[i] : 0;
            else if (depth == 1) rgb = TWO[i];
            else if (depth == 4) rgb = i == 7 ? 0xC0C0C0 : i == 8 ? 0x808080 : (i & 4 ? 0xFF0000u : 0) | (i & 2 ? 0xFF00u : 0) | (i & 1 ? 0xFFu : 0);
            else rgb = (i >> 5) * 255 / 7 << 16 | (i >> 2 & 7) * 255 / 7 << 8 | (i & 3) * 85;
            if (depth == 4 && i < 7) rgb &= 0x808080;
            table[i * each] = static_cast<u8>(rgb);
            table[i * each + 1] = static_cast<u8>(rgb >> 8);
            table[i * each + 2] = static_cast<u8>(rgb >> 16);
            if (each == 4) table[i * each + 3] = 0;
        }
    }
    if (h->size >= 40) {
        const i32 high = h->height < 0 ? -h->height : h->height;
        h->bytes = static_cast<u32>(pitch_of(h->width, depth, 4) * high);
        if (h->compression == BI_BITFIELDS && depth == 32) {
            const u32 masks[3] = { 0xFF0000, 0xFF00, 0xFF };
            __builtin_memcpy(static_cast<u8*>(info) + 40, masks, 12);
        }
    }
    if (!bits) return b->board.h;
    Given g;
    if (!g.open(info, bits, usage)) return 0;
    const i32 n = least(static_cast<i32>(lines), b->board.h - static_cast<i32>(start));
    if (n <= 0) return 0;
    Picture p = g.head;
    p.board.pitch = p.upright ? -p.board.pitch : p.board.pitch;
    point_at(p, bits, n);
    convert(b->board, 0, p.upright ? b->board.h - static_cast<i32>(start) - n : static_cast<i32>(start), p.board, 0, 0, p.board.w, n);
    return n;
}
GDI(u32) GetDIBColorTable(uptr dc, u32 first, u32 count, u32* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || d->board.depth > 8) return 0;
    u32 n = 0;
    for (; n < count && first + n < d->board.colour_count; ++n) out[n] = d->board.colours[first + n];
    return n;
}
GDI(u32) SetDIBColorTable(uptr dc, u32 first, u32 count, const u32* in) {
    Hold hold;
    const Dc* d = need_dc(dc);
    Bitmap* b = d ? bitmap_of(d->s.bitmap) : nullptr;
    if (!b || !b->section || b->board.depth > 8) return 0;
    u32 n = 0;
    for (; n < count && first + n < b->board.colour_count; ++n) b->colours[first + n] = in[n] & 0xFFFFFF;
    return n;
}

GDI(uptr) CreatePalette(const u16* p) {
    Hold hold;
    Palette* t = p && p[1] && p[1] <= 256 ? made<Palette>(PALETTE) : nullptr;
    if (!t) return 0;
    t->count = p[1];
    __builtin_memcpy(t->entries, p + 2, t->count * 4);
    return t->self;
}
GDI(uptr) SelectPalette(uptr dc, uptr palette, i32) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !thing<Palette>(palette, PALETTE)) return 0;
    const uptr old = d->s.palette;
    d->s.palette = palette;
    return old;
}
GDI(u32) RealizePalette(uptr dc) { Hold hold; return need_dc(dc) ? 0 : CLR_INVALID; }
GDI(u32) GetPaletteEntries(uptr palette, u32 first, u32 count, u32* out) {
    Hold hold;
    const Palette* p = thing<Palette>(palette, PALETTE);
    if (!p) return 0;
    if (!out) return p->count;
    u32 n = 0;
    for (; n < count && first + n < p->count; ++n) out[n] = p->entries[first + n];
    return n;
}
GDI(u32) SetPaletteEntries(uptr palette, u32 first, u32 count, const u32* in) {
    Hold hold;
    Palette* p = thing<Palette>(palette, PALETTE);
    u32 n = 0;
    for (; p && n < count && first + n < p->count; ++n) p->entries[first + n] = in[n];
    return n;
}
GDI(u32) GetSystemPaletteEntries(uptr, u32, u32, u32*) { return 0; }

GDI(i32) ExtTextOutW(uptr dc, i32 x, i32 y, u32 options, const Rect* r, const u16* text, u32 n, const i32* steps) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || (n && !text)) return 0;
    return write_text(*d, x, y, options, options & (ETO_OPAQUE | ETO_CLIPPED) ? r : nullptr, text, n, steps);
}
GDI(i32) ExtTextOutA(uptr dc, i32 x, i32 y, u32 options, const Rect* r, const char* text, u32 n, const i32* steps) {
    const Wide w(text ? text : "", static_cast<i32>(n));
    return ExtTextOutW(dc, x, y, options, r, w, w.count, w.count == n ? steps : nullptr);
}
GDI(i32) TextOutW(uptr dc, i32 x, i32 y, const u16* text, i32 n) { return n < 0 ? 0 : ExtTextOutW(dc, x, y, 0, nullptr, text, static_cast<u32>(n), nullptr); }
GDI(i32) TextOutA(uptr dc, i32 x, i32 y, const char* text, i32 n) { return n < 0 ? 0 : ExtTextOutA(dc, x, y, 0, nullptr, text, static_cast<u32>(n), nullptr); }
GDI(i32) GetTextExtentExPointW(uptr dc, const u16* text, i32 n, i32 room, i32* fits, i32* steps, Size* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || !out || n < 0 || (n && !text)) return 0;
    const Style s = style_of(d, log_font(*d));
    const Metrics m = metrics_of(s);
    const Pace pace = pace_of(*d);
    i64 w = 0;
    i32 fit = 0;
    for (u32 i = 0, k = 0; i < static_cast<u32>(n); i += k) {
        w += step_of(s, letter_at(text, static_cast<u32>(n), i, &k), pace);
        const i32 at = log_w(*d, whole(w));
        for (u32 u = 0; steps && u < k; ++u) steps[i + u] = at;
        if (at <= room) fit = static_cast<i32>(i + k);
    }
    if (fits) *fits = fit;
    *out = { log_w(*d, whole(w)), n ? most(log_h(*d, m.ascent + m.descent), -log_h(*d, m.ascent + m.descent)) : 0 };
    return 1;
}
GDI(i32) GetTextExtentExPointA(uptr dc, const char* text, i32 n, i32 room, i32* fits, i32* steps, Size* out) {
    if (n < 0) return 0;
    const Wide w(text ? text : "", n);
    return GetTextExtentExPointW(dc, w, static_cast<i32>(w.count), room, fits, static_cast<i32>(w.count) == n ? steps : nullptr, out);
}
GDI(i32) GetTextExtentPoint32W(uptr dc, const u16* text, i32 n, Size* out) { return GetTextExtentExPointW(dc, text, n, 0, nullptr, nullptr, out); }
GDI(i32) GetTextExtentPoint32A(uptr dc, const char* text, i32 n, Size* out) { return GetTextExtentExPointA(dc, text, n, 0, nullptr, nullptr, out); }
GDI(i32) GetTextExtentPointW(uptr dc, const u16* text, i32 n, Size* out) { return GetTextExtentPoint32W(dc, text, n, out); }
GDI(i32) GetTextExtentPointA(uptr dc, const char* text, i32 n, Size* out) { return GetTextExtentPoint32A(dc, text, n, out); }
GDI(i32) GetTextMetricsW(uptr dc, TextMetricsW* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || !out) return 0;
    const LogFont& f = log_font(*d);
    *out = { text_metrics(*d), 0x20, 0xFFFD, 0x1F, 0x20, f.italic, f.underline, f.struck, pitch_of_font(f), 0 };
    return 1;
}
GDI(i32) GetTextMetricsA(uptr dc, TextMetricsA* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || !out) return 0;
    const LogFont& f = log_font(*d);
    *out = { text_metrics(*d), 0x20, 0xFF, 0x1F, 0x20, f.italic, f.underline, f.struck, pitch_of_font(f), 0 };
    return 1;
}
GDI(i32) GetTextFaceW(uptr dc, i32 room, u16* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d) return 0;
    u16 name[32];
    face_name(log_font(*d), name);
    const i32 n = static_cast<i32>(length_of(name)) + 1;
    if (!out) return n;
    const i32 k = least(n, room);
    for (i32 i = 0; i < k; ++i) out[i] = i + 1 == k ? 0 : name[i];
    return k;
}
GDI(i32) GetTextFaceA(uptr dc, i32 room, char* out) {
    u16 name[32];
    const i32 n = GetTextFaceW(dc, 32, name);
    if (n == 0 || !out || room <= 0) return n;
    return static_cast<i32>(to_bytes(name, length_of(name), out, static_cast<u32>(room))) + 1;
}
GDI(i32) GetTextCharset(uptr dc) { Hold hold; return need_dc(dc) ? 0 : 1; }
GDI(i32) GetTextCharsetInfo(uptr dc, void* out, u32) {
    if (out) __builtin_memset(out, 0, 24);
    return GetTextCharset(dc);
}
inline bool letter_widths(uptr dc, u32 first, u32 last, void (*put)(void* out, u32 i, i32 w), void* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || !out || last < first || last - first > 0xFFFF) return false;
    const Style s = style_of(d, log_font(*d));
    for (u32 c = first; c <= last; ++c) put(out, c - first, log_w(*d, advance_of(s, glyph_of(s.face, c))));
    return true;
}
GDI(i32) GetCharWidth32W(uptr dc, u32 first, u32 last, i32* out) {
    return letter_widths(dc, first, last, [](void* o, u32 i, i32 w) { static_cast<i32*>(o)[i] = w; }, out);
}
GDI(i32) GetCharWidth32A(uptr dc, u32 first, u32 last, i32* out) { return GetCharWidth32W(dc, first, last, out); }
GDI(i32) GetCharWidthW(uptr dc, u32 first, u32 last, i32* out) { return GetCharWidth32W(dc, first, last, out); }
GDI(i32) GetCharWidthA(uptr dc, u32 first, u32 last, i32* out) { return GetCharWidth32W(dc, first, last, out); }
struct Abc {
    i32 a;
    u32 b;
    i32 c;
};
GDI(i32) GetCharABCWidthsW(uptr dc, u32 first, u32 last, Abc* out) {
    return letter_widths(dc, first, last, [](void* o, u32 i, i32 w) { static_cast<Abc*>(o)[i] = { 0, static_cast<u32>(w), 0 }; }, out);
}
GDI(i32) GetCharABCWidthsA(uptr dc, u32 first, u32 last, Abc* out) { return GetCharABCWidthsW(dc, first, last, out); }
GDI(u32) GetGlyphIndicesW(uptr dc, const u16* text, i32 n, u16* out, u32 how) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d || !text || !out || n < 0) return CLR_INVALID;
    const Style s = style_of(d, log_font(*d));
    for (i32 i = 0; i < n; ++i) out[i] = static_cast<u16>(knows(s.face, text[i]) ? glyph_of(s.face, text[i]) : how & 1 ? 0xFFFF : 0);
    return static_cast<u32>(n);
}
GDI(u32) GetFontUnicodeRanges(uptr dc, void* out) {
    Hold hold;
    const Dc* d = need_dc(dc);
    if (!d) return 0;
    const Style s = style_of(d, log_font(*d));
    const Sheet& sheet = g_letters.sets[static_cast<u32>(s.face)];
    const u32 bytes = 16 + sheet.run_count * 4;
    if (!out) return bytes;
    u32* head = static_cast<u32*>(out);
    u16* runs = reinterpret_cast<u16*>(head + 4);
    u32 letters = 0;
    for (u32 i = 0; i < sheet.run_count; ++i) {
        runs[2 * i] = static_cast<u16>(sheet.word(sheet.runs + i * 8));
        runs[2 * i + 1] = static_cast<u16>(sheet.half(sheet.runs + i * 8 + 4));
        letters += runs[2 * i + 1];
    }
    head[0] = bytes;
    head[1] = 0;
    head[2] = letters;
    head[3] = sheet.run_count;
    return bytes;
}
GDI(u32) GetOutlineTextMetricsW(uptr, u32, void*) { return 0; }
GDI(u32) GetOutlineTextMetricsA(uptr, u32, void*) { return 0; }
GDI(u32) GetFontData(uptr, u32, u32, void*, u32) { return CLR_INVALID; }
GDI(u32) GetKerningPairsW(uptr, u32, void*) { return 0; }
GDI(u32) GetKerningPairsA(uptr, u32, void*) { return 0; }
GDI(i32) AddFontResourceExW(const u16*, u32, void*) { return 0; }
GDI(i32) RemoveFontResourceExW(const u16*, u32, void*) { return 0; }
GDI(uptr) AddFontMemResourceEx(void*, u32, void*, u32*) { return 0; }

struct FontFactsW {
    LogFont log;
    u16 full[64], style[32], script[32];
};
struct FontFactsA {
    LogFontA log;
    u8 full[64], style[32], script[32];
};
template <typename Facts, typename Text>
i32 each_font(uptr dc, const LogFont& like, void* each, iptr data) {
    using Each = i32(PEHOST_WINAPI*)(const Facts*, const Text*, u32, iptr);
    struct Family {
        const char* name;
        u8 pitch;
    };
    constexpr Family FAMILIES[] = { { "Segoe UI", 0x22 }, { "Arial", 0x22 }, { "MS Shell Dlg", 0x22 }, { "Tahoma", 0x22 }, { "Courier New", 0x31 }, { "Consolas", 0x31 } };
    i32 result = 1;
    for (const Family& family : FAMILIES) {
        const LogFont name = plain_font(-16, 400, family.pitch, family.name);
        if (like.name[0] && !(same_start(like.name, "") && length_of(like.name) == length_of(name.name))) continue;
        bool same = true;
        for (u32 i = 0; like.name[0] && name.name[i]; ++i) same = same && (like.name[i] | 32) == (name.name[i] | 32);
        if (!same) continue;
        for (const i32 weight : { 400, 700 }) {
            if (weight != 400 && !like.name[0]) continue;
            Facts f;
            __builtin_memset(static_cast<void*>(&f), 0, sizeof(f));
            LogFont log = name;
            log.weight = weight;
            Text m;
            __builtin_memset(static_cast<void*>(&m), 0, sizeof(m));
            {
                Hold hold;
                const Dc* d = need_dc(dc);
                if (!d) return 0;
                const Metrics v = metrics_of(style_of(nullptr, log));
                m.m = { v.ascent + v.descent, v.ascent, v.descent, v.ascent + v.descent - v.em, 0, v.average, v.widest, weight, 0, 96, 96 };
                m.pitch = pitch_of_font(log);
                m.first = 0x20;
                m.last = 0xFF;
            }
            log.height = m.m.height;
            log.width = m.m.average;
            if constexpr (sizeof(f.log) == sizeof(LogFont)) f.log = log;
            else f.log = narrowed(log);
            const char* const style = weight == 400 ? "Regular" : "Bold";
            for (u32 i = 0; name.name[i]; ++i) f.full[i] = static_cast<u8>(name.name[i]);
            for (u32 i = 0; style[i]; ++i) f.style[i] = static_cast<u8>(style[i]);
            for (u32 i = 0; "Western"[i]; ++i) f.script[i] = static_cast<u8>("Western"[i]);
            result = reinterpret_cast<Each>(each)(&f, &m, 4, data);
            if (!result) return 0;
        }
    }
    return result;
}
struct NewMetricsW : TextMetricsW {
    u32 more[10];
};
struct NewMetricsA : TextMetricsA {
    u32 more[10];
};
GDI(i32) EnumFontFamiliesExW(uptr dc, const LogFont* like, void* each, iptr data, u32) { return like && each ? each_font<FontFactsW, NewMetricsW>(dc, *like, each, data) : 0; }
GDI(i32) EnumFontFamiliesExA(uptr dc, const LogFontA* like, void* each, iptr data, u32) { return like && each ? each_font<FontFactsA, NewMetricsA>(dc, widened(*like), each, data) : 0; }
GDI(i32) EnumFontFamiliesW(uptr dc, const u16* name, void* each, iptr data) {
    if (!each) return 0;
    LogFont f{};
    for (u32 i = 0; name && name[i] && i < 31; ++i) f.name[i] = name[i];
    return each_font<FontFactsW, NewMetricsW>(dc, f, each, data);
}
GDI(i32) EnumFontFamiliesA(uptr dc, const char* name, void* each, iptr data) { return each ? each_font<FontFactsA, NewMetricsA>(dc, plain_font(0, 0, 0, name ? name : ""), each, data) : 0; }

#undef GDI

}
