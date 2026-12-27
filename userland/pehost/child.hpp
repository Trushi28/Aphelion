#pragma once
#include "io.hpp"
#include "mapping.hpp"
#include "threads.hpp"

namespace pehost {

constexpr u32 ERROR_BAD_EXE_FORMAT = 193;
constexpr u32 ERROR_FILENAME_EXCED_RANGE = 206;
constexpr u32 STATUS_CONTROL_C_EXIT = 0xC000013Au;
constexpr u32 CREATE_NEW_PROCESS_GROUP = 0x200;
constexpr u32 CREATE_UNICODE_ENVIRONMENT = 0x400;
constexpr u32 CREATE_REFUSED = 0x1 | 0x2 | CREATE_SUSPENDED | 0x00080000u;
constexpr u32 STARTF_USESTDHANDLES = 0x100;
constexpr u32 CTRL_BREAK_EVENT = 1;

struct StartupInfo {
    u32 size;
    uptr reserved;
    uptr desktop;
    uptr title;
    u32 geometry[7];
    u32 flags;
    u16 show;
    u16 reserved_bytes;
    uptr reserved_data;
    uptr standard[3];
};

static_assert(sizeof(void*) == 4 || (sizeof(StartupInfo) == 104 && __builtin_offsetof(StartupInfo, flags) == 60 && __builtin_offsetof(StartupInfo, standard) == 80));
static_assert(sizeof(void*) == 8 || (sizeof(StartupInfo) == 68 && __builtin_offsetof(StartupInfo, flags) == 44 && __builtin_offsetof(StartupInfo, standard) == 56));

struct ProcessInformation {
    uptr process;
    uptr thread;
    u32 process_id;
    u32 thread_id;
};

namespace child {

struct Program {
    fsys::Resolved at;
    u32 error;
};

inline bool open_program(const fsys::Resolved& r, i64* handle, u64* size) {
    if (r.length == 0) return false;
    if (r.program) {
        *handle = detail::open_for_read(r.rel, size);
        return *handle >= 0;
    }
    if (!fsys::enabled()) return false;
    FsInfo info{};
    *handle = g_runtime->fs_open(r.rel, FS_WANT_READ, &info);
    if (*handle < 0) return false;
    *size = info.size;
    if (info.kind == FS_FILE) return true;
    g_runtime->fs_close(*handle);
    return false;
}

inline void close_program(const fsys::Resolved& r, i64 handle) {
    if (r.program) g_runtime->file_close(handle);
    else g_runtime->fs_close(handle);
}

inline bool present(const char* name, fsys::Resolved* out) {
    if (fsys::resolve(name, out) != 0) return false;
    i64 handle = -1;
    u64 size = 0;
    if (!open_program(*out, &handle, &size)) return false;
    close_program(*out, handle);
    return true;
}

inline bool is_program(const fsys::Resolved& r) {
    i64 handle = -1;
    u64 size = 0;
    if (!open_program(r, &handle, &size)) return false;
    char magic[2] = {};
    i64 got = r.program ? g_runtime->file_read(handle, 0, magic, 2) : g_runtime->fs_read(handle, 0, magic, 2);
    close_program(r, handle);
    return got == 2 && magic[0] == 'M' && magic[1] == 'Z';
}

struct Text {
    char data[fsys::TEXT_MAX + 1];
    u32 length = 0;
    bool whole = true;

    void add(const char* s, u32 n) {
        for (u32 i = 0; i < n; ++i) {
            if (length + 1 >= sizeof(data)) {
                whole = false;
                break;
            }
            data[length++] = s[i];
        }
        data[length] = 0;
    }
    void add(const char* s) { add(s, detail::text_length(s)); }
};

struct Shape {
    bool has_directory;
    bool has_extension;
};

inline Shape shape_of(const char* name, u32 length) {
    Shape s{ false, false };
    for (u32 i = 0; i < length; ++i) {
        if (fsys::is_separator(name[i]) || name[i] == ':') s = Shape{ true, false };
        else if (name[i] == '.') s.has_extension = true;
    }
    return s;
}

inline bool try_in(const char* directory, u32 directory_length, const char* name, u32 length, const Shape& shape, fsys::Resolved* out) {
    for (u32 pass = shape.has_extension ? 1 : 0; pass < 2; ++pass) {
        Text t;
        t.add(directory, directory_length);
        if (directory_length && !fsys::is_separator(directory[directory_length - 1])) t.add("\\");
        t.add(name, length);
        if (pass == 0) t.add(".exe");
        if (t.whole && present(t.data, out)) return true;
    }
    return false;
}

inline bool search(const char* name, u32 length, fsys::Resolved* out) {
    if (length == 0) return false;
    Shape shape = shape_of(name, length);
    if (shape.has_directory) return try_in("", 0, name, length, shape, out);
    if (try_in("A:\\", 3, name, length, shape, out) || try_in("", 0, name, length, shape, out)) return true;
    const EnvVar* path = win32::env_find("PATH");
    for (const char* at = path ? path->value() : ""; *at;) {
        u32 n = 0;
        while (at[n] && at[n] != ';') ++n;
        if (n && try_in(at, n, name, length, shape, out)) return true;
        at += n;
        if (*at) ++at;
    }
    return false;
}

inline u32 find_from_line(const char* line, fsys::Resolved* out) {
    while (cmdline::blank(*line)) ++line;
    if (*line == '"') {
        ++line;
        u32 n = 0;
        while (line[n] && line[n] != '"') ++n;
        return search(line, n, out) ? 0 : ERROR_FILE_NOT_FOUND;
    }
    for (u32 n = 0;; ++n) {
        if (line[n] != 0 && !cmdline::blank(line[n])) continue;
        if (search(line, n, out)) return 0;
        if (line[n] == 0 || n > fsys::TEXT_MAX) return ERROR_FILE_NOT_FOUND;
    }
}

struct Environment {
    const char** list = nullptr;
    char* text = nullptr;
    u32 count = 0;

    Environment() = default;
    Environment(const Environment&) = delete;
    Environment& operator=(const Environment&) = delete;
    ~Environment() {
        if (list) g_world.heap.free(list);
        if (text) g_world.heap.free(text);
    }

    bool room() {
        list = static_cast<const char**>(g_world.heap.alloc((static_cast<u64>(count) + 1) * sizeof(char*)));
        count = 0;
        return list != nullptr;
    }
    void add(const char* entry) {
        if (entry[0] != '=') list[count++] = entry;
    }

    bool own() {
        for (const EnvVar& e : g_extra.env) count += e.used() ? 1 : 0;
        if (!room()) return false;
        for (const EnvVar& e : g_extra.env)
            if (e.used()) add(e.text);
        return true;
    }

    bool narrow(const char* block) {
        for (const char* at = block; *at; at += detail::text_length(at) + 1) ++count;
        if (!room()) return false;
        for (const char* at = block; *at; at += detail::text_length(at) + 1) add(at);
        return true;
    }

    bool wide(const u16* block) {
        u64 units = 0;
        while (block[units] || block[units + 1]) ++units;
        units += block[0] ? 1 : 0;
        i64 bytes = codec::utf16_to_utf8(block, units, nullptr, 0, false);
        text = static_cast<char*>(g_world.heap.alloc(static_cast<u64>(bytes) + 2));
        if (!text) return false;
        codec::utf16_to_utf8(block, units, reinterpret_cast<u8*>(text), static_cast<u64>(bytes), false);
        text[bytes] = text[bytes + 1] = 0;
        return narrow(text);
    }
};

inline u32 begin(const char* application, const char* line, u32 flags, const void* environment, const char* directory, const StartupInfo* info, ProcessInformation* out) {
    if (!g_runtime->child_start || !g_runtime->child_status || !g_runtime->child_kill || !g_runtime->standard_copy || !g_runtime->handle_copy) return ERROR_NOT_SUPPORTED;
    if (!info || !out || (!application && (!line || !line[0]))) return ERROR_INVALID_PARAMETER;
    if (flags & CREATE_REFUSED) return ERROR_NOT_SUPPORTED;
    if (line && detail::text_length(line) >= MAX_COMMAND_LINE) return ERROR_FILENAME_EXCED_RANGE;
    fsys::Resolved program;
    if (application) {
        u32 e = fsys::resolve(application, &program);
        if (e) return e;
        if (!present(application, &program)) return program.program || !fsys::enabled() ? ERROR_FILE_NOT_FOUND : fsys::missing_error(program);
    } else {
        u32 e = find_from_line(line, &program);
        if (e) return e;
    }
    if (!is_program(program)) return ERROR_BAD_EXE_FORMAT;
    fsys::Resolved place{};
    const char* start_at = fsys::enabled() ? g_world.cwd : nullptr;
    if (directory) {
        FsInfo found{};
        if (fsys::resolve(directory, &place) != 0 || place.program || !fsys::enabled() || !fsys::stat_path(place, &found) || found.kind != FS_DIRECTORY) return fsys::E_DIRECTORY;
        start_at = place.rel;
    }
    Environment list;
    bool listed = !environment ? list.own() : (flags & CREATE_UNICODE_ENVIRONMENT) ? list.wide(static_cast<const u16*>(environment)) : list.narrow(static_cast<const char*>(environment));
    if (!listed || !io::start()) return ERROR_NOT_ENOUGH_MEMORY;

    io::Child* c = nullptr;
    for (io::Child& candidate : io::g_state.children) {
        if (candidate.used) continue;
        c = &candidate;
        break;
    }
    if (!c) return ERROR_NOT_ENOUGH_MEMORY;
    u32 index = static_cast<u32>(c - io::g_state.children);
    u64 process = io::new_handle(sync::OBJ_PROCESS, index, false);
    u64 thread = process ? io::new_handle(sync::OBJ_CHILD_THREAD, index, false) : 0;
    if (!thread) {
        if (process) objects::close(process);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    ChildStart start{};
    start.program = program.rel;
    start.from_program_directory = program.program;
    start.name = program.rel;
    for (const char* p = program.rel; *p; ++p)
        if (*p == '/') start.name = p + 1;
    start.command_line = line ? line : application;
    start.environment = list.list;
    start.environment_count = list.count;
    start.directory = start_at;
    for (u32 i = 0; i < 3; ++i) io::copy_standard((info->flags & STARTF_USESTDHANDLES) ? info->standard[i] : g_world.standard[i], i != 0, &start.standard[i]);
    start.ignore_interrupts = console::ignores_interrupts() || (flags & CREATE_NEW_PROCESS_GROUP) != 0;
    u64 handle = 0;
    i64 r = g_runtime->child_start(start, &handle);
    if (r != 0) {
        objects::close(thread);
        objects::close(process);
        return r == FS_NOT_FOUND ? ERROR_FILE_NOT_FOUND : r == FS_DENIED ? ERROR_ACCESS_DENIED : r == CHILD_TOO_MUCH_TEXT ? ERROR_FILENAME_EXCED_RANGE : ERROR_NOT_ENOUGH_MEMORY;
    }
    u32 id = 0x1000 + 8 * ++io::g_state.next_child;
    *c = io::Child{ true, true, false, (flags & CREATE_NEW_PROCESS_GROUP) != 0, 2, STILL_ACTIVE, id, handle };
    io::recount();
    io::kick();
    *out = ProcessInformation{ static_cast<uptr>(process), static_cast<uptr>(thread), id, id + 4 };
    return 0;
}

inline io::Child* child_of(u64 handle) {
    sync::Object* o = objects::resolve(handle);
    return o && o->kind == sync::OBJ_PROCESS ? &io::g_state.children[o->count] : nullptr;
}

inline bool end(io::Child& c, u32 code) {
    if (!c.running || c.killed) return false;
    if (g_runtime->child_kill(c.handle) != 0) return false;
    c.killed = true;
    c.code = code;
    return true;
}

}

namespace win32 {

PEHOST_WINAPI inline i32 CreateProcessA(const char* application, char* line, void*, void*, i32, u32 flags, const void* environment, const char* directory, const StartupInfo* info, ProcessInformation* out) {
    sync::Host guard;
    u32 e = child::begin(application, line, flags, environment, directory, info, out);
    return e ? io::failed(e) : 1;
}

PEHOST_WINAPI inline i32 CreateProcessW(const u16* application, u16* line, void* process, void* thread, i32 inherit, u32 flags, const void* environment, const u16* directory, const StartupInfo* info, ProcessInformation* out) {
    sync::Host guard;
    HeapText a;
    HeapText l;
    HeapText d;
    u32 e = application ? a.take(application, MAX_COMMAND_LINE) : 0;
    if (!e && line) e = l.take(line, MAX_COMMAND_LINE);
    if (!e && directory) e = d.take(directory, MAX_COMMAND_LINE);
    if (e) return io::failed(e);
    return CreateProcessA(a.text, l.text, process, thread, inherit, flags, environment, d.text, info, out);
}

PEHOST_WINAPI inline i32 GetExitCodeProcess(uptr handle, u32* code) {
    sync::Host guard;
    if (!code) return io::failed(ERROR_INVALID_PARAMETER);
    if (handle == CURRENT_PROCESS) {
        *code = STILL_ACTIVE;
        return 1;
    }
    io::Child* c = child::child_of(handle);
    if (!c) return io::failed(ERROR_INVALID_HANDLE);
    *code = c->running ? STILL_ACTIVE : c->code;
    return 1;
}

PEHOST_WINAPI inline u32 GetProcessId(uptr handle) {
    if (handle == CURRENT_PROCESS) return GetCurrentProcessId();
    sync::Host guard;
    io::Child* c = child::child_of(handle);
    return c ? c->id : static_cast<u32>(io::failed(ERROR_INVALID_HANDLE));
}

PEHOST_WINAPI inline i32 TerminateProcess(uptr process, u32 code) {
    if (process == CURRENT_PROCESS) {
        mapping::flush_all();
        g_runtime->exit_process(code);
        for (;;) asm volatile("ud2");
    }
    sync::Host guard;
    io::Child* c = child::child_of(process);
    if (!c) return io::failed(ERROR_INVALID_HANDLE);
    return child::end(*c, code) ? 1 : io::failed(ERROR_ACCESS_DENIED);
}

PEHOST_WINAPI inline i32 GenerateConsoleCtrlEvent(u32 event, u32 group) {
    if (event == 0 && group == 0 && console::interrupt_everyone()) return 1;
    sync::Host guard;
    if (event == CTRL_BREAK_EVENT && group != 0) {
        for (io::Child& c : io::g_state.children) {
            if (!c.used || !c.group || c.id != group) continue;
            if (c.running) child::end(c, STATUS_CONTROL_C_EXIT);
            return 1;
        }
    }
    return io::failed(group ? ERROR_INVALID_PARAMETER : ERROR_NOT_SUPPORTED);
}

}

inline const ImportTable* kernel32i_table() {
#define PEHOST_I(name) { "kernel32.dll", #name, reinterpret_cast<void*>(&win32::name) }
    static const Import items[] = {
        PEHOST_I(CreatePipe), PEHOST_I(CreateNamedPipeA), PEHOST_I(CreateNamedPipeW), PEHOST_I(ConnectNamedPipe), PEHOST_I(DisconnectNamedPipe),
        PEHOST_I(GetOverlappedResult), PEHOST_I(CancelIo), PEHOST_I(CancelIoEx), PEHOST_I(CreateIoCompletionPort), PEHOST_I(GetQueuedCompletionStatus),
        PEHOST_I(GetQueuedCompletionStatusEx), PEHOST_I(PostQueuedCompletionStatus), PEHOST_I(SetHandleInformation), PEHOST_I(GetHandleInformation),
        PEHOST_I(CreateProcessA), PEHOST_I(CreateProcessW), PEHOST_I(GetExitCodeProcess), PEHOST_I(GetProcessId), PEHOST_I(TerminateProcess), PEHOST_I(GenerateConsoleCtrlEvent),
    };
#undef PEHOST_I
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]), kernel32m_table() };
    return &table;
}

}
