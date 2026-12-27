#pragma once
#include <cosmos/types.hpp>

extern "C" {

void* helm_host_alloc(usize bytes);
void helm_host_free(void* p);
void* helm_host_pages(usize count);
void helm_host_free_pages(void* p, usize count);
u64 helm_host_now();
u64 helm_host_uptime();
void helm_host_sleep(u64 ms);
void helm_host_write(const char* text, u32 n);
void helm_host_size(u32* cols, u32* rows);
bool helm_host_key(u64 wait_ms, u32* letter, u16* sym, u8* held);
u32 helm_host_keys_waiting();
void helm_host_roll(i32 rows);
void helm_host_note(const char* text);
bool helm_host_ask(const char* page, void (*sink)(void*, const char*, u32), void* ctx);
bool helm_host_tell(const char* word);
bool helm_host_windows();

struct HelmRun {
    const char* place;
    const char* work;
    u32 argc;
    char** argv;
    const u8* input;
    u64 input_size;
    bool has_input;
    bool on_screen;
    bool alone;
    void (*emit)(void* ctx, const char* text, u32 n);
    void* ctx;
    i64 status;
    char why[96];
};

enum : u32 { HELM_RAN = 0, HELM_STOPPED = 1, HELM_FELL = 2, HELM_NOT_STARTED = 3 };
u32 helm_host_run(HelmRun* run);

}
