#pragma once
#include "tools.hpp"

namespace pehost::gui {

struct Pages {
    u16* text;
    u32 count;
};

inline Pages read_words(const u16* path) {
    Pages p{};
    const uptr f = win32::CreateFileW(path, 0x80000000u, 3, nullptr, 3, 0, 0);
    if (f == static_cast<uptr>(-1)) return p;
    const u32 bytes = win32::GetFileSize(f, nullptr);
    u8* raw = bytes < (1u << 22) ? static_cast<u8*>(take(bytes + 2ull)) : nullptr;
    u32 got = 0;
    if (raw && win32::ReadFile(f, raw, bytes, &got, nullptr)) {
        if (got >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {
            p.count = (got - 2) / 2;
            p.text = static_cast<u16*>(take((p.count + 1) * 2ull));
            if (p.text) __builtin_memcpy(p.text, raw + 2, p.count * 2ull);
        } else {
            const u32 skip = got >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF ? 3 : 0;
            p.text = static_cast<u16*>(take((got + 1) * 2ull));
            const i64 n = p.text ? codec::utf8_to_utf16(raw + skip, got - skip, p.text, got, false) : 0;
            p.count = n > 0 ? static_cast<u32>(n) : 0;
        }
        if (p.text) p.text[p.count] = 0;
        else p.count = 0;
    }
    give(raw);
    (void)win32::CloseHandle(f);
    return p;
}

struct Line {
    u32 from, to;
    u32 next;
};
inline Line line_at(const Pages& p, u32 at) {
    u32 end = at;
    while (end < p.count && p.text[end] != '\n') ++end;
    Line l{ at, end, end < p.count ? end + 1 : p.count };
    while (l.to > l.from && (p.text[l.to - 1] == '\r' || p.text[l.to - 1] == ' ' || p.text[l.to - 1] == '\t')) --l.to;
    while (l.from < l.to && (p.text[l.from] == ' ' || p.text[l.from] == '\t')) ++l.from;
    return l;
}
inline bool same_part(const Pages& p, u32 from, u32 to, const u16* name) {
    while (to > from && p.text[to - 1] == ' ') --to;
    u32 i = 0;
    for (; from + i < to && name[i]; ++i)
        if (low_letter(p.text[from + i]) != low_letter(name[i])) return false;
    return from + i == to && !name[i];
}

struct Spotted {
    bool section, key;
    u32 section_end;
    u32 line, next;
    u32 value, value_end;
};
inline Spotted seek_word(const Pages& p, const u16* section, const u16* key) {
    Spotted s{};
    bool in = false;
    for (u32 at = 0; at < p.count;) {
        const Line l = line_at(p, at);
        if (l.from < l.to && p.text[l.from] == '[') {
            if (in) return s;
            u32 end = l.from + 1;
            while (end < l.to && p.text[end] != ']') ++end;
            in = same_part(p, l.from + 1, end, section);
            if (in) {
                s.section = true;
                s.section_end = l.next;
            }
        } else if (in && l.from < l.to) {
            s.section_end = l.next;
            u32 eq = l.from;
            while (eq < l.to && p.text[eq] != '=') ++eq;
            if (key && eq < l.to && p.text[l.from] != ';' && same_part(p, l.from, eq, key)) {
                s.key = true;
                s.line = at;
                s.next = l.next;
                s.value = eq + 1;
                while (s.value < l.to && p.text[s.value] == ' ') ++s.value;
                s.value_end = l.to;
                return s;
            }
        }
        at = l.next;
    }
    return s;
}

inline const u16* settings_path(const u16* file, u16 (&room)[600]) {
    if (!file || !*file) file = lit(u"win.ini");
    for (u32 i = 0; file[i]; ++i)
        if (file[i] == '\\' || file[i] == '/') return file;
    const char* windows = "C:\\Windows\\";
    u32 n = 0;
    for (; windows[n]; ++n) room[n] = static_cast<u8>(windows[n]);
    for (u32 i = 0; file[i] && n < 598; ++i) room[n++] = file[i];
    room[n] = 0;
    return room;
}

inline u32 read_setting(const u16* section, const u16* key, const u16* usual, u16* out, u32 room, const u16* file) {
    if (!out || !room) return 0;
    u16 path[600];
    Pages p = read_words(settings_path(file, path));
    u32 n = 0;
    bool found = false;
    const auto put = [&](u16 c) {
        if (n + 1 < room) out[n++] = c;
    };
    if (section && key) {
        const Spotted s = seek_word(p, section, key);
        found = s.key;
        u32 from = s.value, to = s.value_end;
        if (found && to >= from + 2 && (p.text[from] == '"' || p.text[from] == '\'') && p.text[to - 1] == p.text[from]) {
            ++from;
            --to;
        }
        for (u32 i = from; found && i < to; ++i) put(p.text[i]);
    } else {
        bool in = !section;
        found = true;
        for (u32 at = 0; at < p.count;) {
            const Line l = line_at(p, at);
            at = l.next;
            if (l.from >= l.to) continue;
            if (p.text[l.from] == '[') {
                u32 end = l.from + 1;
                while (end < l.to && p.text[end] != ']') ++end;
                if (section) {
                    in = same_part(p, l.from + 1, end, section);
                    continue;
                }
                for (u32 i = l.from + 1; i < end; ++i) put(p.text[i]);
                put(0);
                continue;
            }
            if (!section || !in || p.text[l.from] == ';') continue;
            for (u32 i = l.from; i < l.to && p.text[i] != '='; ++i) put(p.text[i]);
            put(0);
        }
        if (room >= 2 && n + 1 >= room) out[room - 2] = 0;
    }
    give(p.text);
    if (!found)
        for (u32 i = 0; usual && usual[i]; ++i) put(usual[i]);
    out[n] = 0;
    return n;
}

inline bool write_setting(const u16* section, const u16* key, const u16* value, const u16* file) {
    if (!section) return true;
    u16 path[600];
    const u16* at = settings_path(file, path);
    Pages p = read_words(at);
    const Spotted s = seek_word(p, section, key);
    List<u16> out{};
    const auto part = [&](u32 from, u32 to) {
        for (u32 i = from; i < to; ++i) (void)out.push(p.text[i]);
    };
    const auto text = [&](const u16* t) {
        for (u32 i = 0; t && t[i]; ++i) (void)out.push(t[i]);
    };
    const auto line_ends = [&]() {
        if (out.count && out[out.count - 1] != '\n') text(lit(u"\r\n"));
    };
    if (!key) {
        u32 from = p.count;
        for (u32 k = 0; k < p.count && s.section;) {
            const Line l = line_at(p, k);
            if (l.from < l.to && p.text[l.from] == '[' && same_part(p, l.from + 1, l.to - 1, section)) {
                from = k;
                break;
            }
            k = l.next;
        }
        part(0, from);
        if (s.section) part(s.section_end, p.count);
    } else {
        const u32 stop = s.key ? s.line : s.section ? s.section_end : p.count;
        part(0, stop);
        if (value) {
            line_ends();
            if (!s.section) {
                text(lit(u"["));
                text(section);
                text(lit(u"]\r\n"));
            }
            text(key);
            text(lit(u"="));
            text(value);
            text(lit(u"\r\n"));
        }
        part(s.key ? s.next : stop, p.count);
    }
    char* bytes = static_cast<char*>(take(out.count * 3ull + 1));
    bool fine = false;
    if (bytes) {
        const u32 n = out.count ? to_bytes(out.at, out.count, bytes, out.count * 3 + 1) : 0;
        const uptr f = win32::CreateFileW(at, 0x40000000u, 0, nullptr, 2, 0x80, 0);
        if (f != static_cast<uptr>(-1)) {
            u32 done = 0;
            fine = !n || win32::WriteFile(f, bytes, n, &done, nullptr);
            (void)win32::CloseHandle(f);
        }
    }
    give(bytes);
    give(p.text);
    out.drop();
    return fine;
}

}

namespace pehost::win32 {

#define W32(type) PEHOST_WINAPI inline type

W32(u32) GetPrivateProfileStringW(const u16* section, const u16* key, const u16* usual, u16* out, u32 room, const u16* file) { return read_setting(section, key, usual, out, room, file); }
W32(u32) GetPrivateProfileStringA(const char* section, const char* key, const char* usual, char* out, u32 room, const char* file) {
    if (!out || !room) return 0;
    const Wide s(section), k(key), u(usual), f(file);
    u16* text = static_cast<u16*>(take(room * 2ull + 2));
    if (!text) return 0;
    const u32 n = read_setting(s, k, u, text, room, f);
    const i64 got = codec::utf16_to_utf8(text, n + 1, reinterpret_cast<u8*>(out), room, false);
    give(text);
    if (got <= 0) return out[room - 1] = 0, room - 1;
    return static_cast<u32>(got) - 1;
}
W32(u32) GetPrivateProfileIntW(const u16* section, const u16* key, i32 usual, const u16* file) {
    u16 text[32];
    if (!read_setting(section, key, nullptr, text, 32, file)) return static_cast<u32>(usual);
    const bool minus = text[0] == '-';
    u32 v = 0;
    for (u32 i = minus; is_digit(text[i]); ++i) v = v * 10 + text[i] - '0';
    return minus ? 0u - v : v;
}
W32(u32) GetPrivateProfileIntA(const char* section, const char* key, i32 usual, const char* file) {
    const Wide s(section), k(key), f(file);
    return GetPrivateProfileIntW(s, k, usual, f);
}
W32(i32) WritePrivateProfileStringW(const u16* section, const u16* key, const u16* value, const u16* file) { return write_setting(section, key, value, file); }
W32(i32) WritePrivateProfileStringA(const char* section, const char* key, const char* value, const char* file) {
    const Wide s(section), k(key), v(value), f(file);
    return write_setting(s, k, v, f);
}
W32(u32) GetProfileStringW(const u16* section, const u16* key, const u16* usual, u16* out, u32 room) { return read_setting(section, key, usual, out, room, nullptr); }
W32(u32) GetProfileStringA(const char* section, const char* key, const char* usual, char* out, u32 room) { return GetPrivateProfileStringA(section, key, usual, out, room, nullptr); }
W32(u32) GetProfileIntW(const u16* section, const u16* key, i32 usual) { return GetPrivateProfileIntW(section, key, usual, nullptr); }
W32(u32) GetProfileIntA(const char* section, const char* key, i32 usual) { return GetPrivateProfileIntA(section, key, usual, nullptr); }
W32(i32) WriteProfileStringW(const u16* section, const u16* key, const u16* value) { return write_setting(section, key, value, nullptr); }

struct VersionFacts {
    u32 size, major, minor, build, platform;
    u16 service[128];
    u16 service_major, service_minor, suite;
    u8 product, spare;
};
W32(i32) GetVersionExW(VersionFacts* f) {
    if (!f || (f->size != 276 && f->size != sizeof(VersionFacts))) return static_cast<i32>(gui::fail(ERROR_INSUFFICIENT_BUFFER));
    f->major = 10;
    f->minor = 0;
    f->build = 19045;
    f->platform = 2;
    f->service[0] = 0;
    if (f->size == sizeof(VersionFacts)) {
        f->service_major = f->service_minor = 0;
        f->suite = 0x100;
        f->product = 1;
    }
    return 1;
}
W32(i32) RtlGetVersion(VersionFacts* f) { return GetVersionExW(f) ? 0 : static_cast<i32>(0xC000000Du); }
W32(i32) IsWow64Process(uptr, i32* narrow) { return narrow ? (*narrow = sizeof(uptr) == 4, 1) : 0; }
W32(u32) GetThreadLocale() { return 0x409; }
W32(i32) SetThreadLocale(u32) { return 1; }
W32(u32) GetPriorityClass(uptr) { return 0x20; }
W32(i32) SetPriorityClass(uptr, u32) { return 1; }
W32(i32) GetCPInfoExW(u32 page, u32 flags, u8* out) {
    if (!out || !GetCPInfo(page, out)) return 0;
    const u32 real = page == 0 || page == 1 || page == 3 ? GetACP() : page;
    const u16 letter = '?';
    __builtin_memset(out + 18, 0, 10 + 520);
    __builtin_memcpy(out + 18, &letter, 2);
    __builtin_memcpy(out + 20, &real, 4);
    u16 name[24];
    (void)wsprintfW(name, gui::lit(real == 65001 ? u"65001 (UTF-8)" : u"%u"), real);
    __builtin_memcpy(out + 24, name, (gui::length_of(name) + 1) * 2ull);
    return flags == 0;
}
inline i32 own_name(const char16_t* name, u16* out, u32* room, bool counts_end) {
    const u32 n = gui::length_of(gui::lit(name));
    if (!room) return static_cast<i32>(gui::fail(ERROR_INVALID_PARAMETER));
    const bool fits = out && *room > n;
    if (fits) (void)lstrcpyW(out, gui::lit(name));
    *room = fits && !counts_end ? n : n + 1;
    return fits ? 1 : static_cast<i32>(gui::fail(counts_end ? ERROR_INSUFFICIENT_BUFFER : 111));
}
W32(i32) GetComputerNameW(u16* out, u32* room) { return own_name(u"APHELION", out, room, false); }
W32(i32) GetUserNameW(u16* out, u32* room) { return own_name(u"user", out, room, true); }
W32(void) InitCommonControls() {}
W32(i32) InitCommonControlsEx(const void*) { return 1; }

constexpr i32 NO_CLASS = static_cast<i32>(0x80040154u);
W32(i32) CoInitialize(void*) { return 0; }
W32(i32) CoInitializeEx(void*, u32) { return 0; }
W32(void) CoUninitialize() {}
W32(i32) OleInitialize(void*) { return 0; }
W32(void) OleUninitialize() {}
W32(i32) CoCreateInstance(const void*, void*, u32, const void*, void** out) {
    if (out) *out = nullptr;
    return NO_CLASS;
}
W32(void*) CoTaskMemAlloc(uptr bytes) { return g_world.heap.alloc(bytes ? bytes : 1); }
W32(void) DragAcceptFiles(uptr, i32) {}
W32(u32) DragQueryFileW(uptr, u32, u16*, u32) { return 0; }
W32(void) DragFinish(uptr) {}
W32(i32) Shell_NotifyIconW(u32, const void*) { return 0; }
W32(i32) Shell_NotifyIconA(u32, const void*) { return 0; }
W32(iptr) ShellExecuteW(uptr, const u16*, const u16*, const u16*, const u16*, i32) { return 31; }
W32(i32) ShellAboutW(uptr owner, const u16* title, const u16* text, uptr) {
    u16 name[200];
    u32 n = 0;
    for (; title && title[n] && title[n] != '#' && n < 199; ++n) name[n] = title[n];
    name[n] = 0;
    return MessageBoxW(owner, text ? text : name, name, 0x40);
}
W32(i32) ShellAboutA(uptr owner, const char* title, const char* text, uptr icon) { return ShellAboutW(owner, gui::Wide(title), gui::Wide(text), icon); }
W32(i32) SHGetFolderPathW(uptr, i32 which, uptr, u32, u16* out) {
    which &= 0xFF;
    const char* path = which == 0x1A ? "C:\\Profile\\AppData\\Roaming" : which == 0x1C ? "C:\\Profile\\AppData\\Local" : which == 0x23 ? "C:\\ProgramData" : which == 5 ? "C:\\Profile\\Documents" : which == 0 || which == 0x10 ? "C:\\Profile\\Desktop" : which == 0x28 ? "C:\\Profile" : nullptr;
    if (!out || !path) return static_cast<i32>(0x80070057u);
    (void)desktop::make_place(path);
    (void)lstrcpyW(out, gui::Wide(path));
    return 0;
}
W32(i32) WinHelpW(uptr, const u16*, u32, uptr) { return 0; }
W32(uptr) CreateStatusWindowW(u32 style, const u16* text, uptr parent, u32 id) { return CreateWindowExW(0, gui::lit(u"msctls_statusbar32"), text, style, 0, 0, 0, 0, parent, id, 0, nullptr); }
W32(i32) IsThemeActive() { return 0; }
W32(i32) IsAppThemed() { return 0; }
W32(uptr) OpenThemeData(uptr, const u16*) { return 0; }
W32(i32) CloseThemeData(uptr) { return 0; }
W32(i32) SetWindowTheme(uptr, const u16*, const u16*) { return 0; }
W32(i32) DwmIsCompositionEnabled(i32* on) { return on ? (*on = 1, 0) : static_cast<i32>(0x80070057u); }
W32(i32) DwmSetWindowAttribute(uptr, u32, const void*, u32) { return 0; }
W32(i32) DwmGetWindowAttribute(uptr, u32, void*, u32) { return static_cast<i32>(0x80070057u); }
W32(i32) DwmExtendFrameIntoClientArea(uptr, const void*) { return 0; }
W32(i32) DwmFlush() { return 0; }

#undef W32

}
