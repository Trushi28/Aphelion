#include "desk.hpp"
#include <cosmos/civil.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/utf8.hpp>

namespace desk {

using input::Sym;
using nebula::Status;

const char HELP[] =
    "The desk\n"
    "\n"
    "Everything you have is a thing: a page, a picture, a song, a program. There are no folders to walk through and no commands to remember. Say what you want to see, then point at it. The line above the typing line always says what Enter will do.\n"
    "\n"
    "See\n"
    "  `pages`   `pictures`   `programs`   `everything`       a kind of thing\n"
    "  `trip`                                             a constellation, by its name\n"
    "  `trip pages newest`   `big films`   `fresh`            put words together\n"
    "  `lisb`                                             any part of a name\n"
    "  Each line narrows what is already there: `trip`, then `pages`, shows the pages in trip.\n"
    "  `Esc` goes back a step, `everything` starts over.\n"
    "\n"
    "Point\n"
    "  `2`                 opens the second thing\n"
    "  `1 3`   `2-5`   `all`   chooses several; the arrows and Space do the same\n"
    "\n"
    "Act\n"
    "  `1 3 into trip`     files them; an unknown word becomes a new constellation\n"
    "  `2 out of trip`     takes one out again; the thing itself stays\n"
    "  `2 as packing list` gives it a new name\n"
    "  `2 away`            throws it away; `gone` shows those, `1 restore` brings one back\n"
    "  `2 twice`           makes a real second copy\n"
    "  `2 with vim`        opens it with a program\n"
    "  `2 about`           tells everything about it\n"
    "  `undo`   `redo`       take back and repeat any of these\n"
    "\n"
    "Constellations\n"
    "  A thing can shine in several at once, and it is still one thing: change it in one and it has changed in all.\n"
    "  `sky` shows them all, `trip as holiday` renames one, `fold trip` ends one and keeps its things.\n"
    "\n"
    "Moons\n"
    "  A moon is a helper that keeps a promise. It is a page such as `greeter.moon` that says:\n"
    "    runs greet.apx hello            the program, and words for it\n"
    "    keeps running                   for a program that stays; or: page P says \"ready\"\n"
    "    keeps page hi.txt newer than 1 hour     for one that makes something and ends; or: page P exists\n"
    "    rises always                    or: every 2 hours / page P changes / asked\n"
    "    needs clock                     other moons that must be full first\n"
    "  `moons` shows them: \xE2\x97\x90 waxing is starting, \xE2\x97\x8F full keeps its promise, \xE2\x97\x91 eclipsed cannot, \xE2\x97\x8B new is resting, \xC3\x97 fallen gave up.\n"
    "  `2` tells why and shows its diary; `2 rest`, `2 wake`, `edit 2`.\n"
    "\n"
    "Sound\n"
    "  Open a song and it plays while you go on working; open another and they sound together.\n"
    "  `louder`   `softer`   `hush`   the top line shows what is sounding\n"
    "  `record idea`         listens to the microphone until you say `hush`, and keeps idea.wav\n"
    "  `new lullaby.tune`    a tune is a page of notes. Lines that belong together sound together:\n"
    "    pace 240                        steps in a minute\n"
    "    bell: c5 e5 g5+c6 - . g5        a note is a letter and a height; + together, - hold, . rest\n"
    "    drum soft: x . t . o . t .      also pluck, organ, flute and buzz; soft or loud; # and b\n"
    "    times 2                         plays the lines again; an empty line starts the next part\n"
    "    any other words                 are shown as their part begins\n"
    "\n"
    "Other computers\n"
    "  `bring example.org/map.png`   a comet fetches it and it lands on the desk; `as city map` at the end names it\n"
    "  `1 3 offer`           other computers on your network can have these, with any web browser\n"
    "  `knock example.org`   is anybody there, and how far away?\n"
    "  `comet`               who is talking to whom right now; `recall` ends all of it\n"
    "  `alone` before a program's name starts it without a way to reach anybody\n"
    "\n"
    "The past\n"
    "  `yesterday`   `pages 3 days ago`   `last week`   `moments`\n"
    "  The desk as it was. `1 restore` brings a thing back from there, `now` returns.\n"
    "\n"
    "Write\n"
    "  `new shopping list`   starts a page. `Esc` keeps it.\n"
    "  `jot call the bank`   adds a line to the page called jots.\n"
    "\n"
    "Also\n"
    "  `12*30 + 4`   `2 GiB in MiB`     sums; the answer is there while you type (start with = to be sure)\n"
    "  `learn tidy` ... `done`        remembers what you do in between; `tidy` does it again\n"
    "  `again`   `call that tidy`     does your last line again, or gives it a name\n"
    "  `it is 14:05`                  tells the desk what time it is where you are\n"
    "  the name of a program, and words after it, start that program; `#2` stands for thing 2\n"
    "  `system` `running` `memory` `storage` `devices` `log`   the machine\n"
    "  `stars`   `restart`   `goodnight`\n";

namespace {

constexpr u32 LESSON_BYTES = 4096;
constexpr u32 MAX_REPLAY = 4;
constexpr u32 MAX_SHARED = 1024;
constexpr u32 MAX_ARGS = 48;
constexpr char MOON_PAGE[] = "about \nruns \nkeeps running\nrises always\n";
constexpr char TUNE_PAGE[] = "pace 240\nbell: c5 e5 g5 c6 - g5 e5 -\nflute soft: c - - - g3 - - -\n";
constexpr u32 DIARY_SHOWN = 2048;

u32 count_here(const Desk& d) {
    return d.view.look == Look::Groups ? d.sky.groups : d.view.look == Look::Moments ? d.moments : d.items;
}

void note_names(const Desk& d, View& v) {
    Out o(v.names, sizeof(v.names));
    for (u32 g = 0; g < d.sky.groups; ++g) {
        if (!(v.query.groups >> g & 1)) continue;
        if (o.n) o.put('\n');
        o.add(d.sky.group[g].name);
    }
}

void bind_names(const Desk& d, View& v) {
    v.query.groups = 0;
    for (const char* p = v.names; *p;) {
        u32 n = 0;
        while (p[n] && p[n] != '\n') ++n;
        const u32 g = d.sky.find_group(p, n);
        if (g != NONE) v.query.groups |= 1ull << g;
        p += n;
        if (*p) ++p;
    }
}

void take_ending(Desk& d) {
    Out o(d.line, sizeof(d.line), d.line_len);
    o.add(d.ghost);
    d.line_len = d.line_at = o.n;
}

void think(Desk& d) {
    d.assumed = false;
    if (d.line_len) {
        understand(d, d.line, &d.intent);
        offer_ending(d);
        if (d.intent.what != Do::Unknown || !d.ghost[0] || d.line_len + cstr::length(d.ghost) >= LINE_BYTES) return;
        char first[32];
        u32 n = 0;
        while (n + 1 < sizeof(first) && d.line[n] && d.line[n] != ' ') { first[n] = d.line[n]; ++n; }
        first[n] = 0;
        if (unix_hint(first)) return;
        char* whole = static_cast<char*>(kheap::alloc(LINE_BYTES));
        if (!whole) return;
        Out o(whole, LINE_BYTES);
        o.add(d.line).add(d.ghost);
        understand(d, whole, &d.intent);
        kheap::free(whole);
        d.assumed = true;
    } else {
        d.picks = 0;
        d.live = false;
        d.ghost[0] = 0;
        mem::zero(&d.intent, sizeof(d.intent));
    }
}

void set_line(Desk& d, const char* s) {
    copy_text(d.line, sizeof(d.line), s);
    d.line_len = d.line_at = static_cast<u32>(cstr::length(d.line));
}

void unmark(Desk& d) { mem::zero(d.marked, sizeof(bool) * MAX_THINGS); }

View here(const Desk& d) {
    View v = d.view;
    v.cursor = v.top = 0;
    return v;
}

View home_view(const Desk& d) {
    View v{};
    Out o(v.place.path, sizeof(v.place.path));
    o.add(d.realm->name()).put(':');
    return v;
}

void remember(Desk& d, const char* line) {
    constexpr u32 LINES = sizeof(d.past_line) / sizeof(d.past_line[0]);
    if (d.past_lines && same(d.past_line[(d.past_next + LINES - 1) % LINES], line)) return;
    copy_text(d.past_line[d.past_next], LINE_BYTES, line);
    d.past_next = (d.past_next + 1) % LINES;
    if (d.past_lines < LINES) ++d.past_lines;
}

[[gnu::noinline]] void go_home(Desk& d) { go_to(d, home_view(d), true); }

[[gnu::noinline]] void go_back(Desk& d) {
    unmark(d);
    if (d.trail_len) {
        d.view = d.trail[--d.trail_len];
        refresh(d);
    } else if (d.view.look != Look::Home || d.view.place.where != Where::Now) {
        go_to(d, home_view(d), false);
    }
}

void after_visit(Desk& d) {
    load_moments(d);
    refresh(d);
    d.painted = false;
}

[[gnu::noinline]] bool starts_at_home(Desk& d, u32 program, const char* path, const char* folder, u32 argc, char* const* argv, Out& home) {
    if (d.sky.thing[program].app || !ends_loosely(path, ".exe") || !same(folder, d.view.place.path)) return false;
    for (u32 i = 0; i < argc; ++i) {
        Text<PATH_BYTES> named_here;
        named_here.add(folder).put('/').add(argv[i]);
        if (argv[i][0] && exists(d, named_here.s)) return false;
    }
    u32 cut = static_cast<u32>(cstr::length(path));
    while (cut && path[cut - 1] != '/') --cut;
    if (cut) home.add(path, cut - 1);
    return cut != 0;
}

[[gnu::noinline]] void run(Desk& d, u32 program, const char* args, const char* folder, bool alone = false) {
    if (d.view.place.where != Where::Now) { say(d, "programs run in the present; `now` returns to it", true); return; }
    char* text = static_cast<char*>(kheap::alloc(LINE_BYTES * 2 + PATH_BYTES + NAME_BYTES * 2 + sizeof(char*) * (MAX_ARGS + 1)));
    Shared* shared = static_cast<Shared*>(kheap::alloc_zeroed(sizeof(Shared) * MAX_SHARED));
    if (!text || !shared) {
        if (text) kheap::free(text);
        if (shared) kheap::free(shared);
        say(d, "out of memory", true);
        return;
    }
    char** argv = reinterpret_cast<char**>(text);
    char* path = text + sizeof(char*) * (MAX_ARGS + 1);
    char* title = path + PATH_BYTES;
    char* pool = title + NAME_BYTES * 2;
    copy_text(title, NAME_BYTES * 2, d.sky.name(program));
    Out where(path, PATH_BYTES);
    if (d.sky.thing[program].app) where.add(title);
    else (void)path_of(d, program, where);
    u32 argc = 0;
    Out o(pool, LINE_BYTES * 2);
    bool ok = true;
    for (const char* p = args; *p && ok;) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (argc == MAX_ARGS) { ok = false; break; }
        argv[argc++] = o.s + o.n;
        if (*p == '#' && p[1] >= '0' && p[1] <= '9') {
            u32 n = 0;
            for (++p; *p >= '0' && *p <= '9' && n < MAX_THINGS; ++p) n = n * 10 + static_cast<u32>(*p - '0');
            if (n && n <= d.items && (!*p || *p == ' ')) o.add(d.sky.name(d.item[n - 1]));
            else ok = false;
        } else {
            bool quoted = false;
            for (; *p && (quoted || *p != ' '); ++p) {
                if (*p == '"') quoted = !quoted;
                else o.put(*p);
            }
        }
        if (o.n + 1 >= o.cap) ok = false;
        ++o.n;
    }
    if (!ok) {
        say(d, "there is no thing with that number, or the line is too long", true);
    } else {
        Text<PATH_BYTES> home;
        if (starts_at_home(d, program, path, folder, argc, argv, home)) folder = home.s;
        const u32 count = note_shared(d, shared, MAX_SHARED);
        d.hooks.write(d.hooks.ctx, "\x1b[0m\x1b[2J\x1b[H\x1b[?25h", 17);
        const Finish f = d.hooks.run(d.hooks.ctx, folder, path, argc, argv, alone);
        mend_shared(d, shared, count);
        after_visit(d);
        Text<320> t;
        if (f.note[0]) t.add(title).add(": ").add(f.note);
        else if (f.going) t.add(title).add(" is running in its own window");
        else {
            t.add(title).add(" finished");
            if (f.status) t.add(" with status ").num(static_cast<u64>(f.status < 0 ? -static_cast<i64>(f.status) : f.status));
        }
        say(d, t.s, f.note[0] || f.status);
        if (!f.drew && !f.going) {
            d.hooks.write(d.hooks.ctx, "\x1b[0m\x1b[38;2;176;176;192m\n  ", 26);
            d.hooks.write(d.hooks.ctx, t.s, t.n);
            constexpr char KEY[] = " \xC2\xB7 any key returns to the desk\x1b[0m";
            d.hooks.write(d.hooks.ctx, KEY, sizeof(KEY) - 1);
            d.waiting = !d.replaying;
        }
    }
    kheap::free(shared);
    kheap::free(text);
}

[[gnu::noinline]] void peek(Desk& d, u32 thing, const char* path) {
    nebula::Resolved r;
    u8 head[512];
    u64 got = 0, version = 0;
    if (nebula::resolve(d.session, path, &r) != Status::Ok || !r.exists) { say(d, "it is not there any more", true); return; }
    const Status st = r.realm->ranged() ? r.realm->read_range(r.node, 0, head, sizeof(head), &got, &version) : r.realm->read_all(r.node, head, sizeof(head), &got);
    if (st != Status::Ok) { say(d, "cannot read ", d.sky.name(thing), st); return; }
    if (got > sizeof(head)) got = sizeof(head);
    constexpr u32 ROOM = 3400;
    char* room = static_cast<char*>(kheap::alloc(ROOM));
    if (!room) { say(d, "out of memory", true); return; }
    Out t(room, ROOM);
    const Sort s = d.sky.thing[thing].sort;
    t.add(d.sky.name(thing)).add("\n\nNothing on this desk can show ").add(s == Sort::Data || s == Sort::Part ? "raw data" : words_of(s).many).add(" yet, so here are its first bytes. If you have a program for it, say: with NAME\n\n");
    constexpr char HEX[] = "0123456789abcdef";
    for (u32 at = 0; at < got; at += 16) {
        for (u32 i = 0; i < 16; ++i) {
            if (at + i < got) t.put(HEX[head[at + i] >> 4]).put(HEX[head[at + i] & 15]).put(' ');
            else t.add("   ");
        }
        t.put(' ');
        for (u32 i = 0; i < 16 && at + i < got; ++i) {
            const u8 c = head[at + i];
            t.put(c >= 0x20 && c < 0x7F && c != '`' ? static_cast<char>(c) : '.');
        }
        t.put('\n');
    }
    show_text(d, d.sky.name(thing), t.s, t.n);
    kheap::free(room);
}

[[gnu::noinline]] void replay(Desk& d, const char* path) {
    if (d.replaying >= MAX_REPLAY) { say(d, "routines call each other too deep", true); return; }
    nebula::Blob b{};
    const Status st = nebula::read_file(d.session, path, &b);
    if (st != Status::Ok) { say(d, "cannot read the routine", "", st); return; }
    ++d.replaying;
    char* line = static_cast<char*>(kheap::alloc(LINE_BYTES));
    for (u64 i = 0; line && i < b.size;) {
        Out o(line, LINE_BYTES);
        while (i < b.size && b.data[i] != '\n') o.put(static_cast<char>(b.data[i++]));
        ++i;
        if (!o.n) continue;
        submit(d, line);
        if (d.message[0] && d.message_bad) {
            Text<320> t;
            t.add("stopped at `").add(line).add("`: ").add(d.message);
            say(d, t.s, true);
            break;
        }
    }
    if (line) kheap::free(line);
    --d.replaying;
    nebula::release(b);
}

[[gnu::noinline]] void show_moon(Desk& d, u32 thing, const char* path) {
    nebula::Blob page{}, diary{};
    const Status st = nebula::read_file(d.session, path, &page);
    if (st != Status::Ok) { say(d, "cannot read the moon", "", st); return; }
    Text<PATH_BYTES> beside;
    beside.add(path, static_cast<u32>(cstr::length(path)) - 5).add(".diary");
    const bool kept = nebula::read_file(d.session, beside.s, &diary) == Status::Ok;
    const u64 room = page.size + DIARY_SHOWN + 512;
    char* all = room < 1u << 20 ? static_cast<char*>(kheap::alloc(room)) : nullptr;
    if (all) {
        Out o(all, static_cast<u32>(room));
        moons::Row moon;
        if (moon_of(d, thing, &moon)) {
            o.add(moons::phase_sign(moon.phase)).add("  ").add(moons::phase_name(moon.phase));
            if (moon.why[0]) o.add(": ").add(moon.why);
        } else {
            o.add(d.view.place.where == Where::Now ? "not seen yet; moons need a disk" : "as it was; only moons on the desk of today rise");
        }
        o.add("\n\n").add(reinterpret_cast<const char*>(page.data), static_cast<u32>(page.size));
        if (kept && diary.size) {
            u64 from = diary.size > DIARY_SHOWN ? diary.size - DIARY_SHOWN : 0;
            while (from && from < diary.size && diary.data[from - 1] != '\n') ++from;
            o.add("\n\ndiary\n\n").add(reinterpret_cast<const char*>(diary.data + from), static_cast<u32>(diary.size - from));
        }
        show_text(d, d.sky.name(thing), o.s, o.n);
        kheap::free(all);
    } else {
        say(d, "out of memory", true);
    }
    nebula::release(page);
    if (kept) nebula::release(diary);
}

[[gnu::noinline]] void tell_moons(Desk& d, bool wake) {
    u32 told = 0;
    for (u32 i = 0; i < d.picks; ++i) {
        Text<NAME_BYTES + 1> name;
        name.add(d.sky.name(d.pick[i]), static_cast<u32>(cstr::length(d.sky.name(d.pick[i]))) - 5);
        if (d.hooks.tell_moon && d.hooks.tell_moon(d.hooks.ctx, wake ? "wake" : "rest", name.s)) ++told;
    }
    if (told < d.picks) { say(d, "the keeper of the moons does not answer; it needs a disk", true); return; }
    say(d, wake ? "it rises when its page says so; the sign shows its phase" : "it rests until you wake it, or until the computer starts again");
}

bool can_sound(Desk& d) {
    songs::Sound s{};
    if (d.hooks.sound) d.hooks.sound(d.hooks.ctx, &s);
    if (!s.there) say(d, "this computer has no sound", true);
    return s.there;
}

[[gnu::noinline]] void play_song(Desk& d, const char* path) {
    if (!can_sound(d)) return;
    u32 leaf = static_cast<u32>(cstr::length(path));
    while (leaf && path[leaf - 1] != '/') --leaf;
    Text<PATH_BYTES> folder;
    folder.add(path, leaf);
    if (!d.hooks.play(d.hooks.ctx, folder.s, path + leaf, false)) say(d, "too much is playing already; `hush` ends it all", true);
}

[[gnu::noinline]] void record(Desk& d, const char* name) {
    if (!can_sound(d)) return;
    if (!nebula::path::name_ok(name, static_cast<u32>(cstr::length(name))) || name[0] == '.' || cstr::length(name) > NAME_BYTES - 8) { say(d, "a recording needs a name of 1 to 43 letters", true); return; }
    Text<PATH_BYTES> folder;
    work_folder(d, folder);
    if (!d.hooks.play(d.hooks.ctx, folder.s, name, true)) { say(d, "the recording could not be started", true); return; }
    say(d, "listening; say `hush` when you are done");
}

[[gnu::noinline]] void turn_sound(Desk& d, const char* word) {
    if (!can_sound(d)) return;
    songs::Sound s{};
    d.hooks.sound(d.hooks.ctx, &s);
    const bool up = word[0] == 'l', hush = word[0] == 'h';
    if (hush && !s.now.voices) { say(d, "it is quiet already"); return; }
    if (!hush && s.now.loudness == (up ? chorus::LOUDEST : 0)) { say(d, up ? "it does not get louder than this" : "it is silent already; `louder` brings it back"); return; }
    u8 loudness = 0;
    if (!(hush ? d.hooks.hush(d.hooks.ctx) : d.hooks.turn(d.hooks.ctx, up, &loudness))) { say(d, "the chorus does not answer; try again", true); return; }
    if (hush) { say(d, "hushed"); return; }
    Text<40> t;
    t.add("loudness ").num(loudness).add(" of ").num(chorus::LOUDEST);
    say(d, t.s);
}

[[gnu::noinline]] void send_comet(Desk& d, errands::Kind kind, const char* folder, u32 count, const char* const* words, const char* says) {
    Sent s{};
    if (d.hooks.comet) d.hooks.comet(d.hooks.ctx, &s);
    if (!s.there) say(d, "Comet is resting, and it carries everything between computers; try again soon", true);
    else if (!d.hooks.errand(d.hooks.ctx, kind, folder, count, words)) say(d, "too much is on its way already; wait a little, or `recall` it", true);
    else say(d, says);
}

[[gnu::noinline]] void bring(Desk& d, const Intent& t) {
    char* text = static_cast<char*>(kheap::alloc(LINE_BYTES));
    if (!text) { say(d, "out of memory", true); return; }
    copy_text(text, LINE_BYTES, t.arg);
    u32 cut = 0;
    while (text[cut] && text[cut] != ' ') ++cut;
    const char* words[] = {text, text + cut + 1};
    const bool named = text[cut] != 0;
    text[cut] = 0;
    Text<PATH_BYTES> folder;
    work_folder(d, folder);
    if (named && (!nebula::path::name_ok(words[1], static_cast<u32>(cstr::length(words[1]))) || words[1][0] == '.' || cstr::length(words[1]) > NAME_BYTES - 8)) say(d, "a name has 1 to 43 letters, no / and no dot in front", true);
    else send_comet(d, errands::Kind::Bring, folder.s, named ? 2 : 1, words, "on its way; the top line shows how far it is");
    kheap::free(text);
}

[[gnu::noinline]] void offer(Desk& d) {
    if (d.view.place.where != Where::Now || d.view.place.inside) { say(d, "only things on the desk of today can be offered", true); return; }
    if (d.picks > errands::MOST_WORDS) { say(d, "that is too much to offer at once; 48 things are the most", true); return; }
    char* paths = static_cast<char*>(kheap::alloc(d.picks * PATH_BYTES + 1));
    const char* words[errands::MOST_WORDS];
    if (!paths) { say(d, "out of memory", true); return; }
    Text<PATH_BYTES> top;
    path_in(d, "", "", top);
    bool bundles = false;
    for (u32 i = 0; i < d.picks; ++i) {
        Out one(paths + i * PATH_BYTES, PATH_BYTES);
        bundles = bundles || d.sky.thing[d.pick[i]].sort == Sort::Bundle || d.sky.thing[d.pick[i]].app || !path_of(d, d.pick[i], one);
        u32 skip = 0;
        while (top.s[skip] && one.s[skip] == top.s[skip]) ++skip;
        while (one.s[skip] == '/') ++skip;
        words[i] = one.s + skip;
    }
    if (bundles) say(d, "bundles and Aphelion's own programs cannot be offered yet", true);
    else send_comet(d, errands::Kind::Offer, top.s, d.picks, words, "other computers can have them; the top line shows where, `recall` ends it");
    kheap::free(paths);
}

[[gnu::noinline]] void open_thing(Desk& d, u32 thing) {
    const Thing& t = d.sky.thing[thing];
    Text<PATH_BYTES> path;
    if (!path_of(d, thing, path)) { say(d, "it is not there any more", true); return; }
    switch (t.sort) {
        case Sort::Bundle: {
            View v = here(d);
            v.query = Query{};
            v.query.sorts = 0;
            v.look = Look::Things;
            v.place.inside = true;
            v.place.bundle = t.node;
            copy_text(v.place.title, sizeof(v.place.title), d.sky.name(thing));
            copy_text(v.place.path, sizeof(v.place.path), path.s);
            go_to(d, v, true);
            return;
        }
        case Sort::Page: {
            const char* name = d.sky.name(thing);
            (void)read_page(d, path.s, name);
            return;
        }
        case Sort::Routine: replay(d, path.s); return;
        case Sort::Moon: show_moon(d, thing, path.s); return;
        case Sort::Song:
            if (ends_loosely(path.s, ".wav") || ends_loosely(path.s, ".tune")) play_song(d, path.s);
            else peek(d, thing, path.s);
            return;
        case Sort::Program: {
            Text<PATH_BYTES> folder;
            if (d.view.place.where == Where::Now) work_folder(d, folder);
            run(d, thing, "", folder.s);
            return;
        }
        case Sort::Picture:
            if (d.hooks.picture && d.hooks.picture(d.hooks.ctx, path.s, d.sky.name(thing))) return;
            peek(d, thing, path.s);
            return;
        default: peek(d, thing, path.s); return;
    }
}

[[gnu::noinline]] void look_at_moment(Desk& d, u32 i, const Query& q) {
    View v{};
    v.query = q;
    v.look = Look::Things;
    v.place.where = Where::Past;
    v.place.moment = d.moment[i].id;
    v.place.time = d.moment[i].time;
    Out path(v.place.path, sizeof(v.place.path));
    path.add("snap:/").num(v.place.moment);
    go_to(d, v, true);
}

[[gnu::noinline]] void about(Desk& d) {
    Text<1400> t;
    if (d.picks > 1) {
        u64 total = 0;
        for (u32 i = 0; i < d.picks; ++i) total += d.sky.thing[d.pick[i]].size;
        t.num(d.picks).add(" things, together ");
        size_text(t, total);
        say(d, t.s);
        return;
    }
    const u32 i = d.pick[0];
    const Thing& a = d.sky.thing[i];
    Text<PATH_BYTES> path;
    (void)path_of(d, i, path);
    t.add(d.sky.name(i)).add("\n\nkind         ").add(words_of(a.sort).one).add("\nsize         ");
    size_text(t, a.size);
    t.add(" (").num(a.size).add(" bytes)\nchanged      ");
    time_text(d, t, a.time);
    t.add("\nshines in    ");
    bool any = false;
    for (u32 g = 0; g < d.sky.groups; ++g) {
        if (!(a.groups >> g & 1)) continue;
        if (any) t.add(", ");
        t.add(d.sky.group[g].name);
        any = true;
    }
    if (!any) t.add("no constellation");
    t.add("\nto programs  ").add(path.s);
    if (a.groups & (a.groups - 1)) t.add("\n\nIt is one thing in several constellations, not several copies.");
    show_text(d, d.sky.name(i), t.s, t.n);
}

[[gnu::noinline]] void jot(Desk& d, const char* text) {
    if (d.view.place.where != Where::Now || d.view.place.inside) go_to(d, home_view(d), true);
    Text<LINE_BYTES + 32> line;
    const u64 now = d.hooks.now(d.hooks.ctx);
    if (now >= CLOCK_SET_MS) {
        constexpr const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const civil::Date c = civil::from_unix(now_here(d) / 1000);
        line.num(c.day).put(' ').add(MONTHS[c.month - 1]).put(' ').num(c.year).add("  ");
    }
    line.add(text).put('\n');
    Text<PATH_BYTES> path;
    for (u32 i = 0; i < d.sky.count && !path.n; ++i)
        if (same(d.sky.name(i), "jots") && d.sky.thing[i].sort == Sort::Page) (void)path_of(d, i, path);
    if (!path.n) {
        Text<PATH_BYTES> folder;
        path_in(d, "", "", folder);
        if (new_page(d, folder.s, "jots", line.s, line.n, nullptr)) say(d, "jotted down, on a new page called jots");
        return;
    }
    nebula::Blob b{};
    const Status st = nebula::read_file(d.session, path.s, &b);
    if (st != Status::Ok) { say(d, "cannot read ", "jots", st); return; }
    char* whole = static_cast<char*>(kheap::alloc(static_cast<usize>(b.size + line.n + 1)));
    if (!whole) { nebula::release(b); say(d, "out of memory", true); return; }
    u64 n = b.size;
    mem::copy(whole, b.data, static_cast<usize>(n));
    nebula::release(b);
    if (n && whole[n - 1] != '\n') whole[n++] = '\n';
    mem::copy(whole + n, line.s, line.n);
    const bool ok = save_page(d, path.s, "jots", whole, n + line.n);
    kheap::free(whole);
    if (ok) say(d, "jotted down");
}

struct Capture {
    char* text;
    u32 n;
    static constexpr u32 ROOM = 256u << 10;
};

[[gnu::noinline]] void system_page(Desk& d, const char* what) {
    Capture c{ static_cast<char*>(kheap::alloc(Capture::ROOM)), 0 };
    if (!c.text) { say(d, "out of memory", true); return; }
    const helm::Sink to{[](void* ctx, const char* s, u32 n) {
        Capture& into = *static_cast<Capture*>(ctx);
        if (n > Capture::ROOM - into.n) n = Capture::ROOM - into.n;
        mem::copy(into.text + into.n, s, n);
        into.n += n;
    }, &c};
    if (d.hooks.report(d.hooks.ctx, what, to)) show_text(d, what, c.text, c.n);
    else say(d, "the system could not answer that", true);
    kheap::free(c.text);
}

[[gnu::noinline]] void show(Desk& d, const Intent& t) {
    if (t.when && t.when != WHEN_NOW) {
        if (!d.moments) { say(d, "no moments are kept yet, so there is no past to look at", true); return; }
        for (u32 i = 0; i < d.moments; ++i) {
            if (d.moment[i].time > t.when) continue;
            look_at_moment(d, i, t.query);
            return;
        }
        Text<200> m;
        m.add("nothing was kept that far back; this is the oldest moment, from ");
        time_text(d, m, d.moment[d.moments - 1].time);
        look_at_moment(d, d.moments - 1, t.query);
        say(d, m.s);
        return;
    }
    View v = t.when == WHEN_NOW ? home_view(d) : here(d);
    v.query = t.query;
    v.look = Look::Things;
    go_to(d, v, true);
}

[[gnu::noinline]] void open_group(Desk& d, const Intent& t) {
    View v = here(d);
    v.query = Query{};
    v.query.groups = 1ull << t.group;
    v.look = Look::Things;
    go_to(d, v, true);
}

[[gnu::noinline]] void run_named(Desk& d, const Intent& t) {
    Text<PATH_BYTES> folder;
    if (d.view.place.where == Where::Now) work_folder(d, folder);
    run(d, d.pick[0], t.arg, folder.s, t.alone);
}

[[gnu::noinline]] void open_with(Desk& d, const Intent& t) {
    Text<PATH_BYTES> path;
    Text<LINE_BYTES> args;
    args.add(t.arg);
    for (u32 i = 0; i < d.picks; ++i) {
        Text<PATH_BYTES> one;
        (void)path_of(d, d.pick[i], one);
        u32 cut = one.n;
        while (cut && one.s[cut - 1] != '/') --cut;
        Text<PATH_BYTES> folder;
        folder.add(one.s, cut ? cut - 1 : 0);
        if (i && !same(folder.s, path.s)) { say(d, "those are in different constellations; put them into one first", true); return; }
        path = folder;
        if (args.n) args.put(' ');
        args.put('"').add(one.s + cut).put('"');
    }
    run(d, t.group, args.s, path.s);
}

[[gnu::noinline]] void edit(Desk& d) {
    Text<PATH_BYTES> path;
    Text<NAME_BYTES + 1> name;
    name.add(d.sky.name(d.pick[0]));
    if (d.sky.thing[d.pick[0]].sort != Sort::Page && d.sky.thing[d.pick[0]].sort != Sort::Routine && d.sky.thing[d.pick[0]].sort != Sort::Moon && !ends_loosely(name.s, ".tune")) { say(d, "only pages, tunes, routines and moons can be changed here", true); return; }
    if (!path_of(d, d.pick[0], path) || !read_page(d, path.s, name.s)) return;
    if (d.page.fixed) { if (!d.message[0]) say(d, "this is the past; `restore` brings it back first", true); return; }
    d.page.editing = true;
    d.page.at = 0;
}

[[gnu::noinline]] void start_page(Desk& d, const Intent& t) {
    Text<PATH_BYTES> folder, path;
    work_folder(d, folder);
    const bool moon = ends_loosely(t.arg, ".moon"), tune = ends_loosely(t.arg, ".tune");
    const char* start = moon ? MOON_PAGE : tune ? TUNE_PAGE : "";
    if (!new_page(d, folder.s, t.arg, start, cstr::length(start), &path)) return;
    if (d.replaying) return;
    const char* leaf = path.s + folder.n + 1;
    if (read_page(d, path.s, leaf)) d.page.editing = true;
    d.message[0] = 0;
}

[[gnu::noinline]] void show_sky(Desk& d) {
    View v = here(d);
    v.look = Look::Groups;
    v.query = Query{};
    if (v.place.inside) v = home_view(d);
    v.look = Look::Groups;
    go_to(d, v, true);
}

[[gnu::noinline]] void show_gone(Desk& d) {
    View v = home_view(d);
    Out path(v.place.path, sizeof(v.place.path));
    path.add(d.realm->name()).add(":/.gone");
    v.look = Look::Things;
    v.place.where = Where::Gone;
    go_to(d, v, true);
}

[[gnu::noinline]] void show_moments(Desk& d) {
    View v = home_view(d);
    v.look = Look::Moments;
    go_to(d, v, true);
}

[[gnu::noinline]] void tell_sum(Desk& d, const Intent& t) {
    Text<LINE_BYTES> m;
    m.add("= ").add(t.arg);
    say(d, m.s);
}

[[gnu::noinline]] void stop_learning(Desk& d) {
    if (!d.learning[0]) { say(d, "nothing was being learned; `learn tidy` starts", true); return; }
    Text<NAME_BYTES * 2> name;
    name.add(d.learning).add(".routine");
    d.learning[0] = 0;
    if (!d.lesson_len) { say(d, "nothing happened in between, so there is nothing to remember", true); return; }
    Text<PATH_BYTES> folder;
    folder.add(d.realm->name()).put(':');
    if (d.view.place.where != Where::Now || d.view.place.inside) go_to(d, home_view(d), true);
    if (!new_page(d, folder.s, name.s, d.lesson, d.lesson_len, nullptr)) return;
    Text<200> m;
    m.add("learned; say its name to do it again: ").add(name.s, name.n - 8);
    say(d, m.s);
}

[[gnu::noinline]] void save_line(Desk& d, const char* as) {
    constexpr u32 LINES = sizeof(d.past_line) / sizeof(d.past_line[0]);
    const char* line = d.past_lines < 2 ? "" : d.past_line[(d.past_next + LINES - 2) % LINES];
    if (d.replaying || !line[0]) { say(d, "there is no line to name yet; do something first", true); return; }
    if (!nebula::path::name_ok(as, static_cast<u32>(cstr::length(as))) || as[0] == '.' || cstr::length(as) > NAME_BYTES - 8) { say(d, "a routine needs a name of 1 to 43 letters", true); return; }
    Text<LINE_BYTES + 2> whole;
    whole.add(line).put('\n');
    Text<NAME_BYTES * 2> name;
    name.add(as).add(".routine");
    Text<PATH_BYTES> folder;
    folder.add(d.realm->name()).put(':');
    if (d.view.place.where != Where::Now || d.view.place.inside) go_to(d, home_view(d), true);
    if (!new_page(d, folder.s, name.s, whole.s, whole.n, nullptr)) return;
    Text<200> m;
    m.add("say `").add(as).add("` to do that again");
    say(d, m.s);
}

void act(Desk& d, const Intent& t) {
    switch (t.what) {
        case Do::None: return;
        case Do::Show: show(d, t); return;
        case Do::Choose:
            for (u32 i = 0; i < d.picks; ++i) d.marked[d.pick[i]] = !d.marked[d.pick[i]];
            return;
        case Do::Open: open_thing(d, d.pick[0]); return;
        case Do::OpenGroup: open_group(d, t); return;
        case Do::OpenMoment: look_at_moment(d, t.group, t.query); return;
        case Do::Run: run_named(d, t); return;
        case Do::With: open_with(d, t); return;
        case Do::Into: (void)put_into(d, t.arg); return;
        case Do::Out: (void)take_out(d, t.arg); return;
        case Do::Away: (void)throw_away(d); return;
        case Do::Restore: (void)bring_back(d); return;
        case Do::Rename: (void)rename_thing(d, t.arg); return;
        case Do::RenameGroup: (void)rename_group(d, t.group, t.arg); return;
        case Do::Fold: (void)fold_group(d, t.group); return;
        case Do::Twice: (void)make_twice(d); return;
        case Do::About: about(d); return;
        case Do::Edit: edit(d); return;
        case Do::New: start_page(d, t); return;
        case Do::Jot: jot(d, t.arg); return;
        case Do::Save: save_line(d, t.arg); return;
        case Do::Zone:
            if (set_zone(d, static_cast<i32>(t.group) - static_cast<i32>(DAY_MS / 60000))) say(d, "every clock and date here goes by that from now on");
            return;
        case Do::Undo: (void)undo(d); return;
        case Do::Redo: (void)redo(d); return;
        case Do::Back: go_back(d); return;
        case Do::Home: go_home(d); return;
        case Do::Groups: show_sky(d); return;
        case Do::Gone: show_gone(d); return;
        case Do::EmptyGone:
            if (!d.asked_away && !d.replaying) {
                d.asked_away = true;
                say(d, "this cannot be undone; say `empty gone` once more to do it", true);
                return;
            }
            d.asked_away = false;
            empty_gone(d);
            return;
        case Do::Moments: show_moments(d); return;
        case Do::Keep: {
            const Status st = keep_moment(d, true);
            if (st == Status::Ok) say(d, "kept; `moments` shows it");
            else if (st == Status::Unavailable) say(d, "moments need a disk and a clock that is set", true);
            else say(d, "could not keep this moment", "", st);
            return;
        }
        case Do::Sum: tell_sum(d, t); return;
        case Do::Learn:
            if (d.replaying || d.learning[0]) { say(d, "one routine at a time; say `done` first", true); return; }
            if (!nebula::path::name_ok(t.arg, static_cast<u32>(cstr::length(t.arg))) || t.arg[0] == '.' || cstr::length(t.arg) > NAME_BYTES - 8) { say(d, "a routine needs a name of 1 to 43 letters", true); return; }
            copy_text(d.learning, sizeof(d.learning), t.arg);
            d.lesson_len = 0;
            say(d, "watching; everything you do until `done` becomes the routine");
            return;
        case Do::Done: stop_learning(d); return;
        case Do::System: system_page(d, t.arg); return;
        case Do::Helm:
            if (!d.hooks.helm) { say(d, "Helm is for repairs; it opens from the plain Desk, not from a window", true); return; }
            d.hooks.helm(d.hooks.ctx);
            if (!d.leave) after_visit(d);
            return;
        case Do::Windows: {
            if (d.hooks.windows && d.hooks.windows(d.hooks.ctx)) { say(d, d.hooks.den ? "you are among the windows already" : "the windows are back; `Files` there comes here"); return; }
            Text<PATH_BYTES> folder;
            path_in(d, "", "", folder);
            const Finish f = d.hooks.run(d.hooks.ctx, folder.s, "halo", 0, nullptr, false);
            after_visit(d);
            say(d, f.note[0] ? f.note : "back on the desk", f.note[0] != 0);
            return;
        }
        case Do::Stars:
            if (!d.hooks.report(d.hooks.ctx, "sky", helm::Sink{nullptr, nullptr})) say(d, "the stars fly on the plain Desk, not in a window", true);
            d.painted = false;
            return;
        case Do::Restart:
        case Do::Off:
            if (d.hooks.power(d.hooks.ctx, t.what == Do::Restart)) { say(d, t.what == Do::Restart ? "see you in a moment" : "good night"); return; }
            d.painted = false;
            say(d, "this machine did not switch off; it is safe to hold the power button", true);
            return;
        case Do::Help: show_text(d, "help", HELP, sizeof(HELP) - 1); return;
        case Do::Again: return;
        case Do::Wake:
        case Do::Rest: tell_moons(d, t.what == Do::Wake); return;
        case Do::Sound: turn_sound(d, t.arg); return;
        case Do::Record: record(d, t.arg); return;
        case Do::Bring: bring(d, t); return;
        case Do::Knock: {
            const char* whom = t.arg;
            Text<PATH_BYTES> folder;
            path_in(d, "", "", folder);
            send_comet(d, errands::Kind::Knock, folder.s, 1, &whom, "knocking");
            return;
        }
        case Do::Offer: offer(d); return;
        case Do::Recall:
            if (d.hooks.recall && d.hooks.recall(d.hooks.ctx)) say(d, "every conversation with another computer has ended");
            else say(d, "Comet is resting, so nothing is on its way", true);
            return;
        case Do::Unknown: say(d, t.says, true); return;
    }
}

}

void sound_word(Desk& d, const errands::Word& w) {
    if (w.made && !w.bad) refresh(d);
    say(d, w.text, w.bad);
}

void refresh(Desk& d) {
    nebula::Resolved r;
    Status st = nebula::resolve(d.session, d.view.place.path, &r);
    const bool there = st == Status::Ok && (r.is_root || r.exists);
    if (!there && d.view.place.where != Where::Gone) {
        if (d.view.place.where == Where::Now && !d.view.place.inside) return;
        d.view = home_view(d);
        st = nebula::resolve(d.session, d.view.place.path, &r);
    }
    unmark(d);
    d.picks = 0;
    d.live = false;
    if (!there && d.view.place.where == Where::Gone) {
        release(d.sky);
        d.sky.realm = d.realm;
    } else {
        const nebula::Node root = r.is_root ? r.realm->root() : r.node;
        st = gather(d.sky, r.realm, root, d.view.place.inside, d.view.place.where == Where::Now && !d.view.place.inside, d.known);
        if (st != Status::Ok) say(d, "cannot read everything here", "", st);
        else if (d.sky.cut_short) say(d, "there is more here than the desk can hold, so some things are missing", true);
    }
    bind_names(d, d.view);
    d.items = choose(d.sky, d.view.query, d.item);
    const u32 count = count_here(d);
    if (d.view.cursor >= count) d.view.cursor = count ? count - 1 : 0;
    if (d.view.top > d.view.cursor) d.view.top = d.view.cursor;
    think(d);
}

void go_to(Desk& d, const View& to, bool keep) {
    View v = to;
    note_names(d, v);
    if (keep) {
        if (d.trail_len == TRAIL) {
            for (u32 i = 1; i < TRAIL; ++i) d.trail[i - 1] = d.trail[i];
            --d.trail_len;
        }
        note_names(d, d.view);
        d.trail[d.trail_len++] = d.view;
    }
    d.view = v;
    refresh(d);
}

void type_line(Desk& d, const char* text) {
    set_line(d, text);
    think(d);
}

void submit(Desk& d, const char* text) {
    char* line = static_cast<char*>(kheap::alloc(LINE_BYTES));
    Intent* t = static_cast<Intent*>(kheap::alloc_zeroed(sizeof(Intent)));
    if (!line || !t) {
        if (line) kheap::free(line);
        if (t) kheap::free(t);
        return;
    }
    copy_text(line, LINE_BYTES, text);
    d.message[0] = 0;
    d.message_bad = false;
    understand(d, line, t);
    if (t->what == Do::Again) {
        constexpr u32 LINES = sizeof(d.past_line) / sizeof(d.past_line[0]);
        if (d.past_lines && !d.replaying) {
            copy_text(line, LINE_BYTES, d.past_line[(d.past_next + LINES - 1) % LINES]);
            understand(d, line, t);
        } else say(d, "nothing was done yet", true);
    } else if (!d.replaying) {
        remember(d, line);
    }
    if (t->what != Do::EmptyGone) d.asked_away = false;
    if (!d.replaying) {
        d.line[0] = 0;
        d.line_len = d.line_at = 0;
        d.past_back = 0;
        d.ghost[0] = 0;
        d.assumed = false;
    }
    const bool learnable = d.learning[0] && !d.replaying && t->what != Do::Done && t->what != Do::Learn && t->what != Do::Undo && t->what != Do::Save;
    if (t->ready) act(d, *t);
    else say(d, t->says, true);
    if (learnable && t->ready && !d.message_bad) {
        const u32 n = static_cast<u32>(cstr::length(line));
        if (d.lesson_len + n + 1 <= LESSON_BYTES) {
            mem::copy(d.lesson + d.lesson_len, line, n);
            d.lesson_len += n;
            d.lesson[d.lesson_len++] = '\n';
        } else say(d, "that is too long for one routine; this line was not remembered", true);
    }
    d.live = false;
    d.picks = 0;
    if (!d.replaying) mem::zero(&d.intent, sizeof(d.intent));
    kheap::free(t);
    kheap::free(line);
}

void press(Desk& d, const input::Key& k) {
    if (d.waiting) {
        d.waiting = false;
        d.painted = false;
        return;
    }
    if (d.page.open) {
        (void)page_key(d, k);
        return;
    }
    const u32 count = count_here(d);
    auto move = [&](i32 by) {
        if (d.live && d.line_len) {
            if (d.assumed) take_ending(d);
            submit(d, d.line);
            return;
        }
        if (!count) return;
        const i64 to = static_cast<i64>(d.view.cursor) + by;
        d.view.cursor = to < 0 ? 0 : to >= count ? count - 1 : static_cast<u32>(to);
    };
    auto recall = [&](u32 back) {
        constexpr u32 LINES = sizeof(d.past_line) / sizeof(d.past_line[0]);
        if (back > d.past_lines) return;
        d.past_back = back;
        set_line(d, back ? d.past_line[(d.past_next + LINES - back) % LINES] : "");
    };
    auto cut = [&](u32 from, u32 to) {
        mem::move(d.line + from, d.line + to, d.line_len - to + 1);
        d.line_len -= to - from;
        d.line_at = from;
    };
    auto left = [&](u32 at) {
        if (at) --at;
        while (at && (static_cast<u8>(d.line[at]) & 0xC0) == 0x80) --at;
        return at;
    };
    auto right = [&](u32 at) {
        if (at < d.line_len) ++at;
        while (at < d.line_len && (static_cast<u8>(d.line[at]) & 0xC0) == 0x80) ++at;
        return at;
    };
    const char plain = k.is_text() && k.ctrl() ? static_cast<char>(k.cp) : 0;
    if (k.sym == Sym::Enter) {
        if (d.assumed) take_ending(d);
        if (d.line_len) { submit(d, d.line); return; }
        if (!count) return;
        bool marks = false;
        for (u32 i = 0; i < d.sky.count && !marks; ++i) marks = d.marked[i];
        if (marks) { say(d, "say what to do with the chosen things, such as `into trip` or `away`"); return; }
        Text<16> n;
        n.num(d.view.cursor + 1);
        d.message[0] = 0;
        Intent* t = static_cast<Intent*>(kheap::alloc_zeroed(sizeof(Intent)));
        if (!t) return;
        understand(d, n.s, t);
        if (t->ready) act(d, *t);
        d.picks = 0;
        kheap::free(t);
        return;
    }
    if (k.sym == Sym::Escape || plain == 'c') {
        d.message[0] = 0;
        d.asked_away = false;
        if (d.line_len) set_line(d, "");
        else {
            bool marks = false;
            for (u32 i = 0; i < d.sky.count && !marks; ++i) marks = d.marked[i];
            if (marks) unmark(d);
            else if (k.sym == Sym::Escape) go_back(d);
        }
    } else if (plain == 'l') { d.painted = false; return; }
    else if (plain == 'z') { submit(d, "undo"); return; }
    else if (plain == 'y') { submit(d, "redo"); return; }
    else if (plain == 'u') cut(0, d.line_at);
    else if (plain == 'k') cut(d.line_at, d.line_len);
    else if (plain == 'w') {
        u32 at = d.line_at;
        while (at && d.line[at - 1] == ' ') --at;
        while (at && d.line[at - 1] != ' ') --at;
        cut(at, d.line_at);
    } else if (plain == 'a') d.line_at = 0;
    else if (plain == 'e') d.line_at = d.line_len;
    else if (d.view.look == Look::Groups && !d.line_len && (k.sym == Sym::Left || k.sym == Sym::Right)) { move(k.sym == Sym::Left ? -1 : 1); return; }
    else if (k.sym == Sym::Up || k.sym == Sym::Down) {
        const bool up = k.sym == Sym::Up;
        if (d.view.look == Look::Groups && !k.ctrl() && !d.line_len) {
            const u32 across = tiles_across(d);
            if (up ? d.view.cursor >= across : d.view.cursor / across < (count - 1) / across) move(up ? -static_cast<i32>(across) : static_cast<i32>(across));
            return;
        }
        if (!k.ctrl()) { move(up ? -1 : 1); return; }
        if (up || d.past_back) recall(up ? d.past_back + 1 : d.past_back - 1);
    } else if (k.sym == Sym::PageUp) { move(-static_cast<i32>(d.item_rows)); return; }
    else if (k.sym == Sym::PageDown) { move(static_cast<i32>(d.item_rows)); return; }
    else if (k.sym == Sym::Tab || ((k.sym == Sym::Right || k.sym == Sym::End) && d.line_at == d.line_len && d.ghost[0])) {
        if (!d.ghost[0] || d.line_len + cstr::length(d.ghost) >= LINE_BYTES) return;
        take_ending(d);
    } else if (k.sym == Sym::Left) d.line_at = left(d.line_at);
    else if (k.sym == Sym::Right) d.line_at = right(d.line_at);
    else if (k.sym == Sym::Home) { if (d.line_len) d.line_at = 0; else d.view.cursor = 0; }
    else if (k.sym == Sym::End) { if (d.line_len) d.line_at = d.line_len; else d.view.cursor = count ? count - 1 : 0; }
    else if (k.sym == Sym::Backspace) cut(left(d.line_at), d.line_at);
    else if (k.sym == Sym::Delete) cut(d.line_at, right(d.line_at));
    else if (k.is_text() && !k.ctrl() && !k.alt() && k.cp >= 0x20) {
        if (k.cp == ' ' && !d.line_len) {
            if (d.view.look != Look::Things && d.view.look != Look::Home) return;
            if (count) d.marked[d.item[d.view.cursor]] = !d.marked[d.item[d.view.cursor]];
            move(1);
            return;
        }
        char e[4];
        const u32 n = utf8::encode(k.cp, e);
        if (d.line_len + n >= LINE_BYTES) return;
        d.message[0] = 0;
        mem::move(d.line + d.line_at + n, d.line + d.line_at, d.line_len - d.line_at + 1);
        mem::copy(d.line + d.line_at, e, n);
        d.line_len += n;
        d.line_at += n;
    } else return;
    think(d);
}

void resize(Desk& d, u32 cols, u32 rows) {
    d.cols = cols < 32 ? 32 : cols > MAX_COLS ? MAX_COLS : cols;
    d.rows = rows < 12 ? 12 : rows > MAX_ROWS ? MAX_ROWS : rows;
    d.item_rows = d.rows - 8;
    d.painted = false;
}

bool open(Desk& d, const Hooks& hooks, u32 cols, u32 rows) {
    d.hooks = hooks;
    nebula::Realm* disk = nebula::find_realm("disk");
    d.realm = disk && nebula::disk_is_mounted() ? disk : nebula::find_realm("ram");
    if (!d.realm) return false;
    nebula::init_session(d.session, d.realm->name());
    d.known = static_cast<Known*>(kheap::alloc_zeroed(sizeof(Known) * KNOWN));
    d.item = static_cast<u32*>(kheap::alloc_zeroed(sizeof(u32) * MAX_THINGS));
    d.shown = static_cast<u32*>(kheap::alloc_zeroed(sizeof(u32) * MAX_THINGS));
    d.pick = static_cast<u32*>(kheap::alloc_zeroed(sizeof(u32) * MAX_THINGS));
    d.marked = static_cast<bool*>(kheap::alloc_zeroed(sizeof(bool) * MAX_THINGS));
    d.lesson = static_cast<char*>(kheap::alloc_zeroed(LESSON_BYTES));
    d.now_cell = static_cast<Cell*>(kheap::alloc_zeroed(sizeof(Cell) * MAX_COLS * MAX_ROWS));
    d.was_cell = static_cast<Cell*>(kheap::alloc_zeroed(sizeof(Cell) * MAX_COLS * MAX_ROWS));
    if (!d.known || !d.item || !d.shown || !d.pick || !d.marked || !d.lesson || !d.now_cell || !d.was_cell) { close(d); return false; }
    resize(d, cols, rows);
    forget_deeds(d);
    load_zone(d);
    load_moments(d);
    d.view = home_view(d);
    refresh(d);
    const u64 now = hooks.now(hooks.ctx);
    const u32 hour = now >= CLOCK_SET_MS ? civil::from_unix(now_here(d) / 1000).hour : 24;
    if (!d.message[0]) say(d, hour < 5 ? "Still up? Name what you want to see." : hour < 12 ? "Good morning. Name what you want to see." : hour < 18 ? "Good afternoon. Name what you want to see." : hour < 24 ? "Good evening. Name what you want to see." : "Hello. Name what you want to see.");
    return true;
}

void close(Desk& d) {
    if (d.realm) forget_deeds(d);
    close_page(d);
    nebula::close_session(d.session);
    release(d.sky);
    void* all[] = {d.known, d.item, d.shown, d.pick, d.marked, d.lesson, d.now_cell, d.was_cell};
    for (void* p : all) if (p) kheap::free(p);
    mem::zero(&d, sizeof(d));
}

}
