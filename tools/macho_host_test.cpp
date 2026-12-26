#include <cosmos/macho.hpp>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <functional>
#include <map>
#include <string>
#include <vector>

using S = macho::Status;
using Bytes = std::vector<u8>;

static int g_failures = 0;

static void expect(bool cond, const char* what) {
    printf("%-90s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}

static u64 g_rng = 0x9E3779B97F4A7C15ull;
static u64 rnd() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return g_rng;
}

static void put32(Bytes& b, u32 v) { for (u32 i = 0; i < 4; ++i) b.push_back(static_cast<u8>(v >> (8 * i))); }
static void put64(Bytes& b, u64 v) { put32(b, static_cast<u32>(v)); put32(b, static_cast<u32>(v >> 32)); }
static void big32(Bytes& b, u32 v) { for (u32 i = 4; i-- > 0;) b.push_back(static_cast<u8>(v >> (8 * i))); }
static void set32(Bytes& b, u64 at, u32 v) { for (u32 i = 0; i < 4; ++i) b[at + i] = static_cast<u8>(v >> (8 * i)); }
static void set64(Bytes& b, u64 at, u64 v) { set32(b, at, static_cast<u32>(v)); set32(b, at + 4, static_cast<u32>(v >> 32)); }
static void put_name(Bytes& b, const char* name) { for (u32 i = 0; i < 16; ++i) b.push_back(static_cast<u8>(i < strlen(name) ? name[i] : 0)); }
static void put_text(Bytes& b, const std::string& s) { b.insert(b.end(), s.begin(), s.end()); b.push_back(0); }
static void put_number(Bytes& b, u64 v) {
    do {
        u8 part = v & 0x7F;
        v >>= 7;
        b.push_back(static_cast<u8>(part | (v ? 0x80 : 0)));
    } while (v);
}
static void put_signed(Bytes& b, i64 v) {
    for (;;) {
        u8 part = v & 0x7F;
        v >>= 7;
        bool last = (v == 0 && !(part & 0x40)) || (v == -1 && (part & 0x40));
        b.push_back(static_cast<u8>(part | (last ? 0 : 0x80)));
        if (last) return;
    }
}

constexpr u64 BASE = 0x100000000ull;
constexpr u32 TEXT_BYTES = 0x1000, DATA_AT = 0x1000, DATA_BYTES = 0x1000, LINK_AT = 0x2000;
constexpr u64 DATA = BASE + 0x1000, DATA_MEMORY = 0x2800, LINK = BASE + 0x4000;

struct Maker {
    u32 kind = macho::FILE_EXECUTE;
    u32 flags = macho::FLAG_PIE | macho::FLAG_DYLINK;
    std::vector<Bytes> command;
    Bytes link;

    void add(u32 type, const Bytes& body) {
        Bytes c;
        put32(c, type);
        put32(c, static_cast<u32>(8 + body.size() + 7) & ~7u);
        c.insert(c.end(), body.begin(), body.end());
        while (c.size() % 8) c.push_back(0);
        command.push_back(c);
    }
    struct Part {
        const char* name;
        u32 type;
        u64 address, bytes;
        u32 align;
    };
    void segment(const char* name, u64 address, u64 bytes, u64 offset, u64 file_bytes, u32 prot, const std::vector<Part>& parts = {}, u32 flag = 0) {
        Bytes b;
        put_name(b, name);
        put64(b, address);
        put64(b, bytes);
        put64(b, offset);
        put64(b, file_bytes);
        put32(b, prot);
        put32(b, prot);
        put32(b, static_cast<u32>(parts.size()));
        put32(b, flag);
        for (const Part& p : parts) {
            put_name(b, p.name);
            put_name(b, name);
            put64(b, p.address);
            put64(b, p.bytes);
            put32(b, 0);
            put32(b, p.align);
            put32(b, 0);
            put32(b, 0);
            put32(b, p.type);
            put32(b, 0);
            put32(b, 0);
            put32(b, 0);
        }
        add(0x19, b);
    }
    void library(u32 type, const char* name) {
        Bytes b;
        put32(b, 24);
        put32(b, 2);
        put32(b, 0x10000);
        put32(b, 0x10000);
        put_text(b, name);
        add(type, b);
    }
    void words(u32 type, const std::vector<u32>& w) {
        Bytes b;
        for (u32 v : w) put32(b, v);
        add(type, b);
    }
    macho::Range link_part(const Bytes& b) {
        macho::Range r{ LINK_AT + static_cast<u32>(link.size()), static_cast<u32>(b.size()) };
        link.insert(link.end(), b.begin(), b.end());
        while (link.size() % 8) link.push_back(0);
        return r;
    }
    Bytes file() const {
        Bytes f;
        u32 bytes = 0;
        for (const Bytes& c : command) bytes += static_cast<u32>(c.size());
        for (u32 v : { macho::MAGIC_64, macho::CPU_X86_64, 3u, kind, static_cast<u32>(command.size()), bytes, flags, 0u }) put32(f, v);
        for (const Bytes& c : command) f.insert(f.end(), c.begin(), c.end());
        f.resize(LINK_AT);
        f.insert(f.end(), link.begin(), link.end());
        return f;
    }
};

static Maker frame(u32 kind = macho::FILE_EXECUTE, u32 link_bytes = 0x800) {
    Maker m;
    m.kind = kind;
    if (kind == macho::FILE_EXECUTE) m.segment("__PAGEZERO", 0, BASE, 0, 0, 0);
    m.segment("__TEXT", BASE, TEXT_BYTES, 0, TEXT_BYTES, 5, { { "__text", 0, BASE + 0xF00, 0x100, 4 }, { "__init_offsets", 0x16, BASE + 0xE00, 8, 2 } });
    m.segment("__DATA", DATA, DATA_MEMORY, DATA_AT, DATA_BYTES, 3,
              { { "__mod_init_func", 9, DATA, 16, 3 }, { "__mod_term_func", 10, DATA + 16, 8, 3 }, { "__thread_vars", 0x13, DATA + 24, 48, 3 }, { "__thread_data", 0x11, DATA + 72, 8, 3 }, { "__thread_bss", 0x12, DATA + 80, 24, 5 } }, 0x10);
    m.segment("__LINKEDIT", LINK, 0x1000, LINK_AT, link_bytes, 1);
    return m;
}

static void finish(Maker& m) {
    m.library(0xC, "/usr/lib/libSystem.B.dylib");
    m.library(0x80000018u, "@rpath/libweak.dylib");
    m.library(0x8000001Fu, "@loader_path/libre.dylib");
    Bytes r;
    put32(r, 12);
    put_text(r, "@executable_path/../lib");
    m.add(0x8000001Cu, r);
    m.words(0x32, { 1, 0xD0000, 0xD0000, 0 });
    if (m.kind == macho::FILE_EXECUTE) m.words(0x80000028u, { 0xF10, 0, 0x100000, 0 });
    else m.library(0xD, "/lib/me.dylib");
}

struct Place {
    u64 address;
    std::string name;
    i64 addend;
    i32 ordinal;
    bool weak;

    bool operator==(const Place&) const = default;
};

static Maker with_info(std::vector<u64>* rebases, std::vector<Place>* binds, u32 kind = macho::FILE_EXECUTE) {
    Maker m = frame(kind);
    u8 data = kind == macho::FILE_EXECUTE ? 2 : 1;
    Bytes r, b, l;
    u64 at = 0;
    r.push_back(0x11);
    r.push_back(0x20 | data);
    put_number(r, 0);
    auto rebase = [&] {
        if (rebases) rebases->push_back(DATA + at);
    };
    for (u32 i = 0; i < 6; ++i) {
        u32 n = 1 + rnd() % 5, gap = static_cast<u32>(rnd() % 6) * 8;
        switch (rnd() % 6) {
            case 0:
                r.push_back(static_cast<u8>(0x50 | n));
                for (; n; --n, at += 8) rebase();
                break;
            case 1:
                r.push_back(0x60);
                put_number(r, n);
                for (; n; --n, at += 8) rebase();
                break;
            case 2:
                r.push_back(0x70);
                put_number(r, gap);
                rebase();
                at += 8 + gap;
                break;
            case 3:
                r.push_back(0x80);
                put_number(r, n);
                put_number(r, gap);
                for (; n; --n, at += 8 + gap) rebase();
                break;
            case 4:
                r.push_back(0x30);
                put_number(r, gap);
                at += gap;
                break;
            default:
                r.push_back(static_cast<u8>(0x40 | n));
                at += n * 8;
        }
    }
    r.push_back(0);
    Place now{ 0, "", 0, 0, false };
    at = 0x800;
    b.push_back(0x51);
    b.push_back(0x70 | data);
    put_number(b, at);
    auto bind = [&] {
        now.address = DATA + at;
        if (binds) binds->push_back(now);
    };
    for (u32 i = 0; i < 6; ++i) {
        now.name = "_name" + std::to_string(rnd() % 100);
        now.weak = rnd() & 1;
        b.push_back(static_cast<u8>(0x40 | now.weak));
        put_text(b, now.name);
        switch (rnd() % 3) {
            case 0:
                now.ordinal = static_cast<i32>(rnd() % 4);
                b.push_back(static_cast<u8>(0x10 | now.ordinal));
                break;
            case 1:
                now.ordinal = static_cast<i32>(rnd() % 4);
                b.push_back(0x20);
                put_number(b, static_cast<u64>(now.ordinal));
                break;
            default:
                now.ordinal = -static_cast<i32>(rnd() % 4);
                b.push_back(static_cast<u8>(0x30 | (now.ordinal & 0xF)));
        }
        now.addend = static_cast<i64>(rnd()) >> (rnd() % 64);
        b.push_back(0x60);
        put_signed(b, now.addend);
        u32 n = 1 + rnd() % 4, gap = static_cast<u32>(rnd() % 6) * 8;
        switch (rnd() % 4) {
            case 0:
                b.push_back(0x90);
                bind();
                at += 8;
                break;
            case 1:
                b.push_back(0xA0);
                put_number(b, gap);
                bind();
                at += 8 + gap;
                break;
            case 2:
                b.push_back(static_cast<u8>(0xB0 | gap / 8));
                bind();
                at += 8 + gap;
                break;
            default:
                b.push_back(0xC0);
                put_number(b, n);
                put_number(b, gap);
                for (; n; --n, at += 8 + gap) bind();
        }
        if (rnd() % 3 == 0) {
            u64 back = at - 0x800;
            b.push_back(0x80);
            put_number(b, 0ull - back);
            at -= back;
            b.push_back(0x80);
            put_number(b, back + 16);
            at += back + 16;
        }
    }
    b.push_back(0);
    for (u32 i = 0; i < 2; ++i) {
        l.push_back(0x70 | data);
        put_number(l, 0x400 + i * 8);
        l.push_back(0x11);
        l.push_back(0x40);
        put_text(l, "_lazy");
        l.push_back(0x90);
        l.push_back(0);
    }
    macho::Range rr = m.link_part(r), rb = m.link_part(b), rl = m.link_part(l);
    m.words(0x80000022u, { rr.offset, rr.bytes, rb.offset, rb.bytes, 0, 0, rl.offset, rl.bytes, 0, 0 });
    finish(m);
    m.link.resize(0x800);
    return m;
}

struct Symbol {
    std::string name;
    u64 flags, value, other;
    std::string from;
};

static Bytes trie_of(const std::vector<Symbol>& all) {
    struct Node {
        Bytes terminal;
        std::vector<std::pair<std::string, u32>> next;
        u32 at = 0;
    };
    std::vector<Node> nodes(1);
    for (const Symbol& s : all) {
        u32 here = 0;
        std::string rest = s.name;
        while (!rest.empty()) {
            bool found = false;
            for (u32 i = 0; i < nodes[here].next.size(); ++i) {
                std::string edge = nodes[here].next[i].first;
                u32 same = 0;
                while (same < edge.size() && same < rest.size() && edge[same] == rest[same]) ++same;
                if (!same) continue;
                if (same < edge.size()) {
                    nodes.push_back({});
                    u32 middle = static_cast<u32>(nodes.size() - 1);
                    nodes[middle].next.push_back({ edge.substr(same), nodes[here].next[i].second });
                    nodes[here].next[i] = { edge.substr(0, same), middle };
                }
                here = nodes[here].next[i].second;
                rest = rest.substr(same);
                found = true;
                break;
            }
            if (found) continue;
            nodes.push_back({});
            nodes[here].next.push_back({ rest, static_cast<u32>(nodes.size() - 1) });
            here = static_cast<u32>(nodes.size() - 1);
            rest.clear();
        }
        Bytes t;
        put_number(t, s.flags);
        put_number(t, s.value);
        if (s.flags & macho::EXPORT_REEXPORT) put_text(t, s.from);
        else if (s.flags & macho::EXPORT_RESOLVER) put_number(t, s.other);
        nodes[here].terminal = t;
    }
    Bytes out;
    for (u32 round = 0; round < 8; ++round) {
        out.clear();
        for (Node& n : nodes) {
            n.at = static_cast<u32>(out.size());
            put_number(out, n.terminal.size());
            out.insert(out.end(), n.terminal.begin(), n.terminal.end());
            out.push_back(static_cast<u8>(n.next.size()));
            for (auto& [edge, to] : n.next) {
                put_text(out, edge);
                put_number(out, nodes[to].at);
            }
        }
    }
    return out;
}

struct ChainPlan {
    std::vector<u64> address;
    std::vector<macho::Link> link;
    std::vector<Place> import;
};

static Maker with_chains(u32 format, u32 pointer, u32 page, ChainPlan* plan, Bytes* contents, u32 kind = macho::FILE_EXECUTE) {
    Maker m = frame(kind);
    u32 data = kind == macho::FILE_EXECUTE ? 2 : 1, segments = data + 2;
    Bytes names{ 0 }, imports;
    u32 count = 3 + rnd() % 5;
    for (u32 i = 0; i < count; ++i) {
        Place p{ 0, "_import" + std::to_string(i), format == 1 ? 0 : static_cast<i64>(static_cast<i32>(rnd())), static_cast<i32>(rnd() % 7) - 3, (rnd() & 1) != 0 };
        if (format == 3) p.addend = static_cast<i64>(rnd());
        u32 at = static_cast<u32>(names.size());
        put_text(names, p.name);
        if (format == 3) {
            put64(imports, (static_cast<u64>(p.ordinal) & 0xFFFF) | static_cast<u64>(p.weak) << 16 | static_cast<u64>(at) << 32);
            put64(imports, static_cast<u64>(p.addend));
        } else {
            put32(imports, (static_cast<u32>(p.ordinal) & 0xFF) | static_cast<u32>(p.weak) << 8 | at << 9);
            if (format == 2) put32(imports, static_cast<u32>(p.addend));
        }
        plan->import.push_back(p);
    }
    contents->assign(DATA_MEMORY, 0);
    Bytes starts;
    put32(starts, segments);
    for (u32 i = 0; i < segments; ++i) put32(starts, i == data ? 4 + segments * 4 : 0);
    u32 pages = static_cast<u32>((DATA_BYTES + page - 1) / page);
    put32(starts, 22 + pages * 2);
    starts.push_back(static_cast<u8>(page));
    starts.push_back(static_cast<u8>(page >> 8));
    starts.push_back(static_cast<u8>(pointer));
    starts.push_back(0);
    put64(starts, DATA - BASE);
    put32(starts, 0);
    starts.push_back(static_cast<u8>(pages));
    starts.push_back(0);
    u32 at = static_cast<u32>(rnd() % 20) * 4;
    starts.push_back(static_cast<u8>(at));
    starts.push_back(static_cast<u8>(at >> 8));
    for (;;) {
        u32 step = 2 + rnd() % 60;
        bool last = at + step * 4 + 8 > DATA_BYTES;
        macho::Link l{};
        l.address = DATA + at;
        l.bind = rnd() & 1;
        u64 raw = static_cast<u64>(last ? 0 : step) << 51;
        if (l.bind) {
            l.import = static_cast<u32>(rnd() % count);
            l.addend = static_cast<i64>(rnd() & 0xFF);
            raw |= 1ull << 63 | static_cast<u64>(l.addend) << 24 | l.import;
        } else {
            u64 offset = rnd() % 0x4000, top = rnd() & 0xFF;
            l.target = BASE + offset;
            raw |= (pointer == macho::CHAIN_OFFSET ? offset : l.target) | top << 36;
            l.target |= top << 56;
        }
        for (u32 i = 0; i < 8; ++i) (*contents)[at + i] = static_cast<u8>(raw >> (8 * i));
        plan->link.push_back(l);
        if (last) break;
        at += step * 4;
    }
    while (starts.size() % 8) starts.push_back(0);
    Bytes all;
    u32 imports_at = 32 + static_cast<u32>(starts.size()), names_at = imports_at + static_cast<u32>(imports.size());
    for (u32 v : { 0u, 32u, imports_at, names_at, count, format, 0u, 0u }) put32(all, v);
    all.insert(all.end(), starts.begin(), starts.end());
    all.insert(all.end(), imports.begin(), imports.end());
    all.insert(all.end(), names.begin(), names.end());
    macho::Range c = m.link_part(all), t = m.link_part(trie_of({ { "_one", 0, 0x10, 0, "" }, { "_only", 4, 0x20, 0, "" }, { "_onl", 8, 1, 0, "_other" }, { "_on", 16, 0x30, 0x40, "" } }));
    m.words(0x80000034u, { c.offset, c.bytes });
    m.words(0x80000033u, { t.offset, t.bytes });
    finish(m);
    m.link.resize(0x800);
    return m;
}

struct Opened {
    macho::Slice slice;
    macho::Header header;
    macho::Image image;
    u8* commands = nullptr;
    u8* file = nullptr;
    u64 bytes = 0;

    explicit Opened(const Bytes& f) : file(static_cast<u8*>(malloc(f.size() ? f.size() : 1))), bytes(f.size()) {
        if (!f.empty()) memcpy(file, f.data(), f.size());
        u32 have = static_cast<u32>(f.size() < macho::FAT_HEAD_BYTES ? f.size() : macho::FAT_HEAD_BYTES);
        u8* head = static_cast<u8*>(malloc(have ? have : 1));
        memcpy(head, file, have);
        slice = macho::find_slice(head, have, f.size());
        free(head);
        image.status = slice.status;
        if (slice.status != S::Ok) return;
        u64 left = f.size() - slice.offset;
        u8 first[macho::HEADER_BYTES];
        u64 got = left < sizeof(first) ? left : sizeof(first);
        memcpy(first, file + slice.offset, got);
        header = macho::parse_header(first, got, slice.bytes);
        image.status = header.status;
        if (header.status != S::Ok) return;
        commands = static_cast<u8*>(malloc(header.command_bytes ? header.command_bytes : 1));
        memcpy(commands, file + slice.offset + macho::HEADER_BYTES, header.command_bytes);
        macho::parse_commands(header, commands, slice.bytes, image);
    }
    Opened(const Opened&) = delete;
    ~Opened() {
        free(commands);
        free(file);
    }
    S status() const { return image.status; }
    u8* part(const macho::Range& r) const {
        u8* p = static_cast<u8*>(malloc(r.bytes ? r.bytes : 1));
        memcpy(p, file + slice.offset + r.offset, r.bytes);
        return p;
    }
};

static bool sound(const Opened& o) {
    const macho::Image& m = o.image;
    if (m.segments == 0 || m.segments > macho::MAX_SEGMENTS || m.low >= m.high || m.span() > macho::MAX_SPAN || m.dylibs > macho::MAX_DYLIBS || m.rpaths > macho::MAX_RPATHS || m.specials > macho::MAX_SPECIAL) return false;
    auto inside = [&](const char* s) {
        const u8* p = reinterpret_cast<const u8*>(s);
        return p >= o.commands && p < o.commands + o.header.command_bytes && p + strlen(s) < o.commands + o.header.command_bytes && *s;
    };
    for (u32 i = 0; i < m.segments; ++i) {
        const macho::Segment& s = m.segment[i];
        if (s.offset > o.slice.bytes || s.file_bytes > o.slice.bytes - s.offset) return false;
        if (!s.mapped) continue;
        if (s.address % macho::PAGE || s.address < m.low || s.end_page() > m.high || s.end_page() <= s.address || s.file_bytes > s.bytes || (s.prot & 6) == 6) return false;
        for (u32 k = 0; k < i; ++k)
            if (m.segment[k].mapped && m.segment[k].address < s.end_page() && s.address < m.segment[k].end_page()) return false;
    }
    for (u32 i = 0; i < m.dylibs; ++i)
        if (!inside(m.dylib[i].name)) return false;
    for (u32 i = 0; i < m.rpaths; ++i)
        if (!inside(m.rpath[i])) return false;
    if (m.install_name && !inside(m.install_name)) return false;
    for (u32 i = 0; i < m.specials; ++i) {
        const macho::Special& x = m.special[i];
        if (x.align > 14 || !macho::segment_of(m, x.address, x.bytes)) return false;
    }
    for (const macho::Range& r : { m.rebase, m.bind, m.weak_bind, m.lazy_bind, m.exports, m.chains })
        if (r.bytes && static_cast<u64>(r.offset) + r.bytes > o.slice.bytes) return false;
    if (m.kind != macho::FILE_EXECUTE) return m.start == macho::Start::None;
    const macho::Segment* code = macho::segment_of(m, m.entry, 1);
    return m.start != macho::Start::None && code && (code->prot & macho::PROT_EXECUTE);
}

static bool may_write(const macho::Image& m, u64 address) {
    const macho::Segment* s = macho::segment_of(m, address, 8);
    return s && !(s->prot & macho::PROT_EXECUTE);
}

struct Walk {
    bool safe = true;
    u32 good = 0;
};

static void walk(const Opened& o, Walk& w) {
    const macho::Image& m = o.image;
    static char spoiled[8];
    u64 names = 0;
    auto fine = [&](u64 address) {
        w.safe = w.safe && may_write(m, address);
        return true;
    };
    u8* p = o.part(m.rebase);
    w.good += macho::each_rebase(m, p, m.rebase.bytes, fine) == S::Ok;
    free(p);
    const macho::Range binds[] = { m.bind, m.weak_bind, m.lazy_bind };
    const macho::BindKind kinds[] = { macho::BindKind::Now, macho::BindKind::Weak, macho::BindKind::Lazy };
    for (u32 i = 0; i < 3; ++i) {
        p = o.part(binds[i]);
        w.good += macho::each_bind(m, p, binds[i].bytes, kinds[i], [&](const macho::Bind& b) {
            names += strlen(b.name);
            w.safe = w.safe && b.ordinal >= -3 && b.ordinal <= static_cast<i32>(m.dylibs);
            return fine(b.address);
        }) == S::Ok;
        free(p);
    }
    if (m.chains.bytes) {
        p = o.part(m.chains);
        macho::Chains c = macho::open_chains(m, p, m.chains.bytes);
        macho::Import x;
        for (u32 i = 0; i < c.imports && c.status == S::Ok; ++i)
            if (macho::chain_import(m, c, i, &x)) names += strlen(x.name);
        w.safe = w.safe && !macho::chain_import(m, c, c.imports, &x);
        u32 budget = 200000;
        std::map<u64, u64> memory;
        w.good += macho::each_link(
                      m, c,
                      [&](u64 address) {
                          const macho::Segment* s = macho::segment_of(m, address, 8);
                          w.safe = w.safe && s;
                          u64 v = 0, at = s ? address - s->address : 0;
                          for (u32 i = 0; s && i < 8; ++i)
                              if (at + i < s->file_bytes) v |= static_cast<u64>(o.file[o.slice.offset + s->offset + at + i]) << (8 * i);
                          return v;
                      },
                      [&](const macho::Link& l) {
                          w.safe = w.safe && (!l.bind || l.import < c.imports);
                          return fine(l.address) && --budget;
                      }) == S::Ok;
        free(p);
    }
    p = o.part(m.exports);
    for (const char* name : { "_one", "_onl", "_on", "_main", "", "_extra_total", "_x" }) {
        macho::Export e;
        if (macho::find_export(p, m.exports.bytes, name, &e) == S::Ok && e.found && e.name) names += strlen(e.name);
    }
    free(p);
    spoiled[names % 8] = 1;
}

static bool same(const macho::Link& a, const macho::Link& b) { return a.address == b.address && a.bind == b.bind && a.target == b.target && a.import == b.import && a.addend == b.addend; }

static void good_files() {
    std::vector<u64> r;
    std::vector<Place> b;
    Opened o(with_info(&r, &b).file());
    const macho::Image& m = o.image;
    expect(o.status() == S::Ok && sound(o) && m.low == BASE && m.high == LINK + 0x1000 && m.slides && m.entry == BASE + 0xF10 && m.stack == 0x100000 && m.start == macho::Start::Main, "a program gives its addresses, entry and stack");
    expect(m.segments == 4 && !m.segment[0].mapped && m.segment[2].bytes == DATA_MEMORY && m.segment[2].file_bytes == DATA_BYTES && m.segment[2].fixed_later && m.link_edit == 3, "its segments are read");
    expect(m.dylibs == 3 && !strcmp(m.dylib[1].name, "@rpath/libweak.dylib") && m.dylib[1].weak && m.dylib[2].reexport && m.rpaths == 1 && !strcmp(m.rpath[0], "@executable_path/../lib"), "its libraries and search paths are read");
    bool sections = m.specials == 6;
    const macho::Section kinds[] = { macho::Section::InitializerOffsets, macho::Section::Initializers, macho::Section::Terminators, macho::Section::ThreadVariables, macho::Section::ThreadData, macho::Section::ThreadZero };
    for (u32 i = 0; sections && i < 6; ++i) sections = m.special[i].kind == kinds[i];
    expect(sections && m.special[3].address == DATA + 24 && m.special[3].bytes == 48 && m.special[5].align == 5, "its start-up, exit and thread sections are read");

    std::vector<u64> none;
    std::vector<Place> nobody;
    Opened lib(with_info(&none, &nobody, macho::FILE_DYLIB).file());
    expect(lib.status() == S::Ok && sound(lib) && lib.image.slides && lib.image.install_name && !strcmp(lib.image.install_name, "/lib/me.dylib") && lib.image.entry == 0, "a library gives its own name and no entry");

    bool lists = true, chains = true;
    for (u32 round = 0; round < 3000; ++round) {
        std::vector<u64> want, got;
        std::vector<Place> want_bind, got_bind;
        u32 lazy = 0;
        Opened f(with_info(&want, &want_bind, round & 1 ? macho::FILE_DYLIB : macho::FILE_EXECUTE).file());
        u8 *x = f.part(f.image.rebase), *y = f.part(f.image.bind), *z = f.part(f.image.lazy_bind);
        lists = lists && f.status() == S::Ok && macho::each_rebase(f.image, x, f.image.rebase.bytes, [&](u64 a) {
            got.push_back(a);
            return true;
        }) == S::Ok;
        lists = lists && macho::each_bind(f.image, y, f.image.bind.bytes, macho::BindKind::Now, [&](const macho::Bind& v) {
            got_bind.push_back({ v.address, v.name, v.addend, v.ordinal, v.weak_import });
            return true;
        }) == S::Ok;
        lists = lists && macho::each_bind(f.image, z, f.image.lazy_bind.bytes, macho::BindKind::Lazy, [&](const macho::Bind& v) {
            lists = lists && v.address == DATA + 0x400 + lazy++ * 8 && v.ordinal == 1;
            return true;
        }) == S::Ok;
        lists = lists && got == want && got_bind == want_bind && lazy == 2;
        free(x);
        free(y);
        free(z);

        ChainPlan plan;
        Bytes contents;
        u32 format = 1 + round % 3;
        Opened c(with_chains(format, round & 1 ? macho::CHAIN_OFFSET : macho::CHAIN_ADDRESS, round & 2 ? 0x1000 : 0x4000, &plan, &contents, round & 4 ? macho::FILE_DYLIB : macho::FILE_EXECUTE).file());
        x = c.part(c.image.chains);
        macho::Chains open = macho::open_chains(c.image, x, c.image.chains.bytes);
        std::vector<macho::Link> links;
        S e = macho::each_link(
            c.image, open, [&](u64 a) { return macho::get64(contents.data() + (a - DATA)); },
            [&](const macho::Link& l) {
                links.push_back(l);
                return true;
            });
        bool right = c.status() == S::Ok && sound(c) && open.status == S::Ok && e == S::Ok && links.size() == plan.link.size() && open.imports == plan.import.size();
        for (u32 i = 0; right && i < links.size(); ++i) right = same(links[i], plan.link[i]);
        for (u32 i = 0; right && i < open.imports; ++i) {
            macho::Import v;
            right = macho::chain_import(c.image, open, i, &v) && plan.import[i].name == v.name && plan.import[i].addend == v.addend && plan.import[i].ordinal == v.ordinal && plan.import[i].weak == v.weak_import;
        }
        chains = chains && right;
        free(x);
    }
    expect(lists, "3000 random rebase and bind lists give exactly the places that were written");
    expect(chains, "3000 random fixup chains give exactly the links and imports that were written");

    bool names = true;
    for (u32 round = 0; round < 2000; ++round) {
        std::map<std::string, Symbol> all;
        for (u32 i = 0; i < 12; ++i) {
            Symbol s{ "_", static_cast<u64>(rnd() % 3), rnd() >> (rnd() % 64), 0, "" };
            for (u32 n = rnd() % 6; n; --n) s.name += "abc"[rnd() % 3];
            if (rnd() % 4 == 0) {
                s.flags |= macho::EXPORT_REEXPORT;
                s.value = rnd() % 4;
                if (rnd() & 1) s.from = "_elsewhere";
            } else if (rnd() % 4 == 0) {
                s.flags |= macho::EXPORT_RESOLVER;
                s.other = rnd() % 5000;
            }
            all[s.name] = s;
        }
        std::vector<Symbol> list;
        for (auto& [n, s] : all) list.push_back(s);
        Bytes t = trie_of(list);
        for (u32 i = 0; i < 40; ++i) {
            std::string name = "_";
            for (u32 n = rnd() % 7; n; --n) name += "abc"[rnd() % 3];
            macho::Export e;
            S got = macho::find_export(t.data(), t.size(), name.c_str(), &e);
            auto at = all.find(name);
            names = names && got == S::Ok && e.found == (at != all.end());
            if (!names || !e.found) continue;
            const Symbol& s = at->second;
            names = e.flags == s.flags;
            if (s.flags & macho::EXPORT_REEXPORT) names = names && e.ordinal == s.value && (s.from.empty() ? name : s.from) == e.name;
            else names = names && e.offset == (s.flags & macho::EXPORT_RESOLVER ? s.other : s.value);
        }
    }
    expect(names, "80000 names are looked up in random export lists");
}

static Bytes fat(const Bytes& inner, bool wide, u32 cpu = macho::CPU_X86_64) {
    Bytes f;
    big32(f, wide ? macho::FAT_MAGIC_64 : macho::FAT_MAGIC);
    big32(f, 2);
    auto entry = [&](u32 machine, u32 offset, u32 bytes) {
        big32(f, machine);
        big32(f, 3);
        if (wide) big32(f, 0);
        big32(f, offset);
        if (wide) big32(f, 0);
        big32(f, bytes);
        big32(f, 12);
        if (wide) big32(f, 0);
    };
    entry(0x0100000C, 0x1000, 0x100);
    entry(cpu, 0x2000, static_cast<u32>(inner.size()));
    f.resize(0x2000);
    f.insert(f.end(), inner.begin(), inner.end());
    return f;
}

static S status_of(const Bytes& f) { return Opened(f).status(); }

static u64 command_at(const Bytes& f, u32 type, u32 skip = 0) {
    u64 at = macho::HEADER_BYTES;
    for (u32 i = 0; i < macho::get32(&f[16]); ++i, at += macho::get32(&f[at + 4]))
        if (macho::get32(&f[at]) == type && skip-- == 0) return at;
    abort();
}

static void bad_files() {
    const Bytes good = with_info(nullptr, nullptr).file();
    auto edited = [&](std::function<void(Bytes&)> f) {
        Bytes b = good;
        f(b);
        return status_of(b);
    };
    auto made = [&](std::function<void(Maker&)> f, bool finished = true) {
        Maker m = frame();
        f(m);
        if (finished) finish(m);
        m.link.resize(0x800);
        return status_of(m.file());
    };
    const u64 text = command_at(good, 0x19, 1), data = command_at(good, 0x19, 2), link = command_at(good, 0x19, 3), main = command_at(good, 0x80000028u), info = command_at(good, 0x80000022u), lib = command_at(good, 0xC);
    expect(status_of(good) == S::Ok, "the file the refusals start from is accepted");
    for (bool wide : { false, true }) {
        Opened o(fat(good, wide));
        expect(o.status() == S::Ok && o.slice.offset == 0x2000 && sound(o), "a universal file is read at its x86-64 part");
        expect(status_of(fat(good, wide, 7)) == S::NoSlice, "a universal file without an x86-64 part");
        Bytes f = fat(good, wide);
        f.resize(f.size() - 1);
        expect(status_of(f) == S::BadSlice, "a universal file whose part leaves the file");
    }
    Bytes tiny = fat(good, false);
    tiny[8 + 20 + 14] = 0;
    tiny[8 + 20 + 15] = 31;
    expect(status_of(tiny) == S::BadSlice, "a universal file whose part is smaller than a header");
    expect(made([](Maker& m) { m.segment("__LOW", BASE - 0x1000, 0x1000, 0, 0, 1); }) == S::NoHeaderSegment, "a segment below the file's header");
    const u8 java[] = { 0xCA, 0xFE, 0xBA, 0xBE, 0, 0, 0, 52 };
    expect(!macho::looks_like(java, 8), "a Java class file is not taken for a universal file");
    expect(status_of({}) == S::TooShort && status_of(Bytes(good.begin(), good.begin() + 20)) == S::TooShort, "an empty or tiny file");
    expect(edited([](Bytes& b) { b[0] = 'M'; }) == S::NotMachO, "a file of another kind");
    expect(edited([](Bytes& b) { set32(b, 0, macho::MAGIC_32); }) == S::ThirtyTwoBit, "a 32-bit program");
    expect(edited([](Bytes& b) { set32(b, 4, 0x0100000C); }) == S::WrongMachine, "a program for ARM");
    expect(edited([](Bytes& b) { set32(b, 12, 1); }) == S::WrongKind, "an object file");
    expect(edited([](Bytes& b) { set32(b, 20, 0x100000); }) == S::BadCommands, "a command table larger than the limit");
    expect(edited([](Bytes& b) { set32(b, 16, macho::get32(&b[16]) + 1); }) == S::BadCommands, "more commands than their bytes hold");
    expect(edited([&](Bytes& b) { set32(b, text + 4, 4); }) == S::BadCommands, "a command smaller than its own header");
    expect(edited([&](Bytes& b) { set32(b, text + 64, 3); }) == S::BadSegment, "a section count that does not fit the command");
    expect(edited([&](Bytes& b) { set64(b, data + 24, DATA + 1); }) == S::BadSegment, "a segment that does not start on a page");
    expect(edited([&](Bytes& b) { set64(b, data + 32, ~0ull - 0xFFF); }) == S::BadSegment, "a segment that wraps around");
    expect(edited([&](Bytes& b) { set64(b, data + 48, DATA_MEMORY + 1); }) == S::BadSegment, "a segment with more file bytes than memory");
    expect(edited([&](Bytes& b) { set64(b, data + 40, b.size()); }) == S::SegmentOutsideFile, "a segment outside the file");
    expect(edited([&](Bytes& b) { set32(b, data + 60, 7); }) == S::WritableCode, "a segment that is writable and executable");
    expect(edited([&](Bytes& b) { set64(b, data + 24, BASE); }) == S::SegmentsOverlap, "segments that overlap");
    expect(edited([&](Bytes& b) { set64(b, text + 40, 0x1000); }) == S::NoHeaderSegment, "no segment that holds the file's header");
    expect(edited([&](Bytes& b) { b[link + 8] = 'x'; }) == S::NoLinkEdit, "link information without its segment");
    expect(edited([&](Bytes& b) { set32(b, info + 8, 0x100); }) == S::BadLinkEdit, "link information outside its segment");
    expect(edited([&](Bytes& b) { set32(b, info + 12, 0xFFFFFFFF); }) == S::BadLinkEdit, "link information longer than its segment");
    expect(edited([&](Bytes& b) { set64(b, main + 8, TEXT_BYTES); }) == S::BadEntry, "an entry outside the code");
    expect(edited([&](Bytes& b) { set32(b, main, 0x7F); }) == S::NoEntry, "a program without an entry");
    expect(edited([&](Bytes& b) { set32(b, lib + 8, 4); }) == S::BadDylib && edited([&](Bytes& b) { set32(b, lib + 8, 0x1000); }) == S::BadDylib && edited([&](Bytes& b) { b[lib + 24] = 0; }) == S::BadDylib, "a library name outside its command, or empty");
    expect(edited([&](Bytes& b) { set32(b, 24, macho::FLAG_PIE); }) == S::StaticProgram, "a program that does not use the loader");
    expect(edited([&](Bytes& b) { set64(b, data + 72 + 40, 0x10000); }) == S::BadSection, "a section outside its segment");
    expect(edited([&](Bytes& b) { set32(b, data + 72 + 52, 40); }) == S::BadSection, "a section with an absurd alignment");
    expect(edited([&](Bytes& b) { set64(b, data + 72 + 40, 12); }) == S::BadSection, "a start-up section that is not whole pointers");
    expect(made([](Maker& m) { m.command.erase(m.command.begin()); m.segment("__PAGEZERO", 0, BASE, 0, 0, 0, { { "__init", 9, 0x1000, 8, 3 } }); }) == S::BadSection, "a start-up section in the unmapped first pages");
    expect(made([](Maker& m) { for (u32 i = 0; i < macho::MAX_SEGMENTS; ++i) m.segment("__X", BASE + 0x100000 + i * 0x1000, 0x1000, 0, 0, 1); }) == S::TooManySegments, "too many segments");
    expect(made([](Maker& m) { for (u32 i = 0; i < macho::MAX_DYLIBS; ++i) m.library(0xC, "/x"); }) == S::TooManyDylibs, "too many libraries");
    expect(made([](Maker& m) { for (u32 i = 0; i < macho::MAX_RPATHS; ++i) m.words(0x8000001Cu, { 12, 'x', 0 }); }) == S::TooManyRpaths, "too many search paths");
    expect(made([](Maker& m) { m.words(0x8000001Cu, { 200, 'x', 0 }); }) == S::BadRpath, "a search path outside its command");
    expect(made([](Maker& m) { m.words(0x2C, { 0x1000, 0x1000, 1, 0 }); }) == S::Encrypted, "an encrypted program");
    expect(made([](Maker& m) { m.words(0x32, { 2, 0, 0, 0 }); }) == S::WrongPlatform && made([](Maker& m) { m.words(0x25, { 0, 0 }); }) == S::WrongPlatform, "a program for iOS");
    expect(made([](Maker& m) { m.segment("__FAR", BASE + macho::MAX_SPAN, 0x1000, 0, 0, 1); }) == S::BadSegment, "a program spread over too much memory");
    expect(made([](Maker& m) { m.words(5, { 4, 41 }); }, false) == S::BadEntry, "a damaged thread state");
    std::vector<u32> thread{ 4, 42 };
    thread.resize(44);
    thread[2 + 32] = static_cast<u32>(BASE + 0xF20);
    thread[2 + 33] = static_cast<u32>((BASE + 0xF20) >> 32);
    Maker old = frame();
    old.words(5, thread);
    Opened o(old.file().size() ? [&] { old.link.resize(0x800); return old.file(); }() : Bytes{});
    expect(o.status() == S::Ok && o.image.start == macho::Start::Thread && o.image.entry == BASE + 0xF20, "an old program starts at its thread's address");

    Opened plain(good);
    const macho::Image& m = plain.image;
    auto rebase = [&](Bytes b) { return macho::each_rebase(m, b.data(), b.size(), [](u64) { return true; }); };
    auto bind = [&](Bytes b) { return macho::each_bind(m, b.data(), b.size(), macho::BindKind::Now, [](const macho::Bind&) { return true; }); };
    expect(rebase({ 0x11, 0x22, 0, 0x51, 0 }) == S::Ok && rebase({ 0x11, 0x21, 0, 0x51, 0 }) == S::BadRebase && rebase({ 0x11, 0x29, 0, 0x51, 0 }) == S::BadRebase && rebase({ 0x11, 0x51, 0 }) == S::BadRebase, "a rebase in code, in no segment, or before one is chosen");
    expect(rebase({ 0x11, 0x22, 0xF9, 0x4F, 0x51, 0 }) == S::BadRebase && rebase({ 0x11, 0x22, 0xF8, 0x4F, 0x51, 0 }) == S::Ok, "a rebase of the last whole word, and one byte past it");
    auto repeated = [](Bytes b, u64 times, u64 gap) {
        put_number(b, times);
        put_number(b, gap);
        b.push_back(0);
        return b;
    };
    expect(rebase({ 0x11, 0x20, 0, 0x51, 0 }) == S::BadRebase, "a rebase in the unmapped first pages");
    expect(rebase({ 0x11, 0x22, 0, 0x30, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 2, 0x51, 0 }) == S::BadRebase && rebase({ 0x11, 0x22, 0, 0x30, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0, 0x51, 0 }) == S::BadRebase,
           "a number whose lost bits would make it look small");
    expect(rebase(repeated({ 0x11, 0x22, 0, 0x80 }, 1ull << 60, ~7ull)) == S::BadRebase && bind(repeated({ 0x11, 0x40, 'a', 0, 0x72, 0, 0xC0 }, 1ull << 60, ~7ull)) == S::BadBind, "a place fixed over and over without end");
    expect(rebase({ 0x12, 0x22, 0, 0x51, 0 }) == S::BadRebase && rebase({ 0x11, 0x22, 0, 0xF0, 0 }) == S::BadRebase && rebase({ 0x11, 0x22, 0x80 }) == S::BadRebase, "a rebase of an unknown kind, an unknown step, or cut short");
    expect(rebase({ 0x11, 0x22, 0, 0x60, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0 }) == S::BadRebase && rebase({ 0x11, 0x22, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x02, 0x51, 0 }) == S::BadRebase, "a rebase repeated without end, and a number over 64 bits");
    expect(bind({ 0x11, 0x40, 'a', 0, 0x72, 0, 0x90, 0 }) == S::Ok && bind({ 0x11, 0x72, 0, 0x90, 0 }) == S::BadBind && bind({ 0x14, 0x40, 'a', 0, 0x72, 0, 0x90, 0 }) == S::BadBind, "a bind without a name, or from a library that is not listed");
    expect(bind({ 0x11, 0x40, 'a', 0, 0x71, 0, 0x90, 0 }) == S::BadBind && bind({ 0x11, 0x40, 'a' }) == S::BadBind && bind({ 0x3C, 0x40, 'a', 0, 0x72, 0, 0x90, 0 }) == S::BadBind, "a bind in code, one cut short, or with an unknown special library");
    macho::Export e;
    const Bytes loop{ 0, 1, 'a', 0, 0 }, wild{ 0, 1, 'a', 0, 0x70 }, cut{ 0, 1, 'a' }, big{ 0x20, 0 };
    std::vector<Symbol> deep;
    for (u32 n = 1; n <= 200; ++n) deep.push_back({ std::string(n, 'a'), 0, n, 0, "" });
    const Bytes tall = trie_of(deep), over{ 5, 0x80 }, far{ 4, 8, 0x41, 'x', 0, 0 };
    expect(macho::find_export(tall.data(), tall.size(), std::string(200, 'a').c_str(), &e) == S::Ok && e.found && e.offset == 200, "an export 200 steps down its list");
    expect(macho::find_export(over.data(), over.size(), "", &e) == S::BadTrie && macho::find_export(far.data(), far.size(), "", &e) == S::BadTrie, "an export cut short, or passed on from a library that cannot be listed");
    expect(macho::find_export(loop.data(), loop.size(), std::string(5000, 'a').c_str(), &e) == S::BadTrie && !e.found, "an export list that loops");
    expect(macho::find_export(wild.data(), wild.size(), "a", &e) == S::BadTrie && macho::find_export(cut.data(), cut.size(), "a", &e) == S::BadTrie && macho::find_export(big.data(), big.size(), "a", &e) == S::BadTrie && macho::find_export(big.data(), 0, "a", &e) == S::BadTrie, "an export list that points outside itself");

    ChainPlan plan;
    Bytes contents;
    Opened chained(with_chains(1, macho::CHAIN_OFFSET, 0x4000, &plan, &contents).file());
    u8* kept = chained.part(chained.image.chains);
    u32 n = chained.image.chains.bytes, starts = 32 + 4 + 4 * 4;
    auto chain = [&](u32 at, u32 v, u32 width) {
        Bytes copy(kept, kept + n);
        for (u32 i = 0; i < width; ++i) copy[at + i] = static_cast<u8>(v >> (8 * i));
        macho::Chains c = macho::open_chains(chained.image, copy.data(), n);
        return macho::each_link(chained.image, c, [&](u64 a) { return macho::get64(contents.data() + (a - DATA)); }, [](const macho::Link&) { return true; });
    };
    expect(chain(0, 0, 4) == S::Ok && chain(0, 1, 4) == S::BadChain && chain(20, 4, 4) == S::UnknownChain && chain(24, 1, 4) == S::UnknownChain, "a fixup table with an unknown version, import form or compression");
    expect(chain(4, n, 4) == S::BadChain && chain(8, n + 1, 4) == S::BadChain && chain(12, n + 1, 4) == S::BadChain && chain(16, 0x40000000, 4) == S::BadChain && chain(32, 5, 4) == S::BadChain, "a fixup table whose parts leave it");
    expect(chain(starts + 6, 1, 2) == S::UnknownChain && chain(starts + 4, 0x2000, 2) == S::BadChain && chain(starts + 8, 0, 4) == S::BadChain && chain(starts + 20, 900, 2) == S::BadChain, "a segment's fixups with an unknown form, page size, place or length");
    expect(chain(starts + 22, 0x3FFC, 2) == S::BadChain && chain(starts + 22, 0x8001, 2) == S::UnknownChain && chain(starts + 22, 0xFFFF, 2) == S::Ok && chain(16, 0, 4) == S::BadChain, "a chain that starts outside its segment, or uses an import that is not listed");
    auto told = [&](std::function<void(Bytes&)> f) {
        Bytes copy(kept, kept + n);
        f(copy);
        macho::Chains c = macho::open_chains(chained.image, copy.data(), n);
        return macho::each_link(chained.image, c, [&](u64 a) { return macho::get64(contents.data() + (a - DATA)); }, [](const macho::Link&) { return true; });
    };
    expect(told([&](Bytes& b) { b[starts + 4] = 0, b[starts + 5] = 0x10, b[starts + 22] = 0, b[starts + 23] = 0x11; }) == S::BadChain, "a chain that starts outside its page");
    expect(told([&](Bytes& b) { set32(b, 32 + 4 + 2 * 4, n - 32 - 10); }) == S::BadChain, "a segment's fixups cut short by the end of the table");
    expect(told([&](Bytes& b) {
        std::fill(b.begin() + starts + 22, b.end(), 0xFF);
        b[starts + 20] = 0xFF;
        b[starts + 21] = 0x0F;
    }) == S::BadChain, "a segment's fixups with more pages than their table holds");
    free(kept);
}

static void damage(const std::vector<Bytes>& real) {
    const u64 interesting[] = { 0, 1, 0xFFF, 0x1000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7FFFFFFFF000ull, 0x800000000000ull, 0x7FFFFFFFFFFFFFFFull, 0x8000000000000000ull, ~0ull, ~0xFFFull };
    u32 accepted = 0, refused = 0;
    bool ok = true;
    Walk w;
    auto round = [&](Bytes f, u64 first, u64 last) {
        u32 edits = 1 + rnd() % 4;
        for (u32 e = 0; e < edits; ++e) {
            bool table = rnd() & 1;
            u64 low = table ? first : first + 32 + macho::get32(&f[first + 20]), high = table ? first + 32 + macho::get32(&f[first + 20]) : last;
            if (low >= high || high > f.size()) continue;
            u64 at = low + rnd() % (high - low);
            u32 what = rnd() % 4;
            if (what < 2) f[at] = static_cast<u8>(rnd());
            else if (what == 2 && (at & ~7ull) + 8 <= f.size()) set64(f, at & ~7ull, interesting[rnd() % (sizeof(interesting) / 8)]);
            else if ((at & ~3ull) + 4 <= f.size()) set32(f, at & ~3ull, static_cast<u32>(rnd() % 0x3000));
        }
        Opened o(f);
        if (o.status() != S::Ok) {
            ++refused;
            return;
        }
        ++accepted;
        if (ok && !sound(o)) ok = false;
        walk(o, w);
    };
    for (u32 i = 0; i < 60000; ++i) {
        ChainPlan plan;
        Bytes contents, f;
        if (i & 1) {
            f = with_info(nullptr, nullptr, i & 2 ? macho::FILE_DYLIB : macho::FILE_EXECUTE).file();
        } else {
            f = with_chains(1 + i % 3, i & 4 ? macho::CHAIN_OFFSET : macho::CHAIN_ADDRESS, i & 8 ? 0x1000 : 0x4000, &plan, &contents, i & 2 ? macho::FILE_DYLIB : macho::FILE_EXECUTE).file();
            std::copy(contents.begin(), contents.begin() + DATA_BYTES, f.begin() + DATA_AT);
        }
        round(f, 0, LINK_AT + 0x300);
    }
    expect(ok && w.safe && accepted > 10000 && refused > 10000 && w.good > 1000, "60000 damaged files are refused or stay inside their own memory");
    for (const Bytes& f : real) {
        macho::Slice s = macho::find_slice(f.data(), f.size() < 4096 ? f.size() : 4096, f.size());
        if (s.status != S::Ok) continue;
        for (u32 i = 0; i < 1500; ++i) round(f, s.offset, f.size());
    }
    if (!real.empty()) expect(ok && w.safe, "so are damaged copies of real programs");
}

static Bytes real_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        expect(false, path);
        return {};
    }
    fseek(f, 0, SEEK_END);
    Bytes b(static_cast<u64>(ftell(f)));
    rewind(f);
    if (fread(b.data(), 1, b.size(), f) != b.size()) abort();
    fclose(f);
    Opened o(b);
    bool foreign = strstr(path, "/arm") != nullptr;
    printf("%s: %s, %u segments, %u libraries, span %llx\n", path, macho::status_text(o.status()), o.image.segments, o.image.dylibs, static_cast<unsigned long long>(o.image.span()));
    Walk w;
    if (o.status() == S::Ok) walk(o, w);
    expect(foreign ? o.status() == S::WrongMachine : o.status() == S::Ok && sound(o) && w.safe && w.good == (o.image.chains.bytes ? 5u : 4u), path);
    return b;
}

int main(int argc, char** argv) {
    good_files();
    bad_files();
    std::vector<Bytes> real;
    for (int i = 1; i < argc; ++i) real.push_back(real_file(argv[i]));
    damage(real);
    printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
