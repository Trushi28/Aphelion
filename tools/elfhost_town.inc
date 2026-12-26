namespace town {

constexpr u64 LINE = 1ull << 58;
constexpr u32 MOST = 96;
bool g_open = false;
bool g_sleeping = false;
bool g_unreachable = false;
u32 g_answered = 0;

lens::Table& table() { return *reinterpret_cast<lens::Table*>(g_domain); }

struct Door {
    u64 talk;
    u16 port;
    bool shut;
    bool polite;
};
struct Line {
    u64 end[2];
    u16 door;
    bool over[2];
    bool hung;
};
struct Post {
    u64 cord;
    u16 port;
};
struct Waiting {
    u64 cord;
    u16 port;
    u16 own;
};

Door g_door[MOST];
Line g_line[MOST];
Post g_post[MOST];
Waiting g_waiting[MOST];
u16 g_next_port = 50000;

constexpr cometline::Place HOME{ { 127, 0, 0, 1 }, 0 };

void write_hello(u8* b, cometline::Why why, cometline::Place here, cometline::Place there) {
    __builtin_memset(b, 0, 16);
    b[0] = static_cast<u8>(why);
    __builtin_memcpy(b + 4, here.ip, 4);
    cometline::put_two(b + 8, here.port);
    cometline::put_two(b + 10, there.port);
    __builtin_memcpy(b + 12, there.ip, 4);
}

template <typename T>
T* room(T (&list)[MOST], u64 T::*key) {
    for (T& t : list)
        if (!(t.*key)) return &t;
    return nullptr;
}

u32 look(u64 h, u32 want) {
    handleabi::WaitEntry e{ h, want, 0 };
    return os::handle_wait(&e, 1, 0) > 0 ? e.got : 0;
}

void drop(u64& h) {
    if (h) os::handle_close(h);
    h = 0;
}

bool taken(u16 port, bool door) {
    if (door) {
        for (const Door& d : g_door)
            if (d.talk && d.port == port) return true;
        return false;
    }
    for (const Post& p : g_post)
        if (p.cord && p.port == port) return true;
    return false;
}

void refuse(u64 cord, cometline::Why why) {
    u8 b[16];
    write_hello(b, why, {}, {});
    (void)os::file_write(cord, 0, b, sizeof(b));
    (void)os::cord_finish(cord, 0);
    os::handle_close(cord);
}

void call(Waiting& w) {
    u8 b[16];
    Door* door = nullptr;
    for (Door& d : g_door)
        if (d.talk && d.port == w.port && !d.shut) door = &d;
    Line* line = nullptr;
    for (Line& l : g_line)
        if (!l.end[0] && !line) line = &l;
    if (g_unreachable) return refuse(w.cord, cometline::Why::NoWay);
    if (!door || !line) return refuse(w.cord, cometline::Why::Refused);
    u64 pair[2];
    if (os::cord_create(32768, door->polite ? handleabi::CORD_OTHER_POLITE : 0, pair) != 0) return refuse(w.cord, cometline::Why::TooMany);
    cometline::Place from = HOME, to = HOME;
    from.port = w.own ? w.own : g_next_port++;
    to.port = door->port;
    write_hello(b, cometline::Why::None, to, from);
    if (os::channel_send(door->talk, b, sizeof(b), &pair[1], 1) != 0) {
        os::handle_close(pair[0]);
        os::handle_close(pair[1]);
        return refuse(w.cord, cometline::Why::Refused);
    }
    write_hello(b, cometline::Why::None, from, to);
    (void)os::file_write(w.cord, 0, b, sizeof(b));
    *line = Line{ { w.cord, pair[0] }, door->port, {}, false };
}

void cut(Line& l) {
    for (u64& end : l.end) {
        (void)os::cord_finish(end, 1);
        drop(end);
    }
}

bool carry(Line& l) {
    bool moved = false;
    for (u32 side = 0; side < 2; ++side) {
        if (!l.over[side] || !(lx::net::Os::fate(l.end[side]) & fileabi::STAT_BROKEN)) continue;
        cut(l);
        return true;
    }
    for (u32 from = 0; from < 2; ++from) {
        const u64 a = l.end[from], b = l.end[from ^ 1];
        static u8 part[4096];
        while (!l.over[from]) {
            const i64 n = os::file_read(a, fileabi::PEEK, part, sizeof(part));
            if (n == handleabi::ERR_AGAIN) break;
            if (n == 0) {
                l.over[from] = true;
                (void)os::cord_finish(b, 0);
                moved = true;
                break;
            }
            if (n < 0) {
                cut(l);
                return true;
            }
            const i64 w = os::file_write(b, 0, part, static_cast<u64>(n));
            if (w == handleabi::ERR_AGAIN) break;
            if (w < 0) {
                cut(l);
                return true;
            }
            (void)os::file_read(a, 0, part, static_cast<u64>(w));
            moved = true;
        }
    }
    if (l.over[0] && l.over[1]) {
        drop(l.end[0]);
        drop(l.end[1]);
    }
    return moved;
}

bool carry(Post& p) {
    static u8 letter[cometline::LETTER + cometline::MOST_LETTER];
    bool moved = false;
    for (;;) {
        const i64 n = os::file_read(p.cord, fileabi::PEEK, letter, cometline::LETTER);
        if (n == handleabi::ERR_AGAIN) return moved;
        if (n != cometline::LETTER) return drop(p.cord), true;
        u8 head[cometline::LETTER];
        __builtin_memcpy(head, letter, sizeof(head));
        const cometline::Letter l = cometline::read_letter(head);
        if (os::file_read(p.cord, 0, letter, cometline::LETTER + l.length) != cometline::LETTER + l.length) return drop(p.cord), true;
        Post* to = nullptr;
        for (Post& q : g_post)
            if (q.cord && q.port == l.place.port && l.place.home()) to = &q;
        cometline::Place from = HOME;
        from.port = p.port;
        if (g_unreachable) cometline::write_letter(letter, cometline::NOT_CARRIED, l.place);
        else if (to) cometline::write_letter(letter, l.length, from);
        else cometline::write_letter(letter, cometline::NOBODY, l.place);
        const bool back = g_unreachable || !to;
        (void)os::file_write(back ? p.cord : to->cord, 0, letter, back ? cometline::LETTER : cometline::LETTER + l.length);
        moved = true;
    }
}

void tend() {
    if (!g_open || g_sleeping) return;
    g_sleeping = true;
    for (Door& d : g_door) {
        u8 b[8];
        if (!d.talk) continue;
        const i64 n = os::channel_recv(d.talk, b, sizeof(b), nullptr, 0, false);
        if (n == 4 && !__builtin_memcmp(b, "open", 4)) d.shut = false;
        if (n >= 0 || n == handleabi::ERR_AGAIN) continue;
        drop(d.talk);
        for (Line& l : g_line)
            if (l.end[0] && l.door == d.port && !l.hung && (look(l.end[1], handleabi::WAIT_HANGUP) & handleabi::WAIT_HANGUP)) cut(l);
    }
    for (Waiting& w : g_waiting) {
        if (!w.cord) continue;
        call(w);
        w.cord = 0;
    }
    for (bool moved = true; moved;) {
        moved = false;
        for (Line& l : g_line)
            if (l.end[0]) moved = carry(l) || moved;
        for (Post& p : g_post)
            if (p.cord) moved = carry(p) || moved;
    }
    for (Line& l : g_line) l.hung = l.end[0] && (look(l.end[1], handleabi::WAIT_HANGUP) & handleabi::WAIT_HANGUP);
    g_sleeping = false;
}

i64 ask(const u8* b, u64 length, const u64* given, u64 count) {
    if (!g_open) return handleabi::ERR_CLOSED;
    u64 end = count == 1 ? given[0] : 0;
    const u32 name = b[3];
    ++g_answered;
    if (length < cometline::HEADER + name || b[0] != cometline::VERSION || !end || name > cometline::MOST_NAME) return printf("FAIL: a request that makes no sense\n"), handleabi::ERR_CLOSED;
    const u16 port = cometline::two(b + 4), own = cometline::two(b + 6);
    const bool home = length - cometline::HEADER - name == 0 || !__builtin_memcmp(b + cometline::HEADER + name, "127.0.0.1", 9);
    u8 hello[16];
    cometline::Place here = length - cometline::HEADER - name ? HOME : cometline::Place{};
    here.port = port ? port : g_next_port;
    switch (b[1]) {
        case 'c':
            if (Waiting* w = room(g_waiting, &Waiting::cord)) *w = { end, port, own };
            return 0;
        case 'a': {
            Door* d = room(g_door, &Door::talk);
            const bool bad = !d || taken(here.port, true);
            write_hello(hello, !home ? cometline::Why::NoWay : bad ? cometline::Why::PortTaken : cometline::Why::None, here, {});
            (void)os::channel_send(end, hello, sizeof(hello), nullptr, 0);
            if (!home || bad) return os::handle_close(end), 0;
            g_next_port += !port;
            *d = Door{ end, here.port, (b[2] & cometline::SHUT) != 0, (b[2] & cometline::POLITE_VISITORS) != 0 };
            return 0;
        }
        case 'p': {
            Post* p = room(g_post, &Post::cord);
            const bool bad = !p || taken(here.port, false);
            write_hello(hello, !home ? cometline::Why::NoWay : bad ? cometline::Why::PortTaken : cometline::Why::None, here, {});
            (void)os::file_write(end, 0, hello, sizeof(hello));
            if (!home || bad) return os::handle_close(end), 0;
            g_next_port += !port;
            *p = Post{ end, here.port };
            return 0;
        }
        case 's': {
            const u8 state[11] = { 0, 7, 24, 10, 0, 2, 15, 10, 0, 2, 2 };
            (void)os::channel_send(end, state, sizeof(state), nullptr, 0);
            os::handle_close(end);
            return 0;
        }
    }
    printf("FAIL: a request of an unknown kind\n");
    return handleabi::ERR_CLOSED;
}

void rest() {
    for (Door& d : g_door) drop(d.talk);
    for (Post& p : g_post) drop(p.cord);
    for (Waiting& w : g_waiting) drop(w.cord);
    for (Line& l : g_line) drop(l.end[0]), drop(l.end[1]);
}

}
