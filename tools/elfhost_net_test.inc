constexpr u64 NEAR_AT = TOUCHED + 4096, TOLD_AT = TOUCHED + 8192;
constexpr u32 PLACES = 12;

struct Spot {
    u16 here;
    u16 there;
};

Spot g_spot[PLACES];
u32 g_spots = 0;
u32 g_one_way = 0;

void net_open(bool open) {
    town::g_open = open;
    cometline::g_line = open ? town::LINE : 0;
    if (!open) town::rest();
}

u16 port_at(const u8* at) { return static_cast<u16>(at[2] << 8 | at[3]); }

void put_place(u64 at, bool mine_too, u16 here, u16 there) {
    lx::Address a{ 2, {}, { 127, 0, 0, 1 }, {} };
    a.port[0] = static_cast<u8>(there >> 8);
    a.port[1] = static_cast<u8>(there);
    __builtin_memcpy(g_theirs + at, &a, sizeof(a));
    a.port[0] = static_cast<u8>(here >> 8);
    a.port[1] = static_cast<u8>(here);
    if (mine_too) __builtin_memcpy(mine(at), &a, sizeof(a));
}

Pair town_both(u64 nr, Arg a = 0, Arg b = 0, Arg c = 0, Arg d = 0, Arg e = 0, Arg f = 0) {
    const u64 r = reinterpret_cast<u64>(g_theirs);
    Pair p;
    town::tend();
    p.host = host_call(nr, a.in(g_mine), b.in(g_mine), c.in(g_mine), d.in(g_mine), e.in(g_mine), f.in(g_mine));
    town::tend();
    p.real = linux_call(nr, a.in(r), b.in(r), c.in(r), d.in(r), e.in(r), f.in(r));
    return p;
}

void learn_place(i64 fd) {
    const u32 room = 16;
    fill_both(TOLD_AT, &room, 4);
    const Pair p = town_both(lx::SYS_getsockname, fd, At{ NEAR_AT }, At{ TOLD_AT });
    if (p.host || p.real || g_spots == PLACES) return;
    g_spot[g_spots++] = Spot{ port_at(mine(NEAR_AT)), port_at(g_theirs + NEAR_AT) };
}

Spot some_place() { return g_spots && below(8) ? g_spot[below(g_spots)] : Spot{ 9, 9 }; }

bool is_letters(i64 fd) {
    i32 type = 0, size = 4;
    return linux_call(lx::SYS_getsockopt, fd, 1, 3, reinterpret_cast<u64>(&type), reinterpret_cast<u64>(&size)) == 0 && type == 2;
}

u16 own_port(i64 fd) {
    lx::Address at{};
    i32 size = sizeof(at);
    linux_call(lx::SYS_getsockname, fd, reinterpret_cast<u64>(&at), reinterpret_cast<u64>(&size));
    return port_at(reinterpret_cast<u8*>(&at));
}

bool is_letter_box(i64 fd) {
    if (!is_letters(fd)) return false;
    const u16 port = own_port(fd);
    for (u32 i = 0; i < g_spots; ++i)
        if (g_spot[i].there == port) return true;
    return false;
}

bool nothing_left(const char* what, u64 run) {
    for (i64 fd = 3; fd < 128; ++fd) (void)town_both(lx::SYS_close, fd);
    town::tend();
    town::tend();
    for (const lx::File& f : lx::fs::g_files)
        if (f.refs && &f - lx::fs::g_files > 2) return wrong(what, run, { 1, 0 });
    town::rest();
    return true;
}

Pair talk_step(bool pairs) {
    u8 data[400];
    const i64 fd = pick_fd();
    Pair p{ 0, 0 };
    switch (below(15)) {
        case 0:
        case 1:
        case 2: {
            const u64 length = pairs || below(9) ? 1 + below(300) : 0;
            for (u8& b : data) b = static_cast<u8>(rnd());
            fill_both(DATA_AT, data, sizeof(data));
            const bool plain = below(3) == 0 && length;
            p = plain ? town_both(lx::SYS_write, fd, At{ DATA_AT }, length) : town_both(lx::SYS_sendto, fd, At{ DATA_AT }, length, 0x4000);
            step("%s(%ld, %lu) = %ld", plain ? "write" : "send", fd, length, p.real);
            break;
        }
        case 3:
        case 4:
        case 5: {
            static const u32 how[] = { 0, 0, 0, 2, 0x100, 0x20, 0x22 };
            const u64 length = 1 + below(500);
            u32 flags = how[below(7)];
            i32 type = 0, size = 4;
            linux_call(lx::SYS_getsockopt, fd, 1, 3, reinterpret_cast<u64>(&type), reinterpret_cast<u64>(&size));
            if (type == 1) flags &= ~0x20u;
            const bool plain = below(3) == 0;
            p = plain ? town_both(lx::SYS_read, fd, At{ DATA_AT }, length) : town_both(lx::SYS_recvfrom, fd, At{ DATA_AT }, length, flags);
            step("%s(%ld, %lu, %x) = %ld", plain ? "read" : "receive", fd, length, plain ? 0 : flags, p.real);
            break;
        }
        case 6: {
            const u32 how = pairs ? 1 + 2 * static_cast<u32>(below(2)) : below(9) ? g_one_way : 3;
            i32 listens = 0, size = 4;
            linux_call(lx::SYS_getsockopt, fd, 1, 30, reinterpret_cast<u64>(&listens), reinterpret_cast<u64>(&size));
            u8 name[16];
            size = sizeof(name);
            const bool alone = !pairs && !is_letters(fd) && linux_call(lx::SYS_getpeername, fd, reinterpret_cast<u64>(name), reinterpret_cast<u64>(&size)) != 0;
            if (below(3) || listens || alone) break;
            p = town_both(lx::SYS_shutdown, fd, how);
            step("shutdown(%ld, %u) = %ld", fd, how, p.real);
            break;
        }
        case 7:
            if (below(2)) break;
            p = town_both(lx::SYS_close, fd);
            step("close(%ld) = %ld", fd, p.real);
            break;
        case 8: {
            if (below(3)) break;
            const i64 to = pick_fd();
            p = below(2) ? town_both(lx::SYS_dup, fd) : town_both(lx::SYS_dup2, fd, to);
            step("dup(%ld, %ld) = %ld", fd, to, p.real);
            break;
        }
        case 9:
        case 10: {
            static const u32 name[] = { 3, 4, 4, 4, 30, 38, 39, 2, 9 };
            const u32 what = name[below(9)], room = below(6) ? 4 : static_cast<u32>(below(9));
            const u32 zero[4] = {};
            fill_both(STRUCT_AT, zero, 16);
            fill_both(STRUCT_AT + 16, &room, 4);
            p = town_both(lx::SYS_getsockopt, fd, 1, what, At{ STRUCT_AT }, At{ STRUCT_AT + 16 });
            step("option(%ld, %u, room %u) = %ld, %d", fd, what, room, p.real, *reinterpret_cast<i32*>(g_theirs + STRUCT_AT));
            break;
        }
        case 11:
        case 12: {
            lx::Poll list[12];
            const u32 n = 1 + static_cast<u32>(below(11));
            static const i16 wanted[] = { 1, 4, 5, 0, 0x2005, 0x2000 };
            for (u32 k = 0; k < n; ++k) list[k] = { static_cast<i32>(pick_fd()), wanted[below(6)], 0 };
            fill_both(DATA_AT, list, sizeof(list));
            p = town_both(lx::SYS_poll, At{ DATA_AT }, n, 0);
            step("poll(%u) = %ld", n, p.real);
            for (u32 k = 0; k < n; ++k) {
                const lx::Poll& l = reinterpret_cast<lx::Poll*>(g_theirs + DATA_AT)[k];
                step("  %d for %x: %x", l.fd, l.events, l.returned);
            }
            break;
        }
        case 13: {
            const u32 none = 0;
            fill_both(STRUCT_AT, &none, 4);
            p = town_both(lx::SYS_ioctl, fd, 0x541B, At{ STRUCT_AT });
            step("waiting(%ld) = %ld, %u", fd, p.real, *reinterpret_cast<u32*>(g_theirs + STRUCT_AT));
            if (!p.same() && p.host == lx::ENOTTY) p = { 0, 0 }, fill_both(STRUCT_AT, &none, 4);
            break;
        }
        case 14: {
            lx::Vector v[3];
            const u32 n = 1 + static_cast<u32>(below(3));
            const bool out = below(2);
            u64 at = DATA_AT, bytes[3];
            for (u32 k = 0; k < n; ++k, at += 128) bytes[k] = (pairs && !k) + below(100);
            for (u32 side = 0; side < 2; ++side) {
                u8* base = side ? g_theirs : mine(0);
                for (u32 k = 0; k < n; ++k) v[k] = { reinterpret_cast<u64>(base) + DATA_AT + k * 128, bytes[k] };
                __builtin_memcpy(base + NEAR_AT, v, sizeof(v));
            }
            p = town_both(out ? lx::SYS_writev : lx::SYS_readv, fd, At{ NEAR_AT }, n);
            step("%s(%ld, %lu, %lu, %lu of %u) = %ld", out ? "writev" : "readv", fd, bytes[0], bytes[1], bytes[2], n, p.real);
            break;
        }
    }
    return p;
}

bool pair_run(u64 run, u32 steps) {
    static const u32 type[] = { 1, 2, 5 };
    seed(run);
    g_steps = 0;
    u32 made = 0;
    for (u32 i = 0; i < steps; ++i) {
        Pair p{ 0, 0 };
        if (made < 6 && below(12) == 0) {
            const u32 t = type[below(3)];
            p = town_both(lx::SYS_socketpair, 1, t | lx::O_NONBLOCK, 0, At{ STRUCT_AT });
            step("socketpair(%u) = %ld, %d %d", t, p.real, *reinterpret_cast<i32*>(g_theirs + STRUCT_AT), *reinterpret_cast<i32*>(g_theirs + STRUCT_AT + 4));
            ++made;
        } else {
            p = talk_step(true);
        }
        if (!p.same() || !arenas_match()) return wrong("pairs of sockets", run, p);
    }
    return nothing_left("a pair left open", run);
}

bool net_try(u64 run, u32 steps) {
    seed(run);
    g_steps = 0;
    g_spots = 0;
    g_one_way = run & 1;
    const u32 on = 1;
    u32 made = 0;
    i64 set = town_both(lx::SYS_epoll_create1, 0).real;
    for (u32 i = 0; i < steps; ++i) {
        Pair p{ 0, 0 };
        const i64 fd = pick_fd();
        switch (made < 10 ? below(16) : 4 + below(12)) {
            case 0:
            case 1: {
                const u32 t = 1 + static_cast<u32>(below(2));
                p = town_both(lx::SYS_socket, 2, t | lx::O_NONBLOCK, 0);
                step("socket(%u) = %ld", t, p.real);
                fill_both(STRUCT_AT, &on, 4);
                (void)town_both(lx::SYS_setsockopt, p.real, 6, 1, At{ STRUCT_AT }, 4);
                ++made;
                break;
            }
            case 2:
            case 3: {
                const u32 t = below(3) ? 1 : 2;
                p = town_both(lx::SYS_socket, 2, t | lx::O_NONBLOCK, 0);
                if (p.real < 0) break;
                const i64 door = p.real;
                fill_both(STRUCT_AT, &on, 4);
                (void)town_both(lx::SYS_setsockopt, door, 1, 2, At{ STRUCT_AT }, 4);
                (void)town_both(lx::SYS_setsockopt, door, 6, 1, At{ STRUCT_AT }, 4);
                put_place(NEAR_AT, true, 0, 0);
                p = town_both(lx::SYS_bind, door, At{ NEAR_AT }, 16);
                if (p.same() && t == 1 && below(6)) p = town_both(lx::SYS_listen, door, 100);
                learn_place(door);
                step("door(%u) = %ld, place %u", t, door, g_spots - 1);
                ++made;
                break;
            }
            case 4:
            case 5: {
                const Spot to = some_place();
                if (is_letter_box(fd) || own_port(fd) == to.there) break;
                put_place(NEAR_AT, true, to.here, to.there);
                p = town_both(lx::SYS_connect, fd, At{ NEAR_AT }, 16);
                step("connect(%ld, %u) = %ld", fd, to.there, p.real);
                break;
            }
            case 6:
            case 7: {
                p = town_both(lx::SYS_accept4, fd, 0, 0, lx::O_NONBLOCK);
                step("accept(%ld) = %ld", fd, p.real);
                break;
            }
            case 8: {
                const Spot to = some_place();
                u8 data[200];
                const u64 length = below(200);
                for (u8& b : data) b = static_cast<u8>(rnd());
                fill_both(DATA_AT, data, sizeof(data));
                put_place(NEAR_AT, true, to.here, to.there);
                i32 type = 0, size = 4;
                linux_call(lx::SYS_getsockopt, fd, 1, 3, reinterpret_cast<u64>(&type), reinterpret_cast<u64>(&size));
                if (type != 2) break;
                p = town_both(lx::SYS_sendto, fd, At{ DATA_AT }, length, 0x4000, At{ NEAR_AT }, 16);
                step("sendto(%ld, %lu, %u) = %ld", fd, length, to.there, p.real);
                break;
            }
            case 9: {
                if (fd == set) break;
                static const u32 wanted[] = { 1, 4, 5, 0, 0x2001, 1 | 1u << 30 };
                const lx::EpollEvent e{ wanted[below(6)], static_cast<u64>(fd) };
                const u64 how = 1 + below(3);
                fill_both(STRUCT_AT, &e, sizeof(e));
                p = town_both(lx::SYS_epoll_ctl, set, how, fd, At{ STRUCT_AT });
                step("watch(%lu, %ld, %x) = %ld", how, fd, e.events, p.real);
                break;
            }
            case 10: {
                __builtin_memset(mine(DATA_AT), 0, 600);
                __builtin_memset(g_theirs + DATA_AT, 0, 600);
                p = town_both(lx::SYS_epoll_wait, set, At{ DATA_AT }, 40, 0);
                step("epoll_wait = %ld", p.real);
                for (u32 side = 0; side < 2; ++side) {
                    lx::EpollEvent* e = reinterpret_cast<lx::EpollEvent*>(side ? g_theirs + DATA_AT : mine(DATA_AT));
                    const i64 n = side ? p.real : p.host;
                    for (i64 a = 0; a < n; ++a)
                        for (i64 b = a + 1; b < n; ++b)
                            if (e[b].data < e[a].data || (e[b].data == e[a].data && e[b].events < e[a].events)) {
                                const lx::EpollEvent swap = e[a];
                                e[a] = e[b];
                                e[b] = swap;
                            }
                    for (i64 a = 0; a < n; ++a) step("  %s: %lu %x", side ? "Linux" : "here", e[a].data, e[a].events);
                }
                break;
            }
            case 11: {
                const u32 room = 16;
                const bool far = below(2);
                fill_both(TOLD_AT, &room, 4);
                p = town_both(far ? lx::SYS_getpeername : lx::SYS_getsockname, fd, At{ NEAR_AT }, At{ TOLD_AT });
                step("%s(%ld) = %ld, port %u here %u, %x here %x", far ? "far name" : "own name", fd, p.real, port_at(g_theirs + NEAR_AT), port_at(mine(NEAR_AT)), *reinterpret_cast<u32*>(g_theirs + NEAR_AT + 4), *reinterpret_cast<u32*>(mine(NEAR_AT) + 4));
                if (p.same() && p.real == 0 && (port_at(mine(NEAR_AT)) || is_letters(fd)) && (__builtin_memcmp(mine(NEAR_AT), g_theirs + NEAR_AT, 2) || __builtin_memcmp(mine(NEAR_AT) + 4, g_theirs + NEAR_AT + 4, 4) || (port_at(mine(NEAR_AT)) && !port_at(g_theirs + NEAR_AT)))) return wrong("sockets, a name", run, p);
                break;
            }
            default:
                if (fd != set) p = talk_step(false);
                break;
        }
        if (!p.same() || !arenas_match()) return wrong("sockets", run, p);
    }
    return nothing_left("a socket left open", run);
}

bool net_run(u64 run, u32 steps) {
    for (u32 left = 3; left;) {
        g_hushed = --left != 0;
        if (net_try(run, steps)) return !(g_hushed = false);
        (void)nothing_left("a socket left open", run);
        __builtin_memcpy(mine(0), g_theirs, ARENA);
    }
    return false;
}

i64 net_call(u64 nr, Arg a = 0, Arg b = 0, Arg c = 0, Arg d = 0, Arg e = 0, Arg f = 0) {
    town::tend();
    const i64 r = host_call(nr, a.in(g_mine), b.in(g_mine), c.in(g_mine), d.in(g_mine), e.in(g_mine), f.in(g_mine));
    town::tend();
    return r;
}

template <typename T>
void set_mine(u64 at, const T& value) { __builtin_memcpy(mine(at), &value, sizeof(value)); }

i64 open_box(u32 type, u16 port, u16* got) {
    const i64 fd = net_call(lx::SYS_socket, 2, type, 0);
    put_place(NEAR_AT, true, port, port);
    if (fd < 0 || net_call(lx::SYS_bind, fd, At{ NEAR_AT }, 16) != 0) return -1;
    set_mine(TOLD_AT, 16u);
    if (net_call(lx::SYS_getsockname, fd, At{ NEAR_AT }, At{ TOLD_AT }) != 0) return -1;
    if (got) *got = port_at(mine(NEAR_AT));
    return fd;
}

lx::Message message_of(u64 name, u64 part_at, u32 count) {
    lx::Message m{};
    m.name = name ? g_mine + name : 0;
    m.name_bytes = name ? 16 : 0;
    m.parts = g_mine + part_at;
    m.count = count;
    return m;
}

bool letters_in_parts() {
    u16 port = 0;
    const i64 to = open_box(2, 0, &port), from = open_box(2, 0, nullptr);
    text_both(DATA_AT, "one two three");
    const lx::Vector out[2] = { { g_mine + DATA_AT, 4 }, { g_mine + DATA_AT + 8, 5 } }, in[2] = { { g_mine + DATA_AT + 100, 3 }, { g_mine + DATA_AT + 200, 4 } };
    put_place(NEAR_AT, true, port, port);
    set_mine(STRUCT_AT, out);
    set_mine(STRUCT_AT + 64, in);
    set_mine(STRUCT_AT + 128, message_of(NEAR_AT, STRUCT_AT, 2));
    if (net_call(lx::SYS_sendmsg, from, At{ STRUCT_AT + 128 }, 0) != 9) return false;
    set_mine(STRUCT_AT + 256, message_of(NEAR_AT + 32, STRUCT_AT + 64, 2));
    if (net_call(lx::SYS_recvmsg, to, At{ STRUCT_AT + 256 }, 0) != 7) return false;
    lx::Message told;
    __builtin_memcpy(&told, mine(STRUCT_AT + 256), sizeof(told));
    if (told.flags != 0x20 || told.name_bytes != 16 || port_at(mine(NEAR_AT + 32)) == 0 || __builtin_memcmp(mine(DATA_AT + 100), "one", 3) || __builtin_memcmp(mine(DATA_AT + 200), " thr", 4)) return false;
    lx::ManyMessage many[3] = {};
    for (lx::ManyMessage& m : many) m.message = message_of(NEAR_AT, STRUCT_AT, 2);
    set_mine(STRUCT_AT + 512, many);
    if (net_call(lx::SYS_sendmmsg, from, At{ STRUCT_AT + 512 }, 3, 0) != 3 || reinterpret_cast<lx::ManyMessage*>(mine(STRUCT_AT + 512))[2].bytes != 9) return false;
    for (lx::ManyMessage& m : many) m.message = message_of(NEAR_AT + 32, STRUCT_AT + 64, 2);
    set_mine(STRUCT_AT + 512, many);
    if (net_call(lx::SYS_recvmmsg, to, At{ STRUCT_AT + 512 }, 3, 0x10000, 0) != 3 || reinterpret_cast<lx::ManyMessage*>(mine(STRUCT_AT + 512))[1].bytes != 7) return false;
    set_mine(STRUCT_AT + 512, many);
    return net_call(lx::SYS_recvmmsg, to, At{ STRUCT_AT + 512 }, 3, 0x40, 0) == lx::EAGAIN && net_call(lx::SYS_sendto, from, At{ DATA_AT }, 16357, 0, At{ NEAR_AT }, 16) == lx::EMSGSIZE && net_call(lx::SYS_sendto, from, At{ DATA_AT }, 16356, 0, At{ NEAR_AT }, 16) == 16356;
}

bool only_the_partner_is_heard() {
    u16 mine_at = 0, friend_at = 0;
    const i64 me = open_box(2, 0, &mine_at), partner = open_box(2, 0, &friend_at), stranger = open_box(2, 0, nullptr);
    const auto post = [&](i64 from, const char* text) {
        put_place(NEAR_AT, true, mine_at, mine_at);
        text_both(DATA_AT, text);
        return net_call(lx::SYS_sendto, from, At{ DATA_AT }, 5, 0, At{ NEAR_AT }, 16) == 5;
    };
    const auto next = [&](const char* text) { return net_call(lx::SYS_recvfrom, me, At{ DATA_AT + 64 }, 10, 0x40, 0, 0) == 5 && !__builtin_memcmp(mine(DATA_AT + 64), text, 5); };
    if (!post(stranger, "early")) return false;
    put_place(NEAR_AT, true, friend_at, friend_at);
    if (net_call(lx::SYS_connect, me, At{ NEAR_AT }, 16) != 0) return false;
    return post(stranger, "loud!") && post(partner, "hello") && post(stranger, "again") && next("early") && next("hello") && net_call(lx::SYS_recvfrom, me, At{ DATA_AT + 64 }, 10, 0x40, 0, 0) == lx::EAGAIN;
}

bool a_line_can_be_cut_short() {
    const i32 brief[2] = { 1, 0 };
    const bool both[2] = { true, false };
    for (const bool cut : both) {
        u16 port = 0;
        const i64 door = open_box(1, 0, &port), caller = net_call(lx::SYS_socket, 2, 1 | lx::O_NONBLOCK, 0);
        if (net_call(lx::SYS_listen, door, 1) != 0) return false;
        put_place(NEAR_AT, true, port, port);
        if (net_call(lx::SYS_connect, caller, At{ NEAR_AT }, 16) != lx::EINPROGRESS || net_call(lx::SYS_connect, caller, At{ NEAR_AT }, 16) != 0) return false;
        const i64 visitor = net_call(lx::SYS_accept, door, 0, 0);
        set_mine(STRUCT_AT, brief);
        if (visitor < 0 || (cut && net_call(lx::SYS_setsockopt, visitor, 1, 13, At{ STRUCT_AT }, 8) != 0) || net_call(lx::SYS_close, visitor) != 0) return false;
        if (net_call(lx::SYS_read, caller, At{ DATA_AT }, 5) != (cut ? lx::ECONNRESET : 0)) return false;
    }
    return true;
}

bool a_broken_pipe_is_told() {
    lx::Thread& t = self();
    const u64 was = t.mask, sign = lx::task::bit(lx::SIGPIPE);
    bool good = net_call(lx::SYS_socketpair, 1, 1, 0, At{ STRUCT_AT }) == 0;
    const i32* fd = reinterpret_cast<i32*>(mine(STRUCT_AT));
    const i64 a = fd[0], b = fd[1];
    t.mask |= sign;
    good = good && net_call(lx::SYS_close, b) == 0;
    good = good && net_call(lx::SYS_sendto, a, At{ DATA_AT }, 1, 0x4000) == lx::EPIPE && !(t.pending & sign);
    good = good && net_call(lx::SYS_sendto, a, At{ DATA_AT }, 1, 0) == lx::EPIPE && (t.pending & sign);
    __atomic_and_fetch(&t.pending, ~sign, __ATOMIC_SEQ_CST);
    t.mask = was;
    return good;
}

bool limits_hold() {
    const i64 fd = open_box(2, 0, nullptr);
    const i64 limit[2] = { 0, 60000 };
    set_mine(STRUCT_AT, limit);
    if (net_call(lx::SYS_setsockopt, fd, 1, 20, At{ STRUCT_AT }, 16) != 0) return false;
    u64 before = host_ns();
    if (net_call(lx::SYS_recvfrom, fd, At{ DATA_AT }, 10, 0) != lx::EAGAIN) return false;
    const u64 took = host_ns() - before;
    if (took < 55000000 || took > 5000000000) return false;
    const i64 door = open_box(1, 0, nullptr);
    if (net_call(lx::SYS_setsockopt, door, 1, 20, At{ STRUCT_AT }, 16) != 0 || net_call(lx::SYS_listen, door, 1) != 0) return false;
    before = host_ns();
    return net_call(lx::SYS_accept, door, 0, 0) == lx::EAGAIN && host_ns() - before >= 55000000;
}

bool without_comet() {
    const u64 line = cometline::g_line;
    cometline::g_line = 0;
    const i64 a = net_call(lx::SYS_socket, 2, 1, 0), b = net_call(lx::SYS_socket, 2, 2, 0);
    put_place(NEAR_AT, true, 80, 80);
    bool good = net_call(lx::SYS_connect, a, At{ NEAR_AT }, 16) == lx::ENETDOWN && net_call(lx::SYS_bind, a, At{ NEAR_AT }, 16) == lx::ENETDOWN && net_call(lx::SYS_listen, a, 5) == lx::ENETDOWN;
    good = good && net_call(lx::SYS_sendto, b, At{ DATA_AT }, 5, 0, At{ NEAR_AT }, 16) == lx::ENETDOWN && net_call(lx::SYS_connect, b, At{ NEAR_AT }, 16) == lx::ENETDOWN;
    cometline::g_line = line;
    return good && net_call(lx::SYS_socketpair, 1, 1, 0, At{ STRUCT_AT }) == 0;
}

bool no_way() {
    const i64 a = net_call(lx::SYS_socket, 2, 1 | lx::O_NONBLOCK, 0), b = net_call(lx::SYS_socket, 2, 2 | lx::O_NONBLOCK, 0);
    lx::Address far{ 2, { 0, 80 }, { 10, 9, 8, 7 }, {} };
    set_mine(NEAR_AT, far);
    town::g_unreachable = true;
    bool good = net_call(lx::SYS_connect, a, At{ NEAR_AT }, 16) == lx::EINPROGRESS && net_call(lx::SYS_connect, a, At{ NEAR_AT }, 16) == lx::EHOSTUNREACH;
    good = good && net_call(lx::SYS_connect, b, At{ NEAR_AT }, 16) == 0 && net_call(lx::SYS_write, b, At{ DATA_AT }, 5) == 5 && net_call(lx::SYS_read, b, At{ DATA_AT }, 5) == lx::EHOSTUNREACH && net_call(lx::SYS_read, b, At{ DATA_AT }, 5) == lx::EAGAIN;
    town::g_unreachable = false;
    set_mine(TOLD_AT, 16u);
    good = good && net_call(lx::SYS_getsockname, b, At{ NEAR_AT }, At{ TOLD_AT }) == 0 && *reinterpret_cast<u32*>(mine(NEAR_AT) + 4) == 0x0F02000A;
    good = good && net_call(lx::SYS_sendto, b, At{ DATA_AT }, 1473, 0) == lx::EMSGSIZE;
    lx::Address everyone{ 2, { 0, 80 }, { 255, 255, 255, 255 }, {} };
    set_mine(NEAR_AT, everyone);
    return good && net_call(lx::SYS_sendto, b, At{ DATA_AT }, 5, 0, At{ NEAR_AT }, 16) == lx::EACCES;
}

bool odd_answers() {
    lx::net::Plug p{};
    lx::net::Plug visitor{};
    u64 end[2], cord[2];
    u8 bytes[16];
    bool good = os::cord_create(4096, 0, cord) == 0;
    p.handle = cord[0];
    p.phase = lx::net::Phase::Calling;
    good = good && os::file_write(cord[1], 0, bytes, 7) == 7;
    p.settle();
    good = good && p.phase == lx::net::Phase::Failed && p.trouble == cometline::Why::NoComet;
    p.shut();
    os::handle_close(cord[1]);
    for (u32 code = 0; code < 256; code += 5) {
        p = lx::net::Plug{};
        good = good && os::cord_create(4096, 0, cord) == 0;
        p.handle = cord[0];
        p.phase = lx::net::Phase::Calling;
        town::write_hello(bytes, static_cast<cometline::Why>(code), {}, {});
        good = good && os::file_write(cord[1], 0, bytes, 16) == 16;
        p.settle();
        good = good && (code ? p.phase == lx::net::Phase::Failed && lx::net::error_of(p.trouble) < 0 && lx::net::error_of(p.trouble) != lx::EIO : p.phase == lx::net::Phase::Talking);
        p.shut();
        os::handle_close(cord[1]);
    }
    good = good && os::channel_create(end) == 0;
    p = lx::net::Plug{};
    p.handle = end[0];
    p.phase = lx::net::Phase::Listening;
    good = good && p.accept(&visitor) == 0;
    town::write_hello(bytes, cometline::Why::None, {}, {});
    good = good && os::channel_send(end[1], bytes, 16, nullptr, 0) == 0 && p.accept(&visitor) == -1;
    good = good && os::cord_create(4096, 0, cord) == 0 && os::channel_send(end[1], bytes, 9, &cord[0], 1) == 0 && p.accept(&visitor) == -1 && (os::file_write(cord[1], 0, bytes, 1) == handleabi::ERR_CLOSED);
    os::handle_close(cord[1]);
    town::write_hello(bytes, cometline::Why::Recalled, {}, {});
    good = good && os::cord_create(4096, 0, cord) == 0 && os::channel_send(end[1], bytes, 16, &cord[0], 1) == 0 && p.accept(&visitor) == -1 && !visitor.handle;
    os::handle_close(cord[1]);
    os::handle_close(end[1]);
    good = good && p.accept(&visitor) == -1 && (p.ready() & plug::WRONG);
    p.shut();
    return good;
}

bool a_file_through_a_socket() {
    text_both(NAME_AT, "a");
    const i64 file = net_call(lx::SYS_open, At{ NAME_AT }, lx::O_RDWR | lx::O_CREAT, 0644);
    for (u32 i = 0; i < 20000; ++i) *mine(DATA_AT + i) = static_cast<u8>(i * 7);
    if (net_call(lx::SYS_write, file, At{ DATA_AT }, 20000) != 20000 || net_call(lx::SYS_lseek, file, 0, 0) != 0) return false;
    if (net_call(lx::SYS_socketpair, 1, 1, 0, At{ STRUCT_AT }) != 0) return false;
    const i32* fd = reinterpret_cast<i32*>(mine(STRUCT_AT));
    const i64 a = fd[0], b = fd[1];
    if (net_call(lx::SYS_sendfile, a, file, 0, 50000) != 20000 || net_call(lx::SYS_read, b, At{ DATA_AT + 40000 }, 30000) != 20000) return false;
    return __builtin_memcmp(mine(DATA_AT), mine(DATA_AT + 40000), 20000) == 0 && net_call(lx::SYS_unlink, At{ NAME_AT }) == 0;
}

bool wrong_uses() {
    const i64 a = net_call(lx::SYS_socket, 2, 1, 0), b = net_call(lx::SYS_socket, 2, 2, 0);
    set_mine(NEAR_AT, lx::Address{ 10, { 0, 80 }, { 1, 2, 3, 4 }, {} });
    bool good = net_call(lx::SYS_connect, a, At{ NEAR_AT }, 16) == lx::EAFNOSUPPORT && net_call(lx::SYS_connect, a, At{ NEAR_AT }, 1) == lx::EINVAL && net_call(lx::SYS_connect, a, 8, 16) == lx::EFAULT;
    put_place(NEAR_AT, true, 80, 80);
    good = good && net_call(lx::SYS_connect, a, At{ NEAR_AT }, 15) == lx::EINVAL && net_call(lx::SYS_listen, b, 1) == lx::EOPNOTSUPP && net_call(lx::SYS_accept, b, 0, 0) == lx::EOPNOTSUPP;
    good = good && net_call(lx::SYS_socket, 10, 1, 0) == lx::EAFNOSUPPORT && net_call(lx::SYS_socket, 1, 1, 0) == lx::EAFNOSUPPORT && net_call(lx::SYS_socket, 2, 3, 0) == lx::EPERM && net_call(lx::SYS_socket, 2, 1, 17) == lx::EPROTONOSUPPORT;
    good = good && net_call(lx::SYS_socketpair, 2, 1, 0, At{ STRUCT_AT }) == lx::EOPNOTSUPP && net_call(lx::SYS_socketpair, 1, 1, 0, 0) == lx::EFAULT && net_call(lx::SYS_socketpair, 1, 1, 0, 64) == lx::EFAULT;
    good = good && net_call(lx::SYS_setsockopt, a, 1, 15, At{ STRUCT_AT }, 4) == lx::ENOPROTOOPT && net_call(lx::SYS_setsockopt, a, 41, 26, At{ STRUCT_AT }, 4) == lx::ENOPROTOOPT && net_call(lx::SYS_setsockopt, b, 6, 1, At{ STRUCT_AT }, 4) == lx::ENOPROTOOPT;
    return good && net_call(lx::SYS_sendto, 0, At{ DATA_AT }, 1, 0) == lx::ENOTSOCK && net_call(lx::SYS_sendto, 99, At{ DATA_AT }, 1, 0) == lx::EBADF;
}

void net_checks() {
    const struct { bool (*check)(); const char* what; } list[] = {
        { letters_in_parts, "letters travel in parts and in batches, and a cut one says so" },
        { only_the_partner_is_heard, "a connected socket hears its partner and what came before, and no stranger" },
        { a_line_can_be_cut_short, "a line closed without patience ends in a reset, any other politely" },
        { a_broken_pipe_is_told, "a broken pipe raises its signal, unless the call asks for none" },
        { limits_hold, "a time limit ends a read and an accept" },
        { without_comet, "without a way out sockets can be made, and every use says the network is down" },
        { no_way, "what cannot be reached is reported, and a letter that is too long is refused at once" },
        { odd_answers, "answers that make no sense end as errors and leave nothing open" },
        { a_file_through_a_socket, "a file goes through a socket" },
        { wrong_uses, "wrong addresses, kinds and settings are refused by name" },
    };
    const u32 handles = g_domain->live;
    for (const auto& one : list) {
        g_steps = 0;
        const bool good = one.check();
        expect(good && nothing_left("a socket left open", 0), one.what);
    }
    expect(g_domain->live == handles && !lens::channel::live_channels(), "  and leave no handle or channel behind");
}
