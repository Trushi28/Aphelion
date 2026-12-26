#pragma once
#include "stdlib.hpp"

namespace mach {

inline i64 linux_clock(u32 id) {
    switch (id) {
        case 0: return 0;
        case 4: case 5: case 8: case 9: case 6: return 1;
        case 12: return 2;
        case 16: return 3;
        default: return -1;
    }
}
inline i32 clock_gettime(u32 id, Timespec* out) {
    i64 which = linux_clock(id);
    return which < 0 ? static_cast<i32>(fail(EINVAL)) : static_cast<i32>(checked(lx::call(lx::CLOCK_GETTIME, static_cast<u64>(which), lx::at(out))));
}
inline i32 clock_getres(u32 id, Timespec* out) {
    i64 which = linux_clock(id);
    return which < 0 ? static_cast<i32>(fail(EINVAL)) : static_cast<i32>(checked(lx::call(lx::CLOCK_GETRES, static_cast<u64>(which), lx::at(out))));
}
inline i32 clock_settime(u32, const Timespec*) { return static_cast<i32>(fail(EPERM)); }
inline u64 clock_gettime_nsec_np(u32 id) {
    Timespec t;
    return clock_gettime(id, &t) == 0 ? static_cast<u64>(t.sec) * 1000000000u + static_cast<u64>(t.nsec) : 0;
}
inline i32 gettimeofday(Timeval* out, void* zone) {
    Timespec t;
    if (clock_gettime(0, &t) != 0) return -1;
    if (out) *out = { t.sec, static_cast<i32>(t.nsec / 1000), 0 };
    if (zone) memset(zone, 0, 8);
    return 0;
}
inline i32 settimeofday(const Timeval*, const void*) { return static_cast<i32>(fail(EPERM)); }
inline i64 time(i64* out) {
    Timespec t{};
    clock_gettime(0, &t);
    if (out) *out = t.sec;
    return t.sec;
}
inline u64 clock() {
    Timespec t;
    return clock_gettime(12, &t) == 0 ? static_cast<u64>(t.sec) * 1000000u + static_cast<u64>(t.nsec / 1000) : ~0ull;
}
inline double difftime(i64 a, i64 b) { return static_cast<double>(a - b); }
inline u64 mach_absolute_time() { return clock_gettime_nsec_np(6); }
inline i32 mach_timebase_info(u32* out) {
    out[0] = out[1] = 1;
    return 0;
}
inline i32 mach_wait_until(u64 until) {
    Timespec t{ static_cast<i64>(until / 1000000000), static_cast<i64>(until % 1000000000) };
    while (lx::call(lx::CLOCK_NANOSLEEP, 1, 1, lx::at(&t), 0) == -4) {}
    return 0;
}

inline i32 nanosleep(const Timespec* length, Timespec* left) {
    return static_cast<i32>(checked(lx::call(lx::CLOCK_NANOSLEEP, 1, 0, lx::at(length), lx::at(left))));
}
inline i32 usleep(u32 micros) {
    Timespec t{ micros / 1000000, micros % 1000000 * 1000 };
    return nanosleep(&t, nullptr);
}
inline u32 sleep(u32 seconds) {
    Timespec t{ seconds, 0 }, left{};
    return nanosleep(&t, &left) == 0 ? 0 : static_cast<u32>(left.sec + (left.nsec != 0));
}

inline i64 days_from(i64 year, i64 month, i64 day) {
    year -= month <= 2;
    i64 era = (year >= 0 ? year : year - 399) / 400;
    i64 of_era = year - era * 400;
    i64 of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    return era * 146097 + of_era * 365 + of_era / 4 - of_era / 100 + of_year - 719468;
}

inline bool leap(i64 y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

inline bool split_time(i64 t, Tm* out) {
    i64 days = t / 86400, rest = t % 86400;
    if (rest < 0) {
        rest += 86400;
        --days;
    }
    i64 shifted = days + 719468;
    i64 era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
    i64 of_era = shifted - era * 146097;
    i64 year_of_era = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    i64 of_year = of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    i64 m = (5 * of_year + 2) / 153;
    i64 month = m + (m < 10 ? 3 : -9);
    i64 year = year_of_era + era * 400 + (month <= 2);
    if (year - 1900 > 0x7FFFFFFF || year - 1900 < -0x7FFFFFFFll - 1) return false;
    out->sec = static_cast<i32>(rest % 60);
    out->min = static_cast<i32>(rest / 60 % 60);
    out->hour = static_cast<i32>(rest / 3600);
    out->mday = static_cast<i32>(of_year - (153 * m + 2) / 5 + 1);
    out->mon = static_cast<i32>(month - 1);
    out->year = static_cast<i32>(year - 1900);
    out->wday = static_cast<i32>(((days % 7) + 11) % 7);
    out->yday = static_cast<i32>(days - days_from(year, 1, 1));
    out->isdst = 0;
    out->gmtoff = 0;
    out->zone = "UTC";
    return true;
}

inline Tm* gmtime_r(const i64* t, Tm* out) {
    if (split_time(*t, out)) return out;
    self()->error = EOVERFLOW;
    return nullptr;
}
inline Tm* localtime_r(const i64* t, Tm* out) { return gmtime_r(t, out); }
inline Tm* gmtime(const i64* t) { return gmtime_r(t, &self()->tm); }
inline Tm* localtime(const i64* t) { return gmtime_r(t, &self()->tm); }

inline i64 timegm(Tm* t) {
    i64 month = t->mon, year = static_cast<i64>(t->year) + 1900 + month / 12;
    month %= 12;
    if (month < 0) {
        month += 12;
        --year;
    }
    i64 at = days_from(year, month + 1, 1) + t->mday - 1;
    at = at * 86400 + static_cast<i64>(t->hour) * 3600 + static_cast<i64>(t->min) * 60 + t->sec;
    if (split_time(at, t)) return at;
    self()->error = EOVERFLOW;
    return -1;
}
inline i64 mktime(Tm* t) { return timegm(t); }

inline const char* day_name(i32 d) { return d >= 0 && d < 7 ? nl_langinfo_in(7 + d, false) : "?"; }
inline const char* month_name(i32 m) { return m >= 0 && m < 12 ? nl_langinfo_in(21 + m, false) : "?"; }

inline char* asctime_r(const Tm* t, char* to) {
    snprintf(to, 26, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n", day_name(t->wday), month_name(t->mon), t->mday, t->hour, t->min, t->sec, 1900 + t->year);
    return to;
}
inline char* asctime(const Tm* t) { return asctime_r(t, self()->date); }
inline char* ctime_r(const i64* t, char* to) {
    Tm tm;
    return gmtime_r(t, &tm) ? asctime_r(&tm, to) : nullptr;
}
inline char* ctime(const i64* t) { return ctime_r(t, self()->date); }

inline constinit char* g_tzname[2] = { const_cast<char*>("UTC"), const_cast<char*>("UTC") };
inline constinit i64 g_timezone = 0;
inline constinit i32 g_daylight = 0;
inline void tzset() {}

struct WeekOf {
    i64 year;
    i32 week;
};
inline WeekOf iso_week(const Tm& t) {
    i64 year = static_cast<i64>(t.year) + 1900;
    i32 monday = (t.wday + 6) % 7;
    i32 week = (t.yday - monday + 10) / 7;
    auto weeks_in = [](i64 y) {
        i64 first = ((days_from(y, 1, 1) % 7) + 11) % 7;
        return first == 4 || (first == 3 && leap(y)) ? 53 : 52;
    };
    if (week < 1) return { year - 1, weeks_in(year - 1) };
    if (week > weeks_in(year)) return { year + 1, 1 };
    return { year, week };
}

struct TimeText {
    char* to;
    u64 room;
    bool full = false;
    void add(const char* s, u64 n) {
        if (n >= room) {
            full = true;
            return;
        }
        memcpy(to, s, n);
        to += n;
        room -= n;
    }
    void number(i64 v, i32 width, char pad) {
        char text[32];
        add(text, static_cast<u64>(snprintf(text, sizeof(text), pad == '0' ? "%0*lld" : pad == ' ' ? "%*lld" : "%.*lld", pad == '-' ? 1 : width, static_cast<long long>(v))));
    }
    void format(const char* f, const Tm& t) {
        for (; *f && !full; ++f) {
            if (*f != '%') {
                add(f, 1);
                continue;
            }
            ++f;
            char pad = 0;
            if (*f == '-' || *f == '_' || *f == '0') pad = *f++ == '_' ? ' ' : f[-1];
            if (*f == 'E' || *f == 'O') ++f;
            auto two = [&](i64 v) { number(v, 2, pad ? pad : '0'); };
            i64 year = static_cast<i64>(t.year) + 1900;
            i32 twelve = t.hour % 12 ? t.hour % 12 : 12;
            switch (*f) {
                case 'a': add(day_name(t.wday), least<u64>(3, strlen(day_name(t.wday)))); break;
                case 'A': add(day_name(t.wday), strlen(day_name(t.wday))); break;
                case 'b':
                case 'h': add(month_name(t.mon), least<u64>(3, strlen(month_name(t.mon)))); break;
                case 'B': add(month_name(t.mon), strlen(month_name(t.mon))); break;
                case 'c': format("%a %b %e %H:%M:%S %Y", t); break;
                case 'C': two(year / 100); break;
                case 'd': two(t.mday); break;
                case 'D':
                case 'x': format("%m/%d/%y", t); break;
                case 'e': number(t.mday, 2, pad ? pad : ' '); break;
                case 'F': format("%Y-%m-%d", t); break;
                case 'g': two(iso_week(t).year % 100); break;
                case 'G': number(iso_week(t).year, 4, '0'); break;
                case 'H': two(t.hour); break;
                case 'I': two(twelve); break;
                case 'j': number(t.yday + 1, 3, pad ? pad : '0'); break;
                case 'k': number(t.hour, 2, pad ? pad : ' '); break;
                case 'l': number(twelve, 2, pad ? pad : ' '); break;
                case 'm': two(t.mon + 1); break;
                case 'M': two(t.min); break;
                case 'n': add("\n", 1); break;
                case 'p': add(t.hour >= 12 ? "PM" : "AM", 2); break;
                case 'r': format("%I:%M:%S %p", t); break;
                case 'R': format("%H:%M", t); break;
                case 's': {
                    Tm copy = t;
                    number(timegm(&copy) - t.gmtoff, 1, '-');
                    break;
                }
                case 'S': two(t.sec); break;
                case 't': add("\t", 1); break;
                case 'T':
                case 'X': format("%H:%M:%S", t); break;
                case 'u': number(t.wday ? t.wday : 7, 1, '-'); break;
                case 'U': two((t.yday + 7 - t.wday) / 7); break;
                case 'v': format("%e-%b-%Y", t); break;
                case 'V': two(iso_week(t).week); break;
                case 'w': number(t.wday, 1, '-'); break;
                case 'W': two((t.yday + 7 - (t.wday + 6) % 7) / 7); break;
                case 'y': two((year % 100 + 100) % 100); break;
                case 'Y': number(year, 1, '-'); break;
                case 'z': {
                    char text[8];
                    i64 minutes = (t.gmtoff < 0 ? -t.gmtoff : t.gmtoff) / 60;
                    add(text, static_cast<u64>(snprintf(text, sizeof(text), "%c%02d%02d", t.gmtoff < 0 ? '-' : '+', static_cast<i32>(minutes / 60 % 100), static_cast<i32>(minutes % 60))));
                    break;
                }
                case 'Z': add(t.zone ? t.zone : "UTC", strlen(t.zone ? t.zone : "UTC")); break;
                case '+': format("%a %b %e %H:%M:%S %Z %Y", t); break;
                case '%': add("%", 1); break;
                case 0: return;
                default: add(f, 1); break;
            }
        }
    }
};

inline u64 strftime(char* to, u64 room, const char* format, const Tm* t) {
    TimeText text{ to, room };
    text.format(format, *t);
    if (text.full || room == 0) return 0;
    *text.to = 0;
    return static_cast<u64>(text.to - to);
}

inline const char* strptime_from(const char* s, const char* f, Tm* t, bool* afternoon, bool* twelve) {
    auto take = [&](i32 most_digits, i32 low, i32 high, i32* out) {
        while (number::blank(*s)) ++s;
        i32 v = 0, n = 0;
        while (n < most_digits && fmt::digit(*s)) {
            v = v * 10 + (*s++ - '0');
            ++n;
        }
        if (n == 0 || v < low || v > high) return false;
        *out = v;
        return true;
    };
    auto name = [&](const char* (*of)(i32), i32 count, i32* out) {
        for (i32 i = 0; i < count; ++i) {
            const char* text = of(i);
            u64 n = strlen(text);
            if (strncasecmp(s, text, n) != 0) n = 3;
            if (strncasecmp(s, text, n) != 0) continue;
            s += n;
            *out = i;
            return true;
        }
        return false;
    };
    auto nested = [&](const char* format) { return (s = strptime_from(s, format, t, afternoon, twelve)) != nullptr; };
    i32 v = 0;
    for (; *f; ++f) {
        if (number::blank(*f)) {
            while (number::blank(*s)) ++s;
            continue;
        }
        if (*f != '%') {
            if (*s++ != *f) return nullptr;
            continue;
        }
        ++f;
        if (*f == 'E' || *f == 'O') ++f;
        bool ok = true;
        switch (*f) {
            case '%': ok = *s++ == '%'; break;
            case 'a': case 'A': ok = name(&day_name, 7, &t->wday); break;
            case 'b': case 'B': case 'h': ok = name(&month_name, 12, &t->mon); break;
            case 'c': ok = nested("%a %b %e %H:%M:%S %Y"); break;
            case 'd': case 'e': ok = take(2, 1, 31, &t->mday); break;
            case 'D': case 'x': ok = nested("%m/%d/%y"); break;
            case 'F': ok = nested("%Y-%m-%d"); break;
            case 'H': case 'k': ok = take(2, 0, 23, &t->hour); break;
            case 'I': case 'l':
                ok = take(2, 1, 12, &t->hour);
                *twelve = true;
                break;
            case 'j':
                ok = take(3, 1, 366, &v);
                t->yday = v - 1;
                break;
            case 'm':
                ok = take(2, 1, 12, &v);
                t->mon = v - 1;
                break;
            case 'M': ok = take(2, 0, 59, &t->min); break;
            case 'n': case 't':
                while (number::blank(*s)) ++s;
                break;
            case 'p':
                ok = strncasecmp(s, "AM", 2) == 0 || strncasecmp(s, "PM", 2) == 0;
                if (ok) *afternoon = plain_lower(*s) == 'p';
                s += 2;
                break;
            case 'r': ok = nested("%I:%M:%S %p"); break;
            case 'R': ok = nested("%H:%M"); break;
            case 'S': ok = take(2, 0, 60, &t->sec); break;
            case 'T': case 'X': ok = nested("%H:%M:%S"); break;
            case 'w': ok = take(1, 0, 6, &t->wday); break;
            case 'y':
                ok = take(2, 0, 99, &v);
                t->year = v < 69 ? v + 100 : v;
                break;
            case 'Y': {
                bool below = *s == '-';
                if (below) ++s;
                ok = take(9, 0, 999999999, &v);
                t->year = (below ? -v : v) - 1900;
                break;
            }
            case 's': {
                char* end;
                i64 at = strtol(s, &end, 10);
                ok = end != s && split_time(at, t);
                s = end;
                break;
            }
            case 'Z':
                while (*s >= 'A' && *s <= 'Z') ++s;
                break;
            case 'z': {
                bool below = *s == '-';
                ok = (*s == '-' || *s == '+') && number::digit_value(s[1]) < 10 && number::digit_value(s[2]) < 10 && number::digit_value(s[3]) < 10 && number::digit_value(s[4]) < 10;
                if (!ok) break;
                i64 seconds = ((s[1] - '0') * 10 + s[2] - '0') * 3600 + ((s[3] - '0') * 10 + s[4] - '0') * 60;
                t->gmtoff = below ? -seconds : seconds;
                s += 5;
                break;
            }
            default: ok = false; break;
        }
        if (!ok || !s) return nullptr;
    }
    return s;
}
inline char* strptime(const char* s, const char* f, Tm* t) {
    bool afternoon = false, twelve = false;
    const char* end = strptime_from(s, f, t, &afternoon, &twelve);
    if (end && twelve) t->hour = t->hour % 12 + (afternoon ? 12 : 0);
    return const_cast<char*>(end);
}

}
