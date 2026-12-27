#include "desk.hpp"
#include <cosmos/kheap.hpp>

namespace desk {

using nebula::Status;

namespace {

constexpr char ZONE[] = "/.desk/zone";
constexpr i32 FAR_EAST = 14 * 60, FAR_WEST = -12 * 60;
constexpr char MOMENT[] = "/.desk/moment";

const char* den(const Desk& d) { return d.hooks.den ? d.hooks.den : "/.desk/old"; }

void root_of(const Desk& d, Out& out) { out.add(d.realm->name()).put(':'); }

Status swap(Desk& d, const char* path, const char* blob) {
    nebula::Blob now{}, old{};
    Status st = nebula::read_file(d.session, path, &now);
    if (st != Status::Ok) return st;
    st = nebula::read_file(d.session, blob, &old);
    if (st == Status::Ok) st = nebula::write_file(d.session, path, old.data, old.size);
    if (st == Status::Ok) {
        st = nebula::write_file(d.session, blob, now.data, now.size);
        if (st != Status::Ok) (void)nebula::write_file(d.session, path, now.data, now.size);
    }
    nebula::release(now);
    if (old.data) nebula::release(old);
    return st;
}

Status unmake(Desk& d, const char* path) { return nebula::remove(d.session, path); }

Status perform(Desk& d, const Step& s, bool back) {
    switch (s.act) {
        case Act::Link: return back ? nebula::remove(d.session, s.b) : nebula::link(d.session, s.a, s.b);
        case Act::Unlink: return back ? nebula::link(d.session, s.b, s.a) : nebula::remove(d.session, s.a);
        case Act::Move: return back ? nebula::rename(d.session, s.b, s.a, 0) : nebula::rename(d.session, s.a, s.b, 0);
        case Act::Make: return back ? unmake(d, s.a) : nebula::make_dir(d.session, s.a);
        case Act::Unmake: return back ? nebula::make_dir(d.session, s.a) : unmake(d, s.a);
        case Act::Swap: return swap(d, s.a, s.b);
    }
    return Status::Unsupported;
}

bool is_blob(const Desk& d, const char* path) { return cstr::find(path, den(d)) != nullptr; }

void drop(Desk& d, Deed& deed) {
    for (u32 i = 0; i < deed.count; ++i) {
        if (is_blob(d, deed.step[i].a)) (void)nebula::remove(d.session, deed.step[i].a);
        if (is_blob(d, deed.step[i].b)) (void)nebula::remove(d.session, deed.step[i].b);
    }
    if (deed.step) kheap::free(deed.step);
    mem::zero(&deed, sizeof(deed));
}

Deed& deed_at(Journal& j, u32 i) { return j.deed[(j.first + i) % DEEDS]; }

struct Doing {
    Desk& d;
    Deed& deed;
    Status st = Status::Ok;
    bool over = false;

    static Deed& fresh(Desk& d) {
        Journal& j = d.journal;
        while (j.count > j.done) drop(d, deed_at(j, --j.count));
        if (j.count == DEEDS) {
            drop(d, deed_at(j, 0));
            j.first = (j.first + 1) % DEEDS;
            --j.count;
            --j.done;
        }
        return deed_at(j, j.count);
    }

    explicit Doing(Desk& desk) : d(desk), deed(fresh(desk)) { moment_before_change(desk); }
    ~Doing() { if (!over) (void)cancel(Status::Ok); }

    bool step(Act act, const char* a, const char* b = "") {
        if (st != Status::Ok) return false;
        if (deed.count == deed.capacity) {
            const u32 next = deed.capacity ? deed.capacity * 2 : 8;
            Step* more = static_cast<Step*>(kheap::alloc_zeroed(sizeof(Step) * next));
            if (!more) { st = Status::NoMemory; return false; }
            if (deed.step) {
                mem::copy(more, deed.step, sizeof(Step) * deed.count);
                kheap::free(deed.step);
            }
            deed.step = more;
            deed.capacity = next;
        }
        Step& s = deed.step[deed.count];
        s.act = act;
        copy_text(s.a, sizeof(s.a), a);
        copy_text(s.b, sizeof(s.b), b);
        st = perform(d, s, false);
        if (st == Status::Ok) ++deed.count;
        return st == Status::Ok;
    }

    bool cancel(Status why) {
        while (deed.count) (void)perform(d, deed.step[--deed.count], true);
        if (deed.step) kheap::free(deed.step);
        mem::zero(&deed, sizeof(deed));
        over = true;
        st = why;
        return false;
    }

    bool finish(const char* title) {
        if (st != Status::Ok) {
            const Status why = st;
            cancel(why);
            say(d, why == Status::Unsupported ? "that needs a disk: in memory a thing can be in one constellation only" : nebula::status_text(why), true);
            refresh(d);
            return false;
        }
        over = true;
        if (!deed.count) return true;
        copy_text(deed.title, sizeof(deed.title), title);
        d.journal.done = ++d.journal.count;
        refresh(d);
        return true;
    }
};

Status blob(Desk& d, const void* data, u64 size, Out& path) {
    path.clear();
    root_of(d, path);
    path.add(den(d));
    Status st = nebula::make_path(d.session, path.s);
    if (st != Status::Ok && st != Status::Exists) return st;
    path.put('/').num(++d.journal.next_blob);
    return nebula::write_file(d.session, path.s, data, size);
}

void split_ending(const char* name, u32* stem) {
    const u32 n = static_cast<u32>(cstr::length(name));
    *stem = n;
    for (u32 i = n; i-- > 1;)
        if (name[i] == '.' && n - i <= 9) { *stem = i; return; }
}

bool free_path(Desk& d, const char* folder, const char* name, Out& out) {
    u32 stem;
    split_ending(name, &stem);
    for (u32 round = 1; round < 1000; ++round) {
        Text<NAME_BYTES + 1> leaf;
        if (round == 1) {
            leaf.add(name);
        } else {
            Text<16> tail;
            tail.put(' ').num(round);
            const u32 ending = static_cast<u32>(cstr::length(name)) - stem;
            u32 keep = stem;
            if (keep + tail.n + ending > NAME_BYTES) keep = NAME_BYTES - tail.n - ending;
            leaf.add(name, keep);
            leaf.trim_broken();
            leaf.add(tail.s).add(name + stem);
        }
        out.clear();
        out.add(folder).put('/').add(leaf.s);
        if (!exists(d, out.s)) return true;
    }
    return false;
}

const Edge* next_edge(const Sky& sky, u32 thing, u32* from) {
    while (*from < sky.edges) {
        const Edge& e = sky.edge[(*from)++];
        if (e.thing == thing) return &e;
    }
    return nullptr;
}

void edge_path(const Desk& d, const Edge& e, Out& out) { path_in(d, e.group == LOOSE ? "" : d.sky.group[e.group].name, d.sky.name_of(e), out); }

void folder_path(const Desk& d, const char* base, const char* group, Out& out) {
    (void)d;
    out.add(base);
    if (group[0]) out.put('/').add(group);
}

bool present(Desk& d) {
    if (d.view.place.where == Where::Past) {
        say(d, "this is the past: things here can only be looked at, or brought back with `restore`", true);
        return false;
    }
    if (d.view.place.where == Where::Gone) {
        say(d, "these are things you threw away: `restore` brings them back", true);
        return false;
    }
    return true;
}

bool movable(Desk& d) {
    if (!present(d)) return false;
    if (d.view.place.inside) {
        say(d, "things inside a bundle stay together; go `back` and move the whole bundle", true);
        return false;
    }
    for (u32 i = 0; i < d.picks; ++i) {
        if (!d.sky.thing[d.pick[i]].app) continue;
        Text<160> t;
        t.add(d.sky.name(d.pick[i])).add(" is part of the system and stays where it is");
        say(d, t.s, true);
        return false;
    }
    return d.picks != 0;
}

bool good_group_name(Desk& d, const char* name) {
    const u32 n = static_cast<u32>(cstr::length(name));
    bool digits = n != 0;
    for (u32 i = 0; i < n; ++i) digits = digits && name[i] >= '0' && name[i] <= '9';
    const char* why = !nebula::path::name_ok(name, n) ? "a constellation needs a name of 1 to 51 letters, without /"
                    : name[0] == '.' ? "a constellation's name cannot begin with a dot"
                    : digits ? "a number would be mistaken for a thing on the desk; give the constellation a word"
                    : nullptr;
    if (!why && !same(name, "tmp") && !same(name, "apps")) {
        Query q{};
        (void)q;
        for (u32 s = 0; s < static_cast<u32>(Sort::COUNT); ++s)
            if (same_loosely(name, words_of(static_cast<Sort>(s)).many)) why = "that word already means a kind of thing; pick another name";
    } else if (!why) {
        why = "that name is used by the system; pick another";
    }
    if (why) say(d, why, true);
    return !why;
}

u64 parse_ms(const char* s, u64 n, bool* kept) {
    u64 v = 0;
    u64 i = 0;
    for (; i < n && s[i] >= '0' && s[i] <= '9'; ++i) v = v * 10 + static_cast<u64>(s[i] - '0');
    *kept = i + 1 < n && s[i + 1] == 'k';
    return v;
}

}

void say(Desk& d, const char* text, bool bad) {
    copy_text(d.message, sizeof(d.message), text);
    d.message_bad = bad;
}

void say(Desk& d, const char* what, const char* subject, Status st) {
    Text<320> t;
    t.add(what).add(subject).add(": ").add(nebula::status_text(st));
    say(d, t.s, true);
}

bool exists(Desk& d, const char* path) {
    nebula::Info info{};
    return nebula::stat(d.session, path, &info) == Status::Ok;
}

void path_in(const Desk& d, const char* group, const char* name, Out& out) {
    out.add(d.view.place.path);
    if (group[0]) out.put('/').add(group);
    if (name[0]) out.put('/').add(name);
}

bool path_of(const Desk& d, u32 thing, Out& out) {
    out.clear();
    if (d.sky.thing[thing].app) {
        out.add("ram:/apps/").add(d.sky.name(thing));
        return true;
    }
    u32 from = 0;
    const u64 wanted = d.view.query.groups;
    const Edge* first = nullptr;
    while (const Edge* e = next_edge(d.sky, thing, &from)) {
        if (!first) first = e;
        if (e->group != LOOSE && (wanted >> e->group & 1)) { first = e; break; }
    }
    if (!first) return false;
    edge_path(d, *first, out);
    return true;
}

void forget_deeds(Desk& d) {
    Journal& j = d.journal;
    while (j.count) drop(d, deed_at(j, --j.count));
    j.first = j.done = 0;
    Text<PATH_BYTES> old;
    root_of(d, old);
    old.add(den(d));
    u32 removed = 0;
    (void)nebula::remove_tree(d.session, old.s, &removed);
}

bool undo(Desk& d) {
    Journal& j = d.journal;
    if (!j.done) { say(d, "nothing to undo", true); return false; }
    Deed& deed = deed_at(j, j.done - 1);
    Text<200> t;
    for (u32 i = deed.count; i-- > 0;) {
        const Status st = perform(d, deed.step[i], true);
        if (st == Status::Ok || (deed.step[i].act == Act::Make && st == Status::NotEmpty)) continue;
        for (u32 k = i + 1; k < deed.count; ++k) (void)perform(d, deed.step[k], false);
        t.add("cannot undo \xE2\x80\x9C").add(deed.title).add("\xE2\x80\x9D: something it touched has changed since");
        say(d, t.s, true);
        refresh(d);
        return false;
    }
    --j.done;
    t.add("undone: ").add(deed.title);
    say(d, t.s);
    refresh(d);
    return true;
}

bool redo(Desk& d) {
    Journal& j = d.journal;
    if (j.done == j.count) { say(d, "nothing to do again", true); return false; }
    Deed& deed = deed_at(j, j.done);
    Text<200> t;
    for (u32 i = 0; i < deed.count; ++i) {
        const Status st = perform(d, deed.step[i], false);
        if (st == Status::Ok || (deed.step[i].act == Act::Make && st == Status::Exists)) continue;
        while (i-- > 0) (void)perform(d, deed.step[i], true);
        t.add("cannot do \xE2\x80\x9C").add(deed.title).add("\xE2\x80\x9D again: something it touches has changed since");
        say(d, t.s, true);
        refresh(d);
        return false;
    }
    ++j.done;
    t.add("done again: ").add(deed.title);
    say(d, t.s);
    refresh(d);
    return true;
}

bool put_into(Desk& d, const char* groups) {
    if (!movable(d)) return false;
    Text<200> names;
    list_names(d, names);
    Doing doing(d);
    Text<120> places;
    char (*at)[PATH_BYTES] = static_cast<char (*)[PATH_BYTES]>(kheap::alloc_zeroed(static_cast<usize>(PATH_BYTES) * d.picks));
    if (!at) { say(d, "out of memory", true); return false; }
    u32 changed = 0;
    bool ok = true;
    const char* p = groups;
    while (ok && *p) {
        const char* cut = cstr::find(p, " and ");
        const u32 n = cut ? static_cast<u32>(cut - p) : static_cast<u32>(cstr::length(p));
        Text<NAME_BYTES * 2> name;
        name.add(p, n);
        p += cut ? n + 5 : n;
        const u32 g = d.sky.find_group(name.s);
        if (g != NONE) {
            name.clear();
            name.add(d.sky.group[g].name);
        } else if (!good_group_name(d, name.s)) {
            ok = false;
            break;
        }
        Text<PATH_BYTES> folder;
        path_in(d, name.s, "", folder);
        if (g == NONE && !exists(d, folder.s) && !doing.step(Act::Make, folder.s)) break;
        for (u32 i = 0; i < d.picks; ++i) {
            const Thing& t = d.sky.thing[d.pick[i]];
            if (g != NONE && (t.groups >> g & 1)) continue;
            Text<PATH_BYTES> from, to;
            if (at[i][0]) from.add(at[i]);
            else (void)path_of(d, d.pick[i], from);
            if (!free_path(d, folder.s, d.sky.name(d.pick[i]), to)) { doing.st = Status::Exists; break; }
            const bool moves = t.sort == Sort::Bundle || (t.loose && !at[i][0]);
            if (!doing.step(moves ? Act::Move : Act::Link, from.s, to.s)) break;
            if (moves) copy_text(at[i], PATH_BYTES, to.s);
            ++changed;
        }
        if (places.n) places.add(" and ");
        places.add(name.s);
    }
    kheap::free(at);
    if (!ok) return doing.cancel(Status::Ok);
    Text<320> title;
    title.add("put ").add(names.s).add(" into ").add(places.s);
    if (!doing.finish(title.s)) return false;
    if (!changed) {
        title.clear();
        title.add(names.s).add(d.picks == 1 ? " is already in " : " are already in ").add(places.s);
    }
    say(d, title.s);
    return true;
}

bool take_out(Desk& d, const char* group) {
    if (!movable(d)) return false;
    u32 g = group[0] ? d.sky.find_group(group) : NONE;
    if (!group[0]) {
        u64 mask = d.view.query.groups;
        if (!mask) for (u32 i = 0; i < d.picks; ++i) mask |= d.sky.thing[d.pick[i]].groups;
        if (mask && !(mask & (mask - 1))) g = static_cast<u32>(__builtin_ctzll(mask));
        else if (mask) { say(d, "out of which one? say for example: out of trip", true); return false; }
        else { say(d, "that is not in any constellation", true); return false; }
    }
    if (g == NONE) { say(d, "there is no such constellation", true); return false; }
    Text<200> names;
    list_names(d, names);
    Text<320> title;
    title.add("took ").add(names.s).add(" out of ").add(d.sky.group[g].name);
    Doing doing(d);
    u32 changed = 0;
    for (u32 i = 0; i < d.picks && doing.st == Status::Ok; ++i) {
        const Edge *here = nullptr, *other = nullptr;
        u32 from = 0;
        while (const Edge* e = next_edge(d.sky, d.pick[i], &from)) {
            if (e->group == g && !here) here = e;
            else other = e;
        }
        if (!here) continue;
        Text<PATH_BYTES> a, b;
        edge_path(d, *here, a);
        if (other) {
            edge_path(d, *other, b);
            doing.step(Act::Unlink, a.s, b.s);
        } else if (free_path(d, d.view.place.path, d.sky.name_of(*here), b)) {
            doing.step(Act::Move, a.s, b.s);
        }
        ++changed;
    }
    if (!changed) {
        title.clear();
        title.add("nothing there is in ").add(d.sky.group[g].name);
        say(d, title.s, true);
        return false;
    }
    if (!doing.finish(title.s)) return false;
    say(d, title.s);
    return true;
}

bool throw_away(Desk& d) {
    if (!movable(d)) return false;
    Text<200> names;
    list_names(d, names);
    Text<320> title;
    title.add("threw away ").add(names.s);
    Doing doing(d);
    for (u32 i = 0; i < d.picks && doing.st == Status::Ok; ++i) {
        u32 from = 0;
        while (const Edge* e = next_edge(d.sky, d.pick[i], &from)) {
            Text<PATH_BYTES> a, folder, b;
            edge_path(d, *e, a);
            root_of(d, folder);
            folder.add("/.gone");
            if (e->group != LOOSE) folder.put('/').add(d.sky.group[e->group].name);
            const Status st = nebula::make_path(d.session, folder.s);
            if (st != Status::Ok && st != Status::Exists) { doing.st = st; break; }
            if (!free_path(d, folder.s, d.sky.name_of(*e), b)) { doing.st = Status::Exists; break; }
            if (!doing.step(Act::Move, a.s, b.s)) break;
        }
    }
    if (!doing.finish(title.s)) return false;
    title.add(" \xC2\xB7 `undo` or `gone` brings back");
    say(d, title.s);
    return true;
}

namespace {

bool back_from_gone(Desk& d, Doing& doing) {
    Text<PATH_BYTES> root;
    root_of(d, root);
    for (u32 i = 0; i < d.picks && doing.st == Status::Ok; ++i) {
        u32 from = 0;
        while (const Edge* e = next_edge(d.sky, d.pick[i], &from)) {
            Text<PATH_BYTES> a, folder, b;
            edge_path(d, *e, a);
            folder_path(d, root.s, e->group == LOOSE ? "" : d.sky.group[e->group].name, folder);
            if (e->group != LOOSE && !exists(d, folder.s) && !doing.step(Act::Make, folder.s)) break;
            if (!free_path(d, folder.s, d.sky.name_of(*e), b)) { doing.st = Status::Exists; break; }
            if (!doing.step(Act::Move, a.s, b.s)) break;
        }
    }
    return doing.st == Status::Ok;
}

bool same_content(Desk& d, const char* a, const nebula::Blob& b) {
    nebula::Blob now{};
    if (nebula::read_file(d.session, a, &now) != Status::Ok) return false;
    const bool equal = now.size == b.size && (!b.size || mem::compare(now.data, b.data, static_cast<usize>(b.size)) == 0);
    nebula::release(now);
    return equal;
}

bool back_from_past(Desk& d, Doing& doing, u32* unchanged) {
    Sky* live = static_cast<Sky*>(kheap::alloc_zeroed(sizeof(Sky)));
    if (!live) { doing.st = Status::NoMemory; return false; }
    doing.st = gather(*live, d.realm, d.realm->root(), false, false, d.known);
    Text<PATH_BYTES> root;
    root_of(d, root);
    for (u32 i = 0; i < d.picks && doing.st == Status::Ok; ++i) {
        const Thing& t = d.sky.thing[d.pick[i]];
        if (t.sort == Sort::Bundle) { doing.st = Status::IsADirectory; break; }
        Text<PATH_BYTES> old, kept, to;
        (void)path_of(d, d.pick[i], old);
        nebula::Blob content{};
        doing.st = nebula::read_file(d.session, old.s, &content);
        if (doing.st != Status::Ok) break;
        for (u32 k = 0; k < live->edges && !to.n; ++k) {
            const Edge& e = live->edge[k];
            if (live->thing[e.thing].node.id != t.node.id || !same(live->name_of(e), d.sky.name(d.pick[i]))) continue;
            folder_path(d, root.s, e.group == LOOSE ? "" : live->group[e.group].name, to);
            to.put('/').add(live->name_of(e));
        }
        if (to.n && same_content(d, to.s, content)) {
            ++*unchanged;
            nebula::release(content);
            continue;
        }
        doing.st = blob(d, content.data, content.size, kept);
        nebula::release(content);
        if (doing.st != Status::Ok) break;
        if (to.n) { doing.step(Act::Swap, to.s, kept.s); continue; }
        u32 from = 0;
        Text<PATH_BYTES> first;
        while (const Edge* e = next_edge(d.sky, d.pick[i], &from)) {
            Text<PATH_BYTES> folder, at;
            folder_path(d, root.s, e->group == LOOSE ? "" : d.sky.group[e->group].name, folder);
            if (e->group != LOOSE && !exists(d, folder.s) && !doing.step(Act::Make, folder.s)) break;
            if (!free_path(d, folder.s, d.sky.name_of(*e), at)) { doing.st = Status::Exists; break; }
            if (!doing.step(first.n ? Act::Link : Act::Move, first.n ? first.s : kept.s, at.s)) break;
            if (!first.n) first = at;
        }
    }
    release(*live);
    kheap::free(live);
    return doing.st == Status::Ok;
}

}

bool bring_back(Desk& d) {
    const Where where = d.view.place.where;
    if (where == Where::Now) { say(d, "nothing here is gone; look into `gone` or a day such as `yesterday` first", true); return false; }
    if (d.view.place.inside) { say(d, "go `back` and bring the whole bundle", true); return false; }
    Text<200> names;
    list_names(d, names);
    Text<320> title;
    title.add("brought back ").add(names.s);
    const u32 wanted = d.picks;
    u32 unchanged = 0;
    {
        Doing doing(d);
        if (where == Where::Gone) (void)back_from_gone(d, doing);
        else (void)back_from_past(d, doing, &unchanged);
        if (doing.st == Status::IsADirectory) {
            doing.cancel(Status::Ok);
            say(d, "a bundle from the past cannot be brought back whole yet; its pages can be read here", true);
            return false;
        }
        if (!doing.finish(title.s)) return false;
    }
    if (unchanged == wanted) {
        title.clear();
        title.add(names.s).add(wanted == 1 ? " has not changed since" : " have not changed since");
    }
    say(d, title.s);
    return true;
}

bool rename_thing(Desk& d, const char* name) {
    if (!movable(d)) return false;
    if (d.picks != 1) { say(d, "one name fits one thing; choose a single number", true); return false; }
    const u32 thing = d.pick[0];
    const char* was = d.sky.name(thing);
    Text<NAME_BYTES * 2> full;
    full.add(name);
    u32 stem, new_stem;
    split_ending(was, &stem);
    split_ending(name, &new_stem);
    if (!name[new_stem] && was[stem] && d.sky.thing[thing].sort != Sort::Bundle) full.add(was + stem);
    if (!nebula::path::name_ok(full.s, full.n) || full.s[0] == '.') { say(d, "a name has 1 to 51 letters, no / and no dot in front", true); return false; }
    Text<320> title;
    title.add("called ").add(was).add(" ").add(full.s).add(" from now on");
    Doing doing(d);
    u32 from = 0;
    while (const Edge* e = next_edge(d.sky, thing, &from)) {
        if (same(d.sky.name_of(*e), full.s)) continue;
        Text<PATH_BYTES> a, b;
        edge_path(d, *e, a);
        path_in(d, e->group == LOOSE ? "" : d.sky.group[e->group].name, full.s, b);
        if (!doing.step(Act::Move, a.s, b.s)) break;
    }
    if (doing.st == Status::Exists) {
        doing.cancel(Status::Ok);
        say(d, "something there already has that name", true);
        return false;
    }
    if (!doing.finish(title.s)) return false;
    say(d, title.s);
    return true;
}

bool rename_group(Desk& d, u32 group, const char* name) {
    if (!present(d) || group >= d.sky.groups || !good_group_name(d, name)) return false;
    Text<320> title;
    title.add("the constellation ").add(d.sky.group[group].name).add(" is now ").add(name);
    Text<PATH_BYTES> a, b;
    path_in(d, d.sky.group[group].name, "", a);
    path_in(d, name, "", b);
    if (d.view.query.groups == 1ull << group) copy_text(d.view.names, sizeof(d.view.names), name);
    Doing doing(d);
    if (!same(d.sky.group[group].name, name)) doing.step(Act::Move, a.s, b.s);
    if (doing.st == Status::Exists) {
        doing.cancel(Status::Ok);
        say(d, "that name is taken; to join two constellations use `all into` the other one", true);
        return false;
    }
    if (!doing.finish(title.s)) return false;
    say(d, title.s);
    return true;
}

bool fold_group(Desk& d, u32 group) {
    if (!present(d) || group >= d.sky.groups) return false;
    Text<320> title;
    title.add("folded the constellation ").add(d.sky.group[group].name);
    Doing doing(d);
    for (u32 i = 0; i < d.sky.edges && doing.st == Status::Ok; ++i) {
        const Edge& e = d.sky.edge[i];
        if (e.group != group) continue;
        const Edge* other = nullptr;
        u32 from = 0;
        while (const Edge* o = next_edge(d.sky, e.thing, &from))
            if (o != &e) other = o;
        Text<PATH_BYTES> a, b;
        edge_path(d, e, a);
        if (other && other->group != group) {
            edge_path(d, *other, b);
            doing.step(Act::Unlink, a.s, b.s);
        } else if (free_path(d, d.view.place.path, d.sky.name_of(e), b)) {
            doing.step(Act::Move, a.s, b.s);
        }
    }
    Text<PATH_BYTES> folder;
    path_in(d, d.sky.group[group].name, "", folder);
    if (doing.st == Status::Ok) doing.step(Act::Unmake, folder.s);
    if (doing.st == Status::NotEmpty) {
        doing.cancel(Status::Ok);
        say(d, "a program left something hidden in it, so it stays", true);
        refresh(d);
        return false;
    }
    if (!doing.finish(title.s)) return false;
    title.add("; its things are still here");
    say(d, title.s);
    return true;
}

bool make_twice(Desk& d) {
    if (!movable(d)) return false;
    Text<200> names;
    list_names(d, names);
    Text<320> title;
    title.add("made a second ").add(names.s);
    Doing doing(d);
    for (u32 i = 0; i < d.picks && doing.st == Status::Ok; ++i) {
        const u32 thing = d.pick[i];
        if (d.sky.thing[thing].sort == Sort::Bundle) { doing.st = Status::IsADirectory; break; }
        Text<PATH_BYTES> a, kept, folder, b;
        (void)path_of(d, thing, a);
        nebula::Blob content{};
        doing.st = nebula::read_file(d.session, a.s, &content);
        if (doing.st != Status::Ok) break;
        doing.st = blob(d, content.data, content.size, kept);
        nebula::release(content);
        if (doing.st != Status::Ok) break;
        u32 cut = a.n;
        while (cut && a.s[cut - 1] != '/') --cut;
        folder.add(a.s, cut ? cut - 1 : 0);
        if (!free_path(d, folder.s, a.s + cut, b)) { doing.st = Status::Exists; break; }
        doing.step(Act::Move, kept.s, b.s);
    }
    if (doing.st == Status::IsADirectory) {
        doing.cancel(Status::Ok);
        say(d, "a bundle cannot be made twice yet", true);
        return false;
    }
    if (!doing.finish(title.s)) return false;
    say(d, title.s);
    return true;
}

void work_folder(const Desk& d, Out& out) {
    const u64 mask = d.view.query.groups;
    const bool one = !d.view.place.inside && mask && !(mask & (mask - 1));
    path_in(d, one ? d.sky.group[__builtin_ctzll(mask)].name : "", "", out);
}

bool new_page(Desk& d, const char* folder, const char* name, const char* text, u64 size, Out* path) {
    if (!present(d)) return false;
    if (!nebula::path::name_ok(name, static_cast<u32>(cstr::length(name))) || name[0] == '.') {
        say(d, "a name has 1 to 51 letters, no / and no dot in front", true);
        return false;
    }
    Text<PATH_BYTES> kept, to;
    if (!free_path(d, folder, name, to)) return false;
    Text<160> title;
    title.add("made ").add(to.s + cstr::length(folder) + 1);
    Doing doing(d);
    doing.st = blob(d, text, size, kept);
    if (doing.st == Status::Ok) doing.step(Act::Move, kept.s, to.s);
    if (!doing.finish(title.s)) return false;
    if (path) path->add(to.s);
    say(d, title.s);
    return true;
}

bool save_page(Desk& d, const char* path, const char* title, const char* text, u64 size) {
    Text<PATH_BYTES> kept;
    Text<160> t;
    t.add("changed ").add(title);
    Doing doing(d);
    doing.st = blob(d, text, size, kept);
    if (doing.st == Status::Ok) doing.step(Act::Swap, path, kept.s);
    if (!doing.finish(t.s)) return false;
    t.add(" \xC2\xB7 `undo` takes it back");
    say(d, t.s);
    return true;
}

void empty_gone(Desk& d) {
    forget_deeds(d);
    Text<PATH_BYTES> gone;
    root_of(d, gone);
    gone.add("/.gone");
    u32 removed = 0;
    const Status st = nebula::remove_tree(d.session, gone.s, &removed);
    if (st != Status::Ok && st != Status::NotFound) say(d, "could not empty ", "gone", st);
    else say(d, st == Status::NotFound ? "there was nothing in it" : "emptied for good");
    if (d.view.place.where == Where::Gone) {
        View home{};
        go_to(d, home, false);
    } else {
        refresh(d);
    }
}

void load_zone(Desk& d) {
    Text<PATH_BYTES> path;
    root_of(d, path);
    path.add(ZONE);
    nebula::Blob b{};
    d.zone = 0;
    if (nebula::read_file(d.session, path.s, &b) != Status::Ok) return;
    i32 v = 0;
    u64 i = b.size && (b.data[0] == '-' || b.data[0] == '+') ? 1 : 0;
    for (; i < b.size && b.data[i] >= '0' && b.data[i] <= '9' && v < 10000; ++i) v = v * 10 + (b.data[i] - '0');
    if (b.size && b.data[0] == '-') v = -v;
    if (v >= FAR_WEST && v <= FAR_EAST) d.zone = v;
    nebula::release(b);
}

bool set_zone(Desk& d, i32 zone) {
    Text<PATH_BYTES> path;
    root_of(d, path);
    path.add("/.desk");
    const Status made = nebula::make_path(d.session, path.s);
    path.clear();
    root_of(d, path);
    path.add(ZONE);
    Text<16> what;
    what.put(zone < 0 ? '-' : '+').num(static_cast<u64>(zone < 0 ? -zone : zone));
    const Status st = made == Status::Ok || made == Status::Exists ? nebula::write_file(d.session, path.s, what.s, what.n) : made;
    if (st != Status::Ok) { say(d, "cannot remember the time here", "", st); return false; }
    d.zone = zone;
    return true;
}

void load_moments(Desk& d) {
    d.moments = 0;
    d.last_moment = 0;
    if (!same(d.realm->name(), "disk")) return;
    nebula::Listing all{};
    if (nebula::list(d.session, "snap:/", &all, false) != Status::Ok) return;
    for (u32 i = 0; i < all.count; ++i) {
        u64 id = 0;
        for (const char* p = all.items[i].name; *p; ++p) id = id * 10 + static_cast<u64>(*p - '0');
        Text<PATH_BYTES> path;
        path.add("snap:/").add(all.items[i].name).add(MOMENT);
        nebula::Blob b{};
        if (nebula::read_file(d.session, path.s, &b) != Status::Ok) continue;
        Moment m{ id, 0, false };
        m.time = parse_ms(reinterpret_cast<const char*>(b.data), b.size, &m.kept);
        nebula::release(b);
        if (!m.time) continue;
        constexpr u32 MOST = sizeof(d.moment) / sizeof(d.moment[0]);
        u32 at = d.moments;
        while (at && d.moment[at - 1].time < m.time) --at;
        if (at == MOST) continue;
        if (d.moments == MOST) --d.moments;
        for (u32 k = d.moments; k > at; --k) d.moment[k] = d.moment[k - 1];
        d.moment[at] = m;
        ++d.moments;
    }
    nebula::release(all);
    if (d.moments) d.last_moment = d.moment[0].time;
}

Status keep_moment(Desk& d, bool kept) {
    if (!same(d.realm->name(), "disk") || !d.hooks.moment) return Status::Unavailable;
    const u64 now = d.hooks.now(d.hooks.ctx);
    if (now < CLOCK_SET_MS) return Status::Unavailable;
    Text<PATH_BYTES> path;
    root_of(d, path);
    path.add("/.desk");
    Status st = nebula::make_path(d.session, path.s);
    if (st != Status::Ok && st != Status::Exists) return st;
    path.clear();
    root_of(d, path);
    path.add(MOMENT);
    Text<40> what;
    what.num(now).add(kept ? " kept" : " hourly");
    st = nebula::write_file(d.session, path.s, what.s, what.n);
    if (st != Status::Ok) return st;
    u64 id = 0;
    st = d.hooks.moment(d.hooks.ctx, &id);
    (void)nebula::remove(d.session, path.s);
    if (st == Status::Ok) load_moments(d);
    return st;
}

void moment_before_change(Desk& d) {
    const u64 now = d.hooks.now(d.hooks.ctx);
    if (now < CLOCK_SET_MS || (d.last_moment && now >= d.last_moment && now - d.last_moment < HOUR_MS)) return;
    d.last_moment = now;
    if (keep_moment(d, false) != Status::Ok) return;
    u64 last = ~0ull;
    bool dropped = false;
    for (u32 i = 0; i < d.moments; ++i) {
        const Moment& m = d.moment[i];
        const u64 age = now > m.time ? now - m.time : 0;
        if (m.kept || age < DAY_MS) continue;
        const u64 span = age < 30 * DAY_MS ? DAY_MS : age < 365 * DAY_MS ? 7 * DAY_MS : 30 * DAY_MS;
        const u64 bucket = m.time / span * 4 + (span == DAY_MS ? 0 : span == 7 * DAY_MS ? 1 : 2);
        if (bucket != last) { last = bucket; continue; }
        if (d.hooks.forget_moment(d.hooks.ctx, m.id) == Status::Ok) dropped = true;
    }
    if (dropped) load_moments(d);
}

u32 note_shared(const Desk& d, Shared* out, u32 most) {
    u32 n = 0;
    if (d.view.place.where != Where::Now || d.view.place.inside) return 0;
    for (u32 i = 0; i < d.sky.count && n < most; ++i) {
        const Thing& t = d.sky.thing[i];
        if (!(t.groups & (t.groups - 1))) continue;
        out[n].star = t.node.id;
        out[n].groups = t.groups;
        copy_text(out[n++].name, NAME_BYTES + 1, d.sky.name(i));
    }
    return n;
}

void mend_shared(Desk& d, const Shared* was, u32 count) {
    for (u32 i = 0; i < count; ++i) {
        Text<PATH_BYTES> fresh;
        u32 changed = 0;
        for (u32 pass = 0; pass < 2 && (pass == 0 || changed == 1); ++pass) {
            for (u64 left = was[i].groups; left; left &= left - 1) {
                Text<PATH_BYTES> path;
                path_in(d, d.sky.group[__builtin_ctzll(left)].name, was[i].name, path);
                nebula::Resolved r;
                if (nebula::resolve(d.session, path.s, &r) != Status::Ok || !r.exists) continue;
                if (pass == 0) {
                    if (r.node.id == was[i].star) continue;
                    ++changed;
                    fresh = path;
                } else if (r.node.id == was[i].star) {
                    if (nebula::remove(d.session, path.s) == Status::Ok) (void)nebula::link(d.session, fresh.s, path.s);
                }
            }
        }
    }
}

}
