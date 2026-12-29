#pragma once
#include "../userland/pehost/link.hpp"
#include <cosmos/handleabi.hpp>

namespace stage {

constexpr u64 HANDLES = 0x5A000000, PANES = HANDLES - 1;
constexpr u32 MOST_HANDLES = 4096, MOST_LINES = 512, MOST_OBJECTS = 1024, MOST_GUESTS = 64, DEPTH = 64, MOST_BYTES = 256;
constexpr i64 AGAIN = -5, CLOSED = -6;
constexpr u32 READABLE = 1, WRITABLE = 2, HANGUP = 4;
constexpr u64 QUIET_MS = 12, PATIENCE_MS = 8000;
constexpr u64 LATE_MS = 8;

struct Door {
    u8* (*map)(u64 bytes);
    void (*drop)(u8* at, u64 bytes);
    u64 (*now)();
    void (*nap)();
    u8* (*load)(const char* path, u64* bytes);
    bool (*save)(const char* path, const u8* head, u64 head_bytes, const u8* body, u64 body_bytes);
    void (*say)(const char* text, u64 bytes);
    void (*stop)(u32 code);
};

enum class Kind : u8 { None, End, Object };
struct Thing {
    Kind kind;
    u8 side;
    u16 index;
};
struct Note {
    u32 bytes;
    Thing given;
    u8 b[MOST_BYTES];
};
struct Line {
    bool used;
    bool open[2];
    u32 first[2], count[2];
    Note notes[2][DEPTH];
};
struct Object {
    u8* at;
    u64 bytes;
    u32 holds;
};
struct Guest {
    bool used, leaf, front;
    Thing talk;
    i32 parent;
    i32 w, h, x, y;
    Thing sheet;
    u32* picture;
    u64 picture_bytes;
    char title[128];
    char name[64];
    u32 order, turns;
    u64 painted;
    bool seen;
    u64 comes;
    u8 news[16];
    u32 told, heard;
    u64 next_news;
};

struct State {
    Door door;
    pehost::Runtime below;
    pehost::NetDoor net;
    Thing handles[MOST_HANDLES];
    Line lines[MOST_LINES];
    Object objects[MOST_OBJECTS];
    Guest guests[MOST_GUESTS];
    Thing letters;
    i32 w, h, scale;
    const char* script;
    u32 order;
    u64 traffic, waited;
    u64 given, taken;
    bool gives;
    u64 lag;
    i32 taker;
    u32 steps, failures;
    i32 target;
    u8 held;
    u8 button;
    i32 mouse_on;
    u8* clip;
    u32 clip_bytes, clip_turn;
    u64 resting, last_came;
    bool over;
};
inline State g;
inline u32 g_busy = 0;

struct Alone {
    Alone() {
        while (__atomic_exchange_n(&g_busy, 1, __ATOMIC_ACQUIRE)) g.door.nap();
    }
    ~Alone() { __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE); }
};

struct Text {
    char b[400];
    u32 n = 0;
    Text& add(const char* t) {
        while (*t && n < sizeof(b)) b[n++] = *t++;
        return *this;
    }
    Text& add(i64 v) {
        if (v < 0) {
            add("-");
            v = -v;
        }
        char d[20];
        u32 k = 0;
        do d[k++] = static_cast<char>('0' + v % 10);
        while (v /= 10);
        while (k && n < sizeof(b)) b[n++] = d[--k];
        return *this;
    }
    Text& hex(u32 v) {
        for (i32 s = 20; s >= 0; s -= 4) add(static_cast<char>("0123456789ABCDEF"[v >> s & 15]));
        return *this;
    }
    Text& add(char c) {
        if (n < sizeof(b)) b[n++] = c;
        return *this;
    }
    void out() {
        add("\n");
        g.door.say(b, n);
    }
};

inline bool ours(u64 h) { return h > HANDLES && h < HANDLES + MOST_HANDLES; }
inline Thing* thing(u64 h) { return ours(h) && g.handles[h - HANDLES].kind != Kind::None ? &g.handles[h - HANDLES] : nullptr; }
inline u64 hand(Thing t) {
    if (t.kind == Kind::None) return 0;
    for (u32 i = 1; i < MOST_HANDLES; ++i)
        if (g.handles[i].kind == Kind::None) {
            g.handles[i] = t;
            return HANDLES + i;
        }
    return 0;
}

inline void unhold(u32 index) {
    Object& o = g.objects[index];
    if (!o.holds || --o.holds) return;
    g.door.drop(o.at, o.bytes);
    o = Object{};
}
inline Thing make_object(u64 bytes) {
    for (u32 i = 0; i < MOST_OBJECTS; ++i)
        if (!g.objects[i].holds) {
            const u64 whole = (bytes + 4095) & ~4095ull;
            u8* at = g.door.map(whole);
            if (!at) return {};
            g.objects[i] = { at, whole, 1 };
            return { Kind::Object, 0, static_cast<u16>(i) };
        }
    return {};
}

inline void release(Thing t);
inline void close_end(u32 line, u32 side) {
    Line& l = g.lines[line];
    l.open[side] = false;
    while (l.count[side]) {
        const Thing given = l.notes[side][l.first[side]].given;
        l.first[side] = (l.first[side] + 1) % DEPTH;
        --l.count[side];
        release(given);
    }
    if (!l.open[0] && !l.open[1]) l.used = false;
}
inline void release(Thing t) {
    if (t.kind == Kind::Object) unhold(t.index);
    if (t.kind == Kind::End) close_end(t.index, t.side);
}

inline bool make_line(Thing* a, Thing* b) {
    for (u32 i = 0; i < MOST_LINES; ++i)
        if (!g.lines[i].used) {
            Line& l = g.lines[i];
            l.used = l.open[0] = l.open[1] = true;
            l.first[0] = l.first[1] = l.count[0] = l.count[1] = 0;
            *a = { Kind::End, 0, static_cast<u16>(i) };
            *b = { Kind::End, 1, static_cast<u16>(i) };
            return true;
        }
    return false;
}

inline i64 push(Thing from, const u8* b, u64 n, Thing given) {
    Line& l = g.lines[from.index];
    const u32 to = from.side ^ 1;
    if (!l.open[to]) return CLOSED;
    if (l.count[to] == DEPTH) return AGAIN;
    if (n > MOST_BYTES) return -1;
    Note& note = l.notes[to][(l.first[to] + l.count[to]) % DEPTH];
    note.bytes = static_cast<u32>(n);
    note.given = given;
    __builtin_memcpy(note.b, b, n);
    ++l.count[to];
    return 0;
}

struct Out {
    u8 b[MOST_BYTES];
    u32 n = 0;
    explicit Out(char tag) { byte(static_cast<u8>(tag)); }
    Out& byte(u32 v) {
        b[n++] = static_cast<u8>(v);
        return *this;
    }
    Out& half(i32 v) { return byte(static_cast<u32>(v) & 0xFF).byte(static_cast<u32>(v) >> 8 & 0xFF); }
    Out& word(u32 v) { return half(static_cast<i32>(v & 0xFFFF)).half(static_cast<i32>(v >> 16)); }
};
struct In {
    const u8* b;
    u32 n;
    u32 at = 1;
    u32 byte() { return at < n ? b[at++] : (at = n + 1, 0u); }
    i32 half() {
        const u32 low = byte();
        return static_cast<i32>(low | byte() << 8);
    }
    i32 near() { return static_cast<i16>(half()); }
    u32 word() {
        const u32 low = static_cast<u32>(half());
        return low | static_cast<u32>(half()) << 16;
    }
};

inline void wrong(const char* what, i64 value = -1) {
    ++g.failures;
    Text t;
    t.add("stage: FAIL line ").add(static_cast<i64>(g.steps)).add(": ").add(what);
    if (value != -1) t.add(" ").add(value);
    t.out();
}

inline void tell(Guest& p, const Out& o, Thing given = {}) {
    if (p.talk.kind == Kind::End && push(p.talk, o.b, o.n, given) != 0) release(given);
}

inline Guest* front_guest() {
    Guest* best = nullptr;
    for (Guest& p : g.guests)
        if (p.used && !p.leaf && (!best || p.order > best->order)) best = &p;
    return best;
}
inline Guest* top_leaf() {
    Guest* best = nullptr;
    for (Guest& p : g.guests)
        if (p.used && p.leaf && (!best || p.order > best->order)) best = &p;
    return best;
}
/// `slow N`: the lines of every other window lag behind, N milliseconds for each piece of news.
inline void tell_front(Guest& p, bool front) {
    if (!g.lag || ((&p - g.guests) & 1) || p.told - p.heard >= sizeof(p.news)) return tell(p, Out('f').byte(front));
    if (p.told == p.heard) p.next_news = g.door.now() + g.lag;
    p.news[p.told++ % sizeof(p.news)] = front;
}
inline void bring_front(Guest* p) {
    g.gives = false;
    for (Guest& q : g.guests)
        if (q.used && !q.leaf && q.front && &q != p) {
            q.front = false;
            tell_front(q, false);
        }
    if (!p) return;
    p->order = ++g.order;
    if (!p->front) {
        p->front = true;
        tell_front(*p, true);
    }
}
inline Guest* below_front() {
    Guest* best = nullptr;
    for (Guest& p : g.guests)
        if (p.used && !p.leaf && !p.front && (!best || p.order > best->order)) best = &p;
    return best;
}
inline void lose(Guest& p, bool say) {
    if (!p.used) return;
    const i32 me = static_cast<i32>(&p - g.guests);
    for (Guest& q : g.guests)
        if (q.used && q.leaf && q.parent == me) lose(q, true);
    if (say) tell(p, Out('e'));
    release(p.talk);
    release(p.sheet);
    if (p.picture) g.door.drop(reinterpret_cast<u8*>(p.picture), p.picture_bytes);
    const bool was_front = p.front;
    if (g.mouse_on == me) g.mouse_on = -1;
    p = Guest{};
    if (was_front) bring_front(front_guest());
}

inline void size_picture(Guest& p, i32 w, i32 h) {
    const u64 bytes = (static_cast<u64>(w) * static_cast<u64>(h) * 4 + 4095) & ~4095ull;
    u32* at = reinterpret_cast<u32*>(g.door.map(bytes));
    if (p.picture) {
        for (i32 y = 0; y < (h < p.h ? h : p.h); ++y)
            for (i32 x = 0; x < (w < p.w ? w : p.w); ++x) at[y * w + x] = p.picture[y * p.w + x];
        g.door.drop(reinterpret_cast<u8*>(p.picture), p.picture_bytes);
    }
    p.picture = at;
    p.picture_bytes = bytes;
    p.w = w;
    p.h = h;
}

inline Guest* new_guest(Thing talk, i32 w, i32 h) {
    for (Guest& p : g.guests)
        if (!p.used) {
            p = Guest{};
            p.used = true;
            p.talk = talk;
            p.order = ++g.order;
            p.parent = -1;
            size_picture(p, w < g.w ? w : g.w, h < g.h ? h : g.h);
            return &p;
        }
    return nullptr;
}

inline Thing copy_of(Thing t) {
    if (t.kind == Kind::Object) ++g.objects[t.index].holds;
    return t;
}

inline void greet(Guest& p) {
    Out o('o');
    o.half(p.w).half(p.h).half(g.scale);
    for (u32 i = 0; i < 16; ++i) o.byte(p.leaf ? i == 0 ? p.x : i == 1 ? p.x >> 8 : i == 2 ? p.y : i == 3 ? p.y >> 8 : 0 : i + 1);
    tell(p, o, copy_of(g.letters));
}

inline void on_desk(const u8* b, u32 n, Thing given) {
    if (n == 5 && b[0] == 'L' && b[1] == 'O' && b[2] == 'O' && b[3] == 'K' && b[4] == 1 && given.kind == Kind::End) {
        const Out o = Out('i').half(g.w).half(g.h).half(g.scale);
        const Thing letters = copy_of(g.letters);
        if (push(given, o.b, o.n, letters) != 0) release(letters);
        release(given);
        return;
    }
    if (n < 26 || b[0] != 'P' || b[1] != 'A' || b[2] != 'N' || b[3] != 'E' || b[4] != 1 || given.kind != Kind::End || b[5] > 48 || n < 26u + b[5] || n > 26u + b[5] + 120) {
        wrong("a request the desk does not know");
        release(given);
        return;
    }
    In r{ b, n, 6 };
    const i32 w = r.half(), h = r.half();
    Guest* p = new_guest(given, w, h);
    if (!p) return release(given);
    __builtin_memcpy(p->name, b + 26, b[5]);
    __builtin_memcpy(p->title, b + 26 + b[5], n - 26 - b[5]);
    greet(*p);
}

inline void take_sheet(Guest& p, In& r, Thing given) {
    const i32 w = r.half(), h = r.half();
    if (given.kind != Kind::Object || w <= 0 || h <= 0 || g.objects[given.index].bytes < static_cast<u64>(w) * static_cast<u64>(h) * 4) {
        wrong("a sheet that is too small");
        return release(given);
    }
    release(p.sheet);
    p.sheet = given;
    size_picture(p, w, h);
}

inline void on_word(u32 which, const u8* b, u32 n, Thing given) {
    Guest& p = g.guests[which];
    In r{ b, n };
    switch (n ? b[0] : 0) {
        case 'S': return take_sheet(p, r, given);
        case 'D': {
            const u32 turn = r.word();
            const u32 count = (n - 5) / 8;
            if ((n - 5) % 8 || count > 30) wrong("a finished picture with a bad list");
            for (u32 i = 0; i < count && p.sheet.kind == Kind::Object; ++i) {
                const i32 x = r.near(), y = r.near(), w = r.half(), h = r.half();
                if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > p.w || y + h > p.h) {
                    wrong("an area outside the sheet");
                    continue;
                }
                const u32* from = reinterpret_cast<const u32*>(g.objects[p.sheet.index].at);
                for (i32 k = y; k < y + h; ++k)
                    for (i32 c = x; c < x + w; ++c) {
                        const u32 v = from[k * p.w + c];
                        if (v >> 24 != 0xFF && i32(v >> 24) >= 0) p.picture[k * p.w + c] = v | 0x01000000;
                        else p.picture[k * p.w + c] = v;
                    }
                p.painted += static_cast<u64>(w) * static_cast<u64>(h);
            }
            ++p.turns;
            if (!p.seen && !p.leaf) {
                const u64 now = g.door.now();
                p.comes = g.last_came = (g.last_came > now ? g.last_came : now) + LATE_MS;
            }
            p.seen = true;
            tell(p, Out('b').word(turn));
            break;
        }
        case 'T':
            __builtin_memset(p.title, 0, sizeof(p.title));
            __builtin_memcpy(p.title, b + 1, n - 1 < 127 ? n - 1 : 127);
            break;
        case 'J': {
            const i32 x = r.near(), y = r.near(), w = r.near(), h = r.near();
            const u32 side = r.byte();
            const i32 lw = r.half(), lh = r.half();
            if (given.kind != Kind::End) return wrong("a leaf without a line");
            Guest* q = new_guest(given, lw, lh);
            if (!q) return release(given);
            q->leaf = true;
            q->parent = static_cast<i32>(which);
            q->x = side ? x + w : x;
            q->y = side ? y : y + h;
            greet(*q);
            return;
        }
        case 'K': {
            const u32 bytes = r.word();
            if (given.kind != Kind::Object || g.objects[given.index].bytes < bytes) wrong("shared text without its memory");
            else if (p.front || p.leaf) {
                if (g.clip) g.door.drop(g.clip, 1 << 20);
                g.clip = g.door.map(1 << 20);
                __builtin_memcpy(g.clip, g.objects[given.index].at, bytes);
                g.clip_bytes = bytes;
                ++g.clip_turn;
            }
            break;
        }
        case 'G': {
            Thing o{};
            if (g.clip_bytes) {
                o = make_object(g.clip_bytes);
                __builtin_memcpy(g.objects[o.index].at, g.clip, g.clip_bytes);
            }
            tell(p, Out('y').word(g.clip_turn).word(g.clip_bytes), o);
            break;
        }
        case 'U':
        case 'V': {
            const u32 low = r.word(), high = r.word();
            const u64 word = static_cast<u64>(high) << 32 | low;
            if (b[0] == 'V') {
                g.taker = static_cast<i32>(which);
                g.taken = word;
            } else if (p.front) {
                g.gives = true;
                g.given = word;
            }
            if (g.gives && g.taker >= 0 && g.given == g.taken) {
                Guest& to = g.guests[g.taker];
                g.gives = false;
                g.taker = -1;
                if (to.used && !to.leaf) bring_front(&to);
            }
            break;
        }
        case 'L':
        case 'P':
        case 'W': break;
        default: wrong("a word the stage does not know", n ? b[0] : 0);
    }
    release(given);
}

/// The real one is another program: its answers come later than the picture, and one window after the other.
inline void bring_new() {
    const u64 now = g.door.now();
    for (Guest& p : g.guests)
        if (p.used && p.told != p.heard && p.next_news <= now) {
            tell(p, Out('f').byte(p.news[p.heard++ % sizeof(p.news)]));
            p.next_news = now + g.lag;
            g.traffic = now;
        }
    for (;;) {
        Guest* next = nullptr;
        for (Guest& p : g.guests)
            if (p.used && p.comes && p.comes <= now && (!next || p.comes < next->comes)) next = &p;
        if (!next) return;
        next->comes = 0;
        bring_front(next);
        g.traffic = now;
    }
}

inline void tend() {
    for (bool again = true; again;) {
        again = false;
        for (u32 i = 0; i < MOST_GUESTS; ++i) {
            Guest& p = g.guests[i];
            if (!p.used) continue;
            Line& l = g.lines[p.talk.index];
            const u32 s = p.talk.side;
            if (l.count[s]) {
                const Note note = l.notes[s][l.first[s]];
                l.first[s] = (l.first[s] + 1) % DEPTH;
                --l.count[s];
                g.traffic = g.door.now();
                on_word(i, note.b, note.bytes, note.given);
                again = true;
            } else if (!l.open[s ^ 1]) {
                lose(p, false);
                g.traffic = g.door.now();
                again = true;
            }
        }
    }
    bring_new();
}

struct Name {
    const char* name;
    u16 code;
    u16 letter;
};
constexpr Name KEYS[] = { { "enter", 0x28, 0 }, { "esc", 0x29, 0 }, { "back", 0x2A, 0 }, { "tab", 0x2B, 0 }, { "space", 0x2C, ' ' }, { "insert", 0x49, 0 }, { "home", 0x4A, 0 }, { "pageup", 0x4B, 0 },
                          { "delete", 0x4C, 0 }, { "end", 0x4D, 0 }, { "pagedown", 0x4E, 0 }, { "right", 0x4F, 0 }, { "left", 0x50, 0 }, { "down", 0x51, 0 }, { "up", 0x52, 0 }, { "menu", 0x65, 0 },
                          { "ctrl", 0xE0, 0 }, { "shift", 0xE1, 0 }, { "alt", 0xE2, 0 } };
constexpr char PLAIN[] = "abcdefghijklmnopqrstuvwxyz1234567890\0\0\0\0 -=[]\\\\;'`,./";
constexpr char SHIFTED[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\0\0\0\0 _+{}||:\"~<>?";
constexpr u32 SIGNS = sizeof(PLAIN) - 1;

struct Words {
    const char* at;
    const char* end;
    char b[200];

    bool next() {
        while (at < end && *at == ' ') ++at;
        u32 n = 0;
        const bool whole = at < end && *at == '"';
        if (whole) ++at;
        while (at < end && (whole ? *at != '"' : *at != ' ') && n + 1 < sizeof(b)) b[n++] = *at++;
        if (whole && at < end) ++at;
        b[n] = 0;
        return n || whole;
    }
    i32 number() {
        if (!next()) return 0;
        const bool minus = b[0] == '-';
        i32 v = 0;
        for (u32 i = minus; b[i] >= '0' && b[i] <= '9'; ++i) v = v * 10 + b[i] - '0';
        return minus ? -v : v;
    }
    u32 colour() {
        u32 v = 0;
        if (next())
            for (u32 i = 0; b[i]; ++i) v = v << 4 | static_cast<u32>(b[i] <= '9' ? b[i] - '0' : (b[i] | 32) - 'a' + 10);
        return v;
    }
    const char* rest() {
        while (at < end && *at == ' ') ++at;
        u32 n = 0;
        while (at < end && n + 1 < sizeof(b)) b[n++] = *at++;
        b[n] = 0;
        return b;
    }
};

inline bool same(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

inline Guest* aimed() {
    if (g.target >= 0 && g.guests[g.target].used) return &g.guests[g.target];
    Guest* leaf = top_leaf();
    return leaf ? leaf : front_guest();
}

inline void key(u32 code, u32 how, u32 letter) {
    if (Guest* p = front_guest()) tell(*p, Out('k').half(static_cast<i32>(code)).byte(how).byte(g.held).half(0).word(how ? letter : 0));
}
inline u8 mod_of(u32 code) { return code == 0xE1 ? 1 : code == 0xE0 ? 2 : code == 0xE2 ? 4 : 0; }
inline void press(u32 code, u32 letter, bool down) {
    if (down) g.held |= mod_of(code);
    else g.held &= static_cast<u8>(~mod_of(code));
    key(code, down, letter);
}
inline bool key_named(const char* name, u32 bytes, u32* code, u32* letter) {
    char b[16] = {};
    for (u32 i = 0; i < bytes && i < 15; ++i) b[i] = name[i];
    for (const Name& k : KEYS)
        if (same(k.name, b)) {
            *code = k.code;
            *letter = k.letter;
            return true;
        }
    if (b[0] == 'f' && b[1] >= '1' && b[1] <= '9') {
        const u32 n = static_cast<u32>(b[2] ? (b[1] - '0') * 10 + b[2] - '0' : b[1] - '0');
        *code = 0x39 + n;
        *letter = 0;
        return true;
    }
    for (u32 i = 0; i < SIGNS && bytes == 1; ++i)
        if (PLAIN[i] == b[0]) {
            *code = 4 + i;
            *letter = static_cast<u8>(b[0]);
            return true;
        }
    return false;
}
inline void chord(const char* text) {
    u32 mods[4], many = 0;
    for (;;) {
        u32 n = 0;
        while (text[n] && !(text[n] == '+' && n)) ++n;
        u32 code = 0, letter = 0;
        if (!key_named(text, n, &code, &letter)) return wrong("a key without a name");
        if (text[n] == '+') {
            if (many < 4) mods[many++] = code;
            press(code, 0, true);
            text += n + 1;
            continue;
        }
        if ((g.held & 1) && code < 4 + SIGNS && letter) letter = static_cast<u8>(SHIFTED[code - 4]);
        press(code, letter, true);
        press(code, letter, false);
        break;
    }
    while (many) press(mods[--many], 0, false);
}
inline void type_sign(char c) {
    for (u32 i = 0; i < SIGNS; ++i) {
        if (PLAIN[i] != c && SHIFTED[i] != c) continue;
        const bool shift = PLAIN[i] != c;
        if (shift) press(0xE1, 0, true);
        press(4 + i, static_cast<u8>(c), true);
        press(4 + i, static_cast<u8>(c), false);
        if (shift) press(0xE1, 0, false);
        return;
    }
    wrong("a sign no key has", c);
}

inline void point(Guest& p, u32 how, u32 button, u32 held, u32 clicks, i32 x, i32 y) {
    const i32 me = static_cast<i32>(&p - g.guests);
    if (g.mouse_on != me) {
        if (g.mouse_on >= 0 && g.guests[g.mouse_on].used) tell(g.guests[g.mouse_on], Out('m').byte(1).byte(0).byte(0).byte(0).half(0).half(0));
        g.mouse_on = me;
        tell(p, Out('m').byte(0).byte(0).byte(held).byte(0).half(x).half(y));
    }
    tell(p, Out('m').byte(how).byte(button).byte(held).byte(clicks).half(x).half(y));
}

inline u32 pixel_at(Guest& p, i32 x, i32 y) {
    const i32 me = static_cast<i32>(&p - g.guests);
    Guest* best = nullptr;
    for (Guest& q : g.guests)
        if (q.used && q.leaf && q.parent == me && x >= q.x && y >= q.y && x < q.x + q.w && y < q.y + q.h && (!best || q.order > best->order)) best = &q;
    if (best) return pixel_at(*best, x - best->x, y - best->y);
    return x >= 0 && y >= 0 && x < p.w && y < p.h ? p.picture[y * p.w + x] & 0xFFFFFF : 0x404040;
}
inline void shot(const char* path) {
    Guest* p = front_guest();
    if (!p) return wrong("a picture of nothing");
    i32 w = p->w, h = p->h;
    const auto spread = [&](auto&& self, const Guest& q, i32 x, i32 y) -> void {
        if (x + q.w > w) w = x + q.w;
        if (y + q.h > h) h = y + q.h;
        for (const Guest& c : g.guests)
            if (c.used && c.leaf && c.parent == static_cast<i32>(&q - g.guests)) self(self, c, x + c.x, y + c.y);
    };
    spread(spread, *p, 0, 0);
    const u64 bytes = static_cast<u64>(w) * static_cast<u64>(h) * 3;
    const u64 whole = (bytes + 4095) & ~4095ull;
    u8* out = g.door.map(whole);
    for (i32 y = 0; y < h; ++y)
        for (i32 x = 0; x < w; ++x) {
            const u32 v = pixel_at(*p, x, y);
            u8* d = out + (y * w + x) * 3;
            d[0] = static_cast<u8>(v >> 16);
            d[1] = static_cast<u8>(v >> 8);
            d[2] = static_cast<u8>(v);
        }
    Text t;
    t.add("P6\n").add(static_cast<i64>(w)).add(" ").add(static_cast<i64>(h)).add("\n255\n");
    if (!g.door.save(path, reinterpret_cast<const u8*>(t.b), t.n, out, bytes)) wrong("a picture that could not be saved");
    g.door.drop(out, whole);
}

inline u32 count(bool leaf) {
    u32 n = 0;
    for (const Guest& p : g.guests) n += p.used && p.leaf == leaf;
    return n;
}
inline u32 live_handles() {
    u32 n = 0;
    for (const Thing& t : g.handles) n += t.kind != Kind::None;
    return n;
}

inline void step(Words w) {
    if (!w.next()) return;
    char verb[24] = {};
    for (u32 i = 0; w.b[i] && i < 23; ++i) verb[i] = w.b[i];
    const auto is = [&](const char* v) { return same(verb, v); };
    if (verb[0] == '#') return;
    if (is("key")) {
        while (w.next()) chord(w.b);
    } else if (is("down") || is("up")) {
        u32 code = 0, letter = 0;
        if (w.next() && key_named(w.b, sizeof(w.b), &code, &letter)) press(code, letter, verb[0] == 'd');
        else wrong("a key without a name");
    } else if (is("type")) {
        for (const char* c = w.rest(); *c; ++c) type_sign(*c);
    } else if (is("on")) {
        (void)w.next();
        g.target = -1;
        const Guest* to = same(w.b, "pane") ? front_guest() : same(w.b, "leaf") ? top_leaf() : same(w.b, "below") ? below_front() : nullptr;
        for (const Guest& p : g.guests)
            if (p.used && !to && !p.leaf && same(p.title, w.b)) to = &p;
        if (to) g.target = static_cast<i32>(to - g.guests);
        else if (!same(w.b, "top")) wrong("no such window");
    } else if (is("move") || is("click") || is("double") || is("right") || is("press") || is("release") || is("drag")) {
        const i32 x = w.number(), y = w.number();
        Guest* p = aimed();
        if (!p) return wrong("a mouse without a window");
        const u32 b = is("right") ? 2 : 1;
        if (!p->leaf && !p->front && !is("move") && !is("drag") && !is("release")) bring_front(p);
        if (is("move")) point(*p, 2, 0, 0, 0, x, y);
        else if (is("drag")) point(*p, 2, 0, 1, 0, x, y);
        else if (is("release")) point(*p, 4, 1, 0, 1, x, y);
        else {
            point(*p, 3, b, b, 1, x, y);
            if (is("press")) return;
            point(*p, 4, b, 0, 1, x, y);
            if (!is("double")) return;
            point(*p, 3, b, b, 2, x, y);
            point(*p, 4, b, 0, 2, x, y);
        }
    } else if (is("wheel")) {
        const i32 y = w.number();
        if (Guest* p = aimed()) tell(*p, Out('r').half(0).half(y));
    } else if (is("outside")) {
        for (Guest& p : g.guests)
            if (p.used && p.leaf) tell(p, Out('c'));
    } else if (is("size")) {
        const i32 a = w.number(), b = w.number();
        if (Guest* p = front_guest()) tell(*p, Out('s').half(a).half(b).half(g.scale));
    } else if (is("close")) {
        if (Guest* p = front_guest()) tell(*p, Out('c'));
    } else if (is("front")) {
        const char* name = w.rest();
        Guest* to = nullptr;
        for (Guest& p : g.guests)
            if (p.used && !p.leaf && same(p.title, name)) to = &p;
        if (to || !*name) bring_front(to);
        else wrong("no such window");
    } else if (is("slow")) {
        g.lag = static_cast<u64>(w.number());
    } else if (is("vanish")) {
        if (Guest* p = front_guest()) lose(*p, false);
    } else if (is("wait")) {
        g.resting = g.door.now() + static_cast<u64>(w.number());
    } else if (is("clip")) {
        const char* text = w.rest();
        if (!g.clip) g.clip = g.door.map(1 << 20);
        for (g.clip_bytes = 0; text[g.clip_bytes]; ++g.clip_bytes) g.clip[g.clip_bytes] = static_cast<u8>(text[g.clip_bytes]);
        ++g.clip_turn;
    } else if (is("clip?")) {
        const char* text = w.rest();
        u32 n = 0;
        while (text[n]) ++n;
        if (n != g.clip_bytes || __builtin_memcmp(text, g.clip, n)) wrong("the shared text is not that, bytes", g.clip_bytes);
    } else if (is("title?")) {
        const char* text = w.rest();
        const Guest* p = front_guest();
        if (!p || !same(p->title, text)) {
            wrong("the title is not that:");
            if (p) Text().add("stage:   ").add(p->title).out();
        }
    } else if (is("panes?")) {
        if (static_cast<i32>(count(false)) != w.number()) wrong("windows open:", count(false));
    } else if (is("leaves?")) {
        if (static_cast<i32>(count(true)) != w.number()) wrong("leaves open:", count(true));
    } else if (is("size?")) {
        const Guest* p = front_guest();
        const i32 a = w.number(), b = w.number();
        if (!p || p->w != a || p->h != b) wrong("the window is that high, and as wide as a thousandth:", p ? p->w * 1000ll + p->h : 0);
    } else if (is("looks?")) {
        const Guest* p = aimed();
        const u32 want = w.colour();
        u32 sum = 0x811C9DC5;
        for (i32 i = 0; p && p->picture && i < p->w * p->h; ++i) sum = (sum ^ (p->picture[i] & 0xFFFFFF)) * 0x01000193;
        if (sum != want) {
            char hex[9] = {};
            for (u32 i = 0; i < 8; ++i) hex[i] = "0123456789abcdef"[sum >> (28 - 4 * i) & 15];
            wrong("the picture is another one:");
            Text().add("stage:   ").add(hex).out();
        }
    } else if (is("pixel?")) {
        const i32 x = w.number(), y = w.number();
        const u32 want = w.colour();
        Guest* p = front_guest();
        const u32 got = p ? pixel_at(*p, x, y) : 0;
        if (!p || got != want) {
            wrong("the colour is not that");
            Text().add("stage:   at ").add(static_cast<i64>(x)).add(" ").add(static_cast<i64>(y)).add(" got ").hex(got).add(" wanted ").hex(want).out();
        }
    } else if (is("handles")) {
        Text().add("stage: handles ").add(static_cast<i64>(live_handles())).out();
    } else if (is("shot")) {
        shot(w.rest());
    } else if (is("print")) {
        Text().add("stage: ").add(w.rest()).out();
    } else {
        wrong("an order the stage does not know");
    }
}

inline void beat() {
    const u64 now = g.door.now();
    if (now < g.resting || now - g.traffic < QUIET_MS) return;
    if (g.over) {
        if (now - g.waited < PATIENCE_MS) return;
        wrong("the program did not end");
        __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE);
        g.door.stop(98);
    }
    if (!*g.script) {
        g.over = true;
        g.waited = now;
        return;
    }
    const char* end = g.script;
    while (*end && *end != '\n') ++end;
    ++g.steps;
    Words w{ g.script, end, {} };
    g.script = *end ? end + 1 : end;
    step(w);
    g.traffic = now;
    tend();
}

inline u32 ready(u64 h) {
    const Thing* t = thing(h);
    if (!t || t->kind != Kind::End) return HANGUP;
    const Line& l = g.lines[t->index];
    return (l.count[t->side] ? READABLE : 0) | (l.open[t->side ^ 1] ? l.count[t->side ^ 1] < DEPTH ? WRITABLE : 0 : HANGUP);
}

template <typename Entry>
i64 look(Entry* e, u32 count) {
    i64 n = 0;
    for (u32 i = 0; i < count; ++i) {
        if (!ours(e[i].handle)) continue;
        e[i].got = ready(e[i].handle) & (e[i].want | HANGUP);
        n += e[i].got != 0;
    }
    return n;
}

inline i64 io_wait(pehost::IoWait* e, u32 count, u64 ms) {
    pehost::IoWait far[pehost::IO_WAIT_MAX];
    u32 there = 0;
    for (u32 i = 0; i < count; ++i)
        if (!ours(e[i].handle)) far[there++] = e[i];
    const u64 start = g.door.now();
    for (;;) {
        i64 n = 0;
        {
            Alone guard;
            tend();
            n = look(e, count);
        }
        if (there) {
            const i64 r = g.below.io_wait(far, there, 0);
            if (r < 0) return r;
            n += r;
            for (u32 i = 0, k = 0; i < count; ++i)
                if (!ours(e[i].handle)) e[i].got = far[k++].got;
        }
        if (n) return n;
        if (ms != ~0ull && g.door.now() - start >= ms) return 0;
        {
            Alone guard;
            beat();
        }
        g.door.nap();
    }
}

inline i64 handle_wait(handleabi::WaitEntry* e, u64 count, u64 ms) {
    if (!count || !ours(e[0].handle)) return g.below.net ? g.below.net->handle_wait(e, count, ms) : -1;
    const u64 start = g.door.now();
    for (;;) {
        {
            Alone guard;
            tend();
            const i64 n = look(e, static_cast<u32>(count));
            if (n) return n;
        }
        if (ms != ~0ull && g.door.now() - start >= ms) return 0;
        g.door.nap();
    }
}

inline i64 handle_close(u64 h) {
    if (!ours(h)) return g.below.net ? g.below.net->handle_close(h) : -1;
    Alone guard;
    Thing* t = thing(h);
    if (!t) return -1;
    const Thing was = *t;
    *t = Thing{};
    release(was);
    tend();
    return 0;
}
inline void plain_close(u64 h) {
    if (ours(h)) (void)handle_close(h);
    else if (g.below.handle_close) g.below.handle_close(h);
}
inline i64 handle_copy(u64 h, u64* out) {
    if (!ours(h)) return g.below.handle_copy ? g.below.handle_copy(h, out) : -1;
    Alone guard;
    const Thing* t = thing(h);
    if (!t || t->kind != Kind::Object) return -1;
    *out = hand(copy_of(*t));
    return *out ? 0 : -1;
}

inline i64 channel_create(u64* pair) {
    Alone guard;
    Thing a{}, b{};
    if (!make_line(&a, &b)) return -1;
    pair[0] = hand(a);
    pair[1] = hand(b);
    return pair[0] && pair[1] ? 0 : -1;
}
inline i64 channel_send(u64 h, const void* bytes, u64 n, const u64* given, u64 count) {
    if (h != PANES && !ours(h)) return g.below.net ? g.below.net->channel_send(h, bytes, n, given, count) : -1;
    Alone guard;
    Thing gift{};
    if (count > 1 || (count && !thing(given[0]))) return -1;
    if (count) gift = *thing(given[0]);
    const u8* b = static_cast<const u8*>(bytes);
    if (h == PANES) {
        if (count) *thing(given[0]) = Thing{};
        on_desk(b, static_cast<u32>(n), gift);
        g.traffic = g.door.now();
        return 0;
    }
    const Thing* t = thing(h);
    if (!t || t->kind != Kind::End) return -1;
    const i64 r = push(*t, b, n, gift);
    if (r == 0 && count) *thing(given[0]) = Thing{};
    tend();
    return r;
}
inline i64 channel_recv(u64 h, void* bytes, u64 room, u64* given, u64 many, bool wait) {
    if (!ours(h)) return g.below.net ? g.below.net->channel_recv(h, bytes, room, given, many, wait) : -1;
    Alone guard;
    const Thing* t = thing(h);
    if (!t || t->kind != Kind::End) return -1;
    Line& l = g.lines[t->index];
    const u32 s = t->side;
    if (!l.count[s]) bring_new();
    if (!l.count[s]) return l.open[s ^ 1] ? AGAIN : CLOSED;
    const Note& note = l.notes[s][l.first[s]];
    if (note.bytes > room) return -1;
    __builtin_memcpy(bytes, note.b, note.bytes);
    const Thing gift = note.given;
    const i64 r = static_cast<i64>(note.bytes | (gift.kind != Kind::None && many ? 1ull << 32 : 0));
    l.first[s] = (l.first[s] + 1) % DEPTH;
    --l.count[s];
    if (gift.kind != Kind::None) {
        if (many) given[0] = hand(gift);
        else release(gift);
    }
    return r;
}

inline u8* sheet_make(u64 bytes, u64* object) {
    Alone guard;
    const Thing t = make_object(bytes);
    if (t.kind == Kind::None) return nullptr;
    *object = hand(t);
    ++g.objects[t.index].holds;
    return g.objects[t.index].at;
}
inline const u8* object_map(u64 object, u64* bytes) {
    Alone guard;
    const Thing* t = thing(object);
    *bytes = 0;
    if (!t || t->kind != Kind::Object) return nullptr;
    ++g.objects[t->index].holds;
    *bytes = g.objects[t->index].bytes;
    return g.objects[t->index].at;
}
inline void unmap(u8* at, u64 bytes) {
    {
        Alone guard;
        for (u32 i = 0; i < MOST_OBJECTS; ++i)
            if (g.objects[i].holds && g.objects[i].at == at) return unhold(i);
    }
    g.below.unmap(at, bytes);
}

inline u32 finish() {
    Alone guard;
    while (*g.script) {
        const char* end = g.script;
        while (*end && *end != '\n') ++end;
        Words w{ g.script, end, {} };
        g.script = *end ? end + 1 : end;
        if (!w.next() || w.b[0] == '#') continue;
        ++g.steps;
        wrong("the program ended before this order was given");
        Text().add("stage:   ").add(w.b).out();
        break;
    }
    Text().add("stage: ").add(static_cast<i64>(g.steps)).add(" orders, ").add(static_cast<i64>(g.failures)).add(" failed").out();
    return g.failures;
}

inline bool open(pehost::Runtime& r, const Door& door, const char* script, const char* letters) {
    g.door = door;
    g.below = r;
    g.w = 1280;
    g.h = 800;
    g.scale = 100;
    g.target = g.mouse_on = g.taker = -1;
    u64 bytes = 0;
    g.script = reinterpret_cast<const char*>(door.load(script, &bytes));
    const u8* from = g.script ? door.load(letters, &bytes) : nullptr;
    if (!from) return false;
    if (g.script[0] == 'l' && g.script[1] == 'o' && g.script[2] == 'o' && g.script[3] == 'k' && g.script[4] == ' ') {
        const char* end = g.script;
        while (*end && *end != '\n') ++end;
        Words w{ g.script + 5, end, {} };
        g.w = w.number();
        g.h = w.number();
        g.scale = w.number();
        g.script = *end ? end + 1 : end;
        ++g.steps;
    }
    g.letters = make_object(bytes);
    if (g.letters.kind == Kind::None) return false;
    __builtin_memcpy(g.objects[g.letters.index].at, from, bytes);
    g.traffic = door.now();
    g.net = r.net ? *r.net : pehost::NetDoor{};
    g.net.handle_wait = &handle_wait;
    g.net.handle_close = &handle_close;
    g.net.channel_create = &channel_create;
    g.net.channel_send = &channel_send;
    g.net.channel_recv = &channel_recv;
    r.net = &g.net;
    r.io_wait = &io_wait;
    r.handle_copy = &handle_copy;
    r.handle_close = &plain_close;
    r.unmap = &unmap;
    r.sheet_make = &sheet_make;
    r.object_map = &object_map;
    r.panes = PANES;
    return true;
}

}
