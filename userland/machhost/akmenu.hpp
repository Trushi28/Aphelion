#pragma once
#include "akview.hpp"

namespace mach::oc {

struct Strip : View {
    i64 open, hot;
};
MACH_KIND(NSMenu, NSObject, Menu)
MACH_KIND(NSMenuItem, NSObject, Item)
MACH_KIND_AS(MenuStrip, "NSMenuStrip", &NSView, sizeof(Strip))

constexpr f64 STRIP_HIGH = 26, ROW_HIGH = 22, LINE_HIGH = 9, MENU_EDGE = 5, STRIP_GAP = 10;

inline Font* menu_font() {
    static constinit Font* one = nullptr;
    if (!one) one = keep(system_font(13));
    return one;
}
inline Item* item_at(const Menu* m, u64 i) { return m->items && i < m->items->count ? static_cast<Item*>(m->items->at[i]) : nullptr; }
inline u64 items_of(const Menu* m) { return m && m->items ? m->items->count : 0; }
inline Str* name_of_item(const Item* i) { return i->fancy ? i->fancy->text : i->title ? i->title : text(""); }

inline Item* new_item(Str* title, SEL action, Str* key) {
    Item* i = later(make<Item>(NSMenuItem));
    i->title = keep(title);
    i->key = keep(key);
    i->action = action;
    i->mask = COMMAND;
    return i;
}

/// Who answers an action that names nobody: the chain of the key window, the main window, the program.
inline id answers_action(SEL name, id target, id from) {
    if (target) return answers(target, name) ? target : nullptr;
    App* a = app();
    const auto chain = [name](Window* w) -> id {
        if (!w) return nullptr;
        for (id r = w->first ? w->first : static_cast<id>(w); r; r = is_a(r, NSResponder) ? static_cast<Responder*>(r)->next : nullptr)
            if (answers(r, name)) return r;
        if (answers(w, name)) return w;
        return answers(w->delegate, name) ? w->delegate : nullptr;
    };
    (void)from;
    if (const id r = chain(a->key)) return r;
    if (a->main != a->key)
        if (const id r = chain(a->main)) return r;
    if (answers(a, name)) return a;
    return answers(a->delegate, name) ? a->delegate : nullptr;
}
inline bool send_action(SEL name, id target, id from) {
    const id to = name ? answers_action(name, target, from) : nullptr;
    if (!to) return false;
    send<void>(to, name, from);
    return true;
}

/// Greys out what nobody would answer, unless the program looks after that itself.
inline void refresh(Menu* m) {
    if (answers(m->delegate, SEL_("menuNeedsUpdate:"))) send<void>(m->delegate, SEL_("menuNeedsUpdate:"), m);
    if (m->by_hand) return;
    for (u64 k = 0; k < items_of(m); ++k) {
        Item* i = item_at(m, k);
        if (i->line || i->under) continue;
        const id to = i->action ? answers_action(i->action, i->target, i) : nullptr;
        bool on = to != nullptr;
        if (on && answers(to, SEL_("validateMenuItem:"))) on = send<bool>(to, SEL_("validateMenuItem:"), i);
        else if (on && answers(to, SEL_("validateUserInterfaceItem:"))) on = send<bool>(to, SEL_("validateUserInterfaceItem:"), i);
        i->disabled = !on;
    }
}
inline void choose(Item* i) {
    if (!i || i->disabled || i->line) return;
    keep(i);
    if (i->action) (void)send_action(i->action, i->target, i);
    release(i);
}
inline bool key_fits(const Item* i, const Event* e) {
    if (!i->key || !i->key->count || !e->plain || !e->plain->count) return false;
    const u32 want = unit(i->key, 0), got = unit(e->plain, 0);
    u64 mask = i->mask;
    if (want < 0x80 && want >= 'A' && want <= 'Z') mask |= SHIFT;
    if (lower(want) != lower(got) && !(want == 8 && got == 127)) return false;
    const u64 held = e->flags & MODIFIERS;
    if (held == mask) return true;
    return held == (mask | SHIFT) && lower(got) == upper(got);
}
inline bool menu_key(Menu* m, Event* e) {
    if (!m) return false;
    for (u64 k = 0; k < items_of(m); ++k)
        if (Item* i = item_at(m, k); i->under && menu_key(i->under, e)) return true;
    for (u64 k = 0; k < items_of(m); ++k) {
        Item* i = item_at(m, k);
        if (i->hidden || i->line || i->under || !key_fits(i, e)) continue;
        refresh(m);
        if (i->disabled) return false;
        choose(i);
        return true;
    }
    return false;
}

inline Str* key_text(const Item* i) {
    if (!i->key || !i->key->count) return nullptr;
    const u32 u = unit(i->key, 0);
    const u64 mask = i->mask | (u >= 'A' && u <= 'Z' ? SHIFT : 0);
    Str* s = later(new_text(NSMutableString, 24));
    const auto add = [s](const char* t) { append(s, text(t)); };
    if (mask & CONTROL) add("Star+");
    if (mask & COMMAND) add("Ctrl+");
    if (mask & OPTION) add("Alt+");
    if (mask & SHIFT) add("Shift+");
    switch (u) {
        case 13: add("Enter"); break;
        case 27: add("Esc"); break;
        case 9: add("Tab"); break;
        case ' ': add("Space"); break;
        case 8:
        case 127: add("Backspace"); break;
        case 0xF700: add("Up"); break;
        case 0xF701: add("Down"); break;
        case 0xF702: add("Left"); break;
        case 0xF703: add("Right"); break;
        case 0xF728: add("Del"); break;
        default:
            if (u >= 0xF704 && u <= 0xF70F) append(s, text_of("F%u", u - 0xF703));
            else append(s, letters_text(upper(u)));
    }
    return s;
}

/// One open menu: a leaf of the pane it belongs to.
struct OpenMenu {
    Menu* menu;
    desk::Pane pane;
    i64 hot;
    bool dirty;
    f64 wide, high;
    f64 marks, keys;
    i64 opened;
    i64 shows;
};
inline f64 row_high(const Item* i) { return i->hidden ? 0 : i->line ? LINE_HIGH : ROW_HIGH; }
inline f64 row_top(const Menu* m, u64 at) {
    f64 y = MENU_EDGE;
    for (u64 k = 0; k < at; ++k) y += row_high(item_at(m, k));
    return y;
}
inline void measure_menu(OpenMenu& o) {
    f64 names = 0, keys = 0;
    for (u64 k = 0; k < items_of(o.menu); ++k) {
        const Item* i = item_at(o.menu, k);
        if (i->hidden || i->line) continue;
        names = most(names, label_width(name_of_item(i), menu_font()) + static_cast<f64>(i->indent) * 12 + (i->image ? 20 : 0));
        keys = most(keys, i->under ? 14.0 : label_width(key_text(i), menu_font()));
    }
    o.keys = keys;
    o.wide = most(ceil(24 + names + (keys > 0 ? 24 + keys : 0) + 14), most(o.menu->least_wide, 60.0));
    o.high = row_top(o.menu, items_of(o.menu)) + MENU_EDGE;
}
inline void paint_menu(OpenMenu& o) {
    if (!o.dirty || !o.pane.ours || o.pane.talk <= 0) return;
    o.dirty = false;
    const f64 s = o.pane.scale / 100.0;
    const PoolGuard pool;
    Context* g = later(new_context({ o.pane.sheet, o.pane.w, o.pane.h, o.pane.w }, { s, 0, 0, s, 0, 0 }, true, false));
    const Drawing d(g);
    fill_mask(g, { 0, 0, o.pane.w, o.pane.h, nullptr }, draw::colour(look::PAPER));
    const Rect all{ 0, 0, o.pane.w / s, o.pane.h / s };
    ring_round(g, all, 0, 1, draw::colour(look::LINE));
    f64 y = MENU_EDGE;
    for (u64 k = 0; k < items_of(o.menu); ++k) {
        const Item* i = item_at(o.menu, k);
        const f64 h = row_high(i);
        if (i->line) fill_box(g, { 10, y + floor(h / 2), all.w - 20, 1 }, draw::colour(look::SOFT));
        else if (!i->hidden) {
            const bool hot = static_cast<i64>(k) == o.hot && !i->disabled;
            if (hot) fill_round(g, { 4, y, all.w - 8, h }, 5, draw::colour(look::ACCENT));
            const Colour ink = draw::colour(hot ? 0xFFFFFF : i->disabled ? look::FAINT : look::INK);
            if (i->state == 1) {
                draw::Brief<draw::Path> p;
                p.start({ 9, y + 11 });
                p.line({ 12, y + 14.5 });
                p.line({ 17.5, y + 7.5 });
                draw::Pen pen;
                pen.width = 1.6;
                stroke_path(g, p, g->now.m, pen, s, ink);
            } else if (i->state == -1) fill_box(g, { 9.5, y + 10, 8, 1.5 }, ink);
            f64 x = 22 + static_cast<f64>(i->indent) * 12;
            if (i->image) {
                draw_picture(g, i->image, { x, y + 3, 16, 16 }, {}, i->disabled ? 0.4 : 1, draw::Blend::Normal, true);
                x += 20;
            }
            draw_label(name_of_item(i), { x, y, all.w - x - 8, h }, menu_font(), ink);
            if (i->under) {
                draw::Brief<draw::Path> p;
                p.start({ all.w - 16, y + 6.5 });
                p.line({ all.w - 11.5, y + 11 });
                p.line({ all.w - 16, y + 15.5 });
                draw::Pen pen;
                pen.width = 1.5;
                stroke_path(g, p, g->now.m, pen, s, ink);
            } else if (Str* t = key_text(i)) draw_label(t, { all.w - 14 - o.keys, y, o.keys + 2, h }, menu_font(), hot ? ink : draw::colour(look::FAINT));
        }
        y += h;
    }
    desk::hand_over(o.pane, { 0, 0, o.pane.w, o.pane.h });
}

struct Tracker {
    List<OpenMenu*> open;
    Window* window;
    Strip* strip;
    Item* chosen;
    bool done, was_down, moved;
    i64 next_strip;
};
inline constinit Tracker* g_tracker = nullptr;

inline bool open_menu(Tracker& t, Menu* m, desk::Pane* to, draw::Area from, bool beside) {
    refresh(m);
    if (!items_of(m)) return false;
    if (answers(m->delegate, SEL_("menuWillOpen:"))) send<void>(m->delegate, SEL_("menuWillOpen:"), m);
    OpenMenu* o = static_cast<OpenMenu*>(calloc(1, sizeof(OpenMenu)));
    o->menu = keep(m);
    o->hot = o->opened = -1;
    measure_menu(*o);
    const f64 s = to->scale / 100.0;
    o->pane.leaf = true;
    o->pane.to = to;
    o->pane.from = from;
    o->pane.beside = beside;
    o->pane.want_w = static_cast<i32>(ceil(o->wide * s));
    o->pane.want_h = static_cast<i32>(ceil(o->high * s));
    o->dirty = true;
    if (!desk::open_pane(o->pane)) {
        release(m);
        free(o);
        return false;
    }
    t.open.push(o);
    return true;
}
inline void shut_menus(Tracker& t, u64 keep_) {
    while (t.open.count > keep_) {
        OpenMenu* o = t.open[t.open.count - 1];
        t.open.remove(t.open.count - 1);
        desk::close_pane(o->pane);
        if (answers(o->menu->delegate, SEL_("menuDidClose:"))) send<void>(o->menu->delegate, SEL_("menuDidClose:"), o->menu);
        release(o->menu);
        free(o);
    }
    if (keep_ && keep_ <= t.open.count) t.open[keep_ - 1]->opened = -1;
}
inline void open_under(Tracker& t, u64 level, i64 k) {
    OpenMenu* o = t.open[level];
    if (o->opened == k && t.open.count > level + 1) return;
    shut_menus(t, level + 1);
    const Item* i = k >= 0 ? item_at(o->menu, static_cast<u64>(k)) : nullptr;
    if (!i || !i->under || i->disabled) return;
    const f64 s = o->pane.scale / 100.0, y = row_top(o->menu, static_cast<u64>(k));
    if (open_menu(t, i->under, &o->pane, { 2, static_cast<i32>((y - MENU_EDGE) * s), o->pane.w - 2, static_cast<i32>((y + ROW_HIGH) * s) }, true)) o->opened = k;
}
inline i64 row_under(const OpenMenu& o, i32 x, i32 y) {
    const f64 s = o.pane.scale / 100.0, py = y / s;
    if (x < 0 || y < 0 || x >= o.pane.w || y >= o.pane.h) return -1;
    f64 top = MENU_EDGE;
    for (u64 k = 0; k < items_of(o.menu); ++k) {
        const Item* i = item_at(o.menu, k);
        const f64 h = row_high(i);
        if (py >= top && py < top + h) return i->line || i->disabled ? -1 : static_cast<i64>(k);
        top += h;
    }
    return -1;
}
inline void make_hot(OpenMenu& o, i64 k) {
    if (o.hot == k) return;
    o.hot = k;
    o.dirty = true;
}
inline void pick(Tracker& t, u64 level, i64 k) {
    Item* i = k >= 0 ? item_at(t.open[level]->menu, static_cast<u64>(k)) : nullptr;
    if (!i || i->disabled) return;
    if (i->under) return open_under(t, level, k);
    t.chosen = keep(i);
    t.done = true;
}
inline void step_hot(OpenMenu& o, i64 way) {
    const i64 n = static_cast<i64>(items_of(o.menu));
    i64 k = o.hot < 0 ? (way > 0 ? -1 : n) : o.hot;
    for (i64 tries = 0; tries < n; ++tries) {
        k = (k + way + n) % n;
        const Item* i = item_at(o.menu, static_cast<u64>(k));
        if (!i->line && !i->hidden && !i->disabled) return make_hot(o, k);
    }
}
inline i64 strip_index(Strip* s, f64 x);
/// Keys go to the window: the front one has the keyboard, its leaves do not.
inline void menu_word(Tracker& t, Event* e) {
    if (e->type != KEY_DOWN || !e->letters || !e->letters->count || !t.open.count) return;
    const u64 level = t.open.count - 1;
    OpenMenu& o = *t.open[level];
    const u32 u = unit(e->letters, 0);
    switch (u) {
        case 0xF700: return step_hot(o, -1);
        case 0xF701: return step_hot(o, 1);
        case 0xF703:
            if (const Item* i = o.hot >= 0 ? item_at(o.menu, static_cast<u64>(o.hot)) : nullptr; i && i->under) {
                open_under(t, level, o.hot);
                if (t.open.count > level + 1) step_hot(*t.open[level + 1], 1);
            } else if (t.strip) t.next_strip = 1;
            return;
        case 0xF702:
            if (level) shut_menus(t, level);
            else if (t.strip) t.next_strip = -1;
            return;
        case 13:
        case 3:
        case ' ':
            pick(t, level, o.hot);
            if (!t.done && t.open.count > level + 1) step_hot(*t.open[level + 1], 1);
            return;
        case 27:
            if (level) shut_menus(t, level);
            else t.done = true;
            return;
        default: break;
    }
    if (e->flags & (COMMAND | OPTION)) return;
    for (u64 k = 0; k < items_of(o.menu); ++k) {
        const u64 at = (static_cast<u64>(o.hot + 1) + k) % items_of(o.menu);
        const Item* i = item_at(o.menu, at);
        const Str* n = name_of_item(i);
        if (!i->line && !i->disabled && !i->hidden && n->count && lower(unit(n, 0)) == lower(u)) return make_hot(o, static_cast<i64>(at));
    }
}
inline void hear_menus(Tracker& t) {
    for (u64 level = 0; level < t.open.count && !t.done; ++level) {
        OpenMenu& o = *t.open[level];
        const auto one = [&](const desk::Input& i) {
            switch (i.did) {
                case desk::Did::In:
                case desk::Did::Move:
                case desk::Did::Down:
                case desk::Did::Up: {
                    const i64 k = row_under(o, i.x, i.y);
                    if (i.did != desk::Did::Up || k >= 0) make_hot(o, k);
                    if (k >= 0 && o.opened != k) open_under(t, level, k);
                    else if (k >= 0 && t.open.count > level + 2) shut_menus(t, level + 2);
                    if (i.did == desk::Did::Up && k >= 0) pick(t, level, k);
                    break;
                }
                case desk::Did::Out:
                    if (t.open.count == level + 1) make_hot(o, -1);
                    break;
                case desk::Did::Close:
                case desk::Did::Gone:
                    t.done = true;
                    break;
                default: break;
            }
        };
        const u64 many = t.open.count;
        while (!t.done && t.open.count >= many && desk::hear(o.pane, one)) {}
    }
}
/// Runs until something is chosen or the menu goes away. The rest of the program goes on meanwhile.
inline Item* track(Tracker& t) {
    Tracker* was = g_tracker;
    g_tracker = &t;
    App* a = app();
    while (!t.done && t.open.count) {
        for (OpenMenu* o : t.open) paint_menu(*o);
        hear_menus(t);
        if (t.done) break;
        for (u64 k = 0; k < a->events.count && !t.done;) {
            Event* e = a->events[k];
            const bool mouse = e->type >= LEFT_DOWN && e->type <= RIGHT_DRAGGED;
            if (!mouse && e->type != KEY_DOWN && e->type != KEY_UP && e->type != SCROLL) {
                ++k;
                continue;
            }
            a->events.remove(k);
            menu_word(t, e);
            if (mouse && t.strip && e->window == t.window) {
                const Point p = to_base(t.strip).back().on(e->at);
                const i64 at = within_box(p, t.strip->bounds) ? strip_index(t.strip, p.x) : -1;
                if (at >= 0 && at != t.strip->open) t.next_strip = 100 + at;
                else if (e->type == LEFT_DOWN || (e->type == LEFT_UP && t.moved && at < 0)) t.done = true;
                if (e->type == LEFT_DRAGGED) t.moved = true;
            } else if (e->type == LEFT_DOWN || e->type == RIGHT_DOWN) t.done = true;
            else if (e->type == LEFT_UP && t.was_down && t.open.count) {
                const OpenMenu& o = *t.open[0];
                const f64 s = scale_of(t.window);
                const i32 x = static_cast<i32>(e->at.x * s) - o.pane.x, y = static_cast<i32>((inner_height(t.window) - e->at.y) * s) - o.pane.y;
                if (const i64 row = row_under(o, x, y); row >= 0 && t.moved) pick(t, 0, row);
            } else if (e->type == LEFT_DRAGGED && t.open.count) {
                t.moved = true;
                OpenMenu& o = *t.open[0];
                const f64 s = scale_of(t.window);
                make_hot(o, row_under(o, static_cast<i32>(e->at.x * s) - o.pane.x, static_cast<i32>((inner_height(t.window) - e->at.y) * s) - o.pane.y));
            }
            release(e);
        }
        if (t.next_strip || t.done) break;
        for (OpenMenu* o : t.open) paint_menu(*o);
        List<Pollfd> wait{};
        {
            Guard guard(g_main_loop.lock);
            for (const OpenMenu* o : t.open)
                if (o->pane.talk > 0) g_main_loop.watches.push({ o->pane.talk, [](void*) {}, nullptr });
        }
        (void)run_slice(g_main_loop, uptime() + 3600);
        {
            Guard guard(g_main_loop.lock);
            for (u64 i = g_main_loop.watches.count; i-- > 0;)
                if (!g_main_loop.watches[i].with) g_main_loop.watches.remove(i);
        }
        wait.drop();
        if (t.window && !t.window->shown) t.done = true;
    }
    shut_menus(t, 0);
    t.open.drop();
    g_tracker = was;
    return t.chosen;
}
/// Opens a menu at a place in a window and gives back what was chosen.
inline Item* run_menu(Menu* m, Window* w, const Rect& from_base, bool beside, bool down) {
    if (!w || w->pane.talk <= 0) return nullptr;
    Tracker t{};
    t.window = w;
    t.was_down = down;
    const draw::Area a = draw::area_of(to_pixels(w).on(from_base));
    if (!open_menu(t, m, &w->pane, a, beside)) return nullptr;
    return later(track(t));
}
inline void pop_menu(Menu* m, Event* e, View* v) {
    Window* w = e && e->window ? e->window : v ? v->window : app()->key;
    choose(run_menu(m, w, { e ? e->at.x : 0, e ? e->at.y : 0, 1, 1 }, false, false));
}

/// The program's own menus stand on top of its windows: the desk has no bar of its own.
inline Menu* strip_menu() { return g_app ? g_app->main_menu : nullptr; }
inline Str* strip_title(u64 k) {
    const Item* i = item_at(strip_menu(), k);
    Str* s = i->under && i->under->title && i->under->title->count ? i->under->title : name_of_item(i);
    if (k == 0) s = static_cast<Str*>(send(send(NSProcessInfo, SEL_("processInfo")), SEL_("processName")));
    return s;
}
inline f64 strip_wide(u64 k) { return ceil(label_width(strip_title(k), menu_font())) + 2 * STRIP_GAP; }
inline i64 strip_index(Strip*, f64 x) {
    f64 at = 4;
    for (u64 k = 0; k < items_of(strip_menu()); ++k) {
        const Item* i = item_at(strip_menu(), k);
        if (i->hidden || !i->under) continue;
        const f64 w = strip_wide(k);
        if (x >= at && x < at + w) return static_cast<i64>(k);
        at += w;
    }
    return -1;
}
inline Rect strip_box(u64 want) {
    f64 at = 4;
    for (u64 k = 0; k < items_of(strip_menu()); ++k) {
        const Item* i = item_at(strip_menu(), k);
        const f64 w = i->hidden || !i->under ? 0 : strip_wide(k);
        if (k == want) return { at, 0, w, STRIP_HIGH };
        at += w;
    }
    return {};
}
inline f64 strip_for(Window* w) {
    if (!(w->style & 1) || w->panel || w->parent) return 0;
    for (u64 k = 0; k < items_of(strip_menu()); ++k)
        if (item_at(strip_menu(), k)->under) return STRIP_HIGH;
    return 0;
}
inline void place_strip(Window* w) {
    if (w->strip_high <= 0) {
        if (w->strip) w->strip->hidden = true;
        return;
    }
    if (!w->strip) {
        w->strip = static_cast<View*>(send(send(MenuStrip, SEL_("alloc")), SEL_("initWithFrame:"), Rect{}));
        static_cast<Strip*>(w->strip)->open = static_cast<Strip*>(w->strip)->hot = -1;
        add_view(w->root, w->strip, ~0ull);
        release(w->strip);
    }
    w->strip->hidden = false;
    send<void>(w->strip, SEL_("setFrame:"), Rect{ 0, w->root->frame.h - w->strip_high, w->root->frame.w, w->strip_high });
}
inline void run_strip(Strip* s, i64 k, bool down) {
    Item* chosen = nullptr;
    Window* w = keep(s->window);
    const auto step = [](i64 from, i64 way) {
        const i64 n = static_cast<i64>(items_of(strip_menu()));
        for (i64 i = 0; i < n; ++i) {
            from = (from + way + n) % n;
            if (const Item* t = item_at(strip_menu(), static_cast<u64>(from)); t->under && !t->hidden) break;
        }
        return from;
    };
    while (k >= 0) {
        s->open = k;
        spoil(s);
        Tracker t{};
        t.window = w;
        t.strip = s;
        t.was_down = down;
        const draw::Area a = draw::area_of(to_pixels(w).on(to_base(s).on(strip_box(static_cast<u64>(k)))));
        if (!open_menu(t, item_at(strip_menu(), static_cast<u64>(k))->under, &w->pane, a, false)) break;
        chosen = track(t);
        if (chosen || !t.next_strip) break;
        k = t.next_strip >= 100 ? t.next_strip - 100 : step(k, t.next_strip);
    }
    s->open = -1;
    spoil(s);
    paint_window(w);
    choose(later(chosen));
    release(w);
}
inline void menus_changed() {
    App* a = g_app;
    for (u64 i = 0; a && a->windows && i < a->windows->count; ++i) {
        Window* w = static_cast<Window*>(a->windows->at[i]);
        if (strip_for(w) != w->strip_high) {
            w->strip_high = strip_for(w);
            resize_window(w, inner_for(w), true);
            say_limits(w);
        } else if (w->strip) spoil(w->strip);
    }
}

MACH_FILL(MenuStrip) {
    c.on("isFlipped", [](id, SEL) { return true; });
    c.on("drawRect:", [](Strip* self, SEL, Rect) {
        Context* g = now_drawing();
        fill_box(g, self->bounds, draw::colour(look::PAPER));
        fill_box(g, { 0, self->bounds.h - 1, self->bounds.w, 1 }, draw::colour(look::SOFT));
        for (u64 k = 0; k < items_of(strip_menu()); ++k) {
            const Item* i = item_at(strip_menu(), k);
            if (i->hidden || !i->under) continue;
            const Rect r = strip_box(k);
            const bool open = self->open == static_cast<i64>(k);
            if (open || self->hot == static_cast<i64>(k)) fill_round(g, { r.x, 3, r.w, r.h - 7 }, 5, draw::colour(open ? look::PALE : look::HOT));
            static constinit Font* strong = nullptr;
            if (!strong) strong = keep(system_font(13, true));
            draw_label(strip_title(k), { r.x + STRIP_GAP, 0, r.w - STRIP_GAP, r.h - 1 }, k == 0 ? strong : menu_font(), draw::colour(look::INK));
        }
    });
    c.on("mouseDown:", [](Strip* self, SEL, Event* e) { run_strip(self, strip_index(self, to_base(self).back().on(e->at).x), true); });
    static constexpr auto over = [](Strip* s, i64 k) {
        if (s->hot == k) return;
        s->hot = k;
        spoil(s);
    };
    c.on("mouseMoved:", [](Strip* self, SEL, Event* e) { over(self, strip_index(self, to_base(self).back().on(e->at).x)); });
    c.on("mouseExited:", [](Strip* self, SEL, Event*) { over(self, -1); });
    c.on("updateTrackingAreas", [](Strip* self, SEL) {
        if (self->tracks.count) return;
        Tracking* t = make<Tracking>(NSTrackingArea);
        t->how = 0x283;
        t->owner = self;
        self->tracks.push(t);
    });
}

MACH_FILL(NSMenu) {
    c.gone([](Menu* m) {
        release(m->title);
        release(m->items);
        release(m->font);
    });
    c.on("initWithTitle:", [](Menu* self, SEL, id title) -> id {
        self->title = static_cast<Str*>(send(title, SEL_("copy")));
        self->items = new_list();
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithTitle:"), text("")); });
    c.at("popUpContextMenu:withEvent:forView:", [](Class, SEL, Menu* m, Event* e, View* v) { pop_menu(m, e, v); });
    c.at("menuBarVisible", [](Class, SEL) { return true; });
    c.at("setMenuBarVisible:", [](Class, SEL, bool) {});
    c.on("popUpMenuPositioningItem:atLocation:inView:", [](Menu* self, SEL, Item*, Point p, View* v) {
        Window* w = v ? v->window : app()->key;
        const Point at = v ? to_base(v).on(p) : w ? Point{ p.x - w->frame.x, p.y - w->frame.y } : p;
        Item* i = run_menu(self, w, { at.x, at.y, 1, 0.01 }, false, false);
        choose(i);
        return i != nullptr;
    });
    c.on("title", [](Menu* self, SEL) -> id { return self->title; });
    c.on("setTitle:", [](Menu* self, SEL, id v) {
        assign(self->title, v);
        menus_changed();
    });
    c.on("numberOfItems", [](Menu* self, SEL) -> i64 { return static_cast<i64>(self->items->count); });
    c.on("itemArray", [](Menu* self, SEL) -> id { return later(new_array(self->items->at, self->items->count)); });
    static constexpr auto insert = [](Menu* m, Item* i, u64 at) {
        if (i->menu) raise("NSInternalInconsistencyException", "Item to be inserted into menu already is in another menu");
        if (at > m->items->count) raise("NSRangeException", "Menu item index out of range");
        put(m->items, at, i);
        i->menu = m;
        if (g_app && m == g_app->main_menu) menus_changed();
    };
    c.on("addItem:", [](Menu* self, SEL, Item* i) { insert(self, i, self->items->count); });
    c.on("insertItem:atIndex:", [](Menu* self, SEL, Item* i, i64 at) { insert(self, i, static_cast<u64>(at)); });
    c.on("addItemWithTitle:action:keyEquivalent:", [](Menu* self, SEL, Str* title, SEL action, Str* key) -> id {
        Item* i = new_item(title, action, key);
        insert(self, i, self->items->count);
        return i;
    });
    c.on("insertItemWithTitle:action:keyEquivalent:atIndex:", [](Menu* self, SEL, Str* title, SEL action, Str* key, i64 at) -> id {
        Item* i = new_item(title, action, key);
        insert(self, i, static_cast<u64>(at));
        return i;
    });
    static constexpr auto remove = [](Menu* m, u64 at) {
        if (at >= m->items->count) return;
        static_cast<Item*>(m->items->at[at])->menu = nullptr;
        take_out(m->items, at);
        if (g_app && m == g_app->main_menu) menus_changed();
    };
    c.on("removeItem:", [](Menu* self, SEL, Item* i) { remove(self, place_of(self->items, i, true)); });
    c.on("removeItemAtIndex:", [](Menu* self, SEL, i64 at) { remove(self, static_cast<u64>(at)); });
    c.on("removeAllItems", [](Menu* self, SEL) {
        while (self->items->count) remove(self, self->items->count - 1);
    });
    c.on("itemAtIndex:", [](Menu* self, SEL, i64 at) -> id { return item(self->items, static_cast<u64>(at)); });
    static constexpr auto where = [](Menu* m, auto fits) -> i64 {
        for (u64 k = 0; k < items_of(m); ++k)
            if (fits(item_at(m, k))) return static_cast<i64>(k);
        return -1;
    };
    c.on("indexOfItem:", [](Menu* self, SEL, Item* i) -> i64 { return where(self, [i](Item* o) { return o == i; }); });
    c.on("indexOfItemWithTitle:", [](Menu* self, SEL, Str* t) -> i64 { return where(self, [t](Item* o) { return same(name_of_item(o), t); }); });
    c.on("indexOfItemWithTag:", [](Menu* self, SEL, i64 tag) -> i64 { return where(self, [tag](Item* o) { return o->tag == tag; }); });
    c.on("indexOfItemWithSubmenu:", [](Menu* self, SEL, Menu* m) -> i64 { return where(self, [m](Item* o) { return o->under == m; }); });
    c.on("indexOfItemWithRepresentedObject:", [](Menu* self, SEL, id v) -> i64 { return where(self, [v](Item* o) { return equal(send(o, SEL_("representedObject")), v); }); });
    c.on("indexOfItemWithTarget:andAction:", [](Menu* self, SEL, id to, SEL action) -> i64 { return where(self, [to, action](Item* o) { return o->target == to && (!action || o->action == action); }); });
    c.on("itemWithTitle:", [](Menu* self, SEL, Str* t) -> id { return item_at(self, static_cast<u64>(where(self, [t](Item* o) { return same(name_of_item(o), t); }))); });
    c.on("itemWithTag:", [](Menu* self, SEL, i64 tag) -> id { return item_at(self, static_cast<u64>(where(self, [tag](Item* o) { return o->tag == tag; }))); });
    c.on("setSubmenu:forItem:", [](Menu*, SEL, id m, Item* i) { send<void>(i, SEL_("setSubmenu:"), m); });
    c.on("supermenu", [](Menu* self, SEL) -> id { return self->owner ? self->owner->menu : nullptr; });
    c.on("autoenablesItems", [](Menu* self, SEL) { return !self->by_hand; });
    c.on("setAutoenablesItems:", [](Menu* self, SEL, bool v) { self->by_hand = !v; });
    c.on("update", [](Menu* self, SEL) { refresh(self); });
    c.on("delegate", [](Menu* self, SEL) -> id { return self->delegate; });
    c.on("setDelegate:", [](Menu* self, SEL, id v) { self->delegate = v; });
    c.on("minimumWidth", [](Menu* self, SEL) -> f64 { return self->least_wide; });
    c.on("setMinimumWidth:", [](Menu* self, SEL, f64 v) { self->least_wide = v; });
    c.on("setFont:", [](Menu* self, SEL, id v) { assign(self->font, v); });
    c.on("performKeyEquivalent:", [](Menu* self, SEL, Event* e) { return menu_key(self, e); });
    c.on("performActionForItemAtIndex:", [](Menu* self, SEL, i64 at) { choose(item_at(self, static_cast<u64>(at))); });
    c.on("cancelTracking", [](Menu*, SEL) {
        if (g_tracker) g_tracker->done = true;
        ring(g_main_loop);
    });
    c.on("itemChanged:", [](Menu*, SEL, id) {});
}

MACH_FILL(NSMenuItem) {
    c.gone([](Item* i) {
        if (i->under) i->under->owner = nullptr;
        release(i->title);
        release(i->key);
        release(i->tip);
        release(i->fancy);
        release(i->under);
        release(i->with);
        release(i->image);
        release(i->view);
    });
    c.at("separatorItem", [](Class, SEL) -> id {
        Item* i = new_item(text(""), nullptr, text(""));
        i->line = i->disabled = true;
        return i;
    });
    c.on("initWithTitle:action:keyEquivalent:", [](Item* self, SEL, id title, SEL action, id key) -> id {
        self->title = static_cast<Str*>(send(title, SEL_("copy")));
        self->key = static_cast<Str*>(send(key, SEL_("copy")));
        self->action = action;
        self->mask = COMMAND;
        return self;
    });
    c.on("init", [](id self, SEL) -> id { return send(self, SEL_("initWithTitle:action:keyEquivalent:"), text(""), static_cast<SEL>(nullptr), text("")); });
    c.on("isSeparatorItem", [](Item* self, SEL) { return self->line; });
    c.on("title", [](Item* self, SEL) -> id { return name_of_item(self); });
    c.on("setTitle:", [](Item* self, SEL, id v) {
        assign(self->title, v);
        if (g_app && self->menu && self->menu == g_app->main_menu) menus_changed();
    });
    c.on("attributedTitle", [](Item* self, SEL) -> id { return self->fancy; });
    c.on("setAttributedTitle:", [](Item* self, SEL, id v) { assign(self->fancy, v); });
    c.on("action", [](Item* self, SEL) -> SEL { return self->action; });
    c.on("setAction:", [](Item* self, SEL, SEL v) { self->action = v; });
    c.on("target", [](Item* self, SEL) -> id { return self->target; });
    c.on("setTarget:", [](Item* self, SEL, id v) { self->target = v; });
    c.on("keyEquivalent", [](Item* self, SEL) -> id { return self->key; });
    c.on("setKeyEquivalent:", [](Item* self, SEL, id v) { assign(self->key, v); });
    c.on("keyEquivalentModifierMask", [](Item* self, SEL) -> u64 { return self->mask; });
    c.on("setKeyEquivalentModifierMask:", [](Item* self, SEL, u64 v) { self->mask = v & MODIFIERS; });
    c.on("tag", [](Item* self, SEL) -> i64 { return self->tag; });
    c.on("setTag:", [](Item* self, SEL, i64 v) { self->tag = v; });
    c.on("state", [](Item* self, SEL) -> i64 { return self->state; });
    c.on("setState:", [](Item* self, SEL, i64 v) { self->state = v; });
    c.on("isEnabled", [](Item* self, SEL) { return !self->disabled; });
    c.on("setEnabled:", [](Item* self, SEL, bool v) { self->disabled = !v; });
    c.on("isHidden", [](Item* self, SEL) { return self->hidden; });
    c.on("setHidden:", [](Item* self, SEL, bool v) { self->hidden = v; });
    c.on("indentationLevel", [](Item* self, SEL) -> i64 { return self->indent; });
    c.on("setIndentationLevel:", [](Item* self, SEL, i64 v) { self->indent = v; });
    c.on("representedObject", [](Item* self, SEL) -> id { return self->with; });
    c.on("setRepresentedObject:", [](Item* self, SEL, id v) { assign(self->with, v); });
    c.on("image", [](Item* self, SEL) -> id { return self->image; });
    c.on("setImage:", [](Item* self, SEL, id v) { assign(self->image, v); });
    c.on("toolTip", [](Item* self, SEL) -> id { return self->tip; });
    c.on("setToolTip:", [](Item* self, SEL, id v) { assign(self->tip, v); });
    c.on("view", [](Item* self, SEL) -> id { return self->view; });
    c.on("setView:", [](Item* self, SEL, id v) { assign(self->view, v); });
    c.on("menu", [](Item* self, SEL) -> id { return self->menu; });
    c.on("submenu", [](Item* self, SEL) -> id { return self->under; });
    c.on("hasSubmenu", [](Item* self, SEL) { return self->under != nullptr; });
    c.on("parentItem", [](Item* self, SEL) -> id { return self->menu ? self->menu->owner : nullptr; });
    c.on("setSubmenu:", [](Item* self, SEL, Menu* m) {
        if (self->under) self->under->owner = nullptr;
        assign(self->under, m);
        if (m) m->owner = self;
        if (g_app && self->menu && self->menu == g_app->main_menu) menus_changed();
    });
    for (const char* n : { "setAlternate:", "setAllowsKeyEquivalentWhenHidden:" }) c.on(n, [](Item*, SEL, bool) {});
    c.on("copyWithZone:", [](Item* self, SEL, void*) -> id {
        Item* i = keep(new_item(self->title, self->action, self->key));
        i->fancy = keep(self->fancy);
        i->target = self->target;
        i->mask = self->mask;
        i->tag = self->tag;
        i->state = self->state;
        i->indent = self->indent;
        i->disabled = self->disabled;
        i->hidden = self->hidden;
        i->line = self->line;
        i->with = retain(self->with);
        i->image = keep(self->image);
        return i;
    });
}

}
