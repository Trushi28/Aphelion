#pragma once
#include "clip.hpp"

namespace pehost::win32 {
PEHOST_WINAPI inline uptr GetDlgItem(uptr h, i32 id);
PEHOST_WINAPI inline i32 IsDialogMessageW(uptr h, gui::Msg* m);
PEHOST_WINAPI inline i32 EndDialog(uptr h, iptr result);
}

namespace pehost::gui {

constexpr u32 IDOK = 1, IDCANCEL = 2;
constexpr u32 DM_GETDEFID = 0x400, DM_SETDEFID = 0x401;
constexpr i32 DWLP_RESULT = 0, DWLP_PROC = sizeof(void*), DWLP_USER = 2 * sizeof(void*);

struct DialogData : Control {
    uptr focus;
    u32 usual;
    iptr result;
    bool ended, modal;
    uptr font;
    Size unit;
    void free() {
        if (Font* f = font_of(font)) destroy(f);
    }
};

inline DialogData* dialog_data(uptr h) {
    Window* w = window_of(h);
    return w && w->is_dialog ? static_cast<DialogData*>(w->data) : nullptr;
}

inline Size dialog_unit(uptr font) {
    Hold hold;
    const Font* f = font_of(font);
    if (!f) return { 8, 16 };
    const Style s = style_of(nullptr, f->log);
    const Metrics m = metrics_of(s);
    i32 w = 0;
    for (u32 c = 'A'; c <= 'Z'; ++c) w += step_of(s, c, {}) + step_of(s, c + 32, {});
    return { most((w / 26 + 1) / 2, 1), most(m.ascent + m.descent, 1) };
}

inline i32 dialog_x(const Size& unit, i32 v) { return scaled(v, unit.w, 4); }
inline i32 dialog_y(const Size& unit, i32 v) { return scaled(v, unit.h, 8); }

inline bool can_stop(const Window& w) { return (w.style & (WS_VISIBLE | WS_DISABLED | WS_TABSTOP)) == (WS_VISIBLE | WS_TABSTOP); }

inline void flat(const Window* from, List<const Window*>& all) {
    for (const Window* c = from; c; c = c->next) {
        (void)all.push(c);
        if ((c->ex & WS_EX_CONTROLPARENT) && (c->style & WS_VISIBLE) && !(c->style & WS_DISABLED)) flat(c->child, all);
    }
}

inline uptr next_stop(uptr dialog, uptr from, bool back) {
    Hold hold;
    const Window* d = window_of(dialog);
    if (!d) return 0;
    Brief<List<const Window*>> all;
    flat(d->child, all);
    const i32 n = static_cast<i32>(all.count);
    i32 at = back ? 0 : -1;
    for (i32 i = 0; i < n; ++i) {
        const Window *w = all[static_cast<u32>(i)], *f = window_of(from);
        if (f && (w == f || (!(w->ex & WS_EX_CONTROLPARENT) && grows_in(w, f)))) at = i;
    }
    for (i32 k = 1; k <= n; ++k) {
        const Window* w = all[static_cast<u32>(((at + (back ? -k : k)) % n + n) % n)];
        if (can_stop(*w) && !(w->ex & WS_EX_CONTROLPARENT && w->child)) return w->self;
    }
    return from;
}
inline uptr next_in_group(uptr dialog, uptr from, bool back) {
    Hold hold;
    const Window *d = window_of(dialog), *f = window_of(from);
    if (!d || !d->child) return 0;
    if (!f || f->parent == nullptr) f = d->child;
    const Window *first = f->parent->child, *start = nullptr;
    for (const Window* c = first; c; c = c->next) {
        if ((c->style & WS_GROUP) || !start) start = c;
        if (c == f) break;
    }
    Brief<List<const Window*>> group;
    for (const Window* c = start; c && (c == start || !(c->style & WS_GROUP)); c = c->next)
        if ((c->style & (WS_VISIBLE | WS_DISABLED)) == WS_VISIBLE || c == f) (void)group.push(c);
    i32 at = 0;
    const i32 n = static_cast<i32>(group.count);
    for (i32 i = 0; i < n; ++i)
        if (group[static_cast<u32>(i)] == f) at = i;
    return n ? group[static_cast<u32>(((at + (back ? -1 : 1)) % n + n) % n)]->self : from;
}

inline void set_usual(uptr dialog, uptr now) {
    u32 usual = 0;
    {
        Hold hold;
        const DialogData* d = dialog_data(dialog);
        if (!d) return;
        usual = d->usual;
    }
    List<uptr> all{};
    {
        Hold hold;
        Brief<List<const Window*>> flat_;
        const Window* d = window_of(dialog);
        if (!d) return;
        flat(d->child, flat_);
        for (const Window* w : flat_) (void)all.push(w->self);
    }
    const bool button = now && (deliver(now, WM_GETDLGCODE, 0, 0) & 0x30);
    for (const uptr h : all) {
        const iptr code = deliver(h, WM_GETDLGCODE, 0, 0);
        if (!(code & 0x30)) continue;
        const bool lit = button ? h == now : id_of(h) == usual;
        if (lit != ((code & 0x10) != 0)) (void)deliver(h, 0xF4, (style_bits(h) & 0xFFF0) | (lit ? 1u : 0), 1);
    }
    Hold hold;
    all.drop();
}

inline void focus_control(uptr dialog, uptr h) {
    if (!h) return;
    if (deliver(h, WM_GETDLGCODE, 0, 0) & 8) (void)deliver(h, 0xB1, 0, -1);
    (void)win32::SetFocus(h);
    set_usual(dialog, h);
}

inline iptr dialog_default(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_ERASEBKGND: {
            const iptr brush = deliver(h, WM_CTLCOLORDLG, wp, static_cast<iptr>(h));
            Rect r{};
            (void)win32::GetClipBox(wp, &r);
            (void)win32::FillRect(wp, &r, brush ? static_cast<uptr>(brush) : win32::GetSysColorBrush(COLOR_FACE));
            return 1;
        }
        case WM_SHOWWINDOW:
            if (!wp) {
                Hold hold;
                if (DialogData* d = dialog_data(h)) d->focus = my_queue().focus;
            }
            return def_proc(h, message, wp, lp);
        case WM_ACTIVATE: {
            uptr to = 0;
            {
                Hold hold;
                DialogData* d = dialog_data(h);
                if (!d) return 0;
                if (!(wp & 0xFFFF)) {
                    const Window *w = window_of(h), *f = window_of(my_queue().focus);
                    if (w && f && grows_in(w, f)) d->focus = f->self;
                    return 0;
                }
                to = window_of(d->focus) ? d->focus : 0;
            }
            if (!to) to = next_stop(h, 0, false);
            if (to) (void)win32::SetFocus(to);
            else set_focus(my_queue(), h);
            return 0;
        }
        case WM_SETFOCUS: {
            uptr to = 0;
            {
                Hold hold;
                const DialogData* d = dialog_data(h);
                to = d && window_of(d->focus) ? d->focus : 0;
            }
            if (!to) to = next_stop(h, 0, false);
            if (to && to != h) (void)win32::SetFocus(to);
            return 0;
        }
        case DM_SETDEFID: {
            {
                Hold hold;
                if (DialogData* d = dialog_data(h)) d->usual = static_cast<u32>(wp);
            }
            set_usual(h, 0);
            return 1;
        }
        case DM_GETDEFID: {
            Hold hold;
            const DialogData* d = dialog_data(h);
            return d && d->usual ? static_cast<iptr>(d->usual | 0x534B0000u) : 0;
        }
        case WM_NEXTDLGCTL: {
            uptr to = lp & 0xFFFF ? wp : next_stop(h, win32::GetFocus(), wp != 0);
            focus_control(h, to);
            return 0;
        }
        case WM_CLOSE: {
            const uptr button = win32::GetDlgItem(h, static_cast<i32>(IDCANCEL));
            if (button && !win32::IsWindowEnabled(button)) return 0;
            (void)win32::PostMessageW(h, WM_COMMAND, IDCANCEL, static_cast<iptr>(button));
            return 0;
        }
        default: return def_proc(h, message, wp, lp);
    }
}

PEHOST_WINAPI inline iptr dialog_proc(uptr h, u32 message, uptr wp, iptr lp) {
    Proc proc = nullptr;
    bool wide = true;
    Window* w = nullptr;
    {
        Hold hold;
        w = window_of(h);
        if (!w) return 0;
        if (w->is_dialog && w->extra) {
            proc = reinterpret_cast<Proc>(read_long(*w, DWLP_PROC, sizeof(iptr), true));
            wide = w->unicode_dialog;
            const iptr none = 0;
            __builtin_memcpy(w->extra + DWLP_RESULT, &none, sizeof(none));
        }
    }
    iptr r = 0;
    if (proc) {
        r = call_proc(proc, wide, w, h, message, wp, lp, true);
    }
    if (message >= WM_CTLCOLORMSGBOX && message <= WM_CTLCOLORSTATIC) return r ? r : dialog_default(h, message, wp, lp);
    if (message == WM_INITDIALOG || message == WM_COMPAREITEM || message == WM_VKEYTOITEM || message == WM_CHARTOITEM) return r;
    if (!r) return dialog_default(h, message, wp, lp);
    Hold hold;
    const Window* now = window_of(h);
    return now && now->extra ? read_long(*now, DWLP_RESULT, sizeof(iptr), true) : 0;
}

struct Reader {
    const u8* at;
    const u8* start;
    const u8* end;
    bool bad = false;
    u32 half() {
        if (at + 2 > end) {
            bad = true;
            return 0;
        }
        const u32 v = static_cast<u32>(at[0] | at[1] << 8);
        at += 2;
        return v;
    }
    u32 word() {
        const u32 low = half();
        return low | half() << 16;
    }
    i32 near() { return static_cast<i16>(half()); }
    void even() {
        while ((at - start) & 3) ++at;
    }
    const u16* name() {
        const u16* from = reinterpret_cast<const u16*>(at);
        const u32 first = half();
        if (!first) return nullptr;
        if (first == 0xFFFF) return numbered(half());
        while (!bad && half()) {}
        return bad ? nullptr : from;
    }
};

inline uptr make_dialog(uptr module, const u8* data, u32 bytes, uptr parent, Proc proc, iptr parameter, bool wide, bool modal) {
    if (!data || bytes < 18) return static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
    wake_desk();
    Reader r{ data, data, data + bytes };
    const bool extended = data[0] == 1 && data[1] == 0 && data[2] == 0xFF && data[3] == 0xFF;
    u32 style = 0, ex = 0;
    if (extended) {
        (void)r.word();
        (void)r.word();
        ex = r.word();
        style = r.word();
    } else {
        style = r.word();
        ex = r.word();
    }
    const u32 count = r.half();
    const i32 x = r.near(), y = r.near(), cx = r.near(), cy = r.near();
    const u16 *menu = r.name(), *cls = r.name(), *title = r.name();
    uptr font = 0;
    if (style & 0x40) {
        const i32 points = static_cast<i32>(r.half());
        i32 weight = 400;
        bool italic = false;
        if (extended) {
            weight = static_cast<i32>(r.half());
            italic = r.half() & 0xFF;
        }
        const u16* face = r.name();
        LogFont f = plain_font(-scaled(points, dots_per_inch(), 72), weight ? weight : 400, 0x22, "Segoe UI");
        f.italic = italic;
        if (face && !is_number(face)) (void)win32::lstrcpynW(f.name, face, 32);
        Hold hold;
        font = make_font(f);
    }
    if (r.bad) {
        if (font) (void)win32::DeleteObject(font);
        return static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
    }
    const Size unit = dialog_unit(font ? font : g_kit.stock[13]);
    uptr menu_h = 0;
    if (menu) menu_h = win32::LoadMenuW(module, menu);
    ex |= WS_EX_CONTROLPARENT;
    if (style & 0x80) ex |= WS_EX_DLGMODALFRAME;
    const bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
    Rect in = { 0, 0, dialog_x(unit, cx), dialog_y(unit, cy) };
    const Frame f = outer_frame(style, ex, is_leafy(style, ex, parent != 0)), e = edge_frame(style, ex, is_leafy(style, ex, parent != 0));
    in = { -f.left - e.left, -f.top - e.top - (menu_h ? px(20) : 0), in.right + f.right + e.right, in.bottom + f.bottom + e.bottom };
    Point at = { dialog_x(unit, x), dialog_y(unit, y) };
    if (!child) {
        Rect over = { 0, 0, g_screen.w, g_screen.h };
        if (parent) (void)win32::GetWindowRect(win32::GetAncestor(parent, 2), &over);
        if ((style & 0x800) || !parent) at = { over.left + (over.w() - in.w()) / 2, over.top + (over.h() - in.h()) / 2 };
        else if (!(style & 1)) (void)win32::ClientToScreen(parent, &at);
    }
    const uptr h = make_window(ex, cls ? cls : numbered(32770), title, style & ~WS_VISIBLE, at.x, at.y, in.w(), in.h(), parent, menu_h, module, nullptr);
    if (!h) {
        const u32 error = last_error();
        if (font) (void)win32::DeleteObject(font);
        if (menu_h) (void)win32::DestroyMenu(menu_h);
        set_last_error(error);
        return 0;
    }
    {
        Hold hold;
        Window* w = window_of(h);
        if (!w) return 0;
        w->is_dialog = true;
        w->unicode_dialog = wide;
        if (DialogData* d = give_data<DialogData>(h)) {
            d->font = font;
            d->unit = unit;
            d->modal = modal;
            d->usual = IDOK;
        }
        if (w->cls->window_extra >= DWLP_USER) __builtin_memcpy(w->extra + DWLP_PROC, &proc, sizeof(proc));
    }
    if (font) (void)deliver(h, WM_SETFONT, font, 0);
    for (u32 i = 0; i < count; ++i) {
        r.even();
        u32 s = 0, sx = 0, id = 0;
        if (extended) {
            (void)r.word();
            sx = r.word();
            s = r.word();
        } else {
            s = r.word();
            sx = r.word();
        }
        const i32 ix = r.near(), iy = r.near(), iw = r.near(), ih = r.near();
        id = extended ? r.word() : r.half();
        const u16 *kind = r.name(), *text = r.name();
        const u32 extra = r.half();
        const u8* own = r.at;
        r.at += extra;
        if (r.bad || r.at > r.end) break;
        if (is_number(kind)) {
            constexpr const char16_t* KINDS[6] = { u"BUTTON", u"EDIT", u"STATIC", u"LISTBOX", u"SCROLLBAR", u"COMBOBOX" };
            const u32 n = number_of(kind) - 0x80;
            kind = n < 6 ? lit(KINDS[n]) : kind;
        }
        const u16* shown_text = is_number(text) ? nullptr : text;
        u16 marked[3] = { 0xFFFF, static_cast<u16>(number_of(text)), 0 };
        const bool pictured = text && is_number(text);
        const uptr c = make_window(sx | 4, kind, pictured ? marked : shown_text ? shown_text : lit(u""), (s | WS_CHILD) & ~WS_POPUP, dialog_x(unit, ix), dialog_y(unit, iy), dialog_x(unit, iw), dialog_y(unit, ih), h, id, module, extra ? const_cast<u8*>(own) : nullptr);
        if (!c) {
            if (style & 0x10) continue;
            (void)win32::DestroyWindow(h);
            return 0;
        }
        if (pictured) (void)set_text(c, lit(u""));
        if (font) (void)deliver(c, WM_SETFONT, font, 0);
        if (deliver(c, WM_GETDLGCODE, 0, 0) & 0x10) {
            Hold hold;
            if (DialogData* d = dialog_data(h)) d->usual = id;
        }
    }
    const uptr first = next_stop(h, 0, false);
    {
        Hold hold;
        if (DialogData* d = dialog_data(h)) d->focus = first;
    }
    if (proc) {
        const uptr before = win32::GetFocus();
        if (deliver(h, WM_INITDIALOG, first, parameter) && win32::IsWindow(h) && !(child && !(style & WS_VISIBLE))) {
            uptr to = first;
            const uptr fresh = next_stop(h, 0, false);
            {
                Hold hold;
                const Window* w = window_of(first);
                if (!w || !(w->style & WS_VISIBLE) || (w->style & WS_DISABLED)) to = fresh;
                if (DialogData* d = dialog_data(h)) d->focus = to;
            }
            if (to && (deliver(to, WM_GETDLGCODE, 0, 0) & 8)) (void)deliver(to, 0xB1, 0, -1);
            if (child && to) focus_control(h, to);
        } else {
            Hold hold;
            const uptr now = win32::GetFocus();
            const Window *w = window_of(h), *k = window_of(now);
            if (DialogData* d = dialog_data(h); d && now != before && w && k && grows_in(w, k)) d->focus = now;
        }
    }
    if (!win32::IsWindow(h)) return 0;
    bool ended = false;
    {
        Hold hold;
        const DialogData* d = dialog_data(h);
        ended = d && d->ended;
    }
    if (((style & WS_VISIBLE) || modal) && !ended && !(style_bits(h) & WS_VISIBLE)) {
        (void)win32::ShowWindow(h, 5);
        if (!child) (void)win32::UpdateWindow(h);
    }
    return h;
}

inline iptr run_dialog(uptr module, const u8* data, u32 bytes, uptr parent, Proc proc, iptr parameter, bool wide) {
    uptr owner = parent;
    if (owner) owner = win32::GetAncestor(owner, 2);
    if (win32::GetCapture()) (void)win32::ReleaseCapture();
    const uptr h = make_dialog(module, data, bytes, owner, proc, parameter, wide, true);
    if (!h) return parent && !win32::IsWindow(parent) ? 0 : -1;
    const bool shut = owner && win32::IsWindowEnabled(owner);
    if (shut) (void)win32::EnableWindow(owner, 0);
    iptr result = 0;
    for (;;) {
        {
            Hold hold;
            const DialogData* d = dialog_data(h);
            if (!d) break;
            if (d->ended) {
                result = d->result;
                break;
            }
        }
        Msg m{};
        const i32 r = win32::GetMessageW(&m, 0, 0, 0);
        if (r <= 0) {
            win32::PostQuitMessage(static_cast<i32>(m.w));
            break;
        }
        if (hooked(WH_MSGFILTER) && run_hooks(WH_MSGFILTER, 0, 0, 0, reinterpret_cast<iptr>(&m))) continue;
        if (!win32::IsDialogMessageW(h, &m)) {
            (void)win32::TranslateMessage(&m);
            (void)win32::DispatchMessageW(&m);
        }
    }
    if (shut) (void)win32::EnableWindow(owner, 1);
    (void)win32::DestroyWindow(h);
    if (owner && win32::GetActiveWindow() != owner) (void)win32::SetActiveWindow(owner);
    return result;
}

struct Notice {
    const u16 *text, *title;
    u32 type;
    u32 ids[4];
    u32 buttons;
    uptr icon;
    uptr module;
};

inline const char16_t* button_name(u32 id) {
    switch (id) {
        case 1: return u"OK";
        case 2: return u"Cancel";
        case 3: return u"&Abort";
        case 4: return u"&Retry";
        case 5: return u"&Ignore";
        case 6: return u"&Yes";
        case 7: return u"&No";
        case 9: return u"Help";
        case 10: return u"&Try again";
        default: return u"&Continue";
    }
}

PEHOST_WINAPI inline iptr notice_proc(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_INITDIALOG: {
            const Notice& n = *reinterpret_cast<const Notice*>(lp);
            (void)write_long(h, DWLP_USER, lp, sizeof(iptr), true);
            uptr font = 0;
            {
                Hold hold;
                const DialogData* d = dialog_data(h);
                font = d && d->font ? d->font : g_kit.stock[17];
                if (Window* w = window_of(h)) w->font = font;
            }
            const i32 pad = px(18), icon = n.icon ? px(32) + px(14) : 0, high = px(28);
            const Size t = measure(h, n.text ? n.text : lit(u""), -1, DT_WORDBREAK | DT_EXPANDTABS | DT_NOPREFIX, least(px(460), g_screen.w - px(120)));
            i32 widths[4] = {}, all = 0;
            for (u32 i = 0; i < n.buttons; ++i) {
                widths[i] = most(measure(h, lit(button_name(n.ids[i])), -1, DT_SINGLELINE, 0).w + px(26), px(82));
                all += widths[i] + (i ? px(8) : 0);
            }
            const Size title = measure(h, n.title ? n.title : lit(u"Error"), -1, DT_SINGLELINE, 0);
            const i32 w = most(most(t.w + icon, all), least(title.w + px(60), px(420))) + 2 * pad, body = most(t.h, n.icon ? px(32) : 0);
            const i32 hh = pad + body + px(18) + high + pad;
            Rect r = { 0, 0, w, hh };
            (void)win32::AdjustWindowRectEx(&r, style_bits(h), 0, WS_EX_DLGMODALFRAME);
            (void)win32::SetWindowPos(h, 0, 0, 0, r.w(), r.h(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            if (n.icon) {
                const uptr s = make_window(0, lit(u"STATIC"), nullptr, WS_CHILD | WS_VISIBLE | 3 | 0x40, pad, pad, px(32), px(32), h, 20, 0, nullptr);
                (void)deliver(s, 0x170, n.icon, 0);
            }
            const uptr label = make_window(0, lit(u"STATIC"), n.text ? n.text : lit(u""), WS_CHILD | WS_VISIBLE | 0x80, pad + icon, pad + most((body - t.h) / 2, 0), t.w + px(2), t.h, h, 0xFFFF, 0, nullptr);
            (void)deliver(label, WM_SETFONT, font, 0);
            i32 x = w - pad - all;
            uptr first = 0;
            const u32 chosen = n.type >> 8 & 15;
            for (u32 i = 0; i < n.buttons; ++i) {
                const bool usual = i == (chosen < n.buttons ? chosen : 0);
                const uptr b = make_window(0, lit(u"BUTTON"), lit(button_name(n.ids[i])), WS_CHILD | WS_VISIBLE | WS_TABSTOP | (i ? 0 : WS_GROUP) | (usual ? 1u : 0), x, hh - pad - high, widths[i], high, h, n.ids[i], 0, nullptr);
                (void)deliver(b, WM_SETFONT, font, 0);
                x += widths[i] + px(8);
                if (usual) {
                    first = b;
                    Hold hold;
                    if (DialogData* d = dialog_data(h)) d->usual = n.ids[i];
                }
            }
            (void)win32::SetWindowTextW(h, n.title ? n.title : lit(u"Error"));
            {
                Hold hold;
                if (DialogData* d = dialog_data(h)) d->focus = first;
            }
            (void)win32::SetFocus(first);
            return 0;
        }
        case WM_COMMAND: {
            const Notice* n = reinterpret_cast<const Notice*>(win32::GetWindowLongPtrW(h, DWLP_USER));
            const u32 id = static_cast<u32>(wp & 0xFFFF);
            for (u32 i = 0; n && i < n->buttons; ++i)
                if (n->ids[i] == id || (id == IDCANCEL && n->buttons == 1)) return win32::EndDialog(h, static_cast<iptr>(n->ids[i])), 1;
            return 0;
        }
        default: return 0;
    }
}

inline constexpr u8 EMPTY_DIALOG[] = { 0xC0, 0x08, 0xC8, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 10, 0, 0, 0, 0, 0, 0, 0, 9, 0, 'S', 0, 'e', 0, 'g', 0, 'o', 0, 'e', 0, ' ', 0, 'U', 0, 'I', 0, 0, 0 };

inline i32 show_notice(uptr owner, const u16* text, const u16* title, u32 type, uptr module, const u16* icon) {
    Notice n{};
    n.text = text;
    n.title = title;
    n.type = type;
    constexpr u8 SETS[7][4] = { { 1, 0, 0, 0 }, { 1, 2, 0, 0 }, { 3, 4, 5, 0 }, { 6, 7, 2, 0 }, { 6, 7, 0, 0 }, { 4, 2, 0, 0 }, { 2, 10, 11, 0 } };
    const u32 set = (type & 15) < 7 ? type & 15 : 0;
    while (n.buttons < 4 && SETS[set][n.buttons]) {
        n.ids[n.buttons] = SETS[set][n.buttons];
        ++n.buttons;
    }
    if (!has_panes()) {
        desktop::message(title ? title : lit(u"Error"));
        desktop::message(text);
        if (set == 0) return 1;
        return fail(ERROR_NOT_SUPPORTED);
    }
    wake_desk();
    if ((type & 0xF0) == 0x80 && icon) n.icon = win32::LoadIconW(module, icon);
    else if (const u32 k = type >> 4 & 7; k >= 1 && k <= 4) n.icon = win32::LoadIconW(0, numbered(k == 1 ? 32513 : k == 2 ? 32514 : k == 3 ? 32515 : 32516));
    const iptr r = run_dialog(0, EMPTY_DIALOG, sizeof(EMPTY_DIALOG), owner, notice_proc, reinterpret_cast<iptr>(&n), true);
    return r < 0 ? 0 : static_cast<i32>(r);
}

inline void add_controls() {
    add_own("Button", 0, button_proc, CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, 32512, 0);
    add_own("Edit", 0, edit_proc, CS_DBLCLKS, 32513, 0);
    add_own("Static", 0, label_proc, CS_DBLCLKS, 32512, 0);
    add_own("ListBox", 0, list_proc, CS_DBLCLKS, 32512, 0);
    add_own("ComboBox", 0, combo_proc, CS_DBLCLKS | CS_HREDRAW, 32512, 0);
    add_own("ComboLBox", 0, list_proc, 0, 32512, 0);
    add_own("ScrollBar", 0, bar_proc, CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW, 32512, 0);
    add_own("#32770", 32770, dialog_proc, CS_DBLCLKS, 32512, COLOR_FACE + 1, 30);
}

inline u32 low_mark(const u16* t) {
    for (u32 i = 0; t && t[i]; ++i)
        if (t[i] == '&') {
            if (t[i + 1] == '&') {
                ++i;
                continue;
            }
            return low_letter(t[i + 1]);
        }
    return 0;
}

inline bool take_mark(uptr dialog, uptr from, u32 letter) {
    List<uptr> all{};
    u32 start = 0;
    {
        Hold hold;
        const Window* d = window_of(dialog);
        if (!d) return false;
        Brief<List<const Window*>> f;
        flat(d->child, f);
        for (const Window* w : f) {
            (void)all.push(w->self);
            if (w->self == from) start = all.count;
        }
    }
    uptr found = 0;
    for (u32 k = 0; k < all.count && !found; ++k) {
        const uptr h = all[(start + k) % all.count];
        const iptr code = deliver(h, WM_GETDLGCODE, 0, 0);
        Hold hold;
        const Window* w = window_of(h);
        if (!w || !shown(*w) || (w->style & WS_DISABLED) || !(code & 0x2100 || code & 0x70)) continue;
        if ((code & 0x100) && (w->style & 0x80) && w->proc == label_proc) continue;
        if (low_mark(w->text) == low_letter(static_cast<u16>(letter))) found = h;
    }
    {
        Hold hold;
        all.drop();
    }
    if (!found) return false;
    const iptr code = deliver(found, WM_GETDLGCODE, 0, 0);
    if (code & 0x2000 && !(code & 0x100)) {
        focus_control(dialog, found);
        (void)deliver(found, 0xF5, 0, 0);
        return true;
    }
    uptr next = 0;
    {
        Hold hold;
        const Window* w = window_of(found);
        for (w = w ? w->next : nullptr; w && !next; w = w->next)
            if (can_stop(*w)) next = w->self;
    }
    if (next) focus_control(dialog, next);
    return true;
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(uptr) GetDlgItem(uptr h, i32 id) {
    Hold hold;
    const Window* w = window_of(h);
    if (!w) return static_cast<uptr>(fail(ERROR_NO_WINDOW));
    for (const Window* c = w->child; c; c = c->next)
        if (static_cast<i32>(c->menu) == id) return c->self;
    return static_cast<uptr>(fail(1421));
}
W32(i32) GetDlgCtrlID(uptr h) { Hold hold; const Window* w = window_of(h); return w ? static_cast<i32>(w->menu) : 0; }
W32(iptr) DefDlgProcW(uptr h, u32 message, uptr w, iptr l) { return dialog_proc(h, message, w, l); }
W32(iptr) DefDlgProcA(uptr h, u32 message, uptr w, iptr l) {
    Window* k = nullptr;
    {
        Hold hold;
        k = window_of(h);
    }
    return as_wide(k, h, message, w, l, dialog_proc);
}
inline uptr dialog_from(uptr module, const u16* name, uptr parent, void* proc, iptr parameter, bool wide) {
    Leafed l;
    if (!find_numbered(module, RT_DIALOG, name, &l)) return static_cast<uptr>(fail(ERROR_NO_SUCH_NAME));
    return make_dialog(module, l.data, l.bytes, parent, reinterpret_cast<Proc>(proc), parameter, wide, false);
}
W32(uptr) CreateDialogParamW(uptr module, const u16* name, uptr parent, void* proc, iptr parameter) { return dialog_from(module, name, parent, proc, parameter, true); }
W32(uptr) CreateDialogParamA(uptr module, const char* name, uptr parent, void* proc, iptr parameter) { return dialog_from(module, Named(name), parent, proc, parameter, false); }
W32(uptr) CreateDialogIndirectParamW(uptr module, const u8* t, uptr parent, void* proc, iptr parameter) { return make_dialog(module, t, 0x10000, parent, reinterpret_cast<Proc>(proc), parameter, true, false); }
W32(uptr) CreateDialogIndirectParamA(uptr module, const u8* t, uptr parent, void* proc, iptr parameter) { return make_dialog(module, t, 0x10000, parent, reinterpret_cast<Proc>(proc), parameter, false, false); }
W32(iptr) DialogBoxParamW(uptr module, const u16* name, uptr parent, void* proc, iptr parameter) {
    Leafed l;
    if (!find_numbered(module, RT_DIALOG, name, &l)) return fail(ERROR_NO_SUCH_NAME) - 1;
    return run_dialog(module, l.data, l.bytes, parent, reinterpret_cast<Proc>(proc), parameter, true);
}
W32(iptr) DialogBoxParamA(uptr module, const char* name, uptr parent, void* proc, iptr parameter) {
    Leafed l;
    if (!find_numbered(module, RT_DIALOG, Named(name), &l)) return fail(ERROR_NO_SUCH_NAME) - 1;
    return run_dialog(module, l.data, l.bytes, parent, reinterpret_cast<Proc>(proc), parameter, false);
}
W32(iptr) DialogBoxIndirectParamW(uptr module, const u8* t, uptr parent, void* proc, iptr parameter) { return run_dialog(module, t, 0x10000, parent, reinterpret_cast<Proc>(proc), parameter, true); }
W32(iptr) DialogBoxIndirectParamA(uptr module, const u8* t, uptr parent, void* proc, iptr parameter) { return run_dialog(module, t, 0x10000, parent, reinterpret_cast<Proc>(proc), parameter, false); }
W32(i32) EndDialog(uptr h, iptr result) {
    {
        Hold hold;
        DialogData* d = dialog_data(h);
        if (!d) return fail(ERROR_NO_WINDOW);
        d->ended = true;
        d->result = result;
    }
    const uptr owner = GetWindow(h, 4);
    if (owner && !IsWindowEnabled(owner)) (void)EnableWindow(owner, 1);
    (void)place_window(h, 0, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    (void)PostMessageW(h, WM_NULL, 0, 0);
    return 1;
}
W32(uptr) GetNextDlgTabItem(uptr h, uptr from, i32 back) { return next_stop(h, from, back != 0); }
W32(uptr) GetNextDlgGroupItem(uptr h, uptr from, i32 back) { return next_in_group(h, from, back != 0); }
W32(i32) MapDialogRect(uptr h, Rect* r) {
    Hold hold;
    const DialogData* d = dialog_data(h);
    if (!d || !r) return 0;
    *r = { dialog_x(d->unit, r->left), dialog_y(d->unit, r->top), dialog_x(d->unit, r->right), dialog_y(d->unit, r->bottom) };
    return 1;
}
W32(i32) GetDialogBaseUnits() { return px(8) | px(16) << 16; }
W32(i32) IsDialogMessageW(uptr h, Msg* m) {
    if (!m || !IsWindow(h)) return 0;
    if (m->window != h && !IsChild(h, m->window)) return 0;
    const Queue& q = my_queue();
    const iptr code = deliver(m->window, WM_GETDLGCODE, m->w, reinterpret_cast<iptr>(m));
    if (m->message == WM_KEYDOWN && !(code & 4)) {
        const bool shift = is_down(q, VK_SHIFT), control = is_down(q, VK_CONTROL);
        switch (m->w) {
            case VK_TAB:
                if (code & 2) break;
                if (control) break;
                focus_control(h, next_stop(h, GetFocus(), shift));
                return 1;
            case VK_LEFT: case VK_UP: case VK_RIGHT: case VK_DOWN: {
                if (code & 1) break;
                const uptr to = next_in_group(h, GetFocus(), m->w == VK_LEFT || m->w == VK_UP);
                if (!to || to == GetFocus()) return 1;
                const iptr kind = deliver(to, WM_GETDLGCODE, 0, 0);
                focus_control(h, to);
                if ((kind & 0x40) && (style_bits(to) & 15) == BS_AUTORADIO) (void)deliver(to, 0xF5, 0, 0);
                return 1;
            }
            case VK_ESCAPE: case VK_RETURN: {
                u32 id = IDCANCEL;
                if (m->w == VK_RETURN) {
                    const uptr f = GetFocus();
                    const iptr kind = f && f != h ? deliver(f, WM_GETDLGCODE, 0, 0) : 0;
                    const iptr usual = deliver(h, DM_GETDEFID, 0, 0);
                    id = kind & 0x10 ? static_cast<u32>(GetDlgCtrlID(f)) & 0xFFFF : static_cast<u32>(usual >> 16) == 0x534B ? static_cast<u32>(usual & 0xFFFF) : IDOK;
                }
                const uptr button = GetDlgItem(h, static_cast<i32>(id));
                if (!button || IsWindowEnabled(button)) (void)deliver(h, WM_COMMAND, id, static_cast<iptr>(button));
                return 1;
            }
            default: break;
        }
    }
    if (m->message == WM_SYSKEYDOWN || (m->message == WM_KEYDOWN && !(code & 0x84))) {
        if (m->w >= '0') {
            Queue& mine = my_queue();
            Msg letters = *m;
            if (to_letters(mine, letters)) {
                Msg c{};
                {
                    Hold hold;
                    c = mine.posted[0];
                    mine.posted.remove(0);
                }
                if (c.w > ' ' && !is_down(q, VK_CONTROL) && take_mark(h, m->window, static_cast<u32>(c.w))) return 1;
            }
        }
    }
    (void)TranslateMessage(m);
    (void)DispatchMessageW(m);
    return 1;
}
W32(i32) IsDialogMessageA(uptr h, Msg* m) { return IsDialogMessageW(h, m); }
W32(iptr) SendDlgItemMessageW(uptr h, i32 id, u32 message, uptr w, iptr l) {
    const uptr c = GetDlgItem(h, id);
    return c ? deliver(c, message, w, l) : 0;
}
W32(iptr) SendDlgItemMessageA(uptr h, i32 id, u32 message, uptr w, iptr l) {
    const uptr c = GetDlgItem(h, id);
    return c ? deliver(c, message, w, l, false) : 0;
}
W32(i32) SetDlgItemTextW(uptr h, i32 id, const u16* t) { return SetWindowTextW(GetDlgItem(h, id), t); }
W32(i32) SetDlgItemTextA(uptr h, i32 id, const char* t) { return SetWindowTextA(GetDlgItem(h, id), t); }
W32(u32) GetDlgItemTextW(uptr h, i32 id, u16* out, i32 room) { return static_cast<u32>(GetWindowTextW(GetDlgItem(h, id), out, room)); }
W32(u32) GetDlgItemTextA(uptr h, i32 id, char* out, i32 room) { return static_cast<u32>(GetWindowTextA(GetDlgItem(h, id), out, room)); }
W32(i32) SetDlgItemInt(uptr h, i32 id, u32 v, i32 sign) {
    u16 text[16];
    u32 n = 15;
    text[n] = 0;
    const bool minus = sign && static_cast<i32>(v) < 0;
    u32 k = minus ? 0u - v : v;
    do text[--n] = static_cast<u16>('0' + k % 10);
    while (k /= 10);
    if (minus) text[--n] = '-';
    return SetDlgItemTextW(h, id, text + n);
}
W32(u32) GetDlgItemInt(uptr h, i32 id, i32* fine, i32 sign) {
    u16 text[32] = {};
    if (fine) *fine = 0;
    if (!GetDlgItemTextW(h, id, text, 32)) return 0;
    u32 i = 0;
    while (text[i] == ' ' || text[i] == '\t') ++i;
    const bool minus = sign && text[i] == '-';
    if (minus) ++i;
    u64 v = 0;
    u32 digits = 0;
    for (; is_digit(text[i]); ++i, ++digits)
        if ((v = v * 10 + text[i] - '0') > 0xFFFFFFFFull) return 0;
    while (text[i] == ' ') ++i;
    if (!digits || text[i] || (sign && v > 0x7FFFFFFFull + minus)) return 0;
    if (fine) *fine = 1;
    return minus ? 0u - static_cast<u32>(v) : static_cast<u32>(v);
}
W32(i32) CheckDlgButton(uptr h, i32 id, u32 check) { return SendDlgItemMessageW(h, id, 0xF1, check, 0), 1; }
W32(u32) IsDlgButtonChecked(uptr h, i32 id) { return static_cast<u32>(SendDlgItemMessageW(h, id, 0xF0, 0, 0)); }
W32(i32) CheckRadioButton(uptr h, i32 first, i32 last, i32 chosen) {
    for (i32 i = first; i <= last; ++i) (void)CheckDlgButton(h, i, i == chosen);
    return 1;
}
W32(i32) MessageBoxW(uptr owner, const u16* text, const u16* title, u32 type) { return show_notice(owner, text, title, type, 0, nullptr); }
W32(i32) MessageBoxA(uptr owner, const char* text, const char* title, u32 type) {
    const Wide a(text), b(title);
    return show_notice(owner, a, b, type, 0, nullptr);
}
W32(i32) MessageBoxExW(uptr owner, const u16* text, const u16* title, u32 type, u16) { return MessageBoxW(owner, text, title, type); }
W32(i32) MessageBoxExA(uptr owner, const char* text, const char* title, u32 type, u16) { return MessageBoxA(owner, text, title, type); }
W32(i32) MessageBoxTimeoutW(uptr owner, const u16* text, const u16* title, u32 type, u16, u32) { return MessageBoxW(owner, text, title, type); }
struct NoticeFacts {
    u32 size;
    uptr owner, module;
    const u16 *text, *title;
    u32 type;
    const u16* icon;
    uptr help;
    void* callback;
    u32 language;
};
W32(i32) MessageBoxIndirectW(const NoticeFacts* f) {
    if (!f) return 0;
    u16 text[1024], title[256];
    if (is_number(f->text)) (void)LoadStringW(f->module, number_of(f->text), text, 1024);
    if (is_number(f->title) && f->title) (void)LoadStringW(f->module, number_of(f->title), title, 256);
    return show_notice(f->owner, is_number(f->text) ? text : f->text, is_number(f->title) ? (f->title ? title : nullptr) : f->title, f->type, f->module, f->icon);
}

#undef W32

}
