#pragma once
#include "edit.hpp"

namespace pehost::gui {

constexpr u32 LBS_NOTIFY = 1, LBS_SORT = 2, LBS_MULTIPLE = 8, LBS_OWNERFIXED = 0x10, LBS_OWNERVARIABLE = 0x20, LBS_HASSTRINGS = 0x40, LBS_TABSTOPS = 0x80, LBS_NOINTEGRAL = 0x100, LBS_COLUMNS = 0x200, LBS_WANTKEYS = 0x400,
              LBS_EXTENDED = 0x800, LBS_ALWAYSBAR = 0x1000, LBS_NODATA = 0x2000, LBS_NOSEL = 0x4000;
constexpr i32 LB_ERR = -1;

struct Row {
    u16* text;
    uptr data;
    bool chosen;
    i32 high;
};

struct ListData : Control {
    List<Row> rows;
    i32 current, chosen, anchor, top, left, widest;
    i32 high, column;
    bool focus, pressed, silent;
    uptr combo;
    i32 grew;
    u64 typed_at;
    void free() {
        for (Row& r : rows) give(r.text);
        rows.drop();
    }
};

inline bool worded(u32 style) { return !(style & (LBS_OWNERFIXED | LBS_OWNERVARIABLE)) || (style & LBS_HASSTRINGS); }

inline i32 rows_down(const ListData& d, const Rect& r) { return most(r.h() / most(d.high, 1), 1); }

inline Rect row_rect(const ListData& d, const Rect& r, u32 style, i32 i) {
    if (style & LBS_COLUMNS) {
        const i32 per = rows_down(d, r), at = i - d.top;
        const i32 column = at >= 0 ? at / per : -1;
        return { column * d.column, (at % per) * d.high, (column + 1) * d.column, (at % per + 1) * d.high };
    }
    i32 y = 0;
    if (style & LBS_OWNERVARIABLE) {
        for (i32 k = d.top; k < i; ++k) y += d.rows[static_cast<u32>(k)].high;
        for (i32 k = i; k < d.top; ++k) y -= d.rows[static_cast<u32>(k)].high;
        return { 0, y, r.w(), y + (static_cast<u32>(i) < d.rows.count ? d.rows[static_cast<u32>(i)].high : d.high) };
    }
    y = (i - d.top) * d.high;
    return { 0, y, r.w(), y + d.high };
}

inline i32 row_at(uptr h, i32 x, i32 y, bool clamp) {
    Hold hold;
    const ListData* d = data_of<ListData>(h);
    if (!d || !d->rows.count) return LB_ERR;
    const Rect r = client_of(h);
    const u32 style = style_bits(h);
    const i32 count = static_cast<i32>(d->rows.count);
    if (clamp) {
        x = within(x, 0, r.w() - 1);
        y = within(y, 0, r.h() - 1);
    }
    if (!r.holds(x, y)) return LB_ERR;
    for (i32 i = d->top; i < count; ++i) {
        const Rect at = row_rect(*d, r, style, i);
        if (at.top >= r.bottom || at.left >= r.right) break;
        if (at.holds(style & LBS_COLUMNS ? x : 0, y)) return i;
    }
    return clamp ? count - 1 : LB_ERR;
}

inline i32 last_top(const ListData& d, const Rect& r, u32 style) {
    const i32 count = static_cast<i32>(d.rows.count);
    if (style & LBS_COLUMNS) {
        const i32 per = rows_down(d, r), seen_ = most(r.w() / most(d.column, 1), 1), columns = (count + per - 1) / per;
        return most(columns - seen_, 0) * per;
    }
    if (style & LBS_OWNERVARIABLE) {
        i32 i = count, y = 0;
        while (i > 0 && y + d.rows[static_cast<u32>(i - 1)].high <= r.h()) y += d.rows[static_cast<u32>(--i)].high;
        return least(i, most(count - 1, 0));
    }
    return most(count - rows_down(d, r), 0);
}

inline void list_bars(uptr h) {
    ScrollInfo s{ sizeof(ScrollInfo), 7, 0, 0, 0, 0, 0 };
    u32 which = SB_VERT;
    bool wide = false;
    ScrollInfo x = s;
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || d->silent) return;
        const u32 style = style_bits(h);
        const Rect r = client_of(h);
        d->top = within(d->top, 0, last_top(*d, r, style));
        if (style & LBS_ALWAYSBAR) s.mask |= 8;
        if (style & LBS_COLUMNS) {
            const i32 per = rows_down(*d, r);
            which = SB_HORZ;
            s.high = most((static_cast<i32>(d->rows.count) + per - 1) / per - 1, 0);
            s.page = static_cast<u32>(most(r.w() / most(d->column, 1), 1));
            s.at = d->top / per;
        } else {
            s.high = most(static_cast<i32>(d->rows.count) - 1, 0);
            s.page = static_cast<u32>(style & LBS_OWNERVARIABLE ? most(static_cast<i32>(d->rows.count) - last_top(*d, r, style), 1) : rows_down(*d, r));
            s.at = d->top;
            wide = d->widest > 0 && ((style & WS_HSCROLL) || d->widest > r.w());
            x.high = d->widest;
            x.page = static_cast<u32>(most(r.w(), 1));
            x.at = d->left;
        }
        const Window* w = window_of(h);
        if (which == SB_VERT && !w->bars[1].set && !(style & WS_VSCROLL) && !d->combo) return;
        if (which == SB_VERT && !d->combo && !(style & WS_VSCROLL) && !(w->bars[1].page)) return;
    }
    (void)set_bar(h, which, s, true);
    if (wide) (void)set_bar(h, SB_HORZ, x, true);
}

inline void list_changed(uptr h) {
    list_bars(h);
    bool silent = false;
    {
        Hold hold;
        const ListData* d = data_of<ListData>(h);
        silent = !d || d->silent;
    }
    if (!silent) repaint(h);
}

inline uptr list_owner(uptr h) {
    Hold hold;
    const ListData* d = data_of<ListData>(h);
    return d && d->combo ? parent_of(d->combo) : parent_of(h);
}
inline u32 list_id(uptr h) {
    Hold hold;
    const ListData* d = data_of<ListData>(h);
    return d && d->combo ? id_of(d->combo) : id_of(h);
}

inline void paint_list(uptr h, uptr given) {
    Painting p(h, given);
    if (!p.dc) return;
    const uptr brush = back_brush(h, p.dc, WM_CTLCOLORLISTBOX);
    const Rect r = client_of(h);
    const u32 style = style_bits(h);
    (void)win32::FillRect(p.dc, &r, brush);
    const u32 ink = win32::GetTextColor(p.dc);
    const uptr owner = list_owner(h);
    const u32 id = list_id(h);
    for (i32 i = 0;; ++i) {
        Row row{};
        Rect at{};
        bool focus = false, combo = false;
        u16* text = nullptr;
        i32 left = 0;
        {
            Hold hold;
            const ListData* d = data_of<ListData>(h);
            if (!d) return;
            if (!i) i = d->top;
            if (i >= static_cast<i32>(d->rows.count)) break;
            row = d->rows[static_cast<u32>(i)];
            at = row_rect(*d, r, style, i);
            if (at.top >= r.bottom || at.left >= r.right) break;
            focus = d->focus && d->current == i;
            combo = d->combo != 0;
            left = d->left;
            text = worded(style) ? copy_text(row.text) : nullptr;
        }
        if (style & (LBS_OWNERFIXED | LBS_OWNERVARIABLE)) {
            const DrawFacts f{ combo ? 3u : 2u, id, static_cast<u32>(i), 1, (row.chosen ? 1u : 0) | (focus ? 16u : 0) | (style & WS_DISABLED ? 4u : 0), h, p.dc, at, row.data };
            (void)win32::SetTextColor(p.dc, row.chosen ? 0xFFFFFF : ink);
            (void)win32::SetBkColor(p.dc, win32::GetSysColor(row.chosen ? COLOR_HIGHLIGHT : COLOR_WINDOW));
            (void)deliver(owner, WM_DRAWITEM, id, reinterpret_cast<iptr>(&f));
        } else {
            if (row.chosen)
                on_board(p.dc, [&](Dc& d, Point o) { fill(d, at.moved(o.x, o.y), style & WS_DISABLED ? FAINT : ACCENT); });
            (void)win32::SetBkMode(p.dc, TRANSPARENT);
            (void)win32::SetTextColor(p.dc, row.chosen ? 0xFFFFFF : style & WS_DISABLED ? win32::GetSysColor(COLOR_GRAYTEXT) : ink);
            Rect in = { at.left + px(3) - left, at.top, at.right, at.bottom };
            (void)win32::DrawTextW(p.dc, text, -1, &in, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (style & LBS_TABSTOPS ? DT_EXPANDTABS : 0));
            if (focus && (style & (LBS_MULTIPLE | LBS_EXTENDED))) (void)win32::DrawFocusRect(p.dc, &at);
        }
        Hold hold;
        give(text);
    }
}

inline i32 list_high(uptr h, u32 style, uptr owner, u32 id, bool combo) {
    const i32 text = font_high(h);
    if (!(style & LBS_OWNERFIXED)) return text + px(combo ? 3 : 1);
    MeasureFacts f{ combo ? 3u : 2u, id, 0, static_cast<u32>(client_of(h).w()), static_cast<u32>(text), 0 };
    (void)deliver(owner, WM_MEASUREITEM, id, reinterpret_cast<iptr>(&f));
    return within(static_cast<i32>(f.h), 1, 1000);
}

inline i32 compare_rows(uptr h, const Row& a, const u16* text, uptr data) {
    const u32 style = style_bits(h);
    if (worded(style)) return win32::lstrcmpiW(a.text ? a.text : lit(u""), text ? text : lit(u""));
    const struct {
        u32 kind, id;
        uptr window;
        u32 first;
        uptr first_data;
        u32 second;
        uptr second_data;
        u32 locale;
    } f{ 2, list_id(h), h, 0, a.data, ~0u, data, 0x409 };
    return static_cast<i32>(deliver(list_owner(h), WM_COMPAREITEM, f.id, reinterpret_cast<iptr>(&f)));
}

inline i32 add_row(uptr h, i32 where, iptr given, bool sorts) {
    const u32 style = style_bits(h);
    const u16* text = worded(style) ? reinterpret_cast<const u16*>(given) : nullptr;
    const uptr data = worded(style) ? 0 : static_cast<uptr>(given);
    i32 count = 0;
    {
        Hold hold;
        const ListData* d = data_of<ListData>(h);
        if (!d) return LB_ERR;
        count = static_cast<i32>(d->rows.count);
    }
    if (sorts && (style & LBS_SORT)) {
        i32 low = 0, high = count;
        while (low < high) {
            const i32 middle = (low + high) / 2;
            Row row{};
            {
                Hold hold;
                const ListData* d = data_of<ListData>(h);
                if (!d || middle >= static_cast<i32>(d->rows.count)) return LB_ERR;
                row = d->rows[static_cast<u32>(middle)];
            }
            if (compare_rows(h, row, text, data) <= 0) low = middle + 1;
            else high = middle;
        }
        where = low;
    }
    if (where < 0) where = count;
    if (where > count) return LB_ERR;
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || !d->rows.insert(static_cast<u32>(where), { worded(style) ? copy_text(text ? text : lit(u"")) : nullptr, data, false, d->high })) return -2;
        if (d->chosen >= where) ++d->chosen;
        if (d->current >= where && count) ++d->current;
        if (d->current < 0) d->current = 0;
    }
    if (style & LBS_OWNERVARIABLE) {
        MeasureFacts f{ 2, list_id(h), static_cast<u32>(where), static_cast<u32>(client_of(h).w()), static_cast<u32>(font_high(h)), data };
        {
            Hold hold;
            const ListData* d = data_of<ListData>(h);
            if (d && d->combo) f.kind = 3;
        }
        (void)deliver(list_owner(h), WM_MEASUREITEM, f.control, reinterpret_cast<iptr>(&f));
        Hold hold;
        if (ListData* d = data_of<ListData>(h); d && static_cast<u32>(where) < d->rows.count) d->rows[static_cast<u32>(where)].high = within(static_cast<i32>(f.h), 1, 1000);
    }
    list_changed(h);
    return where;
}

inline void see_row(uptr h, i32 i) {
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || i < 0) return;
        const Rect r = client_of(h);
        const u32 style = style_bits(h);
        if (style & LBS_COLUMNS) {
            const i32 per = rows_down(*d, r), seen_ = most(r.w() / most(d->column, 1), 1) * per;
            if (i < d->top) d->top = i / per * per;
            while (i >= d->top + seen_) d->top += per;
        } else {
            if (i < d->top) d->top = i;
            while (d->top < i && row_rect(*d, r, style, i).bottom > r.h()) ++d->top;
        }
    }
    list_changed(h);
}

inline void choose_row(uptr h, i32 i, bool scrolls = true) {
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d) return;
        for (Row& r : d->rows) r.chosen = false;
        if (static_cast<u32>(i) < d->rows.count && !(style_bits(h) & LBS_NOSEL)) d->rows[static_cast<u32>(i)].chosen = true;
        d->chosen = i;
        if (i >= 0) d->current = i;
        d->anchor = i;
    }
    if (scrolls && i >= 0) see_row(h, i);
    else list_changed(h);
}

inline bool starts_with(const u16* text, const u16* start) {
    for (u32 i = 0; start[i]; ++i)
        if (low_letter(text[i]) != low_letter(start[i])) return false;
    return true;
}
inline i32 seek_row(uptr h, i32 after, iptr given, bool exact) {
    Hold hold;
    const ListData* d = data_of<ListData>(h);
    if (!d || !d->rows.count) return LB_ERR;
    const bool words = worded(style_bits(h));
    const i32 count = static_cast<i32>(d->rows.count);
    for (i32 k = 1; k <= count; ++k) {
        const i32 i = (after < 0 || after >= count ? k - 1 : after + k) % count;
        const Row& r = d->rows[static_cast<u32>(i)];
        if (!words) {
            if (r.data == static_cast<uptr>(given)) return i;
            continue;
        }
        const u16* t = reinterpret_cast<const u16*>(given);
        if (!t) return LB_ERR;
        if (exact ? same_folded(r.text, t) : starts_with(r.text, t)) return i;
    }
    return LB_ERR;
}

inline void drop_row(uptr h, u32 i) {
    Row gone{};
    bool tells = false;
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || i >= d->rows.count) return;
        gone = d->rows[i];
        d->rows.remove(i);
        const i32 at = static_cast<i32>(i);
        if (d->chosen == at) d->chosen = LB_ERR;
        else if (d->chosen > at) --d->chosen;
        if (d->current > at || d->current >= static_cast<i32>(d->rows.count)) --d->current;
        tells = style_bits(h) & (LBS_OWNERFIXED | LBS_OWNERVARIABLE);
    }
    if (tells) {
        const struct {
            u32 kind, id, item;
            uptr window, data;
        } f{ 2, list_id(h), i, h, gone.data };
        (void)deliver(list_owner(h), WM_DELETEITEM, f.id, reinterpret_cast<iptr>(&f));
    }
    Hold hold;
    give(gone.text);
}

inline void list_says(uptr h, u32 code) {
    uptr combo = 0;
    {
        Hold hold;
        const ListData* d = data_of<ListData>(h);
        combo = d ? d->combo : 0;
    }
    if (combo) (void)deliver(combo, WM_COMMAND, 1000 | code << 16, static_cast<iptr>(h));
    else if (style_bits(h) & LBS_NOTIFY) (void)notify(h, code);
}

inline void press_row(uptr h, i32 i, bool first, bool keys) {
    const u32 style = style_bits(h);
    const Queue& q = my_queue();
    const bool shift = is_down(q, VK_SHIFT), control = is_down(q, VK_CONTROL);
    if (i < 0) return;
    bool changed = false;
    if (style & LBS_MULTIPLE) {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || static_cast<u32>(i) >= d->rows.count) return;
        d->current = i;
        if (first && !keys) {
            d->rows[static_cast<u32>(i)].chosen = !d->rows[static_cast<u32>(i)].chosen;
            changed = true;
        }
    } else if (style & LBS_EXTENDED) {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d || static_cast<u32>(i) >= d->rows.count) return;
        d->current = i;
        changed = true;
        if (control && first && !shift && !keys) {
            d->rows[static_cast<u32>(i)].chosen = !d->rows[static_cast<u32>(i)].chosen;
            d->anchor = i;
        } else if (control && keys && !shift) {
            changed = false;
        } else {
            if (!shift && first) d->anchor = i;
            const i32 from = d->anchor < 0 ? i : d->anchor;
            for (i32 k = 0; k < static_cast<i32>(d->rows.count); ++k) d->rows[static_cast<u32>(k)].chosen = k >= least(from, i) && k <= most(from, i);
        }
        d->chosen = i;
    } else {
        {
            Hold hold;
            const ListData* d = data_of<ListData>(h);
            changed = d && d->chosen != i;
        }
        choose_row(h, i);
    }
    see_row(h, i);
    if (changed && (keys || !(style & (LBS_MULTIPLE | LBS_EXTENDED)))) list_says(h, 1);
}

inline void scroll_list(uptr h, i32 to) {
    {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        if (!d) return;
        const i32 at = within(to, 0, last_top(*d, client_of(h), style_bits(h)));
        if (at == d->top) return;
        d->top = at;
    }
    list_changed(h);
}

PEHOST_WINAPI inline iptr list_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const auto with = [h](auto&& use_, iptr none) -> iptr {
        Hold hold;
        ListData* d = data_of<ListData>(h);
        return d ? static_cast<iptr>(use_(*d)) : none;
    };
    const u32 style = style_bits(h);
    const bool many = style & (LBS_MULTIPLE | LBS_EXTENDED);
    switch (message) {
        case WM_NCCREATE: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            {
                Hold hold;
                ListData* d = give_data<ListData>(h);
                Window* w = window_of(h);
                if (!d || !w) return 0;
                d->current = d->chosen = d->anchor = LB_ERR;
                d->high = px(16);
                d->column = px(160);
                if ((w->style & WS_BORDER) && is_child(*w)) {
                    w->style &= ~WS_BORDER;
                    w->ex |= WS_EX_CLIENTEDGE;
                }
                if (w->style & WS_VSCROLL) {
                    w->bars[1].set = true;
                    w->bars[1].page = 1;
                    if (!(c.style & LBS_ALWAYSBAR)) w->style &= ~WS_VSCROLL;
                }
                if (w->style & WS_HSCROLL && !(c.style & LBS_COLUMNS)) w->style &= ~WS_HSCROLL;
                if (c.parameter && w->cls->atom != 0 && same_folded(w->cls->name, "ComboLBox")) d->combo = reinterpret_cast<uptr>(c.parameter);
            }
            return 1;
        }
        case WM_CREATE: {
            const i32 high = list_high(h, style, list_owner(h), list_id(h), with([](const ListData& d) { return d.combo != 0; }, 0) != 0);
            (void)with([&](ListData& d) { return d.high = high; }, 0);
            return 0;
        }
        case WM_DESTROY: (void)deliver(h, 0x184, 0, 0); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: case WM_PRINTCLIENT: paint_list(h, wp); return 0;
        case WM_SETFONT: {
            set_font(h, wp, false);
            if (!(style & (LBS_OWNERFIXED | LBS_OWNERVARIABLE))) {
                const i32 high = list_high(h, style, 0, 0, with([](const ListData& d) { return d.combo != 0; }, 0) != 0);
                (void)with([&](ListData& d) {
                    d.high = high;
                    for (Row& r : d.rows) r.high = high;
                    return 0;
                }, 0);
            }
            list_changed(h);
            return 0;
        }
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_SIZE: {
            const bool combo = with([](const ListData& d) { return d.combo != 0; }, 0) != 0;
            if (!(style & (LBS_NOINTEGRAL | LBS_OWNERVARIABLE | LBS_COLUMNS)) && !combo) {
                const i32 high = static_cast<i32>(with([](const ListData& d) { return d.high; }, 1)), extra = client_of(h).h() % most(high, 1);
                Rect r{};
                (void)win32::GetWindowRect(h, &r);
                if (extra && client_of(h).h() > high) {
                    (void)place_window(h, 0, 0, 0, r.w(), r.h() - extra, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
                    return 0;
                }
            }
            list_changed(h);
            return 0;
        }
        case WM_SETREDRAW:
            (void)with([&](ListData& d) { return d.silent = !wp; }, 0);
            if (wp) list_changed(h);
            return 0;
        case WM_ENABLE: repaint(h); return 0;
        case WM_GETDLGCODE: return 0x81;
        case WM_MOUSEACTIVATE: return with([](const ListData& d) { return d.combo != 0; }, 0) ? 3 : def_proc(h, message, wp, lp);
        case WM_SETFOCUS: case WM_KILLFOCUS:
            (void)with([&](ListData& d) { return d.focus = message == WM_SETFOCUS; }, 0);
            {
                Hold hold;
                if (Window* w = window_of(h)) w->frame = true;
            }
            (void)win32::RedrawWindow(h, nullptr, 0, 0x401);
            list_says(h, message == WM_SETFOCUS ? 4 : 5);
            return 0;
        case WM_LBUTTONDOWN: {
            if (!with([](const ListData& d) { return d.combo != 0; }, 0)) (void)win32::SetFocus(h);
            const i32 i = row_at(h, low_of(lp), high_of(lp), false);
            (void)with([](ListData& d) { return d.pressed = true; }, 0);
            (void)win32::SetCapture(h);
            press_row(h, i, true, false);
            return 0;
        }
        case WM_LBUTTONDBLCLK:
            if (row_at(h, low_of(lp), high_of(lp), false) >= 0) list_says(h, 2);
            return 0;
        case WM_MOUSEMOVE: {
            const bool combo = with([](const ListData& d) { return d.combo != 0; }, 0) != 0, pressed = with([](const ListData& d) { return d.pressed; }, 0) != 0;
            if (!pressed && !combo) return 0;
            const i32 i = row_at(h, low_of(lp), high_of(lp), pressed);
            if (i < 0 || with([&](const ListData& d) { return d.current == i && d.chosen == i; }, 1)) return 0;
            if (combo) choose_row(h, i, pressed);
            else if (!(style & LBS_MULTIPLE)) press_row(h, i, false, false);
            return 0;
        }
        case WM_LBUTTONUP: {
            const bool pressed = with([](ListData& d) { const bool was = d.pressed; d.pressed = false; return was; }, 0) != 0;
            const uptr combo = static_cast<uptr>(with([](const ListData& d) { return d.combo; }, 0));
            if (pressed) (void)win32::ReleaseCapture();
            if (combo) {
                const i32 i = row_at(h, low_of(lp), high_of(lp), false);
                if (pressed || i >= 0) (void)deliver(combo, WM_COMMAND, 1000 | (i >= 0 ? 100u : 101u) << 16, static_cast<iptr>(h));
                return 0;
            }
            if (pressed && many) list_says(h, 1);
            return 0;
        }
        case WM_CAPTURECHANGED: (void)with([](ListData& d) { return d.pressed = false; }, 0); return 0;
        case WM_LEAF_CLOSE: {
            const uptr combo = static_cast<uptr>(with([](const ListData& d) { return d.combo; }, 0));
            if (combo) (void)deliver(combo, WM_COMMAND, 1000 | 101u << 16, static_cast<iptr>(h));
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const i32 by = -high_of(static_cast<iptr>(static_cast<i32>(static_cast<u32>(wp)))) * 3 / 120;
            const i32 top = static_cast<i32>(with([](const ListData& d) { return d.top; }, 0));
            scroll_list(h, top + (style & LBS_COLUMNS ? by * static_cast<i32>(with([&](const ListData& d) { return rows_down(d, client_of(h)); }, 1)) / 3 : by));
            return 0;
        }
        case WM_VSCROLL: case WM_HSCROLL: {
            const u32 code = static_cast<u32>(wp & 0xFFFF);
            const u32 which = message == WM_VSCROLL ? SB_VERT : SB_HORZ;
            ScrollInfo s{ sizeof(s), 23, 0, 0, 0, 0, 0 };
            (void)get_bar(h, which, &s);
            const i32 page = most(static_cast<i32>(s.page) - 1, 1), unit = which == SB_HORZ && !(style & LBS_COLUMNS) ? px(12) : 1;
            const i32 to = code == SB_LINEUP ? s.at - unit : code == SB_LINEDOWN ? s.at + unit : code == SB_PAGEUP ? s.at - page : code == SB_PAGEDOWN ? s.at + page : code == SB_THUMBTRACK || code == SB_THUMBPOSITION ? s.track : code == SB_TOP ? 0 : code == SB_BOTTOM ? s.high : s.at;
            if (code == SB_ENDSCROLL) return 0;
            if (which == SB_HORZ && !(style & LBS_COLUMNS)) {
                (void)with([&](ListData& d) { return d.left = within(to, 0, most(d.widest - client_of(h).w(), 0)); }, 0);
                list_changed(h);
            } else {
                scroll_list(h, which == SB_HORZ ? to * static_cast<i32>(with([&](const ListData& d) { return rows_down(d, client_of(h)); }, 1)) : to);
            }
            return 0;
        }
        case WM_KEYDOWN: {
            i32 now = 0, count = 0, page = 1, per = 0;
            (void)with([&](const ListData& d) {
                now = d.current;
                count = static_cast<i32>(d.rows.count);
                page = most(rows_down(d, client_of(h)) - 1, 1);
                per = style & LBS_COLUMNS ? rows_down(d, client_of(h)) : 0;
                return 0;
            }, 0);
            if (style & LBS_WANTKEYS) {
                const iptr r = deliver(list_owner(h), WM_VKEYTOITEM, (wp & 0xFFFF) | static_cast<uptr>(static_cast<u32>(now)) << 16, static_cast<iptr>(h));
                if (r == -2) return 0;
                if (r >= 0) return press_row(h, static_cast<i32>(r), true, true), 0;
            }
            if (!count) return 0;
            i32 to = now;
            switch (wp) {
                case VK_UP: to = now - 1; break;
                case VK_DOWN: to = now + 1; break;
                case VK_LEFT: to = now - (per ? per : 1); break;
                case VK_RIGHT: to = now + (per ? per : 1); break;
                case VK_PRIOR: to = now - page; break;
                case VK_NEXT: to = now + page; break;
                case VK_HOME: to = 0; break;
                case VK_END: to = count - 1; break;
                case VK_SPACE:
                    if (style & LBS_MULTIPLE) {
                        press_row(h, now, true, false);
                        list_says(h, 1);
                    } else if (style & LBS_EXTENDED) {
                        press_row(h, now, true, false);
                        list_says(h, 1);
                    }
                    return 0;
                default: return 0;
            }
            press_row(h, within(to, 0, count - 1), true, true);
            return 0;
        }
        case WM_CHAR: {
            if (wp <= ' ' || !worded(style)) return 0;
            const u16 start[2] = { static_cast<u16>(wp), 0 };
            const i32 i = seek_row(h, static_cast<i32>(with([](const ListData& d) { return d.current; }, -1)), reinterpret_cast<iptr>(start), false);
            if (i >= 0) press_row(h, i, true, true);
            return 0;
        }
        case 0x180: return add_row(h, -1, lp, true);
        case 0x181: return add_row(h, static_cast<i32>(wp), lp, false);
        case 0x182:
            if (static_cast<iptr>(wp) >= with([](const ListData& d) { return d.rows.count; }, 0)) return LB_ERR;
            drop_row(h, static_cast<u32>(wp));
            list_changed(h);
            return with([](const ListData& d) { return d.rows.count; }, 0);
        case 0x184: {
            while (const iptr n = with([](const ListData& d) { return d.rows.count; }, 0)) drop_row(h, static_cast<u32>(n - 1));
            (void)with([](ListData& d) {
                d.top = d.left = 0;
                return d.current = d.chosen = d.anchor = LB_ERR;
            }, 0);
            list_changed(h);
            return 0;
        }
        case 0x183: case 0x19B: case 0x185: {
            if (!many) return LB_ERR;
            const iptr r = with([&](ListData& d) {
                const i32 count = static_cast<i32>(d.rows.count);
                i32 from = 0, to = count - 1;
                bool on = wp != 0;
                if (message == 0x185) {
                    if (static_cast<i32>(lp) != -1) from = to = static_cast<i32>(lp);
                } else if (message == 0x19B) {
                    from = low_of(lp);
                    to = high_of(lp);
                } else {
                    from = static_cast<i32>(wp);
                    to = static_cast<i32>(lp);
                    on = from <= to;
                    if (!on) {
                        const i32 k = from;
                        from = to;
                        to = k;
                    }
                }
                if (from < 0 || to >= count) return LB_ERR;
                for (i32 i = from; i <= to; ++i) d.rows[static_cast<u32>(i)].chosen = on;
                if (message == 0x185 && on && from == to) d.current = from;
                return 0;
            }, LB_ERR);
            repaint(h);
            return r;
        }
        case 0x186: {
            if (many) return LB_ERR;
            const i32 i = static_cast<i32>(wp);
            const bool fine = i >= 0 && i < static_cast<i32>(with([](const ListData& d) { return d.rows.count; }, 0));
            choose_row(h, fine ? i : LB_ERR);
            return fine ? i : LB_ERR;
        }
        case 0x187: return with([&](const ListData& d) { return wp < d.rows.count ? d.rows[static_cast<u32>(wp)].chosen : LB_ERR; }, LB_ERR);
        case 0x188: return with([&](const ListData& d) { return many ? d.current : d.chosen; }, LB_ERR);
        case 0x189: {
            Hold hold;
            const ListData* d = data_of<ListData>(h);
            if (!d || wp >= d->rows.count || !lp) return LB_ERR;
            const Row& r = d->rows[static_cast<u32>(wp)];
            if (!worded(style)) return *reinterpret_cast<uptr*>(lp) = r.data, static_cast<iptr>(sizeof(uptr));
            const u32 n = length_of(r.text);
            __builtin_memcpy(reinterpret_cast<u16*>(lp), r.text, (n + 1) * 2ull);
            return static_cast<iptr>(n);
        }
        case 0x18A: return with([&](const ListData& d) { return wp >= d.rows.count ? LB_ERR : worded(style) ? static_cast<i32>(length_of(d.rows[static_cast<u32>(wp)].text)) : static_cast<i32>(sizeof(uptr)); }, LB_ERR);
        case 0x18B: return with([](const ListData& d) { return d.rows.count; }, 0);
        case 0x18C: {
            const i32 i = seek_row(h, static_cast<i32>(wp), lp, false);
            if (i >= 0) choose_row(h, i);
            return i;
        }
        case 0x18E: return with([](const ListData& d) { return d.top; }, 0);
        case 0x18F: return seek_row(h, static_cast<i32>(wp), lp, false);
        case 0x1A2: return seek_row(h, static_cast<i32>(wp), lp, true);
        case 0x190: return !many ? LB_ERR : with([](const ListData& d) {
            i32 n = 0;
            for (const Row& r : d.rows) n += r.chosen;
            return n;
        }, 0);
        case 0x191: return !many ? LB_ERR : with([&](const ListData& d) {
            i32 n = 0;
            for (u32 i = 0; i < d.rows.count && static_cast<uptr>(n) < wp; ++i)
                if (d.rows[i].chosen) reinterpret_cast<i32*>(lp)[n++] = static_cast<i32>(i);
            return n;
        }, 0);
        case 0x192: return 1;
        case 0x193: return with([](const ListData& d) { return d.widest; }, 0);
        case 0x194:
            (void)with([&](ListData& d) { return d.widest = static_cast<i32>(wp); }, 0);
            list_changed(h);
            return 0;
        case 0x195:
            (void)with([&](ListData& d) { return d.column = most(static_cast<i32>(wp), 1); }, 0);
            list_changed(h);
            return 0;
        case 0x197: scroll_list(h, static_cast<i32>(wp)); return 0;
        case 0x198: return with([&](const ListData& d) {
            *reinterpret_cast<Rect*>(lp) = row_rect(d, client_of(h), style, static_cast<i32>(wp));
            return wp < d.rows.count ? 1 : LB_ERR;
        }, LB_ERR);
        case 0x199: return with([&](const ListData& d) { return wp < d.rows.count ? static_cast<iptr>(d.rows[static_cast<u32>(wp)].data) : LB_ERR; }, LB_ERR);
        case 0x19A: return with([&](ListData& d) { return static_cast<i32>(wp) == -1 || wp < d.rows.count ? (static_cast<i32>(wp) == -1 ? 0 : (d.rows[static_cast<u32>(wp)].data = static_cast<uptr>(lp), 0)) : LB_ERR; }, LB_ERR);
        case 0x19C: return with([&](ListData& d) { return d.anchor = static_cast<i32>(wp), 0; }, 0);
        case 0x19D: return with([](const ListData& d) { return d.anchor; }, LB_ERR);
        case 0x19E:
            (void)with([&](ListData& d) { return d.current = static_cast<i32>(wp); }, 0);
            see_row(h, static_cast<i32>(wp));
            return 0;
        case 0x19F: return with([](const ListData& d) { return d.current; }, LB_ERR);
        case 0x1A0:
            (void)with([&](ListData& d) {
                const i32 high = most(static_cast<i32>(lp & 0xFFFF), 1);
                if (style & LBS_OWNERVARIABLE && wp < d.rows.count) return d.rows[static_cast<u32>(wp)].high = high;
                return d.high = high;
            }, 0);
            list_changed(h);
            return 0;
        case 0x1A1: return with([&](const ListData& d) { return style & LBS_OWNERVARIABLE && wp < d.rows.count ? d.rows[static_cast<u32>(wp)].high : d.high; }, px(16));
        case 0x1A5: return 0x409;
        case 0x1A8: return static_cast<iptr>(wp);
        case 0x1A9: {
            const i32 i = row_at(h, low_of(lp), high_of(lp), false);
            return i >= 0 ? i : static_cast<iptr>(1 << 16 | (static_cast<i32>(with([](const ListData& d) { return d.rows.count; }, 1)) - 1));
        }
        default: return def_proc(h, message, wp, lp);
    }
}

constexpr u32 CBS_SIMPLE = 1, CBS_DROPDOWN = 2, CBS_LIST = 3, CBS_SORT = 0x100, CBS_HASSTRINGS = 0x200, CBS_NOINTEGRAL = 0x400, CBS_ALWAYSBAR = 0x800;

struct ComboData : Control {
    uptr list, edit;
    i32 dropped_high, dropped_wide, item_high;
    bool open, hot, focus, down, quiet;
    i32 before;
    void free() {}
};

inline Rect combo_button(const Rect& r) { return { r.right - px(18), r.top, r.right, r.bottom }; }
inline i32 combo_high(uptr h) {
    i32 item = 0;
    {
        Hold hold;
        const ComboData* c = data_of<ComboData>(h);
        item = c ? c->item_high : 0;
    }
    return (item ? item : font_high(h)) + px(8);
}

inline void lay_combo(uptr h) {
    const Rect r = client_of(h);
    uptr edit = 0, list = 0;
    {
        Hold hold;
        const ComboData* c = data_of<ComboData>(h);
        if (!c) return;
        edit = c->edit;
        list = c->list;
    }
    const i32 high = combo_high(h);
    const bool simple = (style_bits(h) & 3) == CBS_SIMPLE;
    if (edit) (void)place_window(edit, 0, px(3), px(3), r.w() - (simple ? px(6) : px(22)), high - px(6), SWP_NOZORDER | SWP_NOACTIVATE);
    if (simple && list) (void)place_window(list, 0, 0, high, r.w(), most(r.h() - high, 0), SWP_NOZORDER | SWP_NOACTIVATE);
}

inline u16* combo_text(uptr list, iptr i) {
    const iptr n = i < 0 ? -1 : deliver(list, 0x18A, static_cast<uptr>(i), 0);
    if (n < 0) return nullptr;
    u16* t = nullptr;
    {
        Hold hold;
        t = static_cast<u16*>(take(static_cast<u64>(n + 1) * 2));
    }
    if (t && deliver(list, 0x189, static_cast<uptr>(i), reinterpret_cast<iptr>(t)) < 0) t[0] = 0;
    return t;
}
inline iptr combo_says(uptr h, uptr edit, uptr wp, iptr lp) {
    const auto hush = [h](bool on) {
        Hold hold;
        if (ComboData* c = data_of<ComboData>(h)) c->quiet = on;
    };
    hush(true);
    const iptr r = deliver(edit, WM_SETTEXT, wp, lp);
    hush(false);
    return r;
}
inline bool combo_quiet(uptr h) {
    Hold hold;
    const ComboData* c = data_of<ComboData>(h);
    return !c || c->quiet;
}
inline void combo_shows(uptr h) {
    uptr edit = 0, list = 0;
    {
        Hold hold;
        const ComboData* c = data_of<ComboData>(h);
        if (!c) return;
        edit = c->edit;
        list = c->list;
    }
    if (edit && worded(style_bits(list))) {
        u16* t = combo_text(list, deliver(list, 0x188, 0, 0));
        (void)deliver(edit, WM_SETTEXT, 0, reinterpret_cast<iptr>(t ? t : lit(u"")));
        (void)deliver(edit, 0xB1, 0, -1);
        Hold hold;
        give(t);
    }
    repaint(h);
}

inline void close_combo(uptr h, bool keeps) {
    uptr list = 0;
    i32 before = -1;
    {
        Hold hold;
        ComboData* c = data_of<ComboData>(h);
        if (!c || !c->open) return;
        c->open = false;
        list = c->list;
        before = c->before;
    }
    const bool changed = deliver(list, 0x188, 0, 0) != before;
    if (!keeps) (void)deliver(list, 0x186, static_cast<uptr>(static_cast<iptr>(before)), 0);
    (void)win32::ShowWindow(list, 0);
    if (keeps) combo_shows(h);
    (void)notify(h, keeps ? 9 : 10);
    if (keeps && changed) (void)notify(h, 1);
    (void)notify(h, 8);
    repaint(h);
}

inline void open_combo(uptr h) {
    uptr list = 0;
    i32 wide = 0, high = 0;
    {
        Hold hold;
        const ComboData* c = data_of<ComboData>(h);
        if (!c || c->open || (style_bits(h) & 3) == CBS_SIMPLE) return;
        list = c->list;
        wide = c->dropped_wide;
        high = c->dropped_high;
    }
    (void)notify(h, 7);
    Rect r{};
    (void)win32::GetWindowRect(h, &r);
    const iptr count = deliver(list, 0x18B, 0, 0), row = deliver(list, 0x1A1, 0, 0);
    const i32 all = static_cast<i32>(most(static_cast<i32>(count), 1) * row) + 2, usual = static_cast<i32>(row) * 12 + 2;
    high = least(all, most(high - (r.h() + px(2)), least(usual, all)));
    if (high < all) high = (high - 2) / static_cast<i32>(most(static_cast<i32>(row), 1)) * static_cast<i32>(row) + 2;
    {
        Hold hold;
        ComboData* c = data_of<ComboData>(h);
        const Window* w = window_of(h);
        Window* l = window_of(list);
        if (!c || !w || !l || !l->top) return;
        c->open = true;
        l->top->pane.beside = false;
        const Window& t = top_of(*w);
        const Point o = pane_origin(t);
        const auto dev = [&](i32 v) { return t.top ? to_device(*t.top, v) : v; };
        l->top->pane.from = { dev(r.left - o.x), dev(r.top - o.y), dev(r.right - o.x), dev(r.bottom - o.y) };
    }
    const i32 now = static_cast<i32>(deliver(list, 0x188, 0, 0));
    {
        Hold hold;
        if (ComboData* c = data_of<ComboData>(h)) c->before = now;
    }
    (void)place_window(list, 0, r.left, r.bottom, most(wide, r.w()), most(high, px(20)), SWP_NOACTIVATE | SWP_NOZORDER);
    (void)win32::ShowWindow(list, 8);
    if (now >= 0) see_row(list, now);
    list_bars(list);
    repaint(h);
}

inline void paint_combo(uptr h, uptr given) {
    Painting p(h, given);
    if (!p.dc) return;
    ComboData c{};
    {
        Hold hold;
        if (const ComboData* d = data_of<ComboData>(h)) c = *d;
    }
    const u32 style = style_bits(h);
    const Rect all = client_of(h);
    const Rect r = { 0, 0, all.w(), least(all.h(), combo_high(h)) };
    const bool off = style & WS_DISABLED, lists = (style & 3) == CBS_LIST;
    const uptr brush = back_brush(h, p.dc, WM_CTLCOLORBTN);
    (void)win32::FillRect(p.dc, &all, brush);
    bool focus = c.focus;
    if (c.edit && win32::GetFocus() == c.edit) focus = true;
    on_board(p.dc, [&](Dc& d, Point o) {
        const Rect at = r.moved(o.x, o.y);
        if (lists) push_face(d, at, Mood{ off, c.open, false, c.hot, false, false, focus });
        else field_face(d, at, focus, off);
        if ((style & 3) != CBS_SIMPLE) chevron(d, combo_button(at).moved(-px(2), 0), Way::Down, off ? FAINT : 0x5A6275, px(8));
    });
    if (!lists) return;
    const iptr i = deliver(c.list, 0x188, 0, 0);
    const Rect in = { r.left + px(5), r.top + px(3), r.right - px(20), r.bottom - px(3) };
    if (style & (LBS_OWNERFIXED | LBS_OWNERVARIABLE)) {
        if (i < 0) return;
        const DrawFacts f{ 3, id_of(h), static_cast<u32>(i), 1, 0x1000u | (focus ? 0u : 0u) | (off ? 4u : 0), h, p.dc, in, static_cast<uptr>(deliver(c.list, 0x199, static_cast<uptr>(i), 0)) };
        (void)win32::SetBkColor(p.dc, win32::GetSysColor(COLOR_WINDOW));
        (void)win32::SetTextColor(p.dc, 0);
        (void)deliver(parent_of(h), WM_DRAWITEM, f.control, reinterpret_cast<iptr>(&f));
        return;
    }
    u16* t = combo_text(c.list, i);
    if (!t) return;
    (void)win32::SetBkMode(p.dc, TRANSPARENT);
    (void)win32::SetTextColor(p.dc, off ? win32::GetSysColor(COLOR_GRAYTEXT) : 0x30211B);
    Rect at = in;
    (void)win32::DrawTextW(p.dc, t, -1, &at, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    Hold hold;
    give(t);
}

inline void step_combo(uptr h, uptr list, u32 vk) {
    const i32 count = static_cast<i32>(deliver(list, 0x18B, 0, 0)), now = static_cast<i32>(deliver(list, 0x188, 0, 0));
    if (!count) return;
    const i32 to = within(vk == VK_UP ? now - 1 : vk == VK_DOWN ? now + 1 : vk == VK_PRIOR ? now - 8 : vk == VK_NEXT ? now + 8 : vk == VK_HOME ? 0 : count - 1, 0, count - 1);
    if (to == now) return;
    (void)deliver(list, 0x186, static_cast<uptr>(to), 0);
    combo_shows(h);
    bool open = false;
    {
        Hold hold;
        if (ComboData* c = data_of<ComboData>(h)) {
            open = c->open;
            c->before = to;
        }
    }
    if (!open) (void)notify(h, 9);
    (void)notify(h, 1);
}

inline bool combo_key(uptr h, u32 vk) {
    uptr list = 0;
    bool open = false;
    {
        Hold hold;
        const ComboData* c = data_of<ComboData>(h);
        if (!c) return false;
        list = c->list;
        open = c->open;
    }
    const bool alt = is_down(my_queue(), VK_MENU);
    if (vk == VK_F4 || (alt && (vk == VK_DOWN || vk == VK_UP))) return open ? close_combo(h, true) : open_combo(h), true;
    if (open && (vk == VK_RETURN || vk == VK_ESCAPE)) return close_combo(h, vk == VK_RETURN), true;
    if (vk == VK_UP || vk == VK_DOWN || vk == VK_PRIOR || vk == VK_NEXT) return step_combo(h, list, vk), true;
    if ((vk == VK_HOME || vk == VK_END) && (style_bits(h) & 3) == CBS_LIST) return step_combo(h, list, vk), true;
    return false;
}

PEHOST_WINAPI inline iptr combo_edit_proc(uptr h, u32 message, uptr wp, iptr lp) {
    const uptr up = parent_of(h);
    if ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN) && combo_key(up, static_cast<u32>(wp))) return 0;
    return edit_proc(h, message, wp, lp);
}

PEHOST_WINAPI inline iptr combo_proc(uptr h, u32 message, uptr wp, iptr lp) {
    uptr list = 0, edit = 0;
    bool open = false;
    {
        Hold hold;
        if (const ComboData* c = data_of<ComboData>(h)) {
            list = c->list;
            edit = c->edit;
            open = c->open;
        }
    }
    switch (message) {
        case WM_NCCREATE: {
            Hold hold;
            if (!give_data<ComboData>(h)) return 0;
            if (Window* w = window_of(h)) {
                w->style &= ~(WS_BORDER | WS_VSCROLL | WS_HSCROLL);
                w->ex &= ~WS_EX_CLIENTEDGE;
            }
            return 1;
        }
        case WM_CREATE: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            const u32 kind = c.style & 3;
            const u32 bits = LBS_NOTIFY | (c.style & CBS_SORT ? LBS_SORT : 0) | (c.style & (LBS_OWNERFIXED | LBS_OWNERVARIABLE)) | (c.style & CBS_HASSTRINGS ? LBS_HASSTRINGS : 0) | LBS_NOINTEGRAL | WS_VSCROLL | (c.style & CBS_ALWAYSBAR ? LBS_ALWAYSBAR : 0);
            uptr l = 0, e = 0;
            {
                Hold hold;
                if (ComboData* d = data_of<ComboData>(h)) d->dropped_high = c.h;
            }
            if (kind == CBS_SIMPLE) l = make_window(0, lit(u"ComboLBox"), nullptr, WS_CHILD | WS_VISIBLE | WS_BORDER | bits, 0, 0, 0, 0, h, 1000, c.module, reinterpret_cast<void*>(h));
            else l = make_window(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, lit(u"ComboLBox"), nullptr, WS_POPUP | WS_BORDER | bits, 0, 0, 0, 0, h, 0, c.module, reinterpret_cast<void*>(h));
            if (!l) return -1;
            if (kind != CBS_LIST) {
                e = make_window(0, lit(u"EDIT"), nullptr, WS_CHILD | WS_VISIBLE | ES_NOHIDESEL | (c.style & 0x40 ? ES_AUTOHSCROLL : ES_AUTOHSCROLL), 0, 0, 0, 0, h, 1001, c.module, nullptr);
                (void)write_long(e, -4, reinterpret_cast<iptr>(&combo_edit_proc), sizeof(iptr), true);
            }
            {
                Hold hold;
                if (ComboData* d = data_of<ComboData>(h)) {
                    d->list = l;
                    d->edit = e;
                }
            }
            if (c.style & LBS_OWNERFIXED) {
                MeasureFacts f{ 3, id_of(h), ~0u, static_cast<u32>(c.w), static_cast<u32>(font_high(h)), 0 };
                (void)deliver(parent_of(h), WM_MEASUREITEM, f.control, reinterpret_cast<iptr>(&f));
                Hold hold;
                if (ComboData* d = data_of<ComboData>(h)) d->item_high = within(static_cast<i32>(f.h), 1, 500);
            }
            if (kind != CBS_SIMPLE) (void)place_window(h, 0, 0, 0, c.w, combo_high(h), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            lay_combo(h);
            return 0;
        }
        case WM_WINDOWPOSCHANGING: {
            Place* p = reinterpret_cast<Place*>(lp);
            if (list && (style_bits(h) & 3) != CBS_SIMPLE && !(p->flags & SWP_NOSIZE)) {
                if (p->h > combo_high(h)) {
                    Hold hold;
                    if (ComboData* d = data_of<ComboData>(h)) d->dropped_high = p->h;
                }
                p->h = combo_high(h);
            }
            return 0;
        }
        case WM_DESTROY:
            if (list && (style_bits(h) & 3) != CBS_SIMPLE) (void)win32::DestroyWindow(list);
            return 0;
        case WM_SIZE: lay_combo(h); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: case WM_PRINTCLIENT: paint_combo(h, wp); return 0;
        case WM_SETFONT: {
            set_font(h, wp, false);
            if (edit) (void)deliver(edit, WM_SETFONT, wp, lp);
            if (list) (void)deliver(list, WM_SETFONT, wp, lp);
            Rect r{};
            (void)win32::GetWindowRect(h, &r);
            if ((style_bits(h) & 3) != CBS_SIMPLE) (void)place_window(h, 0, 0, 0, r.w(), combo_high(h), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            lay_combo(h);
            repaint(h);
            return 0;
        }
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_ENABLE:
            if (edit) (void)win32::EnableWindow(edit, wp != 0);
            repaint(h);
            return 0;
        case WM_GETDLGCODE: return open && wp != VK_TAB ? 0x85 : 0x81;
        case WM_SETFOCUS:
            if (edit) {
                (void)win32::SetFocus(edit);
                (void)deliver(edit, 0xB1, 0, -1);
                return 0;
            }
            {
                Hold hold;
                if (ComboData* c = data_of<ComboData>(h)) c->focus = true;
            }
            repaint(h);
            (void)notify(h, 3);
            return 0;
        case WM_KILLFOCUS: {
            {
                Hold hold;
                if (ComboData* c = data_of<ComboData>(h)) c->focus = false;
            }
            close_combo(h, false);
            repaint(h);
            if (!edit) (void)notify(h, 4);
            return 0;
        }
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            if (win32::GetFocus() != (edit ? edit : h)) (void)win32::SetFocus(edit ? edit : h);
            if (open) close_combo(h, false);
            else open_combo(h);
            return 0;
        case WM_MOUSEMOVE: {
            bool fresh = false;
            {
                Hold hold;
                ComboData* c = data_of<ComboData>(h);
                fresh = c && !c->hot;
                if (c) c->hot = true;
            }
            if (fresh) {
                win32::TrackFacts t{ sizeof(t), 2, h, 0 };
                (void)win32::TrackMouseEvent(&t);
                repaint(h);
            }
            return 0;
        }
        case WM_MOUSELEAVE: {
            {
                Hold hold;
                if (ComboData* c = data_of<ComboData>(h)) c->hot = false;
            }
            repaint(h);
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (open) return deliver(list, message, wp, lp);
            if (win32::GetFocus() == (edit ? edit : h)) return step_combo(h, list, static_cast<i32>(static_cast<u32>(wp)) > 0 ? VK_UP : VK_DOWN), 0;
            return def_proc(h, message, wp, lp);
        case WM_KEYDOWN: case WM_SYSKEYDOWN: return combo_key(h, static_cast<u32>(wp)) ? 0 : def_proc(h, message, wp, lp);
        case WM_CHAR: {
            if (edit) return deliver(edit, message, wp, lp);
            if (wp < ' ') return 0;
            const u16 start[2] = { static_cast<u16>(wp), 0 };
            const iptr i = seek_row(list, static_cast<i32>(deliver(list, 0x188, 0, 0)), reinterpret_cast<iptr>(start), false);
            if (i < 0) return 0;
            (void)deliver(list, 0x186, static_cast<uptr>(i), 0);
            combo_shows(h);
            if (!open) (void)notify(h, 1);
            return 0;
        }
        case WM_COMMAND: {
            const u32 code = static_cast<u32>(wp >> 16) & 0xFFFF;
            if (static_cast<uptr>(lp) == list) {
                if (code == 100) close_combo(h, true);
                else if (code == 101) close_combo(h, false);
                else if (code == 1 && (style_bits(h) & 3) == CBS_SIMPLE) {
                    combo_shows(h);
                    (void)notify(h, 9);
                    (void)notify(h, 1);
                } else if (code == 2) {
                    (void)notify(h, 2);
                }
            } else if (static_cast<uptr>(lp) == edit) {
                if (code == 0x100) {
                    repaint(h);
                    (void)notify(h, 3);
                } else if (code == 0x200) {
                    close_combo(h, false);
                    repaint(h);
                    (void)notify(h, 4);
                } else if ((code == 0x300 || code == 0x400) && !combo_quiet(h)) {
                    (void)notify(h, code == 0x300 ? 5 : 6);
                }
            }
            return 0;
        }
        case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: case WM_CTLCOLORSTATIC: return deliver(parent_of(h), message, wp, lp);
        case WM_SETTEXT:
            return edit ? combo_says(h, edit, wp, lp) : LB_ERR;
        case WM_GETTEXT: case WM_GETTEXTLENGTH: {
            if (edit) return deliver(edit, message, wp, lp);
            u16* t = combo_text(list, deliver(list, 0x188, 0, 0));
            u32 n = t ? length_of(t) : 0;
            if (message == WM_GETTEXT && wp && lp) {
                n = n < wp - 1 ? n : static_cast<u32>(wp - 1);
                u16* out = reinterpret_cast<u16*>(lp);
                if (n) __builtin_memcpy(out, t, n * 2ull);
                out[n] = 0;
            }
            Hold hold;
            give(t);
            return static_cast<iptr>(n);
        }
        case WM_CUT: case WM_COPY: case WM_PASTE: case WM_CLEAR: return edit ? deliver(edit, message, wp, lp) : 0;
        case 0x140: return edit ? deliver(edit, 0xB0, wp, lp) : LB_ERR;
        case 0x141: return edit ? (deliver(edit, 0xC5, wp, 0), 1) : 1;
        case 0x142: return edit ? deliver(edit, 0xB1, static_cast<uptr>(static_cast<iptr>(low_of(lp))), high_of(lp)) : LB_ERR;
        case 0x143: return deliver(list, 0x180, 0, lp);
        case 0x144: {
            const iptr r = deliver(list, 0x182, wp, 0);
            repaint(h);
            return r;
        }
        case 0x146: return deliver(list, 0x18B, 0, 0);
        case 0x147: return deliver(list, 0x188, 0, 0);
        case 0x148: return deliver(list, 0x189, wp, lp);
        case 0x149: return deliver(list, 0x18A, wp, 0);
        case 0x14A: return deliver(list, 0x181, wp, lp);
        case 0x14B:
            (void)deliver(list, 0x184, 0, 0);
            if (edit) (void)deliver(edit, WM_SETTEXT, 0, reinterpret_cast<iptr>(lit(u"")));
            repaint(h);
            return 0;
        case 0x14C: return deliver(list, 0x18F, wp, lp);
        case 0x158: return deliver(list, 0x1A2, wp, lp);
        case 0x14D: {
            const iptr i = deliver(list, 0x18C, wp, lp);
            if (i >= 0) combo_shows(h);
            return i;
        }
        case 0x14E: {
            const iptr i = deliver(list, 0x186, wp, 0);
            combo_shows(h);
            return i;
        }
        case 0x14F:
            if (wp) open_combo(h);
            else close_combo(h, false);
            return 1;
        case 0x150: return deliver(list, 0x199, wp, 0);
        case 0x151: return deliver(list, 0x19A, wp, lp);
        case 0x152: return win32::GetWindowRect(list, reinterpret_cast<Rect*>(lp));
        case 0x153: {
            if (static_cast<i32>(wp) != -1) return deliver(list, 0x1A0, wp, lp);
            {
                Hold hold;
                if (ComboData* c = data_of<ComboData>(h)) c->item_high = most(static_cast<i32>(lp & 0xFFFF), 1);
            }
            Rect r{};
            (void)win32::GetWindowRect(h, &r);
            (void)place_window(h, 0, 0, 0, r.w(), combo_high(h), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case 0x154: return static_cast<i32>(wp) == -1 ? combo_high(h) - px(8) : deliver(list, 0x1A1, wp, 0);
        case 0x155: case 0x156: return 0;
        case 0x157: return open;
        case 0x159: case 0x15A: return 0x409;
        case 0x15B: return deliver(list, 0x18E, 0, 0);
        case 0x15C: return deliver(list, 0x197, wp, 0);
        case 0x15F: { Hold hold; const ComboData* c = data_of<ComboData>(h); return c ? c->dropped_wide : 0; }
        case 0x160: { Hold hold; ComboData* c = data_of<ComboData>(h); return c ? c->dropped_wide = static_cast<i32>(wp) : LB_ERR; }
        case 0x161: return static_cast<iptr>(wp);
        case 0x164: {
            struct Facts {
                u32 size;
                Rect item, button;
                u32 state;
                uptr combo, edit, list;
            }* f = reinterpret_cast<Facts*>(lp);
            const Rect r = client_of(h);
            *f = { f->size, { px(3), px(3), r.right - px(19), r.bottom - px(3) }, combo_button(r), open ? 8u : 0, h, edit, list };
            return 1;
        }
        default: return def_proc(h, message, wp, lp);
    }
}

}
