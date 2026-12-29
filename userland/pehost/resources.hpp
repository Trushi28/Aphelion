#pragma once
#include "gdi32.hpp"

namespace pehost::gui {

constexpr u32 ERROR_NO_RESOURCES = 1812, ERROR_NO_SUCH_TYPE = 1813, ERROR_NO_SUCH_NAME = 1814;
constexpr u32 RT_CURSOR = 1, RT_BITMAP = 2, RT_ICON = 3, RT_MENU = 4, RT_DIALOG = 5, RT_STRING = 6, RT_ACCELERATOR = 9, RT_MESSAGES = 11, RT_GROUP_CURSOR = 12, RT_GROUP_ICON = 14, RT_MANIFEST = 24;

inline bool is_number(const void* name) { return reinterpret_cast<uptr>(name) < 0x10000; }
inline u32 number_of(const void* name) { return static_cast<u32>(reinterpret_cast<uptr>(name)); }
template <typename T = u16>
const T* numbered(u32 n) { return reinterpret_cast<const T*>(static_cast<uptr>(n)); }

inline u16 low_letter(u16 c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? static_cast<u16>(c + 32) : c;
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9) || (c >= 0x410 && c <= 0x42F)) return static_cast<u16>(c + 32);
    if (c >= 0x400 && c <= 0x40F) return static_cast<u16>(c + 80);
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x178 && c != 0x17F) {
        const bool odd_first = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        return static_cast<u16>(odd_first ? c + (c & 1) : c | 1);
    }
    return c;
}
inline u16 high_letter(u16 c) {
    if (c < 0x80) return c >= 'a' && c <= 'z' ? static_cast<u16>(c - 32) : c;
    if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3C9 && c != 0x3C2) || (c >= 0x430 && c <= 0x44F)) return static_cast<u16>(c - 32);
    if (c >= 0x450 && c <= 0x45F) return static_cast<u16>(c - 80);
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && c != 0x138 && c != 0x149 && c != 0x178 && c != 0x17F) {
        const bool odd_first = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
        return static_cast<u16>(odd_first ? c - (c & 1 ? 0 : 1) : c & ~1);
    }
    return c;
}
inline bool is_letter(u16 c) { return low_letter(c) != high_letter(c) || c == 0xDF || c == 0xAA || c == 0xB5 || c == 0xBA || (c >= 0x5D0 && c <= 0x5EA) || (c >= 0x904 && c <= 0x939) || (c >= 0x3040 && c <= 0x9FFF) || (c >= 0xAC00 && c <= 0xD7A3); }
inline bool is_digit(u16 c) { return c >= '0' && c <= '9'; }

inline bool same_folded(const u16* a, const u16* b) {
    while (*a && low_letter(*a) == low_letter(*b)) {
        ++a;
        ++b;
    }
    return low_letter(*a) == low_letter(*b);
}
inline bool same_folded(const u16* a, const char* b) {
    while (*a && low_letter(*a) == low_letter(static_cast<u8>(*b))) {
        ++a;
        ++b;
    }
    return low_letter(*a) == low_letter(static_cast<u8>(*b));
}

struct Shelf {
    const u8* base = nullptr;
    u64 bytes = 0;
    u32 from = 0;
    u32 length = 0;

    bool half(u32 at, u32* out) const {
        if (static_cast<u64>(at) + 2 > length) return false;
        *out = static_cast<u32>(base[from + at] | base[from + at + 1] << 8);
        return true;
    }
    bool word(u32 at, u32* out) const {
        u32 low = 0, high = 0;
        if (!half(at, &low) || !half(at + 2, &high)) return false;
        *out = low | high << 16;
        return true;
    }
};

inline bool open_shelf(uptr module, Shelf* out) {
    if (module == 0) module = reinterpret_cast<uptr>(g_world.image);
    module &= ~static_cast<uptr>(3);
    u64 bytes = 0;
    if (module == reinterpret_cast<uptr>(g_world.image)) {
        bytes = static_cast<u64>(g_world.image_pages) * 4096;
    } else {
        sync::Loader guard;
        const i32 found = modules::find_base(module);
        if (found < 0) return false;
        bytes = modules::g_state.items[found].bytes;
    }
    const u8* b = reinterpret_cast<const u8*>(module);
    if (!b || bytes < 4096) return false;
    Shelf all{ b, bytes, 0, static_cast<u32>(bytes) };
    u32 head = 0, magic = 0, count = 0, at = 0, size = 0;
    if (!all.word(0x3C, &head) || !all.half(head + 24, &magic)) return false;
    const u32 dirs = head + 24 + (magic == 0x20B ? 112u : 96u);
    if (!all.word(dirs - 4, &count) || count <= pe::DIR_RESOURCE) return false;
    if (!all.word(dirs + 8 * pe::DIR_RESOURCE, &at) || !all.word(dirs + 8 * pe::DIR_RESOURCE + 4, &size)) return false;
    if (at == 0 || size < 16 || at >= bytes || size > bytes - at) return false;
    *out = { b, bytes, at, size };
    return true;
}

struct Branch {
    u32 names, numbers, at;
};
inline bool open_branch(const Shelf& s, u32 at, Branch* out) {
    if (!s.half(at + 12, &out->names) || !s.half(at + 14, &out->numbers)) return false;
    out->at = at + 16;
    return true;
}

inline bool name_is(const Shelf& s, u32 at, const u16* name) {
    u32 n = 0, c = 0;
    if (!s.half(at, &n)) return false;
    for (u32 i = 0; i < n; ++i)
        if (!s.half(at + 2 + 2 * i, &c) || !name[i] || high_letter(static_cast<u16>(c)) != high_letter(name[i])) return false;
    return name[n] == 0;
}

inline bool find_twig(const Shelf& s, const Branch& b, const u16* name, u32* child) {
    if (!is_number(name) && name[0] == '#') {
        u32 v = 0;
        for (u32 i = 1; is_digit(name[i]); ++i) v = v * 10 + name[i] - '0';
        name = numbered(v & 0xFFFF);
    }
    const u32 from = is_number(name) ? b.names : 0, to = is_number(name) ? b.names + b.numbers : b.names;
    for (u32 i = from; i < to; ++i) {
        u32 id = 0;
        if (!s.word(b.at + 8 * i, &id) || !s.word(b.at + 8 * i + 4, child)) return false;
        if (is_number(name) ? id == number_of(name) : (id >> 31) && name_is(s, id & 0x7FFFFFFF, name)) return true;
    }
    return false;
}

struct Leafed {
    const u8* data = nullptr;
    u32 bytes = 0;
    u32 entry = 0;
};

inline bool leaf_at(const Shelf& s, u32 child, Leafed* out) {
    u32 at = 0, bytes = 0;
    if (child >> 31 || !s.word(child, &at) || !s.word(child + 4, &bytes)) return false;
    if (at >= s.bytes || bytes > s.bytes - at) return false;
    *out = { s.base + at, bytes, child };
    return true;
}

inline bool find_resource(uptr module, const u16* type, const u16* name, i32 language, Leafed* out, u32* why = nullptr) {
    u32 none = 0;
    u32& error = why ? *why : none;
    Shelf s;
    error = ERROR_NO_RESOURCES;
    if (!open_shelf(module, &s)) return false;
    Branch b;
    u32 child = 0;
    error = ERROR_NO_SUCH_TYPE;
    if (!open_branch(s, 0, &b) || !find_twig(s, b, type, &child) || !(child >> 31)) return false;
    error = ERROR_NO_SUCH_NAME;
    if (!open_branch(s, child & 0x7FFFFFFF, &b) || !find_twig(s, b, name, &child) || !(child >> 31)) return false;
    if (!open_branch(s, child & 0x7FFFFFFF, &b) || b.numbers + b.names == 0) return false;
    error = 1815;
    if (language > 0) {
        if (!find_twig(s, b, numbered(static_cast<u32>(language)), &child)) return false;
        return leaf_at(s, child, out);
    }
    for (const u32 wanted : { 0x409u, 0u, 9u })
        if (find_twig(s, b, numbered(wanted), &child)) return leaf_at(s, child, out);
    return s.word(b.at + 4, &child) && leaf_at(s, child, out);
}

inline bool find_numbered(uptr module, u32 type, const u16* name, Leafed* out) { return find_resource(module, numbered(type), name, 0, out); }

inline u32 string_at(uptr module, u32 id, const u16** out) {
    Leafed l;
    *out = nullptr;
    if (!find_numbered(module, RT_STRING, numbered((id >> 4) + 1), &l)) return 0;
    const u16* t = reinterpret_cast<const u16*>(l.data);
    u32 left = l.bytes / 2;
    for (u32 i = 0; i < 16; ++i) {
        if (left == 0 || t[0] > left - 1) return 0;
        const u32 n = t[0];
        if (i == (id & 15)) {
            *out = t + 1;
            return n;
        }
        t += n + 1;
        left -= n + 1;
    }
    return 0;
}

struct Named {
    Wide wide;
    const u16* at;
    explicit Named(const char* name) : wide(is_number(name) ? nullptr : name), at(is_number(name) ? reinterpret_cast<const u16*>(name) : wide.at) {}
    operator const u16*() const { return at; }
};

}

namespace pehost::win32 {

using namespace gui;

#define W32(type) PEHOST_WINAPI inline type

W32(const u8*) FindResourceExW(uptr module, const u16* type, const u16* name, u16 language) {
    Leafed l;
    u32 why = 0;
    Shelf s;
    if (!find_resource(module, type, name, language, &l, &why)) {
        set_last_error(why);
        return nullptr;
    }
    (void)open_shelf(module, &s);
    return s.base + s.from + l.entry;
}
W32(const u8*) FindResourceW(uptr module, const u16* name, const u16* type) { return FindResourceExW(module, type, name, 0); }
W32(const u8*) FindResourceExA(uptr module, const char* type, const char* name, u16 language) { return FindResourceExW(module, Named(type), Named(name), language); }
W32(const u8*) FindResourceA(uptr module, const char* name, const char* type) { return FindResourceExW(module, Named(type), Named(name), 0); }
W32(const void*) LoadResource(uptr module, const u32* found) {
    Shelf s;
    if (!found || !open_shelf(module, &s) || found[0] >= s.bytes) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    return s.base + found[0];
}
W32(const void*) LockResource(const void* loaded) { return loaded; }
W32(u32) SizeofResource(uptr, const u32* found) { return found ? found[1] : 0; }
W32(i32) FreeResource(const void*) { return 0; }

inline i32 each_twig(const Shelf& s, u32 at, bool narrow, i32 (*tell)(void* mine, const void* name), void* mine) {
    Branch b;
    if (!open_branch(s, at, &b)) return 0;
    for (u32 i = 0; i < b.names + b.numbers; ++i) {
        u32 id = 0;
        if (!s.word(b.at + 8 * i, &id)) return 0;
        if (!(id >> 31)) {
            if (!tell(mine, numbered(id))) return 0;
            continue;
        }
        u16 name[256];
        char bytes[768];
        u32 n = 0, c = 0;
        if (!s.half(id & 0x7FFFFFFF, &n) || n > 255) return 0;
        for (u32 k = 0; k < n && s.half((id & 0x7FFFFFFF) + 2 + 2 * k, &c); ++k) name[k] = static_cast<u16>(c);
        name[n] = 0;
        if (narrow) (void)to_bytes(name, n, bytes, sizeof(bytes));
        if (!tell(mine, narrow ? static_cast<const void*>(bytes) : name)) return 0;
    }
    return 1;
}
struct NameWalk {
    uptr module;
    const void* type;
    void* each;
    iptr data;
};
inline i32 walk_names(uptr module, const u16* type, const void* given, void* each, iptr data, bool narrow) {
    Shelf s;
    Branch b;
    u32 child = 0;
    if (!open_shelf(module, &s)) return fail(ERROR_NO_RESOURCES);
    if (!open_branch(s, 0, &b) || !find_twig(s, b, type, &child) || !(child >> 31)) return fail(ERROR_NO_SUCH_TYPE);
    NameWalk w{ module, given, each, data };
    return each_twig(s, child & 0x7FFFFFFF, narrow, [](void* m, const void* name) {
        const NameWalk& n = *static_cast<NameWalk*>(m);
        return reinterpret_cast<i32(PEHOST_WINAPI*)(uptr, const void*, const void*, iptr)>(n.each)(n.module, n.type, name, n.data);
    }, &w);
}
W32(i32) EnumResourceNamesW(uptr module, const u16* type, void* each, iptr data) { return walk_names(module, type, type, each, data, false); }
W32(i32) EnumResourceNamesA(uptr module, const char* type, void* each, iptr data) { return walk_names(module, Named(type), type, each, data, true); }
inline i32 walk_types(uptr module, void* each, iptr data, bool narrow) {
    Shelf s;
    if (!open_shelf(module, &s)) return fail(ERROR_NO_RESOURCES);
    NameWalk w{ module, nullptr, each, data };
    return each_twig(s, 0, narrow, [](void* m, const void* name) {
        const NameWalk& n = *static_cast<NameWalk*>(m);
        return reinterpret_cast<i32(PEHOST_WINAPI*)(uptr, const void*, iptr)>(n.each)(n.module, name, n.data);
    }, &w);
}
W32(i32) EnumResourceTypesW(uptr module, void* each, iptr data) { return walk_types(module, each, data, false); }
W32(i32) EnumResourceTypesA(uptr module, void* each, iptr data) { return walk_types(module, each, data, true); }

W32(i32) LoadStringW(uptr module, u32 id, u16* out, i32 room) {
    const u16* text = nullptr;
    const u32 n = string_at(module, id, &text);
    if (!out) return 0;
    if (room == 0) {
        *reinterpret_cast<const u16**>(out) = text;
        return static_cast<i32>(n);
    }
    if (room < 0) return 0;
    const u32 k = n < static_cast<u32>(room) - 1 ? n : static_cast<u32>(room) - 1;
    for (u32 i = 0; i < k; ++i) out[i] = text[i];
    out[k] = 0;
    return static_cast<i32>(k);
}
W32(i32) LoadStringA(uptr module, u32 id, char* out, i32 room) {
    const u16* text = nullptr;
    const u32 n = string_at(module, id, &text);
    return out && room > 0 ? static_cast<i32>(to_bytes(text, n, out, static_cast<u32>(room))) : 0;
}

W32(i32) MulDiv(i32 a, i32 b, i32 c) { return scaled(a, b, c); }

W32(i32) lstrlenW(const u16* t) { return static_cast<i32>(length_of(t)); }
W32(i32) lstrlenA(const char* t) { return t ? static_cast<i32>(pehost::detail::text_length(t)) : 0; }
W32(u16*) lstrcpynW(u16* to, const u16* from, i32 room) {
    if (!to || !from || room <= 0) return nullptr;
    i32 i = 0;
    for (; i + 1 < room && from[i]; ++i) to[i] = from[i];
    to[i] = 0;
    return to;
}
W32(char*) lstrcpynA(char* to, const char* from, i32 room) {
    if (!to || !from || room <= 0) return nullptr;
    i32 i = 0;
    for (; i + 1 < room && from[i]; ++i) to[i] = from[i];
    to[i] = 0;
    return to;
}
W32(u16*) lstrcpyW(u16* to, const u16* from) { return lstrcpynW(to, from, 0x7FFFFFFF); }
W32(char*) lstrcpyA(char* to, const char* from) { return lstrcpynA(to, from, 0x7FFFFFFF); }
W32(u16*) lstrcatW(u16* to, const u16* from) {
    if (!to || !from) return nullptr;
    (void)lstrcpyW(to + length_of(to), from);
    return to;
}
W32(char*) lstrcatA(char* to, const char* from) {
    if (!to || !from) return nullptr;
    (void)lstrcpyA(to + pehost::detail::text_length(to), from);
    return to;
}
inline u32 weight_of(u16 c) {
    const u16 low = low_letter(c);
    const u32 group = is_letter(c) ? 3 : is_digit(c) ? 2 : 1;
    return group << 17 | static_cast<u32>(low) << 1;
}
inline i32 compare_texts(const u16* a, const u16* b, bool folded) {
    if (!a || !b) return a ? 1 : b ? -1 : 0;
    u32 i = 0;
    while (a[i] && b[i] && weight_of(a[i]) == weight_of(b[i])) ++i;
    const u32 x = a[i] ? weight_of(a[i]) : 0, y = b[i] ? weight_of(b[i]) : 0;
    if (x != y) return x < y ? -1 : 1;
    for (i = 0; !folded && a[i]; ++i)
        if (a[i] != b[i]) return a[i] == low_letter(a[i]) ? -1 : 1;
    return 0;
}
W32(i32) lstrcmpW(const u16* a, const u16* b) { return compare_texts(a, b, false); }
W32(i32) lstrcmpiW(const u16* a, const u16* b) { return compare_texts(a, b, true); }
W32(i32) lstrcmpA(const char* a, const char* b) { return compare_texts(Wide(a), Wide(b), false); }
W32(i32) lstrcmpiA(const char* a, const char* b) { return compare_texts(Wide(a), Wide(b), true); }

inline u16* recased(u16* t, u16 (*how)(u16)) {
    if (is_number(t)) return reinterpret_cast<u16*>(static_cast<uptr>(how(static_cast<u16>(number_of(t)))));
    for (u32 i = 0; t[i]; ++i) t[i] = how(t[i]);
    return t;
}
inline char* recased(char* t, u16 (*how)(u16)) {
    const auto one = [how](char c) { return static_cast<u8>(c) < 0x80 ? static_cast<char>(how(static_cast<u8>(c))) : c; };
    if (is_number(t)) return reinterpret_cast<char*>(static_cast<uptr>(static_cast<u8>(one(static_cast<char>(number_of(t))))));
    for (u32 i = 0; t[i]; ++i) t[i] = one(t[i]);
    return t;
}
W32(u16*) CharUpperW(u16* t) { return recased(t, high_letter); }
W32(u16*) CharLowerW(u16* t) { return recased(t, low_letter); }
W32(char*) CharUpperA(char* t) { return recased(t, high_letter); }
W32(char*) CharLowerA(char* t) { return recased(t, low_letter); }
W32(u32) CharUpperBuffW(u16* t, u32 n) {
    for (u32 i = 0; i < n; ++i) t[i] = high_letter(t[i]);
    return n;
}
W32(u32) CharLowerBuffW(u16* t, u32 n) {
    for (u32 i = 0; i < n; ++i) t[i] = low_letter(t[i]);
    return n;
}
W32(u32) CharUpperBuffA(char* t, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (static_cast<u8>(t[i]) < 0x80) t[i] = static_cast<char>(high_letter(static_cast<u8>(t[i])));
    return n;
}
W32(u32) CharLowerBuffA(char* t, u32 n) {
    for (u32 i = 0; i < n; ++i)
        if (static_cast<u8>(t[i]) < 0x80) t[i] = static_cast<char>(low_letter(static_cast<u8>(t[i])));
    return n;
}
W32(u16*) CharNextW(const u16* t) { return const_cast<u16*>(t && *t ? t + 1 : t); }
W32(u16*) CharPrevW(const u16* start, const u16* t) { return const_cast<u16*>(t > start ? t - 1 : t); }
W32(char*) CharNextA(const char* t) {
    if (!t || !*t) return const_cast<char*>(t);
    for (++t; (static_cast<u8>(*t) & 0xC0) == 0x80;) ++t;
    return const_cast<char*>(t);
}
W32(char*) CharPrevA(const char* start, const char* t) {
    if (t <= start) return const_cast<char*>(t);
    for (--t; t > start && (static_cast<u8>(*t) & 0xC0) == 0x80;) --t;
    return const_cast<char*>(t);
}
W32(i32) IsCharAlphaW(u16 c) { return is_letter(c); }
W32(i32) IsCharAlphaA(char c) { return is_letter(static_cast<u8>(c) < 0x80 ? static_cast<u8>(c) : 0); }
W32(i32) IsCharAlphaNumericW(u16 c) { return is_letter(c) || is_digit(c); }
W32(i32) IsCharAlphaNumericA(char c) { return IsCharAlphaA(c) || is_digit(static_cast<u8>(c)); }
W32(i32) IsCharUpperW(u16 c) { return low_letter(c) != c; }
W32(i32) IsCharUpperA(char c) { return c >= 'A' && c <= 'Z'; }
W32(i32) IsCharLowerW(u16 c) { return high_letter(c) != c; }
W32(i32) IsCharLowerA(char c) { return c >= 'a' && c <= 'z'; }
W32(i32) IsDBCSLeadByte(u8) { return 0; }
W32(i32) CharToOemA(const char* from, char* to) { return from && to && lstrcpyA(to, from) != nullptr; }
W32(i32) OemToCharA(const char* from, char* to) { return CharToOemA(from, to); }
W32(i32) CharToOemW(const u16* from, char* to) {
    if (!from || !to) return 0;
    (void)to_bytes(from, length_of(from), to, 0x7FFFFFFF);
    return 1;
}
W32(i32) OemToCharW(const char* from, u16* to) {
    if (!from || !to) return 0;
    const Wide w(from);
    (void)lstrcpyW(to, w);
    return 1;
}

W32(uptr) GlobalSize(void* p) { return p && g_world.heap.owns(p) ? static_cast<uptr>(g_world.heap.usable(p)) : 0; }
W32(void*) GlobalReAlloc(void* p, uptr bytes, u32 flags) {
    if (flags & 0x80) return p;
    return HeapReAlloc(GetProcessHeap(), flags & 0x40 ? HEAP_ZERO_MEMORY : 0, p, bytes ? bytes : 1);
}
W32(void*) GlobalHandle(void* p) { return GlobalLock(p); }
W32(u32) GlobalFlags(void* p) { return p && g_world.heap.owns(p) ? 0 : 0x8000; }
W32(void*) LocalLock(void* p) { return GlobalLock(p); }
W32(i32) LocalUnlock(void* p) { return GlobalUnlock(p); }
W32(uptr) LocalSize(void* p) { return GlobalSize(p); }
W32(void*) LocalReAlloc(void* p, uptr bytes, u32 flags) { return GlobalReAlloc(p, bytes, flags); }
W32(void*) LocalHandle(void* p) { return GlobalLock(p); }
W32(u32) GetVersion() { return 0x0A | 19045u << 16; }
W32(u32) SetHandleCount(u32 n) { return n; }
W32(uptr) CreateActCtxW(const void*) { return static_cast<uptr>(fail(ERROR_NOT_SUPPORTED)) - 1; }
W32(uptr) CreateActCtxA(const void*) { return static_cast<uptr>(fail(ERROR_NOT_SUPPORTED)) - 1; }
W32(i32) ActivateActCtx(uptr, uptr* cookie) {
    if (cookie) *cookie = 1;
    return 1;
}
W32(i32) DeactivateActCtx(u32, uptr) { return 1; }
W32(void) ReleaseActCtx(uptr) {}

W32(u32) FormatMessageW(u32 flags, const void* source, u32 id, u32 language, u16* out, u32 room, void* rest) {
    char* text = nullptr;
    const u32 n = FormatMessageA((flags & ~0xFFu) | 0x100, source, id, language, reinterpret_cast<char*>(&text), 0, rest);
    if (!n) return 0;
    const Wide w(text, static_cast<i32>(n));
    (void)HeapFree(GetProcessHeap(), 0, text);
    if (flags & 0x100) {
        u16* block = static_cast<u16*>(take((w.count + 1) * 2ull));
        if (!block) return static_cast<u32>(fail(ERROR_NOT_ENOUGH_MEMORY));
        (void)lstrcpyW(block, w);
        *reinterpret_cast<u16**>(out) = block;
        return w.count;
    }
    if (!out || room < w.count + 1) return static_cast<u32>(fail(ERROR_INSUFFICIENT_BUFFER));
    (void)lstrcpyW(out, w);
    return w.count;
}

#undef W32

}
