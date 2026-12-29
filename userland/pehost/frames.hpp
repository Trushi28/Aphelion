#pragma once
#include "input.hpp"

namespace pehost::gui {

constexpr u32 SB_HORZ = 0, SB_VERT = 1, SB_CTL = 2, SB_BOTH = 3;
constexpr u32 SB_LINEUP = 0, SB_LINEDOWN = 1, SB_PAGEUP = 2, SB_PAGEDOWN = 3, SB_THUMBPOSITION = 4, SB_THUMBTRACK = 5, SB_TOP = 6, SB_BOTTOM = 7, SB_ENDSCROLL = 8;
constexpr uptr TRACK_TIMER = 0xFFF1;

struct ScrollInfo {
    u32 size, mask;
    i32 low, high;
    u32 page;
    i32 at, track;
};

struct BarShape {
    Rect all, first, last, track, thumb;
    bool stands, live;
};

inline i32 last_at(const Bar& b) { return most(b.low, b.high - most(b.page - 1, 0)); }

inline BarShape bar_shape(const Rect& r, bool stands, const Bar& b) {
    BarShape s{ r, r, r, r, {}, stands, false };
    const i32 whole_ = stands ? r.h() : r.w(), knob = least(bar_side(), whole_ / 2);
    const auto part = [&](i32 from, i32 to) { return stands ? Rect{ r.left, r.top + from, r.right, r.top + to } : Rect{ r.left + from, r.top, r.left + to, r.bottom }; };
    s.first = part(0, knob);
    s.last = part(whole_ - knob, whole_);
    s.track = part(knob, whole_ - knob);
    const i32 room = whole_ - 2 * knob;
    const i64 range = static_cast<i64>(b.high) - b.low + 1;
    const i32 steps = last_at(b) - b.low;
    s.live = steps > 0 && !(b.off_low && b.off_high);
    if (!s.live || room < px(8)) return s;
    const i32 length = within(b.page ? static_cast<i32>(static_cast<i64>(room) * b.page / range) : bar_side(), least(px(18), room), room);
    const i32 at = scaled(room - length, within(b.track, b.low, last_at(b)) - b.low, steps);
    s.thumb = part(knob + at, knob + at + length);
    return s;
}

inline void paint_bar(Dc& d, const BarShape& s, u32 pressed) {
    fill(d, s.all, theme(COLOR_FACE));
    const u32 ink = s.live ? 0x5A6275 : 0xB9BFCC;
    if (pressed == 1) fill(d, s.first, PRESSED);
    if (pressed == 2) fill(d, s.last, PRESSED);
    chevron(d, s.first, s.stands ? Way::Up : Way::Left, ink, px(7));
    chevron(d, s.last, s.stands ? Way::Down : Way::Right, ink, px(7));
    if (s.thumb.empty()) return;
    const Rect t = s.stands ? s.thumb.grown(-px(4), 0) : s.thumb.grown(0, -px(4));
    fill_round(d, t, px(5), pressed == 3 ? 0x7B859C : 0xAEB5C5);
}

inline Rect bar_rect(const Window& w, u32 which) {
    const Rect c = w.client;
    if (which == SB_VERT) return { c.right, c.top, c.right + bar_side(), c.bottom };
    return { c.left, c.bottom, c.right, c.bottom + bar_side() };
}

struct Pressed {
    uptr window;
    u32 which;
    u32 part;
};
inline constinit Pressed g_pressed{};

inline Dc* window_dc(Window& w, u32 flags) {
    Dc* d = make_dc(WINDOW_DC);
    if (!d) return nullptr;
    d->flags = flags;
    aim_dc(*d, w, flags & DC_WHOLE, flags & DC_CLIP_CHILDREN);
    return d;
}

struct Drawing {
    Dc* dc;
    explicit Drawing(Window& w, u32 flags) : dc(window_dc(w, flags)) {}
    Drawing(const Drawing&) = delete;
    Drawing& operator=(const Drawing&) = delete;
    ~Drawing() {
        if (dc) destroy(dc);
    }
    Point at(const Rect& r) const { return { r.left + dc->origin.x, r.top + dc->origin.y }; }
    Rect on(const Rect& r) const { return r.moved(dc->origin.x, dc->origin.y); }
};

inline void draw_window_bar(Window& w, u32 which) {
    if (!(w.style & (which == SB_VERT ? WS_VSCROLL : WS_HSCROLL))) return;
    Drawing g(w, DC_WHOLE);
    if (!g.dc) return;
    const bool mine = g_pressed.window == w.self && g_pressed.which == which;
    paint_bar(*g.dc, bar_shape(g.on(bar_rect(w, which)), which == SB_VERT, w.bars[which]), mine ? g_pressed.part : 0);
}

inline void paint_menu_bar(Window& w, Dc& d, const Rect& r);

inline void paint_frame(Window& w) {
    if (!w.top && !is_child(w)) return;
    Drawing g(w, DC_WHOLE);
    if (!g.dc) return;
    const Frame f = frame_of(w);
    const Rect all = { f.left, f.top, w.rect.w() - f.right, w.rect.h() - f.bottom };
    if (w.menu_high) paint_menu_bar(w, *g.dc, g.on({ all.left, all.top, all.right, all.top + w.menu_high }));
    const Frame e = edge_frame(w.style, w.ex, w.top && w.top->leaf);
    const Rect inner = { all.left, all.top + w.menu_high, all.right, all.bottom };
    if (e.left && inner.w() > 2 * e.left) {
        const Queue& q = *queue_of(w);
        const bool fills = is_child(w) && w.parent && w.rect.w() >= client_rect(*w.parent).w();
        const bool lit = q.focus == w.self && (w.ex & WS_EX_CLIENTEDGE) && !fills;
        const u32 line = lit ? ACCENT : LINE;
        const u32 blank = w.cls->background == COLOR_WINDOW + 1 || w.ex & WS_EX_CLIENTEDGE ? w.style & WS_DISABLED ? theme(COLOR_FACE) : 0xFFFFFF : theme(COLOR_FACE);
        const Rect r = g.on(inner);
        for (i32 i = 0; i < e.left; ++i) {
            const Rect k = r.grown(-i, -i);
            const u32 c = i == 0 || (lit && i == 1) ? line : blank;
            for (const Rect& s : { Rect{ k.left, k.top, k.right, k.top + 1 }, Rect{ k.left, k.bottom - 1, k.right, k.bottom }, Rect{ k.left, k.top, k.left + 1, k.bottom }, Rect{ k.right - 1, k.top, k.right, k.bottom } }) fill(*g.dc, s, c);
        }
        if (e.top > e.left) {
            const Rect bar = g.on({ inner.left + e.left, inner.top + e.left, inner.right - e.left, inner.top + e.top });
            fill(*g.dc, bar, theme(2));
            if (w.text) {
                (void)wear(*g.dc, g_kit.stock[17], &g.dc->s.palette);
                g.dc->s.palette = g_kit.stock[15];
                g.dc->s.back = TRANSPARENT;
                g.dc->s.ink = 0xFFFFFF;
                Rect at = { inner.left + e.left + px(6), inner.top + e.left, inner.right - e.left, inner.top + e.top };
                (void)draw_text(g.dc->self, w.text, -1, &at, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS, 8, 0, 0, nullptr);
            }
        }
    }
    const bool both = (w.style & (WS_VSCROLL | WS_HSCROLL)) == (WS_VSCROLL | WS_HSCROLL);
    for (const u32 which : { SB_HORZ, SB_VERT }) {
        if (!(w.style & (which == SB_VERT ? WS_VSCROLL : WS_HSCROLL))) continue;
        const bool mine = g_pressed.window == w.self && g_pressed.which == which;
        paint_bar(*g.dc, bar_shape(g.on(bar_rect(w, which)), which == SB_VERT, w.bars[which]), mine ? g_pressed.part : 0);
    }
    if (both) fill(*g.dc, g.on({ w.client.right, w.client.bottom, w.client.right + bar_side(), w.client.bottom + bar_side() }), theme(COLOR_FACE));
}

inline bool bar_place(uptr h, u32 which, BarShape* shape, Point* origin) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return false;
    const Point c = client_on_screen(*w);
    if (which == SB_CTL) {
        *shape = bar_shape(client_rect(*w), w->style & 1, w->bars[0]);
        *origin = c;
        return true;
    }
    *shape = bar_shape(bar_rect(*w, which), which == SB_VERT, w->bars[which]);
    *origin = { c.x - w->client.left, c.y - w->client.top };
    return true;
}

inline void repaint_bar(uptr h, u32 which) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return;
    if (which == SB_CTL) invalidate(*w, nullptr, false, false, false);
    else draw_window_bar(*w, which);
}

inline void track_bar(uptr h, u32 which, Point screen) {
    BarShape s;
    Point o;
    if (!bar_place(h, which, &s, &o)) return;
    Point p = { screen.x - o.x, screen.y - o.y };
    if (!s.live) return;
    const u32 part = s.first.holds(p.x, p.y) ? 1 : s.last.holds(p.x, p.y) ? 2 : s.thumb.holds(p.x, p.y) ? 3 : 0;
    const bool back = s.stands ? p.y < s.thumb.top : p.x < s.thumb.left;
    const u32 code = part == 1 ? SB_LINEUP : part == 2 ? SB_LINEDOWN : part == 3 ? SB_THUMBTRACK : back ? SB_PAGEUP : SB_PAGEDOWN;
    const i32 grab = s.stands ? p.y - s.thumb.top : p.x - s.thumb.left;
    Queue& q = my_queue();
    uptr to = h;
    iptr from = 0;
    i32 start = 0;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (which == SB_CTL) {
            to = w->parent ? w->parent->self : 0;
            from = static_cast<iptr>(h);
        }
        start = w->bars[which == SB_CTL ? 0 : which].at;
    }
    const u32 message = s.stands ? WM_VSCROLL : WM_HSCROLL;
    const auto tell = [&](u32 what, i32 at) { (void)deliver(to, message, static_cast<uptr>(what | static_cast<u32>(at & 0xFFFF) << 16), from); };
    g_pressed = { h, which, part };
    q.capture = h;
    repaint_bar(h, which);
    i32 now_at = start;
    if (part != 3) tell(code, 0);
    u64 next = now_ms() + 300;
    for (;;) {
        Msg m{};
        const bool any = pull(&m, 0, 0, 0, true, true, part == 3 ? now_ms() + 500 : next);
        if (q.capture != h) break;
        if (any && m.message == WM_LBUTTONUP) break;
        if (any && m.message == WM_QUIT) {
            q.quits = true;
            break;
        }
        if (any && m.message == WM_MOUSEMOVE) {
            if (!bar_place(h, which, &s, &o)) break;
            p = { m.at.x - o.x, m.at.y - o.y };
            if (part != 3) continue;
            i32 want = start;
            {
                Hold hold;
                Window* w = window_of(h);
                if (!w) break;
                Bar& b = w->bars[which == SB_CTL ? 0 : which];
                const i32 room = s.stands ? s.track.h() - s.thumb.h() : s.track.w() - s.thumb.w();
                const i32 at = (s.stands ? p.y - s.track.top : p.x - s.track.left) - grab;
                const Rect wide = s.track.grown(s.stands ? px(150) : px(50), s.stands ? px(50) : px(150));
                want = wide.holds(p.x, p.y) ? b.low + scaled(within(at, 0, room), last_at(b) - b.low, most(room, 1)) : start;
                b.track = want;
            }
            if (want == now_at) continue;
            now_at = want;
            repaint_bar(h, which);
            tell(SB_THUMBTRACK, want);
            continue;
        }
        if (any && (m.message < WM_MOUSEMOVE || m.message > WM_MOUSEHWHEEL) && (m.message < WM_KEYDOWN || m.message > WM_SYSCHAR)) {
            (void)give_out(m, true);
            continue;
        }
        if (part != 3 && now_ms() >= next) {
            next = now_ms() + 45;
            if (!bar_place(h, which, &s, &o)) break;
            const bool over = part == 1 ? s.first.holds(p.x, p.y) : part == 2 ? s.last.holds(p.x, p.y) : s.track.holds(p.x, p.y) && !s.thumb.holds(p.x, p.y) && (s.stands ? p.y < s.thumb.top : p.x < s.thumb.left) == back;
            if (over) tell(code, 0);
        }
    }
    if (part == 3) {
        {
            Hold hold;
            if (Window* w = window_of(h)) w->bars[which == SB_CTL ? 0 : which].track = w->bars[which == SB_CTL ? 0 : which].at;
        }
        tell(SB_THUMBPOSITION, now_at);
    }
    tell(SB_ENDSCROLL, 0);
    g_pressed = {};
    if (q.capture == h) {
        q.capture = 0;
        (void)deliver(h, WM_CAPTURECHANGED, 0, 0);
    }
    repaint_bar(h, which);
}

inline i32 set_bar(uptr h, u32 which, const ScrollInfo& s, bool redraw) {
    bool refit = false;
    i32 at = 0;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w || which > SB_CTL) return 0;
        Bar& b = w->bars[which == SB_CTL ? 0 : which];
        b.set = true;
        if (s.mask & 1) {
            b.low = s.low;
            b.high = most(s.high, s.low);
        }
        if (s.mask & 2) b.page = static_cast<i32>(s.page < 0x7FFFFFFF ? s.page : 0x7FFFFFFF);
        b.page = static_cast<i32>(within(b.page, 0, whole(static_cast<i64>(b.high) - b.low + 1)));
        if (s.mask & 4) b.at = s.at;
        b.at = within(b.at, b.low, last_at(b));
        if (!(g_pressed.window == h && g_pressed.which == which && g_pressed.part == 3)) b.track = b.at;
        at = b.at;
        if (which != SB_CTL && (s.mask & 3)) {
            const bool needed = last_at(b) > b.low;
            const u32 bit = which == SB_VERT ? WS_VSCROLL : WS_HSCROLL;
            if (s.mask & 8) {
                b.off_low = b.off_high = !needed;
                refit = !(w->style & bit);
                w->style |= bit;
            } else {
                b.off_low = b.off_high = false;
                refit = needed != ((w->style & bit) != 0);
                w->style = needed ? w->style | bit : w->style & ~bit;
            }
        }
    }
    if (refit) (void)place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    else if (redraw) repaint_bar(h, which);
    return at;
}

inline bool get_bar(uptr h, u32 which, ScrollInfo* s) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !s || which > SB_CTL) return false;
    const Bar& b = w->bars[which == SB_CTL ? 0 : which];
    if (s->mask & 1) {
        s->low = b.low;
        s->high = b.high;
    }
    if (s->mask & 2) s->page = static_cast<u32>(b.page);
    if (s->mask & 4) s->at = b.at;
    if (s->mask & 16) s->track = b.track;
    return s->mask != 0;
}

inline void track_menu_bar(uptr h, i32 index, u32 letter, Point at);
inline bool load_menu_named(uptr module, const u16* name, uptr* out);

inline iptr hit_frame(const Window& w, Point screen) {
    const Rect r = window_on_screen(w);
    const i32 x = screen.x - r.left, y = screen.y - r.top;
    if (w.client.holds(x, y)) return HTCLIENT;
    if ((w.style & WS_VSCROLL) && bar_rect(w, SB_VERT).holds(x, y)) return HTVSCROLL;
    if ((w.style & WS_HSCROLL) && bar_rect(w, SB_HORZ).holds(x, y)) return HTHSCROLL;
    const Frame f = frame_of(w);
    if (w.menu_high && Rect{ f.left, f.top, w.rect.w() - f.right, f.top + w.menu_high }.holds(x, y)) return HTMENU;
    return HTBORDER;
}

inline uptr class_brush(const Window& w) {
    const uptr b = w.cls->background;
    return b > 0 && b <= SYSTEM_COLOURS ? g_kit.system[b - 1] : b;
}

inline iptr set_text(uptr h, const u16* text) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return 0;
    give(w->text);
    w->text = copy_text(text);
    if (w->top && !w->top->leaf) {
        char title[MOST_TITLE * 3 + 4] = {};
        const u32 n = length_of(w->text);
        (void)to_bytes(w->text ? w->text : reinterpret_cast<const u16*>(title), n > MOST_TITLE ? MOST_TITLE : n, title, sizeof(title));
        name_pane(w->top->pane, title);
    }
    return 1;
}

inline iptr read_text(uptr h, u32 room, u16* out) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !out || !room) return 0;
    out[0] = 0;
    if (w->text) (void)win32::lstrcpynW(out, w->text, static_cast<i32>(room));
    return static_cast<iptr>(length_of(out));
}

struct PaintFacts {
    uptr dc;
    i32 erase;
    Rect box;
    i32 more[2];
    u8 rest[32];
};
static_assert(sizeof(PaintFacts) == (sizeof(void*) == 8 ? 72 : 64));

inline uptr begin_paint(uptr h, PaintFacts* p) {
    bool frame = false, erase = false;
    *p = {};
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return 0;
        frame = w->frame;
        w->frame = false;
    }
    if (frame) (void)deliver(h, WM_NCPAINT, 1, 0);
    uptr dc = 0;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return 0;
        Dc* d = dc_of(w->own_dc);
        if (d) aim_dc(*d, *w, false, w->style & WS_CLIPCHILDREN);
        else d = window_dc(*w, w->style & WS_CLIPCHILDREN ? DC_CLIP_CHILDREN : 0);
        if (!d) return 0;
        Brief<Region> part;
        part.swap(w->update);
        const Rect box = part.box();
        part.move(d->origin.x, d->origin.y);
        (void)mix(d->visible, d->visible, part, Mix::And);
        d->stale = true;
        erase = w->erase;
        w->erase = false;
        dc = d->self;
        p->dc = dc;
        p->box = d->visible.empty() ? Rect{} : box;
    }
    if (erase) p->erase = !deliver(h, WM_ERASEBKGND, dc, 0);
    return dc;
}

inline void erase_now(uptr h) {
    bool frame = false;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w || !shown(*w) || !w->erase || w->update.empty()) return;
        frame = w->frame;
        w->frame = false;
    }
    if (frame) (void)deliver(h, WM_NCPAINT, 1, 0);
    uptr dc = 0;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w || !w->erase) return;
        Dc* d = window_dc(*w, w->style & WS_CLIPCHILDREN ? DC_CLIP_CHILDREN : 0);
        if (!d) return;
        Brief<Region> part;
        (void)part.copy(w->update);
        part.move(d->origin.x, d->origin.y);
        (void)mix(d->visible, d->visible, part, Mix::And);
        d->stale = true;
        dc = d->self;
    }
    const bool done = deliver(h, WM_ERASEBKGND, dc, 0) != 0;
    Hold hold;
    if (Dc* d = dc_of(dc)) destroy(d);
    if (Window* w = window_of(h); w && done) w->erase = false;
}

inline void end_paint(uptr h, const PaintFacts& p) {
    Hold hold;
    const Window* w = window_of(h);
    Dc* d = dc_of(p.dc);
    if (!d || d->kind != WINDOW_DC) return;
    if (w && w->own_dc == p.dc) aim_dc(*d, *const_cast<Window*>(w), false, w->style & WS_CLIPCHILDREN);
    else destroy(d);
}

inline void context_menu(uptr h, Point at) { (void)deliver(h, WM_CONTEXTMENU, h, pair_of(at.x, at.y)); }

}

namespace pehost::win32 {
PEHOST_WINAPI inline i32 DestroyWindow(uptr h);
PEHOST_WINAPI inline i32 ShowWindow(uptr h, i32 how);
PEHOST_WINAPI inline i32 InvalidateRect(uptr h, const Rect* r, i32 erase);
}

namespace pehost::gui {

inline iptr def_proc(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_NCCREATE: return 1;
        case WM_NCCALCSIZE: {
            Hold hold;
            const Window* w = window_of(h);
            if (w && lp) {
                Rect* r = reinterpret_cast<Rect*>(lp);
                *r = default_client(*w, *r);
            }
            return 0;
        }
        case WM_NCPAINT: {
            Hold hold;
            if (Window* w = window_of(h)) paint_frame(*w);
            return 0;
        }
        case WM_NCACTIVATE: return 1;
        case WM_NCHITTEST: {
            Hold hold;
            const Window* w = window_of(h);
            return w ? hit_frame(*w, { low_of(lp), high_of(lp) }) : HTNOWHERE;
        }
        case WM_ERASEBKGND: {
            Hold hold;
            const Window* w = window_of(h);
            Dc* d = dc_of(wp);
            if (!w || !d || !w->cls->background) return 0;
            const Region& part = live(*d);
            const Rect b = part.box();
            paint_rect(*d, b, brush_ink(*d, class_brush(*w)), 0xF0);
            return 1;
        }
        case WM_PAINT: {
            PaintFacts p;
            if (begin_paint(h, &p)) end_paint(h, p);
            return 0;
        }
        case WM_SETTEXT: return set_text(h, reinterpret_cast<const u16*>(lp));
        case WM_GETTEXT: return read_text(h, static_cast<u32>(wp), reinterpret_cast<u16*>(lp));
        case WM_GETTEXTLENGTH: {
            Hold hold;
            const Window* w = window_of(h);
            return w ? static_cast<iptr>(length_of(w->text)) : 0;
        }
        case WM_CLOSE: {
            (void)win32::DestroyWindow(h);
            return 0;
        }
        case WM_SETREDRAW: {
            Hold hold;
            Window* w = window_of(h);
            if (!w) return 0;
            w->silent = !wp;
            renew_dcs(top_of(*w));
            return 0;
        }
        case WM_SETCURSOR: {
            uptr up = 0, cursor = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                if (!w) return 0;
                up = is_child(*w) && w->parent ? w->parent->self : 0;
                cursor = w->cls->cursor;
            }
            if (up && deliver(up, WM_SETCURSOR, wp, lp)) return 1;
            Queue& q = my_queue();
            if (low_of(lp) != HTCLIENT) {
                Hold hold;
                q.cursor = load_icon(0, numbered(32512), true, usual_side(false), true);
            } else if (cursor) {
                q.cursor = cursor;
            } else {
                return 0;
            }
            apply_cursor(q);
            return 1;
        }
        case WM_MOUSEACTIVATE: {
            uptr up = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                up = w && is_child(*w) && w->parent ? w->parent->self : 0;
            }
            const iptr r = up ? deliver(up, WM_MOUSEACTIVATE, wp, lp) : 0;
            return r ? r : 1;
        }
        case WM_ACTIVATE: {
            bool may = false;
            {
                Hold hold;
                const Window* w = window_of(h);
                may = (wp & 0xFFFF) && w && !(w->style & WS_MINIMIZE);
            }
            if (may) set_focus(my_queue(), h);
            return 0;
        }
        case WM_WINDOWPOSCHANGING: {
            Place* p = reinterpret_cast<Place*>(lp);
            bool clamps = false;
            {
                Hold hold;
                const Window* w = window_of(h);
                clamps = w && !(p->flags & SWP_NOSIZE) && !is_child(*w) && (w->style & (WS_THICKFRAME | WS_CAPTION));
            }
            if (clamps) {
                const MinMax m = limits_of(h);
                p->w = most(p->w, m.least_track.x);
                p->h = most(p->h, m.least_track.y);
                if (m.most_track.x) p->w = least(p->w, most(m.most_track.x, m.least_track.x));
                if (m.most_track.y) p->h = least(p->h, most(m.most_track.y, m.least_track.y));
            }
            return 0;
        }
        case WM_WINDOWPOSCHANGED: {
            const Place& p = *reinterpret_cast<const Place*>(lp);
            i32 x = 0, y = 0, w_ = 0, h_ = 0;
            u32 how = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                if (!w) return 0;
                const Point o = is_child(*w) ? Point{ w->rect.left + w->client.left, w->rect.top + w->client.top } : client_on_screen(*w);
                x = o.x;
                y = o.y;
                w_ = w->client.w();
                h_ = w->client.h();
                how = w->zoomed ? 2 : 0;
            }
            if (!(p.flags & SWP_NOCLIENTMOVE)) (void)deliver(h, WM_MOVE, 0, pair_of(x, y));
            if (!(p.flags & SWP_NOCLIENTSIZE)) (void)deliver(h, WM_SIZE, how, pair_of(w_, h_));
            return 0;
        }
        case WM_NCMOUSEMOVE: return 0;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDOWN + 2: {
            const Point at = { low_of(lp), high_of(lp) };
            if (wp == static_cast<uptr>(HTVSCROLL)) track_bar(h, SB_VERT, at);
            else if (wp == static_cast<uptr>(HTHSCROLL)) track_bar(h, SB_HORZ, at);
            else if (wp == static_cast<uptr>(HTMENU)) track_menu_bar(h, -1, 0, at);
            return 0;
        }
        case WM_RBUTTONUP: {
            Point at = { low_of(lp), high_of(lp) };
            {
                Hold hold;
                const Window* w = window_of(h);
                if (!w) return 0;
                const Point o = client_on_screen(*w);
                at = { at.x + o.x, at.y + o.y };
            }
            context_menu(h, at);
            return 0;
        }
        case WM_NCRBUTTONUP: context_menu(h, { low_of(lp), high_of(lp) }); return 0;
        case WM_CONTEXTMENU:
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL: {
            uptr up = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                up = w && is_child(*w) && w->parent ? w->parent->self : 0;
            }
            return up ? deliver(up, message, wp, lp) : 0;
        }
        case WM_SYSCOMMAND:
            switch (wp & 0xFFF0) {
                case 0xF060: (void)deliver(h, WM_CLOSE, 0, 0); break;
                case 0xF020: (void)win32::ShowWindow(h, 6); break;
                case 0xF030: (void)win32::ShowWindow(h, 3); break;
                case 0xF120: (void)win32::ShowWindow(h, 9); break;
                case 0xF100: track_menu_bar(h, 0, static_cast<u32>(lp), {}); break;
                default: break;
            }
            return 0;
        case WM_SYSKEYDOWN: {
            Queue& q = my_queue();
            q.last_hit = wp == VK_MENU || (wp == VK_F10 && !is_down(q, VK_SHIFT)) ? h : 0;
            if (wp == VK_F4) (void)post_to(h, WM_SYSCOMMAND, 0xF060, 0);
            if (wp == VK_F10 && is_down(q, VK_SHIFT)) (void)deliver(h, WM_CONTEXTMENU, h, -1);
            return 0;
        }
        case WM_KEYDOWN:
            if (wp == VK_APPS) (void)deliver(h, WM_CONTEXTMENU, h, -1);
            if (wp == VK_F1) {
                const struct {
                    u32 size;
                    i32 kind, id;
                    uptr window, context;
                    Point at;
                } help{ sizeof(void*) == 8 ? 40u : 28u, 1, 0, h, 0, my_queue().pointer };
                (void)deliver(h, WM_HELP, 0, reinterpret_cast<iptr>(&help));
            }
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP: {
            Queue& q = my_queue();
            const bool alone = q.last_hit && (wp == VK_MENU || wp == VK_F10);
            q.last_hit = 0;
            if (!alone) return 0;
            uptr top = 0;
            {
                Hold hold;
                Window* w = window_of(h);
                top = w && top_of(*w).menu ? top_of(*w).self : 0;
            }
            if (top) (void)deliver(top, WM_SYSCOMMAND, 0xF100, 0);
            return 0;
        }
        case WM_SYSCHAR: {
            my_queue().last_hit = 0;
            if (wp == VK_RETURN || wp == VK_ESCAPE) return 0;
            uptr top = 0;
            {
                Hold hold;
                Window* w = window_of(h);
                top = w && top_of(*w).menu ? top_of(*w).self : 0;
            }
            if (top) (void)deliver(top, WM_SYSCOMMAND, 0xF100, static_cast<iptr>(wp));
            return 0;
        }
        case WM_CTLCOLORMSGBOX: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORBTN: case WM_CTLCOLORDLG: case WM_CTLCOLORSTATIC: case WM_CTLCOLORSCROLLBAR: {
            const bool field = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX;
            (void)win32::SetTextColor(wp, win32::GetSysColor(COLOR_WINDOWTEXT));
            (void)win32::SetBkColor(wp, win32::GetSysColor(field ? COLOR_WINDOW : COLOR_FACE));
            return static_cast<iptr>(win32::GetSysColorBrush(field ? COLOR_WINDOW : COLOR_FACE));
        }
        case WM_GETICON: {
            Hold hold;
            const Window* w = window_of(h);
            return w ? static_cast<iptr>(w->icons[wp == 1 ? 1 : 0]) : 0;
        }
        case WM_SETICON: {
            Hold hold;
            Window* w = window_of(h);
            if (!w) return 0;
            uptr& slot = w->icons[wp == 1 ? 1 : 0];
            const uptr old = slot;
            slot = static_cast<uptr>(lp);
            return static_cast<iptr>(old);
        }
        case WM_PRINT:
            if (lp & 8) (void)deliver(h, WM_ERASEBKGND, wp, 0);
            if (lp & 4) (void)deliver(h, WM_PRINTCLIENT, wp, lp);
            return 0;
        case WM_QUERYOPEN: case WM_QUERYENDSESSION: return 1;
        case WM_NOTIFYFORMAT: return 2;
        case WM_VKEYTOITEM: case WM_CHARTOITEM: return -1;
        case WM_HELP: {
            uptr up = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                up = w && is_child(*w) && w->parent ? w->parent->self : 0;
            }
            return up ? deliver(up, message, wp, lp) : 0;
        }
        default: return 0;
    }
}

}
