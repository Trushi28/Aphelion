#include <cosmos/helm_rows.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/kheap.hpp>

namespace helm {

namespace undo {

constexpr u32 FIRST_STEPS = 32;
constexpr u32 MAX_STEPS = 4096;
constexpr u32 MAX_GROUPS = 32;
constexpr u64 COPY_LIMIT = 4ull << 20;

enum class Kind : u8 { Restore, Remove, MoveBack };

struct Mark {
    u64 items;
    u64 bytes;
    u64 newest;
};

struct Step {
    Kind kind;
    u32 group;
    u64 bytes;
    Mark mark;
    char* path;
    char* other;
};

struct Journal {
    Step* step;
    u32 room;
    u32 count;
    u32 group;
    u64 next;
    bool partial;
};

u64 g_first_name = 1;

void begin_names(u64 from) { g_first_name = from ? from : 1; }

}

namespace {

using undo::Journal;
using undo::Mark;
using undo::Step;
using nebula::Status;

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

u32 length(const char* s) { return static_cast<u32>(cstr::length(s)); }

char* duplicate(const char* s) {
    u32 n = length(s) + 1;
    char* copy = static_cast<char*>(kheap::alloc(n));
    if (copy) mem::copy(copy, s, n);
    return copy;
}

bool absolute(Shell& sh, const char* path, nebula::path::Path* where, char* out) {
    return lens::text::canonical(sh.cursor, path, where) == Status::Ok && nebula::path::to_text(*where, out, nebula::path::TEXT_MAX) < nebula::path::TEXT_MAX;
}

struct Scratch {
    char* text;
    Scratch() : text(static_cast<char*>(kheap::alloc(nebula::path::TEXT_MAX))) {}
    ~Scratch() { if (text) kheap::free(text); }
    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;
};

bool measure_below(Shell& sh, char* path, Mark* m, u32 depth) {
    nebula::Listing l;
    if (depth > nebula::MAX_TREE_DEPTH || lens::text::list(sh.cursor, path, &l, true) != Status::Ok) return false;
    bool ok = !l.truncated;
    const u32 n = length(path);
    for (u32 i = 0; ok && i < l.count; ++i) {
        const nebula::Entry& e = l.items[i];
        ++m->items;
        if (e.kind != nebula::Kind::Dir) {
            if (e.mtime_ms > m->newest) m->newest = e.mtime_ms;
            m->bytes += e.size;
            continue;
        }
        const u32 nl = length(e.name);
        if (n + nl + 2 > nebula::path::TEXT_MAX) { ok = false; break; }
        u32 at = n;
        if (at && path[at - 1] != '/') path[at++] = '/';
        mem::copy(path + at, e.name, nl + 1);
        ok = measure_below(sh, path, m, depth + 1);
        path[n] = 0;
    }
    nebula::release(l);
    return ok;
}

bool measure(Shell& sh, const char* path, Mark* m) {
    *m = Mark{};
    nebula::Info inf;
    if (lens::text::stat(sh.cursor, path, &inf) != Status::Ok) return false;
    m->items = 1;
    m->newest = inf.kind == nebula::Kind::Dir ? 0 : inf.mtime_ms;
    if (inf.kind != nebula::Kind::Dir) { m->bytes = inf.size; return true; }
    Scratch walk;
    if (!walk.text) return false;
    mem::copy(walk.text, path, length(path) + 1);
    return measure_below(sh, walk.text, m, 1);
}

void drop_step(Shell& sh, Step& s, bool clean) {
    if (clean && s.kind == undo::Kind::Restore) (void)lens::text::remove_tree(sh.cursor, s.other, nullptr);
    if (s.path) kheap::free(s.path);
    if (s.other) kheap::free(s.other);
    s = Step{};
}

bool drop_oldest(Shell& sh, bool any = false) {
    Journal& j = *sh.journal;
    if (!j.count || (!any && j.step[0].group == j.group)) return false;
    const u32 group = j.step[0].group;
    u32 n = 0;
    while (n < j.count && j.step[n].group == group) drop_step(sh, j.step[n++], true);
    for (u32 i = n; i < j.count; ++i) j.step[i - n] = j.step[i];
    j.count -= n;
    return true;
}

Journal* journal(Shell& sh) {
    if (!sh.journal) {
        sh.journal = static_cast<Journal*>(kheap::alloc_zeroed(sizeof(Journal)));
        if (sh.journal) sh.journal->next = undo::g_first_name;
    }
    return sh.journal;
}

bool grow(Journal& j) {
    if (j.room == undo::MAX_STEPS) return false;
    const u32 room = j.room ? j.room * 2 : undo::FIRST_STEPS;
    Step* bigger = static_cast<Step*>(kheap::alloc_zeroed(room * sizeof(Step)));
    if (!bigger) return false;
    if (j.count) mem::copy(bigger, j.step, j.count * sizeof(Step));
    if (j.step) kheap::free(j.step);
    j.step = bigger;
    j.room = room;
    return true;
}

bool add_step(Shell& sh, undo::Kind kind, const char* path, const char* other, const Mark& mark) {
    Journal* j = journal(sh);
    if (!j) return false;
    if (j->count == j->room && !grow(*j) && !drop_oldest(sh)) {
        if (!j->partial) {
            Writer w(sh.terminal, sh.color, true);
            w.rgb(palette::MIST);
            w.str("  this command changes more than undo can remember, so undo will take back only its first part\n");
            w.reset();
        }
        j->partial = true;
        return false;
    }
    Step s{kind, j->group, mark.bytes, mark, duplicate(path), duplicate(other)};
    if (!s.path || !s.other) { drop_step(sh, s, false); return false; }
    j->step[j->count++] = s;
    return true;
}

bool in_realm(const char* path, const char* realm) {
    while (*realm && *path == *realm) { ++path; ++realm; }
    return !*realm && *path == ':';
}

bool make_room(Shell& sh, const nebula::path::Path& where, u64 bytes) {
    nebula::Realm* realm = nebula::find_realm(where.realm);
    if (!realm || !realm->writable()) return false;
    const u64 limit = realm->space_total() / 8;
    if (bytes > limit) return false;
    Journal* j = journal(sh);
    if (!j) return false;
    for (;;) {
        u64 held = 0;
        for (u32 i = 0; i < j->count; ++i)
            if (j->step[i].kind == undo::Kind::Restore && in_realm(j->step[i].other, where.realm)) held += j->step[i].bytes;
        if (held + bytes <= limit) return true;
        if (!drop_oldest(sh)) return false;
    }
}

bool trash_name(Shell& sh, const nebula::path::Path& where, char* out) {
    Journal* j = journal(sh);
    if (!j) return false;
    u32 n = length(where.realm);
    mem::copy(out, where.realm, n);
    out[n++] = ':';
    out[n++] = '/';
    u32 fl = length(undo::FOLDER);
    mem::copy(out + n, undo::FOLDER, fl + 1);
    n += fl;
    Status st = lens::text::make_dir(sh.cursor, out);
    if (st != Status::Ok && st != Status::Exists) return false;
    out[n++] = '/';
    char back[24];
    u32 d = 0;
    for (u64 v = j->next++; v; v /= 10) back[d++] = static_cast<char>('0' + v % 10);
    while (d) out[n++] = back[--d];
    out[n] = 0;
    return true;
}

bool holds_trash(const nebula::path::Path& p) { return p.count == 0 || same(p.comps[0], undo::FOLDER); }

bool holds_here(Shell& sh, const nebula::path::Path& p) {
    const nebula::path::Path& here = sh.cursor.here;
    if (!same(here.realm, p.realm) || here.count < p.count) return false;
    for (u32 i = 0; i < p.count; ++i)
        if (!same(here.comps[i], p.comps[i])) return false;
    return true;
}

void too_big(Shell& sh, const char* path) {
    Writer w(sh.terminal, sh.color, true);
    w.rgb(palette::MIST);
    w.str("  ");
    w.str(path);
    w.str(" is too big to keep a copy of, so undo cannot bring it back\n");
    w.reset();
}

const char* verb_of(const Step& s) {
    switch (s.kind) {
        case undo::Kind::Restore: return "bring back";
        case undo::Kind::Remove: return "remove";
        case undo::Kind::MoveBack: return "move back";
    }
    return "";
}

Status take_back(Shell& sh, const Step& s, bool force, const char** why) {
    nebula::Info inf;
    if (s.kind == undo::Kind::Remove) {
        Mark now;
        if (lens::text::stat(sh.cursor, s.path, &inf) == Status::NotFound) return Status::Ok;
        if (!force && (!measure(sh, s.path, &now) || now.items != s.mark.items || now.bytes != s.mark.bytes || now.newest != s.mark.newest)) {
            *why = "has changed since; undo force: yes throws those changes away";
            return Status::Busy;
        }
        return lens::text::remove_tree(sh.cursor, s.path, nullptr);
    }
    const char* from = s.other;
    if (lens::text::stat(sh.cursor, s.path, &inf) != Status::NotFound) {
        if (!force) {
            *why = "is in the way, something new has that name; undo force: yes removes that first";
            return Status::Exists;
        }
        Status cleared = lens::text::remove_tree(sh.cursor, s.path, nullptr);
        if (cleared != Status::Ok) return cleared;
    }
    Status st = lens::text::rename(sh.cursor, from, s.path, 0);
    if (st == Status::CrossRealm) {
        u32 copied = 0;
        st = lens::text::copy_tree(sh.cursor, from, s.path, &copied);
        if (st == Status::Ok) {
            undo::match_times(sh, from, s.path);
            st = lens::text::remove_tree(sh.cursor, from, nullptr);
        }
    }
    return st;
}

int cmd_undo(Shell& sh, Io& io, u32 argc, char**) {
    bool force = false, show = false;
    if (!opt_bool(io, "force", &force) || !opt_bool(io, "show", &show)) return 2;
    if (argc != 1) { print_error(io, "usage: undo  show: yes  force: yes   (show lists what can be undone, newest first)"); return 2; }
    Journal* j = sh.journal;
    if (show) {
        rows::Table& out = *io.out_rows;
        rows::begin(out);
        rows::add_column(out, "step", rows::Kind::Int);
        rows::add_column(out, "undo", rows::Kind::Text);
        rows::add_column(out, "path", rows::Kind::Text);
        out.body = 2;
        u32 number = 0, group = 0;
        for (u32 i = j ? j->count : 0; i-- > 0;) {
            if (!number || j->step[i].group != group) { ++number; group = j->step[i].group; }
            u32 r = rows::add_row(out);
            if (r == ~0u) break;
            rows::set_num(out, r, 0, number);
            rows::set_text(out, r, 1, verb_of(j->step[i]));
            rows::set_text(out, r, 2, j->step[i].path);
        }
        return 0;
    }
    if (!j || !j->count) { print_error(io, "nothing to undo: only what the shell's own commands changed since the machine started can be undone"); return 1; }
    const u32 group = j->step[j->count - 1].group;
    while (j->count && j->step[j->count - 1].group == group) {
        Step& s = j->step[j->count - 1];
        const char* why = nullptr;
        Status st = take_back(sh, s, force, &why);
        if (st != Status::Ok) {
            io.err.rgb(palette::SAND);
            io.err.str("  cannot ");
            io.err.str(verb_of(s));
            io.err.put(' ');
            io.err.str(s.path);
            io.err.str(why ? ": it " : ": ");
            io.err.str(why ? why : nebula::status_text(st));
            io.err.put('\n');
            io.err.reset();
            return 1;
        }
        io.out.rgb(palette::MINT);
        io.out.str(s.kind == undo::Kind::Restore ? "  back: " : s.kind == undo::Kind::Remove ? "  removed: " : "  moved back: ");
        io.out.reset();
        io.out.str(s.path);
        io.out.put('\n');
        drop_step(sh, s, false);
        --j->count;
    }
    return 0;
}

constexpr Command COMMANDS[] = {
    {"undo", "undo  show: yes  force: yes", "take back what the last line changed in files; again for the line before", &cmd_undo, "show force", 0, nullptr, "delete ram:/notes ; undo"},
};

constexpr Table TABLE{"undo", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

namespace undo {

void next_group(Shell& sh) {
    if (!sh.journal) return;
    Journal& j = *sh.journal;
    ++j.group;
    j.partial = false;
    u32 groups = 0;
    for (u32 i = 0; i < j.count; ++i)
        if (!i || j.step[i].group != j.step[i - 1].group) ++groups;
    while (groups-- > MAX_GROUPS) (void)drop_oldest(sh);
}

bool take(Shell& sh, const char* path, bool tree, Status* st) {
    Scratch from, to;
    nebula::path::Path where;
    nebula::Info inf;
    if (!from.text || !to.text || !absolute(sh, path, &where, from.text) || holds_trash(where) || holds_here(sh, where)) return false;
    if (lens::text::stat(sh.cursor, from.text, &inf) != Status::Ok || inf.read_only) return false;
    Mark mark;
    if (!measure(sh, from.text, &mark)) return false;
    if (inf.kind == nebula::Kind::Dir && !tree && mark.items > 1) return false;
    if (!make_room(sh, where, mark.bytes)) {
        nebula::Realm* realm = nebula::find_realm(where.realm);
        if (realm && realm->writable()) too_big(sh, path);
        return false;
    }
    if (!trash_name(sh, where, to.text)) return false;
    if (!add_step(sh, Kind::Restore, from.text, to.text, mark)) return false;
    *st = lens::text::rename(sh.cursor, from.text, to.text, 0);
    if (*st == Status::Ok) return true;
    Journal& j = *sh.journal;
    drop_step(sh, j.step[--j.count], false);
    return false;
}

bool save_copy(Shell& sh, const char* path) {
    Scratch from, to;
    nebula::path::Path where;
    nebula::Info inf;
    if (!from.text || !to.text || !absolute(sh, path, &where, from.text) || holds_trash(where)) return false;
    if (lens::text::stat(sh.cursor, from.text, &inf) != Status::Ok || inf.kind == nebula::Kind::Dir || inf.read_only) return false;
    if (inf.size > COPY_LIMIT || !make_room(sh, where, inf.size)) { too_big(sh, path); return false; }
    if (!trash_name(sh, where, to.text)) return false;
    if (lens::text::copy_file(sh.cursor, from.text, to.text) != Status::Ok) {
        (void)lens::text::remove(sh.cursor, to.text);
        return false;
    }
    (void)lens::text::set_time(sh.cursor, to.text, inf.mtime_ms);
    if (add_step(sh, Kind::Restore, from.text, to.text, Mark{1, inf.size, inf.mtime_ms})) return true;
    (void)lens::text::remove(sh.cursor, to.text);
    return false;
}

void cancel_copy(Shell& sh) {
    if (!sh.journal || !sh.journal->count) return;
    Journal& j = *sh.journal;
    drop_step(sh, j.step[--j.count], true);
}

void created(Shell& sh, const char* path) {
    Scratch at;
    nebula::path::Path where;
    Mark mark;
    if (!at.text || !absolute(sh, path, &where, at.text) || holds_trash(where) || !measure(sh, at.text, &mark)) return;
    (void)add_step(sh, Kind::Remove, at.text, "", mark);
}

void moved(Shell& sh, const char* from, const char* to) {
    Scratch a, b;
    nebula::path::Path where;
    if (!a.text || !b.text || !absolute(sh, from, &where, a.text) || !absolute(sh, to, &where, b.text)) return;
    (void)add_step(sh, Kind::MoveBack, a.text, b.text, Mark{});
}

namespace {

void match_below(Shell& sh, char* from, char* to, u32 depth) {
    nebula::Info inf;
    if (lens::text::stat(sh.cursor, from, &inf) != Status::Ok) return;
    if (inf.kind != nebula::Kind::Dir) {
        (void)lens::text::set_time(sh.cursor, to, inf.mtime_ms);
        return;
    }
    nebula::Listing l;
    if (depth > nebula::MAX_TREE_DEPTH || lens::text::list(sh.cursor, from, &l, false) != Status::Ok) return;
    const u32 a = length(from), b = length(to);
    for (u32 i = 0; i < l.count; ++i) {
        const u32 n = length(l.items[i].name);
        if (a + n + 2 > nebula::path::TEXT_MAX || b + n + 2 > nebula::path::TEXT_MAX) continue;
        from[a] = to[b] = '/';
        mem::copy(from + a + 1, l.items[i].name, n + 1);
        mem::copy(to + b + 1, l.items[i].name, n + 1);
        match_below(sh, from, to, depth + 1);
        from[a] = to[b] = 0;
    }
    nebula::release(l);
}

}

void match_times(Shell& sh, const char* from, const char* to) {
    Scratch a, b;
    if (!a.text || !b.text || length(from) >= nebula::path::TEXT_MAX || length(to) >= nebula::path::TEXT_MAX) return;
    mem::copy(a.text, from, length(from) + 1);
    mem::copy(b.text, to, length(to) + 1);
    match_below(sh, a.text, b.text, 0);
}

void forget(Shell& sh, const char* realm) {
    if (!sh.journal) return;
    Journal& j = *sh.journal;
    u32 kept = 0;
    for (u32 i = 0; i < j.count; ++i) {
        const bool mine = in_realm(j.step[i].path, realm) || in_realm(j.step[i].other, realm);
        if (mine) drop_step(sh, j.step[i], true);
        else j.step[kept++] = j.step[i];
    }
    j.count = kept;
}

void sweep(Shell& sh) {
    for (u32 i = 0; i < nebula::realm_count(); ++i) {
        nebula::Realm* realm = nebula::realm_at(i);
        if (!realm->writable() || !realm->available()) continue;
        char at[nebula::path::REALM_MAX + 16];
        u32 n = length(realm->name());
        mem::copy(at, realm->name(), n);
        at[n++] = ':';
        at[n++] = '/';
        mem::copy(at + n, FOLDER, length(FOLDER) + 1);
        (void)lens::text::remove_tree(sh.cursor, at, nullptr);
    }
}

void release(Shell& sh) {
    if (!sh.journal) return;
    while (drop_oldest(sh, true)) {}
    if (sh.journal->step) kheap::free(sh.journal->step);
    kheap::free(sh.journal);
    sh.journal = nullptr;
}

}

void register_undo_commands() { register_table(&TABLE); }

}
