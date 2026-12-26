#pragma once
#include "exec.hpp"

namespace lx::fork {

constexpr u32 MAGIC = 0x4B524F46;
constexpr u32 EACH = 12;
constexpr u32 MAX_GIVEN = 16 * EACH;
constexpr u32 WHOLE_IMAGE = ~0u;
constexpr u32 PIECES = 16;
constexpr u64 LEAST_PIECE = 256;
constexpr u64 WINDOW = 1024;
constexpr u32 SPARE_REGIONS = 24;
constexpr u64 FLAGS_KNOWN = CLONE_VFORK | CLONE_SETTLS | CLONE_PARENT_SETTID | CLONE_CHILD_CLEARTID | CLONE_CHILD_SETTID | CLONE_CLEAR_SIGHAND | CLONE_SYSVSEM;

enum class Job : u32 { Copy = 1, Program };

struct Note {
    u32 magic;
    Job job;
    u32 count;
    u32 last;
    u32 place[EACH];
};
static_assert(sizeof(Note) <= startup::MAX_MESSAGE);

struct Given {
    Job job;
    u32 count;
    u64 image;
    u32 place[MAX_GIVEN];
    u64 handle[MAX_GIVEN];
};

inline constinit Lock g_lock{};
inline u64 g_piece[PIECES];
inline u64 g_piece_pages = 0;
inline u64 g_host_file = 0;

struct Remembered {
    u64 set;
    u64 clear;
    bool clear_handlers;
};
inline Remembered g_child_tid{};

template <typename Each>
bool each_fragment(Each each) {
    u64 gone = 0;
    for (u32 r = 0; r < mem::g.runs; ++r) {
        const mem::Run run = mem::g.run[r];
        for (u64 at = run.base; at < run.end;) {
            const mem::Area* a = mem::find(at);
            if (!a) return false;
            if (a->shared) {
                at = least(a->end, run.end);
                continue;
            }
            const u64 inside = gone % g_piece_pages;
            const u64 pages = least((least(a->end, run.end) - at) / PAGE, g_piece_pages - inside);
            if (!each(at, pages, mem::usable(a->prot), static_cast<u32>(gone / g_piece_pages), inside)) return false;
            at += pages * PAGE;
            gone += pages;
        }
    }
    return true;
}

class Sender {
public:
    Sender(u64 channel, Job job) : channel_(channel), base_(os::image().base) {
        note_ = Note{ MAGIC, job, 0, 0, {} };
    }
    ~Sender() {
        for (u32 i = 0; i < note_.count; ++i) os::handle_close(handle_[i]);
    }
    Sender(const Sender&) = delete;
    Sender& operator=(const Sender&) = delete;

    void give(u64 handle, u32 place) {
        if (note_.count == EACH) send(false);
        if (note_.count == EACH) {
            os::handle_close(handle);
            return;
        }
        note_.place[note_.count] = place;
        handle_[note_.count++] = handle;
    }
    void give(u64 handle, const u64& slot) { give(handle, static_cast<u32>(reinterpret_cast<u64>(&slot) - base_)); }
    void share(const u64& slot) {
        if (!slot) return;
        u64 copy = 0;
        const i64 e = os::handle_copy(slot, RIGHTS_ALL, &copy);
        if (e) fail(e);
        else give(copy, slot);
    }
    i64 finish() {
        send(true);
        return error_;
    }
    void fail(i64 e) {
        if (!error_) error_ = e;
    }

private:
    void send(bool last) {
        note_.last = last;
        const i64 e = error_ ? error_ : os::channel_send(channel_, &note_, sizeof(note_), handle_, note_.count);
        if (e) return fail(e);
        note_.count = 0;
    }

    u64 channel_;
    u64 base_;
    Note note_;
    u64 handle_[EACH];
    i64 error_ = 0;
};

class Still {
public:
    Still(Process& p) : p_(p) { each([](Lock& l) { l.take(); }, false); }
    ~Still() { each([](Lock& l) { l.give(); }, true); }
    Still(const Still&) = delete;
    Still& operator=(const Still&) = delete;

private:
    template <typename Do>
    void each(Do act, bool back) {
        constexpr u32 SETS = events::MAX_SETS + MAX_FILES;
        Lock* const outer[] = { &fs::g_names_lock, &timers::g_lock, &events::g_sets_lock, &net::g_letter_lock };
        Lock* const inner[] = { &tty::g_lock, &task::g_threads_lock, &task::g_children_lock, &task::g_futex_lock, &p_.lock, &fs::g_files_lock, &task::g_signals_lock, &mem::g.lock };
        Lock* list[sizeof(outer) / sizeof(*outer) + SETS + sizeof(inner) / sizeof(*inner)];
        u32 n = 0;
        for (Lock* l : outer) list[n++] = l;
        for (events::Set& s : events::g_sets) list[n++] = &s.lock;
        for (net::Socket& s : net::g_socket) list[n++] = &s.lock;
        for (Lock* l : inner) list[n++] = l;
        for (u32 i = 0; i < n; ++i) act(*list[back ? n - 1 - i : i]);
    }

    Process& p_;
};

struct Copied {
    u64 delta;

    template <typename T>
    T& operator()(T& original) const { return *reinterpret_cast<T*>(reinterpret_cast<u64>(&original) + delta); }
};

template <typename T>
void wipe(T& what) { __builtin_memset(static_cast<void*>(&what), 0, sizeof(what)); }

inline void copy_pages(void* to, const void* from, u64 bytes) {
    asm volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(bytes) : : "memory");
}

inline i64 copy_memory(Sender& sender) {
    if (!mem::share_areas()) return ENOMEM;
    u32 regions = 0;
    for (u32 i = 0; i < mem::g.areas; ++i) regions += mem::g.area[i].shared != 0;
    for (const mem::SharedPart& s : mem::g.shared) sender.share(s.object);
    u64 total = 0;
    g_piece_pages = vmregion::MAX_MAPPED_PAGES;
    (void)each_fragment([&](u64, u64 pages, u32, u32, u64) {
        total += pages;
        return true;
    });
    g_piece_pages = most(LEAST_PIECE, (total + PIECES - 1) / PIECES);
    if (!each_fragment([&](u64, u64, u32, u32, u64) { return ++regions + SPARE_REGIONS <= vmregion::MAX_REGIONS; })) return ENOMEM;
    for (u64 i = 0; i * g_piece_pages < total; ++i) {
        u64 object = 0;
        if (os::object_create(least(g_piece_pages, total - i * g_piece_pages), &object) != 0) return ENOMEM;
        const bool copied = each_fragment([&](u64 base, u64 pages, u32 prot, u32 piece, u64 offset) {
            if (piece != i) return true;
            if (prot == 0 && os::memory_protect(base, pages, PROT_READ) != 0) return false;
            bool good = true;
            for (u64 done = 0; done < pages && good;) {
                const u64 part = least(pages - done, WINDOW);
                const i64 at = os::object_map(object, 0, offset + done, part, PROT_READ | PROT_WRITE);
                good = at > 0;
                if (!good) break;
                copy_pages(reinterpret_cast<void*>(at), reinterpret_cast<const void*>(base + done * PAGE), part * PAGE);
                os::memory_unmap(static_cast<u64>(at), part);
                done += part;
            }
            if (prot == 0) (void)os::memory_protect(base, pages, 0);
            return good;
        });
        sender.give(object, g_piece[i]);
        if (!copied) return ENOMEM;
    }
    return 0;
}

inline void copy_files(const Copied& copied, Sender& sender, const Process& p) {
    u32 refs[MAX_FILES] = {};
    for (const Descriptor& d : p.fd)
        if (d.open) ++refs[d.file];
    bool kept[events::MAX_SETS] = {};
    for (u32 i = 0; i < MAX_FILES; ++i) {
        const File& f = fs::g_files[i];
        File& c = copied(fs::g_files[i]);
        if (!refs[i]) {
            wipe(c);
            wipe(copied(net::g_socket[i]));
            continue;
        }
        c.refs = refs[i];
        c.lock = Lock{};
        c.listing = 0;
        net::Socket& s = copied(net::g_socket[i]);
        s.lock = Lock{};
        if (f.kind == Kind::Socket) {
            s.plug.handle = s.plug.spare = 0;
            sender.share(net::g_socket[i].plug.handle);
            continue;
        }
        if (f.kind != Kind::Event && f.kind != Kind::Epoll) {
            sender.share(f.handle);
            continue;
        }
        u64 pair[2] = {};
        if (const i64 e = os::pipe_create(64, pair)) {
            sender.fail(e);
            continue;
        }
        const u8 one = 1;
        if (f.kind == Kind::Epoll) kept[f.position] = true;
        else if (f.position) (void)os::file_write(pair[1], 0, &one, 1);
        sender.give(pair[0], f.handle);
        sender.give(pair[1], f.listing);
    }
    u32 used = 0;
    for (u32 i = 0; i < events::MAX_SETS; ++i) {
        events::Set& s = copied(events::g_sets[i]);
        s.lock = Lock{};
        s.sleepers = 0;
        s.used = kept[i];
        used += kept[i];
        for (events::Watch& w : s.watch)
            if (w.file && !refs[w.file - fs::g_files]) w = events::Watch{};
    }
    copied(events::g_sets_used) = used;
    bool open[snd::MAX_OPEN + 1] = {};
    for (u32 i = 0; i < MAX_FILES; ++i)
        if (refs[i] && fs::g_files[i].kind == Kind::Sound) open[fs::g_files[i].position] = true;
    for (u32 i = 0; i < snd::MAX_OPEN; ++i) snd::leave_behind(copied(snd::g_dsp[i]), open[i]);
    for (const Sheet& s : fs::g_sheet) sender.share(s.object);
}

inline void copy_thread(const Copied& copied, const Thread& t, u32 pid) {
    Thread now = t;
    now.floating = nullptr;
    now.asleep = 0;
    now.kicks = 0;
    now.pending = 0;
    now.started = 1;
    now.parent_side = false;
    now.tid = pid;
    now.stack = os::main_stack();
    now.robust = now.clear_tid = now.set_child = now.set_parent = 0;
    now.process = &task::g_process;
    now.waiter = Waiter{};
    __builtin_memcpy(now.start_floating, t.floating, FLOATING_BYTES);
    keep_upper(now.start_upper);
    wipe(copied(task::g_thread));
    __builtin_memcpy(static_cast<void*>(&copied(task::g_thread[0])), &now, sizeof(now));
}

inline void copy_process(const Copied& copied, const Process& p, u32 pid, u32 parent) {
    Process& c = copied(task::g_process);
    if (&p != &task::g_process) __builtin_memcpy(static_cast<void*>(&c), static_cast<const void*>(&p), sizeof(c));
    c.lock = Lock{};
    c.pid = pid;
    c.parent = parent;
    wipe(copied(task::g_borrowed));
    wipe(copied(task::g_child));
    wipe(copied(timers::g_timer));
    copied(timers::g_next) = NEVER;
    copied(task::g_pending) = 0;
    copied(task::g_live) = 1;
    copied(task::g_leader_status) = 0;
    copied(task::g_replaced) = task::STAY;
    copied(task::g_replacer) = nullptr;
    copied(task::g_leader) = &task::g_thread[0];
    copied(task::g_waiters) = nullptr;
    copied(tty::g_line).flush();
}

inline void open_locks(const Copied& copied) {
    Lock* const list[] = { &fs::g_names_lock, &timers::g_lock, &events::g_sets_lock, &events::g_making, &events::g_glancing, &tty::g_lock, &task::g_threads_lock, &task::g_children_lock, &task::g_futex_lock,
                           &fs::g_files_lock, &task::g_signals_lock, &mem::g.lock, &exec::g_lock, &g_lock, &snd::g_dsp_lock, &net::g_letter_lock };
    for (Lock* l : list) copied(*l) = Lock{};
}

inline i64 snapshot(Sender& sender, const Thread& t, Process& p, Job job, u32 pid, u32 parent) {
    const os::Image image = os::image();
    const u64 pages = page_up(image.bytes) / PAGE;
    Still still(p);
    if (job == Job::Copy)
        if (const i64 e = copy_memory(sender)) return e;
    u64 object = 0;
    if (os::object_create(pages, &object) != 0) return ENOMEM;
    const i64 at = os::object_map(object, 0, 0, pages, PROT_READ | PROT_WRITE);
    if (at <= 0) {
        os::handle_close(object);
        return ENOMEM;
    }
    copy_pages(reinterpret_cast<void*>(at), reinterpret_cast<const void*>(image.base), image.bytes);
    const Copied copied{ static_cast<u64>(at) - image.base };
    open_locks(copied);
    copy_files(copied, sender, p);
    copy_thread(copied, t, pid);
    copy_process(copied, p, pid, parent);
    if (job == Job::Program) wipe(copied(mem::g));
    os::memory_unmap(static_cast<u64>(at), pages);
    sender.give(object, WHOLE_IMAGE);
    const u64* const slots[] = { &fs::g_work, &fs::g_library, &g_host_file, &tty::g_keys, &tty::g_screen.handle, &tty::g_shared_object, &voice::g_line, &cometline::g_line };
    for (const u64* slot : slots) sender.share(*slot);
    u64 pair[2] = {};
    if (const i64 e = os::pipe_create(fileabi::MAX_PIPE_BYTES, pair)) sender.fail(e);
    else {
        sender.give(pair[0], task::g_kick[0]);
        sender.give(pair[1], task::g_kick[1]);
    }
    return 0;
}

inline bool ready(u64 wire) {
    Word w{};
    return os::channel_recv(wire, &w, sizeof(w), nullptr, 0, true) == static_cast<i64>(sizeof(w)) && w.what == Say::Ready;
}

inline i64 start(const Thread& t, Process& p, Job job, u32 pid, u32 parent, u64* process, u64* wire) {
    u64 end[2] = {};
    if (!fs::share_offsets() || os::channel_create(end) != 0) return EAGAIN;
    i64 e = 0;
    {
        Sender sender(end[0], job);
        const u64* const plan[] = { &exec::g_plan.program, &exec::g_plan.loader, &exec::g_plan.text };
        if (job == Job::Program)
            for (const u64* slot : plan) sender.share(*slot);
        e = snapshot(sender, t, p, job, pid, parent);
        if (e == 0 && sender.finish() != 0) e = EAGAIN;
    }
    if (e == 0) {
        const i64 made = os::process_start(end[1], process);
        if (made == 0) end[1] = 0;
        else e = EAGAIN;
    }
    if (e == 0 && !ready(end[0])) {
        os::handle_close(*process);
        e = ENOMEM;
    }
    if (e) {
        for (u64 h : end)
            if (h) os::handle_close(h);
        return e;
    }
    *wire = end[0];
    return 0;
}

inline i64 split(Thread& t, const CloneArgs& c) {
    if ((c.flags & ~FLAGS_KNOWN) || c.exit_signal > SIGNALS) return EINVAL;
    if (task::is_child(t)) return EAGAIN;
    if (!(t.mask & task::KEY_SIGNALS)) tty::look(t);
    if (task::deliverable(t)) return RESTART_ALWAYS;
    Guard one(g_lock);
    u32 pid = 0;
    {
        Guard guard(task::g_children_lock);
        if (!task::free_child()) return EAGAIN;
        pid = task::next_pid();
    }
    tty::hold(pid, tty::COPY_NS);
    trapabi::Record before = t.record;
    const u64 fs_before = t.fs;
    u64 process = 0, wire = 0;
    t.record.rax = 0;
    if (c.stack) t.record.rsp = c.stack + c.stack_bytes;
    if (c.flags & CLONE_SETTLS) t.fs = c.tls;
    g_child_tid = Remembered{ (c.flags & CLONE_CHILD_SETTID) ? c.child_tid : 0, (c.flags & CLONE_CHILD_CLEARTID) ? c.child_tid : 0, (c.flags & CLONE_CLEAR_SIGHAND) != 0 };
    const i64 e = start(t, task::g_process, Job::Copy, pid, task::g_process.pid, &process, &wire);
    t.record = before;
    t.fs = fs_before;
    if (e) {
        tty::settled(pid);
        return e;
    }
    tty::hold_on(pid, tty::SETTLE_NS);
    {
        Guard guard(task::g_children_lock);
        Child* child = task::free_child();
        if (child) *child = Child{ pid, task::g_process.group, process, wire, false, false, 0, 0 };
        else {
            (void)os::process_kill(process);
            os::handle_close(process);
            os::handle_close(wire);
            return EAGAIN;
        }
    }
    if (c.flags & CLONE_PARENT_SETTID) (void)mem::put(c.parent_tid, pid);
    return pid;
}

inline i64 clone(Thread& t, const CloneArgs& c) {
    if (c.flags & CLONE_THREAD) return task::new_thread(t, c);
    if (!(c.flags & CLONE_VM)) {
        const i64 pid = split(t, c);
        if (pid > 0) tty::let_settle(static_cast<u32>(pid));
        return pid;
    }
    return c.flags & CLONE_VFORK ? task::borrow(t, c) : ENOSYS;
}

inline i64 execute(Thread& t, i64 dirfd, u64 path_at, u64 argv, u64 env) {
    Path path;
    i64 e = fs::resolve_guest(*t.process, dirfd, path_at, &path);
    if (e) return e;
    fs::follow(&path);
    tty::settled(t.process->pid);
    const char* called = reinterpret_cast<const char*>(path_at);
    if (dirfd != AT_FDCWD && called[0] != '/') called = nullptr;
    if (task::is_child(t)) {
        u64 process = 0, wire = 0;
        {
            Guard one(g_lock);
            Guard guard(exec::g_lock);
            e = exec::prepare(*t.process, path, called, argv, env, &exec::g_plan);
            if (e) return e;
            e = start(t, *t.process, Job::Program, t.process->pid, task::g_process.pid, &process, &wire);
            exec::close_plan(&exec::g_plan);
        }
        if (e) return e;
        task::give_back(t, process, wire, 0);
        t.parent_side = true;
        return 0;
    }
    for (u32 seen = task::STAY; !__atomic_compare_exchange_n(&task::g_replaced, &seen, task::REPLACING, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); seen = task::STAY) {
        if (seen == task::REPLACED) return EAGAIN;
        os::yield();
    }
    exec::Plan plan;
    {
        Guard guard(exec::g_lock);
        e = exec::prepare(*t.process, path, called, argv, env, &plan);
    }
    if (e) {
        __atomic_store_n(&task::g_replaced, task::STAY, __ATOMIC_RELEASE);
        return e;
    }
    exec::replace(t, &plan);
    t.parent_side = true;
    return 0;
}

inline bool take_notes(u64 channel, Note note, const u64* first, Given* out) {
    u64 handle[EACH];
    __builtin_memcpy(handle, first, sizeof(handle));
    out->job = note.job;
    out->count = 0;
    out->image = 0;
    for (;;) {
        if (note.magic != MAGIC || note.job != out->job || note.count > EACH) return false;
        for (u32 i = 0; i < note.count; ++i) {
            if (note.place[i] == WHOLE_IMAGE) {
                out->image = handle[i];
                continue;
            }
            if (out->count == MAX_GIVEN || note.place[i] % sizeof(u64) || note.place[i] + sizeof(u64) > os::image().bytes) return false;
            out->place[out->count] = note.place[i];
            out->handle[out->count++] = handle[i];
        }
        if (note.last) return out->image != 0;
        const i64 n = os::channel_recv(channel, &note, sizeof(note), handle, EACH, true);
        if (n < 0 || handleabi::recv_bytes(n) != sizeof(note) || handleabi::recv_handles(n) != note.count) return false;
    }
}

[[gnu::noinline]] inline bool take_image(const Given& given) {
    const os::Image image = os::image();
    const u64 pages = page_up(image.bytes) / PAGE;
    const i64 at = os::object_map(given.image, 0, 0, pages, PROT_READ);
    if (at <= 0) return false;
    copy_pages(reinterpret_cast<void*>(image.base), reinterpret_cast<const void*>(at), image.bytes);
    os::memory_unmap(static_cast<u64>(at), pages);
    os::handle_close(given.image);
    for (u32 i = 0; i < given.count; ++i) *reinterpret_cast<u64*>(image.base + given.place[i]) = given.handle[i];
    asm volatile("" : : : "memory");
    return true;
}

inline bool map_shared() {
    for (Sheet& s : fs::g_sheet) {
        if (!s.object) continue;
        const OffsetPage* before = s.page;
        const i64 at = os::object_map(s.object, 0, 0, 1, PROT_READ | PROT_WRITE);
        if (at <= 0) return false;
        s.page = reinterpret_cast<OffsetPage*>(at);
        for (File& f : fs::g_files)
            if (f.shared && f.sheet == &s - fs::g_sheet + 1) f.shared = &s.page->slot[f.shared - before->slot];
    }
    if (!tty::g_shared_object) return true;
    const i64 at = os::object_map(tty::g_shared_object, 0, 0, 1, PROT_READ | PROT_WRITE);
    if (at > 0) tty::g_shared = reinterpret_cast<tty::Shared*>(at);
    return at > 0;
}

inline bool map_memory() {
    if (!each_fragment([](u64 base, u64 pages, u32 prot, u32 piece, u64 offset) { return piece < PIECES && os::object_map(g_piece[piece], base, offset, pages, prot) == static_cast<i64>(base); })) return false;
    for (u64& piece : g_piece) {
        if (piece) os::handle_close(piece);
        piece = 0;
    }
    for (u32 i = 0; i < mem::g.areas; ++i) {
        const mem::Area& a = mem::g.area[i];
        if (!a.shared) continue;
        const mem::SharedPart& s = mem::g.shared[a.shared - 1];
        if (os::object_map(s.object, a.base, (a.base - s.base) / PAGE, (a.end - a.base) / PAGE, mem::usable(a.prot)) != static_cast<i64>(a.base)) return false;
    }
    return true;
}

inline bool map_words() {
    exec::Words& w = exec::g_plan.words;
    const i64 at = os::object_map(exec::g_plan.text, 0, 0, page_up(w.bytes) / PAGE, PROT_READ | PROT_WRITE);
    w.at = at > 0 ? static_cast<u64>(at) : 0;
    return at > 0;
}

inline i64 arrive(u64 channel, const Note& note, const u64* first, bool (*attach)()) {
    constexpr i64 FAILED = SIGNAL_STATUS + SIGKILL;
    Given given;
    if (!take_notes(channel, note, first, &given) || !take_image(given)) return FAILED;
    task::g_wire = channel;
    task::g_waited = Spent{};
    task::seed_pids(os::thread_id());
    Process& p = task::g_process;
    Thread& t = task::g_thread[0];
    t.native = os::thread_id();
    t.life = static_cast<u32>(Life::Live);
    if (!map_shared() || !(given.job == Job::Copy ? map_memory() : map_words()) || !attach()) return FAILED;
    const Word ready{ Say::Ready, 0, 0 };
    if (given.job == Job::Program) {
        (void)os::channel_send(channel, &ready, sizeof(ready), nullptr, 0);
        exec::leave_old_program(p);
        const char* why = "";
        if (exec::begin_program(p, t, &exec::g_plan, &why) != 0) {
            exec::complain(exec::g_plan, why);
            return FAILED;
        }
    } else {
        if (g_child_tid.set) (void)mem::put(g_child_tid.set, u32{ t.tid });
        t.clear_tid = g_child_tid.clear;
        if (g_child_tid.clear_handlers)
            for (Action& a : p.action)
                if (a.handler != SIG_IGN) a = Action{};
        os::set_fs(t.fs);
        if (t.gs) os::set_gs(t.gs);
        (void)os::channel_send(channel, &ready, sizeof(ready), nullptr, 0);
    }
    wear_upper(t.start_upper);
    os::enter(&t.record, t.start_floating);
}

}
