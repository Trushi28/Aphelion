#pragma once

/// What a program brings along (dialogs, menus, pictures) and the settings file, torn in every way.
/// The bytes end right before a page that cannot be read.
namespace broken_tests {

using namespace pehost;
struct Bytes {
    static constexpr u32 MOST = 8192;
    u8 at[MOST];
    u32 count = 0;

    void push_back(u8 v) {
        if (count < MOST) at[count++] = v;
    }
    void again(u32 to, u32 from) {
        const u32 n = to - from, room = MOST - count < n ? MOST - count : n;
        memmove(at + to + room, at + to, count - to);
        memmove(at + to, at + from, room);
        count += room;
    }
};

struct Fence {
    static constexpr u64 ROOM = 1 << 16;
    u8* base = map_pages(ROOM + 4096);
    Fence() { (void)lx(10, reinterpret_cast<u64>(base + ROOM), 4096, 0); }
    const u8* put(const Bytes& b) {
        u8* to = base + ROOM - b.count;
        memcpy(to, b.at, b.count);
        return to;
    }
};

void half(Bytes& b, u32 v) {
    b.push_back(static_cast<u8>(v));
    b.push_back(static_cast<u8>(v >> 8));
}
void word(Bytes& b, u32 v) {
    half(b, v & 0xFFFF);
    half(b, v >> 16);
}
void text(Bytes& b, const char* t) {
    while (*t) half(b, static_cast<u8>(*t++));
    half(b, 0);
}
void even(Bytes& b) {
    while (b.count & 3) b.push_back(0);
}

Bytes dialog(bool extended) {
    Bytes b;
    if (extended) half(b, 1), half(b, 0xFFFF), word(b, 0), word(b, 0), word(b, 0x80C800C0 & 0x0FFFFFFF);
    else word(b, 0x00C800C0), word(b, 0);
    half(b, 3);
    for (u32 v : { 0u, 0u, 100u, 60u }) half(b, v);
    half(b, 0), half(b, 0), text(b, "Box"), half(b, 9);
    if (extended) half(b, 400), half(b, 0);
    text(b, "Segoe UI");
    for (u32 i = 0; i < 3; ++i) {
        even(b);
        if (extended) word(b, 0), word(b, 0), word(b, 0x50010000);
        else word(b, 0x50010000), word(b, 0);
        for (u32 v : { 4u, 4u + 16 * i, 60u, 14u }) half(b, v);
        if (extended) word(b, 10 + i);
        else half(b, 10 + i);
        if (i == 2) text(b, "Edit");
        else half(b, 0xFFFF), half(b, 0x80 + 2 * i);
        text(b, "Item"), half(b, 0);
    }
    return b;
}
Bytes menu(bool extended) {
    Bytes b;
    half(b, extended), half(b, extended ? 4 : 0);
    if (extended) word(b, 0);
    const auto item = [&](u32 id, const char* t, bool sub, bool last) {
        if (extended) word(b, 0), word(b, 0), word(b, id), half(b, (sub ? 1 : 0) | (last ? 0x80 : 0));
        else {
            half(b, (sub ? 0x10 : 0) | (last ? 0x80 : 0));
            if (!sub) half(b, id);
        }
        text(b, t);
        if (extended) even(b);
        if (extended && sub) word(b, 0);
    };
    item(0, "File", true, false);
    item(1, "Open", false, false);
    item(0, "More", true, true);
    item(2, "Deep", false, true);
    item(3, "Help", false, true);
    return b;
}
Bytes picture(u32 depth, u32 packed, bool file, bool icon) {
    Bytes b;
    if (file) b.push_back('B'), b.push_back('M'), word(b, 0), word(b, 0), word(b, 14 + 40 + (depth <= 8 ? 4u << depth : 0));
    const u32 w = 9, h = 6;
    word(b, 40), word(b, w), word(b, icon ? 2 * h : h), half(b, 1), half(b, depth), word(b, packed);
    const u32 size_at = b.count;
    word(b, 0), word(b, 0), word(b, 0), word(b, 0), word(b, 0);
    if (depth <= 8) for (u32 i = 0; i < 1u << depth; ++i) word(b, i * 0x030201);
    const u32 from = b.count;
    if (packed) for (u32 y = 0; y < h; ++y) half(b, 0x0409), half(b, y + 1 < h ? 0x0000 : 0x0100);
    else for (u32 i = 0; i < ((w * depth + 31) / 32) * 4 * h; ++i) b.push_back(static_cast<u8>(i * 7));
    const u32 bytes = b.count - from;
    memcpy(b.at + size_at, &bytes, 4);
    if (icon) for (u32 i = 0; i < 4 * h; ++i) b.push_back(static_cast<u8>(i));
    return b;
}
Bytes settings_text() {
    static const char s[] = "Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CURRENT_USER\\Software\\One]\r\n@=\"usual\"\r\n\"Name\"=\"a \\\"b\\\" \\\\c\"\r\n\"Number\"=dword:0000002a\r\n\"Bytes\"=hex:01,02,ff\r\n\"Wide\"=hex(2):25,00,41,00,00,00\r\n\r\n[HKEY_CURRENT_USER\\Software\\One\\Two]\r\n\"\xC3\xA9\"=\"\xE2\x82\xAC\"\r\n";
    Bytes b;
    memcpy(b.at, s, b.count = sizeof(s) - 1);
    return b;
}

PEHOST_WINAPI iptr quiet_proc(uptr, u32, uptr, iptr) { return 0; }

template <u32 KINDS, typename Read>
u32 tear(const Bytes (&whole)[KINDS], u32 rounds, const char* what, Read read) {
    static const u32 ODD[] = { 0, 1, 0x7F, 0x80, 0xFF, 0x7FFF, 0x8000, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF };
    static Fence fence;
    static Bytes b;
    u32 taken = 0;
    bool sound = true;
    for (u32 i = 0; i < rounds; ++i) {
        b = whole[i % KINDS];
        const bool as_it_is = i < KINDS;
        for (u64 k = as_it_is ? 0 : 1 + below(4); k && b.count; --k) {
            const u32 at = static_cast<u32>(below(b.count));
            switch (below(5)) {
                case 0: b.at[at] = static_cast<u8>(rnd()); break;
                case 1: b.at[at] ^= static_cast<u8>(1u << below(8)); break;
                case 2: b.count = at; break;
                case 3: {
                    const u32 v = ODD[below(12)];
                    for (u32 n = 0; n < 4 && at + n < b.count; ++n) b.at[at + n] = static_cast<u8>(v >> 8 * n);
                    break;
                }
                default: b.again(at, static_cast<u32>(below(at + 1))); break;
            }
        }
        while (as_it_is && b.count & 3) b.push_back(0);
        b.count &= ~1u;
        const bool ok = read(fence.put(b), b.count);
        if (as_it_is && !ok) {
            printf("  %s %u is refused as it is\n", what, i);
            sound = false;
        }
        taken += ok;
        if (i % 256 == 0) sound = sound && g_world.heap.check();
    }
    return sound && g_world.heap.check() ? taken : 0;
}

u64 used() {
    u64 bytes = 0;
    (void)g_world.heap.check(&bytes);
    return bytes;
}

u32 g_large = 0;
u8* large(u64 bytes) { return bytes > 1u << 28 ? nullptr : (++g_large, map_pages(bytes)); }
void small(u8* p, u64 bytes) {
    --g_large;
    (void)lx(SYS_MUNMAP, reinterpret_cast<u64>(p), bytes);
}

void run(Runtime& rt) {
    const auto reserve = rt.reserve;
    const auto unmap = rt.unmap;
    rt.reserve = &large;
    rt.unmap = &small;
    const u32 rounds = 20000;
    const u64 before = used();
    u32 n = tear<1>({ settings_text() }, rounds, "settings", [](const u8* at, u32 bytes) {
        settings::List<settings::Fact> facts{};
        settings::read_text(facts, reinterpret_cast<const char*>(at), bytes);
        const u32 count = facts.count;
        for (settings::Fact& f : facts) settings::drop(f);
        facts.drop();
        return count > 0;
    });
    expect(n > 1000 && used() == before, "20,000 torn settings files are read without a step outside, and leave nothing behind");

    n = tear<2>({ menu(false), menu(true) }, rounds, "menu", [](const u8* at, u32 bytes) {
        gui::Hold hold;
        const uptr m = gui::menu_from_bytes(at, bytes);
        return m && win32::DestroyMenu(m);
    });
    expect(n > 1000 && used() == before, "20,000 torn menus");

    n = tear<5>({ picture(1, 0, false, true), picture(4, 0, false, true), picture(8, 0, false, true), picture(24, 0, false, true), picture(32, 0, false, true) }, rounds, "icon", [](const u8* at, u32 bytes) {
        gui::Hold hold;
        gui::Icon* i = gui::icon_from_bits(at, bytes, false);
        return i && win32::DestroyIcon(i->self);
    });
    expect(n > 1000 && used() == before, "20,000 torn icons");

    n = tear<8>({ picture(1, 0, true, false), picture(4, 0, true, false), picture(8, 0, true, false), picture(16, 0, true, false), picture(24, 0, true, false), picture(32, 0, true, false), picture(8, 1, true, false), picture(4, 2, true, false) }, rounds, "picture",
             [](const u8* at, u32 bytes) {
                 gui::Hold hold;
                 gui::Bitmap* b = gui::bitmap_from_file(at, bytes, bytes & 1);
                 return b && win32::DeleteObject(b->self);
             });
    expect(n > 1000 && used() == before && g_large == 0, "20,000 torn pictures, packed ones too");

    const auto dialogs = [](const u8* at, u32 bytes) {
        const uptr h = gui::make_dialog(0, at, bytes, 0, quiet_proc, 0, true, false);
        const bool there = h && win32::DestroyWindow(h);
        gui::Msg m;
        while (win32::PeekMessageW(&m, 0, 0, 0, 1)) {}
        return there;
    };
    (void)tear<2>({ dialog(false), dialog(true) }, 2, "dialog", dialogs);
    const u64 settled = used();
    n = tear<2>({ dialog(false), dialog(true) }, 4000, "dialog", dialogs);
    if (n <= 200 || used() > settled + 4096) printf("  %u of them opened, %llu bytes before, %llu after\n", n, settled, used());
    expect(n > 200 && used() <= settled + 4096, "4,000 torn dialogs");
    rt.reserve = reserve;
    rt.unmap = unmap;
}

}
