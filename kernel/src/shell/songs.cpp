#include <cosmos/songs.hpp>

namespace songs {

using errands::Kind;

bool play(const char* folder, const char* name) { return errands::begin(Kind::Song, folder, 1, &name); }
bool record(const char* folder, const char* name) { return errands::begin(Kind::Recording, folder, 1, &name); }

void look(Sound* out) {
    *out = Sound{};
    out->there = chorus::running();
    chorus::look(&out->now);
    out->recording = errands::going(Kind::Recording, nullptr, 0) != 0;
    (void)errands::going(Kind::Song, out->line, sizeof(out->line));
}

}
