#pragma once
#include "letters.hpp"

namespace pehost::gui {

constexpr u8 PEN = 1, BRUSH = 2, WINDOW_DC = 3, PALETTE = 5, FONT = 6, BITMAP = 7, REGION = 8, MEMORY_DC = 10;
constexpr u32 CLR_INVALID = 0xFFFFFFFFu;
constexpr u32 COPY = 0xCC, COPY_PEN = 13;
constexpr u32 OPAQUE = 2, TRANSPARENT = 1;
constexpr u32 PS_SOLID = 0, PS_DASH = 1, PS_DOT = 2, PS_DASHDOT = 3, PS_DASHDOTDOT = 4, PS_NULL = 5, PS_INSIDEFRAME = 6;
constexpr u32 BS_SOLID = 0, BS_NULL = 1, BS_HATCHED = 2, BS_PATTERN = 3, BS_DIBPATTERNPT = 6;
constexpr u32 ALTERNATE = 1, WINDING = 2;
constexpr u32 HALFTONE = 4;
constexpr u32 MM_TEXT = 1, MM_LOMETRIC = 2, MM_HIMETRIC = 3, MM_LOENGLISH = 4, MM_HIENGLISH = 5, MM_TWIPS = 6, MM_ISOTROPIC = 7, MM_ANISOTROPIC = 8;

inline sync::Lock g_draw_lock;
struct Hold : sync::Guard {
    Hold() : sync::Guard(g_draw_lock) {}
};

inline u32 rgb_of(u32 colour) { return (colour & 0xFF) << 16 | (colour & 0xFF00) | (colour >> 16 & 0xFF); }
inline u32 mixed_part(u32 under, u32 over, u32 a) { return (under * (255 - a) + over * a + 127) / 255; }
inline u32 between(u32 under, u32 over, u32 a) {
    if (a == 0) return under;
    if (a == 255) return over;
    return mixed_part(under >> 16 & 0xFF, over >> 16 & 0xFF, a) << 16 | mixed_part(under >> 8 & 0xFF, over >> 8 & 0xFF, a) << 8 | mixed_part(under & 0xFF, over & 0xFF, a);
}

struct Channel {
    u32 mask;
    u8 shift, bits;

    static Channel of(u32 mask) {
        Channel c{ mask, 0, 0 };
        if (mask == 0) return c;
        c.shift = static_cast<u8>(__builtin_ctz(mask));
        c.bits = static_cast<u8>(bits_in(mask));
        return c;
    }
    u32 read(u32 raw) const {
        if (bits == 0) return 0;
        const u32 v = (raw & mask) >> shift;
        if (bits >= 8) return v >> (bits - 8);
        const u32 top = (1u << bits) - 1;
        return (v * 255 + top / 2) / top;
    }
    u32 write(u32 v) const { return bits == 0 ? 0 : bits >= 8 ? v << (bits - 8) << shift : v >> (8 - bits) << shift; }
};

/// The points of a picture that a program read from a file begin anywhere.
using Point32 = u32 __attribute__((aligned(1)));

struct Board {
    u8* top;
    i32 w, h;
    i64 pitch;
    u8 depth;
    bool plain;
    u32 colour_count;
    const u32* colours;
    Channel part[3];

    u8* row(i32 y) const { return top + pitch * y; }
    Point32* line(i32 y) const { return reinterpret_cast<Point32*>(row(y)); }

    u32 get(i32 x, i32 y) const {
        const u8* r = row(y);
        switch (depth) {
            case 1: return r[x >> 3] >> (7 - (x & 7)) & 1;
            case 4: return x & 1 ? r[x >> 1] & 15 : r[x >> 1] >> 4;
            case 8: return r[x];
            case 16: return static_cast<u32>(r[2 * x] | r[2 * x + 1] << 8);
            case 24: return static_cast<u32>(r[3 * x] | r[3 * x + 1] << 8 | r[3 * x + 2] << 16);
            default: return reinterpret_cast<const Point32*>(r)[x];
        }
    }
    void put(i32 x, i32 y, u32 v) const {
        u8* r = row(y);
        switch (depth) {
            case 1: r[x >> 3] = static_cast<u8>((r[x >> 3] & ~(0x80 >> (x & 7))) | (v & 1) << (7 - (x & 7))); break;
            case 4: r[x >> 1] = static_cast<u8>(x & 1 ? (r[x >> 1] & 0xF0) | (v & 15) : (r[x >> 1] & 15) | (v & 15) << 4); break;
            case 8: r[x] = static_cast<u8>(v); break;
            case 24: r[3 * x + 2] = static_cast<u8>(v >> 16); [[fallthrough]];
            case 16:
                r[(depth >> 3) * x] = static_cast<u8>(v);
                r[(depth >> 3) * x + 1] = static_cast<u8>(v >> 8);
                break;
            default: reinterpret_cast<Point32*>(r)[x] = v;
        }
    }
    u32 all_bits() const { return depth >= 32 ? 0xFFFFFFFFu : (1u << depth) - 1; }

    u32 rgb(u32 raw) const {
        if (depth <= 8) return raw < colour_count ? colours[raw] : 0;
        if (plain) return raw & 0xFFFFFF;
        return part[0].read(raw) << 16 | part[1].read(raw) << 8 | part[2].read(raw);
    }
    u32 raw(u32 rgb) const {
        if (depth > 8) return plain ? rgb : part[0].write(rgb >> 16 & 0xFF) | part[1].write(rgb >> 8 & 0xFF) | part[2].write(rgb & 0xFF);
        u32 best = 0, far = ~0u;
        for (u32 i = 0; i < colour_count && far; ++i) {
            const i32 r = static_cast<i32>(colours[i] >> 16 & 0xFF) - static_cast<i32>(rgb >> 16 & 0xFF), g = static_cast<i32>(colours[i] >> 8 & 0xFF) - static_cast<i32>(rgb >> 8 & 0xFF),
                      b = static_cast<i32>(colours[i] & 0xFF) - static_cast<i32>(rgb & 0xFF);
            const u32 d = static_cast<u32>(r * r + g * g + b * b);
            if (d < far) {
                far = d;
                best = i;
            }
        }
        return best;
    }
    bool same_format(const Board& o) const {
        if (depth != o.depth) return false;
        if (depth > 8) return part[0].mask == o.part[0].mask && part[1].mask == o.part[1].mask && part[2].mask == o.part[2].mask;
        if (colour_count != o.colour_count) return false;
        for (u32 i = 0; i < colour_count && colours != o.colours; ++i)
            if (colours[i] != o.colours[i]) return false;
        return true;
    }
    void set_masks(u32 r, u32 g, u32 b) {
        part[0] = Channel::of(r);
        part[1] = Channel::of(g);
        part[2] = Channel::of(b);
        plain = depth >= 24 && r == 0xFF0000 && g == 0xFF00 && b == 0xFF;
    }
    void usual_masks() { depth == 16 ? set_masks(0x7C00, 0x3E0, 0x1F) : set_masks(0xFF0000, 0xFF00, 0xFF); }
};

inline constexpr u32 TWO[2] = { 0x000000, 0xFFFFFF };

struct Thing {
    u8 kind;
    bool stock;
    bool doomed;
    u32 uses;
    uptr self;
};

struct Pen : Thing {
    u32 style;
    i32 width;
    u32 colour;
};

struct Bitmap : Thing {
    Board board;
    u8* memory;
    u64 bytes;
    bool mapped;
    bool section;
    bool upright;
    u32 compression;
    uptr worn_by;
    Size dimension;
    u32 colours[256];
};

struct Brush : Thing {
    u32 style;
    u32 colour;
    u32 hatch;
    Bitmap* tile;
};

struct LogFont {
    i32 height, width, escapement, orientation, weight;
    u8 italic, underline, struck, charset, out_precision, clip_precision, quality, pitch;
    u16 name[32];
};
static_assert(sizeof(LogFont) == 92);

struct Font : Thing {
    LogFont log;
};

struct RegionThing : Thing {
    Region region;
};

struct Palette : Thing {
    u32 count;
    u32 entries[256];
};

struct State {
    uptr pen, brush, font, bitmap, palette;
    u32 ink, paper, pen_colour, brush_colour;
    u32 back, rop, fill, stretch, align, mapping, layout, arc_way;
    i32 extra, break_extra, break_count;
    Point at, window, view, brush_origin;
    Size window_size, view_size;
    bool clipped;
    Region clip;
};

struct Dc : Thing {
    State s;
    List<State> saved;
    Board board;
    Point origin;
    Size size;
    Region visible;
    Region live;
    bool stale;
    uptr window;
    uptr surface;
    void (*touched)(uptr surface, const Rect&);
    u32 flags;
    bool lasting;
};

struct Things {
    static constexpr u32 MOST = 0xFF00;
    List<Thing*> items;
    List<u16> turns;
    u32 hint;
    u32 live;

    uptr add(Thing* t, u8 kind) {
        u32 i = hint;
        while (i < items.count && items[i]) ++i;
        if (i >= MOST) return 0;
        if (i == items.count && (!items.push(nullptr) || !turns.push(static_cast<u16>(0x100 + i % 7)))) return 0;
        hint = i + 1;
        items[i] = t;
        ++live;
        turns[i] = static_cast<u16>(turns[i] >= 0x3FFF ? 0x100 : turns[i] + 1);
        t->kind = kind;
        t->self = static_cast<uptr>(turns[i]) << 16 | (i + 0x10);
        return t->self;
    }
    Thing* find(uptr h) const {
        const u32 i = static_cast<u32>(h & 0xFFFF) - 0x10;
        return i < items.count && items[i] && items[i]->self == (h & 0xFFFFFFFFu) ? items[i] : nullptr;
    }
    void remove(Thing* t) {
        const u32 i = static_cast<u32>(t->self & 0xFFFF) - 0x10;
        items[i] = nullptr;
        hint = i < hint ? i : hint;
        --live;
    }
};
inline constinit Things g_things{};

template <typename T>
T* made(u8 kind) {
    T* t = static_cast<T*>(take(sizeof(T)));
    if (!t) return nullptr;
    __builtin_memset(static_cast<void*>(t), 0, sizeof(T));
    if (g_things.add(t, kind)) return t;
    give(t);
    return nullptr;
}

template <typename T>
T* thing(uptr h, u8 kind) {
    Thing* t = g_things.find(h);
    return t && t->kind == kind ? static_cast<T*>(t) : nullptr;
}

inline Pen* pen_of(uptr h) { return thing<Pen>(h, PEN); }
inline Brush* brush_of(uptr h) { return thing<Brush>(h, BRUSH); }
inline Font* font_of(uptr h) { return thing<Font>(h, FONT); }
inline Bitmap* bitmap_of(uptr h) { return thing<Bitmap>(h, BITMAP); }
inline Region* region_of(uptr h) {
    RegionThing* r = thing<RegionThing>(h, REGION);
    return r ? &r->region : nullptr;
}
inline Dc* dc_of(uptr h) {
    Thing* t = g_things.find(h);
    return t && (t->kind == WINDOW_DC || t->kind == MEMORY_DC) ? static_cast<Dc*>(t) : nullptr;
}

inline constexpr u64 MAPPED_FROM = 128 * 1024;

inline u8* take_pixels(u64 bytes, bool* mapped) {
    *mapped = bytes >= MAPPED_FROM;
    if (*mapped) return g_runtime->reserve(bytes);
    u8* p = static_cast<u8*>(take(bytes));
    if (p) __builtin_memset(p, 0, static_cast<usize>(bytes));
    return p;
}
inline void give_pixels(u8* p, u64 bytes, bool mapped) {
    if (!p) return;
    if (mapped) g_runtime->unmap(p, bytes);
    else give(p);
}

inline i64 pitch_of(i32 w, u32 depth, u32 align) { return (static_cast<i64>(w) * depth + align * 8 - 1) / (align * 8) * align; }

constexpr i32 MOST_SIDE = 32767;

inline Bitmap* make_bitmap(i32 w, i32 h, u32 depth) {
    if (w <= 0 || h <= 0 || w > MOST_SIDE || h > MOST_SIDE) return nullptr;
    const u8 kept = depth <= 1 ? 1 : 32;
    const i64 pitch = pitch_of(w, kept, 4);
    Bitmap* b = made<Bitmap>(BITMAP);
    if (!b) return nullptr;
    b->bytes = static_cast<u64>(pitch) * static_cast<u64>(h);
    b->memory = b->bytes <= (512u << 20) ? take_pixels(b->bytes, &b->mapped) : nullptr;
    if (!b->memory) {
        g_things.remove(b);
        give(b);
        return nullptr;
    }
    b->board = Board{ b->memory, w, h, pitch, kept, false, 0, nullptr, {} };
    if (kept == 1) {
        b->board.colours = TWO;
        b->board.colour_count = 2;
    } else {
        b->board.usual_masks();
    }
    return b;
}

inline void unuse(uptr h);

inline void destroy(Thing* t) {
    switch (t->kind) {
        case BITMAP: {
            Bitmap* b = static_cast<Bitmap*>(t);
            give_pixels(b->memory, b->bytes, b->mapped);
            break;
        }
        case BRUSH:
            if (Bitmap* tile = static_cast<Brush*>(t)->tile) destroy(tile);
            break;
        case REGION: static_cast<RegionThing*>(t)->region.drop(); break;
        case WINDOW_DC:
        case MEMORY_DC: {
            Dc* d = static_cast<Dc*>(t);
            while (d->saved.count) {
                State& s = d->saved.last();
                for (uptr h : { s.pen, s.brush, s.font, s.bitmap }) unuse(h);
                s.clip.drop();
                --d->saved.count;
            }
            if (Bitmap* b = bitmap_of(d->s.bitmap)) b->worn_by = 0;
            for (uptr h : { d->s.pen, d->s.brush, d->s.font, d->s.bitmap }) unuse(h);
            d->saved.drop();
            d->s.clip.drop();
            d->visible.drop();
            d->live.drop();
            break;
        }
        default: break;
    }
    g_things.remove(t);
    give(t);
}

inline void unuse(uptr h) {
    Thing* t = g_things.find(h);
    if (t && t->uses && --t->uses == 0 && t->doomed) destroy(t);
}
inline void use(uptr h) {
    if (Thing* t = g_things.find(h)) ++t->uses;
}

constexpr u32 STOCK = 20;
constexpr u32 SYSTEM_COLOURS = 31;

inline constexpr u32 SYSTEM_RGB[SYSTEM_COLOURS] = {
    0xC8C8C8, 0x0B0E1C, 0x2B3553, 0xD5DAE6, 0xF7F8FB, 0xFFFFFF, 0x646B7C, 0x1B2130, 0x1B2130, 0xFFFFFF, 0xC3C8D4, 0xE3E6EE, 0xA6ADBD, 0x3B73E8, 0xFFFFFF, 0xF1F3F8,
    0xA7ADBC, 0x8A90A0, 0x1B2130, 0x6B7284, 0xFFFFFF, 0x6B7284, 0xE2E5EC, 0x1B2130, 0xFFFFFF, 0xF1F3F8, 0x2559C4, 0x43527E, 0xE4E7EF, 0x3B73E8, 0xF7F8FB,
};

struct Kit {
    uptr stock[STOCK];
    uptr system[SYSTEM_COLOURS];
    bool ready;
};
inline constinit Kit g_kit{};

inline uptr make_brush(u32 style, u32 colour, u32 hatch) {
    Brush* b = made<Brush>(BRUSH);
    if (!b) return 0;
    b->style = style;
    b->colour = colour;
    b->hatch = hatch;
    return b->self;
}

inline uptr make_pen(u32 style, i32 width, u32 colour) {
    Pen* p = made<Pen>(PEN);
    if (!p) return 0;
    p->style = style;
    p->width = width < 0 ? -width : width;
    p->colour = colour;
    return p->self;
}

inline uptr make_font(const LogFont& log) {
    Font* f = made<Font>(FONT);
    if (!f) return 0;
    f->log = log;
    f->log.name[31] = 0;
    return f->self;
}

inline LogFont plain_font(i32 height, i32 weight, u8 pitch, const char* name) {
    LogFont f{};
    f.height = height;
    f.weight = weight;
    f.pitch = pitch;
    for (u32 i = 0; name[i] && i < 31; ++i) f.name[i] = static_cast<u8>(name[i]);
    return f;
}

inline void prepare_kit() {
    if (g_kit.ready) return;
    g_kit.ready = true;
    constexpr u32 GREYS[5] = { 0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0x000000 };
    for (u32 i = 0; i < 5; ++i) g_kit.stock[i] = make_brush(BS_SOLID, GREYS[i], 0);
    g_kit.stock[5] = make_brush(BS_NULL, 0, 0);
    g_kit.stock[6] = make_pen(PS_SOLID, 0, 0xFFFFFF);
    g_kit.stock[7] = make_pen(PS_SOLID, 0, 0);
    g_kit.stock[8] = make_pen(PS_NULL, 0, 0);
    g_kit.stock[10] = g_kit.stock[11] = make_font(plain_font(12, 400, 0x31, "Courier"));
    g_kit.stock[12] = make_font(plain_font(12, 400, 0x22, "MS Sans Serif"));
    g_kit.stock[13] = g_kit.stock[14] = make_font(plain_font(16, 700, 0x22, "System"));
    if (Palette* p = made<Palette>(PALETTE)) {
        p->count = 20;
        g_kit.stock[15] = p->self;
    }
    g_kit.stock[16] = make_font(plain_font(15, 400, 0x31, "Fixedsys"));
    g_kit.stock[17] = make_font(plain_font(-11, 400, 0x22, "MS Shell Dlg"));
    g_kit.stock[18] = make_brush(BS_SOLID, 0xFFFFFF, 0);
    g_kit.stock[19] = make_pen(PS_SOLID, 0, 0);
    if (Bitmap* b = make_bitmap(1, 1, 1)) g_kit.stock[9] = b->self;
    for (u32 i = 0; i < SYSTEM_COLOURS; ++i) g_kit.system[i] = make_brush(BS_SOLID, rgb_of(SYSTEM_RGB[i]), 0);
    for (uptr h : g_kit.stock)
        if (Thing* t = g_things.find(h)) t->stock = true;
    for (uptr h : g_kit.system)
        if (Thing* t = g_things.find(h)) t->stock = true;
}

inline void fresh_state(State& s) {
    s = State{};
    prepare_kit();
    s.pen = g_kit.stock[7];
    s.brush = g_kit.stock[0];
    s.font = g_kit.stock[13];
    s.palette = g_kit.stock[15];
    s.paper = 0xFFFFFF;
    s.brush_colour = 0xFFFFFF;
    s.back = OPAQUE;
    s.rop = COPY_PEN;
    s.fill = ALTERNATE;
    s.stretch = 1;
    s.mapping = MM_TEXT;
    s.arc_way = 1;
    s.window_size = s.view_size = { 1, 1 };
    for (uptr h : { s.pen, s.brush, s.font }) use(h);
}

inline Dc* make_dc(u8 kind) {
    Dc* d = made<Dc>(kind);
    if (!d) return nullptr;
    fresh_state(d->s);
    d->stale = true;
    return d;
}

inline void wear_bitmap(Dc& d, Bitmap& b) {
    d.s.bitmap = b.self;
    d.board = b.board;
    d.size = { b.board.w, b.board.h };
    d.origin = {};
    (void)d.visible.set({ 0, 0, b.board.w, b.board.h });
    d.stale = true;
}

inline Dc* memory_dc() {
    Dc* d = make_dc(MEMORY_DC);
    if (!d) return nullptr;
    if (Bitmap* b = bitmap_of(g_kit.stock[9])) {
        wear_bitmap(*d, *b);
        use(b->self);
    }
    return d;
}

inline const Region& live(Dc& d) {
    if (!d.stale) return d.live;
    d.stale = false;
    (void)d.live.copy(d.visible);
    if (d.s.clipped) {
        Region clip;
        (void)clip.copy(d.s.clip);
        clip.move(d.origin.x, d.origin.y);
        (void)mix(d.live, d.live, clip, Mix::And);
        clip.drop();
    }
    (void)keep(d.live, { 0, 0, d.board.w, d.board.h });
    return d.live;
}

inline i32 dev_x(const Dc& d, i32 x) {
    if (d.s.mapping == MM_TEXT) return whole(static_cast<i64>(x) - d.s.window.x + d.s.view.x);
    return whole(static_cast<i64>(scaled(static_cast<i64>(x) - d.s.window.x, d.s.view_size.w, d.s.window_size.w)) + d.s.view.x);
}
inline i32 dev_y(const Dc& d, i32 y) {
    if (d.s.mapping == MM_TEXT) return whole(static_cast<i64>(y) - d.s.window.y + d.s.view.y);
    return whole(static_cast<i64>(scaled(static_cast<i64>(y) - d.s.window.y, d.s.view_size.h, d.s.window_size.h)) + d.s.view.y);
}
inline i32 log_x(const Dc& d, i32 x) {
    if (d.s.mapping == MM_TEXT) return whole(static_cast<i64>(x) - d.s.view.x + d.s.window.x);
    return whole(static_cast<i64>(scaled(static_cast<i64>(x) - d.s.view.x, d.s.window_size.w, d.s.view_size.w)) + d.s.window.x);
}
inline i32 log_y(const Dc& d, i32 y) {
    if (d.s.mapping == MM_TEXT) return whole(static_cast<i64>(y) - d.s.view.y + d.s.window.y);
    return whole(static_cast<i64>(scaled(static_cast<i64>(y) - d.s.view.y, d.s.window_size.h, d.s.view_size.h)) + d.s.window.y);
}
inline i32 dev_w(const Dc& d, i32 w) { return d.s.mapping == MM_TEXT ? w : scaled(w, d.s.view_size.w, d.s.window_size.w); }
inline i32 dev_h(const Dc& d, i32 h) { return d.s.mapping == MM_TEXT ? h : scaled(h, d.s.view_size.h, d.s.window_size.h); }
inline i32 log_w(const Dc& d, i32 w) { return d.s.mapping == MM_TEXT ? w : scaled(w, d.s.window_size.w, d.s.view_size.w); }
inline i32 log_h(const Dc& d, i32 h) { return d.s.mapping == MM_TEXT ? h : scaled(h, d.s.window_size.h, d.s.view_size.h); }

inline Point spot(const Dc& d, i32 x, i32 y) { return { whole(static_cast<i64>(dev_x(d, x)) + d.origin.x), whole(static_cast<i64>(dev_y(d, y)) + d.origin.y) }; }

inline Rect board_rect(const Dc& d, i32 l, i32 t, i32 r, i32 b) {
    const Point p = spot(d, l, t), q = spot(d, r, b);
    return { least(p.x, q.x), least(p.y, q.y), most(p.x, q.x), most(p.y, q.y) };
}

inline void run_of(i32 from, i32 to, i32* low, i32* high) {
    const i32 away = to < from ? 1 : 0;
    *low = least(from, to) + away;
    *high = most(from, to) + away;
}
inline Rect span_rect(const Dc& d, i32 l, i32 t, i32 r, i32 b) {
    const Point p = spot(d, l, t), q = spot(d, r, b);
    Rect out;
    run_of(p.x, q.x, &out.left, &out.right);
    run_of(p.y, q.y, &out.top, &out.bottom);
    return out;
}

inline void mark(Dc& d, const Rect& r) {
    if (d.touched) d.touched(d.surface, r);
}

inline u32 combine(u32 rop, u32 p, u32 s, u32 d) {
    switch (rop) {
        case 0xCC: return s;
        case 0xF0: return p;
        case 0x00: return 0;
        case 0xFF: return ~0u;
        case 0x55: return ~d;
        case 0x5A: return p ^ d;
        case 0x66: return s ^ d;
        case 0x88: return s & d;
        case 0xEE: return s | d;
        case 0xAA: return d;
        case 0x33: return ~s;
        case 0xC0: return p & s;
        case 0x22: return ~s & d;
        case 0xB8: return ((d ^ p) & s) ^ p;
        default: break;
    }
    u32 r = 0;
    for (u32 i = 0; i < 8; ++i)
        if (rop >> i & 1) r |= (i & 4 ? p : ~p) & (i & 2 ? s : ~s) & (i & 1 ? d : ~d);
    return r;
}

constexpr u32 full_rop(u32 rop2) {
    const u32 two = rop2 - 1;
    u32 r = 0;
    for (u32 i = 0; i < 8; ++i) r |= (two >> ((i >> 2 & 1) * 2 + (i & 1)) & 1) << i;
    return r;
}
static_assert(full_rop(COPY_PEN) == 0xF0 && full_rop(7) == 0x5A && full_rop(6) == 0x55 && full_rop(11) == 0xAA);

struct Ink {
    bool none = false;
    bool solid = true;
    u32 raw = 0;
    const Board* tile = nullptr;
    const Board* to = nullptr;
    bool two_tone = false;
    u32 hatch = ~0u;
    bool see_through = false;
    u32 paper = 0;
    Point origin = {};

    bool at(i32 x, i32 y, u32* out) const {
        if (solid) {
            *out = raw;
            return true;
        }
        const u32 px = static_cast<u32>(x - origin.x), py = static_cast<u32>(y - origin.y);
        if (hatch != ~0u) {
            const u32 u = px & 7, v = py & 7;
            bool on = false;
            switch (hatch) {
                case 0: on = v == 3; break;
                case 1: on = u == 4; break;
                case 2: on = u == v; break;
                case 3: on = u + v == 7; break;
                case 4: on = u == 4 || v == 3; break;
                default: on = u == v || u + v == 7; break;
            }
            *out = on ? raw : paper;
            return on || !see_through;
        }
        const i32 tw = tile->w, th = tile->h;
        const i32 tx = ((x - origin.x) % tw + tw) % tw, ty = ((y - origin.y) % th + th) % th;
        const u32 got = tile->get(tx, ty);
        *out = two_tone ? (got ? paper : raw) : tile->same_format(*to) ? got : to->raw(tile->rgb(got));
        return true;
    }
};

inline Ink brush_ink(const Dc& d, uptr h) {
    Ink k;
    const Brush* b = brush_of(h);
    if (!b || b->style == BS_NULL) {
        k.none = true;
        return k;
    }
    const u32 colour = h == g_kit.stock[18] ? d.s.brush_colour : b->colour;
    k.to = &d.board;
    k.origin = { d.s.brush_origin.x + d.origin.x, d.s.brush_origin.y + d.origin.y };
    if (b->style == BS_SOLID) {
        k.raw = d.board.raw(rgb_of(colour));
        return k;
    }
    k.solid = false;
    if (b->style == BS_HATCHED) {
        k.hatch = b->hatch;
        k.raw = d.board.raw(rgb_of(colour));
        k.paper = d.board.raw(rgb_of(d.s.paper));
        k.see_through = d.s.back == TRANSPARENT;
        return k;
    }
    k.tile = &b->tile->board;
    k.two_tone = b->tile->board.depth == 1 && !b->tile->section;
    k.raw = d.board.raw(rgb_of(d.s.ink));
    k.paper = d.board.raw(rgb_of(d.s.paper));
    return k;
}

inline Ink solid_ink(const Dc& d, u32 rgb) {
    Ink k;
    k.raw = d.board.raw(rgb);
    return k;
}

inline void lay(const Board& b, i32 x, i32 y, u32 rop, u32 p) { b.put(x, y, combine(rop, p, 0, rop == 0xF0 ? 0 : b.get(x, y)) & b.all_bits()); }

inline void paint_row(const Board& b, i32 y, i32 l, i32 r, const Ink& ink, u32 rop) {
    if (b.depth == 32 && ink.solid && (rop == 0xF0 || rop == 0)) {
        Point32* line = b.line(y);
        const u32 v = rop ? ink.raw : 0;
        for (i32 x = l; x < r; ++x) line[x] = v;
        return;
    }
    for (i32 x = l; x < r; ++x) {
        u32 p = 0;
        if (ink.at(x, y, &p)) lay(b, x, y, rop, p);
    }
}

inline void paint_rect(Dc& d, const Rect& at, const Ink& ink, u32 rop) {
    if (ink.none && rop != 0x55 && rop != 0 && rop != 0xFF) return;
    for (const Rect& c : live(d).parts) {
        const Rect r = c.common(at);
        for (i32 y = r.top; y < r.bottom; ++y) paint_row(d.board, y, r.left, r.right, ink, rop);
    }
    mark(d, at);
}

inline void paint_region(Dc& d, const Region& where, const Ink& ink, u32 rop) {
    if (ink.none) return;
    Brief<Region> both;
    (void)mix(both, live(d), where, Mix::And);
    for (const Rect& r : both.parts)
        for (i32 y = r.top; y < r.bottom; ++y) paint_row(d.board, y, r.left, r.right, ink, rop);
    mark(d, both.box());
}

inline void round_region(Region& out, const Rect& r, i32 cw, i32 ch) {
    out.clear();
    if (r.empty()) return;
    cw = least(cw, r.w());
    ch = least(ch, r.h());
    if (cw <= 1 || ch <= 1) {
        (void)out.set(r);
        return;
    }
    const f32 a = static_cast<f32>(cw) / 2, b = static_cast<f32>(ch) / 2;
    u32 before = 0, band = 0;
    const i32 half = (ch + 1) / 2;
    for (i32 y = r.top; y < r.bottom; ++y) {
        const i32 from_top = y - r.top, from_bottom = r.bottom - 1 - y, near = least(from_top, from_bottom);
        i32 inset = 0;
        if (near < half) {
            const f32 v = (b - static_cast<f32>(near) - 0.5f) / b;
            const f32 reach = v > 0 ? a * root(1 - v * v) : a;
            inset = most(round_of(a - reach + 0.14f), 0);
        }
        (void)out.span(y, y + 1, r.left + inset, r.right - inset, band);
        out.close_band(before, band);
    }
}

inline void shell_of(Region& out, const Region& shape) {
    Region inner, moved;
    (void)inner.copy(shape);
    constexpr Point WAYS[4] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
    for (const Point& p : WAYS) {
        (void)moved.copy(shape);
        moved.move(p.x, p.y);
        (void)mix(inner, inner, moved, Mix::And);
    }
    (void)mix(out, shape, inner, Mix::Less);
    inner.drop();
    moved.drop();
}

inline bool polygon_region(Region& out, const Point* p, const i32* counts, u32 polygons, u32 rule) {
    out.clear();
    i32 top = 0x7FFFFFFF, bottom = -0x7FFFFFFF;
    u32 all = 0;
    for (u32 k = 0; k < polygons; ++k) {
        for (i32 i = 0; i < counts[k]; ++i, ++all) {
            top = least(top, p[all].y);
            bottom = most(bottom, p[all].y);
        }
    }
    top = most(top, -MOST_SIDE);
    bottom = least(bottom, MOST_SIDE);
    struct Cross {
        i32 x;
        i32 way;
    };
    Brief<List<Cross>> cross;
    u32 before = 0, band = 0;
    for (i32 y = top; y < bottom; ++y) {
        cross.count = 0;
        u32 base = 0;
        for (u32 k = 0; k < polygons; base += static_cast<u32>(counts[k++])) {
            const u32 n = static_cast<u32>(most(counts[k], 0));
            for (u32 i = 0; i < n; ++i) {
                Point a = p[base + i], b = p[base + (i + 1 < n ? i + 1 : 0)];
                if (a.y == b.y) continue;
                const i32 way = a.y < b.y ? 1 : -1;
                if (way < 0) {
                    const Point s = a;
                    a = b;
                    b = s;
                }
                if (y < a.y || y >= b.y) continue;
                const i64 dy = static_cast<i64>(b.y) - a.y, n1 = (static_cast<i64>(y) - a.y) * (static_cast<i64>(b.x) - a.x);
                const i64 up = n1 >= 0 ? (n1 + dy - 1) / dy : -(-n1 / dy);
                const Cross c{ whole(a.x + up), way };
                u32 at = cross.count;
                while (at && cross[at - 1].x > c.x) --at;
                if (!cross.insert(at, c)) return false;
            }
        }
        i32 wind = 0;
        for (u32 i = 0; i + 1 < cross.count; ++i) {
            wind += cross[i].way;
            const bool in = rule == WINDING ? wind != 0 : (i & 1) == 0;
            if (in && !out.span(y, y + 1, cross[i].x, cross[i + 1].x, band)) return false;
        }
        out.close_band(before, band);
    }
    return true;
}

struct Stroke {
    bool none;
    u32 style;
    i32 width;
    Ink ink;
    Ink gap;
    bool gaps;
};

inline Stroke stroke_of(const Dc& d) {
    Stroke k{};
    const Pen* p = pen_of(d.s.pen);
    if (!p || p->style == PS_NULL) {
        k.none = true;
        return k;
    }
    const u32 colour = d.s.pen == g_kit.stock[19] ? d.s.pen_colour : p->colour;
    k.width = most(p->width ? size_of(static_cast<f32>(dev_w(d, p->width))) < 1 ? 1 : static_cast<i32>(size_of(static_cast<f32>(dev_w(d, p->width)))) : 1, 1);
    k.style = k.width > 1 ? static_cast<u32>(PS_SOLID) : p->style == PS_INSIDEFRAME ? static_cast<u32>(PS_SOLID) : p->style;
    k.ink = solid_ink(d, rgb_of(colour));
    k.gap = solid_ink(d, rgb_of(d.s.paper));
    k.gaps = k.style != PS_SOLID && d.s.back == OPAQUE;
    return k;
}

inline bool dash_on(u32 style, u32 at) {
    constexpr u8 PATTERN[5][7] = { { 1, 0 }, { 18, 6, 0 }, { 3, 3, 0 }, { 9, 6, 3, 6, 0 }, { 9, 3, 3, 3, 3, 3, 0 } };
    const u8* p = PATTERN[style < 5 ? style : 0];
    u32 all = 0;
    for (u32 i = 0; p[i]; ++i) all += p[i];
    at %= all;
    for (u32 i = 0; p[i]; ++i) {
        if (at < p[i]) return (i & 1) == 0;
        at -= p[i];
    }
    return true;
}

inline void dot(Dc& d, i32 x, i32 y, const Stroke& k, u32 rop, u32 step) {
    if (!live(d).holds(x, y)) return;
    if (k.style == PS_SOLID || dash_on(k.style, step)) lay(d.board, x, y, rop, k.ink.raw);
    else if (k.gaps) lay(d.board, x, y, rop, k.gap.raw);
}

inline void thin_line(Dc& d, Point a, Point b, const Stroke& k, u32 rop, u32& step, bool with_last) {
    const i64 dx = static_cast<i64>(b.x) - a.x, dy = static_cast<i64>(b.y) - a.y;
    const i64 ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const i32 sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    const Region& clip = live(d);
    const Rect box = clip.box();
    const Rect reach = { least(a.x, b.x), least(a.y, b.y), most(a.x, b.x) + 1, most(a.y, b.y) + 1 };
    if (reach.common(box).empty()) {
        step += static_cast<u32>(ax > ay ? ax : ay);
        return;
    }
    const bool wide = ax >= ay;
    const i64 n = wide ? ax : ay, minor = wide ? ay : ax;
    const bool back = wide ? dy < 0 : dx < 0;
    i64 err = 2 * minor - n - (back ? 0 : 1);
    i32 x = a.x, y = a.y;
    const bool quick = k.style == PS_SOLID && clip.parts.count == 1;
    for (i64 i = 0; i < n + (with_last ? 1 : 0); ++i) {
        if (quick) {
            if (box.holds(x, y)) lay(d.board, x, y, rop, k.ink.raw);
        } else {
            dot(d, x, y, k, rop, step);
        }
        ++step;
        if (wide) x += sx;
        else y += sy;
        if (err >= 0) {
            if (wide) y += sy;
            else x += sx;
            err -= 2 * n;
        }
        err += 2 * minor;
    }
    mark(d, reach);
}

inline void wide_path(Region& all, const Point* p, u32 n, i32 width, bool closed) {
    Brief<Region> piece;
    const i32 half = width / 2;
    for (u32 i = 0; i < n; ++i) {
        const Rect cap = { p[i].x - half, p[i].y - half, p[i].x - half + width, p[i].y - half + width };
        round_region(piece, cap, width, width);
        (void)mix(all, all, piece, Mix::Or);
        if (i + 1 == n && !closed) break;
        const Point a = p[i], b = p[i + 1 < n ? i + 1 : 0];
        if (a.x == b.x && a.y == b.y) continue;
        if (a.x == b.x || a.y == b.y) {
            const Rect r = { least(a.x, b.x) - (a.x == b.x ? half : 0), least(a.y, b.y) - (a.y == b.y ? half : 0), most(a.x, b.x) + (a.x == b.x ? width - half : 0),
                             most(a.y, b.y) + (a.y == b.y ? width - half : 0) };
            (void)add(all, r);
            continue;
        }
        const f32 dx = static_cast<f32>(b.x - a.x), dy = static_cast<f32>(b.y - a.y), length = root(dx * dx + dy * dy);
        const f32 nx = -dy / length * static_cast<f32>(width) / 2, ny = dx / length * static_cast<f32>(width) / 2;
        const f32 ax = static_cast<f32>(a.x), ay = static_cast<f32>(a.y), bx = static_cast<f32>(b.x), by = static_cast<f32>(b.y);
        const Point quad[4] = { { round_of(ax + nx), round_of(ay + ny) }, { round_of(bx + nx), round_of(by + ny) }, { round_of(bx - nx), round_of(by - ny) }, { round_of(ax - nx), round_of(ay - ny) } };
        const i32 four = 4;
        (void)polygon_region(piece, quad, &four, 1, WINDING);
        (void)mix(all, all, piece, Mix::Or);
    }
}

inline void draw_path(Dc& d, const Point* p, u32 n, bool closed) {
    const Stroke k = stroke_of(d);
    if (k.none || n == 0) return;
    const u32 rop = full_rop(d.s.rop);
    if (k.width > 1) {
        Brief<Region> all;
        wide_path(all, p, n, k.width, closed);
        paint_region(d, all, k.ink, rop);
        return;
    }
    u32 step = 0;
    for (u32 i = 0; i + 1 < n; ++i) thin_line(d, p[i], p[i + 1], k, rop, step, false);
    if (closed && n > 1) thin_line(d, p[n - 1], p[0], k, rop, step, false);
}

inline void fill_and_edge(Dc& d, const Region& shape, const Rect& box, i32 cw, i32 ch) {
    const Stroke k = stroke_of(d);
    const Ink ink = brush_ink(d, d.s.brush);
    const u32 rop = full_rop(d.s.rop);
    if (k.none) {
        paint_region(d, shape, ink, rop);
        return;
    }
    Brief<Region> inner, edge;
    if (k.width == 1) {
        shell_of(edge, shape);
        (void)mix(inner, shape, edge, Mix::Less);
    } else {
        const Pen* p = pen_of(d.s.pen);
        const i32 out = p && p->style == PS_INSIDEFRAME ? 0 : k.width / 2, in = k.width - out;
        Brief<Region> outer;
        round_region(outer, box.grown(out, out), cw ? cw + 2 * out : 0, ch ? ch + 2 * out : 0);
        round_region(inner, box.grown(-in, -in), cw ? most(cw - 2 * in, 0) : 0, ch ? most(ch - 2 * in, 0) : 0);
        (void)mix(edge, outer, inner, Mix::Less);
    }
    paint_region(d, inner, ink, rop);
    paint_region(d, edge, k.ink, rop);
}

inline void draw_rectangle(Dc& d, const Rect& r) {
    const Stroke k = stroke_of(d);
    if (r.empty()) return;
    if (k.none || k.width > 1) {
        Brief<Region> shape;
        (void)shape.set(k.none ? Rect{ r.left, r.top, r.right - 1, r.bottom - 1 } : r);
        const Rect box = k.none ? r : Rect{ r.left, r.top, r.right, r.bottom };
        fill_and_edge(d, shape, box, 0, 0);
        return;
    }
    const u32 rop = full_rop(d.s.rop);
    paint_rect(d, r.grown(-1, -1), brush_ink(d, d.s.brush), rop);
    const Point p[4] = { { r.left, r.top }, { r.right - 1, r.top }, { r.right - 1, r.bottom - 1 }, { r.left, r.bottom - 1 } };
    u32 step = 0;
    if (r.w() == 1 || r.h() == 1) {
        thin_line(d, p[0], p[2], k, rop, step, true);
        return;
    }
    for (u32 i = 0; i < 4; ++i) thin_line(d, p[i], p[(i + 1) & 3], k, rop, step, false);
}

struct Turn {
    f32 cx, cy, sx, sy, ex, ey;

    bool holds(i32 x, i32 y) const {
        const f32 px = static_cast<f32>(x) + 0.5f - cx, py = static_cast<f32>(y) + 0.5f - cy;
        const f32 from = sx * py - sy * px, to = ex * py - ey * px, turn = sx * ey - sy * ex, along = sx * ex + sy * ey;
        const bool after = from <= 0, before = to >= 0;
        if (turn == 0 && along > 0) return true;
        return turn < 0 || (turn == 0 && along < 0) ? after && before : after || before;
    }
};

inline void part_of(Region& out, const Region& shape, const Turn& turn) {
    out.clear();
    u32 before = 0, band = 0;
    i32 y = shape.empty() ? 0 : shape.parts[0].top;
    const i32 end = shape.box().bottom;
    for (; y < end; ++y) {
        for (const Rect& r : shape.parts) {
            if (y < r.top || y >= r.bottom) continue;
            i32 from = r.left;
            bool on = false;
            for (i32 x = r.left; x <= r.right; ++x) {
                const bool now = x < r.right && turn.holds(x, y);
                if (now && !on) from = x;
                if (!now && on) (void)out.span(y, y + 1, from, x, band);
                on = now;
            }
        }
        out.close_band(before, band);
    }
}

enum class Slice : u8 { Arc, Pie, Chord };

inline void draw_slice(Dc& d, const Rect& box, Point start, Point end, Slice how) {
    if (box.empty()) return;
    if (d.s.arc_way == 2) {
        const Point s = start;
        start = end;
        end = s;
    }
    const Turn turn{ static_cast<f32>(box.left + box.right) / 2, static_cast<f32>(box.top + box.bottom) / 2, static_cast<f32>(start.x) - static_cast<f32>(box.left + box.right) / 2,
                     static_cast<f32>(start.y) - static_cast<f32>(box.top + box.bottom) / 2, static_cast<f32>(end.x) - static_cast<f32>(box.left + box.right) / 2,
                     static_cast<f32>(end.y) - static_cast<f32>(box.top + box.bottom) / 2 };
    Brief<Region> shape, part, edge;
    round_region(shape, box, box.w(), box.h());
    const Stroke k = stroke_of(d);
    const u32 rop = full_rop(d.s.rop);
    const auto on_edge = [&](f32 x, f32 y) {
        const f32 rx = static_cast<f32>(box.w()) / 2, ry = static_cast<f32>(box.h()) / 2, far = root(x * x / (rx * rx) + y * y / (ry * ry));
        return far > 0 ? Point{ round_of(turn.cx + x / far - 0.5f), round_of(turn.cy + y / far - 0.5f) } : Point{ round_of(turn.cx), round_of(turn.cy) };
    };
    const Point s = on_edge(turn.sx, turn.sy), e = on_edge(turn.ex, turn.ey);
    if (how != Slice::Arc) {
        if (how == Slice::Pie) {
            part_of(part, shape, turn);
        } else {
            Brief<Region> pie, wedge;
            part_of(pie, shape, turn);
            const Point three[3] = { { round_of(turn.cx), round_of(turn.cy) }, s, e };
            const i32 n = 3;
            (void)polygon_region(wedge, three, &n, 1, WINDING);
            const bool big = turn.sx * turn.ey - turn.sy * turn.ex > 0;
            (void)mix(part, pie, wedge, big ? Mix::Or : Mix::Less);
        }
        paint_region(d, part, brush_ink(d, d.s.brush), rop);
    }
    if (k.none) return;
    if (k.width == 1) {
        shell_of(edge, shape);
    } else {
        Brief<Region> outer, inner;
        const i32 out = k.width / 2, in = k.width - out;
        round_region(outer, box.grown(out, out), box.w() + 2 * out, box.h() + 2 * out);
        round_region(inner, box.grown(-in, -in), box.w() - 2 * in, box.h() - 2 * in);
        (void)mix(edge, outer, inner, Mix::Less);
    }
    part_of(part, edge, turn);
    paint_region(d, part, k.ink, rop);
    if (how == Slice::Chord) {
        const Point two[2] = { s, e };
        draw_path(d, two, 2, false);
    } else if (how == Slice::Pie) {
        const Point three[3] = { s, { round_of(turn.cx - 0.5f), round_of(turn.cy - 0.5f) }, e };
        draw_path(d, three, 3, false);
    }
}

struct Blit {
    const Board* from;
    i32 x, y, w, h;
    bool two_tone;
    u32 ink, paper;
    u32 back = 0xFFFFFF;
};

struct Copied {
    u32* pixels = nullptr;
    u64 bytes = 0;
    bool mapped = false;
    ~Copied() { give_pixels(reinterpret_cast<u8*>(pixels), bytes, mapped); }
};

inline bool shares(const Board& a, const Board& b) {
    const auto low = [](const Board& o) { return o.pitch < 0 ? o.row(o.h - 1) : o.top; };
    const auto high = [](const Board& o) { return (o.pitch < 0 ? o.top : o.row(o.h - 1)) + (o.pitch < 0 ? -o.pitch : o.pitch); };
    return low(a) < high(b) && low(b) < high(a);
}

inline u32 seen(const Blit& s, u32 raw) { return s.two_tone ? (raw ? s.paper : s.ink) : s.from->rgb(raw); }

inline u32 averaged(const Blit& s, i64 x0, i64 x1, i64 y0, i64 y1) {
    u64 r = 0, g = 0, b = 0, n = 0;
    for (i64 y = y0; y < y1; ++y) {
        for (i64 x = x0; x < x1; ++x) {
            if (x < 0 || y < 0 || x >= s.from->w || y >= s.from->h) continue;
            const u32 c = seen(s, s.from->get(static_cast<i32>(x), static_cast<i32>(y)));
            r += c >> 16 & 0xFF;
            g += c >> 8 & 0xFF;
            b += c & 0xFF;
            ++n;
        }
    }
    return n ? static_cast<u32>((r + n / 2) / n << 16 | (g + n / 2) / n << 8 | (b + n / 2) / n) : 0;
}

struct Picks {
    i64 first, last;
};
inline Picks picks_of(i64 at, i64 from, i64 to) {
    if (from <= to) {
        const i64 v = ((2 * at + 1) * from - 1) / (2 * to);
        return { v, v };
    }
    const auto start = [&](i64 j) { return j <= 0 ? 0 : j >= to ? from : (2 * from * j - to) / (2 * to) + 1; };
    return { start(at), start(at + 1) - 1 };
}

inline bool blit(Dc& d, i32 dx, i32 dy, i32 dw, i32 dh, Blit s, u32 rop, const Ink& ink, u32 skip = CLR_INVALID, u32 stretch = 3) {
    if (dw == 0 || dh == 0 || s.w == 0 || s.h == 0) return true;
    const bool flip_x = (dw < 0) != (s.w < 0), flip_y = (dh < 0) != (s.h < 0);
    if (dw < 0) {
        dx += dw + 1;
        dw = -dw;
    }
    if (dh < 0) {
        dy += dh + 1;
        dh = -dh;
    }
    if (s.w < 0) {
        s.x += s.w + 1;
        s.w = -s.w;
    }
    if (s.h < 0) {
        s.y += s.h + 1;
        s.h = -s.h;
    }
    const Rect to = { dx, dy, whole(static_cast<i64>(dx) + dw), whole(static_cast<i64>(dy) + dh) };
    const Rect part = to.common(live(d).box());
    if (part.empty()) return true;
    const bool same = dw == s.w && dh == s.h, straight = same && !flip_x && !flip_y;
    const bool smooth = !same && stretch == HALFTONE && skip == CLR_INVALID;
    const bool merge = !smooth && skip == CLR_INVALID && stretch < 3 && (dw < s.w || dh < s.h);
    Copied copied;
    Board held;
    if (shares(*s.from, d.board)) {
        const Rect area = Rect{ s.x, s.y, s.x + s.w, s.y + s.h }.common({ 0, 0, s.from->w, s.from->h });
        if (area.empty()) return true;
        copied.bytes = static_cast<u64>(area.w()) * static_cast<u64>(area.h()) * 4;
        copied.pixels = reinterpret_cast<u32*>(take_pixels(copied.bytes, &copied.mapped));
        if (!copied.pixels) return false;
        for (i32 y = area.top; y < area.bottom; ++y)
            for (i32 x = area.left; x < area.right; ++x) copied.pixels[static_cast<i64>(y - area.top) * area.w() + (x - area.left)] = seen(s, s.from->get(x, y));
        held = Board{ reinterpret_cast<u8*>(copied.pixels), area.w(), area.h(), area.w() * 4ll, 32, true, 0, nullptr, {} };
        held.usual_masks();
        s.from = &held;
        s.x -= area.left;
        s.y -= area.top;
        s.two_tone = false;
    }
    const Board& b = d.board;
    const bool to_two = b.depth == 1 && s.from->depth != 1;
    const bool raw_copy = !s.two_tone && !to_two && s.from->same_format(b);
    const auto merged = [&](const Picks& u, const Picks& v) {
        u32 out = stretch == 1 ? 0xFFFFFF : 0;
        for (i64 y = v.first; y <= v.last; ++y)
            for (i64 x = u.first; x <= u.last; ++x) {
                const i64 px = s.x + (flip_x ? s.w - 1 - x : x), py = s.y + (flip_y ? s.h - 1 - y : y);
                if (px < 0 || py < 0 || px >= s.from->w || py >= s.from->h) continue;
                const u32 one = seen(s, s.from->get(static_cast<i32>(px), static_cast<i32>(py)));
                out = stretch == 1 ? out & one : out | one;
            }
        return out;
    };
    for (const Rect& c : live(d).parts) {
        const Rect r = c.common(to);
        for (i32 y = r.top; y < r.bottom; ++y) {
            const Picks down = same ? Picks{ y - dy, y - dy } : picks_of(y - dy, s.h, dh);
            i64 v = flip_y ? down.last : down.first;
            if (flip_y) v = s.h - 1 - v;
            const i64 sy = s.y + v;
            if (!smooth && !merge && (sy < 0 || sy >= s.from->h)) continue;
            if (straight && raw_copy && rop == COPY && b.depth == 32 && skip == CLR_INVALID) {
                const i64 from = static_cast<i64>(s.x) + r.left - dx, l = from < 0 ? r.left - from : r.left;
                const i64 past = static_cast<i64>(s.x) + r.right - dx - s.from->w, e = past > 0 ? r.right - past : r.right;
                if (l < e) __builtin_memcpy(b.line(y) + l, s.from->line(static_cast<i32>(sy)) + s.x + (l - dx), static_cast<usize>(e - l) * 4);
                continue;
            }
            for (i32 x = r.left; x < r.right; ++x) {
                u32 colour = 0, raw = 0;
                bool ready = false;
                if (smooth) {
                    i64 x0 = static_cast<i64>(x - dx) * s.w / dw, x1 = (static_cast<i64>(x - dx + 1) * s.w + dw - 1) / dw;
                    i64 y0 = static_cast<i64>(y - dy) * s.h / dh, y1 = (static_cast<i64>(y - dy + 1) * s.h + dh - 1) / dh;
                    if (flip_x) {
                        const i64 t = s.w - x1;
                        x1 = s.w - x0;
                        x0 = t;
                    }
                    if (flip_y) {
                        const i64 t = s.h - y1;
                        y1 = s.h - y0;
                        y0 = t;
                    }
                    colour = averaged(s, s.x + x0, s.x + x1, s.y + y0, s.y + y1);
                } else if (merge) {
                    colour = merged(picks_of(x - dx, s.w, dw), down);
                } else {
                    const Picks across = same ? Picks{ x - dx, x - dx } : picks_of(x - dx, s.w, dw);
                    i64 u = flip_x ? across.first : across.last;
                    if (flip_x) u = s.w - 1 - u;
                    const i64 sx = s.x + u;
                    if (sx < 0 || sx >= s.from->w) continue;
                    raw = s.from->get(static_cast<i32>(sx), static_cast<i32>(sy));
                    ready = raw_copy;
                    if (!ready || skip != CLR_INVALID) colour = seen(s, raw);
                    if (skip != CLR_INVALID && colour == skip) continue;
                }
                const u32 v2 = ready ? raw : to_two ? (colour == s.back) : b.raw(colour);
                u32 p = 0;
                if (rop != COPY && !ink.none) (void)ink.at(x, y, &p);
                b.put(x, y, rop == COPY ? v2 : combine(rop, p, v2, b.get(x, y)) & b.all_bits());
            }
        }
    }
    mark(d, part);
    return true;
}

struct Metrics {
    i32 ascent, descent, average, widest, em;
};

inline bool ask_for_letters();

inline bool same_start(const u16* name, const char* start) {
    for (u32 i = 0; start[i]; ++i) {
        const u16 c = name[i] >= 'A' && name[i] <= 'Z' ? static_cast<u16>(name[i] + 32) : name[i];
        if (c != static_cast<u8>(start[i])) return false;
    }
    return true;
}

inline bool even_font(const LogFont& f) {
    if ((f.pitch & 3) == 1 || (f.pitch & 0xF0) == 0x30) return true;
    for (const char* n : { "courier", "consol", "lucida console", "lucida sans typewriter", "cascadia", "terminal", "fixedsys", "monospac", "dejavu sans mono" })
        if (same_start(f.name, n)) return true;
    return false;
}

inline Style style_of(const Dc* d, const LogFont& f) {
    (void)ask_for_letters();
    const bool even = even_font(f), strong = f.weight >= 600;
    Style s{ even ? strong ? Face::MonoStrong : Face::Mono : strong ? Face::Strong : Face::Plain, f.italic ? static_cast<u8>(1) : static_cast<u8>(0), 0 };
    i32 h = f.height ? f.height : -12;
    if (d) h = f.height ? dev_h(*d, h) * (dev_h(*d, 1000) < 0 ? -1 : 1) : -12;
    const Sheet& sheet = g_letters.sets[static_cast<u32>(s.face)];
    if (h > 0 && sheet.units > 0) h = round_of(static_cast<f32>(h) * sheet.units / (sheet.up + sheet.down));
    s.pixels = static_cast<u16>(within(h < 0 ? -h : h, 1, 2000));
    return s;
}

inline const LogFont& log_font(const Dc& d) {
    const Font* f = font_of(d.s.font);
    static const LogFont NONE = plain_font(16, 400, 0, "System");
    return f ? f->log : NONE;
}

inline Metrics metrics_of(const Style& s) {
    const Sheet& sheet = g_letters.sets[static_cast<u32>(s.face)];
    if (sheet.units == 0) return { most(s.pixels * 9 / 10, 1), most(s.pixels / 4, 1), most(s.pixels / 2, 1), s.pixels, s.pixels };
    Metrics m{ most(round_of(sheet.up * s.pixels / sheet.units), 1), most(round_of(sheet.down * s.pixels / sheet.units), 0), 0, 0, s.pixels };
    m.average = advance_of(s, glyph_of(s.face, 'x'));
    m.widest = s.face >= Face::Mono ? m.average : most(advance_of(s, glyph_of(s.face, 'W')), 2 * s.pixels);
    return m;
}

inline u32 letter_at(const u16* text, u32 n, u32 i, u32* units) {
    *units = 1;
    const u32 c = text[i];
    if (c < 0xD800 || c >= 0xDC00 || i + 1 >= n || text[i + 1] < 0xDC00 || text[i + 1] >= 0xE000) return c;
    *units = 2;
    return 0x10000 + ((c - 0xD800) << 10) + (text[i + 1] - 0xDC00u);
}

inline bool shows(u32 letter) { return letter >= 0x20 && letter != 0x7F && letter != 0xFEFF && !(letter >= 0x200B && letter <= 0x200F); }

struct Pace {
    i32 extra, break_extra, break_count;
};

inline i32 step_of(const Style& s, u32 letter, const Pace& p) {
    const i32 w = shows(letter) ? advance_of(s, glyph_of(s.face, letter)) : letter < 0x20 ? 0 : 0;
    return w + p.extra + (letter == ' ' && p.break_count ? p.break_extra / p.break_count : 0);
}

inline Pace pace_of(const Dc& d) { return { dev_w(d, d.s.extra), dev_w(d, d.s.break_extra), d.s.break_count }; }

inline i32 text_width(const Style& s, const u16* text, u32 n, const Pace& p) {
    i64 w = 0;
    for (u32 i = 0, k = 0; i < n; i += k) w += step_of(s, letter_at(text, n, i, &k), p);
    return whole(w);
}

inline void lay_mask(Dc& d, const Region& where, i32 x, i32 y, const Mask& m, u32 rgb) {
    const Rect all = { x + m.x, y + m.y, x + m.x + m.w, y + m.y + m.h };
    const Board& b = d.board;
    for (const Rect& c : where.parts) {
        const Rect r = c.common(all);
        for (i32 row = r.top; row < r.bottom; ++row) {
            const u8* cover = m.cover + static_cast<i64>(row - all.top) * m.w - all.left;
            for (i32 at = r.left; at < r.right; ++at) {
                const u32 a = cover[at];
                if (a == 0) continue;
                if (b.depth == 32 && b.plain) {
                    Point32& v = b.line(row)[at];
                    v = between(v & 0xFFFFFF, rgb, a);
                } else if (b.depth == 1) {
                    if (a >= 128) b.put(at, row, b.raw(rgb));
                } else {
                    b.put(at, row, b.raw(between(b.rgb(b.get(at, row)), rgb, a)));
                }
            }
        }
    }
}

inline void lay_path(Dc& d, Outline& path, u32 rgb, u32 alpha = 255) {
    Mask m{};
    if (!make_mask(path, &m) || !m.cover) return;
    if (alpha < 255)
        for (i64 i = 0; i < static_cast<i64>(m.w) * m.h; ++i) m.cover[i] = static_cast<u8>(m.cover[i] * alpha / 255);
    lay_mask(d, live(d), 0, 0, m, rgb);
    mark(d, { m.x, m.y, m.x + m.w, m.y + m.h });
    give(m.cover);
}

constexpr u32 TA_UPDATECP = 1, TA_RIGHT = 2, TA_CENTER = 6, TA_BOTTOM = 8, TA_BASELINE = 24;
constexpr u32 ETO_OPAQUE = 2, ETO_CLIPPED = 4, ETO_GLYPHS = 16;

inline bool write_text(Dc& d, i32 x, i32 y, u32 options, const Rect* box, const u16* text, u32 n, const i32* steps) {
    const LogFont& f = log_font(d);
    const Style s = style_of(&d, f);
    const Metrics m = metrics_of(s);
    const Pace pace = pace_of(d);
    Rect at{};
    if (box) {
        at = board_rect(d, box->left, box->top, box->right, box->bottom);
        if (options & ETO_OPAQUE) paint_rect(d, at, solid_ink(d, rgb_of(d.s.paper)), 0xF0);
    }
    if (n == 0) return true;
    i64 wide = 0;
    for (u32 i = 0, k = 0; i < n; i += k) {
        const u32 c = letter_at(text, n, i, &k);
        wide += steps ? dev_w(d, steps[i]) + (k > 1 ? dev_w(d, steps[i + 1]) : 0) : step_of(s, c, pace);
    }
    const bool moves = (d.s.align & TA_UPDATECP) != 0;
    Point p = moves ? spot(d, d.s.at.x, d.s.at.y) : spot(d, x, y);
    const u32 across = d.s.align & 6, down = d.s.align & 24;
    if (across == TA_RIGHT) p.x -= whole(wide);
    else if (across == TA_CENTER) p.x -= whole(wide / 2);
    if (down == TA_BASELINE) p.y -= m.ascent;
    else if (down == TA_BOTTOM) p.y -= m.ascent + m.descent;
    if (moves && across == TA_RIGHT) d.s.at.x -= log_w(d, whole(wide));
    else if (moves && across == 0) d.s.at.x += log_w(d, whole(wide));
    const Rect line = { p.x, p.y, whole(p.x + wide), p.y + m.ascent + m.descent };
    if (d.s.back == OPAQUE && !(box && (options & ETO_OPAQUE) && at.common(line) == line)) {
        const Rect under = box && (options & ETO_CLIPPED) ? line.common(at) : line;
        if (!under.empty()) paint_rect(d, under, solid_ink(d, rgb_of(d.s.paper)), 0xF0);
    }
    Brief<Region> less;
    const Region* where = &live(d);
    if (box && (options & ETO_CLIPPED)) {
        (void)mix(less, *where, at, Mix::And);
        where = &less;
    }
    const u32 rgb = rgb_of(d.s.ink);
    i64 pen = p.x;
    for (u32 i = 0, k = 0; i < n; i += k) {
        const u32 c = letter_at(text, n, i, &k);
        if (options & ETO_GLYPHS || shows(c)) {
            const u32 g = options & ETO_GLYPHS ? c : glyph_of(s.face, c);
            const Mask* mask = g_prints.find(s, g);
            if (mask && mask->cover) lay_mask(d, *where, whole(pen), p.y + m.ascent, *mask, rgb);
        }
        pen += steps ? dev_w(d, steps[i]) + (k > 1 ? dev_w(d, steps[i + 1]) : 0) : step_of(s, c, pace);
    }
    const i32 thick = most(s.pixels / 14, 1);
    for (const i32 high : { f.underline ? p.y + m.ascent + thick : -1, f.struck ? p.y + m.ascent - s.pixels / 3 : -1 }) {
        if (high < 0) continue;
        for (const Rect& c : where->parts) {
            const Rect r = c.common({ line.left, high, line.right, high + thick });
            for (i32 row = r.top; row < r.bottom; ++row) paint_row(d.board, row, r.left, r.right, solid_ink(d, rgb), 0xF0);
        }
    }
    mark(d, line.grown(s.pixels / 2, s.pixels / 4));
    return true;
}

}
