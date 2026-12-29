#pragma once
#include "resources.hpp"

namespace pehost::gui {

constexpr u8 ICON = 30;
constexpr u32 MOST_ICON = 512;

enum class Shape : u8 { Arrow, Hand, Text, Cross, Move, Wide, Tall, Falling, Rising, None };

struct Icon : Thing {
    i32 w, h;
    u32* pixels;
    Point hot;
    bool cursor;
    Shape shape;
    u32 number;
    uptr module;
};
inline Icon* icon_of(uptr h) { return thing<Icon>(h, ICON); }

inline i32 px(i32 v) { return g_screen.aware ? (v * g_screen.scale + 50) / 100 : v; }

inline u32 theme(u32 which) { return SYSTEM_RGB[which]; }
constexpr u32 LINE = 0xC3C8D4, SOFT = 0xE3E7F0, PRESSED = 0xD5DBE9, HOT = 0xE9EDF7, FAINT = 0xA6ADBD, ACCENT = 0x3B73E8, DEEP = 0x2F61CC, PALE = 0xDCE7FC;
constexpr u32 COLOR_SCROLL = 0, COLOR_BACKGROUND = 1, COLOR_MENU = 4, COLOR_WINDOW = 5, COLOR_WINDOWTEXT = 8, COLOR_HIGHLIGHT = 13, COLOR_HIGHLIGHTTEXT = 14, COLOR_FACE = 15, COLOR_GRAYTEXT = 17, COLOR_BTNTEXT = 18, COLOR_INFOTEXT = 23, COLOR_INFO = 24, COLOR_MENUHILIGHT = 29, COLOR_MENUBAR = 30;

inline void fill(Dc& d, const Rect& r, u32 rgb) { paint_rect(d, r, solid_ink(d, rgb), 0xF0); }

inline void fill_round(Dc& d, const Rect& r, i32 radius, u32 rgb, u32 alpha = 255) {
    if (r.empty()) return;
    Brief<Outline> path;
    const f32 k = static_cast<f32>(least(radius, least(r.w(), r.h()) / 2));
    if (k < 1) {
        path.start({ static_cast<f32>(r.left), static_cast<f32>(r.top) });
        path.line({ static_cast<f32>(r.right), static_cast<f32>(r.top) });
        path.line({ static_cast<f32>(r.right), static_cast<f32>(r.bottom) });
        path.line({ static_cast<f32>(r.left), static_cast<f32>(r.bottom) });
        path.close();
    } else {
        path.round_box(static_cast<f32>(r.left), static_cast<f32>(r.top), static_cast<f32>(r.right), static_cast<f32>(r.bottom), k, k);
    }
    lay_path(d, path, rgb, alpha);
}
inline void ring_open(Dc& d, const Rect& r, i32 radius, u32 edge, i32 wide) {
    const Rect in = r.grown(-wide, -wide);
    if (r.empty() || in.empty()) return;
    Brief<Outline> path;
    const f32 k = static_cast<f32>(most(least(radius, least(r.w(), r.h()) / 2), 1)), j = k > static_cast<f32>(wide) ? k - static_cast<f32>(wide) : 0.01f;
    path.round_box(static_cast<f32>(r.left), static_cast<f32>(r.top), static_cast<f32>(r.right), static_cast<f32>(r.bottom), k, k);
    path.round_box(static_cast<f32>(in.right), static_cast<f32>(in.top), static_cast<f32>(in.left), static_cast<f32>(in.bottom), -j, j);
    lay_path(d, path, edge);
}
inline void ring_round(Dc& d, const Rect& r, i32 radius, u32 edge, u32 inside, i32 wide = 1) {
    if (inside == CLR_INVALID) {
        ring_open(d, r, radius, edge, wide);
        return;
    }
    fill_round(d, r, radius, edge);
    fill_round(d, r.grown(-wide, -wide), radius - wide, inside);
}

enum class Way : u8 { Up, Down, Left, Right };

inline void chevron(Dc& d, const Rect& r, Way way, u32 rgb, i32 size) {
    const f32 cx = static_cast<f32>(r.left + r.right) / 2, cy = static_cast<f32>(r.top + r.bottom) / 2, s = static_cast<f32>(size) / 2, wide = s * 0.36f + 0.7f;
    const bool level = way == Way::Up || way == Way::Down;
    const f32 k = way == Way::Up || way == Way::Left ? -0.5f : 0.5f;
    Brief<Outline> path;
    const Spot tip = level ? Spot{ cx, cy + s * k } : Spot{ cx + s * k, cy };
    const Spot a = level ? Spot{ cx - s, cy - s * k } : Spot{ cx - s * k, cy - s }, b = level ? Spot{ cx + s, cy - s * k } : Spot{ cx - s * k, cy + s };
    path.stroke(a, tip, wide);
    lay_path(d, path, rgb);
    path.clear();
    path.stroke(tip, b, wide);
    lay_path(d, path, rgb);
}
inline void tick(Dc& d, const Rect& r, u32 rgb) {
    const f32 x = static_cast<f32>(r.left), y = static_cast<f32>(r.top), s = static_cast<f32>(least(r.w(), r.h()));
    Brief<Outline> path;
    path.stroke({ x + s * 0.20f, y + s * 0.50f }, { x + s * 0.44f, y + s * 0.74f }, s * 0.14f);
    lay_path(d, path, rgb);
    path.clear();
    path.stroke({ x + s * 0.39f, y + s * 0.74f }, { x + s * 0.82f, y + s * 0.27f }, s * 0.14f);
    lay_path(d, path, rgb);
}
inline void disc(Dc& d, const Rect& r, u32 rgb) { fill_round(d, r, least(r.w(), r.h()) / 2, rgb); }

struct Mood {
    bool off = false, down = false, on = false, hot = false, half = false, first = false, focus = false;
};

inline void push_face(Dc& d, const Rect& r, const Mood& m) {
    const bool lit = m.first || m.focus;
    ring_round(d, r, px(5), m.off ? SOFT : lit ? ACCENT : LINE, m.off ? theme(COLOR_FACE) : m.down || m.on ? PRESSED : m.hot ? HOT : 0xFFFFFF, m.focus && !m.off ? px(1) + 1 : 1);
}
inline void check_face(Dc& d, const Rect& r, const Mood& m) {
    if (m.on || m.half) {
        fill_round(d, r, px(3), m.off ? FAINT : m.down ? DEEP : ACCENT);
        if (m.half) fill(d, { r.left + r.w() / 4, r.top + r.h() / 2 - px(1), r.right - r.w() / 4, r.top + r.h() / 2 + px(1) }, 0xFFFFFF);
        else tick(d, r, 0xFFFFFF);
        return;
    }
    ring_round(d, r, px(3), m.off ? LINE : m.hot ? ACCENT : FAINT, m.off ? theme(COLOR_FACE) : m.down ? PRESSED : 0xFFFFFF);
}
inline void radio_face(Dc& d, const Rect& r, const Mood& m) {
    disc(d, r, m.on ? (m.off ? FAINT : m.down ? DEEP : ACCENT) : m.off ? LINE : m.hot ? ACCENT : FAINT);
    if (m.on) disc(d, r.grown(-r.w() * 3 / 10, -r.h() * 3 / 10), 0xFFFFFF);
    else disc(d, r.grown(-1, -1), m.off ? theme(COLOR_FACE) : m.down ? PRESSED : 0xFFFFFF);
}
inline void field_face(Dc& d, const Rect& r, bool focus, bool off) { ring_round(d, r, px(4), focus ? ACCENT : LINE, off ? theme(COLOR_FACE) : 0xFFFFFF, focus ? px(1) + 1 : 1); }

inline void wash(Icon& i) {
    for (i64 k = 0; k < static_cast<i64>(i.w) * i.h; ++k) {
        const u32 c = i.pixels[k], a = c >> 24;
        i.pixels[k] = a << 24 | mixed_part(0, c >> 16 & 0xFF, a) << 16 | mixed_part(0, c >> 8 & 0xFF, a) << 8 | mixed_part(0, c & 0xFF, a);
    }
}

inline Icon* make_icon(i32 w, i32 h, bool cursor) {
    if (w <= 0 || h <= 0 || w > static_cast<i32>(MOST_ICON) || h > static_cast<i32>(MOST_ICON)) return nullptr;
    u32* pixels = static_cast<u32*>(take(static_cast<u64>(w) * static_cast<u64>(h) * 4));
    Icon* i = pixels ? made<Icon>(ICON) : nullptr;
    if (!i) {
        give(pixels);
        return nullptr;
    }
    __builtin_memset(pixels, 0, static_cast<usize>(w) * static_cast<usize>(h) * 4);
    i->w = w;
    i->h = h;
    i->pixels = pixels;
    i->cursor = cursor;
    i->hot = { w / 2, h / 2 };
    return i;
}

inline Icon* icon_from_bits(const u8* data, u32 bytes, bool cursor) {
    Point hot{};
    if (cursor) {
        if (bytes < 4) return nullptr;
        hot = { data[0] | data[1] << 8, data[2] | data[3] << 8 };
        data += 4;
        bytes -= 4;
    }
    Picture p;
    if (bytes < 40 || (data[0] == 0x89 && data[1] == 'P') || !read_picture_head(data, 0, &p, bytes) || p.board.h < 2) return nullptr;
    const i32 w = p.board.w, h = p.board.h / 2;
    const i64 colour_bytes = p.board.pitch * h, mask_pitch = pitch_of(w, 1, 4);
    const u32 depth = p.board.depth;
    if (static_cast<i64>(p.head_bytes) + colour_bytes > bytes) return nullptr;
    const bool masked = static_cast<i64>(p.head_bytes) + colour_bytes + mask_pitch * h <= bytes;
    Icon* i = make_icon(w, h, cursor);
    if (!i) return nullptr;
    if (cursor) i->hot = hot;
    point_at(p, const_cast<u8*>(data) + p.head_bytes, h);
    bool own = false;
    for (i32 y = 0; depth == 32 && y < h && !own; ++y)
        for (i32 x = 0; x < w && !own; ++x) own = p.board.get(x, y) >> 24;
    const u8* mask = data + p.head_bytes + colour_bytes;
    for (i32 y = 0; y < h; ++y) {
        const u8* row = mask + mask_pitch * (h - 1 - y);
        for (i32 x = 0; x < w; ++x) {
            const u32 raw = p.board.get(x, y), rgb = p.board.rgb(raw);
            const bool clear = masked && (row[x >> 3] >> (7 - (x & 7)) & 1);
            const u32 a = own ? raw >> 24 : clear ? rgb ? 255u : 0u : 255u;
            i->pixels[static_cast<i64>(y) * w + x] = a << 24 | (own || !clear ? rgb : 0);
        }
    }
    wash(*i);
    return i;
}

inline i32 best_of_group(const Leafed& group, bool cursor, i32 wanted, u32* id) {
    const auto half = [&](u32 at) { return at + 2 <= group.bytes ? static_cast<u32>(group.data[at] | group.data[at + 1] << 8) : 0u; };
    const u32 count = half(4);
    i32 best = -1, best_side = 0;
    u32 best_depth = 0;
    for (u32 i = 0; i < count && 6 + 14 * (i + 1) <= group.bytes; ++i) {
        const u32 at = 6 + 14 * i;
        const i32 side = cursor ? static_cast<i32>(half(at)) : group.data[at] ? group.data[at] : 256;
        const u32 depth = half(at + 6);
        if (side >= 256 && best >= 0) continue;
        const auto miss = [wanted](i32 s) { return s >= wanted ? s - wanted : 2 * (wanted - s); };
        if (best >= 0 && (miss(side) > miss(best_side) || (side == best_side && depth <= best_depth))) continue;
        best = static_cast<i32>(i);
        best_side = side;
        best_depth = depth;
        *id = half(at + 12);
    }
    return best;
}

inline Icon* icon_from_module(uptr module, const u16* name, bool cursor, i32 wanted) {
    Leafed group, one;
    u32 id = 0;
    if (!find_numbered(module, cursor ? RT_GROUP_CURSOR : RT_GROUP_ICON, name, &group) || best_of_group(group, cursor, wanted, &id) < 0) return nullptr;
    if (!find_numbered(module, cursor ? RT_CURSOR : RT_ICON, numbered(id), &one)) return nullptr;
    return icon_from_bits(one.data, one.bytes, cursor);
}

inline Icon* resized(const Icon& from, i32 w, i32 h) {
    Icon* to = make_icon(w, h, from.cursor);
    if (!to) return nullptr;
    to->hot = { from.hot.x * w / from.w, from.hot.y * h / from.h };
    to->shape = from.shape;
    for (i32 y = 0; y < h; ++y) {
        const i32 y0 = y * from.h / h, y1 = most(((y + 1) * from.h + h - 1) / h, y0 + 1);
        for (i32 x = 0; x < w; ++x) {
            const i32 x0 = x * from.w / w, x1 = most(((x + 1) * from.w + w - 1) / w, x0 + 1);
            u32 sum[4] = {}, n = 0;
            for (i32 sy = y0; sy < y1 && sy < from.h; ++sy) {
                for (i32 sx = x0; sx < x1 && sx < from.w; ++sx, ++n)
                    for (u32 c = 0; c < 4; ++c) sum[c] += from.pixels[static_cast<i64>(sy) * from.w + sx] >> (8 * c) & 0xFF;
            }
            u32 v = 0;
            for (u32 c = 0; n && c < 4; ++c) v |= (sum[c] + n / 2) / n << (8 * c);
            to->pixels[static_cast<i64>(y) * w + x] = v;
        }
    }
    return to;
}

inline Board board_of(const Icon& i) {
    Board b{ reinterpret_cast<u8*>(i.pixels), i.w, i.h, i.w * 4ll, 32, true, 0, nullptr, {} };
    b.usual_masks();
    return b;
}

inline void drop_icon(Icon* i) {
    give(i->pixels);
    i->pixels = nullptr;
    g_things.remove(i);
    give(i);
}

inline void draw_icon(Dc& d, Point at, const Icon& icon, i32 w, i32 h) {
    if (w <= 0 || h <= 0) return;
    Icon* other = w == icon.w && h == icon.h ? nullptr : resized(icon, w, h);
    const Icon& i = other ? *other : icon;
    blend(d, { at.x, at.y, at.x + i.w, at.y + i.h }, board_of(i), { 0, 0, i.w, i.h }, 255, true);
    if (other) drop_icon(other);
}

inline void lay_sign(Icon& icon, u32 number) {
    Board b = board_of(icon);
    Dc d{};
    d.board = b;
    (void)d.live.set({ 0, 0, icon.w, icon.h });
    const i32 s = icon.w;
    const Rect all = { s / 16, s / 16, s - s / 16, s - s / 16 };
    const auto letter = [&](u32 c, u32 rgb) {
        const Style style{ Face::Strong, 0, static_cast<u16>(s * 11 / 16) };
        const u32 g = glyph_of(style.face, c);
        const Metrics m = metrics_of(style);
        if (const Mask* mask = g_prints.find(style, g)) lay_mask(d, d.live, (s - advance_of(style, g) + 1) / 2, (s - m.ascent - m.descent) / 2 + m.ascent, *mask, rgb);
    };
    const f32 f = static_cast<f32>(s);
    Brief<Outline> path;
    switch (number) {
        case 32513: {
            disc(d, all, 0xD64545);
            for (const f32 way : { 1.0f, -1.0f }) {
                path.clear();
                path.stroke({ f * 0.33f, f * (0.5f - 0.17f * way) }, { f * 0.67f, f * (0.5f + 0.17f * way) }, f * 0.09f);
                lay_path(d, path, 0xFFFFFF);
            }
            break;
        }
        case 32514:
            disc(d, all, ACCENT);
            letter('?', 0xFFFFFF);
            break;
        case 32515:
            path.start({ f * 0.5f, f * 0.08f });
            path.line({ f * 0.96f, f * 0.90f });
            path.line({ f * 0.04f, f * 0.90f });
            path.close();
            lay_path(d, path, 0xF2B233);
            fill_round(d, { s * 15 / 32, s * 12 / 32, s * 17 / 32, s * 21 / 32 }, 1, 0x2A2F3D);
            disc(d, { s * 15 / 32, s * 23 / 32, s * 17 / 32, s * 25 / 32 }, 0x2A2F3D);
            break;
        case 32516:
            disc(d, all, ACCENT);
            letter('i', 0xFFFFFF);
            break;
        case 32518:
            path.start({ f * 0.5f, f * 0.06f });
            path.line({ f * 0.9f, f * 0.2f });
            path.curve({ f * 0.9f, f * 0.75f }, { f * 0.5f, f * 0.95f });
            path.curve({ f * 0.1f, f * 0.75f }, { f * 0.1f, f * 0.2f });
            path.close();
            lay_path(d, path, ACCENT);
            break;
        default:
            ring_round(d, { s / 16, s / 8, s - s / 16, s - s / 8 }, s / 10, 0x8A93A8, 0xFFFFFF);
            fill(d, { s / 16 + 1, s / 8 + s / 16, s - s / 16 - 1, s / 4 + s / 16 }, ACCENT);
            break;
    }
    d.live.drop();
}

inline void paint_sign(Icon& icon, u32 number) {
    const i64 count = static_cast<i64>(icon.w) * icon.h;
    u32* dark = static_cast<u32*>(take(static_cast<u64>(count) * 4));
    lay_sign(icon, number);
    if (!dark) return;
    for (i64 k = 0; k < count; ++k) {
        dark[k] = icon.pixels[k] & 0xFFFFFF;
        icon.pixels[k] = 0xFFFFFF;
    }
    lay_sign(icon, number);
    for (i64 k = 0; k < count; ++k) {
        const i32 gap = static_cast<i32>(icon.pixels[k] >> 8 & 0xFF) - static_cast<i32>(dark[k] >> 8 & 0xFF);
        icon.pixels[k] = dark[k] | static_cast<u32>(255 - within(gap, 0, 255)) << 24;
    }
    give(dark);
}

inline Shape shape_of_number(u32 number) {
    switch (number) {
        case 32513: return Shape::Text;
        case 32515: return Shape::Cross;
        case 32640: case 32646: return Shape::Move;
        case 32642: return Shape::Falling;
        case 32643: return Shape::Rising;
        case 32644: return Shape::Wide;
        case 32645: return Shape::Tall;
        case 32649: return Shape::Hand;
        default: return Shape::Arrow;
    }
}

inline Icon* shared_icon(uptr module, const u16* name, bool cursor, i32 wanted) {
    if (!is_number(name)) return nullptr;
    const u32 number = number_of(name);
    for (Thing* t : g_things.items) {
        if (!t || t->kind != ICON) continue;
        Icon* i = static_cast<Icon*>(t);
        if (i->stock && i->module == module && i->number == number && i->cursor == cursor && (cursor || i->w == wanted || module)) return i;
    }
    return nullptr;
}

inline i32 usual_side(bool small) { return small ? px(16) : px(32); }

inline uptr load_icon(uptr module, const u16* name, bool cursor, i32 wanted, bool share) {
    if (Icon* i = share ? shared_icon(module, name, cursor, wanted) : nullptr) return i->self;
    Icon* i = nullptr;
    if (module) {
        i = icon_from_module(module, name, cursor, wanted);
    } else if (is_number(name) && number_of(name) >= 32512 && number_of(name) <= 32651) {
        (void)ask_for_letters();
        i = make_icon(wanted, wanted, cursor);
        if (i && cursor) i->shape = shape_of_number(number_of(name));
        else if (i) paint_sign(*i, number_of(name));
    }
    if (!i) return static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
    if (share && is_number(name)) {
        i->stock = true;
        i->module = module;
        i->number = number_of(name);
    }
    return i->self;
}

inline Bitmap* bitmap_from_file(const u8* data, u64 bytes, bool section) {
    if (bytes < 54 || data[0] != 'B' || data[1] != 'M') return nullptr;
    u32 at = 0;
    __builtin_memcpy(&at, data + 10, 4);
    Picture p;
    if (at >= bytes || !read_picture_head(data + 14, 0, &p, static_cast<u32>(bytes - 14))) return nullptr;
    const bool packed = p.compression == BI_RLE8 || p.compression == BI_RLE4;
    if (!packed && static_cast<u64>(p.board.pitch) * static_cast<u64>(p.board.h) > bytes - at) return nullptr;
    if (packed && p.raw_bytes > bytes - at) return nullptr;
    if (section && !packed) {
        void* to = nullptr;
        Bitmap* b = make_section(data + 14, 0, &to, 0, 0);
        if (b) __builtin_memcpy(to, data + at, static_cast<usize>(p.board.pitch) * static_cast<usize>(p.board.h));
        return b;
    }
    Given g;
    if (!g.open(data + 14, data + at, 0)) return nullptr;
    Bitmap* b = make_bitmap(g.board.w, g.board.h, g.board.depth == 1 ? 1 : 32);
    if (b) convert(g.board, 0, 0, b->board, 0, 0, g.board.w, g.board.h);
    return b;
}

inline Bitmap* bitmap_from_module(uptr module, const u16* name, bool section) {
    Leafed l;
    Picture p;
    if (!find_numbered(module, RT_BITMAP, name, &l) || !read_picture_head(l.data, 0, &p, l.bytes)) return nullptr;
    const u32 left = l.bytes - p.head_bytes;
    const bool packed = p.compression == BI_RLE8 || p.compression == BI_RLE4;
    if (p.head_bytes > l.bytes || (packed ? p.raw_bytes > left : static_cast<u64>(p.board.pitch) * static_cast<u64>(p.board.h) > left)) return nullptr;
    if (section && !packed) {
        void* to = nullptr;
        Bitmap* b = make_section(l.data, 0, &to, 0, 0);
        if (b) __builtin_memcpy(to, l.data + p.head_bytes, static_cast<usize>(p.board.pitch) * static_cast<usize>(p.board.h));
        return b;
    }
    Given g;
    if (!g.open(l.data, l.data + p.head_bytes, 0)) return nullptr;
    Bitmap* b = make_bitmap(g.board.w, g.board.h, g.board.depth == 1 ? 1 : 32);
    if (b) convert(g.board, 0, 0, b->board, 0, 0, g.board.w, g.board.h);
    return b;
}

inline u8* whole_file(const u16* name, u64* bytes) {
    const uptr file = win32::CreateFileW(name, 0x80000000u, 1, nullptr, 3, 0, 0);
    if (file == ~static_cast<uptr>(0)) return nullptr;
    const u32 size = win32::GetFileSize(file, nullptr);
    u8* data = size && size < (64u << 20) ? static_cast<u8*>(take(size)) : nullptr;
    u32 got = 0;
    if (data && (!win32::ReadFile(file, data, size, &got, nullptr) || got != size)) {
        give(data);
        data = nullptr;
    }
    (void)win32::CloseHandle(file);
    *bytes = size;
    return data;
}

struct TextBox {
    uptr dc;
    u32 flags;
    i32 tab;
    i32 line;
    Rect box;
    u16* text;
    u32 count;
};

constexpr u32 DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_BOTTOM = 8, DT_WORDBREAK = 16, DT_SINGLELINE = 32, DT_EXPANDTABS = 64, DT_TABSTOP = 128, DT_NOCLIP = 256, DT_EXTERNALLEADING = 512, DT_CALCRECT = 1024, DT_NOPREFIX = 2048,
              DT_EDITCONTROL = 0x2000, DT_PATH_ELLIPSIS = 0x4000, DT_END_ELLIPSIS = 0x8000, DT_MODIFYSTRING = 0x10000, DT_WORD_ELLIPSIS = 0x40000, DT_HIDEPREFIX = 0x100000;

inline i32 plain_width(uptr dc, const u16* t, u32 n) {
    Size s{};
    (void)win32::GetTextExtentPoint32W(dc, t, static_cast<i32>(n), &s);
    return s.w;
}
inline i32 tabbed_width(const TextBox& b, const u16* t, u32 n) {
    i32 w = 0;
    for (u32 i = 0; i < n;) {
        u32 k = i;
        while (k < n && !(t[k] == '\t' && (b.flags & DT_EXPANDTABS))) ++k;
        w += plain_width(b.dc, t + i, k - i);
        if (k < n) {
            w = (w / b.tab + 1) * b.tab;
            ++k;
        }
        i = k;
    }
    return w;
}

inline u32 shortened(const TextBox& b, const u16* t, u32 n, i32 room, u16* out) {
    constexpr u16 DOTS[3] = { '.', '.', '.' };
    const i32 dots = plain_width(b.dc, DOTS, 3);
    if (b.flags & DT_PATH_ELLIPSIS) {
        u32 tail = n;
        while (tail && t[tail - 1] != '\\' && t[tail - 1] != '/') --tail;
        tail = tail ? tail - 1 : n;
        const i32 end = plain_width(b.dc, t + tail, n - tail);
        u32 head = tail;
        while (head && plain_width(b.dc, t, head) + dots + end > room) --head;
        u32 k = 0;
        for (u32 i = 0; i < head; ++i) out[k++] = t[i];
        for (const u16 c : DOTS) out[k++] = c;
        for (u32 i = tail; i < n; ++i) out[k++] = t[i];
        return k;
    }
    u32 keep_ = n;
    while (keep_ > 1 && plain_width(b.dc, t, keep_) + dots > room) --keep_;
    __builtin_memcpy(out, t, keep_ * 2);
    for (u32 i = 0; i < 3; ++i) out[keep_ + i] = DOTS[i];
    return keep_ + 3;
}

inline i32 draw_text(uptr dc, const u16* given, i32 length, Rect* rect, u32 flags, i32 tab_letters, i32 left_margin, i32 right_margin, u32* seen_) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !rect || !given) return 0;
    u32 n = length < 0 ? length_of(given) : static_cast<u32>(length);
    if (seen_) *seen_ = n;
    if (length < 0 && n == 0 && !(flags & DT_CALCRECT)) return 1;
    TextMetricsW tm{};
    (void)win32::GetTextMetricsW(dc, &tm);
    const i32 high = tm.m.height + (flags & DT_EXTERNALLEADING ? tm.m.external : 0);
    u16* text = static_cast<u16*>(take((n + 8) * 4ull + n + 8));
    if (!text) return 0;
    u16* spare = text + n + 8;
    u8* marks = reinterpret_cast<u8*>(spare + n + 8);
    u32 count = 0;
    for (u32 i = 0; i < n; ++i) {
        u8 marked = 0;
        if (given[i] == '&' && !(flags & DT_NOPREFIX)) {
            if (++i >= n) break;
            marked = given[i] != '&' && !(flags & DT_HIDEPREFIX);
        }
        text[count] = given[i];
        marks[count++] = marked;
    }
    TextBox b{ dc, flags, most(tab_letters * tm.m.average, 1), high, { rect->left + left_margin, rect->top, rect->right - right_margin, rect->bottom }, text, count };
    const u32 align = win32::SetTextAlign(dc, 0);
    const i32 saved = flags & (DT_NOCLIP | DT_CALCRECT) ? 0 : win32::SaveDC(dc);
    if (saved) (void)win32::IntersectClipRect(dc, rect->left, rect->top, rect->right, rect->bottom);
    const i32 room = b.box.w();
    const bool single = (flags & DT_SINGLELINE) != 0, wraps = (flags & DT_WORDBREAK) && !single;
    i32 widest = 0, lines = 0, y = rect->top, offset = 0;
    const auto next_line = [&](u32 at, u32* end, u32* after) {
        u32 stop = at;
        while (stop < count && (single || (text[stop] != '\n' && text[stop] != '\r'))) ++stop;
        *end = stop;
        *after = stop;
        if (stop < count) *after = stop + (text[stop] == '\r' && stop + 1 < count && text[stop + 1] == '\n' ? 2 : 1);
        if (!wraps || tabbed_width(b, text + at, stop - at) <= room) return;
        u32 fit = at, space = at;
        for (u32 i = at; i < stop; ++i) {
            if (text[i] == ' ' || text[i] == '\t') space = i;
            if (tabbed_width(b, text + at, i + 1 - at) > room && text[i] != ' ') break;
            fit = i + 1;
        }
        if (space > at) {
            *end = space;
            *after = space + 1;
            while (*end > at && text[*end - 1] == ' ') --*end;
        } else if (flags & DT_EDITCONTROL) {
            *end = *after = most(static_cast<i32>(fit), static_cast<i32>(at) + 1) > 0 ? static_cast<u32>(most(static_cast<i32>(fit), static_cast<i32>(at) + 1)) : at + 1;
        } else {
            u32 word = at;
            while (word < stop && text[word] != ' ' && text[word] != '\t') ++word;
            *end = word;
            *after = word < stop ? word + 1 : *after;
        }
    };
    if (single && (flags & (DT_VCENTER | DT_BOTTOM)) && !(flags & DT_CALCRECT)) {
        y = flags & DT_BOTTOM ? rect->bottom - high : rect->top + (rect->h() - high) / 2;
        offset = y - rect->top;
    }
    for (u32 at = 0; at < count || lines == 0;) {
        u32 end = at, after = count;
        next_line(at, &end, &after);
        const u16* from = text + at;
        u32 many = end - at;
        i32 wide = tabbed_width(b, from, many);
        const bool last = after >= count || (!(flags & DT_NOCLIP) && y + 2 * high > rect->bottom);
        if (wide > room && ((flags & (DT_WORD_ELLIPSIS | DT_PATH_ELLIPSIS)) || ((flags & DT_END_ELLIPSIS) && last))) {
            many = shortened(b, from, many, room, spare);
            from = spare;
            wide = tabbed_width(b, from, many);
            if ((flags & DT_MODIFYSTRING) && lines == 0 && many <= n + 3) {
                __builtin_memcpy(const_cast<u16*>(given), from, many * 2);
                const_cast<u16*>(given)[many] = 0;
            }
        }
        widest = most(widest, wide);
        if (!(flags & DT_CALCRECT)) {
            i32 x = flags & DT_CENTER ? b.box.left + (room - wide) / 2 : flags & DT_RIGHT ? b.box.right - wide : b.box.left;
            const i32 start = x;
            for (u32 i = 0; i < many;) {
                u32 k = i;
                while (k < many && !(from[k] == '\t' && (flags & DT_EXPANDTABS))) ++k;
                (void)win32::ExtTextOutW(dc, x, y, 0, nullptr, from + i, k - i, nullptr);
                x = start + tabbed_width(b, from, k < many ? k + 1 : k);
                i = k + (k < many);
            }
            for (u32 i = 0; from != spare && i < many; ++i) {
                if (!marks[at + i]) continue;
                const i32 l = start + tabbed_width(b, from, i), r = start + tabbed_width(b, from, i + 1);
                paint_rect(*d, board_rect(*d, l, y + tm.m.ascent + 1, r, y + tm.m.ascent + 2), solid_ink(*d, rgb_of(d->s.ink)), 0xF0);
            }
        }
        ++lines;
        y += high;
        at = after;
        if (single || (!(flags & (DT_CALCRECT | DT_NOCLIP)) && y >= rect->bottom)) break;
    }
    if (saved) (void)win32::RestoreDC(dc, saved);
    (void)win32::SetTextAlign(dc, align);
    if (flags & DT_CALCRECT) {
        rect->right = rect->left + widest + left_margin + right_margin;
        rect->bottom = rect->top + lines * high;
    }
    give(text);
    return lines * high + offset;
}

}

namespace pehost::win32 {

using namespace gui;

#define W32(type) PEHOST_WINAPI inline type

W32(i32) SetRect(Rect* r, i32 l, i32 t, i32 rr, i32 b) {
    if (r) *r = { l, t, rr, b };
    return r != nullptr;
}
W32(i32) SetRectEmpty(Rect* r) { return SetRect(r, 0, 0, 0, 0); }
W32(i32) CopyRect(Rect* to, const Rect* from) {
    if (to && from) *to = *from;
    return to && from;
}
W32(i32) InflateRect(Rect* r, i32 x, i32 y) {
    if (r) *r = r->grown(x, y);
    return r != nullptr;
}
W32(i32) OffsetRect(Rect* r, i32 x, i32 y) {
    if (r) *r = r->moved(x, y);
    return r != nullptr;
}
W32(i32) IsRectEmpty(const Rect* r) { return !r || r->empty(); }
W32(i32) EqualRect(const Rect* a, const Rect* b) { return a && b && *a == *b; }
W32(i32) IntersectRect(Rect* out, const Rect* a, const Rect* b) {
    if (!out || !a || !b) return 0;
    *out = a->empty() || b->empty() ? Rect{} : a->common(*b);
    return !out->empty();
}
W32(i32) UnionRect(Rect* out, const Rect* a, const Rect* b) {
    if (!out || !a || !b) return 0;
    *out = a->empty() && b->empty() ? Rect{} : a->around(*b);
    return !out->empty();
}
W32(i32) SubtractRect(Rect* out, const Rect* a, const Rect* b) {
    if (!out || !a || !b) return 0;
    Rect r = a->empty() ? Rect{} : *a;
    const Rect c = r.common(*b);
    if (!c.empty()) {
        if (c.left <= r.left && c.right >= r.right) {
            if (c.top <= r.top && c.bottom >= r.bottom) r = {};
            else if (c.top <= r.top) r.top = c.bottom;
            else if (c.bottom >= r.bottom) r.bottom = c.top;
        } else if (c.top <= r.top && c.bottom >= r.bottom) {
            if (c.left <= r.left) r.left = c.right;
            else if (c.right >= r.right) r.right = c.left;
        }
    }
    *out = r;
    return !r.empty();
}
W32(i32) PtInRect(const Rect* r, Point p) { return r && r->holds(p.x, p.y); }

struct TextParts {
    u32 size;
    i32 tab, left, right;
    u32 used;
};
W32(i32) DrawTextExW(uptr dc, u16* text, i32 n, Rect* r, u32 flags, TextParts* parts) {
    const i32 tab = flags & DT_TABSTOP ? parts && parts->tab ? parts->tab : static_cast<i32>(flags >> 8 & 0xFF) : 8;
    if (flags & DT_TABSTOP) flags &= parts ? ~0u : ~0xFF00u;
    i32 left = 0, right = 0;
    {
        Hold hold;
        const Dc* d = dc_of(dc);
        if (d && parts) {
            left = parts->left;
            right = parts->right;
        }
    }
    return draw_text(dc, text, n, r, flags, tab ? tab : 8, left, right, parts ? &parts->used : nullptr);
}
W32(i32) DrawTextW(uptr dc, const u16* text, i32 n, Rect* r, u32 flags) { return DrawTextExW(dc, const_cast<u16*>(text), n, r, flags & ~DT_MODIFYSTRING, nullptr); }
W32(i32) DrawTextExA(uptr dc, char* text, i32 n, Rect* r, u32 flags, TextParts* parts) {
    if (!text) return 0;
    const Wide w(text, n);
    return DrawTextExW(dc, w.at, static_cast<i32>(w.count), r, flags & ~DT_MODIFYSTRING, parts);
}
W32(i32) DrawTextA(uptr dc, const char* text, i32 n, Rect* r, u32 flags) { return DrawTextExA(dc, const_cast<char*>(text), n, r, flags, nullptr); }

inline u32 tabbed(uptr dc, i32 x, i32 y, const u16* text, i32 n, i32 stops, const i32* at, i32 origin, bool draws) {
    TextMetricsW tm{};
    if (!GetTextMetricsW(dc, &tm)) return 0;
    const i32 usual = stops == 1 && at ? at[0] : tm.m.average * 8;
    i32 w = 0;
    for (i32 i = 0; i < n;) {
        i32 k = i;
        while (k < n && text[k] != '\t') ++k;
        if (draws) (void)ExtTextOutW(dc, x + w, y, 0, nullptr, text + i, static_cast<u32>(k - i), nullptr);
        w += plain_width(dc, text + i, static_cast<u32>(k - i));
        if (k < n) {
            i32 next = 0;
            for (i32 s = 0; stops > 1 && s < stops && !next; ++s)
                if (at[s] > w + x - origin) next = at[s];
            w = next ? next - (x - origin) : ((w + x - origin) / most(usual, 1) + 1) * most(usual, 1) - (x - origin);
            ++k;
        }
        i = k;
    }
    return static_cast<u32>(w & 0xFFFF) | static_cast<u32>(tm.m.height) << 16;
}
W32(u32) TabbedTextOutW(uptr dc, i32 x, i32 y, const u16* t, i32 n, i32 stops, const i32* at, i32 origin) { return tabbed(dc, x, y, t, n < 0 ? static_cast<i32>(length_of(t)) : n, stops, at, origin, true); }
W32(u32) TabbedTextOutA(uptr dc, i32 x, i32 y, const char* t, i32 n, i32 stops, const i32* at, i32 origin) {
    const Wide w(t, n);
    return TabbedTextOutW(dc, x, y, w, static_cast<i32>(w.count), stops, at, origin);
}
W32(u32) GetTabbedTextExtentW(uptr dc, const u16* t, i32 n, i32 stops, const i32* at) { return tabbed(dc, 0, 0, t, n < 0 ? static_cast<i32>(length_of(t)) : n, stops, at, 0, false); }
W32(u32) GetTabbedTextExtentA(uptr dc, const char* t, i32 n, i32 stops, const i32* at) {
    const Wide w(t, n);
    return GetTabbedTextExtentW(dc, w, static_cast<i32>(w.count), stops, at);
}

W32(i32) DrawEdge(uptr dc, Rect* given, u32 edge, u32 flags) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !given) return 0;
    Rect r = *given;
    const auto ring = [&](u32 top, u32 bottom) {
        const Rect b = board_rect(*d, r.left, r.top, r.right, r.bottom);
        if (flags & 8) fill(*d, { b.left, b.bottom - 1, b.right, b.bottom }, bottom);
        if (flags & 4) fill(*d, { b.right - 1, b.top, b.right, b.bottom }, bottom);
        if (flags & 2) fill(*d, { b.left, b.top, b.right, b.top + 1 }, top);
        if (flags & 1) fill(*d, { b.left, b.top, b.left + 1, b.bottom }, top);
        r = { r.left + (flags & 1 ? 1 : 0), r.top + (flags & 2 ? 1 : 0), r.right - (flags & 4 ? 1 : 0), r.bottom - (flags & 8 ? 1 : 0) };
    };
    const bool flat = flags & 0xC000;
    if (edge & 3) flat ? ring(theme(16), theme(16)) : edge & 1 ? ring(theme(22), theme(21)) : ring(theme(16), theme(20));
    if (edge & 12) flat ? ring(theme(COLOR_FACE), theme(COLOR_FACE)) : edge & 4 ? ring(theme(20), theme(16)) : ring(theme(21), theme(22));
    if (flags & 0x800) fill(*d, board_rect(*d, r.left, r.top, r.right, r.bottom), theme(COLOR_FACE));
    if (flags & 0x2000) *given = r;
    return 1;
}
W32(i32) DrawFrameControl(uptr dc, Rect* given, u32 type, u32 state) {
    Hold hold;
    Dc* d = need_dc(dc);
    if (!d || !given) return 0;
    const Rect r = board_rect(*d, given->left, given->top, given->right, given->bottom);
    const Mood m{ (state & 0x100) != 0, (state & 0x200) != 0, (state & 0x400) != 0, (state & 0x1000) != 0, (state & 8) != 0, false, false };
    const i32 side = least(r.w(), r.h());
    const Rect box = { r.left + (r.w() - side) / 2, r.top + (r.h() - side) / 2, r.left + (r.w() - side) / 2 + side, r.top + (r.h() - side) / 2 + side };
    const u32 ink = m.off ? FAINT : theme(COLOR_BTNTEXT);
    switch (type) {
        case 4:
            if (state & 0x10) push_face(*d, r, m);
            else if (state & 4) radio_face(*d, box.grown(-1, -1), m);
            else check_face(*d, box.grown(-1, -1), m);
            break;
        case 3:
            if (!(state & 8)) push_face(*d, r, m);
            chevron(*d, r, (state & 3) == 0 ? Way::Up : (state & 3) == 2 ? Way::Left : (state & 3) == 3 ? Way::Right : Way::Down, ink, side / 3);
            break;
        case 2:
            if (state & 2) disc(*d, box.grown(-side * 3 / 8, -side * 3 / 8), ink);
            else if (state & 1) tick(*d, box, ink);
            else chevron(*d, r, Way::Right, ink, side / 3);
            break;
        case 1: {
            push_face(*d, r, m);
            const f32 cx = static_cast<f32>(r.left + r.right) / 2, cy = static_cast<f32>(r.top + r.bottom) / 2, s = static_cast<f32>(side) / 5;
            Brief<Outline> path;
            if ((state & 3) == 0) {
                path.stroke({ cx - s, cy - s }, { cx + s, cy + s }, 1.5f);
                lay_path(*d, path, ink);
                path.clear();
                path.stroke({ cx + s, cy - s }, { cx - s, cy + s }, 1.5f);
            } else {
                path.stroke({ cx - s, cy }, { cx + s, cy }, (state & 3) == 1 ? 1.5f : s * 1.5f);
            }
            lay_path(*d, path, ink);
            break;
        }
        default: return 0;
    }
    return 1;
}


W32(uptr) LoadImageW(uptr module, const u16* name, u32 type, i32 w, i32 h, u32 flags) {
    if (type > 2) return static_cast<uptr>(fail(ERROR_INVALID_PARAMETER));
    if (type == 0) {
        Bitmap* b = nullptr;
        if (flags & 0x10) {
            u64 bytes = 0;
            u8* data = is_number(name) ? nullptr : whole_file(name, &bytes);
            if (!data) return 0;
            Hold hold;
            b = bitmap_from_file(data, bytes, (flags & 0x2000) != 0);
            give(data);
        } else {
            Hold hold;
            b = bitmap_from_module(module, name, (flags & 0x2000) != 0);
        }
        if (!b) return static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
        Hold hold;
        if ((w && w != b->board.w) || (h && h != b->board.h)) {
            Bitmap* other = copy_of(*b, w ? w : b->board.w, h ? h : b->board.h);
            destroy(b);
            return other ? other->self : 0;
        }
        return b->self;
    }
    const bool cursor = type == 2, usual = (flags & 0x40) != 0;
    const i32 wanted = w ? w : usual || !module ? usual_side(false) : 32;
    if (flags & 0x10) {
        u64 bytes = 0;
        u8* data = is_number(name) ? nullptr : whole_file(name, &bytes);
        if (!data) return 0;
        Hold hold;
        Icon* i = nullptr;
        const auto half = [&](u64 at) { return at + 2 <= bytes ? static_cast<u32>(data[at] | data[at + 1] << 8) : 0u; };
        i32 best = 0;
        for (u32 k = 0; k < half(4) && 6 + 16 * (k + 1) <= bytes; ++k) {
            const u32 at = 6 + 16 * k, from = half(at + 12) | half(at + 14) << 16, size = half(at + 8) | half(at + 10) << 16;
            const i32 side = data[at] ? data[at] : 256;
            if (from >= bytes || size > bytes - from || (i && (side - wanted) * (side - wanted) >= (best - wanted) * (best - wanted))) continue;
            if (Icon* other = icon_from_bits(data + from, size, false)) {
                if (i) drop_icon(i);
                i = other;
                best = side;
            }
        }
        give(data);
        if (i) i->cursor = cursor;
        return i ? i->self : static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
    }
    Hold hold;
    const uptr got = load_icon(module, name, cursor, wanted, (flags & 0x8000) != 0);
    Icon* i = icon_of(got);
    if (!i || i->stock || i->shape != Shape::Arrow || !w || (i->w == w && i->h == (h ? h : w))) return got;
    Icon* other = resized(*i, w, h ? h : w);
    drop_icon(i);
    return other ? other->self : 0;
}
W32(uptr) LoadImageA(uptr module, const char* name, u32 type, i32 w, i32 h, u32 flags) { return LoadImageW(module, Named(name), type, w, h, flags); }
W32(uptr) LoadBitmapW(uptr module, const u16* name) { return LoadImageW(module, name, 0, 0, 0, 0); }
W32(uptr) LoadBitmapA(uptr module, const char* name) { return LoadBitmapW(module, Named(name)); }
W32(uptr) LoadIconW(uptr module, const u16* name) { Hold hold; return load_icon(module, name, false, usual_side(false), true); }
W32(uptr) LoadIconA(uptr module, const char* name) { return LoadIconW(module, Named(name)); }
W32(uptr) LoadCursorW(uptr module, const u16* name) { Hold hold; return load_icon(module, name, true, usual_side(false), true); }
W32(uptr) LoadCursorA(uptr module, const char* name) { return LoadCursorW(module, Named(name)); }
W32(uptr) LoadCursorFromFileW(const u16*) { return static_cast<uptr>(fail(ERROR_NOT_SUPPORTED)); }

W32(i32) DestroyIcon(uptr h) {
    Hold hold;
    Icon* i = icon_of(h);
    if (!i) return fail(1402);
    if (!i->stock) drop_icon(i);
    return 1;
}
W32(i32) DestroyCursor(uptr h) { return DestroyIcon(h); }
W32(uptr) CopyIcon(uptr h) {
    Hold hold;
    const Icon* i = icon_of(h);
    Icon* to = i ? make_icon(i->w, i->h, i->cursor) : nullptr;
    if (!to) return static_cast<uptr>(fail(1402));
    __builtin_memcpy(to->pixels, i->pixels, static_cast<usize>(i->w) * static_cast<usize>(i->h) * 4);
    to->hot = i->hot;
    to->shape = i->shape;
    return to->self;
}
W32(uptr) CopyImage(uptr h, u32 type, i32 w, i32 ht, u32 flags) {
    Hold hold;
    if (type == 0) {
        Bitmap* b = bitmap_of(h);
        Bitmap* c = b ? copy_of(*b, w, ht) : nullptr;
        if (c && (flags & 8)) destroy(b);
        return c ? c->self : 0;
    }
    const Icon* i = icon_of(h);
    if (!i) return 0;
    if (!w || (w == i->w && (!ht || ht == i->h))) return CopyIcon(h);
    const Icon* c = resized(*i, w, ht ? ht : w);
    return c ? c->self : 0;
}
struct IconFacts {
    i32 icon;
    u32 x, y;
    uptr mask, colour;
};
W32(i32) GetIconInfo(uptr h, IconFacts* out) {
    Hold hold;
    const Icon* i = icon_of(h);
    if (!i || !out) return fail(1402);
    Bitmap *mask = make_bitmap(i->w, i->h, 1), *colour = make_bitmap(i->w, i->h, 32);
    if (!mask || !colour) return fail(ERROR_NOT_ENOUGH_MEMORY);
    for (i32 y = 0; y < i->h; ++y) {
        for (i32 x = 0; x < i->w; ++x) {
            const u32 v = i->pixels[static_cast<i64>(y) * i->w + x], a = v >> 24;
            const auto undo = [a](u32 c) { return a ? static_cast<u32>(least(static_cast<i32>((c * 255 + a / 2) / a), 255)) : 0; };
            mask->board.put(x, y, a < 128);
            colour->board.put(x, y, a << 24 | undo(v >> 16 & 0xFF) << 16 | undo(v >> 8 & 0xFF) << 8 | undo(v & 0xFF));
        }
    }
    *out = { !i->cursor, static_cast<u32>(i->hot.x), static_cast<u32>(i->hot.y), mask->self, colour->self };
    return 1;
}
W32(uptr) CreateIconIndirect(const IconFacts* f) {
    Hold hold;
    const Bitmap *mask = f ? bitmap_of(f->mask) : nullptr, *colour = f ? bitmap_of(f->colour) : nullptr;
    if (!mask) return static_cast<uptr>(fail(ERROR_INVALID_PARAMETER));
    const i32 w = mask->board.w, h = colour ? mask->board.h : mask->board.h / 2;
    Icon* i = make_icon(w, h, !f->icon);
    if (!i) return 0;
    if (!f->icon) i->hot = { static_cast<i32>(f->x), static_cast<i32>(f->y) };
    bool own = false;
    const Board& cb = colour ? colour->board : mask->board;
    for (i32 y = 0; colour && cb.depth == 32 && y < h && y < cb.h && !own; ++y)
        for (i32 x = 0; x < w && x < cb.w && !own; ++x) own = cb.get(x, y) >> 24;
    for (i32 y = 0; y < h; ++y) {
        for (i32 x = 0; x < w; ++x) {
            const bool clear = mask->board.rgb(mask->board.get(x, y)) != 0;
            const bool in = colour ? x < cb.w && y < cb.h : true;
            const u32 raw = in ? cb.get(x, colour ? y : y + h) : 0, rgb = in ? cb.rgb(raw) : 0, a = own ? raw >> 24 : clear ? 0u : 255u;
            i->pixels[static_cast<i64>(y) * w + x] = a << 24 | rgb;
        }
    }
    wash(*i);
    return i->self;
}
inline uptr icon_from_planes(i32 w, i32 h, u32 planes, u32 depth, const void* mask, const void* colour, bool cursor, u32 x, u32 y) {
    const uptr m = CreateBitmap(w, h, 1, 1, mask), c = CreateBitmap(w, h, planes, depth, colour);
    const IconFacts f{ !cursor, x, y, m, c };
    const uptr i = CreateIconIndirect(&f);
    (void)DeleteObject(m);
    (void)DeleteObject(c);
    return i;
}
W32(uptr) CreateIcon(uptr, i32 w, i32 h, u8 planes, u8 depth, const u8* mask, const u8* colour) { return icon_from_planes(w, h, planes, depth, mask, colour, false, 0, 0); }
W32(uptr) CreateCursor(uptr, i32 x, i32 y, i32 w, i32 h, const void* mask, const void* colour) { return icon_from_planes(w, h, 1, 1, mask, colour, true, static_cast<u32>(x), static_cast<u32>(y)); }
W32(uptr) CreateIconFromResourceEx(const u8* data, u32 bytes, i32 is_icon, u32, i32 w, i32 h, u32) {
    Hold hold;
    Icon* i = data ? icon_from_bits(data, bytes, !is_icon) : nullptr;
    if (!i) return static_cast<uptr>(fail(ERROR_INVALID_PARAMETER));
    if (!w || (i->w == w && i->h == (h ? h : w))) return i->self;
    const Icon* other = resized(*i, w, h ? h : w);
    drop_icon(i);
    return other ? other->self : 0;
}
W32(uptr) CreateIconFromResource(const u8* data, u32 bytes, i32 is_icon, u32 version) { return CreateIconFromResourceEx(data, bytes, is_icon, version, 0, 0, 0); }
W32(i32) LookupIconIdFromDirectoryEx(const u8* group, i32 is_icon, i32 w, i32, u32) {
    u32 id = 0;
    const Leafed l{ group, 6 + 14u * (group ? static_cast<u32>(group[4] | group[5] << 8) : 0), 0 };
    return group && best_of_group(l, !is_icon, w ? w : usual_side(false), &id) >= 0 ? static_cast<i32>(id) : 0;
}
W32(i32) LookupIconIdFromDirectory(const u8* group, i32 is_icon) { return LookupIconIdFromDirectoryEx(group, is_icon, 0, 0, 0); }

W32(i32) DrawIconEx(uptr dc, i32 x, i32 y, uptr icon, i32 w, i32 h, u32, uptr brush, u32 flags) {
    Hold hold;
    Dc* d = need_dc(dc);
    const Icon* i = icon_of(icon);
    if (!d || !i) return 0;
    if (!w) w = flags & 8 ? usual_side(false) : i->w;
    if (!h) h = flags & 8 ? usual_side(false) : i->h;
    const Point p = spot(*d, x, y);
    if (brush) paint_rect(*d, { p.x, p.y, p.x + w, p.y + h }, brush_ink(*d, brush), 0xF0);
    draw_icon(*d, p, *i, dev_w(*d, w), dev_h(*d, h));
    return 1;
}
W32(i32) DrawIcon(uptr dc, i32 x, i32 y, uptr icon) { return DrawIconEx(dc, x, y, icon, 0, 0, 0, 0, 3 | 8); }

W32(i32) DrawStateW(uptr dc, uptr brush, void*, iptr data, uptr count, i32 x, i32 y, i32 w, i32 h, u32 flags) {
    const u32 kind = flags & 15;
    if (kind == 1 || kind == 2) {
        const u32 ink = GetTextColor(dc);
        if (flags & 0x20) (void)SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        Rect r{ x, y, x + (w ? w : 10000), y + (h ? h : 10000) };
        (void)DrawTextW(dc, reinterpret_cast<const u16*>(data), count ? static_cast<i32>(count) : -1, &r, DT_SINGLELINE | (kind == 1 ? DT_NOPREFIX : 0));
        (void)SetTextColor(dc, ink);
        return 1;
    }
    if (kind == 3) return DrawIconEx(dc, x, y, static_cast<uptr>(data), w, h, 0, 0, 3);
    if (kind != 4) return 0;
    const uptr from = CreateCompatibleDC(dc), old = SelectObject(from, static_cast<uptr>(data));
    BitmapFacts f{};
    (void)GetObjectW(static_cast<uptr>(data), sizeof(f), &f);
    (void)brush;
    (void)BitBlt(dc, x, y, w ? w : f.w, h ? h : f.h, from, 0, 0, 0xCC0020);
    (void)SelectObject(from, old);
    return DeleteDC(from);
}

#undef W32

}
