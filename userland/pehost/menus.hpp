#pragma once
#include "frames.hpp"

namespace pehost::gui {

constexpr u32 MF_BYPOSITION = 0x400, MF_SEPARATOR = 0x800, MF_GRAYED = 1, MF_DISABLED = 2, MF_BITMAP = 4, MF_CHECKED = 8, MF_POPUP = 0x10, MF_MENUBARBREAK = 0x20, MF_MENUBREAK = 0x40, MF_HILITE = 0x80, MF_OWNERDRAW = 0x100,
              MFT_RADIOCHECK = 0x200, MF_DEFAULT = 0x1000, MFT_RIGHTJUSTIFY = 0x4000;
constexpr u32 MIIM_STATE = 1, MIIM_ID = 2, MIIM_SUBMENU = 4, MIIM_CHECKMARKS = 8, MIIM_TYPE = 16, MIIM_DATA = 32, MIIM_STRING = 64, MIIM_BITMAP = 128, MIIM_FTYPE = 256;
constexpr u32 NO_ITEM = ~0u;

struct Item {
    u32 type, state;
    uptr id;
    uptr sub;
    u16* text;
    uptr data;
    uptr bitmap;
    uptr marks[2];
    Rect at;
};

struct Menu : Thing {
    List<Item> items;
    bool popup;
    u32 style;
    uptr data;
    Size size;
    i32 keys_at;
    bool measured;
};
inline Menu* menu_of(uptr h) { return thing<Menu>(h, MENU); }

inline void drop_menu(Menu* m, bool deep = true) {
    for (Item& i : m->items) {
        give(i.text);
        if (Menu* sub = deep ? menu_of(i.sub) : nullptr) drop_menu(sub);
    }
    m->items.drop();
    g_things.remove(m);
    give(m);
}

inline Item* find_item(uptr menu, uptr id, u32 flags, Menu** in = nullptr, u32* index = nullptr) {
    Menu* m = menu_of(menu);
    if (!m) return nullptr;
    if (flags & MF_BYPOSITION) {
        if (id >= m->items.count) return nullptr;
        if (in) *in = m;
        if (index) *index = static_cast<u32>(id);
        return &m->items[static_cast<u32>(id)];
    }
    for (u32 i = 0; i < m->items.count; ++i) {
        Item& t = m->items[i];
        if (t.sub) {
            if (Item* found = find_item(t.sub, id, flags, in, index)) return found;
        }
        if (t.id == id && !(t.type & MF_SEPARATOR)) {
            if (in) *in = m;
            if (index) *index = i;
            return &t;
        }
    }
    return nullptr;
}

struct MeasureFacts {
    u32 kind, control, item, w, h;
    uptr data;
};
struct DrawFacts {
    u32 kind, control, item, action, state;
    uptr window, dc;
    Rect at;
    uptr data;
};

inline i32 row_high() { return px(24); }
inline i32 left_room() { return px(30); }

inline void wear_menu_font(Dc& d) {
    uptr old = 0;
    (void)wear(d, g_kit.stock[17], &old);
    d.s.back = TRANSPARENT;
}

inline Style menu_style() {
    const LogFont f = plain_font(-px(12), 400, 0x22, "Segoe UI");
    return style_of(nullptr, f);
}

inline i32 label_width(const Style& s, const u16* t, u32 n) {
    i32 w = 0;
    for (u32 i = 0, k = 0; i < n; i += k) {
        const u32 c = letter_at(t, n, i, &k);
        if (c == '&' && i + 1 < n) {
            if (t[i + 1] != '&') continue;
            ++k;
        }
        w += step_of(s, c, {});
    }
    return w;
}
inline u32 tab_in(const u16* t) {
    u32 n = 0;
    while (t && t[n] && t[n] != '\t' && t[n] != '\b') ++n;
    return n;
}

inline void write_label(Dc& d, const Style& s, i32 x, i32 y, const u16* t, u32 n, u32 rgb, bool marks) {
    const Metrics m = metrics_of(s);
    for (u32 i = 0, k = 0; i < n; i += k) {
        u32 c = letter_at(t, n, i, &k);
        bool marked = false;
        if (c == '&' && i + 1 < n) {
            const bool twice = t[i + 1] == '&';
            i += k;
            c = letter_at(t, n, i, &k);
            marked = !twice && marks;
        }
        const i32 w = step_of(s, c, {});
        if (shows(c))
            if (const Mask* mask = g_prints.find(s, glyph_of(s.face, c)); mask && mask->cover) lay_mask(d, live(d), x, y + m.ascent, *mask, rgb);
        if (marked) fill(d, { x, y + m.ascent + most(s.pixels / 10, 1), x + w, y + m.ascent + most(s.pixels / 10, 1) + most(s.pixels / 14, 1) }, rgb);
        x += w;
    }
    mark(d, { d.board.w ? 0 : 0, y, d.board.w, y + m.ascent + m.descent });
}

inline void ask_sizes(uptr owner, uptr menu) {
    for (u32 i = 0;; ++i) {
        MeasureFacts f{};
        {
            Hold hold;
            Menu* m = menu_of(menu);
            if (!m || i >= m->items.count) return;
            const Item& t = m->items[i];
            if (!(t.type & MF_OWNERDRAW) || (m->measured && t.at.w())) continue;
            f = { 1, 0, static_cast<u32>(t.id), 0, static_cast<u32>(row_high()), t.data };
        }
        (void)deliver(owner, WM_MEASUREITEM, 0, reinterpret_cast<iptr>(&f));
        Hold hold;
        if (Menu* m = menu_of(menu); m && i < m->items.count) m->items[i].at = { 0, 0, static_cast<i32>(f.w), static_cast<i32>(f.h) };
    }
}

inline void lay_popup(Menu& m) {
    const Style s = menu_style();
    const i32 pad = px(4);
    i32 y = pad, x = pad, high = 0, words = 0, keys_ = 0;
    u32 column = 0;
    const auto end_column = [&](u32 to) {
        const i32 wide = most(left_room() + words + (keys_ ? px(24) + keys_ : 0) + px(26), px(80));
        for (u32 i = column; i < to; ++i) {
            m.items[i].at.left = x;
            m.items[i].at.right = x + wide;
        }
        m.keys_at = left_room() + words + px(24);
        high = most(high, y);
        x += wide;
        y = pad;
        words = keys_ = 0;
        column = to;
    };
    for (u32 i = 0; i < m.items.count; ++i) {
        Item& t = m.items[i];
        if (i && (t.type & (MF_MENUBREAK | MF_MENUBARBREAK))) end_column(i);
        i32 h = row_high();
        if (t.type & MF_SEPARATOR) {
            h = px(9);
        } else if (t.type & MF_OWNERDRAW) {
            words = most(words, t.at.w() - left_room());
            h = most(t.at.h(), 1);
        } else if (const Bitmap* b = (t.type & MF_BITMAP) ? bitmap_of(t.bitmap) : nullptr) {
            words = most(words, b->board.w);
            h = most(h, b->board.h + px(4));
        } else if (t.text) {
            const u32 n = tab_in(t.text);
            words = most(words, label_width(s, t.text, n));
            if (t.text[n]) keys_ = most(keys_, label_width(s, t.text + n + 1, length_of(t.text + n + 1)));
        }
        t.at.top = y;
        t.at.bottom = y + h;
        y += h;
    }
    end_column(m.items.count);
    m.size = { x + pad, high + pad };
    m.measured = true;
}

inline i32 lay_bar(Menu& m, i32 width, i32 left) {
    const Style s = menu_style();
    const i32 high = px(20);
    i32 x = left, y = 0;
    for (Item& t : m.items) {
        const Bitmap* b = (t.type & MF_BITMAP) ? bitmap_of(t.bitmap) : nullptr;
        const i32 w = t.type & MF_OWNERDRAW ? t.at.w() + px(12) : b ? b->board.w + px(6) : label_width(s, t.text, tab_in(t.text)) + px(16);
        if (x > left && (x + w > left + width || (t.type & (MF_MENUBREAK | MF_MENUBARBREAK)))) {
            x = left;
            y += high;
        }
        t.at = { x, y, x + w, y + high };
        x += w;
    }
    return y + high;
}

inline i32 menu_height(const Window& w, i32 width) {
    Menu* m = menu_of(w.menu);
    return m && m->items.count ? lay_bar(*m, width, 0) : 0;
}

struct MenuTrack {
    static constexpr u32 DEEP = 12;
    uptr owner;
    uptr menus[DEEP];
    uptr windows[DEEP];
    u32 chosen[DEEP];
    u32 depth;
    uptr bar;
    u32 bar_chosen;
    bool open_bar;
    bool done;
    uptr result;
    uptr result_menu;
    u32 flags;
    bool shows_marks;
};
inline MenuTrack* g_track;

inline void owner_draw(uptr owner, uptr dc, const Item& t, u32 state, const Rect& at) {
    const DrawFacts f{ 1, 0, static_cast<u32>(t.sub ? t.sub : t.id), 1, state, 0, dc, at, t.data };
    (void)deliver(owner, WM_DRAWITEM, 0, reinterpret_cast<iptr>(&f));
}

inline void paint_menu_bar(Window& w, Dc& d, const Rect& r) {
    fill(d, r, theme(COLOR_MENUBAR));
    Menu* m = menu_of(w.menu);
    if (!m) return;
    const Style s = menu_style();
    const Metrics v = metrics_of(s);
    for (u32 i = 0; i < m->items.count; ++i) {
        const Item& t = m->items[i];
        const Rect at = t.at.moved(r.left, r.top);
        const bool lit = g_track && g_track->bar == w.self && g_track->bar_chosen == i;
        if (lit) fill_round(d, at.grown(-1, -1), px(4), g_track->open_bar ? PALE : HOT);
        const u32 ink = t.state & (MF_GRAYED | MF_DISABLED) ? theme(COLOR_GRAYTEXT) : 0x1B2130;
        if (const Bitmap* b = (t.type & MF_BITMAP) ? bitmap_of(t.bitmap) : nullptr) {
            const Blit from{ &b->board, 0, 0, b->board.w, b->board.h, b->board.depth == 1, 0, 0xFFFFFF };
            (void)blit(d, at.left + px(3), at.top + (at.h() - b->board.h) / 2, b->board.w, b->board.h, from, COPY, Ink{});
        } else if (t.text) {
            write_label(d, s, at.left + px(8), at.top + (at.h() - v.ascent - v.descent) / 2, t.text, tab_in(t.text), ink, g_track && g_track->shows_marks);
        }
    }
    mark(d, r);
}

inline void redraw_menu_bar(uptr h) {
    Hold hold;
    Window* w = window_of(h);
    if (!w || !w->menu_high) return;
    Drawing g(*w, DC_WHOLE);
    if (!g.dc) return;
    const Frame f = frame_of(*w);
    paint_menu_bar(*w, *g.dc, g.on({ f.left, f.top, w->rect.w() - f.right, f.top + w->menu_high }));
}

inline void paint_popup(uptr h, uptr dc) {
    u32 level = 0;
    MenuTrack* k = g_track;
    while (k && level < k->depth && k->windows[level] != h) ++level;
    if (!k || level == k->depth) return;
    for (u32 i = 0;; ++i) {
        Item t{};
        u32 state = 0;
        {
            Hold hold;
            Dc* d = dc_of(dc);
            Menu* m = menu_of(k->menus[level]);
            const Window* w = window_of(h);
            if (!d || !m || !w) return;
            if (i == 0) fill(*d, client_rect(*w).moved(d->origin.x, d->origin.y), 0xFFFFFF);
            if (i >= m->items.count) return;
            t = m->items[i];
            const Rect at = t.at.moved(d->origin.x, d->origin.y);
            const bool off = t.state & (MF_GRAYED | MF_DISABLED), lit = k->chosen[level] == i;
            state = (lit ? 1u : 0) | (off ? 6u : 0) | (t.state & MF_CHECKED ? 8u : 0) | (t.state & MF_DEFAULT ? 32u : 0);
            if (t.type & MF_SEPARATOR && !(t.type & MF_OWNERDRAW)) {
                fill(*d, { at.left + px(6), at.top + at.h() / 2, at.right - px(6), at.top + at.h() / 2 + 1 }, theme(22));
                continue;
            }
            if (!(t.type & MF_OWNERDRAW)) {
                Style s = menu_style();
                if (t.state & MF_DEFAULT) s.face = Face::Strong;
                const Metrics v = metrics_of(s);
                if (lit) fill_round(*d, at.grown(-1, 0), px(4), off ? 0xF0F2F7 : PALE);
                const u32 ink = off ? theme(COLOR_GRAYTEXT) : 0x1B2130;
                const i32 y = at.top + (at.h() - v.ascent - v.descent) / 2, side = px(16);
                const Rect sign = { at.left + (left_room() - side) / 2, at.top + (at.h() - side) / 2, at.left + (left_room() + side) / 2, at.top + (at.h() + side) / 2 };
                const Bitmap* own = bitmap_of(t.marks[t.state & MF_CHECKED ? 1 : 0]);
                if (!own && !(t.type & MF_BITMAP)) own = bitmap_of(t.bitmap);
                if (own) {
                    const Board& b = own->board;
                    const i32 w_ = least(b.w, side), h_ = least(b.h, side);
                    const Rect to = { sign.left + (side - w_) / 2, sign.top + (side - h_) / 2, sign.left + (side - w_) / 2 + w_, sign.top + (side - h_) / 2 + h_ };
                    bool clear = false;
                    for (i32 y_ = 0; b.depth == 32 && y_ < b.h && !clear; ++y_)
                        for (i32 x_ = 0; x_ < b.w && !clear; ++x_) clear = b.get(x_, y_) >> 24;
                    if (clear) blend(*d, to, b, { 0, 0, b.w, b.h }, 255, true);
                    else (void)blit(*d, to.left, to.top, w_, h_, Blit{ &b, 0, 0, b.w, b.h, b.depth == 1, 0, 0xFFFFFF }, COPY, Ink{});
                } else if (t.state & MF_CHECKED) {
                    if (t.type & MFT_RADIOCHECK) disc(*d, sign.grown(-side * 5 / 16, -side * 5 / 16), ink);
                    else tick(*d, sign.grown(-px(1), -px(1)), ink);
                }
                if (const Bitmap* b = (t.type & MF_BITMAP) ? bitmap_of(t.bitmap) : nullptr) {
                    (void)blit(*d, at.left + left_room(), at.top + (at.h() - b->board.h) / 2, b->board.w, b->board.h, Blit{ &b->board, 0, 0, b->board.w, b->board.h, b->board.depth == 1, 0, 0xFFFFFF }, COPY, Ink{});
                } else if (t.text) {
                    const u32 n = tab_in(t.text);
                    write_label(*d, s, at.left + left_room(), y, t.text, n, ink, k->shows_marks);
                    if (t.text[n]) write_label(*d, s, at.left + m->keys_at, y, t.text + n + 1, length_of(t.text + n + 1), off ? ink : 0x6B7284, false);
                }
                if (t.sub) chevron(*d, { at.right - px(22), at.top, at.right - px(6), at.bottom }, Way::Right, ink, px(8));
                continue;
            }
        }
        owner_draw(k->owner, dc, t, state, t.at);
        Hold hold;
        if (Dc* d = dc_of(dc); d && t.sub) {
            const Rect at = t.at.moved(d->origin.x, d->origin.y);
            chevron(*d, { at.right - px(22), at.top, at.right - px(6), at.bottom }, Way::Right, 0x1B2130, px(8));
        }
    }
}

PEHOST_WINAPI inline iptr menu_proc(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_PAINT: {
            PaintFacts p;
            if (!begin_paint(h, &p)) return 0;
            paint_popup(h, p.dc);
            end_paint(h, p);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE: return 3;
        case WM_LEAF_CLOSE:
            if (g_track) g_track->done = true;
            return 0;
        default: return def_proc(h, message, wp, lp);
    }
}

inline uptr make_window(u32 ex, const u16* cls, const u16* text, u32 style, i32 x, i32 y, i32 w, i32 h, uptr parent, uptr menu, uptr module, void* parameter);

inline bool usable(const Item& t) { return !(t.type & MF_SEPARATOR); }
inline bool open_item(const Item& t) { return usable(t) && !(t.state & (MF_GRAYED | MF_DISABLED)); }

inline void menu_changed(MenuTrack& k, u32 level) {
    (void)win32::InvalidateRect(k.windows[level], nullptr, 0);
    Item t{};
    uptr menu = k.menus[level];
    u32 flags = 0xFFFF;
    uptr id = 0;
    {
        Hold hold;
        const Menu* m = menu_of(menu);
        if (m && k.chosen[level] < m->items.count) {
            t = m->items[k.chosen[level]];
            flags = (t.state & (MF_GRAYED | MF_DISABLED | MF_CHECKED)) | (t.type & (MF_SEPARATOR | MF_OWNERDRAW | MF_BITMAP)) | MF_HILITE | (t.sub ? MF_POPUP : 0);
            id = t.sub ? k.chosen[level] : t.id;
        }
    }
    (void)deliver(k.owner, WM_MENUSELECT, (id & 0xFFFF) | static_cast<uptr>(flags) << 16, flags == 0xFFFF ? 0 : static_cast<iptr>(menu));
}

inline void shut_menus(MenuTrack& k, u32 to) {
    while (k.depth > to) {
        --k.depth;
        const uptr w = k.windows[k.depth], m = k.menus[k.depth];
        k.windows[k.depth] = 0;
        (void)win32::DestroyWindow(w);
        (void)deliver(k.owner, WM_UNINITMENUPOPUP, m, 0);
    }
}

inline bool open_menu(MenuTrack& k, uptr menu, const Rect& from, bool beside, uptr over, bool first) {
    if (k.depth >= MenuTrack::DEEP) return false;
    (void)deliver(k.owner, WM_INITMENUPOPUP, menu, static_cast<iptr>(k.depth ? k.chosen[k.depth - 1] : k.bar ? k.bar_chosen : 0));
    ask_sizes(k.owner, menu);
    Size size{};
    {
        Hold hold;
        Menu* m = menu_of(menu);
        if (!m || !m->items.count) return false;
        lay_popup(*m);
        size = m->size;
        size.h = least(size.h, g_screen.h);
    }
    const uptr w = make_window(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, numbered(32768), nullptr, WS_POPUP, beside ? from.right : from.left, beside ? from.top : from.bottom, size.w, size.h, over, 0, 0, nullptr);
    if (!w) return false;
    k.menus[k.depth] = menu;
    k.windows[k.depth] = w;
    k.chosen[k.depth] = NO_ITEM;
    ++k.depth;
    {
        Hold hold;
        Window* me = window_of(w);
        const Window* to = window_of(over);
        if (me && me->top && to) {
            const Window& t = top_of(*to);
            const Point o = pane_origin(t);
            const auto dev = [&](i32 v) { return t.top ? to_device(*t.top, v) : v; };
            me->top->pane.from = { dev(from.left - o.x), dev(from.top - o.y), dev(from.right - o.x), dev(from.bottom - o.y) };
            if (me->top->pane.from.empty()) me->top->pane.from.right = me->top->pane.from.left + 1, me->top->pane.from.bottom = me->top->pane.from.top + 1;
            me->top->pane.beside = beside;
        }
    }
    if (first) {
        Hold hold;
        const Menu* m = menu_of(menu);
        u32 i = 0;
        while (m && i < m->items.count && !usable(m->items[i])) ++i;
        k.chosen[k.depth - 1] = m && i < m->items.count ? i : NO_ITEM;
    }
    (void)place_window(w, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
    if (first) menu_changed(k, k.depth - 1);
    return true;
}

inline void open_sub(MenuTrack& k, u32 level, bool first) {
    uptr sub = 0;
    Rect at{};
    {
        Hold hold;
        const Menu* m = menu_of(k.menus[level]);
        const Window* w = window_of(k.windows[level]);
        if (!m || !w || k.chosen[level] >= m->items.count || !open_item(m->items[k.chosen[level]])) return;
        sub = m->items[k.chosen[level]].sub;
        const Point o = client_on_screen(*w);
        at = m->items[k.chosen[level]].at.moved(o.x, o.y);
        at.top -= px(4);
    }
    if (!sub || (k.depth > level + 1 && k.menus[level + 1] == sub)) return;
    shut_menus(k, level + 1);
    (void)open_menu(k, sub, at, true, k.windows[level], first);
}

inline bool open_from_bar(MenuTrack& k, u32 index, bool first) {
    uptr sub = 0;
    Rect at{};
    bool off = false;
    {
        Hold hold;
        const Window* w = window_of(k.bar);
        const Menu* m = w ? menu_of(w->menu) : nullptr;
        if (!m || index >= m->items.count) return false;
        const Item& t = m->items[index];
        off = !open_item(t);
        sub = t.sub;
        const Point o = pane_origin(*w);
        at = t.at.moved(o.x, o.y);
    }
    shut_menus(k, 0);
    k.bar_chosen = index;
    k.open_bar = sub != 0;
    redraw_menu_bar(k.bar);
    if (off || !sub) return !sub && !off;
    (void)open_menu(k, sub, at, false, k.bar, first);
    return true;
}

inline void take_choice(MenuTrack& k, u32 level) {
    Hold hold;
    const Menu* m = menu_of(k.menus[level]);
    if (!m || k.chosen[level] >= m->items.count) return;
    const Item& t = m->items[k.chosen[level]];
    if (!open_item(t) || t.sub) return;
    k.result = t.id;
    k.result_menu = k.menus[level];
    k.done = true;
}

inline u32 step_item(const Menu& m, u32 from, i32 way) {
    const u32 n = m.items.count;
    if (!n) return NO_ITEM;
    u32 i = from == NO_ITEM ? (way > 0 ? n - 1 : 0) : from;
    for (u32 turns = 0; turns < n; ++turns) {
        i = (i + n + static_cast<u32>(way)) % n;
        if (usable(m.items[i])) return i;
    }
    return NO_ITEM;
}

inline u32 item_for_letter(const Menu& m, u32 letter, u32 from, bool* many) {
    const u16 wanted = low_letter(static_cast<u16>(letter));
    u32 found = NO_ITEM;
    *many = false;
    for (u32 pass = 0; pass < 2 && found == NO_ITEM; ++pass) {
        for (u32 k = 1; k <= m.items.count; ++k) {
            const u32 i = (from == NO_ITEM ? k - 1 : from + k) % m.items.count;
            const u16* t = m.items[i].text;
            if (!t || !usable(m.items[i])) continue;
            bool fits_ = false, any = false;
            for (u32 c = 0; t[c]; ++c) {
                if (t[c] != '&' || !t[c + 1]) continue;
                if (t[c + 1] == '&') {
                    ++c;
                    continue;
                }
                any = true;
                fits_ = low_letter(t[c + 1]) == wanted;
            }
            if (pass == 1 && !any) fits_ = low_letter(t[0]) == wanted;
            if (!fits_) continue;
            if (found == NO_ITEM) found = i;
            else *many = true;
        }
    }
    return found;
}

inline void menu_key(MenuTrack& k, u32 vk) {
    const u32 level = k.depth ? k.depth - 1 : 0;
    const auto bar_step = [&](i32 way) {
        if (!k.bar) return;
        u32 to = NO_ITEM;
        {
            Hold hold;
            const Window* w = window_of(k.bar);
            const Menu* m = w ? menu_of(w->menu) : nullptr;
            if (m) to = step_item(*m, k.bar_chosen, way);
        }
        if (to == NO_ITEM) return;
        if (k.open_bar) {
            (void)open_from_bar(k, to, true);
            return;
        }
        k.bar_chosen = to;
        redraw_menu_bar(k.bar);
    };
    if (!k.depth) {
        if (vk == VK_LEFT || vk == VK_RIGHT) bar_step(vk == VK_LEFT ? -1 : 1);
        else if (vk == VK_ESCAPE || vk == VK_MENU || vk == VK_F10) k.done = true;
        else if (vk == VK_RETURN || vk == VK_DOWN || vk == VK_UP) {
            if (open_from_bar(k, k.bar_chosen, true) && !k.depth) {
                Hold hold;
                const Window* w = window_of(k.bar);
                if (const Item* t = w ? find_item(w->menu, k.bar_chosen, MF_BYPOSITION) : nullptr) {
                    k.result = t->id;
                    k.result_menu = w->menu;
                }
                k.done = true;
            }
        }
        return;
    }
    switch (vk) {
        case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: {
            {
                Hold hold;
                const Menu* m = menu_of(k.menus[level]);
                if (!m) return;
                k.chosen[level] = vk == VK_HOME ? step_item(*m, NO_ITEM, 1) : vk == VK_END ? step_item(*m, NO_ITEM, -1) : step_item(*m, k.chosen[level], vk == VK_UP ? -1 : 1);
            }
            menu_changed(k, level);
            break;
        }
        case VK_RIGHT: {
            const u32 before = k.depth;
            if (k.chosen[level] != NO_ITEM) open_sub(k, level, true);
            if (k.depth == before) bar_step(1);
            break;
        }
        case VK_LEFT:
            if (k.depth > 1) {
                shut_menus(k, k.depth - 1);
                menu_changed(k, k.depth - 1);
            } else {
                bar_step(-1);
            }
            break;
        case VK_ESCAPE:
            if (k.depth > 1) {
                shut_menus(k, k.depth - 1);
            } else if (k.bar) {
                shut_menus(k, 0);
                k.open_bar = false;
                redraw_menu_bar(k.bar);
            } else {
                k.done = true;
            }
            break;
        case VK_RETURN: {
            const u32 before = k.depth;
            open_sub(k, level, true);
            if (k.depth == before) take_choice(k, level);
            break;
        }
        case VK_MENU: case VK_F10: k.done = true; break;
        default: break;
    }
}

inline void menu_letter(MenuTrack& k, u32 letter) {
    const u32 level = k.depth ? k.depth - 1 : 0;
    bool many = false;
    u32 found = NO_ITEM;
    {
        Hold hold;
        const Window* w = window_of(k.bar);
        const Menu* m = k.depth ? menu_of(k.menus[level]) : w ? menu_of(w->menu) : nullptr;
        if (!m) return;
        found = item_for_letter(*m, letter, k.depth ? k.chosen[level] : k.bar_chosen, &many);
    }
    if (found == NO_ITEM) {
        const iptr r = deliver(k.owner, WM_MENUCHAR, (letter & 0xFFFF) | static_cast<uptr>(MF_POPUP) << 16, static_cast<iptr>(k.depth ? k.menus[level] : 0));
        if (high_of(r) == 1) k.done = true;
        if (high_of(r) < 2 || !k.depth) return;
        found = static_cast<u32>(low_of(r));
        many = high_of(r) == 3;
    }
    if (!k.depth) {
        k.bar_chosen = found;
        menu_key(k, VK_RETURN);
        return;
    }
    k.chosen[level] = found;
    menu_changed(k, level);
    if (!many) menu_key(k, VK_RETURN);
}

inline u32 level_under(const MenuTrack& k, Point at, u32* item) {
    Hold hold;
    for (u32 level = k.depth; level-- > 0;) {
        const Window* w = window_of(k.windows[level]);
        const Menu* m = menu_of(k.menus[level]);
        if (!w || !m || !w->rect.holds(at.x, at.y)) continue;
        *item = NO_ITEM;
        for (u32 i = 0; i < m->items.count; ++i)
            if (m->items[i].at.holds(at.x - w->rect.left, at.y - w->rect.top) && usable(m->items[i])) *item = i;
        return level;
    }
    return NO_ITEM;
}
inline u32 bar_under(const MenuTrack& k, Point at) {
    Hold hold;
    const Window* w = window_of(k.bar);
    const Menu* m = w ? menu_of(w->menu) : nullptr;
    if (!m) return NO_ITEM;
    const Point o = pane_origin(*w);
    for (u32 i = 0; i < m->items.count; ++i)
        if (m->items[i].at.holds(at.x - o.x, at.y - o.y)) return i;
    return NO_ITEM;
}

inline void track_loop(MenuTrack& k) {
    Queue& q = my_queue();
    MenuTrack* const before = g_track;
    g_track = &k;
    u64 open_at = ~0ull;
    u32 open_level = 0;
    bool armed = k.bar == 0;
    while (!k.done) {
        Msg m{};
        const bool any = pull(&m, 0, 0, 0, true, true, open_at < now_ms() + 1000 ? open_at : now_ms() + 1000);
        if (now_ms() >= open_at) {
            open_at = ~0ull;
            if (open_level < k.depth) {
                shut_menus(k, open_level + 1);
                open_sub(k, open_level, false);
            }
        }
        if (!any) {
            if (!window_of(k.owner)) break;
            continue;
        }
        const u32 e = m.message;
        if (e == WM_QUIT) {
            q.quit_code = static_cast<i32>(m.w);
            q.quits = true;
            break;
        }
        if (e == WM_KEYDOWN || e == WM_SYSKEYDOWN) {
            k.shows_marks = true;
            const u32 vk = static_cast<u32>(m.w);
            u32 letter = 0;
            if (to_letters(q, m)) {
                Hold hold;
                if (q.posted.count) {
                    letter = static_cast<u32>(q.posted[0].w);
                    q.posted.remove(0);
                }
            }
            if (letter > ' ') menu_letter(k, letter);
            else menu_key(k, vk);
            continue;
        }
        if (e >= WM_KEYDOWN && e <= WM_SYSCHAR) continue;
        const bool moves = e == WM_MOUSEMOVE || e == WM_NCMOUSEMOVE;
        const bool down = e == WM_LBUTTONDOWN || e == WM_NCLBUTTONDOWN || e == WM_RBUTTONDOWN || e == WM_LBUTTONDBLCLK || e == WM_NCLBUTTONDOWN + 2 || e == WM_RBUTTONDOWN - WM_MOUSEMOVE + WM_NCMOUSEMOVE;
        const bool up = e == WM_LBUTTONUP || e == WM_NCLBUTTONDOWN + 1 || (e == WM_RBUTTONUP && (k.flags & 2));
        if (moves || down || up) {
            u32 item = NO_ITEM;
            const u32 level = level_under(k, m.at, &item), bar = level == NO_ITEM ? bar_under(k, m.at) : NO_ITEM;
            if (level != NO_ITEM) {
                if (moves) armed = true;
                if (k.chosen[level] != item) {
                    k.chosen[level] = item;
                    menu_changed(k, level);
                    open_at = now_ms() + 220;
                    open_level = level;
                }
                if (down) {
                    armed = true;
                    open_sub(k, level, false);
                }
                if (up && armed && item != NO_ITEM) {
                    open_sub(k, level, false);
                    take_choice(k, level);
                }
                continue;
            }
            if (bar != NO_ITEM) {
                if (moves && bar != k.bar_chosen) {
                    if (k.open_bar) {
                        (void)open_from_bar(k, bar, false);
                    } else {
                        k.bar_chosen = bar;
                        redraw_menu_bar(k.bar);
                    }
                } else if (down) {
                    if (k.open_bar && bar == k.bar_chosen) k.done = true;
                    else if (open_from_bar(k, bar, false) && !k.depth) {
                        Hold hold;
                        const Window* w = window_of(k.bar);
                        if (const Item* t = w ? find_item(w->menu, bar, MF_BYPOSITION) : nullptr) {
                            k.result = t->id;
                            k.result_menu = w->menu;
                        }
                        k.done = true;
                    }
                }
                continue;
            }
            if (down) {
                k.done = true;
                Hold hold;
                if (e == WM_LBUTTONDOWN || e == WM_RBUTTONDOWN) (void)q.posted.push(m);
            }
            if (moves && k.depth && k.chosen[k.depth - 1] != NO_ITEM) {
                k.chosen[k.depth - 1] = NO_ITEM;
                menu_changed(k, k.depth - 1);
                open_at = ~0ull;
            }
            continue;
        }
        (void)to_letters(q, m);
        (void)give_out(m, true);
    }
    shut_menus(k, 0);
    g_track = before;
}

inline void track_menu_bar(uptr h, i32 index, u32 letter, Point at) {
    if (g_track) return;
    MenuTrack k{};
    k.owner = k.bar = h;
    k.bar_chosen = NO_ITEM;
    uptr menu = 0;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w || !w->menu_high) return;
        menu = w->menu;
    }
    if (index < 0) {
        k.bar_chosen = bar_under(k, at);
        if (k.bar_chosen == NO_ITEM) return;
    }
    (void)deliver(h, WM_ENTERMENULOOP, 0, 0);
    (void)deliver(h, WM_INITMENU, menu, 0);
    MenuTrack* const before = g_track;
    g_track = &k;
    if (index < 0) {
        const u32 item = k.bar_chosen;
        k.bar_chosen = NO_ITEM;
        if (open_from_bar(k, item, false) && !k.depth) {
            Hold hold;
            if (const Item* t = find_item(menu, item, MF_BYPOSITION)) {
                k.result = t->id;
                k.result_menu = menu;
            }
            k.done = true;
        }
    } else if (letter && letter != ' ') {
        k.shows_marks = true;
        menu_letter(k, letter);
        if (!k.depth) k.done = true;
    } else {
        k.shows_marks = true;
        k.bar_chosen = 0;
        redraw_menu_bar(h);
    }
    if (!k.done) track_loop(k);
    g_track = before;
    redraw_menu_bar(h);
    (void)deliver(h, WM_MENUSELECT, static_cast<uptr>(0xFFFFu) << 16, 0);
    (void)deliver(h, WM_EXITMENULOOP, 0, 0);
    if (k.result) (void)post_to(h, WM_COMMAND, k.result & 0xFFFF, 0);
}

inline uptr track_popup(uptr menu, u32 flags, Point at, uptr owner, const Rect* keep_clear) {
    if (g_track) return 0;
    MenuTrack k{};
    k.owner = owner;
    k.flags = flags;
    k.bar_chosen = NO_ITEM;
    if (!(flags & 0x80)) {
        (void)deliver(owner, WM_ENTERMENULOOP, 1, 0);
        (void)deliver(owner, WM_INITMENU, menu, 0);
    }
    ask_sizes(owner, menu);
    {
        Hold hold;
        Menu* m = menu_of(menu);
        if (!m) return static_cast<uptr>(fail(ERROR_NO_MENU));
        lay_popup(*m);
        if (flags & 4) at.x -= m->size.w / 2;
        else if (flags & 8) at.x -= m->size.w;
        if (flags & 0x10) at.y -= m->size.h / 2;
        else if (flags & 0x20) at.y -= m->size.h;
    }
    g_track = &k;
    const Rect from = keep_clear ? *keep_clear : Rect{ at.x, at.y, at.x, at.y };
    if (open_menu(k, menu, from, false, owner, false)) track_loop(k);
    g_track = nullptr;
    if (!(flags & 0x80)) {
        (void)deliver(owner, WM_MENUSELECT, static_cast<uptr>(0xFFFFu) << 16, 0);
        (void)deliver(owner, WM_EXITMENULOOP, 1, 0);
    }
    if (flags & 0x100) return k.result;
    if (k.result && !(flags & 0x80)) (void)post_to(owner, WM_COMMAND, k.result & 0xFFFF, 0);
    return 1;
}

inline Menu* new_menu(bool popup) {
    Menu* m = made<Menu>(MENU);
    if (m) m->popup = popup;
    return m;
}

inline const u8* read_menu(const u8* at, const u8* end, bool extended, Menu* into, u32 deep) {
    const auto half = [&]() {
        if (at + 2 > end) {
            at = nullptr;
            return 0u;
        }
        const u32 v = static_cast<u32>(at[0] | at[1] << 8);
        at += 2;
        return v;
    };
    const auto word = [&]() {
        const u32 low = half();
        return at ? low | half() << 16 : 0;
    };
    const auto text = [&](Item& t) {
        const u16* from = reinterpret_cast<const u16*>(at);
        while (at && half()) {}
        if (at) t.text = copy_text(from);
    };
    for (; deep < 10;) {
        Item t{};
        bool last = false, sub = false;
        if (!extended) {
            const u32 flags = half();
            if (!at) return nullptr;
            last = flags & 0x80;
            sub = flags & MF_POPUP;
            if (!sub) t.id = half();
            if (!at) return nullptr;
            t.state = flags & (MF_GRAYED | MF_DISABLED | MF_CHECKED);
            t.type = flags & (MF_MENUBARBREAK | MF_MENUBREAK | MF_OWNERDRAW | MFT_RIGHTJUSTIFY);
            text(t);
            if (!sub && !t.id && t.text && !t.text[0]) t.type |= MF_SEPARATOR;
        } else {
            t.type = word();
            if (at) t.state = word();
            if (at) t.id = word();
            const u32 flags = at ? half() : 0;
            if (!at) return nullptr;
            last = flags & 0x80;
            sub = flags & 1;
            text(t);
            if (at && (reinterpret_cast<uptr>(at) & 3)) at += 2;
            if (at && sub) (void)word();
        }
        if (!at) {
            give(t.text);
            return nullptr;
        }
        if (sub) {
            Menu* m = new_menu(true);
            if (!m) return nullptr;
            t.sub = m->self;
            at = read_menu(at, end, extended, m, deep + 1);
        }
        (void)into->items.push(t);
        if (!at || last) return at;
    }
    return nullptr;
}

inline uptr menu_from_bytes(const u8* data, u32 bytes) {
    if (bytes < 4) return 0;
    const u32 version = static_cast<u32>(data[0] | data[1] << 8), skip = static_cast<u32>(data[2] | data[3] << 8);
    Menu* m = version <= 1 && skip + 4 <= bytes && ((skip | reinterpret_cast<uptr>(data)) & 1) == 0 ? new_menu(false) : nullptr;
    if (!m) return 0;
    if (read_menu(data + 4 + skip, data + bytes, version == 1, m, 0)) return m->self;
    drop_menu(m);
    return 0;
}
inline bool load_menu_named(uptr module, const u16* name, uptr* out) {
    Hold hold;
    Leafed l;
    *out = find_numbered(module, RT_MENU, name, &l) ? menu_from_bytes(l.data, l.bytes) : 0;
    return *out != 0;
}

struct ItemFactsBase {
    u32 size, mask, type, state, id;
    uptr sub, marked, unmarked, data;
    void* text;
    u32 count;
    uptr bitmap;
};

inline bool set_item(Item& t, const ItemFactsBase& f, bool wide, bool fresh) {
    if (f.mask & MIIM_STATE) t.state = f.state;
    if (f.mask & MIIM_ID) t.id = f.id;
    if (f.mask & MIIM_SUBMENU) {
        if (Menu* m = menu_of(f.sub)) m->popup = true;
        t.sub = f.sub;
    }
    if (f.mask & MIIM_CHECKMARKS) {
        t.marks[0] = f.unmarked;
        t.marks[1] = f.marked;
    }
    if (f.mask & MIIM_DATA) t.data = f.data;
    if (f.mask & (MIIM_TYPE | MIIM_FTYPE)) t.type = f.type;
    if (f.mask & MIIM_BITMAP) t.bitmap = f.bitmap;
    if ((f.mask & MIIM_TYPE) && (f.type & MF_BITMAP)) t.bitmap = reinterpret_cast<uptr>(f.text);
    const bool worded = (f.mask & MIIM_STRING) || ((f.mask & MIIM_TYPE) && !(f.type & (MF_BITMAP | MF_SEPARATOR | MF_OWNERDRAW)));
    if (worded) {
        give(t.text);
        t.text = nullptr;
        if (f.text) t.text = wide ? copy_text(static_cast<const u16*>(f.text)) : copy_text(Wide(static_cast<const char*>(f.text)));
    }
    if (fresh && (f.mask & MIIM_STRING) == 0 && !(f.mask & (MIIM_TYPE | MIIM_FTYPE | MIIM_BITMAP)) && !t.text) t.type |= MF_SEPARATOR;
    return true;
}

inline void menu_was_changed(uptr menu) {
    for (Window* w = g_desk.first; w; w = w->next)
        if (w->menu == menu && w->menu_high && (w->style & WS_VISIBLE)) {
            const Frame f = frame_of(*w);
            const i32 high = menu_height(*w, w->rect.w() - f.left - f.right);
            if (high == w->menu_high) w->frame = true;
        }
    if (Menu* m = menu_of(menu)) m->measured = false;
}

inline bool put_item(uptr menu, uptr where, u32 flags, const Item& t) {
    Menu* m = menu_of(menu);
    if (!m) {
        set_last_error(ERROR_NO_MENU);
        return false;
    }
    u32 at = m->items.count;
    if (flags & MF_BYPOSITION) {
        if (where < at) at = static_cast<u32>(where);
    } else {
        Menu* in = nullptr;
        u32 index = 0;
        if (find_item(menu, where, 0, &in, &index)) {
            m = in;
            at = index;
        }
    }
    if (!m->items.insert(at, t)) return false;
    menu_was_changed(m->self);
    return true;
}

inline Item plain_item(u32 flags, uptr id, const void* text, bool wide) {
    Item t{};
    t.state = flags & (MF_GRAYED | MF_DISABLED | MF_CHECKED | MF_HILITE);
    t.type = flags & (MF_SEPARATOR | MF_BITMAP | MF_MENUBARBREAK | MF_MENUBREAK | MF_OWNERDRAW | MFT_RIGHTJUSTIFY);
    t.id = id;
    if (flags & MF_POPUP) {
        t.sub = id;
        if (Menu* m = menu_of(id)) m->popup = true;
    }
    if (flags & MF_OWNERDRAW) t.data = reinterpret_cast<uptr>(text);
    else if (flags & MF_BITMAP) t.bitmap = reinterpret_cast<uptr>(text);
    else if (!(flags & MF_SEPARATOR) && text) t.text = wide ? copy_text(static_cast<const u16*>(text)) : copy_text(Wide(static_cast<const char*>(text)));
    else if (!text && !(flags & MF_SEPARATOR)) t.type |= MF_SEPARATOR;
    return t;
}

}

namespace pehost::win32 {

using namespace gui;

#define W32(type) PEHOST_WINAPI inline type

W32(uptr) CreateMenu() { Hold hold; const Menu* m = new_menu(false); return m ? m->self : 0; }
W32(uptr) CreatePopupMenu() { Hold hold; const Menu* m = new_menu(true); return m ? m->self : 0; }
W32(i32) DestroyMenu(uptr h) {
    Hold hold;
    Menu* m = menu_of(h);
    if (!m) return fail(ERROR_NO_MENU);
    drop_menu(m);
    return 1;
}
W32(i32) IsMenu(uptr h) { Hold hold; return menu_of(h) != nullptr; }
W32(uptr) LoadMenuW(uptr module, const u16* name) {
    uptr m = 0;
    return load_menu_named(module, name, &m) ? m : static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
}
W32(uptr) LoadMenuA(uptr module, const char* name) { return LoadMenuW(module, Named(name)); }
W32(uptr) LoadMenuIndirectW(const u8* t) { Hold hold; return t ? menu_from_bytes(t, 0x10000) : 0; }
W32(uptr) LoadMenuIndirectA(const u8* t) { return LoadMenuIndirectW(t); }
W32(i32) AppendMenuW(uptr h, u32 flags, uptr id, const void* text) { Hold hold; return put_item(h, ~0u, MF_BYPOSITION, plain_item(flags, id, text, true)); }
W32(i32) AppendMenuA(uptr h, u32 flags, uptr id, const void* text) { Hold hold; return put_item(h, ~0u, MF_BYPOSITION, plain_item(flags, id, text, false)); }
W32(i32) InsertMenuW(uptr h, u32 at, u32 flags, uptr id, const void* text) { Hold hold; return put_item(h, at, flags, plain_item(flags, id, text, true)); }
W32(i32) InsertMenuA(uptr h, u32 at, u32 flags, uptr id, const void* text) { Hold hold; return put_item(h, at, flags, plain_item(flags, id, text, false)); }
inline i32 modify_item(uptr h, u32 at, u32 flags, uptr id, const void* text, bool wide) {
    Hold hold;
    Menu* m = nullptr;
    Item* t = find_item(h, at, flags, &m);
    if (!t) return fail(1456);
    Item other = plain_item(flags, id, text, wide);
    if (Menu* sub = t->sub && t->sub != other.sub ? menu_of(t->sub) : nullptr) drop_menu(sub);
    give(t->text);
    other.at = t->at;
    *t = other;
    menu_was_changed(m->self);
    return 1;
}
W32(i32) ModifyMenuW(uptr h, u32 at, u32 flags, uptr id, const void* text) { return modify_item(h, at, flags, id, text, true); }
W32(i32) ModifyMenuA(uptr h, u32 at, u32 flags, uptr id, const void* text) { return modify_item(h, at, flags, id, text, false); }
W32(i32) RemoveMenu(uptr h, u32 at, u32 flags) {
    Hold hold;
    Menu* m = nullptr;
    u32 i = 0;
    const Item* t = find_item(h, at, flags, &m, &i);
    if (!t) return fail(1456);
    give(t->text);
    m->items.remove(i);
    menu_was_changed(m->self);
    return 1;
}
W32(i32) DeleteMenu(uptr h, u32 at, u32 flags) {
    Hold hold;
    const Item* t = find_item(h, at, flags);
    const uptr sub = t ? t->sub : 0;
    const i32 r = RemoveMenu(h, at, flags);
    if (Menu* m = menu_of(sub)) drop_menu(m);
    return r;
}
W32(i32) GetMenuItemCount(uptr h) { Hold hold; const Menu* m = menu_of(h); return m ? static_cast<i32>(m->items.count) : fail(ERROR_NO_MENU) - 1; }
W32(u32) GetMenuItemID(uptr h, i32 at) {
    Hold hold;
    const Item* t = at < 0 ? nullptr : find_item(h, static_cast<uptr>(at), MF_BYPOSITION);
    return t && !t->sub ? static_cast<u32>(t->id) : NO_ITEM;
}
W32(uptr) GetSubMenu(uptr h, i32 at) { Hold hold; const Item* t = at < 0 ? nullptr : find_item(h, static_cast<uptr>(at), MF_BYPOSITION); return t ? t->sub : 0; }
W32(u32) GetMenuState(uptr h, u32 at, u32 flags) {
    Hold hold;
    const Item* t = find_item(h, at, flags);
    if (!t) return NO_ITEM;
    const u32 s = (t->state | t->type) & 0xFF;
    if (const Menu* m = menu_of(t->sub)) return s | MF_POPUP | m->items.count << 8;
    return s | (t->type & (MF_SEPARATOR | MF_OWNERDRAW | 0x200)) | (t->type & MF_SEPARATOR ? MF_GRAYED | MF_DISABLED : 0);
}
W32(u32) CheckMenuItem(uptr h, u32 at, u32 flags) {
    Hold hold;
    Menu* m = nullptr;
    Item* t = find_item(h, at, flags, &m);
    if (!t) return NO_ITEM;
    const u32 old = t->state & MF_CHECKED;
    t->state = (t->state & ~MF_CHECKED) | (flags & MF_CHECKED);
    return old;
}
W32(i32) EnableMenuItem(uptr h, u32 at, u32 flags) {
    Hold hold;
    Menu* m = nullptr;
    Item* t = find_item(h, at, flags, &m);
    if (!t) return -1;
    const u32 old = t->state & (MF_GRAYED | MF_DISABLED);
    t->state = (t->state & ~(MF_GRAYED | MF_DISABLED)) | (flags & (MF_GRAYED | MF_DISABLED));
    if (old != (t->state & (MF_GRAYED | MF_DISABLED))) menu_was_changed(m->self);
    return static_cast<i32>(old);
}
W32(i32) CheckMenuRadioItem(uptr h, u32 first, u32 last, u32 chosen, u32 flags) {
    Hold hold;
    bool any = false;
    for (u32 i = first; i <= last; ++i) {
        Item* t = find_item(h, i, flags);
        if (!t || (t->type & MF_SEPARATOR)) continue;
        any = any || i == chosen;
        t->state = i == chosen ? t->state | MF_CHECKED : t->state & ~MF_CHECKED;
        t->type = i == chosen ? t->type | MFT_RADIOCHECK : t->type & ~MFT_RADIOCHECK;
    }
    return any;
}
W32(i32) SetMenuDefaultItem(uptr h, u32 at, u32 by_position) {
    Hold hold;
    Menu* m = menu_of(h);
    if (!m) return fail(ERROR_NO_MENU);
    for (Item& t : m->items) t.state &= ~MF_DEFAULT;
    Item* t = at == NO_ITEM ? nullptr : find_item(h, at, by_position ? MF_BYPOSITION : 0);
    if (t) t->state |= MF_DEFAULT;
    return t || at == NO_ITEM;
}
W32(u32) GetMenuDefaultItem(uptr h, u32 by_position, u32) {
    Hold hold;
    const Menu* m = menu_of(h);
    for (u32 i = 0; m && i < m->items.count; ++i)
        if (m->items[i].state & MF_DEFAULT) return by_position ? i : static_cast<u32>(m->items[i].id);
    return NO_ITEM;
}
inline i32 item_facts(uptr h, u32 at, i32 by_position, ItemFactsBase* f, bool wide) {
    Hold hold;
    const Item* t = f ? find_item(h, at, by_position ? MF_BYPOSITION : 0) : nullptr;
    if (!t) return fail(1456);
    if (f->mask & MIIM_STATE) f->state = t->state;
    if (f->mask & MIIM_ID) f->id = static_cast<u32>(t->id);
    if (f->mask & MIIM_SUBMENU) f->sub = t->sub;
    if (f->mask & MIIM_CHECKMARKS) {
        f->unmarked = t->marks[0];
        f->marked = t->marks[1];
    }
    if (f->mask & MIIM_DATA) f->data = t->data;
    if (f->mask & (MIIM_TYPE | MIIM_FTYPE)) f->type = t->type;
    if ((f->mask & MIIM_BITMAP) && f->size >= sizeof(ItemFactsBase)) f->bitmap = t->bitmap;
    if (f->mask & (MIIM_STRING | MIIM_TYPE)) {
        const u32 n = length_of(t->text);
        if (!f->text || !f->count) {
            f->count = n;
            return 1;
        }
        if (wide) {
            (void)lstrcpynW(static_cast<u16*>(f->text), t->text ? t->text : static_cast<const u16*>(f->text), static_cast<i32>(f->count));
            if (!t->text) static_cast<u16*>(f->text)[0] = 0;
            f->count = length_of(static_cast<u16*>(f->text));
        } else {
            f->count = to_bytes(t->text, n, static_cast<char*>(f->text), f->count);
        }
    }
    return 1;
}
W32(i32) GetMenuItemInfoW(uptr h, u32 at, i32 by_position, ItemFactsBase* f) { return item_facts(h, at, by_position, f, true); }
W32(i32) GetMenuItemInfoA(uptr h, u32 at, i32 by_position, ItemFactsBase* f) { return item_facts(h, at, by_position, f, false); }
inline ItemFactsBase whole_facts(const ItemFactsBase& given) {
    ItemFactsBase f{};
    __builtin_memcpy(static_cast<void*>(&f), &given, given.size < sizeof(f) ? given.size : sizeof(f));
    return f;
}
inline i32 set_facts(uptr h, u32 at, i32 by_position, const ItemFactsBase* f, bool wide) {
    Hold hold;
    Menu* m = nullptr;
    Item* t = f ? find_item(h, at, by_position ? MF_BYPOSITION : 0, &m) : nullptr;
    if (!t) return fail(1456);
    (void)set_item(*t, whole_facts(*f), wide, false);
    menu_was_changed(m->self);
    return 1;
}
W32(i32) SetMenuItemInfoW(uptr h, u32 at, i32 by_position, const ItemFactsBase* f) { return set_facts(h, at, by_position, f, true); }
W32(i32) SetMenuItemInfoA(uptr h, u32 at, i32 by_position, const ItemFactsBase* f) { return set_facts(h, at, by_position, f, false); }
inline i32 insert_facts(uptr h, u32 at, i32 by_position, const ItemFactsBase* f, bool wide) {
    if (!f) return 0;
    Hold hold;
    Item t{};
    (void)set_item(t, whole_facts(*f), wide, true);
    return put_item(h, at, by_position ? MF_BYPOSITION : 0, t);
}
W32(i32) InsertMenuItemW(uptr h, u32 at, i32 by_position, const ItemFactsBase* f) { return insert_facts(h, at, by_position, f, true); }
W32(i32) InsertMenuItemA(uptr h, u32 at, i32 by_position, const ItemFactsBase* f) { return insert_facts(h, at, by_position, f, false); }
W32(i32) GetMenuStringW(uptr h, u32 at, u16* out, i32 room, u32 flags) {
    Hold hold;
    const Item* t = find_item(h, at, flags);
    if (!t || !t->text) return 0;
    if (!out || room <= 0) return static_cast<i32>(length_of(t->text));
    (void)lstrcpynW(out, t->text, room);
    return static_cast<i32>(length_of(out));
}
W32(i32) GetMenuStringA(uptr h, u32 at, char* out, i32 room, u32 flags) {
    Hold hold;
    const Item* t = find_item(h, at, flags);
    if (!t || !t->text) return 0;
    if (!out || room <= 0) return static_cast<i32>(length_of(t->text));
    return static_cast<i32>(to_bytes(t->text, length_of(t->text), out, static_cast<u32>(room)));
}
W32(i32) SetMenuItemBitmaps(uptr h, u32 at, u32 flags, uptr plain, uptr checked) {
    Hold hold;
    Item* t = find_item(h, at, flags);
    if (!t) return fail(1456);
    t->marks[0] = plain;
    t->marks[1] = checked;
    return 1;
}
struct MenuFacts {
    u32 size, mask, style, high;
    uptr back;
    u32 help;
    uptr data;
};
W32(i32) SetMenuInfo(uptr h, const MenuFacts* f) {
    Hold hold;
    Menu* m = menu_of(h);
    if (!m || !f) return 0;
    if (f->mask & 0x10) m->style = f->style;
    if (f->mask & 8) m->data = f->data;
    return 1;
}
W32(i32) GetMenuInfo(uptr h, MenuFacts* f) {
    Hold hold;
    const Menu* m = menu_of(h);
    if (!m || !f) return 0;
    if (f->mask & 0x10) f->style = m->style;
    if (f->mask & 8) f->data = m->data;
    return 1;
}
W32(i32) TrackPopupMenuEx(uptr h, u32 flags, i32 x, i32 y, uptr owner, const void* parts) {
    const Rect* clear = parts ? reinterpret_cast<const Rect*>(static_cast<const u8*>(parts) + 4) : nullptr;
    return static_cast<i32>(track_popup(h, flags, { x, y }, owner, clear));
}
W32(i32) TrackPopupMenu(uptr h, u32 flags, i32 x, i32 y, i32, uptr owner, const Rect*) { return static_cast<i32>(track_popup(h, flags, { x, y }, owner, nullptr)); }
W32(i32) EndMenu() {
    if (g_track) g_track->done = true;
    return 1;
}
W32(i32) GetMenuCheckMarkDimensions() { return px(15) | px(15) << 16; }

#undef W32

}
