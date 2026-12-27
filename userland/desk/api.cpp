#include "far.hpp"
#include "host.hpp"
#include <cosmos/kheap.hpp>

namespace {

desk::Desk* g_desk;
u64 g_disk;

struct State {
    u8 look, where, inside, live;
    u8 page_open, page_editing, page_fixed, waiting;
    u8 leave, message_bad, warns, ready;
    u8 undo, redo, order, loose;
    u32 count, items, shown, groups;
    u32 moments, things, cursor, line_len;
    u32 line_at, sorts, cut_short, one_group;
    i32 zone;
    u32 row_top;
    u64 in_groups;
    u64 moment, moment_time;
    const char* line;
    const char* ghost;
    const char* message;
    const char* says;
    const char* title;
    const char* learning;
    const char* needle;
};

struct Item {
    const char* name;
    u64 star, scope, size, time, groups;
    u32 thing;
    u8 sort, marked, app, loose;
};

struct Group {
    const char* name;
    u32 things, color;
};

struct When {
    u64 id, time;
    u32 kept;
};

struct PageState {
    const char* title;
    const char* text;
    u64 size, at, top;
};

const char* text_of(const char* s, u32 n) {
    static char zero_ended[desk::LINE_BYTES];
    desk::Out o(zero_ended, sizeof(zero_ended));
    o.add(s, n);
    return zero_ended;
}

i64 put(const desk::Out& from, char* to, u32 cap) {
    if (from.n >= cap) return -1;
    mem::copy(to, from.s, from.n + 1);
    return from.n;
}

bool is_things() { return g_desk->view.look == desk::Look::Home || g_desk->view.look == desk::Look::Things; }

u32 item_at(u32 i) {
    const desk::Desk& d = *g_desk;
    const bool live = d.live && d.line_len;
    if (!live && !is_things()) return desk::NONE;
    return i < (live ? d.shown_count : d.items) ? (live ? d.shown : d.item)[i] : desk::NONE;
}

desk::View to_top() {
    desk::Desk& d = *g_desk;
    const desk::View was = d.view;
    desk::View top{};
    desk::Out path(top.place.path, sizeof(top.place.path));
    path.add(d.realm->name()).put(':');
    if (was.place.where == desk::Where::Past && !was.place.inside) {
        top.place = was.place;
        top.look = desk::Look::Things;
    }
    if (d.page.open) desk::close_page(d);
    desk::go_to(d, top, false);
    return was;
}

void came_from(const desk::View& was, u32 trail) {
    desk::Desk& d = *g_desk;
    if (d.trail_len > trail) { d.trail[trail] = was; return; }
    if (d.trail_len == desk::TRAIL) {
        for (u32 i = 1; i < desk::TRAIL; ++i) d.trail[i - 1] = d.trail[i];
        --d.trail_len;
    }
    d.trail[d.trail_len++] = was;
}

desk::Hooks hooks() {
    desk::Hooks h{};
    h.write = [](void*, const char* s, u32 n) { desk_host_write(s, n); };
    h.run = [](void*, const char* folder, const char* program, u32 argc, char** argv, bool alone) {
        desk::Finish f{};
        desk_host_run(folder, program, argc, argv, alone, &f);
        return f;
    };
    h.report = [](void*, const char* line, helm::Sink to) { return to.fn ? desk_host_report(line, to.fn, to.ctx) : desk_host_show(line); };
    if (desk_host_is_text()) h.helm = [](void*) { (void)desk_host_show("helm"); };
    h.power = [](void*, bool restart) { return desk_host_power(restart); };
    h.now = [](void*) { return desk_host_now(); };
    h.moment = [](void*, u64* id) { return far::status_of(sys::moment(g_disk, fileabi::MOMENT_KEEP, 0, id)); };
    h.forget_moment = [](void*, u64 id) { return far::status_of(sys::moment(g_disk, fileabi::MOMENT_FORGET, id, nullptr)); };
    h.moon = [](void*, const char* name, moons::Row* out) {
        *out = moons::Row{};
        u8 phase = 0;
        if (!desk_host_moon(name, &phase, out->why, sizeof(out->why)) || phase > static_cast<u8>(moons::Phase::Fallen)) return false;
        desk::copy_text(out->name, sizeof(out->name), name);
        out->phase = static_cast<moons::Phase>(phase);
        return true;
    };
    h.tell_moon = [](void*, const char* word, const char* name) { return desk_host_tell(word, name); };
    h.sound = [](void*, songs::Sound* out) {
        *out = songs::Sound{};
        char words[256];
        u8 loudness = 0;
        const u32 n = desk_host_sound(&out->there, &loudness, words, sizeof(words), &out->recording, out->line, sizeof(out->line));
        if (n) (void)out->now.hear(words, n);
        out->now.loudness = loudness;
    };
    h.hush = [](void*) { return desk_host_hush(); };
    h.turn = [](void*, bool up, u8* loudness) { return desk_host_turn(up, loudness); };
    h.play = [](void*, const char* folder, const char* name, bool record) {
        return desk_host_errand(static_cast<u32>(record ? errands::Kind::Recording : errands::Kind::Song), folder, 1, &name);
    };
    h.errand = [](void*, errands::Kind kind, const char* folder, u32 count, const char* const* words) { return desk_host_errand(static_cast<u32>(kind), folder, count, words); };
    h.recall = [](void*) { return desk_host_recall(); };
    h.windows = [](void*) { return desk_host_windows(); };
    h.comet = [](void*, desk::Sent* out) {
        *out = desk::Sent{};
        desk_host_comet(&out->there, out->bringing, out->offering, sizeof(out->bringing));
    };
    h.picture = [](void*, const char* path, const char* name) { return desk_host_picture(path, name); };
    h.den = desk_host_is_text() ? nullptr : "/.desk/window";
    return h;
}

}

extern "C" {

bool desk_open(u64 disk, u64 apps, u32 cols, u32 rows) {
    static bool known = false;
    if (!known) known = nebula::register_realm(&far::disk) && nebula::register_realm(&far::past) && nebula::register_realm(&far::programs);
    g_disk = disk;
    far::disk.begin(disk, 0);
    far::past.begin(0, disk);
    far::programs.begin(apps, 0);
    far::programs.hides = &desk_host_hides;
    g_desk = static_cast<desk::Desk*>(kheap::alloc_zeroed(sizeof(desk::Desk)));
    return known && g_desk && desk::open(*g_desk, hooks(), cols, rows);
}

void desk_close() {
    if (!g_desk) return;
    desk::close(*g_desk);
    kheap::free(g_desk);
    g_desk = nullptr;
}

void desk_press(u32 cp, u16 sym, u8 mods) { desk::press(*g_desk, input::Key{cp, static_cast<input::Sym>(sym), mods}); }
void desk_type(const char* s, u32 n) { desk::type_line(*g_desk, text_of(s, n)); }
void desk_say(const char* s, u32 n) {
    desk::type_line(*g_desk, "");
    desk::submit(*g_desk, text_of(s, n));
}
void desk_paint() { desk::paint(*g_desk); }
void desk_repaint() { desk::repaint(*g_desk); }
void desk_resize(u32 cols, u32 rows) { desk::resize(*g_desk, cols, rows); }
void desk_refresh() { desk::refresh(*g_desk); }

void desk_heard(const char* s, u32 n, bool bad, bool made) {
    errands::Word w{};
    w.bad = bad;
    w.made = made;
    desk::copy_text(w.text, sizeof(w.text), text_of(s, n));
    desk::sound_word(*g_desk, w);
}

void desk_from_top(const char* s, u32 n) {
    const desk::View was = to_top();
    const u32 trail = g_desk->trail_len;
    desk_say(s, n);
    came_from(was, trail);
}

void desk_show_group(const char* name, u32 n) {
    desk::Desk& d = *g_desk;
    const desk::View was = to_top();
    const u32 trail = d.trail_len, g = d.sky.find_group(name, n);
    desk::type_line(d, "");
    d.message[0] = 0;
    if (g != desk::NONE) {
        desk::View v = d.view;
        v.look = desk::Look::Things;
        v.query.groups = 1ull << g;
        desk::go_to(d, v, true);
    }
    came_from(was, trail);
}

void desk_line_to(u32 at) {
    desk::Desk& d = *g_desk;
    if (at > d.line_len) at = d.line_len;
    while (at && (static_cast<u8>(d.line[at]) & 0xC0) == 0x80) --at;
    d.line_at = at;
}

void desk_state(State* out) {
    const desk::Desk& d = *g_desk;
    const desk::View& v = d.view;
    State s{};
    s.look = static_cast<u8>(v.look);
    s.where = static_cast<u8>(v.place.where);
    s.inside = v.place.inside;
    s.live = d.live && d.line_len;
    s.page_open = d.page.open;
    s.page_editing = d.page.editing;
    s.page_fixed = d.page.fixed;
    s.waiting = d.waiting;
    s.leave = d.leave;
    s.message_bad = d.message_bad;
    s.warns = d.intent.warns;
    s.ready = d.intent.ready;
    s.undo = static_cast<u8>(d.journal.done);
    s.redo = static_cast<u8>(d.journal.count - d.journal.done);
    s.order = static_cast<u8>(v.query.order);
    s.loose = v.query.loose;
    s.items = d.items;
    s.shown = d.shown_count;
    s.count = s.live ? d.shown_count : v.look == desk::Look::Groups ? d.sky.groups : v.look == desk::Look::Moments ? d.moments : d.items;
    s.groups = d.sky.groups;
    s.moments = d.moments;
    for (u32 i = 0; i < d.sky.count; ++i) s.things += !d.sky.thing[i].app;
    s.cursor = v.cursor;
    s.line_len = d.line_len;
    s.line_at = d.line_at;
    s.sorts = v.query.sorts;
    s.cut_short = d.sky.cut_short;
    const u64 in = v.query.groups;
    s.one_group = in && !(in & (in - 1)) ? static_cast<u32>(__builtin_ctzll(in)) : desk::NONE;
    s.zone = d.zone;
    s.row_top = v.top;
    s.in_groups = in;
    s.moment = v.place.moment;
    s.moment_time = v.place.time;
    s.line = d.line;
    s.ghost = d.ghost;
    s.message = d.message;
    s.says = d.line_len ? d.intent.says : "";
    s.title = v.place.title;
    s.learning = d.learning;
    s.needle = v.query.needle;
    *out = s;
}

bool desk_item(u32 i, Item* out) {
    const u32 t = item_at(i);
    if (t == desk::NONE) return false;
    const desk::Desk& d = *g_desk;
    const desk::Thing& x = d.sky.thing[t];
    *out = Item{d.sky.name(t), x.node.id, x.node.scope, x.size, x.time, x.groups, t, static_cast<u8>(x.sort), d.marked[t], x.app, x.loose};
    return true;
}

bool desk_group(u32 i, Group* out) {
    const desk::Desk& d = *g_desk;
    if (i >= d.sky.groups) return false;
    *out = Group{d.sky.group[i].name, d.sky.group[i].things, desk::group_color(d.sky, i)};
    return true;
}

bool desk_when(u32 i, When* out) {
    const desk::Desk& d = *g_desk;
    if (i >= d.moments) return false;
    *out = When{d.moment[i].id, d.moment[i].time, d.moment[i].kept};
    return true;
}

u32 desk_sorts(u32 sort) {
    const desk::Desk& d = *g_desk;
    u32 n = 0;
    for (u32 i = 0; i < d.sky.count; ++i) n += static_cast<u32>(d.sky.thing[i].sort) == sort && !(d.sky.thing[i].app && sort != static_cast<u32>(desk::Sort::Program));
    return n;
}

void desk_sort_words(u32 sort, const char** one, const char** many, u32* color) {
    const desk::SortWords& w = desk::words_of(static_cast<desk::Sort>(sort < static_cast<u32>(desk::Sort::COUNT) ? sort : 0));
    *one = w.one;
    *many = w.many;
    *color = w.color;
}

void desk_mark(u32 i, bool on) {
    const u32 t = item_at(i);
    if (t != desk::NONE) g_desk->marked[t] = on;
}

u32 desk_marks(u32* out, u32 most) {
    u32 n = 0;
    for (u32 i = 0;; ++i) {
        const u32 t = item_at(i);
        if (t == desk::NONE) return n;
        if (!g_desk->marked[t]) continue;
        if (n < most) out[n] = i;
        ++n;
    }
}

void desk_unmark() { mem::zero(g_desk->marked, sizeof(bool) * desk::MAX_THINGS); }

void desk_cursor(u32 i, u32 top) {
    g_desk->view.cursor = i;
    g_desk->view.top = top;
}

i64 desk_read(u32 i, u64 at, u8* to, u64 room) {
    const u32 t = item_at(i);
    if (t == desk::NONE) return -1;
    const desk::Desk& d = *g_desk;
    const desk::Thing& x = d.sky.thing[t];
    nebula::Realm* realm = x.app ? nebula::find_realm("ram") : d.sky.realm;
    u64 got = 0, version = 0;
    return realm && realm->read_range(x.node, at, to, room, &got, &version) == nebula::Status::Ok ? static_cast<i64>(got) : -1;
}

i64 desk_path(u32 i, char* to, u32 cap) {
    const u32 t = item_at(i);
    desk::Text<desk::PATH_BYTES> path;
    if (t == desk::NONE || !desk::path_of(*g_desk, t, path)) return -1;
    return put(path, to, cap);
}

i64 desk_words(u32 what, u64 value, char* to, u32 cap) {
    desk::Text<400> t;
    if (what == 0) desk::size_text(t, value);
    else if (what == 1) desk::time_text(*g_desk, t, value);
    else desk::describe(g_desk->sky, g_desk->view.query, t);
    return put(t, to, cap);
}

void desk_page(PageState* out) {
    const desk::Page& p = g_desk->page;
    *out = PageState{p.title, p.text, p.size, p.at, p.top};
}

u64 desk_page_at(u64 row, u32 col) { return desk::page_at(*g_desk, row, col); }
u32 desk_page_column(u64 row, u64 at) { return desk::page_column(g_desk->page, row, at); }
u64 desk_page_row(u64 from, u32 cols, u64* next) { return desk::page_row(g_desk->page, from, cols, next); }

void desk_page_go(u64 at) {
    desk::Page& p = g_desk->page;
    p.at = at < p.size ? at : p.size;
    desk::page_follow(*g_desk);
}

void desk_page_roll(i32 rows) { desk::page_scroll(*g_desk, rows); }

u32 desk_reveal(const char* folder, u32 folder_len, const char* name, u32 name_len) {
    desk::Desk& d = *g_desk;
    desk::View v{};
    desk::Out path(v.place.path, sizeof(v.place.path));
    path.add(d.realm->name()).put(':');
    v.look = desk::Look::Things;
    const u32 g = folder_len ? d.sky.find_group(folder, folder_len) : desk::NONE;
    if (g != desk::NONE) v.query.groups = 1ull << g;
    if (d.page.open) desk::close_page(d);
    desk::go_to(d, v, true);
    const char* want = text_of(name, name_len);
    for (u32 i = 0; i < d.items; ++i) {
        if (!desk::same(d.sky.name(d.item[i]), want)) continue;
        d.view.cursor = i;
        d.marked[d.item[i]] = true;
        return i;
    }
    return desk::NONE;
}

}
