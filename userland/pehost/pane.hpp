#pragma once
#include "look.hpp"

namespace pehost::gui {

constexpr u64 PANE_PATIENCE = 20000;
constexpr u32 MOST_WORD = 256;
constexpr i32 PANE_SIDE = 8192;
constexpr u32 MOST_TITLE = 120, MOST_NAME = 48, MOST_AREAS = 30, MOST_KEPT = 1u << 20;

inline u64 now_ms() {
    u64 t = 0;
    return sync::monotonic_ms(&t) ? t : 0;
}

struct Word {
    u8 b[MOST_WORD];
    u32 n = 0;

    explicit Word(u8 tag) { byte(tag); }
    Word& byte(u32 v) {
        if (n < MOST_WORD) b[n++] = static_cast<u8>(v);
        return *this;
    }
    Word& half(i32 v) { return byte(static_cast<u32>(v) & 0xFF).byte(static_cast<u32>(v) >> 8 & 0xFF); }
    Word& word(u32 v) { return half(static_cast<i32>(v & 0xFFFF)).half(static_cast<i32>(v >> 16)); }
    Word& text(const char* t, u32 most_) {
        u32 k = 0;
        while (t[k] && k < most_) ++k;
        while (k && t[k] && (static_cast<u8>(t[k]) & 0xC0) == 0x80) --k;
        for (u32 i = 0; i < k; ++i) byte(static_cast<u8>(t[i]));
        return *this;
    }
};

struct Heard {
    const u8* b;
    u32 n;
    u32 at = 1;

    u32 byte() { return at < n ? b[at++] : (at = n + 1, 0u); }
    u32 half() {
        const u32 low = byte();
        return low | byte() << 8;
    }
    i32 near() { return static_cast<i16>(half()); }
    u32 word() {
        const u32 low = half();
        return low | half() << 16;
    }
    bool fine() const { return at == n; }
};

enum class Did : u8 { Move, Down, Up, Leave, Wheel, Side, Key, Front, Close, Size, Lost, Gone };

struct Input {
    Did did;
    u8 button, held, clicks, how;
    u16 code;
    u32 letter;
    Point at;
    uptr window;
    u32 time;
    bool first;
};

struct Pane {
    u64 talk;
    u64 object;
    u8* sheet;
    u64 sheet_bytes;
    Size size;
    Size wanted;
    i32 scale;
    u8 seat[16];
    u32 turn;
    bool ours;
    bool leaf;
    bool gone;
    bool front, greeted;
    Pane* to;
    Rect from;
    bool beside;
    Point place;
    Size least_, most_;
    Shape shape;
    char title[MOST_TITLE + 1];
    uptr window;
    u32 roll;
    u32 kept_turn, kept_bytes;
    u64 kept_object;
    bool answered;
};

struct Link {
    const u8* letters;
    u64 letter_bytes;
    bool asked_letters;
    char name[MOST_NAME + 1];
};
inline constinit Link g_link{};

inline bool has_panes() { return g_runtime && g_runtime->panes && g_runtime->net && g_runtime->sheet_make && g_runtime->object_map; }

inline void read_letters(u64 object) {
    if (!g_link.letters) {
        g_link.letters = g_runtime->object_map(object, &g_link.letter_bytes);
        if (g_link.letters) (void)g_letters.read(g_link.letters, g_link.letter_bytes);
    }
    (void)g_runtime->net->handle_close(object);
}

inline bool wait_on(u64 handle, u32 want, u64 ms) {
    handleabi::WaitEntry e{ handle, want, 0 };
    return g_runtime->net->handle_wait(&e, 1, ms) > 0;
}

inline i64 post_word(u64 to, const Word& w, const u64* given, u32 count) {
    for (;;) {
        const i64 r = g_runtime->net->channel_send(to, w.b, w.n, given, count);
        if (r != IO_AGAIN) return r;
        if (!wait_on(to, IO_WRITABLE | IO_HANGUP, PANE_PATIENCE)) return IO_CLOSED;
    }
}

inline i64 take_word(u64 from, u8 (&b)[MOST_WORD], u64* object, bool wait) {
    *object = 0;
    if (wait && !wait_on(from, IO_READABLE | IO_HANGUP, PANE_PATIENCE)) return IO_CLOSED;
    u64 given[2] = {};
    const i64 r = g_runtime->net->channel_recv(from, b, MOST_WORD, given, 2, false);
    if (r < 0) return r;
    const u32 many = handleabi::recv_handles(r);
    if (many) *object = given[0];
    if (many > 1) (void)g_runtime->net->handle_close(given[1]);
    return static_cast<i64>(handleabi::recv_bytes(r));
}

inline void take_look() {
    if (g_screen.asked) return;
    g_screen.asked = true;
    if (!has_panes()) return;
    const NetDoor& net = *g_runtime->net;
    u64 ends[2] = {};
    if (net.channel_create(ends) != 0) return;
    constexpr u8 LOOK[5] = { 'L', 'O', 'O', 'K', 1 };
    Word w(LOOK[0]);
    for (u32 i = 1; i < 5; ++i) w.byte(LOOK[i]);
    const i64 sent = post_word(g_runtime->panes, w, &ends[1], 1);
    if (sent != 0) (void)net.handle_close(ends[1]);
    u8 b[MOST_WORD];
    u64 object = 0;
    const i64 n = sent == 0 ? take_word(ends[0], b, &object, true) : -1;
    if (n == 7 && b[0] == 'i') {
        Heard h{ b, static_cast<u32>(n) };
        const i32 wide = static_cast<i32>(h.half()), high = static_cast<i32>(h.half()), scale = static_cast<i32>(h.half());
        if (wide > 0 && high > 0 && scale >= 50 && scale <= 1000) {
            g_screen.scale = scale;
            g_screen.w = g_screen.aware ? wide : wide * 100 / scale;
            g_screen.h = g_screen.aware ? high : high * 100 / scale;
        }
    }
    if (object) read_letters(object);
    (void)net.handle_close(ends[0]);
}

inline bool ask_for_letters() {
    take_look();
    return g_letters.open;
}

inline void say(Pane& p, const Word& w) {
    if (p.talk) (void)post_word(p.talk, w, nullptr, 0);
}
inline void drop_talk(Pane& p) {
    if (p.talk) (void)g_runtime->net->handle_close(p.talk);
    p.talk = 0;
}
inline void drop_sheet(Pane& p) {
    if (!p.sheet) return;
    g_runtime->unmap(p.sheet, p.sheet_bytes);
    (void)g_runtime->net->handle_close(p.object);
    p.sheet = nullptr;
    p.object = 0;
}
inline void close_pane(Pane& p) {
    p.front = false;
    drop_talk(p);
    drop_sheet(p);
    if (p.kept_object) (void)g_runtime->net->handle_close(p.kept_object);
    p.kept_object = 0;
}

inline bool give_sheet(Pane& p, Size size) {
    if (size.w <= 0 || size.h <= 0 || size.w > PANE_SIDE || size.h > PANE_SIDE) return false;
    if (!p.sheet || size.w != p.size.w || size.h != p.size.h) {
        drop_sheet(p);
        p.sheet_bytes = static_cast<u64>(size.w) * static_cast<u64>(size.h) * 4;
        p.sheet = g_runtime->sheet_make(p.sheet_bytes, &p.object);
        if (!p.sheet) return false;
        p.size = size;
    }
    p.ours = true;
    u64 copy = 0;
    if (g_runtime->handle_copy(p.object, &copy) != 0) return false;
    if (post_word(p.talk, Word('S').half(size.w).half(size.h), &copy, 1) == 0) return true;
    (void)g_runtime->net->handle_close(copy);
    return false;
}

inline void name_program() {
    if (g_link.name[0]) return;
    const char *path = g_world.module_path, *from = path;
    for (const char* c = path; *c; ++c)
        if (*c == '\\' || *c == '/') from = c + 1;
    u32 n = 0, dot = 0;
    for (; from[n] && n < MOST_NAME; ++n) {
        g_link.name[n] = from[n];
        if (from[n] == '.') dot = n;
    }
    g_link.name[dot ? dot : n] = 0;
    if (!g_link.name[0]) g_link.name[0] = 'w';
}

inline void say_habits(Pane& p) {
    if (p.leaf) return;
    if (p.least_.w || p.most_.w) say(p, Word('L').half(most(p.least_.w, 1)).half(most(p.least_.h, 1)).half(p.most_.w ? p.most_.w : 0xFFFF).half(p.most_.h ? p.most_.h : 0xFFFF));
    say(p, Word('P').byte(static_cast<u32>(p.shape)));
}

inline i64 ask_once(Pane& p) {
    const NetDoor& net = *g_runtime->net;
    u64 ends[2] = {};
    if (net.channel_create(ends) != 0) return -1;
    i64 r = 0;
    if (p.leaf) {
        r = p.to && p.to->talk ? post_word(p.to->talk, Word('J').half(p.from.left).half(p.from.top).half(p.from.w()).half(p.from.h()).byte(p.beside).half(p.wanted.w).half(p.wanted.h), &ends[1], 1) : IO_CLOSED;
    } else {
        name_program();
        u32 name = 0;
        while (g_link.name[name]) ++name;
        Word w('P');
        w.byte('A').byte('N').byte('E').byte(1).byte(name).half(p.wanted.w).half(p.wanted.h);
        for (const u8 s : p.seat) w.byte(s);
        w.text(g_link.name, MOST_NAME).text(p.title, MOST_TITLE);
        r = post_word(g_runtime->panes, w, &ends[1], 1);
    }
    if (r != 0) (void)net.handle_close(ends[1]);
    u8 b[MOST_WORD];
    u64 object = 0;
    const i64 n = r == 0 ? take_word(ends[0], b, &object, true) : r;
    if (n == 23 && b[0] == 'o') {
        Heard h{ b, static_cast<u32>(n) };
        const Size size{ static_cast<i32>(h.half()), static_cast<i32>(h.half()) };
        p.scale = static_cast<i32>(h.half());
        for (u8& s : p.seat) s = static_cast<u8>(h.byte());
        if (object) read_letters(object);
        if (p.leaf) p.place = { static_cast<i16>(p.seat[0] | p.seat[1] << 8), static_cast<i16>(p.seat[2] | p.seat[3] << 8) };
        p.talk = ends[0];
        if (give_sheet(p, size)) {
            say_habits(p);
            return 0;
        }
        drop_talk(p);
        return -1;
    }
    if (object) (void)net.handle_close(object);
    (void)net.handle_close(ends[0]);
    return n == IO_CLOSED ? IO_CLOSED : -1;
}

inline bool open_pane(Pane& p) {
    if (!has_panes()) return false;
    const u64 end = now_ms() + PANE_PATIENCE;
    p.gone = false;
    for (;;) {
        const i64 r = ask_once(p);
        if (r == 0) return true;
        if (r != IO_CLOSED || p.leaf || now_ms() >= end) {
            p.gone = true;
            return false;
        }
        g_runtime->sleep_ms(20);
    }
}

inline bool same_shape(Pane& p, Shape s) {
    const bool same = p.shape == s;
    p.shape = s;
    return same;
}
inline void set_shape(Pane& p, Shape s) {
    if (!same_shape(p, s)) say(p, Word('P').byte(static_cast<u32>(s)));
}
inline void name_pane(Pane& p, const char* title) {
    u32 n = 0;
    while (title[n] && n < MOST_TITLE) {
        p.title[n] = title[n];
        ++n;
    }
    while (n && title[n] && (static_cast<u8>(title[n]) & 0xC0) == 0x80) --n;
    p.title[n] = 0;
    if (!p.leaf) say(p, Word('T').text(p.title, MOST_TITLE));
}

inline void hand_over(Pane& p, const Rect* areas, u32 count) {
    Word w('D');
    w.word(++p.turn);
    for (u32 i = 0; i < count; ++i) w.half(areas[i].left).half(areas[i].top).half(areas[i].w()).half(areas[i].h());
    say(p, w);
    p.ours = false;
}

template <typename Tell>
bool hear_pane(Pane& p, Tell&& tell) {
    if (!p.talk) return false;
    u8 b[MOST_WORD];
    u64 object = 0;
    const i64 n = take_word(p.talk, b, &object, false);
    if (n == IO_AGAIN) return false;
    Input e{};
    e.window = p.window;
    e.time = static_cast<u32>(now_ms());
    if (n <= 0) {
        drop_talk(p);
        e.did = p.leaf || !open_pane(p) ? Did::Gone : Did::Lost;
        tell(e);
        return e.did == Did::Lost;
    }
    Heard h{ b, static_cast<u32>(n) };
    switch (b[0]) {
        case 'b':
            if (h.word() == p.turn) p.ours = true;
            break;
        case 's': {
            const Size size{ static_cast<i32>(h.half()), static_cast<i32>(h.half()) };
            p.scale = static_cast<i32>(h.half());
            if (!h.fine() || !give_sheet(p, size)) break;
            e.did = Did::Size;
            e.at = { size.w, size.h };
            tell(e);
            break;
        }
        case 'p':
            for (u8& s : p.seat) s = static_cast<u8>(h.byte());
            break;
        case 'k':
            e.did = Did::Key;
            e.code = static_cast<u16>(h.half());
            e.how = static_cast<u8>(h.byte());
            e.held = static_cast<u8>(h.byte());
            (void)h.half();
            e.letter = h.word();
            if (h.fine()) tell(e);
            break;
        case 'm': {
            const u32 how = h.byte();
            e.button = static_cast<u8>(h.byte());
            e.held = static_cast<u8>(h.byte());
            e.clicks = static_cast<u8>(h.byte());
            e.at.x = h.near();
            e.at.y = h.near();
            e.did = how == 3 ? Did::Down : how == 4 ? Did::Up : how == 1 ? Did::Leave : Did::Move;
            if (h.fine()) tell(e);
            break;
        }
        case 'r': {
            const i32 x = h.near(), y = h.near();
            if (!h.fine()) break;
            e.did = Did::Wheel;
            e.at = { x, y };
            tell(e);
            break;
        }
        case 'f':
            e.did = Did::Front;
            e.how = static_cast<u8>(h.byte());
            p.front = e.how != 0;
            e.first = p.front && !p.greeted;
            p.greeted = p.greeted || p.front;
            tell(e);
            break;
        case 'c':
            e.did = Did::Close;
            tell(e);
            break;
        case 'y':
            p.kept_turn = h.word();
            p.kept_bytes = h.word();
            p.kept_object = object;
            object = 0;
            p.answered = true;
            break;
        case 'e':
            drop_talk(p);
            p.gone = true;
            e.did = Did::Gone;
            tell(e);
            break;
        default: break;
    }
    if (object) (void)g_runtime->net->handle_close(object);
    return p.talk != 0;
}

}
