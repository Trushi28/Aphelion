#include <aphelion.hpp>
#include <begin.hpp>
#include <song.hpp>
#include "calls.hpp"

asm(R"(
.text
.globl elfhost_trap_entry
.type elfhost_trap_entry,@function
elfhost_trap_entry:
    subq $520, %rsp
    fxsave64 (%rsp)
    movq %rdi, %rbx
    movq %rsp, %rsi
    callq elfhost_trap
    fxrstor64 (%rsp)
    movq %rbx, %rdi
    movl $43, %eax
    syscall
    ud2
.size elfhost_trap_entry, .-elfhost_trap_entry
.globl elfhost_enter
.type elfhost_enter,@function
elfhost_enter:
    fxrstor64 (%rsi)
    movl $43, %eax
    syscall
    ud2
.size elfhost_enter, .-elfhost_enter
)");

asm(R"(
.section .rodata
.balign 16
machhost_file:
.incbin "machhost.elf"
machhost_file_end:
.text
)");

static_assert(userabi::SYS_TRAP_RETURN == 43);

extern "C" const u8 elfhost_trap_entry[];
extern "C" const u8 __code_end[];
extern "C" u8 __data_begin[];
extern "C" u8 __data_end[];
extern "C" const u8 machhost_file[];
extern "C" const u8 machhost_file_end[];
extern "C" [[noreturn]] void elfhost_enter(trapabi::Record* record, const u8* floating);

namespace {

constexpr u64 CODE_AT = userabi::HIGH_CODE_BASE;

begin::Start g_start;
alignas(16) u8 g_main_stack[lx::HOST_STACK];

void say(const char* text) { output::write_error(text, length_of(text)); }

void complain(const char* program, const char* why) {
    say("[elfhost] ");
    say(program);
    say(": ");
    say(why);
    say("\n");
}

}

namespace os {

i64 handle_close(u64 handle) { return sys::handle_close(handle); }
i64 handle_copy(u64 handle, u64 rights, u64* out) { return sys::handle_narrow(handle, rights, out); }
i64 handle_info(u64 handle) { return sys::handle_info(handle); }
i64 handle_wait(handleabi::WaitEntry* entries, u64 count, u64 timeout_ms) { return sys::handle_wait(entries, count, timeout_ms); }
i64 pipe_create(u64 bytes, u64* pair) { return sys::pipe_create(bytes, pair); }
i64 cord_create(u64 bytes, u64 flags, u64* pair) { return sys::cord_create(bytes, flags, pair); }
i64 cord_finish(u64 cord, u64 how) { return sys::cord_finish(cord, how); }

i64 object_create(u64 pages, u64* out) { return sys::vmo_create(pages, out); }
i64 object_map(u64 object, u64 address, u64 offset, u64 pages, u32 prot) { return sys::vm_map(object, address, offset, pages, prot); }
i64 object_pages(u64 object) { return sys::vmo_size(object); }
i64 channel_create(u64* pair) { return sys::channel_create(pair); }
i64 channel_send(u64 channel, const void* bytes, u64 length, const u64* handles, u64 count) { return sys::channel_send(channel, bytes, length, handles, count); }
i64 channel_recv(u64 channel, void* bytes, u64 capacity, u64* handles, u64 room, bool wait) { return sys::channel_recv(channel, bytes, capacity, handles, room, wait ? handleabi::RECV_BLOCK : 0); }
Image image() { return { reinterpret_cast<u64>(__data_begin), static_cast<u64>(__data_end - __data_begin) }; }
u64 main_stack() { return reinterpret_cast<u64>(g_main_stack) + sizeof(g_main_stack); }

i64 memory_map(u64 address, u64 pages, u32 prot) {
    u64 object = 0;
    i64 e = sys::vmo_create(pages, &object);
    if (e != 0) return e;
    i64 at = sys::vm_map(object, address, 0, pages, prot);
    sys::handle_close(object);
    if (address == 0) return at;
    return at == static_cast<i64>(address) ? 0 : at < 0 ? at : userabi::ERR_INVAL;
}

i64 memory_unmap(u64 address, u64 pages) { return sys::vm_unmap(address, pages); }
i64 memory_protect(u64 address, u64 pages, u32 prot) { return sys::vm_protect(address, pages, prot); }

i64 file_open(u64 dir, const char* path, u64 length, u64 rights, u64* out) { return sys::file_open(dir, path, length, rights, out); }
i64 file_create(u64 dir, const char* path, u64 length, u64 rights, u64 flags, u64* out) { return sys::file_create(dir, path, length, rights, flags, out); }
i64 file_unlink(u64 dir, const char* path, u64 length, u64 flags) { return sys::file_unlink(dir, path, length, flags); }
i64 file_rename(u64 dir, const char* from, u64 from_length, const char* to, u64 to_length, u64 flags) { return sys::file_rename(dir, from, from_length, to, to_length, flags); }
i64 file_resize(u64 file, u64 size) { return sys::file_resize(file, size); }
i64 file_set_time(u64 file, u64 mtime_ms) { return sys::file_set_time(file, mtime_ms); }
i64 file_stat(u64 file, fileabi::Stat* out) { return sys::file_stat(file, out); }
i64 file_read(u64 file, u64 offset, void* buffer, u64 length) { return sys::file_read(file, offset, buffer, length); }
i64 file_write(u64 file, u64 offset, const void* buffer, u64 length) { return sys::file_write(file, offset, buffer, length); }
i64 dir_list(u64 dir, u64* out) { return sys::dir_list(dir, out); }
i64 dir_entry(u64 listing, u64 index, fileabi::DirEntry* out) { return sys::dir_entry(listing, index, out); }

i64 futex_wait(volatile u32* address, u32 expected, u64 timeout_ms) { return sys::futex_wait(address, expected, timeout_ms); }
i64 futex_wake(volatile u32* address) { return sys::futex_wake(address, 0x7FFFFFFF); }
u64 clock_ns() { return sys::clock_ns(); }
i64 clock(userabi::ClockRecord* out) { return sys::clock(out); }
void yield() { sys::yield(); }
void console(const char* text, u64 length) { sys::debug_write(text, length); }

i64 thread_create(void (*entry)(u64), u64 stack_top, u64 argument) { return sys::thread_create(entry, stack_top - 8, argument); }
i64 thread_join(u64 tid) { return sys::thread_join(tid); }
void thread_exit() { sys::thread_exit(0); }
u32 thread_id() { return static_cast<u32>(sys::gettid()); }
i64 set_fs(u64 base) { return sys::set_fs_base(base); }
i64 set_gs(u64 base) { return sys::set_gs_base(base); }
i64 set_narrow(u64 base) {
    asm volatile("movl %0, %%ds\n\tmovl %0, %%es\n\tmovl %0, %%gs" : : "r"(static_cast<u32>(userabi::SELECTOR_USER_DATA)));
    return sys::set_gs_base(base);
}
void exit(i64 status) { sys::exit(status); }

void enter(trapabi::Record* record, const u8* floating) {
    lx::Thread* t = reinterpret_cast<lx::Thread*>(record);
    if (sys::trap_thread(reinterpret_cast<u64>(record), t->stack) != 0) sys::exit(lx::SIGNAL_STATUS + lx::SIGKILL);
    elfhost_enter(record, floating);
}

i64 process_start(u64 channel, u64* process) { return lx::fork::g_host_file ? sys::process_create(lx::fork::g_host_file, channel, process) : handleabi::ERR_DENIED; }
i64 process_usage(u64 process, userabi::UsageRecord* out) { return sys::process_usage(process, out); }
i64 process_status(u64 process, i64* status) { return sys::process_status(process, status); }
i64 process_kill(u64 process) { return sys::process_kill(process); }

}

extern "C" __attribute__((used)) void elfhost_trap(trapabi::Record* record, u8* floating) {
    lx::Thread& t = *reinterpret_cast<lx::Thread*>(record);
    t.floating = floating;
    lx::calls::trap(t);
}

static_assert(__builtin_offsetof(lx::Thread, record) == 0);

namespace {

using namespace lx;

File* standard_file(u32 fd) {
    const u32 slot[3] = { startup::STDIN, startup::STDOUT, startup::STDERR };
    const u16 null[3] = { startup::FLAG_NULL_INPUT, startup::FLAG_NULL_OUTPUT, startup::FLAG_NULL_ERRORS };
    u64 handle = g_start.handle[slot[fd]];
    u32 flags = fd == 0 ? 0 : O_WRONLY;
    if (!handle) return fs::new_file(fd == 0 || (g_start.parsed.nulls & null[fd]) ? Kind::Null : Kind::Console, flags, 0);
    fileabi::Stat st{};
    if (sys::file_stat(handle, &st) != 0) return nullptr;
    bool regular = st.kind == fileabi::KIND_FILE;
    return fs::new_file(regular ? Kind::Regular : fd == 0 ? Kind::PipeRead : Kind::PipeWrite, regular && fd ? flags | O_APPEND : flags, handle);
}

void open_terminal() {
    const startup::Parsed& s = g_start.parsed;
    if (!s.terminals) return;
    if (s.terminals & startup::FLAG_TERMINAL_OUTPUT) tty::g_screen.handle = g_start.handle[startup::STDOUT];
    else if (s.terminals & startup::FLAG_TERMINAL_ERRORS) tty::g_screen.handle = g_start.handle[startup::STDERR];
    tty::g_keys = g_start.handle[startup::KEYS];
    tty::g_own.size = { s.rows, s.columns, 0, 0 };
    if (g_start.handle[startup::SHARED]) sys::handle_close(g_start.handle[startup::SHARED]);
    u64& object = tty::g_shared_object;
    if (tty::g_keys && sys::vmo_create(1, &object) == 0) {
        const i64 at = sys::vm_map(object, 0, 0, 1, PROT_READ | PROT_WRITE);
        if (at > 0) {
            tty::g_shared = reinterpret_cast<tty::Shared*>(at);
            *tty::g_shared = tty::g_own;
        } else {
            sys::handle_close(object);
            object = 0;
        }
    }
    fs::g_terminal = tty::g_keys != 0;
}

bool open_standard(Process& p) {
    const u16 terminals[3] = { startup::FLAG_TERMINAL_INPUT, startup::FLAG_TERMINAL_OUTPUT, startup::FLAG_TERMINAL_ERRORS };
    File* terminal = nullptr;
    for (u32 fd = 0; fd < 3; ++fd) {
        if (g_start.parsed.terminals & terminals[fd]) {
            if (terminal) fs::keep(terminal);
            else terminal = fs::new_file(Kind::Terminal, O_RDWR, 0);
            if (!terminal || fs::give_fd(p, terminal, false) != fd) return false;
            fs::set_path(&terminal->path, "dev/tty");
            terminal->named = true;
            terminal->identity = 20;
            continue;
        }
        bool with_output = fd == 2 && !g_start.handle[startup::STDERR] && !(g_start.parsed.nulls & startup::FLAG_NULL_ERRORS);
        File* f = with_output ? &fs::g_files[p.fd[1].file] : standard_file(fd);
        if (!f) return false;
        if (with_output) fs::keep(f);
        if (fs::give_fd(p, f, false) != fd) return false;
    }
    return true;
}

bool attach() {
    return sys::trap_host(reinterpret_cast<u64>(elfhost_trap_entry), CODE_AT, reinterpret_cast<u64>(__code_end) - CODE_AT, trapabi::WANT_KNOWN) == 0;
}

bool put_words(const startup::Parsed& parsed, exec::Plan* plan) {
    exec::Gatherer count{ nullptr, 0 };
    auto all = [&](exec::Gatherer& to) {
        bool good = true;
        for (u32 i = 0; i < parsed.argc && good; ++i) good = to.add(parsed.argv[i], length_of(parsed.argv[i])) == 0;
        if (!parsed.argc) good = to.add("", 0) == 0;
        for (u32 i = 0; i < parsed.envc && good; ++i) good = to.add(parsed.env[i], length_of(parsed.env[i])) == 0;
        return good;
    };
    if (!all(count) || exec::make_words(plan, count.bytes) != 0) return false;
    exec::Gatherer fill{ &plan->words, 0 };
    plan->words.argc = parsed.argc ? parsed.argc : 1;
    plan->words.envc = parsed.envc;
    return all(fill);
}

i64 refuse(const char* program, const char* why) {
    complain(program, why);
    return 126;
}

}

extern "C" i64 aphelion_main(u64 channel, u64) {
    u64 received[startup::MAX_HANDLES] = {};
    const i64 got = channel ? sys::channel_recv(channel, g_start.raw, sizeof(g_start.raw), received, startup::MAX_HANDLES, handleabi::RECV_BLOCK) : 0;
    fork::Note note{};
    if (got > 0 && handleabi::recv_bytes(got) == sizeof(note)) __builtin_memcpy(&note, g_start.raw, sizeof(note));
    if (note.magic == fork::MAGIC) return note.count == handleabi::recv_handles(got) ? fork::arrive(channel, note, received, attach) : 126;
    if (got <= 0 || !begin::accept(channel, got, received, &g_start)) {
        log("[elfhost] no start-up message\n");
        return 126;
    }
    const startup::Parsed& parsed = g_start.parsed;
    const char* name = parsed.argc ? parsed.argv[0] : "program";
    u64 file = g_start.handle[startup::PROGRAM];
    fs::g_library = g_start.handle[startup::DIRECTORY];
    fs::g_work = g_start.handle[startup::WORK];
    fs::g_delegate = fs::g_work ? static_cast<u64>(sys::handle_info(fs::g_work)) & RIGHT_DELEGATE : 0;
    fork::g_host_file = g_start.handle[startup::HOST];
    voice::g_line = g_start.handle[startup::SOUND];
    cometline::g_line = g_start.handle[startup::COMET];
    fs::g_panes = g_start.handle[startup::PANES];
    snd::g_door = &song::DOOR;
    if (!file) return refuse(name, "the start-up message names no program");
    if (parsed.command_line) return refuse(name, "a Linux program takes arguments, not a command line");
    if (sys::pipe_create(fileabi::MAX_PIPE_BYTES, task::g_kick) != 0) return refuse(name, "there is not enough memory for it");

    Process& p = task::g_process;
    Thread& t = task::g_thread[0];
    p.fd_limit = MAX_FDS;
    p.umask = 022;
    p.pid = p.group = os::thread_id();
    p.parent = p.session = 1;
    task::seed_pids(p.pid);
    open_terminal();
    if (g_start.parsed.ignore_interrupts) p.action[SIGINT].handler = SIG_IGN;
    if (!open_standard(p)) return refuse(name, "its standard streams could not be opened");
    exec::Plan& plan = exec::g_plan;
    const char* last = name;
    for (const char* at = name; *at; ++at)
        if (*at == '/') last = at + 1;
    char text[PATH_CAP];
    char* end = sig::put_text(text, fs::PROGRAM_MOUNT);
    *end++ = '/';
    for (u32 i = 0; last[i] && end + 1 < text + PATH_CAP; ++i) *end++ = last[i];
    *end = 0;
    fs::set_path(&plan.path, text);
    plan.program = file;
    if (parsed.start_at) {
        Path at;
        fs::Place place;
        Info info;
        if (fs::normalize(Path{}, parsed.start_at, &at) != 0 || fs::look(at, &place, &info) != 0 || info.kind != Kind::Directory) return refuse(name, "its working directory does not exist");
        p.cwd = at;
        p.cwd.directory = false;
    }

    sig::measure_state();
    exec::g_macos_loader = machhost_file;
    exec::g_macos_loader_bytes = static_cast<u64>(machhost_file_end - machhost_file);
    if (!put_words(parsed, &plan)) return refuse(name, "its arguments do not fit");
    t.tid = t.native = p.pid;
    t.stack = os::main_stack();
    t.life = static_cast<u32>(Life::Live);
    task::g_live = 1;
    const char* why = "";
    if (exec::begin_program(p, t, &plan, &why) != 0) return refuse(name, why);
    if (!attach()) return refuse(name, "the kernel refused to pass on its system calls");
    os::enter(&t.record, t.start_floating);
}
