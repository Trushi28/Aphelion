#pragma once
#include "windows.hpp"

namespace pehost::gui {

constexpr u32 VK_LBUTTON = 1, VK_RBUTTON = 2, VK_MBUTTON = 4, VK_X1 = 5, VK_X2 = 6, VK_BACK = 8, VK_TAB = 9, VK_RETURN = 13, VK_SHIFT = 16, VK_CONTROL = 17, VK_MENU = 18, VK_PAUSE = 19, VK_CAPITAL = 20, VK_ESCAPE = 27, VK_SPACE = 32,
              VK_PRIOR = 33, VK_NEXT = 34, VK_END = 35, VK_HOME = 36, VK_LEFT = 37, VK_UP = 38, VK_RIGHT = 39, VK_DOWN = 40, VK_INSERT = 45, VK_DELETE = 46, VK_APPS = 93, VK_NUMPAD0 = 96, VK_F1 = 112, VK_F4 = 115, VK_F10 = 121,
              VK_NUMLOCK = 144, VK_PACKET = 0xE7;
constexpr u8 HELD_SHIFT = 1, HELD_CTRL = 2, HELD_ALT = 4, HELD_ALTGR = 8;
constexpr u32 PM_REMOVE = 1;

struct Stroke_ {
    u32 vk;
    bool extended;
};
inline Stroke_ key_from_usage(u32 code, u32 letter) {
    if (code >= 0x04 && code <= 0x1D) return { 'A' + code - 4, false };
    if (code >= 0x1E && code <= 0x26) return { '1' + code - 0x1E, false };
    if (code >= 0x3A && code <= 0x45) return { VK_F1 + code - 0x3A, false };
    if (code >= 0x68 && code <= 0x73) return { 124 + code - 0x68, false };
    if (code >= 0x59 && code <= 0x63) {
        constexpr u8 AWAY[11] = { 35, 40, 34, 37, 12, 39, 36, 38, 33, 45, 46 };
        if (!letter) return { AWAY[code - 0x59], false };
        return { code == 0x62 ? VK_NUMPAD0 : code == 0x63 ? 110u : VK_NUMPAD0 + 1 + code - 0x59, false };
    }
    constexpr u8 NAMED_KEYS[] = { '0', 13, 27, 8, 9, 32, 0xBD, 0xBB, 0xDB, 0xDD, 0xDC, 0xDC, 0xBA, 0xDE, 0xC0, 0xBC, 0xBE, 0xBF, 20 };
    if (code >= 0x27 && code <= 0x39) return { NAMED_KEYS[code - 0x27], false };
    constexpr u8 FAR_KEYS[] = { 44, 145, 19, 45, 36, 33, 46, 35, 34, 39, 37, 40, 38, 144, 111, 106, 109, 107, 13 };
    if (code >= 0x46 && code <= 0x58) return { FAR_KEYS[code - 0x46], (code >= 0x49 && code <= 0x54) || code == 0x58 };
    switch (code) {
        case 0x64: return { 0xE2, false };
        case 0x65: return { VK_APPS, true };
        case 0xE0: return { 0xA2, false };
        case 0xE1: return { 0xA0, false };
        case 0xE2: return { 0xA4, false };
        case 0xE3: return { 0x5B, true };
        case 0xE4: return { 0xA3, true };
        case 0xE5: return { 0xA1, false };
        case 0xE6: return { 0xA5, true };
        case 0xE7: return { 0x5C, true };
        default: return { letter ? VK_PACKET : 0, false };
    }
}

inline u32 plain_key(u32 vk) { return vk == 0xA0 || vk == 0xA1 ? VK_SHIFT : vk == 0xA2 || vk == 0xA3 ? VK_CONTROL : vk == 0xA4 || vk == 0xA5 ? VK_MENU : vk; }

inline void feel_key(u8 (&keys)[256], u32 vk, bool down) {
    const u32 whole_ = plain_key(vk);
    for (const u32 k : { vk, whole_ }) {
        if (down && !(keys[k] & 0x80)) keys[k] ^= 1;
        keys[k] = static_cast<u8>(down ? keys[k] | 0x80 : keys[k] & ~0x80);
        if (vk == whole_) break;
    }
    if (!down && whole_ != vk) {
        const u32 other = vk ^ 1;
        if (keys[other] & 0x80) keys[whole_] |= 0x80;
    }
}
inline void feel_held(u8 (&keys)[256], u8 held) {
    constexpr u32 PAIRS[3][3] = { { HELD_SHIFT, VK_SHIFT, 0xA0 }, { HELD_CTRL, VK_CONTROL, 0xA2 }, { HELD_ALT, VK_MENU, 0xA4 } };
    for (const auto& p : PAIRS) {
        const bool down = held & p[0];
        if (down == ((keys[p[1]] & 0x80) != 0)) continue;
        keys[p[1]] = static_cast<u8>(down ? keys[p[1]] | 0x80 : keys[p[1]] & ~0x80);
        if (down) keys[p[2]] |= 0x80;
        else keys[p[2]] &= 0x7F, keys[p[2] + 1] &= 0x7F;
    }
}

inline uptr mouse_keys(const Queue& q) {
    return (q.keys[VK_LBUTTON] & 0x80 ? 1u : 0u) | (q.keys[VK_RBUTTON] & 0x80 ? 2u : 0u) | (q.keys[VK_SHIFT] & 0x80 ? 4u : 0u) | (q.keys[VK_CONTROL] & 0x80 ? 8u : 0u) | (q.keys[VK_MBUTTON] & 0x80 ? 16u : 0u) |
           (q.keys[VK_X1] & 0x80 ? 32u : 0u) | (q.keys[VK_X2] & 0x80 ? 64u : 0u);
}

inline uptr hit_window(uptr top, Point screen, i32* code) {
    uptr at = top;
    *code = HTNOWHERE;
    for (;;) {
        uptr found = 0;
        List<uptr> tries{};
        {
            Hold hold;
            const Window* w = window_of(at);
            if (!w) break;
            const Point o = client_on_screen(*w);
            const i32 x = screen.x - o.x, y = screen.y - o.y;
            if (client_rect(*w).holds(x, y))
                for (const Window* c = w->child; c; c = c->next)
                    if ((c->style & WS_VISIBLE) && !(c->style & WS_DISABLED) && c->rect.holds(x, y)) (void)tries.push(c->self);
        }
        for (const uptr h : tries) {
            const iptr r = deliver(h, WM_NCHITTEST, 0, pair_of(screen.x, screen.y));
            if (r == HTTRANSPARENT) continue;
            *code = static_cast<i32>(r);
            found = h;
            break;
        }
        {
            Hold hold;
            tries.drop();
        }
        if (!found) break;
        at = found;
    }
    if (at == top) *code = static_cast<i32>(deliver(top, WM_NCHITTEST, 0, pair_of(screen.x, screen.y)));
    return at;
}

inline void apply_cursor(Queue& q) {
    Hold hold;
    const Icon* i = icon_of(q.cursor);
    const Shape s = q.cursor_hides > 0 || !i ? Shape::None : i->shape;
    if (Window* w = window_of(q.pointer_in))
        if (w->top) set_shape(w->top->pane, s);
}

inline bool fits(const Msg& m, uptr window, u32 low, u32 high) {
    if (window == static_cast<uptr>(-1)) {
        if (m.window) return false;
    } else if (window) {
        Hold hold;
        const Window *f = window_of(window), *w = window_of(m.window);
        if (!w || !f || !grows_in(f, w)) return false;
    }
    if (!low && !high) return true;
    return m.message >= low && m.message <= high;
}

enum class Took : u8 { Nothing, Message, Later };

inline Took key_message(Queue& q, const Input& e, Msg* out, bool remove, uptr window, u32 low, u32 high) {
    Stroke_ k = key_from_usage(e.code, e.letter);
    if (!k.vk) return Took::Nothing;
    const bool up = e.how == 0, alt = (e.held & HELD_ALT) && !(e.held & HELD_CTRL), is_alt = plain_key(k.vk) == VK_MENU;
    const bool system = is_alt ? !(e.held & HELD_CTRL) : alt || (k.vk == VK_F10 && !(e.held & (HELD_CTRL)));
    uptr to = 0;
    {
        Hold hold;
        const Window* f = window_of(q.focus);
        const Window* a = window_of(q.active ? q.active : e.window);
        to = f ? f->self : a ? a->self : 0;
        if (!to) return Took::Nothing;
    }
    const u32 scan = desktop::key_of(plain_key(k.vk) == VK_SHIFT && k.vk == 0xA1 ? VK_SHIFT : plain_key(k.vk)).scan;
    const u32 l = 1u | (k.vk == 0xA1 ? 54 : scan) << 16 | (k.extended ? 1u << 24 : 0) | (alt || (is_alt && !up) ? 1u << 29 : 0) | (e.how == 2 || up ? 1u << 30 : 0) | (up ? 1u << 31 : 0);
    *out = { to, up ? system ? WM_SYSKEYUP : WM_KEYUP : system ? WM_SYSKEYDOWN : WM_KEYDOWN, plain_key(k.vk), static_cast<iptr>(static_cast<i32>(l)), e.time, q.pointer };
    if (k.vk == VK_PACKET) out->w = VK_PACKET;
    if (!fits(*out, window, low, high)) return Took::Later;
    if (remove) {
        feel_key(q.keys, k.vk, !up);
        feel_held(q.keys, is_alt || plain_key(k.vk) == VK_SHIFT || plain_key(k.vk) == VK_CONTROL ? static_cast<u8>((q.keys[VK_SHIFT] & 0x80 ? HELD_SHIFT : 0) | (q.keys[VK_CONTROL] & 0x80 ? HELD_CTRL : 0) | (q.keys[VK_MENU] & 0x80 ? HELD_ALT : 0)) : e.held);
        if (!up) q.struck = { static_cast<u32>(out->w), e.letter, e.held, e.time };
    }
    return Took::Message;
}

inline Took mouse_message(Queue& q, const Input& e, Msg* out, bool remove, uptr window, u32 low, u32 high) {
    Point screen = q.pointer;
    uptr top = e.window;
    {
        Hold hold;
        Window* w = window_of(top);
        if (!w || !w->top) return Took::Nothing;
        if (e.did != Did::Wheel) {
            const Point o = pane_origin(*w);
            screen = { o.x + from_device(*w->top, e.at.x), o.y + from_device(*w->top, e.at.y) };
        }
    }
    if (remove) {
        q.pointer = screen;
        q.pointer_in = top;
    }
    if (e.did == Did::Wheel) {
        if (remove) {
            Hold hold;
            const Window* w = window_of(top);
            const i32 notch = most(w && w->top ? w->top->pane.scale * 60 / 100 : 60, 1);
            q.wheel[0] -= e.at.y * 120 / notch;
            q.wheel[1] += e.at.x * 120 / notch;
        }
        for (u32 i = 0; i < 2; ++i) {
            const i32 whole_ = q.wheel[i] / 120 * 120;
            if (!whole_) continue;
            const uptr to = i == 0 && q.focus ? q.focus : top;
            i32 code = 0;
            const uptr under = hit_window(top, screen, &code);
            *out = { under ? under : to, i == 0 ? WM_MOUSEWHEEL : WM_MOUSEHWHEEL, static_cast<uptr>(static_cast<u32>(whole_) << 16) | mouse_keys(q), pair_of(screen.x, screen.y), e.time, screen };
            if (remove) q.wheel[i] -= whole_;
            return fits(*out, window, low, high) ? Took::Message : Took::Nothing;
        }
        return Took::Nothing;
    }
    if (e.did == Did::Leave) {
        if (!q.track.window || !(q.track.flags & 2)) return Took::Nothing;
        *out = { q.track.window, WM_MOUSELEAVE, 0, 0, e.time, screen };
        if (remove) q.track = {};
        return Took::Message;
    }
    const u32 vk = e.button == 1 ? VK_LBUTTON : e.button == 2 ? VK_RBUTTON : e.button == 3 ? VK_MBUTTON : e.button == 4 ? VK_X1 : VK_X2;
    const bool down = e.did == Did::Down, moves = e.did == Did::Move;
    i32 code = HTCLIENT;
    uptr to = 0;
    {
        Hold hold;
        const Window* c = window_of(q.capture);
        to = c ? c->self : 0;
        const Window* w = window_of(top);
        if (!to && w && (w->style & WS_DISABLED)) {
            if (remove && !moves) {
                q.keys[vk] = static_cast<u8>(down ? q.keys[vk] | 0x80 : q.keys[vk] & ~0x80);
            }
            return Took::Nothing;
        }
    }
    const bool captured = to != 0;
    if (!captured) to = hit_window(top, screen, &code);
    Point client = screen;
    u32 style = 0;
    {
        Hold hold;
        const Window* w = window_of(to);
        if (!w) return Took::Nothing;
        const Point o = client_on_screen(*w);
        client = { screen.x - o.x, screen.y - o.y };
        style = w->cls->style;
    }
    const u32 base = moves ? WM_MOUSEMOVE : (e.button == 1 ? WM_LBUTTONDOWN : e.button == 2 ? WM_RBUTTONDOWN : e.button == 3 ? WM_MBUTTONDOWN : WM_XBUTTONDOWN) + (down ? 0 : 1);
    u32 message = base;
    const bool again = down && (e.clicks & 1) == 0 && q.last_click.window == to && q.last_click.message == base;
    const bool in_client = captured || code == HTCLIENT;
    if (again && ((style & CS_DBLCLKS) || !in_client)) message += 2;
    const u32 extra = e.button > 3 ? (e.button - 3) << 16 : 0;
    if (in_client) {
        *out = { to, message, 0, pair_of(client.x, client.y), e.time, screen };
    } else {
        *out = { to, message - WM_MOUSEMOVE + WM_NCMOUSEMOVE, static_cast<uptr>(code), pair_of(screen.x, screen.y), e.time, screen };
    }
    if (!fits(*out, window, low, high)) return Took::Later;
    if (!remove) {
        if (in_client) out->w = mouse_keys(q) | extra;
        return Took::Message;
    }
    if (!moves) q.keys[vk] = static_cast<u8>(down ? q.keys[vk] | 0x80 : q.keys[vk] & ~0x80);
    feel_held(q.keys, e.held);
    if (in_client) out->w = mouse_keys(q) | extra;
    if (down) q.last_click = { to, base, e.time, screen };
    if (q.track.window && (q.track.flags & 2) && q.track.window != to) {
        (void)post(q, { q.track.window, WM_MOUSELEAVE, 0, 0, e.time, screen });
        q.track = {};
    }
    if (!captured) {
        if (down) {
            (void)deliver(to, WM_PARENTNOTIFY, 0, 0);
            const iptr r = deliver(to, WM_MOUSEACTIVATE, top, pair_of(code, static_cast<i32>(message)));
            if (r != 3 && r != 4 && q.active != top) {
                bool may = false;
                {
                    Hold hold;
                    const Window* w = window_of(top);
                    may = w && !(w->ex & WS_EX_NOACTIVATE) && !(w->top && w->top->leaf);
                }
                if (may) activate(q, top, 2);
            }
            if (r == 2 || r == 4) return Took::Nothing;
        }
        (void)deliver(to, WM_SETCURSOR, to, pair_of(code, static_cast<i32>(message)));
    }
    return Took::Message;
}

inline Took window_event(Queue& q, const Input& e) {
    switch (e.did) {
        /// Every window has its own channel, so news of two windows come in any order, and old ones may be wrong by now.
        /// News about a first picture may come when the program has opened its next window already.
        /// While two of our windows say that they are in front, the news that ends it is on its way.
        case Did::Front: {
            uptr to = 0;
            bool shut = false, comes = e.how != 0;
            {
                Hold hold;
                Window* w = window_of(e.window);
                const auto claims = [](const Window* o) { return o && o->top && !o->top->leaf && o->top->pane.talk && o->top->pane.front; };
                if (!w || (w->top && w->top->leaf)) return Took::Nothing;
                const Window* now = window_of(q.active);
                const bool ahead = now && now != w && now->top && !now->top->leaf && now->top->pane.talk && !now->top->pane.greeted && (now->style & WS_VISIBLE);
                if (e.how && e.first && ahead) return Took::Nothing;
                if (w->top && w->top->pane.talk && w->top->pane.front != (e.how != 0)) return Took::Nothing;
                if (e.how && now != w && claims(now)) return Took::Nothing;
                for (Window* o = g_desk.first; !e.how && q.active == e.window && o; o = o->next)
                    if (o->queue == w->queue && claims(o)) {
                        w = o;
                        comes = true;
                        break;
                    }
                shut = (w->style & WS_DISABLED) != 0;
                to = w->self;
                for (const Window* o = g_desk.first; shut && o; o = o->next)
                    if (o->owner == w && (o->style & WS_VISIBLE) && !(o->style & WS_DISABLED) && !(o->top && o->top->leaf)) {
                        to = o->self;
                        break;
                    }
            }
            if (comes) {
                if (shut && to == q.active) lift(to);
                activate(q, to, 1, !shut);
            } else if (q.active == e.window) {
                for (u8& k : q.keys) k &= 1;
                if (q.capture) {
                    const uptr c = q.capture;
                    q.capture = 0;
                    (void)deliver(c, WM_CAPTURECHANGED, 0, 0);
                }
                activate(q, 0, 0);
            }
            return Took::Nothing;
        }
        case Did::Close: {
            bool leaf = false, off = false;
            {
                Hold hold;
                const Window* w = window_of(e.window);
                if (!w) return Took::Nothing;
                leaf = w->top && w->top->leaf;
                off = (w->style & WS_DISABLED) != 0;
            }
            if (leaf) (void)deliver(e.window, WM_LEAF_CLOSE, 0, 0);
            else if (!off) (void)post_to(e.window, WM_SYSCOMMAND, 0xF060, 0);
            return Took::Nothing;
        }
        case Did::Size: {
            i32 w_ = 0, h_ = 0;
            {
                Hold hold;
                Window* w = window_of(e.window);
                if (!w || !w->top) return Took::Nothing;
                const Frame f = frame_of(*w);
                Top& t = *w->top;
                const bool wished = e.at.x == t.pane.wanted.w && e.at.y == t.pane.wanted.h;
                w_ = (wished ? t.size.w : from_device(t, e.at.x)) + f.left + f.right;
                h_ = (wished ? t.size.h : from_device(t, e.at.y)) + f.top + f.bottom;
                t.pane.wanted = { e.at.x, e.at.y };
                t.dirt.add({ 0, 0, t.size.w, t.size.h });
            }
            (void)place_window(e.window, 0, 0, 0, w_, h_, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE, true);
            return Took::Nothing;
        }
        case Did::Lost: {
            Hold hold;
            if (Window* w = window_of(e.window); w && w->top) w->top->dirt.add({ 0, 0, w->top->size.w, w->top->size.h });
            return Took::Nothing;
        }
        case Did::Gone: {
            bool leaf = false;
            {
                Hold hold;
                const Window* w = window_of(e.window);
                if (!w) return Took::Nothing;
                leaf = w->top && w->top->leaf;
            }
            if (leaf) (void)deliver(e.window, WM_LEAF_CLOSE, 1, 0);
            else (void)post_to(e.window, WM_CLOSE, 0, 0);
            return Took::Nothing;
        }
        default: return Took::Nothing;
    }
}

inline void blink(Queue& q, u64 now) {
    if (!q.caret.window || now < q.caret.next) return;
    Hold hold;
    q.caret.on = !q.caret.on;
    q.caret.next = now + 530;
    if (!q.caret.hides) touch_caret(q);
}

inline bool pull(Msg* out, uptr window, u32 low, u32 high, bool remove, bool wait, u64 until = ~0ull) {
    Queue& q = my_queue();
    const i32 index = my_index();
    if (window && window != static_cast<uptr>(-1)) {
        Hold hold;
        if (!window_of(window)) {
            set_last_error(ERROR_NO_WINDOW);
            out->message = WM_NULL;
            return true;
        }
    }
    for (;;) {
        serve_calls(q);
        {
            Hold hold;
            hear_all(q, index);
            for (u32 i = 0; i < q.posted.count; ++i) {
                const Msg m = q.posted[i];
                if (!fits(m, window, low, high)) continue;
                if (m.window && !window_of(m.window)) {
                    q.posted.remove(i--);
                    continue;
                }
                *out = m;
                q.time = m.time;
                if (remove) q.posted.remove(i);
                return true;
            }
            if (q.quits) {
                *out = { 0, WM_QUIT, static_cast<uptr>(q.quit_code), 0, static_cast<u32>(now_ms()), q.pointer };
                if (remove) q.quits = false;
                return true;
            }
        }
        for (u32 i = 0;;) {
            Input e{};
            {
                Hold hold;
                if (i >= q.input.count) break;
                e = q.input[i];
            }
            const bool plain = e.did == Did::Key || e.did <= Did::Side;
            if (!plain) {
                {
                    Hold hold;
                    q.input.remove(i);
                }
                (void)window_event(q, e);
                continue;
            }
            const Took t = e.did == Did::Key ? key_message(q, e, out, remove, window, low, high) : mouse_message(q, e, out, remove, window, low, high);
            if (t == Took::Later) {
                ++i;
                continue;
            }
            if (remove || t == Took::Nothing) {
                Hold hold;
                if (i < q.input.count) q.input.remove(i);
            }
            if (t == Took::Message) {
                q.time = out->time;
                return true;
            }
        }
        {
            Hold hold;
            if (q.posted.count || q.calls || q.quits) {
                bool any = q.calls != nullptr || q.quits;
                for (const Msg& m : q.posted) any = any || fits(m, window, low, high);
                if (any) continue;
            }
            Window* p = !low && !high ? next_to_paint(g_desk.first, index, true) : low <= WM_PAINT && high >= WM_PAINT ? next_to_paint(g_desk.first, index, true) : nullptr;
            if (p && window && window != static_cast<uptr>(-1) && !grows_in(window_of(window), p)) p = next_to_paint(window_of(window), index, false);
            if (p && window != static_cast<uptr>(-1)) {
                *out = { p->self, WM_PAINT, 0, 0, static_cast<u32>(now_ms()), q.pointer };
                return true;
            }
        }
        const u64 now = now_ms();
        blink(q, now);
        u64 next = until;
        {
            Hold hold;
            for (Timer& t : q.timers) {
                if (now < t.due) {
                    next = t.due < next ? t.due : next;
                    continue;
                }
                const Msg m = { t.window, t.system ? WM_SYSTIMER : WM_TIMER, t.id, static_cast<iptr>(reinterpret_cast<uptr>(t.proc)), static_cast<u32>(now), q.pointer };
                if (!fits(m, window, low, high)) continue;
                *out = m;
                if (remove) t.due = now + t.period;
                q.time = m.time;
                return true;
            }
            if (q.track.window && (q.track.flags & 1) && q.track.since) {
                if (now >= q.track.since + q.track.hover) {
                    const Window* w = window_of(q.track.window);
                    const Point o = w ? client_on_screen(*w) : Point{};
                    *out = { q.track.window, WM_MOUSEHOVER, mouse_keys(q), pair_of(q.pointer.x - o.x, q.pointer.y - o.y), static_cast<u32>(now), q.pointer };
                    q.track.flags &= ~1u;
                    if (!q.track.flags) q.track = {};
                    return true;
                }
                const u64 due = q.track.since + q.track.hover;
                next = due < next ? due : next;
            }
        }
        if (q.caret.window && q.caret.next < next) next = q.caret.next;
        show_all(index);
        if (!wait || now >= until) return false;
        wait_for_more(q, index, next == ~0ull ? ~0ull : next > now ? next - now : 0);
    }
}

inline iptr give_out(const Msg& m, bool wide) {
    if (m.message == WM_TIMER && m.l) {
        no_lock_held();
        reinterpret_cast<void(PEHOST_WINAPI*)(uptr, u32, uptr, u32)>(static_cast<uptr>(m.l))(m.window, m.message, m.w, static_cast<u32>(now_ms()));
        return 0;
    }
    if (!m.window) return 0;
    const iptr r = call_window(m.window, m.message, m.w, m.l, wide);
    if (m.message == WM_PAINT) {
        Hold hold;
        if (Window* w = window_of(m.window)) w->frame = false;
    }
    return r;
}

inline bool to_letters(Queue& q, const Msg& m) {
    if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return false;
    const bool system = m.message == WM_SYSKEYDOWN;
    const bool control = q.keys[VK_CONTROL] & 0x80, alt = q.keys[VK_MENU] & 0x80;
    const u32 vk = static_cast<u32>(m.w);
    u32 letter = 0;
    const bool fresh = q.struck.vk == vk && q.struck.time == m.time;
    if (vk == VK_RETURN) letter = control ? '\n' : '\r';
    else if (vk == VK_BACK) letter = control ? 0x7F : '\b';
    else if (vk == VK_TAB || vk == VK_ESCAPE) letter = vk;
    else if (control && !alt && vk >= 'A' && vk <= 'Z') letter = vk - 'A' + 1;
    else if (fresh && q.struck.letter && (!control || alt)) letter = q.struck.letter;
    else {
        u16 out[2] = {};
        if (win32::ToAscii(vk, 0, q.keys, out, 0) == 1) letter = out[0];
    }
    if (!letter || (letter < 0x20 && vk == VK_PACKET)) return false;
    Msg c = m;
    c.message = system ? WM_SYSCHAR : WM_CHAR;
    u16 units[2] = { static_cast<u16>(letter), 0 };
    u32 n = 1;
    if (letter >= 0x10000) {
        units[0] = static_cast<u16>(0xD800 + ((letter - 0x10000) >> 10));
        units[1] = static_cast<u16>(0xDC00 + (letter & 0x3FF));
        n = 2;
    }
    Hold hold;
    for (u32 i = 0; i < n; ++i) {
        c.w = units[i];
        if (!q.posted.push(c)) return false;
    }
    return true;
}

inline bool is_down(const Queue& q, u32 vk) { return (q.keys[vk] & 0x80) != 0; }

}
