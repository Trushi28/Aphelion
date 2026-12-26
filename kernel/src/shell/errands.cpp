#include <cosmos/errands.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/userland_apps.hpp>

namespace errands {

namespace {

enum class Phase : u32 { Free, Going, Ended };

struct Errand {
    volatile Phase phase;
    u64 order;
    Kind kind;
    bool bad;
    lens::text::Cursor* cursor;
    lens::Lens folder;
    char* words;
    const char* word[MOST_WORDS];
    u32 count;
    char line[LINE_BYTES];
    char next[LINE_BYTES];
    u32 length;
};

Errand g_errand[MOST];
orbital::Mutex g_lock;
constexpr const char* PROGRAM[] = {"hear", "record", "bring", "knock", "offer"};
u64 g_order = 0;
volatile u64 g_news = 0;

struct Hold {
    Hold() { g_lock.lock(); }
    ~Hold() { g_lock.unlock(); }
    Hold(const Hold&) = delete;
    Hold& operator=(const Hold&) = delete;
};

void changed() { __atomic_add_fetch(&g_news, 1ull, __ATOMIC_ACQ_REL); }

void copy(char* to, u32 cap, const char* from) {
    u32 n = 0;
    while (from[n] && n + 1 < cap) {
        to[n] = from[n];
        ++n;
    }
    while (n && from[n] && (static_cast<u8>(from[n]) & 0xC0) == 0x80) --n;
    to[n] = 0;
}

void heard(void* ctx, const char* text, u32 length) {
    Errand& s = *static_cast<Errand*>(ctx);
    Hold hold;
    for (u32 i = 0; i < length; ++i) {
        if (text[i] != '\n') {
            if (s.length + 1 < LINE_BYTES && static_cast<u8>(text[i]) >= 0x20) s.next[s.length++] = text[i];
            continue;
        }
        s.next[s.length] = 0;
        copy(s.line, sizeof(s.line), s.next);
        s.length = 0;
        changed();
    }
}

void release(Errand& s) {
    if (s.cursor) {
        lens::text::close(*s.cursor);
        kheap::free(s.cursor);
    }
    s.cursor = nullptr;
    if (s.words) kheap::free(s.words);
    s.words = nullptr;
}

void go(void* arg) {
    Errand& s = *static_cast<Errand*>(arg);
    userland::apps::Request r;
    r.name = PROGRAM[static_cast<u32>(s.kind)];
    r.args = s.word;
    r.arg_count = s.count;
    r.work_domain = &s.cursor->domain;
    r.work = s.folder;
    r.emit = &heard;
    r.ctx = &s;
    const userland::apps::Report report = userland::apps::run(r);
    Hold hold;
    if (s.length) {
        s.next[s.length] = 0;
        copy(s.line, sizeof(s.line), s.next);
    }
    s.bad = report.outcome != userland::apps::Outcome::Finished || report.status != 0;
    if (report.outcome != userland::apps::Outcome::Finished) copy(s.line, sizeof(s.line), "it could not be started");
    release(s);
    s.order = ++g_order;
    s.phase = Phase::Ended;
    changed();
}

Errand* first_ended() {
    Errand* first = nullptr;
    for (Errand& s : g_errand)
        if (s.phase == Phase::Ended && (!first || s.order < first->order)) first = &s;
    return first;
}

bool writes(Kind kind) { return kind == Kind::Recording || kind == Kind::Bring; }

bool keep_words(Errand& s, u32 count, const char* const* words) {
    usize bytes = 0;
    if (count > MOST_WORDS) return false;
    for (u32 i = 0; i < count; ++i) bytes += cstr::length(words[i]) + 1;
    s.words = static_cast<char*>(kheap::alloc(bytes + 1));
    if (!s.words) return false;
    char* to = s.words;
    for (u32 i = 0; i < count; ++i) {
        const usize n = cstr::length(words[i]) + 1;
        mem::copy(to, words[i], n);
        s.word[i] = to;
        to += n;
    }
    s.count = count;
    return true;
}

}

bool begin(Kind kind, const char* folder, u32 count, const char* const* words) {
    Hold hold;
    Errand* s = nullptr;
    for (Errand& one : g_errand)
        if (one.phase == Phase::Free) s = &one;
    if (!s) s = first_ended();
    if (!s) return false;
    *s = Errand{};
    s->kind = kind;
    s->cursor = static_cast<lens::text::Cursor*>(kheap::alloc_zeroed(sizeof(lens::text::Cursor)));
    if (!s->cursor) return false;
    new (s->cursor) lens::text::Cursor();
    constexpr lens::Rights LOOK = lens::Right::Read | lens::Right::Enumerate | lens::Right::Delegate;
    bool ready = keep_words(*s, count, words) && (lens::text::init(*s->cursor, "disk").ok() || lens::text::init(*s->cursor, "ram").ok());
    if (ready) {
        const lens::Result<lens::Lens> at = lens::text::grant(*s->cursor, folder, writes(kind) ? lens::RIGHTS_READ_WRITE | lens::Right::Delegate : LOOK, !writes(kind));
        ready = at.ok();
        if (ready) s->folder = at.value();
    }
    s->order = ++g_order;
    s->phase = Phase::Going;
    if (!ready || !orbital::spawn(PROGRAM[static_cast<u32>(kind)], &go, s)) {
        release(*s);
        s->phase = Phase::Free;
        return false;
    }
    changed();
    return true;
}

u32 going(Kind kind, char* line, u32 room) {
    if (room) line[0] = 0;
    Hold hold;
    u64 newest = 0;
    u32 count = 0;
    for (const Errand& s : g_errand) {
        if (s.phase != Phase::Going || s.kind != kind) continue;
        ++count;
        if (s.order < newest || !room) continue;
        newest = s.order;
        copy(line, room, s.line);
    }
    return count;
}

bool take_word(Word* out) {
    Hold hold;
    while (Errand* const ended = first_ended()) {
        Errand& s = *ended;
        const bool said = s.bad || s.kind != Kind::Song;
        if (said) {
            out->bad = s.bad;
            out->made = writes(s.kind);
            copy(out->text, sizeof(out->text), s.line);
        }
        s.phase = Phase::Free;
        if (said && s.line[0]) return true;
    }
    return false;
}

u64 news() { return __atomic_load_n(&g_news, __ATOMIC_ACQUIRE); }

}
