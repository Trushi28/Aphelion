#include <cosmos/helm_rows.hpp>
#include <cosmos/kheap.hpp>

namespace helm {

namespace {

using rows::Kind;

int usage(Io& io, const char* text) {
    print_error(io, text);
    return 2;
}

bool next_line(const u8* data, u64 size, u64* pos, u64* start, u64* len) {
    if (*pos >= size) return false;
    *start = *pos;
    u64 i = *pos;
    while (i < size && data[i] != '\n') ++i;
    *len = i - *start;
    *pos = i < size ? i + 1 : i;
    return true;
}

char fold(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

bool find_in(const u8* hay, u64 hay_len, const char* needle, u32 needle_len, bool icase) {
    if (needle_len == 0) return true;
    if (needle_len > hay_len) return false;
    for (u64 i = 0; i + needle_len <= hay_len; ++i) {
        u32 k = 0;
        for (; k < needle_len; ++k) {
            char a = static_cast<char>(hay[i + k]);
            char b = needle[k];
            if (icase) { a = fold(a); b = fold(b); }
            if (a != b) break;
        }
        if (k == needle_len) return true;
    }
    return false;
}

struct SeekCtx {
    Shell* sh;
    rows::Table* out;
    const char* needle;
    u32 needle_len;
    bool fold_case;
    bool invert;
    bool count_only;
    bool show_file;
    u64 matches;
    bool failed;
};

void seek_emit(const char* name, const u8* data, u64 size, void* raw) {
    SeekCtx& c = *static_cast<SeekCtx*>(raw);
    if (c.failed) return;
    u64 pos = 0, s, l, n = 0, hits = 0;
    while (next_line(data, size, &pos, &s, &l)) {
        ++n;
        if (c.sh->poll()) return;
        bool found = find_in(data + s, l, c.needle, c.needle_len, c.fold_case);
        if (found == c.invert) continue;
        ++hits;
        ++c.matches;
        if (c.count_only) continue;
        u32 row = rows::add_row(*c.out);
        if (row == ~0u) { c.failed = true; return; }
        u32 col = 0;
        if (c.show_file) rows::set_text(*c.out, row, col++, name ? name : "input");
        rows::set_num(*c.out, row, col++, n);
        rows::set_text(*c.out, row, col, reinterpret_cast<const char*>(data) + s, static_cast<u32>(l));
        if (c.out->failed) { c.failed = true; return; }
    }
    if (c.count_only) {
        u32 row = rows::add_row(*c.out);
        if (row == ~0u) { c.failed = true; return; }
        u32 col = 0;
        if (c.show_file) rows::set_text(*c.out, row, col++, name ? name : "input");
        rows::set_num(*c.out, row, col, hits);
    }
}

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

struct Walk {
    Shell* sh;
    Io* io;
    char* path;
    u32 len;
    u32 skip;
    bool stop;
    void (*visit)(Walk& w, const nebula::Entry& e);
    void* ctx;
};

void walk(Walk& w, u32 depth) {
    nebula::Listing l;
    nebula::Status st = lens::text::list(w.sh->cursor, w.path, &l, true);
    if (st != nebula::Status::Ok) { print_status(*w.io, "cannot list", w.path, st); return; }
    const u32 kept = w.len;
    for (u32 i = 0; i < l.count && !w.stop; ++i) {
        if (w.sh->poll()) { w.stop = true; break; }
        const nebula::Entry& e = l.items[i];
        const u32 n = static_cast<u32>(cstr::length(e.name));
        if (same(e.name, undo::FOLDER) || kept + n + 2 > nebula::path::TEXT_MAX) continue;
        w.len = kept;
        if (w.path[w.len - 1] != '/') w.path[w.len++] = '/';
        mem::copy(w.path + w.len, e.name, n + 1);
        w.len += n;
        w.visit(w, e);
        if (e.kind == nebula::Kind::Dir && depth < nebula::MAX_TREE_DEPTH && !w.stop) walk(w, depth + 1);
    }
    w.len = kept;
    w.path[kept] = 0;
    nebula::release(l);
}

bool walk_from(Shell& sh, Io& io, const char* folder, void (*visit)(Walk&, const nebula::Entry&), void* ctx, char* root) {
    nebula::path::Path where;
    if (lens::text::canonical(sh.cursor, folder, &where) != nebula::Status::Ok) return false;
    Walk w{&sh, &io, static_cast<char*>(kheap::alloc(nebula::path::TEXT_MAX)), 0, 0, false, visit, ctx};
    if (!w.path) { print_error(io, "out of memory"); return false; }
    w.len = nebula::path::to_text(where, w.path, nebula::path::TEXT_MAX);
    if (root) mem::copy(root, w.path, w.len + 1);
    w.skip = w.path[w.len - 1] == '/' ? w.len : w.len + 1;
    walk(w, 1);
    kheap::free(w.path);
    return true;
}

void search_file(Walk& w, const nebula::Entry& e) {
    if (e.kind == nebula::Kind::Dir) return;
    nebula::Blob b;
    nebula::Status st = lens::text::read_file(w.sh->cursor, w.path, &b);
    if (st != nebula::Status::Ok) { print_status(*w.io, "cannot read", w.path, st); return; }
    bool text = true;
    for (u64 i = 0; i < b.size && i < 1024; ++i)
        if (!b.data[i]) text = false;
    if (text) seek_emit(w.path, b.data, b.size, w.ctx);
    nebula::release(b);
}

struct NameCtx {
    rows::Table* out;
    const char* pattern;
    u32 pattern_len;
    bool wild;
    bool fold_case;
    u64 matches;
};

void match_name(Walk& w, const nebula::Entry& e) {
    NameCtx& c = *static_cast<NameCtx*>(w.ctx);
    const u32 n = static_cast<u32>(cstr::length(e.name));
    if (!(c.wild ? glob_match(c.pattern, e.name) : find_in(reinterpret_cast<const u8*>(e.name), n, c.pattern, c.pattern_len, c.fold_case))) return;
    ++c.matches;
    u32 r = rows::add_row(*c.out);
    if (r == ~0u) { w.stop = true; return; }
    rows::set_text(*c.out, r, 0, w.path + w.skip, w.len - w.skip);
    rows::set_text(*c.out, r, 1, e.kind == nebula::Kind::Dir ? "dir" : "file");
    if (e.kind == nebula::Kind::Dir) rows::set_null(*c.out, r, 2);
    else rows::set_num(*c.out, r, 2, e.size);
    rows::set_num(*c.out, r, 3, e.mtime_ms);
}

int find_names(Shell& sh, Io& io, const char* name, bool fold_case) {
    rows::Table& out = *io.out_rows;
    rows::begin(out);
    rows::add_column(out, "name", Kind::Text);
    rows::add_column(out, "kind", Kind::Text);
    rows::add_column(out, "size", Kind::Size);
    rows::add_column(out, "changed", Kind::Time);
    out.body = 0;
    char pattern[256];
    char root[nebula::path::TEXT_MAX];
    mark_wildcards(name, pattern, sizeof(pattern));
    NameCtx c{&out, name, static_cast<u32>(cstr::length(name)), !same(pattern, name), fold_case, 0};
    if (c.wild) c.pattern = pattern;
    if (!walk_from(sh, io, ".", &match_name, &c, root)) return 1;
    if (sh.aborted) return 130;
    rows::set_base(out, 0, root);
    if (out.failed) { print_error(io, "too many matches or out of memory"); return 1; }
    return c.matches ? 0 : 1;
}

int cmd_seek(Shell& sh, Io& io, u32 argc, char** argv) {
    bool fold_case = false, invert = false, count_only = false;
    if (!opt_bool(io, "fold", &fold_case) || !opt_bool(io, "not", &invert) || !opt_bool(io, "count", &count_only)) return 2;
    if (argc < 2) return usage(io, "usage: find text [file or folder...]  fold: yes  not: yes  count: yes   (with nothing to search, it looks for files with that name; fold ignores ASCII case)");
    if (argc == 2 && !io.has_in) {
        if (invert || count_only) return usage(io, "find: not: and count: need a file, a folder or something piped in");
        return find_names(sh, io, argv[1], fold_case);
    }
    bool folders = false;
    for (u32 i = 2; i < argc; ++i) {
        nebula::Info inf;
        if (!same(argv[i], "-") && lens::text::stat(sh.cursor, argv[i], &inf) == nebula::Status::Ok && inf.kind == nebula::Kind::Dir) folders = true;
    }
    SeekCtx c{};
    c.sh = &sh;
    c.out = io.out_rows;
    c.needle = argv[1];
    c.needle_len = static_cast<u32>(cstr::length(argv[1]));
    c.fold_case = fold_case;
    c.invert = invert;
    c.count_only = count_only;
    c.show_file = argc > 3 || folders;
    rows::Table& out = *io.out_rows;
    rows::begin(out);
    if (c.show_file) rows::add_column(out, "file", Kind::Text);
    if (count_only) {
        rows::add_column(out, "matches", Kind::Int);
    } else {
        rows::add_column(out, "line", Kind::Int);
        rows::add_column(out, "text", Kind::Text);
        out.body = static_cast<i32>(out.cols) - 1;
    }
    int st = 0;
    if (!folders) {
        st = for_each_input(sh, io, argc, argv, 2, &seek_emit, &c);
    } else {
        for (u32 i = 2; i < argc && !sh.aborted; ++i) {
            nebula::Info inf;
            if (!same(argv[i], "-") && lens::text::stat(sh.cursor, argv[i], &inf) == nebula::Status::Ok && inf.kind == nebula::Kind::Dir) {
                if (!walk_from(sh, io, argv[i], &search_file, &c, nullptr)) st = 1;
            } else if (int one = for_each_input(sh, io, i + 1, argv, i, &seek_emit, &c)) {
                st = one;
            }
        }
    }
    if (sh.aborted) return 130;
    if (c.failed || out.failed) { print_error(io, "too many matches or out of memory"); return 1; }
    if (st != 0) return st;
    return c.matches ? 0 : 1;
}

struct PrismCtx {
    Shell* sh;
    Io* io;
    u64 skip;
    u64 limit;
    bool limited;
};

void prism_emit(const char*, const u8* data, u64 size, void* raw) {
    PrismCtx& c = *static_cast<PrismCtx*>(raw);
    Writer& w = c.io->out;
    if (c.skip >= size) return;
    u64 end = size;
    if (c.limited && c.skip + c.limit < end) end = c.skip + c.limit;
    for (u64 off = c.skip; off < end; off += 16) {
        if (c.sh->poll()) return;
        w.rgb(palette::MIST);
        w.hex(off, 8);
        w.str("  ");
        w.reset();
        u64 row = end - off < 16 ? end - off : 16;
        for (u64 i = 0; i < 16; ++i) {
            if (i < row) { w.hex(data[off + i], 2); } else { w.str("  "); }
            w.put(' ');
            if (i == 7) w.put(' ');
        }
        w.str(" ");
        w.rgb(palette::ICE);
        for (u64 i = 0; i < row; ++i) {
            u8 b = data[off + i];
            w.put(b >= 0x20 && b < 0x7F ? static_cast<char>(b) : '.');
        }
        w.reset();
        w.put('\n');
    }
}

int cmd_prism(Shell& sh, Io& io, u32 argc, char** argv) {
    PrismCtx c{&sh, &io, 0, 0, false};
    if (!opt_num(io, "from", &c.skip)) return 2;
    if (opt(io, "take")) {
        if (!opt_num(io, "take", &c.limit)) return 2;
        c.limited = true;
    }
    if (argc > 2) return usage(io, "usage: prism [file]  from: OFFSET  take: BYTES");
    int st = for_each_input(sh, io, argc, argv, 1, &prism_emit, &c);
    return sh.aborted ? 130 : st;
}

constexpr Command COMMANDS[] = {
    {"find", "find text [file or folder...]  fold: yes  not: yes  count: yes", "find lines containing text, as rows; with nothing to search, find files and folders by name", &cmd_seek, "fold not count", CMD_LITERAL_FIRST, "seek", "find TODO disk:/src"},
    {"prism", "prism [file]  from: OFFSET  take: BYTES", "hex and character view of bytes", &cmd_prism, "from take"},
};

constexpr Table TABLE{"text", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void register_text_commands() { register_table(&TABLE); }

}
