#pragma once
#include <cosmos/types.hpp>

namespace orbital {

struct Satellite;
Satellite* spawn(const char* name, void (*entry)(void*), void* arg);

class Mutex {
public:
    void lock() { ++locks; }
    void unlock() { ++unlocks; }
    int locks = 0;
    int unlocks = 0;
};

}
