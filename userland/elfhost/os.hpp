#pragma once
#include <cosmos/types.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/trapabi.hpp>
#include <cosmos/vmregion.hpp>

namespace os {

i64 handle_close(u64 handle);
i64 handle_copy(u64 handle, u64 rights, u64* out);
i64 handle_info(u64 handle);
i64 handle_wait(handleabi::WaitEntry* entries, u64 count, u64 timeout_ms);
i64 pipe_create(u64 bytes, u64* pair);
i64 cord_create(u64 bytes, u64 flags, u64* pair);
i64 cord_finish(u64 cord, u64 how);

i64 object_create(u64 pages, u64* out);
i64 object_map(u64 object, u64 address, u64 offset, u64 pages, u32 prot);
i64 object_pages(u64 object);
i64 channel_create(u64* pair);
i64 channel_send(u64 channel, const void* bytes, u64 length, const u64* handles, u64 count);
i64 channel_recv(u64 channel, void* bytes, u64 capacity, u64* handles, u64 room, bool wait);

i64 memory_map(u64 address, u64 pages, u32 prot);
i64 memory_unmap(u64 address, u64 pages);
i64 memory_protect(u64 address, u64 pages, u32 prot);

i64 file_open(u64 dir, const char* path, u64 length, u64 rights, u64* out);
i64 file_create(u64 dir, const char* path, u64 length, u64 rights, u64 flags, u64* out);
i64 file_unlink(u64 dir, const char* path, u64 length, u64 flags);
i64 file_rename(u64 dir, const char* from, u64 from_length, const char* to, u64 to_length, u64 flags);
i64 file_resize(u64 file, u64 size);
i64 file_set_time(u64 file, u64 mtime_ms);
i64 file_stat(u64 file, fileabi::Stat* out);
i64 file_read(u64 file, u64 offset, void* buffer, u64 length);
i64 file_write(u64 file, u64 offset, const void* buffer, u64 length);
i64 dir_list(u64 dir, u64* out);
i64 dir_entry(u64 listing, u64 index, fileabi::DirEntry* out);

i64 futex_wait(volatile u32* address, u32 expected, u64 timeout_ms);
i64 futex_wake(volatile u32* address);
u64 clock_ns();
i64 clock(userabi::ClockRecord* out);
void yield();
void console(const char* text, u64 length);

i64 thread_create(void (*entry)(u64), u64 stack_top, u64 argument);
i64 thread_join(u64 tid);
[[noreturn]] void thread_exit();
u32 thread_id();
i64 set_fs(u64 base);
i64 set_gs(u64 base);
i64 set_narrow(u64 base);
[[noreturn]] void enter(trapabi::Record* record, const u8* floating);
[[noreturn]] void exit(i64 status);

struct Image {
    u64 base;
    u64 bytes;
};
Image image();
u64 main_stack();
i64 process_start(u64 channel, u64* process);
i64 process_status(u64 process, i64* status);
i64 process_usage(u64 process, userabi::UsageRecord* out);
i64 process_kill(u64 process);

}

namespace lx {

class Lock {
public:
    void take() {
        u32 seen = 0;
        if (__atomic_compare_exchange_n(&state_, &seen, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return;
        while (__atomic_exchange_n(&state_, 2u, __ATOMIC_ACQUIRE) != 0) os::futex_wait(&state_, 2, ~0ull);
    }
    void give() {
        if (__atomic_exchange_n(&state_, 0u, __ATOMIC_RELEASE) == 2) os::futex_wake(&state_);
    }

private:
    volatile u32 state_ = 0;
};

class Guard {
public:
    explicit Guard(Lock& l) : lock_(l) { lock_.take(); }
    ~Guard() { lock_.give(); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;

private:
    Lock& lock_;
};

constexpr u64 page_down(u64 v) { return v & ~(PAGE - 1); }
constexpr u64 page_up(u64 v) { return (v + PAGE - 1) & ~(PAGE - 1); }
constexpr u64 least(u64 a, u64 b) { return a < b ? a : b; }
constexpr u64 most(u64 a, u64 b) { return a > b ? a : b; }

inline u32 text_length(const char* s) {
    u32 n = 0;
    while (s[n]) ++n;
    return n;
}

inline bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

inline bool starts_with(const char* s, const char* prefix) {
    while (*prefix)
        if (*s++ != *prefix++) return false;
    return true;
}

}
