extern "C" {
double strtod(const char*, char**);
float strtof(const char*, char**);
double pow(double, double);
double lgamma(double);
unsigned long strftime(char*, unsigned long, const char*, const struct tm*);
int isalpha(int);
int isdigit(int);
int isxdigit(int);
int ispunct(int);
int iscntrl(int);
int isprint(int);
}

namespace {

u64 raw(double x) { return pehost::precise::bits_of(x); }
double cooked(u64 b) { return pehost::precise::from_bits(b); }

u32 raw_float(float x) {
    u32 b;
    __builtin_memcpy(&b, &x, 4);
    return b;
}

u32 parse_mismatches(const char* s) {
    char* a;
    char* b;
    double want = ::strtod(s, &a), got = pehost::ucrt::strtod(s, &b);
    bool same_value = want != want ? got != got : raw(want) == raw(got);
    u32 bad = !same_value || a != b;
    float want_f = ::strtof(s, &a), got_f = pehost::ucrt::strtof(s, &b);
    bad += !(want_f != want_f ? got_f != got_f : raw_float(want_f) == raw_float(got_f)) || a != b;
    u16 wide[1300];
    u32 n = 0;
    for (; s[n] && n < 1299; ++n) wide[n] = static_cast<u8>(s[n]);
    wide[n] = 0;
    u16* end;
    double w = pehost::ucrt::wcstod(wide, &end);
    bad += (got == got && raw(w) != raw(got)) || static_cast<u64>(end - wide) != pehost::decimal::parse(s, pehost::decimal::BINARY64).used;
    return bad;
}

void number_tests() {
    namespace u = pehost::ucrt;
    namespace crt = pehost::msvcrt;
    static const char* const fixed[] = {
        "", ".", " ", "+", "-.", "0", "-0", "0x", "0x.", "0x1", "0x.8p1", "0x1p-1074", "0x1p-1075", "0x1.8p-1075", "0x1.fffffffffffff8p1023", "0x1.fffffffffffff7ffp1023", "inf", "-INFINITY", "infin", "nan", "nan(", "nan(12)", "nan(a b)", "1e", "1e+",
        "1e400", "-1e400", "1e-400", "2.4703282292062327e-324", "2.4703282292062328e-324", "1.7976931348623158e308", "1.7976931348623159e308", "9007199254740993", "9007199254740992.99999", "1e23", "0e999999999999", "1e99999999999999999999", "0.000e5x",
        "12.5.6", "\t\n 3.25abc", "0x1.8q", "1p3", "5e-324", "2.2250738585072011e-308", "3.4028235677973366e38", "3.4028235677973365e38", "7.0064923216240854e-46", "7.0064923216240853e-46",
    };
    u32 bad = 0;
    for (const char* s : fixed) bad += parse_mismatches(s);
    expect(bad == 0, "strtod, strtof and wcstod agree with libc on limits, halfway cases, hexadecimal, infinities, NaNs and malformed text");

    static char text[1400];
    bad = 0;
    u32 rounds = g_quick ? 2000 : 20000;
    for (u32 i = 0; i < rounds; ++i) {
        u64 b = rnd();
        if (((b >> 52) & 0x7FF) == 0x7FF) b &= ~(1ull << 62);
        if (i % 4 == 1) b &= (1ull << 52) - 1;
        ::snprintf(text, sizeof(text), i & 1 ? "%.17g" : "%.*e", static_cast<int>(below(20)), cooked(b));
        if (i & 1) ::snprintf(text, sizeof(text), "%.17g", cooked(b));
        bad += parse_mismatches(text);
        if (i % 16 == 0) {
            ::snprintf(text, sizeof(text), i % 32 ? "%.800Le" : "%.780Le", (static_cast<long double>(cooked(b)) + static_cast<long double>(cooked(b + 1))) / 2);
            bad += parse_mismatches(text);
            char* mark = ::strchr(text, 'e');
            mark[-1] = '1';
            bad += parse_mismatches(text);
        }
        if (i % 16 == 1) {
            u32 n = 0, length = 1 + static_cast<u32>(below(1100));
            for (u32 k = 0; k < length; ++k) {
                if (k == length / 2) text[n++] = '.';
                text[n++] = static_cast<char>('0' + below(10));
            }
            ::snprintf(text + n, 40, "e%d", static_cast<int>(below(2000)) - 1200);
            bad += parse_mismatches(text);
        }
    }
    expect(bad == 0, "and on random doubles, exact halfway points between neighbours, points just above them and numbers of up to 1,100 digits");

    char* end;
    crt::errno_ref() = 0;
    bool range = u::strtod("1e999", &end) == cooked(0x7FF0000000000000ull) && crt::errno_ref() == crt::ERR_RANGE;
    crt::errno_ref() = 0;
    range = range && u::strtod("1e-999", nullptr) == 0 && crt::errno_ref() == crt::ERR_RANGE;
    crt::errno_ref() = 0;
    range = range && u::strtof("1e39", nullptr) == __builtin_inff() && crt::errno_ref() == crt::ERR_RANGE;
    crt::errno_ref() = 0;
    range = range && u::strtod("1.5", nullptr) == 1.5 && u::strtod("5e-324", nullptr) != 0 && crt::errno_ref() == 0;
    expect(range, "overflow and underflow to zero set ERANGE, ordinary and subnormal results do not");

    bad = 0;
    static char want[2600], got[2600];
    for (u32 i = 0; i < rounds; ++i) {
        u64 b = rnd();
        double v = cooked(b);
        if (((b >> 52) & 0x7FF) == 0x7FF) v = 0;
        if (i % 6 == 1) v = static_cast<double>(static_cast<i64>(b >> (b & 63)));
        if (i % 6 == 2) v = static_cast<double>(b % 100000) / 8;
        if (i % 6 == 3) v = cooked(b & ((1ull << 52) - 1));
        if (i % 6 == 4) v = static_cast<double>(b % 2000001) / 1000;
        char f[40];
        u32 n = 0;
        f[n++] = '%';
        for (char c : "-+ #0")
            if (c && below(3) == 0) f[n++] = c;
        if (below(2)) n += static_cast<u32>(::snprintf(f + n, 8, "%d", static_cast<int>(below(60))));
        char conv = "eEfFgGaA"[below(8)];
        if (below(2) || conv == 'a' || conv == 'A') n += static_cast<u32>(::snprintf(f + n, 8, ".%d", static_cast<int>(below(i % 8 ? 25 : 1100))));
        f[n++] = conv;
        f[n] = 0;
        ::snprintf(want, sizeof(want), f, v);
        i32 r = snp(2, got, sizeof(got), f, v);
        bad += !same(want, got) || static_cast<u64>(r) != crt::strlen(want);
    }
    expect(bad == 0, "e, f, g and a conversions agree with libc over random flags, widths, precisions up to 1,100 and values");
    snp(2, got, sizeof(got), "%f|%5g|%-6E|%06f|%a|%g|%F", cooked(0x7FF0000000000000ull), cooked(0xFFF0000000000000ull), cooked(0x7FF8000000000000ull), cooked(0x7FF0000000000000ull), 1.0, cooked(0xFFF8000000000000ull), cooked(0x7FF0000000000001ull));
    expect(same(got, "inf| -inf|NAN   |   inf|0x1.0000000000000p+0|-nan(ind)|NAN(SNAN)"), "infinities and NaNs use the universal runtime's spellings and are not padded with zeros");
    ms_sprintf(got, "%e|%.2e", 1.5, 1e-7);
    expect(same(got, "1.500000e+000|1.00e-007") && ms_sprintf(got, "%f", cooked(0x7FF0000000000000ull)) == -1, "the older runtime writes three exponent digits and refuses infinities, whose spelling is not documented for every precision");
    static const u16 hello[] = { 'w', 'i', 'd', 'e', 0 };
    static const u16 far_away[] = { 0x20B9, 0 };
    snp(2, got, sizeof(got), "%ls|%S|%.2ls|%6ls|%lc|%hs", hello, hello, hello, hello, 'x', "n");
    expect(same(got, "wide|wide|wi|  wide|x|n") && snp(2, got, sizeof(got), "%ls", far_away) == -1, "wide text is narrowed in the C locale and a character outside it is an error");

    bad = 0;
    for (u32 i = 0; i < rounds; ++i) {
        double x = i & 1 ? cooked(rnd() & ~(1ull << 63)) : static_cast<double>(below(4000)) / 16 - 100;
        double y = i & 1 ? static_cast<double>(static_cast<i64>(rnd())) * 0x1p-61 : static_cast<double>(below(200)) - 100;
        double a = u::pow(x, y), b = ::pow(x, y);
        i64 gap = static_cast<i64>(raw(a) - raw(b));
        if (!(a != a && b != b) && (gap > 1 || gap < -1)) ++bad;
        x = i & 1 ? static_cast<double>(below(1u << 30)) * 0x1p-22 : static_cast<double>(below(1u << 30)) * -0x1p-23;
        a = u::lgamma(x);
        b = ::lgamma(x);
        double gap_g = a > b ? a - b : b - a, size = b < 0 ? -b : b;
        if (a != b && gap_g > (size < 1 ? 1 : size) * 4e-15) ++bad;
    }
    expect(bad == 0, "pow is within one unit in the last place of libm and lgamma within its error");
    static const double special[] = { 0.0, -0.0, 1, -1, 2, -2, 3, -3, 0.5, -0.5, __builtin_inf(), -__builtin_inf(), __builtin_nan(""), 0x1p53, -0x1p53, 0x1p1023, 0x1p-1074, 1e308, -7, 1e-300 };
    bad = 0;
    for (double x : special)
        for (double y : special) {
            double a = u::pow(x, y), b = ::pow(x, y);
            i64 gap = static_cast<i64>(raw(a) - raw(b));
            bad += !(a != a && b != b) && (gap > 1 || gap < -1);
        }
    expect(bad == 0, "pow follows the C standard on zeros, infinities, NaNs, negative bases and odd exponents");
    crt::errno_ref() = 0;
    bool faults = u::pow(-2, 0.5) != u::pow(-2, 0.5) && crt::errno_ref() == crt::ERR_DOM;
    faults = faults && u::pow(0, -1) == __builtin_inf() && crt::errno_ref() == crt::ERR_RANGE;
    crt::errno_ref() = 0;
    faults = faults && u::powf(1e30f, 2) == __builtin_inff() && crt::errno_ref() == crt::ERR_RANGE && u::powf(3, 4) == 81;
    crt::errno_ref() = 0;
    faults = faults && u::lgamma(-3) == __builtin_inf() && crt::errno_ref() == crt::ERR_RANGE && u::lgammaf(1) == 0 && u::lgammal(3) == ::lgamma(3);
    expect(faults, "a domain error sets EDOM, a pole or an overflow sets ERANGE, for double and for float");
    expect(u::_dclass(1) == -1 && u::_dclass(-0.0) == 0 && u::_dclass(5e-324) == -2 && u::_dclass(__builtin_inf()) == 1 && u::_dclass(__builtin_nan("")) == 2 && u::_fdclass(1) == -1 && u::_fdclass(0) == 0 && u::_fdclass(1e-45f) == -2 &&
               u::_fdclass(__builtin_inff()) == 1 && u::_fdclass(__builtin_nanf("")) == 2 && u::_dsign(-0.0) && !u::_dsign(0.0) && u::_fdsign(-1) && !u::_fdsign(1),
           "values are classified with the numbers from the public header");
}

void locale_tests() {
    namespace u = pehost::ucrt;
    namespace crt = pehost::msvcrt;
    const u16* t = u::__pctype_func();
    u32 bad = t[-1] != 0;
    for (i32 c = 0; c < 256; ++c) {
        auto is = [&](u16 mask) { return (t[c] & mask) != 0; };
        bad += is(0x103) != (::isalpha(c) != 0) || is(0x1) != (::isupper(c) != 0) || is(0x2) != (::islower(c) != 0) || is(0x4) != (::isdigit(c) != 0) || is(0x80) != (::isxdigit(c) != 0) || is(0x8) != (::isspace(c) != 0) ||
               is(0x10) != (::ispunct(c) != 0) || is(0x20) != (::iscntrl(c) != 0) || is(0x40 | 0x10 | 0x103 | 0x4) != (::isprint(c) != 0);
    }
    expect(bad == 0, "the character class table agrees with libc for EOF and every byte");

    struct HostTm {
        u::Tm t;
        long offset;
        const char* zone;
    };
    static const char* const formats[] = { "%a|%A|%b|%B|%h", "%c", "%C|%y|%Y", "%d|%e|%D|%F", "%g|%G|%V", "%H|%I|%M|%S|%p", "%j|%m|%n%t%%", "%r|%R|%T|%X|%x", "%u|%w|%U|%W" };
    static const i32 before[12] = { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
    bad = 0;
    char want[200], got[200];
    for (i32 year = 1970; year < 2110; ++year) {
        bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        i64 days = (year - 1970) * 365ll + (year - 1969) / 4 - (year - 1901) / 100 + (year - 1601) / 400;
        for (u32 k = 0; k < 40; ++k) {
            i32 yday = k < 7 ? static_cast<i32>(k) : k < 14 ? (leap ? 366 : 365) - 1 - static_cast<i32>(k - 7) : static_cast<i32>(below(365));
            i32 mon = 11;
            while (before[mon] + (leap && mon > 1) > yday) --mon;
            HostTm h{ { static_cast<i32>(below(61)), static_cast<i32>(below(60)), static_cast<i32>(below(24)), yday - before[mon] - (leap && mon > 1) + 1, mon, year - 1900, static_cast<i32>((days + yday + 4) % 7), yday, 0 }, 0, "UTC" };
            for (const char* f : formats) {
                unsigned long n = ::strftime(want, sizeof(want), f, reinterpret_cast<const struct tm*>(&h));
                bad += u::_Strftime(got, sizeof(got), f, &h.t, nullptr) != n || !same(want, got);
            }
        }
    }
    expect(bad == 0, "strftime agrees with libc in the C locale for 5,600 dates, the first and last week of every year from 1970 to 2109 included");
    u::Tm day{ 5, 4, 3, 2, 0, 126, 5, 1, 0 };
    expect(u::strftime(got, sizeof(got), "%#d %#m %#H %#j %z %Z", &day) == 17 && same(got, "2 1 3 2 +0000 UTC"), "a number sign drops leading zeros and the time zone is UTC");
    crt::errno_ref() = 0;
    bool limits = u::strftime(got, 4, "%Y", &day) == 0 && got[0] == 0 && crt::errno_ref() == crt::ERR_RANGE && u::strftime(got, 5, "%Y", &day) == 4;
    limits = limits && u::strftime(got, sizeof(got), "%Q", &day) == 0 && crt::errno_ref() == crt::ERR_INVAL;
    day.mon = 12;
    limits = limits && u::strftime(got, sizeof(got), "%B", &day) == 0 && crt::errno_ref() == crt::ERR_INVAL;
    expect(limits, "a buffer that is too small is ERANGE, an unknown specifier and a month out of range are EINVAL");
    day.mon = 0;
    static const u16 wide_format[] = { '%', 'Y', '-', 0x20B9, 0 };
    u16 wide[16];
    expect(u::_Wcsftime(wide, 16, wide_format, &day, nullptr) == 6 && wide[0] == '2' && wide[5] == 0x20B9 && wide[6] == 0, "the wide form keeps characters that are not specifiers");

    char* days = u::_Getdays();
    char* months = u::_Getmonths();
    u16* wide_days = u::_W_Getdays();
    void* names = u::_Gettnames();
    expect(same(days, ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday") && contains(months, ":Jan:January:Feb:February:") && contains(months, ":May:May:Jun:June:") && wide_days[0] == ':' && wide_days[5] == 'S' && names,
           "the day and month lists have the layout the standard library splits");
    crt::free(days);
    crt::free(months);
    crt::free(wide_days);
    crt::free(names);
    expect(u::___lc_locale_name_func()[1] == nullptr && u::___lc_collate_cp_func() == 0 && u::__strncnt("abc", 2) == 2 && u::__strncnt("abc", 9) == 3, "the C locale has no name and no code page");
}

struct Pmd {
    i32 a, b, c;
};

PEHOST_WINAPI i32 new_handler(u64 bytes) { return bytes < 100; }

void runtime_tests() {
    namespace u = pehost::ucrt;
    namespace crt = pehost::msvcrt;
    char buffer[8];
    auto secure = [&](u64 room, const char* f, auto... args) {
        struct Call {
            PEHOST_WINAPI static i32 go(char* to, u64 n, const char* text, ...) {
                pehost::fmt::VaList ap;
                __builtin_ms_va_start(ap, text);
                i32 r = pehost::ucrt::__stdio_common_vsprintf_s(0, to, n, text, nullptr, ap);
                __builtin_ms_va_end(ap);
                return r;
            }
        };
        return Call::go(buffer, room, f, args...);
    };
    bool ok = secure(8, "%d", 1234567) == 7 && same(buffer, "1234567");
    ok = ok && secure(8, "%d", 12345678) == -1 && buffer[0] == 0 && crt::errno_ref() == crt::ERR_RANGE;
    expect(ok, "the checked sprintf fits exactly, and empties the buffer when the text and its end do not fit");
    u::_set_new_handler(nullptr);
    ok = u::_callnewh(5) == 0 && crt::errno_ref() == crt::ERR_NOMEM && u::_set_new_handler(reinterpret_cast<void*>(&new_handler)) == nullptr && u::_callnewh(5) == 1 && u::_callnewh(500) == 0;
    ok = ok && u::_set_new_handler(nullptr) == reinterpret_cast<void*>(&new_handler);
    expect(ok, "the new handler is asked and its answer is passed on");
    u32 a = 0, b = 0, c = 0;
    expect(u::rand_s(&a) == 0 && u::rand_s(&b) == 0 && u::rand_s(&c) == 0 && !(a == b && b == c) && u::rand_s(nullptr) == crt::ERR_INVAL, "rand_s returns the processor's random numbers");
    static const i32 offsets[] = { 0, 40 };
    struct {
        u64 first;
        const i32* table;
    } object{ 0, offsets };
    Pmd plain{ 12, -1, 0 }, shared{ 4, 8, 4 };
    u8* base = reinterpret_cast<u8*>(&object);
    expect(pehost::vcrt::__AdjustPointer(base, reinterpret_cast<const pehost::vcrt::MemberPointer*>(&plain)) == base + 12 && pehost::vcrt::__AdjustPointer(base, reinterpret_cast<const pehost::vcrt::MemberPointer*>(&shared)) == base + 4 + 8 + 40,
           "a pointer to a base class is adjusted directly and through a virtual base table");
}

bool put_text(const char* name, const char* text, u64 n) {
    namespace crt = pehost::msvcrt;
    crt::File* f = crt::fopen(name, "wb");
    if (!f) return false;
    bool ok = crt::fwrite(text, 1, n, f) == n;
    return crt::fclose(f) == 0 && ok;
}

u64 take_text(const char* name, char* text, u64 room) {
    namespace crt = pehost::msvcrt;
    crt::File* f = crt::fopen(name, "rb");
    if (!f) return ~0ull;
    u64 n = crt::fread(text, 1, room - 1, f);
    text[n] = 0;
    crt::fclose(f);
    return n;
}

}

namespace pehost::msvcrt {

void stream_tests() {
    static pehost::Runtime rt = g_recording;
    rt.fs_open = &mem_fs_open;
    rt.fs_create = &mem_fs_create;
    rt.fs_read = &mem_fs_read;
    rt.fs_write = &mem_fs_write;
    rt.fs_resize = &mem_fs_resize;
    rt.fs_close = &mem_fs_close;
    rt.fs_stat = &mem_fs_stat;
    rt.fs_remove = &mem_fs_remove;
    rt.fs_rename = &mem_fs_rename;
    rt.fs_entry = &mem_fs_entry;
    pehost::g_runtime = &rt;
    mem_reset();
    reset_streams();
    static char text[9000], back[9000];

    errno_ref() = 0;
    bool ok = fopen("none", "r") == nullptr && errno_ref() == ERR_NOENT;
    ok = ok && fopen("x", "q") == nullptr && errno_ref() == ERR_INVAL && fopen("x", "r++") == nullptr && fopen("x", "rbt") == nullptr && fopen("x", "rx") == nullptr && fopen("x", "r,ccs=UTF-8") == nullptr && _fsopen("x", "w", 5) == nullptr;
    expect(ok, "opening a missing file is ENOENT, and a malformed mode or sharing flag is EINVAL");

    File* f = fopen("t", "w");
    ok = f && fputs("one\ntwo\r\n", f) == 0 && _ftelli64(f) == 11 && fputc('z', f) == 'z' && fclose(f) == 0 && take_text("t", back, sizeof(back)) == 12 && same(back, "one\r\ntwo\r\r\nz");
    expect(ok, "a text stream writes a line feed as two characters and ftell counts both");
    f = fopen("t", "r");
    ok = f && fgets(back, 100, f) == back && same(back, "one\n") && ftell(f) == 5 && fgets(back, 100, f) && same(back, "two\r\n") && fgetc(f) == 'z' && !feof(f) && fgetc(f) == EOF_VALUE && feof(f) && !ferror(f);
    ok = ok && fputc('q', f) == EOF_VALUE && ferror(f) && errno_ref() == ERR_BADF;
    if (f) rewind(f);
    ok = ok && !ferror(f) && !feof(f) && fgetc(f) == 'o' && fclose(f) == 0;
    expect(ok, "a text stream reads it back as one, the end and errors are reported and rewind clears them");
    put_text("t", "ab\x1a" "cd", 5);
    f = fopen("t", "r");
    ok = f && fgetc(f) == 'a' && fgetc(f) == 'b' && fgetc(f) == EOF_VALUE && feof(f) && fgetc(f) == EOF_VALUE && fseek(f, 3, 0) == 0 && fgetc(f) == 'c' && fclose(f) == 0;
    expect(ok && take_text("t", back, sizeof(back)) == 5, "control-Z ends a text stream and not a binary one");

    f = fopen("a", "a+b");
    ok = f && fwrite("12345", 1, 5, f) == 5 && fseek(f, 0, 0) == 0 && fgetc(f) == '1' && fseek(f, 1, 0) == 0 && fwrite("67", 1, 2, f) == 2 && ftell(f) == 7 && fclose(f) == 0;
    ok = ok && take_text("a", back, sizeof(back)) == 7 && same(back, "1234567") && fopen("a", "wx") == nullptr && errno_ref() == ERR_EXIST;
    expect(ok, "an append stream always writes at the end and exclusive creation refuses an existing file");

    f = fopen("u", "w+b");
    ok = f && ungetc('q', f) == 'q' && fgetc(f) == 'q' && fgetc(f) == EOF_VALUE && ungetc(EOF_VALUE, f) == EOF_VALUE && fclose(f) == 0;
    put_text("u", "xyz", 3);
    f = fopen("u", "rb");
    ok = ok && f && fgetc(f) == 'x' && ungetc('Q', f) == 'Q' && ftell(f) == 0 && fgetc(f) == 'Q' && fgetc(f) == 'y' && fgetc(f) == 'z' && fgetc(f) == EOF_VALUE && ungetc('e', f) == 'e' && !feof(f) && fgetc(f) == 'e' && fclose(f) == 0;
    expect(ok, "one character can be pushed back, before the first read too, and it clears the end mark");

    f = fopen("w", "w+b");
    ok = f && fputwc(0x20B9, f) == 0x20B9 && fputwc('a', f) == 'a' && fseek(f, 0, 0) == 0 && fgetwc(f) == 0x20B9 && ungetwc(0x1234, f) == 0x1234 && fgetwc(f) == 0x1234 && fgetwc(f) == 'a' && fgetwc(f) == WIDE_EOF && fclose(f) == 0;
    f = fopen("w", "w");
    ok = ok && f && fputwc('a', f) == 'a' && fputwc(0x20B9, f) == WIDE_EOF && errno_ref() == ERR_ILSEQ && ferror(f) && fclose(f) == 0 && take_text("w", back, sizeof(back)) == 1;
    expect(ok, "wide characters are two bytes in a binary stream and one in a text stream, where others are EILSEQ");

    char** base;
    char** pointer;
    i32* count;
    f = fopen("d", "wb");
    ok = f && _get_stream_buffer_pointers(f, &base, &pointer, &count) == 0 && *count == 0 && fputc('a', f) == 'a' && *count == STREAM_BUFFER - 1 && *pointer == *base + 1;
    if (ok) {
        for (u32 i = 0; i < 9; ++i) *(*pointer)++ = static_cast<char>('b' + i);
        *count -= 9;
    }
    ok = ok && fflush(f) == 0 && *count == 0 && *pointer == *base && fclose(f) == 0 && take_text("d", back, sizeof(back)) == 10 && same(back, "abcdefghij");
    f = fopen("d", "rb");
    ok = ok && f && _get_stream_buffer_pointers(f, &base, &pointer, &count) == 0 && fgetc(f) == 'a' && *count == 9 && **pointer == 'b';
    if (ok) {
        *pointer += 4;
        *count -= 4;
    }
    ok = ok && ftell(f) == 5 && fgetc(f) == 'f' && fclose(f) == 0;
    expect(ok, "characters put into or taken from the buffer directly, as the C++ library does, are written, counted and skipped");

    static char own[64];
    f = fopen("b", "wb");
    ok = f && setvbuf(f, own, IO_FULL_BUFFER, sizeof(own)) == 0 && fputs("hello", f) == 0 && own[0] == 'h' && setvbuf(f, nullptr, IO_NO_BUFFER, 0) == 0 && fputc('!', f) == '!';
    u64 n = take_text("b", back, sizeof(back));
    ok = ok && n == 6 && same(back, "hello!") && setvbuf(f, nullptr, IO_FULL_BUFFER, 1) == -1 && setvbuf(f, nullptr, 9, 100) == -1 && fclose(f) == 0 && fclose(f) == EOF_VALUE && errno_ref() == ERR_BADF;
    expect(ok, "setvbuf uses the caller's buffer, switches buffering off without losing text, and a closed stream is EBADF");

    put_text("s", "abcdef", 6);
    f = fopen("s", "r+b");
    ok = f && fgetc(f) == 'a' && fgetc(f) == 'b' && fputc('X', f) == 'X' && fgetc(f) == 'd' && fclose(f) == 0 && take_text("s", back, sizeof(back)) == 6 && same(back, "abXdef");
    expect(ok, "a write straight after a read lands where the reader was, not where the buffer ended, and a read after it goes on from there");

    File* many[FILE_STREAMS + 1];
    u32 opened = 0;
    for (; opened <= FILE_STREAMS; ++opened)
        if (!(many[opened] = fopen("b", "rb"))) break;
    ok = opened == FILE_STREAMS && errno_ref() == ERR_MFILE;
    for (u32 i = 0; i < opened; ++i) ok = fclose(many[i]) == 0 && ok;
    f = fopen("b", "rb");
    expect(ok && f && fclose(f) == 0, "the stream table fills up with EMFILE and every slot can be used again");

    u32 bad = 0;
    u32 files = g_quick ? 60 : 600;
    for (u32 round = 0; round < files; ++round) {
        static const u32 sizes[] = { 0, 2, 3, 7, 64, 0 };
        u32 size = sizes[below(6)];
        ::FILE* theirs = ::tmpfile();
        File* ours = fopen("r", "w+b");
        if (!ours || !theirs) {
            ++bad;
            break;
        }
        if (size) setvbuf(ours, nullptr, IO_FULL_BUFFER, size);
        else if (below(4) == 0) setvbuf(ours, nullptr, IO_NO_BUFFER, 0);
        u32 last = 0;
        for (u32 step = 0; step < 60; ++step) {
            u32 what = static_cast<u32>(below(8));
            bool reads = what == 0 || what == 1 || what == 7, writes = what == 2 || what == 3;
            if ((reads && last == 2) || (writes && last == 1)) {
                i32 to = static_cast<i32>(below(3000));
                bad += (fseek(ours, to, 0) == 0) != (::fseek(theirs, to, 0) == 0);
            }
            if (reads) last = 1;
            if (writes) last = 2;
            if (what == 0) {
                i32 x = fgetc(ours), y = ::fgetc(theirs);
                bad += x != y;
                if (x == EOF_VALUE) last = 0;
            } else if (what == 1) {
                u64 want = below(below(4) ? 100 : 6000);
                u64 x = fread(text, 1, want, ours), y = ::fread(back, 1, want, theirs);
                bad += x != y;
                for (u64 i = 0; i < x && i < y; ++i) bad += text[i] != back[i];
            } else if (what == 2) {
                i32 c = static_cast<i32>(below(256));
                bad += fputc(c, ours) != ::fputc(c, theirs);
            } else if (what == 3) {
                u64 length = below(below(4) ? 100 : 6000);
                for (u64 i = 0; i < length; ++i) text[i] = static_cast<char>(rnd());
                bad += fwrite(text, 1, length, ours) != ::fwrite(text, 1, length, theirs);
            } else if (what == 4) {
                i32 whence = static_cast<i32>(below(3));
                i32 to = whence == 0 ? static_cast<i32>(below(4000)) : static_cast<i32>(below(200)) - 100;
                bad += (fseek(ours, to, whence) == 0) != (::fseek(theirs, to, whence) == 0);
                last = 0;
            } else if (what == 5) {
                bad += ftell(ours) != ::ftell(theirs);
            } else if (what == 6) {
                bad += (feof(ours) != 0) != (::feof(theirs) != 0);
            } else if (last == 1) {
                i32 x = fgetc(ours), y = ::fgetc(theirs);
                bad += x != y;
                if (x != EOF_VALUE && x == y) bad += ungetc(x, ours) != ::ungetc(y, theirs) || ftell(ours) != ::ftell(theirs);
            }
        }
        fclose(ours);
        ::fclose(theirs);
    }
    expect(bad == 0, "random reads, writes, seeks and push-backs on a binary stream do the same as libc with buffers from none to 4 KiB");

    bad = 0;
    for (u32 round = 0; round < files; ++round) {
        u32 length = static_cast<u32>(below(round % 8 ? 200 : 8800));
        for (u32 i = 0; i < length; ++i) text[i] = "\r\n\r\nab"[below(6)];
        put_text("m", text, length);
        static const u32 sizes[] = { 0, 2, 3, 7, 64, 1 };
        u32 size = sizes[below(6)];
        f = fopen("m", "r");
        if (size == 1) setvbuf(f, nullptr, IO_NO_BUFFER, 0);
        else if (size) setvbuf(f, nullptr, IO_FULL_BUFFER, size);
        u32 at = 0;
        i32 marks[4] = { 0, 0, 0, 0 };
        for (;;) {
            bad += static_cast<u32>(ftell(f)) != at;
            if (below(16) == 0) marks[below(4)] = static_cast<i32>(at);
            i32 c = fgetc(f);
            if (at < length && text[at] == '\r' && at + 1 < length && text[at + 1] == '\n') ++at;
            if (at == length) {
                bad += c != EOF_VALUE;
                break;
            }
            bad += c != static_cast<u8>(text[at]);
            ++at;
            if (bad) break;
        }
        for (i32 m : marks) {
            u32 k = static_cast<u32>(m);
            bad += fseek(f, m, 0) != 0;
            if (k < length && text[k] == '\r' && k + 1 < length && text[k + 1] == '\n') ++k;
            i32 c = fgetc(f);
            bad += k == length ? c != EOF_VALUE : c != static_cast<u8>(text[k]);
        }
        fclose(f);
    }
    expect(bad == 0, "a text stream reports the exact file position after every character, across buffer edges between the two halves of a line end");

    g_rec = Recorder{};
    f = fopen("e", "w");
    fputs("left behind", f);
    _cexit();
    expect(take_text("e", back, sizeof(back)) == 11 && same(back, "left behind") && fclose(f) == 0, "leaving the runtime writes what streams still hold");
    expect(g_mem_opens == g_mem_closes, "and no host handle is left open by any of it");
}

}
