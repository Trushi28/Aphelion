#include "desk.hpp"
#include <cosmos/civil.hpp>

namespace desk {

namespace {

constexpr u32 MAX_WORDS = 64;

struct Words {
    const char* line;
    u32 at[MAX_WORDS];
    u32 len[MAX_WORDS];
    u32 count;

    const char* text(u32 i) const { return line + at[i]; }
    bool is(u32 i, const char* w) const { return i < count && same_loosely(text(i), len[i], w); }
    bool any(u32 i, const char* const* list) const {
        for (; *list; ++list) if (is(i, *list)) return true;
        return false;
    }
    void rest(u32 from, u32 to, char* out, u32 cap) const {
        Out o(out, cap);
        if (from < to && from < count) o.add(text(from), at[to - 1] + len[to - 1] - at[from]);
    }
};

void split(const char* line, Words& w) {
    w.line = line;
    w.count = 0;
    for (u32 i = 0; line[i];) {
        while (line[i] == ' ') ++i;
        if (!line[i]) break;
        const u32 from = i;
        if (line[i] == '"') {
            ++i;
            while (line[i] && line[i] != '"') ++i;
            if (line[i]) ++i;
        } else {
            while (line[i] && line[i] != ' ') ++i;
        }
        if (w.count < MAX_WORDS) {
            w.at[w.count] = from;
            w.len[w.count++] = i - from;
        } else {
            w.len[MAX_WORDS - 1] = i - w.at[MAX_WORDS - 1];
        }
    }
}

struct Plain {
    const char* word;
    Do what;
    const char* says;
    const char* arg = "";
};

constexpr Plain PLAIN[] = {
    {"home", Do::Home, "go to the top of the desk"},
    {"desk", Do::Home, "go to the top of the desk"},
    {"sky", Do::Groups, "show all constellations"},
    {"constellations", Do::Groups, "show all constellations"},
    {"gone", Do::Gone, "look at what you threw away"},
    {"moments", Do::Moments, "show the moments you can look back to"},
    {"undo", Do::Undo, "take back the last change"},
    {"redo", Do::Redo, "do the undone change again"},
    {"back", Do::Back, "go back one step"},
    {"again", Do::Again, "do the last line again"},
    {"done", Do::Done, "stop learning and keep the routine"},
    {"help", Do::Help, "read how the desk works"},
    {"?", Do::Help, "read how the desk works"},
    {"system", Do::System, "look at the machine", "about"},
    {"running", Do::System, "see everything that is running", "orbit"},
    {"processors", Do::System, "see how busy each processor is", "suns"},
    {"memory", Do::System, "see how memory is used", "memory"},
    {"storage", Do::System, "see the drive and the volume on it", "storage"},
    {"devices", Do::System, "see what is plugged in over USB", "usb"},
    {"log", Do::System, "read the newest lines of the system log", "log"},
    {"louder", Do::Sound, "turn the sound up", "louder"},
    {"softer", Do::Sound, "turn the sound down", "softer"},
    {"hush", Do::Sound, "end every sound, and every recording", "hush"},
    {"comet", Do::System, "see which program talks to which computer", "comet"},
    {"recall", Do::Recall, "end every conversation with other computers"},
    {"stars", Do::Stars, "fly through the stars until a key is pressed", "sky"},
    {"halo", Do::Windows, "go to Halo, where windows and the web are"},
    {"windows", Do::Windows, "go to Halo, where windows and the web are"},
    {"helm", Do::Helm, "open the line shell; `desk` comes back"},
    {"restart", Do::Restart, "restart the computer"},
    {"goodnight", Do::Off, "switch the computer off"},
};

constexpr const char* VERBS[] = {"into", "out", "away", "restore", "as", "with", "twice", "about", "edit", "open", "fold", "wake", "rest", "offer", nullptr};
constexpr const char* OPENERS[] = {"play", "hear", "run", "start", "watch", "read", nullptr};
constexpr const char* FILLERS[] = {"my", "the", "in", "and", "from", "show", "me", "of", "a", "put", "throw", "take", "bring", "give", "please", "are", "is", nullptr};
constexpr const char* NEWEST[] = {"newest", "latest", "recent", nullptr};
constexpr const char* BIGGEST[] = {"biggest", "largest", nullptr};
constexpr const char* WORDS_TO_END[] = {"into ", "newest", "oldest", "biggest", "smallest", "a-z", "everything", "yesterday", "loose", "fresh", "away", "restore", "twice", "learn ", "empty gone", "new ", "edit ", "record ", "bring ", "offer", "knock ", "alone ", "call that ", "louder", "softer", "hush", nullptr};

struct Hint {
    const char* was;
    const char* says;
};

constexpr Hint HINTS[] = {
    {"ls", "there is no list command: things are already on the desk; `everything` shows them all"},
    {"dir", "there is no list command: things are already on the desk; `everything` shows them all"},
    {"cd", "there are no folders to be in: type a constellation's name to look at it"},
    {"pwd", "you are not in a folder; the top line says what you are looking at"},
    {"cat", "type a thing's number or name to open it"},
    {"rm", "point and say away: `2 away`"},
    {"del", "point and say away: `2 away`"},
    {"delete", "point and say away: `2 away`"},
    {"mv", "to rename: `2 as new name`; to file it: `2 into trip`"},
    {"move", "to file a thing: `2 into trip`"},
    {"cp", "a thing can be in many constellations without copies: `2 into trip`; a real copy is `2 twice`"},
    {"copy", "a thing can be in many constellations without copies: `2 into trip`; a real copy is `2 twice`"},
    {"mkdir", "constellations appear when something is put into them: `2 into trip`"},
    {"touch", "`new shopping list` starts a page"},
    {"nano", "`2 edit` changes a page; `new name` starts one"},
    {"grep", "just type part of a name; the desk narrows while you type"},
    {"ps", "`running` shows what is running"},
    {"top", "`running` shows what is running"},
    {"df", "`storage` shows the drive"},
    {"free", "`memory` shows how memory is used"},
    {"exit", "Esc or `back` leaves what you are looking at; `goodnight` switches off"},
    {"quit", "Esc or `back` leaves what you are looking at; `goodnight` switches off"},
    {"clear", "Esc clears the line, `home` clears the desk"},
    {"shutdown", "`goodnight` switches the computer off"},
    {"reboot", "`restart` restarts the computer"},
    {"wget", "`bring example.org/map.png` puts it on the desk"},
    {"curl", "`bring example.org/map.png` puts it on the desk"},
    {"ping", "`knock example.org` tells whether somebody is there"},
    {"ifconfig", "`comet` shows this computer's address and who talks to whom"},
    {"ip", "`comet` shows this computer's address and who talks to whom"},
    {"netstat", "`comet` shows this computer's address and who talks to whom"},
    {"sudo", "you own this computer; just say what you want"},
};

bool number(const char* s, u32 n, u32* out) {
    if (!n || n > 6) return false;
    u32 v = 0;
    for (u32 i = 0; i < n; ++i) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + static_cast<u32>(s[i] - '0');
    }
    *out = v;
    return true;
}

bool range(const char* s, u32 n, u32* lo, u32* hi) {
    if (number(s, n, lo)) { *hi = *lo; return true; }
    for (u32 i = 1; i + 1 < n; ++i)
        if (s[i] == '-') return number(s, i, lo) && number(s + i + 1, n - i - 1, hi) && *lo <= *hi;
    return false;
}

bool numeric(const Words& w, u32 i) {
    const char* s = w.text(i);
    u32 at = 0, lo, hi;
    bool any = false;
    while (at < w.len[i]) {
        u32 n = 0;
        while (at + n < w.len[i] && s[at + n] != ',') ++n;
        if (n && !range(s + at, n, &lo, &hi)) return false;
        any = any || n;
        at += n + 1;
    }
    return any;
}

bool pointing(const Words& w, u32 from, u32 to, const Desk& d) {
    if (from >= to) return false;
    bool any = false;
    for (u32 i = from; i < to; ++i) {
        if (numeric(w, i) || (w.is(i, "all") && to - from == 1) || (w.is(i, "it") && d.items)) any = true;
        else if (!w.is(i, "and")) return false;
    }
    return any;
}

void unready(Intent& t, const char* why) {
    t.ready = false;
    t.warns = true;
    copy_text(t.says, sizeof(t.says), why);
}

bool pick(Desk& d, u32 thing) {
    for (u32 i = 0; i < d.picks; ++i) if (d.pick[i] == thing) return true;
    d.pick[d.picks++] = thing;
    return true;
}

bool point(Desk& d, const Words& w, u32 from, u32 to, Intent& t, u32 limit, u32* single) {
    d.picks = 0;
    for (u32 i = from; i < to; ++i) {
        if (w.is(i, "and")) continue;
        if (w.is(i, "all")) {
            if (single) continue;
            mem::copy(d.pick, d.item, sizeof(u32) * limit);
            d.picks = limit;
            continue;
        }
        if (w.is(i, "it")) {
            const u32 k = d.view.cursor < limit ? d.view.cursor : 0;
            if (single) *single = k; else pick(d, d.item[k]);
            continue;
        }
        const char* s = w.text(i);
        for (u32 at = 0; at < w.len[i];) {
            u32 n = 0, lo = 0, hi = 0;
            while (at + n < w.len[i] && s[at + n] != ',') ++n;
            if (n && range(s + at, n, &lo, &hi)) {
                if (!lo || hi > limit) {
                    Out o(t.says, sizeof(t.says));
                    if (limit) o.add("the numbers here go from 1 to ").num(limit);
                    else o.add("there is nothing on the desk to point at");
                    t.ready = false;
                    t.warns = true;
                    return false;
                }
                for (u32 k = lo; k <= hi; ++k) if (single) *single = k - 1; else pick(d, d.item[k - 1]);
            }
            at += n + 1;
        }
    }
    return true;
}

u32 sort_word(const Words& w, u32 i) {
    for (u32 s = 0; s < static_cast<u32>(Sort::COUNT); ++s)
        if (w.is(i, words_of(static_cast<Sort>(s)).many)) return s;
    if (w.is(i, "notes") || w.is(i, "texts")) return static_cast<u32>(Sort::Page);
    if (w.is(i, "photos") || w.is(i, "images")) return static_cast<u32>(Sort::Picture);
    if (w.is(i, "music") || w.is(i, "sounds")) return static_cast<u32>(Sort::Song);
    if (w.is(i, "videos") || w.is(i, "movies")) return static_cast<u32>(Sort::Film);
    if (w.is(i, "apps")) return static_cast<u32>(Sort::Program);
    return NONE;
}

u64 unit_ms(const Words& w, u32 i) {
    struct Unit { const char* one; const char* many; u64 ms; };
    constexpr Unit UNITS[] = {{"minute", "minutes", 60000}, {"hour", "hours", HOUR_MS}, {"day", "days", DAY_MS}, {"week", "weeks", 7 * DAY_MS}, {"month", "months", 30 * DAY_MS}, {"year", "years", 365 * DAY_MS}};
    for (const Unit& u : UNITS) if (w.is(i, u.one) || w.is(i, u.many)) return u.ms;
    return 0;
}

u32 time_phrase(const Words& w, u32 i, u64 now, i32 zone, u64* when) {
    if (w.is(i, "yesterday")) { *when = now - here_ms(now, zone) % DAY_MS - 1; return 1; }
    if (w.is(i, "last")) {
        const u64 ms = i + 1 < w.count ? unit_ms(w, i + 1) : 0;
        if (ms >= DAY_MS) { *when = now - ms; return 2; }
        return 0;
    }
    if (!w.is(i + 2, "ago")) return 0;
    u32 n = 0;
    if (w.is(i, "a") || w.is(i, "an") || w.is(i, "one")) n = 1;
    else if (!number(w.text(i), w.len[i], &n)) return 0;
    const u64 ms = unit_ms(w, i + 1);
    if (!ms || n > 10000 || ms * n >= now) return 0;
    *when = now - ms * n;
    return 3;
}

void add_needle(Query& q, const char* s, u32 n) {
    if (n >= 2 && s[0] == '"') {
        ++s;
        n -= s[n - 2] == '"' ? 2 : 1;
    }
    const u32 have = static_cast<u32>(cstr::length(q.needle));
    Out o(q.needle, sizeof(q.needle), have);
    if (have) o.put(' ');
    o.add(s, n);
}

struct Said {
    Query q;
    bool noun;
    bool everything;
    bool only;
    bool ordered;
    u64 when;
    u32 words;
};

bool longest_group(const Desk& d, const Words& w, u32 i, u32 to, u32* group, u32* taken) {
    for (u32 n = to - i; n > 0; --n) {
        char name[NAME_BYTES * 2];
        w.rest(i, i + n, name, sizeof(name));
        const u32 g = d.sky.find_group(name);
        if (g == NONE) continue;
        *group = g;
        *taken = n;
        return true;
    }
    return false;
}

Said listen(Desk& d, const Words& w, u32 from, u32 to) {
    Said s{};
    const u64 now = d.hooks.now(d.hooks.ctx);
    bool first = true;
    for (u32 i = from; i < to;) {
        u32 g = 0, taken = 0;
        if (longest_group(d, w, i, to, &g, &taken)) {
            s.q.groups |= 1ull << g;
            if (first) s.noun = true;
            first = false;
            s.words += taken;
            i += taken;
            continue;
        }
        const u32 past = time_phrase(w, i, now, d.zone, &s.when);
        if (past) { s.words += past; i += past; continue; }
        const u32 sort = sort_word(w, i);
        if (sort != NONE) {
            s.q.sorts |= 1u << sort;
            if (first) s.noun = true;
            first = false;
        } else if (w.is(i, "everything") || w.is(i, "things")) {
            if (first) s.noun = true;
            s.everything = true;
            first = false;
        } else if (w.is(i, "only")) {
            s.only = true;
            first = false;
        } else if (w.is(i, "now")) {
            s.when = WHEN_NOW;
        } else if (w.any(i, NEWEST)) { s.q.order = Order::Newest; s.ordered = true; }
        else if (w.is(i, "oldest")) { s.q.order = Order::Oldest; s.ordered = true; }
        else if (w.any(i, BIGGEST)) { s.q.order = Order::Biggest; s.ordered = true; }
        else if (w.is(i, "smallest")) { s.q.order = Order::Smallest; s.ordered = true; }
        else if (w.is(i, "a-z")) { s.q.order = Order::Name; s.ordered = true; }
        else if (w.is(i, "big")) s.q.min_size = 1ull << 20;
        else if (w.is(i, "small")) s.q.max_size = 16ull << 10;
        else if (w.is(i, "loose")) s.q.loose = true;
        else if (w.is(i, "fresh")) s.q.since = now > DAY_MS ? now - DAY_MS : 1;
        else if (w.is(i, "this") && w.is(i + 1, "week") && i + 1 < to) { s.q.since = now > 7 * DAY_MS ? now - 7 * DAY_MS : 1; ++i; ++s.words; }
        else if (!w.any(i, FILLERS)) add_needle(s.q, w.text(i), w.len[i]);
        else --s.words;
        ++s.words;
        ++i;
    }
    return s;
}

Query narrowed(const Desk& d, const Said& s) {
    if (s.everything || (d.view.look != Look::Things && !d.view.place.inside && d.view.place.where == Where::Now)) return s.q;
    if (s.noun && !s.only) {
        Query q = s.q;
        if (!q.sorts) q.sorts = d.view.query.sorts;
        if (!q.groups) q.groups = d.view.query.groups;
        if (!s.ordered) q.order = d.view.query.order;
        return same_query(q, d.view.query) ? s.q : q;
    }
    Query q = d.view.query;
    if (s.q.sorts) q.sorts = s.q.sorts;
    q.groups |= s.q.groups;
    q.loose = q.loose || s.q.loose;
    if (s.ordered) q.order = s.q.order;
    if (s.q.since) q.since = s.q.since;
    if (s.q.min_size) q.min_size = s.q.min_size;
    if (s.q.max_size) q.max_size = s.q.max_size;
    if (s.q.needle[0]) add_needle(q, s.q.needle, static_cast<u32>(cstr::length(s.q.needle)));
    return q;
}

u32 named(const Desk& d, const char* name, bool programs) {
    for (u32 i = 0; i < d.sky.count; ++i) {
        const Thing& t = d.sky.thing[i];
        if (programs && t.sort != Sort::Program) continue;
        const char* has = d.sky.name(i);
        if (same_loosely(name, has)) return i;
        const u32 n = static_cast<u32>(cstr::length(name));
        if ((t.sort == Sort::Program || t.sort == Sort::Routine || t.sort == Sort::Moon) && holds_loosely(has, name, n) && cstr::length(has) > n && has[n] == '.') {
            bool start = true;
            for (u32 k = 0; k < n; ++k) start = start && lower(has[k]) == lower(name[k]);
            const char* tail = has + n;
            if (start && (same_loosely(tail, ".exe") || same_loosely(tail, ".apx") || same_loosely(tail, ".routine"))) return i;
        }
    }
    return NONE;
}

bool subject(Desk& d, const Words& w, u32 from, u32 to, Intent& t) {
    d.picks = 0;
    while (from < to && w.any(from, FILLERS)) ++from;
    if (from >= to) {
        for (u32 i = 0; i < d.sky.count; ++i) if (d.marked[i]) d.pick[d.picks++] = i;
        if (d.picks) return true;
        if (d.items == 1) return pick(d, d.item[0]);
        unready(t, d.items ? "which ones? start with their numbers, such as 1 3, or with all" : "there is nothing here to do that with");
        return false;
    }
    if (pointing(w, from, to, d)) return point(d, w, from, to, t, d.items, nullptr);
    char text[LINE_BYTES];
    w.rest(from, to, text, sizeof(text));
    const u32 one = named(d, text, false);
    if (one != NONE) return pick(d, one);
    const Said s = listen(d, w, from, to);
    if (s.words) {
        const Query q = narrowed(d, s);
        d.picks = choose(d.sky, q, d.pick);
    }
    if (d.picks) return true;
    Out o(t.says, sizeof(t.says));
    o.add("nothing here is called \xE2\x80\x9C").add(text).add("\xE2\x80\x9D");
    t.ready = false;
    t.warns = true;
    return false;
}

u32 apart(const char* a, u32 an, const char* b) {
    const u32 bn = static_cast<u32>(cstr::length(b));
    if (an > 24 || bn > 24) return 99;
    u32 row[25];
    for (u32 j = 0; j <= bn; ++j) row[j] = j;
    for (u32 i = 1; i <= an; ++i) {
        u32 corner = row[0];
        row[0] = i;
        for (u32 j = 1; j <= bn; ++j) {
            const u32 up = row[j];
            u32 best = corner + (lower(a[i - 1]) == lower(b[j - 1]) ? 0 : 1);
            if (up + 1 < best) best = up + 1;
            if (row[j - 1] + 1 < best) best = row[j - 1] + 1;
            row[j] = best;
            corner = up;
        }
    }
    return row[bn];
}

const char* nearest(const Desk& d, const char* word, u32 n) {
    const char* best = nullptr;
    u32 far = n < 3 ? 0 : n == 3 ? 2 : 3;
    auto look = [&](const char* candidate) {
        const u32 k = apart(word, n, candidate);
        if (k < far) { far = k; best = candidate; }
    };
    for (const Plain& p : PLAIN) look(p.word);
    for (u32 s = 0; s < static_cast<u32>(Sort::COUNT); ++s) look(words_of(static_cast<Sort>(s)).many);
    for (const char* const* p = WORDS_TO_END; *p; ++p) look(*p);
    for (u32 g = 0; g < d.sky.groups; ++g) look(d.sky.group[g].name);
    for (u32 i = 0; i < d.sky.count; ++i) look(d.sky.name(i));
    return best;
}

bool means_already(const Words& w, u32 from) {
    constexpr const char* LEADS[] = {"new", "jot", "record", "learn", "bring", "knock", "alone", nullptr};
    if (w.any(from, LEADS) && from + 1 < w.count) return true;
    if (numeric(w, from) || (w.is(from, "call") && w.is(from + 1, "that"))) return true;
    if (from + 1 != w.count) return false;
    for (const Plain& p : PLAIN) if (w.is(from, p.word)) return true;
    return w.is(from, "everything") || sort_word(w, from) != NONE;
}

bool looks_like_sum(const char* s) {
    if (*s == '=') return true;
    if (!((*s >= '0' && *s <= '9') || *s == '(' || *s == '.')) return false;
    for (const char* p = s; *p; ++p)
        if (*p == '*' || *p == '/' || *p == '^' || *p == '+' || *p == '%') return true;
    return false;
}

void understand_show(Desk& d, const Words& w, Intent& t) {
    const Said s = listen(d, w, 0, w.count);
    t.what = Do::Show;
    t.when = s.when;
    t.query = narrowed(d, s);
    Out o(t.says, sizeof(t.says));
    if (s.everything && !s.when && (d.view.place.where != Where::Now || d.view.place.inside)) t.when = WHEN_NOW;
    if (t.when) {
        o.add(t.when == WHEN_NOW ? "come back to now and show " : "look back at ");
        describe(d.sky, t.query, o);
        if (t.when != WHEN_NOW) {
            o.add(" as it was ");
            time_text(d, o, t.when);
        }
        return;
    }
    d.shown_count = choose(d.sky, t.query, d.shown);
    if (!d.shown_count && !same_query(t.query, s.q)) {
        const u32 count = choose(d.sky, s.q, d.shown);
        if (count) {
            t.query = s.q;
            d.shown_count = count;
            o.add("not among these, but elsewhere: ");
        }
    }
    if (d.shown_count || !t.query.needle[0]) {
        d.live = true;
        if (!o.n) o.add("show ");
        describe(d.sky, t.query, o);
        o.add(" (").num(d.shown_count).put(')');
        return;
    }
    t.what = Do::Unknown;
    t.ready = false;
    t.warns = true;
    char first[64];
    w.rest(0, 1, first, sizeof(first));
    if (const char* hint = unix_hint(first)) { o.add(hint); return; }
    o.add("nothing is called \xE2\x80\x9C").add(t.query.needle).add("\xE2\x80\x9D");
    if (w.count <= 2) {
        char whole[64];
        w.rest(0, w.count, whole, sizeof(whole));
        if (const char* near = nearest(d, whole, static_cast<u32>(cstr::length(whole)))) o.add("; did you mean ").add(near).put('?');
    }
}

void say_with(Out& o, const char* before, const Desk& d, const char* after) {
    o.add(before);
    list_names(d, o);
    o.add(after);
}

bool understand_verb(Desk& d, const Words& w, u32 lead, u32 v, Intent& t) {
    Out o(t.says, sizeof(t.says));
    const bool names = w.is(v, "into") || w.is(v, "as") || w.is(v, "with") || w.is(v, "out");
    const bool leads = v == lead && v + 1 < w.count && !names;
    const u32 from = leads ? v + 1 : 0, to = leads ? w.count : v;
    const u32 after = leads ? w.count : v + 1;
    w.rest(after, w.count, t.arg, sizeof(t.arg));

    if (w.is(v, "as") || w.is(v, "fold")) {
        char name[NAME_BYTES * 2];
        w.rest(from, to, name, sizeof(name));
        u32 g = d.sky.find_group(name);
        u32 single = NONE;
        if (d.view.look == Look::Groups && pointing(w, from, to, d) && point(d, w, from, to, t, d.sky.groups, &single)) g = single;
        if (!name[0] && w.is(v, "fold") && d.view.look == Look::Things && d.view.query.groups) g = static_cast<u32>(__builtin_ctzll(d.view.query.groups));
        if (g != NONE && g < d.sky.groups) {
            t.group = g;
            if (w.is(v, "fold")) {
                t.what = Do::Fold;
                o.add("fold ").add(d.sky.group[g].name).add(" up; its things stay on the desk");
                return true;
            }
            t.what = Do::RenameGroup;
            if (!t.arg[0]) { unready(t, "call it what?"); return true; }
            o.add("call the constellation ").add(d.sky.group[g].name).put(' ').add(t.arg).add(" from now on");
            return true;
        }
        if (w.is(v, "fold")) { unready(t, "fold which constellation?"); return true; }
    }
    const bool moonly = w.is(v, "wake") || w.is(v, "rest");
    if (moonly) {
        const bool found = subject(d, w, from, to, t);
        bool moons = found && d.picks != 0 && d.view.place.where == Where::Now;
        for (u32 i = 0; i < d.picks && moons; ++i) moons = d.sky.thing[d.pick[i]].sort == Sort::Moon;
        if (!moons) {
            mem::zero(&t, sizeof(t));
            t.ready = true;
            t.group = NONE;
            d.picks = 0;
            d.assumed = false;
            return false;
        }
        t.what = w.is(v, "wake") ? Do::Wake : Do::Rest;
        say_with(o, t.what == Do::Wake ? "wake " : "let ", d, t.what == Do::Wake ? "" : " rest until you wake it");
        return true;
    }
    if (!subject(d, w, from, to, t)) return true;

    if (w.is(v, "into")) {
        t.what = Do::Into;
        if (!t.arg[0]) { unready(t, "into which constellation? any word makes a new one"); return true; }
        say_with(o, "put ", d, " into ");
        o.add(t.arg);
        if (!cstr::find(t.arg, " and ") && d.sky.find_group(t.arg) == NONE) o.add(", a new constellation");
    } else if (w.is(v, "out")) {
        t.what = Do::Out;
        const char* g = t.arg;
        if (w.is(v + 1, "of")) w.rest(v + 2, w.count, t.arg, sizeof(t.arg));
        say_with(o, "take ", d, " out of ");
        o.add(g[0] ? g : "this constellation");
    } else if (w.is(v, "away")) {
        t.what = Do::Away;
        say_with(o, "throw ", d, " away (`gone` keeps it)");
    } else if (w.is(v, "restore")) {
        t.what = Do::Restore;
        say_with(o, "bring ", d, " back");
    } else if (w.is(v, "as")) {
        t.what = Do::Rename;
        if (!t.arg[0]) { unready(t, "call it what?"); return true; }
        say_with(o, "call ", d, " ");
        o.add(t.arg).add(" from now on");
    } else if (w.is(v, "offer")) {
        t.what = Do::Offer;
        say_with(o, "let other computers have ", d, "");
    } else if (w.is(v, "twice")) {
        t.what = Do::Twice;
        say_with(o, "make a second ", d, "");
    } else if (w.is(v, "about")) {
        t.what = Do::About;
        say_with(o, "tell more about ", d, "");
    } else if (w.is(v, "edit") || w.is(v, "open")) {
        t.what = w.is(v, "edit") ? Do::Edit : Do::Open;
        if (d.picks != 1) { unready(t, "one at a time; choose a single number"); return true; }
        say_with(o, w.is(v, "edit") ? "change " : "open ", d, "");
    } else if (w.is(v, "with")) {
        t.what = Do::With;
        char program[NAME_BYTES * 2];
        w.rest(v + 1, v + 2, program, sizeof(program));
        const u32 p = named(d, program, true);
        if (p == NONE) {
            o.add(program[0] ? "no program here is called " : "with which program?").add(program);
            t.ready = false;
            t.warns = true;
            return true;
        }
        t.group = p;
        w.rest(v + 2, w.count, t.arg, sizeof(t.arg));
        say_with(o, "open ", d, " with ");
        o.add(d.sky.name(p));
    }
    return true;
}

}

namespace {

bool address(const Desk& d, const Words& w, u32 i, bool sure) {
    char text[LINE_BYTES];
    w.rest(i, i + 1, text, sizeof(text));
    if (cstr::find(text, "://")) return true;
    if (sure || text[0] == '.' || named(d, text, false) != NONE) return false;
    bool dot = false;
    for (const char* p = text; *p && *p != '/' && *p != ':'; ++p) dot = dot || (*p == '.' && p[1] && p[1] != '/');
    return dot;
}

}

const char* unix_hint(const char* word) {
    for (const Hint& h : HINTS) if (same_loosely(word, h.was)) return h.says;
    return nullptr;
}

void understand(Desk& d, const char* line, Intent* out) {
    Intent& t = *out;
    mem::zero(&t, sizeof(t));
    t.ready = true;
    t.group = NONE;
    d.picks = 0;
    d.live = false;
    while (*line == ' ') ++line;
    Out o(t.says, sizeof(t.says));
    if (!*line) return;
    Words w;
    split(line, w);
    if (looks_like_sum(line)) {
        const char* why = nullptr;
        char answer[helm::calc::ANSWER_BYTES];
        const char* sum = *line == '=' ? line + 1 : line;
        if (helm::calc::evaluate(sum, now_here(d), answer, sizeof(answer), &why)) {
            t.what = Do::Sum;
            copy_text(t.arg, sizeof(t.arg), answer);
            o.add("= ").add(answer);
            return;
        }
        if (*line == '=') { t.what = Do::Sum; unready(t, why ? why : "that is not a sum yet"); return; }
    }
    if (w.count == 1) {
        for (const Plain& p : PLAIN) {
            if (!w.is(0, p.word)) continue;
            t.what = p.what;
            copy_text(t.arg, sizeof(t.arg), p.arg);
            o.add(p.says);
            return;
        }
    }
    if (w.is(0, "empty") && w.is(1, "gone") && w.count == 2) {
        t.what = Do::EmptyGone;
        t.warns = true;
        o.add("remove everything in gone for good; this cannot be undone");
        return;
    }
    if (w.is(0, "keep") && w.is(1, "moment") && w.count == 2) {
        t.what = Do::Keep;
        o.add("keep this moment, so you can always look back at it");
        return;
    }
    if (w.is(0, "call") && w.is(1, "that")) {
        t.what = Do::Save;
        w.rest(2, w.count, t.arg, sizeof(t.arg));
        if (!d.past_lines) { unready(t, "there is no line to name yet; do something first"); return; }
        if (!t.arg[0]) { unready(t, "call it what? saying that name does your last line again"); return; }
        if (means_already(w, 2)) { unready(t, "those words mean something already; choose another name"); return; }
        constexpr u32 LINES = sizeof(d.past_line) / sizeof(d.past_line[0]);
        o.add("from now on `").add(t.arg).add("` does what you did last: ").add(d.past_line[(d.past_next + LINES - 1) % LINES]);
        return;
    }
    if (w.is(0, "moment") && w.count == 2) {
        u32 which = 0;
        if (number(w.text(1), w.len[1], &which)) {
            if (!which || which > d.moments) { unready(t, d.moments ? "there are not that many moments; `moments` shows them" : "no moments are kept yet, so there is no past to look at"); return; }
            t.what = Do::OpenMoment;
            t.group = which - 1;
            if (d.view.look == Look::Things) t.query = d.view.query;
            o.add("look back at ");
            time_text(d, o, d.moment[which - 1].time);
            return;
        }
    }
    if (w.is(0, "it") && w.is(1, "is") && w.count == 3) {
        i32 zone = 0;
        w.rest(2, 3, t.arg, sizeof(t.arg));
        if (zone_of(t.arg, d.hooks.now(d.hooks.ctx), &zone)) {
            t.what = Do::Zone;
            t.group = static_cast<u32>(zone + static_cast<i32>(DAY_MS / 60000));
            o.add("set the clock here: ");
            const u32 far = static_cast<u32>(zone < 0 ? -zone : zone);
            if (!far) o.add("the same as the world clock");
            else {
                o.num(far / 60).add(" h ");
                if (far % 60) o.num(far % 60).add(" min ");
                o.add(zone < 0 ? "behind" : "ahead of").add(" the world clock");
            }
            return;
        }
    }
    if (w.is(0, "new") || w.is(0, "jot") || w.is(0, "record") || w.is(0, "learn")) {
        t.what = w.is(0, "new") ? Do::New : w.is(0, "jot") ? Do::Jot : w.is(0, "record") ? Do::Record : Do::Learn;
        w.rest(1, w.count, t.arg, sizeof(t.arg));
        if (!t.arg[0]) {
            unready(t, t.what == Do::New ? "new what? the words after it become the name" : t.what == Do::Jot ? "jot what? the words after it go on the page called jots" : t.what == Do::Record ? "record under which name? the microphone listens until you say hush" : "learn it under which name?");
            return;
        }
        if (t.what == Do::Learn && means_already(w, 1)) { unready(t, "those words mean something already; choose another name"); return; }
        o.add(t.what == Do::New ? "start a new page called " : t.what == Do::Jot ? "add this to the page called jots: " : t.what == Do::Record ? "listen to the microphone until you say hush, and keep it as " : "watch your next lines and remember them as ").add(t.arg);
        const u64 mask = d.view.query.groups;
        if (t.what == Do::New && d.view.look == Look::Things && mask && !(mask & (mask - 1))) o.add(" in ").add(d.sky.group[__builtin_ctzll(mask)].name);
        return;
    }
    const bool whole_address = w.count >= 1 && address(d, w, 0, true);
    if (whole_address || (w.is(0, "bring") && (w.count == 1 || address(d, w, 1, false)))) {
        const u32 at = whole_address ? 0 : 1;
        t.what = Do::Bring;
        if (w.count <= at) { unready(t, "bring what? the address of a thing, such as `bring example.org/map.png`"); return; }
        char name[NAME_BYTES * 2] = "";
        if (w.count > at + 1) {
            if (!w.is(at + 1, "as") || w.count == at + 2) { unready(t, w.is(at + 1, "as") ? "call it what?" : "one address at a time; `as map` at the end names it"); return; }
            w.rest(at + 2, w.count, name, sizeof(name));
        }
        w.rest(at, at + 1, t.arg, sizeof(t.arg));
        o.add("bring ").add(t.arg).add(" to the desk");
        if (name[0]) {
            o.add(" and call it ").add(name);
            Out whole(t.arg, sizeof(t.arg), static_cast<u32>(cstr::length(t.arg)));
            whole.put(' ').add(name);
        }
        return;
    }
    if (w.is(0, "knock")) {
        t.what = Do::Knock;
        if (w.count != 2) { unready(t, "knock where? one name of a place, such as `knock example.org`"); return; }
        w.rest(1, 2, t.arg, sizeof(t.arg));
        o.add("ask whether anybody is there at ").add(t.arg);
        return;
    }
    if (w.is(0, "alone")) {
        t.what = Do::Run;
        char program[NAME_BYTES * 2];
        w.rest(1, 2, program, sizeof(program));
        const u32 p = named(d, program, true);
        if (p == NONE) {
            o.add(program[0] ? "no program here is called " : "start which program without a way to other computers?").add(program);
            t.ready = false;
            t.warns = true;
            return;
        }
        t.alone = true;
        pick(d, p);
        w.rest(2, w.count, t.arg, sizeof(t.arg));
        o.add("start ").add(d.sky.name(p)).add(" with no way to other computers");
        if (t.arg[0]) o.add(", with ").add(t.arg);
        return;
    }
    const bool groups = d.view.look == Look::Groups, moments = d.view.look == Look::Moments;
    u32 lead = 0;
    while (lead + 1 < w.count && w.any(lead, FILLERS)) ++lead;
    if (pointing(w, 0, w.count, d)) {
        if (groups || moments) {
            u32 one = NONE;
            if (!point(d, w, 0, w.count, t, groups ? d.sky.groups : d.moments, &one)) return;
            if (one == NONE) { unready(t, "one at a time; choose a single number"); return; }
            t.what = groups ? Do::OpenGroup : Do::OpenMoment;
            t.group = one;
            if (groups) o.add("look at ").add(d.sky.group[one].name);
            else { o.add("look back at "); time_text(d, o, d.moment[one].time); }
            return;
        }
        if (!point(d, w, 0, w.count, t, d.items, nullptr)) return;
        t.what = d.picks == 1 ? Do::Open : Do::Choose;
        const Sort s = d.picks == 1 ? d.sky.thing[d.pick[0]].sort : Sort::Page;
        say_with(o, d.picks != 1 ? "choose " : s == Sort::Program ? "start " : s == Sort::Routine ? "do " : "open ", d, d.picks == 1 ? "" : "; then say what to do with them");
        return;
    }
    char first[NAME_BYTES * 2];
    w.rest(0, 1, first, sizeof(first));
    char whole[NAME_BYTES * 2];
    w.rest(0, w.count, whole, sizeof(whole));
    const u32 program = named(d, first, true);
    const bool noun = sort_word(w, 0) != NONE || d.sky.find_group(first) != NONE || w.is(0, "everything");
    if (program != NONE && !noun && (w.count == 1 || !w.any(1, VERBS))) {
        t.what = Do::Run;
        pick(d, program);
        w.rest(1, w.count, t.arg, sizeof(t.arg));
        o.add("start ").add(d.sky.name(program));
        if (t.arg[0]) o.add(" with ").add(t.arg);
        return;
    }
    const u32 exact = d.sky.find_group(whole) == NONE ? named(d, whole, false) : NONE;
    if (exact != NONE && !(w.count == 1 && sort_word(w, 0) != NONE)) {
        pick(d, exact);
        t.what = Do::Open;
        say_with(o, d.sky.thing[exact].sort == Sort::Routine ? "do " : "open ", d, "");
        return;
    }
    for (u32 v = lead; v < w.count; ++v) {
        if (!w.any(v, VERBS)) continue;
        if (understand_verb(d, w, lead, v, t)) return;
    }
    if (lead + 1 < w.count && w.any(lead, OPENERS)) {
        if (subject(d, w, lead + 1, w.count, t) && d.picks) {
            t.what = Do::Open;
            if (d.picks != 1) unready(t, "one at a time; choose a single number");
            else say_with(o, "open ", d, "");
            return;
        }
        mem::zero(&t, sizeof(t));
        t.ready = true;
        t.group = NONE;
        d.picks = 0;
        d.assumed = false;
    }
    understand_show(d, w, t);
}

void offer_ending(Desk& d) {
    d.ghost[0] = 0;
    if (d.line_at != d.line_len || !d.line_len || d.page.editing) return;
    auto offer = [&](const char* typed, u32 n, const char* whole) {
        const u32 have = static_cast<u32>(cstr::length(whole));
        if (!n || have <= n) return false;
        for (u32 i = 0; i < n; ++i) if (lower(typed[i]) != lower(whole[i])) return false;
        copy_text(d.ghost, sizeof(d.ghost), whole + n);
        return true;
    };
    u32 from = d.line_len;
    while (from && d.line[from - 1] != ' ') --from;
    const char* word = d.line + from;
    const u32 n = d.line_len - from;
    for (u32 g = 0; g < d.sky.groups; ++g) if (offer(word, n, d.sky.group[g].name)) return;
    if (n < 2) return;
    for (const Plain& p : PLAIN) if (!from && offer(word, n, p.word)) return;
    for (u32 s = 0; s < static_cast<u32>(Sort::COUNT); ++s) if (offer(word, n, words_of(static_cast<Sort>(s)).many)) return;
    for (const char* const* p = WORDS_TO_END; *p; ++p) if (offer(word, n, *p)) return;
    for (u32 i = 0; i < d.items; ++i) {
        if (d.view.look != Look::Things && d.view.look != Look::Home) break;
        if (offer(d.line, d.line_len, d.sky.name(d.item[i])) || offer(word, n, d.sky.name(d.item[i]))) return;
    }
    for (u32 i = 0; i < d.sky.count; ++i) if (offer(d.line, d.line_len, d.sky.name(i))) return;
}

void count_text(Out& out, u32 n, const char* one, const char* many) { out.num(n).put(' ').add(n == 1 ? one : many); }

void list_names(const Desk& d, Out& out) {
    if (!d.picks) { out.add("nothing"); return; }
    const u32 shown = d.picks <= 3 ? d.picks : 2;
    for (u32 i = 0; i < shown; ++i) {
        if (i) out.add(i + 1 == d.picks ? " and " : ", ");
        out.add(d.sky.name(d.pick[i]));
    }
    if (shown < d.picks) out.add(" and ").num(d.picks - shown).add(" more");
}

bool moon_of(const Desk& d, u32 thing, moons::Row* out) {
    if (!d.hooks.moon || d.view.place.where != Where::Now || !ends_loosely(d.sky.name(thing), ".moon")) return false;
    Text<NAME_BYTES + 1> name;
    name.add(d.sky.name(thing), static_cast<u32>(cstr::length(d.sky.name(thing))) - 5);
    return d.hooks.moon(d.hooks.ctx, name.s, out);
}

u32 phase_color(moons::Phase p) {
    constexpr u32 COLORS[] = {helm::palette::MIST, helm::palette::AMBER, helm::palette::MINT, helm::palette::SAND, 0xFF7A7A};
    return COLORS[static_cast<u32>(p)];
}

void size_text(Out& out, u64 bytes) {
    constexpr const char* UNITS[] = {" B", " KiB", " MiB", " GiB", " TiB"};
    u32 u = 0;
    u64 rem = 0;
    while (bytes >= 1024 && u < 4) { rem = bytes % 1024; bytes /= 1024; ++u; }
    out.num(bytes);
    if (u && bytes < 10) out.put('.').num(rem * 10 / 1024);
    out.add(UNITS[u]);
}

u64 here_ms(u64 utc, i32 zone) { return utc + static_cast<u64>(static_cast<i64>(zone) * 60000); }

u64 now_here(const Desk& d) { return here_ms(d.hooks.now(d.hooks.ctx), d.zone); }

bool zone_of(const char* s, u64 now, i32* zone) {
    u32 part[2] = {0, 0}, digits = 0, at = 0;
    for (; *s; ++s) {
        if (*s >= '0' && *s <= '9') { part[at] = part[at] * 10 + static_cast<u32>(*s - '0'); if (++digits > 2) return false; continue; }
        if (*s != ':' || at || !digits) break;
        at = 1;
        digits = 0;
    }
    if (!at || digits != 2 || part[0] > 23 || part[1] > 59 || now < CLOCK_SET_MS) return false;
    if (*s) {
        const bool late = same_loosely(s, "pm");
        if ((!late && !same_loosely(s, "am")) || !part[0] || part[0] > 12) return false;
        part[0] = part[0] % 12 + (late ? 12 : 0);
    }
    constexpr i32 DAY = 24 * 60, STEP = 15;
    const i32 there = static_cast<i32>(now / 60000 % DAY);
    i32 off = (static_cast<i32>(part[0] * 60 + part[1]) - there + DAY) % DAY;
    off = (off + STEP / 2) / STEP * STEP;
    *zone = off >= 14 * 60 ? off - DAY : off;
    return true;
}

void time_text(const Desk& d, Out& out, u64 at) { time_text(out, at, d.hooks.now(d.hooks.ctx), d.zone); }

void time_text(Out& out, u64 at, u64 now, i32 zone) {
    constexpr const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (at < CLOCK_SET_MS) { out.add("no date"); return; }
    at = here_ms(at, zone);
    now = here_ms(now, zone);
    const civil::Date a = civil::from_unix(at / 1000), n = civil::from_unix(now / 1000);
    auto clock = [&] {
        out.put(' ').put(static_cast<char>('0' + a.hour / 10)).put(static_cast<char>('0' + a.hour % 10)).put(':');
        out.put(static_cast<char>('0' + a.minute / 10)).put(static_cast<char>('0' + a.minute % 10));
    };
    if (now >= at) {
        const u64 days = now / DAY_MS - at / DAY_MS;
        if (!days && now - at < 60000) { out.add("just now"); return; }
        if (!days && now - at < HOUR_MS) { out.num((now - at) / 60000).add(" min ago"); return; }
        if (!days) { out.add("today"); clock(); return; }
        if (days == 1) { out.add("yesterday"); clock(); return; }
        if (days < 7) { out.num(days).add(" days ago"); return; }
    }
    out.num(a.day).put(' ').add(MONTHS[a.month - 1]);
    if (a.year != n.year) out.put(' ').num(a.year);
}

}
