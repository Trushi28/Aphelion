#include "keeper.hpp"
#include <cosmos/chorus.hpp>
#include <cosmos/comet.hpp>
#include <cosmos/moons.hpp>
#include <cosmos/panes.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/serial.hpp>

namespace moons {

namespace {

Table g_table;

userland::Keeper g_keeper{
    "moons",
    "moonwatch",
    [] { return nebula::disk_is_mounted(); },
    [](userland::Keeper& k, userland::Startup* s) {
        using lens::Right;
        lens::Result<lens::Lens> disk = lens::delegate(lens::boot_domain(), lens::boot_root("disk"), k.handles->domain, lens::RIGHTS_READ_WRITE | Right::Execute | Right::Delegate);
        if (disk.ok()) s->work = disk.value();
        userland::Hold table(k.handles->lock);
        s->sound = chorus::give(*k.handles);
        s->comet = comet::give(*k.handles);
        s->panes = panes::give(*k.handles);
        return disk.ok();
    },
    nullptr,
    [](const char* text, u32 bytes) { return g_table.hear(text, bytes); },
    [] { g_table.count = 0; },
};

}

bool spawn() { return g_keeper.spawn(); }
bool running() { return g_keeper.alive(); }
u64 news() { return g_keeper.news(); }

bool look(const char* name, Row* out) {
    userland::Hold hold(g_keeper.lock);
    const Row* r = g_table.find(name);
    if (r) *out = *r;
    return r != nullptr;
}

u32 list(Row* out, u32 most) {
    userland::Hold hold(g_keeper.lock);
    const u32 n = g_table.count < most ? g_table.count : most;
    for (u32 i = 0; i < n; ++i) out[i] = g_table.row[i];
    return n;
}

bool tell(const char* word, const char* name) {
    char text[lens::channel::MAX_BYTES];
    u32 n = 0;
    const char* const parts[] = { word, "\t", name };
    for (const char* s : parts) {
        for (; *s; ++s) {
            if (n == sizeof(text)) return false;
            text[n++] = *s;
        }
    }
    return g_keeper.tell(text, n);
}

void settle() { g_keeper.settle("settle\t"); }

}
