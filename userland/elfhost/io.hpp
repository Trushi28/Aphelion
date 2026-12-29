#pragma once
#include "net.hpp"
#include "sound.hpp"
#include "terminal.hpp"

namespace lx::io {

constexpr u64 BOUNCE = 8192;

inline bool random_bytes(void* out, u64 bytes) {
    static i32 known = 0;
    if (known == 0) {
        u32 a = 1, b, c = 0, d;
        asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
        known = (c & (1u << 30)) ? 1 : -1;
    }
    if (known < 0) return false;
    u8* to = static_cast<u8*>(out);
    while (bytes) {
        u64 value = 0;
        u8 good = 0;
        for (u32 i = 0; i < 64 && !good; ++i) asm volatile("rdrand %0; setc %1" : "=r"(value), "=qm"(good) : : "cc");
        if (!good) return false;
        u64 n = least(bytes, 8);
        __builtin_memcpy(to, &value, n);
        to += n;
        bytes -= n;
    }
    return true;
}

inline i64 wait_ready(Thread& t, const File& f, u32 want) {
    if (f.flags & O_NONBLOCK) return EAGAIN;
    handleabi::WaitEntry entry{ f.handle, want | handleabi::WAIT_HANGUP, 0 };
    i64 r = task::block(t, &entry, 1, NEVER);
    return r == EINTR ? RESTART : r < 0 ? r : 0;
}

inline i64 read_pipe(Thread& t, File& f, u64 to, u64 bytes) {
    if (bytes == 0) return 0;
    u64 room = mem::reach(to, least(bytes, fileabi::MAX_IO), PROT_WRITE);
    if (!room) return EFAULT;
    for (;;) {
        i64 n = os::file_read(f.handle, 0, reinterpret_cast<void*>(to), room);
        if (n == handleabi::ERR_CLOSED) return 0;
        if (n > 0) events::took(f, static_cast<u64>(n));
        if (n != handleabi::ERR_AGAIN) return fs::error_of(n);
        events::ran_dry(f, events::READS);
        i64 e = wait_ready(t, f, handleabi::WAIT_READABLE);
        if (e) return e;
    }
}

inline i64 write_pipe(Thread& t, File& f, u64 from, u64 bytes) {
    u64 done = 0;
    while (done < bytes) {
        u64 room = mem::reach(from + done, least(bytes - done, fileabi::MAX_IO), PROT_READ);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        i64 n = os::file_write(f.handle, 0, reinterpret_cast<const void*>(from + done), room);
        if (n > 0) {
            done += static_cast<u64>(n);
            continue;
        }
        if (n == handleabi::ERR_CLOSED) {
            task::raise_on(t, SIGPIPE, SignalNote{ SI_USER, static_cast<i32>(t.process->pid), 0, 0 });
            return EPIPE;
        }
        if (n < 0 && n != handleabi::ERR_AGAIN) return done ? static_cast<i64>(done) : fs::error_of(n);
        events::ran_dry(f, events::WRITES);
        i64 e = wait_ready(t, f, handleabi::WAIT_WRITABLE);
        if (e) return done ? static_cast<i64>(done) : e;
    }
    return static_cast<i64>(done);
}

inline i64 read_regular(File& f, u64 offset, u64 to, u64 bytes) {
    u64 done = 0;
    while (done < bytes) {
        u64 room = mem::reach(to + done, least(bytes - done, fileabi::MAX_IO), PROT_WRITE);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        if (f.handle == 0 && f.identity == fs::BUILT_IN) {
            const u64 n = offset + done < terminfo::SIZE ? least(terminfo::SIZE - (offset + done), room) : 0;
            __builtin_memcpy(reinterpret_cast<void*>(to + done), terminfo::IMAGE.bytes + offset + done, n);
            if (n == 0) break;
            done += n;
            continue;
        }
        i64 n = os::file_read(f.handle, offset + done, reinterpret_cast<void*>(to + done), room);
        if (n < 0) return done ? static_cast<i64>(done) : fs::error_of(n);
        if (n == 0) break;
        done += static_cast<u64>(n);
    }
    return static_cast<i64>(done);
}

inline i64 write_regular(File& f, u64 offset, u64 from, u64 bytes) {
    u64 done = 0;
    while (done < bytes) {
        u64 room = mem::reach(from + done, least(bytes - done, fileabi::MAX_IO), PROT_READ);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        i64 n = os::file_write(f.handle, offset == fileabi::AT_END ? offset : offset + done, reinterpret_cast<const void*>(from + done), room);
        if (n < 0) return done ? static_cast<i64>(done) : fs::error_of(n);
        if (n == 0) return done ? static_cast<i64>(done) : ENOSPC;
        done += static_cast<u64>(n);
    }
    return static_cast<i64>(done);
}

inline i64 fill_guest(u64 to, u64 bytes, bool random) {
    u64 done = 0;
    while (done < bytes) {
        u64 room = mem::reach(to + done, least(bytes - done, fileabi::MAX_IO), PROT_WRITE);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        if (!random) __builtin_memset(reinterpret_cast<void*>(to + done), 0, room);
        else if (!random_bytes(reinterpret_cast<void*>(to + done), room)) return done ? static_cast<i64>(done) : EIO;
        done += room;
    }
    return static_cast<i64>(done);
}

inline i64 console_out(u64 from, u64 bytes) {
    u64 done = 0;
    while (done < bytes) {
        u64 room = mem::reach(from + done, least(bytes - done, userabi::DEBUG_WRITE_MAX), PROT_READ);
        if (!room) return done ? static_cast<i64>(done) : EFAULT;
        os::console(reinterpret_cast<const char*>(from + done), room);
        done += room;
    }
    return static_cast<i64>(done);
}

inline i64 read_file(Thread& t, File& f, u64 to, u64 bytes) {
    if ((f.flags & O_PATH) || !fs::wants_read(f.flags)) return EBADF;
    bytes = least(bytes, MAX_TRANSFER);
    switch (f.kind) {
        case Kind::Regular: {
            fs::Seat seat(f);
            i64 n = read_regular(f, seat.at, to, bytes);
            if (n > 0) seat.at += static_cast<u64>(n);
            return n;
        }
        case Kind::PipeRead: return read_pipe(t, f, to, bytes);
        case Kind::Terminal: return tty::read(t, f, to, bytes);
        case Kind::Event: return events::read_counter(t, f, to, bytes);
        case Kind::Socket: return net::read(t, f, net::one(to, bytes));
        case Kind::Epoll:
        case Kind::Line:
        case Kind::Sheet:
        case Kind::Sound: return EINVAL;
        case Kind::Directory: return EISDIR;
        case Kind::Null: return 0;
        case Kind::Zero:
        case Kind::Full: return fill_guest(to, bytes, false);
        case Kind::Random: return fill_guest(to, bytes, true);
        default: return EBADF;
    }
}

inline i64 write_file(Thread& t, File& f, u64 from, u64 bytes) {
    if ((f.flags & O_PATH) || !fs::wants_write(f.flags)) return EBADF;
    bytes = least(bytes, MAX_TRANSFER);
    switch (f.kind) {
        case Kind::Regular: {
            if (bytes == 0) return 0;
            fs::Seat seat(f);
            bool append = (f.flags & O_APPEND) != 0;
            i64 n = write_regular(f, append ? fileabi::AT_END : seat.at, from, bytes);
            if (n <= 0) return n;
            if (append) (void)fs::size_now(f, &seat.at);
            else seat.at += static_cast<u64>(n);
            return n;
        }
        case Kind::PipeWrite: return write_pipe(t, f, from, bytes);
        case Kind::Terminal: return tty::write(t, from, bytes);
        case Kind::Event: return events::write_counter(t, f, from, bytes);
        case Kind::Socket: return net::send(t, f, net::one(from, bytes), 0, nullptr);
        case Kind::Epoll:
        case Kind::Line:
        case Kind::Sheet: return EINVAL;
        case Kind::Sound: return snd::write(t, f, from, bytes);
        case Kind::Console: return console_out(from, bytes);
        case Kind::Null:
        case Kind::Zero:
        case Kind::Random: return static_cast<i64>(bytes);
        case Kind::Full: return bytes ? ENOSPC : 0;
        default: return EBADF;
    }
}

inline i64 at_offset(Thread& t, i64 fd, u64 buffer, u64 bytes, i64 offset, bool write) {
    fs::Held f(*t.process, fd);
    if (!f || (f->flags & O_PATH) || !(write ? fs::wants_write(f->flags) : fs::wants_read(f->flags))) return EBADF;
    if (offset < 0) return EINVAL;
    bytes = least(bytes, MAX_TRANSFER);
    if (fs::is_stream(f->kind)) return ESPIPE;
    if (f->kind != Kind::Regular) return write ? write_file(t, *f, buffer, bytes) : read_file(t, *f, buffer, bytes);
    if (static_cast<u64>(offset) > (1ull << 62)) return write ? EFBIG : 0;
    if (bytes == 0) return 0;
    Guard guard(f->lock);
    if (!write) return read_regular(*f, static_cast<u64>(offset), buffer, bytes);
    return write_regular(*f, (f->flags & O_APPEND) ? fileabi::AT_END : static_cast<u64>(offset), buffer, bytes);
}

template <typename Each>
i64 each_vector(u64 list, u64 count, Each each) {
    if (count > MAX_VECTORS) return EINVAL;
    if (!mem::readable(list, count * mem::bytes_of<Vector>())) return EFAULT;
    Vector v;
    for (u64 i = 0; i < count; ++i) {
        if (!mem::get(list + i * mem::bytes_of<Vector>(), &v)) return EFAULT;
        if (static_cast<i64>(v.bytes) < 0) return EINVAL;
    }
    i64 total = 0;
    for (u64 i = 0; i < count; ++i) {
        if (!mem::get(list + i * mem::bytes_of<Vector>(), &v)) return total ? total : EFAULT;
        if (static_cast<i64>(v.bytes) < 0) return total ? total : EINVAL;
        if (v.bytes == 0) continue;
        i64 n = each(v.base, v.bytes, total);
        if (n < 0) return total ? total : n;
        total += n;
        if (static_cast<u64>(n) < v.bytes) break;
    }
    return total;
}

inline i64 seek(File& f, i64 offset, u64 whence) {
    if (f.flags & O_PATH) return EBADF;
    if (fs::is_stream(f.kind)) return ESPIPE;
    if (f.kind != Kind::Regular && f.kind != Kind::Directory) return 0;
    fs::Seat seat(f);
    u64 size = 0;
    if (f.kind == Kind::Regular) {
        i64 e = fs::size_now(f, &size);
        if (e) return e;
    } else if (whence > 1) {
        return EINVAL;
    }
    constexpr i64 ENXIO = -6;
    i64 base = 0;
    switch (whence) {
        case 0: break;
        case 1: base = static_cast<i64>(seat.at); break;
        case 2: base = static_cast<i64>(size); break;
        case 3:
        case 4:
            if (offset < 0 || static_cast<u64>(offset) >= size) return ENXIO;
            seat.at = whence == 3 ? static_cast<u64>(offset) : size;
            return static_cast<i64>(seat.at);
        default: return EINVAL;
    }
    i64 to = 0;
    if (__builtin_add_overflow(base, offset, &to)) return EOVERFLOW;
    if (to < 0) return EINVAL;
    if (f.kind == Kind::Directory && to == 0 && f.listing) {
        os::handle_close(f.listing);
        f.listing = 0;
    }
    seat.at = static_cast<u64>(to);
    return to;
}

inline i64 list_directory(File& f, u64 to, u64 bytes) {
    if (f.flags & O_PATH) return EBADF;
    if (f.kind != Kind::Directory) return ENOTDIR;
    Guard guard(f.lock);
    if (!f.listing) {
        i64 e = os::dir_list(f.handle, &f.listing);
        if (e < 0) {
            f.listing = 0;
            return fs::error_of(e);
        }
    }
    u64 done = 0;
    for (;;) {
        fileabi::DirEntry entry{};
        u64 index = f.position;
        if (index < 2) {
            entry.kind = fileabi::KIND_DIRECTORY;
            entry.name[0] = '.';
            entry.name[1] = index == 1 ? '.' : 0;
            entry.name_len = static_cast<u32>(index) + 1;
        } else {
            i64 r = os::dir_entry(f.listing, index - 2, &entry);
            if (r == fileabi::DIR_END) break;
            if (r < 0) return done ? static_cast<i64>(done) : fs::error_of(r);
        }
        u32 name = text_length(entry.name);
        if (starts_with(entry.name, fs::HIDDEN)) {
            ++f.position;
            continue;
        }
        u64 need = (sizeof(DirEntry) + name + 1 + 7) & ~7ull;
        if (done + need > bytes) {
            if (done) break;
            return EINVAL;
        }
        if (!mem::writable(to + done, need)) return done ? static_cast<i64>(done) : EFAULT;
        u64 identity = index == 0 ? f.identity : fs::neighbour(f, index == 1 ? nullptr : entry.name, name);
        DirEntry head{ fs::shown_identity(identity), static_cast<i64>(index + 1), static_cast<u16>(need), static_cast<u8>(entry.kind == fileabi::KIND_DIRECTORY ? 4 : 8) };
        u8* out = reinterpret_cast<u8*>(to + done);
        __builtin_memset(out, 0, need);
        __builtin_memcpy(out, &head, sizeof(head));
        __builtin_memcpy(out + sizeof(head), entry.name, name);
        done += need;
        ++f.position;
    }
    return static_cast<i64>(done);
}

inline i64 push(Thread& t, File& to, u64* at, const u8* data, u64 bytes) {
    if (to.kind == Kind::Null) return static_cast<i64>(bytes);
    if (to.kind == Kind::Console) {
        os::console(reinterpret_cast<const char*>(data), least(bytes, userabi::DEBUG_WRITE_MAX));
        return static_cast<i64>(least(bytes, userabi::DEBUG_WRITE_MAX));
    }
    if (to.kind == Kind::Regular) {
        i64 n = os::file_write(to.handle, (to.flags & O_APPEND) ? fileabi::AT_END : *at, data, bytes);
        if (n < 0) return fs::error_of(n);
        *at += static_cast<u64>(n);
        return n ? n : ENOSPC;
    }
    if (to.kind == Kind::Terminal) return tty::put(t, reinterpret_cast<const char*>(data), static_cast<u32>(least(bytes, static_cast<u64>(tty::PIECE))));
    if (to.kind == Kind::Socket) return net::push(t, to, data, bytes);
    if (to.kind != Kind::PipeWrite) return EINVAL;
    for (;;) {
        i64 n = os::file_write(to.handle, 0, data, bytes);
        if (n > 0) return n;
        if (n == handleabi::ERR_CLOSED) {
            task::raise_on(t, SIGPIPE, SignalNote{ SI_USER, static_cast<i32>(t.process->pid), 0, 0 });
            return EPIPE;
        }
        if (n < 0 && n != handleabi::ERR_AGAIN) return fs::error_of(n);
        i64 e = wait_ready(t, to, handleabi::WAIT_WRITABLE);
        if (e) return e;
    }
}

inline i64 copy_between(Thread& t, File& from, u64* from_at, File& to, u64* to_at, u64 bytes) {
    if (!fs::wants_read(from.flags) || !fs::wants_write(to.flags)) return EBADF;
    if (from.kind != Kind::Regular) return EINVAL;
    u8 part[BOUNCE];
    u64 done = 0;
    bytes = least(bytes, MAX_TRANSFER);
    while (done < bytes) {
        i64 n = os::file_read(from.handle, *from_at, part, least(bytes - done, BOUNCE));
        if (n < 0) return done ? static_cast<i64>(done) : fs::error_of(n);
        if (n == 0) break;
        for (u64 sent = 0; sent < static_cast<u64>(n);) {
            i64 w = push(t, to, to_at, part + sent, static_cast<u64>(n) - sent);
            if (w < 0) return done ? static_cast<i64>(done) : w;
            sent += static_cast<u64>(w);
            *from_at += static_cast<u64>(w);
            done += static_cast<u64>(w);
        }
    }
    return static_cast<i64>(done);
}

inline i64 transfer(Thread& t, i64 out, u64 out_at, i64 in, u64 in_at, u64 bytes) {
    fs::Held from(*t.process, in);
    fs::Held to(*t.process, out);
    if (!from || !to) return EBADF;
    if (&*from == &*to) return EINVAL;
    u64 source = 0, target = 0;
    if (in_at && !mem::get(in_at, &source)) return EFAULT;
    if (out_at && !mem::get(out_at, &target)) return EFAULT;
    if (static_cast<i64>(source) < 0 || static_cast<i64>(target) < 0) return EINVAL;
    if (!in_at) source = fs::Seat(*from).at;
    if (!out_at) target = fs::Seat(*to).at;
    i64 n = copy_between(t, *from, &source, *to, &target, bytes);
    if (n <= 0) return n;
    if (in_at) (void)mem::put(in_at, source);
    else fs::Seat(*from).at = source;
    if (out_at) (void)mem::put(out_at, target);
    else if (to->kind == Kind::Regular) fs::Seat(*to).at = target;
    return n;
}

}
