#include "desk.hpp"
#include <cosmos/kheap.hpp>
#include <cosmos/utf8.hpp>

namespace desk {

using input::Sym;

namespace {

u32 text_rows(const Desk& d) { return d.rows > 6 ? d.rows - 4 : 2; }
u32 text_cols(const Desk& d) { return d.cols > 8 ? d.cols - 4 : 4; }

u64 one_back(const Page& p, u64 at) {
    if (at) --at;
    while (at && (static_cast<u8>(p.text[at]) & 0xC0) == 0x80) --at;
    return at;
}

u64 one_on(const Page& p, u64 at) {
    if (at < p.size) ++at;
    while (at < p.size && (static_cast<u8>(p.text[at]) & 0xC0) == 0x80) ++at;
    return at;
}

u64 line_start(const Page& p, u64 at) {
    while (at && p.text[at - 1] != '\n') --at;
    return at;
}

u64 row_holding(const Page& p, u64 at, u32 cols) {
    u64 row = line_start(p, at);
    for (;;) {
        u64 next;
        (void)page_row(p, row, cols, &next);
        if (next == NO_ROW || next > at) return row;
        row = next;
    }
}

u64 row_before(const Page& p, u64 row, u32 cols) { return row ? row_holding(p, row - 1, cols) : NO_ROW; }

u32 column_in(const Page& p, u64 row, u64 at) {
    u32 col = 0;
    utf8::Decoder dec;
    u32 cp[2];
    for (u64 i = row; i < at; ++i) {
        const u32 n = dec.feed(static_cast<u8>(p.text[i]), cp);
        for (u32 k = 0; k < n; ++k) col += cp[k] == '\t' ? 4 - col % 4 : utf8::width(cp[k]) ? utf8::width(cp[k]) : cp[k] < 0x20;
    }
    return col;
}

u64 at_column(const Page& p, u64 row, u32 want, u32 cols) {
    u64 next;
    const u64 end = page_row(p, row, cols, &next);
    u64 at = row;
    while (at < end) {
        const u64 on = one_on(p, at);
        if (column_in(p, row, on) > want || (on == end && next == end)) break;
        at = on;
    }
    return at;
}

bool room_for(Page& p, u64 more) {
    if (p.size + more <= p.room) return true;
    if (p.size + more > PAGE_BYTES) return false;
    u64 next = p.room ? p.room * 2 : 4096;
    while (next < p.size + more) next *= 2;
    if (next > PAGE_BYTES) next = PAGE_BYTES;
    char* fresh = static_cast<char*>(kheap::alloc(static_cast<usize>(next)));
    if (!fresh) return false;
    if (p.text) {
        mem::copy(fresh, p.text, static_cast<usize>(p.size));
        kheap::free(p.text);
    }
    p.text = fresh;
    p.room = next;
    return true;
}

void put_in(Desk& d, const char* s, u32 n) {
    Page& p = d.page;
    if (!room_for(p, n)) { say(d, "a page holds at most 1 MiB", true); return; }
    mem::move(p.text + p.at + n, p.text + p.at, static_cast<usize>(p.size - p.at));
    mem::copy(p.text + p.at, s, n);
    p.size += n;
    p.at += n;
    p.changed = true;
}

void cut_out(Page& p, u64 from, u64 to) {
    if (from >= to) return;
    mem::move(p.text + from, p.text + to, static_cast<usize>(p.size - to));
    p.size -= to - from;
    p.at = from;
    p.changed = true;
}

void begin(Desk& d, const char* title) {
    close_page(d);
    d.page.open = true;
    copy_text(d.page.title, sizeof(d.page.title), title);
}

}

u64 page_row(const Page& p, u64 from, u32 cols, u64* next) {
    u32 col = 0;
    u64 at = from, space = 0;
    while (at < p.size) {
        const u8 c = static_cast<u8>(p.text[at]);
        if (c == '\n') { *next = at + 1; return at; }
        u32 wide = 1;
        const u64 on = one_on(p, at);
        if (c == '\t') wide = 4 - col % 4;
        else if (c >= 0x80) {
            utf8::Decoder dec;
            u32 cp[2];
            wide = 0;
            for (u64 i = at; i < on; ++i) {
                const u32 n = dec.feed(static_cast<u8>(p.text[i]), cp);
                for (u32 k = 0; k < n; ++k) wide += utf8::width(cp[k]);
            }
        }
        if (col + wide > cols && at > from) {
            const u64 cut = space > from ? space : at;
            *next = cut;
            return cut;
        }
        col += wide;
        at = on;
        if (c == ' ') space = at;
    }
    *next = NO_ROW;
    return p.size;
}

void page_scroll(Desk& d, i32 rows) {
    Page& p = d.page;
    const u32 cols = text_cols(d);
    for (; rows > 0; --rows) {
        u64 probe = p.top;
        for (u32 i = 0; i < text_rows(d); ++i) {
            (void)page_row(p, probe, cols, &probe);
            if (probe == NO_ROW) return;
        }
        (void)page_row(p, p.top, cols, &p.top);
    }
    for (; rows < 0 && p.top; ++rows) p.top = row_before(p, p.top, cols);
}

void page_follow(Desk& d) {
    Page& p = d.page;
    const u32 cols = text_cols(d);
    const u64 row = row_holding(p, p.at, cols);
    p.top = row_holding(p, p.top > p.size ? p.size : p.top, cols);
    if (row <= p.top) { p.top = row; return; }
    u64 probe = p.top;
    for (u32 i = 0; i < text_rows(d); ++i) {
        if (probe == row) return;
        (void)page_row(p, probe, cols, &probe);
        if (probe == NO_ROW) break;
    }
    p.top = row;
    for (u32 i = 1; i < text_rows(d) && p.top; ++i) p.top = row_before(p, p.top, cols);
}

void close_page(Desk& d) {
    if (d.page.text) kheap::free(d.page.text);
    mem::zero(&d.page, sizeof(d.page));
}

void show_text(Desk& d, const char* title, const char* text, u64 size) {
    begin(d, title);
    Page& p = d.page;
    p.fixed = true;
    if (size > PAGE_BYTES) size = PAGE_BYTES;
    if (!room_for(p, size + 1)) { close_page(d); say(d, "out of memory", true); return; }
    mem::copy(p.text, text, static_cast<usize>(size));
    p.size = size;
}

bool read_page(Desk& d, const char* path, const char* title) {
    nebula::Resolved r;
    nebula::Info info{};
    nebula::Status st = nebula::resolve(d.session, path, &r);
    if (st == nebula::Status::Ok && !r.exists) st = nebula::Status::NotFound;
    if (st == nebula::Status::Ok) st = r.realm->info(r.node, &info);
    if (st != nebula::Status::Ok) { say(d, "cannot open ", title, st); return false; }
    begin(d, title);
    Page& p = d.page;
    const bool cut = info.size > PAGE_BYTES;
    const u64 want = cut ? PAGE_BYTES : info.size;
    if (!room_for(p, want + 1 > PAGE_BYTES ? PAGE_BYTES : want + 1)) { close_page(d); say(d, "out of memory", true); return false; }
    u64 got = 0, version = 0;
    if (r.realm->ranged()) {
        while (got < want) {
            u64 part = 0;
            st = r.realm->read_range(r.node, got, p.text + got, want - got, &part, &version);
            if (st != nebula::Status::Ok || !part) break;
            got += part;
        }
    } else {
        st = r.realm->read_all(r.node, p.text, want, &got);
        if (got > want) got = want;
    }
    if (st != nebula::Status::Ok) { close_page(d); say(d, "cannot read ", title, st); return false; }
    p.size = got;
    p.fixed = cut || d.view.place.where != Where::Now;
    copy_text(p.path, sizeof(p.path), path);
    if (cut) say(d, "only the first 1 MiB is shown, so it cannot be changed here");
    return true;
}

u64 page_at(const Desk& d, u64 row, u32 col) { return at_column(d.page, row, col, text_cols(d)); }

u32 page_column(const Page& p, u64 row, u64 at) { return column_in(p, row, at); }

bool page_key(Desk& d, const input::Key& k) {
    Page& p = d.page;
    const u32 cols = text_cols(d), rows = text_rows(d);
    if (k.sym == Sym::Escape || (!p.editing && k.sym == Sym::Backspace)) {
        if (p.changed && !save_page(d, p.path, p.title, p.text, p.size)) return true;
        close_page(d);
        return true;
    }
    if (!p.editing) {
        if (k.sym == Sym::Enter || (k.is_text() && !k.ctrl() && k.cp == 'e')) {
            if (p.fixed) { say(d, d.view.place.where == Where::Past ? "this is the past; `restore` brings it back first" : "this can only be read", true); return true; }
            p.editing = true;
            p.at = p.top;
            d.message[0] = 0;
        } else if (k.sym == Sym::Up) page_scroll(d, -1);
        else if (k.sym == Sym::Down) page_scroll(d, 1);
        else if (k.sym == Sym::PageUp) page_scroll(d, -static_cast<i32>(rows - 1));
        else if (k.sym == Sym::PageDown || (k.is_text() && k.cp == ' ')) page_scroll(d, static_cast<i32>(rows - 1));
        else if (k.sym == Sym::Home) p.top = 0;
        else if (k.sym == Sym::End) page_scroll(d, 0x7FFFFFFF);
        return true;
    }
    d.message[0] = 0;
    u64 next;
    const u64 row = row_holding(p, p.at, cols);
    const u64 end = page_row(p, row, cols, &next);
    if (k.sym == Sym::Up || k.sym == Sym::Down || k.sym == Sym::PageUp || k.sym == Sym::PageDown) {
        const u32 col = column_in(p, row, p.at);
        u64 to = row;
        const u32 steps = k.sym == Sym::Up || k.sym == Sym::Down ? 1 : rows - 1;
        for (u32 i = 0; i < steps; ++i) {
            u64 other = NO_ROW;
            if (k.sym == Sym::Up || k.sym == Sym::PageUp) other = row_before(p, to, cols);
            else (void)page_row(p, to, cols, &other);
            if (other == NO_ROW) break;
            to = other;
        }
        p.at = at_column(p, to, col, cols);
    } else if (k.sym == Sym::Left) p.at = one_back(p, p.at);
    else if (k.sym == Sym::Right) p.at = one_on(p, p.at);
    else if (k.sym == Sym::Home) p.at = k.ctrl() ? 0 : row;
    else if (k.sym == Sym::End) p.at = k.ctrl() ? p.size : (next == end && end > row ? one_back(p, end) : end);
    else if (k.sym == Sym::Backspace) cut_out(p, one_back(p, p.at), p.at);
    else if (k.sym == Sym::Delete) cut_out(p, p.at, one_on(p, p.at));
    else if (k.sym == Sym::Enter) put_in(d, "\n", 1);
    else if (k.sym == Sym::Tab) put_in(d, "    ", 4);
    else if (k.is_text() && !k.ctrl() && !k.alt() && k.cp >= 0x20) {
        char e[4];
        put_in(d, e, utf8::encode(k.cp, e));
    }
    page_follow(d);
    return true;
}

}
