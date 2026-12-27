#pragma once
#include <cosmos/trapabi.hpp>
#include "link.hpp"

namespace pehost::memory {

constexpr u64 PAGE_BYTES = 4096;
constexpr u64 GRAIN = 0x10000;
constexpr u64 CHUNK = 0x40000;
constexpr u64 PIECE = 64ull << 20;
#ifdef __i386__
constexpr u64 WINDOW_BASE = 0x20000000;
constexpr u64 WINDOW_END = 0x60000000;
#else
constexpr u64 WINDOW_BASE = 0x200000000000ull;
constexpr u64 WINDOW_END = 0x300000000000ull;
#endif
constexpr u64 LOWEST = GRAIN;
constexpr u64 LIMIT = sizeof(void*) == 8 ? 0x7FFFFFFF0000ull : 0x7FFF0000ull;
constexpr u32 MAX_RUNS = 2048;
constexpr u32 MAX_THREADS = 32;
constexpr u32 STALL_LIMIT = 10000;

constexpr u32 NATIVE_READ = 1;
constexpr u32 NATIVE_WRITE = 2;
constexpr u32 NATIVE_EXEC = 4;

constexpr u32 PAGE_NOACCESS = 0x01;
constexpr u32 PAGE_READONLY = 0x02;
constexpr u32 PAGE_READWRITE = 0x04;
constexpr u32 PAGE_WRITECOPY = 0x08;
constexpr u32 PAGE_EXECUTE = 0x10;
constexpr u32 PAGE_EXECUTE_READ = 0x20;
constexpr u32 PAGE_EXECUTE_READWRITE = 0x40;
constexpr u32 PAGE_EXECUTE_WRITECOPY = 0x80;
constexpr u32 PAGE_GUARD = 0x100;
constexpr u32 PAGE_NOCACHE = 0x200;
constexpr u32 PAGE_WRITECOMBINE = 0x400;

constexpr u32 E_NONE = 0;
constexpr u32 E_NO_MEMORY = 8;
constexpr u32 E_PARAMETER = 87;
constexpr u32 E_ADDRESS = 487;
constexpr u32 E_COMMITMENT = 1455;

constexpr u32 SHOWN_COMMIT = 0x1000;
constexpr u32 SHOWN_RESERVE = 0x2000;
constexpr u32 SHOWN_FREE = 0x10000;

enum class State : u8 { Reserved, Backed, Committed };
enum class Kind : u8 { Private, Image, Mapped, Host };
enum class Fault : u8 { Unknown, Resume, Guard };

struct Run {
    u64 base;
    u64 end;
    u64 allocation;
    u32 allocation_protect;
    u32 protect;
    State state;
    Kind kind;
    u8 live;
};

struct Stall {
    u64 rip;
    u64 digest;
    u32 count;
};

struct Table {
    Run runs[MAX_RUNS];
    u32 count;
    volatile u32 lock;
    Stall stalls[MAX_THREADS];
};

inline Table g_table;

struct Guard {
    Guard() {
        while (__atomic_exchange_n(&g_table.lock, 1u, __ATOMIC_ACQUIRE) != 0) {
            if (g_runtime->sleep_ms) g_runtime->sleep_ms(0);
        }
    }
    ~Guard() { __atomic_store_n(&g_table.lock, 0u, __ATOMIC_RELEASE); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
};

struct Decoded {
    u32 native;
    bool dual;
    bool guard;
};

struct Shown {
    u64 base;
    u64 allocation;
    u32 allocation_protect;
    u64 bytes;
    u32 state;
    u32 protect;
    u32 type;
};

constexpr u64 down(u64 v, u64 a) { return v & ~(a - 1); }
constexpr u64 up(u64 v, u64 a) { return (v + a - 1) & ~(a - 1); }

constexpr bool decode(u32 protect, Decoded* out) {
    if ((protect & ~0x7FFu) != 0) return false;
    u32 extra = protect & 0x700;
    u32 native = 0;
    bool dual = false;
    switch (protect & 0xFF) {
        case PAGE_NOACCESS:
            if (extra) return false;
            break;
        case PAGE_READONLY: native = NATIVE_READ; break;
        case PAGE_READWRITE:
        case PAGE_WRITECOPY: native = NATIVE_READ | NATIVE_WRITE; break;
        case PAGE_EXECUTE:
        case PAGE_EXECUTE_READ: native = NATIVE_READ | NATIVE_EXEC; break;
        case PAGE_EXECUTE_READWRITE:
        case PAGE_EXECUTE_WRITECOPY:
            native = NATIVE_READ | NATIVE_WRITE;
            dual = true;
            break;
        default: return false;
    }
    if ((extra & PAGE_NOCACHE) && (extra & PAGE_WRITECOMBINE)) return false;
    *out = Decoded{ native, dual, (extra & PAGE_GUARD) != 0 };
    return true;
}

constexpr u32 encode(u32 native) {
    if (native & NATIVE_EXEC) return PAGE_EXECUTE_READ;
    if (native & NATIVE_WRITE) return PAGE_READWRITE;
    return native & NATIVE_READ ? PAGE_READONLY : PAGE_NOACCESS;
}

constexpr bool is_dual(u32 protect) { return (protect & (PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0; }

namespace detail {

inline u32 index_of(u64 at) {
    u32 lo = 0;
    u32 hi = g_table.count;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2;
        if (g_table.runs[mid].end <= at) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

inline Run* run_at(u64 at) {
    u32 i = index_of(at);
    return i < g_table.count && g_table.runs[i].base <= at ? &g_table.runs[i] : nullptr;
}

inline bool room(u32 more) { return g_table.count + more <= MAX_RUNS; }

inline void insert_at(u32 at, const Run& r) {
    for (u32 i = g_table.count; i > at; --i) g_table.runs[i] = g_table.runs[i - 1];
    g_table.runs[at] = r;
    ++g_table.count;
}

inline void remove_at(u32 at, u32 n) {
    for (u32 i = at; i + n < g_table.count; ++i) g_table.runs[i] = g_table.runs[i + n];
    g_table.count -= n;
}

inline void split(u64 at) {
    u32 i = index_of(at);
    if (i == g_table.count || g_table.runs[i].base >= at) return;
    Run right = g_table.runs[i];
    right.base = at;
    g_table.runs[i].end = at;
    insert_at(i + 1, right);
}

inline bool alike(const Run& a, const Run& b) {
    return a.end == b.base && a.allocation == b.allocation && a.allocation_protect == b.allocation_protect && a.protect == b.protect && a.state == b.state &&
           a.kind == b.kind && a.live == b.live;
}

inline void merge(u64 lo, u64 hi) {
    u32 i = index_of(lo);
    if (i > 0) --i;
    while (i + 1 < g_table.count && g_table.runs[i].base <= hi) {
        if (alike(g_table.runs[i], g_table.runs[i + 1])) {
            g_table.runs[i].end = g_table.runs[i + 1].end;
            remove_at(i + 1, 1);
        } else {
            ++i;
        }
    }
}

template <class Change>
void change(u64 lo, u64 hi, Change&& apply) {
    split(lo);
    split(hi);
    for (u32 i = index_of(lo); i < g_table.count && g_table.runs[i].base < hi; ++i) apply(g_table.runs[i]);
    merge(lo, hi);
}

inline bool covered(u64 lo, u64 hi, u64 allocation, bool committed) {
    u64 at = lo;
    for (u32 i = index_of(lo); at < hi; ++i) {
        if (i == g_table.count) return false;
        const Run& r = g_table.runs[i];
        if (r.base > at || r.allocation != allocation || (committed && r.state != State::Committed)) return false;
        at = r.end;
    }
    return true;
}

inline bool is_free(u64 lo, u64 hi) {
    u32 i = index_of(lo);
    return i == g_table.count || g_table.runs[i].base >= hi;
}

inline u64 find_gap(u64 bytes) {
    u64 at = WINDOW_BASE;
    for (u32 i = index_of(WINDOW_BASE); i < g_table.count && g_table.runs[i].base < WINDOW_END; ++i) {
        const Run& r = g_table.runs[i];
        if (r.base >= at && r.base - at >= bytes) return at;
        if (r.end > at) at = up(r.end, GRAIN);
    }
    return at < WINDOW_END && WINDOW_END - at >= bytes ? at : 0;
}

inline bool window_ok(u64 lo, u64 bytes) { return lo >= WINDOW_BASE && lo < WINDOW_END && bytes <= WINDOW_END - lo; }

inline bool allowed(u32 live, u64 error) {
    if (error & 0x10) return (live & NATIVE_EXEC) != 0;
    if (error & 2) return (live & NATIVE_WRITE) != 0;
    return (live & NATIVE_READ) != 0;
}

inline bool apply_native(u64 lo, u64 hi, u32 native) {
    bool needed = false;
    for (u32 i = index_of(lo); i < g_table.count && g_table.runs[i].base < hi; ++i) needed = needed || g_table.runs[i].live != native;
    return !needed || g_runtime->protect(reinterpret_cast<u8*>(lo), hi - lo, native);
}

inline bool flip(const Run& r, u64 page, u32 native) {
    if (room(2) && g_runtime->protect(reinterpret_cast<u8*>(page), PAGE_BYTES, native)) {
        change(page, page + PAGE_BYTES, [&](Run& each) { each.live = static_cast<u8>(native); });
        return true;
    }
    u64 lo = r.base;
    u64 hi = r.end;
    if (!g_runtime->protect(reinterpret_cast<u8*>(lo), hi - lo, native)) return false;
    change(lo, hi, [&](Run& each) { each.live = static_cast<u8>(native); });
    return true;
}

inline void unmap_backed(u64 lo, u64 hi) {
    for (u32 i = index_of(lo); i < g_table.count && g_table.runs[i].base < hi; ++i) {
        const Run& r = g_table.runs[i];
        if (r.state == State::Reserved) continue;
        u64 from = r.base > lo ? r.base : lo;
        u64 to = r.end < hi ? r.end : hi;
        g_runtime->unmap(reinterpret_cast<u8*>(from), to - from);
    }
}

}

inline void reset() {
    g_table.count = 0;
    g_table.lock = 0;
    for (Stall& s : g_table.stalls) s = Stall{};
}

inline bool note(u64 base, u64 bytes, Kind kind, u32 allocation_protect, u32 native) {
    if (bytes == 0) return true;
    Guard guard;
    if (!detail::room(1) || !detail::is_free(base, base + bytes)) return false;
    detail::insert_at(detail::index_of(base), Run{ base, base + bytes, base, allocation_protect, encode(native), State::Committed, kind, static_cast<u8>(native) });
    return true;
}

inline bool note_part(u64 base, u64 bytes, u32 native) {
    if (bytes == 0) return true;
    Guard guard;
    if (!detail::room(2) || !detail::run_at(base)) return false;
    detail::change(base, base + bytes, [&](Run& r) {
        r.protect = encode(native);
        r.live = static_cast<u8>(native);
    });
    return true;
}

inline void forget(u64 allocation) {
    Guard guard;
    u32 at = detail::index_of(allocation);
    u32 n = 0;
    while (at + n < g_table.count && g_table.runs[at + n].allocation == allocation) ++n;
    if (n) detail::remove_at(at, n);
}

inline u8* host_map(u64 bytes) {
    u8* at = g_runtime->reserve(bytes);
    if (at && !note(reinterpret_cast<u64>(at), up(bytes, PAGE_BYTES), Kind::Host, PAGE_READWRITE, NATIVE_READ | NATIVE_WRITE)) {
        if (g_runtime->unmap) g_runtime->unmap(at, up(bytes, PAGE_BYTES));
        return nullptr;
    }
    return at;
}

inline void host_unmap(u8* at, u64 bytes) {
    forget(reinterpret_cast<u64>(at));
    if (g_runtime->unmap) g_runtime->unmap(at, up(bytes, PAGE_BYTES));
}

inline u32 reserve(u64 wanted, u64 bytes, u32 protect, u64* out) {
    Decoded d;
    if (bytes == 0 || !decode(protect, &d)) return E_PARAMETER;
    if (bytes > WINDOW_END - WINDOW_BASE) return E_NO_MEMORY;
    Guard guard;
    u64 lo;
    u64 span;
    if (wanted) {
        lo = down(wanted, GRAIN);
        if (!detail::window_ok(lo, up(wanted - lo + bytes, PAGE_BYTES))) return E_ADDRESS;
        span = up(wanted - lo + bytes, PAGE_BYTES);
        if (!detail::is_free(lo, up(lo + span, GRAIN))) return E_ADDRESS;
    } else {
        span = up(bytes, PAGE_BYTES);
        lo = detail::find_gap(span);
        if (lo == 0) return E_NO_MEMORY;
    }
    if (!detail::room(1)) return E_NO_MEMORY;
    detail::insert_at(detail::index_of(lo), Run{ lo, lo + span, lo, protect, 0, State::Reserved, Kind::Private, 0 });
    *out = lo;
    return E_NONE;
}

inline u32 commit(u64 lo, u64 hi, u32 protect) {
    Decoded d;
    if (lo >= hi || !decode(protect, &d)) return E_PARAMETER;
    u32 native = d.guard ? 0 : d.native;
    Guard guard;
    const Run* first = detail::run_at(lo);
    if (!first || first->kind != Kind::Private || !detail::covered(lo, hi, first->allocation, false)) return E_ADDRESS;
    u64 at = lo;
    while (at < hi) {
        const Run r = *detail::run_at(at);
        if (r.state != State::Reserved) {
            at = r.end;
            continue;
        }
        if (!detail::room(4)) return E_NO_MEMORY;
        u64 from = down(at, CHUNK);
        if (from < r.base) from = r.base;
        u64 to = up(hi, CHUNK);
        if (to > r.end) to = r.end;
        if (to - from > PIECE) to = from + PIECE;
        bool whole = from >= lo && to <= hi;
        if (!g_runtime->place(from, to - from, whole ? native : 0)) {
            from = at;
            if (to > hi) to = hi;
            whole = true;
            if (!g_runtime->place(from, to - from, native)) return E_COMMITMENT;
        }
        detail::change(from, to, [&](Run& each) {
            each.state = whole ? State::Committed : State::Backed;
            each.protect = whole ? protect : 0;
            each.live = static_cast<u8>(whole ? native : 0);
        });
        at = to;
    }
    if (!detail::room(2) || !detail::apply_native(lo, hi, native)) return E_NO_MEMORY;
    detail::change(lo, hi, [&](Run& each) {
        each.state = State::Committed;
        each.protect = protect;
        each.live = static_cast<u8>(native);
    });
    return E_NONE;
}

inline u32 decommit(u64 lo, u64 hi) {
    Guard guard;
    const Run* first = detail::run_at(lo);
    if (!first || first->kind != Kind::Private) return E_ADDRESS;
    if (hi == 0) {
        if (first->allocation != lo) return E_PARAMETER;
        hi = lo;
        for (u32 i = detail::index_of(lo); i < g_table.count && g_table.runs[i].allocation == lo; ++i) hi = g_table.runs[i].end;
    }
    if (!detail::covered(lo, hi, first->allocation, false)) return E_ADDRESS;
    if (!detail::room(2)) return E_NO_MEMORY;
    detail::unmap_backed(lo, hi);
    detail::change(lo, hi, [](Run& each) {
        each.state = State::Reserved;
        each.protect = 0;
        each.live = 0;
    });
    return E_NONE;
}

inline u32 release(u64 base, Kind kind) {
    Guard guard;
    u32 at = detail::index_of(base);
    if (at == g_table.count || g_table.runs[at].base != base || g_table.runs[at].allocation != base || g_table.runs[at].kind != kind) return E_ADDRESS;
    u32 n = 0;
    while (at + n < g_table.count && g_table.runs[at + n].allocation == base) ++n;
    detail::unmap_backed(base, g_table.runs[at + n - 1].end);
    detail::remove_at(at, n);
    return E_NONE;
}

inline u32 protect(u64 lo, u64 hi, u32 wanted, u32* old) {
    Decoded d;
    if (lo >= hi || !decode(wanted, &d)) return E_PARAMETER;
    Guard guard;
    const Run* first = detail::run_at(lo);
    if (!first || !detail::covered(lo, hi, first->allocation, true)) return E_ADDRESS;
    if (first->kind == Kind::Mapped) {
        Decoded had;
        if (!decode(first->allocation_protect, &had) || (d.native & ~had.native & NATIVE_WRITE) != 0) return E_PARAMETER;
    }
    u32 before = first->protect;
    u32 native = d.guard ? 0 : d.native;
    if (d.dual && !d.guard && first->live == (NATIVE_READ | NATIVE_EXEC) && first->end >= hi) native = first->live;
    if (!detail::room(2) || !detail::apply_native(lo, hi, native)) return E_NO_MEMORY;
    detail::change(lo, hi, [&](Run& each) {
        each.protect = wanted;
        each.live = static_cast<u8>(native);
    });
    *old = before;
    return E_NONE;
}

inline u32 place_view(u64 wanted, u64 share, u64 offset, u64 bytes, u32 protect_as, u64* out) {
    Decoded d;
    u64 span = up(bytes, PAGE_BYTES);
    if (bytes == 0 || !decode(protect_as, &d)) return E_PARAMETER;
    if (wanted && (wanted % GRAIN != 0 || !detail::window_ok(wanted, span))) return E_ADDRESS;
    Guard guard;
    u64 lo = wanted ? wanted : detail::find_gap(span);
    if (lo == 0 || !detail::room(1)) return E_NO_MEMORY;
    if (!detail::is_free(lo, lo + span)) return E_ADDRESS;
    if (!g_runtime->share_map(share, lo, offset, span, d.native)) return E_COMMITMENT;
    detail::insert_at(detail::index_of(lo), Run{ lo, lo + span, lo, protect_as, protect_as, State::Committed, Kind::Mapped, static_cast<u8>(d.native) });
    *out = lo;
    return E_NONE;
}

inline bool query(u64 address, Shown* out) {
    if (address >= LIMIT) return false;
    Guard guard;
    u64 at = down(address, PAGE_BYTES);
    u32 i = detail::index_of(at);
    if (i == g_table.count || g_table.runs[i].base > at) {
        u64 end = i == g_table.count ? LIMIT : g_table.runs[i].base;
        *out = Shown{ at, 0, 0, end - at, SHOWN_FREE, PAGE_NOACCESS, 0 };
        return true;
    }
    const Run& r = g_table.runs[i];
    bool committed = r.state == State::Committed;
    u64 end = r.end;
    for (u32 k = i + 1; k < g_table.count; ++k) {
        const Run& next = g_table.runs[k];
        if (next.base != end || next.allocation != r.allocation || (next.state == State::Committed) != committed || next.protect != r.protect) break;
        end = next.end;
    }
    u32 type = r.kind == Kind::Image ? 0x1000000 : (r.kind == Kind::Mapped ? 0x40000 : 0x20000);
    *out = Shown{ at, r.allocation, r.allocation_protect, end - at, committed ? SHOWN_COMMIT : SHOWN_RESERVE, committed ? r.protect : 0, type };
    return true;
}

inline u32 live_native(u64 address) {
    Guard guard;
    const Run* r = detail::run_at(address);
    return r && r->state == State::Committed ? r->live : 0;
}

inline u64 backed_bytes() {
    Guard guard;
    u64 total = 0;
    for (u32 i = 0; i < g_table.count; ++i) {
        if (g_table.runs[i].state != State::Reserved) total += g_table.runs[i].end - g_table.runs[i].base;
    }
    return total;
}

inline void open_for_write(const void* buffer, u64 bytes) {
    if (bytes == 0) return;
    u64 lo = down(reinterpret_cast<u64>(buffer), PAGE_BYTES);
    u64 hi = reinterpret_cast<u64>(buffer) + bytes;
    if (hi < lo) return;
    Guard guard;
    for (u64 at = lo; at < hi;) {
        u32 i = detail::index_of(at);
        if (i == g_table.count || g_table.runs[i].base >= hi) return;
        const Run r = g_table.runs[i];
        if (r.base > at) at = r.base;
        if (!is_dual(r.protect) || (r.protect & PAGE_GUARD) || (r.live & NATIVE_WRITE)) {
            at = r.end;
            continue;
        }
        if (!detail::flip(r, at, NATIVE_READ | NATIVE_WRITE)) return;
        at += PAGE_BYTES;
    }
}

inline Fault fault(const trapabi::Record& t, u64 thread) {
    if (t.vector != 14) return Fault::Unknown;
    Guard guard;
    Run* r = detail::run_at(t.address);
    if (!r || r->state != State::Committed) return Fault::Unknown;
    u64 page = down(t.address, PAGE_BYTES);
    if (r->protect & PAGE_GUARD) {
        u32 plain = r->protect & ~PAGE_GUARD;
        Decoded d;
        if (!decode(plain, &d) || !detail::room(2) || !g_runtime->protect(reinterpret_cast<u8*>(page), PAGE_BYTES, d.native)) return Fault::Unknown;
        detail::change(page, page + PAGE_BYTES, [&](Run& each) {
            each.protect = plain;
            each.live = static_cast<u8>(d.native);
        });
        return Fault::Guard;
    }
    bool settled = detail::allowed(r->live, t.error);
    if (!settled && !is_dual(r->protect)) return Fault::Unknown;
    Stall& s = g_table.stalls[thread < MAX_THREADS ? thread : 0];
    u64 digest = t.rax ^ t.rcx * 3 ^ t.rdx * 5 ^ t.rsi * 7 ^ t.rdi * 11 ^ t.rsp * 13;
    if (s.rip != t.rip || s.digest != digest) s = Stall{ t.rip, digest, 0 };
    if (++s.count > STALL_LIMIT) {
        s = Stall{};
        return Fault::Unknown;
    }
    if (settled) return Fault::Resume;
    u32 native = NATIVE_READ | ((t.error & 0x10) ? NATIVE_EXEC : NATIVE_WRITE);
    return detail::flip(*r, page, native) ? Fault::Resume : Fault::Unknown;
}

}
