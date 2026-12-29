#pragma once
#include "controls.hpp"

namespace pehost::win32 {
PEHOST_WINAPI inline i32 OpenClipboard(uptr h);
PEHOST_WINAPI inline i32 CloseClipboard();
PEHOST_WINAPI inline i32 EmptyClipboard();
PEHOST_WINAPI inline uptr SetClipboardData(u32 format, uptr data);
PEHOST_WINAPI inline uptr GetClipboardData(u32 format);
}

namespace pehost::gui {

constexpr u32 ES_CENTER = 1, ES_RIGHT = 2, ES_MULTILINE = 4, ES_UPPERCASE = 8, ES_LOWERCASE = 0x10, ES_PASSWORD = 0x20, ES_AUTOVSCROLL = 0x40, ES_AUTOHSCROLL = 0x80, ES_NOHIDESEL = 0x100, ES_READONLY = 0x800, ES_WANTRETURN = 0x1000,
              ES_NUMBER = 0x2000;
constexpr uptr DRAG_TIMER = 0xFFF2;

struct EditData : Control {
    List<u16> text;
    List<u32> lines;
    u32 anchor, caret;
    i32 first, left;
    i32 want_x;
    u32 limit;
    bool modified, focus, selecting, many, wraps, quiet;
    u16 hidden;
    i32 margin_left, margin_right;
    Rect box;
    bool boxed;
    i32 tab;
    List<u16> undo_text;
    u32 undo_at, undo_length;
    bool undo_any, undo_typing;
    u16* cue;
    i32 line_high;
    i32 widest;
    void free() {
        text.drop();
        lines.drop();
        undo_text.drop();
        give(cue);
    }
    u32 low() const { return anchor < caret ? anchor : caret; }
    u32 high() const { return anchor < caret ? caret : anchor; }
};

struct EditView {
    EditData* e;
    Window* w;
    Style s;
    Rect box;
    u32 style;
};

inline bool edit_view(uptr h, EditView* v) {
    v->w = window_of(h);
    v->e = v->w ? static_cast<EditData*>(v->w->data) : nullptr;
    if (!v->e) return false;
    const Font* f = font_of(font_for(h));
    v->s = f ? style_of(nullptr, f->log) : menu_style();
    const Metrics m = metrics_of(v->s);
    v->e->line_high = most(m.ascent + m.descent, 1);
    v->style = v->w->style;
    v->box = client_rect(*v->w);
    const bool edged = v->w->ex & (WS_EX_CLIENTEDGE | WS_EX_STATICEDGE) || v->style & WS_BORDER;
    if (v->e->boxed && v->e->many) {
        v->box = v->e->box.common(v->box);
    } else {
        v->box = { v->box.left + v->e->margin_left + (edged ? 1 : 0), v->box.top + (edged ? 1 : 0), v->box.right - v->e->margin_right - 1, v->box.bottom - (edged ? 1 : 0) };
        if (!v->e->many && v->box.h() > v->e->line_high) v->box.top += least((v->box.h() - v->e->line_high) / 2, px(edged ? 2 : 1));
    }
    return true;
}

inline i32 step_in(const EditView& v, u32 at, i32 x, u32* units) {
    const EditData& e = *v.e;
    if (e.hidden) {
        *units = 1;
        return step_of(v.s, e.hidden, {});
    }
    const u32 c = letter_at(&e.text[0], e.text.count, at, units);
    if (c == '\t') {
        const i32 stop = e.tab ? e.tab : most(8 * advance_of(v.s, glyph_of(v.s.face, 'x')), 1);
        return (x / stop + 1) * stop - x;
    }
    return shows(c) ? step_of(v.s, c, {}) : 0;
}

inline u32 line_end(const EditData& e, u32 line) {
    u32 end = line + 1 < e.lines.count ? e.lines[line + 1] : e.text.count;
    const u32 start = e.lines[line];
    if (end > start && line + 1 < e.lines.count) {
        if (e.text[end - 1] == '\n') --end;
        if (end > start && e.text[end - 1] == '\r') --end;
    }
    return end;
}
inline u32 line_of(const EditData& e, u32 at) {
    u32 low = 0, high = e.lines.count;
    while (high - low > 1) {
        const u32 middle = (low + high) / 2;
        if (e.lines[middle] <= at) low = middle;
        else high = middle;
    }
    return low;
}
inline i32 x_of(const EditView& v, u32 line, u32 at) {
    i32 x = 0;
    const u32 end = line_end(*v.e, line);
    for (u32 i = v.e->lines[line], k = 0; i < at && i < end; i += k) x += step_in(v, i, x, &k);
    return x;
}
inline i32 line_shift(const EditView& v, u32 line) {
    if (!(v.style & (ES_CENTER | ES_RIGHT))) return 0;
    const i32 spare = v.box.w() - x_of(v, line, line_end(*v.e, line));
    return spare <= 0 ? 0 : v.style & ES_RIGHT ? spare : spare / 2;
}

inline void break_lines(EditView& v, u32 from_line) {
    EditData& e = *v.e;
    if (!from_line || !e.lines.count) {
        e.lines.count = 0;
        (void)e.lines.push(0);
        e.widest = 0;
        from_line = 0;
    } else {
        e.lines.count = from_line + 1;
    }
    if (!e.many) {
        e.widest = x_of(v, 0, e.text.count);
        return;
    }
    const i32 room = most(v.box.w(), px(8));
    u32 start = e.lines[e.lines.count - 1], space = 0;
    i32 x = 0, at_space = 0;
    for (u32 i = start, k = 1; i < e.text.count; i += k) {
        if (e.text[i] == '\n') {
            e.widest = most(e.widest, x);
            (void)e.lines.push(i + 1);
            start = i + 1;
            x = 0;
            space = 0;
            k = 1;
            continue;
        }
        const i32 w = step_in(v, i, x, &k);
        if (e.wraps && x + w > room && i > start && e.text[i] != ' ' && e.text[i] != '\r') {
            const u32 at = space > start ? space : i;
            (void)e.lines.push(at);
            x = space > start ? x - at_space : 0;
            start = at;
            space = 0;
        }
        x += w;
        if (e.text[i] == ' ' || e.text[i] == '\t') {
            space = i + 1;
            at_space = x;
        }
    }
    e.widest = most(e.widest, x);
}

inline u32 rows_seen(const EditView& v) { return static_cast<u32>(most(v.box.h() / v.e->line_high, 1)); }

inline void edit_bars(uptr h) {
    ScrollInfo tall{ sizeof(ScrollInfo), 7 | 8, 0, 0, 0, 0, 0 }, wide = tall;
    bool any_tall = false, any_wide = false;
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v) || !v.e->many) return;
        any_tall = v.style & WS_VSCROLL;
        any_wide = (v.style & WS_HSCROLL) && !v.e->wraps;
        tall.high = static_cast<i32>(v.e->lines.count) - 1;
        tall.page = rows_seen(v);
        tall.at = v.e->first;
        wide.high = v.e->widest + px(20);
        wide.page = static_cast<u32>(most(v.box.w(), 1));
        wide.at = v.e->left;
    }
    if (any_tall) (void)set_bar(h, SB_VERT, tall, true);
    if (any_wide) (void)set_bar(h, SB_HORZ, wide, true);
}

inline Point spot_of(const EditView& v, u32 at) {
    const u32 line = line_of(*v.e, at);
    return { v.box.left + line_shift(v, line) + x_of(v, line, at) - v.e->left, v.box.top + (static_cast<i32>(line) - v.e->first) * v.e->line_high };
}

inline void put_caret(uptr h) {
    Point p{};
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v) || !v.e->focus) return;
        p = spot_of(v, v.e->caret);
        if (p.y < v.box.top || p.y + v.e->line_high > v.box.bottom + v.e->line_high / 2) p = { -1000, -1000 };
    }
    (void)win32::SetCaretPos(p.x, p.y);
}

inline bool show_place(uptr h) {
    bool moved = false;
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return false;
        EditData& e = *v.e;
        const i32 line = static_cast<i32>(line_of(e, e.caret)), rows = static_cast<i32>(rows_seen(v));
        const i32 before = e.first, left = e.left;
        if (line < e.first) e.first = line;
        if (line >= e.first + rows) e.first = line - rows + 1;
        e.first = within(e.first, 0, most(static_cast<i32>(e.lines.count) - 1, 0));
        const i32 x = x_of(v, static_cast<u32>(line), e.caret) + line_shift(v, static_cast<u32>(line)), room = most(v.box.w(), 1);
        if (e.wraps && e.many) {
            e.left = 0;
        } else {
            if (x - e.left >= room) e.left = x - room + (x < e.widest ? room / 4 : 1);
            if (x < e.left) e.left = most(x - room / 4, 0);
            if (e.widest <= room) e.left = 0;
        }
        moved = before != e.first || left != e.left;
    }
    if (moved) edit_bars(h);
    return moved;
}

inline void paint_edit(uptr h, uptr given) {
    Painting p(h, given);
    if (!p.dc) return;
    const bool still = style_bits(h) & (ES_READONLY | WS_DISABLED);
    const uptr brush = back_brush(h, p.dc, still ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT);
    const Rect all = client_of(h);
    (void)win32::FillRect(p.dc, &all, brush);
    const u32 paper = rgb_of(win32::GetBkColor(p.dc)), ink = style_bits(h) & WS_DISABLED ? theme(COLOR_GRAYTEXT) : rgb_of(win32::GetTextColor(p.dc));
    (void)paper;
    Hold hold;
    EditView v;
    Dc* d = dc_of(p.dc);
    if (!d || !edit_view(h, &v)) return;
    EditData& e = *v.e;
    const Point o = d->origin;
    Brief<Region> within_box;
    (void)within_box.copy(live(*d));
    (void)keep(within_box, v.box.moved(o.x, o.y));
    const Metrics m = metrics_of(v.s);
    if (!e.text.count && e.cue && !e.focus) {
        i32 x = v.box.left + o.x;
        for (u32 i = 0, k = 0, n = length_of(e.cue); i < n; i += k) {
            const u32 c = letter_at(e.cue, n, i, &k);
            if (const Mask* mask = shows(c) ? g_prints.find(v.s, glyph_of(v.s.face, c)) : nullptr; mask && mask->cover) lay_mask(*d, within_box, x, v.box.top + o.y + m.ascent, *mask, theme(COLOR_GRAYTEXT));
            x += step_of(v.s, c, {});
        }
        return;
    }
    const bool lit = e.focus || (v.style & ES_NOHIDESEL);
    const u32 low = e.low(), high = e.high();
    for (u32 line = static_cast<u32>(e.first); line < e.lines.count; ++line) {
        const i32 y = v.box.top + (static_cast<i32>(line) - e.first) * e.line_high;
        if (y >= v.box.bottom) break;
        const u32 end = line_end(e, line);
        i32 x = 0;
        const i32 base = v.box.left - e.left + line_shift(v, line);
        for (u32 i = e.lines[line], k = 0; i < end; i += k) {
            const i32 w = step_in(v, i, x, &k);
            const i32 at = base + x;
            x += w;
            if (at + w < v.box.left || at > v.box.right) continue;
            const bool chosen = lit && i >= low && i < high;
            if (chosen) {
                Brief<Region> back;
                (void)back.copy(within_box);
                (void)keep(back, Rect{ at, y, at + w, y + e.line_high }.moved(o.x, o.y));
                for (const Rect& r : back.parts) fill(*d, r, ACCENT);
            }
            const u32 c = e.hidden ? e.hidden : letter_at(&e.text[0], e.text.count, i, &k);
            if (!shows(c)) continue;
            if (const Mask* mask = g_prints.find(v.s, glyph_of(v.s.face, c)); mask && mask->cover) lay_mask(*d, within_box, at + o.x, y + o.y + m.ascent, *mask, chosen ? 0xFFFFFF : ink);
        }
        if (lit && end >= low && end < high && line + 1 < e.lines.count && line_end(e, line) != e.lines[line + 1]) {
            Brief<Region> back;
            (void)back.copy(within_box);
            (void)keep(back, Rect{ base + x, y, base + x + px(4), y + e.line_high }.moved(o.x, o.y));
            for (const Rect& r : back.parts) fill(*d, r, ACCENT);
        }
    }
    mark(*d, v.box.moved(o.x, o.y));
}

inline u32 place_at(const EditView& v, i32 x, i32 y) {
    const EditData& e = *v.e;
    const i32 row = (y - v.box.top) < 0 ? (y - v.box.top - e.line_high + 1) / e.line_high : (y - v.box.top) / e.line_high;
    const u32 line = static_cast<u32>(within(e.first + row, 0, static_cast<i32>(e.lines.count) - 1));
    const u32 end = line_end(e, line);
    i32 at = 0;
    x += e.left - v.box.left - line_shift(v, line);
    for (u32 i = e.lines[line], k = 0; i < end; i += k) {
        const i32 w = step_in(v, i, at, &k);
        if (x < at + w / 2) return i;
        at += w;
    }
    if (line + 1 < e.lines.count && end == e.lines[line + 1] && end > e.lines[line]) return end - 1;
    return end;
}

inline bool replace_part(uptr h, u32 from, u32 to, const u16* text, u32 n, bool keeps_undo, bool typing) {
    bool full = false;
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return false;
        EditData& e = *v.e;
        from = from < e.text.count ? from : e.text.count;
        to = to < e.text.count ? to : e.text.count;
        if (e.text.count - (to - from) + n > e.limit) {
            const u32 room = e.limit > e.text.count - (to - from) ? e.limit - (e.text.count - (to - from)) : 0;
            full = true;
            n = n < room ? n : room;
        }
        if (n || to > from) {
            if (keeps_undo) {
                const bool goes_on = typing && e.undo_any && e.undo_typing && to == from && from == e.undo_at + e.undo_length;
                if (goes_on) {
                    e.undo_length += n;
                } else {
                    e.undo_text.count = 0;
                    for (u32 i = from; i < to; ++i) (void)e.undo_text.push(e.text[i]);
                    e.undo_at = from;
                    e.undo_length = n;
                    e.undo_any = true;
                    e.undo_typing = typing && to == from;
                }
            } else {
                e.undo_any = false;
            }
            const u32 gone = to - from, count = e.text.count;
            if (n > gone && !e.text.reserve(count + n - gone)) return false;
            if (count > to) __builtin_memmove(e.text.at + from + n, e.text.at + to, (count - to) * 2ull);
            for (u32 i = 0; i < n; ++i) e.text.at[from + i] = text[i];
            e.text.count = count + n - gone;
            e.anchor = e.caret = from + n;
            e.modified = keeps_undo || e.modified;
            u32 line = e.lines.count ? line_of(e, from) : 0;
            if (line) --line;
            break_lines(v, line);
            e.want_x = -1;
        }
    }
    if (full) (void)notify(h, 0x501);
    return true;
}

inline void after_change(uptr h) {
    (void)show_place(h);
    edit_bars(h);
    put_caret(h);
    bool quiet = false;
    {
        Hold hold;
        const EditData* e = data_of<EditData>(h);
        quiet = !e || e->quiet;
    }
    if (!quiet) (void)notify(h, 0x400);
    repaint(h);
    if (!quiet) (void)notify(h, 0x300);
}

inline void insert_text(uptr h, const u16* text, u32 n, bool typing) {
    u16* made_ = nullptr;
    const u32 style = style_bits(h);
    u32 from = 0, to = 0;
    {
        Hold hold;
        const EditData* e = data_of<EditData>(h);
        if (!e) return;
        from = e->low();
        to = e->high();
        if (!e->many) {
            for (u32 i = 0; i < n; ++i)
                if (text[i] == '\r' || text[i] == '\n') n = i;
        }
        if (style & (ES_UPPERCASE | ES_LOWERCASE) && n) {
            made_ = static_cast<u16*>(take(n * 2ull));
            for (u32 i = 0; made_ && i < n; ++i) made_[i] = style & ES_UPPERCASE ? high_letter(text[i]) : low_letter(text[i]);
            if (made_) text = made_;
        }
    }
    (void)replace_part(h, from, to, text, n, true, typing);
    {
        Hold hold;
        give(made_);
    }
    after_change(h);
}

inline void set_place(uptr h, u32 anchor, u32 caret, bool scrolls = true) {
    bool changed = false;
    {
        Hold hold;
        EditData* e = data_of<EditData>(h);
        if (!e) return;
        anchor = anchor < e->text.count ? anchor : e->text.count;
        caret = caret < e->text.count ? caret : e->text.count;
        changed = e->anchor != e->caret || anchor != caret;
        e->anchor = anchor;
        e->caret = caret;
    }
    if (scrolls && show_place(h)) changed = true;
    put_caret(h);
    if (changed) repaint(h);
}

inline bool wordy(u16 c) { return is_letter(c) || is_digit(c) || c == '_' || c > 0x7F; }
inline u32 word_step(const EditData& e, u32 at, bool back) {
    if (back) {
        while (at && !wordy(e.text[at - 1])) --at;
        while (at && wordy(e.text[at - 1])) --at;
        return at;
    }
    while (at < e.text.count && wordy(e.text[at])) ++at;
    while (at < e.text.count && !wordy(e.text[at])) ++at;
    return at;
}
inline u32 letter_step(const EditData& e, u32 at, bool back) {
    if (back) {
        if (!at) return 0;
        --at;
        if (at && ((e.text[at] == '\n' && e.text[at - 1] == '\r') || (e.text[at] >= 0xDC00 && e.text[at] < 0xE000))) --at;
        return at;
    }
    if (at >= e.text.count) return at;
    const bool pair = at + 1 < e.text.count && ((e.text[at] == '\r' && e.text[at + 1] == '\n') || (e.text[at] >= 0xD800 && e.text[at] < 0xDC00));
    return at + (pair ? 2 : 1);
}

inline void copy_chosen(uptr h) {
    u16* text = nullptr;
    u32 n = 0;
    {
        Hold hold;
        const EditData* e = data_of<EditData>(h);
        if (!e || e->hidden || e->low() == e->high()) return;
        n = e->high() - e->low();
        text = static_cast<u16*>(win32::GlobalAlloc(2, (n + 1) * 2ull));
        if (!text) return;
        __builtin_memcpy(text, &e->text[e->low()], n * 2ull);
        text[n] = 0;
    }
    if (!win32::OpenClipboard(h)) {
        (void)win32::GlobalFree(text);
        return;
    }
    (void)win32::EmptyClipboard();
    (void)win32::SetClipboardData(13, reinterpret_cast<uptr>(text));
    (void)win32::CloseClipboard();
}
inline void paste_text(uptr h) {
    if (!win32::OpenClipboard(h)) return;
    const u16* text = reinterpret_cast<const u16*>(win32::GetClipboardData(13));
    u16* mine = nullptr;
    {
        Hold hold;
        mine = copy_text(text);
    }
    (void)win32::CloseClipboard();
    if (mine) insert_text(h, mine, length_of(mine), false);
    Hold hold;
    give(mine);
}
inline void undo_edit(uptr h) {
    List<u16> back{};
    u32 from = 0, to = 0;
    {
        Hold hold;
        EditData* e = data_of<EditData>(h);
        if (!e || !e->undo_any) return;
        back.swap(e->undo_text);
        from = e->undo_at;
        to = from + e->undo_length;
    }
    (void)replace_part(h, from, to, back.at, back.count, true, false);
    {
        Hold hold;
        if (EditData* e = data_of<EditData>(h)) e->anchor = from;
        back.drop();
    }
    after_change(h);
}

inline void set_edit_text(uptr h, const u16* text) {
    const u32 n = length_of(text);
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return;
        EditData& e = *v.e;
        u32 keep_ = n;
        if (!e.many)
            for (u32 i = 0; i < keep_; ++i)
                if (text[i] == '\r' || text[i] == '\n') keep_ = i;
        e.text.count = 0;
        if (keep_ && e.text.reserve(keep_)) {
            for (u32 i = 0; i < keep_; ++i) e.text.at[i] = v.style & ES_UPPERCASE ? high_letter(text[i]) : v.style & ES_LOWERCASE ? low_letter(text[i]) : text[i];
            e.text.count = keep_;
        }
        e.anchor = e.caret = 0;
        e.first = e.left = 0;
        e.modified = false;
        e.undo_any = false;
        if (e.limit < e.text.count) e.limit = e.text.count;
        break_lines(v, 0);
    }
    after_change(h);
}

inline void relay_edit(uptr h) {
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return;
        break_lines(v, 0);
        v.e->first = within(v.e->first, 0, most(static_cast<i32>(v.e->lines.count - rows_seen(v)), 0));
    }
    edit_bars(h);
    put_caret(h);
    repaint(h);
}

inline void scroll_edit(uptr h, i32 rows, i32 columns) {
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v) || !v.e->many) return;
        const i32 last = most(static_cast<i32>(v.e->lines.count) - static_cast<i32>(rows_seen(v)), 0);
        const i32 first = within(v.e->first + rows, 0, last), left = v.e->wraps ? 0 : within(v.e->left + columns, 0, most(v.e->widest + px(20) - v.box.w(), 0));
        if (first == v.e->first && left == v.e->left) return;
        v.e->first = first;
        v.e->left = left;
    }
    edit_bars(h);
    put_caret(h);
    repaint(h);
}

inline void edit_caret(uptr h) {
    i32 high = 0;
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return;
        high = v.e->line_high;
    }
    (void)win32::CreateCaret(h, 0, most(px(1), 1), high);
    (void)win32::ShowCaret(h);
    put_caret(h);
}

inline bool edit_key(uptr h, u32 vk) {
    const Queue& q = my_queue();
    const bool shift = is_down(q, VK_SHIFT), control = is_down(q, VK_CONTROL), alt = is_down(q, VK_MENU), still = style_bits(h) & ES_READONLY;
    if (alt && vk != VK_BACK) return false;
    if (control && !shift) {
        if (vk == 'C' || vk == VK_INSERT) return copy_chosen(h), true;
        if (vk == 'A') return set_place(h, 0, ~0u, false), true;
        if (still) {
            if (vk == 'X' || vk == 'V' || vk == 'Z') return true;
        } else {
            if (vk == 'X') return (void)deliver(h, WM_CUT, 0, 0), true;
            if (vk == 'V') return (void)deliver(h, WM_PASTE, 0, 0), true;
            if (vk == 'Z') return undo_edit(h), true;
        }
    }
    if (shift && !control && !still) {
        if (vk == VK_INSERT) return (void)deliver(h, WM_PASTE, 0, 0), true;
        if (vk == VK_DELETE) return (void)deliver(h, WM_CUT, 0, 0), true;
    }
    if (alt && vk == VK_BACK) return still ? true : (undo_edit(h), true);
    u32 anchor = 0, caret = 0;
    i32 want = -1;
    bool erases = false;
    {
        Hold hold;
        EditView v;
        if (!edit_view(h, &v)) return false;
        EditData& e = *v.e;
        anchor = e.anchor;
        caret = e.caret;
        const u32 line = line_of(e, caret);
        const auto to_row = [&](i32 to) {
            const u32 row = static_cast<u32>(within(to, 0, static_cast<i32>(e.lines.count) - 1));
            want = e.want_x >= 0 ? e.want_x : x_of(v, line, caret);
            const u32 end = line_end(e, row);
            u32 i = e.lines[row];
            for (u32 k = 0, x = 0; i < end; i += k) {
                const i32 w = step_in(v, i, static_cast<i32>(x), &k);
                if (want < static_cast<i32>(x) + w / 2) break;
                x += static_cast<u32>(w);
            }
            if (i == end && row + 1 < e.lines.count && end == e.lines[row + 1] && end > e.lines[row]) --i;
            return i;
        };
        switch (vk) {
            case VK_LEFT: caret = !shift && !control && anchor != caret ? e.low() : control ? word_step(e, caret, true) : letter_step(e, caret, true); break;
            case VK_RIGHT: caret = !shift && !control && anchor != caret ? e.high() : control ? word_step(e, caret, false) : letter_step(e, caret, false); break;
            case VK_UP: caret = e.many ? line ? to_row(static_cast<i32>(line) - 1) : caret : letter_step(e, caret, true); break;
            case VK_DOWN: caret = e.many ? line + 1 < e.lines.count ? to_row(static_cast<i32>(line) + 1) : caret : letter_step(e, caret, false); break;
            case VK_PRIOR: case VK_NEXT: {
                if (!e.many) return false;
                const i32 rows = most(static_cast<i32>(rows_seen(v)) - 1, 1);
                e.first = within(e.first + (vk == VK_PRIOR ? -rows : rows), 0, most(static_cast<i32>(e.lines.count - rows_seen(v)), 0));
                caret = to_row(static_cast<i32>(line) + (vk == VK_PRIOR ? -rows : rows));
                break;
            }
            case VK_HOME: caret = control ? 0 : e.lines[line]; break;
            case VK_END: {
                caret = control ? e.text.count : line_end(e, line);
                break;
            }
            case VK_DELETE:
                if (still) return true;
                erases = true;
                if (anchor == caret) caret = control ? word_step(e, caret, false) : letter_step(e, caret, false);
                break;
            default: return false;
        }
    }
    if (erases) {
        if (anchor == caret) return true;
        (void)replace_part(h, anchor < caret ? anchor : caret, anchor < caret ? caret : anchor, nullptr, 0, true, false);
        after_change(h);
        return true;
    }
    set_place(h, shift ? anchor : caret, caret);
    Hold hold;
    if (EditData* e = data_of<EditData>(h)) e->want_x = want;
    return true;
}

inline void edit_letter(uptr h, u32 c) {
    const u32 style = style_bits(h);
    if (style & ES_READONLY) return;
    const Queue& q = my_queue();
    if (c == '\b' || c == 0x7F) {
        u32 from = 0, to = 0;
        {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            if (!e) return;
            from = e->low();
            to = e->high();
            if (from == to) from = c == 0x7F ? word_step(*e, to, true) : letter_step(*e, to, true);
        }
        if (from == to) return;
        (void)replace_part(h, from, to, nullptr, 0, true, false);
        after_change(h);
        return;
    }
    if (c == '\r' || c == '\n') {
        if (!(style & ES_MULTILINE)) return;
        const u16 both[2] = { '\r', '\n' };
        insert_text(h, both, 2, true);
        return;
    }
    if (c == '\t' && (!(style & ES_MULTILINE) || is_down(q, VK_CONTROL))) return;
    if (c < 0x20 && c != '\t') return;
    if ((style & ES_NUMBER) && !is_digit(static_cast<u16>(c))) {
        (void)win32::MessageBeep(0);
        return;
    }
    const u16 unit = static_cast<u16>(c);
    insert_text(h, &unit, 1, true);
}

PEHOST_WINAPI inline iptr edit_proc(uptr h, u32 message, uptr wp, iptr lp) {
    switch (message) {
        case WM_NCCREATE: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            Hold hold;
            EditData* e = give_data<EditData>(h);
            Window* w = window_of(h);
            if (!e || !w) return 0;
            e->many = c.style & ES_MULTILINE;
            e->wraps = e->many && !(c.style & (ES_AUTOHSCROLL | WS_HSCROLL));
            e->limit = e->many ? 0x7FFFFFFE : 0x7FFE;
            e->hidden = c.style & ES_PASSWORD ? 0x2022 : 0;
            e->want_x = -1;
            (void)e->lines.push(0);
            if (w->style & WS_BORDER) {
                w->style &= ~WS_BORDER;
                w->ex |= WS_EX_CLIENTEDGE;
            }
            return 1;
        }
        case WM_CREATE: {
            const Creation& c = *reinterpret_cast<const Creation*>(lp);
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) e->quiet = true;
            }
            if (c.name && !is_number(c.name)) set_edit_text(h, static_cast<const u16*>(c.name));
            Hold hold;
            if (EditData* e = data_of<EditData>(h)) e->quiet = false;
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: case WM_PRINTCLIENT: paint_edit(h, wp); return 0;
        case WM_SETFONT: {
            set_font(h, wp, lp != 0);
            {
                Hold hold;
                EditView v;
                if (edit_view(h, &v) && !v.e->boxed) v.e->margin_left = v.e->margin_right = px(2);
            }
            relay_edit(h);
            bool focus = false;
            {
                Hold hold;
                const EditData* e = data_of<EditData>(h);
                focus = e && e->focus;
            }
            if (focus) edit_caret(h);
            return 0;
        }
        case WM_GETFONT: { Hold hold; const Window* w = window_of(h); return w ? static_cast<iptr>(w->font) : 0; }
        case WM_SIZE: relay_edit(h); return 0;
        case WM_ENABLE: repaint(h); return 0;
        case WM_SETTEXT: {
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) e->quiet = e->many;
            }
            set_edit_text(h, lp ? reinterpret_cast<const u16*>(lp) : lit(u""));
            Hold hold;
            if (EditData* e = data_of<EditData>(h)) e->quiet = false;
            return 1;
        }
        case WM_GETTEXT: {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            u16* out = reinterpret_cast<u16*>(lp);
            if (!e || !out || !wp) return 0;
            const u32 n = e->text.count < wp - 1 ? e->text.count : static_cast<u32>(wp - 1);
            __builtin_memcpy(out, e->text.at, n * 2ull);
            out[n] = 0;
            return static_cast<iptr>(n);
        }
        case WM_GETTEXTLENGTH: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? static_cast<iptr>(e->text.count) : 0; }
        case WM_GETDLGCODE: return 0x89 | (style_bits(h) & ES_MULTILINE ? (style_bits(h) & ES_WANTRETURN) || !parent_of(h) ? 4 : 0 : 0);
        case WM_SETCURSOR:
            if (low_of(lp) == HTCLIENT) {
                (void)win32::SetCursor(win32::LoadCursorW(0, numbered(32513)));
                return 1;
            }
            return def_proc(h, message, wp, lp);
        case WM_SETFOCUS: case WM_KILLFOCUS: {
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) {
                    e->focus = message == WM_SETFOCUS;
                    e->undo_typing = false;
                }
                if (Window* w = window_of(h)) w->frame = true;
            }
            if (message == WM_SETFOCUS) edit_caret(h);
            else (void)win32::DestroyCaret();
            (void)win32::RedrawWindow(h, nullptr, 0, 0x401);
            (void)notify(h, message == WM_SETFOCUS ? 0x100 : 0x200);
            return 0;
        }
        case WM_KEYDOWN: case WM_SYSKEYDOWN:
            if (edit_key(h, static_cast<u32>(wp))) return 0;
            if (message == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_ESCAPE)) {
                bool dialog = false;
                const uptr up = parent_of(h);
                {
                    Hold hold;
                    const Window* w = window_of(up);
                    dialog = w && w->is_dialog;
                }
                if (dialog && !(style_bits(h) & ES_WANTRETURN) && wp == VK_RETURN) return 0;
            }
            return def_proc(h, message, wp, lp);
        case WM_CHAR:
            if (is_down(my_queue(), VK_CONTROL) && !is_down(my_queue(), VK_MENU) && wp < 0x20 && wp != '\b' && wp != '\n') return 0;
            edit_letter(h, static_cast<u32>(wp & 0xFFFF));
            return 0;
        case WM_LBUTTONDOWN: {
            if (win32::GetFocus() != h) (void)win32::SetFocus(h);
            u32 at = 0, anchor = 0;
            {
                Hold hold;
                EditView v;
                if (!edit_view(h, &v)) return 0;
                at = place_at(v, low_of(lp), high_of(lp));
                anchor = is_down(my_queue(), VK_SHIFT) ? v.e->anchor : at;
                v.e->selecting = true;
                v.e->want_x = -1;
                v.e->undo_typing = false;
            }
            set_place(h, anchor, at);
            (void)win32::SetCapture(h);
            return 0;
        }
        case WM_MOUSEMOVE: {
            u32 at = 0, anchor = 0;
            {
                Hold hold;
                EditView v;
                if (!edit_view(h, &v) || !v.e->selecting) return 0;
                at = place_at(v, low_of(lp), high_of(lp));
                anchor = v.e->anchor;
                if (at == v.e->caret) return 0;
            }
            set_place(h, anchor, at);
            return 0;
        }
        case WM_LBUTTONUP: case WM_CAPTURECHANGED: {
            bool was = false;
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) {
                    was = e->selecting;
                    e->selecting = false;
                }
            }
            if (was && message == WM_LBUTTONUP) (void)win32::ReleaseCapture();
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            u32 from = 0, to = 0;
            {
                Hold hold;
                const EditData* e = data_of<EditData>(h);
                if (!e) return 0;
                from = to = e->caret;
                if (!e->hidden) {
                    while (from && wordy(e->text[from - 1])) --from;
                    while (to < e->text.count && wordy(e->text[to])) ++to;
                    while (to < e->text.count && e->text[to] == ' ') ++to;
                } else {
                    from = 0;
                    to = e->text.count;
                }
            }
            set_place(h, from, to);
            return 0;
        }
        case WM_CONTEXTMENU: {
            Point at = { low_of(lp), high_of(lp) };
            bool any = false, still = style_bits(h) & ES_READONLY, undo = false;
            {
                Hold hold;
                EditView v;
                if (!edit_view(h, &v)) return 0;
                any = v.e->low() != v.e->high();
                undo = v.e->undo_any;
                if (lp == -1) {
                    const Point o = client_on_screen(*v.w), p = spot_of(v, v.e->caret);
                    at = { o.x + p.x, o.y + p.y + v.e->line_high };
                }
            }
            if (win32::GetFocus() != h) (void)win32::SetFocus(h);
            const uptr m = win32::CreatePopupMenu();
            (void)win32::AppendMenuW(m, undo && !still ? 0 : MF_GRAYED, 1, lit(u"&Undo\tCtrl+Z"));
            (void)win32::AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            (void)win32::AppendMenuW(m, any && !still ? 0 : MF_GRAYED, 2, lit(u"Cu&t\tCtrl+X"));
            (void)win32::AppendMenuW(m, any ? 0 : MF_GRAYED, 3, lit(u"&Copy\tCtrl+C"));
            (void)win32::AppendMenuW(m, still ? MF_GRAYED : 0, 4, lit(u"&Paste\tCtrl+V"));
            (void)win32::AppendMenuW(m, any && !still ? 0 : MF_GRAYED, 5, lit(u"&Delete\tDel"));
            (void)win32::AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
            (void)win32::AppendMenuW(m, 0, 6, lit(u"Select &all\tCtrl+A"));
            const uptr got = track_popup(m, 0x180, at, h, nullptr);
            (void)win32::DestroyMenu(m);
            constexpr u32 DOES[7] = { 0, WM_UNDO, WM_CUT, WM_COPY, WM_PASTE, WM_CLEAR, 0xB1 };
            if (got && got < 7) (void)deliver(h, DOES[got], 0, got == 6 ? -1 : 0);
            return 0;
        }
        case WM_MOUSEWHEEL:
            if (!(style_bits(h) & ES_MULTILINE)) return def_proc(h, message, wp, lp);
            scroll_edit(h, -high_of(static_cast<iptr>(static_cast<i32>(static_cast<u32>(wp)))) * 3 / 120, 0);
            return 0;
        case WM_VSCROLL: case 0xB5: {
            const u32 code = static_cast<u32>(wp & 0xFFFF);
            i32 page = 1, first = 0;
            {
                Hold hold;
                EditView v;
                if (!edit_view(h, &v)) return 0;
                page = most(static_cast<i32>(rows_seen(v)) - 1, 1);
                first = v.e->first;
            }
            const i32 to = win32::GetScrollPos(h, static_cast<i32>(SB_VERT));
            (void)to;
            ScrollInfo s{ sizeof(s), 16, 0, 0, 0, 0, 0 };
            (void)get_bar(h, SB_VERT, &s);
            const i32 by = code == SB_LINEUP ? -1 : code == SB_LINEDOWN ? 1 : code == SB_PAGEUP ? -page : code == SB_PAGEDOWN ? page : code == SB_THUMBTRACK || code == SB_THUMBPOSITION ? s.track - first : code == SB_TOP ? -0xFFFFFF : code == SB_BOTTOM ? 0xFFFFFF : 0;
            scroll_edit(h, by, 0);
            return 0;
        }
        case WM_HSCROLL: {
            const u32 code = static_cast<u32>(wp & 0xFFFF);
            const i32 page = most(client_of(h).w() - px(20), px(10));
            i32 left = 0;
            {
                Hold hold;
                if (const EditData* e = data_of<EditData>(h)) left = e->left;
            }
            ScrollInfo s{ sizeof(s), 16, 0, 0, 0, 0, 0 };
            (void)get_bar(h, SB_HORZ, &s);
            scroll_edit(h, 0, code == SB_LINEUP ? -px(10) : code == SB_LINEDOWN ? px(10) : code == SB_PAGEUP ? -page : code == SB_PAGEDOWN ? page : code == SB_THUMBTRACK || code == SB_THUMBPOSITION ? s.track - left : 0);
            return 0;
        }
        case WM_CUT:
            copy_chosen(h);
            [[fallthrough]];
        case WM_CLEAR: {
            u32 from = 0, to = 0;
            {
                Hold hold;
                const EditData* e = data_of<EditData>(h);
                if (!e || (message == WM_CUT && e->hidden)) return 0;
                from = e->low();
                to = e->high();
            }
            if (from != to) {
                (void)replace_part(h, from, to, nullptr, 0, true, false);
                after_change(h);
            }
            return 0;
        }
        case WM_COPY: copy_chosen(h); return 1;
        case WM_PASTE: paste_text(h); return 1;
        case WM_UNDO: case 0xC7: undo_edit(h); return 1;
        case 0xB0: {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            if (!e) return 0;
            if (wp) *reinterpret_cast<u32*>(wp) = e->low();
            if (lp) *reinterpret_cast<u32*>(lp) = e->high();
            return pair_of(static_cast<i32>(e->low()), static_cast<i32>(e->high()));
        }
        case 0xB1: {
            const i32 from = static_cast<i32>(wp), to = static_cast<i32>(lp);
            u32 now = 0;
            {
                Hold hold;
                if (const EditData* e = data_of<EditData>(h)) now = e->caret;
            }
            if (from < 0) set_place(h, now, now, false);
            else set_place(h, static_cast<u32>(from), to < 0 ? ~0u : static_cast<u32>(to), false);
            Hold hold;
            if (EditData* e = data_of<EditData>(h)) e->want_x = -1;
            return 1;
        }
        case 0xB2: { Hold hold; EditView v; if (edit_view(h, &v) && lp) *reinterpret_cast<Rect*>(lp) = v.box; return 0; }
        case 0xB3: case 0xB4: {
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) {
                    e->boxed = lp != 0 && e->many;
                    if (lp) e->box = *reinterpret_cast<const Rect*>(lp);
                }
            }
            relay_edit(h);
            return 0;
        }
        case 0xB6: scroll_edit(h, static_cast<i32>(lp), static_cast<i32>(wp) * px(7)); return 1;
        case 0xB7:
            if (show_place(h)) repaint(h);
            put_caret(h);
            return 1;
        case 0xB8: { Hold hold; const EditData* e = data_of<EditData>(h); return e && e->modified; }
        case 0xB9: { Hold hold; if (EditData* e = data_of<EditData>(h)) e->modified = wp != 0; return 0; }
        case 0xBA: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? static_cast<iptr>(e->lines.count) : 1; }
        case 0xBB: {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            if (!e) return -1;
            const u32 line = static_cast<i32>(wp) == -1 ? line_of(*e, e->caret) : static_cast<u32>(wp);
            return line < e->lines.count ? static_cast<iptr>(e->lines[line]) : -1;
        }
        case 0xC1: {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            if (!e) return 0;
            const u32 at = static_cast<i32>(wp) == -1 ? e->caret : static_cast<u32>(wp);
            if (at > e->text.count) return 0;
            const u32 line = line_of(*e, at);
            return static_cast<iptr>(line_end(*e, line) - e->lines[line]);
        }
        case 0xC2: {
            const u16* text = reinterpret_cast<const u16*>(lp);
            u32 from = 0, to = 0;
            {
                Hold hold;
                const EditData* e = data_of<EditData>(h);
                if (!e) return 0;
                from = e->low();
                to = e->high();
            }
            (void)replace_part(h, from, to, text, length_of(text), wp != 0, false);
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) e->modified = true;
            }
            after_change(h);
            return 1;
        }
        case 0xC4: {
            Hold hold;
            const EditData* e = data_of<EditData>(h);
            u16* out = reinterpret_cast<u16*>(lp);
            if (!e || wp >= e->lines.count) return 0;
            const u32 line = static_cast<u32>(wp), n = line_end(*e, line) - e->lines[line], room = out[0], put = n < room ? n : room;
            for (u32 i = 0; i < put; ++i) out[i] = e->text[e->lines[line] + i];
            if (put < room) out[put] = 0;
            return static_cast<iptr>(put);
        }
        case 0xC5: { Hold hold; if (EditData* e = data_of<EditData>(h)) e->limit = wp ? static_cast<u32>(wp < 0x7FFFFFFE ? wp : 0x7FFFFFFE) : e->many ? 0x7FFFFFFE : 0x7FFFFFFE; return 0; }
        case 0xD5: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? static_cast<iptr>(e->limit) : 0; }
        case 0xC6: { Hold hold; const EditData* e = data_of<EditData>(h); return e && e->undo_any; }
        case 0xC9: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? static_cast<iptr>(line_of(*e, static_cast<i32>(wp) == -1 ? e->caret : static_cast<u32>(wp))) : 0; }
        case 0xCB: {
            {
                Hold hold;
                EditView v;
                if (!edit_view(h, &v)) return 0;
                const i32 unit = most(advance_of(v.s, glyph_of(v.s.face, 'x')), 1);
                v.e->tab = wp && lp ? most(*reinterpret_cast<const i32*>(lp) * unit / 4, 1) : 0;
            }
            relay_edit(h);
            return 1;
        }
        case 0xCC:
            {
                Hold hold;
                if (EditData* e = data_of<EditData>(h)) e->hidden = static_cast<u16>(wp);
            }
            relay_edit(h);
            return 0;
        case 0xD2: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? e->hidden : 0; }
        case 0xCD: { Hold hold; if (EditData* e = data_of<EditData>(h)) e->undo_any = false; return 0; }
        case 0xCE: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? e->many ? e->first : 0 : 0; }
        case 0xCF: {
            {
                Hold hold;
                if (Window* w = window_of(h)) w->style = wp ? w->style | ES_READONLY : w->style & ~ES_READONLY;
            }
            repaint(h);
            return 1;
        }
        case 0xD3: {
            {
                Hold hold;
                EditData* e = data_of<EditData>(h);
                if (!e) return 0;
                const i32 left = low_of(lp), right = high_of(lp);
                if (wp & 1) e->margin_left = left == -1 ? px(2) : left;
                if (wp & 2) e->margin_right = right == -1 ? px(2) : right;
            }
            relay_edit(h);
            return 0;
        }
        case 0xD4: { Hold hold; const EditData* e = data_of<EditData>(h); return e ? pair_of(e->margin_left, e->margin_right) : 0; }
        case 0xD6: {
            Hold hold;
            EditView v;
            if (!edit_view(h, &v) || wp > v.e->text.count || (wp == v.e->text.count && wp)) return -1;
            const Point p = spot_of(v, static_cast<u32>(wp));
            return pair_of(p.x, p.y);
        }
        case 0xD7: {
            Hold hold;
            EditView v;
            if (!edit_view(h, &v)) return -1;
            const u32 at = place_at(v, low_of(lp), high_of(lp));
            return pair_of(static_cast<i32>(at), static_cast<i32>(line_of(*v.e, at)));
        }
        case 0xBD: return 0;
        case 0x1501: {
            {
                Hold hold;
                EditData* e = data_of<EditData>(h);
                if (!e) return 0;
                give(e->cue);
                e->cue = copy_text(reinterpret_cast<const u16*>(lp));
            }
            repaint(h);
            return 1;
        }
        default: return def_proc(h, message, wp, lp);
    }
}

}
