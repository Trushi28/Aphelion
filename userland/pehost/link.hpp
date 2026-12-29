#pragma once
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/pe.hpp>
#include <cosmos/pe_modules.hpp>
#include "../include/voice.hpp"

#ifdef __i386__
#define PEHOST_WINAPI __attribute__((stdcall))
#define PEHOST_CDECL __attribute__((cdecl))
#define PEHOST_VA_LIST __builtin_va_list
#define PEHOST_VA_START __builtin_va_start
#define PEHOST_VA_COPY __builtin_va_copy
#define PEHOST_VA_END __builtin_va_end
#else
#define PEHOST_WINAPI __attribute__((ms_abi))
#define PEHOST_CDECL __attribute__((ms_abi))
#define PEHOST_VA_LIST __builtin_ms_va_list
#define PEHOST_VA_START __builtin_ms_va_start
#define PEHOST_VA_COPY __builtin_ms_va_copy
#define PEHOST_VA_END __builtin_ms_va_end
#endif

namespace pehost {

struct Clock {
    u64 counter = 0;
    u64 frequency = 0;
    u64 wall_ms = 0;
    bool wall_valid = false;
    u32 cores = 0;
    u64 uptime_ms = 0;
};

struct FsInfo {
    u64 size;
    u64 mtime_ms;
    u32 kind;
    u32 reserved;
};

constexpr u32 FS_FILE = 0;
constexpr u32 FS_DIRECTORY = 1;
constexpr u32 FS_WANT_READ = 1;
constexpr u32 FS_WANT_WRITE = 2;
constexpr u32 FS_WANT_LIST = 4;
constexpr i64 FS_FAILED = -1;
constexpr i64 FS_DENIED = -7;
constexpr i64 FS_EXISTS = -12;
constexpr i64 FS_NOT_FOUND = -15;
constexpr i64 FS_WRONG_TYPE = -16;
constexpr i64 FS_NOT_EMPTY = -17;
constexpr i64 FS_BUSY = -18;
constexpr i64 FS_NO_SPACE = -19;
constexpr u64 FS_AT_END = ~0ull;
constexpr i64 CHILD_TOO_MUCH_TEXT = -9;

constexpr i64 IO_AGAIN = -5;
constexpr i64 IO_CLOSED = -6;
constexpr u32 IO_READABLE = 1;
constexpr u32 IO_WRITABLE = 2;
constexpr u32 IO_HANGUP = 4;
constexpr u32 IO_WAIT_MAX = 128;

struct IoWait {
    u64 handle;
    u32 want;
    u32 got;
};

enum class Standard : u8 { None, Null, Handle, Terminal };

struct StandardHandle {
    Standard kind = Standard::None;
    u64 handle = 0;
    bool terminal = false;
};

struct ChildStart {
    const char* program;
    bool from_program_directory;
    const char* name;
    const char* command_line;
    const char* const* environment;
    u32 environment_count;
    const char* directory;
    StandardHandle standard[3];
    bool ignore_interrupts;
};

struct NetDoor {
    i64 (*handle_wait)(handleabi::WaitEntry*, u64, u64);
    i64 (*handle_close)(u64);
    i64 (*channel_create)(u64*);
    i64 (*channel_send)(u64, const void*, u64, const u64*, u64);
    i64 (*channel_recv)(u64, void*, u64, u64*, u64, bool);
    i64 (*cord_create)(u64, u64, u64*);
    i64 (*cord_finish)(u64, u64);
    i64 (*file_stat)(u64, fileabi::Stat*);
    i64 (*file_read)(u64, u64, void*, u64);
    i64 (*file_write)(u64, u64, const void*, u64);
};

struct Runtime {
    void (*exit_process)(u32 code) = nullptr;
    i64 (*write_console)(u32 stream, const void* data, u32 length) = nullptr;
    u8* (*reserve)(u64 bytes) = nullptr;
    bool (*protect)(u8* at, u64 bytes, u32 prot) = nullptr;
    void (*sleep_ms)(u32 milliseconds) = nullptr;
    u8* (*read_file)(const char* name, u64* size) = nullptr;
    void (*unmap)(u8* at, u64 bytes) = nullptr;
    bool (*clock)(Clock* out) = nullptr;
    i64 (*file_open)(const char* name, u64* size) = nullptr;
    i64 (*file_read)(i64 handle, u64 offset, void* buffer, u64 length) = nullptr;
    void (*file_close)(i64 handle) = nullptr;
    i32 (*dir_entry)(u64 index, char* name, u32 capacity, u64* size, u64* mtime_ms, bool* directory) = nullptr;
    i64 (*read_stdin)(void* buffer, u32 length) = nullptr;
    i32 (*futex_wait)(volatile u32* word, u32 expected, u64 timeout_ms) = nullptr;
    void (*futex_wake)(volatile u32* word) = nullptr;
    bool (*spawn)(void (*entry)(u64), u64 argument, u8* stack_top) = nullptr;
    bool (*set_teb)(void* teb) = nullptr;
    i64 (*fs_open)(const char* path, u32 want, FsInfo* info) = nullptr;
    i64 (*fs_create)(const char* path, u32 directory, u32 want, FsInfo* info) = nullptr;
    i64 (*fs_read)(i64 handle, u64 offset, void* buffer, u64 length) = nullptr;
    i64 (*fs_write)(i64 handle, u64 offset, const void* buffer, u64 length) = nullptr;
    i64 (*fs_resize)(i64 handle, u64 size) = nullptr;
    void (*fs_close)(i64 handle) = nullptr;
    i64 (*fs_stat)(i64 handle, FsInfo* info) = nullptr;
    i64 (*fs_remove)(const char* path, u32 directory) = nullptr;
    i64 (*fs_rename)(const char* from, const char* to, u32 replace) = nullptr;
    i32 (*fs_entry)(i64 handle, u64 index, char* name, u32 capacity, FsInfo* info) = nullptr;
    const u8* (*frame_table)(u64 pc) = nullptr;
    bool (*place)(u64 at, u64 bytes, u32 prot) = nullptr;
    bool (*share_create)(u64 bytes, u64* share) = nullptr;
    bool (*share_map)(u64 share, u64 at, u64 offset, u64 bytes, u32 prot) = nullptr;
    void (*share_close)(u64 share) = nullptr;
    u64 memory_limit = 0;
    i64 (*fs_set_time)(i64 handle, u64 mtime_ms) = nullptr;
    i64 (*pipe_make)(u64 bytes, u64* reader, u64* writer) = nullptr;
    i64 (*pipe_read)(u64 handle, void* buffer, u64 length) = nullptr;
    i64 (*pipe_write)(u64 handle, const void* buffer, u64 length) = nullptr;
    i64 (*handle_copy)(u64 handle, u64* out) = nullptr;
    void (*handle_close)(u64 handle) = nullptr;
    i64 (*io_wait)(IoWait* entries, u32 count, u64 timeout_ms) = nullptr;
    StandardHandle (*standard_copy)(u32 stream) = nullptr;
    i64 (*file_copy)(i64 file, u64* out) = nullptr;
    i64 (*child_start)(const ChildStart& start, u64* process) = nullptr;
    i64 (*child_status)(u64 process, i64* status) = nullptr;
    i64 (*child_kill)(u64 process) = nullptr;
    bool standard_null[3] = {};
    i64 (*pipe_peek)(u64 handle, u64 skip, void* buffer, u64 length) = nullptr;
    const voice::Door* sound = nullptr;
    const NetDoor* net = nullptr;
    u64 panes = 0;
    u8* (*sheet_make)(u64 bytes, u64* object) = nullptr;
    const u8* (*object_map)(u64 object, u64* bytes) = nullptr;
};

inline Runtime* g_runtime = nullptr;

struct Desktop {
    void (*pause)() = nullptr;
    void (*thread_ends)() = nullptr;
};
inline constinit Desktop g_desktop{};

struct Import {
    const char* dll;
    const char* name;
    void* address;
};

struct ImportTable {
    const Import* items;
    u32 count;
    const ImportTable* next = nullptr;
};

namespace detail {

inline char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

inline bool same_dll(const char* a, const char* b) {
    while (*a && fold(*a) == fold(*b)) {
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

inline bool same_name(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

inline bool lookup_builtin(const ImportTable* table, const char* home, const char* name, u64* address) {
    for (; table; table = table->next) {
        for (u32 i = 0; i < table->count; ++i) {
            const Import& e = table->items[i];
            if (same_dll(e.dll, home) && same_name(e.name, name)) {
                *address = reinterpret_cast<u64>(e.address);
                return true;
            }
        }
    }
    return false;
}

}

}
