#include <cosmos/hdacodec.hpp>
#include <stdio.h>
#include <functional>
#include <map>
#include <random>
#include <vector>

using namespace hda::codec;

static int g_failures = 0;

static void expect(bool cond, const char* what) {
    printf("%-76s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}

struct Said {
    u32 node, verb, value;
    bool operator==(const Said&) const = default;
};

struct Model {
    std::map<std::pair<u32, u32>, u32> parameter;
    std::map<u32, std::vector<u32>> list;
    std::map<u32, u32> configuration;
    std::map<u32, bool> wide;
    u32 asked = 0;
    u32 fail_at = ~0u;

    Model(u32 first, u32 count) {
        parameter[{0, PARAMETER_NODES}] = 1u << 16 | 1;
        parameter[{1, PARAMETER_GROUP}] = AUDIO_GROUP;
        parameter[{1, PARAMETER_NODES}] = first << 16 | count;
        parameter[{1, PARAMETER_RATES}] = RATE_48000_16_BIT;
        parameter[{1, PARAMETER_GAIN_OUT}] = 0x00034A4A;
    }

    void add(u32 node, Kind kind, u32 caps, std::vector<u32> from = {}, u32 pin = 0, u32 config = 0) {
        parameter[{node, PARAMETER_WIDGET}] = static_cast<u32>(kind) << 20 | caps | (from.empty() ? 0 : CAP_CONNECTIONS);
        parameter[{node, PARAMETER_PIN}] = pin;
        configuration[node] = config;
        list[node] = std::move(from);
    }

    bool operator()(u32 node, u32 verb, u32 value, u32* out) {
        if (asked++ == fail_at) return false;
        *out = 0;
        if (verb == ASK_CONFIGURATION) *out = configuration[node];
        else if (verb == ASK_PARAMETER && value == PARAMETER_CONNECTIONS) *out = static_cast<u32>(list[node].size()) | (wide[node] ? 0x80u : 0u);
        else if (verb == ASK_PARAMETER) *out = parameter[{node, value}];
        else if (verb == ASK_CONNECTIONS) {
            const u32 each = wide[node] ? 2 : 4, bits = wide[node] ? 16 : 8;
            for (u32 i = 0; i < each && value + i < list[node].size(); ++i) *out |= list[node][value + i] << i * bits;
        }
        return true;
    }
};

static constexpr u32 LINE_OUT = 0x01014010, HEADPHONES = 0x02211020, SPEAKER = 0x90170110, MICROPHONE = 0x01A19030, LINE_IN = 0x01813040, NOTHING = 0x411111F0;

static bool chain(const Graph& g, const Way& way) {
    if (way.length < 2 || way.length > DEEPEST) return false;
    for (u32 i = 0; i < way.length; ++i) {
        if (!g.has(way.node[i])) return false;
        if (i + 1 < way.length && (way.pick[i] >= g.at(way.node[i]).connections || g.at(way.node[i]).from[way.pick[i]] != way.node[i + 1])) return false;
    }
    return true;
}

static std::vector<Said> prepared(const Graph& g, const Way& way, u32 stream) {
    std::vector<Said> said;
    (void)prepare([&](u32 node, u32 verb, u32 value) { said.push_back({node, verb, value}); return true; }, g, way, stream, FORMAT_48000_16_STEREO);
    return said;
}

static bool has(const std::vector<Said>& said, Said what) {
    for (const Said& s : said)
        if (s == what) return true;
    return false;
}

static void simple() {
    Model m(2, 4);
    m.add(2, Kind::Output, CAP_GAIN_OUT);
    m.add(3, Kind::Pin, 0, {2}, PIN_CAN_OUT, LINE_OUT);
    m.add(4, Kind::Input, CAP_GAIN_IN, {5});
    m.add(5, Kind::Pin, 0, {}, PIN_CAN_IN, LINE_IN);
    Graph g;
    Way out[MOST_WAYS], in;
    expect(explore(std::ref(m), &g) && g.group == 1 && g.first == 2 && g.count == 4, "a small codec is read");
    expect(ways_out(g, out) == 1 && out[0].length == 2 && out[0].node[0] == 3 && out[0].node[1] == 2, "its line out reaches its converter");
    expect(way_in(g, &in) && in.length == 2 && in.node[0] == 4 && in.node[1] == 5, "its input converter reaches the line in");
    const std::vector<Said> said = prepared(g, out[0], 3);
    expect(has(said, {2, TELL_STREAM, 0x30}) && has(said, {2, TELL_FORMAT, 0x11}) && has(said, {3, TELL_PIN, 0x40}) && has(said, {2, TELL_GAIN, 0xB04A}), "playing sets the stream, the format, the pin and an even volume");
    const std::vector<Said> ears = prepared(g, in, 1);
    expect(has(ears, {4, TELL_STREAM, 0x10}) && has(ears, {5, TELL_PIN, 0x20}) && !has(ears, {5, TELL_PIN, 0x40}), "recording turns the pin into an input");
    u32 calls = 0;
    expect(!prepare([&](u32, u32, u32) { return ++calls < 3; }, g, out[0], 1, 0x11) && calls == 3, "a codec that stops answering stops the set-up");
    const u32 needed = m.asked;
    bool all = true;
    for (u32 i = 0; i < needed; ++i) {
        m.asked = 0;
        m.fail_at = i;
        all = !explore(std::ref(m), &g) && all;
    }
    expect(all, "a codec that goes silent at any question is refused");
}

static void laptop() {
    Model m(0x10, 14);
    m.add(0x10, Kind::Output, CAP_POWER);
    m.add(0x11, Kind::Output, CAP_DIGITAL);
    m.add(0x12, Kind::Mixer, CAP_GAIN_IN, {0x11, 0x10, 0x16});
    m.add(0x13, Kind::Pin, CAP_GAIN_OUT, {0x11, 0x12}, PIN_CAN_OUT | PIN_HAS_AMPLIFIER, SPEAKER);
    m.add(0x14, Kind::Pin, 0, {0x12}, PIN_CAN_OUT, HEADPHONES);
    m.add(0x15, Kind::Pin, 0, {0x10}, PIN_CAN_OUT, NOTHING);
    m.add(0x16, Kind::Mixer, CAP_GAIN_IN, {0x12, 0x17});
    m.add(0x17, Kind::Pin, 0, {}, PIN_CAN_IN | PIN_CAN_VREF_80, MICROPHONE);
    m.add(0x18, Kind::Pin, 0, {}, PIN_CAN_IN, LINE_IN);
    m.add(0x19, Kind::Selector, 0, {0x18, 0x17});
    m.add(0x1A, Kind::Input, CAP_GAIN_IN, {0x19});
    m.add(0x1B, Kind::Pin, CAP_DIGITAL, {0x11}, PIN_CAN_OUT, LINE_OUT);
    m.add(0x1C, Kind::Beep, 0);
    m.add(0x1D, Kind::Vendor, 0);
    m.parameter[{0x13, PARAMETER_GAIN_OUT}] = 0x7F7F;
    Graph g;
    Way out[MOST_WAYS], in;
    expect(explore(std::ref(m), &g), "a laptop-like codec is read");
    const u32 n = ways_out(g, out);
    expect(n == 2 && out[0].node[0] == 0x13 && out[1].node[0] == 0x14, "speaker and headphones play; digital and unconnected pins do not");
    expect(n == 2 && chain(g, out[0]) && out[0].length == 3 && out[0].node[2] == 0x10 && out[0].pick[0] == 1 && out[0].pick[1] == 1, "the way goes through a mixer, past a digital converter");
    const std::vector<Said> said = prepared(g, out[0], 1);
    expect(has(said, {0x13, TELL_CONNECTION, 1}) && !has(said, {0x12, TELL_CONNECTION, 1}) && has(said, {0x12, TELL_GAIN, 0x7100}), "a pin chooses its source and a mixer opens that input");
    expect(has(said, {0x13, TELL_AMPLIFIER_POWER, 2}) && has(said, {0x10, TELL_POWER, 0}), "the speaker amplifier and the converter are powered");
    expect(has(prepared(g, out[1], 1), {0x14, TELL_PIN, 0xC0}), "headphones get their own amplifier");
    expect(way_in(g, &in) && chain(g, in) && in.node[in.length - 1] == 0x17 && in.pick[1] == 1, "the microphone is preferred to the line in");
    expect(has(prepared(g, in, 1), {0x17, TELL_PIN, 0x24}), "the microphone gets its supply voltage");
}

static void particular() {
    Graph g;
    Way out[MOST_WAYS], in;
    Model modem(2, 2);
    modem.parameter[{0, PARAMETER_NODES}] = 1u << 16 | 2;
    modem.parameter[{1, PARAMETER_GROUP}] = 2;
    modem.parameter[{2, PARAMETER_GROUP}] = AUDIO_GROUP;
    modem.parameter[{2, PARAMETER_NODES}] = 0x10u << 16 | 3;
    modem.parameter[{2, PARAMETER_RATES}] = RATE_48000_16_BIT;
    expect(explore(std::ref(modem), &g) && g.group == 2 && g.first == 0x10 && g.count == 3, "a modem in front of the audio group is passed over");
    Model far(0xF0, 0x20);
    expect(!explore(std::ref(far), &g), "widgets numbered past the last possible node are refused");
    Model m(2, 6);
    m.add(2, Kind::Output, CAP_GAIN_OUT | CAP_OWN_GAIN);
    m.parameter[{2, PARAMETER_GAIN_OUT}] = 0x0002054A;
    m.add(3, Kind::Pin, 0, {2}, PIN_CAN_IN, SPEAKER);
    m.add(4, Kind::Pin, 0, {2}, PIN_CAN_OUT, LINE_OUT);
    m.add(5, Kind::Input, 0, {6, 7});
    m.add(6, Kind::Pin, 0, {}, PIN_CAN_OUT, MICROPHONE);
    m.add(7, Kind::Pin, 0, {}, PIN_CAN_IN | PIN_HAS_AMPLIFIER, MICROPHONE);
    expect(explore(std::ref(m), &g) && ways_out(g, out) == 1 && out[0].node[0] == 4, "a pin that cannot play is not a speaker, whatever it is called");
    expect(way_in(g, &in) && in.node[1] == 7, "a pin that cannot listen is not a microphone");
    expect(has(prepared(g, out[0], 1), {2, TELL_GAIN, 0xB005}), "an even volume beyond the last step becomes the last step");
    const std::vector<Said> said = prepared(g, in, 1);
    expect(has(said, {7, TELL_PIN, 0x20}) && !has(said, {7, TELL_AMPLIFIER_POWER, 2}), "a microphone without a supply is not given one, nor is its amplifier woken");
}

static void lists() {
    Model m(2, 40);
    m.add(2, Kind::Mixer, 0, {3, 0x80 | 7, 20, 0x80 | 10});
    m.add(3, Kind::Mixer, 0, {5, 6, 300});
    m.wide[3] = true;
    m.add(4, Kind::Mixer, 0, {2, 0x80 | 41});
    m.add(5, Kind::Mixer, 0, {0x80 | 9});
    Graph g;
    expect(explore(std::ref(m), &g), "a codec with ranges in its lists is read");
    const Widget& w = g.at(2);
    expect(w.connections == 7 && w.from[0] == 3 && w.from[4] == 7 && w.from[5] == 20 && w.from[6] == 10, "a range is filled in; a backward range is one node");
    expect(g.at(3).connections == 2 && g.at(3).from[1] == 6, "wide entries are read; nodes that cannot exist are left out");
    expect(g.at(4).connections == MOST_CONNECTIONS, "a list longer than the table is cut");
    expect(g.at(5).connections == 1 && g.at(5).from[0] == 9, "a range with nothing before it is one node");
}

static void hostile() {
    Model loop(2, 100);
    for (u32 n = 2; n < 102; ++n) {
        std::vector<u32> all;
        for (u32 k = 0; k < 32; ++k) all.push_back(2 + (n + k * 3) % 100);
        loop.add(n, n == 2 ? Kind::Pin : Kind::Mixer, 0, all, PIN_CAN_OUT, LINE_OUT);
    }
    Graph g;
    Way out[MOST_WAYS], in;
    expect(explore(std::ref(loop), &g) && ways_out(g, out) == 0 && !way_in(g, &in), "a hundred mixers feeding one another end without a way");
    Model line(2, 12);
    line.add(2, Kind::Pin, 0, {3}, PIN_CAN_OUT, LINE_OUT);
    for (u32 n = 3; n < 13; ++n) line.add(n, Kind::Mixer, 0, {n + 1});
    line.add(9, Kind::Output, 0);
    expect(explore(std::ref(line), &g) && ways_out(g, out) == 1 && out[0].length == DEEPEST && chain(g, out[0]), "the longest allowed way is found");
    line.add(9, Kind::Mixer, 0, {10});
    line.add(10, Kind::Output, 0);
    expect(explore(std::ref(line), &g) && ways_out(g, out) == 0, "a longer way is refused");
    Model slow(2, 2);
    slow.add(2, Kind::Output, 0);
    slow.add(3, Kind::Pin, 0, {2}, PIN_CAN_OUT, LINE_OUT);
    slow.parameter[{2, PARAMETER_RATES}] = 1u << 5 | 1u << 17;
    expect(explore(std::ref(slow), &g) && ways_out(g, out) == 0, "a converter without 48,000 samples a second is not used");
    std::mt19937 random(8);
    bool sound = true;
    u32 found = 0;
    for (u32 round = 0; round < 20000; ++round) {
        const u32 style = round % 3;
        auto ask = [&](u32 node, u32 verb, u32 value, u32* answer) {
            *answer = random();
            if (style == 0) return true;
            if (verb == ASK_PARAMETER && value == PARAMETER_GROUP) *answer = AUDIO_GROUP;
            if (verb == ASK_PARAMETER && value == PARAMETER_NODES) *answer = node ? 2u << 16 | (random() & 0xFF) : 1u << 16 | 1;
            if (verb == ASK_PARAMETER && value == PARAMETER_WIDGET) *answer = (random() % 5) << 20 | CAP_CONNECTIONS | (random() & 0x40E);
            if (style == 2 && verb == ASK_PARAMETER && value == PARAMETER_CONNECTIONS) *answer = random() % 6;
            return true;
        };
        if (!explore(ask, &g)) continue;
        const u32 n = ways_out(g, out);
        for (u32 i = 0; i < n; ++i) {
            sound = chain(g, out[i]) && !prepared(g, out[i], 1).empty() && sound;
            ++found;
        }
        if (way_in(g, &in)) sound = chain(g, in) && !prepared(g, in, 1).empty() && sound;
    }
    expect(sound && found > 1000, "20,000 codecs with random answers give only real ways");
}

int main() {
    simple();
    laptop();
    particular();
    lists();
    hostile();
    printf(g_failures ? "hda: %d FAILED\n" : "hda: all ok\n", g_failures);
    return g_failures != 0;
}
