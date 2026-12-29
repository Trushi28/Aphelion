#pragma once
#include "abi.hpp"
#include "memory.hpp"
#include "os.hpp"
#include "terminfo.hpp"

namespace lx {

constexpr u32 MAX_FDS = 128;
constexpr u32 MAX_FILES = 128;
constexpr u32 PATH_CAP = fileabi::MAX_PATH + 1;
constexpr u32 LONGEST_NAME = 51;
constexpr u64 PIPE_BYTES = fileabi::MAX_PIPE_BYTES;
constexpr u64 PIPE_ATOMIC = 4096;

constexpr u64 RIGHT_READ = 1;
constexpr u64 RIGHT_WRITE = 2;
constexpr u64 RIGHT_APPEND = 4;
constexpr u64 RIGHT_ENUMERATE = 8;
constexpr u64 RIGHT_DELEGATE = 256;
constexpr u64 RIGHTS_ALL = lens::RIGHTS_ALL_BITS;

enum class Kind : u8 { Free, Regular, Directory, PipeRead, PipeWrite, Console, Null, Zero, Random, Full, Event, Epoll, Terminal, Sound, Socket, Line, Sheet };

struct Path {
    char text[PATH_CAP];
    u32 length;
    bool directory;
};

struct Info {
    Kind kind;
    u32 mode;
    u32 links;
    u64 size;
    u64 mtime_ms;
    u64 identity;
    u64 special;
};

struct Offset {
    volatile u32 busy;
    u32 pad;
    u64 at;
};

struct OffsetPage {
    volatile u32 given;
    u32 pad[3];
    Offset slot[PAGE / sizeof(Offset) - 1];
};
static_assert(sizeof(OffsetPage) == PAGE);

struct Sheet {
    u64 object;
    OffsetPage* page;
};

struct File {
    Kind kind;
    bool writer;
    bool named;
    bool library;
    bool closing;
    bool semaphore;
    u8 held_lock;
    u8 sheet;
    u32 doomed;
    u32 refs;
    u32 flags;
    u64 handle;
    u64 position;
    Offset* shared;
    u64 listing;
    u64 identity;
    Path path;
    Lock lock;
};

struct Descriptor {
    u8 file;
    bool open;
    bool close_on_exec;
};

struct Process {
    Lock lock;
    Descriptor fd[MAX_FDS];
    Path cwd;
    u32 umask;
    u32 fd_limit;
    u32 pid;
    u32 parent;
    u32 group;
    u32 session;
    Action action[SIGNALS + 1];
};

namespace snd {

inline i64 open(File& f);
inline void close(File& f);
inline void finish(bool cut);

}

namespace net {

inline void close(File& f);

}

namespace panes {

inline i64 open(File& f);

}

namespace fs {

constexpr char SCRATCH[] = "tmp";
constexpr char HIDDEN[] = ".gone-";

inline u64 g_work = 0;
inline u64 g_library = 0;
inline u64 g_delegate = 0;
inline u64 g_panes = 0;
inline constinit Path g_program{};
inline constinit File g_files[MAX_FILES]{};
inline constinit Lock g_files_lock{};
inline constinit Lock g_names_lock{};
inline u64 g_serial = 0;
inline bool g_terminal = false;

constexpr u32 MAX_SHEETS = 16;
constexpr u64 STUCK_NS = 5000000000;
inline Sheet g_sheet[MAX_SHEETS];

constexpr const char* PROGRAM_MOUNT = "program";

constexpr i64 error_of(i64 e) {
    switch (e) {
        case fileabi::ERR_NOTFOUND: return ENOENT;
        case fileabi::ERR_WRONGTYPE: return ENOTDIR;
        case fileabi::ERR_NOTEMPTY: return ENOTEMPTY;
        case fileabi::ERR_BUSY: return EBUSY;
        case fileabi::ERR_NOSPACE: return ENOSPC;
        case handleabi::ERR_EXISTS: return EEXIST;
        case handleabi::ERR_DENIED: return EACCES;
        case handleabi::ERR_TOOBIG: return EFBIG;
        case handleabi::ERR_CLOSED: return EPIPE;
        case handleabi::ERR_AGAIN: return EAGAIN;
        case handleabi::ERR_BADHANDLE: return EBADF;
        case userabi::ERR_LIMIT: return ENFILE;
        case userabi::ERR_FAULT: return EFAULT;
        case userabi::ERR_INVAL: return EINVAL;
        case userabi::ERR_NOSYS: return ENOSYS;
    }
    return e < 0 ? EIO : e;
}

inline void set_path(Path* out, const char* text) {
    u32 n = 0;
    while (text[n] && n + 1 < PATH_CAP) {
        out->text[n] = text[n];
        ++n;
    }
    out->text[n] = 0;
    out->length = n;
    out->directory = false;
}

struct Place {
    u64 dir;
    char rest[PATH_CAP];
    u32 length;
    Kind special;
    bool library;
    bool built_in;
};

inline const char* after_prefix(const char* text, const char* prefix) {
    while (*prefix) {
        if (*text != *prefix) return nullptr;
        ++text;
        ++prefix;
    }
    if (*text == 0) return text;
    return *text == '/' ? text + 1 : nullptr;
}

inline void place_rest(Place* p, const char* rest) {
    u32 n = 0;
    while (rest[n]) {
        p->rest[n] = rest[n];
        ++n;
    }
    p->rest[n] = 0;
    p->length = n;
}

inline Kind device(const char* text) {
    if (same_text(text, "dev/null")) return Kind::Null;
    if (same_text(text, "dev/zero")) return Kind::Zero;
    if (same_text(text, "dev/full")) return Kind::Full;
    if (same_text(text, "dev/tty")) return Kind::Terminal;
    if (same_text(text, "dev/dsp")) return Kind::Sound;
    if (g_panes && same_text(text, "dev/pane")) return Kind::Line;
    if (g_panes && same_text(text, "dev/sheet")) return Kind::Sheet;
    if (same_text(text, "dev/random") || same_text(text, "dev/urandom")) return Kind::Random;
    return Kind::Free;
}

inline Place place_of(const Path& path) {
    Place p{};
    p.special = device(path.text);
    if (p.special != Kind::Free) return p;
    p.dir = g_work;
    place_rest(&p, path.text);
    return p;
}

inline i64 open_native(const Place& p, u64 rights, u64* out);

inline bool narrow_library(const char* name, Place* out) {
    char text[PATH_CAP] = "lib32/";
    u32 n = 6;
    while (*name && n + 1 < PATH_CAP) text[n++] = *name++;
    text[n] = 0;
    u64 handle = 0;
    place_rest(out, text);
    if (*name || open_native(*out, RIGHT_READ, &handle) != 0) return false;
    os::handle_close(handle);
    return true;
}

inline bool library_place(const Path& path, Place* out, bool narrow = mem::g.narrow) {
    static const char* const folders[] = { "bin", "usr/bin", "usr/local/bin", "sbin", "usr/sbin" };
    static const char* const prefixes[] = { "lib/x86_64-linux-gnu", "usr/lib/x86_64-linux-gnu", "lib64", "usr/lib64", "usr/lib", "lib" };
    if (g_library == 0) return false;
    const char* named = after_prefix(path.text, PROGRAM_MOUNT);
    for (u32 i = 0; !named && i < sizeof(folders) / sizeof(folders[0]); ++i) named = after_prefix(path.text, folders[i]);
    if (named) {
        *out = Place{};
        out->dir = g_library;
        out->library = true;
        place_rest(out, named);
        return true;
    }
    if (const char* inside = after_prefix(path.text, "usr/share"); inside && *inside) {
        *out = Place{};
        out->dir = g_library;
        out->library = true;
        place_rest(out, path.text + 4);
        return true;
    }
    static const char* const narrow_prefixes[] = { "lib/i386-linux-gnu", "usr/lib/i386-linux-gnu", "lib32", "usr/lib32", "usr/lib", "lib" };
    for (const char* prefix : narrow ? narrow_prefixes : prefixes) {
        const char* inside = after_prefix(path.text, prefix);
        if (!inside || !*inside) continue;
        *out = Place{};
        out->dir = g_library;
        out->library = true;
        if (narrow && narrow_library(inside, out)) return true;
        place_rest(out, inside);
        return true;
    }
    return false;
}

inline u64 identity_of(const Place& p) {
    u64 h = 0xCBF29CE484222325ull;
    auto mix = [&](u8 b) { h = (h ^ b) * 0x100000001B3ull; };
    mix(p.library ? 'L' : 'W');
    for (u32 i = 0; i < p.length; ++i) mix(static_cast<u8>(p.rest[i]));
    h = (h ^ (h >> 32)) & 0x7FFFFFFFFFFFFFFFull;
    return h ? h : 1;
}

inline u64 shown_identity(u64 identity) {
    if (!mem::g.narrow || identity <= 0xFFFFFFFF) return identity;
    const u32 folded = static_cast<u32>(identity ^ identity >> 32);
    return folded ? folded : 1;
}

inline i64 open_native(const Place& p, u64 rights, u64* out) {
    if (p.dir == 0) return ENOENT;
    i64 e = p.length == 0 ? os::handle_copy(p.dir, rights, out) : os::file_open(p.dir, p.rest, p.length, rights, out);
    return e == 0 ? 0 : error_of(e);
}

inline File* writer_of(u64 identity) {
    for (File& f : g_files)
        if (f.refs && f.writer && f.named && f.identity == identity) return &f;
    return nullptr;
}

constexpr u64 BUILT_IN = 21;

inline void describe_built_in(bool folder, Info* out) {
    *out = Info{};
    out->kind = folder ? Kind::Directory : Kind::Regular;
    out->mode = folder ? S_IFDIR | 0555u : S_IFREG | 0444u;
    out->links = 1;
    out->size = folder ? 0 : terminfo::SIZE;
    out->identity = folder ? BUILT_IN + 1 : BUILT_IN;
}

inline bool built_in(const Path& path, Place* place, Info* info) {
    const bool folder = same_text(path.text, terminfo::FOLDER) || same_text(path.text, terminfo::SHELF);
    if (!folder && !same_text(path.text, terminfo::ENTRY)) return false;
    *place = Place{};
    place->library = place->built_in = true;
    describe_built_in(folder, info);
    return true;
}

inline bool describe(u64 handle, u64 identity, Info* out) {
    if (handle == 0 && identity == BUILT_IN) {
        describe_built_in(false, out);
        return true;
    }
    fileabi::Stat st{};
    if (os::file_stat(handle, &st) != 0) return false;
    *out = Info{};
    bool frozen = (st.flags & fileabi::STAT_READ_ONLY) != 0;
    if (st.kind == fileabi::KIND_DIRECTORY) {
        out->kind = Kind::Directory;
        out->mode = S_IFDIR | (frozen ? 0555u : 0755u);
    } else if (st.kind == fileabi::KIND_FILE) {
        out->kind = Kind::Regular;
        out->mode = S_IFREG | (frozen ? 0555u : 0755u);
    } else {
        out->kind = Kind::PipeRead;
        out->mode = S_IFIFO | 0600u;
    }
    out->links = st.links ? st.links : 1;
    out->size = out->kind == Kind::Regular ? st.size : 0;
    out->mtime_ms = st.mtime_ms;
    out->identity = identity;
    return true;
}

inline void describe_device(Kind kind, Info* out) {
    *out = Info{};
    out->kind = kind;
    out->mode = S_IFCHR | (kind == Kind::Terminal ? 0620u : 0666u);
    out->links = 1;
    u32 minor = kind == Kind::Null ? 3 : kind == Kind::Zero ? 5 : kind == Kind::Full ? 7 : 9;
    out->special = kind == Kind::Terminal ? 5u << 8 : (1u << 8) | minor;
    out->identity = kind == Kind::Terminal ? 20 : minor;
    if (kind == Kind::Sound) {
        out->special = 14u << 8 | 3;
        out->identity = 21;
    }
    if (kind == Kind::Line || kind == Kind::Sheet) {
        out->special = 10u << 8 | (kind == Kind::Line ? 1 : 2);
        out->identity = kind == Kind::Line ? 23 : 24;
    }
}

inline bool scratch_made(const Path& path) {
    if (!after_prefix(path.text, SCRATCH)) return false;
    u64 unused = 0;
    return g_work && os::file_create(g_work, SCRATCH, text_length(SCRATCH), 0, fileabi::CREATE_DIRECTORY, &unused) == 0;
}

inline i64 look(const Path& path, Place* place, Info* info, bool narrow = mem::g.narrow) {
    *place = place_of(path);
    if (place->special != Kind::Free) {
        describe_device(place->special, info);
        return path.directory ? ENOTDIR : 0;
    }
    u64 handle = 0;
    i64 e = open_native(*place, RIGHT_READ, &handle);
    if (e == ENOENT) {
        Place other;
        if (library_place(path, &other, narrow) && open_native(other, RIGHT_READ, &handle) == 0) {
            *place = other;
            e = 0;
        }
    }
    if (e == ENOENT && same_text(path.text, SCRATCH) && scratch_made(path)) e = open_native(*place, RIGHT_READ, &handle);
    if (e == ENOENT && built_in(path, place, info)) return path.directory && info->kind != Kind::Directory ? ENOTDIR : 0;
    if (e) return e;
    u64 identity = identity_of(*place);
    bool known = describe(handle, identity, info);
    os::handle_close(handle);
    if (!known) return EIO;
    {
        Guard guard(g_files_lock);
        Info live;
        File* w = writer_of(identity);
        if (w && describe(w->handle, identity, &live)) *info = live;
    }
    return path.directory && info->kind != Kind::Directory ? ENOTDIR : 0;
}

inline i64 normalize(const Path& base, const char* raw, Path* out) {
    if (!raw[0]) return ENOENT;
    *out = Path{};
    u32 n = 0;
    if (raw[0] != '/') {
        *out = base;
        n = base.length;
    }
    for (u32 i = 0; raw[i];) {
        while (raw[i] == '/') ++i;
        u32 from = i;
        while (raw[i] && raw[i] != '/') ++i;
        u32 length = i - from;
        if (length == 0) break;
        bool more = raw[i] == '/';
        if (length == 1 && raw[from] == '.') {
            out->directory = true;
            continue;
        }
        if (length == 2 && raw[from] == '.' && raw[from + 1] == '.') {
            if (n) {
                Place place;
                Info info;
                out->text[n] = 0;
                out->length = n;
                out->directory = true;
                i64 e = look(*out, &place, &info);
                if (e) return e;
            }
            while (n && out->text[n - 1] != '/') --n;
            if (n) --n;
            out->directory = true;
            continue;
        }
        if (length > LONGEST_NAME || n + length + 2 > PATH_CAP) return ENAMETOOLONG;
        if (n) out->text[n++] = '/';
        for (u32 k = 0; k < length; ++k) out->text[n++] = raw[from + k];
        out->directory = more;
    }
    out->text[n] = 0;
    out->length = n;
    return 0;
}

inline File* claim_file() {
    for (File& f : g_files) {
        if (f.refs) continue;
        f.kind = Kind::Free;
        f.writer = f.named = f.library = f.closing = f.semaphore = false;
        f.held_lock = 0;
        f.sheet = 0;
        f.shared = nullptr;
        f.doomed = 0;
        f.flags = 0;
        f.handle = f.position = f.listing = 0;
        f.identity = ++g_serial | (1ull << 62);
        f.path = Path{};
        f.refs = 1;
        return &f;
    }
    return nullptr;
}

inline File* new_file(Kind kind, u32 flags, u64 handle) {
    Guard guard(g_files_lock);
    File* f = claim_file();
    if (!f) return nullptr;
    f->kind = kind;
    f->flags = flags;
    f->handle = handle;
    return f;
}

class Seat {
public:
    explicit Seat(File& f) : guard_(f.lock), shared_(f.shared), at(shared_ ? shared_->at : f.position) {
        if (!shared_) return;
        const u64 since = os::clock_ns();
        while (__atomic_exchange_n(&shared_->busy, 1u, __ATOMIC_ACQUIRE)) {
            os::yield();
            if (os::clock_ns() - since > STUCK_NS) return;
        }
    }
    ~Seat() {
        if (shared_) __atomic_store_n(&shared_->busy, 0u, __ATOMIC_RELEASE);
    }
    Seat(const Seat&) = delete;
    Seat& operator=(const Seat&) = delete;

private:
    Guard guard_;
    Offset* shared_;

public:
    u64& at;
};

inline bool sheet_used(u32 number) {
    for (const File& f : g_files)
        if (f.refs && f.sheet == number) return true;
    return false;
}

inline Offset* new_offset(u8* number) {
    constexpr u32 SLOTS = sizeof(OffsetPage::slot) / sizeof(Offset);
    Sheet* free = nullptr;
    for (Sheet& s : g_sheet) {
        const u32 at = static_cast<u32>(&s - g_sheet) + 1;
        if (s.object && s.page->given >= SLOTS && !sheet_used(at)) {
            os::memory_unmap(reinterpret_cast<u64>(s.page), 1);
            os::handle_close(s.object);
            s = Sheet{};
        }
        if (!s.object) {
            free = free ? free : &s;
            continue;
        }
        const u32 slot = __atomic_fetch_add(&s.page->given, 1u, __ATOMIC_ACQ_REL);
        if (slot >= SLOTS) {
            __atomic_store_n(&s.page->given, SLOTS, __ATOMIC_RELEASE);
            continue;
        }
        *number = static_cast<u8>(at);
        return &s.page->slot[slot];
    }
    if (!free || os::object_create(1, &free->object) != 0) return nullptr;
    const i64 at = os::object_map(free->object, 0, 0, 1, PROT_READ | PROT_WRITE);
    if (at <= 0) {
        os::handle_close(free->object);
        *free = Sheet{};
        return nullptr;
    }
    free->page = reinterpret_cast<OffsetPage*>(at);
    free->page->given = 1;
    *number = static_cast<u8>(free - g_sheet + 1);
    return &free->page->slot[0];
}

inline bool share_offsets() {
    Guard guard(g_files_lock);
    for (File& f : g_files) {
        if (!f.refs || f.closing || f.kind != Kind::Regular || f.shared) continue;
        u8 number = 0;
        Offset* place = new_offset(&number);
        if (!place) return false;
        Guard one(f.lock);
        place->at = f.position;
        f.sheet = number;
        f.shared = place;
    }
    return true;
}

inline void keep(File* f) {
    Guard guard(g_files_lock);
    ++f->refs;
}

inline void closed(File& f);

inline u32 hidden_name(u32 serial, char* out) {
    char* at = out;
    for (const char* from = HIDDEN; *from;) *at++ = *from++;
    for (u32 shift = 32; shift;) {
        shift -= 4;
        *at++ = "0123456789abcdef"[serial >> shift & 15];
    }
    *at = 0;
    return static_cast<u32>(at - out);
}

inline bool still_doomed(u32 serial) {
    for (const File& f : g_files)
        if (f.refs && !f.closing && f.doomed == serial) return true;
    return false;
}

inline void bury(File& f) {
    char name[32];
    u32 length = hidden_name(f.doomed, name);
    os::handle_close(f.handle);
    f.handle = 0;
    if (!still_doomed(f.doomed)) (void)os::file_unlink(g_work, name, length, 0);
}

inline void bury_all() {
    Guard guard(g_files_lock);
    for (File& f : g_files) {
        if (!f.refs || !f.doomed || f.closing) continue;
        f.closing = true;
        bury(f);
    }
}

inline void release(File* f) {
    {
        Guard guard(g_files_lock);
        if (f->refs > 1) {
            --f->refs;
            return;
        }
        if (!f->closing && f->doomed) {
            f->closing = true;
            bury(*f);
        }
        f->closing = true;
    }
    closed(*f);
    if (f->kind == Kind::Sound) snd::close(*f);
    if (f->kind == Kind::Socket) net::close(*f);
    if (f->listing) os::handle_close(f->listing);
    if (f->handle) os::handle_close(f->handle);
    Guard guard(g_files_lock);
    f->kind = Kind::Free;
    f->handle = f->listing = 0;
    f->refs = 0;
}

class Held {
public:
    Held(Process& p, i64 fd) : file_(nullptr) {
        Guard guard(p.lock);
        if (fd < 0 || fd >= MAX_FDS || !p.fd[fd].open) return;
        file_ = &g_files[p.fd[fd].file];
        keep(file_);
    }
    ~Held() {
        if (file_) release(file_);
    }
    Held(const Held&) = delete;
    Held& operator=(const Held&) = delete;
    explicit operator bool() const { return file_ != nullptr; }
    File* operator->() const { return file_; }
    File& operator*() const { return *file_; }

private:
    File* file_;
};

constexpr bool is_stream(Kind k) { return k == Kind::PipeRead || k == Kind::PipeWrite || k == Kind::Console || k == Kind::Event || k == Kind::Epoll || k == Kind::Terminal || k == Kind::Sound || k == Kind::Socket || k == Kind::Line || k == Kind::Sheet; }

inline u8 index_of(const File* f) { return static_cast<u8>(f - g_files); }

inline i64 give_fd_locked(Process& p, File* f, u32 lowest, bool close_on_exec) {
    for (u32 i = lowest; i < p.fd_limit; ++i) {
        if (p.fd[i].open) continue;
        p.fd[i] = Descriptor{ index_of(f), true, close_on_exec };
        return i;
    }
    return EMFILE;
}

inline i64 give_fd(Process& p, File* f, bool close_on_exec) {
    i64 fd;
    {
        Guard guard(p.lock);
        fd = give_fd_locked(p, f, 0, close_on_exec);
    }
    if (fd < 0) release(f);
    return fd;
}

inline i64 close_fd(Process& p, i64 fd) {
    File* f = nullptr;
    {
        Guard guard(p.lock);
        if (fd < 0 || fd >= MAX_FDS || !p.fd[fd].open) return EBADF;
        f = &g_files[p.fd[fd].file];
        p.fd[fd] = Descriptor{};
    }
    release(f);
    return 0;
}

inline i64 base_of(Process& p, i64 dirfd, const char* raw, Path* base) {
    if (raw[0] == '/') {
        *base = Path{};
        return 0;
    }
    if (static_cast<i32>(dirfd) == AT_FDCWD) {
        Guard guard(p.lock);
        *base = p.cwd;
        return 0;
    }
    Held f(p, static_cast<i32>(dirfd));
    if (!f) return EBADF;
    if (f->kind != Kind::Directory) return ENOTDIR;
    Guard guard(g_files_lock);
    *base = f->path;
    return 0;
}

inline i64 resolve(Process& p, i64 dirfd, const char* raw, Path* out) {
    Path base;
    i64 e = base_of(p, dirfd, raw, &base);
    return e ? e : normalize(base, raw, out);
}

inline i64 resolve_guest(Process& p, i64 dirfd, u64 address, Path* out) {
    char raw[1024];
    i64 n = mem::get_text(address, raw, sizeof(raw));
    if (n < 0) return n;
    return resolve(p, dirfd, raw, out);
}

inline i32 numbered(const Path& path) {
    static const char* const named[] = { "dev/stdin", "dev/stdout", "dev/stderr" };
    for (i32 i = 0; i < 3; ++i)
        if (same_text(path.text, named[i])) return i;
    const char* at = after_prefix(path.text, "dev/fd");
    if (!at) at = after_prefix(path.text, "proc/self/fd");
    if (!at || !*at) return -1;
    i32 number = 0;
    for (; *at; ++at) {
        if (*at < '0' || *at > '9' || number >= static_cast<i32>(MAX_FDS)) return -1;
        number = number * 10 + (*at - '0');
    }
    return number;
}

inline void follow(Path* path) {
    if (same_text(path->text, "proc/self/exe") && g_program.length) {
        bool directory = path->directory;
        *path = g_program;
        path->directory = directory;
    }
}

constexpr bool wants_read(u32 flags) { return (flags & O_ACCMODE) != O_WRONLY; }
constexpr bool wants_write(u32 flags) { return (flags & O_ACCMODE) == O_WRONLY || (flags & O_ACCMODE) == O_RDWR; }

inline void share_with_readers(File* writer) {
    for (File& f : g_files) {
        if (!f.refs || &f == writer || f.writer || !f.named || f.kind != Kind::Regular || f.identity != writer->identity) continue;
        u64 copy = 0;
        if (os::handle_copy(writer->handle, RIGHT_READ | g_delegate, &copy) != 0) continue;
        Guard guard(f.lock);
        u64 old = f.handle;
        f.handle = copy;
        os::handle_close(old);
    }
}

inline i64 open_regular(const Place& place, u64 identity, bool write, u64* handle) {
    u64 delegate = place.library ? RIGHT_DELEGATE : g_delegate;
    const u64 rights = write ? RIGHT_READ | RIGHT_WRITE | RIGHT_APPEND : RIGHT_READ;
    {
        Guard guard(g_files_lock);
        File* w = writer_of(identity);
        if (w) {
            i64 e = os::handle_copy(w->handle, rights | delegate, handle);
            return e == 0 ? 0 : error_of(e);
        }
    }
    return open_native(place, rights | delegate, handle);
}

inline i64 finish_open(Process& p, const Path& path, const Place& place, const Info& info, u32 flags, u64 handle) {
    File* f = new_file(info.kind, flags & ~(O_CREAT | O_EXCL | O_TRUNC | O_CLOEXEC | O_DIRECTORY), handle);
    if (!f) {
        if (handle) os::handle_close(handle);
        return ENFILE;
    }
    if (f->kind == Kind::Sound || f->kind == Kind::Line || f->kind == Kind::Sheet) {
        const i64 e = f->kind == Kind::Sound ? snd::open(*f) : panes::open(*f);
        if (e) {
            release(f);
            return e;
        }
    }
    {
        Guard guard(g_files_lock);
        f->path = path;
        f->path.directory = false;
        f->identity = place.built_in ? info.identity : info.kind == Kind::Regular || info.kind == Kind::Directory ? identity_of(place) : info.identity;
        f->named = handle != 0;
        f->library = place.library;
        f->writer = info.kind == Kind::Regular && wants_write(flags);
        if (f->writer) share_with_readers(f);
    }
    return give_fd(p, f, (flags & O_CLOEXEC) != 0);
}

inline i64 create(const Path& path, u32 flags, Place* place, Info* info, u64* handle) {
    *place = place_of(path);
    if (path.directory) return EISDIR;
    if (place->dir == 0 || place->length == 0) return EACCES;
    bool write = wants_write(flags);
    u64 rights = RIGHT_READ | (write ? RIGHT_WRITE | RIGHT_APPEND : 0) | (place->library ? RIGHT_DELEGATE : g_delegate);
    i64 e = os::file_create(place->dir, place->rest, place->length, rights, 0, handle);
    if (e == fileabi::ERR_NOTFOUND && scratch_made(path)) e = os::file_create(place->dir, place->rest, place->length, rights, 0, handle);
    if (e) return error_of(e);
    if (describe(*handle, identity_of(*place), info)) return 0;
    os::handle_close(*handle);
    return EIO;
}

inline i64 open_path(Process& p, const Path& path, u32 flags) {
    if ((flags & O_TMPFILE) == O_TMPFILE) return EOPNOTSUPP;
    if ((flags & O_ACCMODE) == O_ACCMODE) return EINVAL;
    if (flags & O_PATH) flags &= O_PATH | O_DIRECTORY | O_CLOEXEC;
    bool write = wants_write(flags);
    Place place;
    Info info;
    u64 handle = 0;
    Guard names(g_names_lock);
    for (u32 attempt = 0;; ++attempt) {
        i64 e = look(path, &place, &info);
        if (e == 0) break;
        if (e != ENOENT || !(flags & O_CREAT)) return e;
        e = create(path, flags, &place, &info, &handle);
        if (e == 0) return finish_open(p, path, place, info, flags, handle);
        if (e != EEXIST || attempt) return e;
    }
    if ((flags & O_CREAT) && (flags & O_EXCL)) return EEXIST;
    if (place.built_in && (write || info.kind == Kind::Directory)) return EACCES;
    if (info.kind == Kind::Directory) {
        if (write || (flags & (O_CREAT | O_TRUNC))) return EISDIR;
        i64 e = open_native(place, RIGHT_READ | RIGHT_ENUMERATE | (place.library ? RIGHT_DELEGATE : g_delegate), &handle);
        return e ? e : finish_open(p, path, place, info, flags, handle);
    }
    if (flags & O_DIRECTORY) return ENOTDIR;
    if (place.built_in) return finish_open(p, path, place, info, flags, 0);
    if (info.kind == Kind::Terminal && !g_terminal) return ENXIO;
    if (info.kind != Kind::Regular) return finish_open(p, path, place, info, flags, 0);
    i64 e = open_regular(place, info.identity, write, &handle);
    if (e) return e;
    if ((flags & O_TRUNC) && write) {
        i64 cut = os::file_resize(handle, 0);
        if (cut) {
            os::handle_close(handle);
            return error_of(cut);
        }
    }
    return finish_open(p, path, place, info, flags, handle);
}

inline void moved(const Path& from, const Path& to, u64 replaced) {
    Guard guard(g_files_lock);
    for (File& f : g_files) {
        if (!f.refs || !f.named) continue;
        if (f.identity == replaced && !same_text(f.path.text, from.text)) {
            f.named = false;
            f.identity = ++g_serial | (1ull << 62);
            continue;
        }
        const char* rest = after_prefix(f.path.text, from.text);
        if (!rest) continue;
        u32 tail = text_length(rest);
        if (to.length + 1 + tail >= PATH_CAP) {
            f.named = false;
            continue;
        }
        Path next = to;
        if (tail) {
            next.text[next.length++] = '/';
            for (u32 i = 0; i <= tail; ++i) next.text[next.length + i] = rest[i];
            next.length += tail;
        }
        next.directory = false;
        f.path = next;
        f.identity = identity_of(place_of(next));
    }
}

inline void removed(u64 identity) {
    Guard guard(g_files_lock);
    for (File& f : g_files) {
        if (!f.refs || !f.named || f.identity != identity) continue;
        f.named = false;
        f.identity = ++g_serial | (1ull << 62);
    }
}

inline bool in_use(u64 identity) {
    Guard guard(g_files_lock);
    for (const File& f : g_files)
        if (f.refs && f.named && f.kind == Kind::Regular && f.identity == identity) return true;
    return false;
}

inline u32 set_aside(const Place& place, u64 identity) {
    char name[32];
    i64 r = handleabi::ERR_EXISTS;
    u32 serial = 0;
    for (u32 attempt = 0; attempt < 64 && r == handleabi::ERR_EXISTS; ++attempt) {
        serial = static_cast<u32>((__atomic_add_fetch(&g_serial, 1, __ATOMIC_RELAXED) * 0x9E3779B97F4A7C15ull + os::clock_ns()) >> 20);
        if (serial) r = os::file_rename(place.dir, place.rest, place.length, name, hidden_name(serial, name), 0);
    }
    if (r) return 0;
    Guard guard(g_files_lock);
    u64 fresh = ++g_serial | (1ull << 62);
    for (File& f : g_files) {
        if (!f.refs || !f.named || f.identity != identity) continue;
        f.named = false;
        f.identity = fresh;
        f.doomed = serial;
    }
    return serial;
}

inline void put_back(const Place& place, u32 serial, u64 identity) {
    char name[32];
    u32 length = hidden_name(serial, name);
    if (os::file_rename(place.dir, name, length, place.rest, place.length, 0) != 0) return;
    Guard guard(g_files_lock);
    for (File& f : g_files) {
        if (!f.refs || f.doomed != serial) continue;
        f.doomed = 0;
        f.named = true;
        f.identity = identity;
    }
}

inline i64 remove_path(const Path& path, bool directory) {
    Place place;
    Info info;
    Guard names(g_names_lock);
    i64 e = look(path, &place, &info);
    if (e) return e;
    if (place.special != Kind::Free) return EPERM;
    if (place.library) return EACCES;
    if (place.length == 0) return EBUSY;
    if (directory && info.kind != Kind::Directory) return ENOTDIR;
    if (!directory && info.kind == Kind::Directory) return EISDIR;
    if (!directory && in_use(info.identity) && set_aside(place, info.identity)) return 0;
    i64 r = os::file_unlink(place.dir, place.rest, place.length, directory ? fileabi::UNLINK_DIRECTORY : 0);
    if (r) return error_of(r);
    removed(info.identity);
    return 0;
}

inline i64 make_directory(const Path& path) {
    Place place;
    Info info;
    Guard names(g_names_lock);
    if (path.length == 0 || look(path, &place, &info) == 0) return EEXIST;
    place = place_of(path);
    if (place.special != Kind::Free) return EEXIST;
    if (place.dir == 0) return EACCES;
    u64 unused = 0;
    i64 e = os::file_create(place.dir, place.rest, place.length, 0, fileabi::CREATE_DIRECTORY, &unused);
    if (e == fileabi::ERR_NOTFOUND && scratch_made(path)) e = os::file_create(place.dir, place.rest, place.length, 0, fileabi::CREATE_DIRECTORY, &unused);
    return e == 0 ? 0 : error_of(e);
}

inline i64 folder_of(const Path& path) {
    Path up = path;
    while (up.length && up.text[up.length - 1] != '/') --up.length;
    if (!up.length) return 0;
    up.text[--up.length] = 0;
    up.directory = true;
    Place place;
    Info info;
    return look(up, &place, &info);
}

inline i64 rename_path(const Path& from, const Path& to, bool replace) {
    Place a, b;
    Info ia, ib;
    Guard names(g_names_lock);
    i64 e = folder_of(from);
    if (e == 0) e = folder_of(to);
    if (e == 0) e = look(from, &a, &ia);
    if (e) return e;
    if (a.special != Kind::Free || a.library) return EACCES;
    if (from.length == 0 || to.length == 0) return EBUSY;
    const char* inside = after_prefix(to.text, from.text);
    if (inside && *inside && ia.kind == Kind::Directory) return EINVAL;
    const char* below = after_prefix(from.text, to.text);
    if (below && *below) return replace ? ENOTEMPTY : EEXIST;
    i64 there = look(to, &b, &ib);
    if (there == 0 && !b.library) {
        if (!replace) return EEXIST;
        if (ia.identity == ib.identity) return 0;
        if (ib.kind == Kind::Directory && ia.kind != Kind::Directory) return EISDIR;
        if (ib.kind != Kind::Directory && ia.kind == Kind::Directory) return ENOTDIR;
    } else {
        if (there != 0 && there != ENOENT) return there;
        ib.identity = 0;
        b = place_of(to);
    }
    if (b.special != Kind::Free || b.library || b.dir != a.dir) return EACCES;
    if (to.directory && ia.kind != Kind::Directory) return ENOTDIR;
    if (ib.identity && ib.kind == Kind::Directory) {
        i64 gone = os::file_unlink(b.dir, b.rest, b.length, fileabi::UNLINK_DIRECTORY);
        if (gone) return error_of(gone);
    }
    u32 aside = ib.identity && ib.kind == Kind::Regular && in_use(ib.identity) ? set_aside(b, ib.identity) : 0;
    i64 r = os::file_rename(a.dir, a.rest, a.length, b.rest, b.length, replace ? fileabi::RENAME_REPLACE : 0);
    if (r) {
        u64 unused = 0;
        if (aside) put_back(b, aside, ib.identity);
        if (ib.identity && ib.kind == Kind::Directory) (void)os::file_create(b.dir, b.rest, b.length, 0, fileabi::CREATE_DIRECTORY, &unused);
        return error_of(r);
    }
    moved(from, to, aside ? 0 : ib.identity);
    return 0;
}

inline void fill_stat(const Info& info, Stat* out) {
    *out = Stat{};
    out->device = 1;
    out->inode = shown_identity(info.identity);
    out->links = info.links;
    out->mode = info.mode;
    out->uid = out->gid = USER_ID;
    out->special = info.special;
    out->size = static_cast<i64>(info.size);
    out->block_bytes = PAGE;
    out->blocks = static_cast<i64>((info.size + 511) / 512);
    Timespec at{ static_cast<i64>(info.mtime_ms / 1000), static_cast<i64>(info.mtime_ms % 1000 * 1000000) };
    out->accessed = out->modified = out->changed = at;
}

inline void fill_statx(const Info& info, Statx* out) {
    *out = Statx{};
    out->mask = STATX_BASIC_STATS & ~STATX_NOT_KEPT;
    out->block_bytes = PAGE;
    out->links = info.links;
    out->uid = out->gid = USER_ID;
    out->mode = static_cast<u16>(info.mode);
    out->inode = shown_identity(info.identity);
    out->size = info.size;
    out->blocks = (info.size + 511) / 512;
    out->accessed = out->changed = out->modified = StatxTime{ static_cast<i64>(info.mtime_ms / 1000), static_cast<u32>(info.mtime_ms % 1000 * 1000000), 0 };
    out->special_major = static_cast<u32>(info.special >> 8);
    out->special_minor = static_cast<u32>(info.special & 0xFF);
    out->device_minor = 1;
}

inline i64 info_of(File& f, Info* out) {
    switch (f.kind) {
        case Kind::Regular:
        case Kind::Directory: {
            Guard guard(f.lock);
            if (!describe(f.handle, f.identity, out)) {
                if (f.kind != Kind::Directory) return EIO;
                *out = Info{};
                out->kind = Kind::Directory;
                out->mode = S_IFDIR | 0755u;
                out->identity = f.identity;
                return 0;
            }
            if (f.doomed) out->links = 0;
            return 0;
        }
        case Kind::PipeRead:
        case Kind::PipeWrite:
        case Kind::Event:
        case Kind::Epoll:
        case Kind::Console:
        case Kind::Socket:
            *out = Info{};
            out->kind = f.kind;
            out->mode = f.kind == Kind::Socket ? S_IFSOCK | 0777u : S_IFIFO | 0600u;
            out->links = 1;
            out->identity = f.identity;
            return 0;
        default:
            describe_device(f.kind, out);
            if (f.kind == Kind::Sheet) out->size = f.position;
            return 0;
    }
}

inline u64 neighbour(const File& dir, const char* name, u32 length) {
    Path path = dir.path;
    if (!name) {
        while (path.length && path.text[path.length - 1] != '/') --path.length;
        if (path.length) --path.length;
        path.text[path.length] = 0;
    } else {
        if (path.length + length + 2 > PATH_CAP) return dir.identity;
        if (path.length) path.text[path.length++] = '/';
        for (u32 i = 0; i < length; ++i) path.text[path.length++] = name[i];
        path.text[path.length] = 0;
    }
    Place place = place_of(path);
    if (dir.library) (void)library_place(path, &place);
    return identity_of(place);
}

inline i64 size_now(File& f, u64* size) {
    if (f.handle == 0 && f.identity == BUILT_IN) {
        *size = terminfo::SIZE;
        return 0;
    }
    fileabi::Stat st{};
    if (os::file_stat(f.handle, &st) != 0) return EIO;
    *size = st.size;
    return 0;
}

}

}
