#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <cosmos/hid.hpp>
#include "hid_samples.hpp"

static int g_failures = 0;
static u32 g_dice = 1;

static void expect(bool cond, const char* what) {
    if (cond) return;
    printf("%-96s FAIL\n", what);
    ++g_failures;
}
static void check(bool cond, const char* what) {
    printf("%-96s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}
static u32 roll(u32 n) {
    g_dice ^= g_dice << 13; g_dice ^= g_dice >> 17; g_dice ^= g_dice << 5;
    return g_dice % n;
}

static std::string feed(hid::Device& d, const Bytes& report) {
    u8* exact = static_cast<u8*>(malloc(report.size() + !report.size()));
    for (usize i = 0; i < report.size(); ++i) exact[i] = report[i];
    std::string s;
    d.feed(exact, static_cast<u32>(report.size()), [&s](const hid::Change& c) {
        char t[96];
        const char* names[] = {"key", "media", "button", "move", "place", "wheel", "finger", "fingers"};
        snprintf(t, sizeof(t), "%s%s %x %d %d", s.empty() ? "" : ", ", names[static_cast<int>(c.event)], c.code, c.a, c.b);
        s += t;
    });
    free(exact);
    return s;
}
static void same(const std::string& got, const std::string& want, const char* what) {
    check(got == want, what);
    if (got != want) printf("  got  '%s'\n  want '%s'\n", got.c_str(), want.c_str());
}

static const Bytes MANY_KEYS = {
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x19, 0x04, 0x29, 0x73, 0x95, 0x70, 0x81, 0x02, 0x05, 0x08, 0x19, 0x01, 0x29, 0x03, 0x95, 0x03, 0x91, 0x02, 0x95, 0x05, 0x91, 0x03, 0xC0,
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x02, 0x05, 0x07, 0x19, 0x00, 0x29, 0xFF, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x06, 0x81, 0x00, 0xC0,
    0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x03, 0x19, 0x00, 0x2A, 0x3C, 0x02, 0x15, 0x00, 0x26, 0x3C, 0x02, 0x75, 0x10, 0x95, 0x02, 0x81, 0x00, 0xC0};

static const Bytes GOOD_MOUSE = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x85, 0x05, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x05, 0x15, 0x00, 0x25, 0x01, 0x95, 0x05, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x03, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x16, 0x01, 0xF8, 0x26, 0xFF, 0x07, 0x75, 0x0C, 0x95, 0x02, 0x81, 0x06,
    0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0x05, 0x0C, 0x0A, 0x38, 0x02, 0x81, 0x06, 0xC0, 0xC0};

static const Bytes TABLET = {
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x26, 0xFF, 0x7F, 0x35, 0x00, 0x46, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
    0x05, 0x01, 0x09, 0x38, 0x15, 0x81, 0x25, 0x7F, 0x35, 0x00, 0x45, 0x00, 0x75, 0x08, 0x95, 0x01, 0x81, 0x06, 0xC0, 0xC0};

static bool learn(hid::Device& d, const Bytes& b) {
    u8* exact = static_cast<u8*>(malloc(b.size() + !b.size()));
    for (usize i = 0; i < b.size(); ++i) exact[i] = b[i];
    const bool ok = d.learn(exact, static_cast<u32>(b.size()));
    free(exact);
    return ok;
}

static void known_tests() {
    static hid::Device d;
    check(d.learn(hid::BOOT_KEYBOARD, sizeof(hid::BOOT_KEYBOARD)) && std::string(d.name()) == "keyboard" && !d.uses_ids() && d.longest_input() == 8, "the simple keyboard is read from its description");
    same(feed(d, {2, 0, 4, 5, 0, 0, 0, 0}), "key e1 1 0, key 4 1 0, key 5 1 0", "shift is told before the letters that come with it");
    same(feed(d, {2, 0, 1, 1, 1, 1, 1, 1}), "", "too many keys at once change nothing");
    same(feed(d, {0, 0, 5}), "key 4 0 0, key e1 0 0", "a short report is read as far as it goes");
    same(feed(d, {0, 0, 0, 0, 0, 0, 0, 0}), "key 5 0 0", "and the last key is let go");
    u8 out[16] = {}, id = 9;
    check(d.lights(5, out, sizeof(out), &id) == 1 && out[0] == 5 && id == 0, "its lights are one byte");
    feed(d, {1, 0, 4});
    std::string s;
    d.let_go([&s](const hid::Change& c) { s += c.a ? "down " : "up "; });
    check(s == "up up ", "letting go lifts every key once");

    check(d.learn(hid::BOOT_MOUSE, sizeof(hid::BOOT_MOUSE)) && std::string(d.name()) == "mouse", "the simple mouse is read from its description");
    same(feed(d, {1, 5, 0xFB}), "move 0 5 -5, button 1 1 0", "it moves first and presses then");
    same(feed(d, {0, 0, 0}), "button 1 0 0", "standing still is not told");

    check(learn(d, GOOD_MOUSE) && d.uses_ids() && d.longest_input() == 7, "a mouse with five buttons, twelve-bit steps and two wheels");
    same(feed(d, {5, 0x18, 0xFF, 0x1F, 0x80, 0xFF, 2}), "move 0 -1 -2047, button 4 1 0, button 5 1 0, wheel 0 -120 240", "every part of it is read from the right bits");
    same(feed(d, {4, 0, 1, 1, 1, 1, 1}), "", "a report with another number is not for it");

    check(learn(d, TABLET) && std::string(d.name()) == "pointer" && d.is_tablet(), "a tablet that tells places");
    same(feed(d, {1, 0xFF, 0x7F, 0, 0, 0xFF}), "place 0 65535 0, button 1 1 0, wheel 0 -120 0", "a place is told between 0 and 65535");
    same(feed(d, {1, 0xFF, 0x7F, 0, 0, 0}), "", "the same place is told once");
    same(feed(d, {0, 0xFF, 0xFF, 0, 0x40, 0}), "place 0 65535 32768, button 1 0 0", "a place outside of the pad is held at its edge");

    check(learn(d, MANY_KEYS) && d.has(hid::Role::Media) && d.longest_input() == 16, "a keyboard with a bit for every key, a list and media keys");
    Bytes all(16, 0);
    all[0] = 1; all[2] = 0xFF;
    same(feed(d, all), "key 4 1 0, key 5 1 0, key 6 1 0, key 7 1 0, key 8 1 0, key 9 1 0, key a 1 0, key b 1 0", "eight letters at once");
    same(feed(d, {2, 4, 0x28, 0, 0, 0, 0}), "key 28 1 0", "a key told in two reports is pressed once");
    all[2] = 0;
    same(feed(d, all), "key 5 0 0, key 6 0 0, key 7 0 0, key 8 0 0, key 9 0 0, key a 0 0, key b 0 0", "and lifted when the last report lets go of it");
    same(feed(d, {2, 0, 0, 0, 0, 0, 0}), "key 4 0 0, key 28 0 0", "which is this one");
    same(feed(d, {3, 0xE9, 0, 0xCD, 0}), "media e9 1 0, media cd 1 0", "louder and play");
    same(feed(d, {3, 0xCD, 0, 0, 0}), "media e9 0 0", "louder let go while play is held");
    check(d.lights(2, out, sizeof(out), &id) == 2 && out[0] == 1 && out[1] == 2 && id == 1, "its lights carry the number of their report");

    check(learn(d, touchpad(5)) && std::string(d.name()) == "touchpad" && d.setting_count() == 2, "a touchpad with five fingers and its settings");
    check(d.setting(0, out, sizeof(out), &id) == 2 && id == 4 && out[0] == 4 && out[1] == 3 && d.setting(1, out, sizeof(out), &id) == 2 && id == 5 && out[1] == 3 && !d.setting(2, out, sizeof(out), &id), "it is told to be a touchpad, with fingers and buttons on");
    same(feed(d, dabs({{0, true, 500, 250}, {1, true, 1000, 500}}, 5, 2)), "finger 100 5000 2500, finger 101 10000 5000, fingers 2 10000 5000", "fingers are told in hundredths of a millimetre");
    same(feed(d, dabs({{0, false, 500, 250}, {1, true, 0, 0, false}}, 5, 2, true)), "button 1 1 0, finger 1 0 0, fingers 1 10000 5000", "a lifted finger is left out and a palm is marked");
    same(feed(d, dabs({{1, false, 0, 0}}, 5, 1)), "button 1 0 0, fingers 0 10000 5000", "the last one leaves");
    same(feed(d, dabs({}, 5, 0)), "", "an empty pad is told once");

    check(learn(d, touchpad(2)), "a touchpad that tells two fingers at a time");
    same(feed(d, dabs({{0, true, 1, 1}, {1, true, 2, 2}}, 2, 5)), "", "nothing is told before all five are known");
    same(feed(d, dabs({{2, true, 3, 3}, {3, true, 4, 4}}, 2, 0)), "", "not after four");
    same(feed(d, dabs({{4, true, 5, 5}, {1, true, 9, 9}}, 2, 0)), "finger 100 10 10, finger 101 20 20, finger 102 30 30, finger 103 40 40, finger 104 50 50, fingers 5 10000 5000", "and then all at once, without the leftover place");
    same(feed(d, dabs({}, 2, 0)), "fingers 0 10000 5000", "a frame without fingers lifts them all");

    for (Bytes b : {Bytes{0x05}, Bytes{0xC0}, Bytes{0xB4}, Bytes{0xFE, 9, 0, 1}, Bytes{0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x00}, Bytes{}, Bytes{0x05, 0x20, 0x09, 0x01, 0xA1, 0x01, 0xC0}})
        expect(!learn(d, b) && !d.control_count(), "hid: a broken or useless description is refused");
    Bytes deep;
    for (u32 i = 0; i < 17; ++i) add(deep, {0xA1, 0x01});
    check(!learn(d, deep) && !learn(d, {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x77, 0xFF, 0xFF, 0xFF, 0xFF, 0x97, 0xFF, 0xFF, 0xFF, 0xFF, 0x81, 0x02}), "bottomless nesting and endless reports are refused");
}

static Bytes pointing(const Bytes& inside) {
    Bytes b = {0x05, 0x01, 0x09, 0x02, 0xA1, 0x01};
    add(b, inside);
    b.push_back(0xC0);
    return b;
}
static const Bytes ONE_BUTTON = {0x05, 0x09, 0x09, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02};

static void edge_tests() {
    static hid::Device d;
    Bytes b = pointing(ONE_BUTTON);
    expect(learn(d, b), "hid: one button is enough");
    add(b, {0xFE, 9, 0, 1});
    expect(!learn(d, b), "hid: a long item that runs over the end is refused");
    b = pointing(ONE_BUTTON);
    add(b, {0xFE, 2, 0, 1, 1});
    expect(learn(d, b), "hid: a long item that fits is skipped");
    for (u32 n : {4u, 5u}) {
        b = pointing(ONE_BUTTON);
        for (u32 i = 0; i < n; ++i) b.push_back(0xA4);
        expect(learn(d, b) == (n == 4), "hid: four values can be put aside, not five");
    }
    Bytes many;
    for (u32 i = 0; i < 60; ++i) add(many, {0x0B, static_cast<u8>(i), 0, 0, 0xFF});
    add(many, {0x75, 0x01, 0x95, 0x3C, 0x81, 0x02});
    add(many, ONE_BUTTON);
    expect(learn(d, pointing(many)), "hid: a long list of names is cut");
    same(feed(d, {0, 0, 0, 0, 0, 0, 0, 0x10}), "button 1 1 0", "what follows a list that is too long stays in its place");

    Bytes numbered;
    for (u32 i = 1; i <= 40; ++i) { add(numbered, {0x85, static_cast<u8>(i)}); add(numbered, {0x05, 0x09, 0x09, static_cast<u8>(i <= 16 ? i : 1), 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02}); }
    expect(learn(d, pointing(numbered)), "hid: too many reports are cut");
    same(feed(d, {16, 1}) + feed(d, {33, 1}), "button 10 1 0", "of forty kinds of report the first 32 are known");

    for (u8 last : {0xFF, 0x00}) {
        b = ONE_BUTTON;
        add(b, {0x75, 0x20, 0x96, last, static_cast<u8>(last ? 0x03 : 0x04), 0x81, 0x03});
        expect(learn(d, pointing(b)) == (last != 0), "hid: a report above the limit is refused");
    }
    Bytes crowd;
    for (u32 i = 0; i < 40; ++i) { add(crowd, {0x85, static_cast<u8>(1 + i % 20)}); add(crowd, {0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02}); }
    expect(learn(d, pointing(crowd)) && d.control_count() == hid::MOST_CONTROLS, "hid: controls are counted");
    Bytes wishes = pointing(ONE_BUTTON);
    add(wishes, {0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01});
    for (u8 i = 1; i < 9; ++i) add(wishes, {0x85, i, 0x09, 0x52, 0x75, 0x08, 0x95, 0x01, 0xB1, 0x02});
    expect(learn(d, wishes) && d.setting_count() == hid::MOST_SETTINGS, "hid: settings are counted");
    expect(learn(d, pointing({0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x25, 0xFF, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02})), "hid: a careless maximum");
    same(feed(d, {0xFF, 0x33}), "place 0 65535 13107", "a maximum of FF after a minimum of zero means 255");
    expect(learn(d, pointing({0x05, 0x01, 0x1A, 0x03, 0x00, 0x2B, 0x05, 0x00, 0x09, 0x00, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02})), "hid: a range with one whole end");
    same(feed(d, {7}), "button 3 1 0, button 4 1 0, button 5 1 0", "a page given at one end of a range counts for both");
    expect(learn(d, pointing({0x05, 0x09, 0x19, 0x03, 0x29, 0x01, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x03, 0x81, 0x02})), "hid: a range that runs backwards");
    same(feed(d, {7}), "button 3 1 0", "only the first of a backwards range is real");
    expect(learn(d, pointing({0x05, 0x01, 0xA9, 0x01, 0x09, 0x38, 0x09, 0x30, 0xA9, 0x00, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06})), "hid: a choice of names");
    same(feed(d, {1, 2}), "move 0 0 2, wheel 0 120 0", "of a choice of names the first one counts");
    expect(learn(d, {0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x05, 0x07, 0x19, 0x04, 0x29, 0x06, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08, 0x95, 0x02, 0x81, 0x00, 0xC0}), "hid: a short list of keys");
    same(feed(d, {2, 3}), "key 6 1 0", "a number behind the last key is no key");
    expect(learn(d, {0x05, 0x0C, 0x09, 0x01, 0xA1, 0x01, 0x19, 0xB0, 0x29, 0xBF, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10, 0x81, 0x02, 0xC0}), "hid: many media keys");
    same(feed(d, {0xFF, 0xFF}), "media b0 1 0, media b1 1 0, media b2 1 0, media b3 1 0, media b4 1 0, media b5 1 0, media b6 1 0, media b7 1 0", "of sixteen media keys at once eight are told");

    expect(learn(d, touchpad(5)), "hid: a touchpad");
    std::vector<Dab> first, second;
    for (u8 i = 0; i < 5; ++i) { first.push_back({i, true, 1, 1}); second.push_back({static_cast<u8>(i + 5), true, 1, 1}); }
    same(feed(d, dabs(first, 5, 99)), "", "a count that cannot be is held at ten");
    const std::string ten = feed(d, dabs(second, 5, 0));
    check(ten.find("fingers a 10000 5000") != std::string::npos, "and ten fingers are told");
    Bytes wide = {0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01};
    for (u32 i = 0; i < 12; ++i)
        add(wide, {0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02, 0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x95, 0x07, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x25, 0x64, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02, 0xC0});
    wide.push_back(0xC0);
    expect(learn(d, wide), "hid: a screen for twelve fingers");
    Bytes hands;
    for (u32 i = 0; i < 12; ++i) add(hands, {1, 100, 50});
    const std::string told = feed(d, hands);
    check(told.find("finger 10a 65535 32767, fingers a ") != std::string::npos && told.find("10b") == std::string::npos, "a screen that sees twelve fingers tells ten");
    Bytes both = touchpad(1);
    add(both, wide);
    check(learn(d, both) && d.has(hid::Role::Touchpad) && !d.has(hid::Role::Touchscreen), "a pad that is also a screen is a pad");
}

struct Put { hid::Event event; u16 code; u32 at, bits; bool relative; i32 low, high; };
static void item(Bytes& b, u8 head, i64 v) {
    const u32 size = v >= -128 && v <= 127 ? 1 : v >= -32768 && v <= 32767 ? 2 : 3;
    const bool names = (head & 0x0C) == 0x08;
    const u32 wide = size == 3 || (!names && !roll(4)) ? 3 : size;
    b.push_back(static_cast<u8>(head | wide));
    for (u32 i = 0; i < (wide == 3 ? 4 : wide); ++i) b.push_back(static_cast<u8>(static_cast<u64>(v) >> (8 * i)));
}

static void model_test() {
    u64 told = 0;
    for (u32 turn = 0; turn < 60000 && !g_failures; ++turn) {
        g_dice = turn * 2654435761u + 1;
        Bytes b;
        std::map<u8, std::vector<Put>> puts;
        std::map<u8, u32> bits;
        const bool ids = roll(2);
        item(b, 0x04, 1); item(b, 0x08, 2); item(b, 0xA0, 1);
        const u32 reports = ids ? 1 + roll(4) : 1;
        std::set<u16> buttons;
        u32 report = 0;
        bool axis[4] = {};
        for (u32 k = 0; k < reports; ++k) {
            if (ids) { report += 1 + roll(50); item(b, 0x84, report); }
            const u8 id = static_cast<u8>(report);
            u32& at = bits[id];
            const bool push = roll(3) == 0;
            for (u32 part = 1 + roll(5); part--;) {
                const u32 kind = roll(6);
                if (kind == 0) {
                    const u32 size = 1 + roll(40), count = roll(4);
                    item(b, 0x74, size); item(b, 0x94, count);
                    if (roll(2)) item(b, 0x08, 0x30);
                    item(b, 0x80, 1 | roll(2) << 1);
                    at += size * count;
                } else if (kind == 1) {
                    item(b, 0x74, 8); item(b, 0x94, 3); item(b, roll(2) ? 0x90 : 0xB0, 2);
                } else if (kind == 2) {
                    const u16 first = static_cast<u16>(1 + roll(12)), count = static_cast<u16>(1 + roll(4));
                    bool fresh = true;
                    for (u16 i = 0; i < count; ++i) fresh = fresh && !buttons.count(first + i);
                    if (!fresh) continue;
                    if (push) b.push_back(0xA4);
                    if (roll(2)) { item(b, 0x24, 1); item(b, 0x14, 0); } else { item(b, 0x14, 0); item(b, 0x24, 1); }
                    const bool late = roll(2);
                    if (!late) item(b, 0x04, 9);
                    if (roll(2)) { item(b, 0x18, first); item(b, 0x28, first + count - 1); }
                    else for (u16 i = 0; i < count; ++i) item(b, 0x08, first + i);
                    if (late) item(b, 0x04, 9);
                    item(b, 0x74, 1); item(b, 0x94, count); item(b, 0x80, 2);
                    if (push) b.push_back(0xB4);
                    item(b, 0x04, 1);
                    for (u16 i = 0; i < count; ++i) { buttons.insert(first + i); puts[id].push_back({hid::Event::Button, static_cast<u16>(first + i), at + i, 1, false, 0, 1}); }
                    at += count;
                } else {
                    const u32 which = roll(4);
                    if (axis[which]) continue;
                    axis[which] = true;
                    const u32 size = 2 + roll(31);
                    const i64 half = 1ll << (size - 1);
                    const i32 low = static_cast<i32>(-half + (roll(2) ? 1 : 0)), high = static_cast<i32>(half - 1);
                    item(b, 0x14, low); item(b, 0x24, high);
                    item(b, 0x74, size); item(b, 0x94, 1);
                    if (which == 3) { b.push_back(0x0B); add(b, {0x38, 0x02, 0x0C, 0x00}); }
                    else item(b, 0x08, which == 2 ? 0x38 : 0x30 + which);
                    item(b, 0x80, 6);
                    puts[id].push_back({which < 2 ? hid::Event::Move : hid::Event::Wheel, static_cast<u16>(which & 1), at, size, true, low, high});
                    at += size;
                }
            }
        }
        b.push_back(0xC0);
        static hid::Device d;
        u32 useful = 0;
        for (auto& [id, list] : puts) useful += static_cast<u32>(list.size());
        const bool ok = learn(d, b);
        if (ok != (useful != 0)) { expect(false, "hid: a random description is understood exactly when it says something"); break; }
        if (!ok) continue;
        std::map<u16, bool> pressed;
        for (u32 round = 0; round < 6; ++round) {
            auto it = bits.begin();
            std::advance(it, roll(static_cast<u32>(bits.size())));
            Bytes r;
            if (ids) r.push_back(it->first);
            const u32 bytes = (it->second + 7) / 8;
            for (u32 i = 0; i < bytes; ++i) r.push_back(static_cast<u8>(roll(3) ? roll(256) : 0));
            const u32 cut = roll(5) ? bytes : roll(bytes + 1);
            r.resize(ids + cut);
            i64 want[4] = {};
            std::map<u16, i32> clicks;
            for (const Put& p : puts[it->first]) {
                if (p.at + p.bits > cut * 8) continue;
                i64 v = 0;
                for (u32 i = 0; i < p.bits; ++i) v |= static_cast<i64>(r[ids + (p.at + i) / 8] >> ((p.at + i) % 8) & 1) << i;
                if (p.event == hid::Event::Button) { if (pressed[p.code] != (v != 0)) clicks[p.code] = static_cast<i32>(v); pressed[p.code] = v; continue; }
                if (v >> (p.bits - 1) & 1) v -= 1ll << p.bits;
                if (p.event == hid::Event::Wheel) v = (v > 1000 ? 1000 : v < -1000 ? -1000 : v) * hid::NOTCH;
                want[(p.event == hid::Event::Wheel ? 2 : 0) + p.code] = v;
            }
            i64 got[4] = {};
            std::map<u16, i32> clicked;
            d.feed(r.data(), static_cast<u32>(r.size()), [&](const hid::Change& c) {
                ++told;
                if (c.event == hid::Event::Move) { got[0] = c.a; got[1] = c.b; }
                else if (c.event == hid::Event::Wheel) { got[2] = c.a; got[3] = c.b; }
                else if (c.event == hid::Event::Button) clicked[c.code] = c.a;
                else expect(false, "hid: only what is described is told");
            });
            for (u32 i = 0; i < 4; ++i) if (got[i] != want[i]) { printf("turn %u axis %u: %ld, not %ld\n", turn, i, (long)got[i], (long)want[i]); expect(false, "hid: every step and wheel is right"); }
            expect(clicks == clicked, "hid: every button is right");
        }
    }
    printf("%lu changes told by random devices\n", static_cast<unsigned long>(told));
    check(told > 100000 && !g_failures, "60,000 random descriptions, with every value at the bits where it was put");
}

static u32 pound(hid::Device& d, u32 rounds) {
    u32 told = 0;
    for (u32 i = 0; i < rounds; ++i) {
        Bytes r(roll(80));
        for (u8& x : r) x = static_cast<u8>(roll(4) ? roll(256) : 0xFF);
        if (!r.empty() && d.uses_ids() && roll(8)) r[0] = d.control(roll(d.control_count())).report;
        u8* exact = static_cast<u8*>(malloc(r.size() + !r.size()));
        for (usize k = 0; k < r.size(); ++k) exact[k] = r[k];
        u32 now = 0;
        d.feed(exact, static_cast<u32>(r.size()), [&](const hid::Change& c) {
            ++now;
            if (c.event == hid::Event::Place) expect(c.a >= 0 && c.a <= 65535 && c.b >= 0 && c.b <= 65535, "hid: a place is always on the pad");
            if (c.event == hid::Event::Finger) expect(c.a >= 0 && c.a <= 65535 && c.b >= 0 && c.b <= 65535, "hid: a finger is always on the pad");
            if (c.event == hid::Event::Fingers) expect(c.code <= hid::MOST_FINGERS && c.a > 0 && c.b > 0, "hid: ten fingers at most, on a pad with a size");
        });
        expect(now <= 256 + 16 * 3 + 8, "hid: one report never tells more than there is");
        told += now;
        free(exact);
    }
    std::set<u32> down;
    d.let_go([&](const hid::Change& c) { expect(!c.a || c.event == hid::Event::Fingers, "hid: letting go presses nothing"); });
    u32 again = 0;
    d.let_go([&](const hid::Change&) { ++again; });
    expect(!again, "hid: letting go twice tells nothing new");
    u8 out[64], id;
    for (u32 i = 0; i < d.setting_count() + 1; ++i) (void)d.setting(i, out, roll(64), &id);
    (void)d.lights(7, out, roll(64), &id);
    (void)d.name();
    (void)d.longest_input();
    return told;
}

static void broken_test(const std::vector<Bytes>& real) {
    static hid::Device d;
    u64 understood = 0, told = 0;
    for (u32 turn = 0; turn < 250000 && !g_failures; ++turn) {
        g_dice = turn * 40503u + 7;
        Bytes b;
        if (turn % 5 == 0) {
            b.resize(roll(200));
            for (u8& x : b) x = static_cast<u8>(roll(256));
        } else {
            b = real[roll(static_cast<u32>(real.size()))];
            for (u32 n = roll(6); n--;) {
                const u32 at = roll(static_cast<u32>(b.size()));
                switch (roll(5)) {
                    case 0: b[at] = static_cast<u8>(roll(256)); break;
                    case 1: b[at] = static_cast<u8>(b[at] ^ 1u << roll(8)); break;
                    case 2: b.erase(b.begin() + at); break;
                    case 3: b.insert(b.begin() + at, static_cast<u8>(roll(256))); break;
                    default: b.resize(at + 1); break;
                }
                if (b.empty()) b.push_back(0);
            }
        }
        if (!learn(d, b)) { expect(!d.control_count() && !d.setting_count(), "hid: a refused description leaves nothing behind"); continue; }
        ++understood;
        told += pound(d, 6);
    }
    printf("%lu of 250000 broken descriptions still made a device, which told %lu things\n", static_cast<unsigned long>(understood), static_cast<unsigned long>(told));
    check(understood > 20000 && told > 100000 && !g_failures, "250,000 random and broken descriptions, each fed with random reports");
}

int main(int argc, char** argv) {
    known_tests();
    edge_tests();
    model_test();
    std::vector<Bytes> real = {Bytes(hid::BOOT_KEYBOARD, hid::BOOT_KEYBOARD + sizeof(hid::BOOT_KEYBOARD)), Bytes(hid::BOOT_MOUSE, hid::BOOT_MOUSE + sizeof(hid::BOOT_MOUSE)), MANY_KEYS, GOOD_MOUSE, TABLET, touchpad(5), touchpad(2)};
    for (int i = 1; i < argc; ++i) {
        FILE* f = fopen(argv[i], "rb");
        if (!f) continue;
        Bytes b(8192);
        b.resize(fread(b.data(), 1, b.size(), f));
        fclose(f);
        static hid::Device d;
        const bool ok = learn(d, b);
        printf("%s: %zu bytes, %s, %u controls, %u settings, reports up to %u bytes\n", argv[i], b.size(), ok ? d.name() : "nothing to use", d.control_count(), d.setting_count(), d.longest_input());
        real.push_back(b);
    }
    broken_test(real);
    if (!g_failures) printf("all hid host tests passed\n");
    return g_failures ? 1 : 0;
}
