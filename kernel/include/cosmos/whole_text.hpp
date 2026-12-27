#pragma once
#include <cosmos/types.hpp>

namespace whole_text {

constexpr u32 LONGEST = 64;

constexpr u32 cut_letter(const char* s, u32 n) {
    for (u32 back = 1; back <= 3 && back <= n; ++back) {
        const u8 c = static_cast<u8>(s[n - back]);
        if ((c & 0xC0) == 0x80) continue;
        const u32 long_ = c >= 0xF0 && c < 0xF8 ? 4 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xC0 && c < 0xE0 ? 2 : 1;
        return long_ > back ? back : 0;
    }
    return 0;
}

constexpr bool finished(const char* s, u32 n) {
    if (n < 2) return false;
    u32 i = 2;
    switch (s[1]) {
        case '[':
            while (i < n && (s[i] < 0x40 || s[i] > 0x7E)) ++i;
            return i < n;
        case ']': case 'P': case '_': case '^': case 'X':
            while (i < n && s[i] != 0x07 && !(s[i] == '\\' && s[i - 1] == 0x1B)) ++i;
            return i < n;
        default:
            for (i = 1; i < n && s[i] >= 0x20 && s[i] <= 0x2F; ++i) {}
            return i < n;
    }
}

/* How many bytes at the end belong to a control sequence or a letter that is not complete. */
constexpr u32 cut_off(const char* s, u32 n) {
    u32 cut = cut_letter(s, n);
    for (u32 back = 1; back <= LONGEST && back <= n; ++back)
        if (s[n - back] == 0x1B && !finished(s + n - back, back)) cut = back;
    return cut;
}

}
