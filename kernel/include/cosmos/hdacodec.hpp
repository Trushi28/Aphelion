#pragma once
#include <cosmos/types.hpp>

namespace hda::codec {

constexpr u32 MOST_WIDGETS = 128;
constexpr u32 MOST_CONNECTIONS = 32;
constexpr u32 DEEPEST = 8;
constexpr u32 MOST_WAYS = 4;

constexpr u32 ASK_PARAMETER = 0xF00;
constexpr u32 ASK_CONNECTIONS = 0xF02;
constexpr u32 ASK_CONFIGURATION = 0xF1C;
constexpr u32 TELL_CONNECTION = 0x701;
constexpr u32 TELL_POWER = 0x705;
constexpr u32 TELL_STREAM = 0x706;
constexpr u32 TELL_PIN = 0x707;
constexpr u32 TELL_AMPLIFIER_POWER = 0x70C;
constexpr u32 TELL_FORMAT = 0x2;
constexpr u32 TELL_GAIN = 0x3;

constexpr u32 PARAMETER_NODES = 0x04;
constexpr u32 PARAMETER_GROUP = 0x05;
constexpr u32 PARAMETER_WIDGET = 0x09;
constexpr u32 PARAMETER_RATES = 0x0A;
constexpr u32 PARAMETER_PIN = 0x0C;
constexpr u32 PARAMETER_GAIN_IN = 0x0D;
constexpr u32 PARAMETER_CONNECTIONS = 0x0E;
constexpr u32 PARAMETER_GAIN_OUT = 0x12;

constexpr u32 AUDIO_GROUP = 1;
constexpr u32 RATE_48000_16_BIT = 1u << 6 | 1u << 17;
constexpr u16 FORMAT_48000_16_STEREO = 0x0011;

constexpr u32 CAP_GAIN_IN = 1u << 1;
constexpr u32 CAP_GAIN_OUT = 1u << 2;
constexpr u32 CAP_OWN_GAIN = 1u << 3;
constexpr u32 CAP_CONNECTIONS = 1u << 8;
constexpr u32 CAP_DIGITAL = 1u << 9;
constexpr u32 CAP_POWER = 1u << 10;

constexpr u32 PIN_CAN_OUT = 1u << 4;
constexpr u32 PIN_CAN_IN = 1u << 5;
constexpr u32 PIN_CAN_VREF_80 = 1u << 12;
constexpr u32 PIN_HAS_AMPLIFIER = 1u << 16;

enum class Kind : u8 { Output = 0, Input = 1, Mixer = 2, Selector = 3, Pin = 4, Power = 5, Volume = 6, Beep = 7, Vendor = 15 };
enum class Device : u8 { LineOut = 0, Speaker = 1, Headphones = 2, LineIn = 8, Aux = 9, Microphone = 10 };

struct Widget {
    u32 caps;
    u32 pin;
    u32 configuration;
    u32 gain_in;
    u32 gain_out;
    u32 rates;
    u8 connections;
    u8 from[MOST_CONNECTIONS];

    constexpr Kind kind() const { return static_cast<Kind>(caps >> 20 & 15); }
    constexpr bool digital() const { return (caps & CAP_DIGITAL) != 0; }
    constexpr Device device() const { return static_cast<Device>(configuration >> 20 & 15); }
    constexpr bool wired() const { return configuration >> 30 != 1; }
};

struct Graph {
    u8 group;
    u8 first;
    u8 count;
    Widget widget[MOST_WIDGETS];

    bool has(u32 node) const { return node >= first && node < static_cast<u32>(first) + count; }
    const Widget& at(u32 node) const { return widget[node - first]; }
};

struct Way {
    u8 length;
    u8 node[DEEPEST];
    u8 pick[DEEPEST];
};

template <class Ask>
bool read_connections(Ask& ask, u32 node, Widget& w) {
    u32 answer = 0;
    if (!ask(node, ASK_PARAMETER, PARAMETER_CONNECTIONS, &answer)) return false;
    const bool wide = (answer & 0x80) != 0;
    const u32 entries = answer & 0x7F, each = wide ? 2 : 4, bits = wide ? 16 : 8;
    u32 last = 0;
    for (u32 i = 0; i < entries; ++i) {
        if (i % each == 0 && !ask(node, ASK_CONNECTIONS, i, &answer)) return false;
        const u32 entry = answer >> i % each * bits & (wide ? 0xFFFFu : 0xFFu);
        const bool range = (entry >> (bits - 1)) != 0;
        const u32 to = entry & ((1u << (bits - 1)) - 1);
        if (to > 0xFF) continue;
        for (u32 n = range && i && last && last < to ? last + 1 : to; n <= to && w.connections < MOST_CONNECTIONS; ++n) w.from[w.connections++] = static_cast<u8>(n);
        last = to;
    }
    return true;
}

template <class Ask>
bool explore(Ask ask, Graph* out) {
    u32 answer = 0;
    *out = Graph{};
    if (!ask(0, ASK_PARAMETER, PARAMETER_NODES, &answer)) return false;
    const u32 first_group = answer >> 16 & 0xFF, groups = answer & 0xFF;
    for (u32 g = first_group; g < first_group + groups && g < 0x80; ++g) {
        if (g == 0 || !ask(g, ASK_PARAMETER, PARAMETER_GROUP, &answer) || (answer & 0xFF) != AUDIO_GROUP) continue;
        u32 gain_in = 0, gain_out = 0, rates = 0;
        if (!ask(g, ASK_PARAMETER, PARAMETER_NODES, &answer) || !ask(g, ASK_PARAMETER, PARAMETER_GAIN_IN, &gain_in) || !ask(g, ASK_PARAMETER, PARAMETER_GAIN_OUT, &gain_out) || !ask(g, ASK_PARAMETER, PARAMETER_RATES, &rates)) return false;
        const u32 first = answer >> 16 & 0xFF, count = answer & 0xFF;
        if (first == 0 || count == 0 || first + count > 0x100) continue;
        out->group = static_cast<u8>(g);
        out->first = static_cast<u8>(first);
        out->count = static_cast<u8>(count < MOST_WIDGETS ? count : MOST_WIDGETS);
        for (u32 i = 0; i < out->count; ++i) {
            const u32 node = first + i;
            Widget& w = out->widget[i];
            if (!ask(node, ASK_PARAMETER, PARAMETER_WIDGET, &w.caps)) return false;
            w.gain_in = gain_in;
            w.gain_out = gain_out;
            w.rates = rates;
            if ((w.caps & CAP_OWN_GAIN) && (w.caps & CAP_GAIN_IN) && !ask(node, ASK_PARAMETER, PARAMETER_GAIN_IN, &w.gain_in)) return false;
            if ((w.caps & CAP_OWN_GAIN) && (w.caps & CAP_GAIN_OUT) && !ask(node, ASK_PARAMETER, PARAMETER_GAIN_OUT, &w.gain_out)) return false;
            if (w.kind() == Kind::Pin && (!ask(node, ASK_PARAMETER, PARAMETER_PIN, &w.pin) || !ask(node, ASK_CONFIGURATION, 0, &w.configuration))) return false;
            if (w.kind() == Kind::Output || w.kind() == Kind::Input) {
                if (!ask(node, ASK_PARAMETER, PARAMETER_RATES, &answer)) return false;
                if (answer) w.rates = answer;
            }
            if ((w.caps & CAP_CONNECTIONS) && !read_connections(ask, node, w)) return false;
        }
        return true;
    }
    return false;
}

constexpr bool converts(const Widget& w) { return !w.digital() && (w.rates & RATE_48000_16_BIT) == RATE_48000_16_BIT; }

inline bool way_from(const Graph& g, u32 start, Kind goal, bool (*good)(const Widget&), Way* way) {
    *way = Way{};
    if (!g.has(start)) return false;
    u8 queue[MOST_WIDGETS] = {};
    u8 parent[MOST_WIDGETS] = {};
    u8 pick[MOST_WIDGETS] = {};
    u8 depth[MOST_WIDGETS] = {};
    u32 head = 0, tail = 0;
    queue[tail++] = static_cast<u8>(start - g.first);
    depth[start - g.first] = 1;
    while (head < tail) {
        const u32 here = queue[head++];
        const Widget& w = g.widget[here];
        if (depth[here] > 1 && w.kind() == goal && good(w)) {
            way->length = depth[here];
            for (u32 i = way->length, at = here, chosen = 0; i-- > 0; chosen = pick[at], at = parent[at]) {
                way->node[i] = static_cast<u8>(g.first + at);
                way->pick[i] = static_cast<u8>(chosen);
            }
            return true;
        }
        if ((depth[here] > 1 && w.kind() != Kind::Mixer && w.kind() != Kind::Selector) || depth[here] == DEEPEST) continue;
        for (u32 i = 0; i < w.connections; ++i) {
            if (!g.has(w.from[i])) continue;
            const u32 next = w.from[i] - g.first;
            if (depth[next]) continue;
            depth[next] = static_cast<u8>(depth[here] + 1);
            parent[next] = static_cast<u8>(here);
            pick[next] = static_cast<u8>(i);
            queue[tail++] = static_cast<u8>(next);
        }
    }
    return false;
}

constexpr bool speaks(const Widget& w) {
    return w.kind() == Kind::Pin && !w.digital() && w.wired() && (w.pin & PIN_CAN_OUT) && (w.device() == Device::LineOut || w.device() == Device::Speaker || w.device() == Device::Headphones);
}

constexpr bool hears(const Widget& w) {
    return w.kind() == Kind::Pin && !w.digital() && w.wired() && (w.pin & PIN_CAN_IN) && (w.device() == Device::LineIn || w.device() == Device::Microphone || w.device() == Device::Aux);
}

inline u32 ways_out(const Graph& g, Way* ways) {
    u32 n = 0;
    for (u32 node = g.first; node < static_cast<u32>(g.first) + g.count && n < MOST_WAYS; ++node)
        if (speaks(g.at(node)) && way_from(g, node, Kind::Output, [](const Widget& w) { return converts(w); }, &ways[n])) ++n;
    return n;
}

inline bool way_in(const Graph& g, Way* way) {
    for (u32 pass = 0; pass < 2; ++pass) {
        for (u32 node = g.first; node < static_cast<u32>(g.first) + g.count; ++node) {
            const Widget& w = g.at(node);
            if (w.kind() != Kind::Input || !converts(w)) continue;
            const auto good = pass == 0 ? +[](const Widget& p) { return hears(p) && p.device() == Device::Microphone; } : +[](const Widget& p) { return hears(p); };
            if (way_from(g, node, Kind::Pin, good, way)) return true;
        }
    }
    return false;
}

constexpr u32 even_gain(u32 caps) {
    const u32 zero = caps & 0x7F, steps = caps >> 8 & 0x7F;
    return zero < steps ? zero : steps;
}

template <class Tell>
bool prepare(Tell tell, const Graph& g, const Way& way, u32 stream, u16 format) {
    if (!tell(g.group, TELL_POWER, 0)) return false;
    for (u32 i = 0; i < way.length; ++i) {
        const u32 node = way.node[i];
        const Widget& w = g.at(node);
        if ((w.caps & CAP_POWER) && !tell(node, TELL_POWER, 0)) return false;
        const bool goes_on = i + 1 < way.length;
        if (goes_on && w.connections > 1 && w.kind() != Kind::Mixer && !tell(node, TELL_CONNECTION, way.pick[i])) return false;
        if ((w.caps & CAP_GAIN_OUT) && !tell(node, TELL_GAIN, 0xB000 | even_gain(w.gain_out))) return false;
        if (goes_on && way.pick[i] < 16 && (w.caps & CAP_GAIN_IN) && !tell(node, TELL_GAIN, 0x7000 | static_cast<u32>(way.pick[i]) << 8 | even_gain(w.gain_in))) return false;
        if (w.kind() == Kind::Output || w.kind() == Kind::Input) {
            if (!tell(node, TELL_FORMAT, format) || !tell(node, TELL_STREAM, stream << 4)) return false;
        }
        if (w.kind() != Kind::Pin) continue;
        const bool out = i == 0;
        const u32 control = out ? 0x40u | (w.device() == Device::Headphones ? 0x80u : 0u) : 0x20u | (w.device() == Device::Microphone && (w.pin & PIN_CAN_VREF_80) ? 4u : 0u);
        if (!tell(node, TELL_PIN, control)) return false;
        if (out && (w.pin & PIN_HAS_AMPLIFIER) && !tell(node, TELL_AMPLIFIER_POWER, 2)) return false;
    }
    return true;
}

}
