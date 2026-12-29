#pragma once
#include "nsforms.hpp"

/// The parts of the frameworks that are plain C functions.
namespace mach::oc::plain {

inline bool empty(Rect r) { return !(r.w > 0) || !(r.h > 0); }
inline Rect standard(Rect r) {
    if (r.w < 0) r = { r.x + r.w, r.y, -r.w, r.h };
    if (r.h < 0) r = { r.x, r.y + r.h, r.w, -r.h };
    return r;
}
inline bool NSEqualRects(Rect a, Rect b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }
inline bool NSEqualPoints(Point a, Point b) { return a.x == b.x && a.y == b.y; }
inline bool NSEqualSizes(Size a, Size b) { return a.w == b.w && a.h == b.h; }
inline bool NSIsEmptyRect(Rect r) { return empty(r); }
inline Rect NSInsetRect(Rect r, f64 x, f64 y) { return { r.x + x, r.y + y, r.w - 2 * x, r.h - 2 * y }; }
inline Rect NSOffsetRect(Rect r, f64 x, f64 y) { return { r.x + x, r.y + y, r.w, r.h }; }
inline Rect NSIntegralRect(Rect r) {
    if (empty(r)) return { 0, 0, 0, 0 };
    const f64 x = floor(r.x), y = floor(r.y);
    return { x, y, ceil(r.x + r.w) - x, ceil(r.y + r.h) - y };
}
inline Rect NSUnionRect(Rect a, Rect b) {
    if (empty(a)) return empty(b) ? Rect{ 0, 0, 0, 0 } : b;
    if (empty(b)) return a;
    const f64 x = least(a.x, b.x), y = least(a.y, b.y);
    return { x, y, most(a.x + a.w, b.x + b.w) - x, most(a.y + a.h, b.y + b.h) - y };
}
inline Rect NSIntersectionRect(Rect a, Rect b) {
    const f64 x = most(a.x, b.x), y = most(a.y, b.y);
    const Rect r{ x, y, least(a.x + a.w, b.x + b.w) - x, least(a.y + a.h, b.y + b.h) - y };
    return empty(r) ? Rect{ 0, 0, 0, 0 } : r;
}
inline bool NSIntersectsRect(Rect a, Rect b) { return !empty(NSIntersectionRect(a, b)); }
inline bool NSContainsRect(Rect a, Rect b) { return !empty(b) && a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w && a.y + a.h >= b.y + b.h; }
inline bool NSPointInRect(Point p, Rect r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.w && p.y < r.y + r.h; }
inline bool NSMouseInRect(Point p, Rect r, bool flipped) { return p.x >= r.x && p.x < r.x + r.w && (flipped ? p.y >= r.y && p.y < r.y + r.h : p.y > r.y && p.y <= r.y + r.h); }
inline void NSDivideRect(Rect r, Rect* slice, Rect* rest, f64 n, u64 edge) {
    Rect a = r, b = r;
    if (edge == 0 || edge == 2) {
        n = least(n, r.w);
        a.w = n;
        b.w = r.w - n;
        (edge == 0 ? b.x : a.x) += edge == 0 ? n : r.w - n;
    } else {
        n = least(n, r.h);
        a.h = n;
        b.h = r.h - n;
        (edge == 1 ? b.y : a.y) += edge == 1 ? n : r.h - n;
    }
    if (slice) *slice = a;
    if (rest) *rest = b;
}
inline Range NSUnionRange(Range a, Range b) {
    const u64 at = least(a.at, b.at);
    return { at, most(a.at + a.count, b.at + b.count) - at };
}
inline Range NSIntersectionRange(Range a, Range b) {
    const u64 at = most(a.at, b.at), end = least(a.at + a.count, b.at + b.count);
    return at < end ? Range{ at, end - at } : Range{ 0, 0 };
}
inline id NSStringFromRect(Rect r) { return text_of("{{%.17g, %.17g}, {%.17g, %.17g}}", r.x, r.y, r.w, r.h); }
inline id NSStringFromPoint(Point p) { return text_of("{%.17g, %.17g}", p.x, p.y); }
inline id NSStringFromSize(Size s) { return text_of("{%.17g, %.17g}", s.w, s.h); }
inline id NSStringFromRange(Range r) { return text_of("{%llu, %llu}", r.at, r.count); }
inline u32 numbers_in(const Str* s, f64* to, u32 room) {
    const char* b = s ? bytes_of(s) : "";
    u32 n = 0;
    while (*b && n < room) {
        char* end = nullptr;
        const f64 v = strtod(b, &end);
        if (end == b) ++b;
        else {
            to[n++] = v;
            b = end;
        }
    }
    while (n < room) to[n++] = 0;
    return n;
}
inline Rect NSRectFromString(Str* s) {
    f64 v[4];
    numbers_in(s, v, 4);
    return { v[0], v[1], v[2], v[3] };
}
inline Point NSPointFromString(Str* s) {
    f64 v[2];
    numbers_in(s, v, 2);
    return { v[0], v[1] };
}
inline Size NSSizeFromString(Str* s) {
    f64 v[2];
    numbers_in(s, v, 2);
    return { v[0], v[1] };
}
inline Range NSRangeFromString(Str* s) {
    f64 v[2];
    numbers_in(s, v, 2);
    return { static_cast<u64>(v[0]), static_cast<u64>(v[1]) };
}
inline id NSHomeDirectory() { return text(home_folder()); }
inline id NSTemporaryDirectory() { return temporary_folder(); }
inline id NSUserName() { return text(getenv("USER") ? getenv("USER") : "user"); }
inline id NSFullUserName() { return NSUserName(); }
inline id NSOpenStepRootDirectory() { return text("/"); }
inline id NSSearchPathForDirectoriesInDomains(u64 which, u64, bool) {
    id one = known_folder(which);
    return later(new_array(&one, 1));
}
inline u64 NSPageSize() { return PAGE; }
inline id NSStringFromProtocol(Protocol* p) { return text(p->name); }

inline const Rect g_zero_rect{ 0, 0, 0, 0 };
inline const Point g_zero_point{ 0, 0 };
inline const Size g_zero_size{ 0, 0 };
inline const Rect g_null_rect{ __builtin_inf(), __builtin_inf(), 0, 0 };
inline const Rect g_infinite_rect{ -8.9884656743115785e307, -8.9884656743115785e307, 1.7976931348623157e308, 1.7976931348623157e308 };

inline f64 CGRectGetMinX(Rect r) { return standard(r).x; }
inline f64 CGRectGetMinY(Rect r) { return standard(r).y; }
inline f64 CGRectGetMaxX(Rect r) { return standard(r).x + standard(r).w; }
inline f64 CGRectGetMaxY(Rect r) { return standard(r).y + standard(r).h; }
inline f64 CGRectGetMidX(Rect r) { return r.x + r.w / 2; }
inline f64 CGRectGetMidY(Rect r) { return r.y + r.h / 2; }
inline f64 CGRectGetWidth(Rect r) { return standard(r).w; }
inline f64 CGRectGetHeight(Rect r) { return standard(r).h; }
inline bool CGRectIsNull(Rect r) { return r.x == __builtin_inf() || r.y == __builtin_inf(); }
inline bool CGRectIsEmpty(Rect r) { return CGRectIsNull(r) || r.w == 0 || r.h == 0; }
inline bool CGRectIsInfinite(Rect r) { return NSEqualRects(r, g_infinite_rect); }
inline Rect CGRectStandardize(Rect r) { return standard(r); }
inline Rect CGRectInset(Rect r, f64 x, f64 y) {
    r = NSInsetRect(standard(r), x, y);
    return r.w < 0 || r.h < 0 ? g_null_rect : r;
}
inline Rect CGRectOffset(Rect r, f64 x, f64 y) { return NSOffsetRect(r, x, y); }
inline Rect CGRectIntegral(Rect r) { return CGRectIsNull(r) ? r : NSIntegralRect(standard(r)); }
inline Rect CGRectUnion(Rect a, Rect b) { return CGRectIsNull(a) ? b : CGRectIsNull(b) ? a : [&] {
        a = standard(a);
        b = standard(b);
        const f64 x = least(a.x, b.x), y = least(a.y, b.y);
        return Rect{ x, y, most(a.x + a.w, b.x + b.w) - x, most(a.y + a.h, b.y + b.h) - y };
    }(); }
inline Rect CGRectIntersection(Rect a, Rect b) {
    a = standard(a);
    b = standard(b);
    const f64 x = most(a.x, b.x), y = most(a.y, b.y), w = least(a.x + a.w, b.x + b.w) - x, h = least(a.y + a.h, b.y + b.h) - y;
    return w < 0 || h < 0 ? g_null_rect : Rect{ x, y, w, h };
}
inline bool CGRectIntersectsRect(Rect a, Rect b) { return !CGRectIsEmpty(CGRectIntersection(a, b)); }
inline bool CGRectContainsPoint(Rect r, Point p) { return NSPointInRect(p, standard(r)); }
inline bool CGRectContainsRect(Rect a, Rect b) { return NSEqualRects(CGRectUnion(a, b), standard(a)); }
inline bool CGRectEqualToRect(Rect a, Rect b) { return NSEqualRects(standard(a), standard(b)); }
inline bool CGPointEqualToPoint(Point a, Point b) { return NSEqualPoints(a, b); }
inline bool CGSizeEqualToSize(Size a, Size b) { return NSEqualSizes(a, b); }

inline const void* CFRetain(const void* o) { return retain(static_cast<id>(const_cast<void*>(o))); }
inline void CFRelease(const void* o) {
    if (!o) {
        say("[machhost] CFRelease was given nothing\n");
        abort();
    }
    release(static_cast<id>(const_cast<void*>(o)));
}
inline const void* CFAutorelease(const void* o) { return autorelease(static_cast<id>(const_cast<void*>(o))); }
inline bool CFEqual(id a, id b) { return equal(a, b); }
inline u64 CFHash(id o) { return hash_of(o); }
inline id CFCopyDescription(id o) { return retain(description_of(o)); }
inline i64 CFGetRetainCount(id o) { return send<i64>(o, SEL_("retainCount")); }
inline void CFShow(id o) { write_log(static_cast<Str*>(description_of(o))); }

/// The older numbers of the text encodings.
inline u64 encoding_of(u32 how) {
    switch (how) {
        case 0x0600: return ASCII;
        case 0x0201: return LATIN;
        case 0x0100: return UTF16;
        case 0x10000100: return UTF16_BE;
        case 0x14000100: return UTF16_LE;
        case 0: return MAC_ROMAN;
        default: return UTF8;
    }
}
inline id CFStringCreateWithCString(id, const char* s, u32 how) { return s ? decoded(reinterpret_cast<const u8*>(s), strlen(s), encoding_of(how)) : nullptr; }
inline id CFStringCreateWithBytes(id, const u8* s, i64 n, u32 how, bool) { return decoded(s, static_cast<u64>(n), encoding_of(how)); }
inline id CFStringCreateWithCharacters(id, const u16* s, i64 n) { return send(send(NSString, SEL_("alloc")), SEL_("initWithCharacters:length:"), s, static_cast<u64>(n)); }
inline id CFStringCreateCopy(id, Str* s) { return send(s, SEL_("copy")); }
inline id CFStringCreateMutable(id, i64) { return new_text(NSMutableString, 16); }
inline id CFStringCreateMutableCopy(id, i64, Str* s) { return cut(s, 0, s->count, NSMutableString); }
inline id CFStringCreateWithFormat(id, id, Str* f, ...) {
    VaList args;
    __builtin_va_start(args, f);
    Str* s = format_list(f, args);
    __builtin_va_end(args);
    return s;
}
inline id CFStringCreateWithSubstring(id, Str* s, Range r) { return cut(s, r.at, r.count); }
inline i64 CFStringGetLength(Str* s) { return static_cast<i64>(s->count); }
inline u16 CFStringGetCharacterAtIndex(Str* s, i64 i) { return unit(s, static_cast<u64>(i)); }
inline void CFStringGetCharacters(Str* s, Range r, u16* to) { copy_units(to, s, r.at, r.count); }
inline bool CFStringGetCString(Str* s, char* to, i64 room, u32 how) { return send<bool>(s, SEL_("getCString:maxLength:encoding:"), to, static_cast<u64>(room), encoding_of(how)); }
inline const char* CFStringGetCStringPtr(Str*, u32) { return nullptr; }
inline i64 CFStringGetMaximumSizeForEncoding(i64 n, u32) { return n * 3 + 1; }
inline i64 CFStringCompare(Str* a, Str* b, u64 how) { return compare(a, b, how); }
inline bool CFStringHasPrefix(Str* a, Str* b) { return send<bool>(a, SEL_("hasPrefix:"), b); }
inline bool CFStringHasSuffix(Str* a, Str* b) { return send<bool>(a, SEL_("hasSuffix:"), b); }
inline void CFStringAppend(Str* a, Str* b) { append(a, b); }
inline void CFStringAppendCString(Str* a, const char* b, u32) { append(a, text(b)); }
inline i64 CFStringGetIntValue(Str* s) { return whole_in(s, -0x7FFFFFFFll - 1, 0x7FFFFFFF); }
inline i64 CFStringGetBytes(Str* s, Range r, u32 how, u8, bool, u8* to, i64 room, i64* used) {
    const Data* d = later(encoded(s, encoding_of(how), r.at, r.count, true));
    const u64 n = to ? least(d->count, static_cast<u64>(room)) : d->count;
    if (to) memcpy(to, d->at, n);
    if (used) *used = static_cast<i64>(n);
    return static_cast<i64>(r.count);
}

inline id CFArrayCreate(id, id const* from, i64 n, const void*) { return new_array(from, static_cast<u64>(n)); }
inline id CFArrayCreateMutable(id, i64, const void*) { return new_list(); }
inline i64 CFArrayGetCount(Array* a) { return static_cast<i64>(a->count); }
inline id CFArrayGetValueAtIndex(Array* a, i64 i) { return item(a, static_cast<u64>(i)); }
inline void CFArrayAppendValue(Array* a, id o) { put(a, o); }
inline void CFArrayRemoveAllValues(Array* a) { clear(a); }
inline void CFArrayRemoveValueAtIndex(Array* a, i64 i) { take_out(a, static_cast<u64>(i)); }
inline id CFDictionaryCreate(id, id const* k, id const* v, i64 n, const void*, const void*) {
    Dict* d = new_dict(NSDictionary);
    for (i64 i = 0; i < n; ++i) put(d, k[i], v[i]);
    return d;
}
inline id CFDictionaryCreateMutable(id, i64, const void*, const void*) { return new_dict(); }
inline i64 CFDictionaryGetCount(Dict* d) { return static_cast<i64>(d->count); }
inline id CFDictionaryGetValue(Dict* d, id k) { return value_of(d, k); }
inline bool CFDictionaryGetValueIfPresent(Dict* d, id k, id* to) {
    const Entry* e = entry_of(d, k);
    if (e && to) *to = e->value;
    return e != nullptr;
}
inline bool CFDictionaryContainsKey(Dict* d, id k) { return entry_of(d, k) != nullptr; }
inline void CFDictionarySetValue(Dict* d, id k, id v) { put(d, k, v); }
inline void CFDictionaryAddValue(Dict* d, id k, id v) {
    if (!entry_of(d, k)) put(d, k, v);
}
inline void CFDictionaryRemoveValue(Dict* d, id k) { take_out(d, k); }

inline char number_type(i64 which) {
    static constexpr char LETTERS[] = "?csiqfdcsiqqfdqqd";
    return which > 0 && which < 17 ? LETTERS[which] : 'q';
}
inline id CFNumberCreate(id, i64 which, const void* from) {
    const char type[2] = { number_type(which), 0 };
    return retain(boxed(from, type));
}
inline bool CFNumberGetValue(id n, i64 which, void* to) {
    const char type[2] = { number_type(which), 0 };
    return unboxed(n, type, to);
}
inline bool CFBooleanGetValue(Number* n) { return n && n->whole; }
inline id CFDataCreate(id, const u8* b, i64 n) { return new_data(b, static_cast<u64>(n)); }
inline const u8* CFDataGetBytePtr(Data* d) { return d->at; }
inline i64 CFDataGetLength(Data* d) { return static_cast<i64>(d->count); }
inline f64 CFAbsoluteTimeGetCurrent() { return now_date(); }

inline u64 CFGetTypeID(id o) { return is_text(o) ? 7 : is_a(o, NSArray) ? 19 : is_a(o, NSDictionary) ? 18 : is_a(o, NumberTrue) ? 21 : is_a(o, NSNumber) ? 22 : is_a(o, NSData) ? 20 : is_a(o, NSDate) ? 42 : is_a(o, NSURL) ? 29 : is_a(o, NSNull) ? 16 : 1; }
inline u64 CFStringGetTypeID() { return 7; }
inline u64 CFArrayGetTypeID() { return 19; }
inline u64 CFDictionaryGetTypeID() { return 18; }
inline u64 CFBooleanGetTypeID() { return 21; }
inline u64 CFNumberGetTypeID() { return 22; }
inline u64 CFDataGetTypeID() { return 20; }

inline id CFRunLoopGetMain() { return loop_object(g_main_loop); }
inline id CFRunLoopGetCurrent() { return loop_object(this_loop()); }
inline void CFRunLoopRun() { run_until(this_loop(), FOREVER); }
inline i32 CFRunLoopRunInMode(id, f64 seconds, bool once) {
    if (!once) {
        run_until(this_loop(), uptime() + seconds);
        return 3;
    }
    return run_slice(this_loop(), uptime() + seconds) ? 4 : 3;
}
inline void CFRunLoopStop(LoopObject* l) {
    l->loop->stop = true;
    ring(*l->loop);
}
inline void CFRunLoopWakeUp(LoopObject* l) { ring(*l->loop); }
inline void CFRunLoopAddTimer(LoopObject* l, Timer* t, id) { add_timer(*l->loop, t); }

inline id CFBundleGetMainBundle() { return main_bundle(); }
inline id CFBundleGetIdentifier(Bundle* b) { return value_of(b->info, "CFBundleIdentifier"); }
inline id CFBundleGetValueForInfoDictionaryKey(Bundle* b, id k) { return value_of(b->info, k); }
inline id CFBundleCopyResourceURL(Bundle* b, Str* name, Str* type, Str* folder) { return retain(file_url(find_resource(b, name, type, folder))); }
inline id CFBundleCopyBundleURL(Bundle* b) { return retain(file_url(b->path)); }
inline id CFBundleCopyResourcesDirectoryURL(Bundle* b) { return retain(file_url(resource_path(b))); }
inline id CFURLCreateWithString(id, Str* s, id) { return new_url(s); }
inline id CFURLCreateWithFileSystemPath(id, Str* s, i64, bool folder) { return retain(file_url(s, folder)); }
inline id CFURLCopyFileSystemPath(id u, i64) { return retain(path_of(u)); }
inline id CFURLCopyPath(id u) { return retain(path_of(u)); }
inline id CFURLGetString(Url* u) { return u->text; }
inline bool CFURLGetFileSystemRepresentation(id u, bool, char* to, i64 room) { return strlcpy(to, bytes_of(path_of(u)), static_cast<u64>(room)) < static_cast<u64>(room); }
inline id CFPreferencesCopyAppValue(Str* key, id) { return retain(setting(settings(), key)); }
inline void CFPreferencesSetAppValue(Str* key, id v, id) { change_setting(settings(), key, v); }
inline bool CFPreferencesAppSynchronize(id) {
    keep_settings(settings());
    return true;
}
inline id CFLocaleCopyCurrent() { return retain(place(NSLocale, "en_US")); }
inline id CFLocaleCopyPreferredLanguages() {
    id one = text("en-US");
    return new_array(&one, 1);
}
inline id CFLocaleGetValue(id l, id key) { return send(l, SEL_("objectForKey:"), key); }
inline id CFLocaleGetIdentifier(Place* p) { return p->name; }
inline id CFUUIDCreate(id) { return retain(send(NSUUID, SEL_("UUID"))); }
inline id CFUUIDCreateString(id, id u) { return retain(send(u, SEL_("UUIDString"))); }
inline id CFTimeZoneCopySystem() { return retain(place(NSTimeZone, "GMT")); }

inline constinit const void* g_nothing = nullptr;
inline constinit const void* g_true_place = &g_true.number;
inline constinit const void* g_false_place = &g_false.number;
inline constinit const void* g_null_place = &g_null.object;
inline constinit const void* g_callbacks[8] = {};

}
