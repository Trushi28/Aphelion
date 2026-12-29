#pragma once
#include "akquartz.hpp"

/// The line to the desk. On Aphelion the lines and the shared memory are devices, elsewhere a socket somebody left open for us.
namespace mach::desk {

using namespace oc;

constexpr u32 NEW_LINE = 0x4150AF01;
constexpr u64 PATIENCE = 20000;
constexpr u32 MOST_WORD = 256, MOST_NAME = 48, MOST_TITLE = 120, MOST_AREAS = 30, MOST_KEPT = 1u << 20;
constexpr i32 SIDE = 8192;
constexpr i64 LATER = -11, OVER = -32;

struct Word {
    u8 b[MOST_WORD];
    u32 n = 0;

    explicit Word(char tag) { byte(static_cast<u8>(tag)); }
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

struct Door {
    bool asked;
    bool devices;
    i32 panes;
    i32 w, h, scale;
};
inline constinit Door g_door{ false, false, -1, 1280, 800, 100 };

inline void close(i32 fd) {
    if (fd >= 0) lx::call(lx::CLOSE, static_cast<u32>(fd));
}
inline bool wait_on(i32 fd, i16 want, u64 ms) {
    Pollfd p{ fd, want, 0 };
    const u64 end = mach_absolute_time() + ms * 1000000;
    for (;;) {
        const u64 now = mach_absolute_time();
        const i64 r = lx::call(lx::POLL, lx::at(&p), 1, now >= end ? 0 : (end - now) / 1000000 + 1);
        if (r > 0) return true;
        if (now >= end || (r < 0 && r != -4)) return false;
    }
}

struct Piece {
    const void* at;
    u64 bytes;
};
struct Envelope {
    void* name;
    u32 name_bytes;
    Piece* pieces;
    u64 count;
    void* extra;
    u64 extra_bytes;
    i32 flags;
};
struct Enclosed {
    u64 bytes;
    i32 level, kind, fd, pad;
};
static_assert(sizeof(Envelope) == 56 && sizeof(Enclosed) == 24);

inline i64 post(i32 to, const Word& w, i32 given = -1) {
    Piece p{ w.b, w.n };
    Enclosed x{ 20, 1, 1, given, 0 };
    Envelope e{ nullptr, 0, &p, 1, given >= 0 ? &x : nullptr, given >= 0 ? sizeof(x) : 0, 0 };
    for (;;) {
        const i64 r = lx::call(lx::SENDMSG, static_cast<u32>(to), lx::at(&e), 0x4040);
        if (r >= 0) return 0;
        if (r != LATER) return OVER;
        if (!wait_on(to, 4, PATIENCE)) return OVER;
    }
}
inline i64 take(i32 from, u8 (&b)[MOST_WORD], i32* given, bool wait) {
    *given = -1;
    if (wait && !wait_on(from, 1, PATIENCE)) return OVER;
    Piece p{ b, MOST_WORD };
    Enclosed x{};
    Envelope e{ nullptr, 0, &p, 1, &x, sizeof(x), 0 };
    const i64 r = lx::call(lx::RECVMSG, static_cast<u32>(from), lx::at(&e), 0x40000040);
    if (r == LATER) return LATER;
    if (r <= 0) return OVER;
    if (e.extra_bytes >= 20 && x.level == 1 && x.kind == 1) *given = x.fd;
    return r;
}
inline bool new_line(i32 (&ends)[2]) {
    if (g_door.devices) return lx::call(lx::IOCTL, static_cast<u32>(g_door.panes), NEW_LINE, lx::at(ends)) == 0;
    return lx::call(lx::SOCKETPAIR, 1, 5 | 0x80000, 0, lx::at(ends)) == 0;
}
inline u32* new_sheet(u64 bytes, i32* fd) {
    const i64 f = g_door.devices ? lx::call(lx::OPENAT, static_cast<u64>(static_cast<i64>(lx::AT_CWD)), lx::at("/dev/sheet"), 2 | lx::O_CLOEXEC, 0) : lx::call(319, lx::at("sheet"), 1);
    if (f < 0) return nullptr;
    const i64 at = lx::call(lx::FTRUNCATE, static_cast<u64>(f), bytes) == 0 ? lx::call(lx::MMAP, 0, bytes, PROT_READ | PROT_WRITE, 1, static_cast<u64>(f), 0) : -1;
    if (at < 0 && at > -4096) {
        close(static_cast<i32>(f));
        return nullptr;
    }
    *fd = static_cast<i32>(f);
    return reinterpret_cast<u32*>(at);
}
inline const u8* open_sheet(i32 fd, u64* bytes) {
    u64 facts[18] = {};
    *bytes = 0;
    if (lx::call(5, static_cast<u32>(fd), lx::at(facts)) != 0 || !facts[6]) return nullptr;
    const i64 at = lx::call(lx::MMAP, 0, facts[6], PROT_READ, 1, static_cast<u32>(fd), 0);
    if (at < 0 && at > -4096) return nullptr;
    *bytes = facts[6];
    return reinterpret_cast<const u8*>(at);
}
inline void unmap(const void* at, u64 bytes) { lx::call(lx::MUNMAP, lx::at(at), (bytes + 4095) & ~4095ull); }

inline void read_letters(i32 fd) {
    if (!draw::g_letters.open) {
        u64 bytes = 0;
        if (const u8* at = open_sheet(fd, &bytes); at && !draw::g_letters.read(at, bytes)) unmap(at, bytes);
    }
    close(fd);
}

/// Asks the desk how large it is and for the letters. Quietly does without when there is no desk.
inline void look() {
    if (g_door.asked) return;
    g_door.asked = true;
    const i64 fd = lx::call(lx::OPENAT, static_cast<u64>(static_cast<i64>(lx::AT_CWD)), lx::at("/dev/pane"), 2 | lx::O_CLOEXEC, 0);
    if (fd >= 0) {
        g_door.devices = true;
        g_door.panes = static_cast<i32>(fd);
    } else if (const char* named = getenv("APHELION_PANES")) {
        g_door.panes = static_cast<i32>(strtol(named, nullptr, 10));
        lx::call(lx::FCNTL, static_cast<u32>(g_door.panes), 2, 1);
    }
    i32 ends[2];
    if (g_door.panes < 0 || !new_line(ends)) return;
    Word w('L');
    w.byte('O').byte('O').byte('K').byte(1);
    const i64 sent = desk::post(g_door.panes, w, ends[1]);
    close(ends[1]);
    u8 b[MOST_WORD];
    i32 letters = -1;
    if (sent == 0 && take(ends[0], b, &letters, true) == 7 && b[0] == 'i') {
        Heard h{ b, 7 };
        const i32 wide = static_cast<i32>(h.half()), high = static_cast<i32>(h.half()), scale = static_cast<i32>(h.half());
        if (wide > 0 && high > 0 && scale >= 50 && scale <= 1000) {
            g_door.w = wide;
            g_door.h = high;
            g_door.scale = scale;
            g_scale = scale / 100.0;
        }
    }
    if (letters >= 0) read_letters(letters);
    close(ends[0]);
}
inline bool here() {
    look();
    return g_door.panes >= 0;
}

enum class Shape : u8 { Arrow, Hand, Text, Cross, Move, Wide, Tall, Falling, Rising, None };
enum class Did : u8 { Move, In, Out, Down, Up, Wheel, Pinch, Key, Front, Close, Size, Free, Lost, Gone };
struct Input {
    Did did;
    u8 button, held, clicks, how;
    u16 code;
    u32 letter;
    i32 x, y;
};

struct Pane {
    i32 talk;
    i32 object;
    u32* sheet;
    u64 sheet_bytes;
    i32 w, h;
    i32 want_w, want_h;
    i32 scale;
    u8 seat[16];
    u32 turn;
    bool ours, leaf, gone, front, met;
    Pane* to;
    draw::Area from;
    bool beside;
    i32 x, y;
    i32 least_w, least_h, most_w, most_h;
    Shape shape;
    char title[MOST_TITLE + 1];
    void* owner;
    u32 kept_turn, kept_bytes;
    i32 kept_object;
    bool answered;
    char name[MOST_NAME + 1];
};

inline void say(Pane& p, const Word& w, i32 given = -1) {
    if (p.talk > 0) (void)desk::post(p.talk, w, given);
}
inline void (*g_line_changed)(Pane& p, i32 was) = nullptr;
inline void set_talk(Pane& p, i32 fd) {
    const i32 was = p.talk;
    p.talk = fd;
    if (g_line_changed) g_line_changed(p, was);
    if (was > 0) close(was);
}
inline void drop_sheet(Pane& p) {
    if (!p.sheet) return;
    unmap(p.sheet, p.sheet_bytes);
    close(p.object);
    p.sheet = nullptr;
    p.object = 0;
}
inline void close_pane(Pane& p) {
    p.front = p.met = false;
    set_talk(p, 0);
    drop_sheet(p);
    if (p.kept_object > 0) close(p.kept_object);
    p.kept_object = 0;
}
inline bool give_sheet(Pane& p, i32 w, i32 h) {
    if (w <= 0 || h <= 0 || w > SIDE || h > SIDE) return false;
    if (!p.sheet || w != p.w || h != p.h) {
        drop_sheet(p);
        p.sheet_bytes = static_cast<u64>(w) * static_cast<u64>(h) * 4;
        p.sheet = new_sheet(p.sheet_bytes, &p.object);
        if (!p.sheet) return false;
        p.w = w;
        p.h = h;
    }
    p.ours = true;
    return desk::post(p.talk, Word('S').half(w).half(h), p.object) == 0;
}
inline void say_limits(Pane& p) {
    if (!p.leaf && (p.least_w || p.most_w)) say(p, Word('L').half(most(p.least_w, 1)).half(most(p.least_h, 1)).half(p.most_w ? p.most_w : 0xFFFF).half(p.most_h ? p.most_h : 0xFFFF));
}
inline i64 ask_once(Pane& p) {
    i32 ends[2];
    if (!new_line(ends)) return -1;
    i64 r;
    if (p.leaf) {
        r = p.to && p.to->talk > 0 ? desk::post(p.to->talk, Word('J').half(p.from.l).half(p.from.t).half(p.from.w()).half(p.from.h()).byte(p.beside).half(p.want_w).half(p.want_h), ends[1]) : OVER;
    } else {
        Word w('P');
        w.byte('A').byte('N').byte('E').byte(1).byte(static_cast<u32>(strlen(p.name))).half(p.want_w).half(p.want_h);
        for (const u8 s : p.seat) w.byte(s);
        w.text(p.name, MOST_NAME).text(p.title, MOST_TITLE);
        r = desk::post(g_door.panes, w, ends[1]);
    }
    close(ends[1]);
    u8 b[MOST_WORD];
    i32 letters = -1;
    const i64 n = r == 0 ? take(ends[0], b, &letters, true) : r;
    if (n == 23 && b[0] == 'o') {
        Heard h{ b, 23 };
        const i32 wide = static_cast<i32>(h.half()), high = static_cast<i32>(h.half());
        p.scale = static_cast<i32>(h.half());
        for (u8& s : p.seat) s = static_cast<u8>(h.byte());
        if (letters >= 0) read_letters(letters);
        if (p.leaf) {
            p.x = static_cast<i16>(p.seat[0] | p.seat[1] << 8);
            p.y = static_cast<i16>(p.seat[2] | p.seat[3] << 8);
        }
        set_talk(p, ends[0]);
        if (p.scale >= 50 && p.scale <= 1000 && give_sheet(p, wide, high)) {
            say_limits(p);
            if (!p.leaf) say(p, Word('P').byte(static_cast<u32>(p.shape)));
            return 0;
        }
        set_talk(p, 0);
        return -1;
    }
    if (letters >= 0) close(letters);
    close(ends[0]);
    return n == OVER ? OVER : -1;
}
inline bool open_pane(Pane& p) {
    if (!here()) return false;
    const u64 end = mach_absolute_time() + PATIENCE * 1000000;
    p.gone = false;
    for (;;) {
        const i64 r = ask_once(p);
        if (r == 0) return true;
        if (r != OVER || p.leaf || mach_absolute_time() >= end) {
            p.gone = true;
            return false;
        }
        sleep_for(0.02);
    }
}
inline void set_shape(Pane& p, Shape s) {
    if (p.shape == s) return;
    p.shape = s;
    say(p, Word('P').byte(static_cast<u32>(s)));
}
inline void name_pane(Pane& p, const char* title) {
    u32 n = 0;
    for (; title[n] && n < MOST_TITLE; ++n) p.title[n] = title[n];
    while (n && title[n] && (static_cast<u8>(title[n]) & 0xC0) == 0x80) --n;
    p.title[n] = 0;
    if (!p.leaf) say(p, Word('T').text(p.title, MOST_TITLE));
}
inline void hand_over(Pane& p, const draw::Area& a) {
    say(p, Word('D').word(++p.turn).half(a.l).half(a.t).half(a.w()).half(a.h()));
    p.ours = false;
}

/// Reads one word from the desk. `tell` hears about everything a window has to know.
template <class Tell>
bool hear(Pane& p, Tell&& tell) {
    if (p.talk <= 0) return false;
    u8 b[MOST_WORD];
    i32 object = -1;
    const i64 n = take(p.talk, b, &object, false);
    if (n == LATER) return false;
    Input e{};
    if (n <= 0) {
        set_talk(p, 0);
        e.did = p.leaf || !open_pane(p) ? Did::Gone : Did::Lost;
        const bool more = e.did == Did::Lost;
        tell(e);
        return more;
    }
    Heard h{ b, static_cast<u32>(n) };
    bool known = false;
    switch (b[0]) {
        case 'b':
            if (h.word() == p.turn) p.ours = known = true;
            e.did = Did::Free;
            break;
        case 's':
            e.did = Did::Size;
            e.x = static_cast<i32>(h.half());
            e.y = static_cast<i32>(h.half());
            p.scale = static_cast<i32>(h.half());
            known = h.fine() && p.scale >= 50 && p.scale <= 1000 && give_sheet(p, e.x, e.y);
            break;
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
            known = h.fine();
            break;
        case 'm': {
            const u32 how = h.byte();
            e.button = static_cast<u8>(h.byte());
            e.held = static_cast<u8>(h.byte());
            e.clicks = static_cast<u8>(h.byte());
            e.x = h.near();
            e.y = h.near();
            e.did = how == 0 ? Did::In : how == 1 ? Did::Out : how == 3 ? Did::Down : how == 4 ? Did::Up : Did::Move;
            known = h.fine();
            break;
        }
        case 'r':
        case 'z':
            e.did = b[0] == 'r' ? Did::Wheel : Did::Pinch;
            e.x = h.near();
            e.y = b[0] == 'r' ? h.near() : 0;
            known = b[0] == 'z' || h.fine();
            break;
        case 'f':
            e.did = Did::Front;
            e.how = static_cast<u8>(h.byte());
            p.front = e.how != 0;
            p.met = true;
            known = true;
            break;
        case 'c':
            e.did = Did::Close;
            known = true;
            break;
        case 'y':
            p.kept_turn = h.word();
            p.kept_bytes = h.word();
            if (p.kept_object > 0) close(p.kept_object);
            p.kept_object = object > 0 ? object : 0;
            object = -1;
            p.answered = true;
            break;
        case 'e':
            set_talk(p, 0);
            p.gone = true;
            e.did = Did::Gone;
            known = true;
            break;
        default: break;
    }
    if (object >= 0) close(object);
    const bool more = p.talk > 0;
    if (known) tell(e);
    return more;
}

/// Puts text where every program of the desk can fetch it.
inline bool put_text(Pane& p, const char* text, u64 bytes) {
    if (p.talk <= 0 || bytes > MOST_KEPT) return false;
    i32 fd = -1;
    const u64 room = most<u64>(bytes, 1);
    u32* at = new_sheet(room, &fd);
    if (!at) return false;
    memcpy(at, text, bytes);
    unmap(at, room);
    say(p, Word('K').word(static_cast<u32>(bytes)), fd);
    close(fd);
    return true;
}

}
