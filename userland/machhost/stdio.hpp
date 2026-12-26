#pragma once
#include "files.hpp"
#include "scan.hpp"

namespace mach {

constexpr i32 SLBF = 1, SNBF = 2, SRD = 4, SWR = 8, SRW = 0x10, SEOF = 0x20, SERR = 0x40, SMBF = 0x80, SAPP = 0x100;
constexpr i32 FULL_BUFFER = 0, LINE_BUFFER = 1, NO_BUFFER = 2;
constexpr i32 FILE_BUFFER = 4096;
constexpr i32 PUSHED = 64;
constexpr i32 END_OF_FILE = -1;

struct Extra {
    u8* saved;
    Lock lock;
    volatile u32 owner;
    u32 depth;
    File* next;
    File* previous;
    i32 wide;
    i32 child;
    Partial reading;
    bool fixed;
    void* memory;
    u8 pushed[PUSHED];
};

struct Stream {
    File file;
    Extra extra;
};

i32 file_read(void* cookie, char* to, i32 n);
i32 file_write(void* cookie, const char* from, i32 n);
i64 file_seek(void* cookie, i64 offset, i32 whence);
i32 file_close(void* cookie);

inline constinit Stream g_standard[3]{};
inline constinit File* g_in = &g_standard[0].file;
inline constinit File* g_out = &g_standard[1].file;
inline constinit File* g_error_out = &g_standard[2].file;
inline constinit Lock g_streams_lock{};
inline constinit File* g_streams = nullptr;

inline i32 file_read(void* cookie, char* to, i32 n) { return static_cast<i32>(read(static_cast<File*>(cookie)->fd, to, static_cast<u64>(n))); }
inline i32 file_write(void* cookie, const char* from, i32 n) { return static_cast<i32>(write(static_cast<File*>(cookie)->fd, from, static_cast<u64>(n))); }
inline i64 file_seek(void* cookie, i64 offset, i32 whence) { return lseek(static_cast<File*>(cookie)->fd, offset, whence); }
inline i32 file_close(void* cookie) { return close(static_cast<File*>(cookie)->fd); }

inline void flockfile(File* f) {
    Extra* x = f->extra;
    u32 me = self()->id;
    if (__atomic_load_n(&x->owner, __ATOMIC_RELAXED) != me) {
        x->lock.take();
        __atomic_store_n(&x->owner, me, __ATOMIC_RELAXED);
    }
    ++x->depth;
}
inline i32 ftrylockfile(File* f) {
    Extra* x = f->extra;
    u32 me = self()->id;
    if (__atomic_load_n(&x->owner, __ATOMIC_RELAXED) != me) {
        if (!x->lock.try_take()) return -1;
        __atomic_store_n(&x->owner, me, __ATOMIC_RELAXED);
    }
    ++x->depth;
    return 0;
}
inline void funlockfile(File* f) {
    Extra* x = f->extra;
    if (--x->depth) return;
    __atomic_store_n(&x->owner, 0u, __ATOMIC_RELAXED);
    x->lock.give();
}

struct Held {
    File* f;
    explicit Held(File* file) : f(file) { flockfile(f); }
    ~Held() { funlockfile(f); }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
};

inline void enlist(Stream* s) {
    Guard guard(g_streams_lock);
    s->extra.previous = nullptr;
    s->extra.next = g_streams;
    if (g_streams) g_streams->extra->previous = &s->file;
    g_streams = &s->file;
}
inline void delist(File* f) {
    Guard guard(g_streams_lock);
    Extra* x = f->extra;
    if (x->previous) x->previous->extra->next = x->next;
    else g_streams = x->next;
    if (x->next) x->next->extra->previous = x->previous;
}

inline void set_up(Stream* s, i32 fd, i16 flags) {
    s->file = File{};
    s->extra = Extra{};
    s->file.fd = static_cast<i16>(fd);
    s->file.flags = flags;
    s->file.cookie = &s->file;
    s->file.read = &file_read;
    s->file.write = &file_write;
    s->file.seek = &file_seek;
    s->file.close = &file_close;
    s->file.extra = &s->extra;
    s->file.block = FILE_BUFFER;
}

inline void start_streams() {
    const i16 flags[3] = { SRD, SWR, SWR | SNBF };
    for (i32 i = 3; i-- > 0;) {
        set_up(&g_standard[i], i, flags[i]);
        g_standard[i].extra.fixed = true;
        enlist(&g_standard[i]);
    }
}

inline Stream* new_stream(i32 fd, i16 flags) {
    Stream* s = static_cast<Stream*>(malloc(sizeof(Stream)));
    if (!s) return nullptr;
    set_up(s, fd, flags);
    enlist(s);
    return s;
}

inline void make_buffer(File* f) {
    if (f->buffer.base) return;
    if (!(f->flags & SNBF)) {
        if (u8* p = static_cast<u8*>(malloc(FILE_BUFFER))) {
            f->buffer = { p, FILE_BUFFER };
            f->flags |= SMBF;
            i32 saved = self()->error;
            if (f->fd >= 0 && (f->flags & (SWR | SRW)) && isatty(f->fd)) f->flags |= SLBF;
            self()->error = saved;
            f->p = p;
            return;
        }
        f->flags |= SNBF;
    }
    f->buffer = { f->one, 1 };
    f->p = f->one;
}

inline void count_room(File* f) {
    i32 used = static_cast<i32>(f->p - f->buffer.base);
    if (!(f->flags & SWR)) {
        f->w = f->line_size = 0;
    } else if (f->flags & SNBF) {
        f->w = f->line_size = 0;
    } else if (f->flags & SLBF) {
        f->w = -used;
        f->line_size = -f->buffer.size;
    } else {
        f->w = f->buffer.size - used;
        f->line_size = 0;
    }
}

inline bool send(File* f, const u8* from, i64 n) {
    while (n > 0) {
        i32 r = f->write ? f->write(f->cookie, reinterpret_cast<const char*>(from), static_cast<i32>(least<i64>(n, 1 << 30))) : static_cast<i32>(fail(EBADF));
        if (r <= 0) {
            if (r < 0 && self()->error == EAGAIN) f->flags &= static_cast<i16>(~SERR);
            f->flags |= SERR;
            return false;
        }
        from += r;
        n -= r;
    }
    return true;
}

inline void drop_pushed(File* f) {
    if (!f->back.base) return;
    f->back.base = nullptr;
    f->p = f->extra->saved;
    f->r = f->kept_r;
    f->kept_r = 0;
}

inline i32 flush_held(File* f) {
    if (f->flags & SWR) {
        if (!f->buffer.base) return 0;
        i64 n = f->p - f->buffer.base;
        f->p = f->buffer.base;
        bool ok = n <= 0 || send(f, f->buffer.base, n);
        count_room(f);
        return ok ? 0 : END_OF_FILE;
    }
    if ((f->flags & SRD) && f->buffer.base) {
        i64 left = f->r;
        if (f->back.base) left = f->kept_r + f->r;
        if (left && f->seek && f->fd >= 0) {
            i32 saved = self()->error;
            if (f->seek(f->cookie, -left, 1) >= 0) {
                f->back.base = nullptr;
                f->kept_r = 0;
                f->r = 0;
                f->p = f->buffer.base;
            }
            self()->error = saved;
        }
    }
    return 0;
}

inline bool can_write(File* f) {
    if (!(f->flags & SWR)) {
        if (!(f->flags & SRW)) {
            f->flags |= SERR;
            self()->error = EBADF;
            return false;
        }
        if (f->flags & SRD) {
            i64 left = f->back.base ? f->kept_r + f->r : f->r;
            f->back.base = nullptr;
            f->kept_r = 0;
            if (left && f->seek) f->seek(f->cookie, -left, 1);
            f->flags &= static_cast<i16>(~(SRD | SEOF));
            f->r = 0;
            f->p = f->buffer.base;
        }
        f->flags |= SWR;
    }
    make_buffer(f);
    count_room(f);
    return true;
}

inline bool can_read(File* f) {
    if (f->flags & SRD) {
        make_buffer(f);
        return true;
    }
    if (!(f->flags & SRW)) {
        f->flags |= SERR;
        self()->error = EBADF;
        return false;
    }
    if (f->flags & SWR) {
        if (flush_held(f) != 0) return false;
        f->flags &= static_cast<i16>(~SWR);
        f->w = f->line_size = 0;
    }
    f->flags |= SRD;
    make_buffer(f);
    f->p = f->buffer.base;
    f->r = 0;
    return true;
}

inline void flush_terminals(File* f) {
    if (f != g_out && (g_out->flags & (SLBF | SWR)) == (SLBF | SWR) && ftrylockfile(g_out) == 0) {
        flush_held(g_out);
        funlockfile(g_out);
    }
}

inline bool refill(File* f) {
    if (!can_read(f)) return false;
    f->r = 0;
    if (f->back.base) {
        drop_pushed(f);
        if (f->r) return true;
    }
    if (f->flags & SEOF) return false;
    if (f->flags & (SLBF | SNBF)) flush_terminals(f);
    f->p = f->buffer.base;
    i32 n = f->read ? f->read(f->cookie, reinterpret_cast<char*>(f->p), f->buffer.size) : static_cast<i32>(fail(EBADF));
    if (n <= 0) {
        f->flags |= n == 0 ? SEOF : SERR;
        return false;
    }
    f->r = n;
    return true;
}

inline i32 get_held(File* f) {
    if (f->r <= 0 && !refill(f)) return END_OF_FILE;
    --f->r;
    return *f->p++;
}

inline i32 srget(File* f) {
    f->r = 0;
    return get_held(f);
}

inline u64 put_held(File* f, const u8* from, u64 n) {
    if (n == 0) return 0;
    if (!can_write(f)) return 0;
    u64 left = n;
    if (f->flags & SNBF) return send(f, from, static_cast<i64>(n)) ? n : 0;
    if (f->flags & SLBF) {
        const u8* last = static_cast<const u8*>(memrchr(from, '\n', n));
        if (last) {
            u64 lines = static_cast<u64>(last - from) + 1;
            u64 room = static_cast<u64>(f->buffer.base + f->buffer.size - f->p);
            if (lines <= room) {
                memcpy(f->p, from, lines);
                f->p += lines;
                if (flush_held(f) != 0) return 0;
            } else if (flush_held(f) != 0 || !send(f, from, static_cast<i64>(lines))) {
                return 0;
            }
            from += lines;
            left -= lines;
        }
    }
    while (left) {
        u64 room = static_cast<u64>(f->buffer.base + f->buffer.size - f->p);
        if (f->p == f->buffer.base && left >= static_cast<u64>(f->buffer.size)) {
            u64 whole = left - left % static_cast<u64>(f->buffer.size);
            if (!send(f, from, static_cast<i64>(whole))) return n - left;
            from += whole;
            left -= whole;
            continue;
        }
        u64 take = least(room, left);
        memcpy(f->p, from, take);
        f->p += take;
        from += take;
        left -= take;
        if (take == room && flush_held(f) != 0) return n - left - take;
    }
    count_room(f);
    return n;
}

inline i32 swbuf(i32 c, File* f) {
    u8 b = static_cast<u8>(c);
    return put_held(f, &b, 1) == 1 ? b : END_OF_FILE;
}

inline i32 open_mode(const char* mode, i32* flags) {
    i32 kind, open_with;
    switch (*mode) {
        case 'r': kind = SRD; open_with = 0; break;
        case 'w': kind = SWR; open_with = O_CREAT | O_TRUNC; break;
        case 'a': kind = SWR | SAPP; open_with = O_CREAT | O_APPEND; break;
        default: self()->error = EINVAL; return 0;
    }
    i32 how = kind & SRD ? O_RDONLY : O_WRONLY;
    for (++mode; *mode; ++mode) {
        if (*mode == '+') {
            kind = (kind & SAPP) | SRW;
            how = O_RDWR;
        } else if (*mode == 'x') {
            open_with |= O_EXCL;
        } else if (*mode == 'e') {
            open_with |= O_CLOEXEC;
        } else if (*mode != 'b' && *mode != 't') {
            break;
        }
    }
    *flags = how | open_with;
    return kind;
}

inline File* fdopen(i32 fd, const char* mode) {
    i32 flags;
    i32 kind = open_mode(mode, &flags);
    if (!kind) return nullptr;
    i32 now = fcntl(fd, F_GETFL);
    if (now < 0) return nullptr;
    i32 access_now = now & O_ACCMODE;
    if (access_now != O_RDWR && access_now != (flags & O_ACCMODE)) {
        self()->error = EINVAL;
        return nullptr;
    }
    if ((flags & O_APPEND) && !(now & O_APPEND)) fcntl(fd, F_SETFL, static_cast<u64>(now | O_APPEND));
    if (flags & O_CLOEXEC) fcntl(fd, F_SETFD, static_cast<u64>(1));
    Stream* s = new_stream(fd, static_cast<i16>(kind));
    return s ? &s->file : nullptr;
}

inline File* fopen(const char* path, const char* mode) {
    i32 flags;
    i32 kind = open_mode(mode, &flags);
    if (!kind) return nullptr;
    i32 fd = openat_with(AT_FDCWD, path, flags, 0666);
    if (fd < 0) return nullptr;
    Stream* s = new_stream(fd, static_cast<i16>(kind));
    if (!s) {
        close(fd);
        return nullptr;
    }
    if (kind & SAPP) lseek(fd, 0, 2);
    return &s->file;
}

inline void release_buffers(File* f) {
    if (f->flags & SMBF) free(f->buffer.base);
    f->buffer = Buffer{};
    if (f->line.base) free(f->line.base);
    f->line = Buffer{};
    f->back.base = nullptr;
}

inline i32 fclose(File* f) {
    i32 r;
    {
        Held held(f);
        r = flush_held(f);
        i32 e = self()->error;
        if (f->close && f->close(f->cookie) < 0) r = END_OF_FILE;
        else if (r) self()->error = e;
        release_buffers(f);
        f->flags = 0;
        f->fd = -1;
        f->read = nullptr;
        f->write = nullptr;
        f->seek = nullptr;
        f->close = nullptr;
    }
    delist(f);
    free(f->extra->memory);
    if (!f->extra->fixed) free(f);
    return r;
}

inline File* freopen(const char* path, const char* mode, File* f) {
    i32 flags;
    i32 kind = open_mode(mode, &flags);
    if (!kind) {
        fclose(f);
        return nullptr;
    }
    Held held(f);
    flush_held(f);
    i32 old = f->fd;
    i32 fd;
    if (path) {
        fd = openat_with(AT_FDCWD, path, flags, 0666);
    } else {
        i32 now = fcntl(old, F_GETFL);
        i32 have = now & O_ACCMODE;
        bool fits = now >= 0 && (have == O_RDWR || have == (flags & O_ACCMODE));
        fd = fits ? old : static_cast<i32>(fail(now < 0 ? EBADF : EINVAL));
        if (fits && (flags & O_TRUNC)) ftruncate(fd, 0);
    }
    i32 e = self()->error;
    if (fd != old && old >= 0) {
        if (fd >= 0 && dup2(fd, old) >= 0) {
            close(fd);
            fd = old;
        } else {
            close(old);
        }
    }
    release_buffers(f);
    f->p = nullptr;
    f->r = f->w = f->line_size = f->kept_r = 0;
    f->flags = static_cast<i16>(fd < 0 ? 0 : kind);
    f->fd = static_cast<i16>(fd);
    f->cookie = f;
    f->read = &file_read;
    f->write = &file_write;
    f->seek = &file_seek;
    f->close = &file_close;
    f->extra->wide = 0;
    if (fd < 0) {
        self()->error = e;
        return nullptr;
    }
    if (kind & SAPP) lseek(fd, 0, 2);
    return f;
}

inline i32 fflush(File* f) {
    if (f) {
        Held held(f);
        return flush_held(f);
    }
    i32 r = 0;
    Guard guard(g_streams_lock);
    for (File* at = g_streams; at; at = at->extra->next) {
        if (!(at->flags & SWR)) continue;
        Held held(at);
        if (flush_held(at) != 0) r = END_OF_FILE;
    }
    return r;
}

inline void flush_at_exit() {
    for (File* at = g_streams; at; at = at->extra->next)
        if (ftrylockfile(at) == 0) {
            flush_held(at);
            funlockfile(at);
        }
}

inline i32 fpurge(File* f) {
    Held held(f);
    if (!f->flags) return static_cast<i32>(fail(EBADF));
    f->back.base = nullptr;
    f->kept_r = 0;
    f->p = f->buffer.base;
    f->r = 0;
    if (f->buffer.base) count_room(f);
    return 0;
}

inline u64 fwrite(const void* from, u64 each, u64 count, File* f) {
    u64 n;
    if (__builtin_mul_overflow(each, count, &n) || n > 1ull << 40) {
        self()->error = EINVAL;
        return 0;
    }
    if (n == 0) return 0;
    Held held(f);
    u64 done = put_held(f, static_cast<const u8*>(from), n);
    return done == n ? count : done / each;
}

inline u64 fread(void* to, u64 each, u64 count, File* f) {
    u64 n;
    if (__builtin_mul_overflow(each, count, &n)) {
        self()->error = EINVAL;
        return 0;
    }
    if (n == 0) return 0;
    Held held(f);
    u8* at = static_cast<u8*>(to);
    u64 left = n;
    while (left) {
        if (f->r <= 0) {
            bool direct = can_read(f) && !f->back.base && !(f->flags & (SEOF | SNBF | SLBF)) && left >= static_cast<u64>(f->buffer.size) && f->read;
            if (direct) {
                i32 got = f->read(f->cookie, reinterpret_cast<char*>(at), static_cast<i32>(least<u64>(left, 1u << 30)));
                if (got <= 0) {
                    f->flags |= got == 0 ? SEOF : SERR;
                    break;
                }
                at += got;
                left -= static_cast<u64>(got);
                continue;
            }
            if (!refill(f)) break;
        }
        u64 take = least<u64>(left, static_cast<u64>(f->r));
        memcpy(at, f->p, take);
        f->p += take;
        f->r -= static_cast<i32>(take);
        at += take;
        left -= take;
    }
    return left ? (n - left) / each : count;
}

inline i32 fputs(const char* s, File* f) {
    u64 n = strlen(s);
    Held held(f);
    return put_held(f, reinterpret_cast<const u8*>(s), n) == n ? 0 : END_OF_FILE;
}
inline i32 puts(const char* s) {
    Held held(g_out);
    u64 n = strlen(s);
    const u8 line = '\n';
    if (put_held(g_out, reinterpret_cast<const u8*>(s), n) != n || put_held(g_out, &line, 1) != 1) return END_OF_FILE;
    return '\n';
}
inline i32 putc_unlocked(i32 c, File* f) { return swbuf(c, f); }
inline i32 fputc(i32 c, File* f) {
    Held held(f);
    return swbuf(c, f);
}
inline i32 putchar(i32 c) { return fputc(c, g_out); }
inline i32 putchar_unlocked(i32 c) { return swbuf(c, g_out); }
inline i32 getc_unlocked(File* f) { return get_held(f); }
inline i32 fgetc(File* f) {
    Held held(f);
    return get_held(f);
}
inline i32 getchar() { return fgetc(g_in); }
inline i32 getchar_unlocked() { return get_held(g_in); }

inline i32 unget_held(i32 c, File* f) {
    if (c == END_OF_FILE || !can_read(f)) return END_OF_FILE;
    u8 b = static_cast<u8>(c);
    if (f->back.base) {
        if (f->p == f->back.base) return END_OF_FILE;
        *--f->p = b;
        ++f->r;
        f->flags &= static_cast<i16>(~SEOF);
        return b;
    }
    f->flags &= static_cast<i16>(~SEOF);
    if (f->p > f->buffer.base && f->p[-1] == b) {
        --f->p;
        ++f->r;
        return b;
    }
    Extra* x = f->extra;
    x->saved = f->p;
    f->kept_r = most(f->r, 0);
    f->back = { x->pushed, PUSHED };
    f->p = x->pushed + PUSHED - 1;
    *f->p = b;
    f->r = 1;
    return b;
}
inline i32 ungetc(i32 c, File* f) {
    Held held(f);
    return unget_held(c, f);
}

inline char* fgets(char* to, i32 room, File* f) {
    if (room <= 0) {
        self()->error = EINVAL;
        return nullptr;
    }
    Held held(f);
    char* at = to;
    i32 left = room - 1;
    while (left > 0) {
        if (f->r <= 0 && !refill(f)) {
            if (at == to || (f->flags & SERR)) return nullptr;
            break;
        }
        i32 take = least(left, f->r);
        const u8* end = static_cast<const u8*>(memchr(f->p, '\n', static_cast<u64>(take)));
        if (end) take = static_cast<i32>(end - f->p) + 1;
        memcpy(at, f->p, static_cast<u64>(take));
        f->p += take;
        f->r -= take;
        at += take;
        left -= take;
        if (end) break;
    }
    *at = 0;
    return to;
}
inline char* gets(char* to) {
    Held held(g_in);
    char* at = to;
    i32 c;
    while ((c = get_held(g_in)) != END_OF_FILE && c != '\n') *at++ = static_cast<char>(c);
    if (c == END_OF_FILE && at == to) return nullptr;
    *at = 0;
    return to;
}

inline i64 getdelim(char** line, u64* room, i32 stop, File* f) {
    if (!line || !room) return fail(EINVAL);
    Held held(f);
    u64 n = 0;
    if (!*line) *room = 0;
    for (;;) {
        if (f->r <= 0 && !refill(f)) {
            if (n == 0 || (f->flags & SERR)) return -1;
            break;
        }
        const u8* end = static_cast<const u8*>(memchr(f->p, stop, static_cast<u64>(f->r)));
        u64 take = end ? static_cast<u64>(end - f->p) + 1 : static_cast<u64>(f->r);
        if (n + take + 1 > *room) {
            u64 want = most(n + take + 1, most<u64>(*room * 2, 128));
            char* grown = static_cast<char*>(realloc(*line, want));
            if (!grown) return -1;
            *line = grown;
            *room = want;
        }
        memcpy(*line + n, f->p, take);
        n += take;
        f->p += take;
        f->r -= static_cast<i32>(take);
        if (end) break;
    }
    (*line)[n] = 0;
    return static_cast<i64>(n);
}
inline i64 getline(char** line, u64* room, File* f) { return getdelim(line, room, '\n', f); }

inline char* fgetln(File* f, u64* length) {
    Held held(f);
    u64 room = static_cast<u64>(f->line.size), n = 0;
    char* line = reinterpret_cast<char*>(f->line.base);
    i32 c;
    while ((c = get_held(f)) != END_OF_FILE) {
        if (n + 1 > room) {
            u64 want = most<u64>(room * 2, 128);
            char* grown = static_cast<char*>(realloc(line, want));
            if (!grown) break;
            line = grown;
            room = want;
            f->line = { reinterpret_cast<u8*>(line), static_cast<i32>(room) };
        }
        line[n++] = static_cast<char>(c);
        if (c == '\n') break;
    }
    *length = n;
    return n ? line : nullptr;
}

inline i64 tell_held(File* f) {
    if (!f->seek) return fail(ESPIPE);
    i64 at = f->seek(f->cookie, 0, 1);
    if (at < 0) return -1;
    if (f->flags & SWR) {
        if ((f->flags & SAPP) && f->p > f->buffer.base) {
            if (flush_held(f) != 0) return -1;
            return f->seek(f->cookie, 0, 2);
        }
        return at + (f->buffer.base ? f->p - f->buffer.base : 0);
    }
    return at - (f->back.base ? f->kept_r + f->r : f->r);
}
inline i64 ftello(File* f) {
    Held held(f);
    return tell_held(f);
}
inline i64 ftell(File* f) { return ftello(f); }

inline i32 seek_held(File* f, i64 offset, i32 whence) {
    if (!f->seek) return static_cast<i32>(fail(ESPIPE));
    if (whence < 0 || whence > 2) return static_cast<i32>(fail(EINVAL));
    if (f->flags & SWR) {
        if (flush_held(f) != 0) return -1;
    } else if (whence == 1) {
        i64 at = tell_held(f);
        if (at < 0) return -1;
        offset += at;
        whence = 0;
        if (offset < 0) return static_cast<i32>(fail(EINVAL));
    }
    if (f->seek(f->cookie, offset, whence) < 0) return -1;
    f->back.base = nullptr;
    f->kept_r = 0;
    f->p = f->buffer.base;
    f->r = 0;
    f->flags &= static_cast<i16>(~SEOF);
    if (f->flags & SRW) f->flags &= static_cast<i16>(~(SRD | SWR));
    f->w = f->line_size = 0;
    if (f->buffer.base) count_room(f);
    return 0;
}
inline i32 fseeko(File* f, i64 offset, i32 whence) {
    Held held(f);
    return seek_held(f, offset, whence);
}
inline i32 fseek(File* f, i64 offset, i32 whence) { return fseeko(f, offset, whence); }
inline void rewind(File* f) {
    Held held(f);
    i32 e = self()->error;
    if (seek_held(f, 0, 0) == 0) self()->error = e;
    f->flags &= static_cast<i16>(~(SERR | SEOF));
}
inline i32 fgetpos(File* f, i64* at) { return (*at = ftello(f)) < 0 ? -1 : 0; }
inline i32 fsetpos(File* f, const i64* at) { return fseeko(f, *at, 0); }

inline i32 feof(File* f) { return (f->flags & SEOF) != 0; }
inline i32 ferror(File* f) { return (f->flags & SERR) != 0; }
inline void clearerr(File* f) {
    Held held(f);
    f->flags &= static_cast<i16>(~(SEOF | SERR));
}
inline i32 fileno(File* f) { return f->fd < 0 ? static_cast<i32>(fail(EBADF)) : f->fd; }

inline i32 setvbuf(File* f, char* to, i32 mode, u64 size) {
    if (mode < 0 || mode > 2) return END_OF_FILE;
    Held held(f);
    flush_held(f);
    if (f->flags & SMBF) free(f->buffer.base);
    f->flags &= static_cast<i16>(~(SLBF | SNBF | SMBF));
    f->buffer = Buffer{};
    f->back.base = nullptr;
    f->kept_r = 0;
    f->r = f->w = f->line_size = 0;
    f->p = nullptr;
    if (mode == NO_BUFFER) {
        f->flags |= SNBF;
        make_buffer(f);
    } else {
        if (size == 0) to = nullptr;
        size = size ? least<u64>(size, 1u << 30) : FILE_BUFFER;
        bool own = !to;
        if (own) to = static_cast<char*>(malloc(size));
        if (!to) return END_OF_FILE;
        f->buffer = { reinterpret_cast<u8*>(to), static_cast<i32>(size) };
        f->p = f->buffer.base;
        f->flags |= static_cast<i16>((own ? SMBF : 0) | (mode == LINE_BUFFER ? SLBF : 0));
    }
    count_room(f);
    return 0;
}
inline void setbuf(File* f, char* to) { setvbuf(f, to, to ? FULL_BUFFER : NO_BUFFER, 1024); }
inline void setbuffer(File* f, char* to, i32 size) { setvbuf(f, to, to ? FULL_BUFFER : NO_BUFFER, static_cast<u64>(size)); }
inline i32 setlinebuf(File* f) { return setvbuf(f, nullptr, LINE_BUFFER, 0); }

struct FileSink {
    File* f;
    u8 kept[1024];
    u32 used = 0;

    bool flush() {
        u32 n = used;
        used = 0;
        return n == 0 || put_held(f, kept, n) == n;
    }
    bool put(const char* s, u64 n) {
        if (!(f->flags & SNBF)) return put_held(f, reinterpret_cast<const u8*>(s), n) == n;
        if (n > sizeof(kept) - used && !flush()) return false;
        if (n > sizeof(kept)) return put_held(f, reinterpret_cast<const u8*>(s), n) == n;
        memcpy(kept + used, s, n);
        used += static_cast<u32>(n);
        return true;
    }
};

inline i32 vfprintf(File* f, const char* format, VaList args) {
    Held held(f);
    if (!can_write(f)) return -1;
    FileSink sink;
    sink.f = f;
    i32 n = fmt::format(sink, format, args);
    return sink.flush() ? n : -1;
}
inline i32 vprintf(const char* format, VaList args) { return vfprintf(g_out, format, args); }
inline i32 fprintf(File* f, const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vfprintf(f, format, args);
    __builtin_va_end(args);
    return n;
}
inline i32 printf(const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vfprintf(g_out, format, args);
    __builtin_va_end(args);
    return n;
}

struct DescriptorSink {
    i32 fd;
    bool put(const char* s, u64 n) {
        while (n) {
            i64 r = write(fd, s, n);
            if (r <= 0) return false;
            s += r;
            n -= static_cast<u64>(r);
        }
        return true;
    }
};
inline i32 vdprintf(i32 fd, const char* format, VaList args) {
    DescriptorSink sink{ fd };
    return fmt::format(sink, format, args);
}
inline i32 dprintf(i32 fd, const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vdprintf(fd, format, args);
    __builtin_va_end(args);
    return n;
}

struct GrowingSink {
    char* text = nullptr;
    u64 used = 0;
    u64 room = 0;
    bool put(const char* s, u64 n) {
        if (used + n + 1 > room) {
            u64 want = most(used + n + 1, most<u64>(room * 2, 128));
            char* grown = static_cast<char*>(realloc(text, want));
            if (!grown) return false;
            text = grown;
            room = want;
        }
        memcpy(text + used, s, n);
        used += n;
        return true;
    }
};
inline i32 vasprintf(char** out, const char* format, VaList args) {
    GrowingSink sink;
    i32 n = fmt::format(sink, format, args);
    if (n < 0 || !sink.put("", 0)) {
        free(sink.text);
        *out = nullptr;
        return -1;
    }
    sink.text[sink.used] = 0;
    *out = sink.text;
    return n;
}
inline i32 asprintf(char** out, const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vasprintf(out, format, args);
    __builtin_va_end(args);
    return n;
}

struct FileSource {
    File* f;
    i32 get() { return get_held(f); }
    void back(i32 c) { unget_held(c, f); }
};
inline i32 vfscanf(File* f, const char* format, VaList args) {
    Held held(f);
    FileSource source{ f };
    return scan::scan(source, format, args);
}
inline i32 fscanf(File* f, const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vfscanf(f, format, args);
    __builtin_va_end(args);
    return n;
}
inline i32 vscanf(const char* format, VaList args) { return vfscanf(g_in, format, args); }
inline i32 scanf(const char* format, ...) {
    VaList args;
    __builtin_va_start(args, format);
    i32 n = vfscanf(g_in, format, args);
    __builtin_va_end(args);
    return n;
}

inline void perror(const char* what) {
    const i32 e = self()->error;
    char text[64];
    strerror_r(e, text, sizeof(text));
    if (what && *what) fprintf(g_error_out, "%s: %s\n", what, text);
    else fprintf(g_error_out, "%s\n", text);
}

inline File* funopen(const void* cookie, i32 (*reader)(void*, char*, i32), i32 (*writer)(void*, const char*, i32), i64 (*seeker)(void*, i64, i32), i32 (*closer)(void*)) {
    if (!reader && !writer) {
        self()->error = EINVAL;
        return nullptr;
    }
    Stream* s = new_stream(-1, reader && writer ? SRW : reader ? SRD : SWR);
    if (!s) return nullptr;
    s->file.cookie = const_cast<void*>(cookie);
    s->file.read = reader;
    s->file.write = writer;
    s->file.seek = seeker;
    s->file.close = closer;
    return &s->file;
}

struct MemoryStream {
    char* text;
    u64 used, room, at;
    char** out_text;
    u64* out_size;
    bool grows, append;
};

inline i32 memory_read(void* cookie, char* to, i32 n) {
    MemoryStream* m = static_cast<MemoryStream*>(cookie);
    u64 take = m->at < m->used ? least<u64>(static_cast<u64>(n), m->used - m->at) : 0;
    memcpy(to, m->text + m->at, take);
    m->at += take;
    return static_cast<i32>(take);
}
inline void memory_publish(MemoryStream* m) {
    if (!m->out_text) return;
    *m->out_text = m->text;
    *m->out_size = least(m->at, m->used);
}
inline i32 memory_write(void* cookie, const char* from, i32 n) {
    MemoryStream* m = static_cast<MemoryStream*>(cookie);
    u64 want = static_cast<u64>(n);
    if (m->append) m->at = m->used;
    if (m->grows && m->at + want + 1 > m->room) {
        u64 room = most(m->at + want + 1, m->room * 2);
        char* grown = static_cast<char*>(realloc(m->text, room));
        if (!grown) return -1;
        memset(grown + m->room, 0, room - m->room);
        m->text = grown;
        m->room = room;
    }
    if (m->at >= m->room) return static_cast<i32>(fail(ENOSPC));
    want = least(want, m->room - m->at);
    memcpy(m->text + m->at, from, want);
    m->at += want;
    if (m->at > m->used) {
        m->used = m->at;
        if (m->used < m->room) m->text[m->used] = 0;
    }
    memory_publish(m);
    return static_cast<i32>(want);
}
inline i64 memory_seek(void* cookie, i64 offset, i32 whence) {
    MemoryStream* m = static_cast<MemoryStream*>(cookie);
    i64 at = offset + static_cast<i64>(whence == 0 ? 0 : whence == 1 ? m->at : m->used);
    if (at < 0 || (!m->grows && static_cast<u64>(at) > m->room)) return fail(EINVAL);
    m->at = static_cast<u64>(at);
    memory_publish(m);
    return at;
}
inline i32 memory_close(void* cookie) {
    MemoryStream* m = static_cast<MemoryStream*>(cookie);
    memory_publish(m);
    if (!m->out_text && m->grows) free(m->text);
    free(m);
    return 0;
}

inline File* open_memstream(char** text, u64* size) {
    MemoryStream* m = static_cast<MemoryStream*>(calloc(1, sizeof(MemoryStream)));
    if (!m) return nullptr;
    m->text = static_cast<char*>(calloc(1, 128));
    File* f = m->text ? funopen(m, nullptr, &memory_write, &memory_seek, &memory_close) : nullptr;
    if (!f) {
        free(m->text);
        free(m);
        return nullptr;
    }
    m->room = 128;
    m->out_text = text;
    m->out_size = size;
    m->grows = true;
    memory_publish(m);
    return f;
}

inline File* fmemopen(void* text, u64 size, const char* mode) {
    i32 flags;
    i32 kind = open_mode(mode, &flags);
    if (!kind) return nullptr;
    if (size == 0 || (!text && !(kind & SRW))) {
        self()->error = EINVAL;
        return nullptr;
    }
    MemoryStream* m = static_cast<MemoryStream*>(calloc(1, sizeof(MemoryStream)));
    if (!m) return nullptr;
    m->text = static_cast<char*>(text ? text : calloc(1, size + 1));
    m->room = size;
    m->append = (kind & SAPP) != 0;
    if (!m->text) {
        free(m);
        return nullptr;
    }
    if (flags & O_TRUNC) m->text[0] = 0;
    m->used = *mode == 'r' ? size : strnlen(m->text, size);
    m->at = m->append ? m->used : 0;
    File* f = funopen(m, kind & (SRD | SRW) ? &memory_read : nullptr, kind & (SWR | SRW) ? &memory_write : nullptr, &memory_seek, &memory_close);
    if (!f) {
        if (!text) free(m->text);
        free(m);
        return nullptr;
    }
    f->extra->memory = text ? nullptr : m->text;
    return f;
}

inline File* tmpfile() {
    char path[] = "/tmp/tmp.XXXXXX";
    i32 fd = mkstemp(path);
    if (fd < 0) return nullptr;
    unlink(path);
    File* f = fdopen(fd, "w+");
    if (!f) close(fd);
    return f;
}

inline i32 fwide(File* f, i32 mode) {
    Held held(f);
    if (!f->extra->wide && mode) f->extra->wide = mode > 0 ? 1 : -1;
    return f->extra->wide;
}
inline i32 fputwc(i32 c, File* f) {
    char part[4];
    u64 n = encode(part, c, utf8_now());
    Held held(f);
    if (n == BAD_SEQUENCE) {
        f->flags |= SERR;
        return END_OF_FILE;
    }
    return put_held(f, reinterpret_cast<const u8*>(part), n) == n ? c : END_OF_FILE;
}
inline i32 fputws(const i32* s, File* f) {
    Held held(f);
    for (; *s; ++s)
        if (fputwc(*s, f) == END_OF_FILE) return -1;
    return 0;
}
inline i32 fgetwc(File* f) {
    Held held(f);
    i32 out = 0;
    for (bool first = true;; first = false) {
        i32 c = get_held(f);
        if (c == END_OF_FILE) {
            if (!first) {
                f->flags |= SERR;
                self()->error = EILSEQ;
            }
            return END_OF_FILE;
        }
        char one = static_cast<char>(c);
        u64 r = decode(&out, &one, 1, &f->extra->reading, utf8_now());
        if (r == BAD_SEQUENCE) {
            f->flags |= SERR;
            return END_OF_FILE;
        }
        if (r != SHORT_SEQUENCE) return out;
    }
}
inline i32 ungetwc(i32 c, File* f) {
    if (c == END_OF_FILE) return c;
    char part[4];
    u64 n = encode(part, c, utf8_now());
    if (n == BAD_SEQUENCE) return END_OF_FILE;
    Held held(f);
    while (n)
        if (unget_held(static_cast<u8>(part[--n]), f) == END_OF_FILE) return END_OF_FILE;
    return c;
}

}
