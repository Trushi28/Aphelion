#include <cosmos/comet.hpp>
#include <cosmos/types.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/stellar.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/nebula.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/helm.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/helm_parse.hpp>
#include <cosmos/helm_rows.hpp>
#include "../userland/desk/desk.hpp"
#include <cosmos/cornea_font.hpp>

extern "C" {
int printf(const char*, ...);
void* malloc(unsigned long);
void* aligned_alloc(unsigned long, unsigned long);
void* calloc(unsigned long, unsigned long);
void free(void*);
int sched_yield(void);
void* fopen(const char*, const char*);
unsigned long fread(void*, unsigned long, unsigned long, void*);
int fclose(void*);
int snprintf(char*, unsigned long, const char*, ...);
}

#ifdef FAR_HOST
#include "../userland/desk/far.hpp"
bool far_host_begin(u64 sectors, u64 (*now)(), u64* disk, u64* apps);
bool far_host_moment(u64* id);
bool far_host_clean();
u64 far_host_calls();
namespace nebula {
Status disk_snapshot(u64* id) { return far_host_moment(id) ? Status::Ok : Status::Io; }
}
static u64 g_far_disk;
#endif

static u8* g_disk;
static u64 g_sectors;

namespace blockdev {
bool read_sector(u64 s, void* b) { if (s >= g_sectors) return false; mem::copy(b, g_disk + s * 512, 512); return true; }
bool write_sector(u64 s, const void* b) { if (s >= g_sectors) return false; mem::copy(g_disk + s * 512, b, 512); return true; }
bool read_sectors(u64 s, u64 n, void* b) { if (s + n > g_sectors) return false; mem::copy(b, g_disk + s * 512, n * 512); return true; }
bool write_sectors(u64 s, u64 n, const void* b) { if (s + n > g_sectors) return false; mem::copy(g_disk + s * 512, b, n * 512); return true; }
u64 capacity_sectors() { return g_sectors; }
bool flush() { return true; }
bool present() { return true; }
}

namespace orbital {
void yield() { sched_yield(); }
void mutex_wait(const u64*, u64) { sched_yield(); }
void mutex_wake(const u64*) {}
u64 self_token() { static thread_local u64 tag; return reinterpret_cast<u64>(&tag); }
bool WaitQueue::wait_until_for(bool (*)(void*), void*, u64, const void*) { return false; }
u32 WaitQueue::wake_all() { return 0; }
}

namespace universe {
u64 alloc(int order) { return reinterpret_cast<u64>(aligned_alloc(4096, PAGE_SIZE << order)); }
void free(u64 at, int) { ::free(reinterpret_cast<void*>(at)); }
u64 total_bytes() { return 64ull << 20; }
}

namespace kheap {
void* alloc(usize n) { return malloc(n ? n : 1); }
void* alloc_zeroed(usize n) { return calloc(n ? n : 1, 1); }
void free(void* p) { ::free(p); }
}

static u64 g_clock = 1800000000000ull;
namespace clock { u64 now_ms() { return g_clock; } u64 uptime_ms() { return 0; } }

namespace serial {
void printf(const char*, ...) {}
void writeln(const char*) {}
}

static int g_fail = 0;
static int g_checks = 0;
#define CHECK(c, msg) do { ++g_checks; if (!(c)) { ++g_fail; printf("FAIL: %s  (line %d)\n", msg, __LINE__); } } while (0)


constexpr u32 COLS = 110, ROWS = 32;

struct Glass {
    u32 cp[desk::MAX_ROWS][desk::MAX_COLS];
    u32 look[desk::MAX_ROWS][desk::MAX_COLS];
    u32 row, col, pen;
    bool shown;
    u32 state, args[16], arg_count;
    bool priv;
    utf8::Decoder dec;
    u64 bytes, bad;
};
static Glass g_glass;

static void glass_put(u32 cp) {
    Glass& g = g_glass;
    if (cp == '\n') { ++g.row; g.col = 0; return; }
    const u32 w = utf8::width(cp);
    if (g.row >= desk::MAX_ROWS || g.col + w > desk::MAX_COLS || !w) { ++g.bad; return; }
    g.cp[g.row][g.col] = cp;
    g.look[g.row][g.col] = g.pen;
    if (w == 2) { g.cp[g.row][g.col + 1] = 0; g.look[g.row][g.col + 1] = g.pen; }
    g.col += w;
}

static void glass_write(void*, const char* s, u32 n) {
    Glass& g = g_glass;
    g.bytes += n;
    for (u32 i = 0; i < n; ++i) {
        const char c = s[i];
        if (g.state == 0) {
            if (c == 0x1B) { g.state = 1; continue; }
            u32 out[2];
            const u32 k = g.dec.feed(static_cast<u8>(c), out);
            for (u32 j = 0; j < k; ++j) glass_put(out[j]);
            continue;
        }
        if (g.state == 1) {
            if (c != '[') { ++g.bad; g.state = 0; continue; }
            g.state = 2;
            g.arg_count = 1;
            g.args[0] = 0;
            g.priv = false;
            continue;
        }
        if (c == '?') { g.priv = true; continue; }
        if (c >= '0' && c <= '9') { g.args[g.arg_count - 1] = g.args[g.arg_count - 1] * 10 + static_cast<u32>(c - '0'); continue; }
        if (c == ';') { if (g.arg_count < 16) g.args[g.arg_count++] = 0; continue; }
        g.state = 0;
        if (c == 'H') { g.row = g.args[0] ? g.args[0] - 1 : 0; g.col = g.arg_count > 1 && g.args[1] ? g.args[1] - 1 : 0; }
        else if (c == 'J') { for (auto& r : g.cp) for (u32& x : r) x = ' '; for (auto& r : g.look) for (u32& x : r) x = 0; }
        else if (c == 'h' && g.priv) g.shown = true;
        else if (c == 'l' && g.priv) g.shown = false;
        else if (c == 'm') {
            for (u32 a = 0; a < g.arg_count; ++a) {
                if (g.args[a] == 0) g.pen = 0;
                else if (g.args[a] == 1) g.pen |= desk::BOLD;
                else if (g.args[a] == 7) g.pen |= desk::TURNED;
                else if (g.args[a] == 38 && a + 4 < g.arg_count) { g.pen = (g.pen & 0xFF000000) | g.args[a + 2] << 16 | g.args[a + 3] << 8 | g.args[a + 4]; a += 4; }
                else ++g.bad;
            }
        } else ++g.bad;
    }
}

struct Ran {
    u32 count;
    char folder[256];
    char program[256];
    char args[1024];
    bool replaces;
    bool alone;
    int status;
    bool going;
};
static Ran g_ran;
static u32 g_helm, g_power, g_reports;
static desk::Desk* g_desk;
static nebula::Session g_side;

static desk::Finish run_hook(void*, const char* folder, const char* program, u32 argc, char** argv, bool alone) {
    ++g_ran.count;
    g_ran.alone = alone;
    desk::copy_text(g_ran.folder, sizeof(g_ran.folder), folder);
    desk::copy_text(g_ran.program, sizeof(g_ran.program), program);
    desk::Out o(g_ran.args, sizeof(g_ran.args));
    for (u32 i = 0; i < argc; ++i) o.put('<').add(argv[i]).put('>');
    if (g_ran.replaces) {
        desk::Text<256> path, fresh;
        path.add(folder).put('/').add(argv[0]);
        fresh.add(folder).add("/fresh.tmp");
        CHECK(nebula::write_file(g_side, fresh.s, "rewritten", 9) == nebula::Status::Ok, "the program writes a new file");
        CHECK(nebula::rename(g_side, fresh.s, path.s, nebula::RENAME_REPLACE) == nebula::Status::Ok, "the program replaces the old one");
    }
    desk::Finish f{};
    f.status = g_ran.status;
    f.going = g_ran.going;
    return f;
}

static bool report_hook(void*, const char* line, helm::Sink to) {
    ++g_reports;
    if (!to.fn) return true;
    desk::Text<64> t;
    t.add("report on ").add(line).add("\nsecond line\n");
    to.fn(to.ctx, t.s, t.n);
    return true;
}

static moons::Table g_moons;
static char g_told[512];
static bool g_keeper = true;
static bool hear(const char* s) { return g_moons.hear(s, static_cast<u32>(cstr::length(s))); }

static songs::Sound g_sound;
static char g_played[512];
static bool g_player = true;

static desk::Sent g_sent;
static char g_errand[4096];
static bool g_errands = true;

static bool g_leaves = false, g_pictures = false;
static char g_pictured[256];

static desk::Hooks hooks() {
    desk::Hooks h{};
    h.comet = [](void*, desk::Sent* out) { *out = g_sent; };
    h.recall = [](void*) { return g_sent.there; };
    h.errand = [](void*, errands::Kind kind, const char* folder, u32 count, const char* const* words) {
        desk::Out o(g_errand, sizeof(g_errand));
        o.num(static_cast<u64>(kind)).put(' ').add(folder);
        for (u32 i = 0; i < count; ++i) o.put('|').add(words[i]);
        return g_errands;
    };
    h.sound = [](void*, songs::Sound* out) { *out = g_sound; };
    h.hush = [](void*) {
        snprintf(g_told + strlen(g_told), sizeof(g_told) - strlen(g_told), "hush;");
        return g_keeper;
    };
    h.turn = [](void*, bool up, u8* loudness) {
        *loudness = static_cast<u8>(g_sound.now.loudness + (up ? 1 : -1));
        snprintf(g_told + strlen(g_told), sizeof(g_told) - strlen(g_told), up ? "louder;" : "softer;");
        return g_keeper;
    };
    h.play = [](void*, const char* folder, const char* name, bool record) {
        snprintf(g_played, sizeof(g_played), "%s %s%s", record ? "record" : "play", folder, name);
        return g_player;
    };
    h.moon = [](void*, const char* name, moons::Row* out) {
        const moons::Row* r = g_moons.find(name);
        if (r) *out = *r;
        return r != nullptr;
    };
    h.tell_moon = [](void*, const char* word, const char* name) {
        snprintf(g_told + strlen(g_told), sizeof(g_told) - strlen(g_told), "%s %s;", word, name);
        return g_keeper;
    };
    h.write = &glass_write;
    h.run = &run_hook;
    h.report = &report_hook;
    h.helm = [](void*) { ++g_helm; };
    h.power = [](void*, bool) { ++g_power; return g_leaves; };
    h.picture = [](void*, const char* path, const char*) { desk::copy_text(g_pictured, sizeof(g_pictured), path); return g_pictures; };
    h.now = [](void*) { return g_clock; };
#ifdef FAR_HOST
    h.moment = [](void*, u64* id) { return far::status_of(sys::moment(g_far_disk, fileabi::MOMENT_KEEP, 0, id)); };
    h.forget_moment = [](void*, u64 id) { return far::status_of(sys::moment(g_far_disk, fileabi::MOMENT_FORGET, id, nullptr)); };
#else
    h.moment = [](void*, u64* id) { return nebula::disk_snapshot(id); };
    h.forget_moment = [](void*, u64 id) { return nebula::disk_snapshot_delete(id); };
#endif
    return h;
}

static bool glass_true() {
    desk::Desk& d = *g_desk;
    for (u32 r = 0; r < d.rows; ++r)
        for (u32 c = 0; c < d.cols; ++c) {
            const desk::Cell& x = d.now_cell[r * d.cols + c];
            const bool blank = x.cp == ' ' && g_glass.cp[r][c] == ' ';
            if (g_glass.cp[r][c] != x.cp || (!blank && g_glass.look[r][c] != x.look)) {
                printf("   row %u col %u: drawn %x/%x, meant %x/%x\n", r, c, g_glass.cp[r][c], g_glass.look[r][c], x.cp, x.look);
                return false;
            }
        }
    return g_glass.row == d.cursor_row && g_glass.col == d.cursor_col && !g_glass.bad;
}

static const cornea::font::Face* g_font;
static bool all_drawable() {
    if (!g_font) return true;
    for (u32 i = 0; i < g_desk->cols * g_desk->rows; ++i) {
        const u32 cp = g_desk->now_cell[i].cp;
        if (cp && !cornea::font::has(*g_font, cp)) { printf("   the font has no U+%04X\n", cp); return false; }
    }
    return true;
}

static u32 g_keys;
static void key(input::Key k) {
    ++g_keys;
    desk::press(*g_desk, k);
    if (g_desk->waiting) return;
    desk::paint(*g_desk);
    CHECK(all_drawable(), "every sign on the screen is in the font");
    if (!glass_true()) { CHECK(false, "the screen shows what the desk meant"); g_desk->painted = false; g_glass.bad = 0; desk::paint(*g_desk); }
}
static void sym(input::Sym s, u8 mods = 0) { key(input::sym_key(s, mods)); }
static void type(const char* s) {
    utf8::Decoder dec;
    u32 out[2];
    for (; *s; ++s) {
        const u32 n = dec.feed(static_cast<u8>(*s), out);
        for (u32 i = 0; i < n; ++i) key(input::text_key(out[i]));
    }
}
static void line(const char* s) { type(s); sym(input::Sym::Enter); }
static void esc() { sym(input::Sym::Escape); }
static void home() { for (u32 i = 0; i < 4; ++i) esc(); line("home"); }

static char g_row[1024];
static const char* row_text(u32 r) {
    desk::Out o(g_row, sizeof(g_row));
    for (u32 c = 0; c < g_desk->cols; ++c) {
        const u32 cp = g_desk->now_cell[r * g_desk->cols + c].cp;
        if (!cp) continue;
        char e[4];
        o.add(e, utf8::encode(cp, e));
    }
    while (o.n && o.s[o.n - 1] == ' ') o.s[--o.n] = 0;
    return g_row;
}

static bool on_screen(const char* want) {
    for (u32 r = 0; r < g_desk->rows; ++r) if (cstr::find(row_text(r), want)) return true;
    return false;
}

static void dump() { for (u32 r = 0; r < g_desk->rows; ++r) printf("   |%s\n", row_text(r)); }

#define SEES(want) do { ++g_checks; if (!on_screen(want)) { ++g_fail; printf("FAIL: line %d: the screen does not show \"%s\"\n", __LINE__, want); dump(); } } while (0)
#define HIDES(want) do { ++g_checks; if (on_screen(want)) { ++g_fail; printf("FAIL: line %d: the screen still shows \"%s\"\n", __LINE__, want); dump(); } } while (0)
#define SAID(want) do { ++g_checks; if (!cstr::find(g_desk->message, want)) { ++g_fail; printf("FAIL: line %d: said \"%s\", wanted \"%s\"\n", __LINE__, g_desk->message, want); } } while (0)
#define MEANS(text, want) do { ++g_checks; type(text); if (!cstr::find(g_desk->intent.says, want)) { ++g_fail; printf("FAIL: line %d: \"%s\" means \"%s\", wanted \"%s\"\n", __LINE__, text, g_desk->intent.says, want); } while (g_desk->line_len) esc(); } while (0)

static bool there(const char* path) {
    nebula::Info i{};
    return nebula::stat(g_side, path, &i) == nebula::Status::Ok;
}
static u64 star(const char* path) {
    nebula::Resolved r;
    return nebula::resolve(g_side, path, &r) == nebula::Status::Ok && r.exists ? r.node.id : 0;
}
static bool holds(const char* path, const char* want) {
    nebula::Blob b{};
    if (nebula::read_file(g_side, path, &b) != nebula::Status::Ok) return false;
    const bool ok = b.size == cstr::length(want) && mem::equal(b.data, want, b.size);
    if (!ok) printf("   %s holds \"%.*s\"\n", path, static_cast<int>(b.size), reinterpret_cast<const char*>(b.data));
    nebula::release(b);
    return ok;
}
static void put(const char* path, const char* text) {
    g_clock += 60000;
    CHECK(nebula::write_file(g_side, path, text, cstr::length(text)) == nebula::Status::Ok, path);
}
static u32 number_of(const char* name) {
    for (u32 i = 0; i < g_desk->items; ++i) if (desk::same(g_desk->sky.name(g_desk->item[i]), name)) return i + 1;
    CHECK(false, name);
    return 0;
}
static void point(const char* name, const char* rest) {
    desk::Text<256> t;
    t.num(number_of(name));
    if (rest[0]) t.put(' ').add(rest);
    line(t.s);
}

static void fill() {
    CHECK(nebula::make_dir(g_side, "disk:/trip") == nebula::Status::Ok, "trip");
    CHECK(nebula::make_dir(g_side, "disk:/work") == nebula::Status::Ok, "work");
    put("disk:/lisbon plan.txt", "day one\nday two\n");
    put("disk:/trip/hotel.txt", "the hotel\n");
    put("disk:/trip/sea.png", "\x89PNG\r\n\x1a\n....");
    put("disk:/budget.csv", "a,b\n1,2\n");
    put("disk:/song.mp3", "ID3........");
    u8 elf[64] = {0x7F, 'E', 'L', 'F', 2, 1, 1};
    elf[16] = 3;
    CHECK(nebula::write_file(g_side, "disk:/work/tally", elf, sizeof(elf)) == nebula::Status::Ok, "tally");
    CHECK(nebula::write_file(g_side, "disk:/work/helper.so", elf, sizeof(elf)) == nebula::Status::Ok, "helper");
#ifndef FAR_HOST
    CHECK(nebula::make_path(g_side, "ram:/apps") == nebula::Status::Ok, "apps");
    CHECK(nebula::write_file(g_side, "ram:/apps/snake.exe", "MZ......", 8) == nebula::Status::Ok, "snake");
#endif
    CHECK(nebula::make_path(g_side, "disk:/work/atlas/maps") == nebula::Status::Ok, "a bundle");
    put("disk:/work/atlas/index.txt", "maps\n");
}

static void test_words() {
    SEES("Aphelion");
    SEES("trip");
    SEES("lisbon plan.txt");
    HIDES("helper.so");
    HIDES("snake.exe");
    MEANS("pages", "show pages (3)");
    MEANS("pictures", "show pictures (1)");
    MEANS("trip", "show things in trip (2)");
    MEANS("trip pages", "show pages in trip (1)");
    MEANS("my trip pages", "show pages in trip (1)");
    MEANS("pages in trip", "show pages in trip (1)");
    MEANS("programs", "show programs (2)");
    MEANS("parts", "show parts (1)");
    MEANS("biggest", "biggest first");
    MEANS("lisb", "named \xE2\x80\x9Clisb\xE2\x80\x9D (1)");
    MEANS("loose pages", "show loose pages (2)");
    MEANS("play lisb", "open lisb");
    MEANS("watch the lisb", "open lisb");
    MEANS("read pages", "one at a time");
    MEANS("play zzz", "nothing is called");
    MEANS("12*30 + 4", "= 364");
    MEANS("= 7 - 2", "= 5");
    MEANS("undo", "take back the last change");
    MEANS("snake", "start snake.exe");
    MEANS("snake fast 3", "start snake.exe with fast 3");
    MEANS("away", "which ones?");
    MEANS("99", "go from 1 to");
    MEANS("1-", "nothing is called");
    MEANS("zzz into trip", "nothing here is called");
    MEANS("ls", "there is no list command");
    MEANS("cd trip", "there are no folders");
    MEANS("mkdir x", "constellations appear");
    MEANS("tirp", "did you mean trip?");
    MEANS("pagse", "did you mean pages?");
    MEANS("new", "new what?");
    MEANS("new list", "start a new page called list");
    MEANS("fold trip", "fold trip up");
    MEANS("trip as holiday", "call the constellation trip holiday from now on");
    MEANS("all into box", "a new constellation");
    MEANS("1 into trip", "into trip");
    MEANS("into trip", "which ones?");
    MEANS("pages into trip", "put ");
    MEANS("put 1 into trip", "into trip");
    MEANS("empty gone", "cannot be undone");
    MEANS("yesterday", "look back at everything as it was");
    MEANS("pages 3 days ago", "look back at pages as it was");
    MEANS("hotel.txt with snake", "open hotel.txt with snake.exe");
    MEANS("hotel.txt with nothing", "no program here is called");
    MEANS("\xC3\xA9t\xC3\xA9", "nothing is called \xE2\x80\x9C\xC3\xA9t\xC3\xA9\xE2\x80\x9D");
}

static void test_live() {
    type("pag");
    HIDES("sea.png");
    CHECK(desk::same(g_desk->ghost, "es"), "the ending is offered");
    sym(input::Sym::Tab);
    SEES("hotel.txt");
    SEES("lisbon plan.txt");
    HIDES("song.mp3");
    CHECK(g_desk->view.look == desk::Look::Home, "nothing has changed before Enter");
    esc();
    SEES("song.mp3");
    line("pages");
    line("trip");
    SEES("hotel.txt");
    line("home");
    line("pages");
    line("lisb");
    SEES("lisbon plan.txt");
    HIDES("budget.csv");
    esc();
    SEES("budget.csv");
    HIDES("song.mp3");
    line("newest");
    CHECK(number_of("budget.csv") == 1, "newest first");
    line("oldest");
    CHECK(number_of("lisbon plan.txt") == 1, "oldest first");
    line("a-z");
    CHECK(number_of("budget.csv") == 1 && number_of("hotel.txt") == 2, "by name");
    home();
    line("work");
    line("programs");
    SEES("programs in work");
    line("trip");
    SEES("things in trip");
    line("pages");
    SEES("pages in trip");
    line("pages");
    HIDES("pages in trip");
    SEES("budget.csv");
    line("pictures");
    line("everything");
    SEES("song.mp3");
    home();
    line("sky");
    SEES("trip  2");
    line("trip");
    SEES("hotel.txt");
    HIDES("song.mp3");
    home();
}

static void test_deeds() {
    line("everything");
    point("lisbon plan.txt", "into trip and summer");
    SAID("put lisbon plan.txt into trip and summer");
    CHECK(there("disk:/trip/lisbon plan.txt") && there("disk:/summer/lisbon plan.txt") && !there("disk:/lisbon plan.txt"), "one thing in two constellations");
    CHECK(star("disk:/trip/lisbon plan.txt") == star("disk:/summer/lisbon plan.txt"), "and it is one thing");
    u32 seen = 0;
    for (u32 i = 0; i < g_desk->items; ++i) seen += desk::same(g_desk->sky.name(g_desk->item[i]), "lisbon plan.txt");
    CHECK(seen == 1, "it is listed once");
    line("undo");
    SAID("undone: put lisbon plan.txt");
    CHECK(there("disk:/lisbon plan.txt") && !there("disk:/trip/lisbon plan.txt") && !there("disk:/summer"), "undo puts it back and removes the new constellation");
    line("redo");
    CHECK(there("disk:/summer/lisbon plan.txt") && there("disk:/trip/lisbon plan.txt"), "redo does it again");
    line("summer");
    line("1 out");
    CHECK(!there("disk:/summer/lisbon plan.txt") && there("disk:/trip/lisbon plan.txt"), "out removes one place only");
    line("undo");
    CHECK(star("disk:/trip/lisbon plan.txt") == star("disk:/summer/lisbon plan.txt"), "undo makes it the same thing again");
    home();
    line("lisbon plan.txt as lisbon");
    CHECK(there("disk:/trip/lisbon.txt") && there("disk:/summer/lisbon.txt"), "a new name holds everywhere, and the ending stays");
    line("undo");
    line("trip");
    line("all away");
    SAID("threw away");
    CHECK(!there("disk:/trip/hotel.txt") && there("disk:/.gone/trip/hotel.txt"), "away moves to gone");
    CHECK(!there("disk:/summer/lisbon plan.txt") && there("disk:/.gone/summer/lisbon plan.txt"), "from all its places");
    line("gone");
    SEES("thrown away");
    SEES("hotel.txt");
    line("1 away");
    SAID("things you threw away");
    line("hotel.txt restore");
    CHECK(there("disk:/trip/hotel.txt"), "restore brings it back where it was");
    line("undo");
    CHECK(!there("disk:/trip/hotel.txt"), "restore can be undone");
    line("redo");
    line("all restore");
    CHECK(there("disk:/trip/sea.png") && star("disk:/trip/lisbon plan.txt") == star("disk:/summer/lisbon plan.txt") && star("disk:/trip/lisbon plan.txt"), "all of it");
    home();
    line("fold summer");
    CHECK(!there("disk:/summer") && there("disk:/trip/lisbon plan.txt"), "folding keeps the things");
    line("fold trip");
    CHECK(!there("disk:/trip") && there("disk:/hotel.txt") && there("disk:/lisbon plan.txt"), "things left without a constellation are loose");
    line("undo");
    line("undo");
    CHECK(there("disk:/trip/hotel.txt") && star("disk:/summer/lisbon plan.txt") == star("disk:/trip/lisbon plan.txt"), "both folds undone");
    line("trip");
    line("trip as holiday");
    CHECK(there("disk:/holiday/hotel.txt") && !there("disk:/trip"), "a constellation renamed");
    SEES("things in holiday");
    line("undo");
    CHECK(there("disk:/trip/hotel.txt"), "and back");
    home();
    line("budget.csv twice");
    CHECK(holds("disk:/budget 2.csv", "a,b\n1,2\n") && star("disk:/budget 2.csv") != star("disk:/budget.csv"), "a real second copy");
    line("undo");
    CHECK(!there("disk:/budget 2.csv"), "gone again");
    line("atlas into trip");
    CHECK(there("disk:/trip/atlas/index.txt") && !there("disk:/work/atlas"), "a bundle moves");
    line("undo");
    line("atlas");
    SEES("inside the bundle atlas");
    SEES("index.txt");
    line("1 away");
    SAID("stay together");
    esc();
    HIDES("inside the bundle");
    home();
    SEES("song.mp3");
    line("snake away");
    line("programs");
    line("snake.exe away");
    SAID("part of the system");
    home();
    line("budget.csv into pages");
    SAID("already means");
    line("budget.csv into 12");
    SAID("mistaken for a thing");
    line("budget.csv into .x");
    SAID("dot");
    line("budget.csv into a/b");
    SAID("without /");
    CHECK(there("disk:/budget.csv") && !there("disk:/a"), "a refused name changes nothing");
    put("disk:/work/budget.csv", "other");
    esc();
    line("home");
    line("loose budget");
    line("1 into work");
    CHECK(holds("disk:/work/budget.csv", "other") && holds("disk:/work/budget 2.csv", "a,b\n1,2\n"), "an equal name is not overwritten");
    line("undo");
    CHECK(holds("disk:/budget.csv", "a,b\n1,2\n") && nebula::remove(g_side, "disk:/work/budget.csv") == nebula::Status::Ok, "undone");
    home();
    line("budget.csv away");
    put("disk:/budget.csv", "newer");
    line("undo");
    SAID("cannot undo");
    CHECK(holds("disk:/budget.csv", "newer") && there("disk:/.gone/budget.csv"), "undo never overwrites");
    CHECK(nebula::remove(g_side, "disk:/budget.csv") == nebula::Status::Ok, "clear the way");
    line("undo");
    CHECK(holds("disk:/budget.csv", "a,b\n1,2\n"), "then it works");
    put("disk:/spare", "spare");
    home();
    line("loose pages");
    line("all into heap");
    CHECK(there("disk:/heap/budget.csv") && !there("disk:/budget.csv"), "two things in one deed");
    const desk::Deed& deed = g_desk->journal.deed[(g_desk->journal.first + g_desk->journal.done - 1) % desk::DEEDS];
    CHECK(deed.count >= 3, "it has several steps");
    desk::Text<200> blocked;
    blocked.add(deed.step[1].a);
    put(blocked.s, "in the way");
    line("undo");
    SAID("cannot undo");
    bool still = true;
    for (u32 i = 1; i < deed.count; ++i) still = still && there(deed.step[i].b);
    CHECK(still, "an undo that cannot finish leaves the deed whole");
    CHECK(nebula::remove(g_side, blocked.s) == nebula::Status::Ok, "clear the way again");
    line("undo");
    CHECK(there("disk:/budget.csv") && !there("disk:/heap"), "and then the whole deed is undone");
    CHECK(nebula::remove(g_side, "disk:/spare") == nebula::Status::Ok, "the spare page goes");
    home();
}

static void test_marks() {
    home();
    line("pages");
    line("1 2");
    line("into notes box");
    SAID("into notes box");
    u32 n = g_desk->sky.group[g_desk->sky.find_group("notes box")].things;
    CHECK(n == 2, "two chosen things filed");
    line("undo");
    type(" ");
    type(" ");
    line("away");
    CHECK(g_desk->items == 1, "marks set with the space bar");
    line("undo");
    line("1");
    CHECK(g_desk->page.open, "Enter on one number opens");
    esc();
    home();
}

static void test_pages() {
    line("new shopping list");
    CHECK(g_desk->page.editing, "a new page is ready to be written");
    type("milk");
    sym(input::Sym::Enter);
    type("br\xC3\xA9" "ad");
    sym(input::Sym::Left);
    sym(input::Sym::Left);
    sym(input::Sym::Backspace);
    type("e");
    sym(input::Sym::Up);
    sym(input::Sym::Home);
    type("2 ");
    SEES("2 milk");
    esc();
    CHECK(holds("disk:/shopping list", "2 milk\nbread"), "what was typed is on the disk");
    line("shopping list");
    SEES("bread");
    sym(input::Sym::Enter);
    sym(input::Sym::End, input::MOD_CTRL);
    type("!");
    esc();
    CHECK(holds("disk:/shopping list", "2 milk\nbread!"), "changed");
    line("undo");
    CHECK(holds("disk:/shopping list", "2 milk\nbread"), "the old words are back");
    line("redo");
    CHECK(holds("disk:/shopping list", "2 milk\nbread!"), "and forward");
    line("jot call the bank");
    line("jot buy a map");
    CHECK(there("disk:/jots"), "jots exists");
    line("jots");
    SEES("call the bank");
    SEES("buy a map");
    esc();
    line("undo");
    line("jots");
    HIDES("buy a map");
    esc();
    char* big = static_cast<char*>(malloc(300000));
    for (u32 i = 0; i < 300000; ++i) big[i] = i % 997 == 996 ? '\n' : i % 7 == 6 ? ' ' : static_cast<char>('a' + i % 26);
    CHECK(nebula::write_file(g_side, "disk:/long", big, 300000) == nebula::Status::Ok, "a long page");
    line("home");
    line("long");
    for (u32 i = 0; i < 5; ++i) sym(input::Sym::PageDown);
    const u64 at = g_desk->page.top;
    for (u32 i = 0; i < 5; ++i) sym(input::Sym::PageUp);
    CHECK(at && g_desk->page.top == 0, "scrolling down and up ends where it began");
    sym(input::Sym::End);
    CHECK(g_desk->page.top > 290000, "the end");
    sym(input::Sym::Home);
    sym(input::Sym::Enter);
    for (u32 i = 0; i < 40; ++i) sym(input::Sym::Down);
    for (u32 i = 0; i < 40; ++i) sym(input::Sym::Up);
    CHECK(g_desk->page.at == 0 && !g_desk->page.changed, "the cursor walks wrapped rows both ways");
    esc();
    free(big);
    line("long away");
    line("song.mp3");
    SEES("Nothing on this desk can show songs yet");
    SEES("49 44 33");
    esc();
    line("song.mp3 about");
    SEES("no constellation");
    esc();
    line("help");
    SEES("Everything you have is a thing");
    sym(input::Sym::Enter);
    SAID("only be read");
    esc();
    line("memory");
    SEES("report on memory");
    esc();
    home();
}

static void test_programs() {
    line("snake \"two words\" x");
    CHECK(g_ran.count == 1 && desk::same(g_ran.program, "snake.exe") && desk::same(g_ran.args, "<two words><x>"), "a program and its words");
    CHECK(desk::same(g_ran.folder, "disk:"), "it works on the whole desk");
    CHECK(!g_ran.alone, "it may talk to other computers");
    esc();
    MEANS("alone", "start which program without a way to other computers?");
    MEANS("alone nosuch", "no program here is called nosuch");
    MEANS("alone snake", "start snake.exe with no way to other computers");
    line("alone snake \"two words\" x");
    CHECK(g_ran.count == 2 && g_ran.alone && desk::same(g_ran.program, "snake.exe") && desk::same(g_ran.args, "<two words><x>"), "a program that is alone");
    --g_ran.count;
    CHECK(g_desk->waiting, "its output stays until a key");
    type("x");
    CHECK(!g_desk->line_len, "that key is not typed into the line");
    line("trip");
    line("tally #1");
    type(" ");
    CHECK(g_ran.count == 2 && desk::same(g_ran.program, "disk:/work/tally") && desk::same(g_ran.folder, "disk:/trip") && cstr::find(g_ran.args, "."), "a program from the disk, in this constellation, with thing 1");
    home();
    line("lisbon plan.txt into trip and summer");
    g_ran.replaces = true;
    line("lisbon plan.txt with snake");
    type(" ");
    g_ran.replaces = false;
    CHECK(g_ran.count == 3 && desk::same(g_ran.args, "<lisbon plan.txt>"), "opened with");
    CHECK(holds("disk:/trip/lisbon plan.txt", "rewritten") && holds("disk:/summer/lisbon plan.txt", "rewritten"), "a program that replaces a shared thing changes it everywhere");
    CHECK(star("disk:/trip/lisbon plan.txt") == star("disk:/summer/lisbon plan.txt"), "and it is still one thing");
    const Ran before = g_ran;
    CHECK(nebula::make_path(g_side, "disk:/cave") == nebula::Status::Ok && nebula::write_file(g_side, "disk:/cave/delve.exe", "MZ......", 8) == nebula::Status::Ok &&
              nebula::write_file(g_side, "disk:/cave/map.txt", "x", 1) == nebula::Status::Ok && nebula::write_file(g_side, "disk:/rope.txt", "x", 1) == nebula::Status::Ok,
          "a Windows program in a constellation of its own");
    home();
    auto starts_in = [](const char* typed, const char* folder) {
        line(typed);
        type(" ");
        CHECK(desk::same(g_ran.program, "disk:/cave/delve.exe") && desk::same(g_ran.folder, folder), "where a Windows program starts");
    };
    starts_in("delve", "disk:/cave");
    starts_in("delve.exe -uVega map.txt", "disk:/cave");
    starts_in("delve rope.txt", "disk:");
    line("rope.txt with delve");
    type(" ");
    CHECK(desk::same(g_ran.folder, "disk:") && desk::same(g_ran.args, "<rope.txt>"), "a page is opened where it lies");
    line("trip");
    starts_in("delve", "disk:/trip");
    line("cave");
    starts_in("delve", "disk:/cave");
    home();
    line("tally");
    type(" ");
    CHECK(desk::same(g_ran.program, "disk:/work/tally") && desk::same(g_ran.folder, "disk:"), "other programs work where you are");
    g_ran = before;
    CHECK(nebula::remove(g_side, "disk:/cave/delve.exe") == nebula::Status::Ok && nebula::remove(g_side, "disk:/cave/map.txt") == nebula::Status::Ok && nebula::remove(g_side, "disk:/rope.txt") == nebula::Status::Ok, "gone again");
    home();
    g_ran.status = 3;
    line("snake");
    SAID("with status 3");
    type(" ");
    g_ran.status = 0;
    line("helm");
    line("stars");
    line("goodnight");
    CHECK(g_helm == 1 && g_reports == 2 && g_power == 1, "the hooks");
    line("7 * 6");
    SAID("= 42");
    home();
}

static void test_past() {
    line("moments");
    const u32 before = g_desk->moments;
    CHECK(before >= 1, "a moment was kept before the first change");
    home();
    line("keep moment");
    SAID("kept");
    CHECK(g_desk->moments == before + 1, "one more");
    CHECK(!there("disk:/.desk/moment"), "the date stays in the snapshot only");
    u64 by_hand = 0;
    CHECK(nebula::disk_snapshot(&by_hand) == nebula::Status::Ok, "a snapshot taken outside the desk");
    g_clock += 1000;
    line("keep moment");
    g_clock += 1000;
    line("keep moment");
    g_clock += 26 * desk::HOUR_MS;
    line("hotel.txt edit");
    type("NEW ");
    esc();
    CHECK(holds("disk:/trip/hotel.txt", "NEW the hotel\n"), "changed today");
    line("lisbon plan.txt away");
    line("yesterday");
    SEES("the past, as it was yesterday");
    SEES("lisbon plan.txt");
    line("hotel.txt");
    HIDES("NEW the hotel");
    SEES("the hotel");
    sym(input::Sym::Enter);
    SAID("this is the past");
    esc();
    line("hotel.txt away");
    SAID("this is the past");
    line("snake");
    CHECK(!g_desk->waiting && !cstr::find(g_desk->message, "finished"), "no program runs in the past");
    line("hotel.txt restore");
    CHECK(holds("disk:/trip/hotel.txt", "the hotel\n"), "the old words are back");
    line("hotel.txt restore");
    SAID("has not changed since");
    line("undo");
    CHECK(holds("disk:/trip/hotel.txt", "NEW the hotel\n"), "undo works from the past");
    line("lisbon plan.txt restore");
    CHECK(holds("disk:/trip/lisbon plan.txt", "rewritten") && star("disk:/trip/lisbon plan.txt") == star("disk:/summer/lisbon plan.txt"), "a thing that is gone comes back in all its constellations");
    line("now");
    HIDES("the past");
    SEES("lisbon plan.txt");
    line("400 days ago");
    SAID("nothing was kept that far back");
    home();
    for (u32 i = 0; i < 60; ++i) {
        g_clock += 5 * desk::HOUR_MS;
        line("jot x");
    }
    CHECK(g_desk->moments < 24, "old moments are thinned to one a day");
    u32 kept = 0;
    for (u32 i = 0; i < g_desk->moments; ++i) kept += g_desk->moment[i].kept;
    CHECK(kept == 3, "moments kept by hand stay, several in one day too");
    desk::Text<64> hand;
    hand.add("snap:/").num(by_hand).add("/trip");
    CHECK(there(hand.s), "and the desk never removes a snapshot it did not take");
    home();
}

static void test_routine() {
    line("learn tidy");
    line("budget.csv into 12");
    line("budget.csv into money");
    line("done");
    CHECK(holds("disk:/tidy.routine", "budget.csv into money\n"), "a routine is a thing of its own");
    line("undo");
    line("undo");
    CHECK(there("disk:/budget.csv"), "both undone");
    line("redo");
    line("redo");
    line("money");
    line("budget.csv out");
    CHECK(there("disk:/budget.csv"), "out again");
    home();
    line("tidy");
    CHECK(there("disk:/money/budget.csv"), "the routine did it");
    put("disk:/loop.routine", "loop\n");
    put("disk:/bad.routine", "nonsense words\nbudget.csv away\n");
    line("home");
    line("loop");
    SAID("too deep");
    line("bad");
    SAID("stopped at `nonsense words`");
    CHECK(there("disk:/money/budget.csv"), "nothing after the line that failed");
    line("again");
    SAID("stopped at");
}

static void test_here() {
    const u64 clock = g_clock;
    const u64 noon = clock - clock % desk::DAY_MS + 12 * desk::HOUR_MS;
    struct Case { const char* said; i32 zone; bool good; };
    constexpr Case CASES[] = {{"12:00", 0, true}, {"17:30", 330, true}, {"5:30pm", 330, true}, {"17:33", 330, true}, {"7:00", -300, true}, {"7:00am", -300, true}, {"0:00", 720, true}, {"1:45", 825, true}, {"2:00", -600, true}, {"12:30am", 750, true},
                              {"24:00", 0, false}, {"12:60", 0, false}, {"12", 0, false}, {"12:5", 0, false}, {"13:00pm", 0, false}, {"0:10am", 0, false}, {"1:2:3", 0, false}, {":30", 0, false}, {"noon", 0, false}, {"", 0, false}, {"123:00", 0, false}};
    for (const Case& c : CASES) {
        i32 zone = 7777;
        const bool good = desk::zone_of(c.said, noon, &zone);
        CHECK(good == c.good && (!good || zone == c.zone), c.said);
    }
    i32 unset = 0;
    CHECK(!desk::zone_of("12:00", 5000, &unset), "no zone without a clock");
    g_clock = noon + 9 * desk::HOUR_MS;
    home();
    MEANS("it is 2:30", "5 h 30 min ahead of the world clock");
    line("it is 2:30");
    SAID("every clock");
    CHECK(g_desk->zone == 330 && holds("disk:/.desk/zone", "+330"), "the zone is kept");
    SEES("02:30");
    desk::Text<64> t;
    desk::time_text(*g_desk, t, g_clock - 3 * desk::HOUR_MS);
    CHECK(desk::same(t.s, "yesterday 23:30"), "the day changes at midnight here");
    desk::close(*g_desk);
    CHECK(desk::open(*g_desk, hooks(), COLS, ROWS) && g_desk->zone == 330, "and it is known after a restart");
    desk::paint(*g_desk);
    line("it is 19:00");
    CHECK(g_desk->zone == -120 && holds("disk:/.desk/zone", "-120"), "west of the world clock");
    line("it is 21:00");
    CHECK(g_desk->zone == 0, "back");
    constexpr const char* BAD[] = {"99999", "x", "", "-", "+100000000000", "-800"};
    for (const char* bad : BAD) {
        put("disk:/.desk/zone", bad);
        desk::load_zone(*g_desk);
        CHECK(g_desk->zone == 0, "a damaged zone is none");
    }
    CHECK(nebula::remove(g_side, "disk:/.desk/zone") == nebula::Status::Ok, "and away with it");
    g_clock = clock;

    desk::Desk& second = *new desk::Desk();
    desk::Hooks h = hooks();
    h.den = "/.desk/window";
    h.write = [](void*, const char*, u32) {};
    put("disk:/two desks.txt", "one\n");
    home();
    line("two desks.txt edit");
    type("A");
    esc();
    CHECK(desk::open(second, h, 90, 30), "a second desk at the same time");
    desk::submit(second, "two desks.txt twice");
    desk::submit(second, "two desks.txt edit");
    desk::press(second, input::text_key('B'));
    desk::press(second, input::sym_key(input::Sym::Escape));
    CHECK(there("disk:/.desk/old") && there("disk:/.desk/window"), "each keeps its own undo");
    desk::submit(second, "undo");
    CHECK(holds("disk:/two desks.txt", "Aone\n"), "the second takes back its own change");
    desk::close(second);
    delete &second;
    CHECK(there("disk:/.desk/old") && !there("disk:/.desk/window"), "and only its own goes when it closes");
    line("undo");
    CHECK(holds("disk:/two desks.txt", "one\n"), "the first can still undo");
    home();
    line("everything");

    constexpr const char* TAKEN[] = {"call that new pages", "call that undo", "call that pages", "call that 3", "call that everything", "call that call that x"};
    MEANS("call that spree", "does what you did last: everything");
    line("pages newest");
    line("call that latest words");
    SAID("say `latest words` to do that again");
    CHECK(holds("disk:/latest words.routine", "pages newest\n"), "the last line has a name");
    home();
    line("latest words");
    CHECK(g_desk->view.query.sorts == 1u << static_cast<u32>(desk::Sort::Page) && g_desk->view.query.order == desk::Order::Newest, "and saying the name does it");
    line("call that a/b");
    SAID("1 to 43 letters");
    for (const char* taken : TAKEN) { line(taken); SAID("mean something already"); }
    line("learn pages");
    SAID("mean something already");
    home();
    line("everything");
    g_ran.going = true;
    line("snake");
    CHECK(!g_desk->waiting, "a program with its own window needs no key to come back");
    SAID("is running in its own window");
    g_ran.going = false;
    line("sea.png");
    CHECK(g_desk->page.open && cstr::find(g_pictured, "sea.png"), "a picture nobody shows is shown as bytes");
    esc();
    g_pictures = true;
    line("sea.png");
    CHECK(!g_desk->page.open, "and one that is shown is not");
    g_pictures = false;
    g_leaves = true;
    line("goodnight");
    SAID("good night");
    g_leaves = false;
    home();
}

static bool chorus_says(const char* s) { return g_sound.now.hear(s, static_cast<u32>(cstr::length(s))); }

static void test_sounds() {
    home();
    g_told[0] = 0;
    put("disk:/work/dawn.tune", "bell: c e g\n");
    put("disk:/rain.wav", "RIFF");
    home();
    point("rain.wav", "");
    SAID("this computer has no sound");
    CHECK(!g_played[0], "nothing is played without a speaker");
    g_sound.there = true;
    point("rain.wav", "");
    CHECK(desk::same(g_played, "play disk:/rain.wav"), g_played);
    point("dawn.tune", "");
    CHECK(desk::same(g_played, "play disk:/work/dawn.tune"), g_played);
    g_player = false;
    point("dawn.tune", "");
    SAID("too much is playing already");
    g_player = true;
    CHECK(chorus_says("sound\t7\t0148\t+dawn.tune\t"), "the chorus is heard");
    desk::paint(*g_desk);
    SEES("\xE2\x96\x81\xE2\x96\x84\xE2\x96\x88 dawn.tune");
    HIDES("listening");
    desk::copy_text(g_sound.line, sizeof(g_sound.line), "\xE2\x99\xAA the sun is up");
    CHECK(chorus_says("sound\t7\t8\t+dawn.tune\t=rain.wav\t*idea\t"), "three voices");
    desk::paint(*g_desk);
    SEES("\xE2\x97\x8F listening  \xE2\x96\x88 2 sounds \xC2\xB7 the sun is up");
    MEANS("louder", "turn the sound up");
    line("louder");
    SAID("loudness 8 of 10");
    line("softer");
    SAID("loudness 6 of 10");
    line("hush");
    SAID("hushed");
    CHECK(desk::same(g_told, "louder;softer;hush;"), g_told);
    CHECK(chorus_says("sound\t10\t\t"), "loudest and silent");
    line("louder");
    SAID("does not get louder than this");
    line("hush");
    SAID("quiet already");
    CHECK(chorus_says("sound\t0\t\t"), "not a sound");
    line("softer");
    SAID("silent already");
    CHECK(desk::same(g_told, "louder;softer;hush;"), "nothing was told in vain");
    g_keeper = false;
    line("louder");
    SAID("the chorus does not answer");
    g_keeper = true;
    MEANS("record", "record under which name");
    MEANS("record idea", "listen to the microphone until you say hush, and keep it as idea");
    line("record my idea");
    CHECK(desk::same(g_played, "record disk:/my idea") || desk::same(g_played, "record disk:my idea"), g_played);
    SAID("say `hush` when you are done");
    line("record a/b");
    SAID("a recording needs a name");
    errands::Word w{};
    w.bad = true;
    desk::copy_text(w.text, sizeof(w.text), "dawn.tune: line 1 is wrong");
    desk::sound_word(*g_desk, w);
    SAID("line 1 is wrong");
    CHECK(g_desk->message_bad, "trouble is told as trouble");
    home();
    HIDES("my idea.wav");
    put("disk:/my idea.wav", "RIFF");
    w = errands::Word{};
    w.made = true;
    desk::copy_text(w.text, sizeof(w.text), "my idea.wav is on the desk, 0:03");
    desk::sound_word(*g_desk, w);
    SAID("is on the desk");
    desk::paint(*g_desk);
    SEES("my idea.wav");
    line("new lullaby.tune");
    SEES("bell: c5 e5 g5 c6");
    esc();
    line("lullaby.tune edit");
    CHECK(g_desk->page.open && g_desk->page.editing, "a tune can be changed");
    esc();
    line("bring example.org/map.png");
    SAID("Comet is resting");
    line("recall");
    SAID("Comet is resting");
    g_sent.there = true;
    MEANS("bring", "bring what? the address of a thing");
    MEANS("bring example.org/map.png", "bring example.org/map.png to the desk");
    MEANS("bring example.org/map.png as", "call it what?");
    MEANS("bring example.org/map.png now", "one address at a time");
    MEANS("bring example.org as my map.html", "bring example.org to the desk and call it my map.html");
    MEANS("http://10.0.2.2:8000", "bring http://10.0.2.2:8000 to the desk");
    MEANS("knock", "knock where?");
    MEANS("knock example.org", "ask whether anybody is there at example.org");
    MEANS("recall", "end every conversation with other computers");
    MEANS("comet", "see which program talks to which computer");
    MEANS("curl", "bring example.org/map.png");
    line("bring example.org/map.png");
    CHECK(desk::same(g_errand, "2 disk:/|example.org/map.png") || desk::same(g_errand, "2 disk:|example.org/map.png"), g_errand);
    SAID("on its way");
    line("http://10.0.2.2:8000/a b as my map.html");
    SAID("one address at a time");
    line("http://10.0.2.2:8000/a as my map.html");
    CHECK(cstr::find(g_errand, "|http://10.0.2.2:8000/a|my map.html"), g_errand);
    line("bring example.org as a/b");
    SAID("a name has 1 to 43 letters");
    line("work");
    line("bring example.org/map.png");
    CHECK(desk::same(g_errand, "2 disk:/work|example.org/map.png"), g_errand);
    line("everything");
    line("knock example.org");
    CHECK(cstr::find(g_errand, "|example.org") && g_errand[0] == '3', g_errand);
    MEANS("rain.wav offer", "let other computers have rain.wav");
    line("rain.wav offer");
    CHECK(desk::same(g_errand, "4 disk:/|rain.wav") || desk::same(g_errand, "4 disk:|rain.wav"), g_errand);
    line("dawn.tune offer");
    CHECK(cstr::find(g_errand, "|work/dawn.tune"), g_errand);
    line("offer rain.wav");
    CHECK(cstr::find(g_errand, "|rain.wav"), g_errand);
    g_errands = false;
    line("offer rain.wav");
    SAID("too much is on its way");
    g_errands = true;
    desk::copy_text(g_sent.bringing, sizeof(g_sent.bringing), "\xE2\x86\x93 map.png: 40% of 19 MiB");
    desk::copy_text(g_sent.offering, sizeof(g_sent.offering), "\xE2\x86\x91 offered at http://10.0.2.15:8000; `recall` ends it");
    line("home");
    desk::paint(*g_desk);
    SEES("40% of 19 MiB");
    g_sent.bringing[0] = 0;
    desk::paint(*g_desk);
    SEES("offered at http://10.0.2.15");
    HIDES("40% of");
    line("recall");
    SAID("every conversation");
    g_sent = desk::Sent{};
    const songs::Sound was = g_sound;
    const char* const broken[] = { "", "sound", "sound\t7", "sound\t7\t0", "sound\t11\t\t", "sound\t\t\t", "sound\tx\t\t", "sound\t7\t9\t", "sounds\t7\t\t", "moon\t7\t\t", "sound\t7\t0123456780123456780123456\t", "sound\t7\t\t?a\t", "sound\t7\t\t+a",
                             "sound\t7\t\t+0123456789012345678901234567890123456789012345678\t" };
    for (const char* bad : broken) CHECK(!chorus_says(bad), bad);
    CHECK(!memcmp(&was, &g_sound, sizeof(was)), "a broken report changes nothing");
    u32 dice = 7;
    for (u32 i = 0; i < 200000; ++i) {
        char s[] = "sound\t7\t0148\t+dawn.tune\t=rain.wav\t*idea\t";
        for (u32 k = 0; k < 1 + i % 4; ++k) {
            dice = dice * 1664525u + 1013904223u;
            s[(dice >> 8) % (sizeof(s) - 1)] = static_cast<char>(dice >> 24);
        }
        if (g_sound.now.hear(s, sizeof(s) - 1 - (dice >> 5) % 6)) CHECK(g_sound.now.voices <= chorus::MOST_VOICES && g_sound.now.bars <= chorus::BARS && g_sound.now.loudness <= chorus::LOUDEST, "a damaged report stays within bounds");
    }
    g_sound = songs::Sound{};
    g_told[0] = 0;
    home();
}

static bool same_words(const char* a, const char* b) {
    while (*a && *a == *b) ++a, ++b;
    return *a == *b;
}

static void test_comet_report() {
    comet::State now;
    const auto says = [&](const char* s) { return now.hear(s, static_cast<u32>(cstr::length(s))); };
    CHECK(says("comet\t1\t10.0.2.15/24\t>bring\texample.org:80\t<offer\t10.0.2.2\t@offer\t8000\t~ask\t53\t?bring\texample.org\t"), "a full report is heard");
    CHECK(now.cable == comet::Cable::In && same_words(now.address, "10.0.2.15/24") && now.count == 5, "with its cable, address and five programs");
    CHECK(now.folk[0].doing == comet::Doing::Calling && now.folk[1].doing == comet::Doing::Visited && now.folk[2].doing == comet::Doing::Waiting && now.folk[3].doing == comet::Doing::Posting && now.folk[4].doing == comet::Doing::Asking, "and what each is doing");
    CHECK(same_words(now.folk[0].name, "bring") && same_words(now.folk[0].place, "example.org:80") && same_words(now.folk[4].place, "example.org"), "and where");
    const comet::State was = now;
    const char* const broken[] = { "", "comet", "comet\t1", "comet\t1\t10.0.2.15/24", "comets\t1\t\t", "moon\t1\t\t", "comet\t2\t\t", "comet\t\t\t", "comet\t11\t\t", "comet\t1\tten\t", "comet\t1\t100.100.100.100/244\t", "comet\t1\t\t!a\tb\t",
                                   "comet\t1\t\t>a\tb", "comet\t1\t\t>a\t", "comet\t1\t\t>", "comet\t1\t\t>012345678901234567890123456789012\tb\t", "comet\t1\t\t>a\t0123456789012345678901234567890123456789012345678\t" };
    for (const char* bad : broken) CHECK(!says(bad), bad);
    CHECK(!memcmp(&was, &now, sizeof(was)), "a broken report changes nothing");
    char many[16 + 6 * (comet::MOST_FOLK + 1)] = "comet\t0\t\t";
    u32 at = 9;
    for (u32 i = 0; i < comet::MOST_FOLK; ++i) {
        for (const char* c = ">a\tb\t"; *c; ++c) many[at++] = *c;
        CHECK(now.hear(many, at) && now.count == i + 1 && now.cable == comet::Cable::Out, "programs up to the limit");
    }
    for (const char* c = ">a\tb\t"; *c; ++c) many[at++] = *c;
    CHECK(!now.hear(many, at) && now.count == comet::MOST_FOLK, "and not one more");
    CHECK(says("comet\t-\t\t") && now.cable == comet::Cable::NoCard && now.count == 0, "no card");
    CHECK(says("comet\t1\t\t>a\x01" "b\x7F\tc\t") && same_words(now.folk[0].name, "a b "), "nothing in a name reaches the screen as a command");
    u32 dice = 11;
    for (u32 i = 0; i < 200000; ++i) {
        char s[] = "comet\t1\t10.0.2.15/24\t>bring\texample.org:80\t@offer\t8000\t";
        for (u32 k = 0; k < 1 + i % 4; ++k) {
            dice = dice * 1664525u + 1013904223u;
            s[(dice >> 8) % (sizeof(s) - 1)] = static_cast<char>(dice >> 24);
        }
        if (now.hear(s, sizeof(s) - 1 - (dice >> 5) % 6)) CHECK(now.count <= comet::MOST_FOLK, "a damaged report stays within bounds");
    }
}

static void test_moons() {
    home();
    put("disk:/work/clock.moon", "runs clock.apx\nkeeps page now.txt newer than 1 minute\n");
    put("disk:/greeter.moon", "runs greet.apx\nneeds clock\n");
    put("disk:/greeter.diary", "first line\nlast line\n");
    CHECK(hear("moon\tclock\tf\t") && hear("moon\tgreeter\te\tit needs clock"), "the keeper is heard");
    home();
    line("moons");
    CHECK(g_desk->items == 2, "two moons");
    SEES("\xE2\x97\x8F  clock.moon");
    SEES("\xE2\x97\x91  greeter.moon");
    SEES("eclipsed");
    CHECK(hear("moon\tgreeter\tw\t"), "a change");
    desk::paint(*g_desk);
    SEES("\xE2\x97\x90  greeter.moon");
    HIDES("eclipsed");
    CHECK(hear("moon\tgreeter\tx\tit crashed (fault 14), 5 times in a row"), "a fall");
    point("greeter.moon", "");
    SEES("\xC3\x97  fallen: it crashed (fault 14), 5 times in a row");
    SEES("needs clock");
    SEES("last line");
    esc();
    MEANS("greeter rest", "let greeter.moon rest until you wake it");
    MEANS("wake greeter", "wake greeter.moon");
    line("all wake");
    CHECK(desk::same(g_told, "wake greeter;wake clock;") || desk::same(g_told, "wake clock;wake greeter;"), g_told);
    g_told[0] = 0;
    point("clock.moon", "rest");
    CHECK(desk::same(g_told, "rest clock;"), g_told);
    SAID("rests until you wake it");
    g_keeper = false;
    point("clock.moon", "wake");
    SAID("does not answer");
    g_keeper = true;
    home();
    put("disk:/rest notes.txt", "a word that is also a verb\n");
    home();
    type("rest");
    SEES("rest notes.txt");
    while (g_desk->line_len) esc();
    home();
    type("budget.csv rest");
    CHECK(g_desk->intent.what != desk::Do::Rest, "only moons can rest");
    while (g_desk->line_len) esc();
    line("new helper.moon");
    CHECK(g_desk->page.open && g_desk->page.editing, "a new moon opens for writing");
    SEES("keeps running");
    esc();
    esc();
    CHECK(there("disk:/helper.moon"), "and is kept");
    CHECK(hear("gone\tgreeter") && !hear("gone\tgreeter") && !g_moons.find("greeter") && g_moons.find("clock"), "a moon that is gone");
    const char* const broken[] = {"", "moon", "moon\t", "moon\t\tf\t", "moon\ta\tq\t", "what\ta\tf\t", "gone\t"};
    for (const char* bad : broken) CHECK(!hear(bad), bad);
    CHECK(hear("moon\todd\tf\ta\x1B[2Jb"), "control signs");
    CHECK(desk::same(g_moons.find("odd")->why, "a [2Jb"), "are taken out");
    CHECK(!hear("moon\todd\tff\t") && !hear("moonmoon\todd\tf\t"), "extra letters");
    for (u32 pad = 0; pad < 4; ++pad) {
        char wide[256];
        u32 n = 0;
        for (const char* p = "moon\todd\te\t"; *p; ++p) wide[n++] = *p;
        for (u32 i = 0; i < pad; ++i) wide[n++] = 'a';
        while (n + 4 < 250) for (const char* p = pad & 1 ? "\xE0\xA4\x86" : "\xF0\x9F\x8C\x99"; *p; ++p) wide[n++] = *p;
        CHECK(g_moons.hear(wide, n), "a long reason");
        const char* why = g_moons.find("odd")->why;
        utf8::Decoder dec;
        u32 out[2], bad = 0;
        const u32 have = static_cast<u32>(cstr::length(why));
        for (u32 i = 0; i < have; ++i) for (u32 k = dec.feed(static_cast<u8>(why[i]), out); k; --k) bad += out[k - 1] == 0xFFFD;
        CHECK(!bad && (static_cast<u8>(why[have - 1]) & 0xC0) == 0x80 && have > 180, "is cut between two signs");
    }
    char many[64];
    for (u32 i = 0; i < 100; ++i) { snprintf(many, sizeof(many), "moon\tm%u\tf\t", i); hear(many); }
    CHECK(g_moons.count == moons::MOST, "the table has an end");
    line("undo");
    home();
}

static void test_gone_for_good() {
    home();
    line("song.mp3 away");
    line("empty gone");
    SAID("once more");
    CHECK(there("disk:/.gone/song.mp3"), "asked first");
    line("home");
    line("empty gone");
    SAID("once more");
    line("empty gone");
    SAID("emptied");
    CHECK(!there("disk:/.gone"), "then gone");
    line("undo");
    SAID("nothing to undo");
}

static u32 g_seed = 77;
static u32 roll(u32 below) {
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 17;
    g_seed ^= g_seed << 5;
    return g_seed % below;
}

static void test_shifted() {
    home();
    line("trip");
    line("pages");
    for (u32 i = 0; i < 6; ++i) {
        desk::Text<64> t;
        t.add("disk:/shift ").num(i);
        CHECK(nebula::make_dir(g_side, t.s) == nebula::Status::Ok, "another program makes a folder");
    }
    esc();
    SEES("things in trip");
    line("keep moment");
    line("pages");
    SEES("pages in trip");
    home();
    for (u32 i = 0; i < 6; ++i) {
        desk::Text<64> t;
        t.add("fold shift ").num(i);
        line(t.s);
    }
}

static void test_wrapping() {
    home();
    line("new wrapped");
    static char want[4000];
    desk::Out o(want, sizeof(want));
    for (u32 i = 0; o.n < 1500; ++i) o.num(i * 7919).add(i % 9 ? " " : "\xE6\x97\xA5\xE6\x9C\xAC ");
    o.add("verylongwordwithoutanyspace");
    for (u32 i = 0; i < 200; ++i) o.put(static_cast<char>('a' + i % 26));
    const cornea::font::Face* font = g_font;
    g_font = nullptr;
    type(want);
    static char got[8000];
    desk::Out g(got, sizeof(got));
    u32 rows = 0;
    for (u32 row = 2; row + 2 < g_desk->rows; ++row) {
        const char* t = row_text(row);
        if (*t) ++rows;
        for (; *t; ++t) if (*t != ' ') g.put(*t);
    }
    static char plain[4000];
    desk::Out w(plain, sizeof(plain));
    for (const char* t = want; *t; ++t) if (*t != ' ') w.put(*t);
    CHECK(rows > 10 && desk::same(got, plain), "a wrapped line shows every letter once");
    esc();
    CHECK(holds("disk:/wrapped", want), "and is saved as it was typed");
    g_font = font;
    line("wrapped away");
}

static void test_map() {
    home();
    for (u32 i = 0; i < 9; ++i) {
        desk::Text<64> t;
        t.add("hotel.txt into group ").put(static_cast<char>('a' + i));
        line(t.s);
    }
    line("sky");
    u32 stars = 0;
    for (u32 i = 0; i < g_desk->cols * g_desk->rows; ++i) stars += g_desk->now_cell[i].cp == 0x2605;
    CHECK(stars >= 4, "a shared thing is a star in each of its constellations");
    const u32 across = desk::tiles_across(*g_desk);
    sym(input::Sym::Right);
    CHECK(g_desk->view.cursor == 1, "right");
    sym(input::Sym::Down);
    CHECK(g_desk->view.cursor == 1 + across, "down one row of the sky");
    for (u32 i = 0; i < 9; ++i) sym(input::Sym::Down);
    CHECK(g_desk->view.cursor < g_desk->sky.groups && g_desk->view.top > 0, "the map scrolls and the cursor stays in it");
    sym(input::Sym::End);
    CHECK(g_desk->view.cursor == g_desk->sky.groups - 1, "the last one");
    sym(input::Sym::Up);
    sym(input::Sym::Home);
    sym(input::Sym::Enter);
    CHECK(g_desk->view.query.groups == 1 && g_desk->view.look == desk::Look::Things, "Enter looks at it");
    u32 used = 0;
    for (u32 i = 0; i < 8; ++i) for (u32 k = 0; k < i; ++k) used += desk::group_color(g_desk->sky, i) == desk::group_color(g_desk->sky, k);
    CHECK(!used, "the first eight constellations have eight colours");
    home();
}

static void test_rubbish() {
    g_font = nullptr;
    static const char* const WORDS[] = {"pages", "trip", "into", "out", "of", "away", "1", "2", "3-5", "all", "it", "undo", "redo", "work", "as", "gone", "restore", "yesterday", "now", "and", "sky", "fold", "twice", "everything", "newest", "biggest", "hotel.txt", "back", "x", "\"a b\"", "#1", "with", "snake", "keep moment", "home", "about", "\xE6\x97\xA5\xE6\x9C\xAC", "0", "999999", "1,2", ",", "1-", "tidy", "moments", "learn", "done", "new", "jot", "only", "=", "last week", "a day ago", "of of", "bundles", "atlas"};
    for (u32 round = 0; round < 3000; ++round) {
        g_clock += roll(4) ? 1000 : 40 * 60000;
        const u32 n = 1 + roll(5);
        for (u32 i = 0; i < n; ++i) {
            if (i) type(" ");
            type(WORDS[roll(sizeof(WORDS) / sizeof(WORDS[0]))]);
        }
        sym(roll(8) ? input::Sym::Enter : input::Sym::Tab);
        for (u32 i = roll(4); i--;) sym(static_cast<input::Sym>(1 + roll(14)), roll(5) ? 0 : input::MOD_CTRL);
        if (g_desk->page.open && roll(2)) { type("q\t"); }
        if (g_desk->waiting) type(" ");
        if (g_desk->page.open) esc();
        if (g_fail > 20) return;
    }
    u32 cols[] = {32, 60, 80, 200, COLS};
    for (u32 c : cols) {
        desk::resize(*g_desk, c, c == 32 ? 12 : 40);
        for (u32 i = 0; i < 60; ++i) { type(WORDS[roll(sizeof(WORDS) / sizeof(WORDS[0]))]); type(" "); if (roll(2)) sym(input::Sym::Enter); if (g_desk->waiting) type(" "); }
        while (g_desk->line_len || g_desk->page.open) esc();
    }
    for (u32 i = 0; i < 700; ++i) type("w");
    CHECK(g_desk->line_len < desk::LINE_BYTES, "a line that is too long stops");
    esc();
    stellar::CheckReport report{};
    CHECK(stellar::check(&report), "the volume is sound after all of it");
}

#ifndef FAR_HOST
static void test_ram() {
    nebula::disk_set_mounted(false);
    desk::close(*g_desk);
    CHECK(desk::open(*g_desk, hooks(), COLS, ROWS), "a desk without a disk");
    desk::paint(*g_desk);
    put("ram:/a.txt", "a");
    line("home");
    line("a.txt into one");
    CHECK(there("ram:/one/a.txt"), "filing works in memory");
    line("a.txt into two");
    SAID("needs a disk");
    CHECK(there("ram:/one/a.txt") && !there("ram:/two"), "and a refusal leaves everything as it was");
    line("a.txt away");
    line("undo");
    CHECK(there("ram:/one/a.txt"), "undo in memory");
    line("keep moment");
    SAID("need a disk");
    desk::close(*g_desk);
}
#endif

int main() {
    g_sectors = 262144;
    g_disk = static_cast<u8*>(calloc(g_sectors, 512));
#ifdef FAR_HOST
    u64 apps = 0;
    CHECK(far_host_begin(g_sectors, [] { return g_clock; }, &g_far_disk, &apps), "the kernel side");
    far::disk.begin(g_far_disk, 0);
    far::past.begin(0, g_far_disk);
    far::programs.begin(apps, 0);
    CHECK(nebula::register_realm(&far::disk) && nebula::register_realm(&far::past) && nebula::register_realm(&far::programs), "realms");
#else
    stellar::init(0);
    CHECK(stellar::format(g_sectors), "format");
    nebula::disk_set_mounted(true);
    CHECK(nebula::register_realm(nebula::ram_realm()) && nebula::register_realm(nebula::disk_realm()) && nebula::register_realm(nebula::snap_realm()), "realms");
    stellar::set_clock([] { return g_clock; });
#endif
    nebula::init_session(g_side, "disk");
    fill();
    static u8 blob[8 << 20];
    void* f = fopen("kernel/data/cornea-fonts.bin", "rb");
    CHECK(f && cornea::font::load(blob, fread(blob, 1, sizeof(blob), f)), "the font");
    if (f) fclose(f);
    g_font = &cornea::font::face(cornea::font::pick(1280, 800));
    static desk::Desk d;
    g_desk = &d;
    CHECK(desk::open(d, hooks(), COLS, ROWS), "open");
    desk::paint(d);
    CHECK(glass_true(), "first screen");
    test_words();
    test_live();
    test_deeds();
    test_marks();
    test_pages();
    test_programs();
    test_past();
    test_routine();
    test_here();
    test_sounds();
    test_comet_report();
    test_moons();
    test_gone_for_good();
    test_shifted();
    test_wrapping();
    test_map();
    test_rubbish();
#ifdef FAR_HOST
    desk::close(d);
    CHECK(far_host_clean(), "every listing was closed");
    printf("%llu system calls\n", static_cast<unsigned long long>(far_host_calls()));
#else
    test_ram();
#endif
    printf("%d checks and %u key presses, %d failed\n", g_checks, g_keys, g_fail);
    return g_fail ? 1 : 0;
}
