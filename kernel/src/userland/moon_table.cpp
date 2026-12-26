#include <cosmos/moons.hpp>
#include <cosmos/mem.hpp>

namespace moons {

namespace {

constexpr const char* NAMES[] = {"new", "waxing", "full", "eclipsed", "fallen"};
constexpr const char* SIGNS[] = {"\xE2\x97\x8B", "\xE2\x97\x90", "\xE2\x97\x8F", "\xE2\x97\x91", "\xC3\x97"};
constexpr char LETTERS[] = {'n', 'w', 'f', 'e', 'x'};

bool equal(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

u32 whole_signs(const char* text, u32 n) {
    u32 lead = n;
    while (lead && (static_cast<u8>(text[lead - 1]) & 0xC0) == 0x80) --lead;
    if (!lead) return n;
    const u8 c = static_cast<u8>(text[--lead]);
    const u32 size = c < 0xC0 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    return lead + size > n ? lead : n;
}

bool field(const char* text, u32 length, u32* at, char* out, u32 cap) {
    u32 n = 0;
    bool cut = false;
    while (*at < length && text[*at] != '\t') {
        const u8 c = static_cast<u8>(text[(*at)++]);
        if (n + 1 < cap) out[n++] = c < 0x20 || c == 0x7F ? ' ' : static_cast<char>(c);
        else if (cap <= NAME_BYTES) return false;
        else cut = true;
    }
    if (cut) n = whole_signs(out, n);
    out[n] = 0;
    if (*at < length) ++*at;
    return true;
}

}

const char* phase_name(Phase p) { return NAMES[static_cast<u32>(p)]; }
const char* phase_sign(Phase p) { return SIGNS[static_cast<u32>(p)]; }

const Row* Table::find(const char* name) const {
    for (u32 i = 0; i < count; ++i) {
        if (equal(row[i].name, name)) return &row[i];
    }
    return nullptr;
}

bool Table::hear(const char* text, u32 length) {
    char word[8];
    char name[NAME_BYTES];
    u32 at = 0;
    if (!field(text, length, &at, word, sizeof(word)) || !field(text, length, &at, name, sizeof(name)) || !name[0]) return false;
    Row* r = const_cast<Row*>(find(name));
    if (equal(word, "gone")) {
        if (r) *r = row[--count];
        return r != nullptr;
    }
    if (!equal(word, "moon")) return false;
    char letter[2];
    if (!field(text, length, &at, letter, sizeof(letter))) return false;
    u32 phase = 0;
    while (phase < sizeof(LETTERS) && LETTERS[phase] != letter[0]) ++phase;
    if (phase == sizeof(LETTERS)) return false;
    if (!r) {
        if (count == MOST) return false;
        r = &row[count++];
        mem::copy(r->name, name, sizeof(name));
    }
    r->phase = static_cast<Phase>(phase);
    (void)field(text, length, &at, r->why, sizeof(r->why));
    return true;
}

}
