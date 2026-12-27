#include <cosmos/elf.hpp>
#include <stdio.h>
#include <stdlib.h>

using S = elf::Status;

struct Bytes {
    u8* p = nullptr;
    u32 n = 0;

    explicit Bytes(u32 size) : p(static_cast<u8*>(calloc(size ? size : 1, 1))), n(size) {}
    Bytes(const u8* from, u32 size) : p(static_cast<u8*>(malloc(size ? size : 1))), n(size) { __builtin_memcpy(p, from, size); }
    Bytes(const Bytes& o) : Bytes(o.p, o.n) {}
    Bytes& operator=(const Bytes& o) {
        if (this == &o) return *this;
        free(p);
        n = o.n;
        p = static_cast<u8*>(malloc(n ? n : 1));
        __builtin_memcpy(p, o.p, n);
        return *this;
    }
    ~Bytes() { free(p); }
    u8& operator[](u32 i) { return p[i]; }
};

static int g_failures = 0;

static void expect(bool cond, const char* what) {
    printf("%-78s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}

static void w16(u8* p, u32 v) { p[0] = static_cast<u8>(v); p[1] = static_cast<u8>(v >> 8); }
static void w32(u8* p, u32 v) { w16(p, v); w16(p + 2, v >> 16); }
static void w64(u8* p, u64 v) { w32(p, static_cast<u32>(v)); w32(p + 4, static_cast<u32>(v >> 32)); }

static u64 g_rng = 0x9E3779B97F4A7C15ull;
static u64 rnd() {
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 7;
    g_rng ^= g_rng << 17;
    return g_rng;
}

constexpr u32 FILE_BYTES = 0x3000;
constexpr u32 PH = 64;
static bool g_narrow = false;

static u32 entry_bytes() { return g_narrow ? 32 : 56; }

static void put(Bytes& f, u32 at, u64 value, u32 width) {
    if (g_narrow) {
        if (width == 8) width = 4;
        if (at >= PH) {
            static const u32 moved[] = { 0, 24, 4, 0, 8, 0, 12, 0, 16, 0, 20, 0, 28, 0 };
            at = PH + (at - PH) / 56 * 32 + moved[(at - PH) % 56 / 4];
        } else if (at >= 32) {
            at = at == 32 ? 28 : at - 12;
        }
    }
    for (u32 i = 0; i < width; ++i) f[at + i] = static_cast<u8>(value >> (8 * i));
}

static void segment(Bytes& f, u32 index, u32 type, u32 flags, u64 offset, u64 address, u64 file_bytes, u64 memory_bytes) {
    const u32 p = PH + index * 56;
    put(f, p, type, 4);
    put(f, p + 4, flags, 4);
    put(f, p + 8, offset, 8);
    put(f, p + 16, address, 8);
    put(f, p + 24, address, 8);
    put(f, p + 32, file_bytes, 8);
    put(f, p + 40, memory_bytes, 8);
    put(f, p + 48, 0x1000, 8);
}

static Bytes program(bool fixed = true) {
    Bytes f(FILE_BYTES);
    u64 base = fixed ? 0x400000 : 0;
    __builtin_memcpy(f.p, "\x7F" "ELF\x02\x01\x01", 7);
    if (g_narrow) f[4] = 1;
    put(f, 16, fixed ? 2 : 3, 2);
    put(f, 18, g_narrow ? 3 : 62, 2);
    put(f, 20, 1, 4);
    put(f, 24, base + 0x1010, 8);
    put(f, 32, PH, 8);
    put(f, 52, g_narrow ? 52 : 64, 2);
    put(f, 54, entry_bytes(), 2);
    put(f, 56, 5, 2);
    segment(f, 0, elf::PT_LOAD, 4, 0, base, 0x300, 0x300);
    segment(f, 1, elf::PT_LOAD, 5, 0x1000, base + 0x1000, 0x800, 0x800);
    segment(f, 2, elf::PT_LOAD, 6, 0x1F00, base + 0x2F00, 0x200, 0x5000);
    segment(f, 3, elf::PT_INTERP, 4, 0x200, base + 0x200, 9, 9);
    segment(f, 4, elf::PT_GNU_STACK, 6, 0, 0, 0, 0);
    __builtin_memcpy(&f[0x200], "/lib/ld.", 9);
    return f;
}

static elf::Image parse(const Bytes& f) {
    Bytes head(f.p, f.n < 64 ? f.n : 64);
    elf::Header h = elf::parse_header(head.p, head.n, f.n);
    if (h.status != S::Ok) {
        elf::Image bad{};
        bad.status = h.status;
        return bad;
    }
    if (h.table + elf::table_bytes(h) > f.n) abort();
    Bytes table(f.p + h.table, elf::table_bytes(h));
    return elf::parse_segments(h, table.p, f.n);
}

static void good_files() {
    elf::Image i = parse(program());
    expect(i.status == S::Ok && i.fixed && i.segments == 3 && i.header_count == 5, "a program at a fixed address parses");
    expect(i.low == 0x400000 && i.high == 0x408000 && i.span() == 0x8000, "its span covers every segment in whole pages");
    expect(i.entry == 0x401010 && i.headers_at == 0x400040 && !i.executable_stack, "entry point, header address and stack flag");
    expect(i.segment[0].prot == elf::PROT_READ && i.segment[1].prot == (elf::PROT_READ | elf::PROT_EXEC) && i.segment[2].prot == (elf::PROT_READ | elf::PROT_WRITE), "the protection of each segment");
    expect(i.interpreter_offset == 0x200 && i.interpreter_bytes == 9 && elf::interpreter_ok("/lib/ld.", 9), "the name of its loader is found");
    i = parse(program(false));
    expect(i.status == S::Ok && !i.fixed && i.low == 0 && i.high == 0x8000 && i.headers_at == 0x40, "a program that can load anywhere parses");
    Bytes f = program();
    f[7] = elf::OSABI_LINUX;
    expect(parse(f).status == S::Ok, "a file marked for Linux is accepted");
    f = program();
    put(f, PH + 224 + 4, 7, 4);
    expect(parse(f).status == S::Ok && parse(f).executable_stack, "a request for an executable stack is reported");
    f = program();
    put(f, PH, 0x70000000, 4);
    expect(parse(f).status == S::Ok && parse(f).headers_at == 0, "headers outside every segment have no address");
    f = program();
    put(f, PH + 56 + 4, 1, 4);
    expect(parse(f).segment[1].prot == (elf::PROT_READ | elf::PROT_EXEC), "execute-only code is also readable, as on this processor");
    f = program();
    put(f, PH + 112 + 32, 0, 8);
    put(f, PH + 112 + 8, 0x123, 8);
    expect(parse(f).status == S::Ok, "the file offset of a segment without file content is not used");
    f = program();
    put(f, PH + 32, 0, 8);
    put(f, PH + 40, 0, 8);
    expect(parse(f).status == S::Ok && parse(f).segments == 2, "an empty segment is skipped");
}

static void bad_files() {
    struct Case { const char* what; u32 at; u64 value; u32 width; S want; };
    const Case cases[] = {
        { "no magic", 0, 0, 1, S::NotElf },
        { "a class that does not exist", 4, 3, 1, S::NotElf },
        { "big-endian", 5, 2, 1, S::NotLittleEndian },
        { "a bad identification version", 6, 0, 1, S::BadVersion },
        { "made for FreeBSD", 7, 9, 1, S::OtherSystem },
        { "an object file", 16, 1, 2, S::NotAProgram },
        { "a core dump", 16, 4, 2, S::NotAProgram },
        { "made for ARM", 18, 183, 2, S::OtherMachine },
        { "a bad file version", 20, 2, 4, S::BadVersion },
        { "an entry point in data", 24, 0x402F10, 8, S::BadEntry },
        { "an entry point behind the code", 24, 0x401800, 8, S::BadEntry },
        { "an entry point of zero", 24, 0, 8, S::BadEntry },
        { "headers behind the file", 32, FILE_BYTES, 8, S::BadProgramHeaders },
        { "a header offset that wraps", 32, ~7ull, 8, S::BadProgramHeaders },
        { "headers inside the file header", 32, 8, 8, S::BadProgramHeaders },
        { "headers at an odd offset", 32, 65, 8, S::BadProgramHeaders },
        { "a wrong header size", 54, 40, 2, S::BadProgramHeaders },
        { "no headers", 56, 0, 2, S::BadProgramHeaders },
        { "too many headers", 56, 65, 2, S::BadProgramHeaders },
        { "a segment outside the file", PH + 56 + 8, 0x2C00, 8, S::SegmentOutsideFile },
        { "a segment offset that wraps", PH + 56 + 8, ~0xFFFull, 8, S::SegmentOutsideFile },
        { "more bytes in the file than in memory", PH + 56 + 40, 0x700, 8, S::BadSegmentSize },
        { "writable code", PH + 56 + 4, 7, 4, S::WritableCode },
        { "a segment below the lowest address", PH + 16, 0xF000, 8, S::BadSegmentAddress },
        { "a segment in the kernel half", PH + 112 + 16, 0xFFFF800000002F00ull, 8, S::BadSegmentAddress },
        { "a segment that runs out of the address space", PH + 112 + 40, 0x7FFFFFFFFFFFull, 8, S::BadSegmentAddress },
        { "a size that wraps", PH + 112 + 40, ~0ull, 8, S::BadSegmentAddress },
        { "a segment that ends in the last page", PH + 112 + 16, g_narrow ? 0xFFFF9F00ull : 0x7FFFFFFFAF00ull, 8, S::BadSegmentAddress },
        { "an address that does not match its offset", PH + 56 + 16, 0x401100, 8, S::BadSegmentOffset },
        { "segments out of order", PH + 112 + 16, 0x3FFF00, 8, S::SegmentOrder },
        { "overlapping segments", PH + 56 + 40, 0x2000, 8, S::SegmentOrder },
        { "two segments in one page", PH + 56 + 40, 0x1E00, 8, S::SharedPage },
        { "a program larger than the limit", PH + 112 + 40, 1ull << 31, 8, S::TooLarge },
        { "a loader name outside the file", PH + 168 + 8, FILE_BYTES - 4, 8, S::BadInterpreter },
        { "an empty loader name", PH + 168 + 32, 1, 8, S::BadInterpreter },
        { "a loader name that is too long", PH + 168 + 32, 257, 8, S::BadInterpreter },
        { "two loader names", PH + 224, elf::PT_INTERP, 4, S::BadInterpreter },
    };
    for (const Case& c : cases) {
        Bytes f = program();
        put(f, c.at, c.value, c.width);
        S got = parse(f).status;
        expect(got == c.want, c.what);
        if (got != c.want) printf("    got: %s\n", elf::status_text(got));
    }
    Bytes f = program();
    f[4] = g_narrow ? 2 : 1;
    expect(parse(f).status == S::OtherMachine, "a file whose class and processor do not belong together");
    f = program();
    for (u32 i = 0; i < 3; ++i) put(f, PH + i * 56, 0x70000000, 4);
    expect(parse(f).status == S::NoSegments, "nothing to load");
    f = program(false);
    put(f, 56, 20, 2);
    for (u32 i = 0; i < 20; ++i) segment(f, i, elf::PT_LOAD, 5, 0, i * 0x1000, 0x1000, 0x1000);
    expect(parse(f).status == S::TooManySegments, "more segments than the limit");
    bool all = true;
    for (u32 n = 0; n < (g_narrow ? 52 : 64); ++n) {
        Bytes whole = program();
        Bytes cut(whole.p, n);
        S s = parse(cut).status;
        all = all && s != S::Ok;
    }
    expect(all, "a file cut off anywhere in its header is refused");
    expect(!elf::interpreter_ok("ab", 2) && !elf::interpreter_ok("a\0b", 4) && !elf::interpreter_ok("", 1), "loader names without an end or with a gap are refused");
    bool named = true;
    for (u32 i = 0; i <= static_cast<u32>(S::BadEntry); ++i) named = named && __builtin_strcmp(elf::status_text(static_cast<S>(i)), "unknown") != 0;
    expect(named && !__builtin_strcmp(elf::status_text(static_cast<S>(200)), "unknown"), "every status has a text");
}

static bool sound(const elf::Image& i, u64 file_bytes) {
    if (i.segments == 0 || i.segments > elf::MAX_SEGMENTS || i.low >= i.high || i.span() > elf::MAX_SPAN) return false;
    if (i.interpreter_bytes && (i.interpreter_bytes > elf::MAX_INTERPRETER || i.interpreter_offset + i.interpreter_bytes > file_bytes)) return false;
    u64 last = 0;
    for (u32 k = 0; k < i.segments; ++k) {
        const elf::Segment& s = i.segment[k];
        if (s.first_page() < last || s.first_page() < i.low || s.end_page() > i.high || s.end_page() <= s.first_page()) return false;
        if (s.file_bytes > s.memory_bytes || s.offset + s.file_bytes < s.offset || s.offset + s.file_bytes > file_bytes) return false;
        if (s.end_page() > (g_narrow ? elf::NARROW_LIMIT : elf::USER_LIMIT) || (i.fixed && s.first_page() < elf::LOWEST_ADDRESS)) return false;
        if ((s.prot & 6) == 6) return false;
        last = s.end_page();
    }
    return true;
}

static void damage() {
    const u64 interesting[] = { 0, 1, 0xFFF, 0x1000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x7FFFFFFFF000ull, 0x800000000000ull, 0x7FFFFFFFFFFFFFFFull, 0x8000000000000000ull, ~0ull, ~0xFFFull };
    u32 accepted = 0;
    bool ok = true;
    for (u32 round = 0; round < 400000; ++round) {
        Bytes f = program(rnd() & 1);
        u32 edits = 1 + rnd() % 4;
        for (u32 e = 0; e < edits; ++e) {
            u32 at = rnd() % (PH + 5 * entry_bytes());
            if (rnd() & 1) f[at] = static_cast<u8>(rnd());
            else if ((at & ~7u) + 8 <= PH + 5 * entry_bytes()) w64(&f[at & ~7u], interesting[rnd() % (sizeof(interesting) / 8)]);
        }
        elf::Image i = parse(f);
        if (i.status != S::Ok || i.narrow != g_narrow) continue;
        ++accepted;
        ok = ok && sound(i, f.n);
    }
    expect(ok && accepted > 1000, "400000 damaged files are refused or give a sound image");
}

static void real_file(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        expect(false, path);
        return;
    }
    fseek(f, 0, SEEK_END);
    Bytes bytes(static_cast<u32>(ftell(f)));
    rewind(f);
    if (fread(bytes.p, 1, bytes.n, f) != bytes.n) abort();
    fclose(f);
    elf::Image i = parse(bytes);
    printf("%s: %s, %u segments, span %llx\n", path, elf::status_text(i.status), i.segments, static_cast<unsigned long long>(i.span()));
    expect(i.status == S::Ok && i.narrow == g_narrow && sound(i, bytes.n), path);
}

int main(int argc, char** argv) {
    for (bool narrow = false;; narrow = true) {
        g_narrow = narrow;
        printf("%s\n", narrow ? "32-bit files" : "64-bit files");
        good_files();
        bad_files();
        damage();
        if (narrow) break;
    }
    for (int i = 1; i < argc; ++i) {
        g_narrow = argv[i][0] == '-';
        real_file(argv[i] + g_narrow);
    }
    printf(g_failures ? "%d FAILED\n" : "all passed\n", g_failures);
    return g_failures ? 1 : 0;
}
