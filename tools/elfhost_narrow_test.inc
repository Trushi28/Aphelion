namespace {

constexpr u64 LOW_MINE = 0x21000000, LOW_THEIRS = 0x20000000, LOW_BYTES = 64 * 1024;
constexpr u8 PATTERN = 0xA5;

i64 old_call(u32 nr, u32 a, u32 b, u32 c, u32 d, u32 e, u32 f) {
    register u64 last asm("r13") = f;
    i32 result;
    asm volatile("movq %%rbp, %%r12\n\tmovl %k[last], %%ebp\n\tint $0x80\n\tmovq %%r12, %%rbp"
                 : "=a"(result), [last] "+r"(last) : "0"(nr), "b"(a), "c"(b), "d"(c), "S"(d), "D"(e) : "r8", "r9", "r10", "r11", "r12", "memory", "cc");
    return result;
}

u8* low_mine(u64 at) { return reinterpret_cast<u8*>(LOW_MINE + at); }
u8* low_theirs(u64 at) { return reinterpret_cast<u8*>(LOW_THEIRS + at); }

Pair low_both(u32 nr, Arg a = 0, Arg b = 0, Arg c = 0, Arg d = 0, Arg e = 0, Arg f = 0) {
    auto word = [](const Arg& x, u64 base) { return static_cast<u32>(x.in(base)); };
    Pair p;
    p.host = lx::calls::narrow_answer(self(), nr, lx::calls::Args{ word(a, LOW_MINE), word(b, LOW_MINE), word(c, LOW_MINE), word(d, LOW_MINE), word(e, LOW_MINE), word(f, LOW_MINE) });
    p.real = old_call(nr, word(a, LOW_THEIRS), word(b, LOW_THEIRS), word(c, LOW_THEIRS), word(d, LOW_THEIRS), word(e, LOW_THEIRS), word(f, LOW_THEIRS));
    return p;
}

void low_clear() {
    __builtin_memset(low_mine(0), PATTERN, LOW_BYTES);
    __builtin_memset(low_theirs(0), PATTERN, LOW_BYTES);
}

void low_put(u64 at, const void* from, u64 bytes) {
    __builtin_memcpy(low_mine(at), from, bytes);
    __builtin_memcpy(low_theirs(at), from, bytes);
}

template <typename... Words>
void low_words(u64 at, Words... words) {
    const Arg list[] = { Arg(words)... };
    for (u64 i = 0; i < sizeof...(words); ++i) {
        *reinterpret_cast<u32*>(low_mine(at + 4 * i)) = static_cast<u32>(list[i].in(LOW_MINE));
        *reinterpret_cast<u32*>(low_theirs(at + 4 * i)) = static_cast<u32>(list[i].in(LOW_THEIRS));
    }
}

u64 extent(const u8* arena) {
    u64 end = LOW_BYTES;
    while (end && arena[end - 1] == PATTERN) --end;
    return end;
}

struct Low {
    const char* what;
    bool good = true;

    Low(const char* name) : what(name) { low_clear(); }
    ~Low() { expect(good, what); }

    void fail(const char* why, u32 nr, const Pair& p) {
        if (good) printf("FAIL: %s, call %u: here %ld, Linux %ld\n", why, nr, p.host, p.real);
        good = false;
    }

    template <typename... Args>
    i64 same(u32 nr, Args... args) {
        const Pair p = low_both(nr, args...);
        if (!p.same()) fail("result", nr, p);
        for (u64 at = 0, told = 0; at < LOW_BYTES && told < 8; ++at) {
            if (*low_mine(at) == *low_theirs(at)) continue;
            const u32 a = *reinterpret_cast<u32*>(low_mine(at & ~3ull)), b = *reinterpret_cast<u32*>(low_theirs(at & ~3ull));
            if (a - LOW_MINE == b - LOW_THEIRS) continue;
            fail("memory", nr, p);
            printf("    byte %lu: %u here, %u on Linux\n", at, *low_mine(at), *low_theirs(at));
            ++told;
        }
        return p.real;
    }

    template <typename... Args>
    i64 alike(u32 nr, Args... args) {
        const Pair p = low_both(nr, args...);
        if (!p.same()) fail("result", nr, p);
        if (extent(low_mine(0)) != extent(low_theirs(0))) {
            fail("bytes written", nr, p);
            printf("    %lu here, %lu on Linux\n", extent(low_mine(0)), extent(low_theirs(0)));
        }
        return p.real;
    }
};

constexpr u32 LOW_NAME = 0x100, LOW_AT = 0x1000, LOW_LIST = 0x2000, LOW_DATA = 0x4000;

void low_files() {
    Low t("i386 files: offsets, vectors, locks and sizes give what Linux gives");
    low_put(LOW_NAME, "low", 4);
    const i64 fd = t.same(5, At{ LOW_NAME }, 0x42, 0644);
    low_put(LOW_DATA, "0123456789abcdef", 16);
    t.same(4, fd, At{ LOW_DATA }, 16);
    t.same(19, fd, -3, 2);
    t.same(19, fd, -30, 2);
    t.same(3, fd, At{ LOW_DATA + 32 }, 64);
    t.same(140, fd, 0, 5, At{ LOW_AT }, 0);
    t.same(140, fd, 1, 5, At{ LOW_AT }, 0);
    t.same(140, fd, -1, -2, At{ LOW_AT }, 1);
    t.same(19, fd, 0, 0);
    t.same(180, fd, At{ LOW_DATA + 64 }, 4, 3, 0);
    t.same(180, fd, At{ LOW_DATA + 64 }, 4, 3, 1);
    t.same(180, fd, At{ LOW_DATA + 64 }, 4, 3, -1);
    t.same(181, fd, At{ LOW_DATA }, 5, 14, 0);
    low_words(LOW_LIST, At{ LOW_DATA + 100 }, 3, At{ LOW_DATA + 200 }, 7, At{ LOW_DATA + 300 }, 0);
    t.same(145, fd, At{ LOW_LIST }, 3);
    t.same(146, fd, At{ LOW_LIST }, 2);
    t.same(333, fd, At{ LOW_LIST }, 2, 1, 0);
    t.same(334, fd, At{ LOW_LIST }, 2, 9, 0);
    t.same(333, fd, At{ LOW_LIST }, 2, 1, -1);
    low_words(LOW_LIST + 64, At{ LOW_DATA }, 3, At{ LOW_DATA }, -1);
    t.same(145, fd, At{ LOW_LIST + 64 }, 2);
    t.same(145, fd, 0x1000, 1);
    t.same(194, fd, 0x1234, 0);
    t.same(93, fd, 100);
    t.same(93, fd, -1);
    t.same(92, At{ LOW_NAME }, 77);
    t.same(193, At{ LOW_NAME }, 88, 0);
    t.same(193, At{ LOW_NAME }, 88, -1);
    t.same(19, fd, 0, 2);
    const i16 whole[8] = { 1, 0, 0, 0, 0, 0, 0, 0 };
    low_put(LOW_AT + 64, whole, sizeof(whole));
    t.same(55, fd, 6, At{ LOW_AT + 64 });
    t.same(221, fd, 5, At{ LOW_AT + 64 });
    const u32 large[6] = { 1, 0xFFFFFFFB, 0, 9, 0, 0 };
    low_put(LOW_AT + 128, large, sizeof(large));
    t.same(221, fd, 13, At{ LOW_AT + 128 });
    t.same(221, fd, 12, At{ LOW_AT + 128 });
    for (i32 whence : { 0, 1, 2 }) {
        for (i32 start : { -200, -5, 0, 7, 0x7FFFFFFF }) {
            for (i32 length : { -300, -8, -7, 0, 1, 0x7FFFFFFF }) {
                low_words(LOW_AT + 192, 1 | whence << 16, start, length, 0);
                t.same(55, fd, 6, At{ LOW_AT + 192 });
                low_words(LOW_AT + 192, 1 | whence << 16, start, start < 0 ? 0x7FFFFFFF : start, length, length < 0 ? -1 : 0x7FFFFFFF, 0);
                t.same(221, fd, 13, At{ LOW_AT + 192 });
            }
        }
    }
    low_words(LOW_AT + 192, 2, 0, 0, 0);
    t.same(55, fd, 5, At{ LOW_AT + 192 });
    t.same(55, fd, 3, 0);
    t.same(55, fd, 5, 0x1000);
    t.same(41, fd);
    t.same(6, fd + 1);
    const i64 other = t.same(5, At{ LOW_NAME }, 0);
    low_words(LOW_AT + 256, 4);
    t.same(10, At{ LOW_NAME });
    const i64 target = t.same(5, At{ LOW_NAME }, 0x42, 0644);
    t.same(187, target, other, At{ LOW_AT + 256 }, 40);
    t.same(239, target, other, At{ LOW_AT + 256 }, 10);
    t.same(187, target, other, 0, 6);
    t.same(19, target, 0, 1);
    t.same(6, target);
    t.same(6, other);
    t.same(6, fd);
    t.same(6, fd);
    t.same(10, At{ LOW_NAME });
}

void low_stat() {
    low_clear();
    low_put(LOW_NAME, "low", 4);
    const i64 fd = low_both(5, At{ LOW_NAME }, 0x42, 0644).real;
    low_both(4, fd, At{ LOW_DATA }, 1234);
    bool good = true;
    u32 written[2] = {};
    for (u32 nr : { 197u, 195u, 196u, 108u, 106u, 107u, 300u }) {
        const bool by_fd = nr == 197 || nr == 108, old = nr < 109;
        __builtin_memset(low_mine(LOW_AT), PATTERN, 256);
        __builtin_memset(low_theirs(LOW_AT), PATTERN, 256);
        const Pair p = nr == 300 ? low_both(300, -100, At{ LOW_NAME }, At{ LOW_AT }, 0) : by_fd ? low_both(nr, fd, At{ LOW_AT }) : low_both(nr, At{ LOW_NAME }, At{ LOW_AT });
        auto field = [&](u32 at, u32 bytes) { return memcmp(low_mine(LOW_AT + at), low_theirs(LOW_AT + at), bytes) == 0; };
        const u32 bytes = old ? sizeof(lx::calls::OldStat) : sizeof(lx::shape::Of<lx::Stat>::Small);
        bool fine = p.same() && p.host == 0 && field(bytes, 256 - bytes);
        auto kind = [&](const u8* arena) { return *reinterpret_cast<const u16*>(arena + LOW_AT + (old ? 8 : 16)) & 0xF000; };
        fine = fine && kind(low_mine(0)) == lx::S_IFREG && kind(low_theirs(0)) == lx::S_IFREG;
        if (old) fine = fine && field(10, 2) && field(20, 4) && *reinterpret_cast<u32*>(low_mine(LOW_AT + 40)) == written[0] && *reinterpret_cast<u32*>(low_theirs(LOW_AT + 40)) == written[1];
        else fine = fine && field(20, 4) && field(44, 8) && *reinterpret_cast<u32*>(low_mine(LOW_AT + 12)) == *reinterpret_cast<u32*>(low_mine(LOW_AT + 88)) && *reinterpret_cast<u32*>(low_theirs(LOW_AT + 12)) == *reinterpret_cast<u32*>(low_theirs(LOW_AT + 88));
        if (nr == 197) written[0] = *reinterpret_cast<u32*>(low_mine(LOW_AT + 72)), written[1] = *reinterpret_cast<u32*>(low_theirs(LOW_AT + 72));
        if (!fine) printf("FAIL: call %u: here %ld, Linux %ld\n", nr, p.host, p.real);
        good = good && fine;
    }
    low_both(6, fd);
    low_both(10, At{ LOW_NAME });
    expect(good, "i386 files: stat64 and the old stat have their fields where Linux puts them");
}

void low_waits() {
    Low t("i386 waits: select, pselect6, poll and their old forms agree, to the last byte of each set");
    t.same(42, At{ LOW_AT });
    const u32 in = *reinterpret_cast<u32*>(low_theirs(LOW_AT)), out = in + 1;
    t.same(4, out, At{ LOW_DATA }, 1);
    for (u32 count : { out + 1, 33u, 64u, 65u }) {
        const u32 after = count > 32 ? 0 : 0x5A5A5A5A;
        low_words(LOW_LIST, 1u << in | 1u << out, after, 0, 0, 1u << in | 1u << out, after, 0, 0);
        low_words(LOW_LIST + 64, 0, 0);
        t.same(142, count, At{ LOW_LIST }, At{ LOW_LIST + 16 }, 0, At{ LOW_LIST + 64 });
        low_words(LOW_LIST, 1u << in | 1u << out, 0, 0, 0, 1u << in | 1u << out, 0, 0, 0);
        low_words(LOW_LIST + 128, count, At{ LOW_LIST }, At{ LOW_LIST + 16 }, 0, At{ LOW_LIST + 64 });
        t.same(82, At{ LOW_LIST + 128 });
        low_words(LOW_LIST, 1u << in, 0, 0, 0);
        low_words(LOW_LIST + 72, At{ LOW_LIST + 80 }, 8, 0, 0);
        t.same(308, count, At{ LOW_LIST }, 0, 0, At{ LOW_LIST + 64 }, At{ LOW_LIST + 72 });
        low_words(LOW_LIST, 1u << in, 0, 0, 0);
        low_words(LOW_LIST + 96, 0, 0, 0, 0xFFFFFFFFu);
        t.same(413, count, At{ LOW_LIST }, 0, 0, At{ LOW_LIST + 96 }, At{ LOW_LIST + 72 });
    }
    low_words(LOW_LIST, in, 1, out, 4);
    t.same(168, At{ LOW_LIST }, 2, 0);
    t.same(309, At{ LOW_LIST }, 2, At{ LOW_LIST + 64 }, 0, 8);
    t.same(414, At{ LOW_LIST }, 2, At{ LOW_LIST + 96 }, 0, 8);
    low_words(LOW_LIST + 64, 0, 1000000000);
    t.same(309, At{ LOW_LIST }, 2, At{ LOW_LIST + 64 }, 0, 8);
    t.same(162, At{ LOW_LIST + 64 }, 0);
    low_words(LOW_LIST + 64, 0, 1000000);
    t.same(162, At{ LOW_LIST + 64 }, 0);
    t.same(267, 1, 0, At{ LOW_LIST + 64 }, 0);
    low_words(LOW_LIST + 256, 5);
    t.same(240, At{ LOW_LIST + 256 }, 128, 5, At{ LOW_LIST + 64 });
    t.same(240, At{ LOW_LIST + 256 }, 128, 6, At{ LOW_LIST + 64 });
    low_words(LOW_LIST + 96, 0, 0, 1000000, 0);
    t.same(422, At{ LOW_LIST + 256 }, 128, 5, At{ LOW_LIST + 96 });
    low_words(LOW_LIST + 32, 1u << in, 0, 0, 0);
    low_words(LOW_LIST + 112, 0, 0, 1000000000, 0);
    t.same(413, 33, At{ LOW_LIST + 32 }, 0, 0, At{ LOW_LIST + 112 }, 0);
    t.same(414, At{ LOW_LIST }, 2, At{ LOW_LIST + 112 }, 0, 8);
    t.same(422, At{ LOW_LIST + 256 }, 128, 5, At{ LOW_LIST + 112 });
    t.same(407, 1, 0, At{ LOW_LIST + 112 }, 0);
    t.same(407, 1, 0, At{ LOW_LIST + 96 }, 0);
    t.same(6, in);
    t.same(6, out);
}

void low_signals() {
    Low t("i386 signals: handlers, masks and the other stack are kept and shown as on Linux");
    low_words(LOW_AT, 0x12345678, 0x54000004, 0x9ABCDEF0, 0x00000200, 0x00000001, 7);
    t.same(174, 12, At{ LOW_AT }, 0, 8);
    t.same(174, 12, 0, At{ LOW_AT + 64 }, 8);
    low_words(LOW_AT, 0, 0, 0, 0, 0);
    t.same(174, 12, At{ LOW_AT }, At{ LOW_AT + 96 }, 8);
    t.same(174, 12, At{ LOW_AT }, 0, 4);
    t.same(174, 12, 0x1000, 0, 8);
    low_words(LOW_AT, 0x800, 1);
    t.same(175, 0, At{ LOW_AT }, At{ LOW_AT + 128 }, 8);
    t.same(175, 2, At{ LOW_AT + 128 }, At{ LOW_AT + 136 }, 8);
    t.same(176, At{ LOW_AT + 144 }, 8);
    low_words(LOW_AT, 0, 2, 0);
    low_both(186, At{ LOW_AT }, 0);
    low_words(LOW_AT, At{ LOW_DATA }, 0, 16384);
    t.same(186, At{ LOW_AT }, At{ LOW_AT + 160 });
    low_words(LOW_AT, 0, 2, 0);
    t.same(186, At{ LOW_AT }, At{ LOW_AT + 176 });
    low_words(LOW_AT, At{ LOW_DATA }, 0, 100);
    t.same(186, At{ LOW_AT }, 0);
}

void low_times() {
    Low t("i386 times and limits: each structure fills as many bytes as on Linux");
    auto fresh = [] { low_clear(); };
    for (u32 nr : { 78u, 116u }) t.alike(nr, At{ LOW_AT }), fresh();
    for (u32 nr : { 265u, 266u, 403u, 406u }) t.alike(nr, 1, At{ LOW_AT }), fresh();
    t.alike(77, 0, At{ LOW_AT });
    fresh();
    const Pair ticks = low_both(43, At{ LOW_AT });
    if (extent(low_mine(0)) != LOW_AT + 16 || extent(low_theirs(0)) != LOW_AT + 16) t.fail("bytes written", 43, ticks);
    fresh();
    t.alike(122, At{ LOW_AT });
    fresh();
    const i64 cores = lx::calls::narrow_answer(self(), 242, lx::calls::Args{ 0, 4, LOW_MINE + LOW_AT, 0, 0, 0 });
    if (cores != 4 || extent(low_mine(0)) > LOW_AT + 4 || lx::calls::narrow_answer(self(), 242, lx::calls::Args{ 0, 3, LOW_MINE + LOW_AT, 0, 0, 0 }) != lx::EINVAL) t.fail("processors", 242, Pair{ cores, 4 });
    fresh();
    const Pair ids = low_both(165, At{ LOW_AT }, At{ LOW_AT + 8 }, At{ LOW_AT + 16 });
    if (!ids.same() || extent(low_mine(0)) != LOW_AT + 18 || extent(low_theirs(0)) != LOW_AT + 18 || *reinterpret_cast<u16*>(low_mine(LOW_AT + 8)) != lx::USER_ID) t.fail("short user numbers", 165, ids);
    fresh();
    constexpr u32 FILE_SIZE = 1;
    for (u32 nr : { 76u, 191u }) t.same(nr, FILE_SIZE, At{ LOW_AT }), fresh();
    const Pair wide = low_both(340, 0, 7, 0, At{ LOW_AT });
    if (!wide.same() || extent(low_mine(0)) != extent(low_theirs(0))) t.fail("bytes written", 340, wide);
    fresh();
    low_words(LOW_AT, 0, 0, 5000, 250000);
    t.same(104, 0, At{ LOW_AT }, 0);
    t.alike(105, 0, At{ LOW_AT + 32 });
    for (const u8* seen : { low_mine(LOW_AT + 32), low_theirs(LOW_AT + 32) }) {
        const u32* w = reinterpret_cast<const u32*>(seen);
        if (w[0] || w[1] || w[2] < 4999 || w[2] > 5000) t.fail("time left", 105, Pair{ w[2], 5000 });
    }
    low_words(LOW_AT, 0, 0, 0, 0);
    low_both(104, 0, At{ LOW_AT }, 0);
    fresh();
    u32 event[16] = { 7, 0, 1 };
    low_put(LOW_AT, event, sizeof(event));
    if (const Pair p = low_both(259, 1, At{ LOW_AT }, At{ LOW_AT + 128 }); p.host || p.real) t.fail("result", 259, p);
    const u32 own = *reinterpret_cast<u32*>(low_mine(LOW_AT + 128)), real = *reinterpret_cast<u32*>(low_theirs(LOW_AT + 128));
    auto with_timer = [&](u32 nr, u32 a, u32 b, u32 c) {
        auto place = [](u32 at, u64 base) { return at ? static_cast<u32>(base + at) : 0; };
        const Pair p{ lx::calls::narrow_answer(self(), nr, lx::calls::Args{ own, a, place(b, LOW_MINE), place(c, LOW_MINE), 0, 0 }), old_call(nr, real, a, place(b, LOW_THEIRS), place(c, LOW_THEIRS), 0, 0) };
        if (p.host || p.real || extent(low_mine(0)) != extent(low_theirs(0))) t.fail("timer", nr, p);
    };
    auto read_timer = [&](u32 nr) {
        const Pair p{ lx::calls::narrow_answer(self(), nr, lx::calls::Args{ own, LOW_MINE + LOW_AT + 256, 0, 0, 0, 0 }), old_call(nr, real, LOW_THEIRS + LOW_AT + 256, 0, 0, 0, 0) };
        const u32 at = nr == 261 ? 2 : 4;
        const u32 left[2] = { reinterpret_cast<u32*>(low_mine(LOW_AT + 256))[at], reinterpret_cast<u32*>(low_theirs(LOW_AT + 256))[at] };
        if (p.host || p.real || extent(low_mine(0)) != extent(low_theirs(0)) || left[0] - 6999 > 1 || left[1] - 6999 > 1) t.fail("timer left", nr, Pair{ left[0], left[1] });
    };
    low_words(LOW_AT + 192, 0, 0, 7000, 0);
    with_timer(260, 0, LOW_AT + 192, 0);
    read_timer(261);
    low_words(LOW_AT + 192, 0, 0, 0, 0xFFFFFFFFu, 7000, 0, 0, 0xFFFFFFFFu);
    with_timer(409, 0, LOW_AT + 192, 0);
    read_timer(408);
    lx::calls::narrow_answer(self(), 263, lx::calls::Args{ own, 0, 0, 0, 0, 0 });
    old_call(263, real, 0, 0, 0, 0, 0);
}

void low_sockets() {
    Low t("i386 sockets: socketcall, messages and time limits agree with Linux");
    low_words(LOW_LIST, 1, 1, 0, At{ LOW_AT });
    t.same(102, 8, At{ LOW_LIST });
    const u32 a = *reinterpret_cast<u32*>(low_theirs(LOW_AT)), b = a + 1;
    low_put(LOW_DATA, "first and second", 16);
    low_words(LOW_LIST + 32, At{ LOW_DATA }, 5, At{ LOW_DATA + 6 }, 10);
    low_words(LOW_LIST + 64, 0, 0, At{ LOW_LIST + 32 }, 2, 0, 0, 0);
    t.same(370, a, At{ LOW_LIST + 64 }, 0);
    low_words(LOW_LIST + 32, At{ LOW_DATA + 64 }, 8, At{ LOW_DATA + 96 }, 30);
    t.same(372, b, At{ LOW_LIST + 64 }, 0);
    low_words(LOW_LIST, a, At{ LOW_DATA }, 7, 0);
    t.same(102, 9, At{ LOW_LIST });
    low_words(LOW_LIST, b, At{ LOW_DATA + 128 }, 70, 0);
    t.same(102, 10, At{ LOW_LIST });
    low_words(LOW_LIST + 128, 3, 250000, 0, 0, 0, 0, 0, 0);
    t.same(366, a, 1, 20, At{ LOW_LIST + 128 }, 8);
    for (u32 name : { 20u, 66u, 21u, 67u }) {
        low_words(LOW_LIST + 192, 16);
        t.same(365, a, 1, name, At{ LOW_LIST + 200 }, At{ LOW_LIST + 192 });
    }
    low_words(LOW_LIST + 128, 9, 0, 500000, 0);
    t.same(366, a, 1, 67, At{ LOW_LIST + 128 }, 16);
    low_words(LOW_LIST + 192, 8);
    t.same(365, a, 1, 21, At{ LOW_LIST + 200 }, At{ LOW_LIST + 192 });
    low_words(LOW_LIST + 128, 0, 2000);
    t.same(366, b, 1, 20, At{ LOW_LIST + 128 }, 8);
    low_words(LOW_LIST, b, At{ LOW_DATA + 128 }, 70, 0);
    t.same(102, 10, At{ LOW_LIST });
    t.same(102, 99, At{ LOW_LIST });
    t.same(102, 9, 0x1000);
    t.same(6, a);
    t.same(6, b);
}

void low_blocks() {
    {
        Low t("i386 threads: the block a thread keeps its own data in is set and shown as on Linux");
        low_words(LOW_AT, -1, 0x12345000, 0xFFFFF, 0x51);
        t.same(243, At{ LOW_AT });
        low_words(LOW_AT + 64, 12, 0, 0, 0);
        t.same(244, At{ LOW_AT + 64 });
        low_words(LOW_AT, 12, 0, 0, 0x28);
        t.same(243, At{ LOW_AT });
        low_words(LOW_AT + 64, 12, 0, 0, 0);
        t.same(244, At{ LOW_AT + 64 });
        t.same(243, 0x1000);
        t.same(311, At{ LOW_AT + 128 }, 12);
        t.same(311, At{ LOW_AT + 128 }, 24);
        t.same(312, 0, At{ LOW_AT + 192 }, At{ LOW_AT + 196 });
        t.same(311, 0, 12);
    }
    self().gs = 0;
    static const struct {
        u8 code[8];
        u8 bytes, popped;
    } loads[] = { { { 0x8E, 0xE8 }, 2, 0 }, { { 0x66, 0x8E, 0xE9 }, 3, 0 }, { { 0x8E, 0x28 }, 2, 0 }, { { 0x8E, 0x6C, 0x24, 0x04 }, 4, 0 }, { { 0x8E, 0x2D, 1, 2, 3, 4 }, 6, 0 }, { { 0x8E, 0x2C, 0x85, 1, 2, 3, 4 }, 7, 0 },
                  { { 0x8E, 0x2C, 0x18 }, 3, 0 }, { { 0x8E, 0xAC, 0x85, 0, 1, 0, 0 }, 7, 0 }, { { 0x8E, 0x6D, 0x08 }, 3, 0 }, { { 0x8E, 0xAB, 0, 1, 0, 0 }, 6, 0 }, { { 0x0F, 0xA9 }, 2, 4 }, { { 0x66, 0x0F, 0xA9 }, 3, 2 },
                  { { 0x8E, 0xE0 }, 0, 0 }, { { 0x0F, 0xA1 }, 0, 0 }, { { 0x8B, 0x28 }, 0, 0 } };
    lx::Thread& t = self();
    bool good = true;
    t.gs = 0x12345000;
    for (const auto& one : loads) {
        for (u64 at : { static_cast<u64>(LOW_DATA), LOW_BYTES - (one.bytes ? one.bytes : 2) }) {
            t.record = trapabi::Record{};
            t.record.vector = 13;
            t.record.error = 0x60;
            t.record.rip = LOW_MINE + at;
            t.record.rsp = LOW_MINE + LOW_DATA;
            __builtin_memcpy(low_mine(at), one.code, lx::least(sizeof(one.code), LOW_BYTES - at));
            const bool done = lx::calls::local_load(t);
            good = good && done == (one.bytes != 0) && t.record.rip == LOW_MINE + at + one.bytes && t.record.rsp == LOW_MINE + LOW_DATA + one.popped;
        }
    }
    t.record.error = 0x68;
    t.record.rip = LOW_MINE + LOW_DATA;
    __builtin_memcpy(low_mine(LOW_DATA), loads[0].code, 8);
    good = good && !lx::calls::local_load(t);
    t.record.error = 0x60;
    t.gs = 0;
    good = good && !lx::calls::local_load(t);
    expect(good, "i386 threads: every way to load the segment of that block is stepped over exactly, and nothing else is");
}

void low_frames() {
    lx::Thread& t = self();
    alignas(16) static u8 floating[512];
    alignas(16) static u8 before[512];
    asm volatile("fninit\n\tfld1\n\tfldpi\n\tfldz\n\tfxsave64 (%0)\n\tfninit" : : "r"(floating) : "memory");
    for (u32 i = 0; i < 128; ++i) floating[160 + i] = static_cast<u8>(i * 7);
    __builtin_memcpy(before, floating, 512);
    t.floating = floating;
    t.restore_mask = false;
    lx::Process& p = lx::task::g_process;
    u32 exact = 0;
    seed(6);
    for (u32 run = 0; run < 300; ++run) {
        const bool told = run & 1;
        p.action[lx::SIGUSR1] = lx::Action{ 0x5000, told ? lx::SA_SIGINFO | lx::SA_RESTORER : static_cast<u64>(lx::SA_RESTORER), 0x6000, 0 };
        t.record = trapabi::Record{};
        for (u64* r : { &t.record.rax, &t.record.rbx, &t.record.rcx, &t.record.rdx, &t.record.rsi, &t.record.rdi, &t.record.rbp }) *r = static_cast<u32>(rnd());
        t.record.kind = trapabi::KIND_FAULT;
        t.record.code = userabi::SELECTOR_USER_CODE32;
        t.record.rip = 0x400000 + below(1 << 20);
        t.record.rflags = trapabi::FLAGS_FORCED | (rnd() & lx::sig::RFLAGS_KEPT);
        t.record.rsp = LOW_MINE + 40000 + below(20000);
        t.mask = lx::task::bit(lx::SIGUSR2) | 1ull << 40;
        const trapabi::Record want = t.record;
        const u64 mask = t.mask;
        host_call(lx::SYS_tkill, t.tid, lx::SIGUSR1);
        lx::sig::deliver(t, false, 0);
        const u32* frame = reinterpret_cast<u32*>(t.record.rsp);
        const u32* machine = told ? frame + (16 + 128 + 20) / 4 : frame + 2;
        bool entered = t.record.rip == 0x5000 && t.record.rax == lx::SIGUSR1 && (t.record.rsp & 15) == 12 && t.record.rsp + lx::sig::narrow_frame_bytes() <= want.rsp + 256 && frame[0] == 0x6000 && frame[1] == lx::SIGUSR1 && t.record.code == userabi::SELECTOR_USER_CODE32;
        entered = entered && machine[4] == want.rdi && machine[5] == want.rsi && machine[6] == want.rbp && machine[7] == want.rsp && machine[8] == want.rbx && machine[9] == want.rdx && machine[10] == want.rcx && machine[11] == want.rax && machine[14] == want.rip && machine[16] == (want.rflags & 0xFFFFFFFF);
        if (told) entered = entered && frame[2] == t.record.rsp + 16 && t.record.rdx == frame[2] && frame[3] == t.record.rsp + 144 && t.record.rcx == frame[3] && frame[4] == lx::SIGUSR1;
        const u8* old = reinterpret_cast<u8*>(static_cast<u64>(machine[19]));
        const u32 tags = *reinterpret_cast<const u32*>(old + 8) & 0xFFFF;
        entered = entered && (reinterpret_cast<u64>(old) + 112) % 64 == 0 && tags == 0x07FF && memcmp(old + 28, before + 32, 10) == 0 && memcmp(old + 38, before + 48, 10) == 0 && memcmp(old + 112 + 160, before + 160, 128) == 0;
        __builtin_memset(floating + 32, 0, 256);
        const u8 changed = static_cast<u8>(before[33] ^ run);
        const_cast<u8*>(old)[29] = changed;
        t.record.rsp += told ? 4 : 8;
        t.record.rax = told ? 173 : 119;
        t.record.kind = trapabi::KIND_FAULT;
        t.record.vector = 13;
        t.record.error = lx::calls::INTERRUPT_CALL;
        t.record.rip = LOW_MINE + 0x800;
        low_mine(0x800)[0] = 0xCD;
        low_mine(0x800)[1] = 0x80;
        lx::calls::narrow_trap(t);
        bool back = t.mask == mask && memcmp(floating + 160, before + 160, 128) == 0 && floating[4] == before[4];
        back = back && floating[33] == changed;
        floating[33] = before[33];
        for (u32 i = 0; i < 3; ++i) back = back && memcmp(floating + 32 + 16 * i, before + 32 + 16 * i, 10) == 0;
        const trapabi::Record& r = t.record;
        back = back && r.rax == want.rax && r.rbx == want.rbx && r.rcx == want.rcx && r.rdx == want.rdx && r.rsi == want.rsi && r.rdi == want.rdi && r.rbp == want.rbp && r.rsp == want.rsp && r.rip == want.rip && r.rflags == want.rflags && r.code == want.code;
        if ((!entered || !back) && exact == run) {
            printf("FAIL: frame %u: entered %d, back %d, tags %x, mask %lx, floating tag %x of %x\n", run, entered, back, tags, t.mask, floating[4], before[4]);
            for (u32 i = 0; i < sizeof(want) / 8; ++i) printf("    word %u: %lx, was %lx\n", i, reinterpret_cast<const u64*>(&r)[i], reinterpret_cast<const u64*>(&want)[i]);
        }
        exact += entered && back;
    }
    expect(exact == 300, "i386 signals: both kinds of frame are laid out as handlers expect, and coming back restores every register");
    u32 safe = 0, taken = 0;
    for (u32 run = 0; run < 20000; ++run) {
        const bool told = run & 1;
        p.action[lx::SIGUSR1].flags = told ? lx::SA_SIGINFO | lx::SA_RESTORER : static_cast<u64>(lx::SA_RESTORER);
        t.record = trapabi::Record{};
        t.record.kind = trapabi::KIND_FAULT;
        t.record.code = userabi::SELECTOR_USER_CODE32;
        t.record.rip = 0x400000;
        t.record.rsp = LOW_MINE + 60000;
        t.record.rflags = trapabi::FLAGS_FORCED;
        t.mask = 0;
        host_call(lx::SYS_tkill, t.tid, lx::SIGUSR1);
        lx::sig::deliver(t, false, 0);
        u8* frame = reinterpret_cast<u8*>(t.record.rsp);
        const u64 room = LOW_MINE + 60000 - t.record.rsp;
        for (u64 n = 1 + below(6); n; --n) {
            const u64 at = below(2) ? below(told ? sizeof(lx::sig::NarrowInfoFrame) : sizeof(lx::sig::NarrowFrame)) : below(room);
            if (below(2)) frame[at] = static_cast<u8>(rnd());
            else *reinterpret_cast<u32*>(frame + (at & ~3ull)) = below(2) ? static_cast<u32>(rnd()) : ~0u << below(32);
        }
        t.record.rsp += told ? 4 : 8;
        const bool came = lx::sig::come_back_narrow(t, told);
        taken += came;
        const trapabi::Record& r = t.record;
        safe += !came || (r.rip != 0 && r.rip < lx::mem::NARROW_HIGHEST && r.rsp <= 0xFFFFFFFF && r.code == userabi::SELECTOR_USER_CODE32 && trapabi::clean_flags(r.rflags) == r.rflags && !(t.mask & lx::task::UNBLOCKABLE));
        t.alternate = lx::AltStack{};
        t.alternate.flags = lx::SS_DISABLE;
    }
    char line[160];
    snprintf(line, sizeof(line), "i386 signals: 20000 damaged frames never give a state the kernel would refuse (%u were accepted)", taken);
    expect(safe == 20000 && taken > 1000, line);
    p.action[lx::SIGUSR1] = lx::Action{};
    t.mask = 0;
}

void low_segment(u32 at, u32 type, u32 flags, u32 offset, u32 address, u32 file, u32 memory) {
    const u32 words[8] = { type, offset, address, address, file, memory, flags, 0x1000 };
    __builtin_memcpy(g_image + at, words, sizeof(words));
}

void low_program(bool fixed) {
    const u32 base = fixed ? 0x08048000 : 0;
    for (u32 i = 0; i < FILE_BYTES; ++i) g_image[i] = static_cast<u8>(i * 31 + (i >> 8));
    __builtin_memset(g_image, 0, 52 + 32 * 4);
    __builtin_memcpy(g_image, "\x7F" "ELF\x01\x01\x01", 7);
    w16(16, fixed ? 2 : 3);
    w16(18, 3);
    w32(20, 1);
    w32(24, base + 0x1010);
    w32(28, 52);
    w16(40, 52);
    w16(42, 32);
    w16(44, 3);
    low_segment(52, elf::PT_LOAD, 4, 0, base, 0x300, 0x300);
    low_segment(84, elf::PT_LOAD, 5, 0x1000, base + 0x1000, 0x800, 0x800);
    low_segment(116, elf::PT_LOAD, 6, 0x1F00, base + 0x2F00, 0x200, 0x5000);
}

void low_loads() {
    lx::exec::Loaded out{};
    const char* why = "";
    for (bool fixed : { true, false }) {
        low_program(fixed);
        const i64 e = load_image(&out, &why);
        const u64 base = fixed ? 0x08048000 : out.bias;
        bool good = e == 0 && out.entry == base + 0x1010 && out.headers == base + 52 && out.header_count == 3 && base + 0x8000 < lx::mem::NARROW_HIGHEST;
        lx::mem::g.narrow = false;
        good = good && lx::mem::sound();
        lx::mem::g.narrow = true;
        good = good && lx::mem::readable(base, 0x7F00);
        good = good && memcmp(reinterpret_cast<void*>(base + 0x1000), g_image + 0x1000, 0x800) == 0 && lx::mem::writable(base + 0x2F00, 0x5000) && memcmp(reinterpret_cast<void*>(base + 0x2F00), g_image + 0x1F00, 0x200) == 0;
        for (u64 at = base + 0x3100; good && at < base + 0x7F00; ++at) good = *reinterpret_cast<u8*>(at) == 0;
        if (!good) printf("FAIL: load: %ld, %s, base %lx, entry %lx, headers %lx, count %u\n", e, why, base, out.entry, out.headers, static_cast<u32>(out.header_count));
        expect(good, fixed ? "i386 programs: one at a fixed address is loaded as its headers say" : "i386 programs: one that can load anywhere lands below 4 GiB");
        if (!fixed) {
            static const char text[] = "prog\0one\0\0A=1\0LONG=xxxxxxxxxxxxxxxxxxxxxxxx";
            const lx::exec::Words words{ reinterpret_cast<u64>(text), sizeof(text), 3, 2 };
            u64 top = 0;
            good = lx::exec::build_stack(out, 0x1234000, "/program/prog", words, &top, 0x60000000) && (top & 15) == 0;
            const u32* s = reinterpret_cast<u32*>(top);
            auto text_at = [&](u32 i) { return reinterpret_cast<char*>(static_cast<u64>(s[i])); };
            good = good && s[0] == 3 && lx::same_text(text_at(1), "prog") && lx::same_text(text_at(3), "") && s[4] == 0 && lx::same_text(text_at(5), "A=1") && s[7] == 0;
            u32 seen[64] = {};
            for (const u32* x = s + 8; good && x[0]; x += 2)
                if (x[0] < 64) seen[x[0]] = x[1];
            expect(good && seen[3] == out.headers && seen[4] == 32 && seen[5] == 3 && seen[7] == 0x1234000 && lx::same_text(reinterpret_cast<char*>(static_cast<u64>(seen[15])), "i686"), "i386 programs: the first stack holds words of four bytes");
            host_call(lx::SYS_munmap, lx::mem::find(top)->base, lx::mem::find(top)->end - lx::mem::find(top)->base);
        }
        host_call(lx::SYS_munmap, base, 0x8000);
    }
    low_program(true);
    lx::mem::g.narrow = false;
    const i64 other = load_image(&out, &why);
    lx::mem::g.narrow = true;
    build_program(false);
    expect(other == lx::ENOEXEC && load_image(&out, &why) == lx::ENOEXEC, "i386 programs: a loader of the other word size is refused");
}

bool runs_old_calls() {
    constexpr u64 CHILD_ENDS = 17;
    const i64 child = linux_call(lx::SYS_clone, CHILD_ENDS);
    if (child == 0) {
        linux_call(lx::SYS_exit_group, old_call(20, 0, 0, 0, 0, 0, 0) == linux_call(lx::SYS_getpid) ? 7 : 8);
        __builtin_trap();
    }
    u32 status = 0;
    return child > 0 && linux_call(lx::SYS_wait4, static_cast<u64>(child), reinterpret_cast<u64>(&status), 0, 0) == child && status == 7 << 8;
}

template <typename Checks>
void with_low_memory(Checks checks) {
    lx::mem::g.narrow = true;
    const i64 here = host_call(lx::SYS_mmap, LOW_MINE, LOW_BYTES, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_FIXED, ~0ull, 0);
    const i64 there = linux_call(lx::SYS_mmap, LOW_THEIRS, LOW_BYTES, 3, lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_FIXED, ~0ull, 0);
    if (here == static_cast<i64>(LOW_MINE) && there == static_cast<i64>(LOW_THEIRS) && lx::mem::writable(LOW_MINE, LOW_BYTES)) checks(runs_old_calls());
    else expect(false, "i386: memory below 4 GiB is there for the test");
    host_call(lx::SYS_munmap, LOW_MINE, LOW_BYTES);
    linux_call(lx::SYS_munmap, LOW_THEIRS, LOW_BYTES);
    lx::mem::g.narrow = false;
}

void narrow_sockets() {
    with_low_memory([](bool comparable) {
        if (comparable) low_sockets();
    });
}

void narrow_checks() {
    with_low_memory([](bool comparable) {
        if (comparable) {
            low_files();
            low_stat();
            low_waits();
            low_signals();
            low_times();
            low_blocks();
        } else {
            printf("this Linux runs no 32-bit programs: the comparisons with it are left out\n");
        }
        low_frames();
        low_loads();
    });
}

}
