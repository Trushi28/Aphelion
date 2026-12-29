#pragma once
#include "akpane.hpp"

namespace mach::oc {

struct Window;
struct View;
struct Item;
struct Menu : Object {
    Str* title;
    Array* items;
    Item* owner;
    id delegate;
    Font* font;
    bool by_hand;
    f64 least_wide;
};
struct Item : Object {
    Str *title, *key, *tip;
    Styled* fancy;
    SEL action;
    id target;
    Menu *menu, *under;
    u64 mask;
    i64 tag, state, indent;
    bool disabled, hidden, line;
    id with;
    Picture* image;
    id view;
};

struct Event : Object {
    i64 type;
    u64 flags;
    f64 time;
    Window* window;
    Point at;
    i64 clicks, button;
    Str *letters, *plain;
    u16 code;
    bool again;
    f64 dx, dy;
    i64 subtype, first, second;
    void* with;
};
enum : i64 { LEFT_DOWN = 1, LEFT_UP, RIGHT_DOWN, RIGHT_UP, MOVED, LEFT_DRAGGED, RIGHT_DRAGGED, ENTERED, EXITED, KEY_DOWN, KEY_UP, FLAGS_CHANGED, APPKIT, SYSTEM, OWN, PERIODIC, CURSOR, SCROLL = 22, OTHER_DOWN = 25, OTHER_UP, OTHER_DRAGGED, MAGNIFY = 30 };
constexpr u64 CAPS = 1 << 16, SHIFT = 1 << 17, CONTROL = 1 << 18, OPTION = 1 << 19, COMMAND = 1 << 20, KEYPAD = 1 << 21, FUNCTION = 1 << 23, MODIFIERS = SHIFT | CONTROL | OPTION | COMMAND;

struct Responder : Object {
    id next;
    Menu* menu;
};
struct Layer : Object {
    Color *back, *edge;
    f64 radius, edge_width;
    bool masks, hidden;
    f64 alpha;
    id contents, delegate, name;
    Rect frame, bounds;
    View* view;
    Array* under;
};
struct Tracking : Object {
    Rect area;
    u64 how;
    id owner, facts;
    bool inside, whole;
    i64 number;
};
struct CursorPlace {
    Rect area;
    id cursor;
};
struct View : Responder {
    View* above;
    Array* under;
    Window* window;
    Rect frame, bounds;
    bool scaled, hidden, keeps_children, needs_layout, quiet_frame, quiet_bounds, wants_layer;
    u32 stretch;
    i64 tag;
    f64 alpha;
    Layer* layer;
    Str* tip;
    Str* name;
    List<Tracking*> tracks;
    List<CursorPlace> cursors;
    View* next_key;
};
struct Window : Responder {
    desk::Pane pane;
    bool shown, key, main, released, tells_moves, edited, opaque, panel, ignores_mouse, by_user, movable, fresh_order, can_hide, painted;
    Rect frame;
    Str* title;
    Str* name;
    View *root, *content, *strip;
    id first, first_wish;
    id delegate, controller;
    u64 style;
    i64 level;
    Size least, most, grid;
    Color* back;
    draw::Area dirty;
    View *mouse_view, *hover, *right_view;
    id editor;
    id default_button;
    Window *sheet, *parent, *host;
    void* sheet_done;
    i64 number;
    f64 strip_high;
    Array* children;
};
struct Screen : Object {};
struct Cursor : Object {
    u8 shape;
};
struct Modal {
    Window* window;
    i64 code;
    bool done;
};
struct App : Responder {
    id delegate;
    Menu *main_menu, *windows_menu, *help_menu, *services_menu;
    Array* windows;
    Window *key, *main;
    List<Event*> events;
    Event* now;
    bool launched, running, stopped, active, closed_by_user, leaving;
    i64 policy;
    List<Modal> modal;
    Point mouse;
    u64 held;
    u64 buttons;
    Object* icon;
    Array* watchers;
};
struct Watcher : Object {
    u64 mask;
    void* block;
};

MACH_KIND(NSResponder, NSObject, Responder)
MACH_KIND(NSEvent, NSObject, Event)
MACH_KIND(NSTrackingArea, NSObject, Tracking)
MACH_KIND_AS(EventWatcher, "_NSEventMonitor", &NSObject, sizeof(Watcher))
MACH_KIND(CALayer, NSObject, Layer)
MACH_KIND(NSView, NSResponder, View)
MACH_KIND(NSWindow, NSResponder, Window)
MACH_KIND(NSPanel, NSWindow, Window)
MACH_KIND_AS(RootView, "NSThemeFrame", &NSView, sizeof(View))
MACH_KIND(NSScreen, NSObject, Screen)
MACH_KIND(NSCursor, NSObject, Cursor)
MACH_KIND(NSApplication, NSResponder, App)

inline constinit App* g_app = nullptr;
inline constinit i64 g_window_number = 0;
inline constinit Cursor* g_cursor = nullptr;
inline constinit i32 g_cursor_hidden = 0;

inline f64 strip_for(Window* w);
inline void place_strip(Window* w);
inline bool menu_key(Menu* m, Event* e);
inline void pop_menu(Menu* m, Event* e, View* v);
inline void end_editing(Window* w);

inline App* app() {
    if (!g_app) (void)send(NSApplication, SEL_("sharedApplication"));
    return g_app;
}

inline bool flipped(View* v) { return v && send<bool>(v, SEL_("isFlipped")); }

/// From a view to the view above it.
inline Matrix placed(View* v) {
    const Rect &f = v->frame, &b = v->bounds;
    const f64 kx = v->scaled && b.w != 0 ? f.w / b.w : 1, ky = v->scaled && b.h != 0 ? f.h / b.h : 1;
    if (flipped(v) == flipped(v->above)) return { kx, 0, 0, ky, f.x - b.x * kx, f.y - b.y * ky };
    return { kx, 0, 0, -ky, f.x - b.x * kx, f.y + f.h + b.y * ky };
}
inline Matrix to_base(View* v) {
    Matrix m{};
    for (; v; v = v->above) m = m.then(placed(v));
    return m;
}
inline Matrix between_views(View* from, View* to) { return (from ? to_base(from) : Matrix{}).then(to ? to_base(to).back() : Matrix{}); }
inline f64 scale_of(const Window* w) { return w && w->pane.talk > 0 ? w->pane.scale / 100.0 : g_scale; }
inline f64 inner_height(const Window* w) { return w->root->frame.h; }
inline Matrix to_pixels(const Window* w) {
    const f64 s = scale_of(w);
    return { s, 0, 0, -s, 0, inner_height(w) * s };
}
inline bool within_box(Point p, const Rect& r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h; }
inline Rect common(const Rect& a, const Rect& b) {
    const f64 l = most(a.x, b.x), t = most(a.y, b.y), r = least(a.x + a.w, b.x + b.w), e = least(a.y + a.h, b.y + b.h);
    return r > l && e > t ? Rect{ l, t, r - l, e - t } : Rect{};
}

inline void spoil_window(Window* w) {
    if (w->pane.talk > 0) w->dirty = { 0, 0, w->pane.w, w->pane.h };
}
inline void spoil(View* v, Rect r) {
    if (!v->window || v->window->pane.talk <= 0) return;
    for (View* u = v; u; u = u->above) {
        if (u->hidden) return;
        r = common(r, u->bounds);
        if (r.w <= 0) return;
        r = placed(u).on(r);
    }
    Window* w = v->window;
    const draw::Area a = draw::area_of(to_pixels(w).on(r)).common({ 0, 0, w->pane.w, w->pane.h });
    if (!a.empty()) w->dirty = w->dirty.empty() ? a : draw::Area{ least(w->dirty.l, a.l), least(w->dirty.t, a.t), most(w->dirty.r, a.r), most(w->dirty.b, a.b) };
}
inline void spoil(View* v) { spoil(v, v->bounds); }

template <class Each>
void each_view(View* v, Each&& f) {
    f(v);
    for (u64 i = 0; v->under && i < v->under->count; ++i) each_view(static_cast<View*>(v->under->at[i]), f);
}
inline bool is_under(const View* v, const View* above) {
    for (; v; v = v->above)
        if (v == above) return true;
    return false;
}

inline Note* window_note(Window* w, const char* note, const char* tells) {
    Note* n = later(new_note(text(note), w, nullptr));
    if (answers(w->delegate, name_of(tells))) send<void>(w->delegate, name_of(tells), n);
    post_note(center(), n);
    return n;
}
inline void app_note(const char* note, const char* tells) {
    Note* n = later(new_note(text(note), g_app, nullptr));
    if (answers(g_app->delegate, name_of(tells))) send<void>(g_app->delegate, name_of(tells), n);
    post_note(center(), n);
}

/// Everything between a person's hand and a view.
inline Event* new_event(i64 type, Window* w, Point at, u64 flags) {
    Event* e = later(make<Event>(NSEvent));
    e->type = type;
    e->window = keep(w);
    e->at = at;
    e->flags = flags;
    e->time = uptime();
    return e;
}
inline void queue_event(Event* e, bool front = false) {
    App* a = app();
    a->events.push(keep(e));
    if (!front) return;
    for (u64 i = a->events.count - 1; i > 0; --i) {
        Event* t = a->events[i];
        a->events[i] = a->events[i - 1];
        a->events[i - 1] = t;
    }
}

struct KeyCode {
    u8 usage, code;
    u16 letter;
};
inline constexpr KeyCode KEY_CODES[] = {
    { 0x28, 36, 13 }, { 0x29, 53, 27 }, { 0x2A, 51, 127 }, { 0x2B, 48, 9 }, { 0x2C, 49, ' ' }, { 0x2D, 27, 0 }, { 0x2E, 24, 0 }, { 0x2F, 33, 0 }, { 0x30, 30, 0 }, { 0x31, 42, 0 }, { 0x32, 42, 0 }, { 0x33, 41, 0 }, { 0x34, 39, 0 }, { 0x35, 50, 0 }, { 0x36, 43, 0 }, { 0x37, 47, 0 }, { 0x38, 44, 0 }, { 0x39, 57, 0 },
    { 0x3A, 122, 0xF704 }, { 0x3B, 120, 0xF705 }, { 0x3C, 99, 0xF706 }, { 0x3D, 118, 0xF707 }, { 0x3E, 96, 0xF708 }, { 0x3F, 97, 0xF709 }, { 0x40, 98, 0xF70A }, { 0x41, 100, 0xF70B }, { 0x42, 101, 0xF70C }, { 0x43, 109, 0xF70D }, { 0x44, 103, 0xF70E }, { 0x45, 111, 0xF70F },
    { 0x46, 105, 0xF72E }, { 0x47, 107, 0xF72F }, { 0x48, 113, 0xF730 }, { 0x49, 114, 0xF727 }, { 0x4A, 115, 0xF729 }, { 0x4B, 116, 0xF72C }, { 0x4C, 117, 0xF728 }, { 0x4D, 119, 0xF72B }, { 0x4E, 121, 0xF72D }, { 0x4F, 124, 0xF703 }, { 0x50, 123, 0xF702 }, { 0x51, 125, 0xF701 }, { 0x52, 126, 0xF700 },
    { 0x53, 71, 0xF739 }, { 0x54, 75, 0 }, { 0x55, 67, 0 }, { 0x56, 78, 0 }, { 0x57, 69, 0 }, { 0x58, 76, 3 }, { 0x59, 83, 0 }, { 0x5A, 84, 0 }, { 0x5B, 85, 0 }, { 0x5C, 86, 0 }, { 0x5D, 87, 0 }, { 0x5E, 88, 0 }, { 0x5F, 89, 0 }, { 0x60, 91, 0 }, { 0x61, 92, 0 }, { 0x62, 82, 0 }, { 0x63, 65, 0 }, { 0x65, 110, 0xF735 },
    { 0xE0, 55, 0 }, { 0xE1, 56, 0 }, { 0xE2, 58, 0 }, { 0xE3, 59, 0 }, { 0xE4, 54, 0 }, { 0xE5, 60, 0 }, { 0xE6, 61, 0 }, { 0xE7, 62, 0 },
};
inline constexpr u8 LETTER_CODES[] = { 0, 11, 8, 2, 14, 3, 5, 4, 34, 38, 40, 37, 46, 45, 31, 35, 12, 15, 1, 17, 32, 9, 13, 7, 16, 6, 18, 19, 20, 21, 23, 22, 26, 28, 25, 29 };

/// The Command key of a Mac is Ctrl here, so that the usual pairs of keys work in every program.
inline u64 flags_of(u8 held) { return (held & 1 ? SHIFT : 0) | (held & 2 ? COMMAND : 0) | (held & 12 ? OPTION : 0) | (held & 16 ? CONTROL : 0); }

inline Str* letters_text(u32 c) {
    u16 u[2];
    const u32 n = c ? put_letter(u, c) : 0;
    Str* s = new_text(NSString, n);
    memcpy(units_of(s), u, n * 2);
    s->count = n;
    return later(s);
}
inline void key_event(Window* w, const desk::Input& i) {
    u32 code = 255, letter = 0;
    if (i.code >= 4 && i.code < 0x28) code = LETTER_CODES[i.code - 4];
    for (const KeyCode& k : KEY_CODES)
        if (k.usage == i.code) {
            code = k.code;
            letter = k.letter;
        }
    App* a = app();
    const u64 flags = flags_of(i.held) | (letter >= 0xF700 ? FUNCTION : 0) | (i.code >= 0x4F && i.code <= 0x52 ? KEYPAD : 0);
    a->held = flags & MODIFIERS;
    Event* e = new_event(i.how == 0 ? KEY_UP : KEY_DOWN, w, a->mouse, flags);
    e->code = static_cast<u16>(code);
    if (i.code >= 0xE0) {
        e->type = FLAGS_CHANGED;
        return queue_event(e);
    }
    if (letter == 9 && flags & SHIFT) letter = 25;
    if (!letter) {
        letter = i.letter;
        if (!letter && i.code >= 4 && i.code < 0x1E) letter = 'a' + i.code - 4u;
    }
    e->again = i.how == 2;
    e->letters = keep(letters_text(letter));
    e->plain = keep(e->letters);
    queue_event(e);
}

inline Point base_point(const Window* w, i32 x, i32 y) {
    const f64 s = scale_of(w);
    return { x / s, inner_height(w) - (y + 1) / s };
}
inline void close_pane(Window* w) { desk::close_pane(w->pane); }
inline void hear_window(void* with);
inline bool blocked(const Window* w) {
    if (w->sheet) return true;
    App* a = g_app;
    return a && a->modal.count && a->modal.last().window != w && a->modal.last().window && w->parent != a->modal.last().window;
}

inline void drop_tip();
/// The desk lets a window of ours come forward only when the one in front gives its place away, by a number both know.
/// News of two windows come in any order, so both may seem to be in front for a while.
inline void lift(Window* w) {
    App* a = g_app;
    if (w->pane.talk <= 0 || !w->painted) return;
    for (u64 i = 0; a->windows && i < a->windows->count; ++i) {
        Window* o = static_cast<Window*>(a->windows->at[i]);
        if (o == w || o->pane.talk <= 0 || !o->pane.front) continue;
        const u32 one = arc4random(), two = arc4random();
        desk::say(o->pane, desk::Word('U').word(one).word(two));
        desk::say(w->pane, desk::Word('V').word(one).word(two));
        return;
    }
}
inline void window_key(Window* w, bool on) {
    App* a = app();
    if (w->key == on) return;
    drop_tip();
    if (on) {
        if (a->key && a->key != w) window_key(a->key, false);
        a->key = w;
        w->key = true;
        window_note(w, "NSWindowDidBecomeKeyNotification", "windowDidBecomeKey:");
        if (is_a(w->first, NSView)) spoil(static_cast<View*>(w->first));
        if (!w->panel && a->main != w) {
            if (a->main) {
                a->main->main = false;
                window_note(a->main, "NSWindowDidResignMainNotification", "windowDidResignMain:");
            }
            a->main = w;
            w->main = true;
            window_note(w, "NSWindowDidBecomeMainNotification", "windowDidBecomeMain:");
        }
    } else {
        w->key = false;
        if (a->key == w) a->key = nullptr;
        if (is_a(w->first, NSView)) spoil(static_cast<View*>(w->first));
        window_note(w, "NSWindowDidResignKeyNotification", "windowDidResignKey:");
    }
}
inline void app_active(bool on) {
    App* a = app();
    if (a->active == on || !a->launched) return;
    app_note(on ? "NSApplicationWillBecomeActiveNotification" : "NSApplicationWillResignActiveNotification", on ? "applicationWillBecomeActive:" : "applicationWillResignActive:");
    a->active = on;
    app_note(on ? "NSApplicationDidBecomeActiveNotification" : "NSApplicationDidResignActiveNotification", on ? "applicationDidBecomeActive:" : "applicationDidResignActive:");
}
inline void to_front(Window* w) {
    App* a = app();
    if (!a->windows) a->windows = new_list();
    keep(w);
    const u64 i = place_of(a->windows, w, true);
    if (i != NOT_FOUND) take_out(a->windows, i);
    put(a->windows, 0, w);
    release(w);
}

/// Gives the views the room the window has.
inline void lay_window(Window* w, Size inner) {
    w->strip_high = strip_for(w);
    w->root->frame.w = w->root->bounds.w = inner.w;
    w->root->frame.h = w->root->bounds.h = inner.h;
    if (w->content) send<void>(w->content, SEL_("setFrame:"), Rect{ 0, 0, inner.w, inner.h - w->strip_high });
    place_strip(w);
}
constexpr f64 TITLE_HIGH = 28;
inline f64 title_high(u64 style) { return style & 1 ? TITLE_HIGH : 0; }
inline Size inner_for(const Window* w) { return { w->frame.w, w->frame.h - title_high(w->style) + w->strip_high }; }
inline i32 pixels(f64 v, f64 s) { return static_cast<i32>(floor(v * s + 0.5)); }

inline void say_limits(Window* w) {
    const f64 s = scale_of(w), more = w->strip_high;
    desk::Pane& p = w->pane;
    if (!(w->style & 8)) {
        const Size z = inner_for(w);
        p.least_w = p.most_w = pixels(z.w, s);
        p.least_h = p.most_h = pixels(z.h, s);
    } else {
        p.least_w = most(pixels(w->least.w, s), 1);
        p.least_h = most(pixels(w->least.h + more, s), 1);
        p.most_w = w->most.w > 0 && w->most.w < desk::SIDE ? pixels(w->most.w, s) : 0xFFFF;
        p.most_h = w->most.h > 0 && w->most.h < desk::SIDE ? pixels(w->most.h + more, s) : 0xFFFF;
    }
    if (p.talk > 0) desk::say_limits(p);
}

/// The window has a new size; somebody else has decided about the pane already, or the pane follows.
inline void resize_window(Window* w, Size inner, bool tell_desk) {
    drop_tip();
    if (tell_desk && w->pane.talk > 0) {
        const f64 s = scale_of(w);
        const i32 pw = draw::within(pixels(inner.w, s), 1, desk::SIDE), ph = draw::within(pixels(inner.h, s), 1, desk::SIDE);
        if (pw != w->pane.w || ph != w->pane.h) (void)desk::give_sheet(w->pane, pw, ph);
    }
    lay_window(w, inner);
    spoil_window(w);
}
inline void set_frame(Window* w, Rect f) {
    const bool moved = f.x != w->frame.x || f.y != w->frame.y, sized = f.w != w->frame.w || f.h != w->frame.h;
    w->frame = f;
    if (sized) {
        resize_window(w, inner_for(w), true);
        say_limits(w);
        window_note(w, "NSWindowDidResizeNotification", "windowDidResize:");
    }
    if (moved) window_note(w, "NSWindowDidMoveNotification", "windowDidMove:");
}

inline void line_changed(desk::Pane& p, i32 was) {
    Loop& l = g_main_loop;
    Guard guard(l.lock);
    for (u64 i = 0; was > 0 && i < l.watches.count; ++i)
        if (l.watches[i].fd == was) {
            l.watches.remove(i);
            break;
        }
    if (p.talk > 0 && p.owner) l.watches.push({ p.talk, &hear_window, &p });
}

inline void name_pane(Window* w) {
    if (!w->pane.name[0]) {
        const Str* name = static_cast<Str*>(send(send(NSProcessInfo, SEL_("processInfo")), SEL_("processName")));
        strlcpy(w->pane.name, name && name->count ? bytes_of(name) : "app", sizeof(w->pane.name));
    }
    desk::name_pane(w->pane, w->title && w->title->count ? bytes_of(w->title) : w->pane.name);
}
inline bool show_pane(Window* w) {
    if (w->pane.talk > 0) return true;
    desk::g_line_changed = &line_changed;
    if (!desk::here()) return false;
    w->strip_high = strip_for(w);
    const Size z = inner_for(w);
    w->pane.owner = w;
    name_pane(w);
    w->pane.want_w = draw::within(pixels(z.w, g_scale), 1, desk::SIDE);
    w->pane.want_h = draw::within(pixels(z.h, g_scale), 1, desk::SIDE);
    say_limits(w);
    if (!desk::open_pane(w->pane)) return false;
    const f64 s = scale_of(w);
    const Size got{ w->pane.w / s, w->pane.h / s };
    if (w->pane.w != pixels(z.w, s) || w->pane.h != pixels(z.h, s)) {
        const f64 h = got.h - w->strip_high + title_high(w->style);
        w->frame = { w->frame.x, w->frame.y + w->frame.h - h, got.w, h };
    }
    lay_window(w, { got.w, got.h });
    spoil_window(w);
    return true;
}
inline bool can_focus(View* v) {
    for (View* u = v; u; u = u->above)
        if (u->hidden) return false;
    return send<bool>(v, SEL_("canBecomeKeyView"));
}
/// What the Tab key goes through: from the top down, and from left to right.
inline List<View*> key_order(Window* w) {
    List<View*> all{};
    each_view(w->root, [&](View* v) {
        if (v != w->strip && !is_under(v, w->strip) && can_focus(v)) all.push(v);
    });
    const auto place = [&](View* v) {
        const Rect r = to_base(v).on(v->bounds);
        return Point{ r.x, -(r.y + r.h) };
    };
    for (u64 i = 1; i < all.count; ++i)
        for (u64 k = i; k > 0; --k) {
            const Point a = place(all[k - 1]), b = place(all[k]);
            if (a.y < b.y - 4 || (fabs(a.y - b.y) <= 4 && a.x <= b.x)) break;
            View* t = all[k];
            all[k] = all[k - 1];
            all[k - 1] = t;
        }
    return all;
}
inline bool focus_by_mouse(View* v);
inline void first_focus(Window* w) {
    id to = w->first_wish;
    if (!to && w->content) {
        List<View*> all = key_order(w);
        for (u64 i = 0; i < all.count && !to; ++i)
            if (focus_by_mouse(all[i])) to = all[i];
        all.drop();
    }
    if (to) (void)send<bool>(w, SEL_("makeFirstResponder:"), to);
}
inline void order_front(Window* w, bool key) {
    App* a = app();
    const bool was = w->shown;
    w->shown = true;
    to_front(w);
    if (!was && !show_pane(w)) {
        write_log(text("There is no desk to show windows on."));
        exit(1);
    }
    if (key && send<bool>(w, SEL_("canBecomeKeyWindow"))) {
        if (!was && !w->first) first_focus(w);
        window_key(w, true);
    }
    if (was) lift(w);
    if (a->launched) app_active(true);
}
inline void order_out(Window* w) {
    if (!w->shown) return;
    App* a = app();
    keep(w);
    w->painted = false;
    w->shown = false;
    w->mouse_view = w->hover = w->right_view = nullptr;
    window_key(w, false);
    if (w->main) {
        w->main = false;
        a->main = nullptr;
        window_note(w, "NSWindowDidResignMainNotification", "windowDidResignMain:");
    }
    close_pane(w);
    if (const u64 i = place_of(a->windows, w, true); i != NOT_FOUND) take_out(a->windows, i);
    later(w);
}
inline void close_window(Window* w) {
    keep(w);
    window_note(w, "NSWindowWillCloseNotification", "windowWillClose:");
    const bool gives = w->released && w->shown && !w->controller;
    order_out(w);
    if (gives) later(w);
    later(w);
}

inline void come_front(Window* w) {
    App* a = app();
    to_front(w);
    if (blocked(w)) {
        Window* top = w->sheet ? w->sheet : a->modal.last().window;
        if (!top || !top->shown) return;
        window_key(top, true);
        lift(top);
    } else if (send<bool>(w, SEL_("canBecomeKeyWindow"))) window_key(w, true);
}

inline void hear_window(void* with) {
    Window* w = keep(static_cast<Window*>(static_cast<desk::Pane*>(with)->owner));
    App* a = app();
    const auto one = [&](const desk::Input& i) {
        switch (i.did) {
            case desk::Did::Key:
                if (!w->key && !blocked(w) && send<bool>(w, SEL_("canBecomeKeyWindow"))) window_key(w, true);
                key_event(w, i);
                break;
            case desk::Did::In:
            case desk::Did::Out:
            case desk::Did::Move:
            case desk::Did::Down:
            case desk::Did::Up: {
                const bool down = i.did == desk::Did::Down, up = i.did == desk::Did::Up;
                const Point at = i.did == desk::Did::Out ? Point{ -1, -1 } : base_point(w, i.x, i.y);
                a->mouse = { w->frame.x + at.x, w->frame.y + at.y };
                const i64 b = i.button;
                if (down) a->buttons |= 1ull << b;
                if (up) a->buttons &= ~(1ull << b);
                const u64 held = a->buttons;
                const i64 type = down ? (b == 2 ? RIGHT_DOWN : b == 1 ? LEFT_DOWN : OTHER_DOWN) : up ? (b == 2 ? RIGHT_UP : b == 1 ? LEFT_UP : OTHER_UP) : held & 2 ? LEFT_DRAGGED : held & 4 ? RIGHT_DRAGGED : MOVED;
                Event* e = new_event(type, w, at, a->held);
                e->clicks = i.clicks;
                e->button = b == 2 ? 1 : b == 3 ? 2 : 0;
                if (type == LEFT_DRAGGED || type == MOVED || type == RIGHT_DRAGGED) {
                    for (u64 k = a->events.count; k-- > 0;) {
                        Event* old = a->events[k];
                        if (old->window != w || old->type != type) break;
                        release(old);
                        a->events.remove(k);
                    }
                }
                queue_event(e);
                break;
            }
            case desk::Did::Wheel:
            case desk::Did::Pinch: {
                Event* e = new_event(i.did == desk::Did::Wheel ? SCROLL : MAGNIFY, w, { a->mouse.x - w->frame.x, a->mouse.y - w->frame.y }, a->held);
                e->dx = -i.x;
                e->dy = -i.y;
                queue_event(e);
                break;
            }
            /// While two of our windows say that they are in front, the news that ends it is on its way.
            case desk::Did::Front: {
                if (w->pane.front != (i.how != 0)) break;
                const bool other = a->key && a->key != w && a->key->shown && a->key->pane.talk > 0;
                if (i.how) {
                    app_active(true);
                    if (!other || (a->key->pane.met && !a->key->pane.front)) come_front(w);
                } else if (w->key) {
                    Window* next = nullptr;
                    for (u64 k = 0; a->windows && k < a->windows->count && !next; ++k) {
                        Window* o = static_cast<Window*>(a->windows->at[k]);
                        if (o != w && o->shown && o->pane.talk > 0 && o->pane.front) next = o;
                    }
                    if (next) come_front(next);
                    else window_key(w, false);
                }
                break;
            }
            case desk::Did::Close:
                if (blocked(w)) break;
                w->by_user = true;
                post(g_main_loop, { uptime(), w, SEL_("performClose:"), nullptr, nullptr, nullptr, nullptr, nullptr });
                break;
            case desk::Did::Size: {
                const f64 s = scale_of(w), wide = i.x / s, h = i.y / s - w->strip_high + title_high(w->style);
                const bool sized = fabs(wide - w->frame.w) > 0.01 || fabs(h - w->frame.h) > 0.01;
                w->frame = { w->frame.x, w->frame.y + w->frame.h - h, wide, h };
                resize_window(w, { i.x / s, i.y / s }, false);
                if (sized) window_note(w, "NSWindowDidResizeNotification", "windowDidResize:");
                break;
            }
            case desk::Did::Lost:
                lay_window(w, { w->pane.w / scale_of(w), w->pane.h / scale_of(w) });
                spoil_window(w);
                break;
            case desk::Did::Gone:
                close_window(w);
                a->closed_by_user = true;
                break;
            default: break;
        }
    };
    if (const id wrong = guarded([&] {
            while (w->shown && desk::hear(w->pane, one)) {}
        }))
        write_log(text_of("*** An exception was ignored: %s", bytes_of(static_cast<Str*>(send(wrong, SEL_("description"))))));
    release(w);
}

inline void set_cursor(Window* w, u8 shape) { desk::set_shape(w->pane, static_cast<desk::Shape>(g_cursor_hidden > 0 ? 9 : shape)); }

/// Drawing: one box per window, painted from the bottom view to the top one.
inline void paint_layer(Context* g, const View* v, bool before) {
    const Layer* l = v->layer;
    const Rect& b = v->bounds;
    if (before && l->back) fill_round(g, b, l->radius, l->back->c);
    if (before && is_a(l->contents, CGImageKind)) {
        const Pixels* p = static_cast<Pixels*>(l->contents);
        draw_pixels(g, p, { 0, 0, static_cast<f64>(p->w), static_cast<f64>(p->h) }, b, 1, g->flipped);
    }
    if (!before && l->edge_width > 0) ring_round(g, b, l->radius, l->edge_width, l->edge ? l->edge->c : Colour{ 0, 0, 0, 1 });
}
inline void paint_view(Context* g, View* v, const Matrix& above, bool above_flipped) {
    if (v->hidden || v->alpha <= 0) return;
    const bool turned = flipped(v);
    const Matrix m = placed(v).then(above);
    (void)above_flipped;
    const draw::Area here = draw::area_of(m.on(v->bounds)).common(g->now.clip.box);
    if (here.empty()) return;
    const Saved kept(g);
    g->now.m = g->base = m;
    g->flipped = turned;
    g->now.alpha *= v->alpha;
    g->now.clip.box = here;
    if (v->layer && v->layer->masks && v->layer->radius > 0) {
        draw::Brief<draw::Path> p;
        p.round_box(v->bounds, v->layer->radius, v->layer->radius);
        clip_path(g, p, m, false);
    }
    if (v->layer) paint_layer(g, v, true);
    {
        const Saved inner(g);
        const u32 deep = g->stack.count;
        g->now.fill = g->now.line = Colour{ 0, 0, 0, 1 };
        g->now.pen = draw::Pen{};
        const Rect need = common(v->bounds, m.back().on(Rect{ static_cast<f64>(here.l), static_cast<f64>(here.t), static_cast<f64>(here.w()), static_cast<f64>(here.h()) }));
        if (const id wrong = guarded([&] {
                if (v->layer && send<bool>(v, SEL_("wantsUpdateLayer"))) send<void>(v, SEL_("updateLayer"));
                else send<void>(v, SEL_("drawRect:"), need);
            }))
            write_log(text_of("*** An exception while drawing was ignored: %s", bytes_of(static_cast<Str*>(send(wrong, SEL_("description"))))));
        while (g->stack.count > deep) restore(g);
        now_place() = g;
        g->path.clear();
    }
    for (u64 i = 0; v->under && i < v->under->count; ++i) paint_view(g, static_cast<View*>(v->under->at[i]), m, turned);
    g->now.m = g->base = m;
    g->flipped = turned;
    if (v->layer) paint_layer(g, v, false);
}
inline void lay_views(View* v) {
    if (v->needs_layout) {
        v->needs_layout = false;
        send<void>(v, SEL_("layout"));
    }
    for (u64 i = 0; v->under && i < v->under->count; ++i) lay_views(static_cast<View*>(v->under->at[i]));
}
inline void paint_window(Window* w) {
    if (!w->shown || w->pane.talk <= 0) return;
    lay_views(w->root);
    if (w->dirty.empty() || !w->pane.ours || !w->pane.sheet) return;
    each_view(w->root, [](View* v) {
        if (!v->hidden) send<void>(v, SEL_("viewWillDraw"));
    });
    const draw::Area a = w->dirty.common({ 0, 0, w->pane.w, w->pane.h });
    w->dirty = {};
    if (a.empty() || !w->pane.ours) return;
    const Matrix base = to_pixels(w);
    Context* g = new_context({ w->pane.sheet, w->pane.w, w->pane.h, w->pane.w }, base, false, false);
    g->now.clip.box = a;
    {
        const Drawing d(g);
        fill_mask(g, { a.l, a.t, a.w(), a.h(), nullptr }, w->back && w->back->c.a >= 1 ? w->back->c : draw::colour(look::FACE));
        paint_view(g, w->root, base, false);
    }
    release(g);
    for (i32 y = a.t; y < a.b; ++y) {
        u32* row = w->pane.sheet + static_cast<i64>(y) * w->pane.w;
        for (i32 x = a.l; x < a.r; ++x) row[x] |= 0xFF000000;
    }
    desk::hand_over(w->pane, a);
    w->painted = true;
}
inline bool g_painting = false;
inline void paint_all() {
    App* a = g_app;
    if (!a || g_painting || self() != &g_main_thread) return;
    g_painting = true;
    PoolGuard pool;
    if (a->windows) {
        List<Window*> all{};
        for (u64 i = 0; i < a->windows->count; ++i) all.push(keep(static_cast<Window*>(a->windows->at[i])));
        for (u64 i = all.count; i-- > 0;) paint_window(all[i]);
        for (Window* w : all) release(w);
        all.drop();
    }
    g_painting = false;
}

inline void tell_window(View* v, Window* w) {
    if (v->window == w) return;
    keep(v);
    send<void>(v, SEL_("viewWillMoveToWindow:"), w);
    if (Window* old = v->window) {
        if (old->first == v) (void)send<bool>(old, SEL_("makeFirstResponder:"), static_cast<id>(nullptr));
        if (old->mouse_view == v) old->mouse_view = nullptr;
        if (old->right_view == v) old->right_view = nullptr;
        if (old->hover == v) old->hover = nullptr;
        if (old->default_button == v) old->default_button = nullptr;
        if (old->first_wish == v) old->first_wish = nullptr;
    }
    v->window = w;
    for (u64 i = 0; v->under && i < v->under->count; ++i) tell_window(static_cast<View*>(v->under->at[i]), w);
    send<void>(v, SEL_("viewDidMoveToWindow"));
    if (w) send<void>(v, SEL_("updateTrackingAreas"));
    release(v);
}
inline void add_view(View* to, View* v, u64 at) {
    if (is_under(to, v)) raise("NSInvalidArgumentException", "A view cannot be put inside itself");
    keep(v);
    if (v->above) send<void>(v, SEL_("removeFromSuperview"));
    if (!to->under) to->under = new_list();
    send<void>(v, SEL_("viewWillMoveToSuperview:"), to);
    put(to->under, at < to->under->count ? at : to->under->count, v);
    v->above = to;
    v->next = to;
    tell_window(v, to->window);
    send<void>(v, SEL_("viewDidMoveToSuperview"));
    send<void>(to, SEL_("didAddSubview:"), v);
    release(v);
    spoil(v);
}

/// Shares out what a view grew by among everything that may stretch.
inline void stretch(f64 change, f64 before, f64& at, f64& size, bool low, bool middle, bool high) {
    if (change == 0 || !(low || middle || high)) return;
    const f64 parts[3] = { low ? most(at, 0.0) : 0, middle ? most(size, 0.0) : 0, high ? most(before - at - size, 0.0) : 0 };
    const f64 all = parts[0] + parts[1] + parts[2];
    const f64 many = (low ? 1 : 0) + (middle ? 1 : 0) + (high ? 1 : 0);
    const f64 first = low ? change * (all > 0 ? parts[0] / all : 1 / many) : 0, second = middle ? change * (all > 0 ? parts[1] / all : 1 / many) : 0;
    at += first;
    size = most(size + second, 0.0);
}

inline id hit(View* v, Point p) {
    if (v->hidden) return nullptr;
    if (!within_box(p, v->frame)) return nullptr;
    const Point in = placed(v).back().on(p);
    for (u64 i = v->under ? v->under->count : 0; i-- > 0;)
        if (const id found = send(static_cast<View*>(v->under->at[i]), SEL_("hitTest:"), in)) return found;
    return v;
}

inline void add_tracking(View* v, Tracking* t) { v->tracks.push(keep(t)); }
/// The pointer went somewhere: tell who wanted to know, and show the right pointer.
inline void follow_mouse(Window* w, Event* e, bool out) {
    if (!w->root) return;
    List<Tracking*> all{};
    List<View*> owners{};
    each_view(w->root, [&](View* v) {
        for (Tracking* t : v->tracks) {
            all.push(keep(t));
            owners.push(v);
        }
    });
    const id top = out ? nullptr : hit(w->root, e->at);
    for (u64 i = 0; i < all.count; ++i) {
        Tracking* t = all[i];
        View* v = owners[i];
        const Rect area = t->how & 0x200 ? v->bounds : t->area;
        const bool in = !out && top && is_under(static_cast<View*>(top), v) && within_box(to_base(v).back().on(e->at), common(area, v->bounds));
        const bool was = t->inside;
        t->inside = in;
        Event* n = in == was ? nullptr : new_event(in ? ENTERED : EXITED, w, e->at, e->flags);
        if (n) {
            n->with = t;
            n->first = t->number;
        }
        if (n && t->how & 1 && answers(t->owner, in ? SEL_("mouseEntered:") : SEL_("mouseExited:"))) send<void>(t->owner, in ? SEL_("mouseEntered:") : SEL_("mouseExited:"), n);
        if (in && t->how & 2 && e->type == MOVED && answers(t->owner, SEL_("mouseMoved:"))) send<void>(t->owner, SEL_("mouseMoved:"), e);
        if (n && in && t->how & 4 && answers(t->owner, SEL_("cursorUpdate:"))) send<void>(t->owner, SEL_("cursorUpdate:"), e);
    }
    for (Tracking* t : all) release(t);
    all.drop();
    owners.drop();
    if (out || e->type != MOVED) return;
    u8 shape = 0;
    for (View* v = static_cast<View*>(top); v; v = v->above) {
        bool found = false;
        if (!v->cursors.count) send<void>(v, SEL_("resetCursorRects"));
        const Point p = to_base(v).back().on(e->at);
        for (u64 i = v->cursors.count; i-- > 0 && !found;)
            if (within_box(p, v->cursors[i].area)) {
                shape = static_cast<Cursor*>(v->cursors[i].cursor)->shape;
                found = true;
            }
        if (found) break;
    }
    set_cursor(w, shape);
}

inline bool focus_by_mouse(View* v);
inline void move_focus(Window* w, bool back) {
    List<View*> all = key_order(w);
    View* now = is_a(w->first, NSView) ? static_cast<View*>(w->first) : nullptr;
    while (now && !can_focus(now)) now = now->above;
    if (now && now->next_key && !back) {
        View* n = now->next_key;
        for (u32 i = 0; n && i < 100 && !can_focus(n); ++i) n = n->next_key;
        if (n && can_focus(n)) {
            all.drop();
            return static_cast<void>(send<bool>(w, SEL_("makeFirstResponder:"), n));
        }
    }
    if (all.count) {
        u64 at = back ? 0 : all.count - 1;
        for (u64 i = 0; i < all.count; ++i)
            if (all[i] == now) at = i;
        View* to = all[back ? (at + all.count - 1) % all.count : (at + 1) % all.count];
        (void)send<bool>(w, SEL_("makeFirstResponder:"), to);
    }
    all.drop();
}

MACH_FILL(NSResponder) {
    c.gone([](Responder* r) { release(static_cast<id>(r->menu)); });
    c.on("nextResponder", [](Responder* self, SEL) -> id { return self->next; });
    c.on("setNextResponder:", [](Responder* self, SEL, id v) { self->next = v; });
    c.on("menu", [](Responder* self, SEL) -> id { return static_cast<id>(self->menu); });
    c.on("setMenu:", [](Responder* self, SEL, id v) { assign(self->menu, v); });
    for (const char* n : { "acceptsFirstResponder" }) c.on(n, [](id, SEL) { return false; });
    for (const char* n : { "becomeFirstResponder", "resignFirstResponder" }) c.on(n, [](id, SEL) { return true; });
    static constexpr auto pass = [](Responder* self, SEL name, Event* e) {
        if (self->next && answers(self->next, name)) send<void>(self->next, name, e);
    };
    for (const char* n : { "mouseDown:", "mouseUp:", "mouseDragged:", "mouseMoved:", "mouseEntered:", "mouseExited:", "rightMouseUp:", "rightMouseDragged:", "otherMouseDown:", "otherMouseUp:", "otherMouseDragged:", "scrollWheel:", "magnifyWithEvent:", "keyUp:", "flagsChanged:", "cursorUpdate:", "rightMouseDown:", "swipeWithEvent:", "rotateWithEvent:", "helpRequested:", "tabletPoint:" })
        c.on(n, pass);
    c.on("keyDown:", [](Responder* self, SEL name, Event* e) {
        if (self->next && answers(self->next, name)) send<void>(self->next, name, e);
        else send<void>(self, SEL_("noResponderFor:"), name);
    });
    c.on("noResponderFor:", [](id, SEL, SEL) {});
    c.on("performKeyEquivalent:", [](id, SEL, Event*) { return false; });
    c.on("tryToPerform:with:", [](Responder* self, SEL, SEL name, id with) {
        for (id r = self; r; r = is_a(r, NSResponder) ? static_cast<Responder*>(r)->next : nullptr)
            if (answers(r, name)) {
                send<void>(r, name, with);
                return true;
            }
        return false;
    });
    c.on("doCommandBySelector:", [](Responder* self, SEL, SEL name) {
        if (answers(self, name)) send<void>(self, name, static_cast<id>(nullptr));
        else if (self->next) send<void>(self->next, SEL_("doCommandBySelector:"), name);
    });
    c.on("insertText:", [](Responder* self, SEL name, id t) {
        if (self->next && answers(self->next, name)) send<void>(self->next, name, t);
    });
    c.on("interpretKeyEvents:", [](Responder* self, SEL, Array* events) {
        for (u64 i = 0; i < events->count; ++i) {
            Event* e = static_cast<Event*>(events->at[i]);
            const u32 u = length_of(e->letters) ? unit(e->letters, 0) : 0;
            const bool shift = e->flags & SHIFT, far = e->flags & COMMAND, word = e->flags & OPTION;
            const char* does = nullptr;
            if (e->flags & CONTROL && !far && !word)
                switch (length_of(e->plain) ? lower(unit(e->plain, 0)) : 0) {
                    case 'a': does = shift ? "moveToBeginningOfParagraphAndModifySelection:" : "moveToBeginningOfParagraph:"; break;
                    case 'e': does = shift ? "moveToEndOfParagraphAndModifySelection:" : "moveToEndOfParagraph:"; break;
                    case 'b': does = shift ? "moveLeftAndModifySelection:" : "moveBackward:"; break;
                    case 'f': does = shift ? "moveRightAndModifySelection:" : "moveForward:"; break;
                    case 'p': does = shift ? "moveUpAndModifySelection:" : "moveUp:"; break;
                    case 'n': does = shift ? "moveDownAndModifySelection:" : "moveDown:"; break;
                    case 'd': does = "deleteForward:"; break;
                    case 'h': does = "deleteBackward:"; break;
                    case 'k': does = "deleteToEndOfParagraph:"; break;
                    case 't': does = "transpose:"; break;
                    default: break;
                }
            if (!does) switch (u) {
                case 0xF702: does = far ? (shift ? "moveToBeginningOfLineAndModifySelection:" : "moveToBeginningOfLine:") : word ? (shift ? "moveWordLeftAndModifySelection:" : "moveWordLeft:") : shift ? "moveLeftAndModifySelection:" : "moveLeft:"; break;
                case 0xF703: does = far ? (shift ? "moveToEndOfLineAndModifySelection:" : "moveToEndOfLine:") : word ? (shift ? "moveWordRightAndModifySelection:" : "moveWordRight:") : shift ? "moveRightAndModifySelection:" : "moveRight:"; break;
                case 0xF700: does = far ? (shift ? "moveToBeginningOfDocumentAndModifySelection:" : "moveToBeginningOfDocument:") : shift ? "moveUpAndModifySelection:" : "moveUp:"; break;
                case 0xF701: does = far ? (shift ? "moveToEndOfDocumentAndModifySelection:" : "moveToEndOfDocument:") : shift ? "moveDownAndModifySelection:" : "moveDown:"; break;
                case 0xF729: does = far ? "moveToBeginningOfDocument:" : shift ? "moveToBeginningOfLineAndModifySelection:" : "moveToBeginningOfLine:"; break;
                case 0xF72B: does = far ? "moveToEndOfDocument:" : shift ? "moveToEndOfLineAndModifySelection:" : "moveToEndOfLine:"; break;
                case 0xF72C: does = "pageUp:"; break;
                case 0xF72D: does = "pageDown:"; break;
                case 0xF728: does = far || word ? "deleteWordForward:" : "deleteForward:"; break;
                case 127: does = far || word ? "deleteWordBackward:" : "deleteBackward:"; break;
                case 13:
                case 3: does = "insertNewline:"; break;
                case 9: does = "insertTab:"; break;
                case 25: does = "insertBacktab:"; break;
                case 27: does = "cancelOperation:"; break;
                default: break;
            }
            if (does) send<void>(self, SEL_("doCommandBySelector:"), name_of(does));
            else if (u >= 32 && (u < 0xF700 || u > 0xF8FF) && !(e->flags & (COMMAND | CONTROL))) send<void>(self, SEL_("insertText:"), e->letters);
        }
    });
    c.on("undoManager", [](Responder* self, SEL) -> id { return self->next && answers(self->next, SEL_("undoManager")) ? send(self->next, SEL_("undoManager")) : nullptr; });
    c.on("validateUserInterfaceItem:", [](id self, SEL, id item) { return answers(self, send<SEL>(item, SEL_("action"))); });
    c.on("encodeWithCoder:", [](id, SEL, id) {});
}

MACH_FILL(EventWatcher) {
    c.gone([](Watcher* w) { block_release(w->block); });
}
/// The program may look at its events before anybody else, change them or keep them.
inline Event* watched(App* a, Event* e) {
    if (!a->watchers || !a->watchers->count) return e;
    Array* all = later(new_array(a->watchers->at, a->watchers->count));
    for (u64 i = 0; e && i < all->count; ++i) {
        const Watcher* w = static_cast<Watcher*>(all->at[i]);
        if (w->mask >> (e->type & 63) & 1) e = call_block<Event*>(w->block, e);
    }
    return e;
}

MACH_FILL(NSEvent) {
    c.gone([](Event* e) {
        release(e->window);
        release(e->letters);
        release(e->plain);
    });
    c.at("mouseLocation", [](Class, SEL) -> Point { return app()->mouse; });
    c.at("modifierFlags", [](Class, SEL) -> u64 { return app()->held; });
    c.at("pressedMouseButtons", [](Class, SEL) -> u64 { return app()->buttons >> 1; });
    c.at("doubleClickInterval", [](Class, SEL) -> f64 { return 0.5; });
    c.at("addLocalMonitorForEventsMatchingMask:handler:", [](Class, SEL, u64 mask, void* block) -> id {
        Watcher* w = static_cast<Watcher*>(autorelease(make_object(&EventWatcher.plain)));
        w->mask = mask;
        w->block = block_copy(block);
        App* a = app();
        if (!a->watchers) a->watchers = new_list();
        put(a->watchers, w);
        return w;
    });
    c.at("addGlobalMonitorForEventsMatchingMask:handler:", [](Class, SEL, u64, void*) -> id { return nullptr; });
    c.at("removeMonitor:", [](Class, SEL, id w) {
        Array* all = app()->watchers;
        if (const u64 i = all && w ? place_of(all, w, true) : NOT_FOUND; i != NOT_FOUND) take_out(all, i);
    });
    c.at("otherEventWithType:location:modifierFlags:timestamp:windowNumber:context:subtype:data1:data2:", [](Class, SEL, i64 type, Point p, u64 flags, f64 time, i64, id, i16 sub, i64 a, i64 b) -> id {
        Event* e = new_event(type, nullptr, p, flags);
        e->time = time;
        e->subtype = sub;
        e->first = a;
        e->second = b;
        return e;
    });
    static constexpr auto window_by = [](i64 n) -> Window* {
        const Array* all = app()->windows;
        for (u64 i = 0; all && i < all->count; ++i)
            if (static_cast<Window*>(all->at[i])->number == n) return static_cast<Window*>(all->at[i]);
        return nullptr;
    };
    c.at("mouseEventWithType:location:modifierFlags:timestamp:windowNumber:context:eventNumber:clickCount:pressure:", [](Class, SEL, i64 type, Point p, u64 flags, f64 time, i64 n, id, i64, i64 clicks, f32) -> id {
        Event* e = new_event(type, window_by(n), p, flags);
        e->time = time;
        e->clicks = clicks;
        return e;
    });
    c.at("keyEventWithType:location:modifierFlags:timestamp:windowNumber:context:characters:charactersIgnoringModifiers:isARepeat:keyCode:", [](Class, SEL, i64 type, Point p, u64 flags, f64 time, i64 n, id, Str* a, Str* b, bool again, u16 code) -> id {
        Event* e = new_event(type, window_by(n), p, flags);
        e->time = time;
        e->letters = keep(a);
        e->plain = keep(b);
        e->again = again;
        e->code = code;
        return e;
    });
    c.on("type", [](Event* self, SEL) -> i64 { return self->type; });
    c.on("subtype", [](Event* self, SEL) -> i16 { return static_cast<i16>(self->subtype); });
    c.on("modifierFlags", [](Event* self, SEL) -> u64 { return self->flags; });
    c.on("timestamp", [](Event* self, SEL) -> f64 { return self->time; });
    c.on("window", [](Event* self, SEL) -> id { return self->window; });
    c.on("windowNumber", [](Event* self, SEL) -> i64 { return self->window ? self->window->number : 0; });
    c.on("locationInWindow", [](Event* self, SEL) -> Point { return self->at; });
    c.on("clickCount", [](Event* self, SEL) -> i64 { return self->clicks; });
    c.on("buttonNumber", [](Event* self, SEL) -> i64 { return self->button; });
    c.on("eventNumber", [](Event*, SEL) -> i64 { return 0; });
    c.on("pressure", [](Event* self, SEL) -> f32 { return self->type == LEFT_DOWN || self->type == LEFT_DRAGGED ? 1 : 0; });
    c.on("characters", [](Event* self, SEL) -> id { return self->letters; });
    c.on("charactersIgnoringModifiers", [](Event* self, SEL) -> id { return self->plain; });
    c.on("keyCode", [](Event* self, SEL) -> u16 { return self->code; });
    c.on("isARepeat", [](Event* self, SEL) { return self->again; });
    static constexpr auto lines = [](f64 v) { return v / 20; };
    c.on("deltaX", [](Event* self, SEL) -> f64 { return self->type == SCROLL ? lines(self->dx) : self->dx; });
    c.on("deltaY", [](Event* self, SEL) -> f64 { return self->type == SCROLL ? lines(self->dy) : self->dy; });
    c.on("deltaZ", [](Event*, SEL) -> f64 { return 0; });
    c.on("scrollingDeltaX", [](Event* self, SEL) -> f64 { return self->dx; });
    c.on("scrollingDeltaY", [](Event* self, SEL) -> f64 { return self->dy; });
    c.on("hasPreciseScrollingDeltas", [](Event*, SEL) { return true; });
    for (const char* n : { "phase", "momentumPhase" }) c.on(n, [](Event*, SEL) -> u64 { return 0; });
    c.on("isDirectionInvertedFromDevice", [](Event*, SEL) { return false; });
    c.on("magnification", [](Event* self, SEL) -> f64 { return -self->dx / 100; });
    c.on("data1", [](Event* self, SEL) -> i64 { return self->first; });
    c.on("data2", [](Event* self, SEL) -> i64 { return self->second; });
    c.on("trackingNumber", [](Event* self, SEL) -> i64 { return self->first; });
    c.on("trackingArea", [](Event* self, SEL) -> id { return static_cast<id>(self->with); });
    c.on("userData", [](Event* self, SEL) -> id { return self->with ? static_cast<Tracking*>(self->with)->facts : nullptr; });
    c.on("CGEvent", [](Event*, SEL) -> void* { return nullptr; });
    c.on("description", [](Event* self, SEL) -> id { return text_of("NSEvent: type=%ld loc=(%g,%g) time=%.1f flags=0x%lx", self->type, self->at.x, self->at.y, self->time, self->flags); });
}

MACH_FILL(NSTrackingArea) {
    c.gone([](Tracking* t) { release(t->facts); });
    c.on("initWithRect:options:owner:userInfo:", [](Tracking* self, SEL, Rect r, u64 how, id owner, id facts) -> id {
        self->area = r;
        self->how = how;
        self->owner = owner;
        self->facts = retain(facts);
        return self;
    });
    c.on("rect", [](Tracking* self, SEL) -> Rect { return self->area; });
    c.on("options", [](Tracking* self, SEL) -> u64 { return self->how; });
    c.on("owner", [](Tracking* self, SEL) -> id { return self->owner; });
    c.on("userInfo", [](Tracking* self, SEL) -> id { return self->facts; });
}

inline void layer_changed(Layer* l) {
    if (l->view) spoil(l->view);
}
MACH_FILL(CALayer) {
    c.gone([](Layer* l) {
        release(l->back);
        release(l->edge);
        release(l->contents);
        release(l->name);
        release(l->under);
    });
    c.at("layer", [](Class k, SEL) -> id { return autorelease(send(send(k, SEL_("alloc")), SEL_("init"))); });
    c.on("init", [](Layer* self, SEL) -> id {
        self->alpha = 1;
        return self;
    });
    c.on("setBackgroundColor:", [](Layer* self, SEL, id v) {
        assign(self->back, v);
        layer_changed(self);
    });
    c.on("backgroundColor", [](Layer* self, SEL) -> id { return self->back; });
    c.on("setBorderColor:", [](Layer* self, SEL, id v) {
        assign(self->edge, v);
        layer_changed(self);
    });
    c.on("borderColor", [](Layer* self, SEL) -> id { return self->edge; });
    c.on("setBorderWidth:", [](Layer* self, SEL, f64 v) {
        self->edge_width = v;
        layer_changed(self);
    });
    c.on("borderWidth", [](Layer* self, SEL) -> f64 { return self->edge_width; });
    c.on("setCornerRadius:", [](Layer* self, SEL, f64 v) {
        self->radius = v;
        layer_changed(self);
    });
    c.on("cornerRadius", [](Layer* self, SEL) -> f64 { return self->radius; });
    c.on("setMasksToBounds:", [](Layer* self, SEL, bool v) {
        self->masks = v;
        layer_changed(self);
    });
    c.on("masksToBounds", [](Layer* self, SEL) { return self->masks; });
    c.on("setContents:", [](Layer* self, SEL, id v) {
        assign(self->contents, v);
        layer_changed(self);
    });
    c.on("contents", [](Layer* self, SEL) -> id { return self->contents; });
    c.on("setName:", [](Layer* self, SEL, id v) { assign(self->name, v); });
    c.on("setDelegate:", [](Layer* self, SEL, id v) { self->delegate = v; });
    c.on("setNeedsDisplay", [](Layer* self, SEL) { layer_changed(self); });
    c.on("frame", [](Layer* self, SEL) -> Rect { return self->view ? self->view->frame : self->frame; });
    c.on("setFrame:", [](Layer* self, SEL, Rect r) { self->frame = r; });
    c.on("bounds", [](Layer* self, SEL) -> Rect { return self->view ? self->view->bounds : self->bounds; });
    c.on("setBounds:", [](Layer* self, SEL, Rect r) { self->bounds = r; });
    for (const char* n : { "setShadowOpacity:", "setShadowRadius:", "setShadowOffset:", "setShadowColor:", "setContentsScale:", "setContentsGravity:", "setZPosition:", "setOpacity:", "setShadowPath:", "setActions:", "setAutoresizingMask:", "removeAllAnimations", "addAnimation:forKey:", "setMaskedCorners:", "setCornerCurve:" }) c.on(n, [](id, SEL) {});
}

inline Layer* layer_for(View* v) {
    if (!v->layer) {
        v->layer = make<Layer>(CALayer);
        v->layer->alpha = 1;
        v->layer->view = v;
    }
    return v->layer;
}

/// A view under a hidden one is out of sight too, and hears of it.
inline void tell_hidden(View* v, bool gone) {
    keep(v);
    send<void>(v, gone ? SEL_("viewDidHide") : SEL_("viewDidUnhide"));
    const u64 n = v->under ? v->under->count : 0;
    for (u64 i = 0; v->under && i < n && i < v->under->count; ++i)
        if (View* u = static_cast<View*>(v->under->at[i]); !u->hidden) tell_hidden(u, gone);
    release(v);
}

MACH_FILL(NSView) {
    c.gone([](View* v) {
        for (u64 i = 0; v->under && i < v->under->count; ++i) {
            View* u = static_cast<View*>(v->under->at[i]);
            u->above = nullptr;
            u->next = nullptr;
            tell_window(u, nullptr);
        }
        release(v->under);
        if (v->layer) v->layer->view = nullptr;
        release(v->layer);
        release(v->tip);
        release(v->name);
        for (Tracking* t : v->tracks) release(t);
        v->tracks.drop();
        for (const CursorPlace& p : v->cursors) release(p.cursor);
        v->cursors.drop();
    });
    c.on("initWithFrame:", [](View* self, SEL, Rect r) -> id {
        self = static_cast<View*>(send_above(NSView, self, SEL_("init")));
        if (!self) return nullptr;
        self->frame = r;
        self->bounds = { 0, 0, r.w, r.h };
        self->alpha = 1;
        self->tag = -1;
        self->keeps_children = false;
        self->needs_layout = true;
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithFrame:"), Rect{}); });
    c.on("initWithCoder:", [](id self, SEL, id) -> id { return send(self, SEL_("initWithFrame:"), Rect{}); });
    c.at("focusView", [](Class, SEL) -> id { return nullptr; });
    c.at("defaultMenu", [](Class, SEL) -> id { return nullptr; });
    c.on("frame", [](View* self, SEL) -> Rect { return self->frame; });
    c.on("bounds", [](View* self, SEL) -> Rect { return self->bounds; });
    c.on("setFrameOrigin:", [](View* self, SEL, Point p) {
        if (p.x == self->frame.x && p.y == self->frame.y) return;
        spoil(self);
        self->frame.x = p.x;
        self->frame.y = p.y;
        spoil(self);
        if (!self->quiet_frame) post_note("NSViewFrameDidChangeNotification", self);
    });
    c.on("setFrameSize:", [](View* self, SEL, Size s) {
        const Size was{ self->frame.w, self->frame.h };
        if (s.w == was.w && s.h == was.h) return;
        spoil(self);
        self->frame.w = s.w;
        self->frame.h = s.h;
        if (!self->scaled) {
            self->bounds.w = s.w;
            self->bounds.h = s.h;
        }
        self->needs_layout = true;
        send<void>(self, SEL_("resizeSubviewsWithOldSize:"), was);
        spoil(self);
        if (!self->quiet_frame) post_note("NSViewFrameDidChangeNotification", self);
        if (self->window) send<void>(self, SEL_("updateTrackingAreas"));
        for (const CursorPlace& p : self->cursors) release(p.cursor);
        self->cursors.drop();
    });
    c.on("setFrame:", [](View* self, SEL, Rect r) {
        send<void>(self, SEL_("setFrameOrigin:"), Point{ r.x, r.y });
        send<void>(self, SEL_("setFrameSize:"), Size{ r.w, r.h });
    });
    c.on("setBoundsOrigin:", [](View* self, SEL, Point p) {
        if (p.x == self->bounds.x && p.y == self->bounds.y) return;
        self->bounds.x = p.x;
        self->bounds.y = p.y;
        spoil(self);
        if (!self->quiet_bounds) post_note("NSViewBoundsDidChangeNotification", self);
    });
    c.on("setBoundsSize:", [](View* self, SEL, Size s) {
        self->bounds.w = s.w;
        self->bounds.h = s.h;
        self->scaled = s.w != self->frame.w || s.h != self->frame.h;
        spoil(self);
        if (!self->quiet_bounds) post_note("NSViewBoundsDidChangeNotification", self);
    });
    c.on("setBounds:", [](View* self, SEL, Rect r) {
        send<void>(self, SEL_("setBoundsOrigin:"), Point{ r.x, r.y });
        send<void>(self, SEL_("setBoundsSize:"), Size{ r.w, r.h });
    });
    c.on("scaleUnitSquareToSize:", [](View* self, SEL, Size s) {
        if (s.w > 0 && s.h > 0) send<void>(self, SEL_("setBoundsSize:"), Size{ self->bounds.w / s.w, self->bounds.h / s.h });
    });
    c.on("resizeSubviewsWithOldSize:", [](View* self, SEL, Size was) {
        for (u64 i = 0; !self->keeps_children && self->under && i < self->under->count; ++i) send<void>(self->under->at[i], SEL_("resizeWithOldSuperviewSize:"), was);
    });
    c.on("resizeWithOldSuperviewSize:", [](View* self, SEL, Size was) {
        if (!self->above || !self->stretch) return;
        Rect r = self->frame;
        const u32 m = self->stretch;
        stretch(self->above->frame.w - was.w, was.w, r.x, r.w, m & 1, m & 2, m & 4);
        stretch(self->above->frame.h - was.h, was.h, r.y, r.h, m & 8, m & 16, m & 32);
        send<void>(self, SEL_("setFrame:"), r);
    });
    c.on("autoresizingMask", [](View* self, SEL) -> u64 { return self->stretch; });
    c.on("setAutoresizingMask:", [](View* self, SEL, u64 v) { self->stretch = static_cast<u32>(v); });
    c.on("autoresizesSubviews", [](View* self, SEL) { return !self->keeps_children; });
    c.on("setAutoresizesSubviews:", [](View* self, SEL, bool v) { self->keeps_children = !v; });
    c.on("superview", [](View* self, SEL) -> id { return self->above; });
    c.on("subviews", [](View* self, SEL) -> id { return later(self->under ? new_array(self->under->at, self->under->count) : new_array(nullptr, 0)); });
    c.on("setSubviews:", [](View* self, SEL, Array* a) {
        while (self->under && self->under->count) send<void>(self->under->at[self->under->count - 1], SEL_("removeFromSuperview"));
        for (u64 i = 0; a && i < a->count; ++i) send<void>(self, SEL_("addSubview:"), a->at[i]);
    });
    c.on("window", [](View* self, SEL) -> id { return self->window; });
    c.on("addSubview:", [](View* self, SEL, View* v) {
        if (v) add_view(self, v, ~0ull);
    });
    c.on("addSubview:positioned:relativeTo:", [](View* self, SEL, View* v, i64 how, View* other) {
        const u64 at = other && self->under ? place_of(self->under, other, true) : NOT_FOUND;
        add_view(self, v, at == NOT_FOUND ? (how < 0 ? 0 : ~0ull) : how < 0 ? at : at + 1);
    });
    c.on("replaceSubview:with:", [](View* self, SEL, View* old, View* v) {
        const u64 at = self->under ? place_of(self->under, old, true) : NOT_FOUND;
        if (at == NOT_FOUND) return;
        send<void>(old, SEL_("removeFromSuperview"));
        add_view(self, v, at);
    });
    for (const char* n : { "removeFromSuperview", "removeFromSuperviewWithoutNeedingDisplay" }) c.on(n, [](View* self, SEL) {
        View* to = self->above;
        if (!to) return;
        keep(self);
        spoil(self);
        send<void>(to, SEL_("willRemoveSubview:"), self);
        send<void>(self, SEL_("viewWillMoveToSuperview:"), static_cast<id>(nullptr));
        self->above = nullptr;
        self->next = nullptr;
        tell_window(self, nullptr);
        if (const u64 at = to->under ? place_of(to->under, self, true) : NOT_FOUND; at != NOT_FOUND) take_out(to->under, at);
        send<void>(self, SEL_("viewDidMoveToSuperview"));
        later(self);
    });
    for (const char* n : { "viewWillMoveToWindow:", "viewWillMoveToSuperview:", "didAddSubview:", "willRemoveSubview:" }) c.on(n, [](id, SEL, id) {});
    for (const char* n : { "viewDidMoveToWindow", "viewDidMoveToSuperview", "viewWillDraw", "updateTrackingAreas", "resetCursorRects", "layout", "updateConstraints", "updateLayer", "viewDidEndLiveResize", "viewWillStartLiveResize", "viewDidHide", "viewDidUnhide", "viewDidChangeEffectiveAppearance", "viewDidChangeBackingProperties", "updateConstraintsForSubtreeIfNeeded" }) c.on(n, [](id, SEL) {});
    c.on("isDescendantOf:", [](View* self, SEL, View* o) { return is_under(self, o); });
    c.on("ancestorSharedWithView:", [](View* self, SEL, View* o) -> id {
        for (View* v = self; v; v = v->above)
            if (is_under(o, v)) return v;
        return nullptr;
    });
    c.on("viewWithTag:", [](View* self, SEL, i64 tag) -> id {
        View* found = nullptr;
        each_view(self, [&](View* v) {
            if (!found && send<i64>(v, SEL_("tag")) == tag) found = v;
        });
        return found;
    });
    c.on("tag", [](View* self, SEL) -> i64 { return self->tag; });
    c.on("isFlipped", [](View*, SEL) { return false; });
    for (const char* n : { "isOpaque", "wantsUpdateLayer", "acceptsFirstMouse:", "mouseDownCanMoveWindow", "inLiveResize", "needsPanelToBecomeKey", "isInFullScreenMode", "wantsDefaultClipping", "preservesContentDuringLiveResize", "isDrawingFindIndicator", "allowsVibrancy", "hasAmbiguousLayout" }) c.on(n, [](View*, SEL) { return false; });
    c.on("isHidden", [](View* self, SEL) { return self->hidden; });
    c.on("isHiddenOrHasHiddenAncestor", [](View* self, SEL) {
        for (const View* v = self; v; v = v->above)
            if (v->hidden) return true;
        return false;
    });
    c.on("setHidden:", [](View* self, SEL, bool v) {
        if (self->hidden == v) return;
        if (v) spoil(self);
        self->hidden = v;
        if (!v) spoil(self);
        if (v && self->window && is_a(self->window->first, NSView) && is_under(static_cast<View*>(self->window->first), self)) (void)send<bool>(self->window, SEL_("makeFirstResponder:"), static_cast<id>(nullptr));
        if (!self->above || !send<bool>(self->above, SEL_("isHiddenOrHasHiddenAncestor"))) tell_hidden(self, v);
    });
    c.on("alphaValue", [](View* self, SEL) -> f64 { return self->alpha; });
    c.on("setAlphaValue:", [](View* self, SEL, f64 v) {
        self->alpha = v < 0 ? 0 : v > 1 ? 1 : v;
        if (self->above) spoil(self->above, self->frame);
    });
    c.on("needsDisplay", [](View* self, SEL) { return self->window && !self->window->dirty.empty(); });
    c.on("setNeedsDisplay:", [](View* self, SEL, bool v) {
        if (v) spoil(self);
    });
    c.on("setNeedsDisplayInRect:", [](View* self, SEL, Rect r) { spoil(self, r); });
    static constexpr auto now = [](View* v) {
        if (v->window) paint_window(v->window);
    };
    c.on("display", [](View* self, SEL) {
        spoil(self);
        now(self);
    });
    c.on("displayIfNeeded", [](View* self, SEL) { now(self); });
    c.on("displayRect:", [](View* self, SEL, Rect r) {
        spoil(self, r);
        now(self);
    });
    c.on("drawRect:", [](View*, SEL, Rect) {});
    c.on("visibleRect", [](View* self, SEL) -> Rect {
        Rect r = self->bounds;
        Matrix m{};
        for (View* v = self; v->above; v = v->above) {
            m = m.then(placed(v));
            r = common(r, m.back().on(v->above->bounds));
        }
        return r;
    });
    c.on("getRectsBeingDrawn:count:", [](View* self, SEL, const Rect** to, i64* n) {
        static constinit Rect one{};
        Context* g = now_drawing();
        one = g ? common(self->bounds, clip_bounds(g)) : self->bounds;
        *to = &one;
        *n = 1;
    });
    c.on("needsToDrawRect:", [](View* self, SEL, Rect r) {
        Context* g = now_drawing();
        return !g || common(r, common(self->bounds, clip_bounds(g))).w > 0;
    });
    c.on("lockFocusIfCanDraw", [](View*, SEL) { return false; });
    c.on("canDraw", [](View* self, SEL) { return self->window && self->window->pane.talk > 0; });
    for (const char* n : { "lockFocus", "unlockFocus" }) c.on(n, [](View*, SEL) {});
    c.on("needsLayout", [](View* self, SEL) { return self->needs_layout; });
    c.on("setNeedsLayout:", [](View* self, SEL, bool v) { self->needs_layout = self->needs_layout || v; });
    c.on("layoutSubtreeIfNeeded", [](View* self, SEL) { lay_views(self); });
    c.on("setNeedsUpdateConstraints:", [](View*, SEL, bool) {});
    c.on("translatesAutoresizingMaskIntoConstraints", [](View*, SEL) { return true; });
    for (const char* n : { "convertPoint:fromView:", "convertPoint:toView:" }) {
        if (n[13] == 'f') c.on(n, [](View* self, SEL, Point p, View* o) -> Point { return between_views(o, self).on(p); });
        else c.on(n, [](View* self, SEL, Point p, View* o) -> Point { return between_views(self, o).on(p); });
    }
    c.on("convertRect:fromView:", [](View* self, SEL, Rect r, View* o) -> Rect { return between_views(o, self).on(r); });
    c.on("convertRect:toView:", [](View* self, SEL, Rect r, View* o) -> Rect { return between_views(self, o).on(r); });
    static constexpr auto turned_size = [](const Matrix& m, Size s) -> Size {
        const Point p = m.turned({ s.w, s.h });
        return { fabs(p.x), fabs(p.y) };
    };
    c.on("convertSize:fromView:", [](View* self, SEL, Size s, View* o) -> Size { return turned_size(between_views(o, self), s); });
    c.on("convertSize:toView:", [](View* self, SEL, Size s, View* o) -> Size { return turned_size(between_views(self, o), s); });
    static constexpr auto larger = [](View* v, Rect r, bool up) -> Rect {
        const f64 s = up ? scale_of(v->window) : 1 / scale_of(v->window);
        return { r.x * s, r.y * s, r.w * s, r.h * s };
    };
    c.on("convertRectToBacking:", [](View* self, SEL, Rect r) -> Rect { return larger(self, r, true); });
    c.on("convertRectFromBacking:", [](View* self, SEL, Rect r) -> Rect { return larger(self, r, false); });
    c.on("convertSizeToBacking:", [](View* self, SEL, Size s) -> Size { return { s.w * scale_of(self->window), s.h * scale_of(self->window) }; });
    c.on("convertPointToBacking:", [](View* self, SEL, Point p) -> Point { return { p.x * scale_of(self->window), p.y * scale_of(self->window) }; });
    c.on("centerScanRect:", [](View* self, SEL, Rect r) -> Rect {
        const f64 s = scale_of(self->window);
        const auto even = [s](f64 v) { return floor(v * s + 0.5) / s; };
        return { even(r.x), even(r.y), even(r.x + r.w) - even(r.x), even(r.y + r.h) - even(r.y) };
    });
    c.on("backingAlignedRect:options:", [](View*, SEL, Rect r, u64) -> Rect { return { floor(r.x), floor(r.y), ceil(r.x + r.w) - floor(r.x), ceil(r.y + r.h) - floor(r.y) }; });
    c.on("hitTest:", [](View* self, SEL, Point p) -> id { return hit(self, p); });
    c.on("mouse:inRect:", [](View*, SEL, Point p, Rect r) { return within_box(p, r); });
    c.on("addTrackingArea:", [](View* self, SEL, Tracking* t) { add_tracking(self, t); });
    c.on("removeTrackingArea:", [](View* self, SEL, Tracking* t) {
        for (u64 i = 0; i < self->tracks.count; ++i)
            if (self->tracks[i] == t) {
                self->tracks.remove(i);
                return release(t);
            }
    });
    c.on("trackingAreas", [](View* self, SEL) -> id { return later(new_array(reinterpret_cast<id const*>(self->tracks.at), self->tracks.count)); });
    c.on("addTrackingRect:owner:userData:assumeInside:", [](View* self, SEL, Rect r, id owner, void* with, bool inside) -> i64 {
        static constinit i64 number = 0;
        Tracking* t = later(make<Tracking>(NSTrackingArea));
        t->area = r;
        t->how = 1 | 0x80;
        t->owner = owner;
        (void)with;
        t->inside = inside;
        t->number = ++number;
        add_tracking(self, t);
        return t->number;
    });
    c.on("removeTrackingRect:", [](View* self, SEL, i64 number) {
        for (u64 i = 0; i < self->tracks.count; ++i)
            if (self->tracks[i]->number == number) {
                Tracking* t = self->tracks[i];
                self->tracks.remove(i);
                return release(t);
            }
    });
    c.on("addCursorRect:cursor:", [](View* self, SEL, Rect r, id cursor) { self->cursors.push({ r, retain(cursor) }); });
    c.on("discardCursorRects", [](View* self, SEL) {
        for (const CursorPlace& p : self->cursors) release(p.cursor);
        self->cursors.drop();
    });
    c.on("toolTip", [](View* self, SEL) -> id { return self->tip; });
    c.on("setToolTip:", [](View* self, SEL, id v) { assign(self->tip, v); });
    c.on("identifier", [](View* self, SEL) -> id { return self->name; });
    c.on("setIdentifier:", [](View* self, SEL, id v) { assign(self->name, v); });
    c.on("wantsLayer", [](View* self, SEL) { return self->wants_layer; });
    c.on("setWantsLayer:", [](View* self, SEL, bool v) {
        self->wants_layer = v;
        if (v && !self->layer) {
            const id made = send(self, SEL_("makeBackingLayer"));
            if (made && is_a(made, CALayer)) {
                self->layer = static_cast<Layer*>(retain(made));
                self->layer->view = self;
            } else (void)layer_for(self);
        }
        spoil(self);
    });
    c.on("makeBackingLayer", [](View*, SEL) -> id { return send(CALayer, SEL_("layer")); });
    c.on("layer", [](View* self, SEL) -> id { return self->layer; });
    c.on("setLayer:", [](View* self, SEL, Layer* l) {
        if (self->layer) self->layer->view = nullptr;
        assign(self->layer, l);
        if (l) l->view = self;
        spoil(self);
    });
    c.on("canBecomeKeyView", [](View* self, SEL) { return send<bool>(self, SEL_("acceptsFirstResponder")); });
    c.on("nextKeyView", [](View* self, SEL) -> id { return self->next_key; });
    c.on("setNextKeyView:", [](View* self, SEL, View* v) { self->next_key = v; });
    c.on("nextValidKeyView", [](View* self, SEL) -> id { return self->next_key; });
    c.on("performKeyEquivalent:", [](View* self, SEL name, Event* e) {
        for (u64 i = 0; self->under && i < self->under->count; ++i)
            if (!static_cast<View*>(self->under->at[i])->hidden && send<bool>(self->under->at[i], name, e)) return true;
        return false;
    });
    c.on("rightMouseDown:", [](View* self, SEL name, Event* e) {
        const id m = send(self, SEL_("menuForEvent:"), e);
        if (m) return pop_menu(static_cast<Menu*>(m), e, self);
        if (self->next) send<void>(self->next, name, e);
    });
    c.on("menuForEvent:", [](View* self, SEL, Event*) -> id { return static_cast<id>(self->menu); });
    c.on("scrollPoint:", [](View* self, SEL, Point p) {
        for (View* v = self->above; v; v = v->above)
            if (answers(v, SEL_("scrollToPoint:"))) {
                send<void>(v, SEL_("scrollToPoint:"), between_views(self, v).on(p));
                if (v->above && answers(v->above, SEL_("reflectScrolledClipView:"))) send<void>(v->above, SEL_("reflectScrolledClipView:"), v);
                return;
            }
    });
    c.on("scrollRectToVisible:", [](View* self, SEL, Rect r) {
        for (View* v = self->above; v; v = v->above) {
            if (!answers(v, SEL_("scrollToPoint:"))) continue;
            const Rect in = between_views(self, v).on(r);
            Point p{ v->bounds.x, v->bounds.y };
            if (in.x + in.w > p.x + v->bounds.w) p.x = in.x + in.w - v->bounds.w;
            if (in.x < p.x) p.x = in.x;
            if (in.y + in.h > p.y + v->bounds.h) p.y = in.y + in.h - v->bounds.h;
            if (in.y < p.y) p.y = in.y;
            if (p.x == v->bounds.x && p.y == v->bounds.y) return false;
            send<void>(v, SEL_("scrollToPoint:"), p);
            if (v->above && answers(v->above, SEL_("reflectScrolledClipView:"))) send<void>(v->above, SEL_("reflectScrolledClipView:"), v);
            return true;
        }
        return false;
    });
    c.on("autoscroll:", [](View* self, SEL, Event* e) {
        const Point p = to_base(self).back().on(e->at);
        return send<bool>(self, SEL_("scrollRectToVisible:"), Rect{ p.x, p.y, 1, 1 });
    });
    c.on("enclosingScrollView", [](View* self, SEL) -> id {
        for (View* v = self->above; v; v = v->above)
            if (answers(v, SEL_("documentVisibleRect"))) return v;
        return nullptr;
    });
    c.on("postsFrameChangedNotifications", [](View* self, SEL) { return !self->quiet_frame; });
    c.on("setPostsFrameChangedNotifications:", [](View* self, SEL, bool v) { self->quiet_frame = !v; });
    c.on("postsBoundsChangedNotifications", [](View* self, SEL) { return !self->quiet_bounds; });
    c.on("setPostsBoundsChangedNotifications:", [](View* self, SEL, bool v) { self->quiet_bounds = !v; });
    c.on("intrinsicContentSize", [](View*, SEL) -> Size { return { -1, -1 }; });
    c.on("fittingSize", [](View* self, SEL) -> Size {
        const Size s = send<Size>(self, SEL_("intrinsicContentSize"));
        return { s.w >= 0 ? s.w : self->frame.w, s.h >= 0 ? s.h : self->frame.h };
    });
    c.on("sortSubviewsUsingFunction:context:", [](View*, SEL, void*, void*) {});
    c.on("dataWithPDFInsideRect:", [](View*, SEL, Rect) -> id { return nullptr; });
}

MACH_FILL(RootView) {}

MACH_FILL(NSScreen) {
    c.at("mainScreen", [](Class, SEL) -> id {
        static constinit Screen* one = nullptr;
        desk::look();
        if (!one) one = make<Screen>(NSScreen);
        return one;
    });
    c.at("screens", [](Class, SEL) -> id {
        const id one = send(NSScreen, SEL_("mainScreen"));
        return later(new_array(&one, 1));
    });
    c.at("deepestScreen", [](Class, SEL) -> id { return send(NSScreen, SEL_("mainScreen")); });
    static constexpr auto whole = [](id, SEL) -> Rect { return { 0, 0, floor(desk::g_door.w / g_scale), floor(desk::g_door.h / g_scale) }; };
    for (const char* n : { "frame", "visibleFrame" }) c.on(n, whole);
    c.on("backingScaleFactor", [](id, SEL) -> f64 { return g_scale; });
    c.on("deviceDescription", [](id, SEL) -> id { return later(new_dict()); });
    c.on("localizedName", [](id, SEL) -> id { return text("Desk"); });
    c.on("maximumFramesPerSecond", [](id, SEL) -> i64 { return 60; });
}

template <u8 SHAPE>
id cursor_of(Class, SEL) {
    static constinit Cursor* one = nullptr;
    if (!one) {
        one = make<Cursor>(NSCursor);
        one->shape = SHAPE;
    }
    return one;
}
inline void show_cursor() {
    if (Window* w = app()->key; w && w->pane.talk > 0) set_cursor(w, g_cursor ? g_cursor->shape : 0);
}
MACH_FILL(NSCursor) {
    c.at("arrowCursor", +cursor_of<0>);
    c.at("pointingHandCursor", +cursor_of<1>);
    c.at("IBeamCursor", +cursor_of<2>);
    c.at("crosshairCursor", +cursor_of<3>);
    for (const char* n : { "openHandCursor", "closedHandCursor" }) c.at(n, +cursor_of<4>);
    for (const char* n : { "resizeLeftRightCursor", "resizeLeftCursor", "resizeRightCursor" }) c.at(n, +cursor_of<5>);
    for (const char* n : { "resizeUpDownCursor", "resizeUpCursor", "resizeDownCursor" }) c.at(n, +cursor_of<6>);
    for (const char* n : { "operationNotAllowedCursor", "disappearingItemCursor", "contextualMenuCursor", "dragCopyCursor", "dragLinkCursor" }) c.at(n, +cursor_of<0>);
    c.at("currentCursor", [](Class, SEL) -> id { return g_cursor ? g_cursor : cursor_of<0>(nullptr, nullptr); });
    c.at("hide", [](Class, SEL) {
        ++g_cursor_hidden;
        show_cursor();
    });
    c.at("unhide", [](Class, SEL) {
        if (g_cursor_hidden) --g_cursor_hidden;
        show_cursor();
    });
    c.at("setHiddenUntilMouseMoves:", [](Class, SEL, bool) {});
    c.at("pop", [](Class, SEL) {
        let_go(g_cursor);
        show_cursor();
    });
    c.on("initWithImage:hotSpot:", [](id self, SEL, id, Point) -> id { return self; });
    for (const char* n : { "set", "push" }) c.on(n, [](Cursor* self, SEL) {
        assign(g_cursor, self);
        show_cursor();
    });
    c.on("pop", [](Cursor*, SEL) {
        let_go(g_cursor);
        show_cursor();
    });
}

}
