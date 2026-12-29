#pragma once
#include "gdi.hpp"

namespace pehost::gui {

struct InfoHeader {
    u32 size;
    i32 width, height;
    u16 planes, depth;
    u32 compression, bytes;
    i32 per_metre_x, per_metre_y;
    u32 used, important;
};
static_assert(sizeof(InfoHeader) == 40);

struct CoreHeader {
    u32 size;
    u16 width, height, planes, depth;
};

constexpr u32 BI_RGB = 0, BI_RLE8 = 1, BI_RLE4 = 2, BI_BITFIELDS = 3;
constexpr u32 COLOURS_OF_PALETTE = 1;

struct Picture {
    Board board;
    u32 compression;
    u32 head_bytes;
    u32 raw_bytes;
    bool upright;
    u32 colours[256];
};

inline bool read_picture_head(const void* info, u32 usage, Picture* out, u32 most_bytes = ~0u) {
    if (!info || most_bytes < 4) return false;
    const u8* b = static_cast<const u8*>(info);
    u32 size = 0;
    __builtin_memcpy(&size, b, 4);
    InfoHeader h{};
    const bool core = size == sizeof(CoreHeader);
    if (core) {
        CoreHeader c{};
        if (most_bytes < sizeof(c)) return false;
        __builtin_memcpy(&c, b, sizeof(c));
        h.width = c.width;
        h.height = c.height;
        h.planes = c.planes;
        h.depth = c.depth;
    } else {
        if (size < sizeof(InfoHeader) || size > 4096 || most_bytes < sizeof(InfoHeader)) return false;
        __builtin_memcpy(&h, b, sizeof(h));
    }
    const u32 depth = h.depth;
    if (depth != 1 && depth != 4 && depth != 8 && depth != 16 && depth != 24 && depth != 32) return false;
    if (h.compression > BI_BITFIELDS || h.width <= 0 || h.height == 0 || h.height == -0x7FFFFFFF - 1) return false;
    if ((h.compression == BI_RLE8 && depth != 8) || (h.compression == BI_RLE4 && depth != 4)) return false;
    __builtin_memset(static_cast<void*>(out), 0, sizeof(Picture));
    const i32 high = h.height < 0 ? -h.height : h.height;
    if (h.width > MOST_SIDE || high > MOST_SIDE) return false;
    out->upright = h.height > 0;
    out->compression = h.compression;
    out->raw_bytes = h.bytes;
    Board& a = out->board;
    a.w = h.width;
    a.h = high;
    a.depth = static_cast<u8>(depth);
    a.pitch = pitch_of(h.width, depth, 4);
    u32 at = size;
    if (depth <= 8) {
        const u32 all = 1u << depth, n = core || h.used == 0 || h.used > all ? all : h.used;
        for (u32 i = 0; i < n; ++i) {
            if (usage == COLOURS_OF_PALETTE) {
                out->colours[i] = i * 0x010101;
                continue;
            }
            const u32 each = core ? 3 : 4;
            if (at + (i + 1) * each > most_bytes) return false;
            const u8* c = b + at + i * each;
            out->colours[i] = static_cast<u32>(c[2] << 16 | c[1] << 8 | c[0]);
        }
        at += n * (usage == COLOURS_OF_PALETTE ? 2 : core ? 3 : 4);
        a.colours = out->colours;
        a.colour_count = all;
    } else {
        a.usual_masks();
        if (h.compression == BI_BITFIELDS) {
            u32 masks[3];
            if (40 + 12 > most_bytes) return false;
            __builtin_memcpy(masks, b + 40, 12);
            a.set_masks(masks[0], masks[1], masks[2]);
            if (size == 40) at += 12;
        }
        if (!core) at += h.used <= 256 ? h.used * 4 : 0;
    }
    out->head_bytes = at;
    return true;
}

inline void point_at(Picture& p, void* bits, i32 rows) {
    u8* b = static_cast<u8*>(bits);
    p.board.h = rows;
    if (p.upright) {
        p.board.top = b + p.board.pitch * (rows - 1);
        p.board.pitch = -p.board.pitch;
    } else {
        p.board.top = b;
    }
}

inline Bitmap* unpacked(const Picture& p, const u8* data, u32 length) {
    Bitmap* b = make_bitmap(p.board.w, p.board.h, 32);
    if (!b) return nullptr;
    const bool small = p.compression == BI_RLE4;
    const Board& to = b->board;
    i32 x = 0, y = p.board.h - 1;
    const auto put = [&](u32 v) {
        if (x >= 0 && x < to.w && y >= 0) to.put(x, y, p.colours[v]);
        ++x;
    };
    for (u32 i = 0; i < to.w * static_cast<u32>(to.h) && p.colours[0]; ++i) to.put(static_cast<i32>(i % static_cast<u32>(to.w)), static_cast<i32>(i / static_cast<u32>(to.w)), p.colours[0]);
    for (u32 i = 0; i + 1 < length && y >= 0;) {
        const u32 n = data[i], v = data[i + 1];
        i += 2;
        if (n) {
            for (u32 k = 0; k < n; ++k) put(small ? (k & 1 ? v & 15 : v >> 4) : v);
        } else if (v == 0) {
            x = 0;
            --y;
        } else if (v == 1) {
            break;
        } else if (v == 2) {
            if (i + 1 >= length) break;
            x += data[i];
            y -= data[i + 1];
            i += 2;
        } else {
            const u32 bytes = small ? (v + 1) / 2 : v;
            if (i + bytes > length) break;
            for (u32 k = 0; k < v; ++k) put(small ? (k & 1 ? data[i + k / 2] & 15 : data[i + k / 2] >> 4) : data[i + k]);
            i += (bytes + 1) & ~1u;
        }
    }
    return b;
}

struct Given {
    Picture head;
    Bitmap* made = nullptr;
    Board board;

    Given() = default;
    Given(const Given&) = delete;
    Given& operator=(const Given&) = delete;
    ~Given() {
        if (made) destroy(made);
    }

    bool open(const void* info, const void* bits, u32 usage, i32 rows = -1) {
        if (!bits || !read_picture_head(info, usage, &head)) return false;
        if (head.compression == BI_RLE8 || head.compression == BI_RLE4) {
            made = unpacked(head, static_cast<const u8*>(bits), head.raw_bytes);
            if (made) board = made->board;
            return made != nullptr;
        }
        point_at(head, const_cast<void*>(bits), rows < 0 || rows > head.board.h ? head.board.h : rows);
        board = head.board;
        return true;
    }
};

inline void convert(const Board& from, i32 fx, i32 fy, const Board& to, i32 tx, i32 ty, i32 w, i32 h) {
    const bool same = from.same_format(to);
    for (i32 y = 0; y < h; ++y) {
        if (fy + y < 0 || fy + y >= from.h || ty + y < 0 || ty + y >= to.h) continue;
        for (i32 x = 0; x < w; ++x) {
            if (fx + x < 0 || fx + x >= from.w || tx + x < 0 || tx + x >= to.w) continue;
            const u32 raw = from.get(fx + x, fy + y);
            to.put(tx + x, ty + y, same ? raw : to.raw(from.rgb(raw)));
        }
    }
}

inline Bitmap* make_section(const void* info, u32 usage, void** bits, uptr share, u32 offset) {
    Picture p;
    if (bits) *bits = nullptr;
    if (!read_picture_head(info, usage, &p) || p.compression == BI_RLE8 || p.compression == BI_RLE4) return nullptr;
    Bitmap* b = made<Bitmap>(BITMAP);
    if (!b) return nullptr;
    b->section = true;
    b->upright = p.upright;
    b->compression = p.compression;
    b->bytes = static_cast<u64>(p.board.pitch) * static_cast<u64>(p.board.h);
    u8* at = nullptr;
    if (share) {
        at = reinterpret_cast<u8*>(win32::MapViewOfFile(share, 2, 0, 0, 0));
        if (at) at += offset;
    } else {
        at = b->memory = take_pixels(b->bytes, &b->mapped);
    }
    if (!at) {
        destroy(b);
        return nullptr;
    }
    point_at(p, at, p.board.h);
    b->board = p.board;
    if (p.board.depth <= 8) {
        __builtin_memcpy(b->colours, p.colours, sizeof(b->colours));
        b->board.colours = b->colours;
    }
    if (bits) *bits = at;
    return b;
}

inline Bitmap* copy_of(const Bitmap& from, i32 w = 0, i32 h = 0) {
    const Board& s = from.board;
    Bitmap* b = make_bitmap(w ? w : s.w, h ? h : s.h, s.depth == 1 && !from.section ? 1 : 32);
    if (!b) return nullptr;
    if ((w && w != s.w) || (h && h != s.h)) {
        for (i32 y = 0; y < b->board.h; ++y)
            for (i32 x = 0; x < b->board.w; ++x) b->board.put(x, y, b->board.raw(s.rgb(s.get(static_cast<i32>(static_cast<i64>(x) * s.w / b->board.w), static_cast<i32>(static_cast<i64>(y) * s.h / b->board.h)))));
        return b;
    }
    if (s.depth == 32 && b->board.depth == 32) {
        for (i32 y = 0; y < s.h; ++y) __builtin_memcpy(b->board.row(y), s.row(y), static_cast<usize>(s.w) * 4);
    } else {
        convert(s, 0, 0, b->board, 0, 0, s.w, s.h);
    }
    return b;
}

inline void blend(Dc& d, const Rect& to, const Board& from, const Rect& part, u32 alpha, bool own) {
    if (to.empty() || part.empty()) return;
    const Board& b = d.board;
    for (const Rect& c : live(d).parts) {
        const Rect r = c.common(to);
        for (i32 y = r.top; y < r.bottom; ++y) {
            const i32 sy = part.top + static_cast<i32>((2 * static_cast<i64>(y - to.top) + 1) * part.h() / (2 * static_cast<i64>(to.h())));
            if (sy < 0 || sy >= from.h) continue;
            for (i32 x = r.left; x < r.right; ++x) {
                const i32 sx = part.left + static_cast<i32>((2 * static_cast<i64>(x - to.left) + 1) * part.w() / (2 * static_cast<i64>(to.w())));
                if (sx < 0 || sx >= from.w) continue;
                const u32 raw = from.get(sx, sy), over = from.rgb(raw), under_raw = b.get(x, y), under = b.rgb(under_raw);
                const u32 a = own ? raw >> 24 : 255, full = (a * alpha + 127) / 255;
                u32 made_ = 0;
                for (u32 shift = 0; shift < 24; shift += 8) {
                    const u32 s = ((over >> shift & 0xFF) * alpha + 127) / 255, v = s + ((under >> shift & 0xFF) * (255 - full) + 127) / 255;
                    made_ |= (v > 255 ? 255 : v) << shift;
                }
                u32 out = b.raw(made_);
                if (b.depth == 32) {
                    const u32 v = full + ((under_raw >> 24) * (255 - full) + 127) / 255;
                    out |= (v > 255 ? 255 : v) << 24;
                }
                b.put(x, y, out);
            }
        }
    }
    mark(d, to);
}

}
