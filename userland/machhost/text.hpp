#pragma once
#include "base.hpp"

#pragma GCC push_options
#pragma GCC optimize("O2")
namespace mach {

inline u64 strlen(const char* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}

inline u64 strnlen(const char* s, u64 most_bytes) {
    u64 n = 0;
    while (n < most_bytes && s[n]) ++n;
    return n;
}

inline char* strcpy(char* to, const char* from) {
    memcpy(to, from, strlen(from) + 1);
    return to;
}

inline char* stpcpy(char* to, const char* from) {
    u64 n = strlen(from);
    memcpy(to, from, n + 1);
    return to + n;
}

inline char* stpncpy(char* to, const char* from, u64 n) {
    u64 have = strnlen(from, n);
    memcpy(to, from, have);
    memset(to + have, 0, n - have);
    return to + have;
}

inline char* strncpy(char* to, const char* from, u64 n) {
    stpncpy(to, from, n);
    return to;
}

inline char* strcat(char* to, const char* from) {
    strcpy(to + strlen(to), from);
    return to;
}

inline char* strncat(char* to, const char* from, u64 n) {
    char* end = to + strlen(to);
    u64 have = strnlen(from, n);
    memcpy(end, from, have);
    end[have] = 0;
    return to;
}

inline u64 strlcpy(char* to, const char* from, u64 room) {
    u64 n = strlen(from);
    if (room) {
        u64 take = least(n, room - 1);
        memcpy(to, from, take);
        to[take] = 0;
    }
    return n;
}

inline u64 strlcat(char* to, const char* from, u64 room) {
    u64 have = strnlen(to, room);
    return have == room ? room + strlen(from) : have + strlcpy(to + have, from, room - have);
}

inline i32 strcmp(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return static_cast<u8>(*a) - static_cast<u8>(*b);
}

inline i32 strncmp(const char* a, const char* b, u64 n) {
    for (; n; --n, ++a, ++b) {
        if (*a != *b) return static_cast<u8>(*a) - static_cast<u8>(*b);
        if (!*a) break;
    }
    return 0;
}

inline u8 plain_lower(char c) { return static_cast<u8>(c >= 'A' && c <= 'Z' ? c + 32 : c); }

inline i32 strcasecmp(const char* a, const char* b) {
    while (*a && plain_lower(*a) == plain_lower(*b)) {
        ++a;
        ++b;
    }
    return plain_lower(*a) - plain_lower(*b);
}

inline i32 strncasecmp(const char* a, const char* b, u64 n) {
    for (; n; --n, ++a, ++b) {
        if (plain_lower(*a) != plain_lower(*b)) return plain_lower(*a) - plain_lower(*b);
        if (!*a) break;
    }
    return 0;
}

inline void* memchr(const void* s, i32 c, u64 n) {
    const u8* p = static_cast<const u8*>(s);
    for (; n; --n, ++p)
        if (*p == static_cast<u8>(c)) return const_cast<u8*>(p);
    return nullptr;
}

inline void* memrchr(const void* s, i32 c, u64 n) {
    const u8* p = static_cast<const u8*>(s);
    while (n--)
        if (p[n] == static_cast<u8>(c)) return const_cast<u8*>(p + n);
    return nullptr;
}

inline void* memccpy(void* to, const void* from, i32 c, u64 n) {
    const void* end = memchr(from, c, n);
    u64 take = end ? static_cast<u64>(static_cast<const u8*>(end) - static_cast<const u8*>(from)) + 1 : n;
    memcpy(to, from, take);
    return end ? static_cast<u8*>(to) + take : nullptr;
}

inline char* strchr(const char* s, i32 c) {
    for (;; ++s) {
        if (*s == static_cast<char>(c)) return const_cast<char*>(s);
        if (!*s) return nullptr;
    }
}

inline char* strrchr(const char* s, i32 c) {
    const char* last = nullptr;
    for (;; ++s) {
        if (*s == static_cast<char>(c)) last = s;
        if (!*s) return const_cast<char*>(last);
    }
}

inline void* memmem(const void* in, u64 have, const void* what, u64 n) {
    const u8* h = static_cast<const u8*>(in);
    const u8* w = static_cast<const u8*>(what);
    if (n == 0) return nullptr;
    while (have >= n) {
        const u8* at = static_cast<const u8*>(memchr(h, w[0], have - n + 1));
        if (!at) return nullptr;
        if (memcmp(at, w, n) == 0) return const_cast<u8*>(at);
        have -= static_cast<u64>(at + 1 - h);
        h = at + 1;
    }
    return nullptr;
}

inline char* strstr(const char* in, const char* what) { return *what ? static_cast<char*>(memmem(in, strlen(in), what, strlen(what))) : const_cast<char*>(in); }

inline char* strnstr(const char* in, const char* what, u64 most_bytes) {
    return *what ? static_cast<char*>(memmem(in, strnlen(in, most_bytes), what, strlen(what))) : const_cast<char*>(in);
}

inline char* strcasestr(const char* in, const char* what) {
    u64 n = strlen(what);
    for (;; ++in) {
        if (strncasecmp(in, what, n) == 0) return const_cast<char*>(in);
        if (!*in) return nullptr;
    }
}

struct ByteSet {
    u64 word[4] = {};
    explicit ByteSet(const char* s) {
        for (; *s; ++s) word[static_cast<u8>(*s) >> 6] |= 1ull << (static_cast<u8>(*s) & 63);
    }
    bool has(char c) const { return (word[static_cast<u8>(c) >> 6] >> (static_cast<u8>(c) & 63)) & 1; }
};

inline u64 strspn(const char* s, const char* of) {
    ByteSet set(of);
    u64 n = 0;
    while (s[n] && set.has(s[n])) ++n;
    return n;
}

inline u64 strcspn(const char* s, const char* of) {
    ByteSet set(of);
    u64 n = 0;
    while (s[n] && !set.has(s[n])) ++n;
    return n;
}

inline char* strpbrk(const char* s, const char* of) {
    s += strcspn(s, of);
    return *s ? const_cast<char*>(s) : nullptr;
}

inline char* strtok_r(char* s, const char* of, char** kept) {
    if (!s) s = *kept;
    if (!s) return nullptr;
    s += strspn(s, of);
    if (!*s) {
        *kept = nullptr;
        return nullptr;
    }
    char* end = s + strcspn(s, of);
    *kept = *end ? end + 1 : nullptr;
    *end = 0;
    return s;
}

inline char* strtok(char* s, const char* of) {
    static char* kept;
    return strtok_r(s, of, &kept);
}

inline char* strsep(char** from, const char* of) {
    char* s = *from;
    if (!s) return nullptr;
    char* end = s + strcspn(s, of);
    *from = *end ? end + 1 : nullptr;
    *end = 0;
    return s;
}

inline i32 strcoll(const char* a, const char* b) { return strcmp(a, b); }

inline u64 strxfrm(char* to, const char* from, u64 room) { return room ? strlcpy(to, from, room) : strlen(from); }

inline void bzero(void* at, u64 n) { memset(at, 0, n); }
inline void bcopy(const void* from, void* to, u64 n) { memmove(to, from, n); }

inline i32 memset_s(void* at, u64 most_bytes, i32 value, u64 n) {
    if (!at) return EINVAL;
    memset(at, value, least(n, most_bytes));
    asm volatile("" : : "r"(at) : "memory");
    return n > most_bytes ? EOVERFLOW : 0;
}

inline void fill_pattern(void* at, const void* pattern, u64 size, u64 n) {
    u8* to = static_cast<u8*>(at);
    for (; n >= size; n -= size, to += size) memcpy(to, pattern, size);
    memcpy(to, pattern, n);
}
inline void memset_pattern4(void* at, const void* pattern, u64 n) { fill_pattern(at, pattern, 4, n); }
inline void memset_pattern8(void* at, const void* pattern, u64 n) { fill_pattern(at, pattern, 8, n); }
inline void memset_pattern16(void* at, const void* pattern, u64 n) { fill_pattern(at, pattern, 16, n); }

inline const char* error_text(i32 e) {
    static const char* const names[] = {
        "Undefined error: 0", "Operation not permitted", "No such file or directory", "No such process", "Interrupted system call", "Input/output error", "Device not configured",
        "Argument list too long", "Exec format error", "Bad file descriptor", "No child processes", "Resource deadlock avoided", "Cannot allocate memory", "Permission denied",
        "Bad address", "Block device required", "Resource busy", "File exists", "Cross-device link", "Operation not supported by device", "Not a directory", "Is a directory",
        "Invalid argument", "Too many open files in system", "Too many open files", "Inappropriate ioctl for device", "Text file busy", "File too large", "No space left on device",
        "Illegal seek", "Read-only file system", "Too many links", "Broken pipe", "Numerical argument out of domain", "Result too large", "Resource temporarily unavailable",
        "Operation now in progress", "Operation already in progress", "Socket operation on non-socket", "Destination address required", "Message too long",
        "Protocol wrong type for socket", "Protocol not available", "Protocol not supported", "Socket type not supported", "Operation not supported", "Protocol family not supported",
        "Address family not supported by protocol family", "Address already in use", "Can't assign requested address", "Network is down", "Network is unreachable",
        "Network dropped connection on reset", "Software caused connection abort", "Connection reset by peer", "No buffer space available", "Socket is already connected",
        "Socket is not connected", "Can't send after socket shutdown", "Too many references: can't splice", "Operation timed out", "Connection refused",
        "Too many levels of symbolic links", "File name too long", "Host is down", "No route to host", "Directory not empty", "Too many processes", "Too many users",
        "Disc quota exceeded", "Stale NFS file handle", "Too many levels of remote in path", "RPC struct is bad", "RPC version wrong", "RPC prog. not avail",
        "Program version wrong", "Bad procedure for program", "No locks available", "Function not implemented", "Inappropriate file type or format", "Authentication error",
        "Need authenticator", "Device power is off", "Device error", "Value too large to be stored in data type", "Bad executable (or shared library)",
        "Bad CPU type in executable", "Shared library version mismatch", "Malformed Mach-o file", "Operation canceled", "Identifier removed", "No message of desired type",
        "Illegal byte sequence", "Attribute not found", "Bad message", "EMULTIHOP (Reserved)", "No message available on STREAM", "ENOLINK (Reserved)", "No STR resources",
        "Not a STREAM", "Protocol error", "STREAM ioctl timeout", "Operation not supported on socket", "Policy not found", "State not recoverable", "Previous owner died",
        "Interface output queue is full",
    };
    return e >= 0 && e < static_cast<i32>(sizeof(names) / sizeof(names[0])) ? names[e] : nullptr;
}

inline char* put_number(char* to, i64 value) {
    char digits[24];
    u32 n = 0;
    u64 v = value < 0 ? 0 - static_cast<u64>(value) : static_cast<u64>(value);
    do digits[n++] = static_cast<char>('0' + v % 10);
    while (v /= 10);
    if (value < 0) *to++ = '-';
    while (n) *to++ = digits[--n];
    *to = 0;
    return to;
}

inline i32 strerror_r(i32 e, char* to, u64 room) {
    char made[48];
    const char* text = error_text(e);
    if (!text) {
        put_number(stpcpy(made, "Unknown error: "), e);
        text = made;
    }
    if (strlcpy(to, text, room) >= room) return ERANGE;
    return text == made ? EINVAL : 0;
}

inline char* strerror(i32 e) {
    char* to = self()->text;
    strerror_r(e, to, sizeof(Thread::text));
    return to;
}

inline const char* const* signal_texts() {
    static const char* const names[SIGNALS] = {
        "Signal 0", "Hangup: 1", "Interrupt: 2", "Quit: 3", "Illegal instruction: 4", "Trace/BPT trap: 5", "Abort trap: 6", "EMT trap: 7", "Floating point exception: 8", "Killed: 9",
        "Bus error: 10", "Segmentation fault: 11", "Bad system call: 12", "Broken pipe: 13", "Alarm clock: 14", "Terminated: 15", "Urgent I/O condition: 16",
        "Suspended (signal): 17", "Suspended: 18", "Continued: 19", "Child exited: 20", "Stopped (tty input): 21", "Stopped (tty output): 22", "I/O possible: 23",
        "Cputime limit exceeded: 24", "Filesize limit exceeded: 25", "Virtual timer expired: 26", "Profiling timer expired: 27", "Window size changes: 28",
        "Information request: 29", "User defined signal 1: 30", "User defined signal 2: 31",
    };
    return names;
}

inline char* strsignal(i32 s) {
    if (s > 0 && s < SIGNALS) return const_cast<char*>(signal_texts()[s]);
    char* to = self()->text;
    put_number(stpcpy(to, "Unknown signal: "), s);
    return to;
}

}
#pragma GCC pop_options
