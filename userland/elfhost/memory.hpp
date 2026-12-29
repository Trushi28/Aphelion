#pragma once
#include "os.hpp"
#include "shape.hpp"

namespace lx::mem {

constexpr u64 LOWEST = vmregion::LOW_BASE;
constexpr u64 HOST_BASE = vmregion::WINDOW_BASE;
constexpr u64 HOST_END = HOST_BASE + (1ull << 32);
constexpr u64 CHOOSE_FROM = 0x0000200000000000ull;
constexpr u64 HIGHEST = vmregion::WINDOW_END;
constexpr u64 PROCESS_BYTES = static_cast<u64>(vmregion::MAX_MAPPED_PAGES) * PAGE;
constexpr u32 MAX_AREAS = 1024;
constexpr u32 MAX_RUNS = vmregion::MAX_REGIONS;
constexpr u64 WHOLE_BELOW = 256 * 1024;
constexpr u64 LEAST_CHUNK = 64 * 1024;
constexpr u64 MOST_CHUNK = 4 * 1024 * 1024;
constexpr u64 DROP_FROM = 1024 * 1024;
constexpr u64 HEAP_BYTES = 1ull << 30;
constexpr u64 NARROW_CHOOSE_FROM = 0x78000000ull;
constexpr u64 NARROW_HIGHEST = 0xFFFFE000ull;
constexpr u64 NARROW_HEAP_BYTES = 1ull << 29;

struct Area {
    u64 base;
    u64 end;
    u32 prot;
    u32 group;
    bool anonymous;
    u8 shared;
};

struct Run {
    u64 base;
    u64 end;
};

constexpr u32 MAX_SHARED = 16;
constexpr u8 WILL_SHARE = 255;

struct SharedPart {
    u64 object;
    u64 base;
};

struct State {
    Lock lock;
    bool narrow;
    Area area[MAX_AREAS + 2];
    u32 areas;
    Run run[MAX_RUNS + 2];
    u32 runs;
    u32 groups;
    u64 heap;
    u64 heap_now;
    u64 heap_end;
    SharedPart shared[MAX_SHARED];
};

inline constinit State g{};

inline u64 highest() { return g.narrow ? NARROW_HIGHEST : HIGHEST; }
inline u64 word_bytes() { return g.narrow ? 4 : 8; }

constexpr u32 usable(u32 prot) {
    if (prot & PROT_WRITE) return PROT_READ | PROT_WRITE;
    if (prot & PROT_EXEC) return PROT_READ | PROT_EXEC;
    return prot & PROT_READ;
}

constexpr bool writable_code(u32 prot) { return (prot & (PROT_WRITE | PROT_EXEC)) == (PROT_WRITE | PROT_EXEC); }

inline bool place_ok(u64 base, u64 bytes) {
    if ((base & (PAGE - 1)) || (bytes & (PAGE - 1)) || bytes == 0 || base < LOWEST || base >= highest() || bytes > highest() - base) return false;
    return base + bytes <= HOST_BASE || base >= HOST_END;
}

inline u32 first_ending_after(u64 at) {
    u32 low = 0, high = g.areas;
    while (low < high) {
        u32 mid = (low + high) / 2;
        if (g.area[mid].end > at) high = mid;
        else low = mid + 1;
    }
    return low;
}

inline Area* find(u64 at) {
    u32 i = first_ending_after(at);
    return i < g.areas && g.area[i].base <= at ? &g.area[i] : nullptr;
}

inline void insert_area(u32 at, const Area& a) {
    for (u32 i = g.areas; i > at; --i) g.area[i] = g.area[i - 1];
    g.area[at] = a;
    ++g.areas;
}

inline void erase_area(u32 at) {
    for (u32 i = at; i + 1 < g.areas; ++i) g.area[i] = g.area[i + 1];
    --g.areas;
}

inline void split_area(u64 at) {
    u32 i = first_ending_after(at);
    if (i == g.areas || g.area[i].base >= at) return;
    Area right = g.area[i];
    right.base = at;
    g.area[i].end = at;
    insert_area(i + 1, right);
}

inline void merge_areas() {
    u32 kept = 0;
    for (u32 i = 1; i < g.areas; ++i) {
        Area& a = g.area[kept];
        const Area& b = g.area[i];
        if (a.end == b.base && a.prot == b.prot && a.group == b.group && a.anonymous == b.anonymous && a.shared == b.shared) a.end = b.end;
        else g.area[++kept] = b;
    }
    if (g.areas) g.areas = kept + 1;
}

inline bool covered(u64 base, u64 end) {
    u64 at = base;
    for (u32 i = first_ending_after(base); i < g.areas && at < end; ++i) {
        if (g.area[i].base > at) return false;
        at = g.area[i].end;
    }
    return at >= end;
}

inline u32 first_run_after(u64 at) {
    u32 i = 0;
    while (i < g.runs && g.run[i].end <= at) ++i;
    return i;
}

inline void add_run(u64 base, u64 end) {
    u32 i = first_run_after(base);
    bool left = i > 0 && g.run[i - 1].end == base;
    bool right = i < g.runs && g.run[i].base == end;
    if (left && right) {
        g.run[i - 1].end = g.run[i].end;
        for (u32 k = i; k + 1 < g.runs; ++k) g.run[k] = g.run[k + 1];
        --g.runs;
    } else if (left) {
        g.run[i - 1].end = end;
    } else if (right) {
        g.run[i].base = base;
    } else {
        for (u32 k = g.runs; k > i; --k) g.run[k] = g.run[k - 1];
        g.run[i] = Run{ base, end };
        ++g.runs;
    }
}

inline void cut_run(u32 i, u64 base, u64 end) {
    Run old = g.run[i];
    if (old.base < base && old.end > end) {
        for (u32 k = g.runs; k > i + 1; --k) g.run[k] = g.run[k - 1];
        g.run[i].end = base;
        g.run[i + 1] = Run{ end, old.end };
        ++g.runs;
    } else if (old.base < base) {
        g.run[i].end = base;
    } else if (old.end > end) {
        g.run[i].base = end;
    } else {
        for (u32 k = i; k + 1 < g.runs; ++k) g.run[k] = g.run[k + 1];
        --g.runs;
    }
}

template <typename Each>
bool each_backed(u64 base, u64 end, Each each) {
    for (u32 i = first_run_after(base); i < g.runs && g.run[i].base < end; ++i) {
        if (!each(most(g.run[i].base, base), least(g.run[i].end, end))) return false;
    }
    return true;
}

inline u64 backed_bytes(u64 base, u64 end) {
    u64 total = 0;
    each_backed(base, end, [&](u64 from, u64 to) {
        total += to - from;
        return true;
    });
    return total;
}

inline bool drop(u64 base, u64 end) {
    for (;;) {
        u32 i = first_run_after(base);
        if (i == g.runs || g.run[i].base >= end) return true;
        u64 from = most(g.run[i].base, base);
        u64 to = least(g.run[i].end, end);
        if (g.runs > MAX_RUNS || os::memory_unmap(from, (to - from) / PAGE) != 0) return false;
        cut_run(i, from, to);
    }
}

inline bool settle_prot(u64 base, u64 end) {
    for (u32 i = first_ending_after(base); i < g.areas && g.area[i].base < end; ++i) {
        const Area& a = g.area[i];
        bool ok = each_backed(most(a.base, base), least(a.end, end), [&](u64 from, u64 to) { return os::memory_protect(from, (to - from) / PAGE, usable(a.prot)) == 0; });
        if (!ok) return false;
    }
    return true;
}

inline void group_bounds(u32 i, u64* low, u64* high) {
    u32 first = i, last = i;
    while (first > 0 && g.area[first - 1].group == g.area[i].group && g.area[first - 1].end == g.area[first].base) --first;
    while (last + 1 < g.areas && g.area[last + 1].group == g.area[i].group && g.area[last + 1].base == g.area[last].end) ++last;
    *low = g.area[first].base;
    *high = g.area[last].end;
}

constexpr u64 chunk_for(u64 backed) {
    u64 chunk = LEAST_CHUNK;
    while (chunk < MOST_CHUNK && chunk * 2 <= backed / 4) chunk *= 2;
    return chunk;
}

inline bool back(u64 at, u64 wanted_end) {
    at = page_down(at);
    u32 i = first_ending_after(at);
    if (i == g.areas || g.area[i].base > at) return false;
    u64 low, high;
    group_bounds(i, &low, &high);
    u64 from = low, to = high;
    if (high - low > WHOLE_BELOW) {
        u64 chunk = chunk_for(backed_bytes(low, high));
        from = most(low, at & ~(chunk - 1));
        to = least(high, most((at & ~(chunk - 1)) + chunk, page_up(wanted_end)));
    }
    u32 r = first_run_after(at);
    if (r > 0) from = most(from, g.run[r - 1].end);
    if (r < g.runs) to = least(to, g.run[r].base);
    constexpr u64 most_bytes = static_cast<u64>(vmregion::MAX_OBJECT_PAGES) * PAGE;
    if (to - from > most_bytes) {
        from = most(from, at);
        to = least(to, from + most_bytes);
    }
    u32 prot = usable(g.area[i].prot);
    for (;;) {
        if (g.runs < MAX_RUNS && os::memory_map(from, (to - from) / PAGE, prot) == 0) break;
        if (to - from <= PAGE) return false;
        u64 middle = page_down(from + (to - from) / 2);
        if (at < middle) to = middle;
        else from = middle;
    }
    add_run(from, to);
    if (from >= g.area[i].base && to <= g.area[i].end) return true;
    if (settle_prot(from, to)) return true;
    (void)drop(from, to);
    return false;
}

inline bool fill(u64 base, u64 end) {
    u64 at = base;
    while (at < end) {
        u32 r = first_run_after(at);
        if (r < g.runs && g.run[r].base <= at) {
            at = g.run[r].end;
            continue;
        }
        u64 stop = r < g.runs ? least(end, g.run[r].base) : end;
        if (!back(at, stop)) return false;
    }
    return true;
}

inline bool touch_locked(u64 address, u64 bytes, u32 need) {
    if (bytes == 0) return true;
    if (address >= highest() || bytes > highest() - address) return false;
    u64 end = address + bytes;
    if (!covered(address, end)) return false;
    for (u32 i = first_ending_after(address); i < g.areas && g.area[i].base < end; ++i)
        if ((usable(g.area[i].prot) & need) != need) return false;
    return fill(page_down(address), page_up(end));
}

inline bool readable(u64 address, u64 bytes) {
    Guard guard(g.lock);
    return touch_locked(address, bytes, PROT_READ);
}

inline bool writable(u64 address, u64 bytes) {
    Guard guard(g.lock);
    return touch_locked(address, bytes, PROT_WRITE);
}

inline u64 reach(u64 address, u64 bytes, u32 need) {
    if (address >= highest()) return 0;
    u64 end = address + least(bytes, highest() - address);
    Guard guard(g.lock);
    u64 at = address;
    for (u32 i = first_ending_after(address); i < g.areas && at < end; ++i) {
        const Area& a = g.area[i];
        if (a.base > at || (usable(a.prot) & need) != need) break;
        at = least(a.end, end);
    }
    return at > address && fill(page_down(address), page_up(at)) ? at - address : 0;
}

template <typename T>
bool get_plain(u64 address, T* out) {
    if (!readable(address, sizeof(T))) return false;
    __builtin_memcpy(out, reinterpret_cast<const void*>(address), sizeof(T));
    return true;
}

template <typename T>
bool put_plain(u64 address, const T& value) {
    if (!writable(address, sizeof(T))) return false;
    __builtin_memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
    return true;
}

template <typename Layout, typename T>
bool get_as(u64 address, T* out) {
    Layout seen;
    if (!get_plain(address, &seen)) return false;
    shape::Of<T>::widen(seen, out);
    return true;
}

template <typename Layout, typename T>
bool put_as(u64 address, const T& value) {
    Layout shown;
    shape::Of<T>::shrink(value, &shown);
    return put_plain(address, shown);
}

template <typename T>
bool get(u64 address, T* out) {
    if constexpr (shape::DIFFERS<T>) {
        using Of = shape::Of<T>;
        if (g.narrow && !(address & shape::LARGE)) return get_as<typename Of::Small>(address, out);
        if (g.narrow) {
            address &= ~shape::LARGE;
            if constexpr (requires { typename Of::Large; }) return get_as<typename Of::Large>(address, out);
            if (!get_plain(address, out)) return false;
            if constexpr (requires { Of::settle(out); }) Of::settle(out);
            return true;
        }
    }
    return get_plain(address, out);
}

template <typename T>
bool put(u64 address, const T& value) {
    if constexpr (shape::DIFFERS<T>) {
        using Of = shape::Of<T>;
        if (g.narrow && !(address & shape::LARGE)) return put_as<typename Of::Small>(address, value);
        if (g.narrow) {
            address &= ~shape::LARGE;
            if constexpr (requires { typename Of::Large; }) return put_as<typename Of::Large>(address, value);
        }
    }
    return put_plain(address, value);
}

template <typename T>
u64 bytes_of() {
    if constexpr (shape::DIFFERS<T>)
        if (g.narrow) return sizeof(typename shape::Of<T>::Small);
    return sizeof(T);
}

inline bool get_word(u64 address, u64* out) {
    if (!g.narrow) return get_plain(address, out);
    u32 small = 0;
    if (!get_plain(address, &small)) return false;
    *out = small;
    return true;
}

inline bool put_word(u64 address, u64 value) { return g.narrow ? put_plain(address, static_cast<u32>(value)) : put_plain(address, value); }

inline i64 get_text(u64 address, char* out, u32 capacity) {
    u32 n = 0;
    while (n < capacity) {
        u64 at = address + n;
        u64 room = least(PAGE - (at & (PAGE - 1)), capacity - n);
        if (!readable(at, room)) return EFAULT;
        for (u64 i = 0; i < room; ++i) {
            out[n] = reinterpret_cast<const char*>(at)[i];
            if (out[n++] == 0) return n - 1;
        }
    }
    return ENAMETOOLONG;
}

inline i64 text_bytes(u64 address, u64 limit) {
    u64 n = 0;
    while (n < limit) {
        u64 at = address + n;
        u64 room = PAGE - (at & (PAGE - 1));
        if (!readable(at, room)) return EFAULT;
        for (u64 i = 0; i < room; ++i)
            if (reinterpret_cast<const char*>(at)[i] == 0) return static_cast<i64>(n + i);
        n += room;
    }
    return E2BIG;
}

inline bool gap(u64 bytes, u64* out) {
    u64 at = g.narrow ? NARROW_CHOOSE_FROM : CHOOSE_FROM;
    for (u32 i = first_ending_after(at); i < g.areas; ++i) {
        if (g.area[i].base >= at && g.area[i].base - at >= bytes) break;
        at = g.area[i].end;
    }
    if (at >= highest() || highest() - at < bytes) return false;
    *out = at;
    return true;
}

inline bool vacant(u64 base, u64 bytes) {
    if (!place_ok(base, bytes)) return false;
    u32 i = first_ending_after(base);
    return i == g.areas || g.area[i].base >= base + bytes;
}

inline void forget_shared() {
    for (u32 i = 0; i < MAX_SHARED; ++i) {
        bool used = false;
        for (u32 k = 0; k < g.areas && !used; ++k) used = g.area[k].shared == i + 1;
        if (used || !g.shared[i].object) continue;
        os::handle_close(g.shared[i].object);
        g.shared[i] = SharedPart{};
    }
}

inline bool share_area(u32 at) {
    Area& a = g.area[at];
    const u64 bytes = a.end - a.base;
    u32 slot = 0;
    while (slot < MAX_SHARED && g.shared[slot].object) ++slot;
    u64 object = 0;
    if (slot == MAX_SHARED || bytes > static_cast<u64>(vmregion::MAX_OBJECT_PAGES) * PAGE || os::object_create(bytes / PAGE, &object) != 0) return false;
    bool good = each_backed(a.base, a.end, [&](u64 from, u64 to) {
        if (usable(a.prot) == 0 && os::memory_protect(from, (to - from) / PAGE, PROT_READ) != 0) return false;
        const i64 window = os::object_map(object, 0, (from - a.base) / PAGE, (to - from) / PAGE, PROT_READ | PROT_WRITE);
        if (window <= 0) return false;
        __builtin_memcpy(reinterpret_cast<void*>(window), reinterpret_cast<const void*>(from), to - from);
        return os::memory_unmap(static_cast<u64>(window), (to - from) / PAGE) == 0;
    });
    good = good && g.runs < MAX_RUNS && drop(a.base, a.end) && os::object_map(object, a.base, 0, bytes / PAGE, usable(a.prot)) == static_cast<i64>(a.base);
    if (!good) {
        os::handle_close(object);
        return false;
    }
    add_run(a.base, a.end);
    g.shared[slot] = SharedPart{ object, a.base };
    a.shared = static_cast<u8>(slot + 1);
    return true;
}

inline bool share_areas() {
    forget_shared();
    for (u32 i = 0; i < g.areas; ++i)
        if (g.area[i].shared == WILL_SHARE && !share_area(i)) return false;
    return true;
}

inline bool is_shared(u64 address) {
    Guard guard(g.lock);
    const Area* a = find(address);
    return a && a->shared && a->shared != WILL_SHARE;
}

inline i64 clear_locked(u64 base, u64 end) {
    if (g.areas + 1 > MAX_AREAS || !drop(base, end)) return ENOMEM;
    split_area(base);
    split_area(end);
    u32 i = first_ending_after(base);
    while (i < g.areas && g.area[i].base < end) erase_area(i);
    return 0;
}

inline i64 map_locked(u64 base, u64 bytes, u32 prot, bool anonymous, bool replace, bool shared = false) {
    if (replace) {
        i64 e = clear_locked(base, base + bytes);
        if (e) return e;
    }
    if (g.areas >= MAX_AREAS) return ENOMEM;
    insert_area(first_ending_after(base), Area{ base, base + bytes, prot, ++g.groups, anonymous, shared ? WILL_SHARE : u8{ 0 } });
    return static_cast<i64>(base);
}

enum class Where : u8 { Anywhere, Exactly, ExactlyIfFree };

inline i64 map(u64 hint, u64 bytes, u32 prot, Where where, bool anonymous, bool shared = false) {
    if (bytes == 0) return EINVAL;
    if (bytes > highest()) return ENOMEM;
    bytes = page_up(bytes);
    if (writable_code(prot)) return EACCES;
    Guard guard(g.lock);
    if (where != Where::Anywhere) {
        if (hint & (PAGE - 1)) return EINVAL;
        if (!place_ok(hint, bytes)) return ENOMEM;
        if (where == Where::ExactlyIfFree && !vacant(hint, bytes)) return EEXIST;
        return map_locked(hint, bytes, prot, anonymous, true, shared);
    }
    u64 base = page_down(hint);
    if (base == 0 || !vacant(base, bytes)) {
        if (!gap(bytes, &base)) return ENOMEM;
    }
    return map_locked(base, bytes, prot, anonymous, false, shared);
}

inline i64 map_object(u64 object, u64 offset, u64 bytes, u32 prot) {
    if (bytes == 0 || bytes > highest()) return EINVAL;
    bytes = page_up(bytes);
    Guard guard(g.lock);
    u64 base = 0;
    if (g.runs >= MAX_RUNS || !gap(bytes, &base)) return ENOMEM;
    if (const i64 e = map_locked(base, bytes, prot, false, false); e < 0) return e;
    if (os::object_map(object, base, offset / PAGE, bytes / PAGE, usable(prot)) != static_cast<i64>(base)) {
        erase_area(first_ending_after(base));
        return ENOMEM;
    }
    add_run(base, base + bytes);
    return static_cast<i64>(base);
}

inline i64 unmap(u64 base, u64 bytes) {
    if ((base & (PAGE - 1)) || bytes == 0 || base >= highest() || bytes > highest() - base) return EINVAL;
    Guard guard(g.lock);
    return clear_locked(base, base + page_up(bytes));
}

inline i64 protect_locked(u64 base, u64 end, u32 prot) {
    if (g.areas + 2 > MAX_AREAS) return ENOMEM;
    bool ok = each_backed(base, end, [&](u64 from, u64 to) { return os::memory_protect(from, (to - from) / PAGE, usable(prot)) == 0; });
    if (!ok) {
        (void)settle_prot(base, end);
        return ENOMEM;
    }
    split_area(base);
    split_area(end);
    for (u32 i = first_ending_after(base); i < g.areas && g.area[i].base < end; ++i) g.area[i].prot = prot;
    merge_areas();
    return 0;
}

inline i64 protect(u64 base, u64 bytes, u32 prot) {
    if ((base & (PAGE - 1)) || (prot & ~PROT_ALL)) return EINVAL;
    if (bytes == 0) return 0;
    if (base >= highest() || bytes > highest() - base) return ENOMEM;
    if (writable_code(prot)) return EACCES;
    u64 end = base + page_up(bytes);
    Guard guard(g.lock);
    if (!covered(base, end)) return ENOMEM;
    return protect_locked(base, end, prot);
}

enum class Fault : u8 { Settled, NotMapped, NotAllowed, NoMemory };

inline Fault fault(u64 address, u64 error) {
    u32 need = (error & 16) ? PROT_EXEC : (error & 2) ? PROT_WRITE : PROT_READ;
    Guard guard(g.lock);
    const Area* a = address < highest() ? find(address) : nullptr;
    if (!a) return Fault::NotMapped;
    if (!(usable(a->prot) & need)) return Fault::NotAllowed;
    u64 page = page_down(address);
    return fill(page, page + PAGE) ? Fault::Settled : Fault::NoMemory;
}

inline bool start_heap(u64 at) {
    at = page_up(at);
    Guard guard(g.lock);
    u32 i = first_ending_after(at);
    u64 limit = i < g.areas ? g.area[i].base : highest();
    if (at < HOST_BASE) limit = least(limit, HOST_BASE);
    u64 room = limit > at ? least(g.narrow ? NARROW_HEAP_BYTES : HEAP_BYTES, limit - at) : 0;
    if (room == 0 || map_locked(at, room, 0, true, false) < 0) return false;
    g.heap = g.heap_now = at;
    g.heap_end = at + room;
    return true;
}

inline u64 move_heap(u64 to) {
    Guard guard(g.lock);
    if (to < g.heap || to > g.heap_end) return g.heap_now;
    u64 old_end = page_up(g.heap_now);
    u64 new_end = page_up(to);
    if (new_end > old_end) {
        if (!covered(old_end, new_end) || protect_locked(old_end, new_end, PROT_READ | PROT_WRITE) != 0) return g.heap_now;
    } else if (new_end < old_end) {
        if (!covered(new_end, old_end) || !drop(new_end, old_end) || protect_locked(new_end, old_end, 0) != 0) return g.heap_now;
    }
    g.heap_now = to;
    return to;
}

inline bool zero_run(u64 from, u64 to) {
    const Area* a = find(from);
    if (to - from >= DROP_FROM || !a || a->end < to || !(a->prot & PROT_WRITE)) return false;
    __builtin_memset(reinterpret_cast<void*>(from), 0, to - from);
    return true;
}

inline i64 discard(u64 base, u64 bytes) {
    if (base & (PAGE - 1)) return EINVAL;
    if (bytes == 0) return 0;
    if (base >= highest() || bytes > highest() - base) return EINVAL;
    u64 end = base + page_up(bytes);
    Guard guard(g.lock);
    if (!covered(base, end)) return ENOMEM;
    for (u32 i = first_ending_after(base); i < g.areas && g.area[i].base < end; ++i)
        if (!g.area[i].anonymous) return EINVAL;
    u64 at = base;
    while (at < end) {
        u32 r = first_run_after(at);
        if (r == g.runs || g.run[r].base >= end) return 0;
        u64 from = most(g.run[r].base, at);
        u64 to = least(g.run[r].end, end);
        const Area* a = find(from);
        to = least(to, a->end);
        if (a->shared) {
            at = to;
            continue;
        }
        bool whole = from == g.run[r].base && to == g.run[r].end;
        if ((whole || !zero_run(from, to)) && !drop(from, to)) return ENOMEM;
        at = to;
    }
    return 0;
}

inline bool move_content(u64 from, u64 end, u64 to) {
    return each_backed(from, end, [&](u64 a, u64 b) {
        u64 target = to + (a - from);
        for (u64 at = 0; at < b - a;) {
            u64 part = least(b - a - at, LEAST_CHUNK);
            if (!fill(target + at, target + at + part)) return false;
            __builtin_memcpy(reinterpret_cast<void*>(target + at), reinterpret_cast<const void*>(a + at), part);
            at += part;
        }
        return true;
    });
}

inline i64 resize(u64 old, u64 old_bytes, u64 new_bytes, bool may_move) {
    if ((old & (PAGE - 1)) || new_bytes == 0 || old_bytes == 0 || old >= highest() || old_bytes > highest() - old || new_bytes > highest()) return EINVAL;
    old_bytes = page_up(old_bytes);
    new_bytes = page_up(new_bytes);
    Guard guard(g.lock);
    Area* a = find(old);
    if (!a || a->end < old + old_bytes) return EFAULT;
    if (new_bytes <= old_bytes) {
        if (new_bytes < old_bytes) {
            i64 e = clear_locked(old + new_bytes, old + old_bytes);
            if (e) return e;
        }
        return static_cast<i64>(old);
    }
    if (a->shared && a->shared != WILL_SHARE) return ENOMEM;
    if (a->end == old + old_bytes && vacant(a->end, new_bytes - old_bytes)) {
        a->end = old + new_bytes;
        return static_cast<i64>(old);
    }
    if (!may_move) return ENOMEM;
    if (!(usable(a->prot) & PROT_READ)) return ENOMEM;
    u32 prot = a->prot;
    bool anonymous = a->anonymous;
    const bool shared = a->shared != 0;
    u64 base = 0;
    if (!gap(new_bytes, &base)) return ENOMEM;
    i64 made = map_locked(base, new_bytes, PROT_READ | PROT_WRITE, anonymous, false, shared);
    if (made < 0) return made;
    i64 e = move_content(old, old + old_bytes, base) ? 0 : ENOMEM;
    if (e == 0 && prot != (PROT_READ | PROT_WRITE)) e = protect_locked(base, base + new_bytes, prot);
    if (e) {
        (void)clear_locked(base, base + new_bytes);
        return e;
    }
    (void)clear_locked(old, old + old_bytes);
    return static_cast<i64>(base);
}

inline i64 residency(u64 base, u64 bytes, u64 out) {
    if (base & (PAGE - 1)) return EINVAL;
    if (base >= highest() || bytes > highest() - base) return ENOMEM;
    u64 pages = page_up(bytes) / PAGE;
    Guard guard(g.lock);
    if (!covered(base, base + pages * PAGE)) return ENOMEM;
    if (!touch_locked(out, pages, PROT_WRITE)) return EFAULT;
    for (u64 i = 0; i < pages; ++i) {
        u64 at = base + i * PAGE;
        u32 r = first_run_after(at);
        reinterpret_cast<u8*>(out)[i] = r < g.runs && g.run[r].base <= at;
    }
    return 0;
}

inline i64 pin(u64 base, u64 bytes) {
    if (bytes == 0) return 0;
    if (base >= highest() || bytes > highest() - base) return ENOMEM;
    Guard guard(g.lock);
    if (!covered(page_down(base), page_up(base + bytes))) return ENOMEM;
    return fill(page_down(base), page_up(base + bytes)) ? 0 : ENOMEM;
}

inline bool reset() {
    Guard guard(g.lock);
    if (!drop(0, HIGHEST)) return false;
    g.areas = 0;
    g.narrow = false;
    g.heap = g.heap_now = g.heap_end = 0;
    forget_shared();
    return true;
}

inline u64 total_backed() {
    Guard guard(g.lock);
    return backed_bytes(0, HIGHEST);
}

inline bool sound() {
    for (u32 i = 0; i < g.areas; ++i) {
        const Area& a = g.area[i];
        if (a.base >= a.end || !place_ok(a.base, a.end - a.base) || writable_code(a.prot)) return false;
        if (i && g.area[i - 1].end > a.base) return false;
    }
    for (u32 i = 0; i < g.runs; ++i) {
        const Run& r = g.run[i];
        if (r.base >= r.end || !covered(r.base, r.end)) return false;
        if (i && g.run[i - 1].end >= r.base) return false;
    }
    return g.areas <= MAX_AREAS && g.runs <= MAX_RUNS;
}

}
