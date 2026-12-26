#include <cosmos/helm_rows.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/kheap.hpp>

namespace helm {

namespace words {

constexpr u32 MAX_WORDS = 48;
constexpr u32 MAX_NEEDS = 6;
constexpr const char* HOME = "disk:/helm";
constexpr const char* STORE = "disk:/helm/words";

struct Word {
    char name[VAR_NAME];
    char needs[MAX_NEEDS][VAR_NAME];
    u32 need_count;
    char* body;
};

struct Book {
    Word item[MAX_WORDS];
    u32 count;
    bool loading;
};

}

namespace {

using words::Book;
using words::Word;

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

u32 length(const char* s) { return static_cast<u32>(cstr::length(s)); }

int usage(Io& io, const char* text) {
    print_error(io, text);
    return 2;
}

char* duplicate(const char* s) {
    u32 n = length(s) + 1;
    char* copy = static_cast<char*>(kheap::alloc(n));
    if (copy) mem::copy(copy, s, n);
    return copy;
}

i32 index_of(const Shell& sh, const char* name) {
    if (!sh.book) return -1;
    for (u32 i = 0; i < sh.book->count; ++i)
        if (same(sh.book->item[i].name, name)) return static_cast<i32>(i);
    return -1;
}

bool good_name(const char* s) {
    if (*s < 'a' || *s > 'z') return false;
    u32 n = 0;
    for (; s[n]; ++n) {
        char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return n < VAR_NAME;
}

bool good_need(const char* s) {
    if (!good_name(s) || same(s, "it") || same(s, "that") || same(s, "here") || same(s, "status")) return false;
    for (; *s; ++s)
        if (*s == '-') return false;
    return true;
}

bool is_block(Io& io, const char* body) {
    if (body[0]) return true;
    print_error(io, "the block is empty");
    return false;
}

int cmd_do(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc != 2) return usage(io, "usage: { command ; command }");
    if (!is_block(io, argv[1])) return 2;
    return run_block(sh, io, argv[1], true, true);
}

int run_round(Shell& sh, Io& io, const char* body, const RowScope* here) {
    const RowScope* outer = sh.row;
    sh.row = here;
    int st = run_block(sh, io, body, false, false);
    sh.row = outer;
    return st;
}

void note_stop(Io& io, const char* what, u64 at) {
    io.err.rgb(palette::SAND);
    io.err.str("  stopped at ");
    io.err.str(what);
    io.err.put(' ');
    io.err.num(at);
    io.err.str("; keep: yes carries on after a failure\n");
    io.err.reset();
}

int cmd_each(Shell& sh, Io& io, u32 argc, char** argv) {
    bool keep = false;
    if (!opt_bool(io, "keep", &keep)) return 2;
    if (argc != 2) return usage(io, "usage: ... | each { command @it }  keep: yes   (@it is the row, @name its name column, and so on)");
    if (!io.in_rows) { print_error(io, "nothing to go through: pipe rows or lines in, for example  list | each { say @it }"); return 1; }
    if (!is_block(io, argv[1])) return 2;
    const rows::Table& in = *io.in_rows;
    int result = 0;
    RowScope here{&in, 0, nullptr};
    for (u32 r = 0; r < in.rows; ++r) {
        if (sh.aborted || sh.quit || sh.poll()) return 130;
        here.row = r;
        int st = run_round(sh, io, argv[1], &here);
        if (sh.aborted) return 130;
        if (st == 0) continue;
        result = st;
        if (!keep) { note_stop(io, "row", r + 1); break; }
    }
    return result;
}

int cmd_repeat(Shell& sh, Io& io, u32 argc, char** argv) {
    bool keep = false;
    u64 times = 0;
    if (!opt_bool(io, "keep", &keep)) return 2;
    if (argc != 3 || !parse_u64(argv[1], &times)) return usage(io, "usage: repeat COUNT { command }  keep: yes   (@it is the number of the round)");
    if (!is_block(io, argv[2])) return 2;
    int result = 0;
    RowScope here{};
    for (u64 i = 1; i <= times; ++i) {
        if (sh.aborted || sh.quit || sh.poll()) return 130;
        char number[24];
        u32 n = 0;
        char back[24];
        for (u64 v = i; v; v /= 10) back[n++] = static_cast<char>('0' + v % 10);
        for (u32 k = 0; k < n; ++k) number[k] = back[n - 1 - k];
        number[n] = 0;
        here.text = number;
        int st = run_round(sh, io, argv[2], &here);
        if (sh.aborted) return 130;
        if (st == 0) continue;
        result = st;
        if (!keep) { note_stop(io, "round", i); break; }
    }
    return result;
}

int cmd_that(Shell& sh, Io& io, u32 argc, char**) {
    if (argc != 1) return usage(io, "usage: that   (the last result again, ready to pipe on; @1 is its first row)");
    if (sh.kept.too_long) { print_error(io, "the last result was over 1 MiB, so it was not kept"); return 1; }
    if (sh.kept.rows) {
        const rows::Table& in = *sh.kept.rows;
        rows::Table& out = *io.out_rows;
        bool ok = rows::copy_schema(out, in);
        for (u32 r = 0; ok && r < in.rows; ++r) ok = rows::copy_row(out, in, r);
        if (!ok) { print_error(io, "out of memory"); return 1; }
        rows::set_note(out, in.note);
        return 0;
    }
    if (!sh.kept.text) { print_error(io, "there is no earlier result yet"); return 1; }
    if (io.out.terminal()) write_safe(io.out, sh.kept.text, sh.kept.size);
    else io.out.bytes(reinterpret_cast<const char*>(sh.kept.text), sh.kept.size);
    return 0;
}

bool put_all(Writer& w, const Word& word) {
    w.str("teach ");
    w.str(word.name);
    for (u32 i = 0; i < word.need_count; ++i) { w.put(' '); w.str(word.needs[i]); }
    w.str(" { ");
    w.str(word.body);
    w.str(" }\n");
    return true;
}

struct Buffer {
    char* data;
    u32 size;
    u32 cap;
};

void buffer_write(void* ctx, const char* d, u32 n) {
    Buffer& b = *static_cast<Buffer*>(ctx);
    if (b.data && b.size + n <= b.cap) mem::copy(b.data + b.size, d, n);
    b.size += n;
}

bool store(Shell& sh, Io& io) {
    Book& book = *sh.book;
    if (book.loading) return true;
    if (!nebula::disk_is_mounted()) {
        print_error(io, "no disk is mounted, so taught words last until the machine restarts");
        return true;
    }
    Buffer b{};
    for (u32 pass = 0; pass < 2; ++pass) {
        b.size = 0;
        {
            Writer w(Sink{&buffer_write, &b}, false, false);
            for (u32 i = 0; i < book.count; ++i) put_all(w, book.item[i]);
        }
        if (pass) break;
        b.cap = b.size;
        b.data = static_cast<char*>(kheap::alloc(b.size ? b.size : 1));
        if (!b.data) { print_error(io, "out of memory"); return false; }
    }
    nebula::Status st = lens::text::make_path(sh.cursor, words::HOME);
    if (st == nebula::Status::Ok || st == nebula::Status::Exists) st = lens::text::write_file(sh.cursor, words::STORE, b.data, b.size);
    kheap::free(b.data);
    if (st == nebula::Status::Ok) return true;
    print_status(io, "cannot save the taught words in", words::STORE, st);
    return false;
}

void list_words(const Shell& sh, rows::Table& out) {
    rows::begin(out);
    rows::add_column(out, "word", rows::Kind::Text);
    rows::add_column(out, "needs", rows::Kind::Text);
    rows::add_column(out, "does", rows::Kind::Text);
    out.body = 0;
    for (u32 i = 0; sh.book && i < sh.book->count; ++i) {
        const Word& word = sh.book->item[i];
        u32 r = rows::add_row(out);
        if (r == ~0u) break;
        char needs[words::MAX_NEEDS * VAR_NAME];
        u32 n = 0;
        for (u32 k = 0; k < word.need_count; ++k) {
            if (k) needs[n++] = ' ';
            u32 len = length(word.needs[k]);
            mem::copy(needs + n, word.needs[k], len);
            n += len;
        }
        rows::set_text(out, r, 0, word.name);
        rows::set_text(out, r, 1, needs, n);
        rows::set_text(out, r, 2, word.body);
    }
}

int cmd_teach(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc == 1) {
        list_words(sh, *io.out_rows);
        return 0;
    }
    if (argc < 3 || argc - 3 > words::MAX_NEEDS)
        return usage(io, "usage: teach WORD [needs...] { commands }   (at most 6 needs, for example  teach greet who { say hello @who })");
    const char* name = argv[1];
    if (!good_name(name)) return usage(io, "teach: a word starts with a small letter and holds small letters, digits, - and _ (at most 23)");
    if (find_command(name)) { print_error(io, "that word is already a command of the shell"); return 1; }
    for (u32 i = 2; i + 1 < argc; ++i) {
        if (!good_need(argv[i])) return usage(io, "teach: a need is a plain name; it, that, here and status are taken");
        for (u32 k = 2; k < i; ++k)
            if (same(argv[k], argv[i])) return usage(io, "teach: two needs have the same name");
    }
    if (!is_block(io, argv[argc - 1])) return 2;
    parse::Parsed* check = static_cast<parse::Parsed*>(kheap::alloc(sizeof(parse::Parsed)));
    if (!check) { print_error(io, "out of memory"); return 1; }
    parse::Error e = parse::parse(argv[argc - 1], *check);
    const bool empty = check->pipe_count == 0;
    kheap::free(check);
    if (e != parse::Error::Ok || empty) { print_error(io, empty && e == parse::Error::Ok ? "the block is empty" : parse::describe(e)); return 2; }
    if (!sh.book) sh.book = static_cast<Book*>(kheap::alloc_zeroed(sizeof(Book)));
    char* body = duplicate(argv[argc - 1]);
    if (!sh.book || !body) { if (body) kheap::free(body); print_error(io, "out of memory"); return 1; }
    i32 at = index_of(sh, name);
    if (at < 0 && sh.book->count >= words::MAX_WORDS) { kheap::free(body); print_error(io, "48 words are taught already; forget one first"); return 1; }
    Word& word = sh.book->item[at < 0 ? sh.book->count++ : static_cast<u32>(at)];
    if (at >= 0) kheap::free(word.body);
    word = Word{};
    mem::copy(word.name, name, length(name) + 1);
    word.need_count = argc - 3;
    for (u32 i = 0; i < word.need_count; ++i) mem::copy(word.needs[i], argv[2 + i], length(argv[2 + i]) + 1);
    word.body = body;
    return store(sh, io) ? 0 : 1;
}

int cmd_forget(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc < 2) return usage(io, "usage: forget WORD...   (teach on its own lists the taught words)");
    int status = 0;
    bool changed = false;
    for (u32 i = 1; i < argc; ++i) {
        i32 at = index_of(sh, argv[i]);
        if (at < 0) { print_error(io, "no such taught word; teach on its own lists them"); status = 1; continue; }
        Book& book = *sh.book;
        kheap::free(book.item[at].body);
        for (u32 k = static_cast<u32>(at) + 1; k < book.count; ++k) book.item[k - 1] = book.item[k];
        --book.count;
        changed = true;
    }
    if (changed && !store(sh, io)) status = 1;
    return status;
}

int cmd_taught(Shell& sh, Io& io, u32 argc, char** argv) {
    i32 at = index_of(sh, argv[0]);
    if (at < 0) return 127;
    Word* word = static_cast<Word*>(kheap::alloc(sizeof(Word)));
    if (!word) { print_error(io, "out of memory"); return 1; }
    *word = sh.book->item[at];
    int status = 2;
    if (argc - 1 != word->need_count) {
        io.err.rgb(palette::SAND);
        io.err.str("  usage: ");
        io.err.str(word->name);
        for (u32 i = 0; i < word->need_count; ++i) { io.err.put(' '); io.err.str(word->needs[i]); }
        io.err.put('\n');
        io.err.reset();
    } else if ((word->body = duplicate(word->body)) == nullptr) {
        print_error(io, "out of memory");
        status = 1;
    } else {
        Frame frame{word->needs, argv + 1, word->need_count};
        const Frame* outer = sh.frame;
        sh.frame = &frame;
        status = run_block(sh, io, word->body, true, true);
        sh.frame = outer;
        kheap::free(word->body);
    }
    kheap::free(word);
    return status;
}

constexpr Command TAUGHT = {"taught", "word [needs...]", "a word taught in this shell", &cmd_taught, "", CMD_ANY};

constexpr Command COMMANDS[] = {
    {"each", "each { commands }  keep: yes", "run a block once for every row; @it is the row, @name and @size its columns", &cmd_each, "keep", CMD_ROWS, nullptr, "list | each { say @name is @size }"},
    {"repeat", "repeat COUNT { commands }  keep: yes", "run a block several times; @it is the number of the round", &cmd_repeat, "keep", 0, nullptr, "repeat 3 { say round @it }"},
    {"do", "{ commands }", "run a block as one command, so its whole output can be piped on", &cmd_do, "", CMD_ANY, nullptr, "{ say one ; say two } | count"},
    {"that", "that", "the last result again, without running anything twice; @1 is its first row, @{1.size} one column", &cmd_that, "", 0, nullptr, "that | order size"},
    {"teach", "teach [WORD needs... { commands }]", "teach the shell a word of your own, kept on the disk; on its own it lists them", &cmd_teach, "", 0, nullptr, "teach greet who { say hello @who }"},
    {"forget", "forget WORD...", "drop taught words", &cmd_forget},
};

constexpr Table TABLE{"blocks and words", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

namespace words {

const Command* find(Shell& sh, const char* name) { return index_of(sh, name) < 0 ? nullptr : &TAUGHT; }

const char* name_at(Shell& sh, u32 index) { return sh.book && index < sh.book->count ? sh.book->item[index].name : nullptr; }

void load(Shell& sh) {
    nebula::Blob b;
    if (!nebula::disk_is_mounted() || lens::text::read_file(sh.cursor, STORE, &b) != nebula::Status::Ok) return;
    if (!sh.book) sh.book = static_cast<Book*>(kheap::alloc_zeroed(sizeof(Book)));
    char* line = static_cast<char*>(kheap::alloc(parse::MAX_LINE_BYTES + 1));
    if (sh.book && line) {
        sh.book->loading = true;
        ++sh.depth;
        u64 pos = 0;
        while (pos < b.size) {
            u64 from = pos;
            while (pos < b.size && b.data[pos] != '\n') ++pos;
            u64 n = pos++ - from;
            if (n < 6 || n > parse::MAX_LINE_BYTES || mem::compare(b.data + from, "teach ", 6) != 0) continue;
            mem::copy(line, b.data + from, static_cast<usize>(n));
            line[n] = 0;
            parse::Parsed* p = static_cast<parse::Parsed*>(kheap::alloc(sizeof(parse::Parsed)));
            if (!p) break;
            const bool one = parse::parse(line, *p) == parse::Error::Ok && p->pipe_count == 1 && p->stage_count == 1;
            kheap::free(p);
            if (one) (void)run_line(sh, line);
        }
        --sh.depth;
        sh.status = 0;
        sh.book->loading = false;
    }
    if (line) kheap::free(line);
    nebula::release(b);
}

void release(Shell& sh) {
    if (!sh.book) return;
    for (u32 i = 0; i < sh.book->count; ++i) kheap::free(sh.book->item[i].body);
    kheap::free(sh.book);
    sh.book = nullptr;
}

}

void register_word_commands() { register_table(&TABLE); }

}
