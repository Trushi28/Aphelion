#pragma once
#include <cosmos/types.hpp>

namespace pe::modules {

inline char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

inline bool starts(const char* s, const char* prefix) {
    while (*prefix) {
        if (fold(*s) != *prefix) return false;
        ++s;
        ++prefix;
    }
    return true;
}

inline bool ends(const char* s, const char* suffix) {
    u64 n = 0, k = 0;
    while (s[n]) ++n;
    while (suffix[k]) ++k;
    if (n < k) return false;
    for (u64 i = 0; i < k; ++i) {
        if (fold(s[n - k + i]) != suffix[i]) return false;
    }
    return true;
}

inline bool is(const char* s, const char* whole) {
    while (*whole) {
        if (fold(*s) != *whole) return false;
        ++s;
        ++whole;
    }
    return *s == 0;
}

inline bool provided(const char* home) {
    constexpr const char* HOMES[] = { "kernel32.dll", "msvcrt.dll", "ucrtbase.dll", "vcruntime140.dll", "user32.dll", "gdi32.dll", "advapi32.dll", "shell32.dll",
                                      "ole32.dll", "bcrypt.dll", "rpcrt4.dll", "userenv.dll", "winmm.dll", "ws2_32.dll", "mswsock.dll",
                                      "msimg32.dll", "comctl32.dll", "comdlg32.dll", "shcore.dll", "shlwapi.dll", "uxtheme.dll", "dwmapi.dll" };
    for (const char* h : HOMES) {
        if (is(home, h)) return true;
    }
    return false;
}

inline const char* canonical(const char* dll) {
    if (is(dll, "kernel32.dll") || is(dll, "kernelbase.dll")) return "kernel32.dll";
    if (is(dll, "msvcrt.dll")) return "msvcrt.dll";
    if (is(dll, "ucrtbase.dll")) return "ucrtbase.dll";
    if (is(dll, "vcruntime140.dll") || is(dll, "vcruntime140_1.dll")) return "vcruntime140.dll";
    if (is(dll, "wsock32.dll")) return "ws2_32.dll";
    if (ends(dll, ".dll")) {
        if (starts(dll, "api-ms-win-crt-")) return "ucrtbase.dll";
        if (starts(dll, "api-ms-win-") || starts(dll, "ext-ms-win-")) return "kernel32.dll";
    }
    return dll;
}

inline const char* numbered(const char* home, u32 ordinal) {
    constexpr const char* FIRST[] = { "accept", "bind", "closesocket", "connect", "getpeername", "getsockname", "getsockopt", "htonl", "htons", "ioctlsocket", "inet_addr", "inet_ntoa",
                                      "listen", "ntohl", "ntohs", "recv", "recvfrom", "select", "send", "sendto", "setsockopt", "shutdown", "socket" };
    constexpr const char* NAMES[] = { "gethostbyaddr", "gethostbyname", "getprotobyname", "getprotobynumber", "getservbyname", "getservbyport", "gethostname" };
    if (is(home, "comctl32.dll")) {
        switch (ordinal) {
            case 17: return "InitCommonControls";
            case 410: return "SetWindowSubclass";
            case 411: return "GetWindowSubclass";
            case 412: return "RemoveWindowSubclass";
            case 413: return "DefSubclassProc";
            default: return nullptr;
        }
    }
    if (!is(home, "ws2_32.dll")) return nullptr;
    if (ordinal >= 1 && ordinal <= 23) return FIRST[ordinal - 1];
    if (ordinal >= 51 && ordinal <= 57) return NAMES[ordinal - 51];
    switch (ordinal) {
        case 111: return "WSAGetLastError";
        case 112: return "WSASetLastError";
        case 115: return "WSAStartup";
        case 116: return "WSACleanup";
        case 151: return "__WSAFDIsSet";
        default: return nullptr;
    }
}

}
