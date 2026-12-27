#pragma once
#include "threads.hpp"

namespace pehost::msvcrt {

constexpr i32 ERR_NOENT = 2;
constexpr i32 ERR_BADF = 9;
constexpr i32 ERR_AGAIN = 11;
constexpr i32 ERR_NOMEM = 12;
constexpr i32 ERR_ACCES = 13;
constexpr i32 ERR_EXIST = 17;
constexpr i32 ERR_INVAL = 22;
constexpr i32 ERR_MFILE = 24;
constexpr i32 ERR_NOSPC = 28;
constexpr i32 ERR_SPIPE = 29;
constexpr i32 ERR_PIPE = 32;
constexpr i32 ERR_DOM = 33;
constexpr i32 ERR_RANGE = 34;
constexpr i32 ERR_NOTEMPTY = 41;
constexpr i32 ERR_ILSEQ = 42;
constexpr i32 EOF_VALUE = -1;
constexpr u16 WIDE_EOF = 0xFFFF;

constexpr i32 FILE_READ = 0x01;
constexpr i32 FILE_WRITE = 0x02;
constexpr i32 FILE_UNBUFFERED = 0x04;
constexpr i32 FILE_AT_END = 0x10;
constexpr i32 FILE_ERROR = 0x20;
constexpr i32 FILE_BOTH = 0x80;

constexpr i32 MODE_TEXT = 0x4000;
constexpr i32 MODE_BINARY = 0x8000;
constexpr i32 IO_FULL_BUFFER = 0x0000;
constexpr i32 IO_NO_BUFFER = 0x0004;
constexpr i32 IO_LINE_BUFFER = 0x0040;

constexpr u32 STANDARD_STREAMS = 3;
constexpr u32 FILE_STREAMS = MAX_OPEN_FILES;
constexpr u32 STREAMS = STANDARD_STREAMS + FILE_STREAMS;
constexpr i32 STREAM_BUFFER = 4096;
constexpr char END_OF_TEXT = 0x1A;

static_assert(STREAMS <= sync::STREAM_LOCKS);

struct File {
    char* ptr;
    i32 cnt;
    char* base;
    i32 flag;
    i32 file;
    i32 charbuf;
    i32 bufsiz;
    char* tmpfname;
};

static_assert(sizeof(void*) == 4 || (sizeof(File) == 48 && __builtin_offsetof(File, base) == 16 && __builtin_offsetof(File, flag) == 24));
static_assert(sizeof(void*) == 8 || (sizeof(File) == 32 && __builtin_offsetof(File, base) == 8 && __builtin_offsetof(File, flag) == 12));

enum class Activity : u8 { Idle, Reading, Writing };

struct Stream {
    u64 handle;
    bool used;
    bool text;
    bool append;
    bool readable;
    bool writable;
    bool own_buffer;
    bool ended;
    Activity activity;
    u32 held;
    u64 raw_at;
    u32 raw_length;
    i32 valid;
    char* raw;
    i32 raw_size;
};

constexpr File standard_stream(i32 flag, i32 file) { return File{ nullptr, 0, nullptr, flag, file, 0, 0, nullptr }; }

inline File g_iob[STANDARD_STREAMS] = { standard_stream(FILE_READ, 0), standard_stream(FILE_WRITE, 1), standard_stream(FILE_WRITE, 2) };
inline File g_files[FILE_STREAMS];
inline Stream g_streams[STREAMS];
inline i32 g_errno = 0;
inline i32 g_fmode = 0;

inline i32& errno_ref() {
    if (!sync::g_sync.multi) return g_errno;
    return *reinterpret_cast<i32*>(&sync::teb_now()->crt_errno);
}

inline i32 errno_from(u32 error) {
    switch (error) {
        case fsys::E_FILE_NOT_FOUND:
        case fsys::E_PATH_NOT_FOUND: return ERR_NOENT;
        case fsys::E_ACCESS_DENIED:
        case fsys::E_SHARING_VIOLATION: return ERR_ACCES;
        case ERROR_INVALID_HANDLE: return ERR_BADF;
        case fsys::E_NOT_ENOUGH_MEMORY: return ERR_NOMEM;
        case fsys::E_FILE_EXISTS:
        case fsys::E_ALREADY_EXISTS: return ERR_EXIST;
        case ERROR_BROKEN_PIPE: return ERR_PIPE;
        case fsys::E_DISK_FULL: return ERR_NOSPC;
        case fsys::E_DIR_NOT_EMPTY: return ERR_NOTEMPTY;
        default: return ERR_INVAL;
    }
}

inline void errno_from_last() { errno_ref() = errno_from(win32::GetLastError()); }

namespace detail {

inline u64 length_of(const char* s) {
    u64 n = 0;
    while (s[n]) ++n;
    return n;
}

inline u32 stream_of(const File* fp) {
    if (fp == &g_iob[1]) return 1;
    if (fp == &g_iob[2]) return 2;
    return 0;
}

inline bool console_write(u32 stream, const char* data, u64 length) {
    sync::Stdio guard;
    while (length) {
        u32 chunk = length > 4096 ? 4096 : static_cast<u32>(length);
        if (console::write_bytes(stream, data, chunk) < 0) return false;
        data += chunk;
        length -= chunk;
    }
    return true;
}

inline File* file_at(u32 i) { return i < STANDARD_STREAMS ? &g_iob[i] : &g_files[i - STANDARD_STREAMS]; }

inline i32 index_of(const File* fp) {
    for (u32 i = 0; i < STREAMS; ++i)
        if (file_at(i) == fp) return i < STANDARD_STREAMS || g_streams[i].used ? static_cast<i32>(i) : -1;
    return -1;
}

struct Held {
    i32 index;
    File* fp;
    Stream* s;

    explicit Held(File* file) : index(index_of(file)), fp(file), s(nullptr) {
        if (index >= 0) {
            sync::acquire(sync::g_sync.streams[index]);
            if (index_of(file) != index) {
                sync::release(sync::g_sync.streams[index]);
                index = -1;
            }
        }
        if (index < 0) {
            errno_ref() = ERR_BADF;
            return;
        }
        s = &g_streams[index];
    }

    ~Held() {
        if (index >= 0) sync::release(sync::g_sync.streams[index]);
    }

    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;

    explicit operator bool() const { return index >= 0; }

    bool output() const { return index == 1 || index == 2; }
    bool readable() const { return index == 0 || s->readable; }
    bool text() const { return index == 0 || s->text; }

    bool fail() {
        fp->flag |= FILE_ERROR;
        errno_from_last();
        return false;
    }

    bool refuse() {
        fp->flag |= FILE_ERROR;
        errno_ref() = ERR_BADF;
        return false;
    }

    void forget() {
        fp->ptr = fp->base;
        fp->cnt = 0;
        s->activity = Activity::Idle;
        s->valid = 0;
    }

    void need_buffer() {
        if (fp->base) return;
        if (!(fp->flag & FILE_UNBUFFERED)) {
            fp->base = static_cast<char*>(g_world.heap.alloc(STREAM_BUFFER));
            if (fp->base) {
                s->own_buffer = true;
                fp->bufsiz = STREAM_BUFFER;
            } else {
                fp->flag |= FILE_UNBUFFERED;
            }
        }
        if (!fp->base) {
            fp->base = reinterpret_cast<char*>(&fp->charbuf);
            fp->bufsiz = 1;
        }
        fp->ptr = fp->base;
        fp->cnt = 0;
    }

    void drop_buffer() {
        if (s->own_buffer) g_world.heap.free(fp->base);
        if (s->raw) g_world.heap.free(s->raw);
        s->own_buffer = false;
        s->raw = nullptr;
        s->raw_size = 0;
        fp->base = fp->ptr = nullptr;
        fp->cnt = 0;
        fp->bufsiz = 0;
    }

    i64 position() {
        i64 at = 0;
        return win32::SetFilePointerEx(s->handle, 0, &at, 1) ? at : -1;
    }

    i64 fetch(char* to, u32 length) {
        if (s->held) {
            to[0] = static_cast<char>(s->held - 1);
            s->held = 0;
            return 1;
        }
        u32 got = 0;
        if (win32::ReadFile(index == 0 ? HANDLE_STDIN : s->handle, to, length, &got, nullptr)) return got;
        if (index == 0 && win32::GetLastError() == ERROR_BROKEN_PIPE) return 0;
        fail();
        return -1;
    }

    i64 translate(i64 got) {
        i64 out = 0;
        for (i64 i = 0; i < got; ++i) {
            if (s->raw[i] == END_OF_TEXT) {
                s->ended = true;
                s->raw_length = static_cast<u32>(i);
                break;
            }
            if (s->raw[i] == '\r' && i + 1 < got && s->raw[i + 1] == '\n') continue;
            fp->base[out++] = s->raw[i];
        }
        return out;
    }

    bool refill() {
        if (!readable()) return refuse();
        if (s->activity == Activity::Writing && !flush()) return false;
        need_buffer();
        forget();
        if (s->ended) {
            fp->flag |= FILE_AT_END;
            return false;
        }
        i64 got;
        if (!text()) {
            got = fetch(fp->base, static_cast<u32>(fp->bufsiz));
        } else {
            if (s->raw_size != fp->bufsiz + 1) {
                if (s->raw) g_world.heap.free(s->raw);
                s->raw = static_cast<char*>(g_world.heap.alloc(static_cast<u64>(fp->bufsiz) + 1));
                s->raw_size = s->raw ? fp->bufsiz + 1 : 0;
                if (!s->raw) {
                    fp->flag |= FILE_ERROR;
                    errno_ref() = ERR_NOMEM;
                    return false;
                }
            }
            if (index != 0) s->raw_at = static_cast<u64>(position());
            got = fetch(s->raw, static_cast<u32>(fp->bufsiz));
            if (got > 0 && s->raw[got - 1] == '\r') {
                i64 more = fetch(s->raw + got, 1);
                if (more < 0) return false;
                if (more == 1) {
                    if (s->raw[got] == '\n') ++got;
                    else if (index == 0) s->held = static_cast<u8>(s->raw[got]) + 1u;
                    else win32::SetFilePointerEx(s->handle, -1, nullptr, 1);
                }
            }
            if (got > 0) {
                s->raw_length = static_cast<u32>(got);
                got = translate(got);
            }
        }
        if (got < 0) return false;
        if (got == 0) {
            fp->flag |= FILE_AT_END;
            return false;
        }
        s->activity = Activity::Reading;
        s->valid = static_cast<i32>(got);
        fp->cnt = static_cast<i32>(got);
        fp->ptr = fp->base;
        return true;
    }

    i32 get() {
        if (output()) {
            refuse();
            return EOF_VALUE;
        }
        if (s->activity == Activity::Writing || fp->cnt <= 0) {
            if (!refill()) return EOF_VALUE;
        }
        --fp->cnt;
        return static_cast<u8>(*fp->ptr++);
    }

    u64 get_many(char* to, u64 length) {
        u64 done = 0;
        while (done < length) {
            if (s->activity != Activity::Writing && fp->cnt > 0) {
                u64 take = static_cast<u64>(fp->cnt) < length - done ? static_cast<u64>(fp->cnt) : length - done;
                for (u64 i = 0; i < take; ++i) to[done + i] = fp->ptr[i];
                fp->ptr += take;
                fp->cnt -= static_cast<i32>(take);
                done += take;
                continue;
            }
            if (!output() && readable() && !text() && s->activity != Activity::Writing && length - done >= static_cast<u64>(STREAM_BUFFER)) {
                need_buffer();
                forget();
                u32 want = length - done > 0x40000000 ? 0x40000000 : static_cast<u32>(length - done);
                i64 got = fetch(to + done, want);
                if (got < 0) return done;
                if (got == 0) {
                    fp->flag |= FILE_AT_END;
                    return done;
                }
                done += static_cast<u64>(got);
                continue;
            }
            i32 c = get();
            if (c == EOF_VALUE) return done;
            to[done++] = static_cast<char>(c);
        }
        return done;
    }

    bool send(const char* data, u64 length) {
        while (length) {
            u32 chunk = length > 0x40000000 ? 0x40000000 : static_cast<u32>(length);
            u32 put = 0;
            if (!win32::WriteFile(s->handle, data, chunk, &put, nullptr) || put != chunk) return fail();
            data += chunk;
            length -= chunk;
        }
        return true;
    }

    bool write_out(const char* data, u64 length) {
        if (length == 0) return true;
        if (s->append && !win32::SetFilePointerEx(s->handle, 0, nullptr, 2)) return fail();
        if (!s->text) return send(data, length);
        char chunk[256];
        u32 n = 0;
        for (u64 i = 0; i < length; ++i) {
            if (n + 2 > sizeof(chunk)) {
                if (!send(chunk, n)) return false;
                n = 0;
            }
            if (data[i] == '\n') chunk[n++] = '\r';
            chunk[n++] = data[i];
        }
        return send(chunk, n);
    }

    bool flush() {
        if (s->activity != Activity::Writing) return true;
        u64 pending = static_cast<u64>(fp->ptr - fp->base);
        const char* from = fp->base;
        forget();
        return write_out(from, pending);
    }

    bool start_writing() {
        if (!s->writable) return refuse();
        if (s->activity == Activity::Reading) {
            i64 at = tell();
            if (at < 0 || !win32::SetFilePointerEx(s->handle, at, nullptr, 0)) return fail();
        }
        need_buffer();
        forget();
        s->ended = false;
        s->activity = Activity::Writing;
        fp->cnt = (fp->flag & FILE_UNBUFFERED) ? 0 : fp->bufsiz;
        return true;
    }

    bool put_many(const char* data, u64 length) {
        if (output()) {
            if (console_write(static_cast<u32>(index), data, length)) return true;
            fp->flag |= FILE_ERROR;
            errno_ref() = ERR_PIPE;
            return false;
        }
        while (length) {
            if (s->activity != Activity::Writing && !start_writing()) return false;
            if ((fp->flag & FILE_UNBUFFERED) || (fp->ptr == fp->base && length >= static_cast<u64>(fp->bufsiz))) {
                return write_out(data, length);
            }
            if (fp->cnt <= 0) {
                if (!flush()) return false;
                continue;
            }
            u64 take = static_cast<u64>(fp->cnt) < length ? static_cast<u64>(fp->cnt) : length;
            for (u64 i = 0; i < take; ++i) fp->ptr[i] = data[i];
            fp->ptr += take;
            fp->cnt -= static_cast<i32>(take);
            data += take;
            length -= take;
        }
        return true;
    }

    i64 tell() {
        if (index < static_cast<i32>(STANDARD_STREAMS)) {
            errno_ref() = ERR_SPIPE;
            return -1;
        }
        i64 at = position();
        if (at < 0) {
            errno_from_last();
            return -1;
        }
        if (s->activity == Activity::Writing) {
            if (s->append && fp->ptr != fp->base) {
                i64 size = 0;
                if (win32::GetFileSizeEx(s->handle, &size)) at = size;
            }
            for (const char* p = fp->base; p < fp->ptr; ++p) at += s->text && *p == '\n' ? 2 : 1;
            return at;
        }
        if (!s->text || s->activity == Activity::Idle) return at - fp->cnt < 0 ? 0 : at - fp->cnt;
        i64 consumed = s->valid - fp->cnt;
        i64 raw = 0;
        for (i64 seen = 0; seen < consumed && raw < static_cast<i64>(s->raw_length); ++raw)
            if (!(s->raw[raw] == '\r' && raw + 1 < static_cast<i64>(s->raw_length) && s->raw[raw + 1] == '\n')) ++seen;
        at = static_cast<i64>(s->raw_at) + raw + (consumed < 0 ? consumed : 0);
        return at < 0 ? 0 : at;
    }

    bool seek(i64 offset, i32 whence) {
        if (whence < 0 || whence > 2) {
            errno_ref() = ERR_INVAL;
            return false;
        }
        if (index < static_cast<i32>(STANDARD_STREAMS)) {
            errno_ref() = ERR_SPIPE;
            return false;
        }
        if (whence == 1) {
            i64 at = tell();
            if (at < 0) return false;
            offset += at;
            whence = 0;
        }
        if (!flush()) return false;
        if (!win32::SetFilePointerEx(s->handle, offset, nullptr, static_cast<u32>(whence))) {
            errno_ref() = ERR_INVAL;
            return false;
        }
        forget();
        s->ended = false;
        fp->flag &= ~FILE_AT_END;
        return true;
    }

    bool unget(char c) {
        if (output() || !readable() || s->activity == Activity::Writing) return false;
        need_buffer();
        if (fp->ptr == fp->base) {
            if (fp->cnt > 0) return false;
            ++fp->ptr;
        }
        *--fp->ptr = c;
        ++fp->cnt;
        fp->flag &= ~FILE_AT_END;
        return true;
    }
};

struct Mode {
    u32 access;
    u32 disposition;
    u32 flags;
    bool read, write, append, text;
};

inline bool parse_mode(const char* mode, Mode* out) {
    while (*mode == ' ') ++mode;
    char kind = *mode;
    if (kind != 'r' && kind != 'w' && kind != 'a') return false;
    bool plus = false, sized = false, exclusive = false, remove = false;
    out->text = g_fmode != MODE_BINARY;
    for (++mode; *mode; ++mode) {
        switch (*mode) {
            case ' ': break;
            case '+':
                if (plus) return false;
                plus = true;
                break;
            case 'b':
            case 't':
                if (sized) return false;
                sized = true;
                out->text = *mode == 't';
                break;
            case 'x':
                if (kind != 'w' || exclusive) return false;
                exclusive = true;
                break;
            case 'D':
                remove = true;
                break;
            case 'c':
            case 'n':
            case 'N':
            case 'S':
            case 'R':
            case 'T': break;
            default: return false;
        }
    }
    out->read = kind == 'r' || plus;
    out->write = kind != 'r' || plus;
    out->append = kind == 'a';
    out->access = (out->read ? fsys::ACCESS_GENERIC_READ : 0) | (out->write ? fsys::ACCESS_GENERIC_WRITE : 0);
    out->disposition = kind == 'r' ? fsys::OPEN_EXISTING : kind == 'a' ? fsys::OPEN_ALWAYS : exclusive ? fsys::CREATE_NEW : fsys::CREATE_ALWAYS;
    out->flags = fsys::ATTRIBUTE_NORMAL | (remove ? fsys::FLAG_DELETE_ON_CLOSE : 0);
    return true;
}

inline File* attach(u64 handle, const Mode& mode) {
    sync::Stdio guard;
    for (u32 i = STANDARD_STREAMS; i < STREAMS; ++i) {
        Stream& s = g_streams[i];
        if (s.used) continue;
        File* fp = file_at(i);
        *fp = File{};
        s = Stream{};
        s.handle = handle;
        s.text = mode.text;
        s.append = mode.append;
        s.readable = mode.read;
        s.writable = mode.write;
        fp->flag = mode.read && mode.write ? FILE_BOTH : mode.read ? FILE_READ : FILE_WRITE;
        fp->file = static_cast<i32>(i);
        s.used = true;
        return fp;
    }
    return nullptr;
}

template <class Open>
inline File* open_stream(const char* mode, i32 share, Open&& open) {
    Mode m;
    bool shared = share == 0 || share == 0x10 || share == 0x20 || share == 0x30 || share == 0x40 || share == 0x80;
    if (!mode || !shared || !parse_mode(mode, &m)) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    {
        sync::Host guard;
        if (win32::free_file_slot() == MAX_OPEN_FILES) {
            errno_ref() = ERR_MFILE;
            return nullptr;
        }
    }
    u64 handle = open(m);
    if (handle == INVALID_HANDLE) {
        errno_from_last();
        return nullptr;
    }
    File* fp = attach(handle, m);
    if (!fp) {
        win32::CloseHandle(handle);
        errno_ref() = ERR_MFILE;
    }
    return fp;
}

inline i32 flush_all() {
    i32 result = 0;
    for (u32 i = STANDARD_STREAMS; i < STREAMS; ++i) {
        if (!g_streams[i].used || g_streams[i].activity != Activity::Writing) continue;
        Held h(file_at(i));
        if (h && !h.flush()) result = EOF_VALUE;
    }
    return result;
}

struct StreamSink {
    Held& to;
    bool ok = true;
    void put(const char* s, u64 n) { ok = to.put_many(s, n) && ok; }
};

}

inline void reset_streams() {
    for (u32 i = 0; i < STREAMS; ++i) {
        *detail::file_at(i) = File{};
        g_streams[i] = Stream{};
    }
    g_iob[0].flag = FILE_READ;
    g_iob[1].flag = g_iob[2].flag = FILE_WRITE;
    for (u32 i = 0; i < STANDARD_STREAMS; ++i) g_iob[i].file = static_cast<i32>(i);
}

PEHOST_CDECL inline File* _fsopen(const char* name, const char* mode, i32 share) {
    if (!name) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    return detail::open_stream(mode, share, [&](const detail::Mode& m) { return win32::CreateFileA(name, m.access, 3, nullptr, m.disposition, m.flags, 0); });
}

PEHOST_CDECL inline File* _wfsopen(const u16* name, const u16* mode, i32 share) {
    char narrow[32];
    u32 n = 0;
    if (name && mode) {
        while (mode[n] && n + 1 < sizeof(narrow) && mode[n] < 0x80) {
            narrow[n] = static_cast<char>(mode[n]);
            ++n;
        }
    }
    if (!name || !mode || mode[n]) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    narrow[n] = 0;
    return detail::open_stream(narrow, share, [&](const detail::Mode& m) { return win32::CreateFileW(name, m.access, 3, nullptr, m.disposition, m.flags, 0); });
}

PEHOST_CDECL inline File* fopen(const char* name, const char* mode) { return _fsopen(name, mode, 0x40); }

PEHOST_CDECL inline File* _wfopen(const u16* name, const u16* mode) { return _wfsopen(name, mode, 0x40); }

PEHOST_CDECL inline i32 fopen_s(File** out, const char* name, const char* mode) {
    if (!out) {
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    *out = _fsopen(name, mode, 0x80);
    return *out ? 0 : errno_ref();
}

PEHOST_CDECL inline i32 fclose(File* fp) {
    detail::Held h(fp);
    if (!h) return EOF_VALUE;
    if (h.index < static_cast<i32>(STANDARD_STREAMS)) return 0;
    bool ok = h.flush();
    ok = win32::CloseHandle(h.s->handle) && ok;
    h.drop_buffer();
    fp->flag = 0;
    *h.s = Stream{};
    return ok ? 0 : EOF_VALUE;
}

PEHOST_CDECL inline i32 fflush(File* fp) {
    if (!fp) return detail::flush_all();
    detail::Held h(fp);
    if (!h) return EOF_VALUE;
    return h.flush() ? 0 : EOF_VALUE;
}

PEHOST_CDECL inline uptr fread(void* to, uptr size, uptr count, File* fp) {
    if (size == 0 || count == 0) return 0;
    if (!to || count > ~0ull / size) {
        errno_ref() = ERR_INVAL;
        return 0;
    }
    detail::Held h(fp);
    return h ? h.get_many(static_cast<char*>(to), size * count) / size : 0;
}

PEHOST_CDECL inline uptr fwrite(const void* data, uptr size, uptr count, File* fp) {
    detail::Held h(fp);
    if (!h || size == 0 || count == 0) return 0;
    if (h.index == 0) {
        h.refuse();
        return 0;
    }
    if (count > ~0ull / size) {
        errno_ref() = ERR_INVAL;
        return 0;
    }
    return h.put_many(static_cast<const char*>(data), size * count) ? count : 0;
}

PEHOST_CDECL inline i32 fgetc(File* fp) {
    detail::Held h(fp);
    return h ? h.get() : EOF_VALUE;
}

PEHOST_CDECL inline i32 getchar() { return fgetc(&g_iob[0]); }

PEHOST_CDECL inline char* fgets(char* to, i32 size, File* fp) {
    if (!to || size <= 0) {
        errno_ref() = ERR_INVAL;
        return nullptr;
    }
    detail::Held h(fp);
    if (!h) return nullptr;
    i32 n = 0;
    while (n + 1 < size) {
        i32 c = h.get();
        if (c == EOF_VALUE) {
            if (n == 0 || (fp->flag & FILE_ERROR)) return nullptr;
            break;
        }
        to[n++] = static_cast<char>(c);
        if (c == '\n') break;
    }
    to[n] = 0;
    return to;
}

PEHOST_CDECL inline i32 ungetc(i32 c, File* fp) {
    if (c == EOF_VALUE) return EOF_VALUE;
    detail::Held h(fp);
    return h && h.unget(static_cast<char>(c)) ? static_cast<u8>(c) : EOF_VALUE;
}

PEHOST_CDECL inline i32 fputc(i32 c, File* fp) {
    detail::Held h(fp);
    if (!h) return EOF_VALUE;
    char ch = static_cast<char>(c);
    return h.put_many(&ch, 1) ? static_cast<u8>(ch) : EOF_VALUE;
}

PEHOST_CDECL inline i32 fputs(const char* s, File* fp) {
    detail::Held h(fp);
    return h && h.put_many(s, detail::length_of(s)) ? 0 : EOF_VALUE;
}

PEHOST_CDECL inline u16 fgetwc(File* fp) {
    detail::Held h(fp);
    if (!h) return WIDE_EOF;
    i32 low = h.get();
    if (low == EOF_VALUE) return WIDE_EOF;
    if (h.text()) return static_cast<u16>(low);
    i32 high = h.get();
    return high == EOF_VALUE ? WIDE_EOF : static_cast<u16>(low | high << 8);
}

PEHOST_CDECL inline u16 ungetwc(u16 c, File* fp) {
    if (c == WIDE_EOF) return WIDE_EOF;
    detail::Held h(fp);
    if (!h) return WIDE_EOF;
    if (h.text()) {
        if (c > 0xFF) {
            errno_ref() = ERR_ILSEQ;
            return WIDE_EOF;
        }
        return h.unget(static_cast<char>(c)) ? c : WIDE_EOF;
    }
    if (h.output() || !h.readable() || h.s->activity == Activity::Writing) return WIDE_EOF;
    h.need_buffer();
    if (fp->bufsiz < 2) return WIDE_EOF;
    if (fp->ptr < fp->base + 2) {
        if (fp->cnt > 0) return WIDE_EOF;
        fp->ptr = fp->base + 2;
    }
    return h.unget(static_cast<char>(c >> 8)) && h.unget(static_cast<char>(c)) ? c : WIDE_EOF;
}

PEHOST_CDECL inline u16 fputwc(u16 c, File* fp) {
    detail::Held h(fp);
    if (!h) return WIDE_EOF;
    char both[2] = { static_cast<char>(c), static_cast<char>(c >> 8) };
    if (!h.output() && !h.text()) return h.put_many(both, 2) ? c : WIDE_EOF;
    if (c > 0xFF) {
        fp->flag |= FILE_ERROR;
        errno_ref() = ERR_ILSEQ;
        return WIDE_EOF;
    }
    return h.put_many(both, 1) ? c : WIDE_EOF;
}

PEHOST_CDECL inline i32 _fseeki64(File* fp, i64 offset, i32 whence) {
    detail::Held h(fp);
    return h && h.seek(offset, whence) ? 0 : -1;
}

PEHOST_CDECL inline i32 fseek(File* fp, i32 offset, i32 whence) { return _fseeki64(fp, offset, whence); }

PEHOST_CDECL inline i64 _ftelli64(File* fp) {
    detail::Held h(fp);
    return h ? h.tell() : -1;
}

PEHOST_CDECL inline i32 ftell(File* fp) {
    i64 at = _ftelli64(fp);
    if (at <= 0x7FFFFFFF) return static_cast<i32>(at);
    errno_ref() = ERR_INVAL;
    return -1;
}

PEHOST_CDECL inline i32 fgetpos(File* fp, i64* position) {
    if (!position) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    *position = _ftelli64(fp);
    return *position < 0 ? -1 : 0;
}

PEHOST_CDECL inline i32 fsetpos(File* fp, const i64* position) {
    if (!position) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    return _fseeki64(fp, *position, 0);
}

PEHOST_CDECL inline void rewind(File* fp) {
    detail::Held h(fp);
    if (!h) return;
    h.seek(0, 0);
    fp->flag &= ~(FILE_AT_END | FILE_ERROR);
}

PEHOST_CDECL inline i32 feof(File* fp) { return fp->flag & FILE_AT_END; }

PEHOST_CDECL inline i32 ferror(File* fp) { return fp->flag & FILE_ERROR; }

PEHOST_CDECL inline void clearerr(File* fp) { fp->flag &= ~(FILE_AT_END | FILE_ERROR); }

PEHOST_CDECL inline i32 setvbuf(File* fp, char* buffer, i32 mode, uptr size) {
    detail::Held h(fp);
    if (!h) return -1;
    bool buffered = (mode == IO_FULL_BUFFER || mode == IO_LINE_BUFFER) && size >= 2 && size <= 0x7FFFFFFF;
    if (mode != IO_NO_BUFFER && !buffered) {
        errno_ref() = ERR_INVAL;
        return -1;
    }
    if (h.output()) return 0;
    if (h.s->activity == Activity::Reading) {
        if (h.index == 0) return 0;
        if (!h.seek(0, 1)) return -1;
    } else if (!h.flush()) {
        return -1;
    }
    h.drop_buffer();
    fp->flag &= ~FILE_UNBUFFERED;
    if (mode == IO_NO_BUFFER) {
        fp->flag |= FILE_UNBUFFERED;
        return 0;
    }
    i32 room = static_cast<i32>(size) & ~1;
    if (!buffer) {
        buffer = static_cast<char*>(g_world.heap.alloc(static_cast<u64>(room)));
        if (!buffer) return -1;
        h.s->own_buffer = true;
    }
    fp->base = fp->ptr = buffer;
    fp->bufsiz = room;
    return 0;
}

PEHOST_CDECL inline void _lock_file(File* fp) {
    i32 i = detail::index_of(fp);
    if (i >= 0) sync::acquire(sync::g_sync.streams[i]);
}

PEHOST_CDECL inline void _unlock_file(File* fp) {
    i32 i = detail::index_of(fp);
    if (i >= 0) sync::release(sync::g_sync.streams[i]);
}

PEHOST_CDECL inline i32 _get_stream_buffer_pointers(File* fp, char*** base, char*** pointer, i32** count) {
    if (!fp) {
        errno_ref() = ERR_INVAL;
        return ERR_INVAL;
    }
    if (base) *base = &fp->base;
    if (pointer) *pointer = &fp->ptr;
    if (count) *count = &fp->cnt;
    return 0;
}

}
