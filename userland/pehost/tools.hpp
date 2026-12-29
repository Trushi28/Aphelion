#pragma once
#include "filebox.hpp"

namespace pehost::gui {

using LayerProc = iptr(PEHOST_WINAPI*)(uptr, u32, uptr, iptr, uptr, uptr);
struct Layer {
    LayerProc proc;
    uptr id, data;
};
struct Layers {
    iptr under;
    u32 at, deep;
    bool ends;
    List<Layer> list;
};
inline Layers* layers_of(uptr h) { return reinterpret_cast<Layers*>(win32::GetPropW(h, lit(u"Aphelion layers"))); }

inline iptr go_under(uptr h, Layers& l, u32 message, uptr wp, iptr lp) {
    const u32 before = l.at;
    iptr r = 0;
    if (l.at) {
        const Layer one = l.list[--l.at];
        r = one.proc(h, message, wp, lp, one.id, one.data);
    } else {
        r = win32::CallWindowProcW(reinterpret_cast<Proc>(l.under), h, message, wp, lp);
    }
    l.at = before;
    return r;
}
PEHOST_WINAPI inline iptr layered_proc(uptr h, u32 message, uptr wp, iptr lp) {
    Layers* l = layers_of(h);
    if (!l) return def_proc(h, message, wp, lp);
    const u32 before = l->at;
    l->at = l->list.count;
    ++l->deep;
    const iptr r = go_under(h, *l, message, wp, lp);
    l->at = before;
    l->ends = l->ends || message == WM_NCDESTROY;
    if (--l->deep == 0 && l->ends) {
        (void)win32::RemovePropW(h, lit(u"Aphelion layers"));
        Hold hold;
        l->list.drop();
        give(l);
    }
    return r;
}

struct StatusData : Control {
    i32 edges[32];
    u32 parts;
    bool simple;
    u16* words[33];
    void free() {
        for (u16* w : words) give(w);
    }
};
inline Rect status_part(uptr h, const StatusData& s, u32 i) {
    const Rect r = client_of(h);
    const i32 left = i ? s.edges[i - 1] : 0, right = s.edges[i] < 0 ? r.right : least(s.edges[i], r.right);
    return { left, px(1), most(right, left), r.bottom };
}
inline void dock_low(uptr h) {
    const uptr up = parent_of(h);
    const Rect over = client_of(up);
    const i32 high = font_high(h) + px(10);
    (void)win32::SetWindowPos(h, 0, 0, over.bottom - high, over.w(), high, SWP_NOZORDER | SWP_NOACTIVATE);
}
PEHOST_WINAPI inline iptr status_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const auto with = [&](auto&& body) -> iptr {
        Hold hold;
        StatusData* s = data_of<StatusData>(h);
        return s ? static_cast<iptr>(body(*s)) : 0;
    };
    const auto keep = [&](u32 at, u16* text) {
        const iptr r = with([&](StatusData& s) {
            if (at > 32) return give(text), 0;
            give(s.words[at]);
            s.words[at] = text;
            return 1;
        });
        repaint(h);
        return r;
    };
    const auto place = [&] { return (wp & 0xFF) == 0xFF ? 32u : static_cast<u32>(wp & 0xFF); };
    switch (message) {
        case WM_CREATE: {
            {
                Hold hold;
                StatusData* s = give_data<StatusData>(h);
                if (!s) return -1;
                s->parts = 1;
                s->edges[0] = -1;
                Window* w = window_of(h);
                s->words[0] = w && w->text ? copy_text(w->text) : nullptr;
                if (w && !w->font) w->font = g_kit.stock[17];
            }
            dock_low(h);
            return 0;
        }
        case WM_SIZE: dock_low(h); repaint(h); return 0;
        case WM_SETFONT: set_font(h, wp, lp != 0); dock_low(h); return 0;
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            Painting p(h, wp);
            if (!p.dc) return 0;
            const Rect r = client_of(h);
            (void)win32::FillRect(p.dc, &r, win32::GetSysColorBrush(COLOR_FACE));
            on_board(p.dc, [&](Dc& d, Point o) { fill(d, Rect{ 0, 0, r.right, 1 }.moved(o.x, o.y), LINE); });
            (void)win32::SetBkMode(p.dc, TRANSPARENT);
            for (u32 i = 0; i < 32; ++i) {
                Rect at{};
                u16* text = nullptr;
                bool more = false, line = false;
                (void)with([&](StatusData& s) {
                    more = i < (s.simple ? 1 : s.parts);
                    if (!more) return 0;
                    at = s.simple ? r : status_part(h, s, i);
                    line = !s.simple && i + 1 < s.parts;
                    const u16* from = s.words[s.simple ? 32 : i];
                    text = from ? copy_text(from) : nullptr;
                    return 0;
                });
                if (!more) break;
                if (line) on_board(p.dc, [&](Dc& d, Point o) { fill(d, Rect{ at.right, px(5), at.right + 1, r.bottom - px(5) }.moved(o.x, o.y), LINE); });
                if (text) {
                    u32 tabs = 0;
                    const u16* words = text;
                    while (*words == '\t' && tabs < 2) ++words, ++tabs;
                    Rect in = at.grown(-px(8), 0);
                    (void)win32::DrawTextW(p.dc, words, -1, &in, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | (tabs == 1 ? DT_CENTER : tabs == 2 ? DT_RIGHT : 0));
                    Hold hold;
                    give(text);
                }
            }
            return 0;
        }
        case WM_SETTEXT: return keep(0, lp ? copy_text(reinterpret_cast<const u16*>(lp)) : nullptr);
        case 0x401: return keep(place(), lp ? copy_text(Wide(reinterpret_cast<const char*>(lp))) : nullptr);
        case 0x40B: return keep(place(), lp ? copy_text(reinterpret_cast<const u16*>(lp)) : nullptr);
        case 0x40C: case 0x403: return with([&](StatusData& s) { return place() <= 32 ? length_of(s.words[place()]) : 0; });
        case 0x40D: return with([&](StatusData& s) {
            const u16* t = place() <= 32 && s.words[place()] ? s.words[place()] : lit(u"");
            if (lp) (void)win32::lstrcpyW(reinterpret_cast<u16*>(lp), t);
            return length_of(t);
        });
        case 0x402: return with([&](StatusData& s) {
            const u16* t = place() <= 32 && s.words[place()] ? s.words[place()] : lit(u"");
            return lp ? to_bytes(t, length_of(t), reinterpret_cast<char*>(lp), length_of(t) * 3 + 1) : length_of(t);
        });
        case 0x404: {
            const iptr r = with([&](StatusData& s) {
                if (!wp || wp > 32 || !lp) return 0;
                s.parts = static_cast<u32>(wp);
                for (u32 i = 0; i < s.parts; ++i) s.edges[i] = reinterpret_cast<const i32*>(lp)[i];
                return 1;
            });
            repaint(h);
            return r;
        }
        case 0x406: return with([&](StatusData& s) {
            for (u32 i = 0; lp && i < wp && i < s.parts; ++i) reinterpret_cast<i32*>(lp)[i] = s.edges[i];
            return s.parts;
        });
        case 0x407:
            if (lp) reinterpret_cast<i32*>(lp)[0] = 0, reinterpret_cast<i32*>(lp)[1] = 2, reinterpret_cast<i32*>(lp)[2] = 2;
            return lp != 0;
        case 0x409:
            (void)with([&](StatusData& s) { return s.simple = wp != 0; });
            repaint(h);
            return 0;
        case 0x40A: return with([&](StatusData& s) {
            if (wp >= s.parts || !lp) return 0;
            *reinterpret_cast<Rect*>(lp) = status_part(h, s, static_cast<u32>(wp));
            return 1;
        });
        case 0x40E: return with([&](StatusData& s) { return s.simple; });
        default: return def_proc(h, message, wp, lp);
    }
}

struct ProgressData : Control {
    i32 low, high, at, step;
    u32 bar, back, state;
    bool runs;
    void free() {}
};
PEHOST_WINAPI inline iptr progress_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const auto with = [&](auto&& body) -> iptr {
        Hold hold;
        ProgressData* p = data_of<ProgressData>(h);
        return p ? static_cast<iptr>(body(*p)) : 0;
    };
    const auto change = [&](auto&& body) {
        const iptr r = with(body);
        repaint(h);
        return r;
    };
    const auto put = [](ProgressData& p, i64 v) {
        const i32 old = p.at;
        p.at = static_cast<i32>(v < p.low ? p.low : v > p.high ? p.high : v);
        return old;
    };
    switch (message) {
        case WM_NCCREATE: {
            Hold hold;
            if (ProgressData* p = give_data<ProgressData>(h)) {
                p->high = 100;
                p->step = 10;
                p->bar = p->back = CLR_INVALID;
                p->state = 1;
            }
            if (Window* w = window_of(h)) w->style &= ~WS_BORDER;
            return def_proc(h, message, wp, lp);
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            Painting p(h, wp);
            if (!p.dc) return 0;
            const Rect r = client_of(h);
            (void)win32::FillRect(p.dc, &r, win32::GetSysColorBrush(COLOR_FACE));
            ProgressData d{};
            (void)with([&](ProgressData& from) { return d = from, 0; });
            const bool tall = style_bits(h) & 4;
            const i64 span = most(d.high - d.low, 1), done = d.at - d.low;
            Rect full = r;
            if (tall) full.top = static_cast<i32>(r.bottom - r.h() * done / span);
            else full.right = static_cast<i32>(r.left + r.w() * done / span);
            if (d.runs) {
                const i32 wide = r.w() / 4, from = static_cast<i32>(now_ms() / 8 % static_cast<u64>(most(r.w() + wide, 1))) - wide;
                full = Rect{ from, r.top, from + wide, r.bottom }.common(r);
            }
            const i32 bend = least(least(r.w(), r.h()) / 2, px(5));
            on_board(p.dc, [&](Dc& to, Point o) {
                fill_round(to, r.moved(o.x, o.y), bend, d.back == CLR_INVALID ? 0xDCE0EA : rgb_of(d.back));
                if (full.w() > 0 && full.h() > 0) fill_round(to, full.moved(o.x, o.y), least(bend, least(full.w(), full.h()) / 2), d.state == 2 ? 0xD64545 : d.state == 3 ? 0xF2B233 : d.bar == CLR_INVALID ? ACCENT : rgb_of(d.bar));
            });
            return 0;
        }
        case WM_TIMER: repaint(h); return 0;
        case 0x401: return change([&](ProgressData& p) {
            const u32 old = static_cast<u32>(p.low & 0xFFFF) | static_cast<u32>(p.high) << 16;
            p.low = static_cast<i32>(lp & 0xFFFF);
            p.high = static_cast<i32>(lp >> 16 & 0xFFFF);
            (void)put(p, p.at);
            return old;
        });
        case 0x406: return change([&](ProgressData& p) {
            const u32 old = static_cast<u32>(p.low & 0xFFFF) | static_cast<u32>(p.high) << 16;
            p.low = static_cast<i32>(wp);
            p.high = static_cast<i32>(lp);
            (void)put(p, p.at);
            return old;
        });
        case 0x402: return change([&](ProgressData& p) { return put(p, static_cast<i32>(wp)); });
        case 0x403: return change([&](ProgressData& p) { return put(p, static_cast<i64>(p.at) + static_cast<i32>(wp)); });
        case 0x404: return with([&](ProgressData& p) {
            const i32 old = p.step;
            p.step = static_cast<i32>(wp);
            return old;
        });
        case 0x405: return change([&](ProgressData& p) {
            const i64 next = static_cast<i64>(p.at) + p.step;
            return put(p, next > p.high ? p.low + (next - p.high) : next);
        });
        case 0x407: return with([&](ProgressData& p) {
            if (lp) reinterpret_cast<i32*>(lp)[0] = p.low, reinterpret_cast<i32*>(lp)[1] = p.high;
            return wp ? p.low : p.high;
        });
        case 0x408: return with([&](ProgressData& p) { return p.at; });
        case 0x409: case 0x2001: return change([&](ProgressData& p) {
            u32& which = message == 0x409 ? p.bar : p.back;
            const u32 old = which;
            which = static_cast<u32>(lp);
            return old;
        });
        case 0x40A:
            (void)change([&](ProgressData& p) { return p.runs = wp != 0; });
            if (wp) (void)win32::SetTimer(h, 1, 30, nullptr);
            else (void)win32::KillTimer(h, 1);
            return 1;
        case 0x410: return change([&](ProgressData& p) {
            const u32 old = p.state;
            p.state = static_cast<u32>(wp);
            return old;
        });
        case 0x411: return with([&](ProgressData& p) { return p.state; });
        default: return def_proc(h, message, wp, lp);
    }
}

struct SliderData : Control {
    i32 low, high, at, line, page, every;
    bool held, focus, paged;
    void free() {}
};
struct SliderLook {
    Rect rail, knob;
    i32 from, to;
};
inline SliderLook slider_look(const Rect& r, const SliderData& s, bool tall, bool ticks) {
    const i32 half = px(7), from = (tall ? r.top : r.left) + half + px(4), to = most((tall ? r.bottom : r.right) - half - px(4), from);
    const i64 span = most(s.high - s.low, 1);
    const i32 at = static_cast<i32>(from + (to - from) * static_cast<i64>(s.at - s.low) / span), mid = ((tall ? r.w() : r.h()) - (ticks ? px(8) : 0)) / 2, thin = px(2);
    if (tall) return { { mid - thin, from, mid + thin, to }, { mid - half, at - half, mid + half, at + half }, from, to };
    return { { from, mid - thin, to, mid + thin }, { at - half, mid - half, at + half, mid + half }, from, to };
}
PEHOST_WINAPI inline iptr slider_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const auto with = [&](auto&& body) -> iptr {
        Hold hold;
        SliderData* s = data_of<SliderData>(h);
        return s ? static_cast<iptr>(body(*s)) : 0;
    };
    const auto change = [&](auto&& body) {
        const iptr r = with(body);
        repaint(h);
        return r;
    };
    const u32 style = style_bits(h);
    const bool tall = style & 2, ticks = !(style & 0x10);
    const auto look = [&] {
        SliderLook l{};
        const Rect r = client_of(h);
        (void)with([&](SliderData& s) { return l = slider_look(r, s, tall, ticks), 0; });
        return l;
    };
    const auto go = [&](i64 to, u32 code) {
        i32 now = 0;
        (void)change([&](SliderData& s) { return now = s.at = static_cast<i32>(to < s.low ? s.low : to > s.high ? s.high : to); });
        (void)deliver(parent_of(h), tall ? WM_VSCROLL : WM_HSCROLL, code | (code == 4 || code == 5 ? static_cast<uptr>(now & 0xFFFF) << 16 : 0), static_cast<iptr>(h));
    };
    const auto field = [&](i32 SliderData::*what, i32 v) {
        return change([&](SliderData& s) {
            const i32 old = s.*what;
            s.*what = v;
            s.paged = s.paged || what == &SliderData::page;
            if (!s.paged) s.page = most((s.high - s.low) / 5, 1);
            s.at = within(s.at, s.low, most(s.high, s.low));
            return old;
        });
    };
    switch (message) {
        case WM_NCCREATE: {
            Hold hold;
            if (SliderData* s = give_data<SliderData>(h)) *static_cast<SliderData*>(s) = [&] {
                SliderData d = *s;
                d.high = 100;
                d.line = 1;
                d.page = 20;
                d.every = 1;
                return d;
            }();
            return def_proc(h, message, wp, lp);
        }
        case WM_ERASEBKGND: return 1;
        case WM_GETDLGCODE: return 1;
        case WM_ENABLE: repaint(h); return 0;
        case WM_SETFOCUS: case WM_KILLFOCUS: (void)change([&](SliderData& s) { return s.focus = message == WM_SETFOCUS; }); return 0;
        case WM_PAINT: {
            Painting p(h, wp);
            if (!p.dc) return 0;
            const Rect r = client_of(h);
            (void)win32::FillRect(p.dc, &r, back_brush(h, p.dc, WM_CTLCOLORSTATIC));
            SliderData s{};
            (void)with([&](SliderData& from) { return s = from, 0; });
            const SliderLook l = slider_look(r, s, tall, ticks);
            const bool off = style & WS_DISABLED;
            on_board(p.dc, [&](Dc& d, Point o) {
                fill_round(d, l.rail.moved(o.x, o.y), px(2), 0xC9CFDD);
                Rect done = l.rail;
                if (tall) done.bottom = most(l.knob.top, done.top);
                else done.right = most(l.knob.left, done.left);
                if (!off && done.w() > 0 && done.h() > 0) fill_round(d, done.moved(o.x, o.y), px(2), ACCENT);
                if (ticks && style & 1 && s.high > s.low) {
                    const i32 count = (s.high - s.low) / most(s.every, 1);
                    for (i32 i = 0; i <= count && count * px(3) <= l.to - l.from; ++i) {
                        const i32 at = static_cast<i32>(l.from + static_cast<i64>(l.to - l.from) * i * most(s.every, 1) / (s.high - s.low));
                        const Rect t = tall ? Rect{ l.knob.right + px(3), at, l.knob.right + px(7), at + 1 } : Rect{ at, l.knob.bottom + px(3), at + 1, l.knob.bottom + px(7) };
                        fill(d, t.moved(o.x, o.y), 0x9AA3B8);
                    }
                }
                disc(d, l.knob.moved(o.x, o.y), off ? 0xB4BCCD : ACCENT);
                if (!s.held) disc(d, l.knob.grown(-px(s.focus ? 4 : 3), -px(s.focus ? 4 : 3)).moved(o.x, o.y), 0xFFFFFF);
            });
            return 0;
        }
        case WM_LBUTTONDOWN: {
            (void)win32::SetFocus(h);
            const SliderLook l = look();
            const Point at = { low_of(lp), high_of(lp) };
            if (l.knob.holds(at.x, at.y)) {
                (void)win32::SetCapture(h);
                (void)change([](SliderData& s) { return s.held = true; });
                return 0;
            }
            i32 now = 0, page = 0;
            (void)with([&](SliderData& s) { return now = s.at, page = s.page, 0; });
            const bool before = tall ? at.y < l.knob.top : at.x < l.knob.left;
            go(static_cast<i64>(now) + (before ? -page : page), before ? 2 : 3);
            go(static_cast<i64>(now) + (before ? -page : page), 8);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (!with([](SliderData& s) { return s.held; })) return 0;
            const SliderLook l = look();
            i64 to = 0;
            (void)with([&](SliderData& s) {
                const i64 span = most(l.to - l.from, 1), way = (tall ? high_of(lp) : low_of(lp)) - l.from;
                to = s.low + (way * (s.high - s.low) + (way < 0 ? -span : span) / 2) / span;
                return 0;
            });
            go(to, 5);
            return 0;
        }
        case WM_LBUTTONUP:
            if (!with([](SliderData& s) { return s.held; })) return 0;
            (void)win32::ReleaseCapture();
            return 0;
        case WM_CAPTURECHANGED:
            if (change([](SliderData& s) {
                    const bool was = s.held;
                    s.held = false;
                    return was;
                })) {
                const iptr now = with([](SliderData& s) { return s.at; });
                go(now, 4);
                go(now, 8);
            }
            return 0;
        case WM_KEYDOWN: {
            i64 to = 0;
            u32 code = 0;
            (void)with([&](SliderData& s) {
                switch (wp) {
                    case VK_LEFT: case VK_UP: to = static_cast<i64>(s.at) - s.line; code = 0; break;
                    case VK_RIGHT: case VK_DOWN: to = static_cast<i64>(s.at) + s.line; code = 1; break;
                    case VK_PRIOR: to = static_cast<i64>(s.at) - s.page; code = 2; break;
                    case VK_NEXT: to = static_cast<i64>(s.at) + s.page; code = 3; break;
                    case VK_HOME: to = s.low; code = 6; break;
                    case VK_END: to = s.high; code = 7; break;
                    default: code = 99; break;
                }
                return 0;
            });
            if (code != 99 && with([&](SliderData& s) { return (to < s.low ? s.low : to > s.high ? s.high : to) != s.at; })) go(to, code);
            return 0;
        }
        case WM_KEYUP:
            if (wp >= VK_PRIOR && wp <= VK_DOWN) go(with([](SliderData& s) { return s.at; }), 8);
            return 0;
        case 0x400: return with([](SliderData& s) { return s.at; });
        case 0x401: return with([](SliderData& s) { return s.low; });
        case 0x402: return with([](SliderData& s) { return s.high; });
        case 0x405: return change([&](SliderData& s) { return s.at = within(static_cast<i32>(lp), s.low, most(s.high, s.low)), 0; });
        case 0x406: return change([&](SliderData& s) {
            s.low = low_of(lp);
            s.high = high_of(lp);
            if (!s.paged) s.page = most((s.high - s.low) / 5, 1);
            return s.at = within(s.at, s.low, most(s.high, s.low)), 0;
        });
        case 0x407: return field(&SliderData::low, static_cast<i32>(lp));
        case 0x408: return field(&SliderData::high, static_cast<i32>(lp));
        case 0x410: return with([](SliderData& s) { return (s.high - s.low) / most(s.every, 1) + 1; });
        case 0x414: return field(&SliderData::every, static_cast<i32>(wp));
        case 0x415: return field(&SliderData::page, static_cast<i32>(lp));
        case 0x416: return with([](SliderData& s) { return s.page; });
        case 0x417: return field(&SliderData::line, static_cast<i32>(lp));
        case 0x418: return with([](SliderData& s) { return s.line; });
        case 0x419:
            if (lp) *reinterpret_cast<Rect*>(lp) = look().knob;
            return 0;
        default: return def_proc(h, message, wp, lp);
    }
}

inline void add_tools() {
    add_own("msctls_statusbar32", 0, status_proc, CS_DBLCLKS | CS_HREDRAW, 32512, 0);
    add_own("msctls_progress32", 0, progress_proc, CS_HREDRAW | CS_VREDRAW, 32512, 0);
    add_own("msctls_trackbar32", 0, slider_proc, CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, 32512, 0);
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(i32) SetWindowSubclass(uptr h, gui::LayerProc proc, uptr id, uptr data) {
    if (!proc || !IsWindow(h)) return 0;
    gui::Layers* l = gui::layers_of(h);
    if (!l) {
        l = static_cast<gui::Layers*>(gui::take(sizeof(gui::Layers)));
        if (!l) return 0;
        __builtin_memset(static_cast<void*>(l), 0, sizeof(*l));
        (void)SetPropW(h, gui::lit(u"Aphelion layers"), reinterpret_cast<uptr>(l));
        l->under = SetWindowLongPtrW(h, -4, reinterpret_cast<iptr>(&gui::layered_proc));
    }
    for (gui::Layer& one : l->list)
        if (one.proc == proc && one.id == id) return one.data = data, 1;
    return l->list.push({ proc, id, data });
}
W32(i32) GetWindowSubclass(uptr h, gui::LayerProc proc, uptr id, uptr* data) {
    if (gui::Layers* l = gui::layers_of(h))
        for (const gui::Layer& one : l->list)
            if (one.proc == proc && one.id == id) return data ? (*data = one.data, 1) : 1;
    return 0;
}
W32(i32) RemoveWindowSubclass(uptr h, gui::LayerProc proc, uptr id) {
    gui::Layers* l = gui::layers_of(h);
    for (u32 i = 0; l && i < l->list.count; ++i)
        if (l->list[i].proc == proc && l->list[i].id == id) {
            l->list.remove(i);
            if (l->at > i) --l->at;
            return 1;
        }
    return 0;
}
W32(iptr) DefSubclassProc(uptr h, u32 message, uptr wp, iptr lp) {
    gui::Layers* l = gui::layers_of(h);
    return l ? gui::go_under(h, *l, message, wp, lp) : gui::def_proc(h, message, wp, lp);
}

#undef W32

}
