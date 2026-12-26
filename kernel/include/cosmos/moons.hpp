#pragma once
#include <cosmos/types.hpp>

namespace moons {

constexpr u32 MOST = 32;
constexpr u32 NAME_BYTES = 64;
constexpr u32 WHY_BYTES = 192;

enum class Phase : u8 { New, Waxing, Full, Eclipsed, Fallen };

struct Row {
    char name[NAME_BYTES];
    char why[WHY_BYTES];
    Phase phase;
};

struct Table {
    Row row[MOST];
    u32 count;

    const Row* find(const char* name) const;
    bool hear(const char* text, u32 length);
};

const char* phase_name(Phase p);
const char* phase_sign(Phase p);

bool spawn();
bool running();
u64 news();
bool look(const char* name, Row* out);
u32 list(Row* out, u32 most);
bool tell(const char* word, const char* name);
void settle();

}
