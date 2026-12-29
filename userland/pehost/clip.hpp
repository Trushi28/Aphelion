#pragma once
#include "lists.hpp"

namespace pehost::gui {

constexpr u32 CF_TEXT = 1, CF_BITMAP = 2, CF_OEMTEXT = 7, CF_DIB = 8, CF_UNICODETEXT = 13, CF_LOCALE = 16;
constexpr u32 MOST_SHARED = 1 << 20;

struct Kept {
    u32 format;
    uptr data;
    bool late;
};
struct Clip {
    List<Kept> items;
    List<uptr> listeners;
    uptr owner, window, viewer;
    u64 thread;
    u32 number;
    bool open, changed;
    u8* shared;
    u32 shared_bytes;
};
inline constinit Clip g_clip{};

inline void drop_kept(const Kept& k) {
    if (!k.data) return;
    if (k.format == CF_BITMAP || k.format == 9 || k.format == 0x82) (void)win32::DeleteObject(k.data);
    else (void)win32::GlobalFree(reinterpret_cast<void*>(k.data));
}
inline bool drawing_format(u32 format) { return format == CF_BITMAP || format == 9 || format == 14 || format == 0x82 || format == 0x8E; }
inline bool can_keep(u32 format, uptr data) {
    if (!format) return false;
    if (!data) return true;
    if (drawing_format(format)) return g_things.find(data) != nullptr;
    return format >= 0x200 && format <= 0x3FF ? true : g_world.heap.owns(reinterpret_cast<void*>(data));
}
inline u32 letters_kept(uptr data) {
    const u16* text = reinterpret_cast<const u16*>(data);
    const u64 most = g_world.heap.usable(text) / 2;
    u32 n = 0;
    while (n < most && text[n]) ++n;
    return n;
}
inline void clear_clip() {
    for (const Kept& k : g_clip.items) drop_kept(k);
    g_clip.items.count = 0;
    ++g_clip.number;
}
inline Kept* kept_of(u32 format) {
    for (Kept& k : g_clip.items)
        if (k.format == format) return &k;
    return nullptr;
}

inline void remember_shared(const u8* bytes, u32 n) {
    give(g_clip.shared);
    g_clip.shared = static_cast<u8*>(take(n + 1ull));
    if (g_clip.shared && n) __builtin_memcpy(g_clip.shared, bytes, n);
    g_clip.shared_bytes = g_clip.shared ? n : 0;
}

inline void fetch_shared() {
    Queue& q = my_queue();
    const i32 index = my_index();
    Hold hold;
    uptr top = 0;
    for (const Window* w = g_desk.first; w && !top; w = w->next)
        if (w->queue == index && w->top && w->top->pane.talk && !w->top->leaf && w->top->pane.front) top = w->self;
    if (!top) return;
    Pane* p = &window_of(top)->top->pane;
    p->answered = false;
    say(*p, Word('G'));
    const u64 end = now_ms() + 500;
    while (!p->answered && p->talk && now_ms() < end) {
        (void)wait_on(p->talk, IO_READABLE | IO_HANGUP, 50);
        hear_all(q, index);
        const Window* w = window_of(top);
        if (!w || !w->top) return;
        p = &w->top->pane;
    }
    if (!p->answered || !p->kept_object) return;
    const u64 object = p->kept_object;
    p->kept_object = 0;
    const u32 n = p->kept_bytes;
    u64 mapped = 0;
    const u8* bytes = n <= MOST_SHARED ? g_runtime->object_map(object, &mapped) : nullptr;
    if (bytes && mapped >= n && (n != g_clip.shared_bytes || (n && __builtin_memcmp(bytes, g_clip.shared, n) != 0))) {
        u16* text = static_cast<u16*>(win32::GlobalAlloc(2, (n + 1) * 4ull));
        u32 at = 0;
        if (text) {
            const i64 got = codec::utf8_to_utf16(bytes, n, text + n + 1, n + 1ull, false);
            for (i64 i = 0; i < got; ++i) {
                const u16 c = text[n + 1 + static_cast<u32>(i)];
                if (c == '\n' && (!at || text[at - 1] != '\r') && at + 2 < 2 * n) text[at++] = '\r';
                text[at++] = c;
            }
            text[at] = 0;
            clear_clip();
            (void)g_clip.items.push({ CF_UNICODETEXT, reinterpret_cast<uptr>(text), false });
            g_clip.owner = 0;
            remember_shared(bytes, n);
        }
    }
    if (bytes) g_runtime->unmap(const_cast<u8*>(bytes), mapped);
    (void)g_runtime->net->handle_close(object);
}

inline void share_text() {
    Pane* p = front_pane();
    const Kept* k = kept_of(CF_UNICODETEXT);
    if (!p || !k || !k->data) return;
    const u16* text = reinterpret_cast<const u16*>(k->data);
    const u32 n = letters_kept(k->data);
    if (n > MOST_SHARED / 3) return;
    u8* bytes = static_cast<u8*>(take(n * 3ull + 1));
    if (!bytes) return;
    const i64 got = codec::utf16_to_utf8(text, n, bytes, n * 3ull, false);
    u32 size = 0;
    for (i64 i = 0; i < got; ++i)
        if (bytes[i] != '\r' || i + 1 >= got || bytes[i + 1] != '\n') bytes[size++] = bytes[i];
    u64 object = 0;
    if (u8* room = size ? g_runtime->sheet_make(size, &object) : nullptr) {
        __builtin_memcpy(room, bytes, size);
        g_runtime->unmap(room, size);
        if (post_word(p->talk, Word('K').word(size), &object, 1) != 0) (void)g_runtime->net->handle_close(object);
        else remember_shared(bytes, size);
    }
    give(bytes);
}

struct AccelRow {
    u8 flags;
    u16 key, command;
};
static_assert(sizeof(AccelRow) == 6);
struct KeyTable : Thing {
    List<AccelRow> rows;
};

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(i32) OpenClipboard(uptr h) {
    wake_desk();
    const u64 me = GetCurrentThreadId();
    {
        Hold hold;
        if (g_clip.open && g_clip.thread != me) return fail(5);
        if (g_clip.open && g_clip.window != h) return fail(5);
        g_clip.open = true;
        g_clip.changed = false;
        g_clip.thread = me;
        g_clip.window = h;
    }
    fetch_shared();
    return 1;
}
W32(i32) CloseClipboard() {
    List<uptr> all{};
    uptr viewer = 0;
    {
        Hold hold;
        if (!g_clip.open) return fail(1418);
        g_clip.open = false;
        if (!g_clip.changed) return 1;
        g_clip.changed = false;
        share_text();
        (void)all.copy(g_clip.listeners);
        viewer = g_clip.viewer;
    }
    for (const uptr h : all) (void)PostMessageW(h, 0x31D, 0, 0);
    if (viewer) (void)PostMessageW(viewer, 0x308, 0, 0);
    Hold hold;
    all.drop();
    return 1;
}
W32(i32) EmptyClipboard() {
    uptr owner = 0;
    {
        Hold hold;
        if (!g_clip.open) return fail(1418);
        owner = g_clip.owner;
    }
    if (owner && owner != g_clip.window && IsWindow(owner)) (void)deliver(owner, 0x307, 0, 0);
    Hold hold;
    clear_clip();
    g_clip.owner = g_clip.window;
    g_clip.changed = true;
    return 1;
}
W32(uptr) SetClipboardData(u32 format, uptr data) {
    Hold hold;
    if (!g_clip.open && !g_clip.owner) return static_cast<uptr>(fail(1418));
    if (!can_keep(format, data)) return static_cast<uptr>(fail(6));
    if (Kept* k = kept_of(format)) {
        if (k->data != data) drop_kept(*k);
        *k = { format, data, !data };
    } else if (!g_clip.items.push({ format, data, !data })) {
        return 0;
    }
    ++g_clip.number;
    g_clip.changed = true;
    return data;
}
W32(uptr) GetClipboardData(u32 format) {
    uptr owner = 0;
    {
        Hold hold;
        if (!g_clip.open) return static_cast<uptr>(fail(1418));
        const Kept* k = kept_of(format);
        if (k && k->data) return k->data;
        if (k && k->late) owner = g_clip.owner;
    }
    if (owner) {
        (void)deliver(owner, 0x305, format, 0);
        Hold hold;
        const Kept* k = kept_of(format);
        return k ? k->data : 0;
    }
    if (format == CF_TEXT || format == CF_OEMTEXT) {
        const u16* text = kept_of(CF_UNICODETEXT) ? reinterpret_cast<const u16*>(GetClipboardData(CF_UNICODETEXT)) : nullptr;
        const u32 n = text ? letters_kept(reinterpret_cast<uptr>(text)) : 0;
        char* bytes = text ? static_cast<char*>(GlobalAlloc(2, n * 3 + 1)) : nullptr;
        if (!bytes) return 0;
        (void)to_bytes(text, n, bytes, n * 3 + 1);
        Hold hold;
        (void)g_clip.items.push({ format, reinterpret_cast<uptr>(bytes), false });
        return reinterpret_cast<uptr>(bytes);
    }
    if (format == CF_UNICODETEXT) {
        const u32 from = kept_of(CF_TEXT) ? CF_TEXT : CF_OEMTEXT;
        const char* bytes = kept_of(from) ? reinterpret_cast<const char*>(GetClipboardData(from)) : nullptr;
        if (!bytes) return 0;
        Hold hold;
        const Wide text(bytes);
        u16* out = static_cast<u16*>(GlobalAlloc(2, (text.count + 1) * 2ull));
        if (!out) return 0;
        __builtin_memcpy(out, text.at, (text.count + 1) * 2ull);
        (void)g_clip.items.push({ format, reinterpret_cast<uptr>(out), false });
        return reinterpret_cast<uptr>(out);
    }
    if (format == CF_LOCALE) {
        u32* v = static_cast<u32*>(GlobalAlloc(2, 4));
        if (v) *v = 0x409;
        Hold hold;
        (void)g_clip.items.push({ format, reinterpret_cast<uptr>(v), false });
        return reinterpret_cast<uptr>(v);
    }
    return static_cast<uptr>(fail(1168));
}
W32(i32) IsClipboardFormatAvailable(u32 format) {
    bool open = false;
    {
        Hold hold;
        open = g_clip.open;
    }
    if (!open) fetch_shared();
    Hold hold;
    const bool text = kept_of(CF_UNICODETEXT) || kept_of(CF_TEXT) || kept_of(CF_OEMTEXT);
    return kept_of(format) || (text && (format == CF_TEXT || format == CF_UNICODETEXT || format == CF_OEMTEXT));
}
W32(i32) CountClipboardFormats() { Hold hold; return static_cast<i32>(g_clip.items.count); }
W32(u32) EnumClipboardFormats(u32 after) {
    Hold hold;
    for (u32 i = 0; i < g_clip.items.count; ++i)
        if (!after) return g_clip.items[i].format;
        else if (g_clip.items[i].format == after) return i + 1 < g_clip.items.count ? g_clip.items[i + 1].format : 0;
    return 0;
}
W32(i32) GetPriorityClipboardFormat(const u32* formats, i32 count) {
    Hold hold;
    if (!g_clip.items.count) return 0;
    for (i32 i = 0; i < count; ++i)
        if (kept_of(formats[i])) return static_cast<i32>(formats[i]);
    return -1;
}
W32(uptr) GetClipboardOwner() { return g_clip.owner; }
W32(uptr) GetOpenClipboardWindow() { return g_clip.open ? g_clip.window : 0; }
W32(u32) GetClipboardSequenceNumber() { return g_clip.number; }
W32(uptr) SetClipboardViewer(uptr h) {
    const uptr old = g_clip.viewer;
    g_clip.viewer = h;
    return old;
}
W32(uptr) GetClipboardViewer() { return g_clip.viewer; }
W32(i32) ChangeClipboardChain(uptr h, uptr next) {
    if (g_clip.viewer == h) g_clip.viewer = next;
    return 0;
}
W32(i32) AddClipboardFormatListener(uptr h) { Hold hold; return g_clip.listeners.push(h); }
W32(i32) RemoveClipboardFormatListener(uptr h) {
    Hold hold;
    for (u32 i = 0; i < g_clip.listeners.count; ++i)
        if (g_clip.listeners[i] == h) return g_clip.listeners.remove(i), 1;
    return 0;
}
W32(u32) RegisterClipboardFormatW(const u16* name) { return word_number(name); }
W32(u32) RegisterClipboardFormatA(const char* name) { return word_number(Wide(name)); }
W32(i32) GetClipboardFormatNameW(u32 format, u16* out, i32 room) {
    Hold hold;
    for (u32 i = 0; i < g_desk.word_count; ++i)
        if (g_desk.words[i].number == format) return (void)lstrcpynW(out, g_desk.words[i].name, room), static_cast<i32>(length_of(out));
    return 0;
}

inline uptr make_keys(const u8* rows, u32 count, u32 stride) {
    Hold hold;
    KeyTable* t = made<KeyTable>(KEYS);
    if (!t) return 0;
    for (u32 i = 0; i < count; ++i, rows += stride) {
        const AccelRow r{ rows[0], static_cast<u16>(rows[2] | rows[3] << 8), static_cast<u16>(rows[4] | rows[5] << 8) };
        (void)t->rows.push(r);
        if (stride == 8 && (rows[0] & 0x80)) break;
    }
    return t->self;
}
W32(uptr) LoadAcceleratorsW(uptr module, const u16* name) {
    Leafed l;
    return find_numbered(module, RT_ACCELERATOR, name, &l) ? make_keys(l.data, l.bytes / 8, 8) : static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
}
W32(uptr) LoadAcceleratorsA(uptr module, const char* name) { return LoadAcceleratorsW(module, Named(name)); }
W32(uptr) CreateAcceleratorTableW(const AccelRow* rows, i32 count) { return rows && count > 0 ? make_keys(reinterpret_cast<const u8*>(rows), static_cast<u32>(count), 6) : 0; }
W32(uptr) CreateAcceleratorTableA(const AccelRow* rows, i32 count) { return CreateAcceleratorTableW(rows, count); }
W32(i32) DestroyAcceleratorTable(uptr h) {
    Hold hold;
    KeyTable* t = thing<KeyTable>(h, KEYS);
    if (!t) return 0;
    t->rows.drop();
    g_things.remove(t);
    give(t);
    return 1;
}
W32(i32) CopyAcceleratorTableW(uptr h, AccelRow* out, i32 room) {
    Hold hold;
    const KeyTable* t = thing<KeyTable>(h, KEYS);
    if (!t) return 0;
    if (!out) return static_cast<i32>(t->rows.count);
    i32 n = 0;
    for (; n < room && n < static_cast<i32>(t->rows.count); ++n) out[n] = t->rows[static_cast<u32>(n)];
    return n;
}
W32(i32) CopyAcceleratorTableA(uptr h, AccelRow* out, i32 room) { return CopyAcceleratorTableW(h, out, room); }
W32(i32) TranslateAcceleratorW(uptr h, uptr keys, const Msg* m) {
    if (!m || (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN && m->message != WM_CHAR && m->message != WM_SYSCHAR)) return 0;
    const Queue& q = my_queue();
    const u32 held = (is_down(q, VK_SHIFT) ? 4u : 0) | (is_down(q, VK_CONTROL) ? 8u : 0) | (is_down(q, VK_MENU) ? 16u : 0);
    const bool strikes = m->message == WM_KEYDOWN || m->message == WM_SYSKEYDOWN;
    i32 command = -1;
    uptr menu = 0;
    bool off = false;
    {
        Hold hold;
        const KeyTable* t = thing<KeyTable>(keys, KEYS);
        if (!t) return 0;
        for (const AccelRow& r : t->rows) {
            if (r.key != m->w || ((r.flags & 1) != 0) != strikes) continue;
            if (strikes ? (r.flags & 28u) != held : ((r.flags & 16) != 0) != (m->message == WM_SYSCHAR)) continue;
            command = r.command;
            break;
        }
        const Window* w = window_of(h);
        if (command < 0 || !w) return 0;
        menu = is_child(*w) ? 0 : w->menu;
        off = w->style & WS_DISABLED;
    }
    if (off) return 1;
    if (menu) {
        {
            Hold hold;
            if (!find_item(menu, static_cast<uptr>(command), 0)) menu = 0;
        }
        if (menu) {
            (void)deliver(h, WM_INITMENU, menu, 0);
            for (u32 i = 0;; ++i) {
                uptr sub = 0;
                bool has = false;
                {
                    Hold hold;
                    const Menu* k = menu_of(menu);
                    if (!k || i >= k->items.count) break;
                    sub = k->items[i].sub;
                    has = sub && find_item(sub, static_cast<uptr>(command), 0);
                }
                if (has) (void)deliver(h, WM_INITMENUPOPUP, sub, static_cast<iptr>(i));
            }
            Hold hold;
            const Item* t = find_item(menu, static_cast<uptr>(command), 0);
            if (t && !open_item(*t)) return 1;
        }
    }
    (void)deliver(h, WM_COMMAND, static_cast<uptr>(command) | 0x10000, 0);
    return 1;
}
W32(i32) TranslateAcceleratorA(uptr h, uptr keys, const Msg* m) { return TranslateAcceleratorW(h, keys, m); }

#undef W32

}
