#include <cosmos/hda.hpp>
#include <cosmos/userland.hpp>
#include <cosmos/bootcfg.hpp>
#include <cosmos/userabi.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/apic.hpp>
#include <cosmos/entrycheck.hpp>
#include <cosmos/fpu.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/lens_channel.hpp>
#include <cosmos/userland_apps.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/apx.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/memobj.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/startup.hpp>
#include <cosmos/timesrc.hpp>
#include <cosmos/cpu.hpp>

extern "C" const u8 isr_common[];
extern "C" const u8 isr_paranoid[];
extern "C" const u8 apx_hello_start[];
extern "C" const u8 apx_hello_end[];
extern "C" const u8 apx_echo_start[];
extern "C" const u8 apx_echo_end[];
extern "C" const u8 pe_argv_start[];
extern "C" const u8 pe_argv_end[];
extern "C" const u8 pe_files_start[];
extern "C" const u8 pe_files_end[];
extern "C" const u8 apx_pehost_start[];
extern "C" const u8 apx_pehost_end[];
extern "C" const u8 apx_pehost32_start[];
extern "C" const u8 apx_pehost32_end[];
extern "C" const u8 pe32_console_start[];
extern "C" const u8 pe32_console_end[];
extern "C" const u8 pe32_fixed_start[];
extern "C" const u8 pe32_fixed_end[];
extern "C" const u8 pe32_teb_start[];
extern "C" const u8 pe32_teb_end[];
extern "C" const u8 pe32_tlscb_start[];
extern "C" const u8 pe32_tlscb_end[];
extern "C" const u8 pe32_stdio_start[];
extern "C" const u8 pe32_stdio_end[];
extern "C" const u8 pe32_crt_start[];
extern "C" const u8 pe32_crt_end[];
extern "C" const u8 pe32_ucrt_start[];
extern "C" const u8 pe32_ucrt_end[];
extern "C" const u8 pe32_dllmath_start[];
extern "C" const u8 pe32_dllmath_end[];
extern "C" const u8 pe32_dllchain_start[];
extern "C" const u8 pe32_dllchain_end[];
extern "C" const u8 pe32_dllplug_start[];
extern "C" const u8 pe32_dllplug_end[];
extern "C" const u8 pe32_dllfail_start[];
extern "C" const u8 pe32_dllfail_end[];
extern "C" const u8 pe32_dyn_start[];
extern "C" const u8 pe32_dyn_end[];
extern "C" const u8 pe32_sysio_start[];
extern "C" const u8 pe32_sysio_end[];
extern "C" const u8 pe32_argv_start[];
extern "C" const u8 pe32_argv_end[];
extern "C" const u8 pe32_files_start[];
extern "C" const u8 pe32_files_end[];
extern "C" const u8 pe32_threads_start[];
extern "C" const u8 pe32_threads_end[];
extern "C" const u8 pe32_thrdll_start[];
extern "C" const u8 pe32_thrdll_end[];
extern "C" const u8 pe32_except_start[];
extern "C" const u8 pe32_except_end[];
extern "C" const u8 pe32_gnucxx_start[];
extern "C" const u8 pe32_gnucxx_end[];
extern "C" const u8 pe32_memory_start[];
extern "C" const u8 pe32_memory_end[];
extern "C" const u8 pe32_procs_start[];
extern "C" const u8 pe32_procs_end[];
extern "C" const u8 pe32_dlldata_start[];
extern "C" const u8 pe32_dlldata_end[];
extern "C" const u8 pe32_dlllate_start[];
extern "C" const u8 pe32_dlllate_end[];
extern "C" const u8 apx_sysfuzz_start[];
extern "C" const u8 apx_sysfuzz_end[];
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
extern "C" const u8 apx_elfhost_start[];
extern "C" const u8 apx_elfhost_end[];
extern "C" const u8 pe_procs_start[];
extern "C" const u8 pe_procs_end[];
extern "C" const u8 pe_dlldata_start[];
extern "C" const u8 pe_dlldata_end[];
extern "C" const u8 pe_dlllate_start[];
extern "C" const u8 pe_dlllate_end[];
extern "C" const u8 pe_thrdll_start[];
extern "C" const u8 pe_thrdll_end[];

#define BLOB_DECL(name) extern "C" const u8 ublob_##name[]; extern "C" const u8 ublob_##name##_end[]

BLOB_DECL(hello);
BLOB_DECL(exit42);
BLOB_DECL(null);
BLOB_DECL(readkernel);
BLOB_DECL(jumpkernel);
BLOB_DECL(privileged);
BLOB_DECL(divzero);
BLOB_DECL(badptr);
BLOB_DECL(registers);
BLOB_DECL(worker);
BLOB_DECL(datapage);
BLOB_DECL(gsbase);
BLOB_DECL(gsbad);
BLOB_DECL(gsiso);
BLOB_DECL(gszero);
BLOB_DECL(clockcall);
BLOB_DECL(futexcall);
BLOB_DECL(futexping);
BLOB_DECL(futexexit);
BLOB_DECL(fsbase);
BLOB_DECL(fsbad);
BLOB_DECL(fsiso);
BLOB_DECL(fszero);
BLOB_DECL(vecsse);
BLOB_DECL(vecavx);
BLOB_DECL(nmispin);
BLOB_DECL(threads);
BLOB_DECL(lastexit);
BLOB_DECL(lastchild);
BLOB_DECL(groupexit);
BLOB_DECL(threadfault);
BLOB_DECL(spinner);
BLOB_DECL(joinhang);
BLOB_DECL(threadlimit);
static_assert(userabi::MAX_LIVE_THREADS == 40, "threadlimit in blobs.asm carries the same number");
static_assert(lens::channel::MAX_HANDLES == 16, "chanlimits in blobs.asm sends one handle more than this");
BLOB_DECL(chanecho);
BLOB_DECL(chanwait);
BLOB_DECL(chanlimits);
BLOB_DECL(peer_a);
BLOB_DECL(peer_b);
BLOB_DECL(vmbasic);
BLOB_DECL(vmnx);
BLOB_DECL(vmnone);
BLOB_DECL(vmwro);
BLOB_DECL(vmwrx);
BLOB_DECL(vmgone);
BLOB_DECL(vmlimits);
BLOB_DECL(vmstack);
BLOB_DECL(vmshoot);
BLOB_DECL(vmrace);
BLOB_DECL(vmshare);
BLOB_DECL(vmspin);
BLOB_DECL(fileio);
BLOB_DECL(apxchild);
BLOB_DECL(apxspin);
BLOB_DECL(apxdata);
BLOB_DECL(spawner);

namespace userland {

namespace {

constexpr u64 WAIT_MS = 30000;
constexpr u32 WORKERS = 6;
constexpr u32 SNAPSHOT_MAX = 128;

struct Case {
    const char* name;
    const u8* begin;
    const u8* end;
    u32 data_pages;
    i32 expect;
};

#define CASE(blob, data, expect) { #blob, ublob_##blob, ublob_##blob##_end, data, expect }

const Case g_cases[] = {
    CASE(hello, 0, 0),
    CASE(exit42, 0, 42),
    CASE(null, 0, userabi::fault_status(14)),
    CASE(readkernel, 0, userabi::fault_status(14)),
    CASE(jumpkernel, 0, userabi::fault_status(14)),
    CASE(privileged, 0, userabi::fault_status(13)),
    CASE(divzero, 0, userabi::fault_status(0)),
    CASE(badptr, 0, 0),
    CASE(registers, 0, 0),
    CASE(datapage, 1, userabi::fault_status(14)),
    CASE(gsbase, 1, 0),
    CASE(gsbad, 0, 0),
    CASE(gszero, 0, 0),
    CASE(fsbase, 1, 0),
    CASE(fsbad, 0, 0),
    CASE(threads, 2, 0),
    CASE(lastexit, 2, 44),
    CASE(lastchild, 2, 66),
    CASE(groupexit, 2, 33),
    CASE(threadfault, 2, userabi::fault_status(6)),
    CASE(threadlimit, 4, 0),
    CASE(chanlimits, 2, 0),
    CASE(vmbasic, 2, 0),
    CASE(vmnx, 2, userabi::fault_status(14)),
    CASE(vmnone, 2, userabi::fault_status(14)),
    CASE(vmwro, 2, userabi::fault_status(14)),
    CASE(vmwrx, 2, userabi::fault_status(14)),
    CASE(vmgone, 2, userabi::fault_status(14)),
    CASE(vmlimits, 2, 0),
    CASE(vmstack, 2, 0),
    CASE(vmshoot, 2, userabi::fault_status(14)),
    CASE(vmrace, 2, 0),
    CASE(clockcall, 1, 0),
    CASE(futexcall, 1, 0),
    CASE(futexping, 2, 0),
    CASE(futexexit, 2, 0),
};

Image image_of(const u8* begin, const u8* end, u32 data_pages) {
    return Image{ begin, static_cast<u64>(end - begin), 0, data_pages };
}

bool run_case(const Case& c) {
    Process* p = launch(c.name, image_of(c.begin, c.end, c.data_pages));
    if (!p) {
        serial::printf("[userland] case '%s' could not be launched\n", c.name);
        return false;
    }
    i32 status = 0;
    if (!wait(p, &status, WAIT_MS)) {
        serial::printf("[userland] case '%s' did not finish within %lu ms\n", c.name, WAIT_MS);
        return false;
    }
    bool reaped = reap(p);
    bool match = status == c.expect;
    serial::printf("[userland] case '%s': status %d, expected %d%s\n", c.name, status, c.expect,
                    match ? "" : "  <-- wrong status");
    if (!reaped) serial::printf("[userland] case '%s' could not be torn down\n", c.name);
    return match && reaped;
}

bool run_workers() {
    Process* procs[WORKERS];
    const Image img = image_of(ublob_worker, ublob_worker_end, 0);
    bool ok = true;
    for (u32 i = 0; i < WORKERS; ++i) {
        procs[i] = launch("worker", img);
        if (!procs[i]) ok = false;
    }
    u32 cores = 0;
    for (u32 i = 0; i < WORKERS; ++i) {
        if (!procs[i]) continue;
        i32 status = -1;
        bool finished = wait(procs[i], &status, WAIT_MS);
        if (!finished || status != 0) ok = false;
        if (finished) {
            u32 used = cores_used(procs[i]);
            cores = cores > used ? cores : used;
            if (!reap(procs[i])) ok = false;
        }
    }
    serial::printf("[userland] %u concurrent processes: %s (a single process ran on up to %u core(s))\n",
                    WORKERS, ok ? "all exited cleanly" : "failed", cores);
    return ok;
}

bool run_base_mix() {
    struct Mix {
        const char* name;
        const u8* begin;
        const u8* end;
        u32 data_pages;
    };
    const Mix mix[] = {
        { "gsiso", ublob_gsiso, ublob_gsiso_end, 1 },
        { "fsiso", ublob_fsiso, ublob_fsiso_end, 1 },
        { "gszero", ublob_gszero, ublob_gszero_end, 0 },
        { "fszero", ublob_fszero, ublob_fszero_end, 0 },
        { "fsiso", ublob_fsiso, ublob_fsiso_end, 1 },
        { "gsiso", ublob_gsiso, ublob_gsiso_end, 1 },
        { "fszero", ublob_fszero, ublob_fszero_end, 0 },
        { "gszero", ublob_gszero, ublob_gszero_end, 0 },
    };
    constexpr u32 COUNT = sizeof(mix) / sizeof(mix[0]);
    Process* procs[COUNT];
    bool ok = true;
    for (u32 i = 0; i < COUNT; ++i) {
        procs[i] = launch(mix[i].name, image_of(mix[i].begin, mix[i].end, mix[i].data_pages));
        if (!procs[i]) ok = false;
    }
    for (u32 i = 0; i < COUNT; ++i) {
        if (!procs[i]) continue;
        i32 status = -1;
        bool finished = wait(procs[i], &status, WAIT_MS);
        if (!finished || status != 0) {
            serial::printf("[userland] base process %u ('%s'): %s, status %d\n", i, mix[i].name, finished ? "wrong status" : "did not finish", status);
            ok = false;
        }
        if (finished && !reap(procs[i])) ok = false;
    }
    serial::printf("[userland] user GS and FS bases kept per thread across %u concurrent processes: %s\n", COUNT, ok ? "ok" : "failed");
    return ok;
}

bool run_vector_state() {
    if (!fpu::usable()) {
        serial::writeln("[userland] user vector state: skipped (the kernel has no FPU support on this boot)");
        return true;
    }
    constexpr i32 AVX_ABSENT = 78;
    const bool avx = fpu::avx_state();
    struct Job {
        const char* name;
        const u8* begin;
        const u8* end;
        i32 expect;
    };
    const Job jobs[] = {
        { "vecsse", ublob_vecsse, ublob_vecsse_end, 0 },
        { "vecavx", ublob_vecavx, ublob_vecavx_end, avx ? 0 : AVX_ABSENT },
        { "vecsse", ublob_vecsse, ublob_vecsse_end, 0 },
        { "vecavx", ublob_vecavx, ublob_vecavx_end, avx ? 0 : AVX_ABSENT },
        { "vecsse", ublob_vecsse, ublob_vecsse_end, 0 },
        { "vecavx", ublob_vecavx, ublob_vecavx_end, avx ? 0 : AVX_ABSENT },
        { "vecsse", ublob_vecsse, ublob_vecsse_end, 0 },
        { "vecavx", ublob_vecavx, ublob_vecavx_end, avx ? 0 : AVX_ABSENT },
    };
    constexpr u32 COUNT = sizeof(jobs) / sizeof(jobs[0]);
    Process* procs[COUNT];
    bool ok = true;
    for (u32 i = 0; i < COUNT; ++i) {
        procs[i] = launch(jobs[i].name, image_of(jobs[i].begin, jobs[i].end, 0));
        if (!procs[i]) ok = false;
    }
    for (u32 i = 0; i < COUNT; ++i) {
        if (!procs[i]) continue;
        i32 status = -1;
        bool finished = wait(procs[i], &status, WAIT_MS);
        if (!finished || status != jobs[i].expect) {
            serial::printf("[userland] vector process %u ('%s'): %s, status %d, expected %d\n", i, jobs[i].name,
                            finished ? "wrong status" : "did not finish", status, jobs[i].expect);
            ok = false;
        }
        if (finished && !reap(procs[i])) ok = false;
    }
    serial::printf("[userland] user x87, SSE%s and MXCSR state kept per thread across %u concurrent processes: %s\n",
                    avx ? ", AVX" : " (this boot has no AVX state)", COUNT, ok ? "ok" : "failed");
    return ok;
}

bool run_kill() {
    struct Target {
        const char* name;
        const u8* begin;
        const u8* end;
        u32 threads;
        u32 settle_ms;
    };
    const Target targets[] = {
        { "spinner", ublob_spinner, ublob_spinner_end, 3, 40 },
        { "joinhang", ublob_joinhang, ublob_joinhang_end, 2, 40 },
        { "spinner", ublob_spinner, ublob_spinner_end, 3, 0 },
        { "joinhang", ublob_joinhang, ublob_joinhang_end, 2, 0 },
        { "spinner", ublob_spinner, ublob_spinner_end, 3, 10 },
    };
    bool ok = true;
    for (const Target& t : targets) {
        Process* p = launch(t.name, image_of(t.begin, t.end, 2));
        if (!p) {
            serial::printf("[userland] kill case '%s' could not be launched\n", t.name);
            ok = false;
            continue;
        }
        if (t.settle_ms >= 40) {
            for (u32 waited = 0; waited < 5000 && (live_threads(p) != t.threads || threads_created(p) != t.threads); waited += 5) orbital::sleep_ms(5);
        } else if (t.settle_ms) {
            orbital::sleep_ms(t.settle_ms);
        }
        u32 running = live_threads(p);
        u64 started = clock::uptime_ms();
        bool requested = kill(p);
        i32 status = 0;
        bool finished = wait(p, &status, WAIT_MS);
        u64 took = clock::uptime_ms() - started;
        bool second = kill(p);
        u32 created = threads_created(p);
        bool reaped = finished && reap(p);
        bool good = requested && finished && status == userabi::STATUS_KILLED && !second && reaped;
        if (t.settle_ms >= 40 && (running != t.threads || created != t.threads)) good = false;
        serial::printf("[userland] kill '%s': %u of %u thread(s) were running, process ended with status %d after %lu ms%s\n",
                        t.name, running, created, status, took, good ? "" : "  <-- wrong");
        ok = ok && good;
    }
    Process* done = launch("exit42", image_of(ublob_exit42, ublob_exit42_end, 0));
    if (!done) {
        serial::writeln("[userland] kill-after-exit case could not be launched");
        return false;
    }
    i32 status = 0;
    bool finished = wait(done, &status, WAIT_MS);
    bool late = finished && kill(done);
    bool reaped = finished && reap(done);
    bool good = finished && status == 42 && !late && reaped;
    serial::printf("[userland] kill of a process that already exited: %s, status stays %d%s\n",
                    late ? "wrongly accepted" : "refused", status, good ? "" : "  <-- wrong");
    return ok && good;
}

u64 kill_cycles() {
    cpu::lfence();
    return cpu::rdtsc();
}

bool run_kill_latency() {
    constexpr u32 ROUNDS = 21;
    u64 khz = timesrc::tsc_khz();
    if (khz == 0) {
        serial::writeln("[userland] kill latency: skipped, the TSC frequency is unknown");
        return true;
    }
    u64 took[ROUNDS];
    for (u32 r = 0; r < ROUNDS; ++r) {
        Process* p = launch("spinner", image_of(ublob_spinner, ublob_spinner_end, 2));
        if (!p) return false;
        for (u32 waited = 0; waited < 5000 && live_threads(p) != 3; waited += 5) orbital::sleep_ms(5);
        u64 phase = kill_cycles() + khz * r / 2;
        while (kill_cycles() < phase) cpu::pause();
        u64 started = kill_cycles();
        bool good = kill(p);
        i32 status = 0;
        good = wait(p, &status, WAIT_MS) && status == userabi::STATUS_KILLED && good;
        u64 us = (kill_cycles() - started) * 1000 / khz;
        good = good && reap(p);
        if (!good) {
            serial::printf("[userland] kill latency round %u ended with status %d  <-- wrong\n", r, status);
            return false;
        }
        u32 at = r;
        for (; at > 0 && took[at - 1] > us; --at) took[at] = took[at - 1];
        took[at] = us;
    }
    serial::printf("[userland] kill latency over %u kills of a process with three spinning threads: median %lu us, worst %lu us\n", ROUNDS, took[ROUNDS / 2], took[ROUNDS - 1]);
    return true;
}

lens::Table g_kernel_handles;

bool kernel_receive(lens::Lens end, char* out, u32 cap, lens::Lens* handles, u32 hcap, lens::channel::Received* got, lens::Status* why) {
    lens::Result<lens::channel::Received> r = lens::channel::receive(g_kernel_handles, end, lens::Bytes(reinterpret_cast<u8*>(out), cap),
                                                                      handles, hcap, false, nullptr, nullptr);
    if (why) *why = r.status();
    if (!r.ok()) return false;
    *got = r.value();
    return true;
}

bool text_is(const char* got, u32 n, const char* want) {
    u32 w = 0;
    while (want[w]) ++w;
    if (w != n) return false;
    for (u32 i = 0; i < n; ++i) if (got[i] != want[i]) return false;
    return true;
}

bool run_handles() {
    bool ok = true;
    lens::Table& K = g_kernel_handles;
    lens::Lens a, b, c, d;
    ok = lens::channel::create(K, &a, &b).ok() && lens::channel::create(K, &c, &d).ok() && ok;

    Process* echo = launch_with("chanecho", image_of(ublob_chanecho, ublob_chanecho_end, 2), K, b);
    bool echo_ok = echo != nullptr;
    if (echo) {
        lens::Done sent = lens::channel::send(K, a, lens::text_bytes("carry"), &c, 1);
        echo_ok = sent.ok() && !lens::is_live(K.domain, c);
        i32 status = -1;
        bool finished = wait(echo, &status, WAIT_MS);
        echo_ok = echo_ok && finished && status == 0;
        char buf[lens::channel::MAX_BYTES];
        lens::channel::Received got{};
        lens::Lens moved[lens::channel::MAX_HANDLES];
        echo_ok = echo_ok && kernel_receive(d, buf, sizeof(buf), nullptr, 0, &got, nullptr) && text_is(buf, got.bytes, "via!");
        echo_ok = echo_ok && kernel_receive(a, buf, sizeof(buf), moved, lens::channel::MAX_HANDLES, &got, nullptr) &&
                  text_is(buf, got.bytes, "back") && got.handles == 1;
        if (echo_ok) {
            echo_ok = lens::channel::send(K, moved[0], lens::text_bytes("zzz"), nullptr, 0).ok() &&
                      kernel_receive(d, buf, sizeof(buf), nullptr, 0, &got, nullptr) && text_is(buf, got.bytes, "zzz");
            (void)lens::close(K.domain, moved[0]);
        }
        lens::Status why = lens::Status::Ok;
        bool hung_up = !kernel_receive(a, buf, sizeof(buf), nullptr, 0, &got, &why) && why == lens::Status::Closed;
        echo_ok = echo_ok && hung_up && live_handles(echo) == 0;
        echo_ok = (finished && reap(echo)) && echo_ok;
        serial::printf("[userland] handle passing kernel -> ring 3 -> kernel: status %d, handle moved out of the sender, used by the receiver, returned%s\n",
                        status, echo_ok ? "" : "  <-- wrong");
    } else {
        serial::writeln("[userland] handle passing case could not be launched");
    }
    ok = ok && echo_ok;
    (void)lens::close(K.domain, a);
    (void)lens::close(K.domain, d);

    lens::Lens wa, wb;
    ok = lens::channel::create(K, &wa, &wb).ok() && ok;
    Process* waiter = launch_with("chanwait", image_of(ublob_chanwait, ublob_chanwait_end, 2), K, wb);
    bool wait_ok = waiter != nullptr;
    if (waiter) {
        orbital::sleep_ms(50);
        u32 running = live_threads(waiter);
        u64 started = clock::uptime_ms();
        bool requested = kill(waiter);
        i32 status = 0;
        bool finished = wait(waiter, &status, WAIT_MS);
        u64 took = clock::uptime_ms() - started;
        char buf[lens::channel::MAX_BYTES];
        lens::channel::Received got{};
        lens::Status why = lens::Status::Ok;
        bool hung_up = !kernel_receive(wa, buf, sizeof(buf), nullptr, 0, &got, &why) && why == lens::Status::Closed;
        wait_ok = requested && finished && status == userabi::STATUS_KILLED && running == 2 && hung_up && live_handles(waiter) == 0;
        wait_ok = (finished && reap(waiter)) && wait_ok;
        serial::printf("[userland] kill of a process blocked in channel receive and handle wait: %u threads were blocked, status %d after %lu ms, its channel hung up%s\n",
                        running, status, took, wait_ok ? "" : "  <-- wrong");
    } else {
        serial::writeln("[userland] blocked-receiver case could not be launched");
    }
    ok = ok && wait_ok;
    (void)lens::close(K.domain, wa);

    lens::Lens k1, p1, k2, p2, x1, x2;
    bool made = lens::channel::create(K, &k1, &p1).ok() && lens::channel::create(K, &k2, &p2).ok() && lens::channel::create(K, &x1, &x2).ok();
    Process* pa = made ? launch_with("peer_a", image_of(ublob_peer_a, ublob_peer_a_end, 2), K, p1) : nullptr;
    Process* pb = made ? launch_with("peer_b", image_of(ublob_peer_b, ublob_peer_b_end, 2), K, p2) : nullptr;
    bool peers_ok = pa && pb;
    if (peers_ok) {
        peers_ok = lens::channel::send(K, k1, lens::text_bytes("go"), &x1, 1).ok() && lens::channel::send(K, k2, lens::text_bytes("go"), &x2, 1).ok();
        i32 sa = -1, sb = -1;
        bool fa = wait(pa, &sa, WAIT_MS);
        bool fb = wait(pb, &sb, WAIT_MS);
        peers_ok = peers_ok && fa && fb && sa == 0 && sb == 0;
        serial::printf("[userland] two ring-3 processes talk over a channel the kernel handed each one an end of: statuses %d and %d%s\n",
                        sa, sb, peers_ok ? "" : "  <-- wrong");
        peers_ok = (fa && reap(pa)) && peers_ok;
        peers_ok = (fb && reap(pb)) && peers_ok;
    } else {
        serial::writeln("[userland] peer case could not be launched");
        if (pa) { kill(pa); i32 st; wait(pa, &st, WAIT_MS); reap(pa); }
        if (pb) { kill(pb); i32 st; wait(pb, &st, WAIT_MS); reap(pb); }
    }
    ok = ok && peers_ok;
    lens::close_all(K.domain);
    ok = ok && lens::live_count(K.domain) == 0;
    return ok;
}

bool entry_paths_fenced() {
    constexpr u32 WINDOW = 128;
    bool common = entrycheck::first_swapgs(isr_common, WINDOW) == entrycheck::Verdict::Fenced;
    bool paranoid = entrycheck::first_swapgs(isr_paranoid, WINDOW) == entrycheck::Verdict::Fenced;
    serial::printf("[userland] lfence after the conditional swapgs: ordinary entry %s, paranoid entry %s\n",
                    common ? "yes" : "MISSING", paranoid ? "yes" : "MISSING");
    return common && paranoid;
}

bool run_nmi() {
    orbital::CoreInfo cores[16];
    u32 core_count = orbital::cores(cores, 16);
    if (core_count < 2) {
        serial::writeln("[userland] NMI from ring 3: skipped (needs at least two cores, an NMI to the sender's own core would land in ring 0)");
        return true;
    }
    Process* p = launch("nmispin", image_of(ublob_nmispin, ublob_nmispin_end, 0));
    if (!p) {
        serial::writeln("[userland] NMI case could not be launched");
        return false;
    }
    u32 task = task_of(p);
    u64 user_before = nmis_from_user();
    u64 absorbed_before = nmis_absorbed();
    u32 sent = 0;
    expect_nmis(0);
    for (u32 attempt = 0; attempt < 400; ++attempt) {
        i32 status;
        if (wait(p, &status, 0)) break;
        orbital::SatelliteInfo infos[SNAPSHOT_MAX];
        u32 n = orbital::snapshot(infos, SNAPSHOT_MAX);
        for (u32 i = 0; i < n; ++i) {
            if (infos[i].id != task || infos[i].state != orbital::State::Running || infos[i].core == apic::id()) continue;
            expect_nmis(1);
            apic::send_nmi(infos[i].core);
            ++sent;
            break;
        }
        orbital::sleep_ms(3);
    }
    i32 status = -1;
    bool finished = wait(p, &status, WAIT_MS);
    expect_nmis(0);
    bool reaped = finished && reap(p);
    u64 in_ring3 = nmis_from_user() - user_before;
    u64 in_ring0 = nmis_absorbed() - absorbed_before;
    bool ok = finished && status == 0 && reaped;
    serial::printf("[userland] NMI from ring 3: %u sent, %lu landed in ring 3, %lu landed in ring 0 and were absorbed, process status %d%s\n",
                    sent, in_ring3, in_ring0, status, ok ? "" : "  <-- wrong");
    if (ok && in_ring3 == 0)
        serial::writeln("[userland] NMI from ring 3: inconclusive, no NMI happened to land in ring 3 on this run");
    return ok;
}

bool run_vm() {
    bool ok = true;
    lens::Table& K = g_kernel_handles;
    u64 base_pages = memobj::live_pages();
    u64 base_objects = memobj::live_objects();

    memobj::Object* obj = memobj::create(2);
    bool share_ok = obj != nullptr;
    lens::Lens keep, rw, ro, ca, cb;
    if (share_ok) {
        u64* page0 = static_cast<u64*>(universe::to_virt(memobj::frame(obj, 0)));
        *page0 = 0xA9E110FA9E110FA1ull;
        lens::Result<lens::Lens> made = lens::alloc_slot(K.domain, nullptr, nebula::Node{0, 0}, nebula::Node{0, 0}, memobj::HANDLE_RIGHTS,
                                                         false, 0, "memobj", obj);
        share_ok = made.ok();
        if (made.ok()) {
            lens::Result<lens::Lens> a = lens::narrow(K.domain, made.value(), memobj::HANDLE_RIGHTS);
            lens::Result<lens::Lens> b = lens::narrow(K.domain, made.value(), lens::Right::Read | lens::Right::Delegate);
            keep = made.value();
            share_ok = a.ok() && b.ok();
            if (a.ok()) rw = a.value();
            if (b.ok()) ro = b.value();
        } else {
            memobj::discard(obj);
        }
    }
    share_ok = share_ok && lens::channel::create(K, &ca, &cb).ok();
    Process* sharer = share_ok ? launch_with("vmshare", image_of(ublob_vmshare, ublob_vmshare_end, 2), K, cb) : nullptr;
    if (sharer) {
        lens::Lens both[2] = { rw, ro };
        share_ok = lens::channel::send(K, ca, lens::text_bytes("vmo"), both, 2).ok();
        i32 status = -1;
        bool finished = wait(sharer, &status, WAIT_MS);
        u64 seen = 0;
        if (finished) {
            const u64* page1 = static_cast<const u64*>(universe::to_virt(memobj::frame(obj, 1)));
            seen = page1[1];
        }
        share_ok = share_ok && finished && status == 0 && seen == 0x5EED5EED5EED5EEDull && live_handles(sharer) == 0;
        share_ok = (finished && reap(sharer)) && share_ok;
        serial::printf("[userland] shared memory object: kernel-made, handed to ring 3 as read-write and read-only handles: status %d, the process's write is visible to the kernel%s\n",
                        status, share_ok ? "" : "  <-- wrong");
    } else {
        serial::writeln("[userland] shared memory case could not be launched");
        share_ok = false;
    }
    lens::close_all(K.domain);
    ok = share_ok && lens::live_count(K.domain) == 0 && ok;
    bool freed = memobj::live_pages() == base_pages && memobj::live_objects() == base_objects;
    serial::printf("[userland] memory object freed once the last handle and mapping are gone: %s\n", freed ? "yes" : "NO  <-- wrong");
    ok = freed && ok;

    Process* spin = launch("vmspin", image_of(ublob_vmspin, ublob_vmspin_end, 2));
    bool spin_ok = spin != nullptr;
    if (spin) {
        orbital::sleep_ms(50);
        u64 held = memobj::live_pages();
        bool requested = kill(spin);
        i32 status = 0;
        bool finished = wait(spin, &status, WAIT_MS);
        bool reaped = finished && reap(spin);
        spin_ok = requested && finished && reaped && status == userabi::STATUS_KILLED && held == base_pages + 16 && memobj::live_pages() == base_pages &&
                  memobj::live_objects() == base_objects;
        serial::printf("[userland] kill of a process whose only reference to 16 pages is a mapping: status %d, %lu pages held, %lu left after teardown%s\n",
                        status, held - base_pages, memobj::live_pages() - base_pages, spin_ok ? "" : "  <-- wrong");
    } else {
        serial::writeln("[userland] mapping-kill case could not be launched");
    }
    return spin_ok && ok;
}

bool put_apx(lens::Domain& d, lens::Lens dir, const char* name, const u8* begin, const u8* end, u32 data_pages, const u8* data, u32 data_bytes) {
    u32 code = static_cast<u32>(end - begin);
    usize cap = static_cast<usize>(apx::pack_size(code, data_bytes));
    u8* buf = static_cast<u8*>(kheap::alloc(cap));
    if (!buf) return false;
    usize written = 0;
    bool ok = apx::pack(begin, code, 0, data_pages, data, data_bytes, buf, cap, &written) &&
              lens::put(d, dir, name, lens::ConstBytes(buf, written)).ok();
    kheap::free(buf);
    return ok;
}

bool file_equals(lens::Domain& d, lens::Lens dir, const char* path, const char* want) {
    lens::Result<lens::Lens> f = lens::open_at(d, dir, path, lens::Right::Read);
    if (!f.ok()) return false;
    u8 got[32] = {};
    usize n = 0;
    while (want[n]) ++n;
    lens::Result<usize> r = lens::read(d, f.value(), 0, lens::Bytes(got, sizeof(got)));
    bool same = r.ok() && r.value() == n;
    for (usize i = 0; same && i < n; ++i) same = got[i] == static_cast<u8>(want[i]);
    (void)lens::close(d, f.value());
    return same;
}

bool refused(lens::Table& K, lens::Lens file, i64 want, const char* what) {
    u32 before = live_processes();
    i64 error = 0;
    Process* p = launch_file("refused", K, file, nullptr, lens::Lens(), &error);
    bool ok = p == nullptr && error == want && live_processes() == before && frames_live() == 0;
    if (p) {
        kill(p);
        i32 st;
        (void)wait(p, &st, WAIT_MS);
        (void)reap(p);
    }
    serial::printf("[userland] launching %s: error %ld, expected %ld%s\n", what, error, want, ok ? "" : "  <-- wrong");
    return ok;
}

bool put_blob(lens::Domain& d, lens::Lens dir, const char* name, const u8* begin, const u8* end) {
    return lens::put(d, dir, name, lens::ConstBytes(begin, static_cast<usize>(end - begin))).ok();
}

struct Captured {
    char text[2048];
    u32 length;
};

void capture_from(lens::Domain& d, lens::Lens from, Captured* c) {
    for (;;) {
        u32 room = static_cast<u32>(sizeof(c->text)) - 1 - c->length;
        if (room == 0) break;
        lens::Result<usize> got = lens::read(d, from, 0, lens::Bytes(reinterpret_cast<u8*>(c->text) + c->length, room));
        if (!got.ok() || got.value() == 0) break;
        c->length += static_cast<u32>(got.value());
    }
    c->text[c->length] = 0;
}

bool same_text(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

struct Started {
    const char* name;
    bool pe;
    const char* const* args;
    u32 argc;
    const char* const* env;
    u32 envc;
    const char* input;
    u32 input_length;
};

bool run_started(lens::Table& K, lens::Lens root, lens::Lens apps, const Started& s, i32 want_status, const char* want_text, const char* what) {
    lens::Lens file;
    Startup startup;
    startup.argv = s.args;
    startup.argc = s.argc;
    startup.env = s.env;
    startup.envc = s.envc;
    lens::Result<lens::Lens> library = lens::open_at(K.domain, root, "h3-selftest/apps", lens::Right::Read | lens::Right::Enumerate | lens::Right::Delegate);
    bool ready = library.ok();
    if (ready) startup.directory = library.value();
    const char* label = nullptr;
    if (ready && s.pe) {
        lens::Result<lens::Lens> host = lens::open_at(K.domain, apps, "pehost", lens::Right::Read | lens::Right::Execute);
        lens::Result<lens::Lens> prog = lens::open_at(K.domain, apps, s.name, lens::Right::Read | lens::Right::Delegate);
        ready = host.ok() && prog.ok();
        if (ready) {
            file = host.value();
            startup.program = prog.value();
            label = "pehost";
        }
    } else if (ready) {
        lens::Result<lens::Lens> f = lens::open_at(K.domain, apps, s.name, lens::Right::Read | lens::Right::Execute);
        ready = f.ok();
        if (ready) file = f.value();
    }
    if (ready && s.input) {
        lens::Lens reader, writer;
        ready = lens::make_pipe(K.domain, s.input_length ? s.input_length : 1, &reader, &writer).ok();
        if (ready && s.input_length) {
            lens::Result<usize> put = lens::write(K.domain, writer, 0, lens::ConstBytes(reinterpret_cast<const u8*>(s.input), s.input_length));
            ready = put.ok() && put.value() == s.input_length;
        }
        if (ready) {
            ready = lens::close(K.domain, writer).ok();
            startup.input = reader;
        }
    }
    Captured captured;
    captured.length = 0;
    captured.text[0] = 0;
    i64 error = -1;
    Process* p = nullptr;
    lens::Lens printed;
    if (ready) ready = lens::make_pipe(K.domain, sizeof(captured.text), &printed, &startup.output).ok();
    if (ready) {
        p = launch_started(label, K, file, startup, &error);
    }
    i32 status = -1;
    bool finished = p && wait(p, &status, WAIT_MS);
    if (!printed.is_null()) {
        capture_from(K.domain, printed, &captured);
        (void)lens::close(K.domain, printed);
    }
    bool good = finished && status == want_status && same_text(captured.text, want_text);
    good = (p && reap(p)) && good;
    serial::printf("[userland] %s: status %d, expected %d, output %s%s\n", what, status, want_status, same_text(captured.text, want_text) ? "as expected" : "DIFFERS", good ? "" : "  <-- wrong");
    if (!good) serial::printf("[userland]   got [%s] error %ld\n", captured.text, error);
    if (!file.is_null()) (void)lens::close(K.domain, file);
    return good;
}

bool run_hosted(lens::Table& K, lens::Lens root, lens::Lens apps, const char* host_name, const char* name, i32 want, const char* library_name = "h3-selftest/apps") {
    const char* argv[] = { name };
    Startup startup;
    startup.argv = argv;
    startup.argc = 1;
    lens::Result<lens::Lens> host = lens::open_at(K.domain, apps, host_name, lens::Right::Read | lens::Right::Execute);
    lens::Result<lens::Lens> prog = lens::open_at(K.domain, apps, name, lens::Right::Read | lens::Right::Delegate);
    lens::Result<lens::Lens> library = lens::open_at(K.domain, root, library_name, lens::Right::Read | lens::Right::Enumerate | lens::Right::Execute | lens::Right::Delegate);
    (void)lens::remove_tree(K.domain, root, "h3-selftest/pework");
    bool made = lens::mkdir(K.domain, root, "h3-selftest/pework").ok();
    lens::Result<lens::Lens> work = made ? lens::open_at(K.domain, root, "h3-selftest/pework", lens::RIGHTS_READ_WRITE | lens::Right::Execute | lens::Right::Delegate) : lens::Result<lens::Lens>::fail(lens::Status::NotFound);
    i64 error = -1;
    Process* p = nullptr;
    lens::Result<lens::Lens> own = lens::open_at(K.domain, apps, host_name, lens::Right::Read | lens::Right::Execute | lens::Right::Delegate);
    if (host.ok() && prog.ok() && library.ok() && work.ok() && own.ok()) {
        startup.program = prog.value();
        startup.host = own.value();
        startup.directory = library.value();
        startup.work = work.value();
        p = launch_started(host_name, K, host.value(), startup, &error);
    }
    i32 status = -1;
    bool good = p && wait(p, &status, WAIT_MS) && status == want;
    good = (p && reap(p)) && good;
    bool left_clean = true;
    if (made) {
        lens::Result<lens::Lens> check = lens::open_at(K.domain, root, "h3-selftest/pework", lens::Right::Read | lens::Right::Enumerate);
        lens::Result<lens::EnumSummary> listed = check.ok() ? lens::enumerate(K.domain, check.value(), [](void*, const nebula::Entry&) { return true; }, nullptr, true) : lens::Result<lens::EnumSummary>::fail(lens::Status::NotFound);
        left_clean = listed.ok() && listed.value().visited == 0;
        if (check.ok()) (void)lens::close(K.domain, check.value());
    }
    serial::printf("[userland] %s through %s: status %d, expected %d%s\n", name, host_name, status, want, good ? "" : "  <-- wrong");
    if (!left_clean) serial::printf("[userland]   the work directory was not left empty\n");
    good = good && left_clean;
    (void)lens::remove_tree(K.domain, root, "h3-selftest/pework");
    if (host.ok()) (void)lens::close(K.domain, host.value());
    return good;
}

bool put_narrow(lens::Domain& d, lens::Lens dir) {
    return put_blob(d, dir, "pehost32", apx_pehost32_start, apx_pehost32_end) &&
               put_blob(d, dir, "console.exe", pe32_console_start, pe32_console_end) &&
               put_blob(d, dir, "fixed.exe", pe32_fixed_start, pe32_fixed_end) &&
               put_blob(d, dir, "teb.exe", pe32_teb_start, pe32_teb_end) &&
               put_blob(d, dir, "tlscb.exe", pe32_tlscb_start, pe32_tlscb_end) &&
               put_blob(d, dir, "stdio.exe", pe32_stdio_start, pe32_stdio_end) &&
               put_blob(d, dir, "crt.exe", pe32_crt_start, pe32_crt_end) &&
               put_blob(d, dir, "ucrt.exe", pe32_ucrt_start, pe32_ucrt_end) &&
               put_blob(d, dir, "dllmath.dll", pe32_dllmath_start, pe32_dllmath_end) &&
               put_blob(d, dir, "dllchain.dll", pe32_dllchain_start, pe32_dllchain_end) &&
               put_blob(d, dir, "dllplug.dll", pe32_dllplug_start, pe32_dllplug_end) &&
               put_blob(d, dir, "dllfail.dll", pe32_dllfail_start, pe32_dllfail_end) &&
               put_blob(d, dir, "dyn.exe", pe32_dyn_start, pe32_dyn_end) &&
               put_blob(d, dir, "sysio.exe", pe32_sysio_start, pe32_sysio_end) &&
               put_blob(d, dir, "argv.exe", pe32_argv_start, pe32_argv_end) &&
               put_blob(d, dir, "files.exe", pe32_files_start, pe32_files_end) &&
               put_blob(d, dir, "threads.exe", pe32_threads_start, pe32_threads_end) &&
               put_blob(d, dir, "thrdll.dll", pe32_thrdll_start, pe32_thrdll_end) &&
               put_blob(d, dir, "except.exe", pe32_except_start, pe32_except_end) &&
               put_blob(d, dir, "gnucxx.exe", pe32_gnucxx_start, pe32_gnucxx_end) &&
               put_blob(d, dir, "memory.exe", pe32_memory_start, pe32_memory_end) &&
               put_blob(d, dir, "procs.exe", pe32_procs_start, pe32_procs_end) &&
               put_blob(d, dir, "dlldata.dll", pe32_dlldata_start, pe32_dlldata_end) &&
               put_blob(d, dir, "dlllate.dll", pe32_dlllate_start, pe32_dlllate_end);
}

bool run_narrow(lens::Table& K, lens::Lens root) {
    constexpr const char* PLACE = "h3-selftest/apps32";
    struct {
        const char* name;
        i32 want;
    } const programs[] = {
        { "console.exe", 9 },
        { "fixed.exe", 9 },
        { "teb.exe", 0 },
        { "tlscb.exe", 0 },
        { "stdio.exe", 0 },
        { "crt.exe", 7 },
        { "ucrt.exe", 7 },
        { "dyn.exe", 7 },
        { "sysio.exe", 6 },
        { "files.exe", 4 },
        { "threads.exe", 0 },
        { "except.exe", 12 },
        { "gnucxx.exe", static_cast<i32>(0xC0000005u) },
        { "memory.exe", 14 },
        { "procs.exe", 21 },
        { "dllmath.dll", static_cast<i32>(0xC000007Bu) },
        { "pehost32", static_cast<i32>(0xC000007Bu) },
    };
    bool ok = lens::mkdir(K.domain, root, PLACE).ok();
    lens::Result<lens::Lens> dir = lens::open_at(K.domain, root, PLACE, lens::Rights::all());
    ok = ok && dir.ok() && put_narrow(K.domain, dir.value());
    if (!ok) serial::writeln("[userland] could not write the 32-bit programs");
    for (const auto& p : programs)
        if (dir.ok()) ok = run_hosted(K, root, dir.value(), "pehost32", p.name, p.want, PLACE) && ok;
    if (dir.ok()) (void)lens::close(K.domain, dir.value());
    (void)lens::remove_tree(K.domain, root, PLACE);
    return ok;
}

bool run_pe(lens::Table& K, lens::Lens root, lens::Lens apps, const char* name, i32 want) { return run_hosted(K, root, apps, "pehost", name, want); }

bool run_files() {
    lens::Table& K = g_kernel_handles;
    bool ok = true;
    lens::Result<lens::Lens> rootr = lens::delegate(lens::boot_domain(), lens::boot_root("ram"), K.domain, lens::Rights::all());
    if (!rootr.ok()) {
        serial::writeln("[userland] file cases: could not obtain the RAM root");
        return false;
    }
    lens::Lens root = rootr.value();
    (void)lens::remove_tree(K.domain, root, "h3-selftest");
    ok = lens::mkdir(K.domain, root, "h3-selftest").ok() && lens::mkdir(K.domain, root, "h3-selftest/apps").ok() &&
         lens::mkdir(K.domain, root, "h3-selftest/work").ok() && lens::mkdir(K.domain, root, "h3-selftest/fuzz").ok();
    lens::Result<lens::Lens> appsr = lens::open_at(K.domain, root, "h3-selftest/apps", lens::Rights::all());
    if (!ok || !appsr.ok()) {
        serial::writeln("[userland] file cases: could not prepare the test directories");
        lens::close_all(K.domain);
        return false;
    }
    lens::Lens apps = appsr.value();

    const u8 ab[2] = { 'A', 'B' };
    const u8 apxd[4] = { 'A', 'P', 'X', 'D' };
    bool put = put_apx(K.domain, apps, "exit42", ublob_exit42, ublob_exit42_end, 0, nullptr, 0) &&
               put_apx(K.domain, apps, "datainit", ublob_apxdata, ublob_apxdata_end, 1, ab, 2) &&
               put_apx(K.domain, apps, "child", ublob_apxchild, ublob_apxchild_end, 2, apxd, 4) &&
               put_apx(K.domain, apps, "spin", ublob_apxspin, ublob_apxspin_end, 0, nullptr, 0) &&
               put_apx(K.domain, apps, "bad", ublob_apxspin, ublob_apxspin_end, 0, nullptr, 0) &&
               lens::put(K.domain, apps, "hello", lens::ConstBytes(apx_hello_start, static_cast<usize>(apx_hello_end - apx_hello_start))).ok() &&
               put_blob(K.domain, apps, "pehost", apx_pehost_start, apx_pehost_end) &&
               put_blob(K.domain, apps, "elfhost", apx_elfhost_start, apx_elfhost_end) &&
               put_blob(K.domain, apps, "linux.elf", elf_linux_start, elf_linux_end) &&
               put_blob(K.domain, apps, "linuxpie.elf", elf_linuxpie_start, elf_linuxpie_end) &&
               put_blob(K.domain, apps, "linux32.elf", elf_linux32_start, elf_linux32_end) &&
               put_blob(K.domain, apps, "macos", mac_suite_start, mac_suite_end) &&
               put_blob(K.domain, apps, "libbase.dylib", mac_base_start, mac_base_end) &&
               put_blob(K.domain, apps, "libextra.dylib", mac_extra_start, mac_extra_end) &&
               put_blob(K.domain, apps, "plugin.dylib", mac_plugin_start, mac_plugin_end) &&
               put_blob(K.domain, apps, "sysfuzz", apx_sysfuzz_start, apx_sysfuzz_end) &&
               put_blob(K.domain, apps, "console.exe", pe_console_start, pe_console_end) &&
               put_blob(K.domain, apps, "k32.exe", pe_k32_start, pe_k32_end) &&
               put_blob(K.domain, apps, "teb.exe", pe_teb_start, pe_teb_end) &&
               put_blob(K.domain, apps, "tlscb.exe", pe_tlscb_start, pe_tlscb_end) &&
               put_blob(K.domain, apps, "stdio.exe", pe_stdio_start, pe_stdio_end) &&
               put_blob(K.domain, apps, "crt.exe", pe_crt_start, pe_crt_end) &&
               put_blob(K.domain, apps, "ucrt.exe", pe_ucrt_start, pe_ucrt_end) &&
               put_blob(K.domain, apps, "dllmath.dll", pe_dllmath_start, pe_dllmath_end) &&
               put_blob(K.domain, apps, "dllchain.dll", pe_dllchain_start, pe_dllchain_end) &&
               put_blob(K.domain, apps, "dllplug.dll", pe_dllplug_start, pe_dllplug_end) &&
               put_blob(K.domain, apps, "dllfail.dll", pe_dllfail_start, pe_dllfail_end) &&
               put_blob(K.domain, apps, "dyn.exe", pe_dyn_start, pe_dyn_end) &&
               put_blob(K.domain, apps, "sysio.exe", pe_sysio_start, pe_sysio_end) &&
               put_blob(K.domain, apps, "argv.exe", pe_argv_start, pe_argv_end) &&
               put_blob(K.domain, apps, "files.exe", pe_files_start, pe_files_end) &&
               put_blob(K.domain, apps, "threads.exe", pe_threads_start, pe_threads_end) &&
               put_blob(K.domain, apps, "thrdll.dll", pe_thrdll_start, pe_thrdll_end) &&
               put_blob(K.domain, apps, "except.exe", pe_except_start, pe_except_end) &&
               put_blob(K.domain, apps, "gnucxx.exe", pe_gnucxx_start, pe_gnucxx_end) &&
               put_blob(K.domain, apps, "memory.exe", pe_memory_start, pe_memory_end) &&
               put_blob(K.domain, apps, "procs.exe", pe_procs_start, pe_procs_end) &&
               put_blob(K.domain, apps, "dlldata.dll", pe_dlldata_start, pe_dlldata_end) &&
               put_blob(K.domain, apps, "dlllate.dll", pe_dlllate_start, pe_dlllate_end) &&
               put_blob(K.domain, apps, "echo", apx_echo_start, apx_echo_end) &&
               lens::put(K.domain, apps, "short", lens::text_bytes("APX1 is not enough")).ok() &&
               lens::put(K.domain, apps, "empty", lens::ConstBytes(nullptr, 0)).ok();
    lens::Result<lens::Lens> badw = lens::open_at(K.domain, apps, "bad", lens::Right::Read | lens::Right::Write);
    if (put && badw.ok()) {
        u8 flip = 0;
        lens::Result<usize> got = lens::read(K.domain, badw.value(), 70, lens::Bytes(&flip, 1));
        flip ^= 0x40;
        put = got.ok() && got.value() == 1 && lens::write(K.domain, badw.value(), 70, lens::ConstBytes(&flip, 1)).ok() &&
              lens::sync(K.domain, badw.value()).ok();
        (void)lens::close(K.domain, badw.value());
    } else {
        put = false;
    }
    if (!put) {
        serial::writeln("[userland] file cases: could not write the test images");
        lens::close_all(K.domain);
        return false;
    }

    const lens::Rights run = lens::Right::Read | lens::Right::Execute;
    {
        lens::Result<lens::Lens> f = lens::open_at(K.domain, apps, "exit42", run);
        i64 error = -1;
        Process* p = f.ok() ? launch_file(nullptr, K, f.value(), nullptr, lens::Lens(), &error) : nullptr;
        i32 status = -1;
        bool good = p && wait(p, &status, WAIT_MS) && status == 42;
        good = (p && reap(p)) && good;
        serial::printf("[userland] process started from an APX file in the RAM realm: status %d%s\n", status, good ? "" : "  <-- wrong");
        ok = good && ok;
    }
    {
        lens::Result<lens::Lens> f = lens::open_at(K.domain, apps, "hello", run);
        i64 error = -1;
        Process* p = f.ok() ? launch_file(nullptr, K, f.value(), nullptr, lens::Lens(), &error) : nullptr;
        i32 status = -1;
        bool good = p && wait(p, &status, WAIT_MS) && status == 42;
        good = (p && reap(p)) && good;
        serial::printf("[userland] a C++ program built by the userland toolchain, with initialised data, zeroed data, floating point and a syscall: status %d%s\n",
                        status, good ? "" : "  <-- wrong");
        ok = good && ok;
    }
    {
        lens::Result<lens::Lens> f = lens::open_at(K.domain, apps, "sysfuzz", run);
        lens::Result<lens::Lens> fuzzdir = lens::open_at(K.domain, root, "h3-selftest/fuzz", lens::Rights::all());
        lens::Result<lens::Lens> scratch = fuzzdir.ok() ? lens::narrow(K.domain, fuzzdir.value(), lens::RIGHTS_READ_WRITE | lens::Right::Delegate) : lens::Result<lens::Lens>::fail(lens::Status::Denied);
        lens::Result<lens::Lens> given = lens::narrow(K.domain, apps, lens::Right::Read | lens::Right::Enumerate | lens::Right::Execute | lens::Right::Delegate);
        if (fuzzdir.ok() && bootcfg::get().sysfuzz_seed != 0) {
            char digits[24];
            u32 n = 0;
            for (u64 v = bootcfg::get().sysfuzz_seed; v != 0; v /= 10) digits[n++] = static_cast<char>('0' + v % 10);
            u8 text[24];
            for (u32 i = 0; i < n; ++i) text[i] = static_cast<u8>(digits[n - 1 - i]);
            (void)put_blob(K.domain, fuzzdir.value(), "seed", text, text + n);
        }
        i64 error = -1;
        u64 started = clock::uptime_ms();
        Process* p = f.ok() && scratch.ok() && given.ok() ? launch_file(nullptr, K, f.value(), &K, scratch.value(), &error, given.value()) : nullptr;
        i32 status = -1;
        if (!p) serial::printf("[userland] syscall fuzzer could not be launched: error %ld\n", error);
        bool good = p && wait(p, &status, 90000) && status == 0;
        u64 took = clock::uptime_ms() - started;
        good = (p && reap(p)) && good;
        bool contained = !lens::open_at(K.domain, root, "h3-selftest/sysfuzz-esc", lens::Right::Read).ok() &&
                         !lens::open_at(K.domain, root, "sysfuzz-esc", lens::Right::Read).ok() &&
                         !lens::open_at(K.domain, apps, "sysfuzz-esc", lens::Right::Read).ok();
        for (u32 i = 0; i < 300 && live_processes() != 0; ++i) {
            (void)sweep_detached();
            if (live_processes() != 0) orbital::sleep_ms(10);
        }
        serial::printf("[userland] syscall fuzzer from ring 3 (garbage arguments to every call, output buffers across unmapped pages, copies racing unmaps, handles racing closes, a scratch directory, pipes, child processes): status %d after %lu ms, nothing created outside its directory: %s, no process left: %s%s\n",
                        status, took, contained ? "yes" : "NO", live_processes() == 0 ? "yes" : "NO", good && contained && live_processes() == 0 ? "" : "  <-- wrong");
        ok = good && contained && live_processes() == 0 && ok;
    }
    {
        bool pe = run_pe(K, root, apps, "console.exe", 9);
        pe = run_pe(K, root, apps, "k32.exe", 0) && pe;
        pe = run_pe(K, root, apps, "teb.exe", 0) && pe;
        pe = run_pe(K, root, apps, "tlscb.exe", 0) && pe;
        pe = run_pe(K, root, apps, "stdio.exe", 0) && pe;
        pe = run_pe(K, root, apps, "crt.exe", 7) && pe;
        pe = run_pe(K, root, apps, "ucrt.exe", 7) && pe;
        pe = run_pe(K, root, apps, "dyn.exe", 7) && pe;
        pe = run_pe(K, root, apps, "sysio.exe", 6) && pe;
        pe = run_pe(K, root, apps, "files.exe", 4) && pe;
        pe = run_pe(K, root, apps, "threads.exe", 0) && pe;
        pe = run_pe(K, root, apps, "except.exe", 12) && pe;
        pe = run_pe(K, root, apps, "gnucxx.exe", static_cast<i32>(0xC0000005u)) && pe;
        pe = run_pe(K, root, apps, "memory.exe", 14) && pe;
        pe = run_pe(K, root, apps, "procs.exe", 21) && pe;
        pe = run_pe(K, root, apps, "dllmath.dll", static_cast<i32>(0xC000007Bu)) && pe;
        pe = run_pe(K, root, apps, "short", static_cast<i32>(0xC000007Bu)) && pe;
        pe = run_pe(K, root, apps, "hello", static_cast<i32>(0xC000007Bu)) && pe;
        pe = run_narrow(K, root) && pe;
        ok = pe && ok;
    }
    {
        bool elf = run_hosted(K, root, apps, "elfhost", "linux.elf", 11);
        elf = run_hosted(K, root, apps, "elfhost", "linuxpie.elf", 11) && elf;
        elf = run_hosted(K, root, apps, "elfhost", "linux32.elf", 11) && elf;
        elf = run_hosted(K, root, apps, "elfhost", "macos", 0) && elf;
        elf = run_hosted(K, root, apps, "elfhost", "plugin.dylib", 127) && elf;
        elf = run_hosted(K, root, apps, "elfhost", "short", 126) && elf;
        elf = run_hosted(K, root, apps, "elfhost", "console.exe", 126) && elf;
        ok = elf && ok;
    }
    {
        const char* echo_args[] = { "echo", "one", "two words" };
        const char* bare[] = { "echo" };
        const char* hello_args[] = { "hello" };
        const char* tricky[] = { "argv.exe", "x", "a \"q\" b", "", "back\\" };
        const char* env[] = { "GREETING=hi there", "SHELL=helm" };
        bool started = run_started(K, root, apps, Started{ "echo", false, echo_args, 3, nullptr, 0, "from stdin\n", 11 }, 0, "one two words\nfrom stdin\n",
                                   "a native program given arguments and standard input");
        started = run_started(K, root, apps, Started{ "echo", false, bare, 1, nullptr, 0, nullptr, 0 }, 0, "\n", "a native program given no input") && started;
        started = run_started(K, root, apps, Started{ "echo", false, bare, 1, nullptr, 0, "", 0 }, 0, "\n", "a native program given empty input that is already closed") && started;
        started = run_started(K, root, apps, Started{ "hello", false, hello_args, 1, nullptr, 0, nullptr, 0 }, 42, "hello from a C++ APX program\n",
                              "a native program that checks its own start-up message") && started;
        started = run_started(K, root, apps, Started{ "argv.exe", true, tricky, 5, env, 2, "ab\ncd\n", 6 }, 5,
                              "argc=5\nargv[0]=<argv.exe>\nargv[1]=<x>\nargv[2]=<a \"q\" b>\nargv[3]=<>\nargv[4]=<back\\>\n"
                              "cmdline=<argv.exe x \"a \\\"q\\\" b\" \"\" back\\>\nmodule=<A:\\argv.exe>\nGREETING=<hi there>\nSHELL=<helm>\nstdin 6 bytes\nab\ncd\n",
                              "a Windows program given arguments, an environment and standard input") && started;
        constexpr u32 LONG_TEXT = 1500;
        static char long_input[LONG_TEXT + 1];
        static char long_output[LONG_TEXT + 160];
        for (u32 i = 0; i < LONG_TEXT; ++i) long_input[i] = static_cast<char>('a' + (i * 7 + i / 26) % 26);
        const char head[] = "argc=1\nargv[0]=<argv.exe>\ncmdline=<argv.exe>\nmodule=<A:\\argv.exe>\nGREETING=<unset>\nSHELL=<unset>\nstdin 1500 bytes\n";
        u32 at = 0;
        while (head[at]) {
            long_output[at] = head[at];
            ++at;
        }
        for (u32 i = 0; i < LONG_TEXT; ++i) long_output[at + i] = long_input[i];
        started = run_started(K, root, apps, Started{ "argv.exe", true, tricky, 1, nullptr, 0, long_input, LONG_TEXT }, 1, long_output,
                              "a Windows program that prints 1,500 bytes in one call") && started;
        ok = started && ok;
    }
    {
        lens::Result<lens::Lens> echo = lens::open_at(K.domain, apps, "echo", lens::Right::Read | lens::Right::Execute);
        lens::Result<lens::Lens> plain = lens::open_at(K.domain, apps, "hello", lens::Right::Read);
        bool refused_ok = echo.ok() && plain.ok();
        if (refused_ok) {
            static const char* many[startup::MAX_ARGS + 1];
            for (u32 i = 0; i <= startup::MAX_ARGS; ++i) many[i] = "x";
            const char* holes[] = { "a", nullptr };
            static char big[startup::MAX_LONG_TEXT + 1];
            for (u32 i = 0; i + 1 < sizeof(big); ++i) big[i] = 'a';
            big[sizeof(big) - 1] = 0;
            const char* fat[] = { big };
            (void)sweep_detached();
            u32 before = live_processes();
            u32 handles_before = lens::live_count(K.domain);
            i64 e1 = 0, e2 = 0, e3 = 0, e4 = 0;
            Startup t1;
            t1.argv = many;
            t1.argc = startup::MAX_ARGS + 1;
            Startup t2;
            t2.argv = holes;
            t2.argc = 2;
            Startup t3;
            t3.argv = fat;
            t3.argc = 1;
            Startup t4;
            t4.directory = plain.value();
            Process* p1 = launch_started("t", K, echo.value(), t1, &e1);
            Process* p2 = launch_started("t", K, echo.value(), t2, &e2);
            Process* p3 = launch_started("t", K, echo.value(), t3, &e3);
            Process* p4 = launch_started("t", K, echo.value(), t4, &e4);
            bool good = !p1 && !p2 && !p3 && !p4 && e1 == handleabi::ERR_TOOBIG && e2 == userabi::ERR_INVAL && e3 == handleabi::ERR_TOOBIG &&
                        e4 == handleabi::ERR_DENIED && live_processes() == before && lens::live_count(K.domain) == handles_before && frames_live() == 0;
            serial::printf("[userland] start-up refusals: too many arguments %ld, a null argument %ld, too much text %ld, a handle that cannot be delegated %ld, nothing leaked: %s%s\n",
                            e1, e2, e3, e4, good ? "yes" : "NO", good ? "" : "  <-- wrong");
            ok = good && ok;
        } else {
            serial::writeln("[userland] file cases: could not open the start-up refusal targets");
            ok = false;
        }
    }
    {
        lens::Result<lens::Lens> f = lens::open_at(K.domain, apps, "datainit", run);
        i64 error = -1;
        Process* p = f.ok() ? launch_file(nullptr, K, f.value(), nullptr, lens::Lens(), &error) : nullptr;
        i32 status = -1;
        bool good = p && wait(p, &status, WAIT_MS) && status == 0x42;
        good = (p && reap(p)) && good;
        serial::printf("[userland] initial data from the image is in place and the rest of the data page is zero: status %d%s\n", status,
                        good ? "" : "  <-- wrong");
        ok = good && ok;
    }
    {
        lens::Result<lens::Lens> noexec = lens::open_at(K.domain, apps, "exit42", lens::Right::Read);
        lens::Result<lens::Lens> bad = lens::open_at(K.domain, apps, "bad", run);
        lens::Result<lens::Lens> shortf = lens::open_at(K.domain, apps, "short", run);
        lens::Result<lens::Lens> empty = lens::open_at(K.domain, apps, "empty", run);
        bool opened = noexec.ok() && bad.ok() && shortf.ok() && empty.ok();
        bool r = opened;
        if (opened) {
            r = refused(K, noexec.value(), handleabi::ERR_DENIED, "a file without the execute right") && r;
            r = refused(K, bad.value(), handleabi::ERR_BADIMAGE, "an image with one flipped byte") && r;
            r = refused(K, shortf.value(), handleabi::ERR_BADIMAGE, "a file shorter than an APX header") && r;
            r = refused(K, empty.value(), handleabi::ERR_BADIMAGE, "an empty file") && r;
            r = refused(K, apps, fileabi::ERR_WRONGTYPE, "a directory") && r;
            r = refused(K, lens::Lens(0x7777777700000099ull), handleabi::ERR_BADHANDLE, "a handle that does not exist") && r;
        } else {
            serial::writeln("[userland] file cases: could not open the refusal targets");
        }
        ok = r && ok;
    }
    {
        lens::Result<lens::Lens> work = lens::open_at(K.domain, root, "h3-selftest/work", lens::Rights::all());
        lens::Result<lens::Lens> given = work.ok() ? lens::narrow(K.domain, work.value(), lens::RIGHTS_READ_WRITE | lens::Right::Delegate) : work;
        Process* p = given.ok() ? launch_with("fileio", image_of(ublob_fileio, ublob_fileio_end, 2), K, given.value()) : nullptr;
        i32 status = -1;
        bool good = p && wait(p, &status, WAIT_MS) && status == 0;
        good = (p && reap(p)) && good;
        bool hello = good && file_equals(K.domain, work.value(), "f.txt", "hello");
        bool nested = good && lens::open_at(K.domain, work.value(), "sub/g.txt", lens::Right::Read).ok();
        serial::printf("[userland] file and pipe syscalls from ring 3 on a directory handle: status %d, the file holds the data: %s, the nested file exists: %s%s\n",
                        status, hello ? "yes" : "NO", nested ? "yes" : "NO", good && hello && nested ? "" : "  <-- wrong");
        ok = good && hello && nested && ok;
    }
    {
        u64 reaped_before = detached_reaped();
        lens::Result<lens::Lens> given = lens::narrow(K.domain, apps, lens::Right::Read | lens::Right::Enumerate | lens::Right::Execute | lens::Right::Delegate);
        Process* p = given.ok() ? launch_with("spawner", image_of(ublob_spawner, ublob_spawner_end, 2), K, given.value()) : nullptr;
        i32 status = -1;
        bool good = p && wait(p, &status, WAIT_MS) && status == 0;
        good = (p && reap(p)) && good;
        for (u32 i = 0; i < 300 && live_processes() != 0; ++i) {
            (void)sweep_detached();
            if (live_processes() != 0) orbital::sleep_ms(10);
        }
        u64 swept = detached_reaped() - reaped_before;
        bool clean = live_processes() == 0 && frames_live() == 0;
        serial::printf("[userland] a process that spawns children from files, waits on them, kills one, and leaves two running: status %d, %lu children were reaped by the sweeper, nothing left: %s%s\n",
                        status, swept, clean ? "yes" : "NO", good && clean && swept == 4 ? "" : "  <-- wrong");
        ok = good && clean && swept == 4 && ok;
    }
    (void)lens::remove_tree(K.domain, root, "h3-selftest");
    lens::close_all(K.domain);
    bool closed = lens::live_count(K.domain) == 0;
    ok = closed && ok;
    return ok;
}

constexpr u32 TOGETHER = 4;
constexpr u32 TOGETHER_LINES = 1200;
constexpr u32 TOGETHER_LINE = 20;
constexpr u64 MEET_MS = 10000;

volatile u32 g_met = 0;

struct Runner {
    u32 id;
    char* input;
    u64 seen;
    bool matches;
    bool met;
    apps::Report report;
    volatile u32 finished;
};

void runner_line(u32 id, u32 line, char* out) {
    const char pattern[] = "runner 0 line 00000\n";
    for (u32 i = 0; i < TOGETHER_LINE; ++i) out[i] = pattern[i];
    out[7] = static_cast<char>('0' + id);
    for (u32 i = 0; i < 5; ++i) {
        out[18 - i] = static_cast<char>('0' + line % 10);
        line /= 10;
    }
}

void runner_emit(void* ctx, const char* text, u32 length) {
    Runner* r = static_cast<Runner*>(ctx);
    if (r->seen == 0) {
        __atomic_add_fetch(&g_met, 1u, __ATOMIC_ACQ_REL);
        u64 until = clock::uptime_ms() + MEET_MS;
        while (__atomic_load_n(&g_met, __ATOMIC_ACQUIRE) < TOGETHER && clock::uptime_ms() < until) orbital::sleep_ms(2);
        r->met = __atomic_load_n(&g_met, __ATOMIC_ACQUIRE) >= TOGETHER;
    }
    for (u32 i = 0; i < length; ++i, ++r->seen) {
        char want = r->seen == 0 ? static_cast<char>('0' + r->id) : r->seen == 1 ? '\n' : 0;
        if (r->seen >= 2) want = r->seen - 2 < TOGETHER_LINES * TOGETHER_LINE ? r->input[r->seen - 2] : 0;
        r->matches = r->matches && text[i] == want;
    }
}

void runner_task(void* ctx) {
    Runner* r = static_cast<Runner*>(ctx);
    char digit[2] = { static_cast<char>('0' + r->id), 0 };
    const char* args[] = { digit };
    apps::Request request;
    request.name = "echo";
    request.args = args;
    request.arg_count = 1;
    request.input = r->input;
    request.input_length = TOGETHER_LINES * TOGETHER_LINE;
    request.emit = &runner_emit;
    request.ctx = r;
    r->report = apps::run(request);
    __atomic_store_n(&r->finished, 1u, __ATOMIC_RELEASE);
    orbital::exit_current();
}

bool run_together() {
    bool installed = apps::install();
    Runner* runners = static_cast<Runner*>(kheap::alloc_zeroed(TOGETHER * sizeof(Runner)));
    bool ok = installed && runners;
    u32 started = 0;
    for (u32 i = 0; ok && i < TOGETHER; ++i) {
        Runner& r = runners[i];
        r.id = i + 1;
        r.matches = true;
        r.input = static_cast<char*>(kheap::alloc(TOGETHER_LINES * TOGETHER_LINE));
        ok = r.input != nullptr;
        for (u32 line = 0; ok && line < TOGETHER_LINES; ++line) runner_line(r.id, line, r.input + line * TOGETHER_LINE);
    }
    for (u32 i = 0; ok && i < TOGETHER; ++i) {
        ok = orbital::spawn("together", &runner_task, &runners[i]);
        started += ok ? 1 : 0;
    }
    u32 good = 0, met = 0;
    for (u32 i = 0; i < started; ++i) {
        Runner& r = runners[i];
        while (!__atomic_load_n(&r.finished, __ATOMIC_ACQUIRE)) orbital::sleep_ms(5);
        met += r.met ? 1 : 0;
        good += r.report.outcome == apps::Outcome::Finished && r.report.status == 0 && r.matches && r.seen == 2 + TOGETHER_LINES * TOGETHER_LINE ? 1 : 0;
    }
    if (runners) {
        for (u32 i = 0; i < TOGETHER; ++i)
            if (runners[i].input) kheap::free(runners[i].input);
        kheap::free(runners);
    }
    lens::Table* table = static_cast<lens::Table*>(kheap::alloc_zeroed(sizeof(lens::Table)));
    bool removed = false;
    if (table) {
        lens::Result<lens::Lens> root = lens::delegate(lens::boot_domain(), lens::boot_root("ram"), table->domain, lens::Rights::all());
        removed = root.ok() && lens::remove_tree(table->domain, root.value(), "apps").ok();
        lens::close_all(table->domain);
        kheap::free(table);
    }
    ok = ok && good == TOGETHER && met == TOGETHER && removed;
    serial::printf("[userland] %u programs run at the same time, each with its own input and output through pipes smaller than the text: %u running together, %u with exactly their own output%s\n",
                    TOGETHER, met, good, ok ? "" : "  <-- wrong");
    return ok;
}

volatile u32 g_done = 0;

void orchestrator(void*) {
    if (!supported()) {
        serial::writeln("[selftest] userland: skipped");
        __atomic_store_n(&g_done, 1u, __ATOMIC_RELEASE);
        return;
    }
    bool ok = entry_paths_fenced();
    for (const Case& c : g_cases) ok = run_case(c) && ok;
    ok = run_workers() && ok;
    ok = run_base_mix() && ok;
    ok = run_vector_state() && ok;
    ok = run_kill() && ok;
    ok = run_kill_latency() && ok;
    ok = run_handles() && ok;
    ok = run_vm() && ok;
    ok = run_files() && ok;
    ok = run_together() && ok;
    ok = run_nmi() && ok;
    ok = ok && frames_live() == 0 && live_processes() == 0;
    ok = ok && frames_quarantined() == 0;
    const u64 sound_rings = (hda::present(hda::Side::Play) ? 1 : 0) + (hda::present(hda::Side::Record) ? 1 : 0);
    ok = ok && memobj::live_pages() == sound_rings * hda::RING_PAGES && memobj::live_objects() == sound_rings && memobj::quarantined_pages() == 0;
    ok = ok && lens::channel::live_channels() == 0 && impl::live_listings() == 0;
    serial::printf("[userland] channels still alive: %u\n", lens::channel::live_channels());
    serial::printf("[userland] memory objects still alive: %lu, pages %lu (the sound device keeps %lu)\n", memobj::live_objects(), memobj::live_pages(), sound_rings);
    serial::printf("[userland] frames still held: %lu, processes still live: %u\n", frames_live(), live_processes());
    const u64 open_lock = __atomic_load_n(&cpu::g_open_lock, __ATOMIC_RELAXED);
    if (open_lock) serial::printf("[selftest] locks: MISMATCH, a spinlock was taken with interrupts on at %p\n", open_lock);
    else serial::writeln("[selftest] locks: ok");
    serial::printf("[selftest] userland: %s\n", ok ? "ok" : "MISMATCH");
    __atomic_store_n(&g_done, 1u, __ATOMIC_RELEASE);
}

}

bool selftest_done() { return __atomic_load_n(&g_done, __ATOMIC_ACQUIRE) != 0; }

void spawn_selftest() {
    if (orbital::spawn("userland-selftest", &orchestrator, nullptr)) return;
    serial::writeln("[userland] could not start the ring-3 self-test");
    __atomic_store_n(&g_done, 1u, __ATOMIC_RELEASE);
}

}
