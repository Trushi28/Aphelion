#pragma once
#include "child.hpp"
#include "screens.hpp"
#include <cosmos/ttyline.hpp>

namespace pehost::console {

constexpr u32 INPUT_PROCESSED = 1;
constexpr u32 INPUT_LINE = 2;
constexpr u32 INPUT_ECHO = 4;
constexpr u32 INPUT_VT = 0x200;
constexpr u32 INPUT_USUAL = 0x1F7;
constexpr u32 INPUT_KNOWN = 0x3FF;
constexpr u32 OUTPUT_USUAL = 7;
constexpr u32 OUTPUT_KNOWN = 0x1F;
constexpr u32 MAX_SCREENS = 4;
constexpr u32 TITLE_UNITS = 256;

constexpr u32 SHIFT = 0x10;
constexpr u32 LEFT_ALT = 0x02;
constexpr u32 LEFT_CTRL = 0x08;
constexpr u32 ENHANCED = 0x100;

constexpr u32 ABORTED = 995;
constexpr u32 INTERRUPTED_EXIT = 0xC000013Au;
constexpr u16 KEY_EVENT = 1;
constexpr u8 CTRL_C = 3;
constexpr u8 CTRL_Z = 0x1A;
constexpr u8 ESCAPE = 0x1B;
constexpr u8 RUBOUT = 0x7F;

constexpr u64 SLICE_MS = 50;
constexpr u64 STUCK_MS = 1000;
constexpr u64 REPLY_MS = 300;
constexpr u32 VIEW = 256;
constexpr u32 LONGEST = 24;

struct Shared {
    volatile u32 busy;
    u32 input;
    u32 output;
    u32 attributes;
    u16 columns;
    u16 rows;
    u32 interrupts;
    u64 taken;
    u32 first;
    u32 used;
    u8 held[3072];
    u16 title[TITLE_UNITS];
    u32 output_page;
    u32 input_page;
};
static_assert(sizeof(Shared) <= PAGE);

struct Record {
    u16 type;
    u16 pad;
    i32 down;
    u16 repeat;
    u16 vk;
    u16 scan;
    u16 unit;
    u32 control;
};
static_assert(sizeof(Record) == 20);

struct ScreenInfo {
    Coord size;
    Coord cursor;
    u16 attributes;
    i16 left;
    i16 top;
    i16 right;
    i16 bottom;
    Coord largest;
};
static_assert(sizeof(ScreenInfo) == 22);

struct State {
    Shared* page = nullptr;
    u64 keys = 0;
    bool terminal[3] = {};
    bool joined = false;
    bool ignore = false;
    volatile bool closed = false;
    u32 seen = 0;
    u64 looked = 0;
    sync::Lock reading{};
    ttyline::Line line{};
    u8 text[ttyline::Line::EDIT + 8] = {};
    u32 text_at = 0;
    u32 text_end = 0;
    u16 low = 0;
    Record left[4] = {};
    u32 left_at = 0;
    u32 left_end = 0;
    CursorInfo cursor{ 25, 1 };
    i32 pushed = -1;
    u32 last_control = 0;
    sync::Lock drawing{};
    Screen screens[MAX_SCREENS] = {};
    volatile i32 shown = -1;
};

inline State g_console;

inline bool present() { return g_console.page != nullptr; }
inline u32 output_page() { return present() ? __atomic_load_n(&g_console.page->output_page, __ATOMIC_RELAXED) : CODEPAGE_UTF8; }
inline u32 input_page() { return present() ? __atomic_load_n(&g_console.page->input_page, __ATOMIC_RELAXED) : CODEPAGE_UTF8; }
inline void ignore_interrupts(bool ignore) { g_console.ignore = ignore; }

class Hold {
public:
    Hold() {
        sync::Deadline patience(STUCK_MS);
        while (__atomic_exchange_n(&g_console.page->busy, 1u, __ATOMIC_ACQUIRE)) {
            g_runtime->sleep_ms(0);
            if (patience.expired()) return;
        }
    }
    ~Hold() { __atomic_store_n(&g_console.page->busy, 0u, __ATOMIC_RELEASE); }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
};

inline i32 stream_of(u64 handle) {
    if (!present()) return -1;
    if (objects::is_object_handle(handle)) {
        sync::Host guard;
        const sync::Object* o = objects::resolve(handle);
        if (!o || o->kind != sync::OBJ_STANDARD) return -1;
        return g_console.terminal[o->count] ? o->count : -1;
    }
    const i32 stream = handle == HANDLE_STDIN ? 0 : handle == HANDLE_STDOUT ? 1 : handle == HANDLE_STDERR ? 2 : -1;
    return stream >= 0 && g_console.terminal[stream] ? stream : -1;
}

inline void say(const char* text, u32 length) {
    const u32 stream = g_console.terminal[1] ? 1 : 2;
    if (g_console.terminal[stream]) g_runtime->write_console(stream, text, length);
}

inline void hold_back(const u8* bytes, u32 n) {
    Shared& c = *g_console.page;
    for (u32 i = 0; i < n && c.used < sizeof(c.held); ++i) c.held[(c.first + c.used++) % sizeof(c.held)] = bytes[i];
}

inline void draw(u64 n, bool keep) {
    u8 bytes[128];
    while (n) {
        const i64 got = g_runtime->pipe_read(g_console.keys, bytes, n < sizeof(bytes) ? n : sizeof(bytes));
        if (got <= 0) return;
        g_console.page->taken += static_cast<u64>(got);
        n -= static_cast<u64>(got);
        if (keep) hold_back(bytes, static_cast<u32>(got));
    }
}

inline void scan() {
    State& s = g_console;
    Shared& c = *s.page;
    for (;;) {
        u8 bytes[128];
        const u64 at = s.looked > c.taken ? s.looked : c.taken;
        const i64 n = g_runtime->pipe_peek(s.keys, at - c.taken, bytes, sizeof(bytes));
        if (n == 0) s.closed = true;
        if (n <= 0) {
            s.looked = at;
            return;
        }
        i64 i = 0;
        while (i < n && !(bytes[i] == CTRL_C && (c.input & INPUT_PROCESSED))) ++i;
        s.looked = at + static_cast<u64>(i);
        if (i == n) continue;
        draw(s.looked - c.taken, true);
        draw(1, false);
        s.looked = c.taken;
        ++c.interrupts;
    }
}

inline bool ignores_interrupts() { return g_console.ignore; }

inline bool interrupt_everyone() {
    if (!present()) return false;
    {
        Hold hold;
        ++g_console.page->interrupts;
    }
    io::kick();
    return true;
}

inline u32 view(u8* out, u32 cap) {
    const Shared& c = *g_console.page;
    u32 n = 0;
    while (n < cap && n < c.used) {
        out[n] = c.held[(c.first + n) % sizeof(c.held)];
        ++n;
    }
    if (n == cap || n < c.used) return n;
    const i64 more = g_runtime->pipe_peek(g_console.keys, 0, out + n, cap - n);
    return more > 0 ? n + static_cast<u32>(more) : n;
}

inline void take(u32 n) {
    Shared& c = *g_console.page;
    const u32 ours = n < c.used ? n : c.used;
    c.first = (c.first + ours) % sizeof(c.held);
    c.used -= ours;
    draw(n - ours, false);
}

struct Key {
    u32 cp;
    u16 vk;
    u16 scan;
    u32 control;
    u32 bytes;
};

struct Special {
    u8 final;
    u8 number;
    u16 vk;
    u16 scan;
};

constexpr Special SPECIALS[] = {
    { 'A', 0, 0x26, 72 }, { 'B', 0, 0x28, 80 }, { 'C', 0, 0x27, 77 }, { 'D', 0, 0x25, 75 }, { 'H', 0, 0x24, 71 }, { 'F', 0, 0x23, 79 },
    { 'P', 0, 0x70, 59 }, { 'Q', 0, 0x71, 60 }, { 'R', 0, 0x72, 61 }, { 'S', 0, 0x73, 62 },
    { '~', 1, 0x24, 71 }, { '~', 2, 0x2D, 82 }, { '~', 3, 0x2E, 83 }, { '~', 4, 0x23, 79 }, { '~', 5, 0x21, 73 }, { '~', 6, 0x22, 81 },
    { '~', 15, 0x74, 63 }, { '~', 17, 0x75, 64 }, { '~', 18, 0x76, 65 }, { '~', 19, 0x77, 66 }, { '~', 20, 0x78, 67 }, { '~', 21, 0x79, 68 },
    { '~', 23, 0x7A, 87 }, { '~', 24, 0x7B, 88 },
};

constexpr char BASE_KEYS[] = "1234567890-=qwertyuiop[]asdfghjkl;'`\\zxcvbnm,./ ";
constexpr char SHIFT_KEYS[] = "!@#$%^&*()_+QWERTYUIOP{}ASDFGHJKL:\"~|ZXCVBNM<>? ";
constexpr u8 KEY_SCANS[] = { 2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
                             30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 57 };
static_assert(sizeof(BASE_KEYS) == sizeof(SHIFT_KEYS) && sizeof(BASE_KEYS) == sizeof(KEY_SCANS) + 1);

constexpr u16 vk_of(char base) {
    if (base >= 'a' && base <= 'z') return static_cast<u16>(base - 'a' + 'A');
    switch (base) {
        case ';': return 0xBA;
        case '=': return 0xBB;
        case ',': return 0xBC;
        case '-': return 0xBD;
        case '.': return 0xBE;
        case '/': return 0xBF;
        case '`': return 0xC0;
        case '[': return 0xDB;
        case '\\': return 0xDC;
        case ']': return 0xDD;
        case '\'': return 0xDE;
        default: return static_cast<u16>(base);
    }
}

inline Key plain_key(u8 c) {
    switch (c) {
        case '\r': return { '\r', 0x0D, 28, 0, 1 };
        case '\t': return { '\t', 0x09, 15, 0, 1 };
        case RUBOUT: return { '\b', 0x08, 14, 0, 1 };
        case ESCAPE: return { ESCAPE, 0x1B, 1, 0, 1 };
        default: break;
    }
    const char typed = static_cast<char>(c);
    const char base = c == 0 ? ' ' : c <= 26 ? static_cast<char>(c + 'a' - 1) : c < 0x20 ? "[\\]6-"[c - ESCAPE] : typed;
    for (u32 i = 0; i < sizeof(KEY_SCANS); ++i) {
        if (c >= 0x20 && typed == SHIFT_KEYS[i] && typed != BASE_KEYS[i]) return { c, vk_of(BASE_KEYS[i]), KEY_SCANS[i], SHIFT, 1 };
        if (base == BASE_KEYS[i]) return { c, vk_of(base), KEY_SCANS[i], c < 0x20 ? LEFT_CTRL : 0, 1 };
    }
    return { c, 0, 0, 0, 1 };
}

inline u32 character(const u8* p, u32 n, u32* at) {
    utf8::Decoder decoder;
    u32 out[2] = {};
    while (*at < n) {
        const u32 made = decoder.feed(p[*at], out);
        if (made < 2) ++*at;
        if (made) return out[0];
    }
    return decoder.finish(out) ? out[0] : 0;
}

inline bool whole(u32 used, u32 have) { return used < have && (have < VIEW || have - used >= LONGEST); }

inline Key decode(const u8* p, u32 n) {
    if (p[0] != ESCAPE || n == 1) {
        if (p[0] < 0x80) return plain_key(p[0]);
        u32 at = 0;
        const u32 cp = character(p, n, &at);
        return { cp, 0, 0, 0, at };
    }
    if ((p[1] != '[' && p[1] != 'O') || n == 2) {
        Key k = decode(p + 1, n - 1);
        k.control |= LEFT_ALT;
        ++k.bytes;
        return k;
    }
    u32 value[2] = {};
    u32 field = 0;
    u32 i = 2;
    while (i < n && i < LONGEST && (p[i] < 0x40 || p[i] > 0x7E)) {
        if (p[i] == ';') field += field < 2 ? 1 : 0;
        else if (p[i] >= '0' && p[i] <= '9' && field < 2 && value[field] < 1000) value[field] = value[field] * 10 + p[i] - '0';
        ++i;
    }
    Key k{ 0, 0, 0, 0, i < n ? i + 1 : n };
    if (i == n) return k;
    const u32 held = value[1] ? value[1] - 1 : 0;
    k.control = (held & 1 ? SHIFT : 0) | (held & 2 ? LEFT_ALT : 0) | (held & 4 ? LEFT_CTRL : 0);
    if (p[i] == 'Z') return { '\t', 0x09, 15, SHIFT, k.bytes };
    for (const Special& s : SPECIALS) {
        if (s.final != p[i] || (s.number && s.number != value[0])) continue;
        k.vk = s.vk;
        k.scan = s.scan;
        if (s.vk < 0x70) k.control |= ENHANCED;
        break;
    }
    return k;
}

inline bool interrupted_since(u32 mark) { return __atomic_load_n(&g_console.page->interrupts, __ATOMIC_RELAXED) != mark; }

inline void wait_for_keys(u64 most) {
    IoWait entry{ g_console.keys, IO_READABLE | IO_HANGUP, 0 };
    g_runtime->io_wait(&entry, 1, most < SLICE_MS ? most : SLICE_MS);
}

enum class Got { Text, Aborted, Ended };

constexpr ttyline::Settings line_settings(bool echo) {
    ttyline::Settings s{};
    s.canonical = s.echo_erase = s.echo_kill = s.erase_on_kill = s.echo_control = s.cr_to_newline = true;
    s.echo = echo;
    s.erase = RUBOUT;
    s.kill = ESCAPE;
    return s;
}

inline void feed_line(const Key& k, const ttyline::Settings& settings) {
    if (!k.cp || (k.control & LEFT_ALT)) return;
    char bytes[4];
    const u32 n = k.cp == '\b' ? 1 : utf8::encode(k.cp, bytes);
    if (k.cp == '\b') bytes[0] = RUBOUT;
    for (u32 i = 0; i < n; ++i) g_console.line.feed(static_cast<u8>(bytes[i]), settings, &say);
}

inline void put_text(u32 cp) { g_console.text_end += utf8::encode(cp, reinterpret_cast<char*>(g_console.text + g_console.text_end)); }

inline Got fill() {
    State& s = g_console;
    if (s.text_at < s.text_end) return Got::Text;
    s.text_at = s.text_end = 0;
    u32 mark = 0;
    {
        Hold hold;
        mark = s.page->interrupts;
    }
    for (;;) {
        const u32 mode = __atomic_load_n(&s.page->input, __ATOMIC_RELAXED);
        const ttyline::Settings settings = line_settings((mode & INPUT_ECHO) != 0);
        bool idle = false;
        {
            Hold hold;
            scan();
            u8 bytes[VIEW];
            const u32 n = interrupted_since(mark) ? 0 : view(bytes, sizeof(bytes));
            idle = n == 0;
            u32 used = 0;
            if (mode & INPUT_LINE) {
                while (whole(used, n) && !s.line.readable()) {
                    const Key k = decode(bytes + used, n - used);
                    used += k.bytes;
                    feed_line(k, settings);
                }
            } else if (mode & INPUT_VT) {
                for (; used < n; ++used) s.text[s.text_end++] = bytes[used];
            } else {
                while (whole(used, n)) {
                    const Key k = decode(bytes + used, n - used);
                    used += k.bytes;
                    if (k.cp) put_text(k.cp);
                }
            }
            take(used);
        }
        if (interrupted_since(mark)) {
            if ((mode & INPUT_LINE) && settings.echo) say("^C\n", 3);
            s.line.flush();
            s.text_end = 0;
            return Got::Aborted;
        }
        if (s.line.readable()) {
            s.text_end = s.line.read(s.text, ttyline::Line::EDIT + 2, true);
            if (s.text_end && s.text[s.text_end - 1] == '\n') {
                s.text[s.text_end - 1] = '\r';
                s.text[s.text_end++] = '\n';
            }
        }
        if (s.text_end) return Got::Text;
        if (idle && s.closed) return Got::Ended;
        if (idle) wait_for_keys(SLICE_MS);
    }
}

inline Got read_bytes(void* buffer, u32 cap, bool file, u32* got) {
    State& s = g_console;
    *got = 0;
    if (!cap) return Got::Text;
    sync::Guard guard(s.reading);
    const Got result = fill();
    if (result != Got::Text) return result;
    if (file && s.text_at == 0 && s.text[0] == CTRL_Z && (s.page->input & INPUT_LINE)) {
        s.text_at = s.text_end;
        return Got::Text;
    }
    u8* out = static_cast<u8*>(buffer);
    const u32 page = input_page();
    if (!codepages::known(page)) {
        while (*got < cap && s.text_at < s.text_end) out[(*got)++] = s.text[s.text_at++];
        return Got::Text;
    }
    while (*got < cap && s.text_at < s.text_end) {
        const u32 cp = character(s.text, s.text_end, &s.text_at);
        if (cp > 0xFFFF || !codepages::narrow(page, static_cast<u16>(cp), &out[*got])) out[*got] = '?';
        ++*got;
    }
    return Got::Text;
}

inline Got read_units(u16* out, u32 cap, u32* got) {
    State& s = g_console;
    *got = 0;
    if (!cap) return Got::Text;
    sync::Guard guard(s.reading);
    if (s.low) {
        out[(*got)++] = s.low;
        s.low = 0;
    }
    if (*got == 0) {
        const Got result = fill();
        if (result != Got::Text) return result;
    }
    while (*got < cap && s.text_at < s.text_end) {
        const u32 cp = character(s.text, s.text_end, &s.text_at);
        if (cp < 0x10000) {
            out[(*got)++] = static_cast<u16>(cp);
            continue;
        }
        out[(*got)++] = static_cast<u16>(0xD800 + ((cp - 0x10000) >> 10));
        const u16 low = static_cast<u16>(0xDC00 + ((cp - 0x10000) & 0x3FF));
        if (*got < cap) out[(*got)++] = low;
        else s.low = low;
    }
    return Got::Text;
}

inline u32 records_of(const Key& k, Record* out) {
    if (!k.vk && !k.cp) return 0;
    u16 units[2] = { static_cast<u16>(k.cp), 0 };
    u32 count = 1;
    if (k.cp >= 0x10000) {
        units[0] = static_cast<u16>(0xD800 + ((k.cp - 0x10000) >> 10));
        units[1] = static_cast<u16>(0xDC00 + ((k.cp - 0x10000) & 0x3FF));
        count = 2;
    }
    u32 n = 0;
    for (u32 i = 0; i < count; ++i)
        for (i32 down = 1; down >= 0; --down) out[n++] = Record{ KEY_EVENT, 0, down, 1, k.vk, k.scan, units[i], k.control };
    return n;
}

inline u32 records(Record* out, u32 cap, bool consume) {
    State& s = g_console;
    Hold hold;
    scan();
    u32 n = 0;
    u32 at = s.left_at;
    while (n < cap && at < s.left_end) {
        if (out) out[n] = s.left[at];
        ++n;
        ++at;
    }
    if (consume) s.left_at = at;
    u8 bytes[VIEW];
    const u32 have = view(bytes, sizeof(bytes));
    u32 used = 0;
    while (n < cap && whole(used, have)) {
        const Key k = decode(bytes + used, have - used);
        Record made[4];
        const u32 count = records_of(k, made);
        used += k.bytes;
        u32 i = 0;
        for (; i < count && n < cap; ++i, ++n)
            if (out) out[n] = made[i];
        if (!consume || i == count) continue;
        s.left_at = 0;
        s.left_end = count - i;
        for (u32 j = i; j < count; ++j) s.left[j - i] = made[j];
    }
    if (consume) take(used);
    return n;
}

inline u32 bytes_of(const Record& r, u32 pending, u8* out) {
    u32 n = 0;
    if (r.unit) {
        if ((r.control & LEFT_ALT)) out[n++] = ESCAPE;
        if (r.unit == '\b') {
            out[n++] = RUBOUT;
            return n;
        }
        const u32 cp = pending && r.unit >= 0xDC00 && r.unit < 0xE000 ? 0x10000 + ((pending - 0xD800) << 10) + (r.unit - 0xDC00u) : r.unit;
        return n + utf8::encode(cp, reinterpret_cast<char*>(out + n));
    }
    for (const Special& s : SPECIALS) {
        if (s.vk != r.vk) continue;
        const u32 held = 1 + (r.control & SHIFT ? 1 : 0) + (r.control & LEFT_ALT ? 2 : 0) + (r.control & LEFT_CTRL ? 4 : 0);
        char* text = reinterpret_cast<char*>(out);
        text[n++] = '\x1b';
        text[n++] = '[';
        n += number(text + n, s.number ? s.number : 1u);
        text[n++] = ';';
        n += number(text + n, held);
        text[n++] = static_cast<char>(s.final);
        return n;
    }
    return 0;
}

inline void unread(const Record* r, u32 count) {
    Hold hold;
    scan();
    draw(sizeof(g_console.page->held), true);
    u32 high = 0;
    for (u32 i = 0; i < count; ++i) {
        if (!r[i].down) continue;
        if (r[i].unit >= 0xD800 && r[i].unit < 0xDC00) {
            high = r[i].unit;
            continue;
        }
        u8 bytes[LONGEST];
        const u32 n = bytes_of(r[i], high, bytes);
        high = 0;
        for (u32 k = 0; k < (r[i].repeat ? r[i].repeat : 1u) && k < 64; ++k) hold_back(bytes, n);
    }
}

inline bool input_ready() { return present() && records(nullptr, 1, false) != 0; }

inline void forget_keys() {
    State& s = g_console;
    s.left_at = s.left_end = 0;
    Hold hold;
    scan();
    s.page->used = 0;
    u8 bytes[VIEW];
    while (const u32 n = view(bytes, sizeof(bytes))) take(n);
}

inline bool find_reply(const u8* p, u32 n, u32* from, u32* to, Coord* where) {
    for (u32 i = 0; i + 1 < n; ++i) {
        if (p[i] != ESCAPE || p[i + 1] != '[') continue;
        u32 value[2] = {};
        u32 field = 0;
        u32 j = i + 2;
        for (; j < n && j - i < LONGEST; ++j) {
            if (p[j] == ';' && field == 0) field = 1;
            else if (p[j] >= '0' && p[j] <= '9' && value[field] < 10000) value[field] = value[field] * 10 + p[j] - '0';
            else break;
        }
        if (j == n || p[j] != 'R' || field != 1 || !value[0] || !value[1]) continue;
        *from = i;
        *to = j + 1;
        *where = Coord{ static_cast<i16>(value[1] - 1), static_cast<i16>(value[0] - 1) };
        return true;
    }
    return false;
}

inline bool cursor_at(Coord* where) {
    Hold hold;
    scan();
    sync::Deadline patience(REPLY_MS);
    say("\x1b[6n", 4);
    while (!patience.expired()) {
        u8 bytes[VIEW];
        const i64 n = g_runtime->pipe_peek(g_console.keys, 0, bytes, sizeof(bytes));
        u32 from = 0;
        u32 to = 0;
        if (n > 0 && find_reply(bytes, static_cast<u32>(n), &from, &to, where)) {
            draw(from, true);
            draw(to - from, false);
            return true;
        }
        if (n == 0) return false;
        if (n == static_cast<i64>(sizeof(bytes))) draw(sizeof(bytes) - LONGEST, true);
        else if (n > 0) g_runtime->sleep_ms(1);
        else wait_for_keys(patience.remaining());
    }
    return false;
}

inline void move_to(Coord at) { Brush(&say).move(static_cast<u32>(at.x), static_cast<u32>(at.y)); }
inline void colour(u32 attributes) { Brush(&say).colour(attributes); }

inline void show(i32 index) {
    State& s = g_console;
    if (s.shown == index) return;
    if (s.shown < 0) say("\x1b[?1049h", 8);
    s.shown = index;
    if (index >= 0) {
        s.screens[index].all_dirty();
        s.screens[index].paint(&say);
        return;
    }
    Brush b(&say);
    b.add("\x1b[?1049l").colour(s.page->attributes).add(s.cursor.visible ? "\x1b[?25h" : "\x1b[?25l");
}

inline void leave_screens() {
    if (present() && g_console.shown >= 0) show(-1);
}

class Aside {
public:
    Aside() {
        if (!present()) return;
        sync::acquire(g_console.drawing);
        held_ = true;
        shown_ = g_console.shown;
        if (shown_ >= 0) show(-1);
    }
    ~Aside() {
        if (!held_) return;
        if (shown_ >= 0) show(shown_);
        sync::release(g_console.drawing);
    }
    Aside(const Aside&) = delete;
    Aside& operator=(const Aside&) = delete;

private:
    bool held_ = false;
    i32 shown_ = -1;
};

inline i64 write_primary(u32 stream, const void* data, u32 length) {
    if (g_console.shown < 0 || !g_console.terminal[stream]) return g_runtime->write_console(stream, data, length);
    Aside aside;
    return g_runtime->write_console(stream, data, length);
}

inline i64 write_bytes(u32 stream, const void* data, u32 length) {
    const u32 page = output_page();
    if (!codepages::known(page) || !g_console.terminal[stream]) return write_primary(stream, data, length);
    const u8* bytes = static_cast<const u8*>(data);
    char text[384];
    for (u32 at = 0; at < length;) {
        u32 n = 0;
        while (at < length && n + 3 <= sizeof(text)) {
            u16 unit = 0;
            codepages::wide(page, bytes[at++], &unit);
            n += utf8::encode(unit, text + n);
        }
        if (write_primary(stream, text, n) < 0) return -1;
    }
    return length;
}

inline i32 screen_at(u64 handle) {
    if (!present() || !objects::is_object_handle(handle)) return -1;
    sync::Host guard;
    const sync::Object* o = objects::resolve(handle);
    return o && o->kind == sync::OBJ_SCREEN ? o->count : -1;
}

class OnScreen {
public:
    explicit OnScreen(u64 handle) : index_(screen_at(handle)) {
        if (index_ < 0) return;
        sync::acquire(g_console.drawing);
        if (g_console.screens[index_].cells) return;
        sync::release(g_console.drawing);
        index_ = -1;
    }
    ~OnScreen() {
        if (index_ < 0) return;
        if (changed_ && g_console.shown == index_) g_console.screens[index_].paint(&say);
        sync::release(g_console.drawing);
    }
    OnScreen(const OnScreen&) = delete;
    OnScreen& operator=(const OnScreen&) = delete;

    explicit operator bool() const { return index_ >= 0; }
    Screen* operator->() {
        changed_ = true;
        return &g_console.screens[index_];
    }
    const Screen& read() const { return g_console.screens[index_]; }
    i32 index() const { return index_; }

private:
    i32 index_;
    bool changed_ = false;
};

inline void drop_screen(u32 index) {
    if (!present() || index >= MAX_SCREENS) return;
    sync::Guard guard(g_console.drawing);
    if (g_console.shown == static_cast<i32>(index)) show(-1);
    g_world.heap.free(g_console.screens[index].cells);
    g_console.screens[index] = Screen{};
}

inline bool write_screen(u64 handle, const void* data, u32 length, u32 page, i32* result, u32* written) {
    OnScreen screen(handle);
    if (!screen) return false;
    u16 units[256];
    const u8* bytes = static_cast<const u8*>(data);
    bool bell = false;
    for (u32 at = 0; at < length;) {
        u32 n = length - at < 256 ? length - at : 256;
        const bool table = codepages::known(page);
        while (!table && n > 1 && at + n < length && (bytes[at + n] & 0xC0) == 0x80 && n + 4 > 256) --n;
        const i64 made = table ? codepages::to_wide(page, bytes + at, n, units, 256) : codec::utf8_to_utf16(bytes + at, n, units, 256, false);
        if (made > 0) bell |= screen->write(units, static_cast<u64>(made));
        at += n;
    }
    if (bell) say("\a", 1);
    if (written) *written = length;
    *result = 1;
    return true;
}

inline bool inside(Coord at) { return at.x >= 0 && at.y >= 0 && at.x < g_console.page->columns && at.y < g_console.page->rows; }

inline bool company() {
    for (const io::Child& c : io::g_state.children)
        if (c.used && c.running) return true;
    return g_console.joined;
}

inline bool watched(IoWait* entry, u64* patience) {
    State& s = g_console;
    if (!present() || s.closed) return false;
    if (company()) *patience = SLICE_MS;
    if (s.looked > __atomic_load_n(&s.page->taken, __ATOMIC_RELAXED)) {
        *patience = SLICE_MS;
        return false;
    }
    *entry = IoWait{ s.keys, IO_READABLE | IO_HANGUP, 0 };
    return true;
}

inline void interrupt(u32 event);

inline void attend() {
    State& s = g_console;
    if (!present()) return;
    bool news = false;
    u32 now = 0;
    {
        Hold hold;
        const u64 before = s.looked;
        scan();
        news = s.looked != before;
        now = s.page->interrupts;
    }
    if (news) objects::changed();
    if (now == s.seen) return;
    s.seen = now;
    if (!s.ignore) interrupt(0);
}

struct Setup {
    void* page;
    u64 keys;
    bool terminal[3];
    u16 columns;
    u16 rows;
    bool joined;
    bool ignore;
    const char* title;
};

inline bool begin(const Setup& setup) {
    State& s = g_console;
    s = State{};
    if (!setup.page || !setup.keys || !g_runtime->pipe_peek || !g_runtime->pipe_read || !g_runtime->io_wait || !g_runtime->sleep_ms) return false;
    Shared* page = static_cast<Shared*>(setup.page);
    if (!setup.joined) {
        page->input = INPUT_USUAL;
        page->output = OUTPUT_USUAL;
        page->attributes = PLAIN;
        page->output_page = page->input_page = CODEPAGE_UTF8;
        page->columns = setup.columns;
        page->rows = setup.rows;
    }
    for (u32 i = 0; i < 3; ++i) s.terminal[i] = setup.terminal[i];
    for (u32 i = 0; !setup.joined && setup.title && setup.title[i] && i + 1 < TITLE_UNITS; ++i) page->title[i] = static_cast<u8>(setup.title[i]);
    s.keys = setup.keys;
    s.joined = setup.joined;
    s.ignore = setup.ignore;
    s.seen = page->interrupts;
    s.looked = page->taken;
    s.page = page;
    objects::g_keyboard.kind = sync::OBJ_STANDARD;
    sync::Host guard;
    io::recount();
    return io::start();
}

}

namespace pehost::console {

inline i32 not_console() {
    set_last_error(ERROR_INVALID_HANDLE);
    return 0;
}

inline i32 bad_parameter() {
    set_last_error(ERROR_INVALID_PARAMETER);
    return 0;
}

inline i32 choose_page(u32 page, bool input) {
    if (page != CODEPAGE_UTF8 && (!codepages::known(page) || !present())) return bad_parameter();
    if (present()) __atomic_store_n(input ? &g_console.page->input_page : &g_console.page->output_page, page, __ATOMIC_RELAXED);
    return 1;
}

inline bool is_input(u64 handle) { return console::stream_of(handle) == 0; }
inline bool is_output(u64 handle) { return console::stream_of(handle) > 0; }

inline i32 finish_read(console::Got got) {
    set_last_error(got == console::Got::Aborted ? console::ABORTED : got == console::Got::Ended ? ERROR_BROKEN_PIPE : 0);
    return got != console::Got::Ended;
}

inline i32 read_file(void* buffer, u32 length, u32* read) {
    u32 got = 0;
    const Got result = read_bytes(buffer, length, true, &got);
    if (read) *read = got;
    return finish_read(result);
}

}

namespace pehost::win32 {

PEHOST_WINAPI inline i32 GetConsoleMode(uptr handle, u32* mode) {
    if (console::OnScreen screen(handle); screen) {
        if (!mode) return console::bad_parameter();
        *mode = screen.read().mode;
        return 1;
    }
    const i32 stream = console::stream_of(handle);
    if (stream < 0) return console::not_console();
    if (!mode) return console::bad_parameter();
    *mode = stream == 0 ? console::g_console.page->input : console::g_console.page->output;
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleMode(uptr handle, u32 mode) {
    if (console::OnScreen screen(handle); screen) {
        if (mode & ~console::SCREEN_MODES) return console::bad_parameter();
        screen->mode = mode;
        return 1;
    }
    const i32 stream = console::stream_of(handle);
    if (stream < 0) return console::not_console();
    if (mode & ~(stream == 0 ? console::INPUT_KNOWN : console::OUTPUT_KNOWN)) return console::bad_parameter();
    if (stream == 0 && (mode & console::INPUT_ECHO) && !(mode & console::INPUT_LINE)) return console::bad_parameter();
    console::Hold hold;
    if (stream == 0) console::scan();
    (stream == 0 ? console::g_console.page->input : console::g_console.page->output) = mode;
    return 1;
}

PEHOST_WINAPI inline i32 ReadConsoleW(uptr handle, void* buffer, u32 count, u32* read, void*) {
    if (read) *read = 0;
    if (!console::is_input(handle)) return console::not_console();
    if (!read || (!buffer && count)) return console::bad_parameter();
    memory::open_for_write(buffer, static_cast<u64>(count) * 2);
    return console::finish_read(console::read_units(static_cast<u16*>(buffer), count, read));
}

PEHOST_WINAPI inline i32 ReadConsoleA(uptr handle, void* buffer, u32 count, u32* read, void*) {
    if (read) *read = 0;
    if (!console::is_input(handle)) return console::not_console();
    if (!read || (!buffer && count)) return console::bad_parameter();
    memory::open_for_write(buffer, count);
    return console::finish_read(console::read_bytes(buffer, count, false, read));
}

inline i32 console_records(u64 handle, void* records, u32 count, u32* read, bool wide, bool consume) {
    if (!console::is_input(handle)) return console::not_console();
    if (!read || !records || !count) return console::bad_parameter();
    memory::open_for_write(records, static_cast<u64>(count) * sizeof(console::Record));
    console::Record* out = static_cast<console::Record*>(records);
    while (!(*read = console::records(out, count, consume)) && consume) {
        if (console::g_console.closed) {
            set_last_error(ERROR_BROKEN_PIPE);
            return 0;
        }
        console::wait_for_keys(console::SLICE_MS);
    }
    if (consume && *read) console::g_console.last_control = out[*read - 1].control;
    const u32 page = console::input_page();
    for (u32 i = 0; !wide && i < *read; ++i) {
        u8 byte = '?';
        if (out[i].unit > 0x7F) out[i].unit = codepages::known(page) && codepages::narrow(page, out[i].unit, &byte) ? byte : '?';
    }
    return 1;
}

PEHOST_WINAPI inline i32 ReadConsoleInputW(uptr handle, void* records, u32 count, u32* read) { return console_records(handle, records, count, read, true, true); }
PEHOST_WINAPI inline i32 ReadConsoleInputA(uptr handle, void* records, u32 count, u32* read) { return console_records(handle, records, count, read, false, true); }
PEHOST_WINAPI inline i32 PeekConsoleInputW(uptr handle, void* records, u32 count, u32* read) { return console_records(handle, records, count, read, true, false); }
PEHOST_WINAPI inline i32 PeekConsoleInputA(uptr handle, void* records, u32 count, u32* read) { return console_records(handle, records, count, read, false, false); }

PEHOST_WINAPI inline i32 GetNumberOfConsoleInputEvents(uptr handle, u32* count) {
    if (!console::is_input(handle)) return console::not_console();
    if (!count) return console::bad_parameter();
    *count = console::records(nullptr, ~0u, false);
    return 1;
}

PEHOST_WINAPI inline i32 FlushConsoleInputBuffer(uptr handle) {
    if (!console::is_input(handle)) return console::not_console();
    console::forget_keys();
    return 1;
}

PEHOST_WINAPI inline i32 GetConsoleScreenBufferInfo(uptr handle, void* info) {
    if (console::OnScreen screen(handle); screen) {
        if (!info) return console::bad_parameter();
        const console::Screen& s = screen.read();
        const console::Coord size{ static_cast<i16>(s.columns), static_cast<i16>(s.rows) };
        *static_cast<console::ScreenInfo*>(info) = { size, s.cursor, s.look_of(s.pen), 0, 0, static_cast<i16>(size.x - 1), static_cast<i16>(size.y - 1), size };
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    if (!info) return console::bad_parameter();
    const console::Shared& c = *console::g_console.page;
    console::Coord cursor{};
    console::Aside aside;
    if (!console::cursor_at(&cursor)) {
        set_last_error(ERROR_TIMEOUT);
        return 0;
    }
    const console::Coord size{ static_cast<i16>(c.columns), static_cast<i16>(c.rows) };
    *static_cast<console::ScreenInfo*>(info) = { size, cursor, static_cast<u16>(c.attributes), 0, 0, static_cast<i16>(size.x - 1), static_cast<i16>(size.y - 1), size };
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleCursorPosition(uptr handle, console::Coord at) {
    if (console::OnScreen screen(handle); screen) {
        if (!console::inside(at)) return console::bad_parameter();
        screen->place(at);
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    if (!console::inside(at)) return console::bad_parameter();
    console::Aside aside;
    console::move_to(at);
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleTextAttribute(uptr handle, u16 attributes) {
    if (console::OnScreen screen(handle); screen) {
        screen->use(attributes);
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    console::Aside aside;
    console::g_console.page->attributes = attributes;
    console::colour(attributes);
    return 1;
}

PEHOST_WINAPI inline i32 GetConsoleCursorInfo(uptr handle, void* info) {
    if (console::OnScreen screen(handle); screen) {
        if (!info) return console::bad_parameter();
        *static_cast<console::CursorInfo*>(info) = screen.read().look;
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    if (!info) return console::bad_parameter();
    *static_cast<console::CursorInfo*>(info) = console::g_console.cursor;
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleCursorInfo(uptr handle, const void* info) {
    const console::CursorInfo* wanted = static_cast<const console::CursorInfo*>(info);
    const bool sound = wanted && wanted->size >= 1 && wanted->size <= 100;
    if (console::OnScreen screen(handle); screen) {
        if (!sound) return console::bad_parameter();
        screen->look = { wanted->size, wanted->visible != 0 };
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    if (!sound) return console::bad_parameter();
    console::Aside aside;
    console::g_console.cursor = { wanted->size, wanted->visible != 0 };
    console::say(wanted->visible ? "\x1b[?25h" : "\x1b[?25l", 6);
    return 1;
}

inline i32 fill_characters(u64 handle, u32 cp, u32 count, console::Coord at, u32* written) {
    if (written) *written = 0;
    if (console::OnScreen screen(handle); screen) {
        if (!written || !console::inside(at)) return console::bad_parameter();
        *written = screen->fill(static_cast<u16>(cp), count, at);
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    if (!written || !console::inside(at)) return console::bad_parameter();
    console::Aside aside;
    const console::Shared& c = *console::g_console.page;
    const u32 room = static_cast<u32>(c.rows - at.y) * c.columns - static_cast<u32>(at.x);
    const u32 n = count < room ? count : room;
    char text[256];
    u32 used = 0;
    console::say("\x1b" "7", 2);
    console::move_to(at);
    for (u32 i = 0; i < n; ++i) {
        used += utf8::encode(cp < 0x20 ? ' ' : cp, text + used);
        if (used + 4 <= sizeof(text) && i + 1 < n) continue;
        console::say(text, used);
        used = 0;
    }
    console::say("\x1b" "8", 2);
    *written = n;
    return 1;
}

PEHOST_WINAPI inline i32 FillConsoleOutputCharacterW(uptr handle, u16 unit, u32 count, console::Coord at, u32* written) { return fill_characters(handle, unit, count, at, written); }
PEHOST_WINAPI inline i32 FillConsoleOutputCharacterA(uptr handle, char c, u32 count, console::Coord at, u32* written) { return fill_characters(handle, static_cast<u8>(c), count, at, written); }

PEHOST_WINAPI inline uptr CreateConsoleScreenBuffer(u32, u32, const void* security, u32 flags, const void* data) {
    using namespace console;
    if (!present()) {
        set_last_error(ERROR_INVALID_HANDLE);
        return INVALID_HANDLE;
    }
    if (flags != 1 || data) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE;
    }
    State& s = g_console;
    const u32 cells = static_cast<u32>(s.page->columns) * s.page->rows;
    Spot* memory = static_cast<Spot*>(g_world.heap.alloc(cells * sizeof(Spot)));
    u32 index = 0;
    {
        sync::Guard guard(s.drawing);
        while (index < MAX_SCREENS && s.screens[index].cells) ++index;
        if (memory && index < MAX_SCREENS) s.screens[index].begin(memory, s.page->columns, s.page->rows, static_cast<u16>(s.page->attributes));
    }
    u64 handle = 0;
    if (memory && index < MAX_SCREENS) {
        sync::Host guard;
        handle = io::new_handle(sync::OBJ_SCREEN, index, io::inherits(security));
    }
    if (handle) return handle;
    if (memory && index < MAX_SCREENS) drop_screen(index);
    else if (memory) g_world.heap.free(memory);
    set_last_error(ERROR_NOT_ENOUGH_MEMORY);
    return INVALID_HANDLE;
}

PEHOST_WINAPI inline i32 SetConsoleActiveScreenBuffer(uptr handle) {
    if (console::OnScreen screen(handle); screen) {
        console::show(screen.index());
        return 1;
    }
    if (!console::is_output(handle)) return console::not_console();
    sync::Guard guard(console::g_console.drawing);
    console::show(-1);
    return 1;
}

PEHOST_WINAPI inline i32 WriteConsoleOutputW(uptr handle, const void* cells, console::Coord size, console::Coord from, console::Area* region) {
    using namespace console;
    if (screen_at(handle) < 0 && !is_output(handle)) return not_console();
    if (!cells || !region) return bad_parameter();
    memory::open_for_write(region, sizeof(*region));
    const Cell* source = static_cast<const Cell*>(cells);
    Blit b;
    if (!clip(size, from, *region, g_console.page->columns, g_console.page->rows, &b)) {
        region->right = static_cast<i16>(region->left - 1);
        region->bottom = static_cast<i16>(region->top - 1);
        return 1;
    }
    *region = b.to;
    if (OnScreen screen(handle); screen) {
        screen->blit(source, static_cast<u32>(size.x), b);
        return 1;
    }
    Aside aside;
    Brush brush(&say);
    brush.add("\x1b" "7");
    for (i32 y = b.to.top; y <= b.to.bottom; ++y) {
        brush.move(static_cast<u32>(b.to.left), static_cast<u32>(y));
        brush.cells(source + static_cast<u64>(b.from_y + static_cast<u32>(y - b.to.top)) * static_cast<u32>(size.x) + b.from_x, static_cast<u32>(b.to.right - b.to.left + 1));
    }
    brush.add("\x1b" "8").colour(g_console.page->attributes);
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleScreenBufferSize(uptr handle, console::Coord size) {
    if (console::screen_at(handle) < 0 && !console::is_output(handle)) return console::not_console();
    const console::Shared& c = *console::g_console.page;
    return size.x == c.columns && size.y == c.rows ? 1 : console::bad_parameter();
}

PEHOST_WINAPI inline i32 SetConsoleWindowInfo(uptr handle, i32 absolute, const console::Area* window) {
    if (console::screen_at(handle) < 0 && !console::is_output(handle)) return console::not_console();
    if (!window) return console::bad_parameter();
    const console::Shared& c = *console::g_console.page;
    const i32 right = window->right - (absolute ? c.columns - 1 : 0);
    const i32 bottom = window->bottom - (absolute ? c.rows - 1 : 0);
    return window->left || window->top || right || bottom ? console::bad_parameter() : 1;
}

PEHOST_WINAPI inline console::Coord GetLargestConsoleWindowSize(uptr handle) {
    if (console::screen_at(handle) < 0 && !console::is_output(handle)) {
        console::not_console();
        return { 0, 0 };
    }
    const console::Shared& c = *console::g_console.page;
    return { static_cast<i16>(c.columns), static_cast<i16>(c.rows) };
}

inline i32 no_font(u64 handle, const void* font) {
    if (console::screen_at(handle) < 0 && !console::is_output(handle)) return console::not_console();
    if (!font) return console::bad_parameter();
    set_last_error(ERROR_NOT_SUPPORTED);
    return 0;
}

PEHOST_WINAPI inline i32 GetCurrentConsoleFontEx(uptr handle, i32, void* font) { return no_font(handle, font); }
PEHOST_WINAPI inline i32 SetCurrentConsoleFontEx(uptr handle, i32, const void* font) { return no_font(handle, font); }

PEHOST_WINAPI inline uptr GetConsoleWindow() { return 0; }

PEHOST_WINAPI inline u32 GetConsoleTitleW(u16* out, u32 size) {
    if (!console::present() || !out || !size) return static_cast<u32>(console::present() ? console::bad_parameter() : console::not_console());
    console::Hold hold;
    const u16* title = console::g_console.page->title;
    u32 n = 0;
    for (; title[n]; ++n)
        if (n + 1 < size) out[n] = title[n];
    out[n + 1 < size ? n : size - 1] = 0;
    return n;
}

PEHOST_WINAPI inline u32 GetConsoleTitleA(char* out, u32 size) {
    u16 wide[console::TITLE_UNITS];
    char text[console::TITLE_UNITS * 3 + 1];
    if (!out || !size) return static_cast<u32>(console::bad_parameter());
    if (!console::present()) return static_cast<u32>(console::not_console());
    const u32 units = GetConsoleTitleW(wide, console::TITLE_UNITS);
    const i64 n = codec::utf16_to_utf8(wide, units, reinterpret_cast<u8*>(text), sizeof(text) - 1, false);
    const u32 have = n > 0 ? static_cast<u32>(n) : 0;
    u32 kept = have < size ? have : size - 1;
    while (kept < have && kept && (static_cast<u8>(text[kept]) & 0xC0) == 0x80) --kept;
    for (u32 i = 0; i < kept; ++i) out[i] = text[i];
    out[kept] = 0;
    return have;
}

PEHOST_WINAPI inline i32 SetConsoleTitleW(const u16* title) {
    using namespace console;
    if (!present()) return not_console();
    if (!title) return bad_parameter();
    u32 n = 0;
    while (n < TITLE_UNITS && title[n]) ++n;
    if (n == TITLE_UNITS) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    char text[TITLE_UNITS * 3];
    const i64 bytes = codec::utf16_to_utf8(title, n, reinterpret_cast<u8*>(text), sizeof(text), false);
    {
        Hold hold;
        for (u32 i = 0; i <= n; ++i) g_console.page->title[i] = title[i];
    }
    for (i64 i = 0; i < bytes; ++i)
        if (static_cast<u8>(text[i]) < 0x20 || text[i] == 0x7F) text[i] = ' ';
    sync::Guard guard(g_console.drawing);
    say("\x1b]0;", 4);
    if (bytes > 0) say(text, static_cast<u32>(bytes));
    say("\a", 1);
    return 1;
}

PEHOST_WINAPI inline i32 SetConsoleTitleA(const char* title) {
    if (!title) return console::bad_parameter();
    u16 wide[console::TITLE_UNITS];
    u32 n = 0;
    while (n < console::TITLE_UNITS * 3 && title[n]) ++n;
    const i64 units = title[n] ? -1 : codec::utf8_to_utf16(reinterpret_cast<const u8*>(title), n, wide, console::TITLE_UNITS - 1, false);
    if (units < 0) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return 0;
    }
    wide[units] = 0;
    return SetConsoleTitleW(wide);
}

inline i32 write_records(u64 handle, const void* records, u32 count, u32* written, bool wide) {
    if (written) *written = 0;
    if (!console::is_input(handle)) return console::not_console();
    if (!records || !written) return console::bad_parameter();
    const console::Record* r = static_cast<const console::Record*>(records);
    for (u32 i = 0; i < count; ++i)
        if (r[i].type != console::KEY_EVENT) return console::bad_parameter();
    const u32 page = console::input_page();
    if (wide || !codepages::known(page)) {
        console::unread(r, count);
        *written = count;
        return 1;
    }
    console::Record part[8];
    while (*written < count) {
        u32 n = 0;
        for (; n < 8 && *written + n < count; ++n) {
            part[n] = r[*written + n];
            codepages::wide(page, static_cast<u8>(part[n].unit), &part[n].unit);
        }
        console::unread(part, n);
        *written += n;
    }
    return 1;
}

PEHOST_WINAPI inline i32 WriteConsoleInputW(uptr handle, const void* records, u32 count, u32* written) { return write_records(handle, records, count, written, true); }
PEHOST_WINAPI inline i32 WriteConsoleInputA(uptr handle, const void* records, u32 count, u32* written) { return write_records(handle, records, count, written, false); }

PEHOST_WINAPI inline i32 SetConsoleCP(u32 page) { return console::choose_page(page, true); }
PEHOST_WINAPI inline i32 SetConsoleOutputCP(u32 page) { return console::choose_page(page, false); }

PEHOST_WINAPI inline i32 WriteConsoleA(uptr handle, const void* text, u32 count, u32* written, void* reserved) {
    if (written) *written = 0;
    if (!console::is_output(handle) && console::screen_at(handle) < 0) return console::not_console();
    if (reserved) return console::bad_parameter();
    return WriteFile(handle, text, count, written, nullptr);
}

}

namespace pehost::console {

PEHOST_WINAPI inline u32 control_main(void* argument) {
    const u32 event = static_cast<u32>(reinterpret_cast<u64>(argument));
    void* handlers[MAX_CONTROL_HANDLERS];
    u32 count = 0;
    {
        sync::Host guard;
        for (void* h : g_extra.control_handlers)
            if (h) handlers[count++] = h;
    }
    while (count) {
        using Handler = i32(PEHOST_WINAPI*)(u32);
        if (reinterpret_cast<Handler>(handlers[--count])(event)) return 0;
    }
    win32::end_process(INTERRUPTED_EXIT);
    return 0;
}

}

namespace pehost::console {

inline void interrupt(u32 event) {
    const u64 thread = win32::CreateThread(nullptr, 0, reinterpret_cast<void*>(&control_main), reinterpret_cast<void*>(static_cast<u64>(event)), 0, nullptr);
    if (thread) objects::close(thread);
    else g_runtime->exit_process(INTERRUPTED_EXIT);
}

inline i32 key_code(bool consume, bool echo) {
    State& s = g_console;
    if (!present() || !s.terminal[0]) return -1;
    sync::Guard guard(s.reading);
    if (s.pushed >= 0) {
        const i32 c = s.pushed;
        if (consume) s.pushed = -1;
        return c;
    }
    const u32 before = __atomic_exchange_n(&s.page->input, 0u, __ATOMIC_ACQ_REL);
    i32 result = -1;
    for (;;) {
        bool idle = false;
        {
            Hold hold;
            scan();
            u8 bytes[VIEW];
            const u32 n = view(bytes, sizeof(bytes));
            idle = n == 0;
            u32 used = 0;
            while (whole(used, n) && result < 0) {
                const Key k = decode(bytes + used, n - used);
                if (k.cp || k.vk) {
                    result = k.cp ? static_cast<i32>(k.cp) : (k.vk >= 0x70 && k.vk < 0x7A ? 0 : 0xE0) | static_cast<i32>(k.vk == 0x7A ? 133 : k.vk == 0x7B ? 134 : k.scan) << 16;
                    if (!consume) break;
                }
                used += k.bytes;
            }
            take(used);
        }
        if (result >= 0 || !consume || (idle && s.closed)) break;
        if (idle) wait_for_keys(SLICE_MS);
    }
    __atomic_store_n(&s.page->input, before, __ATOMIC_RELEASE);
    if (!consume || result < 0) return result;
    if (result > 0xFFFF || result == 0) {
        s.pushed = result >> 16;
        return result & 0xFF;
    }
    if (echo) {
        char text[4];
        say(text, utf8::encode(static_cast<u32>(result), text));
    }
    return result;
}

}

namespace pehost::msvcrt {

PEHOST_CDECL inline i32 _kbhit() { return console::key_code(false, false) >= 0; }
PEHOST_CDECL inline i32 _getch() { return console::key_code(true, false); }
PEHOST_CDECL inline i32 _getche() { return console::key_code(true, true); }
PEHOST_CDECL inline u16 _getwch() { return static_cast<u16>(console::key_code(true, false)); }
PEHOST_CDECL inline u16 _getwche() { return static_cast<u16>(console::key_code(true, true)); }

PEHOST_CDECL inline i32 _putch(i32 c) {
    const char byte = static_cast<char>(c);
    if (!console::present()) return -1;
    console::say(&byte, 1);
    return c & 0xFF;
}

}

namespace pehost {

inline const ImportTable* kernel32c_table() {
#define PEHOST_C(name) { "kernel32.dll", #name, reinterpret_cast<void*>(&win32::name) }
#define PEHOST_BOTH(name) { "ucrtbase.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }, { "msvcrt.dll", #name, reinterpret_cast<void*>(&msvcrt::name) }
    static const Import items[] = {
        PEHOST_C(GetConsoleMode), PEHOST_C(SetConsoleMode), PEHOST_C(ReadConsoleW), PEHOST_C(ReadConsoleA), PEHOST_C(WriteConsoleA),
        PEHOST_C(ReadConsoleInputW), PEHOST_C(ReadConsoleInputA), PEHOST_C(PeekConsoleInputW), PEHOST_C(PeekConsoleInputA),
        PEHOST_C(GetNumberOfConsoleInputEvents), PEHOST_C(FlushConsoleInputBuffer), PEHOST_C(GetConsoleScreenBufferInfo),
        PEHOST_C(SetConsoleCursorPosition), PEHOST_C(SetConsoleTextAttribute), PEHOST_C(GetConsoleCursorInfo), PEHOST_C(SetConsoleCursorInfo),
        PEHOST_C(FillConsoleOutputCharacterW), PEHOST_C(FillConsoleOutputCharacterA), PEHOST_C(SetConsoleCP), PEHOST_C(SetConsoleOutputCP),
        PEHOST_C(CreateConsoleScreenBuffer), PEHOST_C(SetConsoleActiveScreenBuffer), PEHOST_C(WriteConsoleOutputW), PEHOST_C(SetConsoleScreenBufferSize),
        PEHOST_C(SetConsoleWindowInfo), PEHOST_C(GetLargestConsoleWindowSize), PEHOST_C(GetCurrentConsoleFontEx), PEHOST_C(SetCurrentConsoleFontEx),
        PEHOST_C(GetConsoleWindow), PEHOST_C(GetConsoleTitleW), PEHOST_C(GetConsoleTitleA), PEHOST_C(SetConsoleTitleW), PEHOST_C(SetConsoleTitleA),
        PEHOST_C(WriteConsoleInputW), PEHOST_C(WriteConsoleInputA),
        PEHOST_BOTH(_kbhit), PEHOST_BOTH(_getch), PEHOST_BOTH(_getche), PEHOST_BOTH(_getwch), PEHOST_BOTH(_getwche), PEHOST_BOTH(_putch),
    };
#undef PEHOST_BOTH
#undef PEHOST_C
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), kernel32i_table() };
    return &table;
}

}
