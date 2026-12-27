#include <cosmos/clock.hpp>
#include <cosmos/desk_host.hpp>
#include <cosmos/halo.hpp>
#include <cosmos/helm.hpp>
#include <cosmos/input.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/panes.hpp>
#include <cosmos/serial.hpp>

namespace desk {

namespace {

constexpr u32 LOOK_MS = 200;
constexpr u64 SHORT_MS = 5000;
constexpr u64 HALO_PATIENCE_MS = 6000;
constexpr u32 MOST_FALLS = 3;
constexpr char MEMORY[] = "ram:/desk";

helm::Shell* g_shell;
bool g_waits;

bool show(const char* what) {
    if (what[0] != 'h') return helm::run_line(*g_shell, what) == 0;
    (void)helm::run_line(*g_shell, "wipe");
    g_waits = true;
    helm::talk(*g_shell);
    g_waits = false;
    g_shell->quit = false;
    return true;
}

helm::Visit stay(helm::Shell& sh) {
    lens::Lens at;
    (void)root(&at);
    g_shell = &sh;
    return helm::visit(sh, nebula::disk_is_mounted() ? "disk:/" : MEMORY, "desk", 0, nullptr, &show);
}

int cmd_desk(helm::Shell& sh, helm::Io& io, u32, char**) {
    if (g_waits) {
        sh.quit = true;
        return 0;
    }
    if (!io.out.terminal()) { helm::print_error(io, "the desk needs the whole screen, so it cannot be piped"); return 1; }
    io.out.flush();
    const helm::Visit v = stay(sh);
    if (v.note[0]) helm::print_error(io, v.note);
    return v.status;
}

constexpr helm::Command COMMANDS[] = {
    {"desk", "desk", "the desk: name what you want and it appears; `helm` there comes back here", &cmd_desk},
};

constexpr helm::Table TABLE{"desk", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

void wait_for_turn() {
    u64 since = clock::uptime_ms();
    while (halo::here() && !panes::away() && !input::pending()) {
        if (halo::running()) since = clock::uptime_ms();
        else if (clock::uptime_ms() - since >= HALO_PATIENCE_MS) return;
        orbital::sleep_ms(LOOK_MS);
    }
}

void loop(void*) {
    helm::Shell* sh = helm::open_shell();
    if (!sh) {
        serial::writeln("[desk] out of memory");
        return;
    }
    u32 falls = 0;
    for (;;) {
        wait_for_turn();
        const u64 began = clock::uptime_ms();
        const helm::Visit v = stay(*sh);
        if (clock::uptime_ms() - began >= SHORT_MS) falls = 0;
        serial::printf("[desk] ended with status %d%s%s\n", v.status, v.note[0] ? ": " : "", v.note);
        if (++falls < MOST_FALLS) continue;
        falls = 0;
        serial::writeln("[desk] does not stay up, so here is Helm");
        helm::talk(*sh);
        sh->quit = false;
    }
}

}

bool root(lens::Lens* out) {
    if (nebula::disk_is_mounted()) {
        *out = lens::boot_root("disk");
        return true;
    }
    static lens::Lens memory;
    if (memory.is_null()) {
        lens::Domain& d = lens::boot_domain();
        (void)lens::mkdir(d, lens::boot_root("ram"), "desk");
        lens::Result<lens::Lens> made = lens::open_at(d, lens::boot_root("ram"), "desk", lens::Rights::all());
        if (made.ok()) memory = made.value();
    }
    *out = memory;
    return !memory.is_null();
}

void register_command() { helm::register_table(&TABLE); }

bool spawn() { return orbital::spawn("desk", &loop, nullptr) != nullptr; }

}
