#pragma once
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include "cometline.hpp"

namespace plug {

using cometline::Ask;
using cometline::Place;
using cometline::Why;

constexpr u64 PATIENCE_MS = 10000;
constexpr u32 READS = 1, WRITES = 2, ENDED = 4, GONE = 8, WRONG = 16;

enum class Phase : u8 { Fresh, Bound, Calling, Talking, Failed, Listening, Posting };
enum class Next : u8 { Nothing, Letter, Trouble, Over };

template <typename Os>
struct Plug {
    u64 handle;
    u64 spare;
    u64 early;
    u64 walked;
    Place here;
    Place there;
    Place seen;
    Phase phase;
    Why trouble;
    bool letters;
    bool pair;
    bool aimed;
    bool loose;
    bool deaf;
    bool said_all;
    bool told;
    bool every_refusal;

    static u32 look(u64 on, u32 want, u64 ms) {
        handleabi::WaitEntry e{ on, want, 0 };
        return Os::handle_wait(&e, 1, ms) > 0 ? e.got : 0;
    }

    static Why ask(Ask what, u8 flags, const char* name, const Place& at, u16 own, u64 end) {
        u8 bytes[cometline::MOST_REQUEST];
        const u32 n = cometline::request(bytes, what, flags, name, at, own);
        i64 e = cometline::g_line ? handleabi::ERR_AGAIN : handleabi::ERR_CLOSED;
        while (e == handleabi::ERR_AGAIN) {
            e = Os::channel_send(cometline::g_line, bytes, n, &end, 1);
            if (e == handleabi::ERR_AGAIN && !look(cometline::g_line, handleabi::WAIT_WRITABLE, PATIENCE_MS)) break;
        }
        if (e == 0) return Why::None;
        Os::handle_close(end);
        return Why::NoComet;
    }

    static i64 hear(u64 from, bool channel, cometline::Hello* out) {
        u8 b[cometline::HELLO];
        const i64 n = channel ? Os::channel_recv(from, b, sizeof(b), nullptr, 0, false) : Os::file_read(from, 0, b, sizeof(b));
        if (n != static_cast<i64>(sizeof(b))) return n == handleabi::ERR_AGAIN ? 0 : -1;
        *out = cometline::read_hello(b);
        return 1;
    }

    static Why state(const char* name, cometline::State* out) {
        u64 end[2] = {};
        if (Os::channel_create(end) != 0) return Why::TooMany;
        Why why = ask(Ask::State, 0, name, Place{}, 0, end[1]);
        if (why == Why::None) {
            u8 b[cometline::MOST_REQUEST];
            i64 n = -1;
            if (look(end[0], handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, PATIENCE_MS)) n = Os::channel_recv(end[0], b, sizeof(b), nullptr, 0, false);
            if (n < 0 || !cometline::read_state(b, handleabi::recv_bytes(n), out)) why = Why::NoComet;
        }
        Os::handle_close(end[0]);
        return why;
    }

    void shut() {
        settle();
        if (handle) Os::handle_close(handle);
        if (spare) Os::handle_close(spare);
        handle = spare = 0;
    }

    Why bind(const char* name, const Place& at) {
        u64 end[2] = {};
        if (phase != Phase::Fresh) return Why::Nonsense;
        const i64 made = letters ? Os::cord_create(cometline::CORD_ROOM, handleabi::CORD_WHOLE | handleabi::CORD_POLITE, end) : Os::channel_create(end);
        if (made != 0) return Why::TooMany;
        Why why = letters ? ask(Ask::Post, 0, name, at, 0, end[1]) : ask(Ask::Answer, cometline::SHUT | cometline::POLITE_VISITORS, name, at, 0, end[1]);
        cometline::Hello hello{};
        if (why == Why::None) {
            (void)look(end[0], handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, PATIENCE_MS);
            why = hear(end[0], !letters, &hello) == 1 ? hello.why : Why::NoComet;
        }
        if (why != Why::None) {
            Os::handle_close(end[0]);
            return why;
        }
        handle = end[0];
        here = hello.here;
        phase = letters ? Phase::Posting : Phase::Bound;
        return Why::None;
    }

    Why call(const char* name, const Place& to) {
        u64 end[2] = {};
        if (letters || (phase != Phase::Fresh && phase != Phase::Bound && phase != Phase::Failed)) return Why::Nonsense;
        if (Os::cord_create(cometline::CORD_ROOM, handleabi::CORD_POLITE, end) != 0) return Why::TooMany;
        const bool bound = phase == Phase::Bound || spare;
        const Why why = ask(Ask::Call, 0, name, to, bound ? here.port : 0, end[1]);
        if (why != Why::None) {
            Os::handle_close(end[0]);
            return why;
        }
        if (phase == Phase::Bound) spare = handle;
        else if (handle) Os::handle_close(handle);
        handle = end[0];
        there = to;
        trouble = Why::None;
        phase = Phase::Calling;
        return Why::None;
    }

    void settle() {
        cometline::Hello hello{};
        if (phase != Phase::Calling) return;
        const i64 heard = hear(handle, false, &hello);
        if (heard == 0) return;
        trouble = heard < 0 ? Why::NoComet : hello.why;
        phase = trouble == Why::None ? Phase::Talking : Phase::Failed;
        if (trouble != Why::None) return;
        here = hello.here;
        there = hello.there;
    }

    void start_over() {
        if (handle) Os::handle_close(handle);
        handle = spare;
        spare = 0;
        phase = handle ? Phase::Bound : Phase::Fresh;
        if (!handle) here = Place{};
        trouble = Why::None;
        deaf = said_all = told = false;
    }

    Why listen(const char* name) {
        if (letters) return Why::Nonsense;
        if (phase == Phase::Listening) return Why::None;
        if (phase == Phase::Fresh)
            if (const Why why = bind(name, Place{}); why != Why::None) return why;
        if (phase != Phase::Bound) return Why::Nonsense;
        if (Os::channel_send(handle, cometline::OPEN, sizeof(cometline::OPEN), nullptr, 0) != 0) return Why::NoComet;
        phase = Phase::Listening;
        return Why::None;
    }

    i64 accept(Plug* out) {
        u8 b[cometline::HELLO];
        u64 cord = 0;
        const i64 n = Os::channel_recv(handle, b, sizeof(b), &cord, 1, false);
        if (n == handleabi::ERR_AGAIN) return 0;
        const bool whole = n >= 0 && handleabi::recv_bytes(n) == sizeof(b) && handleabi::recv_handles(n) == 1;
        const cometline::Hello hello = whole ? cometline::read_hello(b) : cometline::Hello{ Why::NoComet, {}, {} };
        if (hello.why != Why::None) {
            if (cord) Os::handle_close(cord);
            return -1;
        }
        *out = Plug{};
        out->handle = cord;
        out->here = hello.here;
        out->there = hello.there;
        out->phase = Phase::Talking;
        return 1;
    }

    Why aim(const char* name, const Place& to) {
        if (phase == Phase::Fresh)
            if (const Why why = bind(name, Place{}); why != Why::None) return why;
        Place from = here;
        if (from.anywhere() && to.home()) {
            from = Place{ { 127, 0, 0, 1 }, here.port };
        } else if (from.anywhere()) {
            cometline::State now{};
            if (const Why why = state(name, &now); why != Why::None) return why;
            if (!now.address) return Why::NoNetwork;
            from = now.here;
            from.port = here.port;
        }
        early = Os::waiting(handle);
        seen = from;
        there = to;
        aimed = true;
        return Why::None;
    }

    void drop(u64 bytes) {
        u8 part[512];
        early -= early < bytes ? early : bytes;
        walked -= walked < bytes ? walked : bytes;
        while (bytes) {
            const i64 n = Os::file_read(handle, 0, part, bytes < sizeof(part) ? bytes : sizeof(part));
            if (n <= 0) return;
            bytes -= static_cast<u64>(n);
        }
    }

    static bool is_news(const cometline::Letter& l) { return l.length == cometline::NOBODY || l.length == cometline::NOT_CARRIED; }

    void scan() {
        u8 head[cometline::LETTER];
        while (!pair && Os::file_read(handle, fileabi::PEEK | walked, head, sizeof(head)) == static_cast<i64>(sizeof(head))) {
            const cometline::Letter l = cometline::read_letter(head);
            const bool ours = aimed && walked >= early && l.place == there;
            walked += sizeof(head) + (is_news(l) ? 0 : l.length);
            if (trouble != Why::None || !is_news(l)) continue;
            if (l.length == cometline::NOT_CARRIED) trouble = every_refusal ? trouble : Why::NoWay;
            else if (ours || every_refusal) trouble = Why::Refused;
        }
    }

    Next front(cometline::Letter* out) {
        for (;;) {
            u8 head[cometline::LETTER];
            const i64 n = Os::file_read(handle, fileabi::PEEK, head, sizeof(head));
            if (n == handleabi::ERR_AGAIN) return Next::Nothing;
            if (n != static_cast<i64>(sizeof(head))) return Next::Over;
            *out = cometline::read_letter(head);
            if (pair) return Next::Letter;
            const bool news = is_news(*out);
            if (!news && !(aimed && !early && !(out->place == there))) return Next::Letter;
            drop(sizeof(head) + (news ? 0 : out->length));
        }
    }

    Next next(cometline::Letter* out) {
        scan();
        return trouble != Why::None ? Next::Trouble : front(out);
    }

    u64 queued() const {
        u8 head[cometline::LETTER];
        u64 at = 0, bytes = 0;
        while (Os::file_read(handle, fileabi::PEEK | at, head, sizeof(head)) == static_cast<i64>(sizeof(head))) {
            const u16 length = cometline::read_letter(head).length;
            at += sizeof(head) + length;
            bytes += length;
        }
        return bytes;
    }

    i64 body(u64 at, void* to, u64 bytes) const { return Os::file_read(handle, fileabi::PEEK | (cometline::LETTER + at), to, bytes); }

    bool over() const { return (Os::fate(handle) & fileabi::STAT_ENDED) != 0; }
    bool broken() const { return (Os::fate(handle) & fileabi::STAT_BROKEN) != 0; }

    void finish(bool broken) {
        (void)Os::cord_finish(handle, broken ? handleabi::CORD_BROKEN : handleabi::CORD_OVER);
        said_all = true;
    }

    u32 ready() {
        settle();
        switch (phase) {
            case Phase::Fresh:
            case Phase::Bound: return letters ? WRITES | (deaf ? READS | ENDED : 0) | (deaf && said_all ? GONE : 0) : WRITES | GONE;
            case Phase::Calling: return 0;
            case Phase::Failed: return READS | WRITES | ENDED | GONE | (trouble != Why::None ? WRONG : 0);
            case Phase::Listening: {
                const u32 got = look(handle, handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP, 0);
                return (got & handleabi::WAIT_READABLE ? READS : 0) | (got & handleabi::WAIT_HANGUP ? READS | GONE | WRONG : 0);
            }
            default: break;
        }
        if (letters) scan();
        u32 can = (trouble != Why::None ? WRITES | WRONG : 0) | (deaf ? READS | ENDED : 0) | (said_all ? WRITES : 0) | (deaf && said_all ? GONE : 0);
        const u32 got = look(handle, handleabi::WAIT_READABLE | handleabi::WAIT_WRITABLE | handleabi::WAIT_HANGUP, 0);
        if (got & handleabi::WAIT_WRITABLE) can |= WRITES;
        if (got & handleabi::WAIT_HANGUP) can |= WRITES | GONE;
        if (!(got & (handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP))) return can;
        const u32 fate = loose ? 0 : Os::fate(handle);
        if (loose) can &= ~GONE;
        if (fate & fileabi::STAT_ENDED) can |= READS | ENDED;
        if (fate & fileabi::STAT_BROKEN) can |= READS | WRITES | ENDED | GONE | (told ? 0 : WRONG);
        if (letters) {
            cometline::Letter letter;
            const Next what = front(&letter);
            return what == Next::Letter || (what == Next::Over && !loose) ? can | READS : can;
        }
        return got & handleabi::WAIT_READABLE ? can | READS : can;
    }

    u32 watch(bool reads, bool writes) const {
        switch (phase) {
            case Phase::Calling: return handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP;
            case Phase::Listening: return reads ? handleabi::WAIT_READABLE | handleabi::WAIT_HANGUP : 0;
            case Phase::Talking:
            case Phase::Posting: return handleabi::WAIT_HANGUP | (reads ? handleabi::WAIT_READABLE : 0) | (writes ? handleabi::WAIT_WRITABLE : 0);
            default: return 0;
        }
    }
};

}
