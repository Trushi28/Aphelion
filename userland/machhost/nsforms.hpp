#pragma once
#include "nsfiles.hpp"

namespace mach::oc {

struct Place : Object {
    Str* name;
};
struct DateParts : Object {
    i64 part[12];
    u32 set;
};
struct Form : Object {
    i64 style;
    i64 time_style;
    Str* pattern;
    i64 least_digits, most_digits, least_whole;
    bool groups, set_digits, softly;
    Str* before;
    Str* behind;
    Str* sign;
};
struct Run {
    u64 count;
    Dict* facts;
};
struct Styled : Object {
    Str* text;
    List<Run> runs;
};

MACH_KIND(NSLocale, NSObject, Place)
MACH_KIND(NSTimeZone, NSObject, Place)
MACH_KIND(NSCalendar, NSObject, Place)
MACH_KIND(NSDateComponents, NSObject, DateParts)
MACH_KIND(NSFormatter, NSObject, Form)
MACH_KIND(NSDateFormatter, NSFormatter, Form)
MACH_KIND(NSNumberFormatter, NSFormatter, Form)
MACH_KIND(NSByteCountFormatter, NSFormatter, Form)
MACH_KIND(NSAttributedString, NSObject, Styled)
MACH_KIND(NSMutableAttributedString, NSAttributedString, Styled)

inline Place* place(Kind& k, const char* name) {
    Place* p = later(make<Place>(k));
    p->name = keep(text(name));
    return p;
}
MACH_FILL(NSLocale) {
    c.gone([](Place* p) { release(p->name); });
    for (const char* n : { "currentLocale", "autoupdatingCurrentLocale", "systemLocale" }) c.at(n, [](Class, SEL) -> id { return place(NSLocale, "en_US"); });
    c.at("localeWithLocaleIdentifier:", [](Class, SEL, Str* s) -> id { return place(NSLocale, bytes_of(s)); });
    c.at("preferredLanguages", [](Class, SEL) -> id {
        id one = text("en-US");
        return later(new_array(&one, 1));
    });
    c.on("initWithLocaleIdentifier:", [](Place* self, SEL, Str* s) -> id {
        assign(self->name, s);
        return self;
    });
    c.on("localeIdentifier", [](Place* self, SEL) -> id { return self->name; });
    c.on("languageCode", [](Place*, SEL) -> id { return text("en"); });
    c.on("countryCode", [](Place*, SEL) -> id { return text("US"); });
    c.on("objectForKey:", [](Place* self, SEL, Str* key) -> id {
        if (same(key, "kCFLocaleDecimalSeparatorKey") || same(key, "NSLocaleDecimalSeparator")) return text(".");
        if (same(key, "kCFLocaleGroupingSeparatorKey") || same(key, "NSLocaleGroupingSeparator")) return text(",");
        if (same(key, "kCFLocaleLanguageCodeKey") || same(key, "NSLocaleLanguageCode")) return text("en");
        if (same(key, "kCFLocaleCountryCodeKey") || same(key, "NSLocaleCountryCode")) return text("US");
        return self->name;
    });
}
MACH_FILL(NSTimeZone) {
    c.gone([](Place* p) { release(p->name); });
    for (const char* n : { "localTimeZone", "systemTimeZone", "defaultTimeZone" }) c.at(n, [](Class, SEL) -> id { return place(NSTimeZone, "GMT"); });
    c.at("timeZoneWithName:", [](Class, SEL, Str* s) -> id { return place(NSTimeZone, bytes_of(s)); });
    c.at("timeZoneWithAbbreviation:", [](Class, SEL, Str* s) -> id { return place(NSTimeZone, bytes_of(s)); });
    c.at("timeZoneForSecondsFromGMT:", [](Class, SEL, i64) -> id { return place(NSTimeZone, "GMT"); });
    c.at("setDefaultTimeZone:", [](Class, SEL, id) {});
    c.on("name", [](Place* self, SEL) -> id { return self->name; });
    c.on("abbreviation", [](Place* self, SEL) -> id { return self->name; });
    c.on("secondsFromGMT", [](id, SEL) -> i64 { return 0; });
    c.on("secondsFromGMTForDate:", [](id, SEL, id) -> i64 { return 0; });
}

/// The parts of a date in the order of their bits: year, month, day, hour, minute, second, weekday, and the rest.
constexpr u32 PART_ERA = 0, PART_YEAR = 1, PART_MONTH = 2, PART_DAY = 3, PART_HOUR = 4, PART_MINUTE = 5, PART_SECOND = 6, PART_WEEKDAY = 7, PART_NANO = 8, PART_YEARDAY = 9;
constexpr i64 UNDEFINED = 0x7FFFFFFFFFFFFFFFll;
struct PartName {
    const char* name;
    const char* set;
    u64 bit;
};
inline constexpr PartName PARTS[] = { { "era", "setEra:", 2 }, { "year", "setYear:", 4 }, { "month", "setMonth:", 8 }, { "day", "setDay:", 16 }, { "hour", "setHour:", 32 }, { "minute", "setMinute:", 64 }, { "second", "setSecond:", 128 }, { "weekday", "setWeekday:", 512 }, { "nanosecond", "setNanosecond:", 32768 }, { "dayOfYear", "setDayOfYear:", 65536 } };

inline void split_date(f64 at, i64* part) {
    Tm t{};
    date_parts(at, true, &t);
    part[PART_ERA] = 1;
    part[PART_YEAR] = t.year + 1900;
    part[PART_MONTH] = t.mon + 1;
    part[PART_DAY] = t.mday;
    part[PART_HOUR] = t.hour;
    part[PART_MINUTE] = t.min;
    part[PART_SECOND] = t.sec;
    part[PART_WEEKDAY] = t.wday + 1;
    part[PART_NANO] = static_cast<i64>((at - floor(at)) * 1e9);
    part[PART_YEARDAY] = t.yday + 1;
}
inline f64 join_date(const i64* part) {
    const auto value = [&](u32 i, i64 none) { return part[i] == UNDEFINED ? none : part[i]; };
    Tm t{};
    t.year = static_cast<i32>(value(PART_YEAR, 1) - 1900);
    t.mon = static_cast<i32>(value(PART_MONTH, 1) - 1);
    t.mday = static_cast<i32>(value(PART_DAY, 1));
    t.hour = static_cast<i32>(value(PART_HOUR, 0));
    t.min = static_cast<i32>(value(PART_MINUTE, 0));
    t.sec = static_cast<i32>(value(PART_SECOND, 0));
    return static_cast<f64>(timegm(&t) - 978307200) + static_cast<f64>(value(PART_NANO, 0)) / 1e9;
}
inline f64 add_to_date(f64 at, u32 which, i64 more) {
    i64 part[12];
    split_date(at, part);
    if (which == PART_YEAR || which == PART_MONTH) {
        const i64 months = part[PART_YEAR] * 12 + part[PART_MONTH] - 1 + (which == PART_YEAR ? more * 12 : more);
        part[PART_YEAR] = (months >= 0 ? months : months - 11) / 12;
        part[PART_MONTH] = months - part[PART_YEAR] * 12 + 1;
        static constexpr u8 DAYS[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        const i64 y = part[PART_YEAR];
        const i64 last = DAYS[part[PART_MONTH] - 1] + (part[PART_MONTH] == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0));
        part[PART_DAY] = least(part[PART_DAY], last);
        return join_date(part);
    }
    static constexpr i64 SECONDS[] = { 0, 0, 0, 86400, 3600, 60, 1, 86400 };
    return which <= PART_WEEKDAY ? at + static_cast<f64>(more * SECONDS[which]) : at;
}
inline DateParts* new_parts() {
    DateParts* p = make<DateParts>(NSDateComponents);
    for (i64& v : p->part) v = UNDEFINED;
    return p;
}
template <u32 I = 0>
void add_parts(Adder& c) {
    if constexpr (I < sizeof(PARTS) / sizeof(PARTS[0])) {
        c.on(PARTS[I].name, [](DateParts* self, SEL) -> i64 { return self->part[I]; });
        c.on(PARTS[I].set, [](DateParts* self, SEL, i64 v) { self->part[I] = v; });
        add_parts<I + 1>(c);
    }
}
MACH_FILL(NSDateComponents) {
    c.at("alloc", [](Class, SEL) -> id { return new_parts(); });
    c.on("date", [](DateParts* self, SEL) -> id { return later(new_date(join_date(self->part))); });
    for (const char* n : { "setCalendar:", "setTimeZone:" }) c.on(n, [](id, SEL, id) {});
    add_parts(c);
}
inline u32 part_for(u64 bit) {
    for (u32 i = 0; i < sizeof(PARTS) / sizeof(PARTS[0]); ++i)
        if (PARTS[i].bit == bit) return i;
    return PART_DAY;
}
MACH_FILL(NSCalendar) {
    c.gone([](Place* p) { release(p->name); });
    for (const char* n : { "currentCalendar", "autoupdatingCurrentCalendar" }) c.at(n, [](Class, SEL) -> id { return place(NSCalendar, "gregorian"); });
    c.at("calendarWithIdentifier:", [](Class, SEL, Str* s) -> id { return place(NSCalendar, bytes_of(s)); });
    c.on("initWithCalendarIdentifier:", [](Place* self, SEL, Str* s) -> id {
        assign(self->name, s);
        return self;
    });
    c.on("calendarIdentifier", [](Place* self, SEL) -> id { return self->name; });
    for (const char* n : { "setTimeZone:", "setLocale:" }) c.on(n, [](id, SEL, id) {});
    c.on("firstWeekday", [](id, SEL) -> u64 { return 1; });
    c.on("components:fromDate:", [](id, SEL, u64 which, Date* d) -> id {
        DateParts* p = later(new_parts());
        i64 all[12];
        split_date(d->at, all);
        for (u32 i = 0; i < sizeof(PARTS) / sizeof(PARTS[0]); ++i)
            if (which & PARTS[i].bit) p->part[i] = all[i];
        return p;
    });
    c.on("component:fromDate:", [](id, SEL, u64 which, Date* d) -> i64 {
        i64 all[12];
        split_date(d->at, all);
        return all[part_for(which)];
    });
    c.on("dateFromComponents:", [](id, SEL, DateParts* p) -> id { return later(new_date(join_date(p->part))); });
    c.on("dateByAddingUnit:value:toDate:options:", [](id, SEL, u64 which, i64 n, Date* d, u64) -> id { return later(new_date(add_to_date(d->at, part_for(which), n))); });
    c.on("dateByAddingComponents:toDate:options:", [](id, SEL, DateParts* p, Date* d, u64) -> id {
        f64 at = d->at;
        for (u32 i = PART_YEAR; i <= PART_SECOND; ++i)
            if (p->part[i] != UNDEFINED) at = add_to_date(at, i, p->part[i]);
        return later(new_date(at));
    });
    c.on("components:fromDate:toDate:options:", [](id, SEL, u64 which, Date* a, Date* b, u64) -> id {
        DateParts* p = later(new_parts());
        f64 at = a->at;
        const f64 way = b->at >= a->at ? 1 : -1;
        for (u32 i = PART_YEAR; i <= PART_SECOND; ++i) {
            if (!(which & PARTS[i].bit)) continue;
            static constexpr f64 LONG[] = { 0, 366 * 86400.0, 31 * 86400.0, 86400, 3600, 60, 1 };
            i64 n = static_cast<i64>((b->at - at) / LONG[i]);
            while ((b->at - add_to_date(at, i, n + static_cast<i64>(way))) * way >= 0) n += static_cast<i64>(way);
            at = add_to_date(at, i, n);
            p->part[i] = n;
        }
        return p;
    });
    c.on("startOfDayForDate:", [](id, SEL, Date* d) -> id { return later(new_date(floor(d->at / 86400) * 86400)); });
    c.on("isDate:inSameDayAsDate:", [](id, SEL, Date* a, Date* b) { return floor(a->at / 86400) == floor(b->at / 86400); });
    c.on("isDateInToday:", [](id, SEL, Date* d) { return floor(d->at / 86400) == floor(now_date() / 86400); });
    c.on("rangeOfUnit:inUnit:forDate:", [](id, SEL, u64 small, u64 large, Date* d) -> Range {
        if (small == 16 && large == 8) {
            i64 all[12];
            split_date(d->at, all);
            all[PART_DAY] = 1;
            const f64 first = join_date(all);
            return { 1, static_cast<u64>((add_to_date(first, PART_MONTH, 1) - first) / 86400 + 0.5) };
        }
        return { 1, small == 8 ? 12u : small == 32 ? 24u : 60u };
    });
}

inline constexpr const char* MONTHS[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
inline constexpr const char* DAYS[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };

inline Str* pattern_of(const Form* f) {
    if (f->pattern) return f->pattern;
    static constexpr const char* DATE[] = { "", "M/d/yy", "MMM d, yyyy", "MMMM d, yyyy", "EEEE, MMMM d, yyyy" };
    static constexpr const char* TIME[] = { "", "h:mm a", "h:mm:ss a", "h:mm:ss a z", "h:mm:ss a zzzz" };
    const char* d = DATE[f->style & 7 ? least<i64>(f->style, 4) : 0];
    const char* t = TIME[f->time_style & 7 ? least<i64>(f->time_style, 4) : 0];
    return text_of("%s%s%s", d, *d && *t ? (f->style >= 3 ? " 'at' " : ", ") : "", t);
}
inline Str* date_text(const Str* pattern, f64 at) {
    i64 p[12];
    split_date(at, p);
    Str* to = later(new_text(NSMutableString, 32));
    for (u64 i = 0; i < pattern->count;) {
        const u16 u = unit(pattern, i);
        if (u == '\'') {
            if (i + 1 < pattern->count && unit(pattern, i + 1) == '\'') {
                splice(to, to->count, 0, &u, 1);
                i += 2;
                continue;
            }
            for (++i; i < pattern->count && unit(pattern, i) != '\''; ++i) {
                const u16 v = unit(pattern, i);
                splice(to, to->count, 0, &v, 1);
            }
            ++i;
            continue;
        }
        u64 n = 1;
        while (i + n < pattern->count && unit(pattern, i + n) == u) ++n;
        const auto digits = [&](i64 v) { append(to, text_of("%0*lld", static_cast<i32>(n), v)); };
        const auto name = [&](const char* all) { append(to, n == 3 || n < 3 ? text_of("%.3s", all) : n == 5 ? text_of("%.1s", all) : text(all)); };
        i += n;
        switch (u) {
            case 'y': case 'u': case 'Y': n == 2 ? append(to, text_of("%02lld", p[PART_YEAR] % 100)) : digits(p[PART_YEAR]); break;
            case 'M': case 'L': n < 3 ? digits(p[PART_MONTH]) : name(MONTHS[p[PART_MONTH] - 1]); break;
            case 'd': digits(p[PART_DAY]); break;
            case 'D': digits(p[PART_YEARDAY]); break;
            case 'E': case 'c': case 'e': name(DAYS[p[PART_WEEKDAY] - 1]); break;
            case 'H': digits(p[PART_HOUR]); break;
            case 'h': digits(p[PART_HOUR] % 12 ? p[PART_HOUR] % 12 : 12); break;
            case 'k': digits(p[PART_HOUR] ? p[PART_HOUR] : 24); break;
            case 'K': digits(p[PART_HOUR] % 12); break;
            case 'm': digits(p[PART_MINUTE]); break;
            case 's': digits(p[PART_SECOND]); break;
            case 'S': append(to, later(cut(text_of("%09lld", p[PART_NANO]), 0, least<u64>(n, 9)))); break;
            case 'a': append(to, text(p[PART_HOUR] < 12 ? "AM" : "PM")); break;
            case 'G': append(to, text("AD")); break;
            case 'z': append(to, text(n < 4 ? "GMT" : "Greenwich Mean Time")); break;
            case 'Z': append(to, text("+0000")); break;
            case 'X': append(to, text("Z")); break;
            case 'x': append(to, text(n < 3 ? "+0000" : "+00:00")); break;
            default:
                for (u64 k = 0; k < n; ++k) splice(to, to->count, 0, &u, 1);
                break;
        }
    }
    return to;
}
inline id read_date(const Str* pattern, const Str* s) {
    i64 p[12];
    for (i64& v : p) v = UNDEFINED;
    p[PART_YEAR] = 2000;
    bool late = false, half = false;
    u64 at = 0;
    for (u64 i = 0; i < pattern->count;) {
        const u16 u = unit(pattern, i);
        u64 n = 1;
        if (u == '\'') {
            for (++i; i < pattern->count && unit(pattern, i) != '\''; ++i)
                if (at >= s->count || unit(s, at++) != unit(pattern, i)) return nullptr;
            ++i;
            continue;
        }
        while (i + n < pattern->count && unit(pattern, i + n) == u) ++n;
        i += n;
        const bool letter = (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
        if (!letter) {
            for (u64 k = 0; k < n; ++k)
                if (at >= s->count || unit(s, at++) != u) return nullptr;
            continue;
        }
        const auto word = [&](const char* const* names, u32 count) -> i64 {
            for (u32 k = 0; k < count; ++k)
                for (const u64 most_letters : { strlen(names[k]), u64{ 3 } }) {
                    Str* want = later(cut(text(names[k]), 0, most_letters));
                    if (at + most_letters > s->count || search(s, want, ANCHORED | ANY_CASE, { at, s->count - at }).at == NOT_FOUND) continue;
                    at += most_letters;
                    return k + 1;
                }
            return -1;
        };
        if ((u == 'M' || u == 'L') && n >= 3) {
            if ((p[PART_MONTH] = word(MONTHS, 12)) < 0) return nullptr;
            continue;
        }
        if (u == 'E' || u == 'c') {
            if (word(DAYS, 7) < 0) return nullptr;
            continue;
        }
        if (u == 'a') {
            if (at + 2 > s->count) return nullptr;
            late = (unit(s, at) | 32) == 'p';
            half = true;
            at += 2;
            continue;
        }
        if (u == 'z' || u == 'Z' || u == 'X' || u == 'x') {
            while (at < s->count && !is_space(unit(s, at))) ++at;
            continue;
        }
        const u64 limit = i < pattern->count && unit(pattern, i) >= 'A' && unit(pattern, i) <= 'z' ? n : u == 'y' ? 9 : 2;
        i64 v = 0;
        const u64 from = at;
        while (at < s->count && at - from < limit && unit(s, at) >= '0' && unit(s, at) <= '9') v = v * 10 + unit(s, at++) - '0';
        if (at == from) return nullptr;
        if (u == 'y') p[PART_YEAR] = n == 2 && v < 100 ? v + (v < 50 ? 2000 : 1900) : v;
        else if (u == 'M' || u == 'L') p[PART_MONTH] = v;
        else if (u == 'd') p[PART_DAY] = v;
        else if (u == 'H' || u == 'h') p[PART_HOUR] = v;
        else if (u == 'm') p[PART_MINUTE] = v;
        else if (u == 's') p[PART_SECOND] = v;
    }
    if (at != s->count) return nullptr;
    if (half && p[PART_HOUR] != UNDEFINED) p[PART_HOUR] = p[PART_HOUR] % 12 + (late ? 12 : 0);
    const auto within = [&](u32 i, i64 low, i64 high) { return p[i] == UNDEFINED || (p[i] >= low && p[i] <= high); };
    if (!within(PART_MONTH, 1, 12) || !within(PART_DAY, 1, 31) || !within(PART_HOUR, 0, 23) || !within(PART_MINUTE, 0, 59) || !within(PART_SECOND, 0, 59)) return nullptr;
    return later(new_date(join_date(p)));
}

/// Reads a typed text back; an empty one stands for nothing and is fine.
inline bool read_form(id form, SEL how, id* to, Str* s, id* wrong) {
    const id got = s && s->count ? send(form, how, s) : nullptr;
    if (to) *to = got;
    if (got || !s || !s->count) return true;
    if (wrong) *wrong = text("Formatting error.");
    return false;
}
MACH_FILL(NSFormatter) {
    c.gone([](Form* f) {
        release(f->pattern);
        release(f->before);
        release(f->behind);
        release(f->sign);
    });
    for (const char* n : { "setLocale:", "setTimeZone:", "setCalendar:" }) c.on(n, [](id, SEL, id) {});
    c.on("stringForObjectValue:", [](id, SEL, id o) -> id { return description_of(o); });
    c.on("copyWithZone:", [](id self, SEL, void*) -> id { return retain(self); });
}
MACH_FILL(NSDateFormatter) {
    c.at("localizedStringFromDate:dateStyle:timeStyle:", [](Class, SEL, Date* d, i64 style, i64 time) -> id {
        Form f{};
        f.style = style;
        f.time_style = time;
        return date_text(pattern_of(&f), d->at);
    });
    c.at("dateFormatFromTemplate:options:locale:", [](Class, SEL, id s, u64, id) -> id { return s; });
    c.on("dateFormat", [](Form* self, SEL) -> id { return pattern_of(self); });
    c.on("setDateFormat:", [](Form* self, SEL, id s) { assign(self->pattern, s); });
    c.on("setLocalizedDateFormatFromTemplate:", [](Form* self, SEL, id s) { assign(self->pattern, s); });
    c.on("setDateStyle:", [](Form* self, SEL, i64 v) { self->style = v; });
    c.on("setTimeStyle:", [](Form* self, SEL, i64 v) { self->time_style = v; });
    c.on("dateStyle", [](Form* self, SEL) -> i64 { return self->style; });
    c.on("timeStyle", [](Form* self, SEL) -> i64 { return self->time_style; });
    c.on("setDoesRelativeDateFormatting:", [](id, SEL, bool) {});
    c.on("stringFromDate:", [](Form* self, SEL, Date* d) -> id { return d ? date_text(pattern_of(self), d->at) : nullptr; });
    c.on("stringForObjectValue:", [](Form* self, SEL, id d) -> id { return is_a(d, NSDate) ? date_text(pattern_of(self), static_cast<Date*>(d)->at) : nullptr; });
    c.on("dateFromString:", [](Form* self, SEL, Str* s) -> id { return s ? read_date(pattern_of(self), s) : nullptr; });
    c.on("getObjectValue:forString:errorDescription:", [](id self, SEL, id* to, Str* s, id* wrong) { return read_form(self, SEL_("dateFromString:"), to, s, wrong); });
}

inline Str* number_form(const Form* f, const Number* n) {
    const i64 style = f->style;
    f64 v = real_of(n);
    if (style == 3) v *= 100;
    char digits[400];
    const bool whole = !is_real(type_of(n)) && style != 3;
    const i64 high = f->set_digits ? f->most_digits : style == 1 ? 3 : style == 2 ? 2 : 0, low = f->set_digits ? f->least_digits : style == 2 ? 2 : 0;
    if (style == 4) return text_of("%.*g", 16, v);
    if (whole && !low) snprintf(digits, sizeof(digits), "%lld", whole_of(n));
    else snprintf(digits, sizeof(digits), "%.*f", static_cast<i32>(least<i64>(most(high, low), 60)), v);
    char* point = strchr(digits, '.');
    if (point) {
        char* end = digits + strlen(digits);
        while (end > point + 1 + low && end[-1] == '0') --end;
        if (end == point + 1) --end;
        *end = 0;
        point = strchr(digits, '.');
    }
    Str* to = later(new_text(NSMutableString, 32));
    const char* d = digits;
    if (*d == '-') {
        ++d;
        append(to, text("-"));
    }
    if (f->before) append(to, f->before);
    if (style == 2) append(to, f->sign ? f->sign : text("$"));
    const u64 count = point ? static_cast<u64>(point - d) : strlen(d);
    for (u64 i = count; static_cast<i64>(i) < f->least_whole; ++i) append(to, text("0"));
    for (u64 i = 0; i < count; ++i) {
        const u16 u = static_cast<u8>(d[i]), comma = ',';
        if (i && (count - i) % 3 == 0 && (f->groups || style == 1 || style == 2)) splice(to, to->count, 0, &comma, 1);
        splice(to, to->count, 0, &u, 1);
    }
    if (point) append(to, text(point));
    if (style == 3) append(to, text("%"));
    if (f->behind) append(to, f->behind);
    return to;
}
MACH_FILL(NSNumberFormatter) {
    c.at("localizedStringFromNumber:numberStyle:", [](Class, SEL, Number* n, u64 style) -> id {
        Form f{};
        f.style = static_cast<i64>(style);
        return number_form(&f, n);
    });
    c.on("setNumberStyle:", [](Form* self, SEL, u64 v) {
        self->style = static_cast<i64>(v);
        self->groups = v == 1 || v == 2;
    });
    c.on("numberStyle", [](Form* self, SEL) -> u64 { return static_cast<u64>(self->style); });
    static constexpr auto limit = [](Form* f) {
        if (f->set_digits) return;
        f->set_digits = true;
        f->most_digits = f->style == 1 ? 3 : f->style == 2 ? 2 : 0;
        f->least_digits = f->style == 2 ? 2 : 0;
    };
    c.on("setMinimumFractionDigits:", [](Form* self, SEL, u64 v) {
        limit(self);
        self->least_digits = static_cast<i64>(v);
        self->most_digits = most(self->most_digits, self->least_digits);
    });
    c.on("setMaximumFractionDigits:", [](Form* self, SEL, u64 v) {
        limit(self);
        self->most_digits = static_cast<i64>(v);
        self->least_digits = least(self->most_digits, self->least_digits);
    });
    c.on("setMinimumIntegerDigits:", [](Form* self, SEL, u64 v) { self->least_whole = static_cast<i64>(v); });
    c.on("setUsesGroupingSeparator:", [](Form* self, SEL, bool v) { self->groups = v; });
    c.on("setPositivePrefix:", [](Form* self, SEL, id s) { assign(self->before, s); });
    c.on("setPositiveSuffix:", [](Form* self, SEL, id s) { assign(self->behind, s); });
    c.on("setCurrencySymbol:", [](Form* self, SEL, id s) { assign(self->sign, s); });
    for (const char* n : { "setGroupingSeparator:", "setDecimalSeparator:", "setCurrencyCode:", "setPositiveFormat:" }) c.on(n, [](id, SEL, id) {});
    for (const char* n : { "setAllowsFloats:", "setLenient:", "setGeneratesDecimalNumbers:" }) c.on(n, [](id, SEL, bool) {});
    for (const char* n : { "setMinimum:", "setMaximum:" }) c.on(n, [](id, SEL, id) {});
    c.on("stringFromNumber:", [](Form* self, SEL, Number* n) -> id { return n ? number_form(self, n) : nullptr; });
    c.on("stringForObjectValue:", [](Form* self, SEL, id n) -> id { return is_a(n, NSNumber) ? number_form(self, static_cast<Number*>(n)) : nullptr; });
    c.on("getObjectValue:forString:errorDescription:", [](id self, SEL, id* to, Str* s, id* wrong) { return read_form(self, SEL_("numberFromString:"), to, s, wrong); });
    c.on("numberFromString:", [](Form* self, SEL, Str* s) -> id {
        if (!s) return nullptr;
        Str* plain = later(cut(s, 0, s->count, NSMutableString));
        replace_all(plain, text(","), text(""), 0, { 0, plain->count });
        const char* b = bytes_of(plain);
        while (*b == ' ' || *b == '$') ++b;
        char* end = nullptr;
        const f64 v = strtod(b, &end);
        if (end == b || (*end && *end != '%' && *end != ' ')) return nullptr;
        if (self->style == 3) return number(v / 100);
        for (const char* p = b; p < end; ++p)
            if (*p == '.' || *p == 'e' || *p == 'E') return number(v);
        return number(static_cast<i64>(strtol(b, nullptr, 10)));
    });
}
MACH_FILL(NSByteCountFormatter) {
    static constexpr auto size_text = [](i64 n) -> id {
        static constexpr const char* UNITS[] = { "bytes", "KB", "MB", "GB", "TB" };
        f64 v = static_cast<f64>(n);
        u32 i = 0;
        for (; v >= 1000 && i < 4; ++i) v /= 1000;
        if (n == 0) return text("Zero KB");
        return text_of(i < 2 || v >= 100 ? "%.0f %s" : i == 2 ? "%.1f %s" : "%.2f %s", v, UNITS[i]);
    };
    c.at("stringFromByteCount:countStyle:", [](Class, SEL, i64 n, i64) -> id { return size_text(n); });
    c.on("stringFromByteCount:", [](id, SEL, i64 n) -> id { return size_text(n); });
}

/// Text with marks: stretches one after the other, each with its own list of marks.
inline void add_run(List<Run>& to, u64 count, Dict* facts) {
    if (!count) return;
    if (to.count) {
        Run& last = to.last();
        if (last.facts == facts || ((!last.facts || !last.facts->count) && (!facts || !facts->count)) || (last.facts && facts && equal(last.facts, facts))) {
            last.count += count;
            return;
        }
    }
    to.push({ count, keep(facts) });
}
inline void drop_runs(List<Run>& r) {
    for (Run& x : r) release(x.facts);
    r.drop();
}
inline void change_runs(Styled* s, Range at, u64 fresh, const List<Run>* with) {
    List<Run> next{};
    u64 from = 0;
    const auto part = [&](u64 a, u64 b) {
        u64 p = 0;
        for (const Run& r : s->runs) {
            const u64 x = most(a, p), y = least(b, p + r.count);
            if (x < y) add_run(next, y - x, r.facts);
            p += r.count;
        }
        from = p;
    };
    Dict* near = nullptr;
    u64 p = 0;
    for (const Run& r : s->runs) {
        if (p <= at.at && (at.at < p + r.count || !near)) near = r.facts;
        if (at.count == 0 && p < at.at && at.at <= p + r.count) near = r.facts;
        p += r.count;
    }
    part(0, at.at);
    if (with)
        for (const Run& r : *with) add_run(next, r.count, r.facts);
    else add_run(next, fresh, near);
    part(at.at + at.count, ~0ull);
    drop_runs(s->runs);
    s->runs = next;
}
inline const Run* run_at(const Styled* s, u64 at, Range* r) {
    u64 p = 0;
    for (const Run& x : s->runs) {
        if (at < p + x.count) {
            if (r) *r = { p, x.count };
            return &x;
        }
        p += x.count;
    }
    return nullptr;
}
template <class Change>
void mark(Styled* s, Range at, Change change) {
    if (at.at > s->text->count || at.count > s->text->count - at.at) raise("NSRangeException", "NSMutableRLEArray objectAtIndex:effectiveRange:: Out of bounds");
    List<Run> with{};
    u64 p = 0;
    for (const Run& r : s->runs) {
        const u64 x = most(at.at, p), y = least(at.at + at.count, p + r.count);
        if (x < y) add_run(with, y - x, change(r.facts));
        p += r.count;
    }
    change_runs(s, at, 0, &with);
    drop_runs(with);
}
inline Dict* copied(const Dict* d) {
    Dict* to = later(new_dict());
    each(d, [&](id k, id v) { put(to, k, v); });
    return to;
}
inline Styled* new_styled(const Str* s, Dict* facts, Kind& k = NSAttributedString) {
    Styled* t = make<Styled>(k);
    t->text = s ? cut(s, 0, s->count, NSMutableString) : new_text(NSMutableString, 0);
    add_run(t->runs, t->text->count, facts ? copied(facts) : nullptr);
    return t;
}
inline Styled* part_of(const Styled* s, Range r, Kind& k = NSAttributedString) {
    if (r.at > s->text->count || r.count > s->text->count - r.at) raise("NSRangeException", "NSConcreteAttributedString attributedSubstringFromRange: Out of bounds");
    Styled* t = make<Styled>(k);
    t->text = cut(s->text, r.at, r.count, NSMutableString);
    u64 p = 0;
    for (const Run& x : s->runs) {
        const u64 a = most(r.at, p), b = least(r.at + r.count, p + x.count);
        if (a < b) add_run(t->runs, b - a, x.facts);
        p += x.count;
    }
    return t;
}
inline void edited(Styled* s, u64 how, Range at, i64 more) {
    const SEL name = SEL_("edited:range:changeInLength:");
    if (answers(s, name)) send<void>(s, name, how, at, more);
}
inline void replace(Styled* s, Range at, const Str* with, const Styled* styled) {
    if (at.at > s->text->count || at.count > s->text->count - at.at) raise("NSRangeException", "NSMutableRLEArray replaceObjectsInRange:withObject:length:: Out of bounds");
    const Units u(with);
    change_runs(s, at, u.list.count, styled ? &styled->runs : nullptr);
    splice(s->text, at.at, at.count, u.list.at, u.list.count);
    edited(s, 3, at, static_cast<i64>(u.list.count) - static_cast<i64>(at.count));
}

MACH_FILL(NSAttributedString) {
    c.gone([](Styled* s) {
        release(s->text);
        drop_runs(s->runs);
    });
    c.on("init", [](Styled* self, SEL) -> id {
        if (!self->text) self->text = new_text(NSMutableString, 0);
        return self;
    });
    c.on("initWithString:", [](Styled* self, SEL, Str* s) -> id {
        self->text = cut(s, 0, s->count, NSMutableString);
        add_run(self->runs, s->count, nullptr);
        return self;
    });
    c.on("initWithString:attributes:", [](Styled* self, SEL, Str* s, Dict* d) -> id {
        self->text = cut(s, 0, s->count, NSMutableString);
        add_run(self->runs, s->count, d ? copied(d) : nullptr);
        return self;
    });
    c.on("initWithAttributedString:", [](Styled* self, SEL, Styled* o) -> id {
        self->text = cut(o->text, 0, o->text->count, NSMutableString);
        for (const Run& r : o->runs) add_run(self->runs, r.count, r.facts);
        return self;
    });
    c.on("copyWithZone:", [](Styled* self, SEL, void*) -> id { return is_a(self, NSMutableAttributedString) ? static_cast<id>(part_of(self, { 0, self->text->count })) : retain(self); });
    c.on("mutableCopyWithZone:", [](Styled* self, SEL, void*) -> id { return part_of(self, { 0, self->text->count }, NSMutableAttributedString); });
    c.on("string", [](Styled* self, SEL) -> id { return later(cut(self->text, 0, self->text->count)); });
    c.on("length", [](Styled* self, SEL) -> u64 { return self->text->count; });
    c.on("attributesAtIndex:effectiveRange:", [](Styled* self, SEL, u64 at, Range* r) -> id {
        const Run* x = run_at(self, at, r);
        if (!x) raise("NSRangeException", "NSConcreteAttributedString attributesAtIndex:effectiveRange:: Out of bounds");
        return x->facts ? x->facts : later(new_dict());
    });
    c.on("attribute:atIndex:effectiveRange:", [](Styled* self, SEL, id name, u64 at, Range* r) -> id {
        const Run* x = run_at(self, at, r);
        if (!x) raise("NSRangeException", "NSConcreteAttributedString attribute:atIndex:effectiveRange:: Out of bounds");
        return value_of(x->facts, name);
    });
    c.on("attributedSubstringFromRange:", [](Styled* self, SEL, Range r) -> id { return later(part_of(self, r)); });
    c.on("isEqualToAttributedString:", [](Styled* self, SEL, Styled* o) {
        if (!o || !same(self->text, o->text) || self->runs.count != o->runs.count) return false;
        for (u64 i = 0; i < self->runs.count; ++i)
            if (self->runs[i].count != o->runs[i].count || !(self->runs[i].facts == o->runs[i].facts || equal(self->runs[i].facts, o->runs[i].facts))) return false;
        return true;
    });
    c.on("isEqual:", [](id self, SEL, id o) { return is_a(o, NSAttributedString) && send<bool>(self, SEL_("isEqualToAttributedString:"), o); });
    c.on("hash", [](Styled* self, SEL) -> u64 { return hash_of(self->text); });
    c.on("description", [](Styled* self, SEL) -> id { return later(cut(self->text, 0, self->text->count)); });
    c.on("enumerateAttribute:inRange:options:usingBlock:", [](Styled* self, SEL, id name, Range in, u64, void* block) {
        signed char stop = 0;
        for (u64 at = in.at; at < in.at + in.count && !stop;) {
            Range r;
            const Run* x = run_at(self, at, &r);
            if (!x) return;
            const id v = value_of(x->facts, name);
            u64 end = r.at + r.count;
            while (end < in.at + in.count) {
                Range more;
                const Run* y = run_at(self, end, &more);
                if (!y || !(value_of(y->facts, name) == v || equal(value_of(y->facts, name), v))) break;
                end = more.at + more.count;
            }
            end = least(end, in.at + in.count);
            call_block(block, v, Range{ at, end - at }, &stop);
            at = end;
        }
    });
    c.on("enumerateAttributesInRange:options:usingBlock:", [](Styled* self, SEL, Range in, u64, void* block) {
        signed char stop = 0;
        for (u64 at = in.at; at < in.at + in.count && !stop;) {
            Range r;
            const Run* x = run_at(self, at, &r);
            if (!x) return;
            const u64 end = least(r.at + r.count, in.at + in.count);
            call_block(block, static_cast<id>(x->facts ? x->facts : later(new_dict())), Range{ at, end - at }, &stop);
            at = end;
        }
    });
}
MACH_FILL(NSMutableAttributedString) {
    c.on("mutableString", [](Styled* self, SEL) -> id { return self->text; });
    c.on("setAttributes:range:", [](Styled* self, SEL, Dict* d, Range r) {
        Dict* facts = d ? copied(d) : nullptr;
        mark(self, r, [&](Dict*) { return facts; });
        edited(self, 1, r, 0);
    });
    c.on("addAttribute:value:range:", [](Styled* self, SEL, id name, id value, Range r) {
        mark(self, r, [&](Dict* had) {
            Dict* d = copied(had);
            put(d, name, value);
            return d;
        });
        edited(self, 1, r, 0);
    });
    c.on("addAttributes:range:", [](Styled* self, SEL, Dict* more, Range r) {
        mark(self, r, [&](Dict* had) {
            Dict* d = copied(had);
            each(more, [&](id k, id v) { put(d, k, v); });
            return d;
        });
        edited(self, 1, r, 0);
    });
    c.on("removeAttribute:range:", [](Styled* self, SEL, id name, Range r) {
        mark(self, r, [&](Dict* had) {
            Dict* d = copied(had);
            take_out(d, name);
            return d;
        });
        edited(self, 1, r, 0);
    });
    c.on("replaceCharactersInRange:withString:", [](Styled* self, SEL, Range r, Str* s) { replace(self, r, s, nullptr); });
    c.on("replaceCharactersInRange:withAttributedString:", [](Styled* self, SEL, Range r, Styled* s) { replace(self, r, s->text, s); });
    c.on("insertAttributedString:atIndex:", [](Styled* self, SEL, Styled* s, u64 at) { replace(self, { at, 0 }, s->text, s); });
    c.on("appendAttributedString:", [](Styled* self, SEL, Styled* s) { replace(self, { self->text->count, 0 }, s->text, s); });
    c.on("setAttributedString:", [](Styled* self, SEL, Styled* s) { replace(self, { 0, self->text->count }, s->text, s); });
    c.on("deleteCharactersInRange:", [](Styled* self, SEL, Range r) { replace(self, r, nullptr, nullptr); });
    for (const char* n : { "beginEditing", "endEditing" }) c.on(n, [](id, SEL) {});
}

}
