#pragma once
#include <cosmos/types.hpp>

namespace names {

constexpr u16 PORT = 53;
constexpr u32 MOST_NAME = 255;
constexpr u32 MOST_QUESTION = 12 + 255 + 4;
constexpr u32 MOST_ANSWER = 4096;
constexpr u32 MOST_FOUND = 32;
constexpr u32 TRIES = 2;
constexpr u32 PATIENCE_MS = 5000;

enum class Say : u8 { Found, NoSuchName, NoAddress, TryAgain, Nonsense, NotMine };

struct Answer {
    Say say;
    u32 count;
    u8 ip[MOST_FOUND][4];
    char name[MOST_NAME + 1];
};

constexpr u8 lower(u8 c) { return c >= 'A' && c <= 'Z' ? static_cast<u8>(c + 32) : c; }
constexpr u32 length_of(const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}
inline bool same(const char* a, const char* b) {
    for (;; ++a, ++b) {
        if (lower(static_cast<u8>(*a)) != lower(static_cast<u8>(*b))) return false;
        if (!*a) return true;
    }
}

inline u32 question(const char* name, u16 id, u8* out) {
    u32 at = 12, label = 0;
    for (u32 i = 0; i < 12; ++i) out[i] = 0;
    out[0] = static_cast<u8>(id >> 8);
    out[1] = static_cast<u8>(id);
    out[2] = 1;
    out[5] = 1;
    u32 length_at = at++;
    for (const char* p = name;; ++p) {
        if (*p && *p != '.') {
            if (++label > 63 || at > 12 + 253) return 0;
            out[at++] = static_cast<u8>(*p);
            continue;
        }
        if (!label) return 0;
        out[length_at] = static_cast<u8>(label);
        length_at = at++;
        label = 0;
        if (!*p || !p[1]) break;
    }
    out[length_at] = 0;
    for (u32 i = 0; i < 4; ++i) out[at++] = i & 1;
    return at;
}

inline u32 word(const u8* b) { return static_cast<u32>(b[0] << 8 | b[1]); }

inline bool read_name(const u8* b, u32 n, u32* at, char* out) {
    u32 from = *at, used = 0, jumps = 0;
    bool away = false;
    for (;;) {
        if (from >= n) return false;
        const u8 c = b[from];
        if ((c & 0xC0) == 0xC0) {
            if (from + 1 >= n || ++jumps > 64) return false;
            if (!away) *at = from + 2;
            away = true;
            from = (c & 0x3Fu) << 8 | b[from + 1];
            continue;
        }
        if (c & 0xC0) return false;
        if (!away) *at = from + 1 + c;
        if (!c) break;
        if (from + 1 + c > n || used + c + 1 > MOST_NAME) return false;
        if (used) out[used++] = '.';
        for (u32 i = 0; i < c; ++i) {
            const u8 letter = b[from + 1 + i];
            if (!letter || letter == '.') return false;
            out[used++] = static_cast<char>(letter);
        }
        from += 1 + c;
    }
    out[used] = 0;
    return true;
}

inline void read(const u8* b, u32 n, const u8* asked, u32 asked_bytes, Answer* to) {
    to->count = 0;
    to->name[0] = 0;
    to->say = Say::NotMine;
    if (n < 12 || b[0] != asked[0] || b[1] != asked[1] || !(b[2] & 0x80) || word(b + 4) != 1) return;
    u32 at = 12, own = 12;
    char mine[MOST_NAME + 1], now[MOST_NAME + 1];
    if (!read_name(asked, asked_bytes, &own, mine) || !read_name(b, n, &at, now) || at + 4 > n || !same(mine, now) || word(b + at) != 1 || word(b + at + 2) != 1) return;
    at += 4;
    const u8 code = b[3] & 15;
    if (code == 2 || code == 5) {
        to->say = Say::TryAgain;
        return;
    }
    if (code && code != 3) {
        to->say = Say::Nonsense;
        return;
    }
    const u32 records = word(b + 6), first = at;
    for (u32 turns = 16, moved = 1; moved;) {
        moved = 0;
        to->count = 0;
        at = first;
        for (u32 i = 0; i < records; ++i) {
            char whose[MOST_NAME + 1];
            if (!read_name(b, n, &at, whose) || at + 10 > n || at + 10 + word(b + at + 8) > n) {
                if (b[2] & 2) break;
                to->say = Say::Nonsense;
                to->count = 0;
                return;
            }
            const u32 kind = word(b + at), family = word(b + at + 2), bytes = word(b + at + 8), body = at + 10;
            at = body + bytes;
            if (family != 1 || !same(whose, now)) continue;
            if (kind == 1 && bytes == 4 && to->count < MOST_FOUND) {
                for (u32 k = 0; k < 4; ++k) to->ip[to->count][k] = b[body + k];
                ++to->count;
            } else if (kind == 5 && turns) {
                u32 there = body;
                if (!read_name(b, n, &there, now) || there != at) {
                    to->say = Say::Nonsense;
                    to->count = 0;
                    return;
                }
                --turns;
                moved = 1;
            }
        }
    }
    for (u32 i = 0;; ++i)
        if (!(to->name[i] = now[i])) break;
    to->say = to->count ? Say::Found : code == 3 ? Say::NoSuchName : b[2] & 2 ? Say::TryAgain : Say::NoAddress;
}

inline bool dotted(const char* s, u8* ip) {
    u8 out[4];
    for (u32 i = 0; i < 4; ++i) {
        u32 v = 0, digits = 0;
        for (; *s >= '0' && *s <= '9'; ++s) {
            if (digits && !v) return false;
            v = v * 10 + static_cast<u32>(*s - '0');
            if (++digits > 3 || v > 255) return false;
        }
        if (!digits || *s != (i == 3 ? 0 : '.')) return false;
        ++s;
        out[i] = static_cast<u8>(v);
    }
    for (u32 i = 0; i < 4; ++i) ip[i] = out[i];
    return true;
}

inline bool number(const char* s, u8* ip) {
    u32 part[4], parts = 0;
    for (;;) {
        u32 base = 10;
        u64 v = 0;
        bool digits = false;
        if (*s == '0') {
            base = 8;
            digits = true;
            if (*++s == 'x' || *s == 'X') base = 16, digits = false, ++s;
        }
        for (;; ++s) {
            const u8 c = lower(static_cast<u8>(*s));
            const u32 d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10u : 99u;
            if (d >= base) break;
            v = v * base + d;
            if (v > 0xFFFFFFFF) return false;
            digits = true;
        }
        if (!digits) return false;
        part[parts++] = static_cast<u32>(v);
        if (*s != '.') break;
        if (parts == 4) return false;
        ++s;
    }
    if (*s && *s != ' ' && !(*s >= '\t' && *s <= '\r')) return false;
    u32 whole = 0;
    for (u32 i = 0; i + 1 < parts; ++i) {
        if (part[i] > 255) return false;
        whole |= part[i] << (24 - 8 * i);
    }
    const u32 last = part[parts - 1];
    if (parts > 1 && last >> (8 * (5 - parts))) return false;
    whole |= last;
    for (u32 i = 0; i < 4; ++i) ip[i] = static_cast<u8>(whole >> (24 - 8 * i));
    return true;
}

inline u32 show_number(u32 v, char* out) {
    char back[10];
    u32 n = 0;
    do back[n++] = static_cast<char>('0' + v % 10);
    while (v /= 10);
    for (u32 i = 0; i < n; ++i) out[i] = back[n - 1 - i];
    out[n] = 0;
    return n;
}

inline u32 show(const u8* ip, char* out) {
    u32 n = 0;
    for (u32 i = 0; i < 4; ++i) {
        if (i) out[n++] = '.';
        n += show_number(ip[i], out + n);
    }
    return n;
}

inline bool long_number(const char* s, u8* ip) {
    u16 group[8] = {};
    u32 used = 0, gap = 9;
    if (*s == ':') {
        if (s[1] != ':') return false;
        ++s;
    }
    if (*s == ':') {
        gap = 0;
        ++s;
    }
    while (*s) {
        u32 v = 0, digits = 0;
        const char* start = s;
        for (;; ++s) {
            const u8 c = lower(static_cast<u8>(*s));
            const u32 d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10u : 99u;
            if (d > 15) break;
            if (++digits > 4) break;
            v = v * 16 + d;
        }
        if (*s == '.') {
            u8 four[4];
            if (used > 6 || !dotted(start, four)) return false;
            group[used++] = static_cast<u16>(word(four));
            group[used++] = static_cast<u16>(word(four + 2));
            break;
        }
        if (!digits || digits > 4 || used == 8) return false;
        group[used++] = static_cast<u16>(v);
        if (!*s) break;
        if (*s++ != ':') return false;
        if (*s == ':') {
            if (gap != 9) return false;
            gap = used;
            ++s;
        } else if (!*s) {
            return false;
        }
    }
    if (gap == 9 ? used != 8 : used > 7) return false;
    const u32 zeros = 8 - used;
    for (u32 i = 0; i < 8; ++i) {
        const u16 v = gap == 9 || i < gap ? group[i] : i < gap + zeros ? static_cast<u16>(0) : group[i - zeros];
        ip[2 * i] = static_cast<u8>(v >> 8);
        ip[2 * i + 1] = static_cast<u8>(v);
    }
    return true;
}

inline u32 show_long(const u8* ip, char* out) {
    u32 best = 8, best_run = 1, n = 0;
    for (u32 i = 0; i < 8;) {
        u32 run = 0;
        while (i + run < 8 && word(ip + 2 * (i + run)) == 0) ++run;
        if (run > best_run) best = i, best_run = run;
        i += run ? run : 1;
    }
    const bool four = best == 0 && (best_run == 6 || (best_run == 5 && word(ip + 10) == 0xFFFF));
    for (u32 i = 0; i < 8; ++i) {
        if (i == best) {
            out[n++] = ':';
            if (i + best_run == 8) out[n++] = ':';
            i += best_run - 1;
            continue;
        }
        if (i) out[n++] = ':';
        if (i == 6 && four) return n + show(ip + 12, out + n);
        const u32 v = word(ip + 2 * i);
        bool begun = false;
        for (i32 shift = 12; shift >= 0; shift -= 4) {
            const u32 d = v >> shift & 15;
            if (!d && !begun && shift) continue;
            begun = true;
            out[n++] = static_cast<char>(d < 10 ? '0' + d : 'a' + d - 10);
        }
    }
    out[n] = 0;
    return n;
}

struct Service {
    const char* name;
    u16 port;
    bool lines, letters;
};
inline constexpr Service SERVICES[] = {
    { "echo", 7, true, true }, { "discard", 9, true, true }, { "daytime", 13, true, true }, { "ftp-data", 20, true, false }, { "ftp", 21, true, false }, { "ssh", 22, true, false },
    { "telnet", 23, true, false }, { "smtp", 25, true, false }, { "time", 37, true, true }, { "domain", 53, true, true }, { "tftp", 69, false, true }, { "http", 80, true, false },
    { "pop3", 110, true, false }, { "ntp", 123, false, true }, { "imap", 143, true, false }, { "snmp", 161, false, true }, { "ldap", 389, true, false }, { "https", 443, true, false },
    { "submission", 587, true, false }, { "ldaps", 636, true, false }, { "imaps", 993, true, false }, { "pop3s", 995, true, false }, { "mysql", 3306, true, false }, { "postgresql", 5432, true, false },
};

inline const Service* service_named(const char* name, bool lines, bool letters) {
    for (const Service& s : SERVICES)
        if (same(s.name, name) && ((lines && s.lines) || (letters && s.letters))) return &s;
    return nullptr;
}
inline const Service* service_at(u32 port, bool lines, bool letters) {
    for (const Service& s : SERVICES)
        if (s.port == port && ((lines && s.lines) || (letters && s.letters))) return &s;
    return nullptr;
}

inline bool port_number(const char* text, u32* port) {
    u32 v = 0;
    if (!*text) return false;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return false;
        v = v * 10 + static_cast<u32>(*text - '0');
        if (v > 65535) return false;
    }
    *port = v;
    return true;
}

}
