#include <cosmos/desk.hpp>
#include <cosmos/civil.hpp>
#include <cosmos/utf8.hpp>

namespace desk {

using namespace helm::palette;

namespace {

struct Brush {
    Desk& d;
    u32 row;
    u32 col;
    u32 end;

    Brush(Desk& desk, u32 r, u32 c = 0, u32 to = ~0u) : d(desk), row(r), col(c), end(to < desk.cols ? to : desk.cols) {}

    Brush& cp(u32 c, u32 look) {
        if (c < 0x20 || (c >= 0x7F && c < 0xA0)) c = 0xB7;
        const u32 w = utf8::width(c);
        if (!w || row >= d.rows) return *this;
        if (col + w > end) { col = end; return *this; }
        Cell* at = d.now_cell + row * d.cols + col;
        at[0] = Cell{c, look};
        if (w == 2) at[1] = Cell{WIDE_TAIL, look};
        col += w;
        return *this;
    }
    Brush& text(const char* s, u32 look, u64 n = ~0ull) {
        utf8::Decoder dec;
        u32 out[2];
        for (u64 i = 0; i < n && s[i]; ++i) {
            const u32 k = dec.feed(static_cast<u8>(s[i]), out);
            for (u32 j = 0; j < k; ++j) cp(out[j], look);
        }
        return *this;
    }
    Brush& fitted(const char* s, u32 look, u32 to) {
        if (to > end) to = end;
        if (col >= to) return *this;
        const u32 whole = utf8::cells(s, static_cast<u32>(cstr::length(s)));
        const u32 keep = end;
        if (whole <= to - col) text(s, look);
        else {
            end = to - 1;
            text(s, look);
            end = keep;
            cp(0x2026, look);
        }
        end = keep;
        return *this;
    }
    Brush& to(u32 c) { col = c; return *this; }
    void marked(const char* s, u32 plain, u32 strong) {
        bool in = false;
        utf8::Decoder dec;
        u32 out[2];
        for (; *s; ++s) {
            if (*s == '`') { in = !in; continue; }
            const u32 k = dec.feed(static_cast<u8>(*s), out);
            for (u32 j = 0; j < k; ++j) cp(out[j], in ? strong : plain);
        }
    }
};

void right(Desk& d, u32 row, const char* s, u32 look) {
    const u32 n = utf8::cells(s, static_cast<u32>(cstr::length(s)));
    if (n + 2 < d.cols) Brush(d, row, d.cols - n - 2).text(s, look);
}

void sounding(Desk& d, const songs::Sound& s, u32 from, u32 to) {
    constexpr u32 WAVE = 12;
    u32 singing = 0;
    bool listening = false;
    const char* name = nullptr;
    for (u32 i = 0; i < s.now.voices; ++i) {
        const chorus::Voice& v = s.now.voice[i];
        listening = listening || v.doing == chorus::Doing::Listening;
        if (v.doing == chorus::Doing::Listening) continue;
        ++singing;
        name = v.name;
    }
    Brush b(d, 0, from, to);
    if (listening) b.text("\xE2\x97\x8F listening  ", EMBER | BOLD);
    if (!singing) return;
    const u32 first = s.now.bars > WAVE ? s.now.bars - WAVE : 0;
    for (u32 i = first; i < s.now.bars; ++i) b.cp(s.now.bar[i] ? 0x2580 + s.now.bar[i] : ' ', AMBER);
    b.text(" ", 0);
    if (singing > 1) {
        Text<16> n;
        n.num(singing).add(" sounds \xC2\xB7 ");
        b.text(n.s, DIM);
    }
    const char* line = s.line[0] ? s.line : name;
    if (static_cast<u8>(line[0]) == 0xE2 && static_cast<u8>(line[1]) == 0x99) line += 4;
    b.fitted(line, MIST, to);
}

void sending(const Sent& s, Brush& b, u32 to) {
    const char* const both[] = {s.bringing, s.offering};
    for (const char* line : both) {
        if (!line[0]) continue;
        b.fitted(line, line == s.bringing ? AMBER : MIST, to);
        b.text("  ", 0);
    }
}

void title(Desk& d) {
    Brush b(d, 0, 1);
    const Place& p = d.view.place;
    b.text("\xE2\x97\x86 ", AMBER | BOLD);
    const u64 now = d.hooks.now(d.hooks.ctx);
    Text<400> t;
    if (d.page.open) t.add(d.page.title);
    else if (d.view.look == Look::Home) t.add("Aphelion");
    else if (d.view.look == Look::Groups) t.add("constellations");
    else if (d.view.look == Look::Moments) t.add("moments");
    else if (p.inside && !d.view.query.sorts && !d.view.query.needle[0]) t.add(p.title);
    else describe(d.sky, d.view.query, t);
    songs::Sound s{};
    if (d.hooks.sound) d.hooks.sound(d.hooks.ctx, &s);
    const u32 room = d.cols > 24 ? d.cols - 14 : d.cols;
    Sent sent{};
    if (d.hooks.comet) d.hooks.comet(d.hooks.ctx, &sent);
    const u32 half = (s.now.voices || sent.bringing[0] || sent.offering[0]) && d.cols >= 60 ? d.cols / 2 : 0;
    b.fitted(t.s, TEXT | BOLD, half ? half : room);
    if (half) {
        Brush in(d, 0, half + 2, room);
        sending(sent, in, room);
        if (in.col + 8 < room) sounding(d, s, in.col, room);
    }
    if (now >= CLOCK_SET_MS) {
        const civil::Date c = civil::from_unix(now / 1000);
        Text<16> clock;
        clock.put(static_cast<char>('0' + c.hour / 10)).put(static_cast<char>('0' + c.hour % 10)).put(':').put(static_cast<char>('0' + c.minute / 10)).put(static_cast<char>('0' + c.minute % 10));
        right(d, 0, clock.s, MIST);
    }
    t.clear();
    if (p.where == Where::Past) {
        t.add("\xE2\x97\x8B the past, as it was ");
        time_text(t, p.time, now);
        t.add(" \xC2\xB7 `restore` brings things back, `now` returns");
    } else if (p.where == Where::Gone) {
        t.add("\xE2\x97\x8B thrown away \xC2\xB7 `1 restore` brings back, `empty gone` removes for good");
    } else if (p.inside && !d.page.open) {
        t.add("\xE2\x96\xA0 inside the bundle ").add(p.title).add(" \xC2\xB7 `back` leaves it");
    } else if (d.learning[0]) {
        t.add("\xC2\xBB learning ").add(d.learning).add(" \xC2\xB7 `done` keeps it");
    }
    if (t.n) { Brush(d, 1, 3).marked(t.s, SAND, AMBER | BOLD); return; }
    if (d.page.open || d.view.look == Look::Groups || d.view.look == Look::Moments) return;
    Brush g(d, 1, 3);
    for (u32 i = 0; i < d.sky.groups; ++i) {
        const Group& c = d.sky.group[i];
        if (g.col + 6 > d.cols) break;
        const bool on = d.view.query.groups >> i & 1;
        Text<80> chip;
        chip.add(c.name).put(' ').num(c.things);
        if (g.col + utf8::cells(chip.s, chip.n) + 6 > d.cols) { g.text("\xE2\x80\xA6 sky", DIM); break; }
        g.text("\xE2\x98\x86 ", group_color(d.sky, i)).text(c.name, group_color(d.sky, i) | (on ? BOLD : 0)).text(" ", 0);
        g.text(chip.s + cstr::length(c.name) + 1, DIM).text("   ", 0);
    }
}

void thing_row(Desk& d, u32 row, u32 number, u32 thing, bool faint, u32 widest) {
    const Thing& t = d.sky.thing[thing];
    bool on = d.marked[thing];
    for (u32 i = 0; i < d.picks && !on; ++i) on = d.pick[i] == thing;
    const bool here = !faint && !d.line_len && number == d.view.cursor + 1;
    Brush b(d, row);
    b.text(here ? " \xE2\x96\xB8" : "  ", AMBER | BOLD).text(on ? "\xE2\x97\x8F" : " ", AMBER | BOLD);
    Text<16> n;
    n.num(number);
    b.to(3 + (n.n < 4 ? 4 - n.n : 0)).text(n.s, on ? AMBER | BOLD : faint ? DIM : MIST).text("  ", 0);
    const SortWords& w = words_of(t.sort);
    moons::Row moon;
    const bool lit = t.sort == Sort::Moon && moon_of(d, thing, &moon);
    b.text(lit ? moons::phase_sign(moon.phase) : w.sign, lit ? phase_color(moon.phase) : w.color).text("  ", 0);
    const u32 chips = d.cols >= 100 ? 30 : d.cols >= 76 ? 18 : 0, time = d.cols >= 56 ? 17 : 0, size = 10;
    const u32 most = d.cols - chips - time - size - 1;
    const u32 name_end = widest + 14 < most ? widest + 14 : most;
    b.fitted(d.sky.name(thing), (on ? AMBER : TEXT) | (on || here ? BOLD : 0), name_end);
    Text<48> s;
    if (t.sort == Sort::Bundle) s.add("bundle");
    else if (t.app) s.add("system");
    else if (lit) s.add(moons::phase_name(moon.phase));
    else size_text(s, t.size);
    b.to(name_end + size - 1 - (s.n < size - 1 ? s.n : size - 1)).text(s.s, lit ? phase_color(moon.phase) : MIST);
    if (time && !t.app) {
        s.clear();
        time_text(s, t.time, d.hooks.now(d.hooks.ctx));
        b.to(name_end + size + 1).fitted(s.s, DIM, name_end + size + time - 1);
    }
    if (!chips) return;
    b.to(name_end + size + time + 1);
    for (u32 g = 0; g < d.sky.groups; ++g) {
        if (!(t.groups >> g & 1)) continue;
        const char* name = d.sky.group[g].name;
        if (b.col + 4 >= d.cols) break;
        b.fitted(name, group_color(d.sky, g), d.cols - 1).text(" ", 0);
    }
}

void more_line(Desk& d, u32 row, u32 above, u32 below) {
    if (!above && !below) return;
    Text<64> t;
    if (above) t.num(above).add(" more above");
    if (above && below) t.add(" \xC2\xB7 ");
    if (below) t.num(below).add(" more below");
    right(d, row, t.s, DIM);
}

u32 hash_of(const char* s) {
    u32 h = 2166136261u;
    for (; *s; ++s) h = (h ^ static_cast<u8>(lower(*s))) * 16777619u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    return h ^ h >> 12;
}

void tile(Desk& d, u32 group, u32 row, u32 col, u32 number, bool here) {
    constexpr u32 ART_COLS = TILE_COLS - 6, ART_ROWS = TILE_ROWS - 2, MOST = 14;
    struct Star { u32 x, y, thing; };
    Star star[MOST];
    u8 dots[ART_ROWS][ART_COLS] = {};
    u32 n = 0;
    const Group& g = d.sky.group[group];
    const u32 color = group_color(d.sky, group);
    for (u32 i = 0; i < d.sky.count && n < MOST; ++i) {
        const Thing& t = d.sky.thing[i];
        if (!(t.groups >> group & 1) || t.sort == Sort::Part) continue;
        const u32 h = hash_of(d.sky.name(i));
        Star s{ h % (ART_COLS * 2), (h >> 16) % (ART_ROWS * 4), i };
        u32 at = n++;
        while (at && star[at - 1].x > s.x) { star[at] = star[at - 1]; --at; }
        star[at] = s;
    }
    for (u32 i = 1; i < n; ++i) {
        const Star &a = star[i - 1], &b = star[i];
        const i32 dx = static_cast<i32>(b.x) - static_cast<i32>(a.x), dy = static_cast<i32>(b.y) - static_cast<i32>(a.y);
        const i32 steps = dx > (dy < 0 ? -dy : dy) ? dx : dy < 0 ? -dy : dy;
        for (i32 k = 0; k <= steps; k += 2) {
            const u32 x = a.x + static_cast<u32>(steps ? dx * k / steps : 0), y = static_cast<u32>(static_cast<i32>(a.y) + (steps ? dy * k / steps : 0));
            constexpr u8 BIT[4][2] = {{0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80}};
            dots[y / 4][x / 2] |= BIT[y & 3][x & 1];
        }
    }
    const u32 line = here ? MIST : 0x4A5068;
    for (u32 r = 0; r < ART_ROWS; ++r)
        for (u32 c = 0; c < ART_COLS; ++c)
            if (dots[r][c]) Brush(d, row + r, col + 1 + c).cp(0x2800 + dots[r][c], line);
    for (u32 i = 0; i < n; ++i) {
        const u64 also = d.sky.thing[star[i].thing].groups;
        Brush(d, row + star[i].y / 4, col + 1 + star[i].x / 2).cp(also & (also - 1) ? 0x2605 : 0x25CF, (also & (also - 1) ? AMBER : color) | (here ? BOLD : 0));
    }
    Text<32> t;
    if (number) t.num(number).put(' ');
    Text<32> many;
    many.add("  ").num(g.things);
    Brush(d, row + ART_ROWS, col, col + TILE_COLS - 2).text(here ? "\xE2\x96\xB8" : " ", AMBER | BOLD).text(t.s, here ? AMBER | BOLD : MIST)
        .fitted(g.name, color | (here ? BOLD : 0), col + TILE_COLS - 6).text(many.s, DIM);
}

void map(Desk& d) {
    const u32 across = tiles_across(d), down = d.item_rows / TILE_ROWS ? d.item_rows / TILE_ROWS : 1;
    const u32 at = d.view.cursor / across;
    u32 top = d.view.top / across;
    if (at < top) top = at;
    if (at >= top + down) top = at - down + 1;
    d.view.top = top * across;
    for (u32 i = d.view.top; i < d.sky.groups && i < (top + down) * across; ++i)
        tile(d, i, 3 + (i / across - top) * TILE_ROWS, 2 + i % across * TILE_COLS, i + 1, !d.line_len && i == d.view.cursor);
    const u32 end = (top + down) * across;
    more_line(d, 2, d.view.top, d.sky.groups > end ? d.sky.groups - end : 0);
}

void list(Desk& d) {
    const bool preview = d.live && d.line_len;
    const u32* items = preview ? d.shown : d.item;
    const Look look = preview ? Look::Things : d.view.look;
    if (look == Look::Groups && d.sky.groups) { map(d); return; }
    const u32 count = look == Look::Groups ? 0 : look == Look::Moments ? d.moments : preview ? d.shown_count : d.items;
    u32 top = preview ? 0 : d.view.top;
    if (!preview) {
        if (d.view.cursor < top) top = d.view.cursor;
        if (d.view.cursor >= top + d.item_rows) top = d.view.cursor - d.item_rows + 1;
        d.view.top = top;
    }
    const u64 now = d.hooks.now(d.hooks.ctx);
    u32 widest = 16;
    for (u32 i = 0; (look == Look::Home || look == Look::Things) && i < d.item_rows && top + i < count; ++i) {
        const char* name = d.sky.name(items[top + i]);
        const u32 n = utf8::cells(name, static_cast<u32>(cstr::length(name)));
        if (n > widest) widest = n;
    }
    if (look == Look::Home && d.sky.groups && count + TILE_ROWS + 1 <= d.item_rows) {
        for (u32 g = 0; g < d.sky.groups && g < tiles_across(d); ++g) tile(d, g, 3 + d.item_rows - TILE_ROWS, 2 + g * TILE_COLS, 0, false);
    }
    for (u32 i = 0; i < d.item_rows && top + i < count; ++i) {
        const u32 at = top + i, row = 3 + i;
        if (look == Look::Home || look == Look::Things) { thing_row(d, row, at + 1, items[at], preview, widest); continue; }
        Brush b(d, row);
        const bool here = !d.line_len && at == d.view.cursor;
        b.text(here ? " \xE2\x96\xB8" : "  ", AMBER | BOLD);
        Text<64> n;
        n.num(at + 1);
        b.to(3 + (n.n < 4 ? 4 - n.n : 0)).text(n.s, MIST).text("  ", 0);
        n.clear();
        {
            const Moment& m = d.moment[at];
            b.text("\xE2\x97\x8B  ", SAND);
            time_text(n, m.time, now);
            b.text(n.s, TEXT | (here ? BOLD : 0));
            n.clear();
            if (m.kept) n.add("kept by you");
        }
        b.text("   ", 0).text(n.s, DIM);
    }
    more_line(d, 2, top, count > top + d.item_rows ? count - top - d.item_rows : 0);
    if (count) return;
    const char* empty = look == Look::Groups ? "No constellations yet. Point at things and say where they belong: `1 3 into trip`"
                      : look == Look::Moments ? "No moments yet. One is kept before the first change of every hour; `keep moment` keeps one now."
                      : d.view.place.where == Where::Gone ? "Nothing is thrown away."
                      : d.view.look == Look::Home ? "The desk is empty. `new first page` starts a page, `help` tells the rest."
                      : "Nothing here.";
    Brush(d, 4, 5).marked(empty, MIST, AMBER | BOLD);
}

void page(Desk& d) {
    const Page& p = d.page;
    const u32 rows = d.rows > 6 ? d.rows - 4 : 2, cols = d.cols > 8 ? d.cols - 4 : 4;
    u64 at = p.top;
    d.cursor_row = d.rows - 1;
    d.cursor_col = d.cols - 1;
    for (u32 r = 0; r < rows; ++r) {
        u64 next;
        const u64 end = page_row(p, at, cols, &next);
        utf8::Decoder dec;
        u32 out[2];
        u32 col = 0;
        const u32 look = !p.path[0] && r + p.top == 0 ? AMBER | BOLD : TEXT;
        bool strong = false;
        for (u64 i = at; i <= end; ++i) {
            if (p.editing && i == p.at && (i < end || next != end)) { d.cursor_row = 2 + r; d.cursor_col = 2 + col; }
            if (i == end) break;
            if (p.text[i] == '\r') continue;
            if (!p.path[0] && p.text[i] == '`') { strong = !strong; continue; }
            const u32 k = dec.feed(static_cast<u8>(p.text[i]), out);
            for (u32 j = 0; j < k; ++j) {
                if (out[j] == '\t') { col += 4 - col % 4; continue; }
                Brush b(d, 2 + r, 2 + col);
                b.cp(out[j], strong ? AMBER | BOLD : look);
                col = b.col - 2;
            }
        }
        if (next == NO_ROW) break;
        at = next;
    }
}

void foot(Desk& d) {
    const u32 r = d.rows;
    if (d.message[0]) Brush(d, r - (d.page.open ? 2 : 4), 2).marked(d.message, d.message_bad ? EMBER : MINT, AMBER | BOLD);
    if (d.page.open) {
        const Page& p = d.page;
        Brush(d, r - 1, 2).marked(p.editing ? "type to change the page \xC2\xB7 `Esc` keeps it and goes back (`undo` takes the change back)"
                                : p.fixed ? "`arrows` move \xC2\xB7 `Esc` goes back"
                                          : "`Enter` changes it \xC2\xB7 `arrows` move \xC2\xB7 `Esc` goes back", DIM, MIST);
        return;
    }
    const Intent& t = d.intent;
    Brush says(d, r - 3, 2);
    if (d.line_len && t.says[0]) {
        says.text(t.warns ? "\xC2\xB7 " : "\xE2\x86\x92 ", t.warns ? SAND : MINT | BOLD);
        says.marked(t.says, t.warns ? SAND : MIST, AMBER | BOLD);
    }
    Brush in(d, r - 2, 1);
    in.text("\xE2\x96\xB8 ", AMBER | BOLD);
    const u32 room = d.cols - in.col - 2;
    u32 from = 0;
    while (utf8::cells(d.line + from, d.line_at - from) >= room) {
        ++from;
        while (from < d.line_at && (static_cast<u8>(d.line[from]) & 0xC0) == 0x80) ++from;
    }
    d.cursor_row = r - 2;
    d.cursor_col = in.col + utf8::cells(d.line + from, d.line_at - from);
    if (!d.line_len) in.text(d.view.look == Look::Moments ? "a number looks back" : "name what you want to see, or point: 2 into trip", DIM);
    else in.text(d.line + from, TEXT).text(d.ghost, DIM);
    Brush(d, r - 1, 2).marked(d.ghost[0] && d.line_len ? "`Tab` takes the grey ending \xC2\xB7 `Enter` does it \xC2\xB7 `Esc` clears"
                            : d.line_len ? "`Enter` does it \xC2\xB7 `Esc` clears"
                            : "`arrows` move \xC2\xB7 `Enter` opens \xC2\xB7 `Space` marks \xC2\xB7 `Esc` goes back \xC2\xB7 `help`", DIM, MIST);
}

void send(Desk& d) {
    char buf[1024];
    Out o(buf, sizeof(buf));
    auto flush = [&] {
        if (o.n) d.hooks.write(d.hooks.ctx, o.s, o.n);
        o.clear();
    };
    o.add("\x1b[?25l");
    if (!d.painted) o.add("\x1b[0m\x1b[2J");
    u32 look = ~0u, at_row = ~0u, at_col = ~0u;
    for (u32 r = 0; r < d.rows; ++r) {
        for (u32 c = 0; c < d.cols; ++c) {
            const Cell& now = d.now_cell[r * d.cols + c];
            const Cell& was = d.was_cell[r * d.cols + c];
            if (now.cp == WIDE_TAIL && c) continue;
            const bool wide = c + 1 < d.cols && d.now_cell[r * d.cols + c + 1].cp == WIDE_TAIL;
            const bool same_here = now == was && (!wide || d.now_cell[r * d.cols + c + 1] == d.was_cell[r * d.cols + c + 1]);
            if (d.painted ? same_here : now.cp == ' ') continue;
            if (o.n + 96 > sizeof(buf)) flush();
            if (at_row != r || at_col != c) o.add("\x1b[").num(r + 1).put(';').num(c + 1).put('H');
            if (now.look != look) {
                look = now.look;
                o.add("\x1b[0");
                if (look & BOLD) o.add(";1");
                if (look & TURNED) o.add(";7");
                if (look & 0xFFFFFF) o.add(";38;2;").num(look >> 16 & 255).put(';').num(look >> 8 & 255).put(';').num(look & 255);
                o.put('m');
            }
            char e[4];
            o.add(e, utf8::encode(now.cp, e));
            at_row = r;
            at_col = c + (wide ? 2 : 1);
            if (at_col >= d.cols) at_row = ~0u;
        }
    }
    if (o.n + 64 > sizeof(buf)) flush();
    o.add("\x1b[0m\x1b[").num(d.cursor_row + 1).put(';').num(d.cursor_col + 1).put('H');
    if (!d.page.open || d.page.editing) o.add("\x1b[?25h");
    flush();
    mem::copy(d.was_cell, d.now_cell, sizeof(Cell) * d.cols * d.rows);
    d.painted = true;
}

}

u32 tiles_across(const Desk& d) { return d.cols > TILE_COLS + 2 ? (d.cols - 2) / TILE_COLS : 1; }

u32 group_color(const Sky& sky, u32 group) {
    constexpr u32 COLORS[] = {0x8FD3FF, 0xF2A6D8, 0xB7E08A, 0xFFC46B, 0xB7A6FF, 0x7FE0CF, 0xFF9C8A, 0xE0D080};
    u8 taken[8] = {};
    for (u32 g = 0;; ++g) {
        u32 want = hash_of(sky.group[g].name) & 7;
        for (u32 i = 0; i < 8 && taken[want] > g / 8; ++i) want = (want + 1) & 7;
        if (g == group) return COLORS[want];
        ++taken[want];
    }
}

void repaint(Desk& d) {
    d.painted = false;
    paint(d);
}

void paint(Desk& d) {
    for (u32 i = 0; i < d.cols * d.rows; ++i) d.now_cell[i] = Cell{' ', 0};
    title(d);
    if (d.page.open) page(d);
    else list(d);
    foot(d);
    send(d);
}

}
