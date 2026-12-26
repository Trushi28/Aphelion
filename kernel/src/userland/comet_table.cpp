#include <cosmos/comet.hpp>

namespace comet {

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
    const char wanted[] = "comet";
    char head[sizeof(wanted)];
    char cable[2];
    if (!word(head, sizeof(head)) || !word(cable, sizeof(cable)) || !word(now.address, sizeof(now.address))) return false;
    for (u32 i = 0; i < sizeof(head); ++i)
        if (head[i] != wanted[i]) return false;
    if (cable[0] == '-') now.cable = Cable::NoCard;
    else if (cable[0] == '0') now.cable = Cable::Out;
    else if (cable[0] == '1') now.cable = Cable::In;
    else return false;
    for (const char* a = now.address; *a; ++a)
        if ((*a < '0' || *a > '9') && *a != '.' && *a != '/') return false;
    while (at < length) {
        if (now.count == MOST_FOLK) return false;
        Folk& f = now.folk[now.count];
        switch (text[at++]) {
            case '>': f.doing = Doing::Calling; break;
            case '<': f.doing = Doing::Visited; break;
            case '@': f.doing = Doing::Waiting; break;
            case '~': f.doing = Doing::Posting; break;
            case '?': f.doing = Doing::Asking; break;
            default: return false;
        }
        if (!word(f.name, sizeof(f.name)) || !word(f.place, sizeof(f.place))) return false;
        ++now.count;
    }
    *this = now;
    return true;
}

}
