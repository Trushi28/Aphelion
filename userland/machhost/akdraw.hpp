#pragma once
#include "nsplain.hpp"

/// Drawing in the way of Quartz: paths, clips, inks and pictures over premultiplied pixels.
#pragma GCC push_options
#pragma GCC optimize("O2")
namespace mach::draw {

using f32 = float;
using f64 = double;

inline void* take(u64 bytes) { return malloc(bytes); }
inline void give(void* p) { free(p); }
inline i32 least(i32 a, i32 b) { return a < b ? a : b; }
inline i32 most(i32 a, i32 b) { return a > b ? a : b; }
inline i32 within(i32 v, i32 low, i32 high) { return most(least(v, high), low); }

template <typename T>
struct List {
    T* at = nullptr;
    u32 count = 0;
    u32 room = 0;

    bool reserve(u32 n) {
        if (n <= room) return true;
        u32 more = room ? room * 2 : 8;
        while (more < n) more *= 2;
        T* fresh = static_cast<T*>(realloc(static_cast<void*>(at), static_cast<u64>(more) * sizeof(T)));
        if (!fresh) return false;
        at = fresh;
        room = more;
        return true;
    }
    bool push(const T& v) {
        const T copy = v;
        if (!reserve(count + 1)) return false;
        at[count++] = copy;
        return true;
    }
    bool copy(const List& from) {
        if (!reserve(from.count)) return false;
        if (from.count) memcpy(static_cast<void*>(at), from.at, from.count * sizeof(T));
        count = from.count;
        return true;
    }
    void drop() {
        free(at);
        *this = List{};
    }
    T& operator[](u32 i) { return at[i]; }
    const T& operator[](u32 i) const { return at[i]; }
    T* begin() { return at; }
    T* end() { return at + count; }
    const T* begin() const { return at; }
    const T* end() const { return at + count; }
    T& last() { return at[count - 1]; }
    const T& last() const { return at[count - 1]; }
};
template <typename T>
struct Brief : T {
    Brief() = default;
    Brief(const Brief&) = delete;
    Brief& operator=(const Brief&) = delete;
    ~Brief() { this->drop(); }
};

#include "../include/outline.hpp"

using oc::Point;
using Box = oc::Rect;

struct Matrix {
    f64 a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;

    Point on(Point p) const { return { a * p.x + c * p.y + x, b * p.x + d * p.y + y }; }
    Point turned(Point p) const { return { a * p.x + c * p.y, b * p.x + d * p.y }; }
    /// First this one, then the other.
    Matrix then(const Matrix& o) const { return { a * o.a + b * o.c, a * o.b + b * o.d, c * o.a + d * o.c, c * o.b + d * o.d, x * o.a + y * o.c + o.x, x * o.b + y * o.d + o.y }; }
    f64 room() const { return a * d - b * c; }
    Matrix back() const {
        const f64 r = room();
        if (r == 0) return *this;
        return { d / r, -b / r, -c / r, a / r, (c * y - d * x) / r, (b * x - a * y) / r };
    }
    f64 scale() const { return sqrt(fabs(room())); }
    bool straight() const { return b == 0 && c == 0; }
    Box on(const Box& r) const {
        const Point p[4] = { on(Point{ r.x, r.y }), on(Point{ r.x + r.w, r.y }), on(Point{ r.x, r.y + r.h }), on(Point{ r.x + r.w, r.y + r.h }) };
        f64 l = p[0].x, t = p[0].y, e = l, o = t;
        for (const Point& q : p) {
            l = mach::least(l, q.x);
            e = mach::most(e, q.x);
            t = mach::least(t, q.y);
            o = mach::most(o, q.y);
        }
        return { l, t, e - l, o - t };
    }
};

struct Area {
    i32 l = 0, t = 0, r = 0, b = 0;

    i32 w() const { return r - l; }
    i32 h() const { return b - t; }
    bool empty() const { return l >= r || t >= b; }
    Area common(const Area& o) const {
        const Area v{ most(l, o.l), most(t, o.t), least(r, o.r), least(b, o.b) };
        return v.empty() ? Area{} : v;
    }
    Area around(const Area& o) const { return empty() ? o : o.empty() ? *this : Area{ least(l, o.l), least(t, o.t), most(r, o.r), most(b, o.b) }; }
};
inline Area area_of(const Box& b) {
    const auto hold = [](f64 v) { return static_cast<i32>(v < -1e8 ? -1e8 : v > 1e8 ? 1e8 : v); };
    return { hold(floor(b.x)), hold(floor(b.y)), hold(ceil(b.x + b.w)), hold(ceil(b.y + b.h)) };
}

struct Colour {
    f32 r = 0, g = 0, b = 0, a = 1;

    u32 ink(f64 alpha = 1) const {
        const f32 k = static_cast<f32>(a * alpha);
        const auto part = [](f32 v) { return static_cast<u32>((v < 0 ? 0 : v > 1 ? 1 : v) * 255 + 0.5f); };
        return part(k) << 24 | part(r * k) << 16 | part(g * k) << 8 | part(b * k);
    }
    bool operator==(const Colour& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};
constexpr Colour colour(u32 rgb, f32 a = 1) { return { static_cast<f32>(rgb >> 16 & 255) / 255, static_cast<f32>(rgb >> 8 & 255) / 255, static_cast<f32>(rgb & 255) / 255, a }; }

constexpr u32 dimmed(u32 v, u32 by) {
    const u32 low = (v & 0xFF00FF) * by + 0x800080, high = (v >> 8 & 0xFF00FF) * by + 0x800080;
    return ((low + (low >> 8 & 0xFF00FF)) >> 8 & 0xFF00FF) | ((high + (high >> 8 & 0xFF00FF)) & 0xFF00FF00);
}

/// A way through points: kinds are start, line, one-handed curve, two-handed curve and close.
enum class Go : u8 { Start, Line, Bend, Curve, Close };
struct Step {
    Go go;
    Point p[3];
};
struct Path {
    List<Step> steps;

    void drop() { steps.drop(); }
    void clear() { steps.count = 0; }
    void start(Point p) { steps.push({ Go::Start, { p, {}, {} } }); }
    void line(Point p) { steps.push({ steps.count ? Go::Line : Go::Start, { p, {}, {} } }); }
    void bend(Point c, Point p) { steps.push({ Go::Bend, { c, p, {} } }); }
    void curve(Point c, Point d, Point p) { steps.push({ Go::Curve, { c, d, p } }); }
    void close() {
        if (steps.count && steps.last().go != Go::Close) steps.push({ Go::Close, {} });
    }
    void box(const Box& r) {
        start({ r.x, r.y });
        line({ r.x + r.w, r.y });
        line({ r.x + r.w, r.y + r.h });
        line({ r.x, r.y + r.h });
        close();
    }
    static Point end_of(const Step& s) { return s.p[s.go == Go::Curve ? 2 : s.go == Go::Bend ? 1 : 0]; }
    bool here(Point* out) const {
        if (!steps.count) return false;
        u32 i = steps.count - 1;
        if (steps[i].go == Go::Close)
            while (i && steps[i].go != Go::Start) --i;
        *out = end_of(steps[i]);
        return true;
    }
    /// Part of an ellipse from one turn to another, as curves.
    void arc(Point centre, f64 rx, f64 ry, f64 from, f64 to, bool joined) {
        const i32 n = most(static_cast<i32>(ceil(fabs(to - from) / 1.5707963267948966 - 1e-9)), 1);
        const f64 step = (to - from) / n, k = 4.0 / 3 * tan(step / 4);
        const auto at = [&](f64 t) { return Point{ centre.x + rx * cos(t), centre.y + ry * sin(t) }; };
        if (joined && steps.count) line(at(from));
        else start(at(from));
        for (i32 i = 0; i < n; ++i) {
            const f64 a = from + step * i, b = a + step;
            const Point p = at(a), q = at(b);
            curve({ p.x - k * rx * sin(a), p.y + k * ry * cos(a) }, { q.x + k * rx * sin(b), q.y - k * ry * cos(b) }, q);
        }
    }
    void oval(const Box& r) {
        arc({ r.x + r.w / 2, r.y + r.h / 2 }, r.w / 2, r.h / 2, 0, 6.283185307179586, false);
        close();
    }
    void round_box(const Box& r, f64 rx, f64 ry) {
        rx = mach::least(rx, r.w / 2);
        ry = mach::least(ry, r.h / 2);
        if (rx <= 0 || ry <= 0) return box(r);
        constexpr f64 Q = 1.5707963267948966;
        arc({ r.x + r.w - rx, r.y + ry }, rx, ry, -Q, 0, false);
        arc({ r.x + r.w - rx, r.y + r.h - ry }, rx, ry, 0, Q, true);
        arc({ r.x + rx, r.y + r.h - ry }, rx, ry, Q, 2 * Q, true);
        arc({ r.x + rx, r.y + ry }, rx, ry, 2 * Q, 3 * Q, true);
        close();
    }
    void add(const Path& o, const Matrix& m) {
        for (const Step& s : o.steps) steps.push({ s.go, { m.on(s.p[0]), m.on(s.p[1]), m.on(s.p[2]) } });
    }
    bool bounds(Box* out, bool handles) const {
        bool any = false;
        f64 l = 0, t = 0, r = 0, b = 0;
        const auto see = [&](Point p) {
            if (!any) {
                l = r = p.x;
                t = b = p.y;
            }
            any = true;
            l = mach::least(l, p.x);
            r = mach::most(r, p.x);
            t = mach::least(t, p.y);
            b = mach::most(b, p.y);
        };
        Point from{};
        for (const Step& s : steps) {
            if (s.go == Go::Close) continue;
            const u32 n = s.go == Go::Curve ? 3 : s.go == Go::Bend ? 2 : 1;
            for (u32 i = handles ? 0 : n - 1; i < n; ++i) see(s.p[i]);
            for (i32 i = 1; !handles && n > 1 && i < 32; ++i) {
                const f64 u = i / 32.0, v = 1 - u;
                see(n == 2 ? Point{ v * v * from.x + 2 * u * v * s.p[0].x + u * u * s.p[1].x, v * v * from.y + 2 * u * v * s.p[0].y + u * u * s.p[1].y }
                           : Point{ v * v * v * from.x + 3 * v * v * u * s.p[0].x + 3 * v * u * u * s.p[1].x + u * u * u * s.p[2].x, v * v * v * from.y + 3 * v * v * u * s.p[0].y + 3 * v * u * u * s.p[1].y + u * u * u * s.p[2].y });
            }
            from = end_of(s);
        }
        *out = any ? Box{ l, t, r - l, b - t } : Box{ 0, 0, 0, 0 };
        return any;
    }
};

/// The same way as straight pieces.
struct Trail {
    struct Part {
        u32 end;
        bool closed;
    };
    List<Spot> points;
    List<Part> parts;

    void drop() {
        points.drop();
        parts.drop();
    }
    void end(bool closed) {
        const u32 from = parts.count ? parts.last().end : 0;
        if (points.count > from) parts.push({ points.count, closed });
    }
    void to(Point p) { points.push({ static_cast<f32>(p.x), static_cast<f32>(p.y) }); }
    void follow(const Path& path, const Matrix& m) {
        Point from{}, first{};
        for (const Step& s : path.steps) {
            const Point p = m.on(s.p[0]), q = m.on(s.p[1]), r = m.on(s.p[2]);
            switch (s.go) {
                case Go::Start:
                    end(false);
                    to(p);
                    first = from = p;
                    break;
                case Go::Line:
                    if (points.count == (parts.count ? parts.last().end : 0)) to(from);
                    to(p);
                    from = p;
                    break;
                case Go::Bend:
                case Go::Curve: {
                    if (points.count == (parts.count ? parts.last().end : 0)) to(from);
                    const bool two = s.go == Go::Curve;
                    const Point c1 = two ? p : Point{ from.x + 2 * (p.x - from.x) / 3, from.y + 2 * (p.y - from.y) / 3 }, last = two ? r : q;
                    const Point c2 = two ? q : Point{ last.x + 2 * (p.x - last.x) / 3, last.y + 2 * (p.y - last.y) / 3 };
                    const f64 bent = mach::most(hypot(from.x - 2 * c1.x + c2.x, from.y - 2 * c1.y + c2.y), hypot(c1.x - 2 * c2.x + last.x, c1.y - 2 * c2.y + last.y));
                    const i32 n = bent < 1e7 ? within(static_cast<i32>(ceil(sqrt(bent * 6))), 1, 200) : 200;
                    for (i32 i = 1; i <= n; ++i) {
                        const f64 u = static_cast<f64>(i) / n, v = 1 - u, a = v * v * v, b = 3 * v * v * u, c = 3 * v * u * u, d = u * u * u;
                        to({ a * from.x + b * c1.x + c * c2.x + d * last.x, a * from.y + b * c1.y + c * c2.y + d * last.y });
                    }
                    from = last;
                    break;
                }
                case Go::Close:
                    end(true);
                    from = first;
                    break;
            }
        }
        end(false);
    }
};

enum class Join : u8 { Miter, Round, Bevel };
enum class Cap : u8 { Butt, Round, Square };
constexpr u32 MOST_DASHES = 16;
struct Pen {
    f64 width = 1, miter = 10;
    Join join = Join::Miter;
    Cap cap = Cap::Butt;
    f64 dash[MOST_DASHES] = {};
    u32 dashes = 0;
    f64 phase = 0;
};

/// What a pen leaves behind: every piece is a small shape that turns the same way, so that overlaps count once.
struct Stroker {
    Trail& out;
    f32 half;
    const Pen& pen;

    void shape(const Spot* p, u32 n) {
        f32 turn = 0;
        for (u32 i = 0; i < n; ++i) turn += p[i].x * p[(i + 1) % n].y - p[(i + 1) % n].x * p[i].y;
        if (turn == 0) return;
        for (u32 i = 0; i < n; ++i) out.points.push(p[turn > 0 ? i : n - 1 - i]);
        out.end(true);
    }
    void dot(Spot c) {
        const i32 n = within(static_cast<i32>(root(half) * 9), 8, 64);
        Spot p[64];
        for (i32 i = 0; i < n; ++i) p[i] = { c.x + half * static_cast<f32>(cos(6.283185307179586 * i / n)), c.y + half * static_cast<f32>(sin(6.283185307179586 * i / n)) };
        shape(p, static_cast<u32>(n));
    }
    static bool way(Spot a, Spot b, Spot* d) {
        const f32 x = b.x - a.x, y = b.y - a.y, n = root(x * x + y * y);
        if (!(n > 1e-4f)) return false;
        *d = { x / n, y / n };
        return true;
    }
    void corner(Spot at, Spot in, Spot next) {
        const f32 cross = in.x * next.y - in.y * next.x, along = in.x * next.x + in.y * next.y;
        if (cross > -1e-4f && cross < 1e-4f && along > 0) return;
        if (pen.join == Join::Round) return dot(at);
        const f32 s = cross > 0 ? -half : half;
        const Spot a{ at.x - in.y * s, at.y + in.x * s }, b{ at.x - next.y * s, at.y + next.x * s };
        const f32 share = (1 + along) / 2;
        if (pen.join == Join::Miter && share > 1e-6f && 1 / share <= static_cast<f32>(pen.miter * pen.miter)) {
            const Spot tip{ at.x + (a.x + b.x - 2 * at.x) / (2 * share), at.y + (a.y + b.y - 2 * at.y) / (2 * share) };
            const Spot four[4] = { at, a, tip, b };
            return shape(four, 4);
        }
        const Spot three[3] = { at, a, b };
        shape(three, 3);
    }
    void piece(Spot a, Spot b, Spot d) {
        const Spot n{ -d.y * half, d.x * half };
        const Spot four[4] = { { a.x + n.x, a.y + n.y }, { b.x + n.x, b.y + n.y }, { b.x - n.x, b.y - n.y }, { a.x - n.x, a.y - n.y } };
        shape(four, 4);
    }
    void end(Spot at, Spot d) {
        if (pen.cap == Cap::Round) dot(at);
        if (pen.cap == Cap::Square) piece(at, { at.x + d.x * half, at.y + d.y * half }, d);
    }
    void run(const Spot* p, u32 n, bool closed) {
        Brief<List<Spot>> kept;
        for (u32 i = 0; i < n; ++i) {
            Spot d;
            if (!kept.count || way(kept.last(), p[i], &d)) kept.push(p[i]);
        }
        Spot d;
        while (closed && kept.count > 1 && !way(kept.last(), kept[0], &d)) --kept.count;
        if (!kept.count) return;
        if (kept.count == 1) {
            if (pen.cap == Cap::Round) dot(kept[0]);
            if (pen.cap == Cap::Square) piece({ kept[0].x - half, kept[0].y }, { kept[0].x + half, kept[0].y }, { 1, 0 });
            return;
        }
        const u32 many = closed ? kept.count : kept.count - 1;
        Spot first{}, last{};
        for (u32 i = 0; i < many; ++i) {
            const Spot a = kept[i], b = kept[(i + 1) % kept.count];
            Spot now{};
            (void)way(a, b, &now);
            piece(a, b, now);
            if (i) corner(a, last, now);
            else first = now;
            last = now;
        }
        if (closed) return corner(kept[0], last, first);
        end(kept[0], { -first.x, -first.y });
        end(kept.last(), last);
    }
    void dashed(const Spot* p, u32 n, bool closed, f64 scale) {
        f64 total = 0;
        for (u32 i = 0; i < pen.dashes; ++i) total += pen.dash[i];
        if (!(total * scale > 0.05)) return run(p, n, closed);
        u32 at = 0;
        f64 left = fmod(pen.phase, total * (pen.dashes & 1 ? 2 : 1));
        if (left < 0) left += total * (pen.dashes & 1 ? 2 : 1);
        while (left >= pen.dash[at % pen.dashes]) left -= pen.dash[at++ % pen.dashes];
        f64 rest = (pen.dash[at % pen.dashes] - left) * scale;
        Brief<List<Spot>> now;
        if (!(at & 1)) now.push(p[0]);
        for (u32 i = 0; i + 1 < n + closed; ++i) {
            Spot a = p[i];
            const Spot b = p[(i + 1) % n];
            Spot d;
            if (!way(a, b, &d)) continue;
            f64 length = hypot(static_cast<f64>(b.x - a.x), static_cast<f64>(b.y - a.y));
            while (length > rest) {
                a = { a.x + d.x * static_cast<f32>(rest), a.y + d.y * static_cast<f32>(rest) };
                length -= rest;
                now.push(a);
                if (!(at & 1)) run(now.at, now.count, false);
                now.count = 0;
                ++at;
                rest = pen.dash[at % pen.dashes] * scale;
                if (!(at & 1)) now.push(a);
                if (out.points.count > 2000000) return;
            }
            rest -= length;
            if (!(at & 1)) now.push(b);
        }
        if (!(at & 1) && now.count > 1) run(now.at, now.count, false);
    }
};
inline void stroke(const Trail& from, const Pen& pen, f64 scale, Trail& out) {
    const f64 wide = pen.width * scale;
    Stroker s{ out, static_cast<f32>(mach::most(wide, 1.0) / 2), pen };
    u32 at = 0;
    for (const Trail::Part& p : from.parts) {
        if (pen.dashes) s.dashed(&from.points[at], p.end - at, p.closed, scale);
        else s.run(&from.points[at], p.end - at, p.closed);
        at = p.end;
    }
}

/// How much of every pixel inside `room` a trail covers.
inline bool cover_of(const Trail& path, Area room, bool even_odd, Mask* out) {
    *out = {};
    f64 l = 1e9, t = 1e9, r = -1e9, b = -1e9;
    for (const Spot& p : path.points) {
        if (!(p.x > -1e7f && p.x < 1e7f && p.y > -1e7f && p.y < 1e7f)) return false;
        l = mach::least(l, static_cast<f64>(p.x));
        r = mach::most(r, static_cast<f64>(p.x));
        t = mach::least(t, static_cast<f64>(p.y));
        b = mach::most(b, static_cast<f64>(p.y));
    }
    if (!path.points.count) return false;
    room = room.common(area_of({ l, t, r - l, b - t }));
    if (room.empty()) return false;
    const i32 w = room.w(), h = room.h();
    f32* turns = static_cast<f32*>(calloc(static_cast<u64>(w + 2) * static_cast<u64>(h), sizeof(f32)));
    u8* made = static_cast<u8*>(malloc(static_cast<u64>(w) * static_cast<u64>(h)));
    if (!turns || !made) {
        free(turns);
        free(made);
        return false;
    }
    u32 from = 0;
    const f32 x = static_cast<f32>(room.l), y = static_cast<f32>(room.t);
    for (const Trail::Part& part : path.parts) {
        for (u32 i = from; i < part.end; ++i) {
            const Spot p = path.points[i], q = path.points[i + 1 < part.end ? i + 1 : from];
            cover::edge(turns, w, h, { p.x - x, p.y - y }, { q.x - x, q.y - y });
        }
        from = part.end;
    }
    for (i32 row = 0; row < h; ++row) {
        f32 sum = 0;
        for (i32 c = 0; c < w; ++c) {
            sum += turns[static_cast<i64>(row) * (w + 2) + c];
            f32 full = size_of(sum);
            if (even_odd) {
                full -= 2 * static_cast<f32>(static_cast<i32>(full / 2));
                if (full > 1) full = 2 - full;
            }
            made[static_cast<i64>(row) * w + c] = static_cast<u8>((full < 1 ? full : 1) * 255 + 0.5f);
        }
    }
    free(turns);
    *out = { room.l, room.t, w, h, made };
    return true;
}

struct Board {
    u32* at = nullptr;
    i32 w = 0, h = 0;
    i64 pitch = 0;
    bool red_first = false;

    u32* row(i32 y) const { return at + y * pitch; }
};
constexpr u32 turned_round(u32 v) { return (v & 0xFF00FF00) | (v & 0xFF) << 16 | (v >> 16 & 0xFF); }

/// Where drawing may go: a box, and inside it how much of every pixel.
struct Cut {
    u32 holds;
    Mask mask;
};
struct Clip {
    Area box;
    Cut* cut = nullptr;

    void hold() const {
        if (cut) ++cut->holds;
    }
    void drop() {
        if (cut && --cut->holds == 0) {
            free(cut->mask.cover);
            free(cut);
        }
        cut = nullptr;
    }
    u32 at(i32 x, i32 y) const { return cut ? cut->mask.cover[static_cast<i64>(y - cut->mask.y) * cut->mask.w + x - cut->mask.x] : 255; }
    /// Takes the mask over.
    void meet(Mask m) {
        const Area both = box.common({ m.x, m.y, m.x + m.w, m.y + m.h });
        Cut* c = both.empty() ? nullptr : static_cast<Cut*>(malloc(sizeof(Cut)));
        if (!c) {
            free(m.cover);
            drop();
            box = {};
            return;
        }
        for (i32 y = both.t; cut && y < both.b; ++y)
            for (i32 x = both.l; x < both.r; ++x) {
                u8& v = m.cover[static_cast<i64>(y - m.y) * m.w + x - m.x];
                v = static_cast<u8>(v * at(x, y) / 255);
            }
        drop();
        *c = { 1, m };
        cut = c;
        box = both;
    }
};

/// How new colour meets what is there. Both are premultiplied.
enum class Blend : u8 { Normal, Multiply, Screen, Overlay, Darken, Lighten, Dodge, Burn, SoftLight, HardLight, Difference, Exclusion, Hue, Saturation, Color, Luminosity, Clear, Copy, SourceIn, SourceOut, SourceAtop, UnderDest, DestIn, DestOut, DestAtop, Xor, PlusDarker, PlusLighter };

inline u32 blended(Blend how, u32 s, u32 d) {
    const u32 sa = s >> 24, da = d >> 24;
    const auto mixed = [&](u32 fs, u32 fd) {
        const u32 a = dimmed(s, fs), b = dimmed(d, fd);
        u32 out = 0;
        for (u32 k = 0; k < 32; k += 8) out |= mach::least((a >> k & 255) + (b >> k & 255), 255u) << k;
        return out;
    };
    switch (how) {
        case Blend::Clear: return 0;
        case Blend::Copy: return s;
        case Blend::SourceIn: return mixed(da, 0);
        case Blend::SourceOut: return mixed(255 - da, 0);
        case Blend::SourceAtop: return mixed(da, 255 - sa);
        case Blend::UnderDest: return mixed(255 - da, 255);
        case Blend::DestIn: return mixed(0, sa);
        case Blend::DestOut: return mixed(0, 255 - sa);
        case Blend::DestAtop: return mixed(255 - da, sa);
        case Blend::Xor: return mixed(255 - da, 255 - sa);
        case Blend::PlusLighter: return mixed(255, 255);
        case Blend::Multiply: case Blend::Screen: case Blend::Overlay: case Blend::Darken: case Blend::Lighten: case Blend::HardLight: case Blend::Difference: case Blend::Exclusion: case Blend::PlusDarker: {
            u32 out = (sa + da - (sa * da + 127) / 255) << 24;
            for (u32 k = 0; k < 24; k += 8) {
                const i32 a = static_cast<i32>(s >> k & 255), b = static_cast<i32>(d >> k & 255), x = static_cast<i32>(sa), y = static_cast<i32>(da);
                i32 v = 0;
                const auto hard = [](i32 p, i32 q, i32 pa, i32 qa) { return 2 * p <= pa ? 2 * p * q : pa * qa - 2 * (pa - p) * (qa - q); };
                if (how == Blend::Multiply || how == Blend::PlusDarker) v = a * b;
                else if (how == Blend::Screen) v = a * y + b * x - a * b;
                else if (how == Blend::Overlay) v = hard(b, a, y, x);
                else if (how == Blend::HardLight) v = hard(a, b, x, y);
                else if (how == Blend::Darken) v = least(a * y, b * x);
                else if (how == Blend::Lighten) v = most(a * y, b * x);
                else if (how == Blend::Difference) v = a * y > b * x ? a * y - b * x : b * x - a * y;
                else v = a * y + b * x - 2 * a * b;
                v += a * (255 - y) + b * (255 - x);
                out |= static_cast<u32>(within((v + 127) / 255, 0, 255)) << k;
            }
            return out;
        }
        default: return s + dimmed(d, 255 - sa);
    }
}

template <class Ink>
void lay(const Board& to, const Clip& clip, const Mask& m, Blend how, Ink ink) {
    const Area a = clip.box.common({ m.x, m.y, m.x + m.w, m.y + m.h }).common({ 0, 0, to.w, to.h });
    for (i32 y = a.t; y < a.b; ++y) {
        u32* row = to.row(y);
        const u8* cover = m.cover ? m.cover + static_cast<i64>(y - m.y) * m.w - m.x : nullptr;
        for (i32 x = a.l; x < a.r; ++x) {
            u32 c = cover ? cover[x] : 255;
            if (c && clip.cut) c = c * clip.at(x, y) / 255;
            if (!c) continue;
            const u32 v = to.red_first ? turned_round(ink(x, y)) : ink(x, y);
            if (how == Blend::Normal) {
                const u32 s = c == 255 ? v : dimmed(v, c);
                row[x] = s >> 24 == 255 ? s : s + dimmed(row[x], 255 - (s >> 24));
                continue;
            }
            const u32 all = blended(how, v, row[x]);
            if (c == 255) row[x] = all;
            else row[x] = dimmed(all, c) + dimmed(row[x], 255 - c);
        }
    }
}

struct Stop {
    f32 at;
    Colour colour;
};
inline Colour between(const List<Stop>& stops, f64 at) {
    if (!stops.count) return { 0, 0, 0, 0 };
    if (at <= static_cast<f64>(stops[0].at)) return stops[0].colour;
    for (u32 i = 1; i < stops.count; ++i) {
        if (at > static_cast<f64>(stops[i].at)) continue;
        const Stop &a = stops[i - 1], &b = stops[i];
        const f32 k = b.at > a.at ? (static_cast<f32>(at) - a.at) / (b.at - a.at) : 1;
        const auto mix = [k](f32 p, f32 q) { return p + (q - p) * k; };
        return { mix(a.colour.r, b.colour.r), mix(a.colour.g, b.colour.g), mix(a.colour.b, b.colour.b), mix(a.colour.a, b.colour.a) };
    }
    return stops.last().colour;
}

/// A picture under a matrix that leads from the board back into it. Smaller copies look at everything they cover.
struct Picture {
    const u32* at;
    i32 w, h;
    Matrix back;
    bool sharp;
    u32 alpha;

    u32 pixel(i32 x, i32 y) const { return at[static_cast<i64>(within(y, 0, h - 1)) * w + within(x, 0, w - 1)]; }
    u32 operator()(i32 x, i32 y) const {
        const Point p = back.on(Point{ x + 0.5, y + 0.5 });
        const f64 wide = mach::most(fabs(back.a) + fabs(back.c), 1.0), high = mach::most(fabs(back.b) + fabs(back.d), 1.0);
        u32 out;
        if (sharp || (fabs(p.x - floor(p.x) - 0.5) < 1e-3 && fabs(p.y - floor(p.y) - 0.5) < 1e-3 && wide <= 1.001 && high <= 1.001)) out = pixel(static_cast<i32>(floor(p.x)), static_cast<i32>(floor(p.y)));
        else {
            const f64 l = p.x - wide / 2, t = p.y - high / 2, r = p.x + wide / 2, b = p.y + high / 2;
            f64 sum[4] = {}, all = 0;
            for (i32 j = static_cast<i32>(floor(t)); j < static_cast<i32>(ceil(b)); ++j)
                for (i32 i = static_cast<i32>(floor(l)); i < static_cast<i32>(ceil(r)); ++i) {
                    const f64 share = (mach::least<f64>(r, i + 1) - mach::most<f64>(l, i)) * (mach::least<f64>(b, j + 1) - mach::most<f64>(t, j));
                    const u32 v = pixel(i, j);
                    for (u32 k = 0; k < 4; ++k) sum[k] += share * (v >> (8 * k) & 255);
                    all += share;
                }
            out = 0;
            for (u32 k = 0; k < 4; ++k) out |= static_cast<u32>(sum[k] / all + 0.5) << (8 * k);
        }
        return alpha == 255 ? out : dimmed(out, alpha);
    }
};

}
#pragma GCC pop_options
