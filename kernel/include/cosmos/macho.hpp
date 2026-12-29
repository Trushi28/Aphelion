#pragma once
#include <cosmos/types.hpp>

namespace macho {

constexpr u32 MAGIC_64 = 0xFEEDFACF;
constexpr u32 MAGIC_32 = 0xFEEDFACE;
constexpr u32 FAT_MAGIC = 0xCAFEBABE;
constexpr u32 FAT_MAGIC_64 = 0xCAFEBABF;
constexpr u32 CPU_X86_64 = 0x01000007;
constexpr u32 FILE_EXECUTE = 2;
constexpr u32 FILE_DYLIB = 6;
constexpr u32 FILE_BUNDLE = 8;
constexpr u32 FLAG_PIE = 0x200000;
constexpr u32 FLAG_DYLINK = 4;

constexpr u32 HEADER_BYTES = 32;
constexpr u32 FAT_HEAD_BYTES = 4096;
constexpr u32 MAX_COMMAND_BYTES = 256 * 1024;
constexpr u32 MAX_SEGMENTS = 24;
constexpr u32 MAX_DYLIBS = 64;
constexpr u32 MAX_RPATHS = 16;
constexpr u32 MAX_SPECIAL = 32;
constexpr u32 MAX_NAME = 1024;
constexpr u32 MAX_FAT_SLICES = 64;
constexpr u32 PAGE = 4096;
constexpr u64 USER_TOP = 0x0000800000000000ull;
constexpr u64 MAX_SPAN = 1ull << 32;

constexpr u32 PROT_READ = 1;
constexpr u32 PROT_WRITE = 2;
constexpr u32 PROT_EXECUTE = 4;

enum class Status : u8 {
    Ok, TooShort, NotMachO, ThirtyTwoBit, WrongMachine, WrongKind, BadCommands, TooManySegments, BadSegment, SegmentOutsideFile, SegmentsOverlap,
    WritableCode, NoHeaderSegment, NoLinkEdit, BadLinkEdit, NoEntry, BadEntry, BadDylib, TooManyDylibs, BadRpath, TooManyRpaths, BadSection, Encrypted,
    WrongPlatform, StaticProgram, BadSlice, NoSlice, BadRebase, BadBind, BadChain, UnknownChain, BadTrie
};

inline const char* status_text(Status s) {
    switch (s) {
        case Status::Ok: return "ok";
        case Status::TooShort: return "the file is too short";
        case Status::NotMachO: return "not a Mach-O file";
        case Status::ThirtyTwoBit: return "a 32-bit macOS program, which is not supported";
        case Status::WrongMachine: return "built for another processor, not x86-64";
        case Status::WrongKind: return "not a macOS program or library";
        case Status::BadCommands: return "its load commands are damaged";
        case Status::TooManySegments: return "it has too many segments";
        case Status::BadSegment: return "one of its segments is damaged";
        case Status::SegmentOutsideFile: return "one of its segments lies outside the file";
        case Status::SegmentsOverlap: return "its segments overlap";
        case Status::WritableCode: return "it asks for memory that is writable and executable";
        case Status::NoHeaderSegment: return "no segment holds its header";
        case Status::NoLinkEdit: return "it has no link data";
        case Status::BadLinkEdit: return "its link data lies outside its last segment";
        case Status::NoEntry: return "it names no place to start";
        case Status::BadEntry: return "it starts outside its code";
        case Status::BadDylib: return "the name of a library it needs is damaged";
        case Status::TooManyDylibs: return "it needs too many libraries";
        case Status::BadRpath: return "one of its library folders is damaged";
        case Status::TooManyRpaths: return "it names too many library folders";
        case Status::BadSection: return "one of its sections is damaged";
        case Status::Encrypted: return "its code is encrypted";
        case Status::WrongPlatform: return "built for another Apple system, not macOS";
        case Status::StaticProgram: return "it does not use the system library, which is not supported";
        case Status::BadSlice: return "its list of processors is damaged";
        case Status::NoSlice: return "it has no x86-64 part";
        case Status::BadRebase: return "its address corrections are damaged";
        case Status::BadBind: return "its list of imported names is damaged";
        case Status::BadChain: return "its chained pointers are damaged";
        case Status::UnknownChain: return "its chained pointers have an unknown form";
        case Status::BadTrie: return "its list of exported names is damaged";
    }
    return "unknown";
}

inline u16 get16(const u8* p) { return static_cast<u16>(p[0] | p[1] << 8); }
inline u32 get32(const u8* p) { return static_cast<u32>(p[0]) | static_cast<u32>(p[1]) << 8 | static_cast<u32>(p[2]) << 16 | static_cast<u32>(p[3]) << 24; }
inline u64 get64(const u8* p) { return get32(p) | static_cast<u64>(get32(p + 4)) << 32; }
inline u32 swapped32(const u8* p) { return static_cast<u32>(p[3]) | static_cast<u32>(p[2]) << 8 | static_cast<u32>(p[1]) << 16 | static_cast<u32>(p[0]) << 24; }
inline u64 swapped64(const u8* p) { return swapped32(p + 4) | static_cast<u64>(swapped32(p)) << 32; }

inline bool is_fat(const u8* p, u64 have) { return have >= 8 && (swapped32(p) == FAT_MAGIC || swapped32(p) == FAT_MAGIC_64) && swapped32(p + 4) != 0 && swapped32(p + 4) <= MAX_FAT_SLICES / 2; }

inline bool looks_like(const u8* p, u64 have) {
    if (have < 4) return false;
    u32 magic = get32(p);
    return magic == MAGIC_64 || magic == MAGIC_32 || is_fat(p, have);
}

struct Slice {
    Status status = Status::NotMachO;
    u64 offset = 0;
    u64 bytes = 0;
};

inline Slice find_slice(const u8* head, u64 have, u64 file_bytes) {
    Slice s;
    if (have < 8) {
        s.status = Status::TooShort;
        return s;
    }
    if (!is_fat(head, have)) {
        u32 magic = get32(head);
        s.status = magic == MAGIC_64 ? Status::Ok : magic == MAGIC_32 ? Status::ThirtyTwoBit : Status::NotMachO;
        s.bytes = file_bytes;
        return s;
    }
    bool wide = swapped32(head) == FAT_MAGIC_64;
    u32 count = swapped32(head + 4), each = wide ? 32 : 20;
    s.status = Status::BadSlice;
    if (8 + static_cast<u64>(count) * each > have) return s;
    for (u32 i = 0; i < count; ++i) {
        const u8* p = head + 8 + i * each;
        if (swapped32(p) != CPU_X86_64) continue;
        s.offset = wide ? swapped64(p + 8) : swapped32(p + 8);
        s.bytes = wide ? swapped64(p + 16) : swapped32(p + 12);
        if (s.offset > file_bytes || s.bytes > file_bytes - s.offset || s.bytes < HEADER_BYTES || s.offset % 8) return s;
        s.status = Status::Ok;
        return s;
    }
    s.status = Status::NoSlice;
    return s;
}

struct Header {
    Status status = Status::TooShort;
    u32 kind = 0;
    u32 commands = 0;
    u32 command_bytes = 0;
    u32 flags = 0;
};

inline Header parse_header(const u8* p, u64 have, u64 slice_bytes) {
    Header h;
    if (have < HEADER_BYTES) return h;
    u32 magic = get32(p);
    h.status = magic == MAGIC_32 ? Status::ThirtyTwoBit : Status::NotMachO;
    if (magic != MAGIC_64) return h;
    h.status = Status::WrongMachine;
    if (get32(p + 4) != CPU_X86_64) return h;
    h.kind = get32(p + 12);
    h.commands = get32(p + 16);
    h.command_bytes = get32(p + 20);
    h.flags = get32(p + 24);
    h.status = Status::WrongKind;
    if (h.kind != FILE_EXECUTE && h.kind != FILE_DYLIB && h.kind != FILE_BUNDLE) return h;
    h.status = Status::BadCommands;
    if (h.command_bytes > MAX_COMMAND_BYTES || h.command_bytes > slice_bytes - HEADER_BYTES || h.command_bytes % 8 || h.commands > h.command_bytes / 8) return h;
    h.status = Status::Ok;
    return h;
}

struct Segment {
    u64 address = 0;
    u64 bytes = 0;
    u64 offset = 0;
    u64 file_bytes = 0;
    u32 prot = 0;
    bool fixed_later = false;
    bool mapped = false;

    u64 first_page() const { return address; }
    u64 end_page() const { return (address + bytes + PAGE - 1) & ~static_cast<u64>(PAGE - 1); }
};

struct Range {
    u32 offset = 0;
    u32 bytes = 0;
};

enum class Section : u8 { Initializers, InitializerOffsets, Terminators, ThreadVariables, ThreadData, ThreadZero, Classes, Categories, Selectors, Protocols, Unwind, Frames, Stubs };

struct Special {
    Section kind = Section::Initializers;
    u64 address = 0;
    u64 bytes = 0;
    u32 align = 0;
};

struct Dylib {
    const char* name = nullptr;
    bool weak = false;
    bool reexport = false;
};

enum class Start : u8 { None, Main, Thread };

struct Image {
    Status status = Status::BadCommands;
    u32 kind = 0;
    bool slides = false;
    u64 low = 0;
    u64 high = 0;
    Segment segment[MAX_SEGMENTS];
    u32 segments = 0;
    u32 link_edit = MAX_SEGMENTS;
    Dylib dylib[MAX_DYLIBS];
    u32 dylibs = 0;
    const char* rpath[MAX_RPATHS];
    u32 rpaths = 0;
    const char* install_name = nullptr;
    Special special[MAX_SPECIAL];
    u32 specials = 0;
    Start start = Start::None;
    u64 entry = 0;
    u64 stack = 0;
    Range rebase, bind, weak_bind, lazy_bind, exports, chains;

    u64 span() const { return high - low; }
};

namespace detail {

constexpr u32 REQUIRED = 0x80000000u;
constexpr u32 LC_SEGMENT_64 = 0x19, LC_LOAD_DYLIB = 0xC, LC_ID_DYLIB = 0xD, LC_LOAD_WEAK_DYLIB = 0x18 | REQUIRED, LC_REEXPORT_DYLIB = 0x1F | REQUIRED,
              LC_LAZY_LOAD_DYLIB = 0x20, LC_LOAD_UPWARD_DYLIB = 0x23 | REQUIRED, LC_RPATH = 0x1C | REQUIRED, LC_DYLD_INFO = 0x22, LC_DYLD_INFO_ONLY = 0x22 | REQUIRED,
              LC_UNIXTHREAD = 5, LC_MAIN = 0x28 | REQUIRED, LC_LOAD_DYLINKER = 0xE, LC_ENCRYPTION_INFO_64 = 0x2C, LC_BUILD_VERSION = 0x32,
              LC_VERSION_MIN_IPHONEOS = 0x25, LC_VERSION_MIN_TVOS = 0x2F, LC_VERSION_MIN_WATCHOS = 0x30, LC_DYLD_EXPORTS_TRIE = 0x33 | REQUIRED,
              LC_DYLD_CHAINED_FIXUPS = 0x34 | REQUIRED, LC_SYMTAB = 2, LC_DYSYMTAB = 0xB;
constexpr u32 PLATFORM_MACOS = 1;
constexpr u32 THREAD_STATE_64 = 4, THREAD_STATE_64_WORDS = 42;

inline bool name_is(const u8* field, const char* name) {
    u32 i = 0;
    for (; name[i]; ++i)
        if (field[i] != static_cast<u8>(name[i])) return false;
    return i == 16 || field[i] == 0;
}

inline const char* text_in(const u8* command, u32 bytes, u32 least) {
    u32 at = get32(command + 8);
    if (at < least || at >= bytes) return nullptr;
    for (u32 i = at; i < bytes && i - at < MAX_NAME; ++i)
        if (command[i] == 0) return i > at ? reinterpret_cast<const char*>(command + at) : nullptr;
    return nullptr;
}

inline Status add_section(Image& m, const u8* p, const Segment& s) {
    u32 type = get32(p + 64) & 0xFF;
    Special x;
    switch (type) {
        case 0x09: x.kind = Section::Initializers; break;
        case 0x16: x.kind = Section::InitializerOffsets; break;
        case 0x0A: x.kind = Section::Terminators; break;
        case 0x11: x.kind = Section::ThreadData; break;
        case 0x12: x.kind = Section::ThreadZero; break;
        case 0x13: x.kind = Section::ThreadVariables; break;
        case 0x08: x.kind = Section::Stubs; break;
        default: {
            struct Named {
                const char* name;
                Section kind;
            };
            constexpr Named NAMED[] = { { "__objc_classlist", Section::Classes }, { "__objc_catlist", Section::Categories }, { "__objc_selrefs", Section::Selectors }, { "__objc_protolist", Section::Protocols },
                                        { "__unwind_info", Section::Unwind }, { "__eh_frame", Section::Frames } };
            const Named* found = nullptr;
            for (const Named& n : NAMED)
                if ((type == 0 || type == 5 || type == 11) && name_is(p, n.name)) found = &n;
            if (!found) return Status::Ok;
            x.kind = found->kind;
        }
    }
    x.address = get64(p + 32);
    x.bytes = get64(p + 40);
    x.align = get32(p + 52);
    if (x.bytes == 0) return Status::Ok;
    if (m.specials == MAX_SPECIAL || x.align > 14 || !s.mapped) return Status::BadSection;
    if (x.address < s.address || x.bytes > s.bytes || x.address - s.address > s.bytes - x.bytes) return Status::BadSection;
    u32 unit = x.kind == Section::ThreadVariables ? 24 : x.kind == Section::InitializerOffsets ? 4 : x.kind == Section::ThreadData || x.kind == Section::ThreadZero || x.kind == Section::Unwind || x.kind == Section::Frames || x.kind == Section::Stubs ? 1 : 8;
    if (x.bytes % unit || x.address % (unit == 24 ? 8 : unit)) return Status::BadSection;
    m.special[m.specials++] = x;
    return Status::Ok;
}

inline Status add_segment(Image& m, const u8* p, u32 bytes, u64 slice_bytes, bool program) {
    if (bytes < 72) return Status::BadCommands;
    if (m.segments == MAX_SEGMENTS) return Status::TooManySegments;
    Segment s;
    s.address = get64(p + 24);
    s.bytes = get64(p + 32);
    s.offset = get64(p + 40);
    s.file_bytes = get64(p + 48);
    s.prot = get32(p + 60) & 7;
    s.fixed_later = (get32(p + 68) & 0x10) != 0;
    u32 sections = get32(p + 64);
    if (sections > (bytes - 72) / 80 || bytes != 72 + sections * 80) return Status::BadSegment;
    if (s.address % PAGE || s.address >= USER_TOP || s.bytes > USER_TOP - s.address || (s.bytes != 0 && s.file_bytes > s.bytes)) return Status::BadSegment;
    if (s.offset > slice_bytes || s.file_bytes > slice_bytes - s.offset) return Status::SegmentOutsideFile;
    if ((s.prot & (PROT_WRITE | PROT_EXECUTE)) == (PROT_WRITE | PROT_EXECUTE)) return Status::WritableCode;
    bool guard = program && name_is(p + 8, "__PAGEZERO") && s.prot == 0 && s.file_bytes == 0;
    s.mapped = s.bytes != 0 && !guard;
    if (s.mapped && s.address == 0 && program) return Status::BadSegment;
    if (name_is(p + 8, "__LINKEDIT")) m.link_edit = m.segments;
    if (s.mapped) {
        for (u32 i = 0; i < m.segments; ++i) {
            const Segment& o = m.segment[i];
            if (o.mapped && s.address < o.end_page() && o.address < s.end_page()) return Status::SegmentsOverlap;
        }
    }
    for (u32 i = 0; i < sections; ++i) {
        Status e = add_section(m, p + 72 + i * 80, s);
        if (e != Status::Ok) return e;
    }
    m.segment[m.segments++] = s;
    return Status::Ok;
}

inline bool link_range(const Image& m, Range r) {
    if (r.bytes == 0) return true;
    if (m.link_edit >= m.segments) return false;
    const Segment& s = m.segment[m.link_edit];
    return s.mapped && r.offset >= s.offset && r.offset - s.offset <= s.file_bytes && r.bytes <= s.file_bytes - (r.offset - s.offset);
}

inline Range range_at(const u8* p) {
    Range r;
    r.offset = get32(p);
    r.bytes = get32(p + 4);
    return r;
}

}

inline const Segment* segment_of(const Image& m, u64 address, u64 bytes) {
    for (u32 i = 0; i < m.segments; ++i) {
        const Segment& s = m.segment[i];
        if (s.mapped && address >= s.address && bytes <= s.bytes && address - s.address <= s.bytes - bytes) return &s;
    }
    return nullptr;
}

inline void parse_commands(const Header& h, const u8* table, u64 slice_bytes, Image& m) {
    using namespace detail;
    m.status = h.status;
    if (h.status != Status::Ok) return;
    m.kind = h.kind;
    m.slides = h.kind != FILE_EXECUTE || (h.flags & FLAG_PIE) != 0;
    auto stop = [&](Status s) { m.status = s; };
    u32 at = 0;
    u64 main_offset = 0;
    for (u32 i = 0; i < h.commands; ++i) {
        if (h.command_bytes - at < 8) return stop(Status::BadCommands);
        const u8* p = table + at;
        u32 command = get32(p), bytes = get32(p + 4), left = h.command_bytes - at;
        if (bytes < 8 || bytes > left || bytes % 4) return stop(Status::BadCommands);
        Status e = Status::Ok;
        switch (command) {
            case LC_SEGMENT_64: e = add_segment(m, p, bytes, slice_bytes, h.kind == FILE_EXECUTE); break;
            case LC_ID_DYLIB:
                if (bytes < 24 || !(m.install_name = text_in(p, bytes, 24))) e = Status::BadDylib;
                break;
            case LC_LOAD_DYLIB:
            case LC_LOAD_WEAK_DYLIB:
            case LC_REEXPORT_DYLIB:
            case LC_LAZY_LOAD_DYLIB:
            case LC_LOAD_UPWARD_DYLIB: {
                if (m.dylibs == MAX_DYLIBS) return stop(Status::TooManyDylibs);
                Dylib& d = m.dylib[m.dylibs++];
                d.name = bytes < 24 ? nullptr : text_in(p, bytes, 24);
                d.weak = command == LC_LOAD_WEAK_DYLIB;
                d.reexport = command == LC_REEXPORT_DYLIB;
                if (!d.name) e = Status::BadDylib;
                break;
            }
            case LC_RPATH: {
                if (m.rpaths == MAX_RPATHS) return stop(Status::TooManyRpaths);
                const char* text = bytes < 12 ? nullptr : text_in(p, bytes, 12);
                if (!text) e = Status::BadRpath;
                else m.rpath[m.rpaths++] = text;
                break;
            }
            case LC_DYLD_INFO:
            case LC_DYLD_INFO_ONLY:
                if (bytes < 48) return stop(Status::BadCommands);
                m.rebase = range_at(p + 8);
                m.bind = range_at(p + 16);
                m.weak_bind = range_at(p + 24);
                m.lazy_bind = range_at(p + 32);
                m.exports = range_at(p + 40);
                break;
            case LC_DYLD_EXPORTS_TRIE:
                if (bytes < 16) return stop(Status::BadCommands);
                m.exports = range_at(p + 8);
                break;
            case LC_DYLD_CHAINED_FIXUPS:
                if (bytes < 16) return stop(Status::BadCommands);
                m.chains = range_at(p + 8);
                break;
            case LC_MAIN:
                if (bytes < 24) return stop(Status::BadCommands);
                main_offset = get64(p + 8);
                m.stack = get64(p + 16);
                m.start = Start::Main;
                break;
            case LC_UNIXTHREAD:
                if (bytes < 16 + THREAD_STATE_64_WORDS * 4 || get32(p + 8) != THREAD_STATE_64 || get32(p + 12) != THREAD_STATE_64_WORDS) return stop(Status::BadEntry);
                if (m.start == Start::None) {
                    m.entry = get64(p + 16 + 16 * 8);
                    m.start = Start::Thread;
                }
                break;
            case LC_ENCRYPTION_INFO_64:
                if (bytes < 24) return stop(Status::BadCommands);
                if (get32(p + 16) != 0) e = Status::Encrypted;
                break;
            case LC_BUILD_VERSION:
                if (bytes < 24) return stop(Status::BadCommands);
                if (get32(p + 8) != PLATFORM_MACOS) e = Status::WrongPlatform;
                break;
            case LC_VERSION_MIN_IPHONEOS:
            case LC_VERSION_MIN_TVOS:
            case LC_VERSION_MIN_WATCHOS: e = Status::WrongPlatform; break;
            default: break;
        }
        if (e != Status::Ok) return stop(e);
        at += bytes;
    }

    const Segment* header = nullptr;
    m.low = USER_TOP;
    for (u32 i = 0; i < m.segments; ++i) {
        const Segment& s = m.segment[i];
        if (!s.mapped) continue;
        if (s.address < m.low) m.low = s.address;
        if (s.end_page() > m.high) m.high = s.end_page();
        if (s.offset == 0 && s.file_bytes >= HEADER_BYTES + h.command_bytes) header = &s;
    }
    if (!header || header->address != m.low) return stop(Status::NoHeaderSegment);
    if (m.high > USER_TOP || m.span() > MAX_SPAN) return stop(Status::BadSegment);
    const Range ranges[] = { m.rebase, m.bind, m.weak_bind, m.lazy_bind, m.exports, m.chains };
    for (const Range& r : ranges)
        if (!link_range(m, r)) return stop(m.link_edit >= m.segments ? Status::NoLinkEdit : Status::BadLinkEdit);
    if (h.kind != FILE_EXECUTE) {
        m.start = Start::None;
        m.entry = 0;
        return;
    }
    if (!(h.flags & FLAG_DYLINK)) return stop(Status::StaticProgram);
    if (m.start == Start::None) return stop(Status::NoEntry);
    if (m.start == Start::Main) {
        if (main_offset >= header->file_bytes) return stop(Status::BadEntry);
        m.entry = header->address + main_offset;
    }
    const Segment* code = segment_of(m, m.entry, 1);
    if (!code || !(code->prot & PROT_EXECUTE)) return stop(Status::BadEntry);
}

struct Reader {
    const u8* at;
    const u8* end;
    bool ok = true;

    Reader(const u8* from, u64 bytes) : at(from), end(from + bytes) {}

    bool more() const { return ok && at < end; }
    u8 byte() {
        if (at >= end) {
            ok = false;
            return 0;
        }
        return *at++;
    }
    u64 unsigned_number() {
        u64 value = 0;
        for (u32 shift = 0;; shift += 7) {
            u8 b = byte();
            if (!ok) return 0;
            u64 part = b & 0x7F;
            if (shift > 63 || (shift == 63 && part > 1)) {
                ok = false;
                return 0;
            }
            value |= part << shift;
            if (!(b & 0x80)) return value;
        }
    }
    i64 signed_number() {
        u64 value = 0;
        for (u32 shift = 0;; ) {
            u8 b = byte();
            if (!ok || shift > 63) {
                ok = false;
                return 0;
            }
            value |= static_cast<u64>(b & 0x7F) << shift;
            shift += 7;
            if (b & 0x80) continue;
            if ((b & 0x40) && shift < 64) value |= ~0ull << shift;
            return static_cast<i64>(value);
        }
    }
    const char* text() {
        const char* start = reinterpret_cast<const char*>(at);
        while (ok) {
            u8 b = byte();
            if (ok && b == 0) return start;
        }
        return "";
    }
};

inline bool fixable(const Image& m, u32 segment, u64 offset, u64 bytes = 8) {
    if (segment >= m.segments) return false;
    const Segment& s = m.segment[segment];
    return s.mapped && !(s.prot & PROT_EXECUTE) && s.bytes >= bytes && offset <= s.bytes - bytes;
}

template <class F>
Status each_rebase(const Image& m, const u8* data, u64 bytes, F&& place) {
    Reader r(data, bytes);
    u32 segment = MAX_SEGMENTS;
    u64 offset = 0, budget = m.span() / 4;
    u8 type = 0;
    while (r.more()) {
        u8 b = r.byte();
        u8 small = b & 0x0F;
        u64 times = 0, step = 8;
        switch (b & 0xF0) {
            case 0x00: return Status::Ok;
            case 0x10: type = small; continue;
            case 0x20:
                segment = small;
                offset = r.unsigned_number();
                continue;
            case 0x30: offset += r.unsigned_number(); continue;
            case 0x40: offset += small * 8u; continue;
            case 0x50: times = small; break;
            case 0x60: times = r.unsigned_number(); break;
            case 0x70:
                times = 1;
                step = 8 + r.unsigned_number();
                break;
            case 0x80:
                times = r.unsigned_number();
                step = 8 + r.unsigned_number();
                break;
            default: return Status::BadRebase;
        }
        if (!r.ok || type != 1 || times > budget) return Status::BadRebase;
        budget -= times;
        for (; times; --times) {
            if (!fixable(m, segment, offset) || !place(m.segment[segment].address + offset)) return Status::BadRebase;
            offset += step;
        }
    }
    return r.ok ? Status::Ok : Status::BadRebase;
}

constexpr i32 ORDINAL_SELF = 0;
constexpr i32 ORDINAL_PROGRAM = -1;
constexpr i32 ORDINAL_FLAT = -2;
constexpr i32 ORDINAL_WEAK = -3;

struct Bind {
    u64 address;
    const char* name;
    i64 addend;
    i32 ordinal;
    bool weak_import;
};

enum class BindKind : u8 { Now, Weak, Lazy };

inline bool ordinal_ok(const Image& m, i64 ordinal) { return ordinal >= ORDINAL_WEAK && ordinal <= static_cast<i64>(m.dylibs); }

template <class F>
Status each_bind(const Image& m, const u8* data, u64 bytes, BindKind kind, F&& place) {
    Reader r(data, bytes);
    u32 segment = MAX_SEGMENTS;
    u64 offset = 0, budget = m.span() / 4;
    u8 type = 1;
    Bind b{ 0, nullptr, 0, kind == BindKind::Weak ? ORDINAL_WEAK : ORDINAL_SELF, false };
    while (r.more()) {
        u8 op = r.byte();
        u8 small = op & 0x0F;
        u64 times = 0, step = 8;
        switch (op & 0xF0) {
            case 0x00:
                if (kind == BindKind::Lazy) continue;
                return Status::Ok;
            case 0x10: b.ordinal = small; continue;
            case 0x20: {
                u64 v = r.unsigned_number();
                if (v > MAX_DYLIBS) return Status::BadBind;
                b.ordinal = static_cast<i32>(v);
                continue;
            }
            case 0x30: b.ordinal = small ? static_cast<i8>(0xF0 | small) : 0; continue;
            case 0x40:
                b.weak_import = (small & 1) != 0;
                b.name = r.text();
                continue;
            case 0x50: type = small; continue;
            case 0x60: b.addend = r.signed_number(); continue;
            case 0x70:
                segment = small;
                offset = r.unsigned_number();
                continue;
            case 0x80: offset += r.unsigned_number(); continue;
            case 0x90: times = 1; break;
            case 0xA0:
                times = 1;
                step = 8 + r.unsigned_number();
                break;
            case 0xB0:
                times = 1;
                step = 8 + small * 8u;
                break;
            case 0xC0:
                times = r.unsigned_number();
                step = 8 + r.unsigned_number();
                break;
            default: return Status::BadBind;
        }
        if (!r.ok || type != 1 || !b.name || !ordinal_ok(m, b.ordinal) || times > budget) return Status::BadBind;
        budget -= times;
        for (; times; --times) {
            if (!fixable(m, segment, offset)) return Status::BadBind;
            b.address = m.segment[segment].address + offset;
            if (!place(static_cast<const Bind&>(b))) return Status::BadBind;
            offset += step;
        }
    }
    return r.ok ? Status::Ok : Status::BadBind;
}

struct Import {
    const char* name;
    i64 addend;
    i32 ordinal;
    bool weak_import;
};

struct Chains {
    Status status = Status::BadChain;
    const u8* data = nullptr;
    u32 bytes = 0;
    u32 starts = 0;
    u32 imports_at = 0;
    u32 imports = 0;
    u32 format = 0;
    u32 names_at = 0;
    u32 segments = 0;
};

inline Chains open_chains(const Image& m, const u8* data, u32 bytes) {
    Chains c;
    if (bytes < 28 || get32(data) != 0) return c;
    c.data = data;
    c.bytes = bytes;
    c.starts = get32(data + 4);
    c.imports_at = get32(data + 8);
    c.names_at = get32(data + 12);
    c.imports = get32(data + 16);
    c.format = get32(data + 20);
    if (c.format < 1 || c.format > 3 || get32(data + 24) != 0) {
        c.status = Status::UnknownChain;
        return c;
    }
    u32 each = c.format == 1 ? 4 : c.format == 2 ? 8 : 16;
    if (c.imports_at > bytes || c.imports > (bytes - c.imports_at) / each || c.names_at > bytes || c.starts > bytes - 4) return c;
    c.segments = get32(data + c.starts);
    if (c.segments > m.segments || c.segments > (bytes - c.starts - 4) / 4) return c;
    c.status = Status::Ok;
    return c;
}

inline bool chain_import(const Image& m, const Chains& c, u32 index, Import* out) {
    if (index >= c.imports) return false;
    u32 each = c.format == 1 ? 4 : c.format == 2 ? 8 : 16;
    const u8* p = c.data + c.imports_at + static_cast<u64>(index) * each;
    u32 name;
    out->addend = 0;
    if (c.format == 3) {
        u64 v = get64(p);
        out->ordinal = static_cast<i16>(v & 0xFFFF);
        out->weak_import = ((v >> 16) & 1) != 0;
        name = static_cast<u32>(v >> 32);
        out->addend = static_cast<i64>(get64(p + 8));
    } else {
        u32 v = get32(p);
        out->ordinal = static_cast<i8>(v & 0xFF);
        out->weak_import = ((v >> 8) & 1) != 0;
        name = v >> 9;
        if (c.format == 2) out->addend = static_cast<i32>(get32(p + 4));
    }
    if (!ordinal_ok(m, out->ordinal) || name >= c.bytes - c.names_at) return false;
    const char* text = reinterpret_cast<const char*>(c.data + c.names_at + name);
    const char* end = reinterpret_cast<const char*>(c.data + c.bytes);
    for (const char* at = text; at < end; ++at) {
        if (*at) continue;
        out->name = text;
        return true;
    }
    return false;
}

constexpr u32 CHAIN_ADDRESS = 2;
constexpr u32 CHAIN_OFFSET = 6;

struct Link {
    u64 address;
    bool bind;
    u64 target;
    u32 import;
    i64 addend;
};

template <class Load, class F>
Status each_link(const Image& m, const Chains& c, Load&& load, F&& place) {
    if (c.status != Status::Ok) return c.status;
    for (u32 i = 0; i < c.segments; ++i) {
        u32 at = get32(c.data + c.starts + 4 + i * 4);
        if (at == 0) continue;
        if (at > c.bytes - c.starts || c.bytes - c.starts - at < 22) return Status::BadChain;
        const u8* p = c.data + c.starts + at;
        u32 size = get32(p), page = get16(p + 4), format = get16(p + 6), pages = get16(p + 20);
        u64 offset = get64(p + 8);
        if (format != CHAIN_ADDRESS && format != CHAIN_OFFSET) return Status::UnknownChain;
        if (size > c.bytes - c.starts - at || size < 22 || pages > (size - 22) / 2 || (page != 0x1000 && page != 0x4000)) return Status::BadChain;
        const Segment& s = m.segment[i];
        if (pages && (!s.mapped || offset != s.address - m.low)) return Status::BadChain;
        for (u32 k = 0; k < pages; ++k) {
            u32 start = get16(p + 22 + k * 2);
            if (start == 0xFFFF) continue;
            if (start & 0x8000) return Status::UnknownChain;
            if (start >= page) return Status::BadChain;
            u64 here = static_cast<u64>(k) * page + start;
            for (;;) {
                if (here % 4 || !fixable(m, i, here)) return Status::BadChain;
                Link l{};
                l.address = s.address + here;
                u64 raw = load(l.address);
                u32 next = static_cast<u32>(raw >> 51) & 0xFFF;
                l.bind = (raw >> 63) != 0;
                if (l.bind) {
                    l.import = static_cast<u32>(raw & 0xFFFFFF);
                    l.addend = static_cast<i64>((raw >> 24) & 0xFF);
                    if (l.import >= c.imports) return Status::BadChain;
                } else {
                    l.target = (raw & 0xFFFFFFFFFull) | ((raw >> 36) & 0xFF) << 56;
                    if (format == CHAIN_OFFSET) l.target += m.low;
                }
                if (!place(static_cast<const Link&>(l))) return Status::BadChain;
                if (next == 0) break;
                here += next * 4u;
            }
        }
    }
    return Status::Ok;
}

constexpr u64 EXPORT_KIND = 3;
constexpr u64 EXPORT_THREAD = 1;
constexpr u64 EXPORT_ABSOLUTE = 2;
constexpr u64 EXPORT_REEXPORT = 8;
constexpr u64 EXPORT_RESOLVER = 16;

struct Export {
    bool found = false;
    u64 flags = 0;
    u64 offset = 0;
    u32 ordinal = 0;
    const char* name = nullptr;
};

inline Status find_export(const u8* data, u64 bytes, const char* name, Export* out) {
    *out = Export{};
    u64 node = 0;
    const char* rest = name;
    for (u32 depth = 0; depth < 2 * MAX_NAME; ++depth) {
        if (node >= bytes) return Status::BadTrie;
        Reader r(data + node, bytes - node);
        u64 terminal = r.unsigned_number();
        if (!r.ok || terminal > static_cast<u64>(r.end - r.at)) return Status::BadTrie;
        if (*rest == 0) {
            if (terminal == 0) return Status::Ok;
            Reader t(r.at, terminal);
            out->flags = t.unsigned_number();
            if (out->flags & EXPORT_REEXPORT) {
                u64 ordinal = t.unsigned_number();
                if (ordinal > MAX_DYLIBS) return Status::BadTrie;
                out->ordinal = static_cast<u32>(ordinal);
                out->name = t.text();
                if (t.ok && !*out->name) out->name = name;
            } else {
                out->offset = t.unsigned_number();
                if (out->flags & EXPORT_RESOLVER) out->offset = t.unsigned_number();
            }
            if (!t.ok) return Status::BadTrie;
            out->found = true;
            return Status::Ok;
        }
        r.at += terminal;
        u32 children = r.byte();
        bool stepped = false;
        for (u32 i = 0; i < children && r.ok; ++i) {
            const char* edge = r.text();
            u64 to = r.unsigned_number();
            if (!r.ok) break;
            const char* want = rest;
            const char* have = edge;
            while (*have && *have == *want) {
                ++have;
                ++want;
            }
            if (*have || have == edge) continue;
            rest = want;
            node = to;
            stepped = true;
            break;
        }
        if (!r.ok) return Status::BadTrie;
        if (!stepped) return Status::Ok;
    }
    return Status::BadTrie;
}

}
