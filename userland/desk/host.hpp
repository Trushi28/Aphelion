#pragma once
#include "desk.hpp"

extern "C" {

void* desk_host_alloc(usize bytes);
void desk_host_free(void* p);
u64 desk_host_now();
void desk_host_write(const char* text, u32 n);
void desk_host_run(const char* folder, const char* program, u32 argc, char** argv, bool alone, desk::Finish* out);
bool desk_host_report(const char* line, void (*sink)(void*, const char*, u32), void* ctx);
bool desk_host_power(bool restart);
bool desk_host_moon(const char* name, u8* phase, char* why, u32 cap);
bool desk_host_tell(const char* word, const char* name);
u32 desk_host_sound(bool* there, u8* loudness, char* words, u32 words_cap, bool* recording, char* line, u32 cap);
bool desk_host_hush();
bool desk_host_turn(bool up, u8* loudness);
void desk_host_comet(bool* there, char* bringing, char* offering, u32 cap);
bool desk_host_errand(u32 kind, const char* folder, u32 count, const char* const* words);
bool desk_host_recall();
bool desk_host_windows();
bool desk_host_is_text();
bool desk_host_show(const char* what);
bool desk_host_hides(const char* name);
bool desk_host_picture(const char* path, const char* name);

}
