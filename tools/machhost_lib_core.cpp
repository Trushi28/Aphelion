#include "machhost/exports.hpp"

extern "C" const void* mach_find(const char* name) { return mach::dyld::find_system(name); }

extern "C" bool mach_set_up(char** env) {
    using namespace mach;
    static bool ready = false;
    if (ready) return true;
    g_environ = env;
    start_main_thread(reinterpret_cast<u64>(__builtin_frame_address(0)));
    start_streams();
    g_program_name = "test";
    return ready = index_exports();
}
