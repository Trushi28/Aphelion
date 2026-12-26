#pragma once
#include <cosmos/chorus.hpp>
#include <cosmos/errands.hpp>

namespace songs {

struct Sound {
    chorus::State now;
    bool there;
    bool recording;
    char line[errands::LINE_BYTES];
};

bool play(const char* folder, const char* name);
bool record(const char* folder, const char* name);
void look(Sound* out);

}
