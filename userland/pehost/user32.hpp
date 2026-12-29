#pragma once
#include "menus.hpp"

namespace pehost::gui {

struct ClassFacts {
    u32 style;
    Proc proc;
    i32 class_extra, window_extra;
    uptr module, icon, cursor, background;
    const void *menu, *name;
};
struct ClassFactsEx {
    u32 size;
    u32 style;
    Proc proc;
    i32 class_extra, window_extra;
    uptr module, icon, cursor, background;
    const void *menu, *name;
    uptr small_icon;
};

struct Hooked {
    i32 kind;
    uptr proc;
    u64 thread;
    uptr self;
};
inline constinit List<Hooked> g_hooks{};
inline uptr g_next_hook = 0x5000;
inline uptr g_hook_running;

constexpr i32 WH_MSGFILTER = -1, WH_KEYBOARD = 2, WH_GETMESSAGE = 3, WH_CALLWNDPROC = 4, WH_CBT = 5, WH_MOUSE = 7, WH_LAST_KNOWN = 14;

inline iptr run_hooks(i32 kind, uptr after, i32 code, uptr w, iptr l) {
    Hooked h{};
    {
        Hold hold;
        const u64 me = win32::GetCurrentThreadId();
        bool past = after == 0;
        for (u32 i = g_hooks.count; i-- > 0;) {
            const Hooked& k = g_hooks[i];
            if (k.self == after) {
                past = true;
                if (!kind) kind = k.kind;
                continue;
            }
            if (!past || k.kind != kind || (k.thread && k.thread != me)) continue;
            h = k;
            break;
        }
    }
    if (!h.proc) return 0;
    const uptr before = g_hook_running;
    g_hook_running = h.self;
    const iptr r = reinterpret_cast<iptr(PEHOST_WINAPI*)(i32, uptr, iptr)>(h.proc)(code, w, l);
    g_hook_running = before;
    return r;
}
inline bool hooked(i32 kind) {
    for (const Hooked& h : g_hooks)
        if (h.kind == kind) return true;
    return false;
}

inline u32 word_number(const u16* name) {
    Hold hold;
    for (u32 i = 0; i < g_desk.word_count; ++i)
        if (same_folded(g_desk.words[i].name, name)) return g_desk.words[i].number;
    if (g_desk.word_count >= 256 || !name || !*name) return 0;
    g_desk.words[g_desk.word_count] = { copy_text(name), 0xC000 + g_desk.word_count };
    return g_desk.words[g_desk.word_count++].number;
}

inline Class* add_class(const ClassFactsEx& f, bool wide, bool ours) {
    const bool numbered_ = is_number(f.name);
    Class* c = static_cast<Class*>(take(sizeof(Class)));
    if (!c) return nullptr;
    __builtin_memset(static_cast<void*>(c), 0, sizeof(Class));
    c->style = f.style;
    c->proc = f.proc;
    c->wide = wide;
    c->ours = ours;
    c->class_extra = within(f.class_extra, 0, 4096);
    c->window_extra = within(f.window_extra, 0, 4096);
    c->module = f.module;
    c->icon = f.icon;
    c->small_icon = f.small_icon;
    c->cursor = f.cursor;
    c->background = f.background;
    c->menu = is_number(f.menu) ? const_cast<u16*>(static_cast<const u16*>(f.menu)) : wide ? copy_text(static_cast<const u16*>(f.menu)) : copy_text(Wide(static_cast<const char*>(f.menu)));
    if (numbered_) {
        c->atom = static_cast<u16>(number_of(f.name));
        u16 hash[8] = { '#', 0 };
        u32 n = 1;
        for (u32 d = 10000, any = 0; d; d /= 10)
            if (const u32 v = c->atom / d % 10; v || any || d == 1) {
                hash[n++] = static_cast<u16>('0' + v);
                any = 1;
            }
        hash[n] = 0;
        c->name = copy_text(hash);
    } else {
        c->name = wide ? copy_text(static_cast<const u16*>(f.name)) : copy_text(Wide(static_cast<const char*>(f.name)));
        if (!g_desk.next_atom) g_desk.next_atom = 0xC100;
        c->atom = static_cast<u16>(g_desk.next_atom++);
    }
    c->extra = static_cast<u8*>(take(static_cast<u64>(c->class_extra) + 8));
    if (c->extra) __builtin_memset(c->extra, 0, static_cast<usize>(c->class_extra) + 8);
    if (!c->name || !c->extra || !g_desk.classes.push(c)) return nullptr;
    return c;
}

inline void add_own(const char* name, u32 number, Proc proc, u32 style, uptr cursor, uptr background, i32 extra = 0) {
    const Wide text(name);
    ClassFactsEx f{};
    f.style = style | CS_GLOBALCLASS;
    f.proc = proc;
    f.window_extra = extra;
    f.cursor = load_icon(0, numbered(static_cast<u32>(cursor)), true, usual_side(false), true);
    f.background = background;
    f.name = number ? static_cast<const void*>(numbered(number)) : static_cast<const void*>(text.at);
    (void)add_class(f, true, true);
}

inline void add_controls();
inline void add_tools();
inline void free_control(Window& w);

PEHOST_WINAPI inline iptr desktop_proc(uptr h, u32 message, uptr wp, iptr lp) { return def_proc(h, message, wp, lp); }

inline void free_window(Window& w);

inline void pause_shows() {
    const Queue& q = g_desk.queues[my_index()];
    if (q.used && q.windows) show_all(my_index());
}
inline void end_windows() {
    const i32 index = my_index();
    if (!g_desk.queues[index].used || g_desk.queues[index].thread != win32::GetCurrentThreadId()) return;
    Hold hold;
    for (Window* w = g_desk.first; w;) {
        Window* const next = w->next;
        if (w->queue == index) {
            while (w->child) {
                Window* c = w->child;
                while (c->child) c = c->child;
                free_window(*c);
            }
            free_window(*w);
        }
        w = next;
    }
    g_desk.queues[index].used = false;
}

inline void wake_desk() {
    if (g_desk.ready) return;
    Hold hold;
    if (g_desk.ready) return;
    g_desk.ready = true;
    g_desktop.pause = &pause_shows;
    g_desktop.thread_ends = &end_windows;
    prepare_kit();
    take_look();
    add_own("#32768", 32768, menu_proc, 0x20000, 32512, 0);
    add_own("Message", 0, desktop_proc, 0, 32512, 0);
    add_controls();
    add_tools();
}

inline void forget_window(Queue& q, uptr h) {
    for (u32 i = 0; i < q.timers.count;)
        if (q.timers[i].window == h) q.timers.remove(i);
        else ++i;
    for (u32 i = 0; i < q.posted.count;)
        if (q.posted[i].window == h) q.posted.remove(i);
        else ++i;
    for (u32 i = 0; i < q.input.count;)
        if (q.input[i].window == h) q.input.remove(i);
        else ++i;
    for (uptr* slot : { &q.focus, &q.active, &q.capture, &q.pointer_in, &q.last_hit, &q.menu_owner, &q.last_click.window })
        if (*slot == h) *slot = 0;
    if (q.track.window == h) q.track = {};
    if (q.caret.window == h) q.caret = {};
}

inline void free_window(Window& w) {
    const uptr h = w.self;
    Queue& q = *queue_of(w);
    forget_window(q, h);
    if (g_desk.foreground == h) g_desk.foreground = 0;
    unlink_window(w);
    for (u32 i = 0; i < g_things.items.count; ++i) {
        Thing* t = g_things.items[i];
        if (t && t->kind == WINDOW_DC && static_cast<Dc*>(t)->window == h) destroy(t);
    }
    if (w.top) {
        close_pane(w.top->pane);
        give_pixels(w.top->pixels, w.top->bytes, w.top->mapped);
        give(w.top);
        w.top = nullptr;
    }
    if (!is_child(w))
        if (Menu* m = menu_of(w.menu)) drop_menu(m);
    free_control(w);
    for (Prop& p : w.props) give(p.name);
    w.props.drop();
    w.update.drop();
    give(w.text);
    give(w.extra);
    if (w.cls->windows) --w.cls->windows;
    if (q.windows) --q.windows;
    g_things.remove(&w);
    give(&w);
}

inline void end_window(uptr h) {
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w || w->dying) return;
        w->dying = true;
    }
    (void)call_window(h, WM_DESTROY, 0, 0);
    for (;;) {
        uptr next = 0;
        {
            Hold hold;
            const Window* w = window_of(h);
            if (!w) return;
            for (const Window* c = w->child; c && !next; c = c->next)
                if (!c->dying) next = c->self;
        }
        if (!next) break;
        end_window(next);
    }
    (void)call_window(h, WM_NCDESTROY, 0, 0);
    Hold hold;
    if (Window* w = window_of(h)) {
        while (w->child) free_window(*w->child);
        free_window(*w);
    }
}

inline void size_told(uptr h) {
    i32 x = 0, y = 0, cx = 0, cy = 0;
    u32 how = 0;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return;
        w->made = true;
        const Point o = is_child(*w) ? Point{ w->rect.left + w->client.left, w->rect.top + w->client.top } : client_on_screen(*w);
        x = o.x;
        y = o.y;
        cx = w->client.w();
        cy = w->client.h();
        how = w->zoomed ? 2 : 0;
    }
    (void)call_window(h, WM_SIZE, how, pair_of(cx, cy));
    (void)call_window(h, WM_MOVE, 0, pair_of(x, y));
}

struct CreateFacts {
    Creation* what;
    uptr after;
};

inline uptr make_window(u32 ex, const u16* cls, const u16* text, u32 style, i32 x, i32 y, i32 w, i32 h, uptr parent, uptr menu, uptr module, void* parameter) {
    wake_desk();
    Queue& q = my_queue();
    uptr self = 0;
    Creation c{ parameter, module, menu, parent, h, w, y, x, style, text, cls, ex };
    bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
    {
        Hold hold;
        Class* k = class_named(cls, module);
        if (!k) return static_cast<uptr>(fail(ERROR_NO_CLASS));
        const bool message_only = parent == static_cast<uptr>(-3);
        if (message_only) parent = 0;
        Window* up = window_of(parent);
        if (child && !up) return static_cast<uptr>(fail(parent ? ERROR_NO_WINDOW : 1406));
        if (parent && !up) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
        if (!child) {
            if (!(style & WS_POPUP)) style |= WS_CAPTION;
            style |= WS_CLIPSIBLINGS;
            if (style & (WS_THICKFRAME | WS_DLGFRAME)) ex |= WS_EX_WINDOWEDGE;
        }
        const bool leaf = !child && is_leafy(style, ex, up != nullptr);
        if (w == CW_USEDEFAULT) {
            w = child || (style & WS_POPUP) ? 0 : least(g_screen.w * 3 / 4, px(1000));
            h = child || (style & WS_POPUP) ? 0 : least(g_screen.h * 3 / 4, px(640));
        } else if (h == CW_USEDEFAULT) {
            h = 0;
        }
        if (x == CW_USEDEFAULT) {
            x = y = child || (style & WS_POPUP) ? 0 : px(60) + g_desk.cascade++ % 8 * px(26);
        } else if (y == CW_USEDEFAULT) {
            y = 0;
        }
        w = within(w, 0, MOST_SIDE);
        h = within(h, 0, MOST_SIDE);
        c = Creation{ parameter, module, menu, parent, h, w, y, x, style, text, cls, ex };
        Window* n = made<Window>(WINDOW);
        if (!n) return static_cast<uptr>(fail(ERROR_NO_MEMORY));
        n->cls = k;
        n->proc = k->proc;
        n->wide = k->wide;
        n->style = style & ~(WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZE);
        n->ex = ex;
        n->module = module;
        n->queue = my_index();
        n->parent = child ? up : nullptr;
        n->owner = child || !up ? nullptr : &top_of(*up);
        n->rect = { x, y, x + w, y + h };
        n->client = { 0, 0, w, h };
        n->normal = n->rect;
        n->extra = static_cast<u8*>(take(static_cast<u64>(k->window_extra) + 8));
        if (n->extra) __builtin_memset(n->extra, 0, static_cast<usize>(k->window_extra) + 8);
        if (child) n->menu = menu;
        else {
            n->menu = menu;
            if (!menu && k->menu) (void)load_menu_named(k->module, k->menu, &n->menu);
            n->top = new_top(leaf);
            if (!n->top) return static_cast<uptr>(fail(ERROR_NO_MEMORY));
        }
        ++k->windows;
        ++q.windows;
        link_window(*n, nullptr, child);
        self = n->self;
        if (k->style & CS_OWNDC)
            if (const Dc* d = window_dc(*n, 0)) n->own_dc = d->self;
    }
    if (hooked(WH_CBT)) {
        CreateFacts f{ &c, 0 };
        if (run_hooks(WH_CBT, 0, 3, self, reinterpret_cast<iptr>(&f))) {
            Hold hold;
            if (Window* n = window_of(self)) free_window(*n);
            return 0;
        }
    }
    if (!child && (style & (WS_THICKFRAME | WS_CAPTION))) {
        const MinMax m = limits_of(self);
        Hold hold;
        if (Window* n = window_of(self)) {
            const i32 cw = most(n->rect.w(), m.least_track.x), ch = most(n->rect.h(), m.least_track.y);
            n->rect.right = n->rect.left + (m.most_track.x ? least(cw, most(m.most_track.x, m.least_track.x)) : cw);
            n->rect.bottom = n->rect.top + (m.most_track.y ? least(ch, most(m.most_track.y, m.least_track.y)) : ch);
        }
    }
    if (!call_window(self, WM_NCCREATE, 0, reinterpret_cast<iptr>(&c), true)) {
        Hold hold;
        if (Window* n = window_of(self)) free_window(*n);
        return 0;
    }
    {
        Hold hold;
        Window* n = window_of(self);
        if (!n) return 0;
        if (!n->text && text && !is_number(text)) (void)set_text(self, text);
    }
    find_client(self, false);
    if (call_window(self, WM_CREATE, 0, reinterpret_cast<iptr>(&c), true) == -1) {
        end_window(self);
        return 0;
    }
    bool tells = false;
    {
        Hold hold;
        const Window* n = window_of(self);
        if (!n) return 0;
        tells = child && !(ex & 4);
    }
    if (child || (style & WS_POPUP)) size_told(self);
    if (tells) (void)deliver(parent, WM_PARENTNOTIFY, WM_CREATE | (menu & 0xFFFF) << 16, static_cast<iptr>(self));
    if (style & WS_VISIBLE) (void)win32::ShowWindow(self, style & WS_MAXIMIZE ? 3 : 5);
    Hold hold;
    return window_of(self) ? self : 0;
}
inline void show_soon(uptr surface) {
    Hold hold;
    Window* w = window_of(surface);
    if (!w || !w->top) return;
    if (!w->top->pane.ours) (void)hear_all(*queue_of(*w), w->queue);
    if (now_ms() >= w->top->shown_at + 8) (void)show(*w);
}

inline void paint_now(uptr h, bool deep) {
    for (u32 turns = 0; turns < 512; ++turns) {
        uptr next = 0;
        {
            Hold hold;
            Window* w = window_of(h);
            if (!w || !shown(*w)) return;
            if (wants_paint(*w)) next = h;
            else if (deep)
                if (const Window* p = next_to_paint(w->child, w->queue, true)) next = p->self;
        }
        if (!next) return;
        (void)deliver(next, WM_PAINT, 0, 0);
        Hold hold;
        if (Window* w = window_of(next)) {
            w->frame = false;
            if (!w->update.empty()) validate(*w, nullptr, false);
        }
    }
}

inline Pane* front_pane() {
    for (Window* w = g_desk.first; w; w = w->next)
        if (w->top && w->top->pane.talk && !w->top->leaf && w->top->pane.front) return &w->top->pane;
    return nullptr;
}

inline iptr read_long(const Window& w, i32 at, u32 bytes, bool wide_proc) {
    switch (at) {
        case -4: (void)wide_proc; return reinterpret_cast<iptr>(w.proc);
        case -6: return static_cast<iptr>(w.module);
        case -8: return static_cast<iptr>(w.parent ? w.parent->self : w.owner ? w.owner->self : 0);
        case -12: return static_cast<iptr>(is_child(w) ? w.menu : 0);
        case -16: return static_cast<iptr>(static_cast<i32>(w.style));
        case -20: return static_cast<iptr>(static_cast<i32>(w.ex));
        case -21: return static_cast<iptr>(w.user);
        default: break;
    }
    if (at < 0 || static_cast<u32>(at) + bytes > static_cast<u32>(w.cls->window_extra)) return fail(1413);
    iptr v = 0;
    __builtin_memcpy(&v, w.extra + at, bytes);
    return bytes == 4 ? static_cast<iptr>(static_cast<i32>(v)) : v;
}

struct StylePair {
    u32 before, after;
};

inline iptr write_long(uptr h, i32 at, iptr v, u32 bytes, bool wide) {
    if (at == -16 || at == -20) {
        StylePair s{};
        {
            Hold hold;
            const Window* w = window_of(h);
            if (!w) return fail(ERROR_NO_WINDOW);
            s = { at == -16 ? w->style : w->ex, static_cast<u32>(v) };
        }
        (void)deliver(h, WM_STYLECHANGING, static_cast<uptr>(static_cast<iptr>(at)), reinterpret_cast<iptr>(&s));
        {
            Hold hold;
            Window* w = window_of(h);
            if (!w) return 0;
            const bool was = w->style & WS_VISIBLE;
            (at == -16 ? w->style : w->ex) = s.after;
            if (at == -16 && !is_child(*w) != (w->top != nullptr)) w->style ^= WS_CHILD | (w->style & WS_POPUP);
            if (at == -16 && was != ((w->style & WS_VISIBLE) != 0)) {
                if (is_child(*w)) {
                    if (w->parent) invalidate_rect(*w->parent, &w->rect, true, true);
                } else {
                    w->style = was ? w->style | WS_VISIBLE : w->style & ~WS_VISIBLE;
                }
                renew_dcs(top_of(*w));
            }
        }
        (void)deliver(h, WM_STYLECHANGED, static_cast<uptr>(static_cast<iptr>(at)), reinterpret_cast<iptr>(&s));
        return static_cast<iptr>(static_cast<i32>(s.before));
    }
    Hold hold;
    Window* w = window_of(h);
    if (!w) return fail(ERROR_NO_WINDOW);
    const iptr old = read_long(*w, at, bytes, wide);
    switch (at) {
        case -4:
            w->proc = reinterpret_cast<Proc>(v);
            w->wide = is_builtin(w->proc) || wide;
            return old;
        case -6: w->module = static_cast<uptr>(v); return old;
        case -8: w->owner = window_of(static_cast<uptr>(v)); return old;
        case -12: w->menu = static_cast<uptr>(v); return old;
        case -21: w->user = static_cast<uptr>(v); return old;
        default: break;
    }
    if (at >= 0 && static_cast<u32>(at) + bytes <= static_cast<u32>(w->cls->window_extra)) __builtin_memcpy(w->extra + at, &v, bytes);
    return old;
}

struct MonitorFacts {
    u32 size;
    Rect all, work;
    u32 flags;
};

inline i32 metric(i32 which) {
    switch (which) {
        case 0: case 16: case 78: return g_screen.w;
        case 1: case 79: return g_screen.h;
        case 17: return g_screen.h - px(23);
        case 2: case 3: case 9: case 10: case 20: case 21: return bar_side();
        case 4: return px(23);
        case 5: case 6: return 1;
        case 7: case 8: return px(3);
        case 11: case 12: case 13: case 14: return px(32);
        case 15: return px(20);
        case 19: case 23: case 43: return which == 43 ? 3 : which == 19 ? 1 : 0;
        case 28: case 34: return px(136);
        case 29: case 35: return px(39);
        case 30: case 31: return px(22);
        case 32: case 33: return px(4);
        case 36: case 37: case 68: case 69: return 4;
        case 38: case 39: return px(75);
        case 45: case 46: return 2;
        case 47: return px(160);
        case 48: return px(31);
        case 49: case 50: return px(16);
        case 51: return px(17);
        case 52: case 53: return px(22);
        case 54: case 55: return px(19);
        case 57: return px(160);
        case 58: return px(31);
        case 59: case 60: return g_screen.w + px(16);
        case 61: return g_screen.w + px(16);
        case 62: return g_screen.h + px(16);
        case 71: case 72: return px(15);
        case 75: return 1;
        case 80: case 81: return 1;
        case 91: return 3;
        case 92: return px(4);
        default: return 0;
    }
}

inline Rect framed(Rect r, u32 style, bool menu, u32 ex) {
    if (!(style & (WS_CHILD | WS_POPUP))) style |= WS_CAPTION;
    Frame f = outer_frame(style & ~WS_CHILD, ex, false);
    if (ex & WS_EX_CLIENTEDGE) f = { f.left + 2, f.top + 2, f.right + 2, f.bottom + 2 };
    return { r.left - f.left, r.top - f.top - (menu ? px(20) : 0), r.right + f.right, r.bottom + f.bottom };
}

inline bool scroll_part(Window& w, i32 dx, i32 dy, const Rect* what, const Rect* clip, Region* bare, u32 flags) {
    Rect all = client_rect(w);
    if (what) all = all.common(*what);
    Rect limit = client_rect(w);
    if (clip) limit = limit.common(*clip);
    (void)bare->set(limit.common(all.around(all.moved(dx, dy))));
    if (clip && what) (void)keep(*bare, *clip);
    Drawing g(w, flags & 1 ? 0 : w.style & WS_CLIPCHILDREN ? DC_CLIP_CHILDREN : 0);
    if (!g.dc) return false;
    const Region& seen_ = live(*g.dc);
    Brief<Region> from;
    (void)from.copy(seen_);
    (void)keep(from, g.on(all));
    from.move(dx, dy);
    Brief<Region> to;
    (void)mix(to, from, seen_, Mix::And);
    (void)keep(to, g.on(limit));
    if (!to.empty()) {
        (void)g.dc->visible.copy(to);
        g.dc->stale = true;
        const Rect box = to.box();
        const Blit s{ &g.dc->board, box.left - dx, box.top - dy, box.w(), box.h(), false, 0, 0xFFFFFF };
        (void)blit(*g.dc, box.left, box.top, box.w(), box.h(), s, COPY, Ink{});
    }
    to.move(-g.dc->origin.x, -g.dc->origin.y);
    if (!w.update.empty()) {
        Brief<Region> late;
        (void)late.copy(w.update);
        (void)keep(late, all);
        late.move(dx, dy);
        (void)keep(late, limit);
        (void)mix(w.update, w.update, late, Mix::Or);
    }
    (void)mix(*bare, *bare, to, Mix::Less);
    return true;
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

inline u16 enroll(const ClassFactsEx& f, bool wide) {
    wake_desk();
    Hold hold;
    if (!f.name || !f.proc) return static_cast<u16>(fail(ERROR_BAD_ARGUMENT));
    const Wide text(wide || is_number(f.name) ? nullptr : static_cast<const char*>(f.name));
    const u16* name = wide || is_number(f.name) ? static_cast<const u16*>(f.name) : text.at;
    const Class* old = class_named(name, f.module);
    if (old && !old->ours && old->module == f.module) return static_cast<u16>(fail(ERROR_CLASS_EXISTS));
    const Class* c = add_class(f, wide, false);
    return c ? c->atom : 0;
}
inline ClassFactsEx extended(const ClassFacts& f) { return { sizeof(ClassFactsEx), f.style, f.proc, f.class_extra, f.window_extra, f.module, f.icon, f.cursor, f.background, f.menu, f.name, 0 }; }
W32(u16) RegisterClassW(const ClassFacts* f) { return f ? enroll(extended(*f), true) : 0; }
W32(u16) RegisterClassA(const ClassFacts* f) { return f ? enroll(extended(*f), false) : 0; }
W32(u16) RegisterClassExW(const ClassFactsEx* f) { return f && f->size == sizeof(*f) ? enroll(*f, true) : static_cast<u16>(fail(ERROR_BAD_ARGUMENT)); }
W32(u16) RegisterClassExA(const ClassFactsEx* f) { return f && f->size == sizeof(*f) ? enroll(*f, false) : static_cast<u16>(fail(ERROR_BAD_ARGUMENT)); }
W32(i32) UnregisterClassW(const u16* name, uptr module) {
    Hold hold;
    Class* c = class_named(name, module);
    if (!c || c->ours) return fail(ERROR_NO_CLASS);
    if (c->windows) return fail(ERROR_CLASS_USED);
    for (u32 i = 0; i < g_desk.classes.count; ++i)
        if (g_desk.classes[i] == c) g_desk.classes.remove(i--);
    if (!is_number(c->menu)) give(c->menu);
    give(c->name);
    give(c->extra);
    give(c);
    return 1;
}
W32(i32) UnregisterClassA(const char* name, uptr module) { return UnregisterClassW(Named(name), module); }
inline i32 class_facts(uptr module, const u16* name, ClassFactsEx* f, bool wide) {
    wake_desk();
    Hold hold;
    const Class* c = class_named(name, module);
    if (!c || (!c->ours && c->module != module && !(c->style & CS_GLOBALCLASS))) return fail(ERROR_NO_CLASS);
    *f = { f->size, c->style, c->proc, c->class_extra, c->window_extra, c->ours ? 0 : c->module, c->icon, c->cursor, c->background, is_number(c->menu) || wide ? c->menu : nullptr, name, c->small_icon };
    return c->atom;
}
W32(i32) GetClassInfoExW(uptr module, const u16* name, ClassFactsEx* f) { return f ? class_facts(module, name, f, true) : 0; }
W32(i32) GetClassInfoExA(uptr module, const char* name, ClassFactsEx* f) {
    const i32 r = f ? class_facts(module, Named(name), f, false) : 0;
    if (r) f->name = name;
    return r;
}
inline i32 short_facts(uptr module, const u16* name, ClassFacts* f, bool wide) {
    ClassFactsEx e{};
    const i32 r = f ? class_facts(module, name, &e, wide) : 0;
    if (r) *f = { e.style, e.proc, e.class_extra, e.window_extra, e.module, e.icon, e.cursor, e.background, e.menu, e.name };
    return r;
}
W32(i32) GetClassInfoW(uptr module, const u16* name, ClassFacts* f) { return short_facts(module, name, f, true); }
W32(i32) GetClassInfoA(uptr module, const char* name, ClassFacts* f) {
    const i32 r = short_facts(module, Named(name), f, false);
    if (r) f->name = name;
    return r;
}
W32(i32) GetClassNameW(uptr h, u16* out, i32 room) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !out || room <= 0) return fail(ERROR_NO_WINDOW);
    (void)lstrcpynW(out, w->cls->name, room);
    return static_cast<i32>(length_of(out));
}
W32(i32) GetClassNameA(uptr h, char* out, i32 room) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !out || room <= 0) return fail(ERROR_NO_WINDOW);
    return static_cast<i32>(to_bytes(w->cls->name, length_of(w->cls->name), out, static_cast<u32>(room)));
}
W32(u32) RealGetWindowClassW(uptr h, u16* out, u32 room) { return static_cast<u32>(GetClassNameW(h, out, static_cast<i32>(room))); }

inline uptr class_long(uptr h, i32 at, bool set, uptr v, u32 bytes) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
    Class& c = *w->cls;
    const auto swap_word = [&](uptr& slot) {
        const uptr old = slot;
        if (set) slot = v;
        return old;
    };
    const auto swap_number = [&](i32 now) { return static_cast<uptr>(static_cast<iptr>(now)); };
    switch (at) {
        case -10: return swap_word(c.background);
        case -12: return swap_word(c.cursor);
        case -14: return swap_word(c.icon);
        case -34: return swap_word(c.small_icon);
        case -16: return swap_word(c.module);
        case -18: return swap_number(c.window_extra);
        case -20: return swap_number(c.class_extra);
        case -26: {
            const u32 old = c.style;
            if (set) c.style = static_cast<u32>(v);
            return old;
        }
        case -32: return c.atom;
        case -24: {
            const uptr old = reinterpret_cast<uptr>(c.proc);
            if (set) c.proc = reinterpret_cast<Proc>(v);
            return old;
        }
        case -8: return reinterpret_cast<uptr>(c.menu);
        default: break;
    }
    if (at < 0 || static_cast<u32>(at) + bytes > static_cast<u32>(c.class_extra)) return static_cast<uptr>(fail(1413));
    uptr old = 0;
    __builtin_memcpy(&old, c.extra + at, bytes);
    if (set) __builtin_memcpy(c.extra + at, &v, bytes);
    return old;
}
W32(uptr) GetClassLongPtrW(uptr h, i32 at) { return class_long(h, at, false, 0, sizeof(uptr)); }
W32(uptr) GetClassLongPtrA(uptr h, i32 at) { return class_long(h, at, false, 0, sizeof(uptr)); }
W32(u32) GetClassLongW(uptr h, i32 at) { return static_cast<u32>(class_long(h, at, false, 0, 4)); }
W32(u32) GetClassLongA(uptr h, i32 at) { return static_cast<u32>(class_long(h, at, false, 0, 4)); }
W32(uptr) SetClassLongPtrW(uptr h, i32 at, uptr v) { return class_long(h, at, true, v, sizeof(uptr)); }
W32(uptr) SetClassLongPtrA(uptr h, i32 at, uptr v) { return class_long(h, at, true, v, sizeof(uptr)); }
W32(u32) SetClassLongW(uptr h, i32 at, u32 v) { return static_cast<u32>(class_long(h, at, true, v, 4)); }
W32(u32) SetClassLongA(uptr h, i32 at, u32 v) { return static_cast<u32>(class_long(h, at, true, v, 4)); }
W32(u16) GetClassWord(uptr h, i32 at) { return static_cast<u16>(class_long(h, at, false, 0, 2)); }

W32(uptr) CreateWindowExW(u32 ex, const u16* cls, const u16* text, u32 style, i32 x, i32 y, i32 w, i32 h, uptr parent, uptr menu, uptr module, void* parameter) {
    return make_window(ex, cls, text, style, x, y, w, h, parent, menu, module, parameter);
}
W32(uptr) CreateWindowExA(u32 ex, const char* cls, const char* text, u32 style, i32 x, i32 y, i32 w, i32 h, uptr parent, uptr menu, uptr module, void* parameter) {
    const Named name(cls);
    const Named title(text);
    return make_window(ex, name, title, style, x, y, w, h, parent, menu, module, parameter);
}

W32(i32) DestroyWindow(uptr h) {
    bool child = false;
    uptr up = 0, id = 0;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        if (w->queue != my_index()) return fail(5);
        if (w->dying) return 0;
        child = is_child(*w);
        up = child && w->parent && !(w->ex & 4) ? w->parent->self : 0;
        id = w->menu;
    }
    if (hooked(WH_CBT) && run_hooks(WH_CBT, 0, 4, h, 0)) return 0;
    if (up) (void)deliver(up, WM_PARENTNOTIFY, WM_DESTROY | (id & 0xFFFF) << 16, static_cast<iptr>(h));
    if (!child)
        for (;;) {
            uptr owned = 0;
            {
                Hold hold;
                const Window* w = window_of(h);
                if (!w) return 1;
                for (const Window* o = g_desk.first; o && !owned; o = o->next)
                    if (o->owner == w && !o->dying && o->queue == w->queue) owned = o->self;
            }
            if (!owned) break;
            if (!DestroyWindow(owned)) break;
        }
    bool visible_ = false;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return 1;
        visible_ = w->style & WS_VISIBLE;
    }
    if (visible_) (void)place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    lose_window(my_queue(), h);
    end_window(h);
    return 1;
}

W32(i32) ShowWindow(uptr h, i32 how) {
    bool was = false, told = true, child = false;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        was = w->style & WS_VISIBLE;
        told = w->made;
        child = is_child(*w);
        if (how == 3 && !child) {
            if (!w->zoomed) w->normal = w->rect;
            w->zoomed = true;
            w->style |= WS_MAXIMIZE;
        } else if ((how == 1 || how == 9) && w->zoomed) {
            w->zoomed = false;
            w->style &= ~WS_MAXIMIZE;
        } else if (how != 0 && was && (how == 5 || how == 8 || how == 4)) {
            return 1;
        }
    }
    if (how == 2 || how == 6 || how == 7 || how == 11) return was;
    const bool shows_ = how != 0;
    if (shows_ != was) (void)deliver(h, WM_SHOWWINDOW, shows_, 0);
    u32 flags = SWP_NOSIZE | SWP_NOMOVE | (shows_ ? SWP_SHOWWINDOW : SWP_HIDEWINDOW | (my_queue().active == h ? 0 : SWP_NOZORDER | SWP_NOACTIVATE));
    if (how == 4 || how == 8 || child) flags |= SWP_NOACTIVATE | SWP_NOZORDER;
    Rect to{};
    if (!child && (how == 3 || how == 1 || how == 9)) {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return was;
        const Rect want = how == 3 ? Rect{ -px(8), -px(8), g_screen.w + px(8), g_screen.h + px(8) } : w->normal;
        if (how == 3 || (w->normal.w() != w->rect.w() && !told ? false : w->normal.w() && how == 9)) {
            to = want;
            flags &= ~(SWP_NOSIZE | SWP_NOMOVE);
        }
    }
    (void)place_window(h, 0, to.left, to.top, to.w(), to.h(), flags);
    if (shows_ && !told && !child) size_told(h);
    return was;
}
W32(i32) ShowWindowAsync(uptr h, i32 how) { return ShowWindow(h, how); }
W32(i32) ShowOwnedPopups(uptr, i32) { return 1; }
W32(i32) CloseWindow(uptr h) { Hold hold; return window_of(h) != nullptr; }
W32(i32) OpenIcon(uptr h) { return ShowWindow(h, 9), 1; }
W32(i32) AnimateWindow(uptr h, u32, u32 flags) {
    (void)ShowWindow(h, flags & 0x10000 ? 0 : 5);
    return 1;
}

W32(i32) SetWindowPos(uptr h, uptr after, i32 x, i32 y, i32 cx, i32 cy, u32 flags) { return place_window(h, static_cast<uptr>(static_cast<iptr>(static_cast<i32>(after))), x, y, cx, cy, flags & 0x67FF); }
W32(i32) MoveWindow(uptr h, i32 x, i32 y, i32 cx, i32 cy, i32 redraw) { return place_window(h, 0, x, y, cx, cy, SWP_NOZORDER | SWP_NOACTIVATE | (redraw ? 0 : SWP_NOREDRAW)); }

struct Deferred : Thing {
    List<Place> places;
};
W32(uptr) BeginDeferWindowPos(i32) {
    Hold hold;
    const Deferred* d = made<Deferred>(DEFER);
    return d ? d->self : 0;
}
W32(uptr) DeferWindowPos(uptr handle, uptr h, uptr after, i32 x, i32 y, i32 cx, i32 cy, u32 flags) {
    Hold hold;
    Deferred* d = thing<Deferred>(handle, DEFER);
    return d && d->places.push({ h, after, x, y, cx, cy, flags }) ? handle : 0;
}
W32(i32) EndDeferWindowPos(uptr handle) {
    List<Place> all{};
    {
        Hold hold;
        Deferred* d = thing<Deferred>(handle, DEFER);
        if (!d) return fail(ERROR_BAD_HANDLE);
        all.swap(d->places);
        g_things.remove(d);
        give(d);
    }
    for (const Place& p : all) (void)SetWindowPos(p.window, p.after, p.x, p.y, p.w, p.h, p.flags);
    Hold hold;
    all.drop();
    return 1;
}

W32(i32) GetWindowRect(uptr h, Rect* r) {
    Hold hold;
    const Window* w = window_of(h);
    if (h == 0x10010 && r) {
        *r = { 0, 0, g_screen.w, g_screen.h };
        return 1;
    }
    if (!w || !r) return fail(ERROR_NO_WINDOW);
    *r = window_on_screen(*w);
    return 1;
}
W32(i32) GetClientRect(uptr h, Rect* r) {
    Hold hold;
    const Window* w = window_of(h);
    if (h == 0x10010 && r) {
        *r = { 0, 0, g_screen.w, g_screen.h };
        return 1;
    }
    if (!w || !r) return fail(ERROR_NO_WINDOW);
    *r = client_rect(*w);
    return 1;
}
W32(i32) AdjustWindowRectEx(Rect* r, u32 style, i32 menu, u32 ex) { return r ? (*r = framed(*r, style, menu != 0, ex), 1) : 0; }
W32(i32) AdjustWindowRect(Rect* r, u32 style, i32 menu) { return AdjustWindowRectEx(r, style, menu, 0); }
W32(i32) AdjustWindowRectExForDpi(Rect* r, u32 style, i32 menu, u32 ex, u32) { return AdjustWindowRectEx(r, style, menu, ex); }
W32(i32) ClientToScreen(uptr h, Point* p) {
    Hold hold;
    const Window* w = window_of(h);
    if (!p || (!w && h != 0x10010)) return fail(ERROR_NO_WINDOW);
    if (!w) return 1;
    const Point o = client_on_screen(*w);
    *p = { p->x + o.x, p->y + o.y };
    return 1;
}
W32(i32) ScreenToClient(uptr h, Point* p) {
    Hold hold;
    const Window* w = window_of(h);
    if (!p || (!w && h != 0x10010)) return fail(ERROR_NO_WINDOW);
    if (!w) return 1;
    const Point o = client_on_screen(*w);
    *p = { p->x - o.x, p->y - o.y };
    return 1;
}
W32(i32) MapWindowPoints(uptr from, uptr to, Point* p, u32 count) {
    Hold hold;
    const Window *a = window_of(from), *b = window_of(to);
    const Point x = a ? client_on_screen(*a) : Point{}, y = b ? client_on_screen(*b) : Point{};
    const i32 dx = x.x - y.x, dy = x.y - y.y;
    for (u32 i = 0; p && i < count; ++i) p[i] = { p[i].x + dx, p[i].y + dy };
    return static_cast<i32>(pair_of(dx, dy));
}

W32(i32) SetWindowTextW(uptr h, const u16* t) { return static_cast<i32>(deliver(h, WM_SETTEXT, 0, reinterpret_cast<iptr>(t ? t : lit(u"")))); }
W32(i32) SetWindowTextA(uptr h, const char* t) { return static_cast<i32>(deliver(h, WM_SETTEXT, 0, reinterpret_cast<iptr>(t ? t : ""), false)); }
W32(i32) GetWindowTextW(uptr h, u16* out, i32 room) {
    if (!out || room <= 0) return 0;
    out[0] = 0;
    return static_cast<i32>(deliver(h, WM_GETTEXT, static_cast<uptr>(room), reinterpret_cast<iptr>(out)));
}
W32(i32) GetWindowTextA(uptr h, char* out, i32 room) {
    if (!out || room <= 0) return 0;
    out[0] = 0;
    return static_cast<i32>(deliver(h, WM_GETTEXT, static_cast<uptr>(room), reinterpret_cast<iptr>(out), false));
}
W32(i32) InternalGetWindowText(uptr h, u16* out, i32 room) { return static_cast<i32>(read_text(h, static_cast<u32>(room), out)); }
W32(i32) GetWindowTextLengthW(uptr h) { return static_cast<i32>(deliver(h, WM_GETTEXTLENGTH, 0, 0)); }
W32(i32) GetWindowTextLengthA(uptr h) { return static_cast<i32>(deliver(h, WM_GETTEXTLENGTH, 0, 0, false)); }

W32(i32) IsWindow(uptr h) { Hold hold; return window_of(h) != nullptr; }
W32(i32) IsWindowUnicode(uptr h) { Hold hold; const Window* w = window_of(h); return w && w->wide; }
W32(i32) IsWindowVisible(uptr h) { Hold hold; const Window* w = window_of(h); return w && shown(*w); }
W32(i32) IsWindowEnabled(uptr h) { Hold hold; const Window* w = window_of(h); return w && !(w->style & WS_DISABLED); }
W32(i32) IsIconic(uptr) { return 0; }
W32(i32) IsZoomed(uptr h) { Hold hold; const Window* w = window_of(h); return w && w->zoomed; }
W32(i32) IsHungAppWindow(uptr) { return 0; }
W32(i32) IsChild(uptr parent, uptr h) {
    Hold hold;
    const Window *p = window_of(parent), *w = window_of(h);
    return p && w && w != p && grows_in(p, w);
}
W32(uptr) SetFocus(uptr h) {
    Queue& q = my_queue();
    const uptr old = q.focus;
    uptr top = 0;
    if (h) {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
        if (!enabled(*w) || w->queue != my_index()) return 0;
        top = top_of(*w).self;
    }
    if (top && q.active != top) activate(q, top, 1);
    set_focus(q, h);
    return old;
}
W32(i32) EnableWindow(uptr h, i32 on) {
    bool was_off = false;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        was_off = w->style & WS_DISABLED;
        if (was_off == !on) return was_off;
    }
    if (!on) {
        (void)deliver(h, WM_CANCELMODE, 0, 0);
        Queue& q = my_queue();
        if (q.focus == h) set_focus(q, 0);
    }
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return 0;
        w->style = on ? w->style & ~WS_DISABLED : w->style | WS_DISABLED;
    }
    (void)deliver(h, WM_ENABLE, on != 0, 0);
    return was_off;
}
W32(uptr) GetFocus() { return my_queue().focus; }
W32(uptr) GetActiveWindow() { return my_queue().active; }
W32(uptr) SetActiveWindow(uptr h) {
    Queue& q = my_queue();
    const uptr old = q.active;
    activate(q, h, 1);
    return old;
}
W32(uptr) GetForegroundWindow() { return g_desk.foreground; }
W32(i32) SetForegroundWindow(uptr h) {
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return 0;
        if (w->queue != my_index()) return 1;
    }
    activate(my_queue(), h, 1);
    return 1;
}
W32(i32) BringWindowToTop(uptr h) { return SetWindowPos(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE); }
W32(void) SwitchToThisWindow(uptr h, i32) { (void)SetForegroundWindow(h); }
W32(i32) AllowSetForegroundWindow(u32) { return 1; }
W32(i32) LockSetForegroundWindow(u32) { return 1; }

W32(uptr) GetCapture() { return my_queue().capture; }
W32(uptr) SetCapture(uptr h) {
    Queue& q = my_queue();
    const uptr old = q.capture;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (h && (!w || w->queue != my_index())) return 0;
    }
    q.capture = h;
    if (old && old != h) (void)deliver(old, WM_CAPTURECHANGED, 0, static_cast<iptr>(h));
    return old;
}
W32(i32) ReleaseCapture() {
    Queue& q = my_queue();
    const uptr old = q.capture;
    q.capture = 0;
    if (old) (void)deliver(old, WM_CAPTURECHANGED, 0, 0);
    return 1;
}

W32(uptr) GetParent(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
    if (is_child(*w)) return w->parent ? w->parent->self : 0;
    return (w->style & WS_POPUP) && w->owner ? w->owner->self : 0;
}
W32(uptr) GetDesktopWindow() { return 0x10010; }
W32(uptr) GetShellWindow() { return 0; }
W32(uptr) GetAncestor(uptr h, u32 how) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return 0;
    if (how == 1) return is_child(*w) && w->parent ? w->parent->self : 0x10010;
    Window* t = &top_of(*w);
    while (how == 3 && t->owner) t = t->owner;
    return t->self;
}
W32(uptr) SetParent(uptr h, uptr parent) {
    Hold hold;
    Window *w = window_of(h), *p = window_of(parent);
    if (!w || (parent && !p) || (p && grows_in(w, p))) return static_cast<uptr>(fail(ERROR_BAD_ARGUMENT));
    if (!is_child(*w) || !p) return static_cast<uptr>(fail(ERROR_NOT_SUPPORTED));
    const uptr old = w->parent ? w->parent->self : 0;
    if (w->parent && (w->style & WS_VISIBLE)) invalidate_rect(*w->parent, &w->rect, true, true);
    unlink_window(*w);
    w->parent = p;
    link_window(*w, nullptr, false);
    invalidate(*w, nullptr, true, true, true);
    renew_dcs(top_of(*w));
    return old;
}
W32(uptr) GetWindow(uptr h, u32 how) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
    const Window* first = is_child(*w) && w->parent ? w->parent->child : g_desk.first;
    const Window* found = nullptr;
    switch (how) {
        case 0: found = first; break;
        case 1: for (found = first; found && found->next; found = found->next) {} break;
        case 2: found = w->next; break;
        case 3: for (const Window* s = first; s && s != w; s = s->next) found = s; break;
        case 4: found = w->owner; break;
        case 5: found = w->child; break;
        default: break;
    }
    return found ? found->self : 0;
}
W32(uptr) GetTopWindow(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    const Window* c = w ? w->child : g_desk.first;
    return c ? c->self : 0;
}
W32(uptr) GetLastActivePopup(uptr h) {
    Hold hold;
    for (const Window* w = g_desk.first; w; w = w->next)
        if (w->owner && w->owner->self == h && (w->style & WS_VISIBLE)) return w->self;
    return h;
}

inline uptr find_window(uptr parent, uptr after, const u16* cls, const u16* title) {
    Hold hold;
    const Window* p = window_of(parent);
    const Window* w = p ? p->child : g_desk.first;
    if (after) {
        while (w && w->self != after) w = w->next;
        if (w) w = w->next;
    }
    for (; w; w = w->next) {
        const bool named = !cls || (is_number(cls) ? w->cls->atom == number_of(cls) : same_folded(w->cls->name, cls));
        if (named && (!title || (w->text ? lstrcmpW(w->text, title) == 0 : !*title))) return w->self;
    }
    return 0;
}
W32(uptr) FindWindowExW(uptr parent, uptr after, const u16* cls, const u16* title) { return find_window(parent, after, cls, title); }
W32(uptr) FindWindowExA(uptr parent, uptr after, const char* cls, const char* title) {
    const Named c(cls), t(title);
    return find_window(parent, after, c, t);
}
W32(uptr) FindWindowW(const u16* cls, const u16* title) { return find_window(0, 0, cls, title); }
W32(uptr) FindWindowA(const char* cls, const char* title) { return FindWindowExA(0, 0, cls, title); }

using EachWindow = i32(PEHOST_WINAPI*)(uptr, iptr);
inline void gather(const Window* w, List<uptr>& all, bool deep) {
    for (; w; w = w->next) {
        (void)all.push(w->self);
        if (deep) gather(w->child, all, true);
    }
}
inline i32 tell_each(List<uptr>& all, EachWindow each, iptr extra) {
    i32 r = 1;
    for (const uptr h : all) {
        if (!IsWindow(h)) continue;
        r = each(h, extra);
        if (!r) break;
    }
    Hold hold;
    all.drop();
    return r;
}
W32(i32) EnumWindows(EachWindow each, iptr extra) {
    List<uptr> all{};
    {
        Hold hold;
        gather(g_desk.first, all, false);
    }
    return tell_each(all, each, extra);
}
W32(i32) EnumChildWindows(uptr h, EachWindow each, iptr extra) {
    List<uptr> all{};
    {
        Hold hold;
        const Window* w = window_of(h);
        gather(w ? w->child : h ? nullptr : g_desk.first, all, w != nullptr);
    }
    (void)tell_each(all, each, extra);
    return 1;
}
W32(i32) EnumThreadWindows(u32 id, EachWindow each, iptr extra) {
    List<uptr> all{};
    {
        Hold hold;
        for (const Window* w = g_desk.first; w; w = w->next)
            if (queue_of(*w)->thread == id) (void)all.push(w->self);
    }
    return tell_each(all, each, extra);
}
W32(uptr) WindowFromPoint(Point at) {
    Hold hold;
    for (const Window* w = g_desk.first; w; w = w->next) {
        if (!(w->style & WS_VISIBLE) || !w->rect.holds(at.x, at.y)) continue;
        for (const Window* in = w;;) {
            const Point o = client_on_screen(*in);
            const Window* next = nullptr;
            for (const Window* c = in->child; c && !next; c = c->next)
                if ((c->style & WS_VISIBLE) && !(c->style & WS_DISABLED) && c->rect.holds(at.x - o.x, at.y - o.y)) next = c;
            if (!next) return in->self;
            in = next;
        }
    }
    return 0;
}
W32(uptr) ChildWindowFromPointEx(uptr h, Point at, u32 flags) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !client_rect(*w).holds(at.x, at.y)) return 0;
    for (const Window* c = w->child; c; c = c->next) {
        if (!c->rect.holds(at.x, at.y)) continue;
        if (((flags & 1) && !(c->style & WS_VISIBLE)) || ((flags & 2) && (c->style & WS_DISABLED)) || ((flags & 4) && (c->ex & WS_EX_TRANSPARENT))) continue;
        return c->self;
    }
    return h;
}
W32(uptr) ChildWindowFromPoint(uptr h, Point at) { return ChildWindowFromPointEx(h, at, 0); }
W32(uptr) RealChildWindowFromPoint(uptr h, Point at) { return ChildWindowFromPointEx(h, at, 1); }

inline iptr get_long(uptr h, i32 at, u32 bytes, bool wide) {
    Hold hold;
    const Window* w = window_of(h);
    return w ? read_long(*w, at, bytes, wide) : fail(ERROR_NO_WINDOW);
}
W32(iptr) GetWindowLongPtrW(uptr h, i32 at) { return get_long(h, at, sizeof(iptr), true); }
W32(iptr) GetWindowLongPtrA(uptr h, i32 at) { return get_long(h, at, sizeof(iptr), false); }
W32(i32) GetWindowLongW(uptr h, i32 at) { return static_cast<i32>(get_long(h, at, 4, true)); }
W32(i32) GetWindowLongA(uptr h, i32 at) { return static_cast<i32>(get_long(h, at, 4, false)); }
W32(iptr) SetWindowLongPtrW(uptr h, i32 at, iptr v) { return write_long(h, at, v, sizeof(iptr), true); }
W32(iptr) SetWindowLongPtrA(uptr h, i32 at, iptr v) { return write_long(h, at, v, sizeof(iptr), false); }
W32(i32) SetWindowLongW(uptr h, i32 at, i32 v) { return static_cast<i32>(write_long(h, at, v, 4, true)); }
W32(i32) SetWindowLongA(uptr h, i32 at, i32 v) { return static_cast<i32>(write_long(h, at, v, 4, false)); }
W32(u16) GetWindowWord(uptr h, i32 at) { return static_cast<u16>(get_long(h, at, 2, true)); }
W32(u16) SetWindowWord(uptr h, i32 at, u16 v) { return static_cast<u16>(write_long(h, at, v, 2, true)); }

inline Prop* prop_of(Window& w, const u16* name) {
    for (Prop& p : w.props)
        if (is_number(name) ? p.atom == number_of(name) : p.name && same_folded(p.name, name)) return &p;
    return nullptr;
}
W32(i32) SetPropW(uptr h, const u16* name, uptr v) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return fail(ERROR_NO_WINDOW);
    if (Prop* p = prop_of(*w, name)) {
        p->value = v;
        return 1;
    }
    return w->props.push(is_number(name) ? Prop{ nullptr, number_of(name), v } : Prop{ copy_text(name), 0, v });
}
W32(uptr) GetPropW(uptr h, const u16* name) {
    Hold hold;
    Window* w = window_of(h);
    const Prop* p = w ? prop_of(*w, name) : nullptr;
    return p ? p->value : 0;
}
W32(uptr) RemovePropW(uptr h, const u16* name) {
    Hold hold;
    Window* w = window_of(h);
    for (u32 i = 0; w && i < w->props.count; ++i) {
        Prop& p = w->props[i];
        if (&p != prop_of(*w, name)) continue;
        const uptr v = p.value;
        give(p.name);
        w->props.remove(i);
        return v;
    }
    return 0;
}
W32(i32) SetPropA(uptr h, const char* name, uptr v) { return SetPropW(h, Named(name), v); }
W32(uptr) GetPropA(uptr h, const char* name) { return GetPropW(h, Named(name)); }
W32(uptr) RemovePropA(uptr h, const char* name) { return RemovePropW(h, Named(name)); }

W32(u32) GetWindowThreadProcessId(uptr h, u32* process) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return static_cast<u32>(fail(ERROR_NO_WINDOW));
    if (process) *process = GetCurrentProcessId();
    return static_cast<u32>(queue_of(*w)->thread);
}

struct PlacementFacts {
    u32 size, flags, show;
    Point least_at, most_at;
    Rect normal;
};
W32(i32) GetWindowPlacement(uptr h, PlacementFacts* p) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !p) return fail(ERROR_NO_WINDOW);
    *p = { sizeof(PlacementFacts), 0, w->zoomed ? 3u : 1u, { -1, -1 }, { -1, -1 }, w->zoomed ? w->normal : w->rect };
    return 1;
}
W32(i32) SetWindowPlacement(uptr h, const PlacementFacts* p) {
    if (!p) return 0;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        w->normal = p->normal;
    }
    if (p->show != 3) (void)place_window(h, 0, p->normal.left, p->normal.top, p->normal.w(), p->normal.h(), SWP_NOZORDER | SWP_NOACTIVATE);
    (void)ShowWindow(h, static_cast<i32>(p->show));
    return 1;
}
W32(i32) FlashWindow(uptr, i32) { return 0; }
W32(i32) FlashWindowEx(const void*) { return 0; }
W32(i32) SetLayeredWindowAttributes(uptr h, u32, u8, u32) { return IsWindow(h); }
W32(i32) GetLayeredWindowAttributes(uptr, u32*, u8*, u32*) { return 0; }
W32(i32) SetWindowRgn(uptr h, uptr region, i32) {
    if (!IsWindow(h)) return 0;
    if (region) (void)DeleteObject(region);
    return 1;
}
W32(i32) GetWindowRgn(uptr, uptr) { return 0; }
W32(i32) SetWindowDisplayAffinity(uptr h, u32) { return IsWindow(h); }
W32(i32) LockWindowUpdate(uptr) { return 1; }
W32(i32) SetWindowContextHelpId(uptr, u32) { return 1; }
W32(void) DisableProcessWindowsGhosting() {}

W32(uptr) GetMenu(uptr h) { Hold hold; const Window* w = window_of(h); return w && !is_child(*w) ? w->menu : 0; }
W32(i32) SetMenu(uptr h, uptr menu) {
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w || is_child(*w) || (menu && !menu_of(menu))) return fail(ERROR_NO_WINDOW);
        w->menu = menu;
    }
    return place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
W32(i32) DrawMenuBar(uptr h) { return place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED); }
W32(i32) HiliteMenuItem(uptr, uptr, u32, u32) { return 1; }
W32(uptr) GetSystemMenu(uptr h, i32) {
    Hold hold;
    Window* w = window_of(h);
    if (!w || !(w->style & WS_SYSMENU)) return 0;
    Prop* p = prop_of(*w, lit(u"\x01system"));
    if (p && menu_of(p->value)) return p->value;
    Menu* m = new_menu(true);
    if (!m) return 0;
    (void)put_item(m->self, ~0u, MF_BYPOSITION, plain_item(0, 0xF060, lit(u"&Close\tAlt+F4"), true));
    (void)SetPropW(h, lit(u"\x01system"), m->self);
    return m->self;
}
W32(i32) GetMenuItemRect(uptr h, uptr menu, u32 at, Rect* r) {
    Hold hold;
    const Window* w = window_of(h);
    const Item* t = find_item(menu, at, MF_BYPOSITION);
    if (!t || !r) return 0;
    const Point o = w ? pane_origin(top_of(*w)) : Point{};
    *r = t->at.moved(o.x, o.y);
    return 1;
}
W32(i32) MenuItemFromPoint(uptr h, uptr menu, Point at) {
    Hold hold;
    const Window* w = window_of(h);
    const Menu* m = menu_of(menu);
    const Point o = w ? pane_origin(top_of(*w)) : Point{};
    for (u32 i = 0; m && i < m->items.count; ++i)
        if (m->items[i].at.holds(at.x - o.x, at.y - o.y)) return static_cast<i32>(i);
    return -1;
}

inline i32 take_message(Msg* m, uptr h, u32 low, u32 high, bool remove, bool wait) {
    if (!m) return wait ? -1 : 0;
    wake_desk();
    const bool any = pull(m, h, low, high, remove, wait, wait ? ~0ull : 0);
    if (!any) return 0;
    if (m->message == WM_NULL && h && !IsWindow(h)) return wait ? -1 : 0;
    if (g_hooks.count) {
        if (hooked(WH_KEYBOARD) && (m->message == WM_KEYDOWN || m->message == WM_KEYUP || m->message == WM_SYSKEYDOWN || m->message == WM_SYSKEYUP) && run_hooks(WH_KEYBOARD, 0, remove ? 0 : 3, m->w, m->l)) m->message = WM_NULL;
        if (hooked(WH_MOUSE) && m->message >= WM_MOUSEMOVE && m->message <= WM_MOUSEHWHEEL) {
            const struct {
                Point at;
                uptr window;
                u32 hit;
                uptr extra;
            } facts{ m->at, m->window, HTCLIENT, 0 };
            if (run_hooks(WH_MOUSE, 0, remove ? 0 : 3, m->message, reinterpret_cast<iptr>(&facts))) m->message = WM_NULL;
        }
        (void)run_hooks(WH_GETMESSAGE, 0, 0, remove, reinterpret_cast<iptr>(m));
    }
    return !wait || m->message != WM_QUIT;
}
W32(i32) GetMessageW(Msg* m, uptr h, u32 low, u32 high) { return take_message(m, h, low, high, true, true); }
W32(i32) GetMessageA(Msg* m, uptr h, u32 low, u32 high) { return take_message(m, h, low, high, true, true); }
W32(i32) PeekMessageW(Msg* m, uptr h, u32 low, u32 high, u32 flags) { return take_message(m, h, low, high, flags & PM_REMOVE, false); }
W32(i32) PeekMessageA(Msg* m, uptr h, u32 low, u32 high, u32 flags) { return take_message(m, h, low, high, flags & PM_REMOVE, false); }
W32(i32) TranslateMessage(const Msg* m) {
    if (!m || m->message < WM_KEYDOWN || m->message > WM_SYSKEYUP) return 0;
    (void)to_letters(my_queue(), *m);
    return 1;
}
W32(iptr) DispatchMessageW(const Msg* m) { return m ? give_out(*m, true) : 0; }
W32(iptr) DispatchMessageA(const Msg* m) { return m ? give_out(*m, true) : 0; }
W32(i32) WaitMessage() {
    Msg m;
    return pull(&m, 0, 0, 0, false, true), 1;
}
W32(iptr) SendMessageW(uptr h, u32 message, uptr w, iptr l) {
    if (h == 0xFFFF || h == static_cast<uptr>(-1)) {
        List<uptr> all{};
        {
            Hold hold;
            gather(g_desk.first, all, false);
        }
        for (const uptr t : all) (void)deliver(t, message, w, l);
        Hold hold;
        all.drop();
        return 1;
    }
    return deliver(h, message, w, l);
}
W32(iptr) SendMessageA(uptr h, u32 message, uptr w, iptr l) { return h == 0xFFFF ? 1 : deliver(h, message, w, l, false); }
W32(iptr) SendMessageTimeoutW(uptr h, u32 message, uptr w, iptr l, u32, u32 ms, uptr* result) {
    bool late = false;
    const iptr r = deliver(h, message, w, l, true, ms, &late);
    if (result) *result = static_cast<uptr>(r);
    if (late) set_last_error(1460);
    return !late && IsWindow(h);
}
W32(iptr) SendMessageTimeoutA(uptr h, u32 message, uptr w, iptr l, u32 flags, u32 ms, uptr* result) { return SendMessageTimeoutW(h, message, w, l, flags, ms, result); }
W32(i32) SendNotifyMessageW(uptr h, u32 message, uptr w, iptr l) {
    (void)deliver(h, message, w, l, true, 0, nullptr, 1);
    return 1;
}
W32(i32) SendNotifyMessageA(uptr h, u32 message, uptr w, iptr l) { return SendNotifyMessageW(h, message, w, l); }
W32(i32) SendMessageCallbackW(uptr h, u32 message, uptr w, iptr l, void* callback, uptr data) {
    (void)deliver(h, message, w, l, true, 0, nullptr, data, callback);
    return 1;
}
W32(i32) PostMessageW(uptr h, u32 message, uptr w, iptr l) {
    wake_desk();
    if (!h) return post(my_queue(), { 0, message, w, l, static_cast<u32>(now_ms()), {} });
    if (h == 0xFFFF) return 1;
    return post_to(h, message, w, l);
}
W32(i32) PostMessageA(uptr h, u32 message, uptr w, iptr l) { return PostMessageW(h, message, w, l); }
W32(i32) PostThreadMessageW(u32 id, u32 message, uptr w, iptr l) {
    for (Queue& q : g_desk.queues)
        if (q.used && q.thread == id) return post(q, { 0, message, w, l, static_cast<u32>(now_ms()), {} });
    return fail(1444);
}
W32(i32) PostThreadMessageA(u32 id, u32 message, uptr w, iptr l) { return PostThreadMessageW(id, message, w, l); }
W32(void) PostQuitMessage(i32 code) {
    Queue& q = my_queue();
    Hold hold;
    q.quits = true;
    q.quit_code = code;
}
W32(iptr) DefWindowProcW(uptr h, u32 message, uptr w, iptr l) { return def_proc(h, message, w, l); }
W32(iptr) DefWindowProcA(uptr h, u32 message, uptr w, iptr l) {
    Window* k = nullptr;
    {
        Hold hold;
        k = window_of(h);
    }
    if (text_in(k, message) == Text::Letter) return def_proc(h, message, w, l);
    return as_wide(k, h, message, w, l, def_proc);
}
W32(iptr) CallWindowProcW(Proc proc, uptr h, u32 message, uptr w, iptr l) { return proc ? proc(h, message, w, l) : 0; }
W32(iptr) CallWindowProcA(Proc proc, uptr h, u32 message, uptr w, iptr l) {
    if (!proc) return 0;
    Window* k = nullptr;
    bool ours = false;
    {
        Hold hold;
        k = window_of(h);
        ours = is_builtin(proc);
    }
    return ours ? as_wide(k, h, message, w, l, proc) : proc(h, message, w, l);
}
W32(u32) RegisterWindowMessageW(const u16* name) { return word_number(name); }
W32(u32) RegisterWindowMessageA(const char* name) { return word_number(Wide(name)); }
W32(u32) GetMessagePos() {
    const Queue& q = my_queue();
    return static_cast<u32>(pair_of(q.pointer.x, q.pointer.y));
}
W32(i32) GetMessageTime() { return static_cast<i32>(my_queue().time); }
W32(iptr) GetMessageExtraInfo() { return my_queue().extra_info; }
W32(iptr) SetMessageExtraInfo(iptr v) {
    Queue& q = my_queue();
    const iptr old = q.extra_info;
    q.extra_info = v;
    return old;
}
W32(i32) InSendMessage() { return my_queue().serving != nullptr; }
W32(u32) InSendMessageEx(void*) { return my_queue().serving ? 1 : 0; }
W32(i32) ReplyMessage(iptr r) {
    Call* c = my_queue().serving;
    if (!c || c->alone || sync::load(&c->done)) return 0;
    c->result = r;
    Queue& from = g_desk.queues[c->from];
    sync::store(&c->done, 1);
    poke(from);
    return 1;
}
W32(u32) GetQueueStatus(u32 flags) {
    Queue& q = my_queue();
    Hold hold;
    hear_all(q, my_index());
    u32 now = (q.posted.count ? 0x108u : 0) | (q.calls ? 0x40u : 0) | (next_to_paint(g_desk.first, my_index(), true) ? 0x20u : 0);
    for (const Input& e : q.input) now |= e.did == Did::Key ? 1u : e.did == Did::Move ? 2u : 4u;
    for (const Timer& t : q.timers) now |= t.due <= now_ms() ? 0x10u : 0;
    now &= flags;
    return now | now << 16;
}
W32(i32) GetInputState() { return (GetQueueStatus(7) & 0xFFFF) != 0; }
W32(i32) CallMsgFilterW(Msg* m, i32 code) { return hooked(WH_MSGFILTER) && run_hooks(WH_MSGFILTER, 0, code, 0, reinterpret_cast<iptr>(m)); }
W32(i32) CallMsgFilterA(Msg* m, i32 code) { return CallMsgFilterW(m, code); }
W32(uptr) SetWindowsHookExW(i32 kind, uptr proc, uptr, u32 thread) {
    if (!proc || kind < WH_MSGFILTER || kind > WH_LAST_KNOWN) return static_cast<uptr>(fail(ERROR_BAD_ARGUMENT));
    Hold hold;
    const Hooked h{ kind, proc, thread, g_next_hook += 16 };
    return g_hooks.push(h) ? h.self : 0;
}
W32(uptr) SetWindowsHookExA(i32 kind, uptr proc, uptr module, u32 thread) { return SetWindowsHookExW(kind, proc, module, thread); }
W32(uptr) SetWindowsHookW(i32 kind, uptr proc) { return SetWindowsHookExW(kind, proc, 0, static_cast<u32>(GetCurrentThreadId())); }
W32(i32) UnhookWindowsHookEx(uptr h) {
    Hold hold;
    for (u32 i = 0; i < g_hooks.count; ++i)
        if (g_hooks[i].self == h) return g_hooks.remove(i), 1;
    return fail(1404);
}
W32(iptr) CallNextHookEx(uptr h, i32 code, uptr w, iptr l) { return run_hooks(0, h ? h : g_hook_running, code, w, l); }
W32(uptr) SetWinEventHook(u32, u32, uptr, void*, u32, u32, u32) { return 0x6001; }
W32(i32) UnhookWinEvent(uptr) { return 1; }
W32(void) NotifyWinEvent(u32, uptr, i32, i32) {}
W32(i32) IsGUIThread(i32) { return 1; }
W32(i32) AttachThreadInput(u32, u32, i32) { return 1; }

W32(u32) MsgWaitForMultipleObjectsEx(u32 count, const uptr* handles, u32 ms, u32 mask, u32 flags) {
    const u64 end = ms == 0xFFFFFFFFu ? ~0ull : now_ms() + ms;
    Queue& q = my_queue();
    const i32 index = my_index();
    for (;;) {
        if (count) {
            const u32 r = WaitForMultipleObjectsEx(count, handles, flags & 1, 0, flags & 2);
            if (r != 0x102) return r;
        }
        serve_calls(q);
        if (GetQueueStatus(mask) & 0xFFFF) return count;
        const u64 now = now_ms();
        blink(q, now);
        show_all(index);
        if (now >= end) return 0x102;
        u64 left = end - now;
        {
            Hold hold;
            for (const Timer& t : q.timers) left = t.due <= now ? 0 : t.due - now < left ? t.due - now : left;
        }
        if (q.caret.window && q.caret.next > now && q.caret.next - now < left) left = q.caret.next - now;
        if (count && left > 8) left = 8;
        wait_for_more(q, index, left);
    }
}
W32(u32) MsgWaitForMultipleObjects(u32 count, const uptr* handles, i32 all, u32 ms, u32 mask) { return MsgWaitForMultipleObjectsEx(count, handles, ms, mask, all ? 1 : 0); }
W32(u32) WaitForInputIdle(uptr, u32) { return 0; }

inline uptr set_timer(uptr h, uptr id, u32 ms, void* proc, bool system) {
    Queue* q = &my_queue();
    Hold hold;
    if (h) {
        const Window* w = window_of(h);
        if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
        q = queue_of(*w);
    } else {
        id = 0x7000;
        for (const Timer& t : q->timers) id = !t.window && t.id >= id ? t.id + 1 : id;
    }
    ms = ms < 10 ? 10 : ms > 0x7FFFFFFF ? 0x7FFFFFFF : ms;
    for (Timer& t : q->timers)
        if (t.window == h && t.id == id && t.system == system) {
            t = { h, id, ms, now_ms() + ms, proc, system };
            return id ? id : 1;
        }
    if (!q->timers.push({ h, id, ms, now_ms() + ms, proc, system })) return 0;
    if (q != &my_queue()) poke(*q);
    return id ? id : 1;
}
inline i32 kill_timer(uptr h, uptr id, bool system) {
    Hold hold;
    const Window* w = window_of(h);
    Queue& q = w ? *queue_of(*w) : my_queue();
    for (u32 i = 0; i < q.timers.count; ++i)
        if (q.timers[i].window == h && q.timers[i].id == id && q.timers[i].system == system) return q.timers.remove(i), 1;
    return 0;
}
W32(uptr) SetTimer(uptr h, uptr id, u32 ms, void* proc) { return set_timer(h, id, ms, proc, false); }
W32(uptr) SetCoalescableTimer(uptr h, uptr id, u32 ms, void* proc, u32) { return set_timer(h, id, ms, proc, false); }
W32(i32) KillTimer(uptr h, uptr id) { return kill_timer(h, id, false); }

W32(uptr) GetDCEx(uptr h, uptr region, u32 flags) {
    wake_desk();
    Hold hold;
    if (!h || h == 0x10010) {
        Dc* d = make_dc(WINDOW_DC);
        if (d) d->size = { g_screen.w, g_screen.h };
        return d ? d->self : 0;
    }
    Window* w = window_of(h);
    if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
    if (dc_of(w->own_dc) && !(flags & 1)) return w->own_dc;
    if (flags & 0x10000) flags = (flags & ~10u) | (w->style & WS_CLIPCHILDREN ? 8u : 0);
    Dc* d = window_dc(*w, (flags & 1 ? DC_WHOLE : 0) | (flags & 8 ? DC_CLIP_CHILDREN : 0));
    if (!d) return 0;
    if (const Region* r = region_of(region); r && (flags & 0xC0)) {
        Brief<Region> part;
        (void)part.copy(*r);
        part.move(d->origin.x, d->origin.y);
        (void)mix(d->visible, d->visible, part, flags & 0x80 ? Mix::And : Mix::Less);
        d->stale = true;
    }
    return d->self;
}
W32(uptr) GetDC(uptr h) { return GetDCEx(h, 0, 0x10000 | 2); }
W32(uptr) GetWindowDC(uptr h) { return GetDCEx(h, 0, 1); }
W32(i32) ReleaseDC(uptr, uptr dc) {
    uptr surface = 0;
    {
        Hold hold;
        Dc* d = dc_of(dc);
        if (!d || d->kind != WINDOW_DC) return 0;
        surface = d->surface;
        const Window* w = window_of(d->window);
        if (!w || w->own_dc != dc) destroy(d);
    }
    if (surface) show_soon(surface);
    return 1;
}
W32(uptr) WindowFromDC(uptr dc) { Hold hold; const Dc* d = dc_of(dc); return d ? d->window : 0; }
W32(uptr) BeginPaint(uptr h, PaintFacts* p) { return p ? begin_paint(h, p) : 0; }
W32(i32) EndPaint(uptr h, const PaintFacts* p) {
    if (!p) return 0;
    end_paint(h, *p);
    uptr top = 0;
    {
        Hold hold;
        Window* w = window_of(h);
        top = w ? top_of(*w).self : 0;
    }
    if (top) show_soon(top);
    return 1;
}
W32(i32) InvalidateRect(uptr h, const Rect* r, i32 erase) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return h ? fail(ERROR_NO_WINDOW) : 1;
    invalidate_rect(*w, r, erase != 0, !(w->style & WS_CLIPCHILDREN));
    if (w->queue != my_index()) poke(*queue_of(*w));
    return 1;
}
W32(i32) InvalidateRgn(uptr h, uptr region, i32 erase) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return fail(ERROR_NO_WINDOW);
    invalidate(*w, region ? region_of(region) : nullptr, erase != 0, !(w->style & WS_CLIPCHILDREN), false);
    if (w->queue != my_index()) poke(*queue_of(*w));
    return 1;
}
W32(i32) ValidateRect(uptr h, const Rect* r) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return fail(ERROR_NO_WINDOW);
    Brief<Region> part;
    if (r) (void)part.set(*r);
    validate(*w, r ? &part : nullptr, false);
    return 1;
}
W32(i32) ValidateRgn(uptr h, uptr region) {
    Hold hold;
    Window* w = window_of(h);
    if (!w) return fail(ERROR_NO_WINDOW);
    validate(*w, region ? region_of(region) : nullptr, false);
    return 1;
}
W32(i32) UpdateWindow(uptr h) {
    paint_now(h, true);
    return IsWindow(h);
}
W32(i32) RedrawWindow(uptr h, const Rect* r, uptr region, u32 flags) {
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return h ? fail(ERROR_NO_WINDOW) : 1;
        Brief<Region> part;
        if (const Region* given = region_of(region)) (void)part.copy(*given);
        else if (r) (void)part.set(*r);
        const Region* where = region || r ? &part : nullptr;
        const bool children = (flags & 0x80) || (!(flags & 0x40) && !(w->style & WS_CLIPCHILDREN));
        if (flags & 1) invalidate(*w, where, flags & 4, children, flags & 0x400);
        else if (flags & 8) validate(*w, where, children);
        if (flags & 2) w->frame = true;
    }
    if (flags & 0x300) paint_now(h, !(flags & 0x40));
    return 1;
}
W32(i32) GetUpdateRect(uptr h, Rect* r, i32 erase) {
    bool any = false;
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w) return 0;
        any = !w->update.empty();
        if (r) *r = w->update.box();
    }
    if (erase && any) {
        const uptr dc = GetDC(h);
        (void)deliver(h, WM_ERASEBKGND, dc, 0);
        (void)ReleaseDC(h, dc);
        Hold hold;
        if (Window* w = window_of(h)) w->erase = false;
    }
    return any;
}
W32(i32) GetUpdateRgn(uptr h, uptr region, i32) {
    Hold hold;
    const Window* w = window_of(h);
    Region* r = region_of(region);
    if (!w || !r) return REGION_ERROR;
    (void)r->copy(w->update);
    return r->kind();
}
W32(i32) ExcludeUpdateRgn(uptr dc, uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    Dc* d = dc_of(dc);
    if (!w || !d) return REGION_ERROR;
    Brief<Region> part;
    (void)part.copy(w->update);
    part.move(d->origin.x, d->origin.y);
    (void)mix(d->visible, d->visible, part, Mix::Less);
    d->stale = true;
    return live(*d).kind();
}
W32(i32) ScrollWindowEx(uptr h, i32 dx, i32 dy, const Rect* what, const Rect* clip, uptr region, Rect* box, u32 flags) {
    i32 kind = REGION_NULL;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return REGION_ERROR;
        Brief<Region> bare;
        Queue& q = *queue_of(*w);
        if (q.caret.window == h) q.caret.at = q.caret.at.moved(dx, dy);
        (void)scroll_part(*w, dx, dy, what, clip, &bare, flags);
        if (Region* r = region_of(region)) (void)r->copy(bare);
        if (box) *box = bare.box();
        kind = bare.kind();
        if (flags & 2) invalidate(*w, &bare, flags & 4, false, false);
        if (flags & 1) {
            for (Window* c = w->child; c; c = c->next)
                if (!what || !what->common(c->rect).empty()) c->rect = c->rect.moved(dx, dy);
            renew_dcs(top_of(*w));
        }
    }
    return kind;
}
W32(i32) ScrollWindow(uptr h, i32 dx, i32 dy, const Rect* what, const Rect* clip) { return ScrollWindowEx(h, dx, dy, what, clip, 0, nullptr, 7 & ~(what ? 1u : 0u)) != REGION_ERROR; }
W32(i32) ScrollDC(uptr dc, i32 dx, i32 dy, const Rect* what, const Rect* clip, uptr region, Rect* box) {
    Rect all{};
    {
        Hold hold;
        Dc* d = dc_of(dc);
        if (!d) return 0;
        const Region& r = live(*d);
        all = r.box().moved(-d->origin.x, -d->origin.y);
    }
    const Rect from = what ? what->common(clip && !what ? *clip : *what) : clip ? *clip : all;
    const Rect to = from.moved(dx, dy).common(clip ? *clip : all);
    const i32 done = BitBlt(dc, to.left, to.top, to.w(), to.h(), dc, to.left - dx, to.top - dy, 0xCC0020);
    Hold hold;
    Brief<Region> bare;
    (void)bare.set(from.common(clip ? *clip : all));
    (void)cut(bare, to);
    if (box) *box = bare.box();
    if (Region* r = region_of(region)) (void)r->copy(bare);
    return done;
}
W32(i32) PrintWindow(uptr h, uptr dc, u32) {
    (void)deliver(h, WM_PRINT, dc, 0x3E);
    return 1;
}

W32(i32) CreateCaret(uptr h, uptr bitmap, i32 w, i32 high) {
    Queue& q = my_queue();
    Hold hold;
    if (!window_of(h)) return fail(ERROR_NO_WINDOW);
    touch_caret(q);
    if (const Bitmap* b = bitmap > 1 ? bitmap_of(bitmap) : nullptr) {
        w = b->board.w;
        high = b->board.h;
    }
    q.caret = { h, { 0, 0, w ? w : 1, high ? high : 1 }, 1, true, now_ms() + 530 };
    return 1;
}
W32(i32) DestroyCaret() {
    Queue& q = my_queue();
    Hold hold;
    touch_caret(q);
    q.caret = {};
    return 1;
}
W32(i32) SetCaretPos(i32 x, i32 y) {
    Queue& q = my_queue();
    Hold hold;
    touch_caret(q);
    q.caret.at = q.caret.at.moved(x - q.caret.at.left, y - q.caret.at.top);
    q.caret.on = true;
    q.caret.next = now_ms() + 530;
    touch_caret(q);
    return 1;
}
W32(i32) GetCaretPos(Point* p) {
    const Queue& q = my_queue();
    if (p) *p = { q.caret.at.left, q.caret.at.top };
    return p != nullptr;
}
W32(i32) ShowCaret(uptr h) {
    Queue& q = my_queue();
    Hold hold;
    if (!q.caret.window || (h && h != q.caret.window)) return 0;
    if (q.caret.hides) --q.caret.hides;
    touch_caret(q);
    return 1;
}
W32(i32) HideCaret(uptr h) {
    Queue& q = my_queue();
    Hold hold;
    if (!q.caret.window || (h && h != q.caret.window)) return 0;
    ++q.caret.hides;
    touch_caret(q);
    return 1;
}
W32(u32) GetCaretBlinkTime() { return 530; }
W32(i32) SetCaretBlinkTime(u32) { return 1; }

W32(uptr) SetCursor(uptr cursor) {
    Queue& q = my_queue();
    const uptr old = q.cursor;
    q.cursor = cursor;
    apply_cursor(q);
    return old;
}
W32(uptr) GetCursor() { return my_queue().cursor; }
W32(i32) ShowCursor(i32 on) {
    Queue& q = my_queue();
    q.cursor_hides += on ? -1 : 1;
    apply_cursor(q);
    return -q.cursor_hides;
}
W32(i32) GetCursorPos(Point* p) {
    if (!p) return 0;
    *p = my_queue().pointer;
    return 1;
}
W32(i32) SetCursorPos(i32, i32) { return 1; }
W32(i32) ClipCursor(const Rect*) { return 1; }
W32(i32) GetClipCursor(Rect* r) {
    if (r) *r = { 0, 0, g_screen.w, g_screen.h };
    return r != nullptr;
}
struct CursorFacts {
    u32 size, flags;
    uptr cursor;
    Point at;
};
W32(i32) GetCursorInfo(CursorFacts* f) {
    if (!f) return 0;
    const Queue& q = my_queue();
    *f = { f->size, q.cursor_hides > 0 ? 0u : 1u, q.cursor, q.pointer };
    return 1;
}
struct TrackFacts {
    u32 size, flags;
    uptr window;
    u32 hover;
};
W32(i32) TrackMouseEvent(TrackFacts* f) {
    if (!f) return 0;
    Queue& q = my_queue();
    if (f->flags & 0x40000000) {
        f->flags = q.track.flags;
        f->window = q.track.window;
        return 1;
    }
    if (f->flags & 0x80000000u) {
        if (q.track.window == f->window) q.track = {};
        return 1;
    }
    q.track.window = f->window;
    q.track.flags = f->flags & 3;
    q.track.hover = f->hover == 0xFFFFFFFFu || !f->hover ? 400 : f->hover;
    q.track.since = now_ms();
    return 1;
}
W32(i32) _TrackMouseEvent(TrackFacts* f) { return TrackMouseEvent(f); }

W32(i16) GetKeyState(i32 vk) {
    const u8 k = my_queue().keys[vk & 0xFF];
    const u32 held = !k && console::present() ? console::g_console.last_control : 0;
    const bool down = vk == 0x10 || vk == 0xA0 ? (held & console::SHIFT) != 0
                    : vk == 0x11 || vk == 0xA2 ? (held & console::LEFT_CTRL) != 0
                    : vk == 0x12 || vk == 0xA4 ? (held & console::LEFT_ALT) != 0 : false;
    return static_cast<i16>((down || (k & 0x80) ? 0xFF80 : 0) | (k & 1));
}
W32(i16) GetAsyncKeyState(i32 vk) {
    Queue& q = my_queue();
    u8 k = q.keys[vk & 0xFF];
    Hold hold;
    hear_all(q, my_index());
    for (const Input& e : q.input) {
        if (e.did == Did::Key) {
            const u32 key = key_from_usage(e.code, e.letter).vk;
            if (key == static_cast<u32>(vk) || plain_key(key) == static_cast<u32>(vk)) k = e.how ? 0x81 : 0;
        } else if (e.did == Did::Down || e.did == Did::Up) {
            if ((e.button == 1 && vk == 1) || (e.button == 2 && vk == 2) || (e.button == 3 && vk == 4)) k = e.did == Did::Down ? 0x81 : 0;
        }
    }
    return static_cast<i16>((k & 0x80 ? 0x8000 : 0) | (k & 1 && k & 0x80 ? 1 : 0));
}
W32(i32) GetKeyboardState(u8* out) {
    if (out) __builtin_memcpy(out, my_queue().keys, 256);
    return out != nullptr;
}
W32(i32) SetKeyboardState(const u8* in) {
    if (in) __builtin_memcpy(my_queue().keys, in, 256);
    return in != nullptr;
}
W32(i32) ToUnicode(u32 vk, u32 scan, const u8* keys, u16* out, i32 room, u32 flags) {
    if (!out || room < 1) return 0;
    u16 letter[2] = {};
    const i32 n = keys ? ToAscii(vk, scan, keys, letter, flags) : 0;
    if (n == 1) out[0] = letter[0];
    return n;
}
W32(i32) ToUnicodeEx(u32 vk, u32 scan, const u8* keys, u16* out, i32 room, u32 flags, uptr) { return ToUnicode(vk, scan, keys, out, room, flags); }
W32(i16) VkKeyScanW(u16 c) {
    u8 keys[256] = {};
    for (i32 shift = 0; shift < 2; ++shift) {
        keys[VK_SHIFT] = shift ? 0x80 : 0;
        for (u32 vk = 8; vk < 255; ++vk) {
            u16 out[2] = {};
            if (ToAscii(vk, 0, keys, out, 0) == 1 && out[0] == c) return static_cast<i16>(vk | static_cast<u32>(shift) << 8);
        }
    }
    return -1;
}
W32(i16) VkKeyScanA(char c) { return VkKeyScanW(static_cast<u8>(c)); }
W32(i16) VkKeyScanExW(u16 c, uptr) { return VkKeyScanW(c); }
W32(i32) GetKeyNameTextW(i32 l, u16* out, i32 room) {
    if (!out || room < 1) return 0;
    const u32 scan = static_cast<u32>(l) >> 16 & 0xFF;
    const u32 vk = desktop::vk_of_scan(scan, l >> 24 & 1);
    struct Known {
        u32 vk;
        const char* name;
    };
    constexpr Known KNOWN[] = { { VK_BACK, "Backspace" }, { VK_TAB, "Tab" }, { VK_RETURN, "Enter" }, { VK_SHIFT, "Shift" }, { VK_CONTROL, "Ctrl" }, { VK_MENU, "Alt" }, { VK_CAPITAL, "Caps Lock" }, { VK_ESCAPE, "Esc" }, { VK_SPACE, "Space" },
                                { VK_PRIOR, "Page Up" }, { VK_NEXT, "Page Down" }, { VK_END, "End" }, { VK_HOME, "Home" }, { VK_LEFT, "Left" }, { VK_UP, "Up" }, { VK_RIGHT, "Right" }, { VK_DOWN, "Down" }, { VK_INSERT, "Insert" }, { VK_DELETE, "Delete" } };
    char text[16] = {};
    if (vk >= VK_F1 && vk < VK_F1 + 12) {
        const u32 n = vk - VK_F1 + 1;
        text[0] = 'F';
        text[1] = static_cast<char>(n > 9 ? '1' : '0' + n);
        if (n > 9) text[2] = static_cast<char>('0' + n - 10);
    } else if (const u16 sign = desktop::key_of(vk).sign; sign > 32) {
        text[0] = static_cast<char>(sign);
    }
    for (const Known& k : KNOWN)
        if (k.vk == vk)
            for (u32 i = 0; k.name[i] && i < 15; ++i) text[i] = k.name[i];
    i32 n = 0;
    for (; text[n] && n + 1 < room; ++n) out[n] = static_cast<u8>(text[n]);
    out[n] = 0;
    return n;
}
W32(i32) GetKeyNameTextA(i32 l, char* out, i32 room) {
    u16 text[32];
    const i32 n = GetKeyNameTextW(l, text, 32);
    return out && room > 0 ? static_cast<i32>(to_bytes(text, static_cast<u32>(n), out, static_cast<u32>(room))) : 0;
}
W32(u32) GetDoubleClickTime() { return 500; }
W32(i32) SetDoubleClickTime(u32) { return 1; }
W32(i32) SwapMouseButton(i32) { return 0; }
W32(i32) DragDetect(uptr, Point) { return 0; }
W32(i32) RegisterHotKey(uptr, i32, u32, u32) { return fail(1409); }
W32(i32) UnregisterHotKey(uptr, i32) { return fail(1419); }
W32(uptr) LoadKeyboardLayoutW(const u16*, u32) { return desktop::US_KEYBOARD; }
W32(uptr) LoadKeyboardLayoutA(const char*, u32) { return desktop::US_KEYBOARD; }
W32(uptr) ActivateKeyboardLayout(uptr, u32) { return desktop::US_KEYBOARD; }
W32(i32) GetKeyboardLayoutList(i32 room, uptr* out) {
    if (room && out) out[0] = desktop::US_KEYBOARD;
    return 1;
}
W32(i32) GetKeyboardLayoutNameW(u16* out) { return out ? (lstrcpynW(out, lit(u"00000409"), 9), 1) : 0; }
W32(i32) GetKeyboardType(i32 what) { return what == 0 ? 4 : what == 2 ? 12 : 0; }
struct LastInput {
    u32 size, time;
};
W32(i32) GetLastInputInfo(LastInput* f) {
    if (f) f->time = my_queue().time;
    return f != nullptr;
}
struct FakeInput {
    u32 kind;
    union {
        struct {
            i32 x, y;
            u32 data, flags, time;
            uptr extra;
        } mouse;
        struct {
            u16 vk, scan;
            u32 flags, time;
            uptr extra;
        } key;
    };
};
W32(u32) SendInput(u32 count, const FakeInput* in, i32 size) {
    if (!in || size != static_cast<i32>(sizeof(FakeInput))) return static_cast<u32>(fail(ERROR_BAD_ARGUMENT));
    Queue& q = my_queue();
    u32 done = 0;
    for (u32 i = 0; i < count; ++i) {
        if (in[i].kind != 1) continue;
        const bool up = in[i].key.flags & 2;
        if (!q.focus) continue;
        if (in[i].key.flags & 4) {
            if (!up) (void)post_to(q.focus, WM_CHAR, in[i].key.scan, 1);
        } else {
            feel_key(q.keys, in[i].key.vk, !up);
            (void)post_to(q.focus, up ? WM_KEYUP : WM_KEYDOWN, in[i].key.vk, static_cast<iptr>(static_cast<i32>(1u | (up ? 0xC0000000u : 0))));
        }
        ++done;
    }
    return done;
}
W32(void) keybd_event(u8 vk, u8 scan, u32 flags, uptr) {
    FakeInput in{};
    in.kind = 1;
    in.key = { vk, scan, flags, 0, 0 };
    (void)SendInput(1, &in, sizeof(in));
}
W32(void) mouse_event(u32, u32, u32, u32, uptr) {}

W32(i32) GetSystemMetrics(i32 which) {
    wake_desk();
    return metric(which);
}
W32(i32) GetSystemMetricsForDpi(i32 which, u32) { return GetSystemMetrics(which); }
struct NonClientW {
    u32 size;
    i32 border, bar_w, bar_h, caption_w, caption_h;
    LogFont caption;
    i32 small_w, small_h;
    LogFont small;
    i32 menu_w, menu_h;
    LogFont menu, status, message;
    i32 padded;
};
struct NonClientA {
    u32 size;
    i32 border, bar_w, bar_h, caption_w, caption_h;
    LogFontA caption;
    i32 small_w, small_h;
    LogFontA small;
    i32 menu_w, menu_h;
    LogFontA menu, status, message;
    i32 padded;
};
template <typename Facts, typename F>
void fill_nonclient(Facts* f, F font) {
    const u32 size = f->size;
    f->border = 1;
    f->bar_w = f->bar_h = bar_side();
    f->caption_w = px(36);
    f->caption_h = px(22);
    f->small_w = f->small_h = px(22);
    f->menu_w = f->menu_h = px(19);
    f->caption = f->small = f->menu = f->status = f->message = font(plain_font(-px(12), 400, 0x22, "Segoe UI"));
    if (size >= sizeof(Facts)) f->padded = px(4);
}
W32(i32) SystemParametersInfoW(u32 what, u32 number, void* out, u32) {
    wake_desk();
    const auto put = [&](i32 v) {
        if (out) *static_cast<i32*>(out) = v;
        return out != nullptr;
    };
    switch (what) {
        case 0x1F:
            if (!out) return 0;
            *static_cast<LogFont*>(out) = plain_font(-px(12), 400, 0x22, "Segoe UI");
            return 1;
        case 0x29: return out ? (fill_nonclient(static_cast<NonClientW*>(out), [](const LogFont& f) { return f; }), 1) : 0;
        case 0x30: return out ? (*static_cast<Rect*>(out) = { 0, 0, g_screen.w, g_screen.h }, 1) : 0;
        case 0x68: case 0x6C: return put(3);
        case 0x16: return put(1);
        case 0x0A: return put(31);
        case 0x4A: case 0x1022: case 0x1004: case 0x1002: case 0x1003: case 0x46: case 0x10: case 0x5E: case 0x72: return put(0);
        case 0x100A: case 0x26: case 0x1B: return put(what == 0x1B ? 1 : 1);
        case 0x66: return put(400);
        case 0x62: case 0x64: return put(4);
        case 0x42: return out ? (static_cast<u32*>(out)[1] = 0, 1) : 0;
        case 0x73: return out && number ? (static_cast<u16*>(out)[0] = 0, 1) : 0;
        default: return what & 1 || what > 0x100 ? (what & 1) != 0 : 1;
    }
}
W32(i32) SystemParametersInfoA(u32 what, u32 number, void* out, u32 flags) {
    wake_desk();
    if (what == 0x1F && out) return *static_cast<LogFontA*>(out) = narrowed(plain_font(-px(12), 400, 0x22, "Segoe UI")), 1;
    if (what == 0x29 && out) return fill_nonclient(static_cast<NonClientA*>(out), [](const LogFont& f) { return narrowed(f); }), 1;
    if (what == 0x73 && out && number) return *static_cast<char*>(out) = 0, 1;
    return SystemParametersInfoW(what, number, out, flags);
}
W32(i32) SystemParametersInfoForDpi(u32 what, u32 number, void* out, u32 flags, u32) { return SystemParametersInfoW(what, number, out, flags); }
W32(i32) SetSysColors(i32, const i32*, const u32*) { return 1; }

constexpr uptr THE_MONITOR = 0x10001;
W32(uptr) MonitorFromWindow(uptr, u32) { return THE_MONITOR; }
W32(uptr) MonitorFromPoint(Point p, u32 flags) {
    wake_desk();
    return flags || Rect{ 0, 0, g_screen.w, g_screen.h }.holds(p.x, p.y) ? THE_MONITOR : 0;
}
W32(uptr) MonitorFromRect(const Rect* r, u32 flags) {
    wake_desk();
    return flags || (r && !Rect{ 0, 0, g_screen.w, g_screen.h }.common(*r).empty()) ? THE_MONITOR : 0;
}
W32(i32) GetMonitorInfoW(uptr monitor, MonitorFacts* f) {
    wake_desk();
    if (monitor != THE_MONITOR || !f || f->size < sizeof(MonitorFacts)) return fail(ERROR_BAD_ARGUMENT);
    f->all = f->work = { 0, 0, g_screen.w, g_screen.h };
    f->flags = 1;
    if (f->size >= sizeof(MonitorFacts) + 64) (void)lstrcpynW(reinterpret_cast<u16*>(f + 1), lit(u"\\\\.\\DISPLAY1"), 32);
    return 1;
}
W32(i32) GetMonitorInfoA(uptr monitor, MonitorFacts* f) {
    if (!f) return 0;
    const u32 size = f->size;
    f->size = sizeof(MonitorFacts);
    const i32 r = GetMonitorInfoW(monitor, f);
    f->size = size;
    if (r && size >= sizeof(MonitorFacts) + 32) __builtin_memcpy(f + 1, "\\\\.\\DISPLAY1", 13);
    return r;
}
W32(i32) EnumDisplayMonitors(uptr dc, const Rect* clip, i32(PEHOST_WINAPI* each)(uptr, uptr, Rect*, iptr), iptr extra) {
    wake_desk();
    Rect all = { 0, 0, g_screen.w, g_screen.h };
    if (clip) all = all.common(*clip);
    return each ? each(THE_MONITOR, dc, &all, extra) : 0;
}
struct DisplayW {
    u32 size;
    u16 name[32], text[128];
    u32 flags;
    u16 id[128], key[128];
};
W32(i32) EnumDisplayDevicesW(const u16*, u32 index, DisplayW* d, u32) {
    if (index || !d) return 0;
    const u32 size = d->size;
    __builtin_memset(static_cast<void*>(d), 0, size < sizeof(*d) ? size : sizeof(*d));
    d->size = size;
    (void)lstrcpynW(d->name, lit(u"\\\\.\\DISPLAY1"), 32);
    (void)lstrcpynW(d->text, lit(u"Cornea"), 128);
    d->flags = 5;
    return 1;
}
struct ModeW {
    u16 name[32];
    u16 version, driver, size, extra;
    u32 fields;
    u8 various[16];
    i16 colour, duplex, y_resolution, tt, collate;
    u16 form[32];
    u16 log_pixels;
    u32 bits, w, h, flags, hertz;
    u32 rest[8];
};
static_assert(sizeof(ModeW) == 220);
W32(i32) EnumDisplaySettingsW(const u16*, u32 which, ModeW* m) {
    wake_desk();
    if (!m || (which && which < 0xFFFFFFFEu)) return 0;
    const u16 size = m->size;
    __builtin_memset(static_cast<void*>(m), 0, sizeof(*m));
    m->size = size ? size : sizeof(*m);
    m->version = m->driver = 0x401;
    m->fields = 0x5C0000;
    m->bits = 32;
    m->w = static_cast<u32>(g_screen.w);
    m->h = static_cast<u32>(g_screen.h);
    m->hertz = 60;
    return 1;
}
W32(i32) EnumDisplaySettingsExW(const u16* name, u32 which, ModeW* m, u32) { return EnumDisplaySettingsW(name, which, m); }
W32(i32) ChangeDisplaySettingsW(const ModeW*, u32) { return -2; }
W32(i32) ChangeDisplaySettingsExW(const u16*, const ModeW*, uptr, u32, void*) { return -2; }

inline i32 be_aware() {
    Hold hold;
    if (g_desk.first) return fail(5);
    g_screen.aware = true;
    g_screen.asked = false;
    take_look();
    return 1;
}
W32(i32) SetProcessDPIAware() { return be_aware(); }
W32(i32) IsProcessDPIAware() { return g_screen.aware; }
W32(i32) SetProcessDpiAwarenessContext(iptr context) { return context == -1 || context == -5 ? 1 : be_aware(); }
W32(iptr) SetThreadDpiAwarenessContext(iptr) { return g_screen.aware ? -2 : -1; }
W32(iptr) GetThreadDpiAwarenessContext() { return g_screen.aware ? -2 : -1; }
W32(iptr) GetWindowDpiAwarenessContext(uptr) { return g_screen.aware ? -2 : -1; }
W32(i32) GetAwarenessFromDpiAwarenessContext(iptr) { return g_screen.aware; }
W32(i32) AreDpiAwarenessContextsEqual(iptr a, iptr b) { return a == b; }
W32(i32) IsValidDpiAwarenessContext(iptr c) { return c <= -1 && c >= -5; }
W32(i32) EnableNonClientDpiScaling(uptr) { return 1; }
W32(u32) GetDpiForSystem() {
    wake_desk();
    return static_cast<u32>(dots_per_inch());
}
W32(u32) GetDpiForWindow(uptr h) { return IsWindow(h) ? GetDpiForSystem() : 0; }
W32(i32) SetProcessDpiAwareness(i32 how) { return how == 0 || be_aware() ? 0 : static_cast<i32>(0x80070005u); }
W32(i32) GetProcessDpiAwareness(uptr, i32* how) { return how ? (*how = g_screen.aware, 0) : static_cast<i32>(0x80070057u); }
W32(i32) GetDpiForMonitor(uptr, i32, u32* x, u32* y) {
    if (x) *x = GetDpiForSystem();
    if (y) *y = GetDpiForSystem();
    return 0;
}

W32(i32) SetScrollInfo(uptr h, i32 which, const ScrollInfo* s, i32 redraw) { return s ? set_bar(h, static_cast<u32>(which), *s, redraw != 0) : 0; }
W32(i32) GetScrollInfo(uptr h, i32 which, ScrollInfo* s) { return get_bar(h, static_cast<u32>(which), s); }
W32(i32) SetScrollPos(uptr h, i32 which, i32 at, i32 redraw) {
    ScrollInfo s{ sizeof(s), 4, 0, 0, 0, 0, 0 };
    (void)get_bar(h, static_cast<u32>(which), &s);
    const i32 old = s.at;
    s.at = at;
    (void)set_bar(h, static_cast<u32>(which), s, redraw != 0);
    return old;
}
W32(i32) GetScrollPos(uptr h, i32 which) {
    ScrollInfo s{ sizeof(s), 4, 0, 0, 0, 0, 0 };
    return get_bar(h, static_cast<u32>(which), &s) ? s.at : 0;
}
W32(i32) SetScrollRange(uptr h, i32 which, i32 low, i32 high, i32 redraw) {
    const ScrollInfo s{ sizeof(s), 1, low, high, 0, 0, 0 };
    (void)set_bar(h, static_cast<u32>(which), s, redraw != 0);
    return IsWindow(h);
}
W32(i32) GetScrollRange(uptr h, i32 which, i32* low, i32* high) {
    ScrollInfo s{ sizeof(s), 1, 0, 0, 0, 0, 0 };
    if (!get_bar(h, static_cast<u32>(which), &s)) return 0;
    if (low) *low = s.low;
    if (high) *high = s.high;
    return 1;
}
W32(i32) ShowScrollBar(uptr h, i32 which, i32 on) {
    if (which == static_cast<i32>(SB_CTL)) return ShowWindow(h, on ? 5 : 0), 1;
    const u32 bits = which == static_cast<i32>(SB_BOTH) ? WS_VSCROLL | WS_HSCROLL : which == static_cast<i32>(SB_VERT) ? WS_VSCROLL : WS_HSCROLL;
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        const u32 now = on ? w->style | bits : w->style & ~bits;
        if (now == w->style) return 1;
        w->style = now;
    }
    return place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
W32(i32) EnableScrollBar(uptr h, u32 which, u32 off) {
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return fail(ERROR_NO_WINDOW);
        for (u32 i = 0; i < 2; ++i) {
            if (which != SB_BOTH && (which == SB_CTL ? 0 : which) != i) continue;
            w->bars[i].off_low = off & 1;
            w->bars[i].off_high = off & 2;
        }
    }
    repaint_bar(h, which == SB_BOTH ? SB_VERT : which);
    return 1;
}
struct BarFacts {
    u32 size;
    Rect all;
    i32 button, thumb_low, thumb_high, spare;
    u32 state[6];
};
W32(i32) GetScrollBarInfo(uptr h, i32 object, BarFacts* f) {
    BarShape s;
    Point o;
    const u32 which = object == -5 ? SB_VERT : object == -6 ? SB_HORZ : SB_CTL;
    if (!f || !bar_place(h, which, &s, &o)) return 0;
    const u32 size = f->size;
    *f = {};
    f->size = size;
    f->all = s.all.moved(o.x, o.y);
    f->button = bar_side();
    f->thumb_low = s.stands ? s.thumb.top - s.all.top : s.thumb.left - s.all.left;
    f->thumb_high = s.stands ? s.thumb.bottom - s.all.top : s.thumb.right - s.all.left;
    return 1;
}
struct WindowFacts {
    u32 size;
    Rect all, client;
    u32 style, ex, state, border_x, border_y;
    u16 atom, version;
};
W32(i32) GetWindowInfo(uptr h, WindowFacts* f) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w || !f) return fail(ERROR_NO_WINDOW);
    const Point o = client_on_screen(*w);
    const u32 border = static_cast<u32>(frame_of(*w).left);
    *f = { sizeof(*f), window_on_screen(*w), client_rect(*w).moved(o.x, o.y), w->style, w->ex, g_desk.foreground == h, border, border, w->cls->atom, 0x0A00 };
    return 1;
}
struct ThreadFacts {
    u32 size, flags;
    uptr active, focus, capture, menu, moving, caret;
    Rect at;
};
W32(i32) GetGUIThreadInfo(u32, ThreadFacts* f) {
    if (!f) return 0;
    const Queue& q = my_queue();
    *f = { f->size, q.caret.window && q.caret.on ? 1u : 0, q.active, q.focus, q.capture, 0, 0, q.caret.window, q.caret.at };
    return 1;
}
W32(uptr) GetProcessWindowStation() { return 0x7001; }
W32(uptr) GetThreadDesktop(u32) { return 0x7002; }
W32(i32) GetUserObjectInformationW(uptr h, i32 what, void* out, u32 room, u32* needed) {
    const u16* name = h == 0x7001 ? lit(u"WinSta0") : lit(u"Default");
    const u32 bytes = what == 1 ? 12 : (length_of(name) + 1) * 2;
    if (needed) *needed = bytes;
    if (!out || room < bytes) return fail(122);
    if (what == 1) {
        const u32 flags[3] = { 0, 0, 1 };
        __builtin_memcpy(out, flags, 12);
    } else {
        __builtin_memcpy(out, name, bytes);
    }
    return 1;
}
W32(i32) CloseDesktop(uptr) { return 1; }
W32(i32) CloseWindowStation(uptr) { return 1; }
W32(uptr) OpenInputDesktop(u32, i32, u32) { return 0x7002; }
W32(i32) ShutdownBlockReasonCreate(uptr, const u16*) { return 1; }
W32(i32) ShutdownBlockReasonDestroy(uptr) { return 1; }
W32(i32) ExitWindowsEx(u32, u32) { return fail(5); }
W32(i32) LockWorkStation() { return fail(5); }
W32(i32) RegisterTouchWindow(uptr, u32) { return 1; }
W32(i32) UnregisterTouchWindow(uptr) { return 1; }
W32(i32) RegisterRawInputDevices(const void*, u32, u32) { return fail(ERROR_NOT_SUPPORTED); }
W32(uptr) RegisterPowerSettingNotification(uptr, const void*, u32) { return 0x7003; }
W32(i32) UnregisterPowerSettingNotification(uptr) { return 1; }
W32(i32) ChangeWindowMessageFilter(u32, u32) { return 1; }
W32(i32) ChangeWindowMessageFilterEx(uptr, u32, u32, void*) { return 1; }

#undef W32

}
