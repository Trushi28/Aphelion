#pragma once
#include <cosmos/moons.hpp>
#include "songs.hpp"
#include <cosmos/helm.hpp>
#include <cosmos/keymap.hpp>
#include <cosmos/nebula.hpp>

namespace desk {

constexpr u32 NONE = ~0u;
constexpr u32 MAX_THINGS = 16384;
constexpr u32 MAX_GROUPS = 64;
constexpr u8 LOOSE = 255;
constexpr u32 LINE_BYTES = 512;
constexpr u32 PATH_BYTES = 192;
constexpr u32 NAME_BYTES = nebula::NAME_BYTES;
constexpr u32 MAX_COLS = 240;
constexpr u32 MAX_ROWS = 100;
constexpr u32 TRAIL = 16;
constexpr u64 PAGE_BYTES = 1ull << 20;
constexpr u64 HOUR_MS = 3600000;
constexpr u64 DAY_MS = 24 * HOUR_MS;
constexpr u64 CLOCK_SET_MS = 946684800000ull;

struct Out {
    char* s;
    u32 cap;
    u32 n = 0;

    Out(char* to, u32 bytes) : s(to), cap(bytes) { s[0] = 0; }
    Out(char* to, u32 bytes, u32 kept) : s(to), cap(bytes), n(kept) {}
    Out& put(char c) {
        if (n + 1 < cap) { s[n++] = c; s[n] = 0; }
        return *this;
    }
    Out& add(const char* t, u32 length) {
        for (u32 i = 0; i < length; ++i) put(t[i]);
        return *this;
    }
    Out& add(const char* t) { return add(t, static_cast<u32>(cstr::length(t))); }
    Out& num(u64 v) {
        char t[24];
        u32 i = 0;
        do t[i++] = static_cast<char>('0' + v % 10); while (v /= 10);
        while (i) put(t[--i]);
        return *this;
    }
    void clear() { n = 0; s[0] = 0; }
    void trim_broken() {
        u32 at = n;
        while (at && (static_cast<u8>(s[at - 1]) & 0xC0) == 0x80) --at;
        if (!at) return;
        const u8 lead = static_cast<u8>(s[at - 1]);
        const u32 need = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : 2;
        if (n - (at - 1) < need) { n = at - 1; s[n] = 0; }
    }
};

template <u32 N>
struct Text : Out {
    char room[N];
    Text() : Out(room, N) {}
    Text(const Text&) = delete;
    Text& operator=(const Text& o) { clear(); add(o.s, o.n); return *this; }
};

char lower(char c);
bool same(const char* a, const char* b);
bool same_loosely(const char* a, const char* b);
bool same_loosely(const char* a, u32 an, const char* b);
bool holds_loosely(const char* hay, const char* needle, u32 n);
bool ends_loosely(const char* s, const char* tail);
void copy_text(char* to, u32 cap, const char* from);

enum class Sort : u8 { Page, Picture, Song, Film, Program, Routine, Moon, Bundle, Archive, Data, Part, COUNT };

struct SortWords {
    const char* one;
    const char* many;
    const char* sign;
    u32 color;
};
const SortWords& words_of(Sort s);
Sort sort_by_name(const char* name, bool* sure);
Sort sort_by_content(const char* name, const u8* head, u32 n);

struct Thing {
    nebula::Node node;
    u64 size;
    u64 time;
    u64 groups;
    u32 name;
    Sort sort;
    bool loose;
    bool app;
};

struct Edge {
    u32 thing;
    u32 name;
    u8 group;
};

struct Group {
    char name[NAME_BYTES + 1];
    nebula::Node node;
    u32 things;
};

struct Known {
    u64 star, time, size;
    Sort sort;
    bool used;
};
constexpr u32 KNOWN = 4096;

struct Sky {
    nebula::Realm* realm;
    Thing* thing;
    u32 count, capacity;
    Edge* edge;
    u32 edges, edge_capacity;
    char* names;
    u32 names_len, names_cap;
    Group group[MAX_GROUPS];
    u32 groups;
    bool cut_short;

    const char* name(u32 i) const { return names + thing[i].name; }
    const char* name_of(const Edge& e) const { return names + e.name; }
    u32 find_group(const char* text, u32 n) const;
    u32 find_group(const char* text) const { return find_group(text, static_cast<u32>(cstr::length(text))); }
};

nebula::Status gather(Sky& sky, nebula::Realm* realm, nebula::Node root, bool flat, bool apps, Known* known);
void release(Sky& sky);

enum class Order : u8 { Newest, Oldest, Biggest, Smallest, Name };

struct Query {
    u32 sorts;
    u64 groups;
    bool loose;
    Order order;
    u64 since;
    u64 min_size;
    u64 max_size;
    char needle[96];
};
bool same_query(const Query& a, const Query& b);

bool matches(const Sky& sky, u32 i, const Query& q);
u32 choose(const Sky& sky, const Query& q, u32* out);
void describe(const Sky& sky, const Query& q, Out& out);

enum class Where : u8 { Now, Past, Gone };

struct Place {
    Where where;
    u64 moment;
    u64 time;
    bool inside;
    nebula::Node bundle;
    char title[NAME_BYTES + 1];
    char path[PATH_BYTES];
};

enum class Look : u8 { Home, Things, Groups, Moments };

struct View {
    Place place;
    Query query;
    Look look;
    u32 cursor;
    u32 top;
    char names[4 * (NAME_BYTES + 1)];
};

struct Moment {
    u64 id;
    u64 time;
    bool kept;
};

enum class Act : u8 { Link, Unlink, Move, Make, Unmake, Swap };

struct Step {
    Act act;
    char a[PATH_BYTES];
    char b[PATH_BYTES];
};

struct Deed {
    Step* step;
    u32 count, capacity;
    char title[120];
};
constexpr u32 DEEDS = 32;

struct Journal {
    Deed deed[DEEDS];
    u32 first, count, done;
    u64 next_blob;
};

enum class Do : u8 {
    None, Show, Choose, Open, OpenGroup, OpenMoment, Run, Into, Out, Away, Restore, Rename, RenameGroup, Fold, Twice, About, Edit, With,
    New, Jot, Save, Zone, Undo, Redo, Back, Home, Groups, Sum, Learn, Done, Gone, EmptyGone, Moments, Keep, System, Helm, Stars, Restart, Off, Help, Again, Wake, Rest, Sound, Record, Bring, Knock, Offer, Recall, Windows, Unknown,
};

constexpr u64 WHEN_NOW = ~0ull;
constexpr u64 NO_ROW = ~0ull;
constexpr u32 DIM = 0x707890;

struct Intent {
    Do what;
    Query query;
    bool warns;
    bool ready;
    bool alone;
    u64 when;
    u32 group;
    char arg[LINE_BYTES];
    char says[320];
};

struct Cell {
    u32 cp;
    u32 look;
    constexpr bool operator==(const Cell&) const = default;
};
constexpr u32 WIDE_TAIL = 0;
constexpr u32 BOLD = 1u << 31;
constexpr u32 TURNED = 1u << 29;

struct Page {
    bool open;
    bool editing;
    bool changed;
    bool fixed;
    char title[NAME_BYTES + 1];
    char path[PATH_BYTES];
    char* text;
    u64 size, room;
    u64 at;
    u64 top;
};

struct Finish {
    int status;
    bool drew;
    char note[160];
    bool going;
};

struct Sent {
    bool there;
    char bringing[errands::LINE_BYTES];
    char offering[errands::LINE_BYTES];
};

struct Hooks {
    void* ctx;
    void (*write)(void* ctx, const char* text, u32 n);
    Finish (*run)(void* ctx, const char* folder, const char* program, u32 argc, char** argv, bool alone);
    bool (*report)(void* ctx, const char* line, helm::Sink to);
    void (*helm)(void* ctx);
    bool (*power)(void* ctx, bool restart);
    u64 (*now)(void* ctx);
    nebula::Status (*moment)(void* ctx, u64* id);
    nebula::Status (*forget_moment)(void* ctx, u64 id);
    bool (*moon)(void* ctx, const char* name, moons::Row* out);
    bool (*tell_moon)(void* ctx, const char* word, const char* name);
    void (*sound)(void* ctx, songs::Sound* out);
    bool (*hush)(void* ctx);
    bool (*turn)(void* ctx, bool up, u8* loudness);
    void (*comet)(void* ctx, Sent* out);
    bool (*errand)(void* ctx, errands::Kind kind, const char* folder, u32 count, const char* const* words);
    bool (*recall)(void* ctx);
    bool (*play)(void* ctx, const char* folder, const char* name, bool record);
    bool (*windows)(void* ctx);
    bool (*picture)(void* ctx, const char* path, const char* name);
    const char* den;
};

struct Desk {
    Hooks hooks;
    nebula::Realm* realm;
    nebula::Session session;
    Known* known;
    Sky sky;
    View view;
    View trail[TRAIL];
    u32 trail_len;
    u32* item;
    u32 items;
    u32* shown;
    u32 shown_count;
    bool live;
    u32* pick;
    u32 picks;
    bool* marked;
    Moment moment[128];
    u32 moments;
    u64 last_moment;
    i32 zone;
    Intent intent;
    char line[LINE_BYTES];
    u32 line_len, line_at;
    char past_line[32][LINE_BYTES];
    u32 past_lines, past_next, past_back;
    char ghost[NAME_BYTES * 2];
    bool assumed;
    char message[320];
    bool message_bad;
    bool asked_away;
    char learning[NAME_BYTES + 1];
    char* lesson;
    u32 lesson_len;
    u32 replaying;
    Page page;
    Journal journal;
    bool waiting;
    bool leave;
    u32 cols, rows;
    u32 item_rows;
    Cell* now_cell;
    Cell* was_cell;
    u32 cursor_col, cursor_row;
    bool painted;
};

bool open(Desk& d, const Hooks& hooks, u32 cols, u32 rows);
void close(Desk& d);
void resize(Desk& d, u32 cols, u32 rows);
void press(Desk& d, const input::Key& k);
void submit(Desk& d, const char* line);
void type_line(Desk& d, const char* text);
void paint(Desk& d);
void repaint(Desk& d);

void refresh(Desk& d);
void go_to(Desk& d, const View& v, bool remember);
void say(Desk& d, const char* text, bool bad = false);
void say(Desk& d, const char* what, const char* subject, nebula::Status st);

void sound_word(Desk& d, const errands::Word& w);
bool moon_of(const Desk& d, u32 thing, moons::Row* out);
u32 phase_color(moons::Phase p);

void understand(Desk& d, const char* line, Intent* out);
void offer_ending(Desk& d);
const char* unix_hint(const char* word);

void path_in(const Desk& d, const char* group, const char* name, Out& out);
bool path_of(const Desk& d, u32 thing, Out& out);
void load_moments(Desk& d);
nebula::Status keep_moment(Desk& d, bool kept);
void moment_before_change(Desk& d);

bool put_into(Desk& d, const char* groups);
bool take_out(Desk& d, const char* group);
bool throw_away(Desk& d);
bool bring_back(Desk& d);
bool rename_thing(Desk& d, const char* name);
bool rename_group(Desk& d, u32 group, const char* name);
bool fold_group(Desk& d, u32 group);
bool make_twice(Desk& d);
bool save_page(Desk& d, const char* path, const char* title, const char* text, u64 size);
bool new_page(Desk& d, const char* folder, const char* name, const char* text, u64 size, Out* path);
void work_folder(const Desk& d, Out& out);
bool exists(Desk& d, const char* path);
bool undo(Desk& d);
bool redo(Desk& d);
void empty_gone(Desk& d);
void forget_deeds(Desk& d);

struct Shared {
    u64 star;
    u64 groups;
    char name[NAME_BYTES + 1];
};
u32 note_shared(const Desk& d, Shared* out, u32 most);
void mend_shared(Desk& d, const Shared* was, u32 count);

bool read_page(Desk& d, const char* path, const char* title);
void show_text(Desk& d, const char* title, const char* text, u64 size);
void close_page(Desk& d);
bool page_key(Desk& d, const input::Key& k);
u64 page_row(const Page& p, u64 from, u32 cols, u64* next);
u64 page_at(const Desk& d, u64 row, u32 col);
u32 page_column(const Page& p, u64 row, u64 at);
void page_scroll(Desk& d, i32 rows);
void page_follow(Desk& d);

void size_text(Out& out, u64 bytes);
void time_text(Out& out, u64 at, u64 now, i32 zone = 0);
void time_text(const Desk& d, Out& out, u64 at);
u64 here_ms(u64 utc, i32 zone);
u64 now_here(const Desk& d);
bool zone_of(const char* clock, u64 now, i32* zone);
void load_zone(Desk& d);
bool set_zone(Desk& d, i32 zone);
void list_names(const Desk& d, Out& out);
void count_text(Out& out, u32 n, const char* one, const char* many);
constexpr u32 TILE_COLS = 30;
constexpr u32 TILE_ROWS = 8;
u32 tiles_across(const Desk& d);
u32 group_color(const Sky& sky, u32 group);

extern const char HELP[];


}
