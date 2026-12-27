#include <cosmos/chorus.hpp>
#include <cosmos/comet.hpp>
#include <cosmos/halo.hpp>
#include <cosmos/panes.hpp>
#include <cosmos/userland_apps.hpp>
#include <cosmos/userland.hpp>
#include <cosmos/lens_channel.hpp>
#include <cosmos/startup.hpp>
#include <cosmos/elf.hpp>
#include <cosmos/macho.hpp>
#include <cosmos/apx.hpp>
#include <cosmos/pe.hpp>
#include <cosmos/userabi.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/serial.hpp>

extern "C" const u8 apx_hello_start[];
extern "C" const u8 apx_hello_end[];
extern "C" const u8 apx_echo_start[];
extern "C" const u8 apx_echo_end[];
extern "C" const u8 apx_pehost_start[];
extern "C" const u8 apx_pehost_end[];
extern "C" const u8 apx_pehost32_start[];
extern "C" const u8 apx_pehost32_end[];
extern "C" const u8 apx_elfhost_start[];
extern "C" const u8 apx_elfhost_end[];
extern "C" const u8 apx_sysfuzz_start[];
extern "C" const u8 apx_sysfuzz_end[];
extern "C" const u8 apx_moons_start[];
extern "C" const u8 apx_moons_end[];
extern "C" const u8 apx_chorus_start[];
extern "C" const u8 apx_chorus_end[];
extern "C" const u8 apx_hear_start[];
extern "C" const u8 apx_hear_end[];
extern "C" const u8 apx_record_start[];
extern "C" const u8 apx_record_end[];
extern "C" const u8 apx_comet_start[];
extern "C" const u8 apx_comet_end[];
extern "C" const u8 apx_cornea_start[];
extern "C" const u8 apx_cornea_end[];
extern "C" const u8 apx_halo_start[];
extern "C" const u8 apx_halo_end[];
extern "C" const u8 apx_scroll_start[];
extern "C" const u8 apx_scroll_end[];
extern "C" const u8 apx_visit_start[];
extern "C" const u8 apx_visit_end[];
extern "C" const u8 apx_helm_start[];
extern "C" const u8 apx_helm_end[];
extern "C" const u8 apx_snake_start[];
extern "C" const u8 apx_snake_end[];
extern "C" const u8 apx_pacman_start[];
extern "C" const u8 apx_pacman_end[];
extern "C" const u8 apx_music_start[];
extern "C" const u8 apx_music_end[];
extern "C" const u8 apx_settings_start[];
extern "C" const u8 apx_settings_end[];
extern "C" const u8 apx_desk_start[];
extern "C" const u8 apx_desk_end[];
extern "C" const u8 apx_sextant_start[];
extern "C" const u8 apx_sextant_end[];
extern "C" const u8 apx_bring_start[];
extern "C" const u8 apx_bring_end[];
extern "C" const u8 apx_knock_start[];
extern "C" const u8 apx_knock_end[];
extern "C" const u8 apx_offer_start[];
extern "C" const u8 apx_offer_end[];
extern "C" const u8 pe_console_start[];
extern "C" const u8 pe_console_end[];
extern "C" const u8 pe_k32_start[];
extern "C" const u8 pe_k32_end[];
extern "C" const u8 pe_teb_start[];
extern "C" const u8 pe_teb_end[];
extern "C" const u8 pe_tlscb_start[];
extern "C" const u8 pe_tlscb_end[];
extern "C" const u8 pe_stdio_start[];
extern "C" const u8 pe_stdio_end[];
extern "C" const u8 pe_crt_start[];
extern "C" const u8 pe_crt_end[];
extern "C" const u8 pe_ucrt_start[];
extern "C" const u8 pe_ucrt_end[];
extern "C" const u8 pe_dllmath_start[];
extern "C" const u8 pe_dllmath_end[];
extern "C" const u8 pe_dllchain_start[];
extern "C" const u8 pe_dllchain_end[];
extern "C" const u8 pe_dllplug_start[];
extern "C" const u8 pe_dllplug_end[];
extern "C" const u8 pe_dllfail_start[];
extern "C" const u8 pe_dllfail_end[];
extern "C" const u8 pe_dyn_start[];
extern "C" const u8 pe_dyn_end[];
extern "C" const u8 pe_sysio_start[];
extern "C" const u8 pe_sysio_end[];
extern "C" const u8 pe_argv_start[];
extern "C" const u8 pe_argv_end[];
extern "C" const u8 pe_files_start[];
extern "C" const u8 pe_files_end[];
extern "C" const u8 pe32_argv_start[];
extern "C" const u8 pe32_argv_end[];
extern "C" const u8 pe32_procs_start[];
extern "C" const u8 pe32_procs_end[];
extern "C" const u8 pe32_typing_start[];
extern "C" const u8 pe32_typing_end[];
extern "C" const u8 pe_threads_start[];
extern "C" const u8 pe_threads_end[];
extern "C" const u8 pe_except_start[];
extern "C" const u8 pe_except_end[];
extern "C" const u8 pe_gnucxx_start[];
extern "C" const u8 pe_gnucxx_end[];
extern "C" const u8 pe_memory_start[];
extern "C" const u8 pe_memory_end[];
extern "C" const u8 elf_linux_start[];
extern "C" const u8 elf_linux_end[];
extern "C" const u8 elf_linuxpie_start[];
extern "C" const u8 elf_linuxpie_end[];
extern "C" const u8 elf_linux32_start[];
extern "C" const u8 elf_linux32_end[];
extern "C" const u8 mac_suite_start[];
extern "C" const u8 mac_suite_end[];
extern "C" const u8 mac_base_start[];
extern "C" const u8 mac_base_end[];
extern "C" const u8 mac_extra_start[];
extern "C" const u8 mac_extra_end[];
extern "C" const u8 mac_plugin_start[];
extern "C" const u8 mac_plugin_end[];
extern "C" const u8 pe_procs_start[];
extern "C" const u8 pe_procs_end[];
extern "C" const u8 pe_typing_start[];
extern "C" const u8 pe_typing_end[];
extern "C" const u8 pe_snake_start[];
extern "C" const u8 pe_snake_end[];
extern "C" const u8 pe_pacman_start[];
extern "C" const u8 pe_pacman_end[];
extern "C" const u8 pe_dlldata_start[];
extern "C" const u8 pe_dlldata_end[];
extern "C" const u8 pe_dlllate_start[];
extern "C" const u8 pe_dlllate_end[];
extern "C" const u8 pe_thrdll_start[];
extern "C" const u8 pe_thrdll_end[];

namespace userland::apps {

namespace {

struct Entry {
    const char* name;
    const u8* begin;
    const u8* end;
};

const Entry ENTRIES[] = {
    { "hello", apx_hello_start, apx_hello_end },
    { "echo", apx_echo_start, apx_echo_end },
    { "pehost", apx_pehost_start, apx_pehost_end },
    { "pehost32", apx_pehost32_start, apx_pehost32_end },
    { "elfhost", apx_elfhost_start, apx_elfhost_end },
    { "sysfuzz", apx_sysfuzz_start, apx_sysfuzz_end },
    { "moons", apx_moons_start, apx_moons_end },
    { "chorus", apx_chorus_start, apx_chorus_end },
    { "hear", apx_hear_start, apx_hear_end },
    { "record", apx_record_start, apx_record_end },
    { "comet", apx_comet_start, apx_comet_end },
    { "cornea", apx_cornea_start, apx_cornea_end },
    { "halo", apx_halo_start, apx_halo_end },
    { "scroll", apx_scroll_start, apx_scroll_end },
    { "visit", apx_visit_start, apx_visit_end },
    { "music", apx_music_start, apx_music_end },
    { "helm", apx_helm_start, apx_helm_end },
    { "snake", apx_snake_start, apx_snake_end },
    { "pacman", apx_pacman_start, apx_pacman_end },
    { "settings", apx_settings_start, apx_settings_end },
    { "desk", apx_desk_start, apx_desk_end },
    { "sextant", apx_sextant_start, apx_sextant_end },
    { "bring", apx_bring_start, apx_bring_end },
    { "knock", apx_knock_start, apx_knock_end },
    { "offer", apx_offer_start, apx_offer_end },
    { "linux.elf", elf_linux_start, elf_linux_end },
    { "linuxpie.elf", elf_linuxpie_start, elf_linuxpie_end },
    { "linux32.elf", elf_linux32_start, elf_linux32_end },
    { "macos", mac_suite_start, mac_suite_end },
    { "libbase.dylib", mac_base_start, mac_base_end },
    { "libextra.dylib", mac_extra_start, mac_extra_end },
    { "plugin.dylib", mac_plugin_start, mac_plugin_end },
    { "console.exe", pe_console_start, pe_console_end },
    { "k32.exe", pe_k32_start, pe_k32_end },
    { "teb.exe", pe_teb_start, pe_teb_end },
    { "tlscb.exe", pe_tlscb_start, pe_tlscb_end },
    { "stdio.exe", pe_stdio_start, pe_stdio_end },
    { "crt.exe", pe_crt_start, pe_crt_end },
    { "ucrt.exe", pe_ucrt_start, pe_ucrt_end },
    { "dllmath.dll", pe_dllmath_start, pe_dllmath_end },
    { "dllchain.dll", pe_dllchain_start, pe_dllchain_end },
    { "dllplug.dll", pe_dllplug_start, pe_dllplug_end },
    { "dllfail.dll", pe_dllfail_start, pe_dllfail_end },
    { "dyn.exe", pe_dyn_start, pe_dyn_end },
    { "sysio.exe", pe_sysio_start, pe_sysio_end },
    { "argv.exe", pe_argv_start, pe_argv_end },
    { "files.exe", pe_files_start, pe_files_end },
    { "threads.exe", pe_threads_start, pe_threads_end },
    { "argv32.exe", pe32_argv_start, pe32_argv_end },
    { "procs32.exe", pe32_procs_start, pe32_procs_end },
    { "typing32.exe", pe32_typing_start, pe32_typing_end },
    { "thrdll.dll", pe_thrdll_start, pe_thrdll_end },
    { "except.exe", pe_except_start, pe_except_end },
    { "gnucxx.exe", pe_gnucxx_start, pe_gnucxx_end },
    { "memory.exe", pe_memory_start, pe_memory_end },
    { "procs.exe", pe_procs_start, pe_procs_end },
    { "typing.exe", pe_typing_start, pe_typing_end },
    { "snake.exe", pe_snake_start, pe_snake_end },
    { "pacman.exe", pe_pacman_start, pe_pacman_end },
    { "dlldata.dll", pe_dlldata_start, pe_dlldata_end },
    { "dlllate.dll", pe_dlllate_start, pe_dlllate_end },
};

constexpr const char* DIRECTORY = "apps";
constexpr usize OUTPUT_PIPE_BYTES = 16384;
constexpr u32 READ_BYTES = 512;
constexpr u32 READS_PER_TURN = 2 * OUTPUT_PIPE_BYTES / READ_BYTES;
constexpr u64 POLL_MS = 40;
constexpr u64 KILL_PATIENCE_MS = 4000;
constexpr usize KEY_PIPE_BYTES = 4096;
constexpr u32 KEY_CHUNK = 64;
constexpr u64 KEY_POLL_MS = 8;
constexpr u64 INTERRUPT_PATIENCE_MS = 1000;
constexpr u8 INTERRUPT_KEY = 3;

class Session {
public:
    Session() : table_(static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)))) {
        if (table_) new (table_) lens::Table();
    }
    ~Session() {
        if (!table_) return;
        lens::close_all(table_->domain);
        kheap::free(table_);
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    bool ok() const { return table_ != nullptr; }
    lens::Table& table() { return *table_; }
    lens::Domain& domain() { return table_->domain; }

private:
    lens::Table* table_;
};

struct Pointers {
    const char** items;
    explicit Pointers(u32 count) : items(static_cast<const char**>(kheap::alloc(count * sizeof(const char*)))) {}
    ~Pointers() { if (items) kheap::free(items); }
    Pointers(const Pointers&) = delete;
    Pointers& operator=(const Pointers&) = delete;
};

struct Relay {
    Emit emit;
    void* ctx;
    char line[256];
    u32 held;
    u8 chunk[READ_BYTES];
    usize have;
    usize done;
};

void relay_flush(Relay& r) {
    if (r.held && r.emit) r.emit(r.ctx, r.line, r.held);
    r.held = 0;
}

void relay_chunk(Relay& r) {
    while (r.done < r.have) {
        const char c = static_cast<char>(r.chunk[r.done++]);
        r.line[r.held++] = c;
        if (c == '\n' || r.held == sizeof(r.line)) relay_flush(r);
    }
}

enum class Pull { Nothing, Some, End };

template <typename Before>
Pull pull(lens::Domain& d, lens::Lens from, Relay& r, Before before) {
    for (u32 turn = 0; turn < READS_PER_TURN; ++turn) {
        lens::Result<usize> got = lens::read(d, from, 0, lens::Bytes(r.chunk, sizeof(r.chunk)));
        if (!got.ok() && got.status() == lens::Status::NotReady) return turn ? Pull::Some : Pull::Nothing;
        if (!got.ok() || got.value() == 0) return Pull::End;
        r.have = got.value();
        r.done = 0;
        before();
        relay_chunk(r);
    }
    return Pull::Some;
}

Pull pull(lens::Domain& d, lens::Lens from, Relay& r) { return pull(d, from, r, [] {}); }

class Keys {
public:
    Keys(lens::Domain& d, const Terminal* terminal, void* ctx) : domain_(d), terminal_(terminal), ctx_(ctx) {}

    bool wanted() const { return terminal_ != nullptr; }

    bool open(lens::Lens* reader) {
        if (!lens::make_pipe(domain_, KEY_PIPE_BYTES, reader, &writer_).ok()) return false;
        lens::Result<lens::Lens> twin = lens::delegate(domain_, *reader, domain_, lens::Right::Read);
        if (!twin.ok()) return false;
        twin_ = twin.value();
        return true;
    }

    bool feed() {
        for (;;) {
            if (!held_) {
                const Press press = terminal_->next(ctx_, chunk_, sizeof(chunk_), &held_);
                if (press == Press::Stop) return false;
                if (press == Press::None) held_ = 0;
                if (!held_) break;
                for (u32 i = 0; i < held_; ++i) {
                    if (chunk_[i] != INTERRUPT_KEY || asked_) continue;
                    asked_ = sent_ + i + 1;
                    asked_at_ = clock::uptime_ms();
                }
            }
            lens::Result<usize> put = lens::write(domain_, writer_, 0, lens::ConstBytes(chunk_, held_));
            const u32 taken = put.ok() ? static_cast<u32>(put.value()) : 0;
            sent_ += taken;
            held_ -= taken;
            if (held_ && taken) mem::move(chunk_, chunk_ + taken, held_);
            if (held_) break;
        }
        if (!asked_) return true;
        if (sent_ >= asked_ && sent_ - waiting() >= asked_) asked_ = 0;
        return !asked_ || clock::uptime_ms() - asked_at_ < INTERRUPT_PATIENCE_MS;
    }

    void forgive() { asked_ = 0; }

    void finish() {
        u64 left = waiting() + held_;
        if (asked_ && sent_ + held_ - asked_ < left) left = sent_ + held_ - asked_;
        if (left && terminal_->unread) terminal_->unread(ctx_, static_cast<u32>(left));
    }

private:
    u64 waiting() {
        lens::Result<u64> left = lens::waiting_in(domain_, twin_);
        return left.ok() ? left.value() : 0;
    }

    lens::Domain& domain_;
    const Terminal* terminal_;
    void* ctx_;
    lens::Lens writer_;
    lens::Lens twin_;
    u8 chunk_[KEY_CHUNK] = {};
    u32 held_ = 0;
    u64 sent_ = 0;
    u64 asked_ = 0;
    u64 asked_at_ = 0;
};

bool plain_name(const char* name) {
    if (!name || !name[0]) return false;
    for (u32 i = 0; name[i]; ++i) {
        if (i >= 48 || name[i] == '/' || name[i] == ':' || name[i] == '\\') return false;
    }
    return true;
}

constexpr u32 NAME_CAP = 56;

bool is_shell(const Request& request, const char* host, const char* name) {
    if (!request.terminal || request.folder_domain || request.alone || host) return false;
    constexpr const char* SHELLS[] = {"halo", "desk"};
    for (const char* shell : SHELLS)
        if (cstr::equal(name, shell)) return true;
    return false;
}

bool has_dot(const char* name) {
    for (u32 i = 0; name[i]; ++i) {
        if (name[i] == '.') return true;
    }
    return false;
}

void with_suffix(const char* name, char* out) {
    u32 n = 0;
    while (name[n] && n + 1 < NAME_CAP) {
        out[n] = name[n];
        ++n;
    }
    out[n] = 0;
    if (!has_dot(name)) {
        const char suffix[] = ".exe";
        for (u32 i = 0; i < sizeof(suffix) && n + i < NAME_CAP; ++i) out[n + i] = suffix[i];
        out[NAME_CAP - 1] = 0;
    }
}

constexpr const char* WINDOWS_HOST = "pehost";
constexpr const char* NARROW_HOST = "pehost32";

const char* host_of(const u8* magic, usize have) {
    if (have >= 2 && magic[0] == 'M' && magic[1] == 'Z') return WINDOWS_HOST;
    if (elf::looks_like(magic, have) || macho::looks_like(magic, have)) return "elfhost";
    return nullptr;
}

bool probe_program(lens::Domain& d, lens::Lens dir, const char* name, char* canon, const char** host) {
    char suffixed[NAME_CAP];
    with_suffix(name, suffixed);
    const char* tries[2] = { name, suffixed };
    for (const char* candidate : tries) {
        lens::Result<lens::Lens> probe = lens::open_at(d, dir, candidate, lens::Right::Read);
        if (!probe.ok()) continue;
        u32 n = 0;
        while (candidate[n] && n + 1 < NAME_CAP) {
            canon[n] = candidate[n];
            ++n;
        }
        canon[n] = 0;
        u8 magic[8] = {};
        lens::Result<usize> got = lens::read(d, probe.value(), 0, lens::Bytes(magic, sizeof(magic)));
        *host = got.ok() ? host_of(magic, got.value()) : nullptr;
        if (*host && magic[0] == 'M' && pe::narrow_program([&](u64 at, u8* to, usize n) {
                lens::Result<usize> r = lens::read(d, probe.value(), at, lens::Bytes(to, n));
                return r.ok() ? r.value() : 0;
            }))
            *host = NARROW_HOST;
        return true;
    }
    return false;
}

bool root_of(lens::Domain& d, lens::Lens* out) {
    lens::Result<lens::Lens> r = lens::delegate(lens::boot_domain(), lens::boot_root("ram"), d, lens::Rights::all());
    if (!r.ok()) return false;
    *out = r.value();
    return true;
}

}

bool runnable(const u8* head, usize bytes) {
    return host_of(head, bytes) != nullptr || (bytes >= sizeof(apx::MAGIC) && mem::compare(head, &apx::MAGIC, sizeof(apx::MAGIC)) == 0);
}

bool exists(const char* name) {
    if (!supported() || !plain_name(name)) return false;
    Session session;
    if (!session.ok()) return false;
    bool found = false;
    lens::Lens root;
    if (root_of(session.domain(), &root)) {
        lens::Result<lens::Lens> dir = lens::open_at(session.domain(), root, DIRECTORY, lens::Right::Read);
        char canon[NAME_CAP];
        const char* host = nullptr;
        found = dir.ok() && probe_program(session.domain(), dir.value(), name, canon, &host);
    }
    return found;
}

bool install() {
    Session session;
    if (!session.ok()) return false;
    bool ok = false;
    lens::Lens root;
    if (root_of(session.domain(), &root)) {
        (void)lens::remove_tree(session.domain(), root, DIRECTORY);
        ok = lens::mkdir(session.domain(), root, DIRECTORY).ok();
        if (ok) {
            lens::Result<lens::Lens> dir = lens::open_at(session.domain(), root, DIRECTORY, lens::Rights::all());
            ok = dir.ok();
            const u64 now = clock::now_ms();
            for (const Entry& e : ENTRIES) {
                if (!ok) break;
                ok = lens::put(session.domain(), dir.value(), e.name, lens::ConstBytes(e.begin, static_cast<usize>(e.end - e.begin))).ok();
                lens::Result<lens::Lens> file = ok ? lens::open_at(session.domain(), dir.value(), e.name, lens::Right::Write) : lens::Result<lens::Lens>::fail(lens::Status::NotFound);
                if (!file.ok()) continue;
                (void)lens::set_time(session.domain(), file.value(), now);
                (void)lens::close(session.domain(), file.value());
            }
        }
    }
    serial::printf("[apps] %s the bundled programs in ram:/%s\n", ok ? "installed" : "could not install", DIRECTORY);
    return ok;
}

Report run(const char* name, Emit emit, Interrupted interrupted, void* ctx) {
    Request request;
    request.name = name;
    request.emit = emit;
    request.interrupted = interrupted;
    request.ctx = ctx;
    return run(request);
}

namespace {

struct Player {
    const Request& request;
    lens::Domain& domain;
    lens::Lens output;
    Relay& relay;
};

bool show(void* ctx, const char* what) {
    Player& p = *static_cast<Player*>(ctx);
    relay_chunk(p.relay);
    while (pull(p.domain, p.output, p.relay) == Pull::Some) {}
    relay_flush(p.relay);
    return p.request.show && (!what[0] || p.request.show(what));
}

}

Report run(const Request& request) {
    const char* name = request.name;
    Emit emit = request.emit;
    Interrupted interrupted = request.interrupted;
    void* ctx = request.ctx;
    Report report{ Outcome::Finished, 0, 0 };
    if (!supported()) {
        report.outcome = Outcome::Unavailable;
        return report;
    }
    if (!plain_name(name)) {
        report.outcome = Outcome::BadName;
        return report;
    }
    if (request.input_length > MAX_INPUT || (request.input_length && !request.input)) {
        report.outcome = Outcome::InputTooLarge;
        return report;
    }
    u32 argc = 0;
    if (request.arg_count > startup::MAX_ARGS - 1 || (request.arg_count && !request.args)) {
        report.outcome = Outcome::BadArguments;
        return report;
    }
    Pointers list(request.arg_count + 1);
    const char** argv = list.items;
    if (!argv) {
        report.outcome = Outcome::LaunchFailed;
        report.error = userabi::ERR_LIMIT;
        return report;
    }
    char canon[NAME_CAP];
    with_suffix(name, canon);
    argv[argc++] = canon;
    for (u32 i = 0; i < request.arg_count; ++i) {
        if (!request.args[i]) {
            report.outcome = Outcome::BadArguments;
            return report;
        }
        argv[argc++] = request.args[i];
    }
    {
        startup::Strings strings;
        strings.argv = argv;
        strings.argc = argc;
        strings.env = request.env;
        strings.envc = request.env_count;
        u32 bytes = 0;
        if (startup::measure(strings, &bytes) != startup::OK) {
            report.outcome = Outcome::BadArguments;
            return report;
        }
    }
    Session session;
    if (!session.ok()) {
        report.outcome = Outcome::LaunchFailed;
        report.error = userabi::ERR_LIMIT;
        return report;
    }
    lens::Lens root;
    lens::Lens apps;
    lens::Lens dir;
    bool have_dir = false;
    if (root_of(session.domain(), &root)) {
        lens::Result<lens::Lens> d = lens::open_at(session.domain(), root, DIRECTORY, lens::Rights::all());
        if (d.ok()) {
            apps = dir = d.value();
            have_dir = true;
        }
    }
    constexpr lens::Rights FOLDER_RIGHTS = lens::Right::Read | lens::Right::Enumerate | lens::Right::Execute | lens::Right::Delegate;
    if (request.folder_domain) {
        lens::Result<lens::Rights> have = lens::rights_of(*request.folder_domain, request.folder);
        if (have.ok()) {
            lens::Result<lens::Lens> d = lens::delegate(*request.folder_domain, request.folder, session.domain(), have.value() & FOLDER_RIGHTS);
            have_dir = have_dir && d.ok();
            if (d.ok()) dir = d.value();
        } else {
            have_dir = false;
        }
    }
    const char* host_name = nullptr;
    bool found = false;
    if (have_dir) found = probe_program(session.domain(), dir, name, canon, &host_name);
    if (!found) {
        report.outcome = Outcome::NotFound;
        return report;
    }

    Startup begin;
    begin.argv = argv;
    begin.argc = argc;
    begin.env = request.env;
    begin.envc = request.env_count;
    bool prepared = true;
    lens::Result<lens::Lens> cwd = request.folder_domain ? lens::delegate(session.domain(), dir, session.domain(), FOLDER_RIGHTS)
                                                         : lens::open_at(session.domain(), root, DIRECTORY, FOLDER_RIGHTS);
    prepared = cwd.ok();
    if (prepared) begin.directory = cwd.value();
    if (prepared && request.work_domain && !request.work.is_null()) {
        lens::Result<lens::Rights> have = lens::rights_of(*request.work_domain, request.work);
        if (have.ok()) {
            lens::Rights mine = have.value() & (lens::RIGHTS_READ_WRITE | lens::Right::Execute | lens::Right::Delegate);
            if (is_shell(request, host_name, canon)) mine = mine | (have.value() & lens::Right::Freeze);
            lens::Result<lens::Lens> work = lens::delegate(*request.work_domain, request.work, session.domain(), mine);
            if (work.ok()) begin.work = work.value();
        }
    }
    if (prepared && request.input) {
        lens::Lens reader, writer;
        usize size = request.input_length ? request.input_length : 1;
        prepared = lens::make_pipe(session.domain(), size, &reader, &writer).ok();
        if (prepared && request.input_length) {
            lens::Result<usize> put = lens::write(session.domain(), writer, 0, lens::ConstBytes(reinterpret_cast<const u8*>(request.input), request.input_length));
            prepared = put.ok() && put.value() == request.input_length;
        }
        if (prepared) {
            prepared = lens::close(session.domain(), writer).ok();
            begin.input = reader;
        }
    }

    if (prepared) begin.sound = chorus::give(session.table());
    if (prepared && !request.alone) begin.comet = comet::give(session.table());
    if (prepared && !request.alone) begin.panes = panes::give(session.table());

    Keys keys(session.domain(), request.terminal, ctx);
    if (prepared && keys.wanted()) {
        prepared = keys.open(&begin.keys);
        begin.terminals = request.input ? 0 : startup::FLAG_TERMINAL_INPUT;
    }
    if (request.terminal) {
        begin.terminals |= startup::FLAG_TERMINAL_OUTPUT | startup::FLAG_TERMINAL_ERRORS;
        begin.columns = request.terminal->columns;
        begin.rows = request.terminal->rows;
    }

    lens::Lens output;
    if (prepared) prepared = lens::make_pipe(session.domain(), OUTPUT_PIPE_BYTES, &output, &begin.output).ok();

    Process* p = nullptr;
    i64 error = -1;
    lens::Lens launched;
    const char* label = nullptr;
    if (prepared && host_name) {
        lens::Result<lens::Lens> host = lens::open_at(session.domain(), apps, host_name, lens::Right::Read | lens::Right::Execute);
        lens::Result<lens::Lens> prog = lens::open_at(session.domain(), dir, canon, lens::Right::Read | lens::Right::Delegate);
        lens::Result<lens::Lens> own = lens::open_at(session.domain(), apps, host_name, lens::Right::Read | lens::Right::Execute | lens::Right::Delegate);
        if (host.ok() && prog.ok() && own.ok()) {
            begin.program = prog.value();
            begin.host = own.value();
            const char* other = host_name == WINDOWS_HOST ? NARROW_HOST : host_name == NARROW_HOST ? WINDOWS_HOST : nullptr;
            if (other) {
                lens::Result<lens::Lens> partner = lens::open_at(session.domain(), apps, other, lens::Right::Read | lens::Right::Execute | lens::Right::Delegate);
                if (partner.ok()) begin.partner = partner.value();
            }
            launched = host.value();
            label = host_name;
        }
    } else if (prepared) {
        lens::Result<lens::Lens> file = lens::open_at(session.domain(), dir, canon, lens::Right::Read | lens::Right::Execute);
        if (file.ok()) launched = file.value();
    }
    lens::Lens line;
    halo::Ear ear;
    if (is_shell(request, host_name, canon)) begin.line = &line;
    if (!launched.is_null()) {
        p = launch_started(label, session.table(), launched, begin, &error);
    }
    if (!p) {
        report.outcome = Outcome::LaunchFailed;
        report.error = error;
        return report;
    }

    Relay relay{ emit, ctx, {}, 0, {}, 0, 0 };
    Player player{ request, session.domain(), output, relay };
    const auto listen = [&] {
        if (!line.is_null()) halo::attend(session.table(), line, ear, halo::Stage{ &show, &player });
    };
    bool open = true;
    bool finished = false;
    bool killed = false;
    u64 killed_at = 0;
    i32 status = -1;
    for (;;) {
        listen();
        Pull got = open ? pull(session.domain(), output, relay, listen) : Pull::Nothing;
        if (got == Pull::End) {
            open = false;
            relay_flush(relay);
        }
        if (request.terminal) relay_flush(relay);
        const u64 turn = keys.wanted() ? KEY_POLL_MS : POLL_MS;
        finished = wait(p, &status, open ? 0 : turn);
        if (finished) {
            if (open) (void)pull(session.domain(), output, relay);
            relay_flush(relay);
            break;
        }
        if (!killed && (keys.wanted() ? !keys.feed() : interrupted && interrupted(ctx))) {
            if (!line.is_null() && halo::ask_to_stop(session.table(), line, ear)) {
                keys.forgive();
                continue;
            }
            killed = true;
            killed_at = clock::uptime_ms();
            (void)kill(p);
        }
        if (killed && clock::uptime_ms() - killed_at >= KILL_PATIENCE_MS) break;
        if (open && got == Pull::Nothing) {
            lens::Wait more{ output, lens::Ready::Readable, lens::Readiness() };
            if (!lens::await(session.domain(), &more, 1, turn).ok()) relay_flush(relay);
        }
    }
    if (finished) (void)reap(p);
    if (keys.wanted()) keys.finish();
    report.outcome = killed ? Outcome::Interrupted : Outcome::Finished;
    report.status = status;
    return report;
}

}
