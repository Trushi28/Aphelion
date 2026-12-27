#include <cosmos/helm_view.hpp>
#include <cosmos/keysahead.hpp>
#include <cosmos/helm_rows.hpp>
#include <cosmos/desk_host.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/clock.hpp>

namespace helm {

namespace {

constexpr u32 MAX_LINE = 256;
constexpr u32 LINE_BYTES = MAX_LINE * 4 + 1;
constexpr u32 HISTORY = 64;
constexpr u32 PROMPT_PATH_CELLS = 28;
constexpr u32 AHEAD = 1024;
constexpr u64 LONG_MS = 2000;

void terminal_write(void*, const char* data, u32 n) {
    cornea::write(data, n);
    serial::console_write(data, n);
}

struct Line {
    u32 cp[MAX_LINE];
    u32 len;
    u32 pos;
    u32 view;

    u32 width_of(u32 from, u32 to) const {
        u32 w = 0;
        for (u32 i = from; i < to; ++i) w += utf8::width(cp[i]);
        return w;
    }
    bool insert(u32 c) {
        if (len >= MAX_LINE) return false;
        for (u32 i = len; i > pos; --i) cp[i] = cp[i - 1];
        cp[pos++] = c;
        ++len;
        return true;
    }
    void erase_range(u32 from, u32 to) {
        if (from >= to) return;
        u32 n = to - from;
        for (u32 i = to; i < len; ++i) cp[i - n] = cp[i];
        len -= n;
        pos = from;
    }
    void erase_before() { if (pos) erase_range(pos - 1, pos); }
    void erase_at() { if (pos < len) erase_range(pos, pos + 1); }
    u32 encode_range(u32 from, u32 to, char* out, u32 max) const {
        u32 n = 0;
        for (u32 i = from; i < to; ++i) {
            char e[4];
            u32 k = utf8::encode(cp[i], e);
            if (n + k >= max) break;
            for (u32 j = 0; j < k; ++j) out[n++] = e[j];
        }
        out[n] = 0;
        return n;
    }
    u32 encode(char* out, u32 max) const { return encode_range(0, len, out, max); }
    void set(const char* s, u32 n) {
        len = pos = view = 0;
        utf8::Decoder d;
        u32 tmp[2];
        for (u32 i = 0; i < n; ++i) {
            u32 k = d.feed(static_cast<u8>(s[i]), tmp);
            for (u32 j = 0; j < k; ++j) insert(tmp[j]);
        }
        u32 tail[1];
        if (d.finish(tail)) insert(tail[0]);
    }
    void clear() { len = pos = view = 0; }
    bool is_word_char(u32 c) const { return c != ' ' && c != '\t' && c != '/' && c != ':' && c != '|' && c != ';'; }
    u32 word_left() const {
        u32 i = pos;
        while (i > 0 && !is_word_char(cp[i - 1])) --i;
        while (i > 0 && is_word_char(cp[i - 1])) --i;
        return i;
    }
    u32 word_right() const {
        u32 i = pos;
        while (i < len && !is_word_char(cp[i])) ++i;
        while (i < len && is_word_char(cp[i])) ++i;
        return i;
    }
};

struct Editor {
    Line line;
    char history[HISTORY][LINE_BYTES];
    u32 history_count;
    u32 history_next;
    u32 history_back;
    char saved[LINE_BYTES];
    bool want_list;
    char text[LINE_BYTES];
    Style style[LINE_BYTES];
    const char* ghost;
    char took[16];
    bool failed;
    input::KeysAhead<AHEAD> ahead;
    char prompt_path[nebula::path::TEXT_MAX];
    u32 prompt_cells;
    view::Line shown;
};

Editor* g_editor;

}

void keep_key(const input::Key& k) {
    if (g_editor) g_editor->ahead.put(k);
}

bool take_kept_key(input::Key& k) {
    return g_editor && g_editor->ahead.take(k);
}

namespace {

bool poll_interrupt(void*) {
    input::Key k;
    bool hit = false;
    Editor* e = g_editor;
    while (input::try_read(k)) {
        if (k.sym == input::Sym::None && k.ctrl() && k.cp == 'c') {
            hit = true;
            if (e) e->ahead.clear();
        } else if (e && !hit) {
            e->ahead.put(k);
        }
    }
    return hit;
}

void next_key(input::Key& k) {
    if (!take_kept_key(k)) input::read(k);
}

bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

void remember(Editor& e, const char* s, u32 n) {
    if (!n) return;
    u32 last = (e.history_next + HISTORY - 1) % HISTORY;
    if (e.history_count && same_text(e.history[last], s)) return;
    mem::copy(e.history[e.history_next], s, n + 1);
    e.history_next = (e.history_next + 1) % HISTORY;
    if (e.history_count < HISTORY) ++e.history_count;
}

const char* recall(const Editor& e, u32 back) {
    if (back == 0 || back > e.history_count) return nullptr;
    return e.history[(e.history_next + HISTORY - back) % HISTORY];
}

const char* after(const char* whole, const char* start) {
    while (*start) {
        if (*whole++ != *start++) return nullptr;
    }
    return whole;
}

void find_ghost(Editor& e) {
    e.ghost = nullptr;
    if (!e.line.len || e.line.pos != e.line.len || e.history_back) return;
    for (u32 back = 1; back <= e.history_count; ++back) {
        const char* rest = after(recall(e, back), e.text);
        if (!rest || !*rest) continue;
        e.ghost = rest;
        return;
    }
}

bool step_back(Editor& e) {
    if (!e.history_back) e.line.encode(e.saved, sizeof(e.saved));
    e.line.encode(e.text, sizeof(e.text));
    for (u32 back = e.history_back + 1; back <= e.history_count; ++back) {
        const char* h = recall(e, back);
        if (!after(h, e.saved) || same_text(h, e.text)) continue;
        e.history_back = back;
        e.line.set(h, static_cast<u32>(cstr::length(h)));
        return true;
    }
    return false;
}

bool step_forward(Editor& e) {
    if (!e.history_back) return false;
    e.line.encode(e.text, sizeof(e.text));
    u32 back = e.history_back;
    while (--back) {
        const char* h = recall(e, back);
        if (after(h, e.saved) && !same_text(h, e.text)) break;
    }
    e.history_back = back;
    const char* h = back ? recall(e, back) : e.saved;
    e.line.set(h, static_cast<u32>(cstr::length(h)));
    return true;
}

bool take_ghost(Editor& e, bool one_word) {
    if (!e.ghost) return false;
    char* to = e.text;
    u32 n = static_cast<u32>(cstr::length(to));
    const char* from = e.ghost;
    bool seen = false;
    while (*from && n + 1 < LINE_BYTES) {
        if (one_word && *from == ' ' && seen) break;
        if (*from != ' ') seen = true;
        to[n++] = *from++;
    }
    to[n] = 0;
    e.line.set(to, n);
    return true;
}

void note_time(Editor& e, u64 ms) {
    e.took[0] = 0;
    if (ms < LONG_MS) return;
    Writer w(Sink{[](void* to, const char* text, u32 n) {
        char* out = static_cast<char*>(to);
        mem::copy(out, text, n);
        out[n] = 0;
    }, e.took}, false, false);
    const u64 s = ms / 1000;
    w.put(' ');
    if (s < 60) {
        w.num(s);
        w.put('.');
        w.num(ms % 1000 / 100);
        w.put('s');
    } else if (s < 3600) {
        w.num(s / 60);
        w.put('m');
        w.num(s % 60);
        w.put('s');
    } else {
        w.num(s / 3600 > 9999 ? 9999 : s / 3600);
        w.put('h');
        w.num(s / 60 % 60);
        w.put('m');
    }
}

void build_prompt(Shell& sh, Editor& e) {
    e.failed = sh.status != 0;
    char loc[nebula::path::TEXT_MAX];
    lens::text::location_text(sh.cursor, loc, sizeof(loc));
    u32 n = static_cast<u32>(cstr::length(loc));
    u32 cells = utf8::cells(loc, n);
    if (cells <= PROMPT_PATH_CELLS) {
        mem::copy(e.prompt_path, loc, n + 1);
    } else {
        u32 start = 0;
        for (u32 i = 0; i < n; ++i) {
            if ((static_cast<u8>(loc[i]) & 0xC0) == 0x80) continue;
            if (utf8::cells(loc + i, n - i) <= PROMPT_PATH_CELLS - 1) { start = i; break; }
        }
        e.prompt_path[0] = '\xE2';
        e.prompt_path[1] = '\x80';
        e.prompt_path[2] = '\xA6';
        mem::copy(e.prompt_path + 3, loc + start, n - start + 1);
    }
    e.prompt_cells = 8 + 1 + utf8::cells(e.prompt_path, static_cast<u32>(cstr::length(e.prompt_path))) + static_cast<u32>(cstr::length(e.took)) + 3;
}

void draw_prompt(Writer& w, const Editor& e) {
    w.str("\r");
    w.rgb(palette::AMBER);
    w.str("aphelion");
    w.reset();
    w.put(' ');
    w.rgb(palette::MIST);
    w.str(e.prompt_path);
    w.rgb(palette::SAND);
    w.str(e.took);
    w.rgb(e.failed ? palette::EMBER : palette::MINT);
    w.str(" \xE2\x96\xB8 ");
    w.reset();
}

u32 color_of(Style s) {
    switch (s) {
        case Style::Command: return palette::MINT;
        case Style::Option: return palette::AMBER;
        case Style::Text: return palette::SAND;
        case Style::Value: return palette::ICE;
        case Style::Link:
        case Style::Brace: return palette::EMBER;
        case Style::Comment: return palette::MIST;
        default: return palette::TEXT;
    }
}

void redraw(Shell& sh, Writer& w, Editor& e, u32 cols, bool suggest = true) {
    Line& l = e.line;
    const u32 bytes = l.encode(e.text, sizeof(e.text));
    style_line(sh, e.text, bytes, e.style);
    find_ghost(e);
    if (!suggest) e.ghost = nullptr;
    u32 avail = cols > e.prompt_cells + 2 ? cols - e.prompt_cells - 1 : 8;
    if (avail > view::CELLS) avail = view::CELLS;
    if (l.pos < l.view) l.view = l.pos;
    while (l.view < l.pos && l.width_of(l.view, l.pos) + 1 > avail) ++l.view;
    view::Row& row = e.shown.next();
    row.begin();
    row.cursor = l.width_of(l.view, l.pos);
    u32 used = 0;
    u32 end = l.view;
    u32 byte = 0;
    char unused[4];
    for (u32 i = 0; i < end; ++i) byte += utf8::encode(l.cp[i], unused);
    for (; end < l.len; ++end) {
        const u32 cw = utf8::width(l.cp[end]);
        if (used + cw > avail) break;
        used += cw;
        const Style s = byte < bytes ? e.style[byte] : Style::Plain;
        row.add(l.cp[end], s == Style::Plain ? view::PLAIN : color_of(s), cw);
        byte += utf8::encode(l.cp[end], unused);
    }
    if (e.ghost && end == l.len) {
        utf8::Decoder d;
        u32 cp[2];
        for (const char* p = e.ghost; *p; ++p) {
            const u32 k = d.feed(static_cast<u8>(*p), cp);
            if (!k) continue;
            const u32 cw = utf8::width(cp[0]);
            if (used + cw > avail) break;
            used += cw;
            row.add(cp[0], palette::MIST | view::FAINT, cw);
        }
    }
    e.shown.draw(w, [&] { draw_prompt(w, e); });
    w.flush();
}

void list_candidates(Writer& w, const Completion& c, u32 cols) {
    u32 widest = 0;
    const char* p = c.names;
    for (u32 i = 0; i < c.count; ++i) {
        u32 n = static_cast<u32>(cstr::length(p));
        u32 cells = utf8::cells(p, n);
        if (cells > widest) widest = cells;
        p += n + 1;
    }
    u32 col_w = widest + 2;
    u32 per_row = cols / col_w;
    if (per_row == 0) per_row = 1;
    u32 rows = (c.count + per_row - 1) / per_row;
    const char* items[128];
    p = c.names;
    for (u32 i = 0; i < c.count && i < 128; ++i) {
        items[i] = p;
        p += cstr::length(p) + 1;
    }
    w.put('\n');
    for (u32 r = 0; r < rows; ++r) {
        for (u32 col = 0; col < per_row; ++col) {
            u32 idx = col * rows + r;
            if (idx >= c.count) break;
            const char* name = items[idx];
            u32 n = static_cast<u32>(cstr::length(name));
            bool dir = n && name[n - 1] == '/';
            if (dir) w.rgb(palette::ICE);
            w.str(name);
            w.reset();
            if ((col + 1) * rows + r < c.count) w.spaces(col_w - utf8::cells(name, n));
        }
        w.put('\n');
    }
}

void handle_tab(Shell& sh, Writer& w, Editor& e, u32 cols) {
    Line& l = e.line;
    char text[LINE_BYTES];
    u32 total = l.encode(text, sizeof(text));
    char prefix[LINE_BYTES];
    u32 cursor = l.encode_range(0, l.pos, prefix, sizeof(prefix));
    Completion c;
    if (!complete(sh, text, cursor, &c)) { e.want_list = false; return; }
    if (e.want_list && c.count > 1) {
        list_candidates(w, c, cols);
        release(c);
        e.want_list = false;
        return;
    }
    char rebuilt[LINE_BYTES];
    u32 n = 0;
    u32 ins = static_cast<u32>(cstr::length(c.insert));
    if (c.start + ins + (total - cursor) + 1 < sizeof(rebuilt)) {
        mem::copy(rebuilt, text, c.start);
        n = c.start;
        mem::copy(rebuilt + n, c.insert, ins);
        n += ins;
        u32 new_cursor = n;
        mem::copy(rebuilt + n, text + cursor, total - cursor);
        n += total - cursor;
        rebuilt[n] = 0;
        l.set(rebuilt, n);
        u32 pos_cp = 0;
        utf8::Decoder d;
        u32 tmp[2];
        for (u32 i = 0; i < new_cursor; ++i) pos_cp += d.feed(static_cast<u8>(rebuilt[i]), tmp);
        l.pos = pos_cp > l.len ? l.len : pos_cp;
    }
    e.want_list = c.count > 1;
    release(c);
}

int cmd_recall(Shell&, Io& io, u32, char**) {
    Editor* e = g_editor;
    if (!e) return 0;
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    rows::add_column(t, "n", rows::Kind::Int);
    rows::add_column(t, "command", rows::Kind::Text);
    t.body = 1;
    for (u32 i = e->history_count; i >= 1; --i) {
        u32 r = rows::add_row(t);
        if (r == ~0u) break;
        rows::set_num(t, r, 0, e->history_count - i + 1);
        rows::set_text(t, r, 1, recall(*e, i));
    }
    return 0;
}

constexpr Command COMMANDS[] = {
    {"recall", "recall", "the commands typed in this shell, as rows", &cmd_recall},
};

constexpr Table TABLE{"editor", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

namespace {

void register_all() {
    register_builtin_commands();
    register_fs_commands();
    register_text_commands();
    register_row_commands();
    register_word_commands();
    register_calc_commands();
    register_undo_commands();
    register_tour_commands();
    register_show_commands();
    register_disk_commands();
    register_sys_commands();
    desk::register_command();
    register_table(&TABLE);
}

}

Shell* quiet_shell(u32 cols) {
    Shell* sh = static_cast<Shell*>(kheap::alloc_zeroed(sizeof(Shell)));
    if (!sh) return nullptr;
    register_all();
    init(*sh, Sink{nullptr, nullptr}, false, cols, nebula::disk_is_mounted() ? "disk" : "ram");
    return sh;
}

Shell* open_shell(bool only_one) {
    Editor* e = static_cast<Editor*>(kheap::alloc_zeroed(sizeof(Editor)));
    Shell* sh = static_cast<Shell*>(kheap::alloc_zeroed(sizeof(Shell)));
    if (!e || !sh) {
        serial::writeln("[helm] out of memory");
        return nullptr;
    }
    register_all();
    g_editor = e;
    init(*sh, Sink{&terminal_write, nullptr}, true, cornea::metrics().cols, nebula::disk_is_mounted() ? "disk" : "ram");
    sh->interrupt_poll = &poll_interrupt;
    if (only_one) undo::sweep(*sh);
    words::load(*sh);
    sh->status = 0;
    return sh;
}

void talk(Shell& shell) {
    Editor* e = g_editor;
    Shell* sh = &shell;
    cornea::Metrics m = cornea::metrics();
    Writer w(Sink{&terminal_write, nullptr}, true, true);
    print_splash(w);
    sh->quit = false;
    sh->cols = m.cols;
    e->shown.forget();
    build_prompt(*sh, *e);
    redraw(*sh, w, *e, m.cols);

    Line& l = e->line;
    for (;;) {
        input::Key k;
        next_key(k);
        const cornea::Metrics now = cornea::metrics();
        if (now.cols != m.cols || now.rows != m.rows) {
            m = now;
            sh->cols = m.cols;
            e->shown.forget();
            redraw(*sh, w, *e, m.cols);
        }
        bool edited = true;
        bool tab = false;

        if (k.sym == input::Sym::Enter) {
            e->shown.forget();
            redraw(*sh, w, *e, m.cols, false);
            e->shown.forget();
            w.put('\n');
            w.flush();
            char text[LINE_BYTES];
            u32 n = l.encode(text, sizeof(text));
            remember(*e, text, n);
            l.clear();
            e->history_back = 0;
            e->want_list = false;
            const u64 began = clock::uptime_ms();
            run_line(*sh, text);
            note_time(*e, clock::uptime_ms() - began);
            w.flush();
            if (sh->quit) return;
            tour_after(*sh, w, text);
            w.flush();
            m = cornea::metrics();
            sh->cols = m.cols;
            build_prompt(*sh, *e);
            redraw(*sh, w, *e, m.cols);
            continue;
        }
        if (k.sym == input::Sym::PageUp || k.sym == input::Sym::PageDown ||
            (k.shift() && (k.sym == input::Sym::Up || k.sym == input::Sym::Down))) {
            const bool back = k.sym == input::Sym::PageUp || k.sym == input::Sym::Up;
            const i32 step = k.sym == input::Sym::PageUp || k.sym == input::Sym::PageDown
                ? static_cast<i32>(m.rows > 2 ? m.rows - 2 : 1) : 1;
            cornea::scroll_view(back ? step : -step);
            continue;
        }
        if (k.sym == input::Sym::Tab) {
            tab = true;
            e->shown.forget();
            handle_tab(*sh, w, *e, m.cols);
        } else if (k.sym == input::Sym::Backspace) l.erase_before();
        else if (k.sym == input::Sym::Delete) l.erase_at();
        else if (k.sym == input::Sym::Left) { l.pos = k.ctrl() ? l.word_left() : (l.pos ? l.pos - 1 : 0); }
        else if ((k.sym == input::Sym::Right || k.sym == input::Sym::End) && l.pos == l.len && take_ghost(*e, k.sym == input::Sym::Right && k.ctrl())) edited = true;
        else if (k.sym == input::Sym::Right) { l.pos = k.ctrl() ? l.word_right() : (l.pos < l.len ? l.pos + 1 : l.len); }
        else if (k.sym == input::Sym::Home) l.pos = 0;
        else if (k.sym == input::Sym::End) l.pos = l.len;
        else if (k.sym == input::Sym::Up) edited = step_back(*e);
        else if (k.sym == input::Sym::Down) edited = step_forward(*e);
        else if (k.sym == input::Sym::None && k.ctrl()) {
            if (k.cp == 'c') {
                redraw(*sh, w, *e, m.cols, false);
                e->shown.forget();
                w.str("^C\n");
                l.clear();
                e->history_back = 0;
            } else if (k.cp == 'l') {
                e->shown.forget();
                w.str("\x1b[2J\x1b[H");
            } else if (k.cp == 'a') l.pos = 0;
            else if (k.cp == 'e') l.pos = l.len;
            else if (k.cp == 'u') l.erase_range(0, l.pos);
            else if (k.cp == 'k') l.len = l.pos;
            else if (k.cp == 'w') l.erase_range(l.word_left(), l.pos);
            else if (k.cp == 'd' && l.len == 0) {
                e->shown.forget();
                end_of_keys(*sh, w);
                if (sh->quit) return;
            } else edited = false;
        } else if (k.is_text() && !k.alt() && k.cp >= 0x20) {
            l.insert(k.cp);
        } else {
            edited = false;
        }
        if (!tab) e->want_list = false;
        if (edited) {
            if (k.sym != input::Sym::Up && k.sym != input::Sym::Down && l.encode(e->text, sizeof(e->text)) && e->history_back && !same_text(e->text, recall(*e, e->history_back))) e->history_back = 0;
            if (!e->ahead.any() && !input::pending()) redraw(*sh, w, *e, m.cols);
        }
    }
}

bool spawn() {
    return orbital::spawn("helm", [](void*) {
        if (Shell* sh = open_shell()) talk(*sh);
    }, nullptr) != nullptr;
}

}
