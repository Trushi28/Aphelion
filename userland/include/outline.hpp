/// Outlines, their coverage and the letters of Cornea. Included inside a namespace that has take, give, List, Brief, least, most and within.
inline f32 root(f32 v) {
    asm("sqrtss %0, %0" : "+x"(v));
    return v;
}
inline i32 floor_of(f32 v) {
    const i32 n = static_cast<i32>(v);
    return n - (static_cast<f32>(n) > v);
}
inline i32 ceil_of(f32 v) { return -floor_of(-v); }
inline i32 round_of(f32 v) { return floor_of(v + 0.5f); }
inline f32 size_of(f32 v) { return v < 0 ? -v : v; }

struct Spot {
    f32 x, y;
};

struct Mask {
    i32 x, y, w, h;
    u8* cover;
};

struct Outline {
    List<Spot> points;
    List<u32> ends;
    bool broken = false;

    void drop() {
        points.drop();
        ends.drop();
    }
    void clear() {
        points.count = ends.count = 0;
        broken = false;
    }
    void close() {
        if (points.count > (ends.count ? ends.last() : 0)) broken |= !ends.push(points.count);
    }
    void start(Spot p) {
        close();
        broken |= !points.push(p);
    }
    void line(Spot p) { broken |= !points.push(p); }
    void curve(Spot by, Spot to) {
        if (points.count == 0) return;
        const Spot from = points.last();
        const f32 bx = from.x - 2 * by.x + to.x, byy = from.y - 2 * by.y + to.y;
        const i32 n = within(ceil_of(root(root(bx * bx + byy * byy) / 0.08f)), 1, 64);
        for (i32 i = 1; i <= n; ++i) {
            const f32 t = static_cast<f32>(i) / static_cast<f32>(n), a = (1 - t) * (1 - t), b = 2 * t * (1 - t), c = t * t;
            line({ a * from.x + b * by.x + c * to.x, a * from.y + b * by.y + c * to.y });
        }
    }
    void quarter(Spot centre, f32 rx, f32 ry, i32 turn) {
        constexpr f32 K = 0.41421356f, D = 0.70710678f;
        constexpr f32 STEP[8][4] = { { 1, K, D, D }, { K, 1, 0, 1 }, { -K, 1, -D, D }, { -1, K, -1, 0 }, { -1, -K, -D, -D }, { -K, -1, 0, -1 }, { K, -1, D, -D }, { 1, -K, 1, 0 } };
        for (i32 i = 2 * turn; i < 2 * turn + 2; ++i) curve({ centre.x + STEP[i][0] * rx, centre.y + STEP[i][1] * ry }, { centre.x + STEP[i][2] * rx, centre.y + STEP[i][3] * ry });
    }
    void round_box(f32 l, f32 t, f32 r, f32 b, f32 rx, f32 ry) {
        start({ r, b - ry });
        quarter({ r - rx, b - ry }, rx, ry, 0);
        line({ l + rx, b });
        quarter({ l + rx, b - ry }, rx, ry, 1);
        line({ l, t + ry });
        quarter({ l + rx, t + ry }, rx, ry, 2);
        line({ r - rx, t });
        quarter({ r - rx, t + ry }, rx, ry, 3);
        close();
    }
    void stroke(Spot a, Spot b, f32 wide) {
        const f32 dx = b.x - a.x, dy = b.y - a.y, length = root(dx * dx + dy * dy);
        if (!(length > 0)) return;
        const f32 nx = -dy / length * wide / 2, ny = dx / length * wide / 2;
        start({ a.x + nx, a.y + ny });
        line({ b.x + nx, b.y + ny });
        line({ b.x - nx, b.y - ny });
        line({ a.x - nx, a.y - ny });
        close();
    }
};

namespace cover {

inline void spread(f32* row, i32 column, f32 from, f32 to, f32 tall) {
    const f32 inside = (from + to) / 2 - static_cast<f32>(column);
    row[column] += tall * (1 - inside);
    row[column + 1] += tall * inside;
}

inline void edge(f32* turns, i32 w, i32 h, Spot p, Spot q) {
    if (p.y == q.y) return;
    f32 way = 1;
    if (p.y > q.y) {
        const Spot s = p;
        p = q;
        q = s;
        way = -1;
    }
    const f32 lean = (q.x - p.x) / (q.y - p.y), widest = static_cast<f32>(w);
    const auto hold = [widest](f32 v) { return v < 0 ? 0 : v > widest ? widest : v; };
    for (i32 line = most(floor_of(p.y), 0); line < least(ceil_of(q.y), h); ++line) {
        const f32 at = static_cast<f32>(line);
        const f32 top = p.y > at ? p.y : at, bottom = q.y < at + 1 ? q.y : at + 1;
        const f32 a = hold(p.x + (top - p.y) * lean), b = hold(p.x + (bottom - p.y) * lean);
        const f32 left = a < b ? a : b, right = a < b ? b : a, tall = (bottom - top) * way;
        f32* row = turns + static_cast<i64>(line) * (w + 2);
        const i32 first = static_cast<i32>(left), last = static_cast<i32>(right);
        if (first == last) {
            spread(row, first, left, right, tall);
            continue;
        }
        const f32 per = tall / (right - left);
        for (i32 c = first; c <= last; ++c) {
            const f32 from = left > static_cast<f32>(c) ? left : static_cast<f32>(c), to = right < static_cast<f32>(c + 1) ? right : static_cast<f32>(c + 1);
            spread(row, c, from, to, per * (to - from));
        }
    }
}

}

constexpr i32 MASK_SIDE = 4096;

inline bool make_mask(Outline& path, Mask* out) {
    *out = {};
    path.close();
    if (path.broken || path.points.count == 0) return !path.broken;
    f32 l = 1e9f, t = 1e9f, r = -1e9f, b = -1e9f;
    for (const Spot& p : path.points) {
        if (!(p.x > -1e7f && p.x < 1e7f && p.y > -1e7f && p.y < 1e7f)) return true;
        l = p.x < l ? p.x : l;
        r = p.x > r ? p.x : r;
        t = p.y < t ? p.y : t;
        b = p.y > b ? p.y : b;
    }
    const i32 x = floor_of(l), y = floor_of(t), w = ceil_of(r) - x, h = ceil_of(b) - y;
    if (w <= 0 || h <= 0 || w > MASK_SIDE || h > MASK_SIDE) return true;
    const u64 cells = static_cast<u64>(w + 2) * static_cast<u64>(h);
    f32* turns = static_cast<f32*>(take(cells * sizeof(f32)));
    u8* made = static_cast<u8*>(take(static_cast<u64>(w) * static_cast<u64>(h)));
    if (!turns || !made) {
        give(turns);
        give(made);
        return false;
    }
    __builtin_memset(turns, 0, static_cast<usize>(cells) * sizeof(f32));
    u32 from = 0;
    for (const u32 end : path.ends) {
        for (u32 i = from; i < end; ++i) {
            const Spot p = path.points[i], q = path.points[i + 1 < end ? i + 1 : from];
            cover::edge(turns, w, h, { p.x - static_cast<f32>(x), p.y - static_cast<f32>(y) }, { q.x - static_cast<f32>(x), q.y - static_cast<f32>(y) });
        }
        from = end;
    }
    for (i32 row = 0; row < h; ++row) {
        f32 sum = 0;
        for (i32 c = 0; c < w; ++c) {
            sum += turns[static_cast<i64>(row) * (w + 2) + c];
            const f32 full = size_of(sum);
            made[static_cast<i64>(row) * w + c] = static_cast<u8>((full < 1 ? full : 1) * 255 + 0.5f);
        }
    }
    give(turns);
    *out = { x, y, w, h, made };
    return true;
}

enum class Face : u8 { Plain, Strong, Mono, MonoStrong };

struct Sheet {
    const u8* bytes;
    u32 length;
    f32 units, up, down, x_height, capital;
    u32 runs, places, wide, kerns, shapes;
    u32 run_count, glyphs, kern_count;

    u32 half(u32 at) const { return at + 2 <= length ? static_cast<u32>(bytes[at] | bytes[at + 1] << 8) : 0; }
    u32 word(u32 at) const { return half(at) | half(at + 2) << 16; }

    bool open(const u8* b, u32 n) {
        constexpr u32 HEAD = 20;
        *this = {};
        bytes = b;
        length = n;
        if (n < HEAD) return false;
        const auto part = [this](u32 at) { return static_cast<f32>(static_cast<i16>(half(at))); };
        units = static_cast<f32>(half(0));
        up = part(2);
        down = -part(4);
        x_height = part(8);
        capital = part(10);
        run_count = half(12);
        glyphs = half(14);
        kern_count = word(16);
        const u64 need = HEAD + run_count * 8ull + (glyphs + 1) * 4ull + glyphs * 2ull + kern_count * 6ull;
        if (need > n) return false;
        runs = HEAD;
        places = runs + run_count * 8;
        wide = places + (glyphs + 1) * 4;
        kerns = wide + glyphs * 2;
        shapes = kerns + kern_count * 6;
        return units >= 16 && glyphs > 0 && glyphs < 0x8000;
    }

    i32 glyph(u32 letter) const {
        u32 from = 0, to = run_count;
        while (from < to) {
            const u32 middle = (from + to) / 2, first = word(runs + middle * 8), count = half(runs + middle * 8 + 4);
            if (letter < first) to = middle;
            else if (letter - first < count) return static_cast<i32>((half(runs + middle * 8 + 6) + letter - first) & 0x7FFF);
            else from = middle + 1;
        }
        return -1;
    }

    u32 number(u32& at) const {
        u32 n = 0;
        for (u32 shift = 0; shift < 28; shift += 7) {
            if (at >= length) return 0;
            const u8 b = bytes[at++];
            n |= (b & 127u) << shift;
            if (!(b & 128)) break;
        }
        return n;
    }

    void outline(u32 glyph, f32 size, f32 slant, Outline& path) const {
        constexpr u32 CONTOURS = 256, POINTS = 4096;
        if (glyph >= glyphs) return;
        u32 at = shapes + word(places + glyph * 4);
        const auto away = [](u32 n) { return static_cast<i32>(n >> 1) ^ -static_cast<i32>(n & 1); };
        const f32 by = size / units;
        i32 x = 0, y = 0;
        const u32 contours = number(at);
        if (contours > CONTOURS) return;
        struct Mark {
            Spot spot;
            bool on;
        };
        Brief<List<Mark>> marks;
        for (u32 c = 0; c < contours; ++c) {
            marks.count = 0;
            const u32 n = number(at);
            if (n > POINTS) return;
            for (u32 i = 0; i < n; ++i) {
                const u32 first = number(at);
                x += away(first >> 1);
                y += away(number(at));
                const f32 high = static_cast<f32>(y) * by;
                if (!marks.push({ { static_cast<f32>(x) * by + high * slant, -high }, (first & 1) != 0 })) return;
            }
            if (n < 2) continue;
            const auto middle = [](Spot a, Spot b) { return Spot{ (a.x + b.x) / 2, (a.y + b.y) / 2 }; };
            u32 first = 0;
            while (first < n && !marks[first].on) ++first;
            const bool any = first < n;
            const Spot start = any ? marks[first].spot : middle(marks[n - 1].spot, marks[0].spot);
            const u32 from = any ? first + 1 : 0;
            path.start(start);
            bool bent = false;
            Spot by_{};
            for (u32 i = 0; i < n - (any ? 1 : 0); ++i) {
                const Mark& p = marks[(from + i) % n];
                if (p.on && !bent) path.line(p.spot);
                else if (p.on) path.curve(by_, p.spot);
                else if (bent) path.curve(by_, middle(by_, p.spot));
                bent = !p.on;
                if (bent) by_ = p.spot;
            }
            if (bent) path.curve(by_, start);
            path.close();
        }
    }
};

struct Letters {
    Sheet sets[4];
    bool open;

    bool read(const u8* b, u64 length) {
        constexpr u32 MAGIC = 0x52544C41;
        const Sheet all{ b, static_cast<u32>(length), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        if (length < 40 || length > 0x10000000 || all.word(0) != MAGIC || all.half(4) != 1 || all.half(6) != 4) return false;
        for (u32 i = 0; i < 4; ++i) {
            const u64 from = all.word(8 + i * 8), size = all.word(12 + i * 8);
            if (from + size > length || !sets[i].open(b + from, static_cast<u32>(size))) return false;
        }
        return open = true;
    }
};
inline constinit Letters g_letters{};

constexpr u32 BORROWED = 0x8000;

struct Style {
    Face face;
    u8 slanted;
    u16 pixels;
    bool operator==(const Style& o) const { return face == o.face && slanted == o.slanted && pixels == o.pixels; }
};

inline u32 glyph_of(Face face, u32 letter) {
    constexpr Face SISTER[4] = { Face::Mono, Face::MonoStrong, Face::Plain, Face::Strong };
    for (const u32 c : { letter, 0xFFFDu }) {
        i32 g = g_letters.sets[static_cast<u32>(face)].glyph(c);
        if (g >= 0) return static_cast<u32>(g);
        g = g_letters.sets[static_cast<u32>(SISTER[static_cast<u32>(face)])].glyph(c);
        if (g >= 0) return static_cast<u32>(g) | BORROWED;
    }
    return 0;
}

inline bool knows(Face face, u32 letter) { return glyph_of(face, letter) != glyph_of(face, 0xFFFD); }

inline const Sheet& sheet_of(Face face, u32 glyph) {
    const u32 i = static_cast<u32>(face);
    return g_letters.sets[glyph & BORROWED ? i ^ 2 : i];
}

inline i32 advance_of(const Style& s, u32 glyph) {
    const bool even = s.face >= Face::Mono;
    const Sheet& sheet = even ? g_letters.sets[static_cast<u32>(s.face)] : sheet_of(s.face, glyph);
    const u32 g = even ? 1 : glyph & ~BORROWED;
    if (sheet.glyphs == 0) return s.pixels / 2;
    return most(round_of(static_cast<f32>(sheet.half(sheet.wide + g * 2)) * s.pixels / sheet.units), 1);
}

struct Print {
    Style style;
    u32 glyph;
    Mask mask;
    Print* next;
};

struct Prints {
    static constexpr u32 WAYS = 1024;
    static constexpr u64 MOST_BYTES = 6u << 20;
    Print* way[WAYS];
    u64 bytes;

    void clear() {
        for (Print*& first : way) {
            while (first) {
                Print* p = first;
                first = p->next;
                give(p->mask.cover);
                give(p);
            }
        }
        bytes = 0;
    }

    const Mask* find(const Style& s, u32 glyph) {
        const u32 h = (glyph * 31 + s.pixels * 977 + static_cast<u32>(s.face) * 131 + s.slanted) % WAYS;
        for (Print* p = way[h]; p; p = p->next)
            if (p->glyph == glyph && p->style == s) return &p->mask;
        if (bytes > MOST_BYTES) clear();
        Print* p = static_cast<Print*>(take(sizeof(Print)));
        if (!p) return nullptr;
        Brief<Outline> path;
        sheet_of(s.face, glyph).outline(glyph & ~BORROWED, s.pixels, s.slanted ? 0.2f : 0, path);
        Mask m{};
        if (!make_mask(path, &m)) {
            give(p);
            return nullptr;
        }
        for (i64 i = 0; i < static_cast<i64>(m.w) * m.h; ++i) {
            const u32 v = m.cover[i];
            m.cover[i] = static_cast<u8>(v + v * (255 - v) / 900);
        }
        *p = { s, glyph, m, way[h] };
        way[h] = p;
        bytes += static_cast<u64>(m.w) * static_cast<u64>(m.h) + sizeof(Print);
        return &p->mask;
    }
};
inline constinit Prints g_prints{};
