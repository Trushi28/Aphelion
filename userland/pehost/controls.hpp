#pragma once
#include "user32.hpp"

namespace pehost::gui {

struct Control {
    void (*drop)(Control*);
};

template <typename T>
T* data_of(uptr h) {
    const Window* w = window_of(h);
    return w ? static_cast<T*>(w->data) : nullptr;
}
template <typename T>
T* give_data(uptr h) {
    Window* w = window_of(h);
    if (!w) return nullptr;
    if (w->data) return static_cast<T*>(w->data);
    T* d = static_cast<T*>(take(sizeof(T)));
    if (!d) return nullptr;
    __builtin_memset(static_cast<void*>(d), 0, sizeof(T));
    d->drop = [](Control* c) { static_cast<T*>(c)->free(); };
    w->data = d;
    return d;
}
inline void free_control(Window& w) {
    if (!w.data) return;
    Control* c = static_cast<Control*>(w.data);
    c->drop(c);
    give(c);
    w.data = nullptr;
}

inline u32 style_bits(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return w ? w->style : 0;
}
inline uptr parent_of(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return !w ? 0 : is_child(*w) ? (w->parent ? w->parent->self : 0) : w->owner ? w->owner->self : 0;
}
inline u32 id_of(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return w && is_child(*w) ? static_cast<u32>(w->menu & 0xFFFF) : 0;
}
inline iptr notify(uptr h, u32 code) {
    const uptr up = parent_of(h);
    return up ? deliver(up, WM_COMMAND, id_of(h) | static_cast<uptr>(code) << 16, static_cast<iptr>(h)) : 0;
}
inline Rect client_of(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return w ? client_rect(*w) : Rect{};
}
inline uptr font_for(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return w && w->font && font_of(w->font) ? w->font : g_kit.stock[13];
}
inline void repaint(uptr h) { (void)win32::InvalidateRect(h, nullptr, 0); }

inline uptr back_brush(uptr h, uptr dc, u32 message) {
    const uptr up = parent_of(h);
    const iptr r = up ? deliver(up, message, dc, static_cast<iptr>(h)) : 0;
    return r ? static_cast<uptr>(r) : static_cast<uptr>(def_proc(h, message, dc, static_cast<iptr>(h)));
}

struct Painting {
    uptr h, dc;
    PaintFacts facts;
    bool own;
    uptr old;
    Painting(uptr window, uptr given) : h(window), dc(given), facts{}, own(!given), old(0) {
        if (own) dc = begin_paint(h, &facts);
        if (dc) old = win32::SelectObject(dc, font_for(h));
    }
    Painting(const Painting&) = delete;
    Painting& operator=(const Painting&) = delete;
    ~Painting() {
        if (dc && old) (void)win32::SelectObject(dc, old);
        if (own && dc) (void)win32::EndPaint(h, &facts);
    }
};

template <typename Draw>
void on_board(uptr dc, Draw&& draw) {
    Hold hold;
    if (Dc* d = dc_of(dc)) draw(*d, d->origin);
}

inline void set_font(uptr h, uptr font, bool redraw) {
    {
        Hold hold;
        if (Window* w = window_of(h)) w->font = font;
    }
    if (redraw) repaint(h);
}

inline Size measure(uptr h, const u16* text, i32 n, u32 flags, i32 width) {
    const uptr dc = win32::GetDC(h), old = win32::SelectObject(dc, font_for(h));
    Rect r = { 0, 0, width, 0 };
    (void)win32::DrawTextW(dc, text, n, &r, flags | DT_CALCRECT);
    (void)win32::SelectObject(dc, old);
    Hold hold;
    if (Dc* d = dc_of(dc)) destroy(d);
    return { r.w(), r.h() };
}
inline i32 font_high(uptr h) {
    Hold hold;
    const Font* f = font_of(font_for(h));
    if (!f) return px(16);
    const Metrics m = metrics_of(style_of(nullptr, f->log));
    return m.ascent + m.descent;
}

inline u16* text_copy(uptr h) {
    Hold hold;
    const Window* w = window_of(h);
    return copy_text(w && w->text ? w->text : lit(u""));
}
struct Words {
    u16* at;
    explicit Words(uptr h) : at(text_copy(h)) {}
    Words(const Words&) = delete;
    Words& operator=(const Words&) = delete;
    ~Words() {
        Hold hold;
        give(at);
    }
};

struct ButtonData : Control {
    u32 check;
    bool down, hot, focus, key, in;
    uptr image;
    bool image_is_icon;
    void free() {}
};

constexpr u32 BS_DEFPUSH = 1, BS_CHECK = 2, BS_AUTOCHECK = 3, BS_RADIO = 4, BS_3STATE = 5, BS_AUTO3STATE = 6, BS_GROUP = 7, BS_AUTORADIO = 9, BS_OWNERDRAW = 11, BS_LEFTTEXT = 0x20, BS_ICON = 0x40, BS_BITMAP = 0x80, BS_PUSHLIKE = 0x1000,
              BS_MULTILINE = 0x2000, BS_NOTIFY = 0x4000;

inline bool is_checky(u32 style) { return ((style & 15) >= BS_CHECK && (style & 15) <= BS_AUTO3STATE) || (style & 15) == BS_AUTORADIO; }

inline Size picture_size(uptr image, bool icon) {
    Hold hold;
    if (icon) {
        const Icon* i = icon_of(image);
        return i ? Size{ i->w, i->h } : Size{};
    }
    const Bitmap* b = bitmap_of(image);
    return b ? Size{ b->board.w, b->board.h } : Size{};
}
inline void draw_picture(uptr dc, i32 x, i32 y, uptr image, bool icon) {
    if (icon) {
        (void)win32::DrawIconEx(dc, x, y, image, 0, 0, 0, 0, 3);
        return;
    }
    const uptr from = win32::CreateCompatibleDC(dc), old = win32::SelectObject(from, image);
    const Size s = picture_size(image, false);
    (void)win32::BitBlt(dc, x, y, s.w, s.h, from, 0, 0, 0xCC0020);
    (void)win32::SelectObject(from, old);
    (void)win32::DeleteDC(from);
}

inline void paint_button(uptr h, uptr given) {
    Painting p(h, given);
    if (!p.dc) return;
    ButtonData b{};
    u32 style = 0;
    {
        Hold hold;
        if (const ButtonData* d = data_of<ButtonData>(h)) b = *d;
        style = style_bits(h);
    }
    const Rect r = client_of(h);
    const u32 kind = style & 15;
    const bool off = style & WS_DISABLED;
    const Words words(h);
    (void)win32::SetBkMode(p.dc, TRANSPARENT);
    if (kind == BS_OWNERDRAW) {
        const DrawFacts f{ 4, id_of(h), 0, 1, (b.down ? 1u : 0) | (off ? 4u : 0) | (b.focus ? 16u : 0), h, p.dc, r, 0 };
        (void)deliver(parent_of(h), WM_DRAWITEM, f.control, reinterpret_cast<iptr>(&f));
        return;
    }
    const u32 ink = off ? win32::GetSysColor(COLOR_GRAYTEXT) : 0;
    if (kind == BS_GROUP) {
        const uptr brush = back_brush(h, p.dc, WM_CTLCOLORSTATIC);
        const i32 high = font_high(h);
        const Size t = measure(h, words.at, -1, DT_SINGLELINE, 0);
        on_board(p.dc, [&](Dc& d, Point o) { ring_round(d, Rect{ r.left, r.top + high / 2, r.right, r.bottom }.moved(o.x, o.y), px(5), LINE, CLR_INVALID, 1); });
        if (words.at && *words.at) {
            Rect at = { r.left + px(9), r.top, least(r.left + px(9) + t.w + px(4), r.right - px(4)), r.top + high };
            (void)win32::FillRect(p.dc, &at, brush);
            at.left += px(2);
            if (off) (void)win32::SetTextColor(p.dc, ink);
            (void)win32::SetBkMode(p.dc, TRANSPARENT);
            (void)win32::DrawTextW(p.dc, words.at, -1, &at, DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        return;
    }
    const bool checky = is_checky(style), pushy = !checky || (style & BS_PUSHLIKE);
    const Mood mood{ off, b.down && b.in, b.check == 1, b.hot, b.check == 2, false, b.focus };
    if (pushy) {
        const uptr brush = back_brush(h, p.dc, WM_CTLCOLORBTN);
        (void)win32::FillRect(p.dc, &r, brush);
        Mood m = mood;
        m.first = kind == BS_DEFPUSH && !off;
        on_board(p.dc, [&](Dc& d, Point o) { push_face(d, r.moved(o.x, o.y), m); });
        (void)win32::SetTextColor(p.dc, off ? ink : 0x30211B);
        (void)win32::SetBkMode(p.dc, TRANSPARENT);
        if (b.image && (style & (BS_ICON | BS_BITMAP) || !words.at || !*words.at)) {
            const Size s = picture_size(b.image, b.image_is_icon);
            draw_picture(p.dc, (r.w() - s.w) / 2 + (mood.down ? 1 : 0), (r.h() - s.h) / 2 + (mood.down ? 1 : 0), b.image, b.image_is_icon);
            return;
        }
        const u32 side = style >> 8 & 3, wrap = style & BS_MULTILINE ? DT_WORDBREAK : DT_SINGLELINE;
        Rect at = r.grown(-px(5), -px(2));
        if (b.image) {
            const Size s = picture_size(b.image, b.image_is_icon), t = measure(h, words.at, -1, DT_SINGLELINE, 0);
            const i32 x = most((r.w() - s.w - t.w - px(6)) / 2, px(4));
            draw_picture(p.dc, x, (r.h() - s.h) / 2, b.image, b.image_is_icon);
            at.left = x + s.w + px(6);
        }
        if (wrap == DT_WORDBREAK) {
            const Size t = measure(h, words.at, -1, DT_WORDBREAK, at.w());
            at.top = most(r.top + (r.h() - t.h) / 2, at.top);
        }
        if (mood.down) at = at.moved(0, 1);
        (void)win32::DrawTextW(p.dc, words.at, -1, &at, wrap | DT_VCENTER | (side == 1 || b.image ? 0 : side == 2 ? DT_RIGHT : DT_CENTER));
        return;
    }
    const uptr brush = back_brush(h, p.dc, WM_CTLCOLORSTATIC);
    (void)win32::FillRect(p.dc, &r, brush);
    const i32 side = px(13), high = font_high(h);
    const bool top_ = (style & 0xC00) == 0x400, multi = style & BS_MULTILINE;
    Rect at = { r.left + side + px(5), r.top, r.right, r.bottom }, sign = { r.left, r.top, r.left + side, r.bottom };
    if (style & BS_LEFTTEXT) {
        at = { r.left, r.top, r.right - side - px(5), r.bottom };
        sign = { r.right - side, r.top, r.right, r.bottom };
    }
    const Size t = multi ? measure(h, words.at, -1, DT_WORDBREAK, at.w()) : Size{ 0, high };
    if (multi) at.top = top_ ? r.top : most(r.top + (r.h() - t.h) / 2, r.top);
    sign.top = multi || top_ ? at.top + most((high - side) / 2, 0) : r.top + (r.h() - side) / 2;
    sign.bottom = sign.top + side;
    const bool radio = kind == BS_RADIO || kind == BS_AUTORADIO;
    on_board(p.dc, [&](Dc& d, Point o) {
        if (radio) radio_face(d, sign.moved(o.x, o.y), mood);
        else check_face(d, sign.moved(o.x, o.y), mood);
    });
    if (off) (void)win32::SetTextColor(p.dc, ink);
    (void)win32::SetBkMode(p.dc, TRANSPARENT);
    (void)win32::DrawTextW(p.dc, words.at, -1, &at, multi ? DT_WORDBREAK : DT_SINGLELINE | (top_ ? 0 : DT_VCENTER));
}

inline void set_check(uptr h, u32 v) {
    {
        Hold hold;
        ButtonData* b = data_of<ButtonData>(h);
        if (!b || b->check == v) return;
        b->check = v;
        if (Window* w = window_of(h); w && ((w->style & 15) == BS_RADIO || (w->style & 15) == BS_AUTORADIO)) w->style = v ? w->style | WS_TABSTOP : w->style & ~WS_TABSTOP;
    }
    repaint(h);
}

inline void leave_group(uptr h) {
    List<uptr> others{};
    {
        Hold hold;
        const Window* w = window_of(h);
        if (!w || !w->parent) return;
        const Window* first = nullptr;
        for (const Window* c = w->parent->child; c; c = c->next) {
            if ((c->style & WS_GROUP) || !first) first = c;
            if (c == w) break;
        }
        for (const Window* c = first; c && (c == first || !(c->style & WS_GROUP)); c = c->next)
            if (c != w && c->proc == w->cls->proc && c->cls == w->cls && (c->style & 15) == BS_AUTORADIO) (void)others.push(c->self);
    }
    for (const uptr o : others) (void)deliver(o, 0xF1, 0, 0);
    Hold hold;
    others.drop();
}

inline void click_button(uptr h) {
    const u32 kind = style_bits(h) & 15;
    u32 now = 0;
    {
        Hold hold;
        const ButtonData* b = data_of<ButtonData>(h);
        if (!b) return;
        now = b->check;
    }
    if (kind == BS_AUTOCHECK) set_check(h, now ? 0 : 1);
    if (kind == BS_AUTO3STATE) set_check(h, (now + 1) % 3);
    if (kind == BS_AUTORADIO) {
        leave_group(h);
        set_check(h, 1);
    }
    (void)notify(h, 0);
}

PEHOST_WINAPI inline iptr button_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const auto press = [h](bool down, bool in) {
        {
            Hold hold;
            ButtonData* b = data_of<ButtonData>(h);
            if (!b || (b->down == down && b->in == in)) return;
            b->down = down;
            b->in = in;
        }
        repaint(h);
    };
    const u32 kind = style_bits(h) & 15;
    switch (message) {
        case WM_NCCREATE: {
            Hold hold;
            (void)give_data<ButtonData>(h);
            return def_proc(h, message, wp, lp);
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: paint_button(h, wp); return 0;
        case WM_PRINTCLIENT: paint_button(h, wp); return 0;
        case WM_SETFONT: set_font(h, wp, lp != 0); return 0;
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_SETTEXT: {
            const iptr r = def_proc(h, message, wp, lp);
            repaint(h);
            return r;
        }
        case WM_ENABLE: repaint(h); return 0;
        case WM_NCHITTEST: return kind == BS_GROUP ? HTTRANSPARENT : def_proc(h, message, wp, lp);
        case WM_GETDLGCODE: return kind == BS_GROUP ? 0x100 : kind == BS_DEFPUSH ? 0x2010 : kind == 0 ? 0x2020 : kind == BS_RADIO || kind == BS_AUTORADIO ? 0x2040 : 0x2000;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
            if (kind == BS_GROUP) return 0;
            if (message == WM_LBUTTONDBLCLK && (kind == BS_RADIO || kind == BS_OWNERDRAW || (style_bits(h) & BS_NOTIFY))) return notify(h, 5), 0;
            (void)win32::SetFocus(h);
            (void)win32::SetCapture(h);
            press(true, true);
            return 0;
        case WM_MOUSEMOVE: {
            const bool in = client_of(h).holds(low_of(lp), high_of(lp));
            bool down = false, hot = false;
            {
                Hold hold;
                ButtonData* b = data_of<ButtonData>(h);
                if (!b) return 0;
                down = b->down;
                hot = b->hot;
                b->hot = in;
            }
            if (down) press(true, in);
            else if (!hot && kind != BS_GROUP) {
                win32::TrackFacts t{ sizeof(t), 2, h, 0 };
                (void)win32::TrackMouseEvent(&t);
                repaint(h);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            {
                Hold hold;
                if (ButtonData* b = data_of<ButtonData>(h)) b->hot = false;
            }
            repaint(h);
            return 0;
        }
        case WM_LBUTTONUP: {
            bool was = false;
            {
                Hold hold;
                const ButtonData* b = data_of<ButtonData>(h);
                was = b && b->down && !b->key;
            }
            if (!was) return 0;
            press(false, false);
            (void)win32::ReleaseCapture();
            if (client_of(h).holds(low_of(lp), high_of(lp))) click_button(h);
            return 0;
        }
        case WM_CAPTURECHANGED: press(false, false); return 0;
        case WM_KEYDOWN:
            if (wp == VK_SPACE) {
                {
                    Hold hold;
                    if (ButtonData* b = data_of<ButtonData>(h)) b->key = true;
                }
                press(true, true);
            }
            return 0;
        case WM_KEYUP: {
            bool was = false;
            {
                Hold hold;
                ButtonData* b = data_of<ButtonData>(h);
                was = b && b->key && wp == VK_SPACE;
                if (was) b->key = false;
            }
            if (!was) return 0;
            press(false, false);
            click_button(h);
            return 0;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS: {
            {
                Hold hold;
                if (ButtonData* b = data_of<ButtonData>(h)) {
                    b->focus = message == WM_SETFOCUS;
                    if (!b->focus) b->key = false;
                }
            }
            if (message == WM_KILLFOCUS) press(false, false);
            if (message == WM_SETFOCUS && kind == BS_AUTORADIO && !(my_queue().keys[VK_LBUTTON] & 0x80)) {
                bool set = true;
                {
                    Hold hold;
                    if (const ButtonData* b = data_of<ButtonData>(h)) set = b->check;
                }
                if (!set && my_queue().struck.vk >= VK_LEFT && my_queue().struck.vk <= VK_DOWN && my_queue().keys[my_queue().struck.vk] & 0x80) click_button(h);
            }
            if (style_bits(h) & BS_NOTIFY) (void)notify(h, message == WM_SETFOCUS ? 6 : 7);
            repaint(h);
            return 0;
        }
        case 0xF0: { Hold hold; const ButtonData* b = data_of<ButtonData>(h); return b ? static_cast<iptr>(b->check) : 0; }
        case 0xF1:
            if (is_checky(style_bits(h))) set_check(h, static_cast<u32>(wp > 2 ? 2 : wp));
            return 0;
        case 0xF2: { Hold hold; const ButtonData* b = data_of<ButtonData>(h); return b ? static_cast<iptr>(b->check | (b->down && b->in ? 4u : 0) | (b->focus ? 8u : 0)) : 0; }
        case 0xF3: press(wp != 0, wp != 0); return 0;
        case 0xF4: {
            Hold hold;
            if (Window* w = window_of(h)) w->style = (w->style & 0xFFFF0000u) | (static_cast<u32>(wp) & 0xFFFF);
            repaint(h);
            return 0;
        }
        case 0xF5:
            (void)deliver(h, WM_LBUTTONDOWN, 1, 0);
            (void)deliver(h, WM_LBUTTONUP, 0, 0);
            return 0;
        case 0xF6: { Hold hold; const ButtonData* b = data_of<ButtonData>(h); return b ? static_cast<iptr>(b->image) : 0; }
        case 0xF7: {
            uptr old = 0;
            {
                Hold hold;
                ButtonData* b = data_of<ButtonData>(h);
                if (!b) return 0;
                old = b->image;
                b->image = static_cast<uptr>(lp);
                b->image_is_icon = wp == 1;
            }
            repaint(h);
            return static_cast<iptr>(old);
        }
        case 0x1601: {
            const Words words(h);
            const Size t = measure(h, words.at, -1, DT_SINGLELINE, 0);
            Size* s = reinterpret_cast<Size*>(lp);
            *s = is_checky(style_bits(h)) ? Size{ t.w + px(20), most(t.h, px(15)) } : Size{ t.w + px(20), t.h + px(10) };
            return 1;
        }
        default: return def_proc(h, message, wp, lp);
    }
}

struct LabelData : Control {
    uptr image;
    void free() {}
};

inline void paint_label(uptr h, uptr given) {
    Painting p(h, given);
    if (!p.dc) return;
    const u32 style = style_bits(h), kind = style & 31;
    Rect r = client_of(h);
    if (kind == 13) {
        const DrawFacts f{ 5, id_of(h), 0, 1, style & WS_DISABLED ? 4u : 0, h, p.dc, r, 0 };
        (void)deliver(parent_of(h), WM_DRAWITEM, f.control, reinterpret_cast<iptr>(&f));
        return;
    }
    const uptr brush = back_brush(h, p.dc, WM_CTLCOLORSTATIC);
    if (kind >= 4 && kind <= 9) {
        const u32 rgb = kind == 4 || kind == 7 ? 0x3A4152 : kind == 5 || kind == 8 ? theme(16) : 0xFFFFFF;
        if (kind >= 7) (void)win32::FillRect(p.dc, &r, brush);
        on_board(p.dc, [&](Dc& d, Point o) {
            const Rect at = r.moved(o.x, o.y);
            if (kind <= 6) {
                fill(d, at, rgb);
                return;
            }
            for (const Rect& s : { Rect{ at.left, at.top, at.right, at.top + 1 }, Rect{ at.left, at.bottom - 1, at.right, at.bottom }, Rect{ at.left, at.top, at.left + 1, at.bottom }, Rect{ at.right - 1, at.top, at.right, at.bottom } }) fill(d, s, rgb);
        });
        return;
    }
    (void)win32::FillRect(p.dc, &r, brush);
    if (kind >= 16 && kind <= 18) {
        on_board(p.dc, [&](Dc& d, Point o) {
            const Rect at = r.moved(o.x, o.y);
            if (kind == 16) fill(d, { at.left, at.top, at.right, at.top + 1 }, LINE);
            else if (kind == 17) fill(d, { at.left, at.top, at.left + 1, at.bottom }, LINE);
            else ring_round(d, at, px(3), LINE, CLR_INVALID, 1);
        });
        return;
    }
    if (kind == 3 || kind == 14) {
        uptr image = 0;
        {
            Hold hold;
            if (const LabelData* d = data_of<LabelData>(h)) image = d->image;
        }
        if (!image) return;
        const Size s = picture_size(image, kind == 3);
        const bool centre = style & 0x200;
        draw_picture(p.dc, centre ? (r.w() - s.w) / 2 : 0, centre ? (r.h() - s.h) / 2 : 0, image, kind == 3);
        return;
    }
    const Words words(h);
    if (style & WS_DISABLED) (void)win32::SetTextColor(p.dc, win32::GetSysColor(COLOR_GRAYTEXT));
    u32 flags = kind == 1 ? DT_CENTER | DT_WORDBREAK : kind == 2 ? DT_RIGHT | DT_WORDBREAK : kind == 0 ? DT_WORDBREAK : kind == 11 ? DT_SINGLELINE : 0;
    if (style & 0x80) flags |= DT_NOPREFIX;
    if (style & 0xC000) flags = (flags & ~DT_WORDBREAK) | DT_SINGLELINE | ((style & 0xC000) == 0x8000 ? DT_PATH_ELLIPSIS : DT_END_ELLIPSIS);
    if (style & 0x200) {
        flags |= DT_VCENTER;
        bool one = true;
        for (const u16* c = words.at; c && *c; ++c) one = one && *c != '\n';
        if (one) flags = (flags & ~DT_WORDBREAK) | DT_SINGLELINE;
    }
    (void)win32::DrawTextW(p.dc, words.at, -1, &r, flags | DT_EXPANDTABS);
}

inline uptr set_label_image(uptr h, uptr image) {
    uptr old = 0;
    const u32 style = style_bits(h);
    {
        Hold hold;
        LabelData* d = data_of<LabelData>(h);
        if (!d) return 0;
        old = d->image;
        d->image = image;
    }
    if (image && !(style & 0x240)) {
        const Size s = picture_size(image, (style & 31) == 3);
        (void)place_window(h, 0, 0, 0, s.w, s.h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    (void)win32::InvalidateRect(h, nullptr, 1);
    return old;
}

PEHOST_WINAPI inline iptr label_proc(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_NCCREATE: {
            Hold hold;
            (void)give_data<LabelData>(h);
            return def_proc(h, message, wp, lp);
        }
        case WM_CREATE: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            const u32 kind = c.style & 31;
            if ((kind != 3 && kind != 14) || !c.name) return 0;
            const u16* name = static_cast<const u16*>(c.name);
            if (!is_number(name) && name[0] == 0xFFFF) name = numbered(name[1]);
            if (!is_number(name) && !*name) return 0;
            uptr image = 0;
            if (kind == 3) {
                image = win32::LoadIconW(c.module, name);
                if (!image) image = win32::LoadCursorW(c.module, name);
            } else {
                image = win32::LoadBitmapW(c.module, name);
            }
            if (image) (void)set_label_image(h, image);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: case WM_PRINTCLIENT: paint_label(h, wp); return 0;
        case WM_SETFONT: set_font(h, wp, lp != 0); return 0;
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_SETTEXT: {
            const iptr r = def_proc(h, message, wp, lp);
            repaint(h);
            return r;
        }
        case WM_ENABLE: repaint(h); return 0;
        case WM_GETDLGCODE: return 0x100;
        case WM_NCHITTEST: return style_bits(h) & 0x100 ? def_proc(h, message, wp, lp) : HTTRANSPARENT;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            if (style_bits(h) & 0x100) (void)notify(h, message == WM_LBUTTONDOWN ? 0 : 1);
            return 0;
        case 0x170: return static_cast<iptr>(set_label_image(h, wp));
        case 0x172: return static_cast<iptr>(set_label_image(h, static_cast<uptr>(lp)));
        case 0x171: case 0x173: { Hold hold; const LabelData* d = data_of<LabelData>(h); return d ? static_cast<iptr>(d->image) : 0; }
        default: return def_proc(h, message, wp, lp);
    }
}

PEHOST_WINAPI inline iptr bar_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const bool stands = style_bits(h) & 1;
    switch (message) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: case WM_PRINTCLIENT: {
            Painting p(h, wp);
            if (!p.dc) return 0;
            Hold hold;
            const Window* w = window_of(h);
            Dc* d = dc_of(p.dc);
            if (!w || !d) return 0;
            Bar b = w->bars[0];
            if (w->style & WS_DISABLED) b.off_low = b.off_high = true;
            paint_bar(*d, bar_shape(client_rect(*w).moved(d->origin.x, d->origin.y), stands, b), g_pressed.window == h ? g_pressed.part : 0);
            return 0;
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
            Point at = { low_of(lp), high_of(lp) };
            (void)win32::ClientToScreen(h, &at);
            if (style_bits(h) & WS_TABSTOP) (void)win32::SetFocus(h);
            track_bar(h, SB_CTL, at);
            return 0;
        }
        case WM_ENABLE: repaint(h); return 0;
        case WM_GETDLGCODE: return 1;
        case WM_KEYDOWN: {
            u32 code = SB_ENDSCROLL;
            switch (wp) {
                case VK_UP: case VK_LEFT: code = SB_LINEUP; break;
                case VK_DOWN: case VK_RIGHT: code = SB_LINEDOWN; break;
                case VK_PRIOR: code = SB_PAGEUP; break;
                case VK_NEXT: code = SB_PAGEDOWN; break;
                case VK_HOME: code = SB_TOP; break;
                case VK_END: code = SB_BOTTOM; break;
                default: return 0;
            }
            (void)deliver(parent_of(h), stands ? WM_VSCROLL : WM_HSCROLL, code, static_cast<iptr>(h));
            return 0;
        }
        case 0xE0: return win32::SetScrollPos(h, SB_CTL, static_cast<i32>(wp), lp != 0);
        case 0xE1: return win32::GetScrollPos(h, SB_CTL);
        case 0xE2: case 0xE6: return win32::SetScrollRange(h, SB_CTL, static_cast<i32>(wp), static_cast<i32>(lp), message == 0xE6);
        case 0xE3: return win32::GetScrollRange(h, SB_CTL, reinterpret_cast<i32*>(wp), reinterpret_cast<i32*>(lp));
        case 0xE9: return win32::SetScrollInfo(h, SB_CTL, reinterpret_cast<const ScrollInfo*>(lp), wp != 0);
        case 0xEA: return win32::GetScrollInfo(h, SB_CTL, reinterpret_cast<ScrollInfo*>(lp));
        default: return def_proc(h, message, wp, lp);
    }
}

}
