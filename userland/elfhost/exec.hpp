#pragma once
#include <cosmos/elf.hpp>
#include <cosmos/macho.hpp>
#include <cosmos/startup.hpp>
#include "io.hpp"
#include "signals.hpp"
#include "timers.hpp"

namespace lx::exec {

constexpr u64 STACK_BYTES = 8ull << 20;
constexpr u64 STACK_TOP = mem::HIGHEST - PAGE;
constexpr u64 NARROW_STACK_TOP = mem::NARROW_HIGHEST - PAGE;
constexpr u64 PROGRAM_AT = 0x0000555555554000ull;
constexpr u64 NARROW_PROGRAM_AT = 0x56555000ull;
constexpr u32 SCRIPT_LINE = 256;
constexpr u32 SCRIPT_DEPTH = 4;
constexpr u32 SCRIPT_ARGS = SCRIPT_DEPTH * 2;
constexpr u32 MAX_STRINGS = 16384;
constexpr u64 MAX_STRING = 128 * 1024;
constexpr u64 MAX_WORDS = 1024 * 1024;

struct Loaded {
    u64 bias;
    u64 entry;
    u64 headers;
    u32 header_count;
    u64 end;
    char interpreter[elf::MAX_INTERPRETER];
};

struct Words {
    u64 at;
    u64 bytes;
    u32 argc;
    u32 envc;
};

struct Source {
    u64 handle;
    const u8* memory;
    u64 bytes;
};

inline bool read_exactly(const Source& from, u64 offset, void* to, u64 bytes) {
    if (from.memory) {
        if (offset > from.bytes || bytes > from.bytes - offset) return false;
        __builtin_memcpy(to, from.memory + offset, bytes);
        return true;
    }
    u64 handle = from.handle;
    u8* at = static_cast<u8*>(to);
    while (bytes) {
        i64 n = os::file_read(handle, offset, at, least(bytes, fileabi::MAX_IO));
        if (n <= 0) return false;
        at += n;
        offset += static_cast<u64>(n);
        bytes -= static_cast<u64>(n);
    }
    return true;
}

inline i64 source_of(u64 handle, Source* out, const char** why) {
    fileabi::Stat st{};
    if (os::file_stat(handle, &st) != 0 || st.kind != fileabi::KIND_FILE) {
        *why = "not a file";
        return EACCES;
    }
    *out = { handle, nullptr, st.size };
    return 0;
}

inline bool made_for_macos(const Source& from) {
    u8 head[8] = {};
    u64 have = least(from.bytes, sizeof(head));
    return read_exactly(from, 0, head, have) && macho::looks_like(head, have);
}

inline i64 inspect(const Source& from, elf::Image* image, const char** why) {
    static u8 table[elf::MAX_TABLE_BYTES];
    u8 head[elf::HEADER_BYTES] = {};
    u64 have = least(from.bytes, sizeof(head));
    if (!read_exactly(from, 0, head, have)) {
        *why = "the file could not be read";
        return EIO;
    }
    elf::Header h = elf::parse_header(head, have, from.bytes);
    if (h.status == elf::Status::Ok && !read_exactly(from, h.table, table, elf::table_bytes(h))) {
        *why = "the file could not be read";
        return EIO;
    }
    *image = elf::parse_segments(h, table, from.bytes);
    *why = elf::status_text(image->status);
    return image->status == elf::Status::Ok ? 0 : ENOEXEC;
}

inline i64 place_segment(const Source& from, const elf::Segment& s, u64 bias) {
    u64 first = bias + s.first_page();
    u64 bytes = s.end_page() - s.first_page();
    i64 at = mem::map(first, bytes, PROT_READ | PROT_WRITE, mem::Where::Exactly, true);
    if (at < 0) return at;
    u64 to = bias + s.address;
    if (s.file_bytes) {
        if (!mem::writable(to, s.file_bytes)) return ENOMEM;
        if (!read_exactly(from, s.offset, reinterpret_cast<void*>(to), s.file_bytes)) return EIO;
    }
    return s.prot == (PROT_READ | PROT_WRITE) ? 0 : mem::protect(first, bytes, s.prot);
}

inline i64 load(const Source& from, bool loader, Loaded* out, const char** why) {
    elf::Image image;
    i64 e = inspect(from, &image, why);
    if (e) return e;
    if (loader && image.narrow != mem::g.narrow) {
        *why = "its loader is for programs of the other word size";
        return ENOEXEC;
    }
    mem::g.narrow = image.narrow;
    const u64 preferred = loader ? 0 : image.narrow ? NARROW_PROGRAM_AT : PROGRAM_AT;
    *out = Loaded{};
    if (image.interpreter_bytes) {
        if (!read_exactly(from, image.interpreter_offset, out->interpreter, image.interpreter_bytes) || !elf::interpreter_ok(out->interpreter, image.interpreter_bytes)) {
            *why = elf::status_text(elf::Status::BadInterpreter);
            return ENOEXEC;
        }
    }
    *why = "there is not enough memory for it";
    if (!image.fixed) {
        i64 at = mem::map(preferred, image.span(), 0, mem::Where::Anywhere, true);
        if (at < 0) return at;
        out->bias = static_cast<u64>(at) - image.low;
    }
    for (u32 i = 0; i < image.segments; ++i) {
        e = place_segment(from, image.segment[i], out->bias);
        if (e == EIO) *why = "the file could not be read";
        if (e) return e;
    }
    out->entry = out->bias + image.entry;
    out->headers = image.headers_at ? out->bias + image.headers_at : 0;
    out->header_count = image.header_count;
    out->end = out->bias + image.high;
    return 0;
}

struct Stack {
    u64 low;
    u64 at;

    bool room(u64 bytes) { return at - low > bytes && mem::writable(at - bytes, bytes); }
    u64 push(const void* data, u64 bytes) {
        if (!room(bytes)) return 0;
        at -= bytes;
        __builtin_memcpy(reinterpret_cast<void*>(at), data, bytes);
        return at;
    }
    u64 push_text(const char* text) { return push(text, text_length(text) + 1); }
};

inline u32 processor_features() {
    u32 a = 1, b, c = 0, d;
    asm volatile("cpuid" : "+a"(a), "=b"(b), "+c"(c), "=d"(d));
    return d;
}

template <typename Word>
bool put_pointers(Stack& s, const Words& words, u64 text) {
    const u64 bytes = (static_cast<u64>(words.argc) + words.envc + 2) * sizeof(Word);
    if (!s.room(bytes)) return false;
    s.at -= bytes;
    Word* to = reinterpret_cast<Word*>(s.at);
    const char* from = reinterpret_cast<const char*>(text);
    const u32 count[2] = { words.argc, words.envc };
    for (u32 n : count) {
        for (u32 i = 0; i < n; ++i) {
            *to++ = static_cast<Word>(reinterpret_cast<u64>(from));
            while (*from++) {}
        }
        *to++ = 0;
    }
    return true;
}

template <typename Word>
bool build_stack_of(const Loaded& program, u64 loader_base, const char* name, const Words& words, u64* top, u64 highest) {
    constexpr bool NARROW = sizeof(Word) == 4;
    if (mem::map(highest - STACK_BYTES, STACK_BYTES, PROT_READ | PROT_WRITE, mem::Where::Exactly, true) < 0) return false;
    Stack s{ highest - STACK_BYTES, highest - 16 };
    u64 named = s.push_text(name);
    u64 platform = s.push_text(NARROW ? "i686" : "x86_64");
    u64 random[2];
    if (!io::random_bytes(random, sizeof(random))) {
        random[0] = os::clock_ns() * 0x9E3779B97F4A7C15ull;
        random[1] = (random[0] ^ (random[0] >> 29)) * 0xBF58476D1CE4E5B9ull;
    }
    u64 seed = s.push(random, sizeof(random));
    u64 text = words.bytes ? s.push(reinterpret_cast<const void*>(words.at), words.bytes) : s.at;
    if (!named || !platform || !seed || !text) return false;
    const u64 wanted[][2] = {
        { AUX_PHDR, program.headers }, { AUX_PHENT, NARROW ? elf::NARROW_PHENT_BYTES : elf::PHENT_BYTES }, { AUX_PHNUM, program.header_count }, { AUX_PAGESZ, PAGE }, { AUX_BASE, loader_base },
        { AUX_FLAGS, 0 }, { AUX_ENTRY, program.entry }, { AUX_UID, USER_ID }, { AUX_EUID, USER_ID }, { AUX_GID, USER_ID }, { AUX_EGID, USER_ID },
        { AUX_SECURE, 0 }, { AUX_RANDOM, seed }, { AUX_EXECFN, named }, { AUX_PLATFORM, platform }, { AUX_HWCAP, processor_features() },
        { AUX_CLKTCK, 100 }, { AUX_MINSIGSTKSZ, NARROW ? sig::narrow_frame_bytes() : sig::frame_bytes() + sig::RED_ZONE }, { 0, 0 },
    };
    constexpr u32 PAIRS = sizeof(wanted) / sizeof(wanted[0]);
    Word auxiliary[PAIRS][2];
    for (u32 i = 0; i < PAIRS; ++i)
        for (u32 k = 0; k < 2; ++k) auxiliary[i][k] = static_cast<Word>(wanted[i][k]);
    const u64 bytes = sizeof(auxiliary) + (static_cast<u64>(words.argc) + words.envc + 3) * sizeof(Word);
    s.at = ((s.at - bytes) & ~15ull) + bytes;
    const Word count = words.argc;
    if (!s.push(auxiliary, sizeof(auxiliary)) || !put_pointers<Word>(s, words, text) || !s.push(&count, sizeof(count))) return false;
    *top = s.at;
    return true;
}

inline bool build_stack(const Loaded& program, u64 loader_base, const char* name, const Words& words, u64* top, u64 highest = 0) {
    if (mem::g.narrow) return build_stack_of<u32>(program, loader_base, name, words, top, highest ? highest : NARROW_STACK_TOP);
    return build_stack_of<u64>(program, loader_base, name, words, top, highest ? highest : STACK_TOP);
}

struct Plan {
    u64 program;
    u64 loader;
    u64 text;
    Words words;
    Path path;
};

inline constinit Lock g_lock{};
inline Plan g_plan;
inline char g_script[SCRIPT_DEPTH][SCRIPT_LINE];
inline char g_named[PATH_CAP + 1];

inline void close_plan(Plan* plan) {
    if (plan->words.at) os::memory_unmap(plan->words.at, page_up(plan->words.bytes) / PAGE);
    const u64 open[] = { plan->program, plan->loader, plan->text };
    for (u64 h : open)
        if (h) os::handle_close(h);
    *plan = Plan{};
}

inline i64 make_words(Plan* plan, u64 bytes) {
    if (bytes == 0 || bytes > MAX_WORDS) return E2BIG;
    const u64 pages = page_up(bytes) / PAGE;
    if (os::object_create(pages, &plan->text) != 0) return ENOMEM;
    const i64 at = os::object_map(plan->text, 0, 0, pages, PROT_READ | PROT_WRITE);
    if (at <= 0) return ENOMEM;
    plan->words = Words{ static_cast<u64>(at), bytes, 0, 0 };
    return 0;
}

struct Front {
    const char* word[SCRIPT_ARGS + 1];
    u32 count;
};

struct Gatherer {
    Words* to;
    u64 bytes;

    i64 add(const char* text, u64 length) {
        if (to) {
            if (bytes + length + 1 > to->bytes) return E2BIG;
            __builtin_memcpy(reinterpret_cast<void*>(to->at + bytes), text, length);
            reinterpret_cast<char*>(to->at + bytes)[length] = 0;
        }
        bytes += length + 1;
        return bytes > MAX_WORDS ? E2BIG : 0;
    }

    i64 list(u64 at, u32 skip, u32* count) {
        for (; at; at += mem::word_bytes()) {
            u64 text = 0;
            if (!mem::get_word(at, &text)) return EFAULT;
            if (text == 0) return 0;
            if (skip) {
                --skip;
                continue;
            }
            const i64 n = mem::text_bytes(text, MAX_STRING);
            if (n < 0) return n;
            if (++*count > MAX_STRINGS) return E2BIG;
            const i64 e = add(reinterpret_cast<const char*>(text), static_cast<u64>(n));
            if (e) return e;
        }
        return 0;
    }

    i64 all(const Front& front, u64 argv, u64 env, u32* argc, u32* envc) {
        *argc = *envc = 0;
        i64 e = 0;
        for (u32 i = 0; i < front.count && e == 0; ++i, ++*argc) e = add(front.word[i], text_length(front.word[i]));
        if (e == 0) e = list(argv, front.count ? 1 : 0, argc);
        if (e == 0 && *argc == 0) {
            e = add("", 0);
            *argc = 1;
        }
        return e ? e : list(env, 0, envc);
    }
};

inline i64 gather(Plan* plan, const Front& front, u64 argv, u64 env) {
    u32 argc = 0, envc = 0;
    Gatherer measure{ nullptr, 0 };
    i64 e = measure.all(front, argv, env, &argc, &envc);
    if (e == 0) e = make_words(plan, measure.bytes);
    if (e) return e;
    Gatherer fill{ &plan->words, 0 };
    e = fill.all(front, argv, env, &plan->words.argc, &plan->words.envc);
    return e ? e : fill.bytes == measure.bytes ? 0 : EFAULT;
}

inline i64 open_program(const Path& path, u64* handle, bool narrow = mem::g.narrow) {
    fs::Place place;
    Info info;
    i64 e = fs::look(path, &place, &info, narrow);
    if (e) return e;
    if (info.kind != Kind::Regular) return EACCES;
    {
        Guard guard(fs::g_files_lock);
        if (fs::writer_of(info.identity)) return ETXTBSY;
    }
    return fs::open_native(place, RIGHT_READ | (place.library ? RIGHT_DELEGATE : fs::g_delegate), handle);
}

inline i64 load_file(u64 handle, bool loader, Loaded* out, const char** why) {
    Source from{};
    i64 e = source_of(handle, &from, why);
    return e ? e : load(from, loader, out, why);
}

inline bool script_parts(char* line, u32 have, const char** program, const char** argument) {
    if (have < 3 || line[0] != '#' || line[1] != '!') return false;
    u32 end = 2;
    while (end < have && line[end] != '\n') ++end;
    if (end == SCRIPT_LINE) return false;
    line[end] = 0;
    while (end > 2 && (line[end - 1] == ' ' || line[end - 1] == '\t' || line[end - 1] == '\r')) line[--end] = 0;
    char* at = line + 2;
    while (*at == ' ' || *at == '\t') ++at;
    if (!*at) return false;
    *program = at;
    while (*at && *at != ' ' && *at != '\t') ++at;
    *argument = nullptr;
    if (!*at) return true;
    *at++ = 0;
    while (*at == ' ' || *at == '\t') ++at;
    if (*at) *argument = at;
    return true;
}

inline i64 open_loader(Process& p, const char* name, bool narrow, u64* handle) {
    Path path;
    i64 e = fs::resolve(p, AT_FDCWD, name, &path);
    return e ? e : open_program(path, handle, narrow);
}

inline i64 find_program(Process& p, Plan* plan, const char* called, Front* front) {
    front->count = 0;
    for (u32 depth = 0;; ++depth) {
        i64 e = open_program(plan->path, &plan->program);
        if (e) return e;
        elf::Image image;
        const char* why;
        Source from{};
        e = source_of(plan->program, &from, &why);
        if (e == 0 && made_for_macos(from)) return 0;
        if (e == 0) e = inspect(from, &image, &why);
        if (e == 0) {
            if (!image.interpreter_bytes) return 0;
            char name[elf::MAX_INTERPRETER];
            if (!read_exactly(from, image.interpreter_offset, name, image.interpreter_bytes) || !elf::interpreter_ok(name, image.interpreter_bytes)) return ENOEXEC;
            return open_loader(p, name, image.narrow, &plan->loader);
        }
        char* line = depth < SCRIPT_DEPTH ? g_script[depth] : nullptr;
        const char* program = nullptr;
        const char* argument = nullptr;
        bool script = false;
        if (line && from.handle) {
            u32 have = static_cast<u32>(least(from.bytes, SCRIPT_LINE));
            __builtin_memset(line, 0, SCRIPT_LINE);
            script = read_exactly(from, 0, line, have) && script_parts(line, have, &program, &argument);
        }
        os::handle_close(plan->program);
        plan->program = 0;
        if (!script) return depth >= SCRIPT_DEPTH ? ELOOP : e;
        if (front->count == 0) {
            if (!called) {
                g_named[0] = '/';
                __builtin_memcpy(g_named + 1, plan->path.text, plan->path.length + 1);
                called = g_named;
            }
            front->word[front->count++] = called;
        }
        const u32 extra = argument ? 2 : 1;
        for (u32 i = front->count; i-- > 0;) front->word[i + extra] = front->word[i];
        front->word[0] = program;
        if (argument) front->word[1] = argument;
        front->count += extra;
        e = fs::resolve(p, AT_FDCWD, program, &plan->path);
        if (e) return e;
        fs::follow(&plan->path);
    }
}

inline i64 prepare(Process& p, const Path& path, const char* called, u64 argv, u64 env, Plan* plan) {
    *plan = Plan{};
    plan->path = path;
    Front front;
    i64 e = find_program(p, plan, called, &front);
    if (e == 0) e = gather(plan, front, argv, env);
    if (e) close_plan(plan);
    return e;
}

inline const u8* g_macos_loader = nullptr;
inline u64 g_macos_loader_bytes = 0;

inline i64 begin_program(Process& p, Thread& t, Plan* plan, const char** why) {
    Loaded program{}, loader{};
    Source from{};
    i64 e = source_of(plan->program, &from, why);
    if (e) return e;
    if (made_for_macos(from)) from = { 0, g_macos_loader, g_macos_loader_bytes };
    e = load(from, false, &program, why);
    if (e) return e;
    if (program.interpreter[0]) {
        if (!plan->loader && open_loader(p, program.interpreter, mem::g.narrow, &plan->loader) != 0) {
            *why = "its loader is not here (put the loader and its libraries next to the program)";
            return ENOENT;
        }
        e = load_file(plan->loader, true, &loader, why);
        if (e) return e;
        if (loader.interpreter[0]) {
            *why = "its loader asks for another loader";
            return ENOEXEC;
        }
    }
    *why = "there is no room for its heap";
    if (!mem::start_heap(program.end)) return ENOMEM;
    fs::g_program = plan->path;
    char shown[PATH_CAP + 1];
    char* end = sig::put_text(shown, "/");
    *sig::put_text(end, fs::g_program.text) = 0;
    u64 top = 0;
    *why = "its arguments do not fit";
    if (!build_stack(program, loader.bias, shown, plan->words, &top)) return ENOMEM;
    const Path path = plan->path;
    close_plan(plan);
    plan->path = path;

    t.process = &p;
    t.alternate = AltStack{};
    t.alternate.flags = SS_DISABLE;
    t.fs = t.gs = t.clear_tid = t.robust = 0;
    os::set_fs(0);
    os::set_gs(0);
    if (mem::g.narrow) os::set_narrow(0);
    const char* short_name = fs::g_program.text;
    for (const char* at = short_name; *at; ++at)
        if (*at == '/') short_name = at + 1;
    __builtin_memset(t.name, 0, sizeof(t.name));
    for (u32 i = 0; i + 1 < sizeof(t.name) && short_name[i]; ++i) t.name[i] = short_name[i];
    t.record = trapabi::Record{};
    t.record.rip = loader.entry ? loader.entry : program.entry;
    t.record.rsp = top;
    t.record.rflags = trapabi::FLAGS_FORCED;
    t.record.code = mem::g.narrow ? userabi::SELECTOR_USER_CODE32 : userabi::SELECTOR_USER_CODE;
    const u16 x87 = 0x37F;
    const u32 sse = 0x1F80;
    __builtin_memset(t.start_floating, 0, sizeof(t.start_floating));
    __builtin_memset(t.start_upper, 0, sizeof(t.start_upper));
    __builtin_memcpy(t.start_floating, &x87, sizeof(x87));
    __builtin_memcpy(t.start_floating + 24, &sse, sizeof(sse));
    return 0;
}

inline void complain(const Plan& plan, const char* why) {
    char line[PATH_CAP + 160];
    char* at = sig::put_text(line, "[elfhost] /");
    at = sig::put_text(at, plan.path.text);
    at = sig::put_text(at, ": ");
    at = sig::put_text(at, why);
    *at++ = '\n';
    os::console(line, static_cast<u64>(at - line));
}

inline void leave_old_program(Process& p) {
    for (u32 i = 0; i < MAX_FDS; ++i)
        if (p.fd[i].open && p.fd[i].close_on_exec) (void)fs::close_fd(p, i);
    Guard guard(p.lock);
    for (Action& a : p.action) a = a.handler == SIG_IGN ? Action{ SIG_IGN, 0, 0, 0 } : Action{};
}

inline void replace(Thread& t, Plan* plan) {
    Process& p = task::g_process;
    task::stop_others(t);
    leave_old_program(p);
    timers::forget(false);
    t.tid = p.pid;
    const char* why = "its memory could not be cleared";
    if (!mem::reset() || begin_program(p, t, plan, &why) != 0) {
        complain(*plan, why);
        task::leave_process(SIGNAL_STATUS + SIGKILL);
    }
    __builtin_memcpy(t.floating, t.start_floating, FLOATING_BYTES);
    wear_upper(t.start_upper);
}

}
