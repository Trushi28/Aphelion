#pragma once
#include <cosmos/types.hpp>
#include <cosmos/lens_channel.hpp>

namespace userland {

struct Process;

struct Image {
    const u8* code;
    u64 code_bytes;
    u64 entry_offset;
    u32 data_pages;
    const u8* data = nullptr;
    u64 data_bytes = 0;
    u32 placement = 0;
};


bool supported();
void init_core(u32 core_index);

Process* launch(const char* name, const Image& image);
Process* launch_with(const char* name, const Image& image, lens::Table& from, lens::Lens handle);
Process* launch_file(const char* name, lens::Table& files, lens::Lens file, lens::Table* from, lens::Lens handle, i64* error, lens::Lens handle2 = lens::Lens());

struct Startup {
    const char* const* argv = nullptr;
    u32 argc = 0;
    const char* const* env = nullptr;
    u32 envc = 0;
    lens::Lens program;
    lens::Lens directory;
    lens::Lens input;
    lens::Lens output;
    lens::Lens work;
    lens::Lens errors;
    lens::Lens host;
    lens::Lens keys;
    lens::Lens sound;
    lens::Lens comet;
    lens::Lens panes;
    lens::Lens partner;
    u16 terminals = 0;
    u16 columns = 0;
    u16 rows = 0;
    lens::Lens* line = nullptr;
};

Process* launch_started(const char* name, lens::Table& table, lens::Lens file, const Startup& startup, i64* error);
u32 sweep_detached();
bool wait(Process* p, i32* status, u64 timeout_ms);
bool reap(Process* p);
bool kill(Process* p);

u32 pid_of(const Process* p);
u32 task_of(const Process* p);
u32 live_threads(const Process* p);
u32 live_handles(Process* p);
u32 threads_created(const Process* p);
u32 cores_used(const Process* p);
u64 frames_live();
u64 frames_quarantined();
u64 detached_reaped();
u32 live_processes();

void expect_nmis(u32 count);
u64 nmis_from_user();
u64 nmis_absorbed();

void spawn_selftest();
bool selftest_done();

namespace impl { u32 live_listings(); }

}
