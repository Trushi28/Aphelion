#include "desk.hpp"
#include <cosmos/apx.hpp>
#include <cosmos/kheap.hpp>

namespace desk {

namespace {

constexpr SortWords SORTS[] = {
    {"page", "pages", "\xE2\x96\xA1", helm::palette::ICE},
    {"picture", "pictures", "\xE2\x96\xB2", 0xF2A6D8},
    {"song", "songs", "\xE2\x97\x86", 0xB7A6FF},
    {"film", "films", "\xE2\x96\xB6", 0xFF9C8A},
    {"program", "programs", "\xE2\x98\x85", helm::palette::AMBER},
    {"routine", "routines", "\xC2\xBB", helm::palette::MINT},
    {"moon", "moons", "\xE2\x97\x8B", helm::palette::SAND},
    {"bundle", "bundles", "\xE2\x96\xA0", helm::palette::SAND},
    {"archive", "archives", "\xE2\x96\xAA", 0xC9B08A},
    {"data", "data", "\xE2\x96\x92", helm::palette::MIST},
    {"part", "parts", "\xE2\x97\x8B", 0x8890A0},
};
static_assert(sizeof(SORTS) / sizeof(SORTS[0]) == static_cast<u32>(Sort::COUNT));

struct Ending {
    const char* tail;
    Sort sort;
};

constexpr Ending ENDINGS[] = {
    {".txt", Sort::Page}, {".md", Sort::Page}, {".page", Sort::Page}, {".log", Sort::Page}, {".json", Sort::Page}, {".csv", Sort::Page}, {".ini", Sort::Page},
    {".cfg", Sort::Page}, {".conf", Sort::Page}, {".toml", Sort::Page}, {".yaml", Sort::Page}, {".yml", Sort::Page}, {".xml", Sort::Page}, {".html", Sort::Page},
    {".c", Sort::Page}, {".h", Sort::Page}, {".cpp", Sort::Page}, {".hpp", Sort::Page}, {".rs", Sort::Page}, {".go", Sort::Page}, {".py", Sort::Page},
    {".lua", Sort::Page}, {".sh", Sort::Page}, {".js", Sort::Page}, {".sql", Sort::Page},
    {".png", Sort::Picture}, {".jpg", Sort::Picture}, {".jpeg", Sort::Picture}, {".gif", Sort::Picture}, {".bmp", Sort::Picture}, {".webp", Sort::Picture},
    {".svg", Sort::Picture}, {".ppm", Sort::Picture}, {".qoi", Sort::Picture},
    {".mp3", Sort::Song}, {".ogg", Sort::Song}, {".wav", Sort::Song}, {".flac", Sort::Song}, {".opus", Sort::Song}, {".m4a", Sort::Song}, {".tune", Sort::Song},
    {".mp4", Sort::Film}, {".mkv", Sort::Film}, {".webm", Sort::Film}, {".avi", Sort::Film}, {".mov", Sort::Film},
    {".zip", Sort::Archive}, {".tar", Sort::Archive}, {".gz", Sort::Archive}, {".xz", Sort::Archive}, {".zst", Sort::Archive}, {".bz2", Sort::Archive}, {".7z", Sort::Archive},
    {".routine", Sort::Routine}, {".moon", Sort::Moon}, {".diary", Sort::Page},
    {".dll", Sort::Part}, {".so", Sort::Part}, {".dylib", Sort::Part}, {".a", Sort::Part}, {".o", Sort::Part}, {".lib", Sort::Part},
    {".db", Sort::Data}, {".sqlite", Sort::Data}, {".bin", Sort::Data}, {".dat", Sort::Data}, {".img", Sort::Data},
};

u32 rd32(const u8* p) { return static_cast<u32>(p[0]) | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 | static_cast<u32>(p[3]) << 24; }

template <class T>
bool grow(T*& items, u32& capacity, u32 need, u32 most) {
    if (need <= capacity) return true;
    if (need > most) return false;
    u32 next = capacity ? capacity * 2 : 64;
    while (next < need) next *= 2;
    if (next > most) next = most;
    T* fresh = static_cast<T*>(kheap::alloc_zeroed(sizeof(T) * next));
    if (!fresh) return false;
    if (items) {
        mem::copy(fresh, items, sizeof(T) * capacity);
        kheap::free(items);
    }
    items = fresh;
    capacity = next;
    return true;
}

struct Found {
    nebula::Node node;
    nebula::Kind kind;
    char name[NAME_BYTES + 1];
};

struct Catch {
    Found* found;
    u32 count, capacity;
    bool failed;
};

void catch_one(const char* name, nebula::Kind kind, nebula::Node node, void* ctx) {
    Catch& c = *static_cast<Catch*>(ctx);
    if (name[0] == '.') return;
    if (kind == nebula::Kind::Dir && same(name, "tmp")) return;
    if (!grow(c.found, c.capacity, c.count + 1, MAX_THINGS + MAX_GROUPS)) { c.failed = true; return; }
    Found& f = c.found[c.count++];
    f.node = node;
    f.kind = kind;
    copy_text(f.name, sizeof(f.name), name);
}

u32 keep_name(Sky& sky, const char* name) {
    const u32 n = static_cast<u32>(cstr::length(name)) + 1;
    if (!grow(sky.names, sky.names_cap, sky.names_len + n, MAX_THINGS * 64)) return NONE;
    const u32 at = sky.names_len;
    mem::copy(sky.names + at, name, n);
    sky.names_len += n;
    return at;
}

struct Seen {
    u32* slot;
    u32 mask;
};

u32 spot_of(nebula::Node n, u32 mask) { return static_cast<u32>((n.id * 0x9E3779B97F4A7C15ull) >> 40) & mask; }

u32 seen_before(const Sky& sky, const Seen& seen, nebula::Node node) {
    if (!seen.slot) return NONE;
    for (u32 i = spot_of(node, seen.mask);; i = (i + 1) & seen.mask) {
        const u32 at = seen.slot[i];
        if (!at) return NONE;
        if (sky.thing[at - 1].node.id == node.id) return at - 1;
    }
}

void remember(const Sky& sky, const Seen& seen, u32 index) {
    if (!seen.slot) return;
    u32 i = spot_of(sky.thing[index].node, seen.mask);
    while (seen.slot[i]) i = (i + 1) & seen.mask;
    seen.slot[i] = index + 1;
}

Sort sort_of(Sky& sky, const Found& f, const nebula::Info& info, Known* known) {
    if (f.kind == nebula::Kind::Dir) return Sort::Bundle;
    bool sure = false;
    const Sort guess = sort_by_name(f.name, &sure);
    if (sure) return guess;
    if (!info.size) return Sort::Page;
    Known* k = known ? &known[(f.node.id * 0x9E3779B97F4A7C15ull) >> 52] : nullptr;
    if (k && k->used && k->star == f.node.id && k->time == info.mtime_ms && k->size == info.size) return k->sort;
    u8 head[256];
    u64 got = 0, version = 0;
    const nebula::Status st = sky.realm->ranged() ? sky.realm->read_range(f.node, 0, head, sizeof(head), &got, &version)
                                                  : sky.realm->read_all(f.node, head, sizeof(head), &got);
    if (st != nebula::Status::Ok) return Sort::Data;
    const Sort s = sort_by_content(f.name, head, static_cast<u32>(got < sizeof(head) ? got : sizeof(head)));
    if (k) *k = Known{f.node.id, info.mtime_ms, info.size, s, true};
    return s;
}

nebula::Status place(Sky& sky, const Found& f, u8 group, bool app, const Seen& seen, Known* known) {
    u32 at = app ? NONE : seen_before(sky, seen, f.node);
    const u32 name = keep_name(sky, f.name);
    if (name == NONE) return nebula::Status::NoMemory;
    if (at == NONE) {
        nebula::Info info{};
        const nebula::Status st = sky.realm->info(f.node, &info);
        if (st != nebula::Status::Ok) return nebula::Status::Ok;
        const Sort sort = sort_of(sky, f, info, known);
        if (app && (sort != Sort::Program || same(f.name, "pehost") || same(f.name, "pehost32") || same(f.name, "elfhost") || same(f.name, "machhost"))) return nebula::Status::Ok;
        if (sky.count == MAX_THINGS || !grow(sky.thing, sky.capacity, sky.count + 1, MAX_THINGS)) {
            sky.cut_short = true;
            return nebula::Status::Ok;
        }
        at = sky.count++;
        sky.thing[at] = Thing{f.node, info.size, info.mtime_ms, 0, name, sort, false, app};
        if (!app) remember(sky, seen, at);
    }
    if (app) return nebula::Status::Ok;
    if (!grow(sky.edge, sky.edge_capacity, sky.edges + 1, MAX_THINGS * 4)) {
        sky.cut_short = true;
        return nebula::Status::Ok;
    }
    sky.edge[sky.edges++] = Edge{at, name, group};
    if (group == LOOSE) {
        sky.thing[at].loose = true;
    } else {
        const u64 bit = 1ull << group;
        if (!(sky.thing[at].groups & bit) && sky.thing[at].sort != Sort::Part) ++sky.group[group].things;
        sky.thing[at].groups |= bit;
    }
    return nebula::Status::Ok;
}

nebula::Status look_into(Sky& sky, nebula::Node dir, u8 group, bool app, const Seen& seen, Known* known) {
    Catch c{};
    nebula::Status st = sky.realm->list(dir, &catch_one, &c);
    if (c.failed) sky.cut_short = true;
    for (u32 i = 0; i < c.count && st == nebula::Status::Ok; ++i) st = place(sky, c.found[i], group, app, seen, known);
    if (c.found) kheap::free(c.found);
    return st;
}

}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same(const char* a, const char* b) { return cstr::equal(a, b); }

bool same_loosely(const char* a, u32 an, const char* b) {
    u32 i = 0;
    for (; i < an && b[i]; ++i)
        if (lower(a[i]) != lower(b[i])) return false;
    return i == an && !b[i];
}

bool same_loosely(const char* a, const char* b) { return same_loosely(a, static_cast<u32>(cstr::length(a)), b); }

bool holds_loosely(const char* hay, const char* needle, u32 n) {
    if (!n) return true;
    for (; *hay; ++hay) {
        u32 i = 0;
        while (i < n && hay[i] && lower(hay[i]) == lower(needle[i])) ++i;
        if (i == n) return true;
    }
    return false;
}

bool ends_loosely(const char* s, const char* tail) {
    const u32 n = static_cast<u32>(cstr::length(s)), t = static_cast<u32>(cstr::length(tail));
    return n > t && same_loosely(s + n - t, tail);
}

void copy_text(char* to, u32 cap, const char* from) {
    Out o(to, cap);
    o.add(from);
    if (from[o.n]) o.trim_broken();
}

const SortWords& words_of(Sort s) { return SORTS[static_cast<u32>(s)]; }

Sort sort_by_name(const char* name, bool* sure) {
    *sure = true;
    for (const Ending& e : ENDINGS)
        if (ends_loosely(name, e.tail)) return e.sort;
    if (cstr::find(name, ".so.")) return Sort::Part;
    *sure = false;
    return Sort::Data;
}

Sort sort_by_content(const char* name, const u8* head, u32 n) {
    if (n >= 18 && rd32(head) == 0x464C457F) {
        const u32 type = head[16];
        return type == 2 || type == 3 ? Sort::Program : Sort::Part;
    }
    if (n >= 2 && head[0] == 'M' && head[1] == 'Z') return Sort::Program;
    if (n >= 16 && rd32(head) == 0xFEEDFACF) return rd32(head + 12) == 2 ? Sort::Program : Sort::Part;
    if (n >= 4 && rd32(head) == apx::MAGIC) return Sort::Program;
    (void)name;
    u32 odd = 0;
    for (u32 i = 0; i < n; ++i) {
        if (!head[i]) return Sort::Data;
        if (head[i] < 0x20 && head[i] != '\n' && head[i] != '\r' && head[i] != '\t' && head[i] != 0x1B) ++odd;
    }
    return odd * 20 > n ? Sort::Data : Sort::Page;
}

u32 Sky::find_group(const char* text, u32 n) const {
    for (u32 i = 0; i < groups; ++i)
        if (same_loosely(text, n, group[i].name)) return i;
    return NONE;
}

void release(Sky& sky) {
    if (sky.thing) kheap::free(sky.thing);
    if (sky.edge) kheap::free(sky.edge);
    if (sky.names) kheap::free(sky.names);
    mem::zero(&sky, sizeof(sky));
}

nebula::Status gather(Sky& sky, nebula::Realm* realm, nebula::Node root, bool flat, bool apps, Known* known) {
    release(sky);
    sky.realm = realm;
    Catch top{};
    nebula::Status st = realm->list(root, &catch_one, &top);
    if (top.failed) sky.cut_short = true;
    Seen seen{ static_cast<u32*>(kheap::alloc_zeroed(sizeof(u32) * MAX_THINGS * 2)), MAX_THINGS * 2 - 1 };
    if (!seen.slot) st = nebula::Status::NoMemory;
    const bool memory = realm == nebula::find_realm("ram");
    for (u32 i = 0; i < top.count && st == nebula::Status::Ok; ++i) {
        const Found& f = top.found[i];
        if (flat || f.kind != nebula::Kind::Dir) {
            st = place(sky, f, LOOSE, false, seen, known);
            continue;
        }
        if (memory && same(f.name, "apps")) continue;
        if (sky.groups == MAX_GROUPS) { sky.cut_short = true; continue; }
        const u32 g = sky.groups++;
        copy_text(sky.group[g].name, sizeof(sky.group[g].name), f.name);
        sky.group[g].node = f.node;
        st = look_into(sky, f.node, static_cast<u8>(g), false, seen, known);
    }
    if (top.found) kheap::free(top.found);
    if (st == nebula::Status::Ok && apps) {
        nebula::Realm* ram = nebula::find_realm("ram");
        nebula::Node dir;
        if (ram && ram->find(ram->root(), "apps", &dir) == nebula::Status::Ok) {
            sky.realm = ram;
            st = look_into(sky, dir, LOOSE, true, seen, nullptr);
            sky.realm = realm;
        }
    }
    if (seen.slot) kheap::free(seen.slot);
    return st;
}

bool same_query(const Query& a, const Query& b) {
    return a.sorts == b.sorts && a.groups == b.groups && a.loose == b.loose && a.order == b.order && a.since == b.since && a.min_size == b.min_size &&
           a.max_size == b.max_size && same(a.needle, b.needle);
}

bool matches(const Sky& sky, u32 i, const Query& q) {
    const Thing& t = sky.thing[i];
    if (q.sorts ? !(q.sorts >> static_cast<u32>(t.sort) & 1) : (t.sort == Sort::Part || t.app)) return false;
    if ((t.groups & q.groups) != q.groups) return false;
    if (q.loose && !t.loose) return false;
    if (q.since && t.time < q.since) return false;
    if (q.min_size && t.size < q.min_size) return false;
    if (q.max_size && t.size > q.max_size) return false;
    const char* name = sky.name(i);
    for (const char* p = q.needle; *p;) {
        while (*p == ' ') ++p;
        u32 n = 0;
        while (p[n] && p[n] != ' ') ++n;
        if (n && !holds_loosely(name, p, n)) return false;
        p += n;
    }
    return true;
}

namespace {

int by_name(const char* a, const char* b) {
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return static_cast<int>(static_cast<u8>(lower(*a))) - static_cast<int>(static_cast<u8>(lower(*b)));
}

bool before(const Sky& sky, Order order, u32 a, u32 b) {
    const Thing& x = sky.thing[a];
    const Thing& y = sky.thing[b];
    switch (order) {
        case Order::Newest: if (x.time != y.time) return x.time > y.time; break;
        case Order::Oldest: if (x.time != y.time) return x.time < y.time; break;
        case Order::Biggest: if (x.size != y.size) return x.size > y.size; break;
        case Order::Smallest: if (x.size != y.size) return x.size < y.size; break;
        case Order::Name: break;
    }
    const int c = by_name(sky.name(a), sky.name(b));
    return c ? c < 0 : a < b;
}

void sink_down(const Sky& sky, Order order, u32* v, u32 at, u32 n) {
    for (;;) {
        u32 child = at * 2 + 1;
        if (child >= n) return;
        if (child + 1 < n && before(sky, order, v[child], v[child + 1])) ++child;
        if (!before(sky, order, v[at], v[child])) return;
        const u32 t = v[at];
        v[at] = v[child];
        v[child] = t;
        at = child;
    }
}

}

u32 choose(const Sky& sky, const Query& q, u32* out) {
    u32 n = 0;
    for (u32 i = 0; i < sky.count; ++i)
        if (matches(sky, i, q)) out[n++] = i;
    for (u32 i = n / 2; i-- > 0;) sink_down(sky, q.order, out, i, n);
    for (u32 end = n; end > 1; --end) {
        const u32 t = out[0];
        out[0] = out[end - 1];
        out[end - 1] = t;
        sink_down(sky, q.order, out, 0, end - 1);
    }
    return n;
}

void describe(const Sky& sky, const Query& q, Out& out) {
    const u32 start = out.n;
    if (q.min_size) out.add("big ");
    if (q.max_size) out.add("small ");
    if (q.loose) out.add("loose ");
    if (!q.sorts) out.add("things");
    bool first = true;
    for (u32 s = 0; s < static_cast<u32>(Sort::COUNT); ++s) {
        if (!(q.sorts >> s & 1)) continue;
        if (!first) out.add(" and ");
        out.add(SORTS[s].many);
        first = false;
    }
    if (!q.sorts && out.n == start + 6 && !q.groups && !q.needle[0] && !q.since) {
        out.n = start;
        out.s[start] = 0;
        out.add("everything");
    }
    first = true;
    for (u32 g = 0; g < sky.groups; ++g) {
        if (!(q.groups >> g & 1)) continue;
        out.add(first ? " in " : " and ").add(sky.group[g].name);
        first = false;
    }
    if (q.needle[0]) out.add(" named \xE2\x80\x9C").add(q.needle).add("\xE2\x80\x9D");
    if (q.since) out.add(", new");
    switch (q.order) {
        case Order::Newest: break;
        case Order::Oldest: out.add(", oldest first"); break;
        case Order::Biggest: out.add(", biggest first"); break;
        case Order::Smallest: out.add(", smallest first"); break;
        case Order::Name: out.add(", by name"); break;
    }
}

}
