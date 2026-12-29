#pragma once
#include "desktop.hpp"

#if __STDC_HOSTED__
#include <initializer_list>
#else
/// The compiler asks for this type by name. A system without the 32-bit C++ library has no header for it.
namespace std {
template <class E> class initializer_list {
    const E* m_at = nullptr;
    __SIZE_TYPE__ m_count = 0;
    constexpr initializer_list(const E* at, __SIZE_TYPE__ count) : m_at(at), m_count(count) {}

public:
    using value_type = E;
    constexpr initializer_list() noexcept = default;
    constexpr __SIZE_TYPE__ size() const noexcept { return m_count; }
    constexpr const E* begin() const noexcept { return m_at; }
    constexpr const E* end() const noexcept { return m_at + m_count; }
};
}
#endif

namespace pehost::gui {

using f32 = float;

inline void* take(u64 bytes) { return g_world.heap.alloc(bytes); }
inline void give(void* p) {
    if (p) g_world.heap.free(p);
}

constexpr u32 bits_in(u32 v) {
    u32 n = 0;
    for (; v; v &= v - 1) ++n;
    return n;
}
inline i32 least(i32 a, i32 b) { return a < b ? a : b; }
inline i32 most(i32 a, i32 b) { return a > b ? a : b; }
inline i32 within(i32 v, i32 low, i32 high) { return most(least(v, high), low); }
inline i32 whole(i64 v) { return static_cast<i32>(v < -0x7FFFFFFF ? -0x7FFFFFFF : v > 0x7FFFFFFF ? 0x7FFFFFFF : v); }
inline i32 scaled(i64 v, i64 by, i64 of) {
    if (of == 0) return -1;
    if (of < 0) {
        by = -by;
        of = -of;
    }
    const i64 product = v * by;
    return whole(product >= 0 ? (product + of / 2) / of : -((-product + of / 2) / of));
}

template <typename T>
struct List {
    T* at = nullptr;
    u32 count = 0;
    u32 room = 0;

    bool reserve(u32 n) {
        if (n <= room) return true;
        u32 more = room ? room * 2 : 8;
        while (more < n) more *= 2;
        T* fresh = static_cast<T*>(take(static_cast<u64>(more) * sizeof(T)));
        if (!fresh) return false;
        if (count) __builtin_memcpy(static_cast<void*>(fresh), at, static_cast<u64>(count) * sizeof(T));
        give(at);
        at = fresh;
        room = more;
        return true;
    }
    bool insert(u32 where, const T& v) {
        const T copy = v;
        if (!reserve(count + 1)) return false;
        __builtin_memmove(static_cast<void*>(at + where + 1), at + where, static_cast<u64>(count - where) * sizeof(T));
        at[where] = copy;
        ++count;
        return true;
    }
    bool push(const T& v) { return insert(count, v); }
    void remove(u32 where, u32 n = 1) {
        __builtin_memmove(static_cast<void*>(at + where), at + where + n, static_cast<u64>(count - where - n) * sizeof(T));
        count -= n;
    }
    bool copy(const List& from) {
        if (this == &from) return true;
        if (!reserve(from.count)) return false;
        if (from.count) __builtin_memcpy(static_cast<void*>(at), from.at, static_cast<u64>(from.count) * sizeof(T));
        count = from.count;
        return true;
    }
    void swap(List& other) {
        const List mine = *this;
        *this = other;
        other = mine;
    }
    void drop() {
        give(at);
        *this = List{};
    }
    T& operator[](u32 i) { return at[i]; }
    const T& operator[](u32 i) const { return at[i]; }
    T* begin() { return at; }
    T* end() { return at + count; }
    const T* begin() const { return at; }
    const T* end() const { return at + count; }
    T& last() { return at[count - 1]; }
};

template <typename T>
struct Brief : T {
    Brief() = default;
    Brief(const Brief&) = delete;
    Brief& operator=(const Brief&) = delete;
    ~Brief() { this->drop(); }
};

struct Point {
    i32 x, y;
};

struct Size {
    i32 w, h;
};

struct Rect {
    i32 left, top, right, bottom;

    i32 w() const { return right - left; }
    i32 h() const { return bottom - top; }
    bool empty() const { return left >= right || top >= bottom; }
    bool holds(i32 x, i32 y) const { return x >= left && x < right && y >= top && y < bottom; }
    Rect moved(i32 x, i32 y) const { return { left + x, top + y, right + x, bottom + y }; }
    Rect grown(i32 x, i32 y) const { return { left - x, top - y, right + x, bottom + y }; }
    Rect common(const Rect& o) const {
        const Rect r = { most(left, o.left), most(top, o.top), least(right, o.right), least(bottom, o.bottom) };
        return r.empty() ? Rect{} : r;
    }
    Rect around(const Rect& o) const {
        if (empty()) return o;
        if (o.empty()) return *this;
        return { least(left, o.left), least(top, o.top), most(right, o.right), most(bottom, o.bottom) };
    }
    bool operator==(const Rect& o) const { return left == o.left && top == o.top && right == o.right && bottom == o.bottom; }
};
static_assert(sizeof(Rect) == 16 && sizeof(Point) == 8);

constexpr i32 REGION_ERROR = 0, REGION_NULL = 1, REGION_SIMPLE = 2, REGION_COMPLEX = 3;

enum class Mix : u8 { And, Or, Xor, Less };

struct Region {
    List<Rect> parts;

    void drop() { parts.drop(); }
    void clear() { parts.count = 0; }
    bool empty() const { return parts.count == 0; }
    bool set(const Rect& r) {
        parts.count = 0;
        return r.empty() || parts.push(r);
    }
    bool copy(const Region& o) { return parts.copy(o.parts); }
    void swap(Region& o) { parts.swap(o.parts); }
    i32 kind() const { return parts.count == 0 ? REGION_NULL : parts.count == 1 ? REGION_SIMPLE : REGION_COMPLEX; }

    Rect box() const {
        if (parts.count == 0) return {};
        Rect r = { parts[0].left, parts[0].top, parts[0].right, parts[parts.count - 1].bottom };
        for (const Rect& p : parts) {
            r.left = least(r.left, p.left);
            r.right = most(r.right, p.right);
        }
        return r;
    }

    void move(i32 x, i32 y) {
        for (Rect& r : parts) r = r.moved(x, y);
    }

    bool holds(i32 x, i32 y) const {
        for (const Rect& r : parts)
            if (r.holds(x, y)) return true;
        return false;
    }

    bool meets(const Rect& o) const {
        for (const Rect& r : parts)
            if (!r.common(o).empty()) return true;
        return false;
    }

    bool same(const Region& o) const {
        if (parts.count != o.parts.count) return false;
        for (u32 i = 0; i < parts.count; ++i)
            if (!(parts[i] == o.parts[i])) return false;
        return true;
    }

    bool span(i32 top, i32 bottom, i32 left, i32 right, u32& band) {
        if (left >= right) return true;
        if (parts.count > band && parts.last().right == left) {
            parts.last().right = right;
            return true;
        }
        return parts.push({ left, top, right, bottom });
    }

    void close_band(u32& before, u32& band) {
        const u32 n = parts.count - band;
        if (n == 0) return;
        bool joins = band - before == n && parts[before].bottom == parts[band].top;
        for (u32 i = 0; joins && i < n; ++i) joins = parts[before + i].left == parts[band + i].left && parts[before + i].right == parts[band + i].right;
        if (joins) {
            const i32 bottom = parts[band].bottom;
            for (u32 i = before; i < band; ++i) parts[i].bottom = bottom;
            parts.count = band;
        } else {
            before = band;
            band = parts.count;
        }
    }
};

inline bool mixed(Mix how, bool a, bool b) {
    switch (how) {
        case Mix::And: return a && b;
        case Mix::Or: return a || b;
        case Mix::Xor: return a != b;
        default: return a && !b;
    }
}

struct BandWalk {
    const List<Rect>& parts;
    u32 from = 0;
    u32 to = 0;

    explicit BandWalk(const Region& r) : parts(r.parts) { find(); }
    void find() {
        to = from;
        while (to < parts.count && parts[to].top == parts[from].top) ++to;
    }
    bool done() const { return from >= parts.count; }
    i32 top() const { return done() ? 0x7FFFFFFF : parts[from].top; }
    i32 bottom() const { return done() ? 0x7FFFFFFF : parts[from].bottom; }
    void pass(i32 y) {
        while (!done() && bottom() <= y) {
            from = to;
            find();
        }
    }
};

inline bool mix(Region& out, const Region& a, const Region& b, Mix how) {
    Region made;
    BandWalk p(a), q(b);
    u32 before = 0, band = 0;
    i32 y = least(p.top(), q.top());
    bool fine = true;
    while (fine && (!p.done() || !q.done())) {
        p.pass(y);
        q.pass(y);
        if (p.done() && (q.done() || how == Mix::And || how == Mix::Less)) break;
        if (q.done() && how == Mix::And) break;
        const bool in_p = !p.done() && p.top() <= y, in_q = !q.done() && q.top() <= y;
        const i32 next = least(in_p ? p.bottom() : p.top(), in_q ? q.bottom() : q.top());
        u32 i = in_p ? p.from : p.to, j = in_q ? q.from : q.to;
        i32 x = -0x7FFFFFFF - 1;
        while (i < p.to || j < q.to) {
            const i32 ie = i < p.to ? (p.parts[i].left > x ? p.parts[i].left : p.parts[i].right) : 0x7FFFFFFF;
            const i32 je = j < q.to ? (q.parts[j].left > x ? q.parts[j].left : q.parts[j].right) : 0x7FFFFFFF;
            const bool ina = i < p.to && p.parts[i].left <= x, inb = j < q.to && q.parts[j].left <= x;
            const i32 stop = least(ie, je);
            if (mixed(how, ina, inb)) fine = made.span(y, next, x, stop, band) && fine;
            x = stop;
            if (i < p.to && p.parts[i].right <= x) ++i;
            if (j < q.to && q.parts[j].right <= x) ++j;
        }
        made.close_band(before, band);
        y = next;
    }
    if (fine) out.swap(made);
    made.drop();
    return fine;
}

inline bool mix(Region& out, const Region& a, const Rect& b, Mix how) {
    Rect part = b;
    Region one;
    one.parts.at = &part;
    one.parts.count = b.empty() ? 0 : 1;
    return mix(out, a, one, how);
}

inline bool add(Region& to, const Rect& r) { return mix(to, to, r, Mix::Or); }
inline bool cut(Region& from, const Rect& r) { return mix(from, from, r, Mix::Less); }
inline bool keep(Region& of, const Rect& r) { return mix(of, of, r, Mix::And); }

}
