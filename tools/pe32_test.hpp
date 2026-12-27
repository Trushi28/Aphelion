#pragma once

namespace narrow {

constexpr u32 PE_AT = 0x80, OPT = PE_AT + 24, DIRS = OPT + 96, SECTIONS = DIRS + 8 * 16;
constexpr u32 BYTES = 0x1000, IMAGE = 0x5000, BASE = 0x400000;
constexpr u32 TEXT = 0x400, RDATA = 0x600, DATA = 0xA00, RELOC = 0xC00;
constexpr u32 R = 0x2000 - RDATA, D = 0x3000 - DATA;
constexpr u32 NAMES = RDATA + 0x40, FIRST = RDATA + 0x60, TLS = RDATA + 0x180, CALLBACKS = RDATA + 0x1A0;

struct File {
    u8 b[BYTES];
};

static void text(u8* p, const char* s) {
    while (*s) *p++ = static_cast<u8>(*s++);
}

static void build(File* f) {
    u8* p = f->b;
    zero(p, BYTES);
    w16(p, 0x5A4D);
    w32(p + 0x3C, PE_AT);
    w32(p + PE_AT, 0x4550);
    w16(p + PE_AT + 4, 0x14C);
    w16(p + PE_AT + 6, 4);
    w16(p + PE_AT + 20, 224);
    w16(p + PE_AT + 22, 0x0102);
    u8* o = p + OPT;
    w16(o, 0x10B);
    w32(o + 16, 0x1000);
    w32(o + 24, 0xDEAD0000);
    w32(o + 28, BASE);
    w32(o + 32, 0x1000);
    w32(o + 36, 0x200);
    w32(o + 56, IMAGE);
    w32(o + 60, 0x400);
    w16(o + 68, 3);
    w16(o + 70, 0x0140);
    w32(o + 72, 0x200000);
    w32(o + 76, 0x1100);
    w32(o + 80, 0x120000);
    w32(o + 84, 0x1300);
    w32(o + 88, 0xFFFFFFFF);
    w32(o + 92, 16);
    const u32 dirs[][3] = { { 1, RDATA + R, 40 }, { 3, RDATA + R, 13 }, { 5, 0x4000, 24 }, { 9, TLS + R, 24 } };
    for (auto& d : dirs) {
        w32(p + DIRS + 8 * d[0], d[1]);
        w32(p + DIRS + 8 * d[0] + 4, d[2]);
    }
    const struct { const char* name; u32 bytes, rva, raw, at, flags; } s[] = {
        { ".text", 0x200, 0x1000, 0x200, TEXT, 0x60000020 }, { ".rdata", 0x400, 0x2000, 0x400, RDATA, 0x40000040 },
        { ".data", 0x300, 0x3000, 0x200, DATA, 0xC0000040 }, { ".reloc", 0x100, 0x4000, 0x200, RELOC, 0x42000040 } };
    for (u32 i = 0; i < 4; ++i) {
        u8* h = p + SECTIONS + 40 * i;
        text(h, s[i].name);
        w32(h + 8, s[i].bytes);
        w32(h + 12, s[i].rva);
        w32(h + 16, s[i].raw);
        w32(h + 20, s[i].at);
        w32(h + 36, s[i].flags);
    }
    w32(p + TEXT + 1, BASE + 0x3010);
    w32(p + DATA + 0x10, BASE + 0x1000);
    w32(p + RDATA, NAMES + R);
    w32(p + RDATA + 12, RDATA + 0x100 + R);
    w32(p + RDATA + 16, FIRST + R);
    text(p + RDATA + 0x100, "KERNEL32.dll");
    text(p + RDATA + 0x122, "ExitProcess");
    static const u32 lists[] = { NAMES, FIRST };
    for (u32 at : lists) {
        w32(p + at, RDATA + 0x120 + R);
        w32(p + at + 4, 0x80000007);
    }
    w32(p + TLS, BASE + 0x3100);
    w32(p + TLS + 4, BASE + 0x3120);
    w32(p + TLS + 8, BASE + 0x3040);
    w32(p + TLS + 12, BASE + CALLBACKS + R);
    w32(p + TLS + 16, 0x30);
    w32(p + TLS + 20, 0x300000);
    w32(p + CALLBACKS, BASE + 0x1080);
    w32(p + RELOC, 0x1000);
    w32(p + RELOC + 4, 12);
    w16(p + RELOC + 8, 0x3001);
    w32(p + RELOC + 12, 0x3000);
    w32(p + RELOC + 16, 12);
    w16(p + RELOC + 20, 0x3010);
}

struct Asked {
    u32 names = 0, ordinals = 0;
    u64 give = 0x7E001000;
};

static bool resolve(void* ctx, const char* dll, const char* name, u16 ordinal, u64* address) {
    Asked& a = *static_cast<Asked*>(ctx);
    if (name) a.names += text_eq(dll, "KERNEL32.dll") && text_eq(name, "ExitProcess");
    else a.ordinals += ordinal == 7;
    *address = a.give + (name ? 0 : 0x10);
    return true;
}

static S whole(const File& f, usize size, u64 at) {
    static pe::Image img;
    static u8 image[IMAGE + 0x100000];
    S st = pe::parse(f.b, size, &img, pe::MACHINE_I386);
    if (st != S::Ok) return st;
    if (img.size_of_image > sizeof(image)) return S::BadImageSize;
    st = pe::map(img, f.b, size, image, sizeof(image));
    if (st == S::Ok) st = pe::relocate(img, image, at);
    pe::ImportReport report;
    Asked asked;
    if (st == S::Ok) st = pe::bind_imports(img, image, resolve, &asked, &report);
    pe::Tls tls;
    if (st == S::Ok) st = pe::tls_info(img, image, at, &tls);
    return st;
}

static void tests() {
    static File f;
    static pe::Image img;
    static u8 image[IMAGE];
    build(&f);
    expect(pe::parse(f.b, BYTES, &img) == S::Pe32Unsupported, "pe32: the 64-bit host leaves it to the other one");
    expect(pe::parse(f.b, BYTES, &img, pe::MACHINE_I386) == S::Ok && img.narrow && img.image_base == BASE && img.entry_rva == 0x1000 && img.size_of_image == IMAGE && img.section_count == 4, "pe32: headers are read at their own offsets");
    expect(img.stack_reserve == 0x200000 && img.stack_commit == 0x1100 && img.heap_reserve == 0x120000 && img.heap_commit == 0x1300 && img.subsystem == 3 && img.directory_count == 16 && img.relocatable, "pe32: sizes of stack and heap are four bytes each");
    expect(pe::map(img, f.b, BYTES, image, IMAGE) == S::Ok && pe::relocate(img, image, 0x7F000000) == S::Ok && r32(image + 0x1001) == 0x7F003010 && r32(image + 0x3010) == 0x7F001000 && r32(image + 0x1005) == 0, "pe32: addresses of four bytes are moved, and nothing beside them");
    pe::ImportReport report;
    Asked asked;
    expect(pe::bind_imports(img, image, resolve, &asked, &report) == S::Ok && report.imports == 2 && asked.names == 2 && asked.ordinals == 2 && r32(image + FIRST + R) == 0x7E001000 && r32(image + FIRST + R + 4) == 0x7E001010 && r32(image + FIRST + R + 8) == 0, "pe32: imports by name and by number fill slots of four bytes");
    pe::Tls tls;
    (void)pe::map(img, f.b, BYTES, image, IMAGE);
    expect(pe::tls_info(img, image, BASE, &tls) == S::Ok && tls.present && tls.template_rva == 0x3100 && tls.template_bytes == 0x20 && tls.zero_fill == 0x30 && tls.index_rva == 0x3040 && tls.callback_count == 1 && tls.callbacks[0] == BASE + 0x1080 && tls.characteristics == 0x300000, "pe32: the thread data directory has 24 bytes");
    pe::Image big = img;
    big.size_of_image = 0x11000;
    expect(pe::relocate(big, image, 0xFFFF0000) == S::BadBase && pe::relocate(img, image, 1ull << 32) == S::BadBase, "pe32: an image is never moved past 4 GiB");
    static File high;
    high = f;
    w32(high.b + OPT + 28, 0xFFFF0000);
    expect(pe::parse(high.b, BYTES, &big, pe::MACHINE_I386) == S::Ok, "pe32: the last 64 KiB below 4 GiB are a base like any other");
    w32(high.b + OPT + 56, 0x11000);
    expect(pe::parse(high.b, BYTES, &big, pe::MACHINE_I386) == S::BadImageBase, "pe32: an image over the edge of 4 GiB is refused");

    const struct { const char* what; u32 at, value, bytes; S want; } cases[] = {
        { "a 64-bit machine is for the 64-bit host", PE_AT + 4, 0x8664, 2, S::Pe64Unsupported },
        { "another machine is refused", PE_AT + 4, 0x1C4, 2, S::BadMachine },
        { "a wide optional header is refused", OPT, 0x20B, 2, S::BadOptionalMagic },
        { "too short an optional header is refused", PE_AT + 20, 95, 2, S::BadOptionalSize },
        { "directories past the header are refused", PE_AT + 20, 223, 2, S::BadOptionalSize },
        { "a seventeenth directory is refused", OPT + 92, 17, 4, S::BadDirectoryCount },
        { "an unaligned base is refused", OPT + 28, 0x401000, 4, S::BadImageBase },
        { "a short thread directory is refused", DIRS + 8 * 9 + 4, 23, 4, S::BadDirectory },
        { "a relocation of eight bytes is refused", RELOC + 8, 0xA001, 2, S::BadRelocType },
        { "an import number with other bits is refused", NAMES + 4, 0x80010007, 4, S::BadImport },
        { "a name past the image is refused", NAMES, 0x7FFFFFF0, 4, S::BadImport },
        { "a slot that is not aligned is refused", RDATA + 16, FIRST + R + 2, 4, S::BadImport },
        { "a callback outside the code is refused", CALLBACKS, 0x7F003000, 4, S::BadTls },
    };
    for (const auto& c : cases) {
        static File x;
        x = f;
        if (c.bytes == 2) w16(x.b + c.at, c.value);
        else w32(x.b + c.at, c.value);
        const S got = whole(x, BYTES, 0x7F000000);
        char line[120];
        snprintf(line, sizeof(line), "pe32: %s", c.what);
        expect(got == c.want, line);
        if (got != c.want) printf("  got %s\n", pe::status_name(got));
    }

    u32 fine = 0, refused = 0, short_ok = 0;
    for (u32 round = 0; round < 60000; ++round) {
        static File x;
        x = f;
        const u32 hits = 1 + static_cast<u32>(rnd() % 4);
        for (u32 k = 0; k < hits; ++k) {
            static const u32 near[] = { PE_AT, OPT, DIRS, SECTIONS, RDATA, NAMES, FIRST, TLS, CALLBACKS, RELOC };
            const u32 at = near[rnd() % 10] + static_cast<u32>(rnd() % 160);
            static const u32 odd[] = { 0, 1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0xFFFF0000, 0x5000, 0x4FFF };
            if (rnd() % 3 == 0) w32(x.b + at, odd[rnd() % 8]);
            else x.b[at] = static_cast<u8>(rnd());
        }
        const S st = whole(x, BYTES, rnd() % 4 ? BASE : (rnd() % 0xFFFF) << 16);
        ++(st == S::Ok ? fine : refused);
    }
    for (u32 n = 0; n < BYTES; ++n) {
        u8* cut = static_cast<u8*>(malloc(n ? n : 1));
        copy(cut, f.b, n);
        static pe::Image half;
        short_ok += pe::parse(cut, n, &half, pe::MACHINE_I386) == S::Ok;
        free(cut);
    }
    printf("  %u read, %u refused\n", fine, refused);
    expect(fine > 1000 && refused > 10000, "pe32: sixty thousand damaged images are read or refused, and nothing outside is touched");
    expect(short_ok == BYTES - (RELOC + 0x200), "pe32: a file that is cut short is refused");

    const auto narrow = [](const u8* bytes, usize size) {
        return pe::narrow_program([&](u64 at, u8* to, usize n) {
            usize k = 0;
            for (; k < n && at + k < size; ++k) to[k] = bytes[at + k];
            return k;
        });
    };
    static File wide;
    wide = f;
    w16(wide.b + PE_AT + 4, pe::MACHINE_AMD64);
    static File far;
    far = f;
    w32(far.b + 60, 0xFFFFFFF0u);
    expect(narrow(f.b, BYTES) && !narrow(wide.b, BYTES) && !narrow(far.b, BYTES) && !narrow(f.b, PE_AT + 5) && !narrow(f.b, 63) && narrow(f.b, PE_AT + 6), "pe32: the first bytes tell which host a program needs");

    bool divided = true;
    for (u32 i = 0; i < 4000000; ++i) {
        const u64 edge[] = { 0, 1, 2, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, 0x100000000ull, 0x100000001ull, 0x7FFFFFFFFFFFFFFFull, 0x8000000000000000ull, ~0ull, ~0ull - 1 };
        const u64 a = i & 1 ? rnd() >> (rnd() % 64) : edge[rnd() % 12] + rnd() % 3 - 1;
        const u64 b = (i & 2 ? rnd() >> (rnd() % 64) : edge[rnd() % 12] + rnd() % 3 - 1) | (i & 4 ? 1 : 0);
        if (b == 0) continue;
        u64 left = 0;
        i64 rest = 0;
        divided = divided && wide32::divide(a, b, &left) == a / b && left == a % b;
        if (a == 0x8000000000000000ull && b == ~0ull) continue;
        divided = divided && wide32::divide_signed(static_cast<i64>(a), static_cast<i64>(b), &rest) == static_cast<i64>(a) / static_cast<i64>(b) && rest == static_cast<i64>(a) % static_cast<i64>(b);
    }
    expect(divided, "wide32: four million divisions by halves agree with whole ones");
}

}
