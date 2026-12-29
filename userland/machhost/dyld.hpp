#pragma once
#include "system.hpp"

extern "C" void mach_local_get();

namespace mach::dyld {

constexpr u32 MODULES = 64;
constexpr u32 MISSING = 24;
constexpr u64 LINK_LIMIT = 1ull << 30;

struct Export {
    const char* name;
    const void* address;
};
const void* find_system(const char* name);

struct Module {
    macho::Image image;
    u64 slide;
    const u8* link;
    u8* commands;
    char path[PATH_MAX];
    Module* library[macho::MAX_DYLIBS];
    bool started;
    bool global;
    u32 uses;
};

inline constinit Module* g_module[MODULES] = {};
inline constinit u32 g_modules = 0;
inline constinit Module g_system{};
inline constinit char g_problem[1024] = {};
inline constinit char g_folder[PATH_MAX] = {};
inline constinit Lock g_lock{};
inline constinit volatile u32 g_lock_owner = 0;
inline constinit u32 g_lock_depth = 0;
inline constinit bool g_problem_new = false;

struct Start {
    i32 argc;
    char** argv;
    char** env;
    char** apple;
};
inline constinit Start g_start{};

/// What the frameworks add: names they know without listing them, and the classes inside an image.
inline constinit const void* (*g_framework_name)(const char*) = nullptr;
inline constinit void (*g_take_module)(const Module&) = nullptr;
inline constinit void (*g_load_module)(const Module&) = nullptr;

struct Turn {
    Turn() {
        u32 me = self()->id;
        if (__atomic_load_n(&g_lock_owner, __ATOMIC_RELAXED) != me) {
            g_lock.take();
            __atomic_store_n(&g_lock_owner, me, __ATOMIC_RELAXED);
        }
        ++g_lock_depth;
    }
    ~Turn() {
        if (--g_lock_depth) return;
        __atomic_store_n(&g_lock_owner, 0u, __ATOMIC_RELAXED);
        g_lock.give();
    }
    Turn(const Turn&) = delete;
    Turn& operator=(const Turn&) = delete;
};

inline const char* last_part(const char* path) {
    const char* slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

template <class... A>
bool problem(const char* format, A... args) {
    snprintf(g_problem, sizeof(g_problem), format, args...);
    g_problem_new = true;
    return false;
}

inline bool read_all(i32 fd, u64 offset, void* to, u64 bytes) {
    u8* at = static_cast<u8*>(to);
    while (bytes) {
        i64 n = lx::call(lx::PREAD, static_cast<u32>(fd), lx::at(at), least<u64>(bytes, 1u << 30), offset);
        if (n <= 0) return false;
        at += n;
        offset += static_cast<u64>(n);
        bytes -= static_cast<u64>(n);
    }
    return true;
}

inline u64 page_down(u64 v) { return v & ~static_cast<u64>(PAGE - 1); }
inline u64 page_up(u64 v) { return page_down(v + PAGE - 1); }

inline bool map_image(Module& m, i32 fd, u64 slice) {
    const macho::Image& i = m.image;
    constexpr u64 FLAGS = lx::MAP_PRIVATE | lx::MAP_ANONYMOUS | lx::MAP_NORESERVE;
    i64 at = lx::call(lx::MMAP, i.low, i.span(), 0, FLAGS | lx::MAP_FIXED_NOREPLACE, ~0ull, 0);
    if (at >= 0 && static_cast<u64>(at) != i.low) {
        lx::call(lx::MUNMAP, static_cast<u64>(at), i.span());
        at = -17;
    }
    if (at < 0 && i.slides) at = lx::call(lx::MMAP, 0, i.span(), 0, FLAGS, ~0ull, 0);
    if (at < 0) return problem("%s: there is no room for it in memory", last_part(m.path));
    m.slide = static_cast<u64>(at) - i.low;
    for (u32 k = 0; k < i.segments; ++k) {
        const macho::Segment& s = i.segment[k];
        if (!s.mapped) continue;
        u64 to = s.address + m.slide;
        if (lx::call(lx::MPROTECT, to, s.end_page() - s.address, 3) < 0) return problem("%s: there is not enough memory for it", last_part(m.path));
        if (!read_all(fd, slice + s.offset, reinterpret_cast<void*>(to), s.file_bytes)) return problem("%s: the file could not be read", last_part(m.path));
    }
    if (i.link_edit < i.segments) m.link = reinterpret_cast<const u8*>(i.segment[i.link_edit].address + m.slide) - i.segment[i.link_edit].offset;
    return true;
}

inline bool protect_image(const Module& m) {
    for (u32 k = 0; k < m.image.segments; ++k) {
        const macho::Segment& s = m.image.segment[k];
        u32 prot = s.fixed_later ? s.prot & ~macho::PROT_WRITE : s.prot;
        if (!s.mapped || prot == (macho::PROT_READ | macho::PROT_WRITE)) continue;
        if (lx::call(lx::MPROTECT, s.address + m.slide, s.end_page() - s.address, prot) < 0) return problem("%s: its memory could not be protected", last_part(m.path));
    }
    return true;
}

inline bool open_image(Module& m) {
    i64 fd = lx::call(lx::OPENAT, static_cast<u64>(lx::AT_CWD), lx::at(m.path), lx::O_CLOEXEC);
    if (fd < 0) return problem("%s: %s", last_part(m.path), strerror(darwin_error(fd)));
    auto finish = [&](bool ok) {
        lx::call(lx::CLOSE, static_cast<u64>(fd));
        return ok;
    };
    auto damaged = [&](macho::Status s) { return finish(problem("%s: %s", last_part(m.path), macho::status_text(s))); };
    LinuxStat st{};
    static const char empty[] = "";
    if (lx::call(lx::NEWFSTATAT, static_cast<u64>(fd), lx::at(empty), lx::at(&st), 0x1000) < 0 || (st.mode & 0170000) != 0100000) return finish(problem("%s: not a file", last_part(m.path)));
    u64 size = static_cast<u64>(st.size);
    u8 head[macho::FAT_HEAD_BYTES];
    u64 have = least<u64>(size, sizeof(head));
    if (!read_all(static_cast<i32>(fd), 0, head, have)) return finish(problem("%s: the file could not be read", last_part(m.path)));
    macho::Slice slice = macho::find_slice(head, have, size);
    if (slice.status != macho::Status::Ok) return damaged(slice.status);
    u8 first[macho::HEADER_BYTES];
    if (slice.bytes < sizeof(first)) return damaged(macho::Status::TooShort);
    if (!read_all(static_cast<i32>(fd), slice.offset, first, sizeof(first))) return finish(problem("%s: the file could not be read", last_part(m.path)));
    macho::Header h = macho::parse_header(first, sizeof(first), slice.bytes);
    if (h.status != macho::Status::Ok) return damaged(h.status);
    u8* commands = m.commands = static_cast<u8*>(malloc(h.command_bytes + 1));
    if (!commands || !read_all(static_cast<i32>(fd), slice.offset + sizeof(first), commands, h.command_bytes)) return finish(problem("%s: the file could not be read", last_part(m.path)));
    macho::parse_commands(h, commands, slice.bytes, m.image);
    if (m.image.status != macho::Status::Ok) return damaged(m.image.status);
    return finish(map_image(m, static_cast<i32>(fd), slice.offset));
}

inline bool is_system_library(const char* name) {
    if (strncmp(name, "/usr/lib/system/", 16) == 0) return true;
    if (strncmp(name, "/System/Library/Frameworks/", 27) == 0) {
        for (const char* known : { "CoreFoundation", "Foundation", "AppKit", "Cocoa", "CoreGraphics", "QuartzCore", "CoreText", "ApplicationServices" }) {
            const u64 n = strlen(known);
            if (strncmp(name + 27, known, n) == 0 && strncmp(name + 27 + n, ".framework/", 11) == 0) return true;
        }
        return false;
    }
    if (strncmp(name, "/usr/lib/lib", 12) != 0) return false;
    for (const char* known : { "System", "c.dylib", "m.dylib", "pthread.dylib", "dl.dylib", "info.dylib", "resolv", "util.dylib", "dbm.dylib", "poll.dylib", "proc.dylib", "objc.A.dylib", "objc.dylib" })
        if (strncmp(name + 12, known, strlen(known)) == 0) return true;
    return false;
}

inline void folder_of(const char* path, char* to) {
    strlcpy(to, path, PATH_MAX);
    char* slash = strrchr(to, '/');
    if (slash) *(slash == to ? slash + 1 : slash) = 0;
    else strcpy(to, ".");
}

inline Module* loaded(const char* path) {
    for (u32 i = 0; i < g_modules; ++i)
        if (strcmp(g_module[i]->path, path) == 0) return g_module[i];
    return nullptr;
}

inline bool present(const char* path) {
    return lx::call(lx::FACCESSAT, static_cast<u64>(lx::AT_CWD), lx::at(path), 4) >= 0;
}

inline bool expand(const char* name, const Module* from, char* to) {
    char folder[PATH_MAX];
    if (strncmp(name, "@executable_path/", 17) == 0) return snprintf(to, PATH_MAX, "%s/%s", g_folder, name + 17) < static_cast<i32>(PATH_MAX) && present(to);
    if (strncmp(name, "@loader_path/", 13) == 0) {
        folder_of(from ? from->path : g_module[0]->path, folder);
        return snprintf(to, PATH_MAX, "%s/%s", folder, name + 13) < static_cast<i32>(PATH_MAX) && present(to);
    }
    return strlcpy(to, name, PATH_MAX) < PATH_MAX && present(to);
}

inline bool locate(const char* name, const Module* from, char* to) {
    if (strncmp(name, "@rpath/", 7) == 0) {
        const Module* const sources[2] = { from, g_modules ? g_module[0] : nullptr };
        for (const Module* m : sources) {
            for (u32 i = 0; m && i < m->image.rpaths; ++i) {
                char joined[PATH_MAX];
                if (snprintf(joined, sizeof(joined), "%s/%s", m->image.rpath[i], name + 7) >= static_cast<i32>(sizeof(joined))) continue;
                if (expand(joined, m, to)) return true;
            }
        }
    } else if (expand(name, from, to)) {
        return true;
    }
    for (const char* place : { "%s/%s", "%s/../lib/%s" })
        if (snprintf(to, PATH_MAX, place, g_folder, last_part(name)) < static_cast<i32>(PATH_MAX) && present(to)) return true;
    return false;
}

struct Found {
    const void* address = nullptr;
    bool found = false;
};

inline Found search_module(Module* m, const char* name, u32 depth);

inline Found from_library(Module* m, u32 index, const char* name, u32 depth) {
    if (index == 0 || index > m->image.dylibs || !m->library[index - 1]) return {};
    return search_module(m->library[index - 1], name, depth);
}

inline Found search_module(Module* m, const char* name, u32 depth) {
    if (m == &g_system) {
        const void* at = find_system(name);
        return { at, at != nullptr };
    }
    if (depth == 0) return {};
    macho::Export e;
    const macho::Range& r = m->image.exports;
    if (r.bytes && macho::find_export(m->link + r.offset, r.bytes, name, &e) == macho::Status::Ok && e.found) {
        if (e.flags & macho::EXPORT_REEXPORT) return from_library(m, e.ordinal, e.name, depth - 1);
        if ((e.flags & macho::EXPORT_KIND) == macho::EXPORT_ABSOLUTE) return { reinterpret_cast<const void*>(e.offset), true };
        if (e.offset >= m->image.span()) return {};
        u64 at = m->image.low + m->slide + e.offset;
        if (e.flags & macho::EXPORT_RESOLVER) {
            const macho::Segment* s = macho::segment_of(m->image, m->image.low + e.offset, 1);
            if (!s || !(s->prot & macho::PROT_EXECUTE) || !m->started) return {};
            at = reinterpret_cast<u64 (*)()>(at)();
        }
        return { reinterpret_cast<const void*>(at), true };
    }
    for (u32 i = 0; i < m->image.dylibs; ++i) {
        if (!m->image.dylib[i].reexport) continue;
        Found f = from_library(m, i + 1, name, depth - 1);
        if (f.found) return f;
    }
    return {};
}

inline Found search_everywhere(const char* name) {
    for (u32 i = 0; i < g_modules; ++i) {
        if (!g_module[i]->global) continue;
        Found f = search_module(g_module[i], name, 8);
        if (f.found) return f;
    }
    return search_module(&g_system, name, 1);
}

inline Found resolve(Module* m, const char* name, i32 ordinal) {
    if (ordinal > 0) return from_library(m, static_cast<u32>(ordinal), name, 8);
    if (ordinal == macho::ORDINAL_SELF) return search_module(m, name, 8);
    if (ordinal == macho::ORDINAL_PROGRAM) return search_module(g_module[0], name, 8);
    return search_everywhere(name);
}

[[noreturn]] inline void called_missing(const char* name) {
    char text[MISSING + PATH_MAX + 128];
    snprintf(text, sizeof(text), "[machhost] %s called %s, which Aphelion's system library does not have\n", g_program_name, *name == '_' ? name + 1 : name);
    say(text);
    abort();
}

struct Stubs {
    u8* at = nullptr;
    u32 used = 0;
    static constexpr u32 EACH = 32;

    void* make(const char* name) {
        if (!at || used + EACH > PAGE) {
            seal();
            at = static_cast<u8*>(map_memory(PAGE));
            used = 0;
            if (!at) return nullptr;
        }
        u8* p = at + used;
        u64 text = lx::at(name), run = reinterpret_cast<u64>(&called_missing);
        const u8 align[] = { 0x48, 0x83, 0xE4, 0xF0, 0x48, 0xBF };
        memcpy(p, align, 6);
        memcpy(p + 6, &text, 8);
        p[14] = 0x48;
        p[15] = 0xB8;
        memcpy(p + 16, &run, 8);
        p[24] = 0xFF;
        p[25] = 0xD0;
        used += EACH;
        return p;
    }
    void seal() {
        if (at) lx::call(lx::MPROTECT, lx::at(at), PAGE, 5);
    }
    ~Stubs() { seal(); }
};

/// Names of the frameworks: a program that never calls the missing one may still run.
inline bool may_wait(const char* name) {
    for (const char* first : { "_NS", "_CF", "_CG", "_CT", "_CA", "_UT", "_objc_", "_dispatch_", "_class_", "_LS", "_AX", "_IO", "_Sec" })
        if (strncmp(name, first, strlen(first)) == 0) return true;
    return false;
}

struct Missing {
    const char* name[MISSING];
    u32 count = 0;
    void add(const char* text) {
        for (u32 i = 0; i < count && i < MISSING; ++i)
            if (strcmp(name[i], text) == 0) return;
        if (count < MISSING) name[count] = text;
        ++count;
    }
};

inline bool report_missing(const Module& m, const Missing& missing) {
    char list[700];
    u64 used = 0;
    list[0] = 0;
    for (u32 i = 0; i < missing.count && i < MISSING && used < sizeof(list) - 1; ++i)
        used += static_cast<u64>(snprintf(list + used, sizeof(list) - used, "%s%s", i ? ", " : "", *missing.name[i] == '_' ? missing.name[i] + 1 : missing.name[i]));
    return problem("%s: %u name%s it needs could not be found: %s%s", last_part(m.path), missing.count, missing.count == 1 ? "" : "s", list, missing.count > MISSING ? ", ..." : "");
}

inline bool fix_image(Module& m) {
    const macho::Image& i = m.image;
    Missing missing;
    Stubs stubs;
    bool room = true;
    auto word = [&](u64 address) { return reinterpret_cast<u8*>(address + m.slide); };
    auto put = [&](u64 address, u64 value) { memcpy(word(address), &value, 8); };
    auto get = [&](u64 address) {
        u64 v;
        memcpy(&v, word(address), 8);
        return v;
    };
    macho::Status e = macho::Status::Ok;
    if (m.slide && i.rebase.bytes) {
        e = macho::each_rebase(i, m.link + i.rebase.offset, i.rebase.bytes, [&](u64 at) {
            put(at, get(at) + m.slide);
            return true;
        });
        if (e != macho::Status::Ok) return problem("%s: %s", last_part(m.path), macho::status_text(e));
    }
    const char* last_name = nullptr;
    i32 last_ordinal = 0;
    Found last;
    auto look = [&](const char* name, i32 ordinal) {
        if (name != last_name || ordinal != last_ordinal) {
            last = resolve(&m, name, ordinal);
            last_name = name;
            last_ordinal = ordinal;
        }
        return last;
    };
    auto called = [&](u64 slot) {
        for (u32 k = 0; k < i.specials; ++k) {
            const macho::Special& s = i.special[k];
            if (s.kind != macho::Section::Stubs) continue;
            for (u64 at = s.address; at + 6 <= s.address + s.bytes; ++at) {
                i32 away;
                memcpy(&away, word(at + 2), 4);
                if (word(at)[0] == 0xFF && word(at)[1] == 0x25 && at + 6 + static_cast<u64>(static_cast<i64>(away)) == slot) return true;
            }
        }
        return false;
    };
    auto later = [&](const char* name, bool always, u64 slot) -> Found {
        if (g_framework_name && !always && !called(slot))
            if (const void* at = g_framework_name(name)) return { at, true };
        if (!always && !may_wait(name)) return {};
        void* stub = stubs.make(name);
        room &= stub != nullptr;
        return { stub, true };
    };
    auto bind = [&](macho::BindKind kind) {
        return [&, kind](const macho::Bind& b) {
            Found f = look(b.name, b.ordinal);
            if (!f.found && !b.weak_import && kind != macho::BindKind::Weak) f = later(b.name, kind == macho::BindKind::Lazy, b.address);
            if (f.found) {
                put(b.address, reinterpret_cast<u64>(f.address) + static_cast<u64>(b.addend));
            } else if (b.weak_import) {
                put(b.address, 0);
            } else if (kind == macho::BindKind::Now) {
                missing.add(b.name);
            }
            return true;
        };
    };
    if (i.bind.bytes) e = macho::each_bind(i, m.link + i.bind.offset, i.bind.bytes, macho::BindKind::Now, bind(macho::BindKind::Now));
    if (e == macho::Status::Ok && i.lazy_bind.bytes) e = macho::each_bind(i, m.link + i.lazy_bind.offset, i.lazy_bind.bytes, macho::BindKind::Lazy, bind(macho::BindKind::Lazy));
    if (e == macho::Status::Ok && i.weak_bind.bytes) e = macho::each_bind(i, m.link + i.weak_bind.offset, i.weak_bind.bytes, macho::BindKind::Weak, bind(macho::BindKind::Weak));
    if (e == macho::Status::Ok && i.chains.bytes) {
        macho::Chains c = macho::open_chains(i, m.link + i.chains.offset, i.chains.bytes);
        e = c.status;
        if (e == macho::Status::Ok) {
            e = macho::each_link(i, c, get, [&](const macho::Link& l) {
                if (!l.bind) {
                    put(l.address, l.target + m.slide);
                    return true;
                }
                macho::Import want;
                if (!macho::chain_import(i, c, l.import, &want)) return false;
                Found f = look(want.name, want.ordinal);
                if (!f.found && !want.weak_import) f = later(want.name, false, l.address);
                if (f.found) put(l.address, reinterpret_cast<u64>(f.address) + static_cast<u64>(want.addend + l.addend));
                else if (want.weak_import) put(l.address, 0);
                else missing.add(want.name);
                return true;
            });
        }
    }
    if (e != macho::Status::Ok) return problem("%s: %s", last_part(m.path), macho::status_text(e));
    if (!room) return problem("%s: there is not enough memory for it", last_part(m.path));
    if (missing.count) return report_missing(m, missing);
    return true;
}

inline bool set_up_locals(Module& m) {
    u64 low = ~0ull, high = 0, data = 0;
    u32 align = 0;
    for (u32 i = 0; i < m.image.specials; ++i) {
        const macho::Special& s = m.image.special[i];
        if (s.kind != macho::Section::ThreadData && s.kind != macho::Section::ThreadZero) continue;
        low = least(low, s.address);
        high = most(high, s.address + s.bytes);
        if (s.kind == macho::Section::ThreadData) data = most(data, s.address + s.bytes);
        align = most(align, s.align);
    }
    for (u32 i = 0; i < m.image.specials; ++i) {
        const macho::Special& s = m.image.special[i];
        if (s.kind != macho::Section::ThreadVariables) continue;
        if (high <= low) return problem("%s: its thread-local variables have no contents", last_part(m.path));
        u32 index = g_local_images;
        if (index == LOCAL_IMAGES) return problem("%s: too many libraries have thread-local variables", last_part(m.path));
        g_local_image[index] = { reinterpret_cast<const void*>(low + m.slide), data > low ? data - low : 0, high - low, 1u << align };
        __atomic_store_n(&g_local_images, index + 1, __ATOMIC_RELEASE);
        for (u32 k = i; k < m.image.specials; ++k) {
            const macho::Special& v = m.image.special[k];
            if (v.kind != macho::Section::ThreadVariables) continue;
            if (!(macho::segment_of(m.image, v.address, v.bytes)->prot & macho::PROT_WRITE)) return problem("%s: its thread-local variables are damaged", last_part(m.path));
            for (u64 at = 0; at < v.bytes; at += 24) {
                u64* word = reinterpret_cast<u64*>(v.address + m.slide + at);
                if (word[2] >= high - low) return problem("%s: its thread-local variables are damaged", last_part(m.path));
                word[0] = reinterpret_cast<u64>(&mach_local_get);
                word[1] = index;
            }
        }
        return true;
    }
    return true;
}

inline Module* add_module(const char* path) {
    if (Module* m = loaded(path)) return m;
    if (g_modules == MODULES) {
        problem("%s: too many libraries", path);
        return nullptr;
    }
    Module* m = static_cast<Module*>(calloc(1, sizeof(Module)));
    if (!m) {
        problem("%s: there is not enough memory for it", path);
        return nullptr;
    }
    m->image = macho::Image{};
    strlcpy(m->path, path, PATH_MAX);
    if (!open_image(*m)) {
        free(m->commands);
        free(m);
        return nullptr;
    }
    m->global = true;
    g_module[g_modules++] = m;
    return m;
}

inline bool add_libraries(u32 first) {
    for (u32 n = first; n < g_modules; ++n) {
        Module& m = *g_module[n];
        for (u32 i = 0; i < m.image.dylibs; ++i) {
            const macho::Dylib& d = m.image.dylib[i];
            if (is_system_library(d.name)) {
                m.library[i] = &g_system;
                continue;
            }
            char path[PATH_MAX];
            if (!locate(d.name, &m, path)) {
                if (d.weak) continue;
                bool apple = strncmp(d.name, "/usr/lib/", 9) == 0 || strncmp(d.name, "/System/", 8) == 0;
                return problem(apple ? "%s needs %s, a part of macOS that Aphelion does not have" : "%s needs the library %s, which was not found (put it next to the program, or in the lib folder beside its own)", last_part(m.path), d.name);
            }
            m.library[i] = add_module(path);
            if (!m.library[i]) {
                if (d.weak) continue;
                return false;
            }
            if (m.library[i]->image.kind != macho::FILE_DYLIB) return problem("%s: not a library", path);
        }
    }
    return true;
}

inline void start_module(Module& m) {
    if (m.started) return;
    m.started = true;
    for (u32 i = 0; i < m.image.dylibs; ++i)
        if (m.library[i] && m.library[i] != &g_system) start_module(*m.library[i]);
    if (g_load_module) g_load_module(m);
    using Run = void (*)(i32, char**, char**, char**, void*);
    for (u32 i = 0; i < m.image.specials; ++i) {
        const macho::Special& s = m.image.special[i];
        u64 at = s.address + m.slide;
        if (s.kind == macho::Section::Initializers) {
            for (u64 k = 0; k < s.bytes; k += 8) {
                u64 run = *reinterpret_cast<u64*>(at + k);
                if (run) reinterpret_cast<Run>(run)(g_start.argc, g_start.argv, g_environ, g_start.apple, nullptr);
            }
        } else if (s.kind == macho::Section::InitializerOffsets) {
            for (u64 k = 0; k < s.bytes; k += 4) {
                u64 run = m.image.low + m.slide + *reinterpret_cast<u32*>(at + k);
                reinterpret_cast<Run>(run)(g_start.argc, g_start.argv, g_environ, g_start.apple, nullptr);
            }
        }
    }
}

inline void run_terminators() {
    for (u32 n = g_modules; n-- > 0;) {
        Module& m = *g_module[n];
        for (u32 i = 0; m.started && i < m.image.specials; ++i) {
            const macho::Special& s = m.image.special[i];
            if (s.kind != macho::Section::Terminators) continue;
            for (u64 k = 0; k < s.bytes; k += 8)
                if (u64 run = *reinterpret_cast<u64*>(s.address + m.slide + k)) reinterpret_cast<void (*)()>(run)();
        }
    }
}

inline Module* add(const char* path, const char* name) {
    u32 first = g_modules;
    char full[PATH_MAX];
    if (!path) {
        if (!locate(name, g_modules ? g_module[0] : nullptr, full)) {
            problem("%s: not found", name);
            return nullptr;
        }
        path = full;
    }
    Module* m = add_module(path);
    if (!m) return nullptr;
    bool ok = g_modules == first || add_libraries(first);
    for (u32 n = first; ok && n < g_modules; ++n) ok = fix_image(*g_module[n]) && set_up_locals(*g_module[n]);
    for (u32 n = first; ok && g_take_module && n < g_modules; ++n) g_take_module(*g_module[n]);
    for (u32 n = first; ok && n < g_modules; ++n) ok = protect_image(*g_module[n]);
    if (ok) return m;
    while (g_modules > first) {
        Module* gone = g_module[--g_modules];
        lx::call(lx::MUNMAP, gone->image.low + gone->slide, gone->image.span());
        free(gone->commands);
        free(gone);
        g_module[g_modules] = nullptr;
    }
    return nullptr;
}

}

namespace mach {

constexpr i32 RTLD_LOCAL = 4, RTLD_NOLOAD = 0x10;

inline void* dlopen(const char* name, i32 mode) {
    using namespace dyld;
    Turn turn;
    if (!name) return reinterpret_cast<void*>(-2);
    if (is_system_library(name)) return &g_system;
    if (mode & RTLD_NOLOAD) {
        char full[PATH_MAX];
        Module* m = locate(name, g_module[0], full) ? loaded(full) : nullptr;
        if (!m) problem("%s: not loaded", name);
        return m;
    }
    u32 before = g_modules;
    Module* m = add(nullptr, name);
    if (!m) return nullptr;
    if (g_modules > before && (mode & RTLD_LOCAL)) m->global = false;
    ++m->uses;
    start_module(*m);
    return m;
}
inline void* dlsym(void* handle, const char* name) {
    using namespace dyld;
    Turn turn;
    char full[PATH_MAX];
    if (snprintf(full, sizeof(full), "_%s", name) >= static_cast<i32>(sizeof(full))) return nullptr;
    i64 which = reinterpret_cast<i64>(handle);
    Found f;
    if (which == -1 || which == -2 || which == -3) f = search_everywhere(full);
    else if (which == -5) f = search_module(g_module[0], full, 8);
    else if (handle) f = search_module(static_cast<Module*>(handle), full, 8);
    if (!f.found) problem("%s: symbol not found", name);
    return const_cast<void*>(f.address);
}
inline char* dlerror() {
    if (!dyld::g_problem_new) return nullptr;
    dyld::g_problem_new = false;
    return dyld::g_problem;
}
inline i32 dlclose(void* handle) {
    if (handle) return 0;
    dyld::problem("invalid handle");
    return -1;
}
struct SymbolInfo {
    const char* file;
    void* base;
    const char* name;
    void* address;
};
inline i32 dladdr(const void* at, SymbolInfo* out) {
    dyld::Turn turn;
    for (u32 i = 0; i < dyld::g_modules; ++i) {
        const dyld::Module& m = *dyld::g_module[i];
        u64 base = m.image.low + m.slide;
        if (lx::at(at) < base || lx::at(at) - base >= m.image.span()) continue;
        *out = { m.path, reinterpret_cast<void*>(base), nullptr, nullptr };
        return 1;
    }
    return 0;
}
inline u32 dyld_image_count() { return dyld::g_modules; }
inline const char* dyld_get_image_name(u32 i) { return i < dyld::g_modules ? dyld::g_module[i]->path : nullptr; }
inline const void* dyld_get_image_header(u32 i) { return i < dyld::g_modules ? reinterpret_cast<const void*>(dyld::g_module[i]->image.low + dyld::g_module[i]->slide) : nullptr; }
inline i64 dyld_get_image_slide(u32 i) { return i < dyld::g_modules ? static_cast<i64>(dyld::g_module[i]->slide) : 0; }
inline i32 ns_get_executable_path(char* to, u32* room) {
    u32 need = static_cast<u32>(strlen(dyld::g_module[0]->path)) + 1;
    bool fits = *room >= need;
    if (fits) memcpy(to, dyld::g_module[0]->path, need);
    *room = need;
    return fits ? 0 : -1;
}

}
