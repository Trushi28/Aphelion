#pragma once
#include <cosmos/types.hpp>

namespace elf {

constexpr u64 PAGE = 4096;
constexpr u32 HEADER_BYTES = 64;
constexpr u32 PHENT_BYTES = 56;
constexpr u32 NARROW_HEADER_BYTES = 52;
constexpr u32 NARROW_PHENT_BYTES = 32;
constexpr u32 MAX_PROGRAM_HEADERS = 64;
constexpr u32 MAX_TABLE_BYTES = PHENT_BYTES * MAX_PROGRAM_HEADERS;
constexpr u32 MAX_SEGMENTS = 16;
constexpr u32 MAX_INTERPRETER = 256;
constexpr u64 LOWEST_ADDRESS = 0x10000;
constexpr u64 USER_LIMIT = 0x0000800000000000ull;
constexpr u64 NARROW_LIMIT = 0x00000000FFFFE000ull;
constexpr u64 MAX_SPAN = 1ull << 30;

constexpr u16 TYPE_EXEC = 2;
constexpr u16 TYPE_DYN = 3;
constexpr u16 MACHINE_I386 = 3;
constexpr u16 MACHINE_X86_64 = 62;
constexpr u8 OSABI_NONE = 0;
constexpr u8 OSABI_LINUX = 3;

constexpr u32 PT_LOAD = 1;
constexpr u32 PT_INTERP = 3;
constexpr u32 PT_GNU_STACK = 0x6474E551;
constexpr u32 PF_X = 1;
constexpr u32 PF_W = 2;
constexpr u32 PF_R = 4;

constexpr u32 PROT_READ = 1;
constexpr u32 PROT_WRITE = 2;
constexpr u32 PROT_EXEC = 4;

enum class Status : u8 {
    Ok,
    TooSmall,
    NotElf,
    NotLittleEndian,
    BadVersion,
    OtherSystem,
    OtherMachine,
    NotAProgram,
    BadProgramHeaders,
    TooManySegments,
    NoSegments,
    SegmentOutsideFile,
    BadSegmentSize,
    BadSegmentAddress,
    BadSegmentOffset,
    SegmentOrder,
    SharedPage,
    WritableCode,
    TooLarge,
    BadInterpreter,
    BadEntry,
};

constexpr const char* status_text(Status s) {
    switch (s) {
        case Status::Ok: return "ok";
        case Status::TooSmall: return "the file is too short";
        case Status::NotElf: return "not an ELF file";
        case Status::NotLittleEndian: return "not little-endian";
        case Status::BadVersion: return "unknown ELF version";
        case Status::OtherSystem: return "made for another system";
        case Status::OtherMachine: return "made for another processor";
        case Status::NotAProgram: return "not a program or library";
        case Status::BadProgramHeaders: return "the program headers are damaged";
        case Status::TooManySegments: return "too many segments";
        case Status::NoSegments: return "nothing to load";
        case Status::SegmentOutsideFile: return "a segment lies outside the file";
        case Status::BadSegmentSize: return "a segment is smaller in memory than in the file";
        case Status::BadSegmentAddress: return "a segment lies outside the address range of a program";
        case Status::BadSegmentOffset: return "a segment's place in the file does not match its address";
        case Status::SegmentOrder: return "the segments overlap or are out of order";
        case Status::SharedPage: return "two segments share a page";
        case Status::WritableCode: return "a segment is both writable and executable";
        case Status::TooLarge: return "the program is too large";
        case Status::BadInterpreter: return "the loader's name is damaged";
        case Status::BadEntry: return "the entry point is not in code";
    }
    return "unknown";
}

struct Header {
    Status status;
    bool narrow;
    u16 type;
    u16 count;
    u64 entry;
    u64 table;
};

struct Segment {
    u64 offset;
    u64 address;
    u64 file_bytes;
    u64 memory_bytes;
    u32 prot;

    constexpr u64 first_page() const { return address & ~(PAGE - 1); }
    constexpr u64 end_page() const { return (address + memory_bytes + PAGE - 1) & ~(PAGE - 1); }
};

struct Image {
    Status status;
    bool narrow;
    bool fixed;
    bool executable_stack;
    u32 segments;
    u32 header_count;
    u64 entry;
    u64 low;
    u64 high;
    u64 headers_at;
    u64 interpreter_offset;
    u32 interpreter_bytes;
    Segment segment[MAX_SEGMENTS];

    constexpr u64 span() const { return high - low; }
};

constexpr u16 rd16(const u8* p) { return static_cast<u16>(p[0] | (p[1] << 8)); }
constexpr u32 rd32(const u8* p) { return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) | (static_cast<u32>(p[3]) << 24); }
constexpr u64 rd64(const u8* p) { return rd32(p) | (static_cast<u64>(rd32(p + 4)) << 32); }

constexpr bool range_ok(u64 offset, u64 bytes, u64 total) { return offset <= total && bytes <= total - offset; }

constexpr bool looks_like(const u8* p, u64 have) { return have >= 4 && p[0] == 0x7F && p[1] == 'E' && p[2] == 'L' && p[3] == 'F'; }

constexpr u32 entry_bytes(const Header& h) { return h.narrow ? NARROW_PHENT_BYTES : PHENT_BYTES; }
constexpr u32 table_bytes(const Header& h) { return static_cast<u32>(h.count) * entry_bytes(h); }

constexpr Header parse_header(const u8* p, u64 have, u64 file_bytes) {
    Header h{};
    auto fail = [&](Status s) {
        h.status = s;
        return h;
    };
    if (!looks_like(p, have)) return fail(have < 4 ? Status::TooSmall : Status::NotElf);
    if (have < 20) return fail(Status::TooSmall);
    if (p[5] != 1) return fail(Status::NotLittleEndian);
    u16 machine = rd16(p + 18);
    if (p[4] != 1 && p[4] != 2) return fail(Status::NotElf);
    h.narrow = p[4] == 1;
    if (machine != (h.narrow ? MACHINE_I386 : MACHINE_X86_64)) return fail(Status::OtherMachine);
    const u32 header_bytes = h.narrow ? NARROW_HEADER_BYTES : HEADER_BYTES;
    if (have < header_bytes || file_bytes < header_bytes) return fail(Status::TooSmall);
    if (p[6] != 1 || rd32(p + 20) != 1) return fail(Status::BadVersion);
    if (p[7] != OSABI_NONE && p[7] != OSABI_LINUX) return fail(Status::OtherSystem);
    h.type = rd16(p + 16);
    if (h.type != TYPE_EXEC && h.type != TYPE_DYN) return fail(Status::NotAProgram);
    h.entry = h.narrow ? rd32(p + 24) : rd64(p + 24);
    h.table = h.narrow ? rd32(p + 28) : rd64(p + 32);
    h.count = rd16(p + (h.narrow ? 44 : 56));
    if (rd16(p + (h.narrow ? 42 : 54)) != entry_bytes(h) || h.count == 0 || h.count > MAX_PROGRAM_HEADERS || (h.table & (h.narrow ? 3 : 7)) != 0 || h.table < header_bytes) return fail(Status::BadProgramHeaders);
    if (!range_ok(h.table, table_bytes(h), file_bytes)) return fail(Status::BadProgramHeaders);
    h.status = Status::Ok;
    return h;
}

struct Entry {
    u32 type;
    u32 flags;
    u64 offset;
    u64 address;
    u64 file_bytes;
    u64 memory_bytes;
};

constexpr Entry entry_at(const Header& h, const u8* table, u32 index) {
    const u8* p = table + index * entry_bytes(h);
    if (h.narrow) return { rd32(p), rd32(p + 24), rd32(p + 4), rd32(p + 8), rd32(p + 16), rd32(p + 20) };
    return { rd32(p), rd32(p + 4), rd64(p + 8), rd64(p + 16), rd64(p + 32), rd64(p + 40) };
}

constexpr u32 prot_of(u32 flags) {
    return ((flags & (PF_R | PF_W | PF_X)) ? PROT_READ : 0u) | ((flags & PF_W) ? PROT_WRITE : 0u) | ((flags & PF_X) ? PROT_EXEC : 0u);
}

constexpr Status add_segment(Image* image, const Entry& e, u64 file_bytes) {
    Segment s{ e.offset, e.address, e.file_bytes, e.memory_bytes, prot_of(e.flags) };
    const u64 limit = image->narrow ? NARROW_LIMIT : USER_LIMIT;
    if (s.file_bytes > s.memory_bytes) return Status::BadSegmentSize;
    if (s.memory_bytes == 0) return Status::Ok;
    if (image->segments == MAX_SEGMENTS) return Status::TooManySegments;
    if (!range_ok(s.offset, s.file_bytes, file_bytes)) return Status::SegmentOutsideFile;
    if ((s.prot & PROT_WRITE) && (s.prot & PROT_EXEC)) return Status::WritableCode;
    u64 floor = image->fixed ? LOWEST_ADDRESS : 0;
    if (s.address < floor || s.address >= limit - PAGE || s.memory_bytes > limit - PAGE - s.address) return Status::BadSegmentAddress;
    if (s.file_bytes != 0 && ((s.offset ^ s.address) & (PAGE - 1)) != 0) return Status::BadSegmentOffset;
    if (image->segments != 0) {
        const Segment& before = image->segment[image->segments - 1];
        if (s.address < before.address + before.memory_bytes) return Status::SegmentOrder;
        if (s.first_page() < before.end_page()) return Status::SharedPage;
    }
    image->segment[image->segments++] = s;
    return Status::Ok;
}

constexpr Image parse_segments(const Header& h, const u8* table, u64 file_bytes) {
    Image image{};
    auto fail = [&](Status s) {
        image.status = s;
        return image;
    };
    if (h.status != Status::Ok) return fail(h.status);
    image.narrow = h.narrow;
    image.fixed = h.type == TYPE_EXEC;
    image.entry = h.entry;
    image.header_count = h.count;
    bool interpreter = false;
    for (u32 i = 0; i < h.count; ++i) {
        const Entry e = entry_at(h, table, i);
        if (e.type == PT_LOAD) {
            Status s = add_segment(&image, e, file_bytes);
            if (s != Status::Ok) return fail(s);
        } else if (e.type == PT_INTERP) {
            if (interpreter || e.file_bytes < 2 || e.file_bytes > MAX_INTERPRETER || !range_ok(e.offset, e.file_bytes, file_bytes)) return fail(Status::BadInterpreter);
            interpreter = true;
            image.interpreter_offset = e.offset;
            image.interpreter_bytes = static_cast<u32>(e.file_bytes);
        } else if (e.type == PT_GNU_STACK) {
            image.executable_stack = (e.flags & PF_X) != 0;
        }
    }
    if (image.segments == 0) return fail(Status::NoSegments);
    image.low = image.segment[0].first_page();
    image.high = image.segment[image.segments - 1].end_page();
    if (image.span() > MAX_SPAN) return fail(Status::TooLarge);
    bool in_code = false;
    for (u32 i = 0; i < image.segments; ++i) {
        const Segment& s = image.segment[i];
        if ((s.prot & PROT_EXEC) && image.entry >= s.address && image.entry - s.address < s.file_bytes) in_code = true;
        if (image.headers_at == 0 && h.table >= s.offset && range_ok(h.table - s.offset, table_bytes(h), s.file_bytes)) image.headers_at = s.address + (h.table - s.offset);
    }
    if (!in_code) return fail(Status::BadEntry);
    image.status = Status::Ok;
    return image;
}

constexpr bool interpreter_ok(const char* name, u32 bytes) {
    if (bytes < 2 || bytes > MAX_INTERPRETER || name[bytes - 1] != 0) return false;
    for (u32 i = 0; i + 1 < bytes; ++i)
        if (name[i] == 0) return false;
    return true;
}

}
