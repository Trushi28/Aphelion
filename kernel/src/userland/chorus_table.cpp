#include <cosmos/chorus.hpp>

namespace chorus {

bool State::hear(const char* text, u32 length) {
    State now;
    u32 at = 0;
    const auto word = [&](char* out, u32 cap) {
        u32 n = 0;
        while (at < length && text[at] != '\t') {
            const u8 c = static_cast<u8>(text[at++]);
            if (n + 1 == cap) return false;
            out[n++] = c < 0x20 || c == 0x7F ? ' ' : static_cast<char>(c);
        }
        out[n] = 0;
        if (at == length) return false;
        ++at;
        return true;
    };
    char head[6];
    char step[4];
    char bars_text[BARS + 1];
    const char* const wanted = "sound";
    if (!word(head, sizeof(head)) || !word(step, sizeof(step)) || !word(bars_text, sizeof(bars_text))) return false;
    for (u32 i = 0; i < sizeof(head); ++i)
        if (head[i] != wanted[i]) return false;
    u32 value = 0;
    if (!step[0]) return false;
    for (const char* s = step; *s; ++s) {
        if (*s < '0' || *s > '9') return false;
        value = value * 10 + static_cast<u32>(*s - '0');
    }
    if (value > LOUDEST) return false;
    now.loudness = static_cast<u8>(value);
    for (const char* s = bars_text; *s; ++s) {
        if (*s < '0' || *s > '0' + HIGHEST) return false;
        now.bar[now.bars++] = static_cast<u8>(*s - '0');
    }
    while (at < length) {
        if (now.voices == MOST_VOICES) return false;
        Voice& v = now.voice[now.voices];
        const char sign = text[at++];
        if (sign == '+') v.doing = Doing::Singing;
        else if (sign == '=') v.doing = Doing::Paused;
        else if (sign == '*') v.doing = Doing::Listening;
        else return false;
        if (!word(v.name, sizeof(v.name))) return false;
        ++now.voices;
    }
    *this = now;
    return true;
}

}
