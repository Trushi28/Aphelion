#pragma once
#include "akgraph.hpp"

namespace mach::oc {

/// Unpacking as PNG files need it.
struct Unpacker {
    const u8* from;
    u64 bytes;
    u64 at = 0;
    u32 held = 0, bits = 0;
    List<u8>& out;
    u64 most;
    bool broken = false;

    struct Tree {
        u16 count[16];
        u16 sign[288];
        void build(const u8* lengths, u32 n) {
            memset(count, 0, sizeof(count));
            for (u32 i = 0; i < n; ++i) ++count[lengths[i]];
            count[0] = 0;
            u16 first[16] = {};
            for (u32 i = 1; i < 16; ++i) first[i] = static_cast<u16>(first[i - 1] + count[i - 1]);
            for (u32 i = 0; i < n; ++i)
                if (lengths[i]) sign[first[lengths[i]]++] = static_cast<u16>(i);
        }
    };

    u32 take(u32 n) {
        while (bits < n) {
            if (at >= bytes) {
                broken = true;
                return 0;
            }
            held |= static_cast<u32>(from[at++]) << bits;
            bits += 8;
        }
        const u32 v = held & ((1u << n) - 1);
        held >>= n;
        bits -= n;
        return v;
    }
    u32 sign(const Tree& t) {
        i32 code = 0, first = 0, index = 0;
        for (u32 i = 1; i < 16 && !broken; ++i) {
            code |= static_cast<i32>(take(1));
            const i32 n = t.count[i];
            if (code - n < first) return t.sign[index + code - first];
            index += n;
            first = (first + n) << 1;
            code <<= 1;
        }
        broken = true;
        return 0;
    }
    void block(const Tree& letters, const Tree& ways) {
        static constexpr u16 LENGTH[] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
        static constexpr u8 LENGTH_BITS[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
        static constexpr u16 WAY[] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
        while (!broken) {
            const u32 s = sign(letters);
            if (broken || s == 256) return;
            if (s < 256) {
                if (out.count >= most) broken = true;
                else out.push(static_cast<u8>(s));
                continue;
            }
            if (s > 285) {
                broken = true;
                return;
            }
            const u32 n = LENGTH[s - 257] + take(LENGTH_BITS[s - 257]), w = sign(ways);
            if (broken || w > 29) {
                broken = true;
                return;
            }
            const u32 back = WAY[w] + take(w < 4 ? 0 : w / 2 - 1);
            if (broken || back > out.count || out.count + n > most) {
                broken = true;
                return;
            }
            for (u32 i = 0; i < n; ++i) out.push(out[out.count - back]);
        }
    }
    bool run() {
        if (bytes < 2 || (from[0] & 15) != 8) return false;
        at = 2;
        for (bool last = false; !last && !broken;) {
            last = take(1);
            const u32 kind = take(2);
            if (kind == 0) {
                held = bits = 0;
                if (at + 4 > bytes) return false;
                const u32 n = from[at] | from[at + 1] << 8;
                at += 4;
                if (n > bytes - at || out.count + n > most) return false;
                for (u32 i = 0; i < n; ++i) out.push(from[at + i]);
                at += n;
                continue;
            }
            u8 lengths[320] = {};
            Tree letters, ways;
            if (kind == 1) {
                for (u32 i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
                letters.build(lengths, 288);
                for (u32 i = 0; i < 30; ++i) lengths[i] = 5;
                ways.build(lengths, 30);
            } else if (kind == 2) {
                const u32 many = take(5) + 257, far = take(5) + 1, codes = take(4) + 4;
                static constexpr u8 ORDER[] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
                if (many > 286 || far > 30) return false;
                for (u32 i = 0; i < codes; ++i) lengths[ORDER[i]] = static_cast<u8>(take(3));
                Tree small;
                small.build(lengths, 19);
                memset(lengths, 0, sizeof(lengths));
                for (u32 i = 0; i < many + far && !broken;) {
                    const u32 s = sign(small);
                    if (s < 16) {
                        lengths[i++] = static_cast<u8>(s);
                        continue;
                    }
                    if (s == 16 && !i) return false;
                    const u8 v = s == 16 ? lengths[i - 1] : 0;
                    u32 n = s == 16 ? 3 + take(2) : s == 17 ? 3 + take(3) : 11 + take(7);
                    if (i + n > many + far) return false;
                    while (n--) lengths[i++] = v;
                }
                letters.build(lengths, many);
                ways.build(lengths + many, far);
            } else return false;
            block(letters, ways);
        }
        return !broken;
    }
};

inline Pixels* read_png(const u8* b, u64 n) {
    static constexpr u8 HEAD[] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    constexpr u32 MOST_SIDE = 16384;
    if (n < 33 || memcmp(b, HEAD, 8) != 0) return nullptr;
    const auto word = [b](u64 at) { return static_cast<u32>(b[at]) << 24 | static_cast<u32>(b[at + 1]) << 16 | static_cast<u32>(b[at + 2]) << 8 | b[at + 3]; };
    const u32 w = word(16), h = word(20), depth = b[24], kind = b[25];
    const bool laced = b[28] == 1;
    if (!w || !h || w > MOST_SIDE || h > MOST_SIDE || static_cast<u64>(w) * h > 1u << 26 || b[28] > 1) return nullptr;
    if (!(depth == 8 || (depth == 16 && kind != 3) || ((depth == 1 || depth == 2 || depth == 4) && (kind == 0 || kind == 3)))) return nullptr;
    const u32 parts = kind == 0 || kind == 3 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
    if (!parts) return nullptr;
    List<u8> packed{}, raw{};
    u32 table[256] = {};
    i32 clear[3] = { -1, -1, -1 };
    for (u32& v : table) v = 0xFF000000;
    for (u64 at = 8; at + 12 <= n;) {
        const u32 size = word(at);
        const u8* name = b + at + 4;
        if (size > n - at - 12) break;
        const u8* d = b + at + 8;
        if (memcmp(name, "IDAT", 4) == 0)
            for (u32 i = 0; i < size; ++i) packed.push(d[i]);
        else if (memcmp(name, "PLTE", 4) == 0)
            for (u32 i = 0; i < size / 3 && i < 256; ++i) table[i] = 0xFF000000 | static_cast<u32>(d[i * 3]) << 16 | static_cast<u32>(d[i * 3 + 1]) << 8 | d[i * 3 + 2];
        else if (memcmp(name, "tRNS", 4) == 0) {
            if (kind == 3)
                for (u32 i = 0; i < size && i < 256; ++i) table[i] = (table[i] & 0xFFFFFF) | static_cast<u32>(d[i]) << 24;
            else
                for (u32 i = 0; i < 3 && i * 2 + 1 < size; ++i) clear[i] = d[i * 2] << 8 | d[i * 2 + 1];
        } else if (memcmp(name, "IEND", 4) == 0) break;
        at += size + 12ull;
    }
    static constexpr u8 PASS[7][4] = { { 0, 0, 8, 8 }, { 4, 0, 8, 8 }, { 0, 4, 4, 8 }, { 2, 0, 4, 4 }, { 0, 2, 2, 4 }, { 1, 0, 2, 2 }, { 0, 1, 1, 2 } };
    const u32 step = most(parts * depth / 8, 1u);
    u64 need = 0;
    const auto size_of_pass = [&](u32 pass, u32* pw, u32* ph) {
        *pw = laced ? (w + PASS[pass][2] - 1 - PASS[pass][0]) / PASS[pass][2] : w;
        *ph = laced ? (h + PASS[pass][3] - 1 - PASS[pass][1]) / PASS[pass][3] : h;
        return *pw && *ph ? (static_cast<u64>(*pw) * parts * depth + 7) / 8 : 0;
    };
    const u32 passes = laced ? 7 : 1;
    for (u32 i = 0; i < passes; ++i) {
        u32 pw, ph;
        if (const u64 row = size_of_pass(i, &pw, &ph)) need += (row + 1) * ph;
    }
    Unpacker u{ packed.at, packed.count, 0, 0, 0, raw, need, false };
    const bool good = u.run() && raw.count == need;
    packed.drop();
    Pixels* p = good ? new_pixels(static_cast<i32>(w), static_cast<i32>(h)) : nullptr;
    u8* line = raw.at;
    for (u32 pass = 0; p && pass < passes; ++pass) {
        u32 pw, ph;
        const u64 row = size_of_pass(pass, &pw, &ph);
        const u8* above = nullptr;
        for (u32 y = 0; row && y < ph; ++y) {
            const u8 how = *line++;
            for (u64 i = 0; i < row; ++i) {
                const i32 a = i >= step ? line[i - step] : 0, up = above ? above[i] : 0, c = above && i >= step ? above[i - step] : 0;
                const auto abs = [](i32 v) { return v < 0 ? -v : v; };
                const i32 pa = abs(up - c), pb = abs(a - c), pc = abs(a + up - 2 * c);
                line[i] = static_cast<u8>(line[i] + (how == 1 ? a : how == 2 ? up : how == 3 ? (a + up) / 2 : how == 4 ? (pa <= pb && pa <= pc ? a : pb <= pc ? up : c) : 0));
            }
            for (u32 x = 0; x < pw; ++x) {
                u32 v[4] = {};
                for (u32 k = 0; k < parts; ++k) {
                    const u64 i = static_cast<u64>(x) * parts + k;
                    v[k] = depth == 8 ? line[i] : depth == 16 ? static_cast<u32>(line[i * 2] << 8 | line[i * 2 + 1]) : line[x * depth / 8] >> (8 - depth - x * depth % 8) & ((1u << depth) - 1);
                }
                const bool gone = clear[0] >= 0 && static_cast<i32>(v[0]) == clear[0] && (parts < 3 || (static_cast<i32>(v[1]) == clear[1] && static_cast<i32>(v[2]) == clear[2]));
                const auto eight = [&](u32 k) { return depth == 16 ? v[k] >> 8 : depth == 8 ? v[k] : v[k] * 255 / ((1u << depth) - 1); };
                u32 all;
                if (kind == 3) all = table[v[0] & 255];
                else {
                    const u32 r = eight(0), g = parts >= 3 ? eight(1) : r, bl = parts >= 3 ? eight(2) : r, al = gone ? 0 : parts == 2 ? eight(1) : parts == 4 ? eight(3) : 255;
                    all = al << 24 | r << 16 | g << 8 | bl;
                }
                const u32 al = all >> 24;
                const u32 px = laced ? PASS[pass][0] + x * PASS[pass][2] : x, py = laced ? PASS[pass][1] + y * PASS[pass][3] : y;
                p->at[static_cast<u64>(py) * w + px] = al << 24 | (draw::dimmed(all | 0xFF000000, al) & 0xFFFFFF);
            }
            above = line;
            line += row;
        }
    }
    raw.drop();
    return p;
}

inline Picture* new_picture(Size size) {
    Picture* p = later(make<Picture>(NSImage));
    p->size = size;
    return p;
}
inline Pixels* pixels_of(Picture* p) {
    if (p->focus) return nullptr;
    if (!p->pixels && p->block && p->size.w > 0 && p->size.h > 0) {
        Pixels* made = new_pixels(static_cast<i32>(ceil(p->size.w * g_scale)), static_cast<i32>(ceil(p->size.h * g_scale)));
        const f64 h = made->h;
        const Matrix base = p->block_flips ? Matrix{ g_scale, 0, 0, g_scale, 0, 0 } : Matrix{ g_scale, 0, 0, -g_scale, 0, h };
        Context* g = later(new_context({ made->at, made->w, made->h, made->w }, base, p->block_flips, false));
        const Drawing d(g);
        (void)call_block<bool>(p->block, Rect{ 0, 0, p->size.w, p->size.h });
        p->pixels = keep(made);
    }
    return p->pixels;
}
inline void draw_picture(Context* g, Picture* p, Rect to, Rect from, f64 alpha, draw::Blend how, bool upside) {
    Pixels* px = p ? pixels_of(p) : nullptr;
    if (!px || p->size.w <= 0 || p->size.h <= 0) return;
    if (from.w == 0 && from.h == 0) from = { 0, 0, p->size.w, p->size.h };
    const f64 kx = px->w / p->size.w, ky = px->h / p->size.h;
    const Saved kept(g);
    g->now.blend = how;
    draw_pixels(g, px, { from.x * kx, px->h - (from.y + from.h) * ky, from.w * kx, from.h * ky }, to, alpha, upside);
}
inline bool load_picture(Picture* p, const u8* b, u64 n) {
    Pixels* px = read_png(b, n);
    if (!px) return false;
    assign(p->pixels, px);
    p->size = { static_cast<f64>(px->w), static_cast<f64>(px->h) };
    return true;
}
inline bool load_picture(Picture* p, const Str* path) {
    List<u8> bytes{};
    i32 e;
    const bool good = path && read_whole(bytes_of(path), &bytes, &e) && load_picture(p, bytes.at, bytes.count);
    bytes.drop();
    if (good && path && search(last_part(path), text("@2x."), 0, { 0, last_part(path)->count }).at != NOT_FOUND) p->size = { p->size.w / 2, p->size.h / 2 };
    return good;
}
inline Dict* named_pictures() {
    static constinit Dict* all = nullptr;
    if (!all) all = new_dict();
    return all;
}
MACH_FILL(NSImage) {
    c.gone([](Picture* p) {
        release(p->pixels);
        block_release(p->block);
        release(p->name);
        release(p->focus);
        release(p->tint);
    });
    c.at("imageNamed:", [](Class, SEL, Str* name) -> id {
        if (!name) return nullptr;
        if (const id had = value_of(named_pictures(), name)) return had;
        for (const char* type : { "", "png", "@2x.png" }) {
            Str* path = *type == '@' ? find_resource(main_bundle(), text_of("%s@2x", bytes_of(name)), text("png"), nullptr) : find_resource(main_bundle(), name, *type ? text(type) : nullptr, nullptr);
            Picture* p = path ? new_picture({ 0, 0 }) : nullptr;
            if (!p || !load_picture(p, path)) continue;
            p->name = keep(name);
            put(named_pictures(), name, p);
            return p;
        }
        return nullptr;
    });
    c.at("imageWithSystemSymbolName:accessibilityDescription:", [](Class, SEL, id, id) -> id { return nullptr; });
    c.at("imageWithSize:flipped:drawingHandler:", [](Class, SEL, Size s, bool flipped, void* block) -> id {
        Picture* p = new_picture(s);
        p->block = block_copy(block);
        p->block_flips = flipped;
        return p;
    });
    c.on("initWithSize:", [](Picture* self, SEL, Size s) -> id {
        self->size = s;
        return self;
    });
    static constexpr auto or_nothing = [](Picture* p, bool good) -> id {
        if (good) return p;
        release(p);
        return nullptr;
    };
    c.on("initWithContentsOfFile:", [](Picture* self, SEL, Str* path) -> id { return or_nothing(self, load_picture(self, path)); });
    c.on("initByReferencingFile:", [](Picture* self, SEL, Str* path) -> id { return or_nothing(self, load_picture(self, path)); });
    c.on("initWithContentsOfURL:", [](Picture* self, SEL, id url) -> id { return or_nothing(self, load_picture(self, path_of(url))); });
    c.on("initWithData:", [](Picture* self, SEL, Data* d) -> id { return or_nothing(self, d && load_picture(self, d->at, d->count)); });
    c.on("initWithCGImage:size:", [](Picture* self, SEL, Pixels* px, Size s) -> id {
        self->pixels = keep(px);
        self->size = s.w > 0 ? s : Size{ static_cast<f64>(px->w), static_cast<f64>(px->h) };
        return self;
    });
    c.on("size", [](Picture* self, SEL) -> Size { return self->size; });
    c.on("setSize:", [](Picture* self, SEL, Size s) { self->size = s; });
    c.on("isValid", [](Picture* self, SEL) { return self->size.w > 0 && self->size.h > 0; });
    c.on("name", [](Picture* self, SEL) -> id { return self->name; });
    c.on("setName:", [](Picture* self, SEL, Str* n) {
        assign(self->name, n);
        if (n) put(named_pictures(), n, self);
        return true;
    });
    c.on("isTemplate", [](Picture* self, SEL) { return self->templated; });
    c.on("setTemplate:", [](Picture* self, SEL, bool v) { self->templated = v; });
    for (const char* n : { "setScalesWhenResized:", "setCacheMode:", "setMatchesOnlyOnBestFittingAxis:" }) c.on(n, [](id, SEL, u64) {});
    c.on("lockFocus", [](Picture* self, SEL) {
        if (self->focus) return;
        Pixels* px = new_pixels(static_cast<i32>(ceil(self->size.w * g_scale)), static_cast<i32>(ceil(self->size.h * g_scale)));
        if (const Pixels* had = pixels_of(self); had && had->w == px->w && had->h == px->h) memcpy(px->at, had->at, static_cast<u64>(px->w) * static_cast<u64>(px->h) * 4);
        assign(self->pixels, px);
        self->focus = new_context({ px->at, px->w, px->h, px->w }, { g_scale, 0, 0, -g_scale, 0, static_cast<f64>(px->h) }, false, false);
        self->focus->cg = now_place();
        now_place() = self->focus;
    });
    c.on("unlockFocus", [](Picture* self, SEL) {
        if (!self->focus) return;
        now_place() = static_cast<Context*>(self->focus->cg);
        let_go(self->focus);
    });
    static constexpr auto draw_in = [](Picture* p, Rect to, Rect from, u64 op, f64 alpha, bool respects) {
        if (Context* g = now_drawing()) draw_picture(g, p, to, from, alpha, blend_of(op), respects && g->flipped);
    };
    c.on("drawInRect:", [](Picture* self, SEL, Rect r) { draw_in(self, r, {}, 2, 1, true); });
    c.on("drawInRect:fromRect:operation:fraction:", [](Picture* self, SEL, Rect r, Rect from, u64 op, f64 a) { draw_in(self, r, from, op, a, false); });
    c.on("drawInRect:fromRect:operation:fraction:respectFlipped:hints:", [](Picture* self, SEL, Rect r, Rect from, u64 op, f64 a, bool respects, id) { draw_in(self, r, from, op, a, respects); });
    c.on("drawAtPoint:fromRect:operation:fraction:", [](Picture* self, SEL, Point p, Rect from, u64 op, f64 a) { draw_in(self, { p.x, p.y, from.w == 0 ? self->size.w : from.w, from.h == 0 ? self->size.h : from.h }, from, op, a, false); });
    c.on("CGImageForProposedRect:context:hints:", [](Picture* self, SEL, Rect*, id, id) -> id { return pixels_of(self); });
    c.on("recache", [](Picture*, SEL) {});
}

}

/// The plain functions of CoreGraphics and AppKit's drawing.
namespace mach::oc::plain {

inline Context* CGContextRetain(Context* g) { return keep(g); }
inline void CGContextRelease(Context* g) { release(g); }
inline void CGContextSaveGState(Context* g) {
    if (g) save(g);
}
inline void CGContextRestoreGState(Context* g) {
    if (g) restore(g);
}
inline void CGContextTranslateCTM(Context* g, f64 x, f64 y) { g->now.m = Matrix{ 1, 0, 0, 1, x, y }.then(g->now.m); }
inline void CGContextScaleCTM(Context* g, f64 x, f64 y) { g->now.m = Matrix{ x, 0, 0, y, 0, 0 }.then(g->now.m); }
inline void CGContextRotateCTM(Context* g, f64 a) { g->now.m = Matrix{ cos(a), sin(a), -sin(a), cos(a), 0, 0 }.then(g->now.m); }
inline void CGContextConcatCTM(Context* g, Matrix m) { g->now.m = m.then(g->now.m); }
inline Matrix CGContextGetCTM(Context* g) { return g->now.m.then({ 1, 0, 0, -1, 0, static_cast<f64>(g->board.h) }); }

inline void CGContextBeginPath(Context* g) { g->path.clear(); }
inline void CGContextMoveToPoint(Context* g, f64 x, f64 y) { g->path.start(g->now.m.on(Point{ x, y })); }
inline void CGContextAddLineToPoint(Context* g, f64 x, f64 y) { g->path.line(g->now.m.on(Point{ x, y })); }
inline void CGContextAddCurveToPoint(Context* g, f64 ax, f64 ay, f64 bx, f64 by, f64 x, f64 y) { g->path.curve(g->now.m.on(Point{ ax, ay }), g->now.m.on(Point{ bx, by }), g->now.m.on(Point{ x, y })); }
inline void CGContextAddQuadCurveToPoint(Context* g, f64 ax, f64 ay, f64 x, f64 y) { g->path.bend(g->now.m.on(Point{ ax, ay }), g->now.m.on(Point{ x, y })); }
inline void CGContextClosePath(Context* g) { g->path.close(); }
template <class Fill>
void add_shape(Context* g, bool joined, Fill fill) {
    draw::Brief<draw::Path> p;
    fill(p);
    const u32 at = g->path.steps.count;
    g->path.add(p, g->now.m);
    if (joined && at && g->path.steps.count > at) g->path.steps[at].go = draw::Go::Line;
}
inline void CGContextAddRect(Context* g, Rect r) { add_shape(g, false, [&](draw::Path& p) { p.box(r); }); }
inline void CGContextAddRects(Context* g, const Rect* r, u64 n) {
    for (u64 i = 0; i < n; ++i) CGContextAddRect(g, r[i]);
}
inline void CGContextAddLines(Context* g, const Point* p, u64 n) {
    for (u64 i = 0; i < n; ++i) i ? CGContextAddLineToPoint(g, p[i].x, p[i].y) : CGContextMoveToPoint(g, p[i].x, p[i].y);
}
inline void CGContextAddEllipseInRect(Context* g, Rect r) { add_shape(g, false, [&](draw::Path& p) { p.oval(r); }); }
inline void arc_to(draw::Path& p, f64 x, f64 y, f64 r, f64 from, f64 to, bool clockwise) {
    constexpr f64 AROUND = 6.283185307179586;
    if (clockwise)
        while (to > from) to -= AROUND;
    else
        while (to < from) to += AROUND;
    p.arc({ x, y }, r, r, from, least(most(to, from - AROUND), from + AROUND), true);
}
inline void CGContextAddArc(Context* g, f64 x, f64 y, f64 r, f64 from, f64 to, i32 clockwise) { add_shape(g, true, [&](draw::Path& p) { arc_to(p, x, y, r, from, to, clockwise != 0); }); }
/// A round corner between two straight ways.
inline void corner_to(draw::Path& p, Point from, Point a, Point b, f64 r) {
    const f64 ux = from.x - a.x, uy = from.y - a.y, vx = b.x - a.x, vy = b.y - a.y, un = hypot(ux, uy), vn = hypot(vx, vy);
    const f64 cross = ux * vy - uy * vx;
    if (un == 0 || vn == 0 || fabs(cross) < 1e-9 * un * vn) return p.line(a);
    const f64 half = acos((ux * vx + uy * vy) / (un * vn)) / 2, away = r / tan(half);
    const Point s{ a.x + ux / un * away, a.y + uy / un * away }, e{ a.x + vx / vn * away, a.y + vy / vn * away };
    const f64 side = cross > 0 ? 1 : -1;
    const Point centre{ s.x - uy / un * r * side, s.y + ux / un * r * side };
    f64 t = atan2(s.y - centre.y, s.x - centre.x), z = atan2(e.y - centre.y, e.x - centre.x);
    while (z - t > 3.141592653589793) z -= 6.283185307179586;
    while (t - z > 3.141592653589793) z += 6.283185307179586;
    p.line(s);
    p.arc(centre, r, r, t, z, true);
}
inline void CGContextAddArcToPoint(Context* g, f64 ax, f64 ay, f64 bx, f64 by, f64 r) {
    Point here{};
    if (!g->path.here(&here)) return;
    const Point from = g->now.m.back().on(here);
    add_shape(g, true, [&](draw::Path& p) { corner_to(p, from, { ax, ay }, { bx, by }, r); });
}
inline void CGContextAddPath(Context* g, Way* w) {
    if (w) g->path.add(w->path, g->now.m);
}
inline bool CGContextIsPathEmpty(Context* g) { return g->path.steps.count == 0; }
inline Point CGContextGetPathCurrentPoint(Context* g) {
    Point p{};
    return g->path.here(&p) ? g->now.m.back().on(p) : Point{ 0, 0 };
}
inline Rect CGContextGetPathBoundingBox(Context* g) {
    Rect r;
    return g->path.bounds(&r, true) ? g->now.m.back().on(r) : g_null_rect;
}
/// 0 fill, 1 even-odd fill, 2 stroke, 3 fill and stroke, 4 even-odd fill and stroke
inline void CGContextDrawPath(Context* g, i32 how) {
    if (how != 2) fill_path(g, g->path, Matrix{}, how == 1 || how == 4, g->now.fill);
    if (how >= 2) stroke_path(g, g->path, Matrix{}, g->now.pen, g->now.m.scale(), g->now.line);
    g->path.clear();
}
inline void CGContextFillPath(Context* g) { CGContextDrawPath(g, 0); }
inline void CGContextEOFillPath(Context* g) { CGContextDrawPath(g, 1); }
inline void CGContextStrokePath(Context* g) { CGContextDrawPath(g, 2); }
inline void CGContextFillRect(Context* g, Rect r) { fill_box(g, standard(r), g->now.fill); }
inline void CGContextFillRects(Context* g, const Rect* r, u64 n) {
    for (u64 i = 0; i < n; ++i) CGContextFillRect(g, r[i]);
}
inline void stroke_shape(Context* g, f64 wide, const draw::Path& p) {
    draw::Pen pen = g->now.pen;
    pen.width = wide;
    stroke_path(g, p, g->now.m, pen, g->now.m.scale(), g->now.line);
}
inline void CGContextStrokeRectWithWidth(Context* g, Rect r, f64 wide) {
    draw::Brief<draw::Path> p;
    p.box(r);
    stroke_shape(g, wide, p);
}
inline void CGContextStrokeRect(Context* g, Rect r) { CGContextStrokeRectWithWidth(g, r, g->now.pen.width); }
inline void CGContextClearRect(Context* g, Rect r) {
    const draw::Blend was = g->now.blend;
    g->now.blend = draw::Blend::Clear;
    fill_box(g, standard(r), Colour{});
    g->now.blend = was;
}
inline void CGContextFillEllipseInRect(Context* g, Rect r) {
    draw::Brief<draw::Path> p;
    p.oval(r);
    fill_path(g, p, g->now.m, false, g->now.fill);
}
inline void CGContextStrokeEllipseInRect(Context* g, Rect r) {
    draw::Brief<draw::Path> p;
    p.oval(r);
    stroke_shape(g, g->now.pen.width, p);
}
inline void CGContextStrokeLineSegments(Context* g, const Point* at, u64 n) {
    draw::Brief<draw::Path> p;
    for (u64 i = 0; i + 1 < n; i += 2) {
        p.start(at[i]);
        p.line(at[i + 1]);
    }
    stroke_shape(g, g->now.pen.width, p);
}
inline void CGContextClip(Context* g) {
    clip_path(g, g->path, Matrix{}, false);
    g->path.clear();
}
inline void CGContextEOClip(Context* g) {
    clip_path(g, g->path, Matrix{}, true);
    g->path.clear();
}
inline void CGContextClipToRect(Context* g, Rect r) { clip_box(g, standard(r)); }
inline void CGContextClipToRects(Context* g, const Rect* r, u64 n) {
    draw::Brief<draw::Path> p;
    for (u64 i = 0; i < n; ++i) p.box(standard(r[i]));
    clip_path(g, p, g->now.m, false);
}
inline Rect CGContextGetClipBoundingBox(Context* g) { return clip_bounds(g); }
inline void CGContextSetLineWidth(Context* g, f64 v) { g->now.pen.width = v; }
inline void CGContextSetLineCap(Context* g, i32 v) { g->now.pen.cap = static_cast<draw::Cap>(v > 2 ? 0 : v); }
inline void CGContextSetLineJoin(Context* g, i32 v) { g->now.pen.join = static_cast<draw::Join>(v > 2 ? 0 : v); }
inline void CGContextSetMiterLimit(Context* g, f64 v) { g->now.pen.miter = v; }
inline void CGContextSetFlatness(Context*, f64) {}
inline void CGContextSetLineDash(Context* g, f64 phase, const f64* at, u64 n) {
    g->now.pen.dashes = at ? static_cast<u32>(least<u64>(n, draw::MOST_DASHES)) : 0;
    for (u32 i = 0; i < g->now.pen.dashes; ++i) g->now.pen.dash[i] = at[i];
    g->now.pen.phase = phase;
}
inline Colour shade(f64 r, f64 g, f64 b, f64 a) { return { static_cast<f32>(r), static_cast<f32>(g), static_cast<f32>(b), static_cast<f32>(a) }; }
inline void CGContextSetRGBFillColor(Context* c, f64 r, f64 g, f64 b, f64 a) { c->now.fill = shade(r, g, b, a); }
inline void CGContextSetRGBStrokeColor(Context* c, f64 r, f64 g, f64 b, f64 a) { c->now.line = shade(r, g, b, a); }
inline void CGContextSetGrayFillColor(Context* c, f64 v, f64 a) { c->now.fill = shade(v, v, v, a); }
inline void CGContextSetGrayStrokeColor(Context* c, f64 v, f64 a) { c->now.line = shade(v, v, v, a); }
inline void CGContextSetFillColorWithColor(Context* c, Color* o) {
    if (o) c->now.fill = o->c;
}
inline void CGContextSetStrokeColorWithColor(Context* c, Color* o) {
    if (o) c->now.line = o->c;
}
inline void CGContextSetFillColor(Context* c, const f64* v) { c->now.fill = shade(v[0], v[1], v[2], v[3]); }
inline void CGContextSetStrokeColor(Context* c, const f64* v) { c->now.line = shade(v[0], v[1], v[2], v[3]); }
inline void CGContextSetFillColorSpace(Context*, id) {}
inline void CGContextSetStrokeColorSpace(Context*, id) {}
inline void CGContextSetAlpha(Context* g, f64 a) { g->now.alpha = a; }
inline void CGContextSetBlendMode(Context* g, i32 v) { g->now.blend = v >= 0 && v <= 27 ? static_cast<draw::Blend>(v) : draw::Blend::Normal; }
inline void CGContextSetShouldAntialias(Context*, bool) {}
inline void CGContextSetAllowsAntialiasing(Context*, bool) {}
inline void CGContextSetShouldSmoothFonts(Context*, bool) {}
inline void CGContextSetInterpolationQuality(Context* g, i32 v) { g->now.sharp = v == 1; }
inline void CGContextSetShadow(Context*, Size, f64) {}
inline void CGContextSetShadowWithColor(Context*, Size, f64, id) {}
inline void CGContextFlush(Context*) {}
inline void CGContextSynchronize(Context*) {}
inline void CGContextBeginTransparencyLayer(Context* g, id) { save(g); }
inline void CGContextEndTransparencyLayer(Context* g) { restore(g); }
inline void CGContextSetTextMatrix(Context* g, Matrix m) { g->words = m; }
inline void CGContextDrawImage(Context* g, Rect r, Pixels* p) {
    if (p) draw_pixels(g, p, { 0, 0, static_cast<f64>(p->w), static_cast<f64>(p->h) }, r, 1, false);
}
inline void CGContextDrawLinearGradient(Context* g, Shade* s, Point a, Point b, u32 how) { fill_shade(g, s, a, b, how); }
inline void CGContextDrawRadialGradient(Context* g, Shade* s, Point a, f64 ra, Point b, f64 rb, u32 how) { fill_rings(g, s, a, ra, b, rb, how); }

inline id CGColorSpaceCreateDeviceRGB() { return retain(place(CGSpaceKind, "RGB")); }
inline id CGColorSpaceCreateDeviceGray() { return retain(place(CGSpaceKind, "Gray")); }
inline id CGColorSpaceCreateWithName(id) { return retain(place(CGSpaceKind, "RGB")); }
inline void CGColorSpaceRelease(id o) { release(o); }
inline id CGColorSpaceRetain(id o) { return retain(o); }
inline u64 CGColorSpaceGetNumberOfComponents(Place* p) { return same(p->name, "Gray") ? 1 : 3; }
inline id CGColorCreate(Place* space, const f64* v) { return retain(new_color(same(space->name, "Gray") ? shade(v[0], v[0], v[0], v[1]) : shade(v[0], v[1], v[2], v[3]))); }
inline id CGColorCreateGenericRGB(f64 r, f64 g, f64 b, f64 a) { return retain(new_color(shade(r, g, b, a))); }
inline id CGColorCreateSRGB(f64 r, f64 g, f64 b, f64 a) { return retain(new_color(shade(r, g, b, a))); }
inline id CGColorCreateGenericGray(f64 v, f64 a) { return retain(new_color(shade(v, v, v, a))); }
inline id CGColorCreateCopyWithAlpha(Color* c, f64 a) {
    Colour o = c->c;
    o.a = static_cast<f32>(a);
    return retain(new_color(o));
}
inline id CGColorRetain(id o) { return retain(o); }
inline void CGColorRelease(id o) { release(o); }
inline f64 CGColorGetAlpha(Color* c) { return static_cast<f64>(c->c.a); }

inline id CGGradientCreateWithColors(id, Array* colors, const f64* at) {
    Shade* s = make<Shade>(NSGradient);
    for (u64 i = 0; i < colors->count; ++i) s->stops.push({ static_cast<f32>(at ? at[i] : colors->count > 1 ? static_cast<f64>(i) / static_cast<f64>(colors->count - 1) : 0), static_cast<Color*>(colors->at[i])->c });
    return s;
}
inline id CGGradientCreateWithColorComponents(Place* space, const f64* v, const f64* at, u64 n) {
    Shade* s = make<Shade>(NSGradient);
    const bool gray = same(space->name, "Gray");
    for (u64 i = 0; i < n; ++i) s->stops.push({ static_cast<f32>(at ? at[i] : n > 1 ? static_cast<f64>(i) / static_cast<f64>(n - 1) : 0), gray ? shade(v[i * 2], v[i * 2], v[i * 2], v[i * 2 + 1]) : shade(v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]) });
    return s;
}
inline id CGGradientRetain(id o) { return retain(o); }
inline void CGGradientRelease(id o) { release(o); }

/// Pictures whose bytes the program looks after itself have to be of 32 bits, blue first or red first.
struct Bytes32 {
    bool red_first, plain;
};
inline bool bytes_kind(u32 info, Bytes32* out) {
    const u32 alpha = info & 31, order = info & 0x7000;
    const bool first = alpha == 2 || alpha == 4 || alpha == 6;
    if (alpha == 0 || alpha == 7 || (order != 0 && order != 0x2000 && order != 0x4000)) return false;
    *out = { !(first && order == 0x2000), alpha == 5 || alpha == 6 };
    return first ? order == 0x2000 : order != 0x2000;
}
inline Context* CGBitmapContextCreate(void* at, u64 w, u64 h, u64 bits, u64 row, id, u32 info) {
    Bytes32 kind;
    if (!w || !h || w > 32768 || h > 32768 || bits != 8 || !bytes_kind(info, &kind) || (at && (row & 3 || row < w * 4))) return nullptr;
    if (!row) row = w * 4;
    const bool owns = !at;
    if (owns) at = calloc(h, row);
    if (!at) return nullptr;
    Context* g = new_context({ static_cast<u32*>(at), static_cast<i32>(w), static_cast<i32>(h), static_cast<i64>(row / 4) }, { 1, 0, 0, -1, 0, static_cast<f64>(h) }, false, owns);
    g->board.red_first = kind.red_first;
    return g;
}
inline void* CGBitmapContextGetData(Context* g) { return g->board.at; }
inline u64 CGBitmapContextGetWidth(Context* g) { return static_cast<u64>(g->board.w); }
inline u64 CGBitmapContextGetHeight(Context* g) { return static_cast<u64>(g->board.h); }
inline u64 CGBitmapContextGetBytesPerRow(Context* g) { return static_cast<u64>(g->board.pitch) * 4; }
inline Pixels* CGBitmapContextCreateImage(Context* g) {
    Pixels* p = keep(new_pixels(g->board.w, g->board.h));
    for (i32 y = 0; y < g->board.h; ++y) memcpy(p->at + static_cast<i64>(y) * p->w, g->board.row(y), static_cast<u64>(p->w) * 4);
    if (g->board.red_first)
        for (i64 i = 0; i < static_cast<i64>(p->w) * p->h; ++i) p->at[i] = draw::turned_round(p->at[i]);
    return p;
}
inline Data* CGDataProviderCreateWithData(void*, const void* at, u64 bytes, void (*done)(void*, const void*, u64)) {
    Data* d = new_data(at, bytes);
    if (done) done(nullptr, at, bytes);
    return d;
}
inline Data* CGDataProviderCreateWithCFData(Data* d) { return keep(d); }
inline void CGDataProviderRelease(id o) { release(o); }
inline Pixels* CGImageCreate(u64 w, u64 h, u64 bits, u64 whole, u64 row, id, u32 info, Data* d, const f64*, bool, i32) {
    if (!w || !h || w > 32768 || h > 32768 || bits != 8 || (whole != 32 && whole != 24) || !d || row < w * whole / 8 || d->count < row * (h - 1) + w * whole / 8) return nullptr;
    const u32 alpha = info & 31, step = static_cast<u32>(whole / 8);
    const bool first = step == 4 && (alpha == 2 || alpha == 4 || alpha == 6), turned = (info & 0x7000) == 0x2000, has = alpha >= 1 && alpha <= 4 && step == 4, clean = alpha == 3 || alpha == 4;
    Pixels* p = keep(new_pixels(static_cast<i32>(w), static_cast<i32>(h)));
    for (u64 y = 0; y < h; ++y)
        for (u64 x = 0; x < w; ++x) {
            u8 v[4];
            const u8* s = d->at + y * row + x * step;
            for (u32 k = 0; k < step; ++k) v[k] = s[turned && step == 4 ? 3 - k : k];
            const u32 r = v[first], g = v[first + 1], b = v[first + 2], a = has ? v[first ? 0 : 3] : 255;
            const u32 rgb = r << 16 | g << 8 | b;
            p->at[y * w + x] = a << 24 | (clean ? draw::dimmed(rgb, a) & 0xFFFFFF : rgb);
        }
    return p;
}
inline Pixels* CGImageRetain(Pixels* p) { return keep(p); }
inline void CGImageRelease(Pixels* p) { release(p); }
inline u64 CGImageGetWidth(Pixels* p) { return p ? static_cast<u64>(p->w) : 0; }
inline u64 CGImageGetHeight(Pixels* p) { return p ? static_cast<u64>(p->h) : 0; }
inline Pixels* CGImageCreateWithImageInRect(Pixels* p, Rect r) {
    const draw::Area a = draw::area_of(r).common({ 0, 0, p->w, p->h });
    if (a.empty()) return nullptr;
    Pixels* q = keep(new_pixels(a.w(), a.h()));
    for (i32 y = 0; y < a.h(); ++y) memcpy(q->at + static_cast<i64>(y) * q->w, p->at + static_cast<i64>(y + a.t) * p->w + a.l, static_cast<u64>(q->w) * 4);
    return q;
}

inline Way* CGPathCreateMutable() { return new_way(CGPathKind); }
inline Way* CGPathCreateMutableCopy(Way* w) {
    Way* n = new_way(CGPathKind);
    n->path.steps.copy(w->path.steps);
    return n;
}
inline Way* CGPathCreateCopy(Way* w) { return CGPathCreateMutableCopy(w); }
inline Way* CGPathRetain(Way* w) { return keep(w); }
inline void CGPathRelease(Way* w) { release(w); }
inline Point under(const Matrix* m, f64 x, f64 y) { return m ? m->on(Point{ x, y }) : Point{ x, y }; }
inline void CGPathMoveToPoint(Way* w, const Matrix* m, f64 x, f64 y) { w->path.start(under(m, x, y)); }
inline void CGPathAddLineToPoint(Way* w, const Matrix* m, f64 x, f64 y) { w->path.line(under(m, x, y)); }
inline void CGPathAddCurveToPoint(Way* w, const Matrix* m, f64 ax, f64 ay, f64 bx, f64 by, f64 x, f64 y) { w->path.curve(under(m, ax, ay), under(m, bx, by), under(m, x, y)); }
inline void CGPathAddQuadCurveToPoint(Way* w, const Matrix* m, f64 ax, f64 ay, f64 x, f64 y) { w->path.bend(under(m, ax, ay), under(m, x, y)); }
inline void CGPathCloseSubpath(Way* w) { w->path.close(); }
template <class Fill>
void add_shape(Way* w, const Matrix* m, bool joined, Fill fill) {
    draw::Brief<draw::Path> p;
    fill(p);
    const u32 at = w->path.steps.count;
    w->path.add(p, m ? *m : Matrix{});
    if (joined && at && w->path.steps.count > at) w->path.steps[at].go = draw::Go::Line;
}
inline void CGPathAddRect(Way* w, const Matrix* m, Rect r) { add_shape(w, m, false, [&](draw::Path& p) { p.box(r); }); }
inline void CGPathAddEllipseInRect(Way* w, const Matrix* m, Rect r) { add_shape(w, m, false, [&](draw::Path& p) { p.oval(r); }); }
inline void CGPathAddRoundedRect(Way* w, const Matrix* m, Rect r, f64 rx, f64 ry) { add_shape(w, m, false, [&](draw::Path& p) { p.round_box(r, rx, ry); }); }
inline void CGPathAddArc(Way* w, const Matrix* m, f64 x, f64 y, f64 r, f64 from, f64 to, bool clockwise) { add_shape(w, m, true, [&](draw::Path& p) { arc_to(p, x, y, r, from, to, clockwise); }); }
inline void CGPathAddArcToPoint(Way* w, const Matrix* m, f64 ax, f64 ay, f64 bx, f64 by, f64 r) {
    Point here{};
    if (!w->path.here(&here)) return;
    const Point from = m ? m->back().on(here) : here;
    add_shape(w, m, true, [&](draw::Path& p) { corner_to(p, from, { ax, ay }, { bx, by }, r); });
}
inline void CGPathAddLines(Way* w, const Matrix* m, const Point* p, u64 n) {
    for (u64 i = 0; i < n; ++i) i ? CGPathAddLineToPoint(w, m, p[i].x, p[i].y) : CGPathMoveToPoint(w, m, p[i].x, p[i].y);
}
inline void CGPathAddPath(Way* w, const Matrix* m, Way* o) { w->path.add(o->path, m ? *m : Matrix{}); }
inline Way* CGPathCreateWithRect(Rect r, const Matrix* m) {
    Way* w = CGPathCreateMutable();
    CGPathAddRect(w, m, r);
    return w;
}
inline Way* CGPathCreateWithEllipseInRect(Rect r, const Matrix* m) {
    Way* w = CGPathCreateMutable();
    CGPathAddEllipseInRect(w, m, r);
    return w;
}
inline Way* CGPathCreateWithRoundedRect(Rect r, f64 rx, f64 ry, const Matrix* m) {
    Way* w = CGPathCreateMutable();
    CGPathAddRoundedRect(w, m, r, rx, ry);
    return w;
}
inline bool CGPathIsEmpty(Way* w) { return w->path.steps.count == 0; }
inline Rect CGPathGetBoundingBox(Way* w) {
    Rect r;
    return w->path.bounds(&r, true) ? r : g_null_rect;
}
inline Rect CGPathGetPathBoundingBox(Way* w) {
    Rect r;
    return w->path.bounds(&r, false) ? r : g_null_rect;
}
inline Point CGPathGetCurrentPoint(Way* w) {
    Point p{};
    (void)w->path.here(&p);
    return p;
}
inline bool CGPathContainsPoint(Way* w, const Matrix* m, Point p, bool even_odd) {
    const Point q = m ? m->on(p) : p;
    const bool was = w->even_odd;
    w->even_odd = even_odd;
    const auto run = reinterpret_cast<bool (*)(id, SEL, Point)>(find(send(NSBezierPath, SEL_("bezierPath")), SEL_("containsPoint:")));
    const bool in = run(w, SEL_("containsPoint:"), q);
    w->even_odd = was;
    return in;
}
inline void CGContextStrokeWay(Context* g, Way* w) { stroke_shape(g, g->now.pen.width, w->path); }

inline constexpr Matrix g_same_place{};
inline Matrix CGAffineTransformMake(f64 a, f64 b, f64 c, f64 d, f64 x, f64 y) { return { a, b, c, d, x, y }; }
inline Matrix CGAffineTransformMakeTranslation(f64 x, f64 y) { return { 1, 0, 0, 1, x, y }; }
inline Matrix CGAffineTransformMakeScale(f64 x, f64 y) { return { x, 0, 0, y, 0, 0 }; }
inline Matrix CGAffineTransformMakeRotation(f64 a) { return { cos(a), sin(a), -sin(a), cos(a), 0, 0 }; }
inline Matrix CGAffineTransformTranslate(Matrix m, f64 x, f64 y) { return Matrix{ 1, 0, 0, 1, x, y }.then(m); }
inline Matrix CGAffineTransformScale(Matrix m, f64 x, f64 y) { return Matrix{ x, 0, 0, y, 0, 0 }.then(m); }
inline Matrix CGAffineTransformRotate(Matrix m, f64 a) { return CGAffineTransformMakeRotation(a).then(m); }
inline Matrix CGAffineTransformConcat(Matrix a, Matrix b) { return a.then(b); }
inline Matrix CGAffineTransformInvert(Matrix m) { return m.back(); }
inline bool CGAffineTransformIsIdentity(Matrix m) { return m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.x == 0 && m.y == 0; }
inline bool CGAffineTransformEqualToTransform(Matrix a, Matrix b) { return memcmp(&a, &b, sizeof(a)) == 0; }
inline Point CGPointApplyAffineTransform(Point p, Matrix m) { return m.on(p); }
inline Size CGSizeApplyAffineTransform(Size s, Matrix m) {
    const Point p = m.turned({ s.w, s.h });
    return { p.x, p.y };
}
inline Rect CGRectApplyAffineTransform(Rect r, Matrix m) { return m.on(r); }

inline void NSRectFillUsingOperation(Rect r, u64 op) {
    Context* g = now_drawing();
    if (!g) return;
    const draw::Blend was = g->now.blend;
    g->now.blend = blend_of(op);
    fill_box(g, r, g->now.fill);
    g->now.blend = was;
}
inline void NSRectFill(Rect r) { NSRectFillUsingOperation(r, 1); }
inline void NSRectFillList(const Rect* r, i64 n) {
    for (i64 i = 0; i < n; ++i) NSRectFill(r[i]);
}
inline void NSRectFillListWithColors(const Rect* r, Color* const* c, i64 n) {
    for (i64 i = 0; now_drawing() && i < n; ++i) fill_box(now_drawing(), r[i], c[i]->c);
}
inline void NSFrameRectWithWidth(Rect r, f64 w) {
    NSRectFill({ r.x, r.y, r.w, w });
    NSRectFill({ r.x, r.y + r.h - w, r.w, w });
    NSRectFill({ r.x, r.y + w, w, r.h - 2 * w });
    NSRectFill({ r.x + r.w - w, r.y + w, w, r.h - 2 * w });
}
inline void NSFrameRect(Rect r) { NSFrameRectWithWidth(r, 1); }
inline void NSRectClip(Rect r) {
    if (Context* g = now_drawing()) clip_box(g, r);
}
inline void NSEraseRect(Rect r) {
    if (Context* g = now_drawing()) fill_box(g, r, draw::colour(0xFFFFFF));
}
inline void NSRectClipList(const Rect* r, i64 n) {
    if (Context* g = now_drawing()) CGContextClipToRects(g, r, static_cast<u64>(n));
}

}
