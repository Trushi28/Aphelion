#pragma once
#include "mapping.hpp"

namespace pehost::calendar {

using Moment = SystemTime;

constexpr const char* MONTHS[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
constexpr const char* DAYS[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

constexpr u32 LONGEST = 512;
constexpr u32 NO_OVERRIDE = 0x80000000u;

struct Text {
    u16 at[LONGEST];
    u32 length = 0;
    bool cut = false;

    void put(u16 unit) {
        if (length < LONGEST) at[length++] = unit;
        else cut = true;
    }
    void add(const char* s, u32 most = LONGEST) {
        for (u32 i = 0; s[i] && i < most; ++i) put(static_cast<u8>(s[i]));
    }
    void number(u32 v, u32 width) {
        char digits[10];
        u32 n = 0;
        do digits[n++] = static_cast<char>('0' + v % 10);
        while (v /= 10);
        while (n < width) digits[n++] = '0';
        while (n) put(static_cast<u8>(digits[--n]));
    }
};

inline bool leap(u32 y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }

inline u32 days_in(u32 y, u32 m) {
    constexpr u8 DAYS_IN[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return DAYS_IN[m - 1] + (m == 2 && leap(y) ? 1u : 0u);
}

inline u32 weekday(u32 y, u32 m, u32 d) {
    constexpr u8 SHIFT[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) --y;
    return (y + y / 4 - y / 100 + y / 400 + SHIFT[m - 1] + d) % 7;
}

inline bool date_ok(const Moment& t) { return t.year >= 1601 && t.year <= 30827 && t.month >= 1 && t.month <= 12 && t.day >= 1 && t.day <= days_in(t.year, t.month); }
inline bool time_ok(const Moment& t) { return t.hour < 24 && t.minute < 60 && t.second < 60 && t.milliseconds < 1000; }

template <class Unit, class Letter>
void walk(const Unit* picture, Text& out, Letter letter) {
    for (u32 i = 0; picture[i];) {
        const u16 c = static_cast<u16>(picture[i]);
        if (c == '\'') {
            ++i;
            if (picture[i] == '\'') {
                out.put('\'');
                ++i;
                continue;
            }
            for (; picture[i]; ++i) {
                if (picture[i] == '\'') {
                    if (picture[i + 1] != '\'') break;
                    ++i;
                }
                out.put(static_cast<u16>(picture[i]));
            }
            if (picture[i]) ++i;
            continue;
        }
        u32 run = 1;
        while (picture[i + run] == c) ++run;
        if (!letter(c, run))
            for (u32 k = 0; k < run; ++k) out.put(c);
        i += run;
    }
}

template <class Unit>
void date(const Moment& t, const Unit* picture, Text& out) {
    walk(picture, out, [&](u16 c, u32 run) {
        const u32 most = run < 4 ? run : 4;
        switch (c) {
            case 'd':
                if (most < 3) out.number(t.day, most);
                else out.add(DAYS[weekday(t.year, t.month, t.day)], most == 3 ? 3 : LONGEST);
                return true;
            case 'M':
                if (most < 3) out.number(t.month, most);
                else out.add(MONTHS[t.month - 1], most == 3 ? 3 : LONGEST);
                return true;
            case 'y':
                if (run == 1) out.number(t.year % 100, 1);
                else if (run == 2) out.number(t.year % 100, 2);
                else out.number(t.year, run < 5 ? 4 : 5);
                return true;
            case 'g': out.add("A.D."); return true;
            default: return false;
        }
    });
}

template <class Unit>
void time(const Moment& t, const Unit* picture, Text& out) {
    walk(picture, out, [&](u16 c, u32 run) {
        const u32 width = run < 2 ? 1 : 2;
        switch (c) {
            case 'h': out.number(t.hour % 12 ? t.hour % 12 : 12, width); return true;
            case 'H': out.number(t.hour, width); return true;
            case 'm': out.number(t.minute, width); return true;
            case 's': out.number(t.second, width); return true;
            case 't': out.add(t.hour < 12 ? "AM" : "PM", width); return true;
            default: return false;
        }
    });
}

inline i32 failed(u32 error) {
    set_last_error(error);
    return 0;
}

inline i32 hand_over(Text& text, u16* out, i32 size) {
    text.put(0);
    if (text.cut) return failed(ERROR_INVALID_PARAMETER);
    if (size == 0) return static_cast<i32>(text.length);
    if (static_cast<u32>(size) < text.length) return failed(ERROR_INSUFFICIENT_BUFFER);
    for (u32 i = 0; i < text.length; ++i) out[i] = text.at[i];
    return static_cast<i32>(text.length);
}

inline Moment wanted(const void* given) {
    if (given) return *static_cast<const Moment*>(given);
    Moment now{};
    win32::GetLocalTime(&now);
    return now;
}

}

namespace pehost::win32 {

PEHOST_WINAPI inline i32 GetDateFormatW(u32 locale, u32 flags, const void* when, const u16* picture, u16* out, i32 size) {
    using namespace calendar;
    if (!locale_ok(locale) || size < 0 || (!out && size)) return failed(ERROR_INVALID_PARAMETER);
    flags &= ~NO_OVERRIDE;
    const char* chosen = nullptr;
    if (picture && flags) return failed(ERROR_INVALID_FLAGS);
    if (!picture) {
        switch (flags) {
            case 0:
            case 1: chosen = "M/d/yyyy"; break;
            case 2: chosen = "dddd, MMMM d, yyyy"; break;
            case 8: chosen = "MMMM yyyy"; break;
            case 16: chosen = "MMMM d"; break;
            default: return failed(ERROR_INVALID_FLAGS);
        }
    }
    const Moment t = wanted(when);
    if (!date_ok(t)) return failed(ERROR_INVALID_PARAMETER);
    Text text;
    if (picture) date(t, picture, text);
    else date(t, chosen, text);
    return hand_over(text, out, size);
}

PEHOST_WINAPI inline i32 GetTimeFormatW(u32 locale, u32 flags, const void* when, const u16* picture, u16* out, i32 size) {
    using namespace calendar;
    constexpr u32 ONLY_HOURS = 1, NO_SECONDS = 2, NO_MARKER = 4, ALL_DAY = 8;
    if (!locale_ok(locale) || size < 0 || (!out && size)) return failed(ERROR_INVALID_PARAMETER);
    flags &= ~NO_OVERRIDE;
    if ((picture && flags) || (flags & ~15u)) return failed(ERROR_INVALID_FLAGS);
    char usual[16];
    u32 n = 0;
    auto add = [&](const char* s) {
        while (*s) usual[n++] = *s++;
    };
    add(flags & ALL_DAY ? "H" : "h");
    if (!(flags & ONLY_HOURS)) add(":mm");
    if (!(flags & (ONLY_HOURS | NO_SECONDS))) add(":ss");
    if (!(flags & NO_MARKER)) add(" tt");
    usual[n] = 0;
    const Moment t = wanted(when);
    if (!time_ok(t)) return failed(ERROR_INVALID_PARAMETER);
    Text text;
    if (picture) time(t, picture, text);
    else time(t, usual, text);
    return hand_over(text, out, size);
}

}
