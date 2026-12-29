#pragma once
#include "cmdline.hpp"
#include "codec.hpp"
#include "codepages.hpp"
#include "heap.hpp"
#include "host.hpp"
#include "sync.hpp"

namespace pehost {

constexpr u32 ERROR_BROKEN_PIPE = 109;
constexpr u32 ERROR_NOT_SUPPORTED = 50;
constexpr u32 ERROR_INVALID_HANDLE = 6;
constexpr u32 ERROR_NOT_ENOUGH_MEMORY = 8;
constexpr u32 ERROR_INVALID_PARAMETER = 87;
constexpr u32 ERROR_INSUFFICIENT_BUFFER = 122;
constexpr u32 ERROR_PROC_NOT_FOUND = 127;
constexpr u32 ERROR_INVALID_FLAGS = 1004;
constexpr u32 ERROR_NO_UNICODE_TRANSLATION = 1113;
constexpr u32 ERROR_MOD_NOT_FOUND = 126;
constexpr u32 STD_INPUT = 0xFFFFFFF6u;
constexpr u32 STD_OUTPUT = 0xFFFFFFF5u;
constexpr u32 STD_ERROR = 0xFFFFFFF4u;
constexpr u64 HANDLE_STDIN = 4;
constexpr u64 HANDLE_STDOUT = 8;
constexpr u64 HANDLE_STDERR = 12;
constexpr uptr INVALID_HANDLE = ~static_cast<uptr>(0);
constexpr uptr CURRENT_PROCESS = ~static_cast<uptr>(0);
constexpr uptr CURRENT_THREAD = ~static_cast<uptr>(1);
constexpr u32 TLS_OUT_OF_INDEXES = 0xFFFFFFFFu;
constexpr u32 HEAP_ZERO_MEMORY = 8;
constexpr u32 HEAP_REALLOC_IN_PLACE_ONLY = 16;
constexpr u32 CODEPAGE_ACP = 0;
constexpr u32 CODEPAGE_OEM = 1;
constexpr u32 CODEPAGE_THREAD = 3;
constexpr u32 CODEPAGE_UTF8 = 65001;
constexpr u32 MB_ERR_INVALID_CHARS = 8;
constexpr u32 MB_PRECOMPOSED = 1;
constexpr u32 WC_ERR_INVALID_CHARS = 0x80;
constexpr u32 MAX_IMAGE_PAGES = 4096;
constexpr u32 MAX_MODULE_PATH = 260;
constexpr u32 MAX_COMMAND_LINE = 32768;

struct CriticalSection {
    uptr debug_info;
    i32 lock_count;
    i32 recursion_count;
    uptr owning_thread;
    uptr lock_semaphore;
    uptr spin_count;
};

static_assert(sizeof(CriticalSection) == (sizeof(void*) == 8 ? 40 : 24));

struct MemoryBasicInformation {
    uptr base_address;
    uptr allocation_base;
    u32 allocation_protect;
#ifndef __i386__
    u16 partition_id;
    u16 pad;
#endif
    uptr region_size;
    u32 state;
    u32 protect;
    u32 type;
#ifndef __i386__
    u32 pad2;
#endif
};

static_assert(sizeof(MemoryBasicInformation) == (sizeof(void*) == 8 ? 48 : 28));

struct UnicodeString {
    u16 length;
    u16 maximum;
    uptr buffer;
};

struct ProcessParameters {
    u32 maximum_length;
    u32 length;
    u32 flags;
    u32 debug_flags;
    uptr console_handle;
    u32 console_flags;
    uptr standard_input;
    uptr standard_output;
    uptr standard_error;
    UnicodeString current_directory;
    uptr current_directory_handle;
    UnicodeString dll_path;
    UnicodeString image_path_name;
    UnicodeString command_line;
    uptr environment;
};

#ifdef __i386__
static_assert(sizeof(UnicodeString) == 8);
static_assert(__builtin_offsetof(ProcessParameters, standard_input) == 0x18 && __builtin_offsetof(ProcessParameters, current_directory) == 0x24);
static_assert(__builtin_offsetof(ProcessParameters, dll_path) == 0x30 && __builtin_offsetof(ProcessParameters, image_path_name) == 0x38);
static_assert(__builtin_offsetof(ProcessParameters, command_line) == 0x40 && __builtin_offsetof(ProcessParameters, environment) == 0x48);
#else
static_assert(sizeof(UnicodeString) == 16);
static_assert(__builtin_offsetof(ProcessParameters, flags) == 0x08 && __builtin_offsetof(ProcessParameters, standard_input) == 0x20);
static_assert(__builtin_offsetof(ProcessParameters, current_directory) == 0x38 && __builtin_offsetof(ProcessParameters, dll_path) == 0x50);
static_assert(__builtin_offsetof(ProcessParameters, image_path_name) == 0x60 && __builtin_offsetof(ProcessParameters, command_line) == 0x70);
static_assert(__builtin_offsetof(ProcessParameters, environment) == 0x80);
#endif

namespace io {

inline void reset();

}

struct World {
    Heap heap;
    const ImportTable* imports = nullptr;
    u8* image = nullptr;
    u32 image_pages = 0;
    u64 tls_used = 0;
    Prepared* prepared = nullptr;
    void* unhandled_filter = nullptr;
    char no_command_line[2] = {};
    char* command_line = nullptr;
    u16* command_line_wide = nullptr;
    char module_path[MAX_MODULE_PATH] = {};
    u16 module_path_wide[MAX_MODULE_PATH] = {};
    u16 root_wide[2] = { '\\', 0 };
    char cwd[256] = {};
    u16 empty_environment[2] = {};
    ProcessParameters parameters = {};
    u64 standard[3] = { HANDLE_STDIN, HANDLE_STDOUT, HANDLE_STDERR };
    bool standard_inherit[3] = { true, true, true };
};

inline World g_world;

struct Config {
    const char* command_line;
    const char* module_path;
};

namespace detail {

inline void copy_text(char* to, u32 cap, const char* from) {
    u32 i = 0;
    while (from[i] && i + 1 < cap) {
        to[i] = from[i];
        ++i;
    }
    to[i] = 0;
}

inline u32 text_length(const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

inline u8* heap_map(u64 bytes) { return memory::host_map(bytes); }

inline bool code_page_ok(u32 cp) { return cp == CODEPAGE_ACP || cp == CODEPAGE_OEM || cp == CODEPAGE_THREAD || cp == CODEPAGE_UTF8 || codepages::known(cp); }

inline Teb* current_teb() {
    Teb* t;
#ifdef __i386__
    asm volatile("movl %%fs:0x18, %0" : "=r"(t));
#else
    asm volatile("movq %%gs:0x30, %0" : "=r"(t));
#endif
    return t;
}

inline u64 current_thread_id() { return current_teb()->client_thread; }

inline const char* const MODULE_NAMES[] = { "kernel32.dll", "msvcrt.dll", "ucrtbase.dll", "vcruntime140.dll", "user32.dll", "gdi32.dll", "advapi32.dll", "shell32.dll",
                                             "ole32.dll", "bcrypt.dll", "rpcrt4.dll", "userenv.dll", "winmm.dll", "ws2_32.dll", "mswsock.dll", "msimg32.dll", "comctl32.dll", "shcore.dll", "uxtheme.dll", "dwmapi.dll",
                                             "comdlg32.dll", "shlwapi.dll", "ntdll.dll" };
inline u8 MODULE_TOKENS[sizeof(MODULE_NAMES) / sizeof(MODULE_NAMES[0])][16];

inline const char* module_name(u64 token) {
    for (u32 i = 0; i < sizeof(MODULE_NAMES) / sizeof(MODULE_NAMES[0]); ++i) {
        if (token == reinterpret_cast<u64>(&MODULE_TOKENS[i][0])) return MODULE_NAMES[i];
    }
    return nullptr;
}

inline u64 module_token(const char* name) {
    const char* base = name;
    for (const char* p = name; *p; ++p) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    char wanted[48];
    u32 n = 0;
    while (base[n] && n + 5 < sizeof(wanted)) {
        wanted[n] = fold(base[n]);
        ++n;
    }
    if (base[n] || n == 0) return 0;
    wanted[n] = 0;
    bool dotted = false;
    for (u32 i = 0; i < n; ++i) {
        if (wanted[i] == '.') dotted = true;
    }
    if (!dotted) {
        wanted[n++] = '.';
        wanted[n++] = 'd';
        wanted[n++] = 'l';
        wanted[n++] = 'l';
        wanted[n] = 0;
    }
    const char* home = pe::modules::canonical(wanted);
    for (u32 i = 0; i < sizeof(MODULE_NAMES) / sizeof(MODULE_NAMES[0]); ++i) {
        if (same_name(MODULE_NAMES[i], home)) return reinterpret_cast<u64>(&MODULE_TOKENS[i][0]);
    }
    return 0;
}

}

#ifdef __i386__
#define PEHOST_LAST_ERROR "%%fs:0x34"
#else
#define PEHOST_LAST_ERROR "%%gs:0x68"
#endif

inline void set_last_error(u32 code) { asm volatile("movl %0, " PEHOST_LAST_ERROR : : "r"(code) : "memory"); }

inline u32 last_error() {
    u32 code;
    asm volatile("movl " PEHOST_LAST_ERROR ", %0" : "=r"(code));
    return code;
}

namespace threads {

inline bool tls_add(u32 index, const u8* source, u32 template_bytes, u64 total_bytes);
inline void tls_drop(u32 index);

}

inline void record_host(const u8* at, u64 bytes) {
    if (at == nullptr) return;
    memory::forget(reinterpret_cast<u64>(at));
    memory::note(reinterpret_cast<u64>(at), bytes, memory::Kind::Host, memory::PAGE_READWRITE, memory::NATIVE_READ | memory::NATIVE_WRITE);
}

inline void record_image(const Prepared& run) {
    u64 base = reinterpret_cast<u64>(run.base);
    memory::forget(base);
    memory::note(base, run.image.size_of_image / PAGE * PAGE, memory::Kind::Image, memory::PAGE_EXECUTE_WRITECOPY, 0);
    static pe::Run runs[pe::MAX_RUNS];
    u32 count = pe::plan(run.image, runs, pe::MAX_RUNS);
    for (u32 i = 0; i < count; ++i) memory::note_part(base + static_cast<u64>(runs[i].first_page) * PAGE, static_cast<u64>(runs[i].pages) * PAGE, runs[i].prot);
    record_host(run.stack_base, run.stack_bytes);
    record_host(run.support, SUPPORT_HEAD + detail::up(run.tls.present ? static_cast<u64>(run.tls.template_bytes) + run.tls.zero_fill : 0, PAGE));
}

inline void attach(Prepared& run, const ImportTable* imports, const Config& config) {
    World& w = g_world;
    w.cwd[0] = 0;
    w.heap.init(&detail::heap_map);
    w.imports = imports;
    modules::g_state.builtins = imports;
    modules::g_state.tls_add = &threads::tls_add;
    modules::g_state.tls_drop = &threads::tls_drop;
    w.image = run.base;
    u64 pages = run.image.size_of_image / PAGE;
    w.image_pages = pages > MAX_IMAGE_PAGES ? MAX_IMAGE_PAGES : static_cast<u32>(pages);
    record_image(run);
    w.tls_used = 0;
    w.prepared = &run;
    sync::reset();
    io::reset();
    if (run.teb) {
        sync::Slot& main_slot = sync::g_sync.slots[0];
        main_slot.teb = run.teb;
        main_slot.tls_array = reinterpret_cast<uptr*>(run.teb->tls_pointer);
        main_slot.fls = reinterpret_cast<uptr*>(run.teb->fls_data);
        main_slot.support = run.support;
        main_slot.stack = run.stack_base;
        main_slot.stack_bytes = run.stack_bytes;
        sync::g_sync.next_id = static_cast<u32>(run.teb->client_thread);
    }
    w.heap.set_lock(&sync::host_lock, &sync::host_unlock);
    w.unhandled_filter = nullptr;
    u32 line_bytes = detail::text_length(config.command_line) + 1;
    if (line_bytes > MAX_COMMAND_LINE) line_bytes = MAX_COMMAND_LINE;
    u64 room = detail::up(line_bytes, 16);
    u8* line = memory::host_map(detail::up(room * 3, PAGE));
    w.command_line = line ? reinterpret_cast<char*>(line) : w.no_command_line;
    w.command_line_wide = line ? reinterpret_cast<u16*>(line + room) : w.empty_environment;
    if (!line) line_bytes = 1;
    detail::copy_text(w.command_line, line_bytes, config.command_line);
    bool placed = false;
    for (const char* c = config.module_path; *c; ++c) placed |= *c == ':' || *c == '\\' || *c == '/';
    const u32 drive = placed ? 0 : 3;
    if (!placed) detail::copy_text(w.module_path, MAX_MODULE_PATH, "A:\\");
    detail::copy_text(w.module_path + drive, MAX_MODULE_PATH - drive, config.module_path);
    i64 wide = codec::utf8_to_utf16(reinterpret_cast<const u8*>(w.command_line), detail::text_length(w.command_line), w.command_line_wide,
                                    line_bytes - 1, false);
    w.command_line_wide[wide > 0 ? wide : 0] = 0;
    i64 module_wide = codec::utf8_to_utf16(reinterpret_cast<const u8*>(w.module_path), detail::text_length(w.module_path), w.module_path_wide,
                                           MAX_MODULE_PATH - 1, false);
    w.module_path_wide[module_wide > 0 ? module_wide : 0] = 0;
    ProcessParameters& pp = w.parameters;
    pp = ProcessParameters{};
    pp.maximum_length = sizeof(pp);
    pp.length = sizeof(pp);
    pp.flags = 1;
    w.standard[0] = pp.standard_input = HANDLE_STDIN;
    w.standard[1] = pp.standard_output = HANDLE_STDOUT;
    w.standard[2] = pp.standard_error = HANDLE_STDERR;
    for (bool& i : w.standard_inherit) i = true;
    pp.current_directory = UnicodeString{ 2, 4, reinterpret_cast<uptr>(w.root_wide) };
    pp.dll_path = UnicodeString{ 0, 2, reinterpret_cast<uptr>(w.empty_environment) };
    u16 image_units = static_cast<u16>(module_wide > 0 ? module_wide : 0);
    pp.image_path_name = UnicodeString{ static_cast<u16>(image_units * 2), static_cast<u16>(MAX_MODULE_PATH * 2), reinterpret_cast<uptr>(w.module_path_wide) };
    u16 command_units = static_cast<u16>(wide > 0 ? wide : 0);
    pp.command_line = UnicodeString{ static_cast<u16>(command_units * 2), static_cast<u16>(command_units * 2 + 2), reinterpret_cast<uptr>(w.command_line_wide) };
    pp.environment = reinterpret_cast<u64>(w.empty_environment);
    run.peb->process_parameters = reinterpret_cast<u64>(&pp);
    run.peb->process_heap = reinterpret_cast<u64>(&w.heap);
}

}

namespace pehost::mapping {

inline void flush_all();

}

namespace pehost::console {

inline i64 write_primary(u32 stream, const void* data, u32 length);
inline i64 write_bytes(u32 stream, const void* data, u32 length);

}

namespace pehost::win32 {

inline void end_process(u32 code) {
    modules::DirectCall call;
    modules::process_detach(call);
    mapping::flush_all();
    g_runtime->exit_process(code);
}

PEHOST_WINAPI inline void ExitProcess(u32 code) {
    end_process(code);
    for (;;) asm volatile("ud2");
}

PEHOST_WINAPI inline uptr GetStdHandle(u32 which) {
    switch (which) {
        case STD_INPUT: return g_world.standard[0];
        case STD_OUTPUT: return g_world.standard[1];
        case STD_ERROR: return g_world.standard[2];
        default:
            set_last_error(ERROR_INVALID_HANDLE);
            return INVALID_HANDLE;
    }
}

inline i32 write_file_handle(uptr handle, const void* data, u32 length, u32* written, void* overlapped);

PEHOST_WINAPI inline i32 WriteFile(uptr handle, const void* data, u32 length, u32* written, void* overlapped) {
    if (written) *written = 0;
    if (handle != HANDLE_STDOUT && handle != HANDLE_STDERR) {
        if (handle == HANDLE_STDIN || handle == INVALID_HANDLE) {
            set_last_error(ERROR_INVALID_HANDLE);
            return 0;
        }
        return write_file_handle(handle, data, length, written, overlapped);
    }
    if (overlapped != nullptr) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (console::write_bytes(handle == HANDLE_STDERR ? 2 : 1, data, length) < 0) {
        set_last_error(ERROR_BROKEN_PIPE);
        return 0;
    }
    if (written) *written = length;
    return 1;
}

PEHOST_WINAPI inline u32 GetLastError() { return last_error(); }

PEHOST_WINAPI inline void SetLastError(u32 code) { set_last_error(code); }

PEHOST_WINAPI inline uptr GetProcessHeap() { return reinterpret_cast<u64>(&g_world.heap); }

PEHOST_WINAPI inline void* HeapAlloc(uptr heap, u32 flags, uptr bytes) {
    if (heap != GetProcessHeap()) {
        set_last_error(ERROR_INVALID_HANDLE);
        return nullptr;
    }
    void* p = g_world.heap.alloc(bytes);
    if (!p) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    if (flags & HEAP_ZERO_MEMORY) {
        u8* b = static_cast<u8*>(p);
        u64 n = g_world.heap.usable(p);
        for (u64 i = 0; i < n; ++i) b[i] = 0;
    }
    return p;
}

PEHOST_WINAPI inline i32 HeapFree(uptr heap, u32, void* p) {
    if (heap != GetProcessHeap()) {
        set_last_error(ERROR_INVALID_HANDLE);
        return 0;
    }
    if (!p) return 1;
    if (!g_world.heap.free(p)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    return 1;
}

PEHOST_WINAPI inline void* HeapReAlloc(uptr heap, u32 flags, void* p, uptr bytes) {
    if (heap != GetProcessHeap()) {
        set_last_error(ERROR_INVALID_HANDLE);
        return nullptr;
    }
    if (!p || !g_world.heap.owns(p)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    u64 old = g_world.heap.usable(p);
    if ((flags & HEAP_REALLOC_IN_PLACE_ONLY) && bytes > old) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    void* q = g_world.heap.resize(p, bytes);
    if (!q) {
        set_last_error(ERROR_NOT_ENOUGH_MEMORY);
        return nullptr;
    }
    if (flags & HEAP_ZERO_MEMORY) {
        u8* b = static_cast<u8*>(q);
        u64 now = g_world.heap.usable(q);
        for (u64 i = old; i < now; ++i) b[i] = 0;
    }
    return q;
}

PEHOST_WINAPI inline uptr HeapSize(uptr heap, u32, const void* p) {
    if (heap != GetProcessHeap() || !g_world.heap.owns(p)) {
        set_last_error(heap != GetProcessHeap() ? ERROR_INVALID_HANDLE : ERROR_INVALID_PARAMETER);
        return ~static_cast<uptr>(0);
    }
    return g_world.heap.usable(p);
}

namespace locks {

inline void clear_tls_slot(u32 index) {
    Teb* mine = pehost::detail::current_teb();
    mine->tls_slots[index] = 0;
    for (u32 i = 0; i < sync::MAX_SLOTS; ++i) {
        Teb* t = sync::g_sync.slots[i].teb;
        if (t && t != mine) t->tls_slots[index] = 0;
    }
}

inline volatile i32* cs_count(CriticalSection* cs) { return &cs->lock_count; }

inline volatile u32* cs_tokens(CriticalSection* cs) { return reinterpret_cast<volatile u32*>(&cs->lock_semaphore); }

}

PEHOST_WINAPI inline u32 TlsAlloc() {
    sync::Host guard;
    for (u32 i = 0; i < TLS_SLOTS; ++i) {
        if (g_world.tls_used & (1ull << i)) continue;
        g_world.tls_used |= 1ull << i;
        locks::clear_tls_slot(i);
        return i;
    }
    set_last_error(ERROR_NOT_ENOUGH_MEMORY);
    return TLS_OUT_OF_INDEXES;
}

PEHOST_WINAPI inline i32 TlsFree(u32 index) {
    sync::Host guard;
    if (index >= TLS_SLOTS || !(g_world.tls_used & (1ull << index))) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    g_world.tls_used &= ~(1ull << index);
    locks::clear_tls_slot(index);
    return 1;
}

PEHOST_WINAPI inline void* TlsGetValue(u32 index) {
    if (index >= TLS_SLOTS) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return nullptr;
    }
    set_last_error(0);
    return reinterpret_cast<void*>(detail::current_teb()->tls_slots[index]);
}

PEHOST_WINAPI inline i32 TlsSetValue(u32 index, void* value) {
    if (index >= TLS_SLOTS) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    detail::current_teb()->tls_slots[index] = reinterpret_cast<u64>(value);
    return 1;
}

PEHOST_WINAPI inline void InitializeCriticalSection(CriticalSection* cs) {
    cs->debug_info = 0;
    cs->lock_count = -1;
    cs->recursion_count = 0;
    cs->owning_thread = 0;
    cs->lock_semaphore = 0;
    cs->spin_count = 0;
}

PEHOST_WINAPI inline void DeleteCriticalSection(CriticalSection* cs) {
    cs->lock_count = -1;
    cs->recursion_count = 0;
    cs->owning_thread = 0;
}

PEHOST_WINAPI inline void EnterCriticalSection(CriticalSection* cs) {
    u64 me = detail::current_thread_id();
    if (__atomic_add_fetch(locks::cs_count(cs), 1, __ATOMIC_SEQ_CST) == 0) {
        cs->owning_thread = me;
        cs->recursion_count = 1;
        return;
    }
    if (cs->recursion_count > 0 && cs->owning_thread == me) {
        ++cs->recursion_count;
        return;
    }
    volatile u32* tokens = locks::cs_tokens(cs);
    for (;;) {
        u32 have = sync::load(tokens);
        if (have != 0) {
            if (sync::cas(tokens, have, have - 1)) break;
            continue;
        }
        sync::block(tokens, 0, sync::FOREVER);
    }
    cs->owning_thread = me;
    cs->recursion_count = 1;
}

PEHOST_WINAPI inline i32 TryEnterCriticalSection(CriticalSection* cs) {
    u64 me = detail::current_thread_id();
    i32 expected = -1;
    if (__atomic_compare_exchange_n(locks::cs_count(cs), &expected, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        cs->owning_thread = me;
        cs->recursion_count = 1;
        return 1;
    }
    if (cs->recursion_count > 0 && cs->owning_thread == me) {
        __atomic_add_fetch(locks::cs_count(cs), 1, __ATOMIC_SEQ_CST);
        ++cs->recursion_count;
        return 1;
    }
    return 0;
}

PEHOST_WINAPI inline void LeaveCriticalSection(CriticalSection* cs) {
    if (cs->recursion_count == 0) return;
    if (--cs->recursion_count > 0) {
        __atomic_sub_fetch(locks::cs_count(cs), 1, __ATOMIC_SEQ_CST);
        return;
    }
    cs->owning_thread = 0;
    if (__atomic_sub_fetch(locks::cs_count(cs), 1, __ATOMIC_SEQ_CST) >= 0) {
        volatile u32* tokens = locks::cs_tokens(cs);
        sync::add(tokens, 1);
        sync::wake(tokens);
    }
}

PEHOST_WINAPI inline const char* GetCommandLineA() { return g_world.command_line ? g_world.command_line : g_world.no_command_line; }

PEHOST_WINAPI inline const u16* GetCommandLineW() { return g_world.command_line_wide ? g_world.command_line_wide : g_world.empty_environment; }

PEHOST_WINAPI inline uptr GetModuleHandleA(const char* name) {
    sync::Loader guard;
    if (name == nullptr) return reinterpret_cast<u64>(g_world.image);
    u64 token = detail::module_token(name);
    if (token == 0) {
        char key[modules::NAME_BYTES];
        char spelled[modules::NAME_BYTES];
        i32 found = modules::normalise(name, key, spelled) ? modules::find(key) : -1;
        if (found >= 0 && !modules::g_state.items[found].binding) token = reinterpret_cast<u64>(modules::g_state.items[found].base);
    }
    if (token == 0) set_last_error(ERROR_MOD_NOT_FOUND);
    return token;
}

PEHOST_WINAPI inline uptr LoadLibraryA(const char* name) {
    sync::Loader guard;
    if (name == nullptr) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    u64 token = detail::module_token(name);
    if (token != 0) return token;
    modules::DirectCall call;
    u32 error = 0;
    u64 handle = modules::load_library(name, call, &error);
    if (handle == 0) set_last_error(error);
    return handle;
}

PEHOST_WINAPI inline uptr LoadLibraryW(const u16* name) {
    sync::Loader guard;
    if (name == nullptr) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    u32 n = 0;
    while (name[n] && n < 127) ++n;
    if (name[n]) {
        set_last_error(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    char narrow[128 * 3];
    i64 w = codec::utf16_to_utf8(name, n, reinterpret_cast<u8*>(narrow), sizeof(narrow) - 1, false);
    if (w < 0) {
        set_last_error(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    narrow[w] = 0;
    return LoadLibraryA(narrow);
}

PEHOST_WINAPI inline i32 FreeLibrary(uptr module) {
    sync::Loader guard;
    if (detail::module_name(module) != nullptr) return 1;
    i32 found = modules::find_base(module);
    if (found < 0 || modules::g_state.items[found].refs == 0) {
        set_last_error(ERROR_INVALID_HANDLE);
        return 0;
    }
    modules::DirectCall call;
    modules::release(found, call);
    return 1;
}

PEHOST_WINAPI inline uptr GetModuleHandleW(const u16* name) {
    sync::Loader guard;
    if (name == nullptr) return reinterpret_cast<u64>(g_world.image);
    u32 n = 0;
    while (name[n] && n < 63) ++n;
    if (name[n]) {
        set_last_error(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    char narrow[64];
    i64 w = codec::utf16_to_utf8(name, n, reinterpret_cast<u8*>(narrow), sizeof(narrow) - 1, false);
    if (w < 0) {
        set_last_error(ERROR_MOD_NOT_FOUND);
        return 0;
    }
    narrow[w] = 0;
    return GetModuleHandleA(narrow);
}

PEHOST_WINAPI inline void* GetProcAddress(uptr module, const char* name) {
    sync::Loader guard;
    bool by_ordinal = reinterpret_cast<u64>(name) < 0x10000;
    const char* dll = detail::module_name(module);
    if (dll != nullptr) {
        if (by_ordinal) name = pe::modules::numbered(dll, static_cast<u16>(reinterpret_cast<u64>(name)));
        if (!name) {
            set_last_error(ERROR_PROC_NOT_FOUND);
            return nullptr;
        }
        for (const ImportTable* t = g_world.imports; t; t = t->next) {
            for (u32 i = 0; i < t->count; ++i) {
                if (detail::same_dll(t->items[i].dll, dll) && detail::same_name(t->items[i].name, name)) return t->items[i].address;
            }
        }
        set_last_error(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }
    i32 found = modules::find_base(module);
    u64 address = 0;
    if (found < 0 || !modules::export_address(g_world.imports, found, by_ordinal ? nullptr : name, static_cast<u32>(reinterpret_cast<u64>(name)), 0, &address)) {
        set_last_error(ERROR_PROC_NOT_FOUND);
        return nullptr;
    }
    return reinterpret_cast<void*>(address);
}

PEHOST_WINAPI inline u32 GetModuleFileNameA(uptr module, char* buffer, u32 size) {
    sync::Loader guard;
    const char* path = g_world.module_path;
    if (module != 0 && module != reinterpret_cast<u64>(g_world.image)) {
        i32 found = modules::find_base(module);
        if (found < 0) {
            set_last_error(ERROR_MOD_NOT_FOUND);
            return 0;
        }
        path = modules::g_state.items[found].key;
    }
    if (size == 0) {
        set_last_error(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    u32 length = detail::text_length(path);
    if (length >= size) {
        for (u32 i = 0; i + 1 < size; ++i) buffer[i] = path[i];
        buffer[size - 1] = 0;
        set_last_error(ERROR_INSUFFICIENT_BUFFER);
        return size;
    }
    for (u32 i = 0; i <= length; ++i) buffer[i] = path[i];
    return length;
}

PEHOST_WINAPI inline uptr GetCurrentProcess() { return CURRENT_PROCESS; }

PEHOST_WINAPI inline uptr GetCurrentThread() { return CURRENT_THREAD; }

PEHOST_WINAPI inline u32 GetCurrentProcessId() { return static_cast<u32>(detail::current_teb()->client_process); }

PEHOST_WINAPI inline u32 GetCurrentThreadId() { return static_cast<u32>(detail::current_thread_id()); }

PEHOST_WINAPI inline void* SetUnhandledExceptionFilter(void* filter) {
    void* old = g_world.unhandled_filter;
    g_world.unhandled_filter = filter;
    return old;
}

PEHOST_WINAPI inline void Sleep(u32 milliseconds) {
    if (g_desktop.pause) g_desktop.pause();
    if (milliseconds == 0 || !sync::available()) {
        if (g_runtime->sleep_ms) g_runtime->sleep_ms(milliseconds);
        return;
    }
    sync::Slot& me = sync::current();
    u64 span = milliseconds == 0xFFFFFFFFu ? sync::FOREVER : milliseconds;
    sync::Deadline deadline(span);
    for (;;) {
        i32 r = sync::block(&me.private_word, 0, deadline.remaining());
        if (r == 1) break;
        if (span != sync::FOREVER && (!deadline.clocked || deadline.expired())) break;
    }
}

PEHOST_WINAPI inline uptr VirtualQuery(const void* address, MemoryBasicInformation* info, uptr length) {
    memory::Shown shown;
    if (length < sizeof(MemoryBasicInformation) || info == nullptr || !memory::query(reinterpret_cast<u64>(address), &shown)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    *info = MemoryBasicInformation{};
    info->base_address = shown.base;
    info->allocation_base = shown.allocation;
    info->allocation_protect = shown.allocation_protect;
    info->region_size = shown.bytes;
    info->state = shown.state;
    info->protect = shown.protect;
    info->type = shown.type;
    return sizeof(MemoryBasicInformation);
}

PEHOST_WINAPI inline i32 VirtualProtect(void* address, uptr size, u32 protect, u32* old) {
    u64 at = reinterpret_cast<u64>(address);
    if (old == nullptr) {
        set_last_error(998);
        return 0;
    }
    u32 before = 0;
    u32 error = size == 0 || at + size < at ? ERROR_INVALID_PARAMETER : memory::protect(memory::down(at, PAGE), memory::up(at + size, PAGE), protect, &before);
    if (error) {
        set_last_error(error);
        return 0;
    }
    *old = before;
    return 1;
}

PEHOST_WINAPI inline i32 MultiByteToWideChar(u32 cp, u32 flags, const char* src, i32 length, u16* dst, i32 capacity) {
    if (!detail::code_page_ok(cp)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if ((flags & ~(MB_ERR_INVALID_CHARS | MB_PRECOMPOSED)) != 0) {
        set_last_error(ERROR_INVALID_FLAGS);
        return 0;
    }
    if (src == nullptr || length == 0 || length < -1 || capacity < 0 || (capacity > 0 && dst == nullptr)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    u64 n = length == -1 ? static_cast<u64>(detail::text_length(src)) + 1 : static_cast<u64>(length);
    const u8* bytes = reinterpret_cast<const u8*>(src);
    u16* out = capacity == 0 ? nullptr : dst;
    i64 r = codepages::known(cp) ? codepages::to_wide(cp, bytes, n, out, static_cast<u64>(capacity)) : codec::utf8_to_utf16(bytes, n, out, static_cast<u64>(capacity), (flags & MB_ERR_INVALID_CHARS) != 0);
    if (r == codec::INVALID) {
        set_last_error(ERROR_NO_UNICODE_TRANSLATION);
        return 0;
    }
    if (r == codec::TOO_SMALL) {
        set_last_error(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return static_cast<i32>(r);
}

PEHOST_WINAPI inline i32 WideCharToMultiByte(u32 cp, u32 flags, const u16* src, i32 length, char* dst, i32 capacity, const char* default_char, i32* used_default) {
    if (!detail::code_page_ok(cp)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (src == nullptr || length == 0 || length < -1 || capacity < 0 || (capacity > 0 && dst == nullptr)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (cp == CODEPAGE_UTF8 && (default_char != nullptr || used_default != nullptr)) {
        set_last_error(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (used_default) *used_default = 0;
    u64 n = static_cast<u64>(length);
    if (length == -1) {
        n = 0;
        while (src[n]) ++n;
        ++n;
    }
    u8* out = capacity == 0 ? nullptr : reinterpret_cast<u8*>(dst);
    i64 r = 0;
    if (codepages::known(cp)) {
        if (flags & WC_ERR_INVALID_CHARS) {
            set_last_error(ERROR_INVALID_FLAGS);
            return 0;
        }
        bool strange = false;
        r = codepages::to_bytes(cp, src, n, out, static_cast<u64>(capacity), default_char ? static_cast<u8>(*default_char) : '?', &strange);
        if (used_default && r >= 0) *used_default = strange;
    } else {
        r = codec::utf16_to_utf8(src, n, out, static_cast<u64>(capacity), (flags & WC_ERR_INVALID_CHARS) != 0);
    }
    if (r == codec::INVALID) {
        set_last_error(ERROR_NO_UNICODE_TRANSLATION);
        return 0;
    }
    if (r == codec::TOO_SMALL) {
        set_last_error(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return static_cast<i32>(r);
}

PEHOST_WINAPI inline i32 IsDBCSLeadByteEx(u32, u8) { return 0; }

PEHOST_WINAPI inline u32 GetACP() { return CODEPAGE_UTF8; }

}

namespace pehost {

inline const ImportTable* kernel32_table() {
    static const Import items[] = {
        { "kernel32.dll", "ExitProcess", reinterpret_cast<void*>(&win32::ExitProcess) },
        { "kernel32.dll", "GetStdHandle", reinterpret_cast<void*>(&win32::GetStdHandle) },
        { "kernel32.dll", "WriteFile", reinterpret_cast<void*>(&win32::WriteFile) },
        { "kernel32.dll", "GetLastError", reinterpret_cast<void*>(&win32::GetLastError) },
        { "kernel32.dll", "SetLastError", reinterpret_cast<void*>(&win32::SetLastError) },
        { "kernel32.dll", "GetProcessHeap", reinterpret_cast<void*>(&win32::GetProcessHeap) },
        { "kernel32.dll", "HeapAlloc", reinterpret_cast<void*>(&win32::HeapAlloc) },
        { "kernel32.dll", "HeapFree", reinterpret_cast<void*>(&win32::HeapFree) },
        { "kernel32.dll", "HeapReAlloc", reinterpret_cast<void*>(&win32::HeapReAlloc) },
        { "kernel32.dll", "HeapSize", reinterpret_cast<void*>(&win32::HeapSize) },
        { "kernel32.dll", "TlsAlloc", reinterpret_cast<void*>(&win32::TlsAlloc) },
        { "kernel32.dll", "TlsFree", reinterpret_cast<void*>(&win32::TlsFree) },
        { "kernel32.dll", "TlsGetValue", reinterpret_cast<void*>(&win32::TlsGetValue) },
        { "kernel32.dll", "TlsSetValue", reinterpret_cast<void*>(&win32::TlsSetValue) },
        { "kernel32.dll", "InitializeCriticalSection", reinterpret_cast<void*>(&win32::InitializeCriticalSection) },
        { "kernel32.dll", "DeleteCriticalSection", reinterpret_cast<void*>(&win32::DeleteCriticalSection) },
        { "kernel32.dll", "EnterCriticalSection", reinterpret_cast<void*>(&win32::EnterCriticalSection) },
        { "kernel32.dll", "TryEnterCriticalSection", reinterpret_cast<void*>(&win32::TryEnterCriticalSection) },
        { "kernel32.dll", "LeaveCriticalSection", reinterpret_cast<void*>(&win32::LeaveCriticalSection) },
        { "kernel32.dll", "GetCommandLineA", reinterpret_cast<void*>(&win32::GetCommandLineA) },
        { "kernel32.dll", "GetCommandLineW", reinterpret_cast<void*>(&win32::GetCommandLineW) },
        { "kernel32.dll", "GetModuleHandleA", reinterpret_cast<void*>(&win32::GetModuleHandleA) },
        { "kernel32.dll", "GetModuleHandleW", reinterpret_cast<void*>(&win32::GetModuleHandleW) },
        { "kernel32.dll", "GetProcAddress", reinterpret_cast<void*>(&win32::GetProcAddress) },
        { "kernel32.dll", "LoadLibraryA", reinterpret_cast<void*>(&win32::LoadLibraryA) },
        { "kernel32.dll", "LoadLibraryW", reinterpret_cast<void*>(&win32::LoadLibraryW) },
        { "kernel32.dll", "FreeLibrary", reinterpret_cast<void*>(&win32::FreeLibrary) },
        { "kernel32.dll", "GetModuleFileNameA", reinterpret_cast<void*>(&win32::GetModuleFileNameA) },
        { "kernel32.dll", "GetCurrentProcess", reinterpret_cast<void*>(&win32::GetCurrentProcess) },
        { "kernel32.dll", "GetCurrentThread", reinterpret_cast<void*>(&win32::GetCurrentThread) },
        { "kernel32.dll", "GetCurrentProcessId", reinterpret_cast<void*>(&win32::GetCurrentProcessId) },
        { "kernel32.dll", "GetCurrentThreadId", reinterpret_cast<void*>(&win32::GetCurrentThreadId) },
        { "kernel32.dll", "SetUnhandledExceptionFilter", reinterpret_cast<void*>(&win32::SetUnhandledExceptionFilter) },
        { "kernel32.dll", "Sleep", reinterpret_cast<void*>(&win32::Sleep) },
        { "kernel32.dll", "VirtualQuery", reinterpret_cast<void*>(&win32::VirtualQuery) },
        { "kernel32.dll", "VirtualProtect", reinterpret_cast<void*>(&win32::VirtualProtect) },
        { "kernel32.dll", "MultiByteToWideChar", reinterpret_cast<void*>(&win32::MultiByteToWideChar) },
        { "kernel32.dll", "WideCharToMultiByte", reinterpret_cast<void*>(&win32::WideCharToMultiByte) },
        { "kernel32.dll", "IsDBCSLeadByteEx", reinterpret_cast<void*>(&win32::IsDBCSLeadByteEx) },
        { "kernel32.dll", "GetACP", reinterpret_cast<void*>(&win32::GetACP) },
    };
    static const ImportTable table{ items, sizeof(items) / sizeof(items[0]) };
    return &table;
}

}
