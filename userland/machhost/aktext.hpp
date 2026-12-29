#pragma once
#include "akwindow.hpp"

namespace mach::oc {

struct TextView;
struct TextHelper : Object {
    TextView* view;
    Size size;
    f64 pad;
    bool follows_width, follows_height, own;
};
struct Storage : Styled {
    TextView* view;
    id delegate;
};
struct TextView : View {
    Storage* store;
    Layout lines;
    bool laid;
    f64 laid_wide;
    u64 at, count, anchor;
    bool after;
    Dict* typing;
    Font* font;
    Color *ink, *back, *caret;
    bool draws_back, field, fixed, still, rich, undoes, secret, plain_change;
    bool grows_high, grows_wide;
    id delegate;
    Size inset, least, most_;
    TextHelper *room, *manager;
    i64 align;
    f64 wish;
    bool wishes, caret_on;
    Timer* blink;
    Array* step;
    bool step_adds;
    i64 pressed;
    Range pressed_word;
    f64 view_x;
    i64 ends_with;
};

MACH_KIND(NSText, NSView, TextView)
MACH_KIND(NSTextView, NSText, TextView)
MACH_KIND(NSTextStorage, NSMutableAttributedString, Storage)
MACH_KIND(NSTextContainer, NSObject, TextHelper)
MACH_KIND(NSLayoutManager, NSObject, TextHelper)

struct Pair {
    const char *name, *action;
};
/// The shared text of the desk goes through the window in front.
inline constinit Str* g_kept = nullptr;
inline constinit u32 g_kept_seen = 0;
inline constinit i64 g_kept_changes = 0;
inline Window* clip_window() {
    App* a = app();
    if (a->key && a->key->pane.talk > 0) return a->key;
    for (u64 i = 0; a->windows && i < a->windows->count; ++i)
        if (Window* w = static_cast<Window*>(a->windows->at[i]); w->pane.talk > 0) return w;
    return nullptr;
}
inline void clip_put(Str* s) {
    assign(g_kept, s);
    ++g_kept_changes;
    const Window* w = clip_window();
    if (!w || !s) return;
    Data* d = later(encoded(s, UTF8, 0, s->count, true));
    (void)desk::put_text(const_cast<Window*>(w)->pane, reinterpret_cast<const char*>(d->at), d->count);
    g_kept_seen = 0;
}
inline Str* clip_get() {
    Window* w = clip_window();
    if (!w) return g_kept;
    desk::Pane& p = w->pane;
    p.answered = false;
    desk::say(p, desk::Word('G'));
    const f64 until = uptime() + 2;
    while (!p.answered && p.talk > 0 && uptime() < until) {
        if (!desk::wait_on(p.talk, 1, 100)) continue;
        hear_window(&p);
    }
    if (!p.answered) return g_kept;
    u64 bytes = 0;
    const u8* at = p.kept_object > 0 ? desk::open_sheet(p.kept_object, &bytes) : nullptr;
    if (at) {
        const u64 n = least<u64>(p.kept_bytes, bytes);
        if (p.kept_turn != g_kept_seen) {
            Str* s = later(read_utf8(at, n, false));
            if (!g_kept || !same(s, g_kept)) {
                assign(g_kept, s);
                ++g_kept_changes;
            }
            g_kept_seen = p.kept_turn;
        }
        desk::unmap(at, bytes);
    } else if (!p.kept_bytes) let_go(g_kept);
    if (p.kept_object > 0) desk::close(p.kept_object);
    p.kept_object = 0;
    return g_kept;
}

inline const Str* shown_text(TextView* v) {
    if (!v->secret) return v->store->text;
    Str* s = later(new_text(NSString, v->store->text->count));
    for (u64 i = 0; i < v->store->text->count; ++i) units_of(s)[i] = 0x2022;
    s->count = v->store->text->count;
    return s;
}
inline Dict* usual_look(TextView* v) {
    Dict* d = later(new_dict());
    put(d, "NSFont", v->font ? v->font : system_font(v->field ? 13 : 12));
    put(d, "NSColor", v->ink ? static_cast<id>(v->ink) : paint(look::INK));
    if (v->align != 4) {
        Paragraph* p = later(make<Paragraph>(NSMutableParagraphStyle));
        p->align = v->align;
        put(d, "NSParagraphStyle", p);
    }
    return d;
}
inline f64 room_of(const TextView* v) {
    if (v->field) return 1e9;
    const TextHelper* r = v->room;
    const f64 w = r->follows_width ? v->bounds.w - 2 * v->inset.w : r->size.w;
    return most(w - 2 * r->pad, 1.0);
}
inline Layout& lines_of(TextView* v) {
    const f64 wide = room_of(v);
    if (v->laid && v->laid_wide == wide) return v->lines;
    v->laid = true;
    v->laid_wide = wide;
    v->lines.set(shown_text(v), v->store->runs, wide, usual_look(v), v->field ? 2 : -1);
    return v->lines;
}
inline Point text_corner(const TextView* v) {
    if (v->field) {
        f64 x = 2;
        const f64 left = v->bounds.w - 4 - v->lines.w;
        if (left > 0 && v->align == 1) x += left;
        if (left > 0 && v->align == 2) x += floor(left / 2);
        return { x - v->view_x, floor((v->bounds.h - v->lines.h) / 2) };
    }
    return { v->inset.w + v->room->pad, v->inset.h };
}
inline Rect caret_box(TextView* v, u64 at) {
    const Layout& l = lines_of(v);
    const Point c = text_corner(v);
    u64 n = l.line_of(at);
    const TextLine& t = l.lines[n];
    return { c.x + l.left_of(t, at), c.y + t.y, 1, t.up + t.down };
}
inline void fit_height(TextView* v) {
    if (v->field || !(v->grows_high || v->grows_wide)) return;
    const Layout& l = lines_of(v);
    Size s{ v->frame.w, v->frame.h };
    if (v->grows_high) s.h = most(v->least.h, least(ceil(l.h + 2 * v->inset.h), v->most_.h > 0 ? v->most_.h : 1e9));
    if (v->grows_wide) s.w = most(v->least.w, least(ceil(l.w + 2 * v->inset.w + 2 * v->room->pad), v->most_.w > 0 ? v->most_.w : 1e9));
    if (v->above && answers(v->above, SEL_("scrollToPoint:"))) {
        s.h = most(s.h, v->above->bounds.h);
        if (v->grows_wide) s.w = most(s.w, v->above->bounds.w);
    }
    if (s.w != v->frame.w || s.h != v->frame.h) send<void>(v, SEL_("setFrameSize:"), s);
}
inline void text_changed(TextView* v) {
    v->laid = false;
    const u64 n = v->store->text->count;
    v->at = least(v->at, n);
    v->count = least(v->count, n - v->at);
    fit_height(v);
    spoil(v);
}
inline void show_spot(TextView* v) {
    const u64 at = v->after || !v->count ? v->at + v->count : v->at;
    Rect r = caret_box(v, at);
    if (v->field) {
        const f64 room = v->bounds.w - 4;
        const f64 x = r.x + v->view_x - 2;
        if (x - v->view_x > room - 1) v->view_x = x - room + 1;
        if (x < v->view_x) v->view_x = most(x - room / 4, 0.0);
        if (v->lines.w <= room) v->view_x = 0;
        return spoil(v);
    }
    (void)send<bool>(v, SEL_("scrollRectToVisible:"), Rect{ r.x - 2, r.y - 1, r.w + 4, r.h + 2 });
}
inline void select(TextView* v, Range r, bool keeps_anchor = false) {
    const u64 n = v->store->text->count;
    r.at = least(r.at, n);
    r.count = least(r.count, n - r.at);
    if (!keeps_anchor) {
        v->anchor = r.at;
        v->after = true;
    }
    if (r.at == v->at && r.count == v->count) return;
    if (answers(v->delegate, SEL_("textView:willChangeSelectionFromCharacterRange:toCharacterRange:"))) r = send<Range>(v->delegate, SEL_("textView:willChangeSelectionFromCharacterRange:toCharacterRange:"), v, Range{ v->at, v->count }, r);
    v->at = r.at;
    v->count = r.count;
    v->caret_on = true;
    let_go(v->typing);
    let_go(v->step);
    spoil(v);
    Note* n2 = later(new_note(text("NSTextViewDidChangeSelectionNotification"), v, nullptr));
    if (answers(v->delegate, SEL_("textViewDidChangeSelection:"))) send<void>(v->delegate, SEL_("textViewDidChangeSelection:"), n2);
    post_note(center(), n2);
}
inline Dict* typing_look(TextView* v) {
    if (v->typing) return v->typing;
    const u64 n = v->store->text->count;
    if (!n) return usual_look(v);
    const Run* r = run_at(v->store, v->at ? v->at - 1 : 0, nullptr);
    return r && r->facts && r->facts->count ? r->facts : usual_look(v);
}
/// Notes how to take a change back. Letters typed one after the other are one step.
inline void remember_change(TextView* v, Range at, u64 fresh) {
    if (!v->undoes) return;
    const id undo = send(v, SEL_("undoManager"));
    if (!undo) return;
    const bool busy = send<bool>(undo, SEL_("isUndoing")) || send<bool>(undo, SEL_("isRedoing"));
    if (!busy && v->step && !at.count && fresh == 1) {
        const u64 from = static_cast<u64>(whole_of(static_cast<Number*>(v->step->at[0]))), had = static_cast<u64>(whole_of(static_cast<Number*>(v->step->at[1])));
        if (from + had == at.at) {
            take_out(v->step, 1);
            put(v->step, 1, number(static_cast<i64>(had + fresh)));
            return;
        }
    }
    Array* step = later(new_list());
    put(step, number(static_cast<i64>(at.at)));
    put(step, number(static_cast<i64>(fresh)));
    put(step, later(part_of(v->store, at)));
    send<void>(undo, SEL_("registerUndoWithTarget:selector:object:"), v, SEL_("putBack:"), step);
    if (!busy) send<void>(undo, SEL_("setActionName:"), text(at.count && !fresh ? "Delete" : "Typing"));
    if (busy) let_go(v->step);
    else assign(v->step, !at.count ? step : nullptr);
}
inline bool may_change(TextView* v, Range at, id with) {
    if (answers(v->delegate, SEL_("textView:shouldChangeTextInRange:replacementString:")) && !send<bool>(v->delegate, SEL_("textView:shouldChangeTextInRange:replacementString:"), v, at, with)) return false;
    return true;
}
inline void tell_change(TextView* v) {
    Note* n = later(new_note(text("NSTextDidChangeNotification"), v, nullptr));
    if (answers(v->delegate, SEL_("textDidChange:"))) send<void>(v->delegate, SEL_("textDidChange:"), n);
    post_note(center(), n);
}
/// A change somebody at the keyboard made.
inline bool change_text(TextView* v, Range at, const Str* with, const Styled* styled = nullptr) {
    if (v->fixed) return false;
    const u64 n = v->store->text->count;
    at.at = least(at.at, n);
    at.count = least(at.count, n - at.at);
    if (!at.count && !with->count) return false;
    if (!send<bool>(v, SEL_("shouldChangeTextInRange:replacementString:"), at, with)) return false;
    remember_change(v, at, with->count);
    Array* step = keep(v->step);
    Dict* look = styled ? nullptr : keep(typing_look(v));
    Styled* fresh = styled ? nullptr : later(new_styled(with, look));
    v->plain_change = true;
    replace(v->store, at, with, styled ? styled : fresh);
    v->plain_change = false;
    release(look);
    select(v, { at.at + with->count, 0 });
    assign(v->step, step);
    release(step);
    text_changed(v);
    show_spot(v);
    send<void>(v, SEL_("didChangeText"));
    return true;
}

inline bool is_part_of_word(u32 u) { return u > 0x2E80 || (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || (u >= 0xC0 && u < 0x2000); }
inline u64 word_left(const Str* s, u64 i) {
    while (i && !is_part_of_word(unit(s, i - 1))) --i;
    while (i && is_part_of_word(unit(s, i - 1))) --i;
    return i;
}
inline u64 word_right(const Str* s, u64 i) {
    while (i < s->count && !is_part_of_word(unit(s, i))) ++i;
    while (i < s->count && is_part_of_word(unit(s, i))) ++i;
    return i;
}
inline u64 step_left(const Str* s, u64 i) { return i < 2 ? 0 : i - (unit(s, i - 1) >= 0xDC00 && unit(s, i - 1) < 0xE000 ? 2 : unit(s, i - 1) == '\n' && unit(s, i - 2) == '\r' ? 2 : 1); }
inline u64 step_right(const Str* s, u64 i) { return least(s->count, i + (i + 1 < s->count && ((unit(s, i) >= 0xD800 && unit(s, i) < 0xDC00) || (unit(s, i) == '\r' && unit(s, i + 1) == '\n')) ? 2 : 1)); }
inline Range word_at(const Str* s, u64 i) {
    if (i >= s->count) return { s->count, 0 };
    u64 a = i, b = i;
    const bool in = is_part_of_word(unit(s, i));
    if (!in) return { i, 1 };
    while (a && is_part_of_word(unit(s, a - 1))) --a;
    while (b < s->count && is_part_of_word(unit(s, b))) ++b;
    return { a, b - a };
}

inline void go_to(TextView* v, u64 to, bool more) {
    if (!more) {
        select(v, { to, 0 });
    } else {
        const u64 fixed_end = v->after ? v->at : v->at + v->count;
        v->after = to >= fixed_end;
        select(v, v->after ? Range{ fixed_end, to - fixed_end } : Range{ to, fixed_end - to }, true);
    }
    show_spot(v);
}
inline u64 moving_end(const TextView* v) { return v->after ? v->at + v->count : v->at; }
inline u64 row_away(TextView* v, i64 rows) {
    const Layout& l = lines_of(v);
    const u64 from = moving_end(v);
    const i64 n = static_cast<i64>(l.line_of(from)) + rows;
    if (n < 0) return 0;
    if (n >= static_cast<i64>(l.lines.count)) return v->store->text->count;
    if (!v->wishes) {
        v->wish = l.left_of(l.lines[l.line_of(from)], from);
        v->wishes = true;
    }
    const TextLine& t = l.lines[static_cast<u64>(n)];
    return l.index_at({ v->wish, t.y + 1 });
}
inline Range line_at(TextView* v, u64 at) {
    const Layout& l = lines_of(v);
    const TextLine& t = l.lines[l.line_of(at)];
    return { t.at, t.shown };
}
inline u64 text_index(TextView* v, Point p) {
    const Layout& l = lines_of(v);
    const Point c = text_corner(v);
    return l.index_at({ p.x - c.x, p.y - c.y });
}
inline i64 rows_in_view(TextView* v) {
    const Rect r = send<Rect>(v, SEL_("visibleRect"));
    const Heights h = heights_of(v->font ? v->font : system_font(12));
    return most<i64>(static_cast<i64>(r.h / (h.up + h.down)) - 1, 1);
}
inline void blink(TextView* v, bool on) {
    if (v->blink) {
        kill_timer(v->blink);
        let_go(v->blink);
    }
    v->caret_on = on;
    if (!on) return;
    Timer* t = later(new_timer(0.55, true));
    v->blink = keep(t);
    t->target = keep(v);
    t->name = SEL_("blinkCaret:");
    add_timer(g_main_loop, t);
}
inline void quiet_text(id o) {
    if (is_a(o, NSTextView)) blink(static_cast<TextView*>(o), false);
}
inline bool is_editor(id o) { return is_a(o, NSTextView) && static_cast<TextView*>(o)->field; }

inline void style_all(TextView* v, const char* key, id value) {
    const Range all{ 0, v->store->text->count };
    if (!all.count) return;
    mark(v->store, all, [&](Dict* had) {
        Dict* d = had ? copied(had) : usual_look(v);
        if (value) put(d, key, value);
        return d;
    });
}

MACH_FILL(NSText) {}
MACH_FILL(NSTextView) {
    c.gone([](TextView* v) {
        if (v->blink) kill_timer(v->blink);
        release(v->blink);
        if (v->store) v->store->view = nullptr;
        release(v->store);
        v->lines.drop();
        release(v->typing);
        release(v->font);
        release(v->ink);
        release(v->back);
        release(v->caret);
        if (v->room) v->room->view = nullptr;
        if (v->manager) v->manager->view = nullptr;
        release(v->room);
        release(v->manager);
        release(v->step);
    });
    c.at("fieldEditor", [](Class, SEL) -> id {
        TextView* v = static_cast<TextView*>(autorelease(send(send(NSTextView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{})));
        v->field = true;
        return v;
    });
    c.on("initWithFrame:", [](TextView* self, SEL, Rect r) -> id {
        self = static_cast<TextView*>(send_above(NSTextView, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->store = static_cast<Storage*>(send(send(NSTextStorage, SEL_("alloc")), SEL_("init")));
        self->store->view = self;
        self->room = make<TextHelper>(NSTextContainer);
        self->manager = make<TextHelper>(NSLayoutManager);
        self->room->view = self->manager->view = self;
        self->room->follows_width = true;
        self->room->pad = 5;
        self->room->size = { r.w, 1e7 };
        self->draws_back = self->rich = self->grows_high = true;
        self->least = { 0, r.h };
        self->align = 4;
        self->after = true;
        return self;
    });
    c.on("initWithFrame:textContainer:", [](id self, SEL, Rect r, id) -> id { return send(self, SEL_("initWithFrame:"), r); });
    c.on("isFlipped", [](TextView*, SEL) { return true; });
    c.on("isOpaque", [](TextView* self, SEL) { return self->draws_back; });
    c.on("acceptsFirstResponder", [](TextView* self, SEL) { return !self->still; });
    c.on("becomeFirstResponder", [](TextView* self, SEL) {
        self->after = true;
        blink(self, true);
        spoil(self);
        return true;
    });
    c.on("resignFirstResponder", [](TextView* self, SEL) {
        if (answers(self->delegate, SEL_("textShouldEndEditing:")) && !send<bool>(self->delegate, SEL_("textShouldEndEditing:"), self)) return false;
        blink(self, false);
        let_go(self->step);
        spoil(self);
        Dict* facts = later(new_dict());
        put(facts, "NSTextMovement", number(self->ends_with));
        self->ends_with = 0;
        Note* n = later(new_note(text("NSTextDidEndEditingNotification"), self, facts));
        if (answers(self->delegate, SEL_("textDidEndEditing:"))) send<void>(self->delegate, SEL_("textDidEndEditing:"), n);
        post_note(center(), n);
        return true;
    });
    c.on("blinkCaret:", [](TextView* self, SEL, id) {
        self->caret_on = !self->caret_on;
        if (!self->count) spoil(self, caret_box(self, self->at));
    });
    c.on("setFrameSize:", [](TextView* self, SEL name, Size s) {
        const f64 was = self->frame.w;
        send_above<void>(NSTextView, self, name, s);
        if (self->store && was != s.w && !self->field) fit_height(self);
    });
    c.on("resizeWithOldSuperviewSize:", [](TextView* self, SEL name, Size was) {
        send_above<void>(NSTextView, self, name, was);
        fit_height(self);
    });
    c.on("drawRect:", [](TextView* self, SEL, Rect need) {
        Context* g = now_drawing();
        if (!g) return;
        if (self->draws_back) fill_box(g, need, self->back ? self->back->c : draw::colour(look::PAPER));
        const Layout& l = lines_of(self);
        const Point at = text_corner(self);
        const bool here = self->window && self->window->first == self;
        const bool front = here && self->window->key;
        const Saved kept(g);
        if (self->field) clip_box(g, { 1, 0, self->bounds.w - 2, self->bounds.h });
        if (self->count && (here || !self->field)) {
            const Colour c = draw::colour(front ? 0xBCD2FA : look::SOFT);
            for (u64 i = l.line_of(self->at); i < l.lines.count; ++i) {
                const TextLine& t = l.lines[i];
                if (t.at >= self->at + self->count) break;
                const u64 a = most(self->at, t.at), b = least(self->at + self->count, t.at + t.count);
                const f64 x = l.left_of(t, a), e = b > t.at + t.shown ? most(self->bounds.w - at.x, l.left_of(t, b) + 4) : l.left_of(t, b);
                if (at.y + t.y > need.y + need.h || at.y + t.y + t.up + t.down < need.y) continue;
                fill_box(g, { at.x + x, at.y + t.y, self->field ? least(e - x, l.w - x + 1) : e - x, t.up + t.down }, c);
            }
        }
        l.draw(g, shown_text(self), at, need.y - at.y, need.y + need.h - at.y);
        if (front && self->caret_on && !self->count && !self->fixed) fill_box(g, caret_box(self, self->at), self->caret ? self->caret->c : draw::colour(look::INK));
    });
    c.on("resetCursorRects", [](View* self, SEL) { send<void>(self, SEL_("addCursorRect:cursor:"), self->bounds, send(NSCursor, SEL_("IBeamCursor"))); });

    c.on("keyDown:", [](TextView* self, SEL, Event* e) {
        self->caret_on = true;
        const id one = e;
        send<void>(self, SEL_("interpretKeyEvents:"), later(new_array(&one, 1)));
    });
    c.on("doCommandBySelector:", [](TextView* self, SEL, SEL name) {
        if (answers(self->delegate, SEL_("textView:doCommandBySelector:")) && send<bool>(self->delegate, SEL_("textView:doCommandBySelector:"), self, name)) return;
        if (strncmp(name, "moveUp", 6) != 0 && strncmp(name, "moveDown", 8) != 0) self->wishes = false;
        if (answers(self, name)) send<void>(self, name, static_cast<id>(nullptr));
        else if (self->next) send<void>(self->next, SEL_("doCommandBySelector:"), name);
    });
    c.on("performKeyEquivalent:", [](TextView* self, SEL, Event* e) {
        if (!self->window || self->window->first != self) return false;
        const u32 u = length_of(e->plain) ? lower(unit(e->plain, 0)) : 0;
        const u64 held = e->flags & MODIFIERS;
        if (held == COMMAND) {
            const char* does = u == 'c' ? "copy:" : u == 'x' ? "cut:" : u == 'v' ? "paste:" : u == 'a' ? "selectAll:" : nullptr;
            if (u >= 0xF700 || u == 127) {
                send<void>(self, SEL_("keyDown:"), e);
                return true;
            }
            if (!does || (app()->main_menu && menu_key(app()->main_menu, e))) return does != nullptr;
            send<void>(self, name_of(does), static_cast<id>(nullptr));
            return true;
        }
        if (u >= 0xF700 && u <= 0xF703) {
            send<void>(self, SEL_("keyDown:"), e);
            return true;
        }
        if (u == 0xF728 || u == 0xF729 || (u >= 0xF72B && u <= 0xF72D)) {
            send<void>(self, SEL_("keyDown:"), e);
            return true;
        }
        return false;
    });
    static constexpr auto told = [](id t) -> Str* { return is_a(t, NSAttributedString) ? static_cast<Styled*>(t)->text : static_cast<Str*>(t); };
    c.on("insertText:", [](TextView* self, SEL, id t) { send<void>(self, SEL_("insertText:replacementRange:"), t, Range{ NOT_FOUND, 0 }); });
    c.on("insertText:replacementRange:", [](TextView* self, SEL, id t, Range at) {
        self->wishes = false;
        if (at.at == NOT_FOUND) at = { self->at, self->count };
        (void)change_text(self, at, told(t), is_a(t, NSAttributedString) ? static_cast<Styled*>(t) : nullptr);
    });
    c.on("shouldChangeTextInRange:replacementString:", [](TextView* self, SEL, Range at, id with) { return may_change(self, at, with); });
    c.on("didChangeText", [](TextView* self, SEL) { tell_change(self); });
    c.on("putBack:", [](TextView* self, SEL, Array* step) {
        const Range at{ static_cast<u64>(whole_of(static_cast<Number*>(step->at[0]))), static_cast<u64>(whole_of(static_cast<Number*>(step->at[1]))) };
        const Styled* was = static_cast<Styled*>(step->at[2]);
        (void)change_text(self, at, was->text, was);
        let_go(self->step);
    });

    struct Go {
        const char* name;
        u64 (*to)(TextView*);
    };
    static constexpr Go GOES[] = {
        { "moveLeft", [](TextView* v) { return step_left(v->store->text, moving_end(v)); } },
        { "moveRight", [](TextView* v) { return step_right(v->store->text, moving_end(v)); } },
        { "moveUp", [](TextView* v) { return row_away(v, -1); } },
        { "moveDown", [](TextView* v) { return row_away(v, 1); } },
        { "pageUp", [](TextView* v) { return row_away(v, -rows_in_view(v)); } },
        { "pageDown", [](TextView* v) { return row_away(v, rows_in_view(v)); } },
        { "moveWordLeft", [](TextView* v) { return word_left(v->store->text, moving_end(v)); } },
        { "moveWordRight", [](TextView* v) { return word_right(v->store->text, moving_end(v)); } },
        { "moveToBeginningOfLine", [](TextView* v) { return line_at(v, moving_end(v)).at; } },
        { "moveToEndOfLine", [](TextView* v) {
             const Range r = line_at(v, moving_end(v));
             return r.at + r.count;
         } },
        { "moveToBeginningOfParagraph", [](TextView* v) { return line_range(v->store->text, { moving_end(v), 0 }).at; } },
        { "moveToEndOfParagraph", [](TextView* v) {
             const u64 i = moving_end(v);
             const Range r = line_range(v->store->text, { i, 0 });
             const u64 e = r.at + r.count;
             return e > i && unit(v->store->text, e - 1) == '\n' ? e - 1 : e;
         } },
        { "moveToBeginningOfDocument", [](TextView*) { return u64{ 0 }; } },
        { "moveToEndOfDocument", [](TextView* v) { return v->store->text->count; } },
    };
    static constexpr auto going = [](TextView* v, SEL name, id) {
        const char* more = strstr(name, "AndModifySelection:");
        const u64 n = more ? static_cast<u64>(more - name) : strlen(name) - 1;
        for (const Go& g : GOES) {
            if (strncmp(g.name, name, n) != 0 || g.name[n]) continue;
            if (!more && v->count && (strcmp(g.name, "moveLeft") == 0 || strcmp(g.name, "moveRight") == 0)) return go_to(v, g.name[4] == 'L' ? v->at : v->at + v->count, false);
            return go_to(v, g.to(v), more != nullptr);
        }
    };
    static constexpr const char* OTHER_NAMES[][2] = { { "moveBackward", "moveLeft" }, { "moveForward", "moveRight" }, { "moveWordBackward", "moveWordLeft" }, { "moveWordForward", "moveWordRight" },
                                                      { "moveToLeftEndOfLine", "moveToBeginningOfLine" }, { "moveToRightEndOfLine", "moveToEndOfLine" } };
    static constexpr auto also = [](TextView* v, SEL name, id from) {
        const char* more = strstr(name, "AndModifySelection:");
        const u64 n = more ? static_cast<u64>(more - name) : strlen(name) - 1;
        for (const auto& o : OTHER_NAMES) {
            if (strncmp(o[0], name, n) != 0 || o[0][n]) continue;
            char real[64];
            strlcpy(real, o[1], sizeof(real));
            strlcat(real, more ? more : ":", sizeof(real));
            return send<void>(v, name_of(real), from);
        }
    };
    for (const auto& o : OTHER_NAMES) {
        char name[64];
        strlcpy(name, o[0], sizeof(name));
        strlcat(name, ":", sizeof(name));
        c.on(name, also);
        strlcpy(name, o[0], sizeof(name));
        strlcat(name, "AndModifySelection:", sizeof(name));
        c.on(name, also);
    }
    for (const Go& g : GOES) {
        char name[64];
        strlcpy(name, g.name, sizeof(name));
        strlcat(name, ":", sizeof(name));
        c.on(name, going);
        strlcpy(name, g.name, sizeof(name));
        strlcat(name, "AndModifySelection:", sizeof(name));
        c.on(name, going);
    }
    static constexpr auto cut_to = [](TextView* v, u64 (*to)(const Str*, u64)) {
        if (v->count) return static_cast<void>(change_text(v, { v->at, v->count }, text("")));
        const u64 e = to(v->store->text, v->at);
        (void)change_text(v, e < v->at ? Range{ e, v->at - e } : Range{ v->at, e - v->at }, text(""));
    };
    c.on("deleteBackward:", [](TextView* self, SEL, id) { cut_to(self, &step_left); });
    c.on("deleteForward:", [](TextView* self, SEL, id) { cut_to(self, &step_right); });
    c.on("deleteWordBackward:", [](TextView* self, SEL, id) { cut_to(self, &word_left); });
    c.on("deleteWordForward:", [](TextView* self, SEL, id) { cut_to(self, &word_right); });
    static constexpr auto para_start = [](const Str* s, u64 i) { return line_range(s, { i, 0 }).at; };
    static constexpr auto para_end = [](const Str* s, u64 i) {
        const Range r = line_range(s, { i, 0 });
        const u64 e = r.at + r.count;
        return e > i && unit(s, e - 1) == '\n' ? e - 1 : e;
    };
    c.on("deleteToBeginningOfLine:", [](TextView* self, SEL, id) {
        if (self->count) return static_cast<void>(change_text(self, { self->at, self->count }, text("")));
        const u64 a = line_at(self, self->at).at;
        (void)change_text(self, { a, self->at - a }, text(""));
    });
    c.on("deleteToEndOfLine:", [](TextView* self, SEL, id) {
        if (self->count) return static_cast<void>(change_text(self, { self->at, self->count }, text("")));
        const Range r = line_at(self, self->at);
        (void)change_text(self, { self->at, most(r.at + r.count, self->at) - self->at }, text(""));
    });
    c.on("deleteToBeginningOfParagraph:", [](TextView* self, SEL, id) { cut_to(self, para_start); });
    c.on("deleteToEndOfParagraph:", [](TextView* self, SEL, id) { cut_to(self, [](const Str* s, u64 i) { return para_end(s, i) == i ? step_right(s, i) : para_end(s, i); }); });
    static constexpr auto recase = [](TextView* v, const char* how) {
        const Range r = v->count ? Range{ v->at, v->count } : word_at(v->store->text, v->at);
        if (r.count) (void)change_text(v, r, static_cast<Str*>(send(later(cut(v->store->text, r.at, r.count)), name_of(how))));
    };
    c.on("uppercaseWord:", [](TextView* self, SEL, id) { recase(self, "uppercaseString"); });
    c.on("lowercaseWord:", [](TextView* self, SEL, id) { recase(self, "lowercaseString"); });
    c.on("capitalizeWord:", [](TextView* self, SEL, id) { recase(self, "capitalizedString"); });
    c.on("transpose:", [](TextView* self, SEL, id) {
        const Str* s = self->store->text;
        if (self->count || !self->at || s->count < 2) return;
        const u64 b = self->at == s->count ? self->at - 1 : self->at;
        Str* two = later(cut(s, b, 1));
        append(two, later(cut(s, b - 1, 1)));
        (void)change_text(self, { b - 1, 2 }, two);
    });
    c.on("delete:", [](TextView* self, SEL, id) {
        if (self->count) (void)change_text(self, { self->at, self->count }, text(""));
    });
    static constexpr auto leave = [](TextView* v, i64 how, bool back) {
        Window* w = v->window;
        v->ends_with = how;
        if (!w) return;
        if (how == 16) {
            const id d = v->delegate;
            if (make_first(w, nullptr) && !w->first && is_a(d, NSView) && w->shown && static_cast<View*>(d)->window == w) (void)make_first(w, d);
        } else move_focus(w, back);
    };
    c.on("insertNewline:", [](TextView* self, SEL, id) {
        if (self->field) return leave(self, 16, false);
        send<void>(self, SEL_("insertText:"), text("\n"));
    });
    c.on("insertTab:", [](TextView* self, SEL, id) {
        if (self->field) return leave(self, 17, false);
        send<void>(self, SEL_("insertText:"), text("\t"));
    });
    c.on("insertBacktab:", [](TextView* self, SEL, id) { leave(self, 18, true); });
    c.on("cancelOperation:", [](TextView* self, SEL, id) {
        if (!self->field || !self->window) return;
        Window* w = self->window;
        Event* e = new_event(KEY_DOWN, w, {}, 0);
        e->letters = keep(letters_text(27));
        e->plain = keep(e->letters);
        if (send<bool>(w->root, SEL_("performKeyEquivalent:"), e)) return;
        if (w->panel) send<void>(w, SEL_("cancelOperation:"), static_cast<id>(nullptr));
    });
    c.on("selectAll:", [](TextView* self, SEL, id) { select(self, { 0, self->store->text->count }); });
    c.on("selectLine:", [](TextView* self, SEL, id) { select(self, line_at(self, self->at)); });
    c.on("selectParagraph:", [](TextView* self, SEL, id) { select(self, line_range(self->store->text, { self->at, self->count })); });
    for (const char* n : { "insertNewlineIgnoringFieldEditor:", "insertLineBreak:" }) c.on(n, [](TextView* self, SEL, id) { send<void>(self, SEL_("insertText:"), text("\n")); });
    c.on("insertTabIgnoringFieldEditor:", [](TextView* self, SEL, id) { send<void>(self, SEL_("insertText:"), text("\t")); });
    c.on("selectWord:", [](TextView* self, SEL, id) { select(self, word_at(self->store->text, self->at)); });
    c.on("copy:", [](TextView* self, SEL, id) {
        if (self->count && !self->secret) clip_put(later(cut(self->store->text, self->at, self->count)));
    });
    c.on("cut:", [](TextView* self, SEL, id) {
        if (!self->count || self->secret || self->fixed) return;
        send<void>(self, SEL_("copy:"), static_cast<id>(nullptr));
        (void)change_text(self, { self->at, self->count }, text(""));
    });
    for (const char* n : { "paste:", "pasteAsPlainText:" }) c.on(n, [](TextView* self, SEL, id) {
        Str* s = clip_get();
        if (!s) return;
        if (self->field) {
            s = later(cut(s, 0, s->count, NSMutableString));
            for (const char* line : { "\r\n", "\n", "\r" }) replace_all(s, text(line), text(" "), LITERAL, { 0, s->count });
        }
        (void)change_text(self, { self->at, self->count }, s);
    });
    c.on("validateMenuItem:", [](TextView* self, SEL, Item* i) {
        const char* a = i->action;
        if (strcmp(a, "copy:") == 0) return self->count != 0 && !self->secret;
        if (strcmp(a, "cut:") == 0 || strcmp(a, "delete:") == 0) return self->count != 0 && !self->fixed && !self->secret;
        if (strcmp(a, "paste:") == 0 || strcmp(a, "pasteAsPlainText:") == 0) return !self->fixed;
        return true;
    });
    c.on("menuForEvent:", [](TextView* self, SEL, Event*) -> id {
        if (self->menu) return self->menu;
        Menu* m = static_cast<Menu*>(autorelease(send(send(NSMenu, SEL_("alloc")), SEL_("initWithTitle:"), text(""))));
        for (const auto& [name, action] : { Pair{ "Cut", "cut:" }, Pair{ "Copy", "copy:" }, Pair{ "Paste", "paste:" }, Pair{ "Select All", "selectAll:" } }) {
            Item* i = new_item(text(name), name_of(action), text(""));
            i->target = self;
            send<void>(m, SEL_("addItem:"), i);
        }
        return m;
    });

    c.on("mouseDown:", [](TextView* self, SEL, Event* e) {
        if (self->still) return;
        self->wishes = false;
        const u64 at = text_index(self, to_base(self).back().on(e->at));
        const i64 n = e->clicks < 1 ? 1 : (e->clicks - 1) % 3 + 1;
        self->pressed = n;
        if (n == 1) {
            if (e->flags & SHIFT) go_to(self, at, true);
            else select(self, { at, 0 });
            self->pressed_word = { self->after ? self->at : self->at + self->count, 0 };
            return;
        }
        self->pressed_word = n == 2 ? word_at(self->store->text, at) : line_range(self->store->text, { at, 0 });
        select(self, self->pressed_word);
    });
    c.on("mouseDragged:", [](TextView* self, SEL, Event* e) {
        if (!self->pressed) return;
        const u64 at = text_index(self, to_base(self).back().on(e->at));
        Range here{ at, 0 };
        if (self->pressed == 2) here = word_at(self->store->text, at);
        if (self->pressed == 3) here = line_range(self->store->text, { at, 0 });
        const Range& p = self->pressed_word;
        const u64 a = least(p.at, here.at), b = most(p.at + p.count, here.at + here.count);
        self->after = here.at >= p.at;
        select(self, { a, b - a }, true);
        show_spot(self);
    });
    c.on("mouseUp:", [](TextView* self, SEL, Event*) { self->pressed = 0; });

    c.on("string", [](TextView* self, SEL) -> id { return later(cut(self->store->text, 0, self->store->text->count)); });
    c.on("setString:", [](TextView* self, SEL, Str* s) {
        if (!s) raise("NSInvalidArgumentException", "NilOrObject string argument was nil");
        self->plain_change = true;
        Styled* fresh = later(new_styled(s, usual_look(self)));
        replace(self->store, { 0, self->store->text->count }, s, fresh);
        self->plain_change = false;
        self->view_x = 0;
        select(self, { 0, 0 });
        text_changed(self);
    });
    c.on("textStorage", [](TextView* self, SEL) -> id { return self->store; });
    c.on("textContainer", [](TextView* self, SEL) -> id { return self->room; });
    c.on("layoutManager", [](TextView* self, SEL) -> id { return self->manager; });
    c.on("attributedString", [](TextView* self, SEL) -> id { return self->store; });
    c.on("replaceCharactersInRange:withString:", [](TextView* self, SEL, Range r, Str* s) {
        Styled* fresh = later(new_styled(s, typing_look(self)));
        replace(self->store, r, s, fresh);
    });
    c.on("selectedRange", [](TextView* self, SEL) -> Range { return { self->at, self->count }; });
    c.on("selectedRanges", [](TextView* self, SEL) -> id {
        const id one = send(NSValue, SEL_("valueWithRange:"), Range{ self->at, self->count });
        return later(new_array(&one, 1));
    });
    c.on("setSelectedRanges:", [](TextView* self, SEL, Array* a) {
        if (!a || !a->count) raise("NSInvalidArgumentException", "*** -[NSTextView setSelectedRanges:]: no ranges");
        send<void>(self, SEL_("setSelectedRange:"), send<Range>(a->at[0], SEL_("rangeValue")));
    });
    c.on("selectionAffinity", [](TextView*, SEL) -> u64 { return 1; });
    c.on("rangeForUserTextChange", [](TextView* self, SEL) -> Range { return self->fixed ? Range{ NOT_FOUND, 0 } : Range{ self->at, self->count }; });
    c.on("setSelectedRange:", [](TextView* self, SEL, Range r) {
        if (r.at > self->store->text->count) raise("NSRangeException", "NSTextView setSelectedRange: out of bounds");
        select(self, r);
    });
    c.on("scrollRangeToVisible:", [](TextView* self, SEL, Range r) {
        const Rect a = caret_box(self, least(r.at + r.count, self->store->text->count));
        (void)send<bool>(self, SEL_("scrollRectToVisible:"), Rect{ a.x, a.y, 1, a.h });
    });
    c.on("sizeToFit", [](TextView* self, SEL) { fit_height(self); });
    c.on("isEditable", [](TextView* self, SEL) { return !self->fixed; });
    c.on("setEditable:", [](TextView* self, SEL, bool v) {
        self->fixed = !v;
        if (v) self->still = false;
        spoil(self);
    });
    c.on("isSelectable", [](TextView* self, SEL) { return !self->still; });
    c.on("setSelectable:", [](TextView* self, SEL, bool v) {
        self->still = !v;
        if (!v) self->fixed = true;
    });
    c.on("isFieldEditor", [](TextView* self, SEL) { return self->field; });
    c.on("setFieldEditor:", [](TextView* self, SEL, bool v) { self->field = v; });
    c.on("isRichText", [](TextView* self, SEL) { return self->rich; });
    c.on("setRichText:", [](TextView* self, SEL, bool v) { self->rich = v; });
    c.on("allowsUndo", [](TextView* self, SEL) { return self->undoes; });
    c.on("setAllowsUndo:", [](TextView* self, SEL, bool v) { self->undoes = v; });
    c.on("undoManager", [](TextView* self, SEL name) -> id {
        if (answers(self->delegate, SEL_("undoManagerForTextView:"))) return send(self->delegate, SEL_("undoManagerForTextView:"), self);
        return send_above(NSTextView, self, name);
    });
    c.on("font", [](TextView* self, SEL) -> id { return self->font ? self->font : system_font(self->field ? 13 : 12); });
    c.on("setFont:", [](TextView* self, SEL, id v) {
        assign(self->font, v);
        style_all(self, "NSFont", v);
        text_changed(self);
    });
    c.on("setFont:range:", [](TextView* self, SEL, id v, Range r) { send<void>(self->store, SEL_("addAttribute:value:range:"), text("NSFont"), v, r); });
    c.on("textColor", [](TextView* self, SEL) -> id { return self->ink ? self->ink : paint(look::INK); });
    c.on("setTextColor:", [](TextView* self, SEL, id v) {
        assign(self->ink, v);
        style_all(self, "NSColor", v);
        text_changed(self);
    });
    c.on("setTextColor:range:", [](TextView* self, SEL, id v, Range r) { send<void>(self->store, SEL_("addAttribute:value:range:"), text("NSColor"), v, r); });
    c.on("backgroundColor", [](TextView* self, SEL) -> id { return self->back ? self->back : paint(look::PAPER); });
    c.on("setBackgroundColor:", [](TextView* self, SEL, id v) {
        assign(self->back, v);
        spoil(self);
    });
    c.on("setInsertionPointColor:", [](TextView* self, SEL, id v) { assign(self->caret, v); });
    c.on("drawsBackground", [](TextView* self, SEL) { return self->draws_back; });
    c.on("setDrawsBackground:", [](TextView* self, SEL, bool v) {
        self->draws_back = v;
        spoil(self);
    });
    c.on("alignment", [](TextView* self, SEL) -> i64 { return self->align; });
    c.on("setAlignment:", [](TextView* self, SEL, i64 v) {
        self->align = v;
        text_changed(self);
    });
    c.on("typingAttributes", [](TextView* self, SEL) -> id { return typing_look(self); });
    c.on("setTypingAttributes:", [](TextView* self, SEL, id v) { assign(self->typing, v); });
    c.on("delegate", [](TextView* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](TextView* self, SEL, id v) { self->delegate = v; });
    c.on("textContainerInset", [](TextView* self, SEL) -> Size { return self->inset; });
    c.on("setTextContainerInset:", [](TextView* self, SEL, Size s) {
        self->inset = s;
        text_changed(self);
    });
    c.on("textContainerOrigin", [](TextView* self, SEL) -> Point { return { self->inset.w, self->inset.h }; });
    c.on("minSize", [](TextView* self, SEL) -> Size { return self->least; });
    c.on("setMinSize:", [](TextView* self, SEL, Size s) { self->least = s; });
    c.on("maxSize", [](TextView* self, SEL) -> Size { return self->most_; });
    c.on("setMaxSize:", [](TextView* self, SEL, Size s) { self->most_ = s; });
    c.on("isVerticallyResizable", [](TextView* self, SEL) { return self->grows_high; });
    c.on("setVerticallyResizable:", [](TextView* self, SEL, bool v) { self->grows_high = v; });
    c.on("isHorizontallyResizable", [](TextView* self, SEL) { return self->grows_wide; });
    c.on("setHorizontallyResizable:", [](TextView* self, SEL, bool v) { self->grows_wide = v; });
    c.on("firstRectForCharacterRange:actualRange:", [](TextView* self, SEL, Range r, Range*) -> Rect { return to_base(self).on(caret_box(self, least(r.at, self->store->text->count))); });
    c.on("characterIndexForInsertionAtPoint:", [](TextView* self, SEL, Point p) -> u64 { return text_index(self, p); });
    c.on("hasMarkedText", [](TextView*, SEL) { return false; });
    for (const char* n : { "setImportsGraphics:", "setUsesFontPanel:", "setUsesRuler:", "setUsesInspectorBar:", "setUsesFindBar:", "setUsesFindPanel:", "setIncrementalSearchingEnabled:", "setAutomaticQuoteSubstitutionEnabled:", "setAutomaticDashSubstitutionEnabled:", "setAutomaticTextReplacementEnabled:", "setAutomaticSpellingCorrectionEnabled:", "setAutomaticLinkDetectionEnabled:", "setAutomaticDataDetectionEnabled:", "setAutomaticTextCompletionEnabled:", "setContinuousSpellCheckingEnabled:", "setGrammarCheckingEnabled:", "setSmartInsertDeleteEnabled:", "setAllowsImageEditing:", "setDisplaysLinkToolTips:", "setAcceptsGlyphInfo:", "setRulerVisible:", "setAllowsDocumentBackgroundColorChange:" }) c.on(n, [](TextView*, SEL, bool) {});
    for (const char* n : { "breakUndoCoalescing", "invalidateTextContainerOrigin", "updateFontPanel", "updateRuler" }) c.on(n, [](TextView* self, SEL) { let_go(self->step); });
    c.on("setDefaultParagraphStyle:", [](TextView*, SEL, id) {});
    c.on("setSelectedTextAttributes:", [](TextView*, SEL, id) {});
}

MACH_FILL(NSTextStorage) {
    c.on("setAttributedString:", [](Storage* self, SEL, Styled* o) { replace(self, { 0, self->text->count }, o->text, o); });
    c.on("edited:range:changeInLength:", [](Storage* self, SEL, u64 how, Range at, i64 more) {
        TextView* v = self->view;
        if (v && !v->plain_change) {
            if (how & 2) {
                const i64 after = static_cast<i64>(at.at + at.count);
                if (static_cast<i64>(v->at) >= after) v->at = static_cast<u64>(static_cast<i64>(v->at) + more);
                let_go(v->step);
            }
            text_changed(v);
        }
        if (answers(self->delegate, SEL_("textStorage:didProcessEditing:range:changeInLength:"))) send<void>(self->delegate, SEL_("textStorage:didProcessEditing:range:changeInLength:"), self, how, Range{ at.at, static_cast<u64>(static_cast<i64>(at.count) + more) }, more);
        else if (answers(self->delegate, SEL_("textStorageDidProcessEditing:"))) send<void>(self->delegate, SEL_("textStorageDidProcessEditing:"), later(new_note(text("NSTextStorageDidProcessEditingNotification"), self, nullptr)));
    });
    c.on("delegate", [](Storage* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](Storage* self, SEL, id v) { self->delegate = v; });
    c.on("setFont:", [](Storage* self, SEL, id v) { send<void>(self, SEL_("addAttribute:value:range:"), text("NSFont"), v, Range{ 0, self->text->count }); });
    c.on("setForegroundColor:", [](Storage* self, SEL, id v) { send<void>(self, SEL_("addAttribute:value:range:"), text("NSColor"), v, Range{ 0, self->text->count }); });
}
MACH_FILL(NSTextContainer) {
    c.on("initWithContainerSize:", [](TextHelper* self, SEL, Size s) -> id {
        self->size = s;
        self->pad = 5;
        return self;
    });
    c.on("initWithSize:", [](TextHelper* self, SEL, Size s) -> id {
        self->size = s;
        self->pad = 5;
        return self;
    });
    static constexpr auto again = [](TextHelper* t) {
        if (t->view) text_changed(t->view);
    };
    for (const char* n : { "containerSize", "size" }) c.on(n, [](TextHelper* self, SEL) -> Size { return self->size; });
    for (const char* n : { "setContainerSize:", "setSize:" }) c.on(n, [](TextHelper* self, SEL, Size s) {
        self->size = s;
        again(self);
    });
    c.on("widthTracksTextView", [](TextHelper* self, SEL) { return self->follows_width; });
    c.on("setWidthTracksTextView:", [](TextHelper* self, SEL, bool v) {
        self->follows_width = v;
        again(self);
    });
    c.on("setHeightTracksTextView:", [](TextHelper* self, SEL, bool v) { self->follows_height = v; });
    c.on("lineFragmentPadding", [](TextHelper* self, SEL) -> f64 { return self->pad; });
    c.on("setLineFragmentPadding:", [](TextHelper* self, SEL, f64 v) {
        self->pad = v;
        again(self);
    });
    c.on("setLineBreakMode:", [](TextHelper*, SEL, u64) {});
    c.on("setMaximumNumberOfLines:", [](TextHelper*, SEL, u64) {});
    c.on("textView", [](TextHelper* self, SEL) -> id { return self->view; });
    c.on("layoutManager", [](TextHelper* self, SEL) -> id { return self->view ? self->view->manager : nullptr; });
}
MACH_FILL(NSLayoutManager) {
    c.on("ensureLayoutForTextContainer:", [](TextHelper* self, SEL, id) {
        if (self->view) (void)lines_of(self->view);
    });
    c.on("usedRectForTextContainer:", [](TextHelper* self, SEL, id) -> Rect {
        if (!self->view) return {};
        const Layout& l = lines_of(self->view);
        return { 0, 0, l.w + 2 * self->view->room->pad, l.h };
    });
    c.on("numberOfGlyphs", [](TextHelper* self, SEL) -> u64 { return self->view ? self->view->store->text->count : 0; });
    c.on("glyphRangeForTextContainer:", [](TextHelper* self, SEL, id) -> Range { return { 0, self->view ? self->view->store->text->count : 0 }; });
    c.on("glyphRangeForCharacterRange:actualCharacterRange:", [](TextHelper*, SEL, Range r, Range* a) -> Range {
        if (a) *a = r;
        return r;
    });
    c.on("defaultLineHeightForFont:", [](TextHelper*, SEL, Font* f) -> f64 { return heights_of(f).up + heights_of(f).down; });
    c.on("boundingRectForGlyphRange:inTextContainer:", [](TextHelper* self, SEL, Range r, id) -> Rect {
        if (!self->view) return {};
        const Rect a = caret_box(self->view, r.at), b = caret_box(self->view, r.at + r.count);
        const Point c = text_corner(self->view);
        return a.y == b.y ? Rect{ a.x - c.x, a.y - c.y, b.x - a.x, a.h } : Rect{ 0, a.y - c.y, lines_of(self->view).w, b.y + b.h - a.y };
    });
    for (const char* n : { "setAllowsNonContiguousLayout:", "setBackgroundLayoutEnabled:", "setUsesFontLeading:", "setShowsInvisibleCharacters:" }) c.on(n, [](TextHelper*, SEL, bool) {});
}

inline id editor_of(Window* w) {
    if (w->editor) return w->editor;
    if (answers(w->delegate, SEL_("windowWillReturnFieldEditor:toObject:")))
        if (const id own = send(w->delegate, SEL_("windowWillReturnFieldEditor:toObject:"), w, static_cast<id>(nullptr))) return own;
    TextView* v = static_cast<TextView*>(send(NSTextView, SEL_("fieldEditor")));
    v->undoes = true;
    v->draws_back = false;
    w->editor = keep(v);
    return v;
}

}
