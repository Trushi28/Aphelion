#pragma once
#include "calendar.hpp"
#include "console.hpp"
#include "digest.hpp"
#include "ucrt.hpp"
#include "winsock.hpp"

namespace pehost::desktop {

constexpr u32 ERROR_NO_SUCH_KEY = 2;
constexpr u32 ERROR_BAD_KEY = 6;
constexpr u32 ERROR_NO_DEVICE = 1167;
constexpr i32 RESULT_MISSING = static_cast<i32>(0x80070002u);
constexpr i32 RESULT_BAD_ARGUMENT = static_cast<i32>(0x80070057u);
constexpr i32 RESULT_NO_MEMORY = static_cast<i32>(0x8007000Eu);

constexpr i32 NT_UNSUCCESSFUL = static_cast<i32>(0xC0000001u);
constexpr i32 NT_BAD_HANDLE = static_cast<i32>(0xC0000008u);
constexpr i32 NT_BAD_ARGUMENT = static_cast<i32>(0xC000000Du);
constexpr i32 NT_NO_MEMORY = static_cast<i32>(0xC0000017u);
constexpr i32 NT_TOO_SMALL = static_cast<i32>(0xC0000023u);
constexpr i32 NT_NOT_SUPPORTED = static_cast<i32>(0xC00000BBu);
constexpr i32 NT_NOT_FOUND = static_cast<i32>(0xC0000225u);

constexpr u16 VK_BACK = 0x08, VK_TAB = 0x09, VK_RETURN = 0x0D, VK_SHIFT = 0x10, VK_CONTROL = 0x11, VK_MENU = 0x12, VK_CAPITAL = 0x14, VK_ESCAPE = 0x1B;
constexpr u32 US_KEYBOARD = 0x04090409;

inline bool no(u32 error) {
    set_last_error(error);
    return false;
}

inline bool same_text(const u16* a, const char* b) {
    while (*a && *a == static_cast<u8>(*b)) {
        ++a;
        ++b;
    }
    return *a == static_cast<u8>(*b);
}

inline bool random_bytes(u8* out, u64 count) {
    for (u64 i = 0; i < count; i += 4) {
        u32 value = 0;
        if (ucrt::rand_s(&value) != 0) return false;
        for (u64 k = i; k < count && k < i + 4; ++k, value >>= 8) out[k] = static_cast<u8>(value);
    }
    return true;
}

struct Named {
    u16 vk;
    u16 scan;
    u16 sign;
};

constexpr Named NAMED[] = {
    { VK_BACK, 14, '\b' }, { VK_TAB, 15, '\t' }, { VK_RETURN, 28, '\r' }, { VK_ESCAPE, 1, 0x1B }, { VK_SHIFT, 42, 0 }, { VK_CONTROL, 29, 0 }, { VK_MENU, 56, 0 },
    { VK_CAPITAL, 58, 0 }, { 0x90, 69, 0 }, { 0x91, 70, 0 }, { 0x60, 82, '0' }, { 0x61, 79, '1' }, { 0x62, 80, '2' }, { 0x63, 81, '3' }, { 0x64, 75, '4' },
    { 0x65, 76, '5' }, { 0x66, 77, '6' }, { 0x67, 71, '7' }, { 0x68, 72, '8' }, { 0x69, 73, '9' }, { 0x6A, 55, '*' }, { 0x6B, 78, '+' }, { 0x6D, 74, '-' },
    { 0x6E, 83, '.' }, { 0x6F, 53, '/' },
};

inline Named key_of(u32 vk) {
    for (u32 i = 0; i < sizeof(console::KEY_SCANS); ++i) {
        const char base = console::BASE_KEYS[i];
        if (console::vk_of(base) == vk) return { static_cast<u16>(vk), console::KEY_SCANS[i], static_cast<u16>(base >= 'a' && base <= 'z' ? base - 32 : base) };
    }
    for (const Named& n : NAMED)
        if (n.vk == vk) return n;
    for (const console::Special& s : console::SPECIALS)
        if (s.vk == vk) return { s.vk, s.scan, 0 };
    return {};
}

inline u32 vk_of_scan(u32 scan, bool extended) {
    for (const console::Special& s : console::SPECIALS)
        if (s.scan == scan && (extended || s.vk >= 0x70)) return s.vk;
    for (u32 i = 0; i < sizeof(console::KEY_SCANS); ++i)
        if (console::KEY_SCANS[i] == scan) return console::vk_of(console::BASE_KEYS[i]);
    for (const Named& n : NAMED)
        if (n.scan == scan && n.vk < 0x60) return n.vk;
    for (const console::Special& s : console::SPECIALS)
        if (s.scan == scan) return s.vk;
    return 0;
}

constexpr u32 ALGORITHM = 0x676C6121;
constexpr u32 HASHING = 0x68736821;

struct Algorithm {
    u32 magic;
    bool random;
    digest::Kind kind;
};

struct Hashing {
    u32 magic;
    bool ours;
    digest::Hash hash;
};

inline Algorithm* algorithm_of(void* p) { return p && static_cast<Algorithm*>(p)->magic == ALGORITHM ? static_cast<Algorithm*>(p) : nullptr; }
inline Hashing* hashing_of(void* p) { return p && static_cast<Hashing*>(p)->magic == HASHING ? static_cast<Hashing*>(p) : nullptr; }

struct Place {
    u32 id[4];
    const char* path;
};

constexpr const char* PROFILE = "C:\\Profile";
constexpr Place PLACES[] = {
    { { 0x5E6C858F, 0x47600E22, 0x33EAFE9A, 0x7371B617 }, "C:\\Profile" },
    { { 0xF1B32785, 0x4FCF6FBA, 0x8E7B559D, 0x9170157F }, "C:\\Profile\\AppData\\Local" },
    { { 0x3EB685DB, 0x4CF665F9, 0xEFE33AA0, 0x3D9F7265 }, "C:\\Profile\\AppData\\Roaming" },
    { { 0xFDD39AD0, 0x46AF238F, 0x856CB4AD, 0xC7690348 }, "C:\\Profile\\Documents" },
    { { 0xB4BFCC3A, 0x424CDB2C, 0xE97F29B0, 0x41C6879A }, "C:\\Profile\\Desktop" },
    { { 0x4C5C32FF, 0x43B0BB9D, 0x722DB4B5, 0xA4AA4EE5 }, "C:\\Profile\\Saved Games" },
    { { 0x62AB5D82, 0x4DC3FDC1, 0x0D07DDA9, 0x975D491D }, "C:\\ProgramData" },
};

inline bool make_place(const char* path) {
    char part[128];
    for (u32 i = 0;; ++i) {
        if ((path[i] == '\\' && i > 2) || path[i] == 0) {
            part[i] = 0;
            if (!win32::CreateDirectoryA(part, nullptr) && last_error() != ERROR_ALREADY_EXISTS) return false;
        }
        if (path[i] == 0) return true;
        part[i] = path[i];
    }
}

inline void message(const u16* text) {
    char line[256];
    u32 n = 0;
    while (text && text[n]) ++n;
    for (u32 at = 0; at < n;) {
        u32 take = n - at < 80 ? n - at : 80;
        if (take > 1 && text[at + take - 1] >= 0xD800 && text[at + take - 1] < 0xDC00) --take;
        const i64 bytes = codec::utf16_to_utf8(text + at, take, reinterpret_cast<u8*>(line), sizeof(line), false);
        if (bytes > 0) console::write_primary(2, line, static_cast<u32>(bytes));
        at += take;
    }
    console::write_primary(2, "\n", 1);
}

}

namespace pehost::win32 {

PEHOST_WINAPI inline i32 Beep(u32 hertz, u32 milliseconds) {
    if (hertz < 37 || hertz > 32767) return desktop::no(ERROR_INVALID_PARAMETER);
    if (winmm::tone(hertz, milliseconds, true)) return 1;
    if (!console::present()) return desktop::no(desktop::ERROR_NO_DEVICE);
    console::say("\a", 1);
    g_runtime->sleep_ms(milliseconds);
    return 1;
}

PEHOST_WINAPI inline i32 MessageBeep(u32) {
    if (winmm::tone(880, 120, false)) return 1;
    if (!console::present()) return desktop::no(desktop::ERROR_NO_DEVICE);
    console::say("\a", 1);
    return 1;
}

PEHOST_WINAPI inline void DebugBreak() { asm volatile("int3"); }
PEHOST_WINAPI inline void OutputDebugStringA(const char*) {}
PEHOST_WINAPI inline void OutputDebugStringW(const u16*) {}
PEHOST_WINAPI inline i32 IsThreadAFiber() { return 0; }

PEHOST_WINAPI inline uptr OpenProcess(u32, i32, u32 id) {
    if (id == GetCurrentProcessId()) return CURRENT_PROCESS;
    set_last_error(ERROR_INVALID_PARAMETER);
    return 0;
}

PEHOST_WINAPI inline i32 GetDiskFreeSpaceA(const char*, u32*, u32*, u32*, u32*) { return desktop::no(ERROR_NOT_SUPPORTED); }

PEHOST_WINAPI inline void* GlobalAlloc(u32 flags, uptr bytes) { return HeapAlloc(GetProcessHeap(), flags & 0x40 ? HEAP_ZERO_MEMORY : 0, bytes ? bytes : 1); }

PEHOST_WINAPI inline void* GlobalFree(void* p) {
    if (!p || HeapFree(GetProcessHeap(), 0, p)) return nullptr;
    set_last_error(ERROR_INVALID_HANDLE);
    return p;
}

PEHOST_WINAPI inline void* GlobalLock(void* p) {
    if (p && g_world.heap.owns(p)) return p;
    set_last_error(ERROR_INVALID_HANDLE);
    return nullptr;
}

PEHOST_WINAPI inline i32 GlobalUnlock(void* p) {
    set_last_error(p && g_world.heap.owns(p) ? 0 : ERROR_INVALID_HANDLE);
    return 0;
}

PEHOST_WINAPI inline i32 HeapValidate(uptr heap, u32, const void* p) {
    if (heap != GetProcessHeap()) return desktop::no(ERROR_INVALID_HANDLE);
    return p ? g_world.heap.owns(p) : g_world.heap.check();
}

PEHOST_WINAPI inline i32 HeapQueryInformation(uptr heap, u32 what, void* out, uptr size, uptr* needed) {
    if (heap && heap != GetProcessHeap()) return desktop::no(ERROR_INVALID_HANDLE);
    if (what != 0) return desktop::no(ERROR_INVALID_PARAMETER);
    if (needed) *needed = 4;
    if (!out || size < 4) return desktop::no(ERROR_INSUFFICIENT_BUFFER);
    *static_cast<u32*>(out) = 0;
    return 1;
}

PEHOST_WINAPI inline i32 VerifyVersionInfoW(const u8* info, u32 types, u64 mask) {
    constexpr u32 PLAIN = 276, FULL = 284, FULL_A = 156, PACK_A = 148, PACK_W = 276, HEAD = 20;
    if (!info || *reinterpret_cast<const u32*>(info) < (types & 0xF0u ? FULL : PLAIN)) return desktop::no(ERROR_INVALID_PARAMETER);
    alignas(4) u8 narrow[FULL_A] = {};
    for (u32 i = 4; i < HEAD; ++i) narrow[i] = info[i];
    if (types & 0xF0u)
        for (u32 i = 0; i < FULL_A - PACK_A; ++i) narrow[PACK_A + i] = info[PACK_W + i];
    *reinterpret_cast<u32*>(narrow) = types & 0xF0u ? FULL_A : PACK_A;
    return VerifyVersionInfoA(narrow, types, mask);
}

PEHOST_WINAPI inline i32 PeekNamedPipe(uptr handle, void* buffer, u32 size, u32* got, u32* ready, u32* left) {
    if (got) *got = 0;
    if (ready) *ready = 0;
    if (left) *left = 0;
    u64 end = 0;
    {
        sync::Host guard;
        const io::Pipe* p = io::pipe_of(handle);
        if (p) end = p->reader;
    }
    if (!end || !g_runtime->pipe_peek) return desktop::no(console::stream_of(handle) >= 0 ? ERROR_INVALID_FUNCTION : ERROR_INVALID_HANDLE);
    if (buffer && size) {
        memory::open_for_write(buffer, size);
        const i64 n = g_runtime->pipe_peek(end, 0, buffer, size);
        if (n == 0 || (n < 0 && n != IO_AGAIN)) return desktop::no(ERROR_BROKEN_PIPE);
        if (got && n > 0) *got = static_cast<u32>(n);
    }
    u8 part[512];
    u64 all = 0;
    for (;;) {
        const i64 n = g_runtime->pipe_peek(end, all, part, sizeof(part));
        if (n == 0 && all == 0) return desktop::no(ERROR_BROKEN_PIPE);
        if (n <= 0) break;
        all += static_cast<u64>(n);
    }
    if (ready) *ready = static_cast<u32>(all);
    return 1;
}

PEHOST_WINAPI inline i32 OpenProcessToken(uptr process, u32, uptr* token) {
    if (!token) return desktop::no(ERROR_INVALID_PARAMETER);
    if (process != CURRENT_PROCESS) return desktop::no(ERROR_INVALID_HANDLE);
    sync::Host guard;
    *token = io::new_handle(sync::OBJ_TOKEN, 0, false);
    return *token ? 1 : desktop::no(ERROR_NOT_ENOUGH_MEMORY);
}

PEHOST_WINAPI inline i32 GetUserProfileDirectoryA(uptr token, char* out, u32* size) {
    {
        sync::Host guard;
        const sync::Object* o = objects::resolve(token);
        if (!o || o->kind != sync::OBJ_TOKEN) return desktop::no(ERROR_INVALID_HANDLE);
    }
    if (!size) return desktop::no(ERROR_INVALID_PARAMETER);
    const u32 need = fsys::length_of(desktop::PROFILE) + 1;
    const u32 have = *size;
    *size = need;
    if (!out || have < need) return desktop::no(ERROR_INSUFFICIENT_BUFFER);
    if (!desktop::make_place(desktop::PROFILE)) return 0;
    for (u32 i = 0; i < need; ++i) out[i] = desktop::PROFILE[i];
    return 1;
}

PEHOST_WINAPI inline i32 BCryptOpenAlgorithmProvider(void** out, const u16* name, const u16*, u32 flags) {
    using namespace desktop;
    if (!out || !name) return NT_BAD_ARGUMENT;
    *out = nullptr;
    if (flags & ~0x20u) return NT_NOT_SUPPORTED;
    struct Known {
        const char* name;
        bool random;
        digest::Kind kind;
    };
    constexpr Known KNOWN[] = { { "RNG", true, digest::Kind::Md4 }, { "MD4", false, digest::Kind::Md4 }, { "MD5", false, digest::Kind::Md5 }, { "SHA1", false, digest::Kind::Sha1 }, { "SHA256", false, digest::Kind::Sha256 } };
    for (const Known& k : KNOWN) {
        if (!same_text(name, k.name)) continue;
        Algorithm* a = static_cast<Algorithm*>(g_world.heap.alloc(sizeof(Algorithm)));
        if (!a) return NT_NO_MEMORY;
        *a = { ALGORITHM, k.random, k.kind };
        *out = a;
        return 0;
    }
    return NT_NOT_FOUND;
}

PEHOST_WINAPI inline i32 BCryptCloseAlgorithmProvider(void* algorithm, u32) {
    desktop::Algorithm* a = desktop::algorithm_of(algorithm);
    if (!a) return desktop::NT_BAD_HANDLE;
    a->magic = 0;
    g_world.heap.free(a);
    return 0;
}

PEHOST_WINAPI inline i32 BCryptGetProperty(void* object, const u16* name, u8* out, u32 size, u32* got, u32) {
    using namespace desktop;
    const Algorithm* a = algorithm_of(object);
    const Hashing* h = a ? nullptr : hashing_of(object);
    if (!a && !h) return NT_BAD_HANDLE;
    if (!name || !got) return NT_BAD_ARGUMENT;
    if (a && a->random) return NT_NOT_SUPPORTED;
    const digest::Kind kind = a ? a->kind : h->hash.kind;
    u32 value = 0;
    if (same_text(name, "ObjectLength")) value = sizeof(Hashing);
    else if (same_text(name, "HashDigestLength")) value = digest::bytes_of(kind);
    else if (same_text(name, "HashBlockLength")) value = digest::BLOCK;
    else return NT_NOT_SUPPORTED;
    *got = 4;
    if (!out) return 0;
    if (size < 4) return NT_TOO_SMALL;
    for (u32 i = 0; i < 4; ++i) out[i] = static_cast<u8>(value >> 8 * i);
    return 0;
}

PEHOST_WINAPI inline i32 BCryptCreateHash(void* algorithm, void** out, void* object, u32 size, const void* secret, u32 secret_size, u32 flags) {
    using namespace desktop;
    const Algorithm* a = algorithm_of(algorithm);
    if (!a) return NT_BAD_HANDLE;
    if (!out) return NT_BAD_ARGUMENT;
    if (a->random || secret || secret_size || flags) return NT_NOT_SUPPORTED;
    if (object && size < sizeof(Hashing)) return NT_TOO_SMALL;
    const bool ours = !object;
    Hashing* h = static_cast<Hashing*>(ours ? g_world.heap.alloc(sizeof(Hashing)) : object);
    if (!h) return NT_NO_MEMORY;
    h->magic = HASHING;
    h->ours = ours;
    digest::begin(h->hash, a->kind);
    *out = h;
    return 0;
}

PEHOST_WINAPI inline i32 BCryptHashData(void* hash, const u8* data, u32 size, u32) {
    desktop::Hashing* h = desktop::hashing_of(hash);
    if (!h) return desktop::NT_BAD_HANDLE;
    if (!data && size) return desktop::NT_BAD_ARGUMENT;
    digest::add(h->hash, data, size);
    return 0;
}

PEHOST_WINAPI inline i32 BCryptFinishHash(void* hash, u8* out, u32 size, u32) {
    desktop::Hashing* h = desktop::hashing_of(hash);
    if (!h) return desktop::NT_BAD_HANDLE;
    if (!out || size != digest::bytes_of(h->hash.kind)) return desktop::NT_BAD_ARGUMENT;
    digest::finish(h->hash, out);
    digest::begin(h->hash, h->hash.kind);
    return 0;
}

PEHOST_WINAPI inline i32 BCryptDestroyHash(void* hash) {
    desktop::Hashing* h = desktop::hashing_of(hash);
    if (!h) return desktop::NT_BAD_HANDLE;
    h->magic = 0;
    if (h->ours) g_world.heap.free(h);
    return 0;
}

PEHOST_WINAPI inline i32 BCryptGenRandom(void* algorithm, u8* out, u32 size, u32 flags) {
    using namespace desktop;
    const Algorithm* a = algorithm_of(algorithm);
    if (algorithm ? !a || !a->random : !(flags & 2)) return NT_BAD_HANDLE;
    if (!out && size) return NT_BAD_ARGUMENT;
    return random_bytes(out, size) ? 0 : NT_UNSUCCESSFUL;
}

PEHOST_WINAPI inline i32 UuidCreate(u8* out) {
    if (!desktop::random_bytes(out, 16)) return 1726;
    out[7] = static_cast<u8>((out[7] & 0x0F) | 0x40);
    out[8] = static_cast<u8>((out[8] & 0x3F) | 0x80);
    return 0;
}

PEHOST_WINAPI inline i32 UuidToStringA(const u8* id, char** out) {
    constexpr u8 ORDER[16] = { 3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15 };
    char* text = static_cast<char*>(g_world.heap.alloc(37));
    if (!text) return 14;
    u32 n = 0;
    for (u32 i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) text[n++] = '-';
        const u8 b = id ? id[ORDER[i]] : 0;
        text[n++] = "0123456789abcdef"[b >> 4];
        text[n++] = "0123456789abcdef"[b & 15];
    }
    text[n] = 0;
    *out = text;
    return 0;
}

PEHOST_WINAPI inline i32 RpcStringFreeA(char** text) {
    if (text && *text) g_world.heap.free(*text);
    if (text) *text = nullptr;
    return 0;
}

PEHOST_WINAPI inline void CoTaskMemFree(void* p) {
    if (p) g_world.heap.free(p);
}

PEHOST_WINAPI inline i32 SHGetKnownFolderPath(const u32* id, u32, uptr, u16** out) {
    using namespace desktop;
    if (!id || !out) return RESULT_BAD_ARGUMENT;
    *out = nullptr;
    for (const Place& p : PLACES) {
        if (id[0] != p.id[0] || id[1] != p.id[1] || id[2] != p.id[2] || id[3] != p.id[3]) continue;
        if (!make_place(p.path)) return static_cast<i32>(0x80070000u | last_error());
        const u32 n = fsys::length_of(p.path) + 1;
        u16* text = static_cast<u16*>(g_world.heap.alloc(n * 2));
        if (!text) return RESULT_NO_MEMORY;
        for (u32 i = 0; i < n; ++i) text[i] = static_cast<u8>(p.path[i]);
        *out = text;
        return 0;
    }
    return RESULT_MISSING;
}

PEHOST_WINAPI inline uptr ShellExecuteA(uptr, const char*, const char*, const char*, const char*, i32) {
    constexpr u64 NO_PROGRAM_FOR_IT = 31;
    return NO_PROGRAM_FOR_IT;
}

PEHOST_WINAPI inline i32 SymInitialize(uptr, const char*, i32) { return desktop::no(ERROR_NOT_SUPPORTED); }
PEHOST_WINAPI inline i32 SymCleanup(uptr) { return desktop::no(ERROR_INVALID_HANDLE); }
PEHOST_WINAPI inline i32 SymFromAddr(uptr, u64, u64*, void*) { return desktop::no(ERROR_INVALID_HANDLE); }
PEHOST_WINAPI inline i32 SymGetLineFromAddr64(uptr, u64, u32*, void*) { return desktop::no(ERROR_INVALID_HANDLE); }

PEHOST_WINAPI inline uptr GetKeyboardLayout(u32) { return desktop::US_KEYBOARD; }

PEHOST_WINAPI inline u32 MapVirtualKeyW(u32 code, u32 how) {
    switch (how) {
        case 0:
        case 4: return desktop::key_of(code).scan;
        case 1: return desktop::vk_of_scan(code & 0xFF, false);
        case 3: return desktop::vk_of_scan(code & 0xFF, (code & 0xFF00) == 0xE000);
        case 2: return desktop::key_of(code).sign;
        default: return 0;
    }
}
PEHOST_WINAPI inline u32 MapVirtualKeyA(u32 code, u32 how) { return MapVirtualKeyW(code, how); }

PEHOST_WINAPI inline i32 ToAscii(u32 vk, u32 scan, const u8* state, u16* out, u32) {
    using namespace desktop;
    if (!out || scan & 0x8000) return 0;
    const bool shift = state && state[VK_SHIFT] & 0x80, control = state && state[VK_CONTROL] & 0x80, capitals = state && state[VK_CAPITAL] & 1;
    for (u32 i = 0; i < sizeof(console::KEY_SCANS); ++i) {
        const char base = console::BASE_KEYS[i];
        if (console::vk_of(base) != vk) continue;
        const bool letter = base >= 'a' && base <= 'z';
        char sign = (letter ? shift != capitals : shift) ? console::SHIFT_KEYS[i] : base;
        if (control) {
            if (letter) sign = static_cast<char>(base - 'a' + 1);
            else if (base >= '[' && base <= ']') sign = static_cast<char>(base & 0x1F);
            else if (base != ' ') return 0;
        }
        *out = static_cast<u8>(sign);
        return 1;
    }
    const Named n = key_of(vk);
    if (!n.sign) return 0;
    *out = control && vk == VK_RETURN ? '\n' : control && vk == VK_BACK ? 0x7F : n.sign;
    return 1;
}

}

namespace pehost {

inline const ImportTable* desktop_imports() {
#define PEHOST_D(dll, name) { dll, #name, reinterpret_cast<void*>(&win32::name) }
#define PEHOST_K(name) PEHOST_D("kernel32.dll", name)
#define PEHOST_U(name) PEHOST_D("user32.dll", name)
#define PEHOST_B(name) PEHOST_D("bcrypt.dll", name)
    static const Import items[] = {
        PEHOST_K(Beep), PEHOST_K(DebugBreak), PEHOST_K(OutputDebugStringA), PEHOST_K(OutputDebugStringW), PEHOST_K(IsThreadAFiber), PEHOST_K(OpenProcess),
        PEHOST_K(GetDiskFreeSpaceA), PEHOST_K(GlobalAlloc), PEHOST_K(GlobalFree), PEHOST_K(GlobalLock), PEHOST_K(GlobalUnlock), PEHOST_K(HeapValidate),
        PEHOST_K(HeapQueryInformation), PEHOST_K(VerifyVersionInfoW), PEHOST_K(PeekNamedPipe), PEHOST_K(GetDateFormatW), PEHOST_K(GetTimeFormatW),
        PEHOST_D("advapi32.dll", OpenProcessToken),
        PEHOST_D("userenv.dll", GetUserProfileDirectoryA),
        PEHOST_B(BCryptOpenAlgorithmProvider), PEHOST_B(BCryptCloseAlgorithmProvider), PEHOST_B(BCryptGetProperty), PEHOST_B(BCryptCreateHash),
        PEHOST_B(BCryptHashData), PEHOST_B(BCryptFinishHash), PEHOST_B(BCryptDestroyHash), PEHOST_B(BCryptGenRandom),
        PEHOST_D("rpcrt4.dll", UuidCreate), PEHOST_D("rpcrt4.dll", UuidToStringA), PEHOST_D("rpcrt4.dll", RpcStringFreeA), PEHOST_D("ole32.dll", CoTaskMemFree),
        PEHOST_D("shell32.dll", SHGetKnownFolderPath), PEHOST_D("shell32.dll", ShellExecuteA),
        PEHOST_D("dbghelp.dll", SymInitialize), PEHOST_D("dbghelp.dll", SymCleanup), PEHOST_D("dbghelp.dll", SymFromAddr),
        PEHOST_D("dbghelp.dll", SymGetLineFromAddr64),
        PEHOST_U(GetKeyboardLayout), PEHOST_U(MapVirtualKeyW), PEHOST_U(MapVirtualKeyA),
        PEHOST_U(ToAscii), PEHOST_U(MessageBeep),
    };
#undef PEHOST_B
#undef PEHOST_U
#undef PEHOST_K
#undef PEHOST_D
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), socket_imports() };
    return &table;
}

}
