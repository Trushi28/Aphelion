#include <deque>
#include <memory>
#include <map>
#include <stdio.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <cosmos/i2chid.hpp>
#include <cosmos/i2cplace.hpp>
#include "hid_samples.hpp"

using namespace dwi2c;

static int g_failures = 0;
static u32 g_dice = 1;

static void check(bool cond, const char* what) {
    printf("%-96s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}
static u32 roll(u32 n) {
    g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5;
    return g_dice % n;
}

struct Pointed {
    u16 address = 0x15, facts_at = 0x20, description_at = 0x30, input_at = 0x40, command_at = 0x50, data_at = 0x60;
    u16 most_input = 64;
    Bytes description;
    std::deque<Bytes> waiting;
    std::map<u8, Bytes> settings;
    std::string misuse;
    bool awake = false, fresh = false, never_fresh = false, garbled = false;
    bool refuses_settings = false;
    int resets = 0, breaks_after = -1, old_reports = 0;

    Bytes facts() const {
        Bytes b;
        for (u32 v : {30u, 0x100u, static_cast<u32>(description.size()), u32{description_at}, u32{input_at}, u32{most_input}, 0u, 0u, u32{command_at}, u32{data_at}, 0x488u, 0x1052u, 1u, 0u, 0u}) {
            b.push_back(static_cast<u8>(v));
            b.push_back(static_cast<u8>(v >> 8));
        }
        if (garbled) for (u8& x : b) x = static_cast<u8>(roll(256));
        return b;
    }
    bool calls() const { return fresh || !waiting.empty(); }

    void wrote(const Bytes& b, bool reads_after) {
        const auto at = [&](u32 i) { return static_cast<u16>(b[i] | b[i + 1] << 8); };
        if (b.size() < 2) { misuse = "a write that names no register"; return; }
        if (reads_after) {
            answer = at(0) == facts_at ? facts() : at(0) == description_at ? description : Bytes(4, 0xEE);
            return;
        }
        if (at(0) != command_at || b.size() < 4) { misuse = "a write to nowhere"; return; }
        switch (b[3]) {
            case 1: ++resets; waiting.clear(); settings.clear(); fresh = !never_fresh; if (!awake) misuse = "reset while asleep"; break;
            case 8: awake = !(b[2] & 3); break;
            case 3: {
                u32 n = 4;
                u8 id = b[2] & 15;
                if (id == 15) id = b[n++];
                if (b[2] >> 4 != 3 || b.size() < n + 4 || at(n) != data_at || at(n + 2) != b.size() - n - 2) { misuse = "a setting that is put together wrongly"; return; }
                settings[id] = Bytes(b.begin() + n + 4, b.end());
                break;
            }
            default: misuse = "an unknown order";
        }
    }
    void begin_read() {
        if (!answer.empty()) return;
        answer.assign(most_input, 0);
        if (fresh && old_reports) { --old_reports; answer[0] = 5; return; }
        if (fresh) { fresh = false; return; }
        if (waiting.empty()) return;
        const Bytes& r = waiting.front();
        answer[0] = static_cast<u8>(r.size() + 2);
        answer[1] = static_cast<u8>((r.size() + 2) >> 8);
        for (usize i = 0; i < r.size() && i + 2 < answer.size(); ++i) answer[i + 2] = r[i];
        waiting.pop_front();
    }
    Bytes answer;
};

struct Chip {
    Pointed& device;
    u32 depth = 32;
    bool pin = true, wild = false, jammed = false, pauses = false;
    u32 type = IS_DESIGNWARE;
    std::string misuse;
    u64 time = 0;

    u32 kept[REGISTER_BYTES] = {};
    u32 usual_step = 2, steps = 0;
    u32 step() { return wild || jammed ? 20 : pauses && ++steps % (8 * (40 + depth)) == 0 ? depth * 30 : usual_step; }
    std::deque<u32> out;
    std::deque<u8> in;
    bool enabled = false, busy = false, reading = false, aborted = false;
    u64 next = 0;
    Bytes written;
    u32 read_at = 0, moved = 0;
    int words = 0, jams_after = -1;

    explicit Chip(Pointed& d) : device(d) {
        kept[INTERRUPT_MASK] = 0x8FF;
        kept[SLOW_HIGH] = 0x190; kept[SLOW_LOW] = 0x1D6; kept[FAST_HIGH] = 0x3C; kept[FAST_LOW] = 0x82; kept[HOLD] = 1;
    }

    bool has_pin() const { return pin; }
    bool calls() { return wild ? roll(2) : device.calls(); }
    void rest_ms(u32 ms) { time += ms * 1000ull; }
    u64 now_us() { time += step(); turn(); return time; }

    void turn() {
        while (enabled && !jammed && !aborted && !out.empty() && time >= next) {
            if (words == jams_after) return;
            ++words;
            const u32 word = out.front();
            out.pop_front();
            next += 23;
            if (!busy) {
                busy = true;
                reading = false;
                written.clear();
                device.answer.clear();
                read_at = moved = 0;
                if ((kept[TAR] & 0x3FF) != device.address) { abort(1); return; }
            }
            if (device.breaks_after >= 0 && static_cast<int>(moved) >= device.breaks_after) { abort(8); return; }
            if (device.refuses_settings && !reading && written.size() == 4 && written[3] == 3) { abort(8); return; }
            ++moved;
            if (word & DATA_READ) {
                if (!reading) {
                    if (!written.empty() && !(word & DATA_RESTART)) misuse = "reading after writing without a restart";
                    if (!written.empty()) device.wrote(written, true);
                    device.begin_read();
                    reading = true;
                }
                if (in.size() >= depth) misuse = "more was read than fits";
                in.push_back(read_at < device.answer.size() ? device.answer[read_at] : 0xFF);
                ++read_at;
            } else {
                if (reading) misuse = "writing after reading";
                written.push_back(static_cast<u8>(word));
            }
            if (word & DATA_STOP) {
                if (!reading) device.wrote(written, false);
                busy = false;
            }
        }
    }
    void abort(u32 why) { aborted = true; busy = false; out.clear(); kept[ABORT_SOURCE] = why; }

    u32 read(u32 at) {
        time += step();
        turn();
        if (wild) return at == TYPE ? type : roll(4) ? roll(0x10000) : roll(2) ? 0xFFFFFFFF : 0;
        switch (at) {
            case TYPE: return type;
            case PARAMETERS: return (depth - 1) << 8 | (depth - 1) << 16;
            case STATUS: return (out.size() < depth ? STATUS_ROOM : 0) | (out.empty() ? STATUS_SENT : 0) | (in.empty() ? 0 : STATUS_GOT) | (busy || !out.empty() ? STATUS_BUSY : 0);
            case ENABLE_STATUS: return enabled;
            case RAW_INTERRUPT: return aborted ? RAW_ABORT : 0;
            case CLEAR_ALL: aborted = false; return 0;
            case DATA: {
                if (in.empty()) { misuse = "reading what has not come"; return 0; }
                const u8 b = in.front();
                in.pop_front();
                return b;
            }
        }
        return kept[at];
    }
    void write(u32 at, u32 v) {
        time += step();
        turn();
        if (at == ENABLE) {
            enabled = v & 1;
            if (!enabled) { out.clear(); in.clear(); busy = false; }
            return;
        }
        if (at == DATA) {
            if (!enabled) misuse = "sending while off";
            if (out.size() >= depth) misuse = "more was sent than fits";
            if (out.empty() && next < time) next = time;
            out.push_back(v);
            return;
        }
        if (enabled) misuse = "changing how it works while on";
        if (at == INTERRUPT_MASK ? v != 0 : at != CON && at != TAR && at != SLOW_HIGH && at != SLOW_LOW && at != FAST_HIGH && at != FAST_LOW && at != HOLD) misuse = "changing something that is none of its business";
        kept[at] = v;
    }
};

struct Setup {
    Pointed device;
    Chip chip{device};
    Bus<Chip> bus{chip};
    i2chid::Pad<Bus<Chip>> pad{bus};
    const char* meet(u32 speed = 400000, u16 at = 0x20) {
        if (!bus.start(speed, Pace{0x64, 0xB4, 0x1E})) return "no controller";
        return pad.meet(0x15, at);
    }
    std::string misuse() const { return device.misuse + chip.misuse; }
};

static std::string told(const hid::Change& c) {
    char t[64];
    snprintf(t, sizeof(t), "%d:%x:%d:%d ", static_cast<int>(c.event), c.code, c.a, c.b);
    return t;
}

static bool says(const char* got, const char* want) {
    const bool same = got && std::string(got) == want;
    if (!same) printf("  got  '%s'\n  want '%s'\n", got ? got : "(nothing)", want);
    return same;
}

static void meeting() {
    Setup s;
    s.device.description = touchpad(5);
    const char* why = s.meet();
    if (why) printf("  %s\n", why);
    check(!why && s.misuse().empty() && std::string(s.pad.hid().name()) == "touchpad", "a touchpad on an I2C bus is met");
    check(s.device.resets == 1 && s.device.awake && s.device.settings.size() == 2 && s.device.settings[4] == Bytes{4, 3} && s.device.settings[5] == Bytes({5, 3}), "it is started afresh once and told to report fingers");
    check(s.chip.kept[FAST_HIGH] == 0x64 && s.chip.kept[FAST_LOW] == 0xB4 && s.chip.kept[HOLD] == 0x1E && (s.chip.kept[CON] & 6) == CON_FAST, "the bus runs at the pace the firmware asked for");

    hid::Device same;
    (void)same.learn(s.device.description.data(), static_cast<u32>(s.device.description.size()));
    std::string got, want;
    const Bytes reports[] = {dabs({{1, true, 100, 200}}, 5, 1), dabs({{1, true, 120, 220}, {2, true, 500, 200}}, 5, 2), dabs({{1, false, 120, 220}, {2, false, 500, 200}}, 5, 2), dabs({}, 5, 0, true)};
    for (const Bytes& r : reports) {
        s.device.waiting.push_back(r);
        same.feed(r.data(), static_cast<u32>(r.size()), [&](const hid::Change& c) { want += told(c); });
    }
    u32 heard = 0;
    while (s.pad.listen([&](const hid::Change& c) { got += told(c); }) == i2chid::Heard::Report) ++heard;
    check(heard == 4 && got == want && !got.empty() && s.misuse().empty(), "every report arrives whole and in order");
    const u64 before = s.chip.time;
    check(s.pad.listen([](const hid::Change&) {}) == i2chid::Heard::Nothing && s.chip.time == before, "while it does not call, the bus is left alone");
}

static void numbered() {
    bool ok = true;
    for (const auto& [mode, sure] : {std::pair<u8, u8>{14, 15}, {15, 16}, {33, 255}}) {
        Setup s;
        s.device.description = touchpad(5);
        for (usize i = 0; i + 1 < s.device.description.size(); ++i)
            if (s.device.description[i] == 0x85 && (s.device.description[i + 1] == 4 || s.device.description[i + 1] == 5)) s.device.description[i + 1] = s.device.description[i + 1] == 4 ? mode : sure, ++i;
        ok = ok && !s.meet() && s.misuse().empty() && s.device.settings.size() == 2 && s.device.settings[mode] == Bytes{mode, 3} && s.device.settings[sure] == Bytes{sure, 3};
    }
    check(ok, "settings with large report numbers reach it as well");
}

static void polled() {
    Setup s;
    s.device.description = touchpad(5);
    s.chip.pin = false;
    check(!s.meet(100000, 0) && (s.chip.kept[CON] & 6) == CON_SLOW && s.chip.kept[SLOW_HIGH] == 0x64, "without a pin and a register it is met all the same, on a slow bus");
    check(s.pad.listen([](const hid::Change&) {}) == i2chid::Heard::Nothing, "asked without cause it has nothing to say");
    s.device.waiting.push_back(dabs({{1, true, 100, 200}}, 5, 1));
    check(s.pad.listen([](const hid::Change&) {}) == i2chid::Heard::Report && s.misuse().empty(), "and what it has to say is heard");
}

static void faults() {
    const auto with = [](auto change) {
        auto s = std::make_unique<Setup>();
        s->device.description = touchpad(5);
        change(*s);
        return s;
    };
    const auto paced = [](u32 speed, Pace pace, u32 high, u32 low, u32 hold) {
        Setup s;
        const u32 first = speed == 400000 ? FAST_HIGH : SLOW_HIGH, other = speed == 400000 ? SLOW_HIGH : FAST_HIGH;
        const u32 before = s.chip.kept[other];
        return s.bus.start(speed, pace) && s.chip.kept[first] == high && s.chip.kept[first + 4] == low && s.chip.kept[HOLD] == hold && s.chip.kept[other] == before && s.chip.kept[INTERRUPT_MASK] == 0;
    };
    check(paced(400000, {}, 0x3C, 0x82, 1) && paced(100000, {}, 0x190, 0x1D6, 1) && paced(400000, {0x50, 0, 7}, 0x3C, 0x82, 1), "without a pace of the firmware the controller keeps its own");
    check(paced(400000, {0x50, 0x60, 0}, 0x50, 0x60, 1) && paced(100000, {0x150, 0x160, 9}, 0x150, 0x160, 9), "with one it takes it, and calls nobody by interrupt");
    check(says(with([](Setup& s) { s.device.address = 0x16; })->meet(), "nobody answers at its address"), "an empty address is told");
    check(says(with([](Setup& s) { s.device.breaks_after = 5; })->meet(), "it broke off"), "a device that breaks off is told");
    check(says(with([](Setup& s) { s.chip.jammed = true; })->meet(), "the bus is stuck"), "a stuck bus is told");
    check(says(with([](Setup& s) { s.chip.type = 0xFFFFFFFF; })->meet(), "no controller"), "a controller that sleeps is told");
    check(says(with([](Setup& s) { s.device.garbled = true; })->meet(), "it does not speak HID over I2C"), "something else at the address is told");
    check(says(with([](Setup& s) { s.device.never_fresh = true; })->meet(), "it did not come back from starting afresh"), "a device that never comes back is told");
    check(says(with([](Setup& s) { s.device.description = {0x06, 0, 0xFF, 0x09, 1, 0xA1, 1, 0xC0}; })->meet(), "there is nothing to point or press with on it"), "a device of no use is told");
    check(says(with([](Setup& s) { s.device.refuses_settings = true; })->meet(), "it refused its settings"), "a device that refuses its settings is told");
    const auto late = with([](Setup& s) { s.device.old_reports = 3; });
    check(!late->meet() && !late->device.fresh && late->misuse().empty(), "old reports after the reset are not taken for its answer");
    bool told_all = true;
    u32 stuck = 0;
    for (int n = 0; n < 700; ++n) {
        const auto s = with([&](Setup& s) { s.chip.jams_after = n; });
        const char* why = s->meet();
        if (why && std::string(why) == "the bus is stuck") ++stuck;
        const bool fine = (why ? s->chip.words == n : s->chip.words <= n) && s->chip.time < 30000000;
        if (!fine && told_all) printf("  jammed after %d words, moved %d: %s after %lu us\n", n, s->chip.words, why ? why : "met", s->chip.time);
        told_all = told_all && fine;
    }
    check(told_all && stuck > 30, "a bus that jams at any moment is noticed, and nobody waits for ever");
    auto s = with([](Setup&) {});
    check(!s->meet(), "a good one between the bad ones");
    s->device.waiting.push_back(Bytes(500, 1));
    check(s->pad.listen([](const hid::Change&) {}) == i2chid::Heard::Spoiled && s->pad.spoiled() == 1, "a report that claims too much is thrown away");
    s->device.breaks_after = 3;
    s->device.waiting.push_back(dabs({{1, true, 1, 2}}, 5, 1));
    check(s->pad.listen([](const hid::Change&) {}) == i2chid::Heard::Lost, "a report that breaks off is told");
    s->device.breaks_after = -1;
    s->device.waiting.push_back(dabs({{1, true, 1, 2}}, 5, 1));
    check(s->pad.listen([](const hid::Change&) {}) == i2chid::Heard::Report && s->misuse().empty(), "and the next one is heard again");
}

static void sizes() {
    bool ok = true;
    for (u32 depth : {1u, 2u, 3u, 8u, 16u, 64u, 256u})
        for (u32 most : {40u, 64u, 255u, 1024u, 1u << 31 | 40, 1u << 31 | 1024}) {
            Setup s;
            s.chip.pauses = most >> 31;
            s.device.description = touchpad(5);
            s.device.most_input = static_cast<u16>(most);
            s.chip.depth = depth;
            ok = ok && !s.meet();
            for (u32 i = 0; i < 20; ++i) s.device.waiting.push_back(dabs({{1, true, static_cast<u16>(i), 200}}, 5, 1));
            for (u32 i = 0; i < 20; ++i) ok = ok && s.pad.listen([](const hid::Change&) {}) == i2chid::Heard::Report;
            if (!s.misuse().empty() || !ok) { printf("  queue %u, report %u%s: %s\n", depth, most & 0xFFFF, most >> 31 ? " with pauses" : "", s.misuse().c_str()); ok = false; }
        }
    check(ok, "every size of queue and of report works, also when the driver is held up, and nothing overflows");
}

static int wild_part(u32 seed) {
    g_dice = seed;
    u64 longest = 0;
    u32 met = 0;
    for (u32 round = 0; round < 500; ++round) {
        Setup s;
        s.device.description = touchpad(1 + roll(5));
        if (roll(2)) for (u32 i = 0; i < 1 + roll(6); ++i) s.device.description[roll(static_cast<u32>(s.device.description.size()))] = static_cast<u8>(roll(256));
        s.device.most_input = static_cast<u16>(2 + roll(roll(2) ? 80 : 1023));
        s.chip.pin = roll(2);
        s.chip.usual_step = 2 + roll(20);
        s.chip.wild = !roll(4);
        s.chip.depth = 1 + roll(64);
        if (!roll(4)) s.device.breaks_after = static_cast<int>(roll(400));
        const char* why = s.meet(roll(2) ? 400000 : 100000, roll(2) ? 0x20 : 0);
        if (!why) ++met;
        for (u32 i = 0; !why && i < 30; ++i) {
            Bytes r(roll(s.device.most_input + 8u));
            for (u8& b : r) b = static_cast<u8>(roll(256));
            s.device.waiting.push_back(r);
            (void)s.pad.listen([](const hid::Change&) {});
        }
        if (s.chip.time > longest) longest = s.chip.time;
    }
    printf("  %u of 500 were met, the longest took %lu ms of their time\n", met, static_cast<unsigned long>(longest / 1000));
    fflush(stdout);
    return met > 80 && longest < 60000000 ? 0 : 1;
}

static void wild() {
    constexpr u32 PARTS = 6;
    fflush(stdout);
    for (u32 i = 0; i < PARTS; ++i)
        if (fork() == 0) _exit(wild_part(0x9E3779B9u * (i + 1)));
    bool ok = true;
    for (u32 i = 0; i < PARTS; ++i) {
        int status = 1;
        ok = wait(&status) > 0 && status == 0 && ok;
    }
    check(ok, "random devices and random registers end in time and break nothing");
}

static bool reads(const std::string& s, touch::Place* p) {
    std::unique_ptr<char[]> exact(new char[s.size()]);
    for (usize i = 0; i < s.size(); ++i) exact[i] = s[i];
    return touch::read_place(exact.get(), static_cast<u32>(s.size()), p);
}

static void places() {
    touch::Place p;
    touch::Words words("a\t", 2);
    const char* w;
    u32 n = 9;
    check(words.is("a") && !words.over() && words.word(&w, &n) && n == 0 && words.over() && !words.word(&w, &n), "a line has as many words as it has, and the last may be empty");
    const std::string good = "pad\tXXXX0000\tmemory\tfedc2000\t64\tb4\t1e\t61a80\t15\t20\tfed81500\t9\t1";
    check(reads(good, &p) && std::string(p.id) == "XXXX0000" && !p.pci && p.at == 0xFEDC2000 && p.pace.high == 0x64 && p.pace.low == 0xB4 && p.pace.hold == 0x1E && p.speed == 400000 && p.address == 0x15 &&
              p.facts_at == 0x20 && p.pins == 0xFED81500 && p.pin == 9 && p.low, "the line that tells of a touchpad is read");
    check(reads("pad\tELAN0001\tpci\ta9\t0\t0\t0\t186a0\t15\t0\t0\t0\t0", &p) && p.pci && p.at == 0xA9 && !p.pins && p.speed == 100000, "one on a PCI bus as well");
    bool refused = true;
    for (const char* bad : {"", "pad", "pad\t", "done\t1\t2\t3", "pad\tA B\tmemory\t100\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tABCDEFGHIJKLMNOPQ\tmemory\t100\t0\t0\t0\t1\t15\t0\t0\t0\t0",
                            "pad\tA\tmemory\t0\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tmemory\t104\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tmemory\t100\t0\t0\t0\t1\t80\t0\t0\t0\t0", "pad\tA\tmemory\t100\t0\t0\t0\t1\t0\t0\t0\t0\t0",
                            "pad\tA\tmemory\t100\t10000\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tmemory\t100\t0\t0\t0\t1\t15\t0\t0\t0\t2", "pad\tA\tmemory\t100\t0\t0\t0\t1\t15\t0\t0\t0\t0\t", "pad\tA\tmemory\t100\t0\t0\t0\t1\t15\t0\t0\t0",
                            "pad\tA\tpci\t100\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tmemory\t1G0\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tmemory\t10000000000000000\t0\t0\t0\t1\t15\t0\t0\t0\t0",
                            "pad\tA\tmemory\t10000000000000100\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\t\t100\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tpc\t10\t0\t0\t0\t1\t15\t0\t0\t0\t0", "pad\tA\tpcie\t10\t0\t0\t0\t1\t15\t0\t0\t0\t0"})
        if (reads(bad, &p)) { refused = false; printf("  taken: '%s'\n", bad); }
    check(refused, "a line that is wrong anywhere is refused");
    check(reads("pad\tA\tmemory\t100\t0\t0\t0\t1\t15\t0\tfed81500\t100\t0", &p) && !p.pins, "a pin that lies outside its registers is not used");
    u32 taken = 0;
    for (u32 i = 0; i < 200000; ++i) {
        std::string s = good;
        for (u32 k = 0; k < 1 + roll(3); ++k) {
            const u32 at = roll(static_cast<u32>(s.size()));
            if (roll(3)) s[at] = static_cast<char>("\t0189afgpm\0~"[roll(12)]);
            else s.erase(at, 1 + roll(4));
        }
        if (reads(s, &p)) { ++taken; if (!p.address || p.address > 0x7F || (!p.pci && p.at & 0xFF)) refused = false; }
    }
    check(refused && taken > 1000, "changed lines are refused or make sense");
}

static void real(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return;
    Bytes b(hid::MOST_BYTES);
    b.resize(fread(b.data(), 1, b.size(), f));
    fclose(f);
    Setup s;
    s.device.description = b;
    s.device.most_input = 512;
    const char* why = s.meet();
    printf("  %s: %s\n", path, why ? why : s.pad.hid().name());
    check(s.misuse().empty() && (!why || std::string(why) == "there is nothing to point or press with on it"), "a device of this machine is met on the fake bus");
}

int main(int argc, char** argv) {
    meeting();
    numbered();
    polled();
    faults();
    sizes();
    wild();
    places();
    for (int i = 1; i < argc; ++i) real(argv[i]);
    printf(g_failures ? "\n%d FAILED\n" : "\nall ok\n", g_failures);
    return g_failures != 0;
}
