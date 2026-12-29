#pragma once
#include "aktext.hpp"

namespace mach::oc {

struct Control : View {
    id target, value, formatter;
    SEL action;
    Font* font;
    i64 align, breaks;
    u64 small;
    bool off, pressed, once, refuses;
};
struct Button : Control {
    Str *title, *other;
    Styled* fancy;
    Picture *image, *other_image;
    i64 type, bezel, state, image_place;
    bool bare, mixed, clear;
    Str* key;
    u64 mask;
    Color *tint, *ink;
};
struct TextField : Control {
    Str* hint;
    Styled* fancy;
    Color *ink, *back;
    id delegate;
    bool edge, bezel, fixed, still, draws_back, secret, editing;
    i64 most_lines;
    Str* before;
};
struct Slider : Control {
    f64 low, high, now;
    i64 ticks;
    bool only_ticks, upright, upright_set;
};
struct Stepper : Control {
    f64 low, high, now, by;
    bool jumps_not, single;
    i64 half;
};
struct Progress : View {
    f64 low, high, now;
    bool endless, spins, runs, hides;
    Timer* timer;
    f64 turn;
};
struct PopUp : Button {
    Menu* list;
    i64 chosen;
    bool pulls;
};
struct Box : View {
    View* inside;
    Str* title;
    i64 type, title_place;
    Color *fill, *edge;
    f64 edge_width, radius;
    Size margins;
    Font* font;
    bool clear;
};
struct ImageView : Control {
    Picture* image;
    i64 scaling, place, frame_style;
    Color* tint;
};
struct Segment {
    Str* name;
    Picture* image;
    f64 wide;
    bool on, off;
};
struct Segments : Control {
    List<Segment> parts;
    i64 chosen, mode, hot;
};
struct Clip : View {
    View* document;
    Color* back;
    bool clear;
};
struct Scroller : Control {
    f64 now, part, held;
    bool drags, over;
};
struct Scroll : View {
    Clip* clip;
    Scroller *down, *across;
    bool wants_down, wants_across, hides, clear;
    i64 edge;
    Color* back;
    f64 step;
    View* head;
};
struct Stack : View {
    Array* row;
    i64 upright, align, share;
    f64 gap;
    f64 edges[4];
};
struct Tab : Object {
    Str* label;
    id name, keeper;
    View* view;
};
struct Tabs : View {
    Array* tabs;
    i64 chosen;
    id delegate;
    i64 type;
};
struct Split : View {
    bool side_by_side;
    i64 thick;
    id delegate;
    i64 held;
    f64 from, was;
};
struct Edges {
    f64 top, left, bottom, right;
};
template <>
constexpr auto code_of<Edges>() {
    return letters("{NSEdgeInsets=dddd}");
}

MACH_KIND(NSControl, NSView, Control)
MACH_KIND(NSButton, NSControl, Button)
MACH_KIND(NSTextField, NSControl, TextField)
MACH_KIND(NSSecureTextField, NSTextField, TextField)
MACH_KIND(NSSlider, NSControl, Slider)
MACH_KIND(NSStepper, NSControl, Stepper)
MACH_KIND(NSProgressIndicator, NSView, Progress)
MACH_KIND(NSPopUpButton, NSButton, PopUp)
MACH_KIND(NSSwitch, NSControl, Button)
MACH_KIND(NSBox, NSView, Box)
MACH_KIND(NSImageView, NSControl, ImageView)
MACH_KIND(NSSegmentedControl, NSControl, Segments)
MACH_KIND(NSClipView, NSView, Clip)
MACH_KIND(NSScroller, NSControl, Scroller)
MACH_KIND(NSScrollView, NSView, Scroll)
MACH_KIND(NSStackView, NSView, Stack)
MACH_KIND(NSTabViewItem, NSObject, Tab)
MACH_KIND(NSTabView, NSView, Tabs)
MACH_KIND(NSSplitView, NSView, Split)

inline Font* font_of(const Control* c) { return c->font ? c->font : system_font(c->small == 1 ? 11 : c->small == 2 ? 9 : 13); }
inline bool control_act(Control* c) { return send<bool>(c, SEL_("sendAction:to:"), c->action, c->target); }
inline bool has_focus(const View* v) { return v->window && v->window->first == v && v->window->key; }
inline void focus_ring(Context* g, const Rect& r, f64 radius) { ring_round(g, { r.x - 2, r.y - 2, r.w + 4, r.h + 4 }, radius + 2, 2, Colour{ 0.23f, 0.45f, 0.91f, 0.55f }); }
inline Point point_in(View* v, const Event* e) { return to_base(v).back().on(e->at); }
inline Str* display_text(const Control* c) {
    if (c->formatter && c->value)
        if (const id s = send(c->formatter, SEL_("stringForObjectValue:"), c->value)) return static_cast<Str*>(s);
    if (!c->value) return text("");
    if (is_text(c->value)) return static_cast<Str*>(c->value);
    if (is_a(c->value, NSAttributedString)) return static_cast<Styled*>(c->value)->text;
    return static_cast<Str*>(send(c->value, SEL_("description")));
}

MACH_FILL(NSControl) {
    c.gone([](Control* o) {
        release(o->value);
        release(o->formatter);
        release(o->font);
    });
    c.on("initWithFrame:", [](Control* self, SEL, Rect r) -> id {
        self = static_cast<Control*>(send_above(NSControl, self, SEL_("initWithFrame:"), r));
        if (self) self->align = 4;
        return self;
    });
    c.on("cell", [](id self, SEL) -> id { return self; });
    c.on("selectedCell", [](id self, SEL) -> id { return self; });
    c.on("controlView", [](id self, SEL) -> id { return self; });
    c.on("tag", [](Control* self, SEL) -> i64 { return self->tag; });
    c.on("setTag:", [](Control* self, SEL, i64 v) { self->tag = v; });
    c.on("target", [](Control* self, SEL) -> id { return self->target; });
    c.on("setTarget:", [](Control* self, SEL, id v) { self->target = v; });
    c.on("action", [](Control* self, SEL) -> SEL { return self->action; });
    c.on("setAction:", [](Control* self, SEL, SEL v) { self->action = v; });
    c.on("sendAction:to:", [](Control* self, SEL, SEL name, id to) { return name && send<bool>(app(), SEL_("sendAction:to:from:"), name, to, self); });
    c.on("sendActionOn:", [](Control*, SEL, u64) -> i64 { return 0; });
    c.on("isEnabled", [](Control* self, SEL) { return !self->off; });
    c.on("setEnabled:", [](Control* self, SEL, bool v) {
        if (self->off == !v) return;
        self->off = !v;
        spoil(self);
    });
    c.on("isContinuous", [](Control* self, SEL) { return !self->once; });
    c.on("setContinuous:", [](Control* self, SEL, bool v) { self->once = !v; });
    c.on("isHighlighted", [](Control* self, SEL) { return self->pressed; });
    c.on("setHighlighted:", [](Control* self, SEL, bool v) {
        self->pressed = v;
        spoil(self);
    });
    c.on("refusesFirstResponder", [](Control* self, SEL) { return self->refuses; });
    c.on("setRefusesFirstResponder:", [](Control* self, SEL, bool v) { self->refuses = v; });
    c.on("font", [](Control* self, SEL) -> id { return font_of(self); });
    c.on("setFont:", [](Control* self, SEL, id v) {
        assign(self->font, v);
        spoil(self);
    });
    c.on("controlSize", [](Control* self, SEL) -> u64 { return self->small; });
    c.on("setControlSize:", [](Control* self, SEL, u64 v) {
        self->small = v;
        spoil(self);
    });
    c.on("alignment", [](Control* self, SEL) -> i64 { return self->align; });
    c.on("setAlignment:", [](Control* self, SEL, i64 v) {
        self->align = v;
        spoil(self);
    });
    c.on("lineBreakMode", [](Control* self, SEL) -> i64 { return self->breaks; });
    c.on("setLineBreakMode:", [](Control* self, SEL, i64 v) {
        self->breaks = v;
        spoil(self);
    });
    c.on("formatter", [](Control* self, SEL) -> id { return self->formatter; });
    c.on("setFormatter:", [](Control* self, SEL, id v) {
        assign(self->formatter, v);
        spoil(self);
    });
    c.on("objectValue", [](Control* self, SEL) -> id { return self->value; });
    c.on("setObjectValue:", [](Control* self, SEL, id v) {
        const id copy = v && answers(v, SEL_("copyWithZone:")) ? autorelease(send(v, SEL_("copy"))) : v;
        assign(self->value, copy);
        spoil(self);
    });
    c.on("stringValue", [](Control* self, SEL) -> id { return later(cut(display_text(self), 0, display_text(self)->count)); });
    c.on("setStringValue:", [](Control* self, SEL, Str* s) {
        if (!s) raise("NSInvalidArgumentException", "Invalid parameter not satisfying: aString != nil");
        id v = s;
        if (self->formatter) {
            id got = nullptr;
            if (send<bool>(self->formatter, SEL_("getObjectValue:forString:errorDescription:"), &got, s, static_cast<id*>(nullptr))) v = got;
        }
        send<void>(self, SEL_("setObjectValue:"), v);
    });
    c.on("setIntValue:", [](id self, SEL, i32 v) { send<void>(self, SEL_("setObjectValue:"), number(static_cast<i64>(v))); });
    c.on("setIntegerValue:", [](id self, SEL, i64 v) { send<void>(self, SEL_("setObjectValue:"), number(v)); });
    c.on("setFloatValue:", [](id self, SEL, f32 v) { send<void>(self, SEL_("setObjectValue:"), send(NSNumber, SEL_("numberWithFloat:"), v)); });
    c.on("setDoubleValue:", [](id self, SEL, f64 v) { send<void>(self, SEL_("setObjectValue:"), number(v)); });
    static constexpr auto real = [](id self) -> f64 {
        const id v = send(self, SEL_("objectValue"));
        return is_a(v, NSNumber) ? real_of(static_cast<Number*>(v)) : number_in(static_cast<Str*>(send(self, SEL_("stringValue"))));
    };
    c.on("intValue", [](id self, SEL) -> i32 { return static_cast<i32>(real(self)); });
    c.on("integerValue", [](id self, SEL) -> i64 { return static_cast<i64>(real(self)); });
    c.on("floatValue", [](id self, SEL) -> f32 { return static_cast<f32>(real(self)); });
    c.on("doubleValue", [](id self, SEL) -> f64 { return real(self); });
    c.on("attributedStringValue", [](id self, SEL) -> id { return later(new_styled(static_cast<Str*>(send(self, SEL_("stringValue"))), nullptr)); });
    c.on("setAttributedStringValue:", [](id self, SEL, id v) { send<void>(self, SEL_("setStringValue:"), v ? send(v, SEL_("string")) : nullptr); });
    static constexpr auto from = [](id self, SEL, id other) { send<void>(self, SEL_("setObjectValue:"), send(other, SEL_("objectValue"))); };
    for (const char* n : { "takeStringValueFrom:", "takeObjectValueFrom:" }) c.on(n, from);
    c.on("takeIntegerValueFrom:", [](id self, SEL, id other) { send<void>(self, SEL_("setIntegerValue:"), send<i64>(other, SEL_("integerValue"))); });
    c.on("takeIntValueFrom:", [](id self, SEL, id other) { send<void>(self, SEL_("setIntValue:"), send<i32>(other, SEL_("intValue"))); });
    c.on("takeDoubleValueFrom:", [](id self, SEL, id other) { send<void>(self, SEL_("setDoubleValue:"), send<f64>(other, SEL_("doubleValue"))); });
    c.on("takeFloatValueFrom:", [](id self, SEL, id other) { send<void>(self, SEL_("setFloatValue:"), send<f32>(other, SEL_("floatValue"))); });
    c.on("sizeThatFits:", [](id self, SEL, Size) -> Size { return send<Size>(self, SEL_("fittingSize")); });
    c.on("sizeToFit", [](Control* self, SEL) {
        const Size s = send<Size>(self, SEL_("fittingSize"));
        send<void>(self, SEL_("setFrameSize:"), s);
    });
    c.on("cellSize", [](id self, SEL) -> Size { return send<Size>(self, SEL_("fittingSize")); });
    c.on("performClick:", [](Control* self, SEL, id) {
        if (!self->off) (void)control_act(self);
    });
    for (const char* n : { "updateCell:", "updateCellInside:", "selectCell:", "drawCell:", "setUsesSingleLineMode:", "setWraps:", "setScrollable:", "setAllowsUndo:", "setTruncatesLastVisibleLine:", "setSendsActionOnEndEditing:", "setIgnoresMultiClick:", "setBaseWritingDirection:", "setFocusRingType:", "setAllowsExpansionToolTips:", "setShowsFirstResponder:", "setImportsGraphics:", "setBackgroundStyle:", "setControlTint:", "setAllowsDefaultTighteningForTruncation:" }) c.on(n, [](Control*, SEL, u64) {});
    c.on("abortEditing", [](Control*, SEL) { return false; });
    c.on("currentEditor", [](Control*, SEL) -> id { return nullptr; });
    c.on("validateEditing", [](Control*, SEL) {});
}

/// Buttons of every kind.
constexpr i64 CHECK = 3, RADIO = 4;
inline Str* button_title(const Button* b) { return b->state == 1 && b->other && b->other->count && (b->type == 2 || b->type == 5) ? b->other : b->fancy ? b->fancy->text : b->title ? b->title : text(""); }
inline bool is_default(const Button* b) { return b->window && b->window->default_button == b; }
inline Rect button_box(const Button* b) {
    const Rect& r = b->bounds;
    if (b->bezel != 1 && b->bezel != 0) return { r.x + 1, r.y + 1, r.w - 2, r.h - 2 };
    const f64 h = least(r.h >= 30 ? 24.0 : r.h - 2, 28.0), side = r.w > 40 && r.h >= 28 ? 6 : 1;
    return { r.x + side, r.y + floor((r.h - h) / 2), r.w - 2 * side, h };
}
inline void draw_mark(Context* g, Point p, f64 k, const Colour& c, i64 state) {
    draw::Brief<draw::Path> path;
    draw::Pen pen;
    pen.width = 1.8 * k;
    pen.cap = draw::Cap::Round;
    pen.join = draw::Join::Round;
    if (state == 1) {
        path.start({ p.x + 3.5 * k, p.y + 7.5 * k });
        path.line({ p.x + 6 * k, p.y + 10 * k });
        path.line({ p.x + 10.5 * k, p.y + 4 * k });
    } else {
        path.start({ p.x + 3.5 * k, p.y + 7 * k });
        path.line({ p.x + 10.5 * k, p.y + 7 * k });
    }
    stroke_path(g, path, g->now.m, pen, g->now.m.scale(), c);
}
inline Size button_size(Button* b) {
    const Str* t = button_title(b);
    const f64 w = b->fancy ? TextJob(b->fancy, 1e9).size().w : label_width(t, font_of(b));
    const f64 more = b->image && b->image_place != 0 ? b->image->size.w + (t->count ? 4 : 0) : 0;
    if (b->type == CHECK || b->type == RADIO) return { ceil(w) + 22, 18 };
    if (b->bare) return { ceil(w) + more + 4, most(b->image && b->image_place ? b->image->size.h : 0.0, 17.0) };
    return { ceil(w) + more + 40, b->bezel == 1 || b->bezel == 0 ? 32.0 : 24.0 };
}
inline void draw_button(Button* b) {
    Context* g = now_drawing();
    if (!g || b->clear) return;
    const bool focus = has_focus(b);
    const Colour ink = b->off ? draw::colour(look::FAINT) : b->ink ? b->ink->c : draw::colour(look::INK);
    if (b->type == CHECK || b->type == RADIO) {
        const f64 y = floor((b->bounds.h - 14) / 2);
        const Rect box{ 2, y, 14, 14 };
        const bool on = b->state != 0;
        const f64 round = b->type == RADIO ? 7 : 3;
        fill_round(g, box, round, draw::colour(on ? (b->off ? look::FAINT : b->pressed ? look::DEEP : look::ACCENT) : b->pressed ? look::PRESSED : look::PAPER));
        if (!on) ring_round(g, box, round, 1, draw::colour(look::FAINT));
        if (on && b->type == RADIO) fill_round(g, { box.x + 4.5, box.y + 4.5, 5, 5 }, 2.5, draw::colour(0xFFFFFF));
        else if (on) draw_mark(g, { box.x, box.y }, 1, draw::colour(0xFFFFFF), b->state);
        if (focus) focus_ring(g, box, round);
        if (b->fancy) TextJob(b->fancy, b->bounds.w - 21).in({ 21, floor((b->bounds.h - 16) / 2), b->bounds.w - 21, b->bounds.h });
        else draw_label(button_title(b), { 21, 0, b->bounds.w - 21, b->bounds.h }, font_of(b), ink);
        return;
    }
    const Rect box = button_box(b);
    const bool main = is_default(b) && b->window->key && !b->off, lit = b->state == 1 && (b->type == 1 || b->type == 6 || b->type == 2);
    Colour words = ink;
    if (!b->bare) {
        const f64 round = b->bezel == 9 ? box.h / 2 : 6;
        u32 face = b->off ? look::FACE : b->pressed ? look::PRESSED : lit ? look::PALE : look::PAPER;
        if (b->tint && !b->off) fill_round(g, box, round, b->pressed ? Colour{ b->tint->c.r * 0.85f, b->tint->c.g * 0.85f, b->tint->c.b * 0.85f, b->tint->c.a } : b->tint->c);
        else if (main) {
            fill_round(g, box, round, draw::colour(b->pressed ? look::DEEP : look::ACCENT));
            words = draw::colour(0xFFFFFF);
        } else {
            fill_round(g, box, round, draw::colour(face));
            ring_round(g, box, round, 1, draw::colour(lit ? look::ACCENT : look::LINE));
        }
        if (focus) focus_ring(g, box, round);
    } else if (focus) focus_ring(g, { box.x + 1, box.y + 1, box.w - 2, box.h - 2 }, 3);
    Picture* image = b->state == 1 && b->other_image ? b->other_image : b->image;
    const bool shows = image && b->image_place != 0, tells = b->image_place != 1 && button_title(b)->count;
    Rect words_box = b->bare ? b->bounds : Rect{ box.x + 6, box.y, box.w - 12, box.h };
    if (shows) {
        Size s = image->size;
        const Rect room = b->bare ? b->bounds : Rect{ box.x + 2, box.y + 2, box.w - 4, box.h - 4 };
        const f64 k = least(1.0, least(room.w / most(s.w, 1.0), room.h / most(s.h, 1.0)));
        s = { s.w * k, s.h * k };
        Rect at{ room.x + (room.w - s.w) / 2, room.y + (room.h - s.h) / 2, s.w, s.h };
        if (tells && b->image_place != 6) {
            const f64 w = label_width(button_title(b), font_of(b));
            if (b->image_place == 2 || b->image_place == 7) at.x = words_box.x + most((words_box.w - w - s.w - 4) / 2, 0.0);
            if (b->image_place == 3 || b->image_place == 8) at.x = words_box.x + words_box.w - s.w - most((words_box.w - w - s.w - 4) / 2, 0.0);
            if (b->image_place == 4) {
                at.y = room.y + room.h - s.h - 1;
                words_box = { room.x, room.y, room.w, room.h - s.h };
            } else if (b->image_place == 5) {
                at.y = room.y + 1;
                words_box = { room.x, room.y + s.h, room.w, room.h - s.h };
            } else if (b->image_place == 2 || b->image_place == 7) {
                words_box.w -= at.x + s.w + 4 - words_box.x;
                words_box.x = at.x + s.w + 4;
                words_box.w = most(least(words_box.w, w + 4), 0.0);
            } else words_box = { at.x - w - 4, words_box.y, w + 4, words_box.h };
        }
        draw_picture(g, image, at, {}, b->off ? 0.4 : b->pressed && b->bare ? 0.7 : 1, draw::Blend::Normal, g->flipped);
    }
    if (tells) {
        if (b->fancy) {
            const TextJob t(b->fancy, words_box.w);
            const Saved kept(g);
            clip_box(g, words_box);
            const f64 top = floor((words_box.h - t.l.h) / 2), x = b->fancy->runs.count && look_of(b->fancy->runs[0].facts).paragraph ? 0 : most((words_box.w - t.l.w) / 2, 0.0);
            t.l.draw(g, b->fancy->text, { words_box.x + x, g->flipped ? words_box.y + top : words_box.y + words_box.h - top }, 0, 1e18, main ? &words : nullptr);
        } else draw_label(button_title(b), words_box, font_of(b), words, b->align == 4 ? 2 : b->align);
    }
}
inline void turn_button(Button* b) {
    if (b->type == RADIO) {
        for (u64 i = 0; b->above && i < b->above->under->count; ++i) {
            const id o = b->above->under->at[i];
            Button* other = static_cast<Button*>(o);
            if (o == b || !is_a(o, NSButton) || other->type != RADIO || other->action != b->action || !other->state) continue;
            other->state = 0;
            spoil(other);
        }
        b->state = 1;
    } else if (b->type == CHECK || b->type == 1 || b->type == 2 || b->type == 6) b->state = b->mixed ? (b->state == 1 ? -1 : b->state == -1 ? 0 : 1) : b->state ? 0 : 1;
    spoil(b);
}
inline void press_button(id o) {
    Button* b = static_cast<Button*>(o);
    if (!b || b->off || b->hidden) return;
    keep(b);
    if (is_a(b, NSButton)) turn_button(b);
    (void)control_act(b);
    release(b);
}
inline Button* made_button(Class k, Str* title, id target, SEL action, i64 type) {
    Button* b = static_cast<Button*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{})));
    assign(b->title, title);
    b->target = target;
    b->action = action;
    send<void>(b, SEL_("setButtonType:"), type);
    b->bezel = 1;
    send<void>(b, SEL_("sizeToFit"));
    return b;
}
inline void watch_press(Control* b, Event* e, void (*done)(Control*)) {
    if (b->off) return;
    if (e->type == LEFT_DOWN) b->pressed = true;
    else if (e->type == LEFT_DRAGGED) {
        const bool in = within_box(point_in(b, e), b->bounds);
        if (in == b->pressed) return;
        b->pressed = in;
    } else {
        const bool was = b->pressed;
        b->pressed = false;
        spoil(b);
        if (was && within_box(point_in(b, e), b->bounds)) done(b);
        return;
    }
    spoil(b);
}

MACH_FILL(NSButton) {
    c.gone([](Button* b) {
        release(b->title);
        release(b->other);
        release(b->fancy);
        release(b->image);
        release(b->other_image);
        release(b->key);
        release(b->tint);
        release(b->ink);
    });
    c.at("buttonWithTitle:target:action:", [](Class k, SEL, Str* t, id target, SEL action) -> id { return made_button(k, t, target, action, 7); });
    c.at("checkboxWithTitle:target:action:", [](Class k, SEL, Str* t, id target, SEL action) -> id { return made_button(k, t, target, action, CHECK); });
    c.at("radioButtonWithTitle:target:action:", [](Class k, SEL, Str* t, id target, SEL action) -> id { return made_button(k, t, target, action, RADIO); });
    c.at("buttonWithImage:target:action:", [](Class k, SEL, Picture* p, id target, SEL action) -> id {
        Button* b = made_button(k, text(""), target, action, 7);
        send<void>(b, SEL_("setImage:"), p);
        b->image_place = 1;
        send<void>(b, SEL_("sizeToFit"));
        return b;
    });
    c.on("initWithFrame:", [](Button* self, SEL, Rect r) -> id {
        self = static_cast<Button*>(send_above(NSButton, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->title = keep(text("Button"));
        self->type = 7;
        self->key = keep(text(""));
        self->align = 4;
        return self;
    });
    c.on("isFlipped", [](Button*, SEL) { return true; });
    c.on("acceptsFirstResponder", [](Button* self, SEL) { return !self->off && !self->refuses; });
    c.on("drawRect:", [](Button* self, SEL, Rect) { draw_button(self); });
    c.on("fittingSize", [](Button* self, SEL) -> Size { return button_size(self); });
    c.on("intrinsicContentSize", [](Button* self, SEL) -> Size { return button_size(self); });
    for (const char* n : { "mouseDown:", "mouseDragged:", "mouseUp:" }) c.on(n, [](Button* self, SEL, Event* e) { watch_press(self, e, [](Control* b) { press_button(b); }); });
    c.on("keyDown:", [](Button* self, SEL name, Event* e) {
        if (length_of(e->letters) && unit(e->letters, 0) == ' ') return press_button(self);
        send_above<void>(NSButton, self, name, e);
    });
    c.on("performClick:", [](Button* self, SEL, id) { press_button(self); });
    c.on("performKeyEquivalent:", [](Button* self, SEL, Event* e) {
        if (!self->key || !self->key->count || self->off || !length_of(e->plain)) return false;
        const u32 want = unit(self->key, 0), got = unit(e->plain, 0);
        if (lower(want) != lower(got) && !(want == 13 && got == 3)) return false;
        if ((e->flags & (COMMAND | OPTION | CONTROL)) != (self->mask & (COMMAND | OPTION | CONTROL))) return false;
        press_button(self);
        return true;
    });
    c.on("viewDidMoveToWindow", [](Button* self, SEL) {
        if (self->window && self->key && self->key->count && unit(self->key, 0) == 13 && !self->mask) self->window->default_button = self;
    });
    c.on("title", [](Button* self, SEL) -> id { return self->fancy ? self->fancy->text : self->title; });
    c.on("setTitle:", [](Button* self, SEL, id v) {
        assign(self->title, v);
        let_go(self->fancy);
        spoil(self);
    });
    c.on("alternateTitle", [](Button* self, SEL) -> id { return self->other; });
    c.on("setAlternateTitle:", [](Button* self, SEL, id v) { assign(self->other, v); });
    c.on("attributedTitle", [](Button* self, SEL) -> id { return self->fancy ? static_cast<id>(self->fancy) : later(new_styled(self->title, nullptr)); });
    c.on("setAttributedTitle:", [](Button* self, SEL, id v) {
        assign(self->fancy, v);
        spoil(self);
    });
    c.on("image", [](Button* self, SEL) -> id { return self->image; });
    c.on("setImage:", [](Button* self, SEL, id v) {
        assign(self->image, v);
        if (v && self->image_place == 0) self->image_place = self->title && self->title->count && !same(self->title, "Button") ? 2 : 1;
        spoil(self);
    });
    c.on("setAlternateImage:", [](Button* self, SEL, id v) { assign(self->other_image, v); });
    c.on("imagePosition", [](Button* self, SEL) -> i64 { return self->image_place; });
    c.on("setImagePosition:", [](Button* self, SEL, i64 v) {
        self->image_place = v;
        spoil(self);
    });
    c.on("setButtonType:", [](Button* self, SEL, i64 v) {
        self->type = v;
        spoil(self);
    });
    c.on("bezelStyle", [](Button* self, SEL) -> i64 { return self->bezel; });
    c.on("setBezelStyle:", [](Button* self, SEL, i64 v) {
        self->bezel = v;
        spoil(self);
    });
    c.on("isBordered", [](Button* self, SEL) { return !self->bare; });
    c.on("setBordered:", [](Button* self, SEL, bool v) {
        self->bare = !v;
        spoil(self);
    });
    c.on("isTransparent", [](Button* self, SEL) { return self->clear; });
    c.on("setTransparent:", [](Button* self, SEL, bool v) { self->clear = v; });
    c.on("state", [](Button* self, SEL) -> i64 { return self->state; });
    static constexpr auto set_state = [](Button* b, i64 v) {
        if (v == 1 && b->type == RADIO) turn_button(b);
        b->state = v < 0 && !b->mixed ? 1 : v;
        spoil(b);
    };
    c.on("setState:", [](Button* self, SEL, i64 v) { set_state(self, v); });
    c.on("setNextState", [](Button* self, SEL) { turn_button(self); });
    c.on("allowsMixedState", [](Button* self, SEL) { return self->mixed; });
    c.on("setAllowsMixedState:", [](Button* self, SEL, bool v) { self->mixed = v; });
    c.on("integerValue", [](Button* self, SEL) -> i64 { return self->state; });
    c.on("intValue", [](Button* self, SEL) -> i32 { return static_cast<i32>(self->state); });
    c.on("doubleValue", [](Button* self, SEL) -> f64 { return static_cast<f64>(self->state); });
    c.on("objectValue", [](Button* self, SEL) -> id { return number(self->state); });
    c.on("setObjectValue:", [](Button* self, SEL, id v) { set_state(self, v ? send<i64>(v, SEL_("integerValue")) : 0); });
    c.on("setIntegerValue:", [](Button* self, SEL, i64 v) { set_state(self, v); });
    c.on("keyEquivalent", [](Button* self, SEL) -> id { return self->key; });
    c.on("setKeyEquivalent:", [](Button* self, SEL, id v) {
        assign(self->key, v);
        send<void>(self, SEL_("viewDidMoveToWindow"));
        spoil(self);
    });
    c.on("keyEquivalentModifierMask", [](Button* self, SEL) -> u64 { return self->mask; });
    c.on("setKeyEquivalentModifierMask:", [](Button* self, SEL, u64 v) { self->mask = v & MODIFIERS; });
    c.on("setBezelColor:", [](Button* self, SEL, id v) {
        assign(self->tint, v);
        spoil(self);
    });
    c.on("setContentTintColor:", [](Button* self, SEL, id v) {
        assign(self->ink, v);
        spoil(self);
    });
    for (const char* n : { "setImageScaling:", "setShowsBorderOnlyWhileMouseInside:", "setHasDestructiveAction:", "setPeriodicDelay:interval:", "setSound:", "setMaxAcceleratorLevel:", "setSpringLoaded:", "setHighlightsBy:", "setShowsStateBy:", "setImageHugsTitle:", "highlight:" }) c.on(n, [](Button*, SEL, u64) {});
}
MACH_FILL(NSSwitch) {
    c.on("isFlipped", [](Button*, SEL) { return true; });
    c.on("acceptsFirstResponder", [](Button* self, SEL) { return !self->off; });
    c.on("fittingSize", [](Button*, SEL) -> Size { return { 38, 21 }; });
    c.on("intrinsicContentSize", [](Button*, SEL) -> Size { return { 38, 21 }; });
    c.on("drawRect:", [](Button* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect r{ floor((self->bounds.w - 36) / 2), floor((self->bounds.h - 20) / 2), 36, 20 };
        fill_round(g, r, 10, draw::colour(self->state ? (self->off ? look::FAINT : look::ACCENT) : look::LINE));
        fill_round(g, { self->state ? r.x + 18 : r.x + 2, r.y + 2, 16, 16 }, 8, draw::colour(self->pressed ? look::HOT : look::PAPER));
        if (has_focus(self)) focus_ring(g, r, 10);
    });
    static constexpr auto flip = [](Control* o) {
        static_cast<Button*>(o)->state ^= 1;
        spoil(o);
        (void)control_act(o);
    };
    for (const char* n : { "mouseDown:", "mouseDragged:", "mouseUp:" }) c.on(n, [](Button* self, SEL, Event* e) { watch_press(self, e, flip); });
    c.on("keyDown:", [](Button* self, SEL name, Event* e) {
        if (length_of(e->letters) && unit(e->letters, 0) == ' ') return flip(self);
        send_above<void>(NSSwitch, self, name, e);
    });
    c.on("performClick:", [](Button* self, SEL, id) { flip(self); });
    c.on("state", [](Button* self, SEL) -> i64 { return self->state; });
    c.on("setState:", [](Button* self, SEL, i64 v) {
        self->state = v != 0;
        spoil(self);
    });
}

/// Fields of text; the window's one editor sits inside while somebody types.
inline Rect field_inside(const TextField* f) {
    const f64 side = f->edge || f->bezel ? 3 : 0;
    return { side, 0, f->bounds.w - 2 * side, f->bounds.h };
}
inline Str* field_text(TextField* f) {
    if (f->editing && f->window && f->window->editor) return static_cast<TextView*>(f->window->editor)->store->text;
    return f->fancy ? f->fancy->text : display_text(f);
}
inline void field_note(TextField* f, const char* name, const char* tells, id editor) {
    Dict* d = later(new_dict());
    put(d, "NSFieldEditor", editor);
    Note* n = later(new_note(text(name), f, d));
    if (answers(f->delegate, name_of(tells))) send<void>(f->delegate, name_of(tells), n);
    post_note(center(), n);
}
inline Colour field_ink(const TextField* f) { return f->ink ? f->ink->c : draw::colour(f->off ? look::FAINT : look::INK); }
inline bool start_editing(TextField* f) {
    Window* w = f->window;
    if (!w || f->off || (f->fixed && f->still)) return false;
    TextView* e = static_cast<TextView*>(editor_of(w));
    e->fixed = f->fixed;
    e->still = false;
    e->secret = f->secret;
    e->align = f->align;
    assign(e->font, font_of(f));
    assign(e->ink, f->ink ? f->ink : paint(look::INK));
    e->delegate = f;
    f->editing = false;
    Str* s = keep(field_text(f));
    assign(f->before, s);
    send<void>(e, SEL_("setString:"), s);
    release(s);
    if (const id undo = send(w, SEL_("undoManager"))) send<void>(undo, SEL_("removeAllActionsWithTarget:"), e);
    f->editing = true;
    e->view_x = 0;
    send<void>(e, SEL_("setFrame:"), field_inside(f));
    add_view(f, e, ~0ull);
    w->first = e;
    (void)send<bool>(e, SEL_("becomeFirstResponder"));
    select(e, { 0, e->store->text->count });
    spoil(f);
    return true;
}
inline TextField* made_field(Class k, Str* s) {
    TextField* f = static_cast<TextField*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{})));
    send<void>(f, SEL_("setStringValue:"), s);
    return f;
}
inline Size field_size(TextField* f, f64 wide) {
    const f64 more = f->bezel || f->edge ? 6 : 0;
    const bool one = f->most_lines == 1 || f->breaks >= 2;
    Str* s = field_text(f);
    const Size z = f->fancy ? TextJob(f->fancy, one ? 1e9 : wide).size() : TextJob(s, facts_for(font_of(f), Colour{}, f->align, f->breaks), one ? 1e9 : wide).size();
    return { ceil(z.w) + more + 4, z.h + more };
}

MACH_FILL(NSTextField) {
    c.gone([](TextField* f) {
        release(f->hint);
        release(f->fancy);
        release(f->ink);
        release(f->back);
        release(f->before);
    });
    c.at("labelWithString:", [](Class k, SEL, Str* s) -> id {
        TextField* f = made_field(k, s);
        f->bezel = f->draws_back = false;
        f->fixed = f->still = true;
        f->breaks = 2;
        send<void>(f, SEL_("sizeToFit"));
        return f;
    });
    c.at("wrappingLabelWithString:", [](Class k, SEL, Str* s) -> id {
        TextField* f = made_field(k, s);
        f->bezel = f->draws_back = false;
        f->fixed = true;
        send<void>(f, SEL_("sizeToFit"));
        return f;
    });
    c.at("labelWithAttributedString:", [](Class k, SEL, Styled* s) -> id {
        TextField* f = made_field(k, s->text);
        assign(f->fancy, s);
        f->bezel = f->draws_back = false;
        f->fixed = f->still = true;
        send<void>(f, SEL_("sizeToFit"));
        return f;
    });
    c.at("textFieldWithString:", [](Class k, SEL, Str* s) -> id {
        TextField* f = made_field(k, s);
        send<void>(f, SEL_("setFrameSize:"), Size{ 100, 22 });
        return f;
    });
    c.on("initWithFrame:", [](TextField* self, SEL, Rect r) -> id {
        self = static_cast<TextField*>(send_above(NSTextField, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->bezel = self->draws_back = true;
        self->secret = is_a(self->isa, &NSSecureTextField.plain);
        return self;
    });
    c.on("isFlipped", [](TextField*, SEL) { return true; });
    c.on("acceptsFirstResponder", [](TextField* self, SEL) { return !self->off && !(self->fixed && self->still); });
    c.on("canBecomeKeyView", [](TextField* self, SEL) { return !self->off && !self->fixed; });
    c.on("becomeFirstResponder", [](TextField* self, SEL) { return start_editing(self); });
    c.on("selectText:", [](TextField* self, SEL, id) {
        if (self->window) (void)make_first(self->window, self);
    });
    c.on("currentEditor", [](TextField* self, SEL) -> id { return self->editing ? self->window->editor : nullptr; });
    c.on("abortEditing", [](TextField* self, SEL) {
        if (!self->editing) return false;
        TextView* e = static_cast<TextView*>(self->window->editor);
        self->editing = false;
        e->delegate = nullptr;
        self->window->first = nullptr;
        blink(e, false);
        send<void>(e, SEL_("removeFromSuperview"));
        spoil(self);
        return true;
    });
    c.on("mouseDown:", [](TextField* self, SEL name, Event* e) {
        if (!self->editing) return send_above<void>(NSTextField, self, name, e);
        self->window->mouse_view = static_cast<View*>(self->window->editor);
        send<void>(self->window->editor, name, e);
    });
    c.on("resetCursorRects", [](TextField* self, SEL) {
        if (!self->still && !self->off) send<void>(self, SEL_("addCursorRect:cursor:"), self->bounds, send(NSCursor, SEL_("IBeamCursor")));
    });
    c.on("setFrameSize:", [](TextField* self, SEL name, Size s) {
        send_above<void>(NSTextField, self, name, s);
        if (self->editing) send<void>(self->window->editor, SEL_("setFrame:"), field_inside(self));
    });
    c.on("drawRect:", [](TextField* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect& b = self->bounds;
        const bool framed = self->bezel || self->edge;
        const f64 round = self->bezel ? 4 : 0;
        if (self->draws_back) fill_round(g, b, round, self->back ? self->back->c : draw::colour(self->off ? look::FACE : look::PAPER));
        if (framed) ring_round(g, b, round, self->editing && self->window->key ? 2 : 1, draw::colour(self->editing && self->window->key ? look::ACCENT : look::LINE));
        if (self->editing) return;
        Str* s = field_text(self);
        const Rect in = field_inside(self);
        const Rect r{ in.x + 2, in.y, in.w - 4, in.h };
        if (!s->count) {
            if (self->hint) draw_label(self->hint, r, font_of(self), draw::colour(look::FAINT), self->align, 4);
            return;
        }
        if (self->secret) {
            Str* dots = later(new_text(NSString, s->count));
            for (u64 i = 0; i < s->count; ++i) units_of(dots)[i] = 0x2022;
            dots->count = s->count;
            s = dots;
        }
        const Saved kept(g);
        clip_box(g, in);
        const bool one = framed && b.h < 36;
        if (self->fancy) {
            const TextJob t(self->fancy, r.w);
            const f64 top = one ? floor((r.h - t.l.h) / 2) : framed ? 3 : 0;
            return t.l.draw(g, self->fancy->text, { r.x, r.y + top }, 0, 1e18);
        }
        const TextJob t(s, facts_for(font_of(self), field_ink(self), self->align, one && self->breaks < 2 ? 4 : self->breaks), r.w);
        const f64 top = one || t.l.lines.count == 1 ? (framed ? floor((r.h - t.l.h) / 2) : 0) : framed ? 3 : 0;
        t.l.draw(g, s, { r.x, r.y + top }, 0, 1e18);
    });
    c.on("fittingSize", [](TextField* self, SEL) -> Size { return field_size(self, 1e9); });
    c.on("intrinsicContentSize", [](TextField* self, SEL) -> Size {
        const Size s = field_size(self, self->frame.w > 0 ? self->frame.w : 1e9);
        return { self->fixed ? s.w : -1, s.h };
    });
    c.on("sizeThatFits:", [](TextField* self, SEL, Size z) -> Size { return field_size(self, z.w > 0 ? z.w : 1e9); });
    c.on("stringValue", [](TextField* self, SEL) -> id {
        Str* s = field_text(self);
        return later(cut(s, 0, s->count));
    });
    c.on("attributedStringValue", [](TextField* self, SEL) -> id { return self->fancy ? static_cast<id>(self->fancy) : later(new_styled(field_text(self), nullptr)); });
    c.on("setAttributedStringValue:", [](TextField* self, SEL, Styled* v) {
        assign(self->fancy, v);
        spoil(self);
    });
    c.on("objectValue", [](TextField* self, SEL) -> id {
        if (!self->editing) return self->value;
        Str* s = later(cut(field_text(self), 0, field_text(self)->count));
        id got = nullptr;
        if (self->formatter && send<bool>(self->formatter, SEL_("getObjectValue:forString:errorDescription:"), &got, s, static_cast<id*>(nullptr))) return got;
        return s;
    });
    c.on("setObjectValue:", [](TextField* self, SEL name, id v) {
        let_go(self->fancy);
        if (is_a(v, NSAttributedString)) assign(self->fancy, v);
        send_above<void>(NSTextField, self, name, v);
        if (self->editing) send<void>(self->window->editor, SEL_("setString:"), display_text(self));
    });
    c.on("placeholderString", [](TextField* self, SEL) -> id { return self->hint; });
    c.on("setPlaceholderString:", [](TextField* self, SEL, id v) {
        assign(self->hint, v);
        spoil(self);
    });
    c.on("setPlaceholderAttributedString:", [](TextField* self, SEL, Styled* v) {
        assign(self->hint, v ? v->text : nullptr);
        spoil(self);
    });
    c.on("textColor", [](TextField* self, SEL) -> id { return self->ink ? self->ink : paint(look::INK); });
    c.on("setTextColor:", [](TextField* self, SEL, id v) {
        assign(self->ink, v);
        spoil(self);
    });
    c.on("backgroundColor", [](TextField* self, SEL) -> id { return self->back ? self->back : paint(look::PAPER); });
    c.on("setBackgroundColor:", [](TextField* self, SEL, id v) {
        assign(self->back, v);
        spoil(self);
    });
    c.on("drawsBackground", [](TextField* self, SEL) { return self->draws_back; });
    c.on("setDrawsBackground:", [](TextField* self, SEL, bool v) {
        self->draws_back = v;
        spoil(self);
    });
    c.on("isBordered", [](TextField* self, SEL) { return self->edge; });
    c.on("setBordered:", [](TextField* self, SEL, bool v) {
        self->edge = v;
        if (!v) self->bezel = false;
        spoil(self);
    });
    c.on("isBezeled", [](TextField* self, SEL) { return self->bezel; });
    c.on("setBezeled:", [](TextField* self, SEL, bool v) {
        self->bezel = v;
        spoil(self);
    });
    c.on("setBezelStyle:", [](TextField*, SEL, u64) {});
    c.on("isEditable", [](TextField* self, SEL) { return !self->fixed; });
    c.on("setEditable:", [](TextField* self, SEL, bool v) {
        self->fixed = !v;
        if (v) self->still = false;
    });
    c.on("isSelectable", [](TextField* self, SEL) { return !self->still; });
    c.on("setSelectable:", [](TextField* self, SEL, bool v) {
        self->still = !v;
        if (!v) self->fixed = true;
    });
    c.on("maximumNumberOfLines", [](TextField* self, SEL) -> i64 { return self->most_lines; });
    c.on("setMaximumNumberOfLines:", [](TextField* self, SEL, i64 v) { self->most_lines = v; });
    c.on("setPreferredMaxLayoutWidth:", [](TextField*, SEL, f64) {});
    c.on("delegate", [](TextField* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](TextField* self, SEL, id v) { self->delegate = v; });
    c.on("textView:shouldChangeTextInRange:replacementString:", [](TextField* self, SEL, TextView* e, Range r, Str* with) {
        if (!self->formatter || !answers(self->formatter, SEL_("isPartialStringValid:newEditingString:errorDescription:"))) return true;
        Str* s = later(cut(e->store->text, 0, e->store->text->count, NSMutableString));
        const Units u(with);
        splice(s, r.at, r.count, u.list.at, u.list.count);
        id better = nullptr, wrong = nullptr;
        return send<bool>(self->formatter, SEL_("isPartialStringValid:newEditingString:errorDescription:"), s, &better, &wrong);
    });
    c.on("textView:doCommandBySelector:", [](TextField* self, SEL, id e, SEL name) { return answers(self->delegate, SEL_("control:textView:doCommandBySelector:")) && send<bool>(self->delegate, SEL_("control:textView:doCommandBySelector:"), self, e, name); });
    c.on("textDidChange:", [](TextField* self, SEL, Note*) {
        const id e = self->window ? self->window->editor : nullptr;
        if (self->before) {
            let_go(self->before);
            field_note(self, "NSControlTextDidBeginEditingNotification", "controlTextDidBeginEditing:", e);
        }
        let_go(self->fancy);
        field_note(self, "NSControlTextDidChangeNotification", "controlTextDidChange:", e);
        if (self->action && !self->once && is_a(self, *kind_named("NSSearchField"))) (void)control_act(self);
    });
    c.on("textShouldEndEditing:", [](TextField* self, SEL, id e) {
        if (answers(self->delegate, SEL_("control:textShouldEndEditing:")) && !send<bool>(self->delegate, SEL_("control:textShouldEndEditing:"), self, e)) return false;
        if (!self->formatter) return true;
        id got = nullptr, wrong = nullptr;
        Str* s = field_text(self);
        if (send<bool>(self->formatter, SEL_("getObjectValue:forString:errorDescription:"), &got, s, &wrong)) return true;
        if (answers(self->delegate, SEL_("control:didFailToFormatString:errorDescription:"))) return send<bool>(self->delegate, SEL_("control:didFailToFormatString:errorDescription:"), self, s, wrong);
        return false;
    });
    c.on("textDidEndEditing:", [](TextField* self, SEL, Note* n) {
        TextView* e = static_cast<TextView*>(send(n, SEL_("object")));
        if (!self->editing) return;
        keep(self);
        const id facts = send(n, SEL_("userInfo"));
        const i64 how = send<i64>(value_of(static_cast<Dict*>(facts), "NSTextMovement"), SEL_("integerValue"));
        const bool changed = !self->before;
        Str* s = later(cut(e->store->text, 0, e->store->text->count));
        self->editing = false;
        if (changed) {
            Styled* fancy = keep(self->fancy);
            send<void>(self, SEL_("setStringValue:"), s);
            release(fancy);
        }
        e->delegate = nullptr;
        send<void>(e, SEL_("removeFromSuperview"));
        let_go(self->before);
        spoil(self);
        if (changed) {
            Dict* d = later(new_dict());
            put(d, "NSFieldEditor", e);
            put(d, "NSTextMovement", number(how));
            Note* told = later(new_note(text("NSControlTextDidEndEditingNotification"), self, d));
            if (answers(self->delegate, SEL_("controlTextDidEndEditing:"))) send<void>(self->delegate, SEL_("controlTextDidEndEditing:"), told);
            post_note(center(), told);
        }
        if (how == 16) {
            Window* w = self->window;
            if (!control_act(self) && w && w->default_button) press_button(w->default_button);
        }
        release(self);
    });
}
MACH_FILL(NSSecureTextField) {}

inline f64 clamp(f64 v, f64 low, f64 high) { return v < low ? low : v > high ? high : v; }
inline bool is_upright(const Slider* s) { return s->upright_set ? s->upright : s->bounds.h > s->bounds.w; }
inline void set_slider(Slider* s, f64 v) {
    v = clamp(v, s->low, s->high);
    if (s->only_ticks && s->ticks > 1) {
        const f64 step = (s->high - s->low) / static_cast<f64>(s->ticks - 1);
        v = s->low + floor((v - s->low) / step + 0.5) * step;
    }
    s->now = v;
    spoil(s);
}
MACH_FILL(NSSlider) {
    c.at("sliderWithTarget:action:", [](Class k, SEL, id target, SEL action) -> id {
        Slider* s = static_cast<Slider*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, 100, 24 })));
        s->target = target;
        s->action = action;
        return s;
    });
    c.at("sliderWithValue:minValue:maxValue:target:action:", [](Class k, SEL, f64 v, f64 low, f64 high, id target, SEL action) -> id {
        Slider* s = static_cast<Slider*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, 100, 24 })));
        s->low = low;
        s->high = high;
        s->target = target;
        s->action = action;
        set_slider(s, v);
        return s;
    });
    c.on("initWithFrame:", [](Slider* self, SEL, Rect r) -> id {
        self = static_cast<Slider*>(send_above(NSSlider, self, SEL_("initWithFrame:"), r));
        if (self) self->high = 1;
        return self;
    });
    c.on("isFlipped", [](Slider*, SEL) { return true; });
    c.on("acceptsFirstResponder", [](Slider* self, SEL) { return !self->off; });
    c.on("intrinsicContentSize", [](Slider* self, SEL) -> Size { return is_upright(self) ? Size{ 24, -1 } : Size{ -1, 24 }; });
    constexpr f64 KNOB = 16;
    c.on("drawRect:", [](Slider* self, SEL, Rect) {
        Context* g = now_drawing();
        const bool up = is_upright(self);
        const f64 longest = (up ? self->bounds.h : self->bounds.w) - KNOB - 2, k = self->high > self->low ? (self->now - self->low) / (self->high - self->low) : 0;
        const f64 middle = floor((up ? self->bounds.w : self->bounds.h) / 2), at = 1 + KNOB / 2 + (up ? longest * (1 - k) : longest * k);
        const Colour on = draw::colour(self->off ? look::FAINT : look::ACCENT), rail = draw::colour(look::LINE);
        for (i64 i = 0; self->ticks > 1 && i < self->ticks; ++i) {
            const f64 t = floor(1 + KNOB / 2 + longest * static_cast<f64>(i) / static_cast<f64>(self->ticks - 1));
            fill_box(g, up ? Rect{ middle + 9, t, 4, 1 } : Rect{ t, middle + 9, 1, 4 }, draw::colour(look::FAINT));
        }
        if (up) {
            fill_round(g, { middle - 2, 1 + KNOB / 2, 4, longest }, 2, rail);
            fill_round(g, { middle - 2, at, 4, 1 + KNOB / 2 + longest - at }, 2, on);
        } else {
            fill_round(g, { 1 + KNOB / 2, middle - 2, longest, 4 }, 2, rail);
            fill_round(g, { 1 + KNOB / 2, middle - 2, at - 1 - KNOB / 2, 4 }, 2, on);
        }
        const Rect knob = up ? Rect{ middle - KNOB / 2, at - KNOB / 2, KNOB, KNOB } : Rect{ at - KNOB / 2, middle - KNOB / 2, KNOB, KNOB };
        fill_round(g, knob, KNOB / 2, draw::colour(self->pressed ? look::HOT : look::PAPER));
        ring_round(g, knob, KNOB / 2, 1, draw::colour(look::FAINT));
        if (has_focus(self)) focus_ring(g, knob, KNOB / 2);
    });
    static constexpr auto follow = [](Slider* s, Event* e) {
        if (s->off) return;
        const Point p = point_in(s, e);
        const bool up = is_upright(s);
        const f64 longest = (up ? s->bounds.h : s->bounds.w) - KNOB - 2, k = ((up ? p.y : p.x) - 1 - KNOB / 2) / most(longest, 1.0);
        const f64 was = s->now;
        s->pressed = e->type != LEFT_UP;
        set_slider(s, s->low + (s->high - s->low) * clamp(up ? 1 - k : k, 0, 1));
        if (s->once ? e->type == LEFT_UP : (e->type == LEFT_DOWN || s->now != was)) (void)control_act(s);
    };
    for (const char* n : { "mouseDown:", "mouseDragged:", "mouseUp:" }) c.on(n, [](Slider* self, SEL, Event* e) { follow(self, e); });
    c.on("keyDown:", [](Slider* self, SEL name, Event* e) {
        const u32 u = length_of(e->letters) ? unit(e->letters, 0) : 0;
        const f64 step = self->only_ticks && self->ticks > 1 ? (self->high - self->low) / static_cast<f64>(self->ticks - 1) : (self->high - self->low) / 20;
        if (u == 0xF703 || u == 0xF700) set_slider(self, self->now + step);
        else if (u == 0xF702 || u == 0xF701) set_slider(self, self->now - step);
        else return send_above<void>(NSSlider, self, name, e);
        (void)control_act(self);
    });
    c.on("minValue", [](Slider* self, SEL) -> f64 { return self->low; });
    c.on("setMinValue:", [](Slider* self, SEL, f64 v) {
        self->low = v;
        set_slider(self, self->now);
    });
    c.on("maxValue", [](Slider* self, SEL) -> f64 { return self->high; });
    c.on("setMaxValue:", [](Slider* self, SEL, f64 v) {
        self->high = v;
        set_slider(self, self->now);
    });
    c.on("objectValue", [](Slider* self, SEL) -> id { return number(self->now); });
    c.on("setObjectValue:", [](Slider* self, SEL, id v) { set_slider(self, v ? send<f64>(v, SEL_("doubleValue")) : 0); });
    c.on("stringValue", [](Slider* self, SEL) -> id { return text_of("%g", self->now); });
    static constexpr auto mark = [](const Slider* s, i64 i) { return s->ticks < 2 ? (s->low + s->high) / 2 : s->low + (s->high - s->low) * static_cast<f64>(i) / static_cast<f64>(s->ticks - 1); };
    c.on("tickMarkValueAtIndex:", [](Slider* self, SEL, i64 i) -> f64 {
        if (i < 0 || i >= self->ticks) raise("NSRangeException", "*** The slider has no such mark");
        return mark(self, i);
    });
    c.on("closestTickMarkValueToValue:", [](Slider* self, SEL, f64 v) -> f64 {
        if (self->ticks < 1) return v;
        f64 best = mark(self, 0);
        for (i64 i = 1; i < self->ticks; ++i)
            if (fabs(mark(self, i) - v) < fabs(best - v)) best = mark(self, i);
        return best;
    });
    c.on("numberOfTickMarks", [](Slider* self, SEL) -> i64 { return self->ticks; });
    c.on("setNumberOfTickMarks:", [](Slider* self, SEL, i64 v) {
        self->ticks = v;
        spoil(self);
    });
    c.on("allowsTickMarkValuesOnly", [](Slider* self, SEL) { return self->only_ticks; });
    c.on("setAllowsTickMarkValuesOnly:", [](Slider* self, SEL, bool v) { self->only_ticks = v; });
    c.on("isVertical", [](Slider* self, SEL) -> i64 { return is_upright(self); });
    c.on("setVertical:", [](Slider* self, SEL, bool v) {
        self->upright = v;
        self->upright_set = true;
        spoil(self);
    });
    for (const char* n : { "setSliderType:", "setTickMarkPosition:", "setTrackFillColor:" }) c.on(n, [](Slider*, SEL, u64) {});
    c.on("setAltIncrementValue:", [](Slider*, SEL, f64) {});
}

MACH_FILL(NSStepper) {
    c.on("initWithFrame:", [](Stepper* self, SEL, Rect r) -> id {
        self = static_cast<Stepper*>(send_above(NSStepper, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->high = 59;
        self->by = 1;
        return self;
    });
    c.on("isFlipped", [](Stepper*, SEL) { return true; });
    c.on("intrinsicContentSize", [](Stepper*, SEL) -> Size { return { 19, 28 }; });
    c.on("fittingSize", [](Stepper*, SEL) -> Size { return { 19, 28 }; });
    static constexpr auto box = [](const Stepper* s) { return Rect{ floor((s->bounds.w - 15) / 2), floor((s->bounds.h - 24) / 2), 15, 24 }; };
    c.on("drawRect:", [](Stepper* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect r = box(self);
        fill_round(g, r, 5, draw::colour(look::PAPER));
        if (self->half) {
            const Saved kept(g);
            clip_box(g, { r.x, self->half > 0 ? r.y : r.y + 12, r.w, 12 });
            fill_round(g, r, 5, draw::colour(look::PRESSED));
        }
        ring_round(g, r, 5, 1, draw::colour(look::LINE));
        fill_box(g, { r.x, r.y + 12, r.w, 1 }, draw::colour(look::SOFT));
        for (i32 down = 0; down < 2; ++down) {
            draw::Brief<draw::Path> p;
            const f64 y = r.y + (down ? 17 : 8), d = down ? 3 : -3;
            p.start({ r.x + 4, y });
            p.line({ r.x + 7.5, y + d });
            p.line({ r.x + 11, y });
            draw::Pen pen;
            pen.width = 1.5;
            stroke_path(g, p, g->now.m, pen, g->now.m.scale(), draw::colour(self->off ? look::FAINT : look::QUIET));
        }
    });
    static constexpr auto step = [](Stepper* s, f64 way) {
        f64 v = s->now + way * s->by;
        if (s->jumps_not) v = clamp(v, s->low, s->high);
        else if (v > s->high) v = s->low;
        else if (v < s->low) v = s->high;
        s->now = v;
        (void)control_act(s);
    };
    c.on("mouseDown:", [](Stepper* self, SEL, Event* e) {
        if (self->off) return;
        const Rect r = box(self);
        self->half = point_in(self, e).y < r.y + 12 ? 1 : -1;
        spoil(self);
        step(self, static_cast<f64>(self->half));
    });
    c.on("mouseUp:", [](Stepper* self, SEL, Event*) {
        self->half = 0;
        spoil(self);
    });
    c.on("minValue", [](Stepper* self, SEL) -> f64 { return self->low; });
    c.on("setMinValue:", [](Stepper* self, SEL, f64 v) { self->low = v; });
    c.on("maxValue", [](Stepper* self, SEL) -> f64 { return self->high; });
    c.on("setMaxValue:", [](Stepper* self, SEL, f64 v) { self->high = v; });
    c.on("increment", [](Stepper* self, SEL) -> f64 { return self->by; });
    c.on("setIncrement:", [](Stepper* self, SEL, f64 v) { self->by = v; });
    c.on("valueWraps", [](Stepper* self, SEL) { return !self->jumps_not; });
    c.on("setValueWraps:", [](Stepper* self, SEL, bool v) { self->jumps_not = !v; });
    c.on("autorepeat", [](Stepper* self, SEL) { return !self->single; });
    c.on("setAutorepeat:", [](Stepper* self, SEL, bool v) { self->single = !v; });
    c.on("objectValue", [](Stepper* self, SEL) -> id { return number(self->now); });
    c.on("setObjectValue:", [](Stepper* self, SEL, id v) { self->now = clamp(v ? send<f64>(v, SEL_("doubleValue")) : 0, self->low, self->high); });
    c.on("stringValue", [](Stepper* self, SEL) -> id { return text_of("%g", self->now); });
}

MACH_FILL(NSProgressIndicator) {
    c.gone([](Progress* p) {
        if (p->timer) kill_timer(p->timer);
        release(p->timer);
    });
    c.on("initWithFrame:", [](Progress* self, SEL, Rect r) -> id {
        self = static_cast<Progress*>(send_above(NSProgressIndicator, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->high = 100;
        self->endless = self->hides = true;
        return self;
    });
    c.on("isFlipped", [](Progress*, SEL) { return true; });
    c.on("intrinsicContentSize", [](Progress* self, SEL) -> Size { return self->spins ? Size{ 32, 32 } : Size{ -1, 18 }; });
    c.on("drawRect:", [](Progress* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect& b = self->bounds;
        if (self->spins && self->endless) {
            if (!self->runs) return;
            const f64 r = least(b.w, b.h) / 2;
            const Saved kept(g);
            for (i32 i = 0; i < 12; ++i) {
                const f64 a = i * 0.5235987755982988;
                draw::Brief<draw::Path> p;
                p.start({ b.w / 2 + sin(a) * r * 0.5, b.h / 2 - cos(a) * r * 0.5 });
                p.line({ b.w / 2 + sin(a) * r * 0.9, b.h / 2 - cos(a) * r * 0.9 });
                draw::Pen pen;
                pen.width = r / 7;
                pen.cap = draw::Cap::Round;
                Colour c = draw::colour(look::QUIET);
                const i32 age = (static_cast<i32>(self->turn * 12) - i + 24) % 12;
                c.a = 1 - static_cast<f32>(age) / 13;
                stroke_path(g, p, g->now.m, pen, g->now.m.scale(), c);
            }
            return;
        }
        const f64 k = self->high > self->low ? clamp((self->now - self->low) / (self->high - self->low), 0, 1) : 0;
        if (self->spins) {
            const f64 r = least(b.w, b.h) / 2 - 1;
            draw::Brief<draw::Path> p;
            p.oval({ b.w / 2 - r, b.h / 2 - r, 2 * r, 2 * r });
            fill_path(g, p, g->now.m, false, draw::colour(look::SOFT));
            draw::Brief<draw::Path> part;
            part.start({ b.w / 2, b.h / 2 });
            part.arc({ b.w / 2, b.h / 2 }, r, r, -1.5707963267948966, -1.5707963267948966 + 6.283185307179586 * k, true);
            part.close();
            fill_path(g, part, g->now.m, false, draw::colour(look::ACCENT));
            return;
        }
        const Rect bar{ 0, floor((b.h - 6) / 2), b.w, 6 };
        fill_round(g, bar, 3, draw::colour(look::SOFT));
        if (!self->endless) {
            if (k > 0) fill_round(g, { 0, bar.y, most(b.w * k, 6.0), 6 }, 3, draw::colour(look::ACCENT));
        } else if (self->runs) {
            const Saved kept(g);
            clip_box(g, bar);
            const f64 w = b.w * 0.3, x = (b.w + w) * (self->turn - floor(self->turn)) - w;
            fill_round(g, { x, bar.y, w, 6 }, 3, draw::colour(look::ACCENT));
        }
    });
    c.on("tick:", [](Progress* self, SEL, id) {
        self->turn += 0.05;
        spoil(self);
    });
    c.on("startAnimation:", [](Progress* self, SEL, id) {
        self->runs = true;
        spoil(self);
        if (self->timer || !self->endless) return;
        self->timer = new_timer(0.05, true);
        self->timer->target = self;
        self->timer->name = SEL_("tick:");
        retain(self);
        add_timer(g_main_loop, self->timer);
    });
    c.on("stopAnimation:", [](Progress* self, SEL, id) {
        self->runs = false;
        spoil(self);
        if (!self->timer) return;
        kill_timer(self->timer);
        let_go(self->timer);
    });
    c.on("minValue", [](Progress* self, SEL) -> f64 { return self->low; });
    c.on("setMinValue:", [](Progress* self, SEL, f64 v) { self->low = v; });
    c.on("maxValue", [](Progress* self, SEL) -> f64 { return self->high; });
    c.on("setMaxValue:", [](Progress* self, SEL, f64 v) { self->high = v; });
    c.on("doubleValue", [](Progress* self, SEL) -> f64 { return self->now; });
    c.on("setDoubleValue:", [](Progress* self, SEL, f64 v) {
        self->now = clamp(v, self->low, self->high);
        spoil(self);
    });
    c.on("incrementBy:", [](Progress* self, SEL, f64 v) { send<void>(self, SEL_("setDoubleValue:"), self->now + v); });
    c.on("isIndeterminate", [](Progress* self, SEL) { return self->endless; });
    c.on("setIndeterminate:", [](Progress* self, SEL, bool v) {
        self->endless = v;
        spoil(self);
    });
    c.on("style", [](Progress* self, SEL) -> u64 { return self->spins; });
    c.on("setStyle:", [](Progress* self, SEL, u64 v) {
        self->spins = v == 1;
        spoil(self);
    });
    c.on("setDisplayedWhenStopped:", [](Progress* self, SEL, bool v) { self->hides = !v; });
    c.on("sizeToFit", [](Progress* self, SEL) {
        if (self->spins) send<void>(self, SEL_("setFrameSize:"), Size{ 32, 32 });
    });
    for (const char* n : { "setControlSize:", "setBezeled:", "setUsesThreadedAnimation:", "setControlTint:" }) c.on(n, [](Progress*, SEL, u64) {});
}

inline void choose_item(PopUp* p, i64 at) {
    const i64 n = static_cast<i64>(items_of(p->list));
    p->chosen = at >= 0 && at < n ? at : -1;
    if (!p->pulls)
        for (i64 i = 0; i < n; ++i) item_at(p->list, static_cast<u64>(i))->state = i == p->chosen;
    spoil(p);
}
inline Item* chosen_item(const PopUp* p) { return p->chosen >= 0 ? item_at(p->list, static_cast<u64>(p->chosen)) : nullptr; }
inline void open_popup(PopUp* p, bool down) {
    if (p->off || !p->window || !items_of(p->list)) return;
    keep(p);
    p->pressed = true;
    spoil(p);
    const Rect box = button_box(p);
    p->list->least_wide = box.w;
    Item* i = run_menu(p->list, p->window, to_base(p).on(box), false, down);
    p->pressed = false;
    spoil(p);
    if (i) {
        keep(i);
        if (const u64 at = place_of(p->list->items, i, true); at != NOT_FOUND && i->menu == p->list && !p->pulls) choose_item(p, static_cast<i64>(at));
        if (i->action && !(i->action == p->action && i->target == p->target)) (void)send_action(i->action, i->target, i);
        else (void)control_act(p);
        release(i);
    }
    release(p);
}
MACH_FILL(NSPopUpButton) {
    c.gone([](PopUp* p) { release(p->list); });
    c.on("initWithFrame:pullsDown:", [](PopUp* self, SEL, Rect r, bool pulls) -> id {
        self = static_cast<PopUp*>(send_above(NSPopUpButton, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->list = static_cast<Menu*>(send(send(NSMenu, SEL_("alloc")), SEL_("initWithTitle:"), text("")));
        self->list->by_hand = true;
        self->pulls = pulls;
        self->chosen = -1;
        self->bezel = 1;
        return self;
    });
    c.on("initWithFrame:", [](id self, SEL, Rect r) -> id { return send(self, SEL_("initWithFrame:pullsDown:"), r, false); });
    c.on("drawRect:", [](PopUp* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect box = button_box(self);
        fill_round(g, box, 6, draw::colour(self->pressed ? look::PRESSED : look::PAPER));
        ring_round(g, box, 6, 1, draw::colour(look::LINE));
        const Item* i = self->pulls ? item_at(self->list, 0) : chosen_item(self);
        const Colour ink = draw::colour(self->off ? look::FAINT : look::INK);
        if (i) draw_label(name_of_item(i), { box.x + 9, box.y, box.w - 30, box.h }, font_of(self), ink);
        const f64 x = box.x + box.w - 17, y = box.y + box.h / 2;
        draw::Pen pen;
        pen.width = 1.5;
        for (i32 k = self->pulls ? 1 : 0; k < 2; ++k) {
            draw::Brief<draw::Path> p;
            const f64 top = self->pulls ? y - 1.5 : k ? y + 2 : y - 2, d = k ? 3.5 : -3.5;
            p.start({ x, top });
            p.line({ x + 3.5, top + d });
            p.line({ x + 7, top });
            stroke_path(g, p, g->now.m, pen, g->now.m.scale(), self->off ? ink : draw::colour(look::QUIET));
        }
        if (has_focus(self)) focus_ring(g, box, 6);
    });
    c.on("mouseDown:", [](PopUp* self, SEL, Event*) { open_popup(self, true); });
    for (const char* n : { "mouseUp:", "mouseDragged:" }) c.on(n, [](PopUp*, SEL, Event*) {});
    c.on("performClick:", [](PopUp* self, SEL, id) { open_popup(self, false); });
    c.on("keyDown:", [](PopUp* self, SEL name, Event* e) {
        const u32 u = length_of(e->letters) ? unit(e->letters, 0) : 0;
        if (u == ' ' || u == 0xF700 || u == 0xF701) return open_popup(self, false);
        send_above<void>(NSControl, self, name, e);
    });
    c.on("performKeyEquivalent:", [](PopUp*, SEL, Event*) { return false; });
    static constexpr auto size = [](PopUp* p) -> Size {
        f64 w = 0;
        for (u64 i = 0; i < items_of(p->list); ++i) w = most(w, label_width(name_of_item(item_at(p->list, i)), font_of(p)));
        return { ceil(w) + 52, 32 };
    };
    c.on("fittingSize", [](PopUp* self, SEL) -> Size { return size(self); });
    c.on("intrinsicContentSize", [](PopUp* self, SEL) -> Size { return size(self); });
    c.on("menu", [](PopUp* self, SEL) -> id { return self->list; });
    c.on("setMenu:", [](PopUp* self, SEL, id v) {
        assign(self->list, v);
        choose_item(self, items_of(self->list) ? 0 : -1);
    });
    static constexpr auto add = [](PopUp* p, Str* title, u64 at) {
        const Item* now = p->chosen >= 0 ? item_at(p->list, static_cast<u64>(p->chosen)) : nullptr;
        for (u64 i = 0; i < items_of(p->list); ++i)
            if (same(name_of_item(item_at(p->list, i)), title)) {
                send<void>(p->list, SEL_("removeItemAtIndex:"), static_cast<i64>(i));
                break;
            }
        Item* i = new_item(title, nullptr, text(""));
        send<void>(p->list, SEL_("insertItem:atIndex:"), i, static_cast<i64>(least<u64>(at, items_of(p->list))));
        i64 still = 0;
        for (u64 k = 0; now && k < items_of(p->list); ++k)
            if (item_at(p->list, k) == now) still = static_cast<i64>(k);
        if (still != p->chosen) choose_item(p, still);
        spoil(p);
    };
    c.on("addItemWithTitle:", [](PopUp* self, SEL, Str* s) { add(self, s, ~0ull); });
    c.on("insertItemWithTitle:atIndex:", [](PopUp* self, SEL, Str* s, i64 at) { add(self, s, static_cast<u64>(at)); });
    c.on("addItemsWithTitles:", [](PopUp* self, SEL, Array* all) {
        for (u64 i = 0; i < all->count; ++i) add(self, static_cast<Str*>(all->at[i]), ~0ull);
    });
    static constexpr auto drop = [](PopUp* p, i64 at) {
        if (at < 0) return;
        send<void>(p->list, SEL_("removeItemAtIndex:"), at);
        choose_item(p, p->chosen > at ? p->chosen - 1 : p->chosen == at ? (items_of(p->list) ? 0 : -1) : p->chosen);
    };
    c.on("removeAllItems", [](PopUp* self, SEL) {
        send<void>(self->list, SEL_("removeAllItems"));
        choose_item(self, -1);
    });
    c.on("removeItemAtIndex:", [](PopUp* self, SEL, i64 at) { drop(self, at); });
    c.on("removeItemWithTitle:", [](PopUp* self, SEL, id t) { drop(self, send<i64>(self->list, SEL_("indexOfItemWithTitle:"), t)); });
    c.on("numberOfItems", [](PopUp* self, SEL) -> i64 { return static_cast<i64>(items_of(self->list)); });
    c.on("itemArray", [](PopUp* self, SEL) -> id { return send(self->list, SEL_("itemArray")); });
    c.on("itemAtIndex:", [](PopUp* self, SEL, i64 at) -> id { return item_at(self->list, static_cast<u64>(at)); });
    c.on("itemWithTitle:", [](PopUp* self, SEL, id t) -> id { return send(self->list, SEL_("itemWithTitle:"), t); });
    c.on("itemTitleAtIndex:", [](PopUp* self, SEL, i64 at) -> id {
        const Item* i = item_at(self->list, static_cast<u64>(at));
        return i ? name_of_item(i) : nullptr;
    });
    c.on("itemTitles", [](PopUp* self, SEL) -> id {
        Array* a = later(new_list());
        for (u64 i = 0; i < items_of(self->list); ++i) put(a, name_of_item(item_at(self->list, i)));
        return a;
    });
    c.on("lastItem", [](PopUp* self, SEL) -> id { return item_at(self->list, items_of(self->list) - 1); });
    for (const char* n : { "indexOfItemWithTitle:", "indexOfItem:" }) c.on(n, [](PopUp* self, SEL name, id t) -> i64 { return send<i64>(self->list, name, t); });
    c.on("indexOfItemWithTag:", [](PopUp* self, SEL name, i64 t) -> i64 { return send<i64>(self->list, name, t); });
    c.on("selectItemAtIndex:", [](PopUp* self, SEL, i64 at) { choose_item(self, at); });
    c.on("selectItemWithTitle:", [](PopUp* self, SEL, id t) { choose_item(self, send<i64>(self->list, SEL_("indexOfItemWithTitle:"), t)); });
    c.on("selectItem:", [](PopUp* self, SEL, id i) { choose_item(self, i ? send<i64>(self->list, SEL_("indexOfItem:"), i) : -1); });
    c.on("selectItemWithTag:", [](PopUp* self, SEL, i64 tag) {
        const i64 at = send<i64>(self->list, SEL_("indexOfItemWithTag:"), tag);
        if (at >= 0) choose_item(self, at);
        return at >= 0;
    });
    c.on("selectedItem", [](PopUp* self, SEL) -> id { return chosen_item(self); });
    c.on("indexOfSelectedItem", [](PopUp* self, SEL) -> i64 { return self->chosen; });
    c.on("titleOfSelectedItem", [](PopUp* self, SEL) -> id { return chosen_item(self) ? name_of_item(chosen_item(self)) : nullptr; });
    c.on("selectedTag", [](PopUp* self, SEL) -> i64 { return chosen_item(self) ? chosen_item(self)->tag : -1; });
    c.on("title", [](PopUp* self, SEL) -> id { return chosen_item(self) ? name_of_item(chosen_item(self)) : text(""); });
    c.on("setTitle:", [](PopUp* self, SEL, Str* s) {
        if (self->pulls) return add(self, s, 0);
        const i64 at = send<i64>(self->list, SEL_("indexOfItemWithTitle:"), s);
        if (at < 0) add(self, s, ~0ull);
        choose_item(self, at < 0 ? static_cast<i64>(items_of(self->list)) - 1 : at);
    });
    c.on("integerValue", [](PopUp* self, SEL) -> i64 { return self->chosen; });
    c.on("stringValue", [](PopUp* self, SEL) -> id { return send(self, SEL_("title")); });
    c.on("pullsDown", [](PopUp* self, SEL) { return self->pulls; });
    c.on("setPullsDown:", [](PopUp* self, SEL, bool v) { self->pulls = v; });
    c.on("autoenablesItems", [](PopUp* self, SEL) { return !self->list->by_hand; });
    c.on("setAutoenablesItems:", [](PopUp* self, SEL, bool v) { self->list->by_hand = !v; });
    c.on("synchronizeTitleAndSelectedItem", [](PopUp* self, SEL) { spoil(self); });
    for (const char* n : { "setPreferredEdge:", "setArrowPosition:", "setUsesItemFromMenu:" }) c.on(n, [](PopUp*, SEL, u64) {});
}

inline bool has_title(const Box* b) { return b->title_place != 0 && b->title && b->title->count && b->type != 2 && b->type != 4; }
inline void place_inside(Box* b) {
    const f64 top = has_title(b) ? 18 : 0, edge = b->type == 4 ? (b->clear ? 0 : b->edge_width) : 2;
    if (b->inside) send<void>(b->inside, SEL_("setFrame:"), Rect{ edge + b->margins.w, edge + b->margins.h, most(b->bounds.w - 2 * (edge + b->margins.w), 0.0), most(b->bounds.h - 2 * (edge + b->margins.h) - top, 0.0) });
}
MACH_FILL(NSBox) {
    c.gone([](Box* b) {
        release(b->title);
        release(b->fill);
        release(b->edge);
        release(b->font);
    });
    c.on("initWithFrame:", [](Box* self, SEL, Rect r) -> id {
        self = static_cast<Box*>(send_above(NSBox, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->title = keep(text("Title"));
        self->title_place = 2;
        self->edge_width = 1;
        self->margins = { 5, 5 };
        View* v = static_cast<View*>(send(send(NSView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
        self->inside = v;
        add_view(self, v, 0);
        release(v);
        place_inside(self);
        return self;
    });
    c.on("resizeSubviewsWithOldSize:", [](Box* self, SEL, Size) { place_inside(self); });
    c.on("drawRect:", [](Box* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect& b = self->bounds;
        if (self->type == 2) return fill_box(g, b.w > b.h ? Rect{ 0, floor(b.h / 2), b.w, 1 } : Rect{ floor(b.w / 2), 0, 1, b.h }, draw::colour(look::LINE));
        if (self->type == 4) {
            if (self->fill) fill_round(g, b, self->radius, self->fill->c);
            if (!self->clear && self->edge_width > 0) ring_round(g, b, self->radius, self->edge_width, self->edge ? self->edge->c : draw::colour(look::LINE));
            return;
        }
        const Rect r{ 0, 0, b.w, b.h - (has_title(self) ? 18 : 0) };
        fill_round(g, r, 6, self->fill ? self->fill->c : Colour{ 0, 0, 0, 0.025f });
        ring_round(g, r, 6, 1, draw::colour(look::SOFT));
        if (has_title(self)) draw_label(self->title, { 8, b.h - 17, b.w - 16, 16 }, self->font ? self->font : system_font(11), draw::colour(look::QUIET));
    });
    c.on("contentView", [](Box* self, SEL) -> id { return self->inside; });
    c.on("setContentView:", [](Box* self, SEL, View* v) {
        if (v == self->inside) return;
        if (self->inside) send<void>(self->inside, SEL_("removeFromSuperview"));
        self->inside = v;
        if (v) add_view(self, v, 0);
        place_inside(self);
    });
    c.on("addSubview:", [](Box* self, SEL name, View* v) {
        if (self->inside && v != self->inside) return send<void>(self->inside, name, v);
        send_above<void>(NSBox, self, name, v);
    });
    c.on("title", [](Box* self, SEL) -> id { return self->title; });
    c.on("setTitle:", [](Box* self, SEL, id v) {
        assign(self->title, v);
        place_inside(self);
        spoil(self);
    });
    c.on("setTitleFont:", [](Box* self, SEL, id v) { assign(self->font, v); });
    c.on("titlePosition", [](Box* self, SEL) -> i64 { return self->title_place; });
    c.on("setTitlePosition:", [](Box* self, SEL, i64 v) {
        self->title_place = v;
        place_inside(self);
        spoil(self);
    });
    c.on("boxType", [](Box* self, SEL) -> i64 { return self->type; });
    c.on("setBoxType:", [](Box* self, SEL, i64 v) {
        self->type = v;
        place_inside(self);
        spoil(self);
    });
    c.on("fillColor", [](Box* self, SEL) -> id { return self->fill; });
    c.on("borderColor", [](Box* self, SEL) -> id { return self->edge; });
    c.on("cornerRadius", [](Box* self, SEL) -> f64 { return self->radius; });
    c.on("setFillColor:", [](Box* self, SEL, id v) {
        assign(self->fill, v);
        spoil(self);
    });
    c.on("setBorderColor:", [](Box* self, SEL, id v) {
        assign(self->edge, v);
        spoil(self);
    });
    c.on("setBorderWidth:", [](Box* self, SEL, f64 v) {
        self->edge_width = v;
        spoil(self);
    });
    c.on("setCornerRadius:", [](Box* self, SEL, f64 v) {
        self->radius = v;
        spoil(self);
    });
    c.on("setBorderType:", [](Box* self, SEL, u64 v) { self->clear = v == 0; });
    c.on("setTransparent:", [](Box* self, SEL, bool v) { self->clear = v; });
    c.on("contentViewMargins", [](Box* self, SEL) -> Size { return self->margins; });
    c.on("setContentViewMargins:", [](Box* self, SEL, Size s) {
        self->margins = s;
        place_inside(self);
    });
    c.on("setFrameFromContentFrame:", [](Box* self, SEL, Rect r) { send<void>(self, SEL_("setFrame:"), Rect{ r.x - 7, r.y - 7, r.w + 14, r.h + 14 + (has_title(self) ? 18 : 0) }); });
}

MACH_FILL(NSImageView) {
    c.gone([](ImageView* v) {
        release(v->image);
        release(v->tint);
    });
    c.at("imageViewWithImage:", [](Class k, SEL, Picture* p) -> id {
        ImageView* v = static_cast<ImageView*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{ 0, 0, p->size.w, p->size.h })));
        assign(v->image, p);
        return v;
    });
    c.on("drawRect:", [](ImageView* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect& b = self->bounds;
        if (self->frame_style) ring_round(g, b, 3, 1, draw::colour(look::LINE));
        Picture* p = self->image;
        if (!p || p->size.w <= 0 || p->size.h <= 0) return;
        Size s = p->size;
        const f64 kx = b.w / s.w, ky = b.h / s.h, k = least(kx, ky);
        if (self->scaling == 1) s = { b.w, b.h };
        else if (self->scaling == 3 || (self->scaling == 0 && k < 1)) s = { s.w * k, s.h * k };
        const i64 a = self->place;
        const bool top = a == 1 || a == 2 || a == 3, low = a == 5 || a == 6 || a == 7, left = a == 2 || a == 4 || a == 6, right = a == 3 || a == 7 || a == 8;
        draw_picture(g, p, { left ? 0 : right ? b.w - s.w : floor((b.w - s.w) / 2), top ? b.h - s.h : low ? 0 : floor((b.h - s.h) / 2), s.w, s.h }, {}, 1, draw::Blend::Normal, false);
    });
    c.on("intrinsicContentSize", [](ImageView* self, SEL) -> Size { return self->image ? self->image->size : Size{ -1, -1 }; });
    c.on("image", [](ImageView* self, SEL) -> id { return self->image; });
    c.on("setImage:", [](ImageView* self, SEL, id v) {
        assign(self->image, v);
        spoil(self);
    });
    c.on("imageScaling", [](ImageView* self, SEL) -> i64 { return self->scaling; });
    c.on("setImageScaling:", [](ImageView* self, SEL, i64 v) {
        self->scaling = v;
        spoil(self);
    });
    c.on("setImageAlignment:", [](ImageView* self, SEL, i64 v) {
        self->place = v;
        spoil(self);
    });
    c.on("setImageFrameStyle:", [](ImageView* self, SEL, i64 v) { self->frame_style = v; });
    for (const char* n : { "setEditable:", "setAnimates:", "setAllowsCutCopyPaste:", "setContentTintColor:" }) c.on(n, [](ImageView*, SEL, u64) {});
}

MACH_FILL(NSSegmentedControl) {
    c.gone([](Segments* s) {
        for (const Segment& p : s->parts) {
            release(p.name);
            release(p.image);
        }
        s->parts.drop();
    });
    static constexpr auto count = [](Segments* s, i64 n) {
        while (static_cast<i64>(s->parts.count) < n) s->parts.push({ nullptr, nullptr, 0, false, false });
        while (static_cast<i64>(s->parts.count) > n) {
            Segment& p = s->parts.last();
            release(p.name);
            release(p.image);
            s->parts.remove(s->parts.count - 1);
        }
        if (s->chosen >= n) s->chosen = -1;
        spoil(s);
    };
    c.at("segmentedControlWithLabels:trackingMode:target:action:", [](Class k, SEL, Array* names, i64 mode, id target, SEL action) -> id {
        Segments* s = static_cast<Segments*>(autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{})));
        count(s, static_cast<i64>(names->count));
        for (u64 i = 0; i < names->count; ++i) s->parts[i].name = static_cast<Str*>(retain(names->at[i]));
        s->mode = mode;
        s->target = target;
        s->action = action;
        send<void>(s, SEL_("sizeToFit"));
        return s;
    });
    c.on("initWithFrame:", [](Segments* self, SEL, Rect r) -> id {
        self = static_cast<Segments*>(send_above(NSSegmentedControl, self, SEL_("initWithFrame:"), r));
        if (self) self->chosen = self->hot = -1;
        return self;
    });
    c.on("isFlipped", [](Segments*, SEL) { return true; });
    static constexpr auto wide = [](Segments* s, u64 i) {
        const Segment& p = s->parts[i];
        if (p.wide > 0) return p.wide;
        f64 all = 0, fixed = 0;
        const auto own = [s](const Segment& q) { return (q.name ? label_width(q.name, font_of(s)) : 0) + (q.image ? q.image->size.w : 0) + 20; };
        for (const Segment& q : s->parts) {
            if (q.wide > 0) fixed += q.wide;
            else all += own(q);
        }
        const f64 room = s->bounds.w - 4 - fixed;
        return all > 0 && room > 0 ? own(p) * room / all : own(p);
    };
    c.on("fittingSize", [](Segments* self, SEL) -> Size {
        f64 w = 4;
        for (const Segment& q : self->parts) w += q.wide > 0 ? q.wide : ceil((q.name ? label_width(q.name, font_of(self)) : 0) + (q.image ? q.image->size.w : 0)) + 20;
        return { w, 24 };
    });
    c.on("drawRect:", [](Segments* self, SEL, Rect) {
        Context* g = now_drawing();
        const Rect box{ 0, floor((self->bounds.h - 24) / 2), self->bounds.w, 24 };
        fill_round(g, box, 6, draw::colour(look::SOFT));
        f64 x = 2;
        for (u64 i = 0; i < self->parts.count; ++i) {
            const Segment& p = self->parts[i];
            const f64 w = wide(self, i);
            const bool on = self->mode == 1 ? p.on : self->chosen == static_cast<i64>(i);
            const Rect r{ x, box.y + 2, w, 20 };
            if (on || self->hot == static_cast<i64>(i)) {
                fill_round(g, r, 5, draw::colour(on ? look::PAPER : look::PRESSED));
                if (on) ring_round(g, r, 5, 1, draw::colour(look::LINE));
            }
            const bool off = self->off || p.off;
            if (p.image) draw_picture(g, p.image, { r.x + (p.name ? 6 : (r.w - p.image->size.w) / 2), r.y + (r.h - p.image->size.h) / 2, p.image->size.w, p.image->size.h }, {}, off ? 0.4 : 1, draw::Blend::Normal, true);
            if (p.name) draw_label(p.name, { r.x + (p.image ? p.image->size.w + 6 : 0), r.y, r.w - (p.image ? p.image->size.w + 6 : 0), r.h }, font_of(self), draw::colour(off ? look::FAINT : look::INK), 2);
            x += w;
        }
    });
    static constexpr auto at_point = [](Segments* s, f64 px) -> i64 {
        f64 x = 2;
        for (u64 i = 0; i < s->parts.count; ++i) {
            const f64 w = wide(s, i);
            if (px >= x && px < x + w) return s->parts[i].off ? -1 : static_cast<i64>(i);
            x += w;
        }
        return -1;
    };
    c.on("mouseDown:", [](Segments* self, SEL, Event* e) {
        if (self->off) return;
        self->hot = at_point(self, point_in(self, e).x);
        spoil(self);
    });
    c.on("mouseUp:", [](Segments* self, SEL, Event* e) {
        const i64 at = self->hot;
        self->hot = -1;
        spoil(self);
        if (at < 0 || at_point(self, point_in(self, e).x) != at) return;
        if (self->mode == 1) self->parts[static_cast<u64>(at)].on = !self->parts[static_cast<u64>(at)].on;
        self->chosen = at;
        (void)control_act(self);
        if (self->mode == 2) self->chosen = -1;
    });
    c.on("segmentCount", [](Segments* self, SEL) -> i64 { return static_cast<i64>(self->parts.count); });
    c.on("setSegmentCount:", [](Segments* self, SEL, i64 n) { count(self, n); });
    c.on("selectedSegment", [](Segments* self, SEL) -> i64 { return self->chosen; });
    c.on("indexOfSelectedItem", [](Segments* self, SEL) -> i64 { return self->chosen; });
    c.on("setSelectedSegment:", [](Segments* self, SEL, i64 v) {
        self->chosen = v;
        spoil(self);
    });
    static constexpr auto part = [](Segments* s, i64 i) -> Segment& {
        if (i < 0 || i >= static_cast<i64>(s->parts.count)) raise("NSRangeException", "Segment index out of range");
        return s->parts[static_cast<u64>(i)];
    };
    c.on("labelForSegment:", [](Segments* self, SEL, i64 i) -> id { return part(self, i).name; });
    c.on("setLabel:forSegment:", [](Segments* self, SEL, id v, i64 i) {
        assign(part(self, i).name, v);
        spoil(self);
    });
    c.on("setImage:forSegment:", [](Segments* self, SEL, id v, i64 i) { assign(part(self, i).image, v); });
    c.on("setWidth:forSegment:", [](Segments* self, SEL, f64 v, i64 i) { part(self, i).wide = v; });
    c.on("widthForSegment:", [](Segments* self, SEL, i64 i) -> f64 { return part(self, i).wide; });
    c.on("isEnabledForSegment:", [](Segments* self, SEL, i64 i) { return !part(self, i).off; });
    c.on("setEnabled:forSegment:", [](Segments* self, SEL, bool v, i64 i) {
        part(self, i).off = !v;
        spoil(self);
    });
    c.on("isSelectedForSegment:", [](Segments* self, SEL, i64 i) { return self->mode == 1 ? part(self, i).on : self->chosen == i; });
    c.on("setSelected:forSegment:", [](Segments* self, SEL, bool v, i64 i) {
        part(self, i).on = v;
        if (v) self->chosen = i;
        else if (self->chosen == i) self->chosen = -1;
        spoil(self);
    });
    c.on("setTrackingMode:", [](Segments* self, SEL, i64 v) { self->mode = v; });
    for (const char* n : { "setSegmentStyle:", "setSegmentDistribution:" }) c.on(n, [](Segments*, SEL, u64) {});
}

/// Scrolling: a window onto a larger view, with bars that show where one is.
constexpr f64 BAR = 12;
inline Point held_point(const Clip* c, Point p) {
    const View* d = c->document;
    if (!d) return { 0, 0 };
    const f64 far_x = d->frame.x + d->frame.w - c->bounds.w, far_y = d->frame.y + d->frame.h - c->bounds.h;
    p.x = most(least(p.x, far_x), d->frame.x);
    if (flipped(const_cast<Clip*>(c)) || d->frame.h > c->bounds.h) p.y = most(least(p.y, far_y), d->frame.y);
    else p.y = far_y;
    return p;
}
inline void reflect(Scroll* s);
MACH_FILL(NSClipView) {
    c.gone([](Clip* v) { release(v->back); });
    c.on("isFlipped", [](Clip* self, SEL) { return self->document && flipped(self->document); });
    c.on("documentView", [](Clip* self, SEL) -> id { return self->document; });
    c.on("setDocumentView:", [](Clip* self, SEL, View* v) {
        if (v == self->document) return;
        if (self->document) {
            send<void>(center(), SEL_("removeObserver:name:object:"), self, text("NSViewFrameDidChangeNotification"), self->document);
            send<void>(self->document, SEL_("removeFromSuperview"));
        }
        self->document = v;
        if (!v) return;
        add_view(self, v, ~0ull);
        send<void>(center(), SEL_("addObserver:selector:name:object:"), self, SEL_("documentChanged:"), text("NSViewFrameDidChangeNotification"), v);
        const Point p = held_point(self, { v->frame.x, flipped(v) ? v->frame.y : v->frame.y + v->frame.h });
        send<void>(self, SEL_("setBoundsOrigin:"), p);
    });
    c.on("viewWillMoveToSuperview:", [](Clip* self, SEL, id to) {
        if (!to) send<void>(center(), SEL_("removeObserver:"), self);
    });
    c.on("willRemoveSubview:", [](Clip* self, SEL, View* v) {
        if (v == self->document) self->document = nullptr;
    });
    c.on("documentChanged:", [](Clip* self, SEL, id) {
        const Point p = held_point(self, { self->bounds.x, self->bounds.y });
        send<void>(self, SEL_("setBoundsOrigin:"), p);
        if (is_a(self->above, NSScrollView)) reflect(static_cast<Scroll*>(self->above));
    });
    c.on("scrollToPoint:", [](Clip* self, SEL, Point p) { send<void>(self, SEL_("setBoundsOrigin:"), held_point(self, p)); });
    c.on("constrainScrollPoint:", [](Clip* self, SEL, Point p) -> Point { return held_point(self, p); });
    c.on("documentRect", [](Clip* self, SEL) -> Rect { return self->document ? self->document->frame : Rect{}; });
    c.on("documentVisibleRect", [](Clip* self, SEL) -> Rect { return self->document ? common(placed(self->document).back().on(self->bounds), self->document->bounds) : Rect{}; });
    c.on("drawsBackground", [](Clip* self, SEL) { return !self->clear; });
    c.on("setDrawsBackground:", [](Clip* self, SEL, bool v) { self->clear = !v; });
    c.on("setBackgroundColor:", [](Clip* self, SEL, id v) {
        assign(self->back, v);
        spoil(self);
    });
    c.on("backgroundColor", [](Clip* self, SEL) -> id { return self->back ? self->back : paint(look::PAPER); });
    c.on("drawRect:", [](Clip* self, SEL, Rect r) {
        if (!self->clear) fill_box(now_drawing(), r, self->back ? self->back->c : draw::colour(look::PAPER));
    });
    c.on("setCopiesOnScroll:", [](Clip*, SEL, bool) {});
}
inline Rect knob_of(const Scroller* s) {
    const bool up = s->bounds.h > s->bounds.w;
    const f64 all = (up ? s->bounds.h : s->bounds.w) - 4, size = most(all * s->part, 24.0), at = 2 + (all - size) * s->now;
    const f64 thin = s->over || s->drags ? 8 : 6;
    return up ? Rect{ s->bounds.w - thin - 2, at, thin, size } : Rect{ at, s->bounds.h - thin - 2, size, thin };
}
MACH_FILL(NSScroller) {
    c.at("scrollerWidth", [](Class, SEL) -> f64 { return BAR; });
    c.at("scrollerWidthForControlSize:scrollerStyle:", [](Class, SEL, u64, i64) -> f64 { return BAR; });
    c.at("preferredScrollerStyle", [](Class, SEL) -> i64 { return 0; });
    c.on("isFlipped", [](Scroller*, SEL) { return true; });
    c.on("drawRect:", [](Scroller* self, SEL, Rect) {
        if (self->part >= 1 || self->off) return;
        const Rect k = knob_of(self);
        fill_round(now_drawing(), k, least(k.w, k.h) / 2, draw::colour(self->drags ? look::QUIET : self->over ? look::FAINT : look::LINE));
    });
    c.on("doubleValue", [](Scroller* self, SEL) -> f64 { return self->now; });
    c.on("floatValue", [](Scroller* self, SEL) -> f32 { return static_cast<f32>(self->now); });
    c.on("setDoubleValue:", [](Scroller* self, SEL, f64 v) {
        self->now = clamp(v, 0, 1);
        spoil(self);
    });
    c.on("knobProportion", [](Scroller* self, SEL) -> f64 { return self->part; });
    c.on("setKnobProportion:", [](Scroller* self, SEL, f64 v) {
        self->part = clamp(v, 0, 1);
        spoil(self);
    });
    c.on("hitPart", [](Scroller*, SEL) -> u64 { return 2; });
    static constexpr auto drag = [](Scroller* s, Event* e) {
        if (s->part >= 1) return;
        const bool up = s->bounds.h > s->bounds.w;
        const Point p = point_in(s, e);
        const f64 at = up ? p.y : p.x;
        const Rect k = knob_of(s);
        const f64 start = up ? k.y : k.x, size = up ? k.h : k.w, all = (up ? s->bounds.h : s->bounds.w) - 4;
        if (e->type == LEFT_DOWN) {
            s->held = at >= start && at < start + size ? at - start : size / 2;
            s->drags = true;
        }
        if (all > size) s->now = clamp((at - s->held - 2) / (all - size), 0, 1);
        spoil(s);
        (void)control_act(s);
    };
    for (const char* n : { "mouseDown:", "mouseDragged:" }) c.on(n, [](Scroller* self, SEL, Event* e) { drag(self, e); });
    c.on("mouseUp:", [](Scroller* self, SEL, Event*) {
        self->drags = false;
        spoil(self);
    });
    c.on("mouseEntered:", [](Scroller* self, SEL, Event*) {
        self->over = true;
        spoil(self);
    });
    c.on("mouseExited:", [](Scroller* self, SEL, Event*) {
        self->over = false;
        spoil(self);
    });
    c.on("updateTrackingAreas", [](Scroller* self, SEL) {
        if (self->tracks.count) return;
        Tracking* t = make<Tracking>(NSTrackingArea);
        t->how = 0x281;
        t->owner = self;
        self->tracks.push(t);
    });
    for (const char* n : { "setScrollerStyle:", "setKnobStyle:" }) c.on(n, [](Scroller*, SEL, u64) {});
}
inline void tile(Scroll* s) {
    const f64 edge = s->edge ? 1 : 0, head = s->head ? s->head->frame.h : 0;
    const View* d = s->clip->document;
    Rect in{ edge, edge + head, s->bounds.w - 2 * edge, s->bounds.h - 2 * edge - head };
    const bool turned = flipped(s);
    if (!turned) in.y = edge;
    const bool down = s->wants_down && (!s->hides || (d && d->frame.h > in.h + 0.5)), across = s->wants_across && (!s->hides || (d && d->frame.w > in.w + 0.5));
    if (s->down) {
        s->down->hidden = !down;
        send<void>(s->down, SEL_("setFrame:"), Rect{ in.x + in.w - BAR, in.y + (across && !turned ? BAR : 0), BAR, in.h - (across ? BAR : 0) });
    }
    if (s->across) {
        s->across->hidden = !across;
        send<void>(s->across, SEL_("setFrame:"), Rect{ in.x, turned ? in.y + in.h - BAR : in.y, in.w - (down ? BAR : 0), BAR });
    }
    Rect room = in;
    if (down) room.w -= BAR;
    if (across) {
        room.h -= BAR;
        if (!turned) room.y += BAR;
    }
    send<void>(s->clip, SEL_("setFrame:"), room);
    if (s->head) send<void>(s->head, SEL_("setFrame:"), Rect{ in.x, turned ? edge : s->bounds.h - edge - head, in.w, head });
    spoil(s);
}
inline void reflect(Scroll* s) {
    const View* d = s->clip->document;
    if (!d) return;
    static constinit bool busy = false;
    if (!busy && s->hides) {
        busy = true;
        tile(s);
        busy = false;
    }
    const Rect& b = s->clip->bounds;
    const bool turned = flipped(s->clip);
    if (s->down) {
        const f64 room = d->frame.h - b.h, at = b.y - d->frame.y;
        s->down->part = d->frame.h > 0 ? clamp(b.h / d->frame.h, 0, 1) : 1;
        s->down->now = room > 0 ? clamp(turned ? at / room : 1 - at / room, 0, 1) : 0;
        spoil(s->down);
    }
    if (s->across) {
        const f64 room = d->frame.w - b.w;
        s->across->part = d->frame.w > 0 ? clamp(b.w / d->frame.w, 0, 1) : 1;
        s->across->now = room > 0 ? clamp((b.x - d->frame.x) / room, 0, 1) : 0;
        spoil(s->across);
    }
    if (s->head && s->head->under && s->head->bounds.x != b.x) {
        s->head->bounds.x = b.x;
        spoil(s->head);
    }
}
inline void scroll_to(Scroll* s, Point p) {
    send<void>(s->clip, SEL_("scrollToPoint:"), p);
    reflect(s);
}
MACH_FILL(NSScrollView) {
    c.gone([](Scroll* s) { release(s->back); });
    c.on("initWithFrame:", [](Scroll* self, SEL, Rect r) -> id {
        self = static_cast<Scroll*>(send_above(NSScrollView, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->step = 20;
        self->clip = static_cast<Clip*>(send(send(NSClipView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
        add_view(self, self->clip, 0);
        release(self->clip);
        tile(self);
        return self;
    });
    c.on("isFlipped", [](Scroll*, SEL) { return true; });
    c.on("resizeSubviewsWithOldSize:", [](Scroll* self, SEL, Size) {
        if (!self->clip) return;
        tile(self);
        scroll_to(self, { self->clip->bounds.x, self->clip->bounds.y });
    });
    c.on("tile", [](Scroll* self, SEL) { tile(self); });
    c.on("drawRect:", [](Scroll* self, SEL, Rect) {
        Context* g = now_drawing();
        if (!self->clear) fill_box(g, self->bounds, self->back ? self->back->c : self->clip && self->clip->back ? self->clip->back->c : draw::colour(look::PAPER));
        if (self->edge) ring_round(g, self->bounds, 0, 1, draw::colour(look::LINE));
    });
    c.on("contentView", [](Scroll* self, SEL) -> id { return self->clip; });
    c.on("setContentView:", [](Scroll* self, SEL, Clip* v) {
        send<void>(self->clip, SEL_("removeFromSuperview"));
        self->clip = v;
        add_view(self, v, 0);
        tile(self);
    });
    c.on("documentView", [](Scroll* self, SEL) -> id { return self->clip->document; });
    c.on("setDocumentView:", [](Scroll* self, SEL, id v) {
        send<void>(self->clip, SEL_("setDocumentView:"), v);
        if (answers(v, SEL_("headerView")) && send(v, SEL_("headerView"))) {
            View* h = static_cast<View*>(send(v, SEL_("headerView")));
            self->head = h;
            add_view(self, h, ~0ull);
        }
        tile(self);
        reflect(self);
        if (v && answers(v, SEL_("sizeLastColumnToFit"))) send<void>(v, SEL_("noteScrollSize"));
    });
    c.on("documentVisibleRect", [](Scroll* self, SEL) -> Rect { return send<Rect>(self->clip, SEL_("documentVisibleRect")); });
    c.on("contentSize", [](Scroll* self, SEL) -> Size { return { self->clip->frame.w, self->clip->frame.h }; });
    c.on("reflectScrolledClipView:", [](Scroll* self, SEL, id) { reflect(self); });
    static constexpr auto bar = [](Scroll* s, Scroller*& b, bool& wants, bool on, SEL does) {
        wants = on;
        if (on && !b) {
            b = static_cast<Scroller*>(send(send(NSScroller, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
            b->target = s;
            b->action = does;
            b->part = 1;
            add_view(s, b, ~0ull);
            release(b);
        }
        tile(s);
        reflect(s);
    };
    c.on("hasVerticalScroller", [](Scroll* self, SEL) { return self->wants_down; });
    c.on("setHasVerticalScroller:", [](Scroll* self, SEL, bool v) { bar(self, self->down, self->wants_down, v, SEL_("moveDownBar:")); });
    c.on("hasHorizontalScroller", [](Scroll* self, SEL) { return self->wants_across; });
    c.on("setHasHorizontalScroller:", [](Scroll* self, SEL, bool v) { bar(self, self->across, self->wants_across, v, SEL_("moveAcrossBar:")); });
    c.on("verticalScroller", [](Scroll* self, SEL) -> id { return self->down; });
    c.on("horizontalScroller", [](Scroll* self, SEL) -> id { return self->across; });
    c.on("moveDownBar:", [](Scroll* self, SEL, Scroller* b) {
        const View* d = self->clip->document;
        if (!d) return;
        const f64 room = d->frame.h - self->clip->bounds.h;
        scroll_to(self, { self->clip->bounds.x, d->frame.y + room * (flipped(self->clip) ? b->now : 1 - b->now) });
    });
    c.on("moveAcrossBar:", [](Scroll* self, SEL, Scroller* b) {
        const View* d = self->clip->document;
        if (d) scroll_to(self, { d->frame.x + (d->frame.w - self->clip->bounds.w) * b->now, self->clip->bounds.y });
    });
    c.on("autohidesScrollers", [](Scroll* self, SEL) { return self->hides; });
    c.on("setAutohidesScrollers:", [](Scroll* self, SEL, bool v) {
        self->hides = v;
        tile(self);
    });
    c.on("borderType", [](Scroll* self, SEL) -> i64 { return self->edge; });
    c.on("setBorderType:", [](Scroll* self, SEL, i64 v) {
        self->edge = v;
        tile(self);
    });
    c.on("scrollWheel:", [](Scroll* self, SEL name, Event* e) {
        const View* d = self->clip->document;
        const bool room = d && (d->frame.h > self->clip->bounds.h || d->frame.w > self->clip->bounds.w);
        if (!room) {
            if (self->next) send<void>(self->next, name, e);
            return;
        }
        const f64 way = flipped(self->clip) ? -1 : 1;
        const bool side = e->flags & SHIFT;
        scroll_to(self, { self->clip->bounds.x - (side ? e->dy : e->dx), self->clip->bounds.y + (side ? 0 : way * e->dy) });
    });
    c.on("drawsBackground", [](Scroll* self, SEL) { return !self->clear; });
    c.on("setDrawsBackground:", [](Scroll* self, SEL, bool v) {
        self->clear = self->clip->clear = !v;
        spoil(self);
    });
    c.on("setBackgroundColor:", [](Scroll* self, SEL, id v) {
        assign(self->back, v);
        assign(self->clip->back, v);
        spoil(self);
    });
    for (const char* n : { "setLineScroll:", "setPageScroll:", "setVerticalLineScroll:", "setHorizontalLineScroll:", "setMagnification:", "setMinMagnification:", "setMaxMagnification:" }) c.on(n, [](Scroll*, SEL, f64) {});
    for (const char* n : { "setScrollerStyle:", "setScrollsDynamically:", "setHasVerticalRuler:", "setHasHorizontalRuler:", "setRulersVisible:", "setAllowsMagnification:", "setVerticalScrollElasticity:", "setHorizontalScrollElasticity:", "setUsesPredominantAxisScrolling:", "setFindBarPosition:", "setAutomaticallyAdjustsContentInsets:", "setVerticalScroller:", "setHorizontalScroller:" }) c.on(n, [](Scroll*, SEL, u64) {});
}

/// Rows and columns of views that keep their own size.
inline void lay_stack(Stack* s) {
    if (!s->row) return;
    f64 fixed = 0;
    u64 many = 0, loose = 0;
    const f64 room = s->upright ? s->bounds.h - s->edges[0] - s->edges[2] : s->bounds.w - s->edges[1] - s->edges[3];
    const f64 cross = s->upright ? s->bounds.w - s->edges[1] - s->edges[3] : s->bounds.h - s->edges[0] - s->edges[2];
    const auto size = [&](View* v) {
        const Size z = send<Size>(v, SEL_("intrinsicContentSize"));
        const f64 w = z.w >= 0 ? z.w : -1, h = z.h >= 0 ? z.h : v->frame.h;
        return Size{ w, h };
    };
    for (u64 i = 0; i < s->row->count; ++i) {
        View* v = static_cast<View*>(s->row->at[i]);
        if (v->hidden) continue;
        ++many;
        const Size z = size(v);
        const f64 along = s->upright ? z.h : z.w;
        if (along < 0) ++loose;
        else fixed += along;
    }
    if (!many) return;
    f64 gap = s->gap, left = room - fixed - gap * static_cast<f64>(many - 1);
    const f64 each = s->share == 1 ? (room - gap * static_cast<f64>(many - 1)) / static_cast<f64>(many) : loose ? most(left, 0.0) / static_cast<f64>(loose) : 0;
    if (!loose && s->share == 3 && many > 1) gap += most(left, 0.0) / static_cast<f64>(many - 1);
    f64 at = s->upright ? s->edges[0] : s->edges[1];
    for (u64 i = 0; i < s->row->count; ++i) {
        View* v = static_cast<View*>(s->row->at[i]);
        if (v->hidden) continue;
        const Size z = size(v);
        const f64 along = s->share == 1 ? each : (s->upright ? z.h : z.w) < 0 ? each : s->upright ? z.h : z.w;
        const f64 own = s->upright ? (z.w < 0 ? cross : least(z.w, cross)) : z.h;
        const bool fills = s->align == 7 || s->align == 8 || own < 0;
        const f64 over = fills ? cross : own;
        const f64 lead = fills ? 0 : s->align == 9 || s->align == 10 ? (cross - over) / 2 : s->align == 2 || s->align == 6 || s->align == 4 ? cross - over : 0;
        send<void>(v, SEL_("setFrame:"), s->upright ? Rect{ s->edges[1] + floor(lead), floor(at), over, along } : Rect{ floor(at), s->edges[0] + floor(lead), along, over });
        at += along + gap;
    }
}
MACH_FILL(NSStackView) {
    c.gone([](Stack* s) { release(s->row); });
    c.at("stackViewWithViews:", [](Class k, SEL, Array* views) -> id {
        const id s = autorelease(send(send(k, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
        for (u64 i = 0; i < views->count; ++i) send<void>(s, SEL_("addArrangedSubview:"), views->at[i]);
        return s;
    });
    c.on("initWithFrame:", [](Stack* self, SEL, Rect r) -> id {
        self = static_cast<Stack*>(send_above(NSStackView, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->row = new_list();
        self->gap = 8;
        self->align = 10;
        return self;
    });
    c.on("isFlipped", [](Stack*, SEL) { return true; });
    static constexpr auto again = [](Stack* s) { s->needs_layout = true; };
    c.on("addArrangedSubview:", [](Stack* self, SEL, View* v) {
        if (place_of(self->row, v, true) != NOT_FOUND) return;
        add_view(self, v, ~0ull);
        put(self->row, v);
        again(self);
    });
    c.on("insertArrangedSubview:atIndex:", [](Stack* self, SEL, View* v, i64 at) {
        add_view(self, v, ~0ull);
        put(self->row, least(static_cast<u64>(at), self->row->count), v);
        again(self);
    });
    c.on("removeArrangedSubview:", [](Stack* self, SEL, View* v) {
        if (const u64 at = place_of(self->row, v, true); at != NOT_FOUND) take_out(self->row, at);
        again(self);
    });
    c.on("willRemoveSubview:", [](Stack* self, SEL, View* v) {
        if (const u64 at = self->row ? place_of(self->row, v, true) : NOT_FOUND; at != NOT_FOUND) take_out(self->row, at);
        again(self);
    });
    for (const char* n : { "arrangedSubviews", "views" }) c.on(n, [](Stack* self, SEL) -> id { return later(new_array(self->row->at, self->row->count)); });
    c.on("addView:inGravity:", [](Stack* self, SEL, id v, i64) { send<void>(self, SEL_("addArrangedSubview:"), v); });
    c.on("orientation", [](Stack* self, SEL) -> i64 { return self->upright; });
    c.on("setOrientation:", [](Stack* self, SEL, i64 v) {
        self->upright = v;
        if (self->align == 10 && v) self->align = 9;
        again(self);
    });
    c.on("spacing", [](Stack* self, SEL) -> f64 { return self->gap; });
    c.on("setSpacing:", [](Stack* self, SEL, f64 v) {
        self->gap = v;
        again(self);
    });
    c.on("alignment", [](Stack* self, SEL) -> i64 { return self->align; });
    c.on("distribution", [](Stack* self, SEL) -> i64 { return self->share; });
    c.on("setAlignment:", [](Stack* self, SEL, i64 v) {
        self->align = v;
        again(self);
    });
    c.on("setDistribution:", [](Stack* self, SEL, i64 v) {
        self->share = v;
        again(self);
    });
    c.on("setEdgeInsets:", [](Stack* self, SEL, Edges e) {
        self->edges[0] = e.top;
        self->edges[1] = e.left;
        self->edges[2] = e.bottom;
        self->edges[3] = e.right;
        again(self);
    });
    c.on("resizeSubviewsWithOldSize:", [](Stack* self, SEL, Size) { lay_stack(self); });
    c.on("layout", [](Stack* self, SEL) { lay_stack(self); });
    c.on("intrinsicContentSize", [](Stack* self, SEL) -> Size {
        f64 along = 0, cross = 0;
        u64 many = 0;
        for (u64 i = 0; self->row && i < self->row->count; ++i) {
            View* v = static_cast<View*>(self->row->at[i]);
            if (v->hidden) continue;
            const Size z = send<Size>(v, SEL_("intrinsicContentSize"));
            const f64 w = z.w >= 0 ? z.w : v->frame.w, h = z.h >= 0 ? z.h : v->frame.h;
            along += self->upright ? h : w;
            cross = most(cross, self->upright ? w : h);
            ++many;
        }
        if (many) along += self->gap * static_cast<f64>(many - 1);
        return self->upright ? Size{ cross + self->edges[1] + self->edges[3], along + self->edges[0] + self->edges[2] } : Size{ along + self->edges[1] + self->edges[3], cross + self->edges[0] + self->edges[2] };
    });
}

MACH_FILL(NSTabViewItem) {
    c.gone([](Tab* t) {
        release(t->label);
        release(t->name);
        release(t->keeper);
        release(t->view);
    });
    c.at("tabViewItemWithViewController:", [](Class, SEL, ViewKeeper* k) -> id {
        Tab* t = later(make<Tab>(NSTabViewItem));
        assign(t->keeper, k);
        assign(t->view, send(k, SEL_("view")));
        assign(t->label, k->title);
        return t;
    });
    c.on("initWithIdentifier:", [](Tab* self, SEL, id v) -> id {
        self->name = retain(v);
        self->label = keep(text(""));
        self->view = static_cast<View*>(send(send(NSView, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithIdentifier:"), static_cast<id>(nullptr)); });
    c.on("label", [](Tab* self, SEL) -> id { return self->label; });
    c.on("setLabel:", [](Tab* self, SEL, id v) { assign(self->label, v); });
    c.on("identifier", [](Tab* self, SEL) -> id { return self->name; });
    c.on("setIdentifier:", [](Tab* self, SEL, id v) { assign(self->name, v); });
    c.on("view", [](Tab* self, SEL) -> id { return self->view; });
    c.on("setView:", [](Tab* self, SEL, id v) { assign(self->view, v); });
}
inline Rect tab_room(const Tabs* t) { return t->type == 6 || t->type == 4 || t->type == 5 ? t->bounds : Rect{ 0, 32, t->bounds.w, t->bounds.h - 32 }; }
inline f64 tab_wide(const Tab* t) { return ceil(label_width(t->label, system_font(13))) + 24; }
inline void show_tab(Tabs* t, i64 at) {
    const i64 n = static_cast<i64>(t->tabs->count);
    if (at >= n || at < 0) return;
    if (answers(t->delegate, SEL_("tabView:shouldSelectTabViewItem:")) && !send<bool>(t->delegate, SEL_("tabView:shouldSelectTabViewItem:"), t, t->tabs->at[at])) return;
    if (t->chosen >= 0 && t->chosen < n) send<void>(static_cast<Tab*>(t->tabs->at[t->chosen])->view, SEL_("removeFromSuperview"));
    t->chosen = at;
    Tab* now = static_cast<Tab*>(t->tabs->at[at]);
    if (now->view) {
        send<void>(now->view, SEL_("setFrame:"), tab_room(t));
        add_view(t, now->view, ~0ull);
    }
    spoil(t);
    if (answers(t->delegate, SEL_("tabView:didSelectTabViewItem:"))) send<void>(t->delegate, SEL_("tabView:didSelectTabViewItem:"), t, now);
}
MACH_FILL(NSTabView) {
    c.gone([](Tabs* t) { release(t->tabs); });
    c.on("initWithFrame:", [](Tabs* self, SEL, Rect r) -> id {
        self = static_cast<Tabs*>(send_above(NSTabView, self, SEL_("initWithFrame:"), r));
        if (!self) return nullptr;
        self->tabs = new_list();
        self->chosen = -1;
        return self;
    });
    c.on("isFlipped", [](Tabs*, SEL) { return true; });
    c.on("addTabViewItem:", [](Tabs* self, SEL, Tab* t) {
        put(self->tabs, t);
        if (self->chosen < 0) show_tab(self, 0);
        spoil(self);
    });
    c.on("insertTabViewItem:atIndex:", [](Tabs* self, SEL, Tab* t, i64 at) {
        put(self->tabs, static_cast<u64>(at), t);
        if (self->chosen >= at) ++self->chosen;
        if (self->chosen < 0) show_tab(self, 0);
        spoil(self);
    });
    c.on("removeTabViewItem:", [](Tabs* self, SEL, Tab* t) {
        const u64 at = place_of(self->tabs, t, true);
        if (at == NOT_FOUND) return;
        if (static_cast<i64>(at) == self->chosen) {
            send<void>(t->view, SEL_("removeFromSuperview"));
            self->chosen = -1;
        } else if (static_cast<i64>(at) < self->chosen) --self->chosen;
        take_out(self->tabs, at);
        if (self->chosen < 0) show_tab(self, 0);
        spoil(self);
    });
    c.on("tabViewItems", [](Tabs* self, SEL) -> id { return later(new_array(self->tabs->at, self->tabs->count)); });
    c.on("numberOfTabViewItems", [](Tabs* self, SEL) -> i64 { return static_cast<i64>(self->tabs->count); });
    c.on("tabViewItemAtIndex:", [](Tabs* self, SEL, i64 at) -> id { return item(self->tabs, static_cast<u64>(at)); });
    c.on("selectedTabViewItem", [](Tabs* self, SEL) -> id { return self->chosen >= 0 ? self->tabs->at[self->chosen] : nullptr; });
    c.on("indexOfTabViewItem:", [](Tabs* self, SEL, id t) -> i64 { return static_cast<i64>(place_of(self->tabs, t, true)); });
    c.on("selectTabViewItemAtIndex:", [](Tabs* self, SEL, i64 at) { show_tab(self, at); });
    c.on("selectTabViewItem:", [](Tabs* self, SEL, id t) { show_tab(self, static_cast<i64>(place_of(self->tabs, t, true))); });
    static constexpr auto named = [](const Tabs* t, id name) -> i64 {
        for (u64 i = 0; i < t->tabs->count; ++i)
            if (equal(static_cast<Tab*>(t->tabs->at[i])->name, name)) return static_cast<i64>(i);
        return static_cast<i64>(NOT_FOUND);
    };
    c.on("indexOfTabViewItemWithIdentifier:", [](Tabs* self, SEL, id name) -> i64 { return named(self, name); });
    c.on("selectTabViewItemWithIdentifier:", [](Tabs* self, SEL, id name) { show_tab(self, named(self, name)); });
    c.on("selectNextTabViewItem:", [](Tabs* self, SEL, id) { show_tab(self, self->chosen + 1); });
    c.on("selectPreviousTabViewItem:", [](Tabs* self, SEL, id) { show_tab(self, self->chosen - 1); });
    c.on("selectFirstTabViewItem:", [](Tabs* self, SEL, id) { show_tab(self, 0); });
    c.on("selectLastTabViewItem:", [](Tabs* self, SEL, id) { show_tab(self, static_cast<i64>(self->tabs->count) - 1); });
    c.on("delegate", [](Tabs* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](Tabs* self, SEL, id v) { self->delegate = v; });
    c.on("setTabViewType:", [](Tabs* self, SEL, i64 v) { self->type = v; });
    c.on("contentRect", [](Tabs* self, SEL) -> Rect { return tab_room(self); });
    c.on("resizeSubviewsWithOldSize:", [](Tabs* self, SEL, Size) {
        if (self->chosen >= 0) send<void>(static_cast<Tab*>(self->tabs->at[self->chosen])->view, SEL_("setFrame:"), tab_room(self));
    });
    c.on("drawRect:", [](Tabs* self, SEL, Rect) {
        if (tab_room(self).y == 0) return;
        Context* g = now_drawing();
        const Rect r = tab_room(self);
        fill_round(g, { 0, 12, r.w, self->bounds.h - 12 }, 6, Colour{ 0, 0, 0, 0.025f });
        ring_round(g, { 0, 12, r.w, self->bounds.h - 12 }, 6, 1, draw::colour(look::SOFT));
        f64 all = 4;
        for (u64 i = 0; i < self->tabs->count; ++i) all += tab_wide(static_cast<Tab*>(self->tabs->at[i]));
        f64 x = floor((r.w - all) / 2);
        fill_round(g, { x, 0, all, 24 }, 6, draw::colour(look::SOFT));
        x += 2;
        for (u64 i = 0; i < self->tabs->count; ++i) {
            const Tab* t = static_cast<Tab*>(self->tabs->at[i]);
            const f64 w = tab_wide(t);
            if (static_cast<i64>(i) == self->chosen) {
                fill_round(g, { x, 2, w, 20 }, 5, draw::colour(look::PAPER));
                ring_round(g, { x, 2, w, 20 }, 5, 1, draw::colour(look::LINE));
            }
            draw_label(t->label, { x, 2, w, 20 }, system_font(13), draw::colour(look::INK), 2);
            x += w;
        }
    });
    c.on("mouseDown:", [](Tabs* self, SEL, Event* e) {
        const Point p = point_in(self, e);
        if (p.y > 24 || tab_room(self).y == 0) return;
        f64 all = 4;
        for (u64 i = 0; i < self->tabs->count; ++i) all += tab_wide(static_cast<Tab*>(self->tabs->at[i]));
        f64 x = floor((self->bounds.w - all) / 2) + 2;
        for (u64 i = 0; i < self->tabs->count; ++i) {
            const f64 w = tab_wide(static_cast<Tab*>(self->tabs->at[i]));
            if (p.x >= x && p.x < x + w) return show_tab(self, static_cast<i64>(i));
            x += w;
        }
    });
}

inline f64 split_gap(const Split* s) { return s->thick == 2 ? 1 : 9; }
inline void lay_split(Split* s) {
    const u64 n = s->under ? s->under->count : 0;
    if (!n) return;
    const f64 room = (s->side_by_side ? s->bounds.w : s->bounds.h) - split_gap(s) * static_cast<f64>(n - 1);
    f64 all = 0;
    for (u64 i = 0; i < n; ++i) all += s->side_by_side ? static_cast<View*>(s->under->at[i])->frame.w : static_cast<View*>(s->under->at[i])->frame.h;
    f64 at = 0;
    for (u64 i = 0; i < n; ++i) {
        View* v = static_cast<View*>(s->under->at[i]);
        const f64 own = s->side_by_side ? v->frame.w : v->frame.h;
        const f64 size = i + 1 == n ? most((s->side_by_side ? s->bounds.w : s->bounds.h) - at, 0.0) : floor(all > 0 ? own * room / all : room / static_cast<f64>(n));
        send<void>(v, SEL_("setFrame:"), s->side_by_side ? Rect{ at, 0, size, s->bounds.h } : Rect{ 0, at, s->bounds.w, size });
        at += size + split_gap(s);
    }
    spoil(s);
}
MACH_FILL(NSSplitView) {
    c.on("isFlipped", [](Split*, SEL) { return true; });
    c.on("isVertical", [](Split* self, SEL) { return self->side_by_side; });
    c.on("setVertical:", [](Split* self, SEL, bool v) {
        self->side_by_side = v;
        lay_split(self);
    });
    c.on("setDividerStyle:", [](Split* self, SEL, i64 v) {
        self->thick = v;
        lay_split(self);
    });
    c.on("dividerThickness", [](Split* self, SEL) -> f64 { return split_gap(self); });
    c.on("setDelegate:", [](Split* self, SEL, id v) { self->delegate = v; });
    c.on("delegate", [](Split* self, SEL) -> id { return self->delegate; });
    c.on("adjustSubviews", [](Split* self, SEL) { lay_split(self); });
    c.on("resizeSubviewsWithOldSize:", [](Split* self, SEL, Size) { lay_split(self); });
    c.on("addArrangedSubview:", [](Split* self, SEL, id v) { send<void>(self, SEL_("addSubview:"), v); });
    c.on("didAddSubview:", [](Split* self, SEL, id) { lay_split(self); });
    c.on("drawRect:", [](Split* self, SEL, Rect) {
        Context* g = now_drawing();
        for (u64 i = 0; self->under && i + 1 < self->under->count; ++i) {
            const Rect& f = static_cast<View*>(self->under->at[i])->frame;
            const f64 t = split_gap(self), m = floor(t / 2);
            fill_box(g, self->side_by_side ? Rect{ f.x + f.w + m, 0, 1, self->bounds.h } : Rect{ 0, f.y + f.h + m, self->bounds.w, 1 }, draw::colour(look::LINE));
        }
    });
    static constexpr auto place = [](Split* s, u64 i, f64 to) {
        View *a = static_cast<View*>(s->under->at[i]), *b = static_cast<View*>(s->under->at[i + 1]);
        const f64 t = split_gap(s), low = s->side_by_side ? a->frame.x : a->frame.y, high = (s->side_by_side ? b->frame.x + b->frame.w : b->frame.y + b->frame.h) - t;
        to = clamp(to, low, high);
        if (answers(s->delegate, SEL_("splitView:constrainMinCoordinate:ofSubviewAt:"))) to = most(to, send<f64>(s->delegate, SEL_("splitView:constrainMinCoordinate:ofSubviewAt:"), s, low, static_cast<i64>(i)));
        if (answers(s->delegate, SEL_("splitView:constrainMaxCoordinate:ofSubviewAt:"))) to = least(to, send<f64>(s->delegate, SEL_("splitView:constrainMaxCoordinate:ofSubviewAt:"), s, high, static_cast<i64>(i)));
        to = floor(to);
        send<void>(a, SEL_("setFrame:"), s->side_by_side ? Rect{ low, 0, to - low, s->bounds.h } : Rect{ 0, low, s->bounds.w, to - low });
        send<void>(b, SEL_("setFrame:"), s->side_by_side ? Rect{ to + t, 0, high - to, s->bounds.h } : Rect{ 0, to + t, s->bounds.w, high - to });
        spoil(s);
    };
    c.on("setPosition:ofDividerAtIndex:", [](Split* self, SEL, f64 to, i64 i) {
        if (self->under && i >= 0 && static_cast<u64>(i) + 1 < self->under->count) place(self, static_cast<u64>(i), to);
    });
    c.on("hitTest:", [](Split* self, SEL, Point p) -> id {
        const Point in = placed(self).back().on(p);
        for (u64 i = 0; self->under && i + 1 < self->under->count && within_box(p, self->frame); ++i) {
            const Rect& f = static_cast<View*>(self->under->at[i])->frame;
            const f64 at = self->side_by_side ? in.x - f.x - f.w : in.y - f.y - f.h;
            if (at >= -3 && at < split_gap(self) + 3) return self;
        }
        return hit(self, p);
    });
    c.on("mouseDown:", [](Split* self, SEL, Event* e) {
        const Point p = point_in(self, e);
        self->held = -1;
        for (u64 i = 0; self->under && i + 1 < self->under->count; ++i) {
            const Rect& f = static_cast<View*>(self->under->at[i])->frame;
            const f64 end = self->side_by_side ? f.x + f.w : f.y + f.h, at = (self->side_by_side ? p.x : p.y) - end;
            if (at < -3 || at >= split_gap(self) + 3) continue;
            self->held = static_cast<i64>(i);
            self->from = at;
        }
    });
    c.on("mouseDragged:", [](Split* self, SEL, Event* e) {
        if (self->held < 0) return;
        const Point p = point_in(self, e);
        place(self, static_cast<u64>(self->held), (self->side_by_side ? p.x : p.y) - self->from);
        if (answers(self->delegate, SEL_("splitViewDidResizeSubviews:"))) send<void>(self->delegate, SEL_("splitViewDidResizeSubviews:"), later(new_note(text("NSSplitViewDidResizeSubviewsNotification"), self, nullptr)));
    });
    c.on("resetCursorRects", [](Split* self, SEL) {
        for (u64 i = 0; self->under && i + 1 < self->under->count; ++i) {
            const Rect& f = static_cast<View*>(self->under->at[i])->frame;
            const f64 t = split_gap(self);
            send<void>(self, SEL_("addCursorRect:cursor:"), self->side_by_side ? Rect{ f.x + f.w - 3, 0, t + 6, self->bounds.h } : Rect{ 0, f.y + f.h - 3, self->bounds.w, t + 6 }, send(NSCursor, self->side_by_side ? SEL_("resizeLeftRightCursor") : SEL_("resizeUpDownCursor")));
        }
    });
    for (const char* n : { "setAutosaveName:", "setHoldingPriority:forSubviewAtIndex:" }) c.on(n, [](Split*, SEL, id) {});
}

/// A click on a button leaves the keyboard where it is, as people expect it.
inline bool focus_by_mouse(View* v) { return !is_a(v, NSControl) || is_a(v, NSTextField) || (kind_named("NSTableView") && is_a(v, *kind_named("NSTableView"))); }

}
