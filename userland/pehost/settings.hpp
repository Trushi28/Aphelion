#pragma once
#include "dialogs.hpp"

namespace pehost::settings {

using gui::List;
using gui::give;
using gui::length_of;
using gui::lit;
using gui::low_letter;
using gui::take;

constexpr u32 KEY = 0x79656B21, ROOTS = 0x80000000u;
constexpr i32 FINE = 0, MISSING = 2, BAD_KEY = 6, NO_ROOM = 8, BAD_ARGUMENT = 87, MORE = 234, NO_MORE = 259;
constexpr u32 NONE = 0, TEXT = 1, OPEN_TEXT = 2, BYTES = 3, NUMBER = 4, TEXTS = 7;
constexpr char FILE_NAME[] = "C:\\Profile\\settings.reg", HEAD[] = "Windows Registry Editor Version 5.00\r\n";
constexpr const char16_t* ROOT_NAMES[] = { u"HKEY_CLASSES_ROOT", u"HKEY_CURRENT_USER", u"HKEY_LOCAL_MACHINE", u"HKEY_USERS", u"HKEY_PERFORMANCE_DATA", u"HKEY_CURRENT_CONFIG" };

/// A key by itself has no name. What this program changed since the last writing is `mine`, and `gone` when it was deleted.
struct Fact {
    u16 *key, *name;
    u8* data;
    u32 bytes, type;
    bool mine, gone;
};
struct Key {
    u32 magic;
    u16* path;
};
inline constinit List<Fact> g_facts{};
inline bool g_read, g_changed;
inline u64 g_stamp;

inline bool same(const u16* a, u32 n, const u16* b) {
    u32 i = 0;
    for (; i < n && b[i]; ++i)
        if (low_letter(a[i]) != low_letter(b[i])) return false;
    return i == n && !b[i];
}
inline bool same(const u16* a, const u16* b) { return !a || !b ? a == b : same(a, length_of(a), b); }
inline bool after(const u16* a, const u16* b) {
    u32 i = 0;
    while (a[i] && low_letter(a[i]) == low_letter(b[i])) ++i;
    return low_letter(a[i]) > low_letter(b[i]);
}
inline bool inside(const u16* key, const u16* path) {
    const u32 n = length_of(path);
    return length_of(key) > n && key[n] == '\\' && same(key, n, path);
}
inline u16* cut_text(const u16* t, u32 n) {
    u16* to = static_cast<u16*>(take((n + 1ull) * 2));
    if (!to) return nullptr;
    __builtin_memcpy(to, t, n * 2ull);
    to[n] = 0;
    return to;
}
inline void drop(Fact& f) {
    give(f.key);
    give(f.name);
    give(f.data);
}
inline Fact* find(List<Fact>& in, const u16* key, const u16* name) {
    for (Fact& f : in)
        if (same(f.key, key) && same(f.name, name)) return &f;
    return nullptr;
}
inline bool put(List<Fact>& in, const u16* key, const u16* name, u32 type, const u8* data, u32 bytes, bool mine) {
    Fact f{ nullptr, nullptr, static_cast<u8*>(take(bytes + 2ull)), bytes, type, mine, false };
    if (!f.data) return false;
    if (bytes) __builtin_memcpy(f.data, data, bytes);
    f.data[bytes] = f.data[bytes + 1] = 0;
    if (Fact* old = find(in, key, name)) {
        give(old->data);
        f.key = old->key;
        f.name = old->name;
        *old = f;
        return true;
    }
    f.key = cut_text(key, length_of(key));
    f.name = name ? cut_text(name, length_of(name)) : nullptr;
    u32 at = in.count;
    if (f.key && !name) {
        for (u32 i = in.count; i--;)
            if (!in[i].name && after(in[i].key, key)) at = i;
    }
    if (f.key && (!name || f.name) && in.insert(at, f)) return true;
    drop(f);
    return false;
}

inline i32 digit(u32 c) { return c >= '0' && c <= '9' ? static_cast<i32>(c - '0') : (c | 32) >= 'a' && (c | 32) <= 'f' ? static_cast<i32>((c | 32) - 'a' + 10) : -1; }

inline void read_text(List<Fact>& to, const char* raw, u32 got) {
    const gui::Wide all(raw, static_cast<i32>(got));
    u16* key = nullptr;
    for (u32 at = 0; at < all.count;) {
        u32 end = at;
        while (end < all.count && all.at[end] != '\n') ++end;
        const u16* p = all.at + at;
        u32 n = end - at;
        at = end + 1;
        while (n && (p[n - 1] == '\r' || p[n - 1] == ' ')) --n;
        if (n > 2 && p[0] == '[' && p[n - 1] == ']') {
            give(key);
            key = cut_text(p + 1, n - 2);
            if (key) (void)put(to, key, nullptr, NONE, nullptr, 0, false);
            continue;
        }
        if (!key || !n || (p[0] != '"' && p[0] != '@')) continue;
        u16* line = static_cast<u16*>(take((n + 1ull) * 2));
        if (!line) break;
        u32 i = 1, name = 0, value = 0;
        const auto quoted = [&](u32 to_) {
            for (; i < n && p[i] != '"'; ++i) {
                if (p[i] == '\\' && i + 1 < n) ++i;
                line[to_++] = p[i];
            }
            ++i;
            line[to_] = 0;
            return to_;
        };
        if (p[0] == '"') name = quoted(0);
        line[name] = 0;
        value = name + 1;
        if (i < n && p[i] == '=') {
            ++i;
            if (i < n && p[i] == '"') {
                ++i;
                const u32 last = quoted(value);
                (void)put(to, key, line, TEXT, reinterpret_cast<const u8*>(line + value), (last - value + 1) * 2, false);
            } else {
                const auto after = [&](const char* word) {
                    u32 k = 0;
                    while (word[k] && i + k < n && p[i + k] == static_cast<u8>(word[k])) ++k;
                    if (word[k]) return false;
                    i += k;
                    return true;
                };
                if (after("dword:")) {
                    u32 v = 0;
                    for (; i < n && digit(p[i]) >= 0; ++i) v = v << 4 | static_cast<u32>(digit(p[i]));
                    (void)put(to, key, line, NUMBER, reinterpret_cast<const u8*>(&v), 4, false);
                } else if (after("hex")) {
                    u32 type = BYTES, count = 0;
                    if (i < n && p[i] == '(') {
                        type = 0;
                        for (++i; i < n && digit(p[i]) >= 0; ++i) type = type << 4 | static_cast<u32>(digit(p[i]));
                        ++i;
                    }
                    u8* data = reinterpret_cast<u8*>(line + value);
                    for (++i; i + 1 < n && digit(p[i]) >= 0 && digit(p[i + 1]) >= 0; i += 3) data[count++] = static_cast<u8>(digit(p[i]) << 4 | digit(p[i + 1]));
                    (void)put(to, key, line, type, data, count, false);
                }
            }
        }
        give(line);
    }
    give(key);
}

inline void read_file(List<Fact>& to) {
    const gui::Wide path(FILE_NAME);
    const uptr h = win32::CreateFileW(path, 0x80000000u, 3, nullptr, 3, 0, 0);
    if (h == static_cast<uptr>(-1)) return;
    const u32 bytes = win32::GetFileSize(h, nullptr);
    char* raw = bytes < 1u << 22 ? static_cast<char*>(take(bytes + 1ull)) : nullptr;
    u32 got = 0;
    if (raw && !win32::ReadFile(h, raw, bytes, &got, nullptr)) got = 0;
    (void)win32::CloseHandle(h);
    if (raw) read_text(to, raw, got);
    give(raw);
}

struct Page {
    List<char> text;
    bool full = false;
    void add(const char* s) {
        while (*s) full = !text.push(*s++) || full;
    }
    void add(const u16* t, u32 n, bool quoted) {
        for (u32 i = 0, k = 0; i < n; i += k) {
            (void)gui::letter_at(t, n, i, &k);
            if (quoted && (t[i] == '"' || t[i] == '\\')) full = !text.push('\\') || full;
            char one[5];
            const u32 bytes = gui::to_bytes(t + i, k, one, sizeof(one));
            for (u32 b = 0; b < bytes; ++b) full = !text.push(one[b]) || full;
        }
    }
    void hex(u32 v, u32 digits) {
        while (digits--) full = !text.push("0123456789abcdef"[v >> (4 * digits) & 15]) || full;
    }
};

inline bool plain_text(const Fact& f) {
    const u32 n = f.bytes / 2;
    const u16* t = reinterpret_cast<const u16*>(f.data);
    if (f.type != TEXT || f.bytes & 1 || !n || t[n - 1]) return false;
    for (u32 i = 0; i + 1 < n; ++i)
        if (t[i] < 32) return false;
    return true;
}

inline bool write_file(const List<Fact>& facts) {
    Page p;
    bool kept = false;
    p.add(HEAD);
    for (u32 i = 0; i < facts.count; ++i) {
        bool first = true;
        for (u32 k = 0; k < i && first; ++k) first = !same(facts[k].key, facts[i].key);
        if (!first) continue;
        p.add("\r\n[");
        p.add(facts[i].key, length_of(facts[i].key), false);
        p.add("]\r\n");
        for (u32 k = i; k < facts.count; ++k) {
            const Fact& f = facts[k];
            if (!f.name || !same(f.key, facts[i].key)) continue;
            if (f.name[0]) {
                p.add("\"");
                p.add(f.name, length_of(f.name), true);
                p.add("\"=");
            } else {
                p.add("@=");
            }
            if (plain_text(f)) {
                p.add("\"");
                p.add(reinterpret_cast<const u16*>(f.data), f.bytes / 2 - 1, true);
                p.add("\"");
            } else if (f.type == NUMBER && f.bytes == 4) {
                u32 v;
                __builtin_memcpy(&v, f.data, 4);
                p.add("dword:");
                p.hex(v, 8);
            } else {
                p.add("hex");
                if (f.type != BYTES) {
                    p.add("(");
                    p.hex(f.type, f.type > 15 ? 8 : 1);
                    p.add(")");
                }
                p.add(":");
                for (u32 b = 0; b < f.bytes; ++b) {
                    if (b) p.add(",");
                    p.hex(f.data[b], 2);
                }
            }
            p.add("\r\n");
        }
    }
    if (!p.full && desktop::make_place(desktop::PROFILE)) {
        const gui::Wide path(FILE_NAME);
        const uptr h = win32::CreateFileW(path, 0x40000000u, 1, nullptr, 2, 0x80, 0);
        if (h != static_cast<uptr>(-1)) {
            u32 done = 0;
            kept = win32::WriteFile(h, p.text.at, p.text.count, &done, nullptr) && done == p.text.count;
            kept = win32::CloseHandle(h) && kept;
        }
    }
    give(p.text.at);
    return kept;
}

inline u64 stamp() {
    u32 facts[9] = {};
    const gui::Wide path(FILE_NAME);
    if (!win32::GetFileAttributesExW(path, 0, reinterpret_cast<u8*>(facts))) return 0;
    u64 time = 0;
    __builtin_memcpy(&time, facts + 5, 8);
    return time * 31 + facts[8] + 1;
}

/// Another program may have written since: only what this one changed is laid over the file as it is now.
/// Where nothing can be written, the program keeps what it has for itself.
inline void keep() {
    if (!g_changed) return;
    const u32 error = last_error();
    List<Fact> now{};
    read_file(now);
    for (const Fact& f : g_facts) {
        if (!f.mine) continue;
        if (!f.gone) {
            (void)put(now, f.key, f.name, f.type, f.data, f.bytes, false);
            continue;
        }
        for (u32 k = now.count; k-- > 0;)
            if (same(now[k].key, f.key) && same(now[k].name, f.name)) {
                drop(now[k]);
                now.remove(k);
            }
    }
    const bool kept = write_file(now);
    List<Fact>& old = kept ? g_facts : now;
    for (Fact& f : old) drop(f);
    give(old.at);
    if (kept) {
        g_facts = now;
        g_changed = false;
        g_stamp = stamp();
    }
    set_last_error(error);
}

inline void wake(bool looks = false) {
    if (g_read && (!looks || g_changed)) return;
    const u32 error = last_error();
    const u64 now = stamp();
    if (!g_read || now != g_stamp) {
        for (Fact& f : g_facts) drop(f);
        g_facts.drop();
        read_file(g_facts);
        g_stamp = now;
    }
    g_read = true;
    set_last_error(error);
}

inline const u16* path_of(uptr h, bool* root = nullptr) {
    const u32 low = static_cast<u32>(h) - ROOTS;
    if (root) *root = low < 6;
    if (low < 6 && (h >> 16 >> 16 == 0 || h >> 16 >> 16 == 0xFFFFFFFFu || sizeof(uptr) == 4)) return lit(ROOT_NAMES[low]);
    const Key* k = reinterpret_cast<const Key*>(h);
    return h && g_world.heap.owns(k) && k->magic == KEY ? k->path : nullptr;
}
inline u16* joined(const u16* path, const u16* more) {
    while (more && *more == '\\') ++more;
    u32 n = length_of(path), m = length_of(more);
    while (m && more[m - 1] == '\\') --m;
    u16* to = static_cast<u16*>(take((n + m + 2ull) * 2));
    if (!to) return nullptr;
    __builtin_memcpy(to, path, n * 2ull);
    if (m) {
        to[n++] = '\\';
        __builtin_memcpy(to + n, more, m * 2ull);
    }
    to[n + m] = 0;
    return to;
}
inline bool exists(const u16* path) {
    for (const Fact& f : g_facts)
        if (!f.gone && (same(f.key, path) || inside(f.key, path))) return true;
    return false;
}

inline i32 open(uptr h, const u16* more, uptr* out, bool make, u32* how) {
    if (!out) return BAD_ARGUMENT;
    *out = 0;
    const sync::Host guard;
    wake(true);
    bool root = false;
    const u16* path = path_of(h, &root);
    if (!path) return BAD_KEY;
    u16* full = joined(path, more);
    if (!full) return NO_ROOM;
    const bool there = (root && same(full, path)) || exists(full);
    i32 r = there ? FINE : MISSING;
    if (!there && make) {
        r = put(g_facts, full, nullptr, NONE, nullptr, 0, true) ? FINE : NO_ROOM;
        g_changed = true;
    }
    if (how) *how = there ? 2 : 1;
    Key* k = r == FINE ? static_cast<Key*>(take(sizeof(Key))) : nullptr;
    if (!k) {
        give(full);
        return r == FINE ? NO_ROOM : r;
    }
    *k = { KEY, full };
    *out = reinterpret_cast<uptr>(k);
    return FINE;
}

inline bool wordy(u32 type) { return type == TEXT || type == OPEN_TEXT || type == TEXTS; }

inline i32 hand_out(const Fact& f, u32* type, u8* out, u32* size, bool narrow) {
    if (type) *type = f.type;
    if (out && !size) return BAD_ARGUMENT;
    const u8* data = f.data;
    u32 bytes = f.bytes;
    char* text = nullptr;
    if (narrow && wordy(f.type)) {
        const u32 n = f.bytes / 2;
        text = static_cast<char*>(take(n * 3ull + 1));
        if (!text) return NO_ROOM;
        bytes = gui::to_bytes(reinterpret_cast<const u16*>(f.data), n, text, n * 3 + 1);
        data = reinterpret_cast<const u8*>(text);
    }
    i32 r = FINE;
    if (out && *size < bytes) r = MORE;
    else if (out && bytes) __builtin_memcpy(out, data, bytes);
    if (size) *size = bytes;
    give(text);
    return r;
}
inline i32 read(uptr h, const u16* name, u32* type, u8* out, u32* size, bool narrow) {
    const sync::Host guard;
    wake();
    const u16* path = path_of(h);
    if (!path) return BAD_KEY;
    const Fact* f = find(g_facts, path, name ? name : lit(u""));
    return f && !f->gone ? hand_out(*f, type, out, size, narrow) : MISSING;
}
inline i32 write(uptr h, const u16* name, u32 type, const u8* data, u32 bytes) {
    const sync::Host guard;
    wake();
    bool root = false;
    const u16* path = path_of(h, &root);
    if (!path) return BAD_KEY;
    if (!data && bytes) return BAD_ARGUMENT;
    if (!put(g_facts, path, name ? name : lit(u""), type, data, bytes, true)) return NO_ROOM;
    g_changed = true;
    if (root) keep();
    return FINE;
}
inline i32 write_bytes(uptr h, const u16* name, u32 type, const u8* data, u32 bytes) {
    if (!wordy(type) || !data) return write(h, name, type, data, bytes);
    const gui::Wide wide(reinterpret_cast<const char*>(data), static_cast<i32>(bytes));
    return write(h, name, type, reinterpret_cast<const u8*>(wide.at), wide.count * 2);
}

inline const u16* child(const u16* path, u32 index, u32* n) {
    for (u32 i = 0; i < g_facts.count; ++i) {
        const Fact& f = g_facts[i];
        if (f.gone || !inside(f.key, path)) continue;
        const u16* from = f.key + length_of(path) + 1;
        *n = 0;
        while (from[*n] && from[*n] != '\\') ++*n;
        bool first = true;
        for (u32 k = 0; k < i && first; ++k) {
            if (g_facts[k].gone || !inside(g_facts[k].key, path)) continue;
            const u16* other = g_facts[k].key + length_of(path) + 1;
            u32 m = 0;
            while (other[m] && other[m] != '\\') ++m;
            bool even = m == *n;
            for (u32 c = 0; even && c < m; ++c) even = low_letter(from[c]) == low_letter(other[c]);
            first = !even;
        }
        if (first && index-- == 0) return from;
    }
    return nullptr;
}
inline Fact* value_at(const u16* path, u32 index) {
    for (Fact& f : g_facts)
        if (!f.gone && f.name && same(f.key, path) && index-- == 0) return &f;
    return nullptr;
}
inline i32 name_out(const u16* from, u32 n, u16* out, u32* room) {
    if (!out || !room) return BAD_ARGUMENT;
    if (*room <= n) return MORE;
    __builtin_memcpy(out, from, n * 2ull);
    out[n] = 0;
    *room = n;
    return FINE;
}

inline i32 forget(uptr h, const u16* more, bool deep) {
    const sync::Host guard;
    wake();
    const u16* path = path_of(h);
    if (!path) return BAD_KEY;
    u16* full = joined(path, more);
    if (!full) return NO_ROOM;
    i32 r = exists(full) ? FINE : MISSING;
    for (u32 i = 0; r == FINE && !deep && i < g_facts.count; ++i)
        if (!g_facts[i].gone && inside(g_facts[i].key, full)) r = 5;
    for (u32 i = 0; r == FINE && i < g_facts.count; ++i) {
        Fact& f = g_facts[i];
        if (same(f.key, full) || inside(f.key, full)) f.mine = f.gone = g_changed = true;
    }
    if (r == FINE) keep();
    give(full);
    return r;
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(i32) RegCloseKey(uptr h);
W32(i32) RegOpenKeyExW(uptr h, const u16* path, u32, u32, uptr* out) { return settings::open(h, path, out, false, nullptr); }
W32(i32) RegOpenKeyExA(uptr h, const char* path, u32, u32, uptr* out) { return settings::open(h, gui::Wide(path), out, false, nullptr); }
W32(i32) RegOpenKeyW(uptr h, const u16* path, uptr* out) { return settings::open(h, path, out, false, nullptr); }
W32(i32) RegOpenKeyA(uptr h, const char* path, uptr* out) { return settings::open(h, gui::Wide(path), out, false, nullptr); }
W32(i32) RegCreateKeyExW(uptr h, const u16* path, u32, const u16*, u32, u32, const void*, uptr* out, u32* how) { return settings::open(h, path, out, true, how); }
W32(i32) RegCreateKeyExA(uptr h, const char* path, u32, const char*, u32, u32, const void*, uptr* out, u32* how) { return settings::open(h, gui::Wide(path), out, true, how); }
W32(i32) RegCreateKeyW(uptr h, const u16* path, uptr* out) { return settings::open(h, path, out, true, nullptr); }
W32(i32) RegCreateKeyA(uptr h, const char* path, uptr* out) { return settings::open(h, gui::Wide(path), out, true, nullptr); }
W32(i32) RegSetValueExW(uptr h, const u16* name, u32, u32 type, const u8* data, u32 bytes) { return settings::write(h, name, type, data, bytes); }
W32(i32) RegSetValueExA(uptr h, const char* name, u32, u32 type, const u8* data, u32 bytes) { return settings::write_bytes(h, gui::Wide(name), type, data, bytes); }
W32(i32) RegQueryValueExW(uptr h, const u16* name, u32*, u32* type, u8* out, u32* size) { return settings::read(h, name, type, out, size, false); }
W32(i32) RegQueryValueExA(uptr h, const char* name, u32*, u32* type, u8* out, u32* size) { return settings::read(h, gui::Wide(name), type, out, size, true); }
W32(i32) RegGetValueW(uptr h, const u16* path, const u16* name, u32 wanted, u32* type, void* out, u32* size) {
    uptr key = 0;
    i32 r = settings::open(h, path, &key, false, nullptr);
    if (r) return r;
    u32 kind = 0;
    const u32 room = size ? *size : 0;
    r = settings::read(key, name, &kind, static_cast<u8*>(out), size, false);
    const u32 bit = kind == 0 ? 1 : kind == 1 ? 2 : kind == 2 ? 6 : kind == 3 ? 8 : kind == 4 ? 0x10 : kind == 7 ? 0x20 : kind == 11 ? 0x40 : 0;
    if (r != settings::MISSING && !(wanted & 0xFFFF & bit)) {
        if (size) *size = room;
        r = 1630;
    }
    if (type) *type = kind;
    (void)RegCloseKey(key);
    return r;
}
W32(i32) RegDeleteValueW(uptr h, const u16* name) {
    const sync::Host guard;
    settings::wake();
    const u16* path = settings::path_of(h);
    if (!path) return settings::BAD_KEY;
    settings::Fact* f = settings::find(settings::g_facts, path, name ? name : gui::lit(u""));
    if (!f || f->gone) return settings::MISSING;
    f->mine = f->gone = settings::g_changed = true;
    return settings::FINE;
}
W32(i32) RegDeleteValueA(uptr h, const char* name) { return RegDeleteValueW(h, gui::Wide(name)); }
W32(i32) RegDeleteKeyW(uptr h, const u16* path) { return path ? settings::forget(h, path, false) : settings::BAD_ARGUMENT; }
W32(i32) RegDeleteKeyA(uptr h, const char* path) { return RegDeleteKeyW(h, gui::Wide(path)); }
W32(i32) RegDeleteTreeW(uptr h, const u16* path) { return settings::forget(h, path, true); }
W32(i32) RegEnumKeyExW(uptr h, u32 index, u16* out, u32* room, u32*, u16*, u32*, u64* time) {
    const sync::Host guard;
    settings::wake();
    const u16* path = settings::path_of(h);
    if (!path) return settings::BAD_KEY;
    u32 n = 0;
    const u16* name = settings::child(path, index, &n);
    if (time) *time = 0;
    return name ? settings::name_out(name, n, out, room) : settings::NO_MORE;
}
W32(i32) RegEnumKeyW(uptr h, u32 index, u16* out, u32 room) { return RegEnumKeyExW(h, index, out, &room, nullptr, nullptr, nullptr, nullptr); }
W32(i32) RegEnumValueW(uptr h, u32 index, u16* out, u32* room, u32*, u32* type, u8* data, u32* size) {
    const sync::Host guard;
    settings::wake();
    const u16* path = settings::path_of(h);
    if (!path) return settings::BAD_KEY;
    const settings::Fact* f = settings::value_at(path, index);
    if (!f) return settings::NO_MORE;
    const i32 r = settings::name_out(f->name, gui::length_of(f->name), out, room);
    return r ? r : settings::hand_out(*f, type, data, size, false);
}
W32(i32) RegQueryInfoKeyW(uptr h, u16* cls, u32* cls_room, u32*, u32* keys, u32* longest_key, u32* longest_class, u32* values, u32* longest_name, u32* longest_data, u32* safety, u64* time) {
    const sync::Host guard;
    settings::wake();
    const u16* path = settings::path_of(h);
    if (!path) return settings::BAD_KEY;
    u32 count = 0, long_key = 0, n = 0, facts = 0, long_name = 0, long_data = 0;
    while (settings::child(path, count, &n)) {
        ++count;
        long_key = n > long_key ? n : long_key;
    }
    while (const settings::Fact* f = settings::value_at(path, facts)) {
        ++facts;
        n = gui::length_of(f->name);
        long_name = n > long_name ? n : long_name;
        long_data = f->bytes > long_data ? f->bytes : long_data;
    }
    if (cls && cls_room && *cls_room) *cls = 0;
    const auto tell = [](u32* to, u32 v) {
        if (to) *to = v;
    };
    tell(cls_room, 0);
    tell(keys, count);
    tell(longest_key, long_key);
    tell(longest_class, 0);
    tell(values, facts);
    tell(longest_name, long_name);
    tell(longest_data, long_data);
    tell(safety, 0);
    if (time) *time = 0;
    return settings::FINE;
}
W32(i32) RegFlushKey(uptr h) {
    const sync::Host guard;
    if (!settings::path_of(h)) return settings::BAD_KEY;
    settings::keep();
    return settings::FINE;
}
W32(i32) RegCloseKey(uptr h) {
    const sync::Host guard;
    bool root = false;
    const u16* path = settings::path_of(h, &root);
    if (!path) return settings::BAD_KEY;
    settings::keep();
    if (root) return settings::FINE;
    settings::Key* k = reinterpret_cast<settings::Key*>(h);
    k->magic = 0;
    gui::give(k->path);
    gui::give(k);
    return settings::FINE;
}

#undef W32

}
