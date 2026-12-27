#include <cosmos/helm_rows.hpp>
#include <cosmos/civil.hpp>

namespace helm::rows {

namespace {

char lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

bool same_nocase(const char* a, const char* b) {
    while (*a && lower(*a) == lower(*b)) { ++a; ++b; }
    return *a == *b;
}

}

bool parse_value(Kind kind, const char* s, u64* out) {
    if (kind == Kind::Int) {
        bool neg = false;
        if (*s == '-' || *s == '+') { neg = *s == '-'; ++s; }
        if (!*s) return false;
        u64 v = 0;
        for (; *s; ++s) {
            if (*s < '0' || *s > '9') return false;
            u64 d = static_cast<u64>(*s - '0');
            if (v > (0x7FFFFFFFFFFFFFFFull - d) / 10) return false;
            v = v * 10 + d;
        }
        *out = neg ? 0 - v : v;
        return true;
    }
    if (kind == Kind::Size) {
        if (*s < '0' || *s > '9') return false;
        u64 v = 0;
        while (*s >= '0' && *s <= '9') {
            u64 d = static_cast<u64>(*s - '0');
            if (v > (~0ull - d) / 10) return false;
            v = v * 10 + d;
            ++s;
        }
        u32 shift = 0;
        if (*s) {
            static const char* names[][3] = {{"b", "", ""}, {"k", "kb", "kib"}, {"m", "mb", "mib"}, {"g", "gb", "gib"}, {"t", "tb", "tib"}};
            bool found = false;
            for (u32 i = 0; i < 5 && !found; ++i)
                for (u32 k = 0; k < 3; ++k)
                    if (names[i][k][0] && same_nocase(s, names[i][k])) { shift = i * 10; found = true; break; }
            if (!found) return false;
        }
        if (shift && v > (~0ull >> shift)) return false;
        *out = v << shift;
        return true;
    }
    if (kind == Kind::Flag) {
        static const char* yes[] = {"yes", "true", "on", "1"};
        static const char* no[] = {"no", "false", "off", "0"};
        for (const char* y : yes) if (same_nocase(s, y)) { *out = 1; return true; }
        for (const char* n : no) if (same_nocase(s, n)) { *out = 0; return true; }
        return false;
    }
    if (kind == Kind::Time) {
        u32 field[6] = {0, 0, 0, 0, 0, 0};
        u32 digits[6] = {4, 2, 2, 2, 2, 2};
        const char sep[6] = {0, '-', '-', ' ', ':', ':'};
        u32 parsed = 0;
        const char* p = s;
        for (u32 i = 0; i < 6; ++i) {
            if (i > 0) {
                if (!*p) break;
                char c = *p;
                if (i == 3 && c == 'T') c = ' ';
                if (c != sep[i]) return false;
                ++p;
            }
            for (u32 d = 0; d < digits[i]; ++d) {
                if (*p < '0' || *p > '9') return false;
                field[i] = field[i] * 10 + static_cast<u32>(*p - '0');
                ++p;
            }
            ++parsed;
        }
        if (*p || parsed < 3 || parsed == 4) return false;
        civil::Date d{field[0], field[1], field[2], field[3], field[4], field[5]};
        if (field[0] < 1970 || !civil::valid(d)) return false;
        *out = civil::to_unix(d) * 1000ull;
        return true;
    }
    return false;
}

}
