#pragma once
#include <cosmos/types.hpp>

namespace startup {

constexpr u32 MAGIC = 0x54535041u;
constexpr u16 VERSION = 6;
constexpr u32 MAX_MESSAGE = 256;
constexpr u32 MAX_HANDLES = 16;
constexpr u32 MAX_ARGS = 1024;
constexpr u32 MAX_ENV = 256;
constexpr u32 MAX_LONG_TEXT = 128 * 1024;

constexpr u32 PROGRAM = 0;
constexpr u32 DIRECTORY = 1;
constexpr u32 STDIN = 2;
constexpr u32 STDOUT = 3;
constexpr u32 WORK = 4;
constexpr u32 STDERR = 5;
constexpr u32 TEXT = 6;
constexpr u32 HOST = 7;
constexpr u32 KEYS = 8;
constexpr u32 SHARED = 9;
constexpr u32 SOUND = 10;
constexpr u32 COMET = 11;
constexpr u32 PANES = 12;
constexpr u32 PARTNER = 13;
constexpr u32 SLOT_COUNT = 14;
constexpr u32 SLOT_MASK = (1u << SLOT_COUNT) - 1u;

constexpr u16 FLAG_COMMAND_LINE = 1;
constexpr u16 FLAG_START_AT = 2;
constexpr u16 FLAG_NULL_INPUT = 4;
constexpr u16 FLAG_NULL_OUTPUT = 8;
constexpr u16 FLAG_NULL_ERRORS = 16;
constexpr u16 FLAG_NULLS = FLAG_NULL_INPUT | FLAG_NULL_OUTPUT | FLAG_NULL_ERRORS;
constexpr u16 FLAG_TERMINAL_INPUT = 32;
constexpr u16 FLAG_TERMINAL_OUTPUT = 64;
constexpr u16 FLAG_TERMINAL_ERRORS = 128;
constexpr u16 FLAG_TERMINALS = FLAG_TERMINAL_INPUT | FLAG_TERMINAL_OUTPUT | FLAG_TERMINAL_ERRORS;
constexpr u16 FLAG_IGNORE_INTERRUPTS = 256;
constexpr u16 FLAG_MASK = FLAG_COMMAND_LINE | FLAG_START_AT | FLAG_NULLS | FLAG_TERMINALS | FLAG_IGNORE_INTERRUPTS;
constexpr u32 COMMAND_LINE_STRINGS = 2;

constexpr i32 OK = 0;
constexpr i32 ERR_TOO_MANY = -1;
constexpr i32 ERR_TOO_LARGE = -2;
constexpr i32 ERR_MALFORMED = -3;
constexpr i32 ERR_VERSION = -4;

struct Header {
    u32 magic;
    u16 version;
    u16 flags;
    u32 argc;
    u32 envc;
    u32 present;
    u32 text;
    u16 columns;
    u16 rows;
};

static_assert(sizeof(Header) == 28);
static_assert(SLOT_COUNT <= MAX_HANDLES);

constexpr u32 MAX_TEXT = MAX_MESSAGE - sizeof(Header);

struct Strings {
    const char* const* argv = nullptr;
    u32 argc = 0;
    const char* const* env = nullptr;
    u32 envc = 0;
    const char* start_at = nullptr;
    bool command_line = false;
    bool ignore_interrupts = false;
    u16 nulls = 0;
    u16 terminals = 0;
    u16 columns = 0;
    u16 rows = 0;
};

struct Parsed {
    u32 argc;
    u32 envc;
    u32 present;
    bool command_line;
    bool ignore_interrupts;
    u16 nulls;
    u16 terminals;
    u16 columns;
    u16 rows;
    const char* start_at;
    const char* argv[MAX_ARGS + 1];
    const char* env[MAX_ENV + 1];
};

constexpr u32 count_bits(u32 mask) {
    u32 n = 0;
    while (mask) {
        n += mask & 1u;
        mask >>= 1;
    }
    return n;
}

constexpr bool has(u32 present, u32 slot) { return slot < SLOT_COUNT && (present & (1u << slot)) != 0; }

constexpr bool nulls_ok(u16 flags, u32 present) {
    return !((flags & FLAG_NULL_INPUT) && has(present, STDIN)) && !((flags & FLAG_NULL_OUTPUT) && has(present, STDOUT)) && !((flags & FLAG_NULL_ERRORS) && has(present, STDERR));
}

constexpr bool terminals_ok(u16 flags, u32 present, u16 columns, u16 rows) {
    const bool any = (flags & FLAG_TERMINALS) != 0;
    if (any != (columns != 0) || any != (rows != 0)) return false;
    if (has(present, KEYS) && !any) return false;
    if (has(present, SHARED) && !has(present, KEYS)) return false;
    if ((flags & FLAG_TERMINAL_INPUT) && (!has(present, KEYS) || has(present, STDIN) || (flags & FLAG_NULL_INPUT))) return false;
    if ((flags & FLAG_TERMINAL_OUTPUT) && !has(present, STDOUT)) return false;
    return !(flags & FLAG_TERMINAL_ERRORS) || has(present, STDERR) || (!(flags & FLAG_NULL_ERRORS) && (flags & FLAG_TERMINAL_OUTPUT));
}

constexpr i32 handle_index(u32 present, u32 slot) {
    if (!has(present, slot)) return -1;
    return static_cast<i32>(count_bits(present & ((1u << slot) - 1u)));
}

template <class Put>
inline void each_string(const Strings& s, Put&& put) {
    for (u32 i = 0; i < s.argc; ++i) put(s.argv[i]);
    for (u32 i = 0; i < s.envc; ++i) put(s.env[i]);
    if (s.start_at) put(s.start_at);
}

inline i32 measure(const Strings& s, u32* bytes) {
    *bytes = 0;
    if (s.argc > MAX_ARGS || s.envc > MAX_ENV) return ERR_TOO_MANY;
    if ((s.argc && !s.argv) || (s.envc && !s.env) || (s.command_line && s.argc != COMMAND_LINE_STRINGS) || (s.nulls & ~FLAG_NULLS) != 0 || (s.terminals & ~FLAG_TERMINALS) != 0) return ERR_MALFORMED;
    u32 total = 0;
    bool whole = true;
    each_string(s, [&](const char* text) {
        if (!text) {
            whole = false;
            return;
        }
        u32 n = 0;
        while (n <= MAX_LONG_TEXT && text[n]) ++n;
        total = total + n + 1 > MAX_LONG_TEXT ? MAX_LONG_TEXT + 1 : total + n + 1;
    });
    if (!whole) return ERR_MALFORMED;
    if (total > MAX_LONG_TEXT) return ERR_TOO_LARGE;
    *bytes = total;
    return OK;
}

template <class Byte>
inline void write_text(const Strings& s, Byte&& byte) {
    each_string(s, [&](const char* text) {
        do byte(static_cast<u8>(*text));
        while (*text++);
    });
}

inline i32 encode(const Strings& s, u32 present, u8* out, u32 cap, u32* length) {
    *length = 0;
    u32 text = 0;
    i32 status = measure(s, &text);
    if (status != OK) return status;
    if ((present & ~SLOT_MASK) != 0 || cap < sizeof(Header) || !nulls_ok(s.nulls, present)) return ERR_MALFORMED;
    if (!terminals_ok(static_cast<u16>(s.terminals | s.nulls), present, s.columns, s.rows)) return ERR_MALFORMED;
    bool apart = has(present, TEXT);
    if (apart && text == 0) return ERR_MALFORMED;
    u32 limit = cap < MAX_MESSAGE ? cap : MAX_MESSAGE;
    if (!apart && text > limit - sizeof(Header)) return ERR_TOO_LARGE;
    Header h{ MAGIC, VERSION, static_cast<u16>((s.command_line ? FLAG_COMMAND_LINE : 0) | (s.start_at ? FLAG_START_AT : 0) | (s.ignore_interrupts ? FLAG_IGNORE_INTERRUPTS : 0) | s.nulls | s.terminals), s.argc, s.envc, present, text, s.columns, s.rows };
    for (u32 i = 0; i < sizeof(Header); ++i) out[i] = reinterpret_cast<const u8*>(&h)[i];
    u32 used = sizeof(Header);
    if (!apart) write_text(s, [&](u8 b) { out[used++] = b; });
    *length = used;
    return OK;
}

inline i32 decode(const u8* bytes, u32 length, u32 handles, Header* out) {
    *out = Header{};
    if (!bytes || length < sizeof(Header) || length > MAX_MESSAGE) return ERR_MALFORMED;
    Header h;
    for (u32 i = 0; i < sizeof(Header); ++i) reinterpret_cast<u8*>(&h)[i] = bytes[i];
    if (h.magic != MAGIC) return ERR_MALFORMED;
    if (h.version != VERSION) return ERR_VERSION;
    if (h.argc > MAX_ARGS || h.envc > MAX_ENV) return ERR_TOO_MANY;
    if ((h.flags & ~FLAG_MASK) != 0 || (h.present & ~SLOT_MASK) != 0) return ERR_MALFORMED;
    if ((h.flags & FLAG_COMMAND_LINE) != 0 && h.argc != COMMAND_LINE_STRINGS) return ERR_MALFORMED;
    if (!nulls_ok(h.flags, h.present) || !terminals_ok(h.flags, h.present, h.columns, h.rows)) return ERR_MALFORMED;
    if (has(h.present, TEXT)) {
        if (length != sizeof(Header) || h.text == 0 || h.text > MAX_LONG_TEXT) return ERR_MALFORMED;
    } else if (h.text != length - sizeof(Header)) {
        return ERR_MALFORMED;
    }
    if (count_bits(h.present) != handles) return ERR_MALFORMED;
    *out = h;
    return OK;
}

inline void clear(Parsed* out) {
    out->argc = out->envc = out->present = 0;
    out->command_line = out->ignore_interrupts = false;
    out->nulls = out->terminals = out->columns = out->rows = 0;
    out->start_at = nullptr;
    out->argv[0] = nullptr;
    out->env[0] = nullptr;
}

inline i32 split(const Header& h, const u8* text, Parsed* out) {
    clear(out);
    bool placed = (h.flags & FLAG_START_AT) != 0;
    const u32 strings = h.argc + h.envc + (placed ? 1 : 0);
    if (h.text != 0 && text[h.text - 1] != 0) return ERR_MALFORMED;
    u32 at = 0;
    u32 found = 0;
    const char* last = nullptr;
    while (at < h.text) {
        const char* s = reinterpret_cast<const char*>(text + at);
        if (found < h.argc) out->argv[found] = s;
        else if (found - h.argc < h.envc) out->env[found - h.argc] = s;
        else last = s;
        ++found;
        while (at < h.text && text[at] != 0) ++at;
        ++at;
    }
    if (found != strings) {
        clear(out);
        return ERR_MALFORMED;
    }
    out->argc = h.argc;
    out->envc = h.envc;
    out->present = h.present;
    out->command_line = (h.flags & FLAG_COMMAND_LINE) != 0;
    out->ignore_interrupts = (h.flags & FLAG_IGNORE_INTERRUPTS) != 0;
    out->nulls = h.flags & FLAG_NULLS;
    out->terminals = h.flags & FLAG_TERMINALS;
    out->columns = h.columns;
    out->rows = h.rows;
    out->start_at = last;
    out->argv[h.argc] = nullptr;
    out->env[h.envc] = nullptr;
    return OK;
}

}
