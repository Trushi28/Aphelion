#pragma once
#include "stdlib.hpp"
#include <cosmos/macho.hpp>

extern "C" long mach_vfork_run(void (*run)(void*), void* argument);
extern char mach_vfork[];

namespace mach {

inline constinit const char* g_loader = nullptr;

inline bool is_macho(const char* path) {
    i64 fd = lx::call(lx::OPENAT, static_cast<u64>(lx::AT_CWD), lx::at(path), lx::O_CLOEXEC);
    if (fd < 0) return false;
    u8 head[8];
    i64 n = lx::call(lx::READ, static_cast<u64>(fd), lx::at(head), sizeof(head));
    lx::call(lx::CLOSE, static_cast<u64>(fd));
    return n > 0 && macho::looks_like(head, static_cast<u64>(n));
}

inline i64 raw_execve(const char* path, char* const* argv, char* const* env) {
    if (!g_loader || !is_macho(path)) return lx::call(lx::EXECVE, lx::at(path), lx::at(argv), lx::at(env));
    u64 n = 0;
    while (argv && argv[n]) ++n;
    const char* list[n + 5];
    list[0] = "machhost";
    list[1] = "--argv0";
    list[2] = n ? argv[0] : path;
    list[3] = path;
    for (u64 i = 1; i < n; ++i) list[i + 3] = argv[i];
    list[most<u64>(n, 1) + 3] = nullptr;
    return lx::call(lx::EXECVE, lx::at(g_loader), lx::at(list), lx::at(env));
}

template <class F>
i64 search_path(const char* name, const char* path, F&& run) {
    if (!*name) return -2;
    if (strchr(name, '/')) return run(name);
    if (!path) path = getenv("PATH");
    if (!path) path = "/usr/bin:/bin:/usr/sbin:/sbin";
    char full[PATH_MAX];
    i64 result = -2;
    for (;;) {
        const char* end = path + strcspn(path, ":");
        i32 n = snprintf(full, sizeof(full), "%.*s/%s", static_cast<i32>(end - path), end == path ? "." : path, name);
        if (end == path) n = snprintf(full, sizeof(full), "./%s", name);
        if (n > 0 && static_cast<u64>(n) < sizeof(full)) {
            i64 r = run(static_cast<const char*>(full));
            if (r >= 0) return r;
            if (r == -13) result = r;
            else if (r != -2 && r != -20) return r;
        }
        if (!*end) return result;
        path = end + 1;
    }
}

inline i32 execve(const char* path, char* const* argv, char* const* env) { return static_cast<i32>(checked(raw_execve(path, argv, env))); }
inline i32 execv(const char* path, char* const* argv) { return execve(path, argv, g_environ); }
inline i64 raw_execvp(const char* name, const char* path, char* const* argv, char* const* env) {
    return search_path(name, path, [&](const char* full) {
        i64 e = raw_execve(full, argv, env);
        if (e != -8) return e;
        u64 n = 0;
        while (argv[n]) ++n;
        const char* list[n + 3];
        list[0] = "sh";
        list[1] = full;
        for (u64 i = 1; i <= n; ++i) list[i + 1] = argv[i];
        if (n == 0) list[2] = nullptr;
        return raw_execve("/bin/sh", const_cast<char* const*>(list), env);
    });
}
inline i32 execvp(const char* name, char* const* argv) { return static_cast<i32>(checked(raw_execvp(name, nullptr, argv, g_environ))); }
inline i32 execvP(const char* name, const char* path, char* const* argv) { return static_cast<i32>(checked(raw_execvp(name, path, argv, g_environ))); }

inline i32 exec_list(const char* path, const char* first, VaList args, bool search, bool with_environment) {
    VaList count_args;
    __builtin_va_copy(count_args, args);
    u64 n = 1;
    while (first && __builtin_va_arg(count_args, char*)) ++n;
    __builtin_va_end(count_args);
    char* list[n + 1];
    list[0] = const_cast<char*>(first);
    for (u64 i = 1; i <= n; ++i) list[i] = first ? __builtin_va_arg(args, char*) : nullptr;
    char** env = with_environment ? __builtin_va_arg(args, char**) : g_environ;
    return search ? execvp(path, list) : execve(path, list, env);
}
inline i32 execl(const char* path, const char* first, ...) {
    VaList args;
    __builtin_va_start(args, first);
    i32 r = exec_list(path, first, args, false, false);
    __builtin_va_end(args);
    return r;
}
inline i32 execlp(const char* path, const char* first, ...) {
    VaList args;
    __builtin_va_start(args, first);
    i32 r = exec_list(path, first, args, true, false);
    __builtin_va_end(args);
    return r;
}
inline i32 execle(const char* path, const char* first, ...) {
    VaList args;
    __builtin_va_start(args, first);
    i32 r = exec_list(path, first, args, false, true);
    __builtin_va_end(args);
    return r;
}

inline i32 darwin_status(i32 status) {
    i32 low = status & 0x7F;
    if (low == 0) return status;
    if (low == 0x7F) return (darwin_signal(status >> 8 & 0xFF) << 8) | 0x7F;
    return darwin_signal(low) | (status & 0x80);
}
struct LinuxUsage {
    i64 user[2], system[2], rest[14];
};
inline i32 wait4(i32 pid, i32* status, i32 options, Rusage* usage) {
    i32 raw = 0;
    LinuxUsage u{};
    i64 r = checked(lx::call(lx::WAIT4, static_cast<u64>(static_cast<i64>(pid)), lx::at(&raw), static_cast<u32>(options & 3), usage ? lx::at(&u) : 0));
    if (r > 0 && status) *status = darwin_status(raw);
    if (r > 0 && usage) {
        *usage = Rusage{};
        usage->user = { u.user[0], static_cast<i32>(u.user[1]), 0 };
        usage->system = { u.system[0], static_cast<i32>(u.system[1]), 0 };
    }
    return static_cast<i32>(r);
}
inline i32 waitpid(i32 pid, i32* status, i32 options) { return wait4(pid, status, options, nullptr); }
inline i32 wait(i32* status) { return wait4(-1, status, 0, nullptr); }
inline i32 wait3(i32* status, i32 options, Rusage* usage) { return wait4(-1, status, options, usage); }

constexpr i32 SPAWN_GROUP = 2, SPAWN_DEFAULTS = 4, SPAWN_MASK = 8, SPAWN_REPLACE = 0x40, SPAWN_CLOSE_ALL = 0x4000;
enum class Act : u8 { Close, Duplicate, Open, Keep, Folder, FolderAt };
struct Action {
    Act act;
    i32 fd, from, flags;
    u32 mode;
    char* path;
};
struct Actions {
    u64 count, room;
    Action* item;
};
struct SpawnAttr {
    i16 flags;
    i32 group;
    u32 mask;
    u32 defaults;
};

inline i32 posix_spawn_file_actions_init(Actions** out) {
    *out = static_cast<Actions*>(calloc(1, sizeof(Actions)));
    return *out ? 0 : ENOMEM;
}
inline i32 posix_spawn_file_actions_destroy(Actions** list) {
    if (!list || !*list) return EINVAL;
    for (u64 i = 0; i < (*list)->count; ++i) free((*list)->item[i].path);
    free((*list)->item);
    free(*list);
    *list = nullptr;
    return 0;
}
inline i32 add_action(Actions** list, const Action& a) {
    if (!list || !*list) return EINVAL;
    Actions* l = *list;
    if (l->count == l->room) {
        u64 room = l->room ? l->room * 2 : 8;
        Action* grown = static_cast<Action*>(realloc(l->item, room * sizeof(Action)));
        if (!grown) return ENOMEM;
        l->item = grown;
        l->room = room;
    }
    l->item[l->count++] = a;
    return 0;
}
inline i32 posix_spawn_file_actions_addclose(Actions** l, i32 fd) { return fd < 0 ? EBADF : add_action(l, { Act::Close, fd, 0, 0, 0, nullptr }); }
inline i32 posix_spawn_file_actions_adddup2(Actions** l, i32 from, i32 to) { return from < 0 || to < 0 ? EBADF : add_action(l, { Act::Duplicate, to, from, 0, 0, nullptr }); }
inline i32 posix_spawn_file_actions_addinherit_np(Actions** l, i32 fd) { return fd < 0 ? EBADF : add_action(l, { Act::Keep, fd, 0, 0, 0, nullptr }); }
inline i32 add_path_action(Actions** l, Action a, const char* path) {
    a.path = strdup(path);
    if (!a.path) return ENOMEM;
    i32 e = add_action(l, a);
    if (e) free(a.path);
    return e;
}
inline i32 posix_spawn_file_actions_addopen(Actions** l, i32 fd, const char* path, i32 flags, u16 mode) {
    return fd < 0 ? EBADF : add_path_action(l, { Act::Open, fd, 0, flags, mode, nullptr }, path);
}
inline i32 posix_spawn_file_actions_addchdir_np(Actions** l, const char* path) { return add_path_action(l, { Act::Folder, 0, 0, 0, 0, nullptr }, path); }
inline i32 posix_spawn_file_actions_addfchdir_np(Actions** l, i32 fd) { return add_action(l, { Act::FolderAt, fd, 0, 0, 0, nullptr }); }

inline i32 posix_spawnattr_init(SpawnAttr** out) {
    *out = static_cast<SpawnAttr*>(calloc(1, sizeof(SpawnAttr)));
    return *out ? 0 : ENOMEM;
}
inline i32 posix_spawnattr_destroy(SpawnAttr** a) {
    if (!a || !*a) return EINVAL;
    free(*a);
    *a = nullptr;
    return 0;
}
inline i32 posix_spawnattr_setflags(SpawnAttr** a, i16 flags) {
    if (!a || !*a) return EINVAL;
    (*a)->flags = flags;
    return 0;
}
inline i32 posix_spawnattr_getflags(SpawnAttr* const* a, i16* flags) {
    if (!a || !*a) return EINVAL;
    *flags = (*a)->flags;
    return 0;
}
inline i32 posix_spawnattr_setpgroup(SpawnAttr** a, i32 group) {
    if (!a || !*a) return EINVAL;
    (*a)->group = group;
    return 0;
}
inline i32 posix_spawnattr_setsigmask(SpawnAttr** a, const u32* mask) {
    if (!a || !*a) return EINVAL;
    (*a)->mask = *mask;
    return 0;
}
inline i32 posix_spawnattr_setsigdefault(SpawnAttr** a, const u32* set) {
    if (!a || !*a) return EINVAL;
    (*a)->defaults = *set;
    return 0;
}

struct Birth {
    const char* path;
    char* const* argv;
    char* const* env;
    const Actions* actions;
    const SpawnAttr* attr;
    const u64* mask;
    bool search;
    volatile i64 error;
};

inline i64 child_steps(const Birth& b) {
    i16 flags = b.attr ? b.attr->flags : 0;
    for (i32 s = 1; s < SIGNALS; ++s) {
        bool plain = g_actions[s].handler >= 2 || ((flags & SPAWN_DEFAULTS) && (b.attr->defaults >> (s - 1) & 1));
        if (!plain || s == SIGKILL || s == 17) continue;
        LinuxAction a{};
        lx::call(lx::SIGACTION, SIGNAL_TO_LINUX[s], lx::at(&a), 0, 8);
    }
    i64 e = 0;
    if ((flags & SPAWN_GROUP) && (e = lx::call(lx::SETPGID, 0, static_cast<u32>(b.attr->group))) < 0) return e;
    if (flags & SPAWN_CLOSE_ALL)
        for (u64 fd = 3; fd < 256; ++fd) lx::call(lx::FCNTL, fd, 2, 1);
    for (u64 i = 0; b.actions && i < b.actions->count; ++i) {
        const Action& a = b.actions->item[i];
        u64 fd = static_cast<u32>(a.fd);
        switch (a.act) {
            case Act::Close: e = lx::call(lx::CLOSE, fd); break;
            case Act::Duplicate: e = a.from == a.fd ? lx::call(lx::FCNTL, fd, 2, 0) : lx::call(lx::DUP2, static_cast<u32>(a.from), fd); break;
            case Act::Keep: e = lx::call(lx::FCNTL, fd, 2, 0); break;
            case Act::Folder: e = lx::call(lx::CHDIR, lx::at(a.path)); break;
            case Act::FolderAt: e = lx::call(lx::FCHDIR, fd); break;
            case Act::Open:
                e = lx::call(lx::OPENAT, static_cast<u64>(lx::AT_CWD), lx::at(a.path), static_cast<u32>(open_flags(a.flags)), a.mode);
                if (e >= 0 && e != a.fd) {
                    i64 got = e;
                    e = lx::call(lx::DUP2, static_cast<u64>(got), fd);
                    lx::call(lx::CLOSE, static_cast<u64>(got));
                }
                break;
        }
        if (e < 0) return e;
    }
    u64 mask = flags & SPAWN_MASK ? linux_set(b.attr->mask) : *b.mask;
    lx::call(lx::SIGPROCMASK, 2, lx::at(&mask), 0, 8);
    return b.search ? raw_execvp(b.path, nullptr, b.argv, b.env) : raw_execve(b.path, b.argv, b.env);
}
inline void child_main(void* at) {
    Birth& b = *static_cast<Birth*>(at);
    b.error = child_steps(b);
    for (;;) lx::call(lx::EXIT, 127);
}

inline i32 spawn(i32* pid, const char* path, Actions* const* actions, SpawnAttr* const* attr, char* const* argv, char* const* env, bool search) {
    u64 all = ~0ull, mask = 0;
    lx::call(lx::SIGPROCMASK, 0, lx::at(&all), lx::at(&mask), 8);
    Birth b{ path, argv, env ? env : g_environ, actions ? *actions : nullptr, attr ? *attr : nullptr, &mask, search, 0 };
    i64 r = 0;
    if (b.attr && (b.attr->flags & SPAWN_REPLACE)) {
        r = child_steps(b);
    } else {
        r = mach_vfork_run(&child_main, &b);
        if (r >= 0 && b.error < 0) {
            i32 ignored;
            lx::call(lx::WAIT4, static_cast<u64>(r), lx::at(&ignored), 0, 0);
            r = b.error;
        }
    }
    lx::call(lx::SIGPROCMASK, 2, lx::at(&mask), 0, 8);
    if (r < 0) return darwin_error(r);
    if (pid) *pid = static_cast<i32>(r);
    return 0;
}
inline i32 posix_spawn(i32* pid, const char* path, Actions* const* actions, SpawnAttr* const* attr, char* const* argv, char* const* env) {
    return spawn(pid, path, actions, attr, argv, env, false);
}
inline i32 posix_spawnp(i32* pid, const char* path, Actions* const* actions, SpawnAttr* const* attr, char* const* argv, char* const* env) {
    return spawn(pid, path, actions, attr, argv, env, true);
}

inline i32 spawn_shell(i32* pid, const char* command, Actions** actions) {
    const char* argv[] = { "sh", "-c", command, nullptr };
    return posix_spawn(pid, "/bin/sh", actions, nullptr, const_cast<char* const*>(argv), g_environ);
}
inline i32 system(const char* command) {
    if (!command) return access("/bin/sh", 1) == 0;
    SigAction ignore{ 1, 0, 0 }, old_int, old_quit;
    u32 child = 1u << (SIGCHLD - 1), old_mask = 0;
    sigaction(SIGINT, &ignore, &old_int);
    sigaction(SIGQUIT, &ignore, &old_quit);
    mask_signals(SIG_BLOCK, &child, &old_mask);
    SpawnAttr attr{ SPAWN_DEFAULTS | SPAWN_MASK, 0, old_mask, 0 };
    if (old_int.handler != 1) attr.defaults |= 1u << (SIGINT - 1);
    if (old_quit.handler != 1) attr.defaults |= 1u << (SIGQUIT - 1);
    SpawnAttr* attr_at = &attr;
    const char* argv[] = { "sh", "-c", command, nullptr };
    i32 pid, status = -1;
    i32 e = posix_spawn(&pid, "/bin/sh", nullptr, &attr_at, const_cast<char* const*>(argv), g_environ);
    if (e == 0) {
        while (waitpid(pid, &status, 0) < 0)
            if (self()->error != EINTR) {
                status = -1;
                break;
            }
    } else {
        status = 127 << 8;
    }
    sigaction(SIGINT, &old_int, nullptr);
    sigaction(SIGQUIT, &old_quit, nullptr);
    mask_signals(SIG_SETMASK, &old_mask, nullptr);
    return status;
}

inline File* popen(const char* command, const char* mode) {
    bool reading = *mode == 'r';
    if ((*mode != 'r' && *mode != 'w') || (mode[1] && mode[1] != 'e')) {
        self()->error = EINVAL;
        return nullptr;
    }
    i32 ends[2];
    if (pipe(ends) != 0) return nullptr;
    i32 ours = ends[reading ? 0 : 1], theirs = ends[reading ? 1 : 0];
    fcntl(ours, F_SETFD, static_cast<u64>(1));
    File* f = fdopen(ours, reading ? "r" : "w");
    Actions* actions = nullptr;
    i32 pid = 0, e = f ? posix_spawn_file_actions_init(&actions) : self()->error;
    if (!e) e = posix_spawn_file_actions_adddup2(&actions, theirs, reading ? 1 : 0);
    if (!e && theirs != (reading ? 1 : 0)) e = posix_spawn_file_actions_addclose(&actions, theirs);
    if (!e) e = spawn_shell(&pid, command, &actions);
    if (actions) posix_spawn_file_actions_destroy(&actions);
    close(theirs);
    if (e) {
        if (f) fclose(f);
        else close(ours);
        self()->error = e;
        return nullptr;
    }
    f->extra->child = pid;
    return f;
}
inline i32 pclose(File* f) {
    i32 pid = f->extra->child;
    if (!pid) return static_cast<i32>(fail(EINVAL));
    fclose(f);
    i32 status = 0;
    while (waitpid(pid, &status, 0) < 0)
        if (self()->error != EINTR) return -1;
    return status;
}

inline i32 plain_call(u64 n, u64 a = 0, u64 b = 0) { return static_cast<i32>(checked(lx::call(n, a, b))); }
inline i32 getppid() { return plain_call(lx::GETPPID); }
inline i32 getpgrp() { return plain_call(lx::GETPGRP); }
inline i32 getpgid(i32 pid) { return plain_call(lx::GETPGID, static_cast<u32>(pid)); }
inline i32 setpgid(i32 pid, i32 group) { return plain_call(lx::SETPGID, static_cast<u32>(pid), static_cast<u32>(group)); }
inline i32 setsid() { return plain_call(lx::SETSID); }
inline i32 getsid(i32 pid) { return plain_call(lx::GETSID, static_cast<u32>(pid)); }
inline u32 getuid() { return static_cast<u32>(lx::call(lx::GETUID)); }
inline u32 geteuid() { return static_cast<u32>(lx::call(lx::GETEUID)); }
inline u32 getgid() { return static_cast<u32>(lx::call(lx::GETGID)); }
inline u32 getegid() { return static_cast<u32>(lx::call(lx::GETEGID)); }
inline i32 setuid(u32 id) { return plain_call(lx::SETUID, id); }
inline i32 setgid(u32 id) { return plain_call(lx::SETGID, id); }
inline i32 seteuid(u32 id) { return id == geteuid() ? 0 : static_cast<i32>(fail(EPERM)); }
inline i32 setegid(u32 id) { return id == getegid() ? 0 : static_cast<i32>(fail(EPERM)); }
inline i32 setreuid(u32 a, u32 b) { return (a == ~0u || a == getuid()) && (b == ~0u || b == geteuid()) ? 0 : static_cast<i32>(fail(EPERM)); }
inline i32 setregid(u32 a, u32 b) { return (a == ~0u || a == getgid()) && (b == ~0u || b == getegid()) ? 0 : static_cast<i32>(fail(EPERM)); }
inline i32 getgroups(i32 n, u32* list) { return plain_call(lx::GETGROUPS, static_cast<u32>(n), lx::at(list)); }
inline i32 getpriority(i32 which, u32 who) {
    i64 r = lx::call(lx::GETPRIORITY, static_cast<u32>(which), who);
    return r < 0 ? static_cast<i32>(checked(r)) : static_cast<i32>(20 - r);
}
inline i32 setpriority(i32 which, u32 who, i32 value) {
    i64 now = lx::call(lx::GETPRIORITY, static_cast<u32>(which), who);
    if (now < 0) return static_cast<i32>(checked(now));
    return 20 - now == value ? 0 : static_cast<i32>(fail(EACCES));
}
inline i32 pause() { return plain_call(lx::PAUSE); }

inline i32 linux_limit(i32 which) {
    constexpr i8 to[] = { 0, 1, 2, 3, 4, 9, 8, 6, 7 };
    which &= 0xFFF;
    return which >= 0 && which < 9 ? to[which] : -1;
}
constexpr u64 NO_LIMIT = 0x7FFFFFFFFFFFFFFFull;
inline i32 getrlimit(i32 which, Rlimit* out) {
    i32 to = linux_limit(which);
    if (to < 0) return static_cast<i32>(fail(EINVAL));
    if (checked(lx::call(lx::GETRLIMIT, static_cast<u32>(to), lx::at(out))) < 0) return -1;
    if (out->now > NO_LIMIT) out->now = NO_LIMIT;
    if (out->most > NO_LIMIT) out->most = NO_LIMIT;
    return 0;
}
inline i32 setrlimit(i32 which, const Rlimit* in) {
    i32 to = linux_limit(which);
    if (to < 0) return static_cast<i32>(fail(EINVAL));
    Rlimit l{ in->now >= NO_LIMIT ? ~0ull : in->now, in->most >= NO_LIMIT ? ~0ull : in->most };
    return static_cast<i32>(checked(lx::call(lx::SETRLIMIT, static_cast<u32>(to), lx::at(&l))));
}
inline i32 getrusage(i32 who, Rusage* out) {
    LinuxUsage u{};
    if (checked(lx::call(98, static_cast<u64>(static_cast<i64>(who)), lx::at(&u))) < 0) return -1;
    *out = Rusage{};
    out->user = { u.user[0], static_cast<i32>(u.user[1]), 0 };
    out->system = { u.system[0], static_cast<i32>(u.system[1]), 0 };
    for (u32 i = 0; i < 14; ++i) out->rest[i] = u.rest[i];
    out->rest[0] *= 1024;
    return 0;
}

}
