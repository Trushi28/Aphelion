#include "internal.hpp"
#include <cosmos/clock.hpp>
#include <cosmos/handleabi.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/timemath.hpp>
#include <cosmos/timesrc.hpp>
#include <cosmos/lens_channel.hpp>

namespace userland::impl {

namespace {

i64 fetch_path(Process* p, u64 uva, u64 len, char (&dst)[fileabi::MAX_PATH + 1]) {
    if (!fileabi::path_len_ok(len)) return userabi::ERR_INVAL;
    if (!user_read(p, uva, dst, len)) return userabi::ERR_FAULT;
    dst[len] = 0;
    if (!fileabi::path_text_ok(dst, len)) return userabi::ERR_INVAL;
    return 0;
}

void fill_entry(const nebula::Entry& e, fileabi::DirEntry* out) {
    out->size = e.size;
    out->mtime_ms = e.mtime_ms;
    out->kind = e.kind == nebula::Kind::Dir ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE;
    out->star = e.star;
    u32 n = 0;
    while (e.name[n] && n + 1 < fileabi::NAME_CAP) {
        out->name[n] = e.name[n];
        ++n;
    }
    out->name[n] = 0;
    out->name_len = n;
}

struct DirPick {
    u64 index;
    u64 seen;
    bool found;
    fileabi::DirEntry entry;
};

bool dir_pick(void* ctx, const nebula::Entry& e) {
    DirPick* d = static_cast<DirPick*>(ctx);
    if (d->seen != d->index) {
        ++d->seen;
        return true;
    }
    d->found = true;
    fill_entry(e, &d->entry);
    return false;
}

volatile u32 g_listings = 0;
volatile u32 g_listed_entries = 0;

class ListingObj final : public lens::Stream {
public:
    nebula::Listing listing;
    u32 refs;

    const char* name() const override { return "listing"; }
    lens::Result<usize> read(lens::Bytes) override { return lens::Result<usize>::fail(lens::Status::Unsupported); }
    lens::Result<usize> write(lens::ConstBytes) override { return lens::Result<usize>::fail(lens::Status::Unsupported); }
    lens::Readiness ready() override { return lens::Ready::Readable; }
    void retain() override { __atomic_add_fetch(&refs, 1u, __ATOMIC_ACQ_REL); }
    void release() override {
        if (__atomic_sub_fetch(&refs, 1u, __ATOMIC_ACQ_REL) == 0) destroy();
    }
    u32 type() const override { return LISTING_STREAM_TYPE; }
    void destroy() {
        __atomic_sub_fetch(&g_listed_entries, listing.count, __ATOMIC_ACQ_REL);
        nebula::release(listing);
        __atomic_sub_fetch(&g_listings, 1u, __ATOMIC_RELAXED);
        kheap::free(this);
    }
};

i64 listed_entry(lens::Slot* s, DirPick* pick) {
    if (s->stream->type() != LISTING_STREAM_TYPE) return fileabi::ERR_WRONGTYPE;
    if (!s->rights.has(lens::Right::Enumerate)) return handleabi::ERR_DENIED;
    const nebula::Listing& l = static_cast<ListingObj*>(s->stream)->listing;
    if (pick->index >= l.count) return 0;
    pick->found = true;
    fill_entry(l.items[pick->index], &pick->entry);
    return 0;
}

struct Bounce {
    u8 small[fileabi::SMALL_IO];
    u8* data;

    explicit Bounce(u64 bytes) : data(small) {
        if (bytes > sizeof(small)) data = static_cast<u8*>(kheap::alloc(static_cast<usize>(bytes)));
    }
    ~Bounce() {
        if (data && data != small) kheap::free(data);
    }
    Bounce(const Bounce&) = delete;
    Bounce& operator=(const Bounce&) = delete;
};

static_assert(nebula::NAME_BYTES + 1 <= fileabi::NAME_CAP, "a directory entry name must fit the user record");

}

u32 live_listings() { return __atomic_load_n(&g_listings, __ATOMIC_RELAXED); }

i64 sys_file_open(idt::Frame* f) {
    Process* p = current_process();
    if (!fileabi::rights_ok(f->r10)) return userabi::ERR_INVAL;
    char path[fileabi::MAX_PATH + 1];
    i64 e = fetch_path(p, f->rsi, f->rdx, path);
    if (e) return e;
    u64 raw = 0;
    if (!user_write(p, f->r8, &raw, sizeof(raw))) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    lens::Result<lens::Lens> r = lens::open_at(p->handles.domain, lens::Lens(f->rdi), path, lens::Rights::from_bits(static_cast<u32>(f->r10)));
    if (!r.ok()) return fileabi::error_of(r.status());
    raw = r.value().raw;
    if (!user_write(p, f->r8, &raw, sizeof(raw))) {
        (void)lens::close(p->handles.domain, r.value());
        return userabi::ERR_FAULT;
    }
    return 0;
}

i64 sys_file_read(idt::Frame* f) {
    Process* p = current_process();
    u64 n = fileabi::clamp_io(f->r10);
    if (n == 0) return 0;
    Bounce bounce(n);
    if (!bounce.data) return userabi::ERR_LIMIT;
    __builtin_memset(bounce.data, 0, n);
    if (!user_write(p, f->rdx, bounce.data, n)) return userabi::ERR_FAULT;
    usize got = 0;
    {
        TableGuard guard(p->handles.lock);
        lens::Result<usize> r = lens::read(p->handles.domain, lens::Lens(f->rdi), f->rsi, lens::Bytes(bounce.data, n));
        if (!r.ok()) return fileabi::error_of(r.status());
        got = r.value();
    }
    if (got > n) return userabi::ERR_INVAL;
    if (got && !user_write(p, f->rdx, bounce.data, got)) return userabi::ERR_FAULT;
    return static_cast<i64>(got);
}

i64 sys_file_write(idt::Frame* f) {
    Process* p = current_process();
    u64 n = fileabi::clamp_io(f->r10);
    Bounce bounce(n ? n : 1);
    if (!bounce.data) return userabi::ERR_LIMIT;
    if (n && !user_read(p, f->rdx, bounce.data, n)) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    const lens::Lens file(f->rdi);
    const lens::ConstBytes data(bounce.data, n);
    lens::Result<usize> r = f->rsi == fileabi::AT_END ? lens::append(p->handles.domain, file, data) : lens::write(p->handles.domain, file, f->rsi, data);
    if (!r.ok()) return fileabi::error_of(r.status());
    if (r.value() > n) return userabi::ERR_INVAL;
    return static_cast<i64>(r.value());
}

i64 sys_file_stat(idt::Frame* f) {
    Process* p = current_process();
    fileabi::Stat st{};
    if (!user_write(p, f->rsi, &st, sizeof(st))) return userabi::ERR_FAULT;
    {
        TableGuard guard(p->handles.lock);
        lens::Lens l(f->rdi);
        lens::Result<lens::NodeKind> k = lens::kind_of(p->handles.domain, l);
        if (!k.ok()) return fileabi::error_of(k.status());
        if (k.value() == lens::NodeKind::Stream) {
            st.kind = fileabi::KIND_STREAM;
            lens::Result<u64> held = lens::waiting_in(p->handles.domain, l);
            if (held.ok()) st.size = held.value();
            lens::Result<u32> fate = lens::fate_of(p->handles.domain, l);
            if (fate.ok()) st.flags = fate.value();
        } else {
            lens::Result<nebula::Info> info = lens::stat(p->handles.domain, l);
            if (!info.ok()) return fileabi::error_of(info.status());
            st.kind = info.value().kind == nebula::Kind::Dir ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE;
            st.size = info.value().size;
            if (info.value().kind == nebula::Kind::File) {
                lens::Result<u64> live = lens::size(p->handles.domain, l);
                if (live.ok()) st.size = live.value();
            }
            lens::Result<u64> when = lens::time_of(p->handles.domain, l);
            st.mtime_ms = when.ok() ? when.value() : info.value().mtime_ms;
            st.links = info.value().links;
            st.flags = fileabi::stat_flags(info.value().read_only, info.value().dynamic);
        }
    }
    if (!user_write(p, f->rsi, &st, sizeof(st))) return userabi::ERR_FAULT;
    return 0;
}

i64 sys_file_create(idt::Frame* f) {
    Process* p = current_process();
    u64 flags = f->r8;
    if ((flags & ~static_cast<u64>(fileabi::CREATE_FLAGS_MASK)) != 0 || !fileabi::rights_ok(f->r10)) return userabi::ERR_INVAL;
    char path[fileabi::MAX_PATH + 1];
    i64 e = fetch_path(p, f->rsi, f->rdx, path);
    if (e) return e;
    u64 raw = 0;
    bool directory = (flags & fileabi::CREATE_DIRECTORY) != 0;
    if (!directory && !user_write(p, f->r9, &raw, sizeof(raw))) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    if (directory) {
        lens::Done d = lens::mkdir(p->handles.domain, lens::Lens(f->rdi), path, false);
        return d.ok() ? 0 : fileabi::error_of(d.status());
    }
    lens::Result<lens::Lens> r = lens::create(p->handles.domain, lens::Lens(f->rdi), path, lens::Rights::from_bits(static_cast<u32>(f->r10)));
    if (!r.ok()) return fileabi::error_of(r.status());
    raw = r.value().raw;
    if (!user_write(p, f->r9, &raw, sizeof(raw))) {
        (void)lens::close(p->handles.domain, r.value());
        return userabi::ERR_FAULT;
    }
    return 0;
}

i64 sys_file_unlink(idt::Frame* f) {
    Process* p = current_process();
    u64 flags = f->r10;
    if ((flags & ~static_cast<u64>(fileabi::UNLINK_FLAGS_MASK)) != 0) return userabi::ERR_INVAL;
    char path[fileabi::MAX_PATH + 1];
    i64 e = fetch_path(p, f->rsi, f->rdx, path);
    if (e) return e;
    bool want_directory = (flags & fileabi::UNLINK_DIRECTORY) != 0;
    TableGuard guard(p->handles.lock);
    lens::Lens dir(f->rdi);
    lens::Result<lens::Lens> probe = lens::open_at(p->handles.domain, dir, path, lens::Right::Read);
    if (!probe.ok()) return fileabi::error_of(probe.status());
    lens::Result<lens::NodeKind> kind = lens::kind_of(p->handles.domain, probe.value());
    (void)lens::close(p->handles.domain, probe.value());
    if (!kind.ok()) return fileabi::error_of(kind.status());
    bool is_directory = kind.value() == lens::NodeKind::Folder;
    if (is_directory != want_directory) return fileabi::ERR_WRONGTYPE;
    lens::Done d = lens::unlink(p->handles.domain, dir, path);
    return d.ok() ? 0 : fileabi::error_of(d.status());
}

i64 sys_file_rename(idt::Frame* f) {
    Process* p = current_process();
    u64 flags = f->r9;
    if ((flags & ~static_cast<u64>(fileabi::RENAME_FLAGS_MASK)) != 0) return userabi::ERR_INVAL;
    char from[fileabi::MAX_PATH + 1];
    char to[fileabi::MAX_PATH + 1];
    i64 e = fetch_path(p, f->rsi, f->rdx, from);
    if (e) return e;
    e = fetch_path(p, f->r10, f->r8, to);
    if (e) return e;
    TableGuard guard(p->handles.lock);
    lens::Lens dir(f->rdi);
    lens::Done d = lens::rename(p->handles.domain, dir, from, dir, to, (flags & fileabi::RENAME_REPLACE) != 0, (flags & fileabi::RENAME_UNWRITTEN) != 0);
    return d.ok() ? 0 : fileabi::error_of(d.status());
}

i64 sys_file_link(idt::Frame* f) {
    Process* p = current_process();
    char from[fileabi::MAX_PATH + 1];
    char to[fileabi::MAX_PATH + 1];
    i64 e = fetch_path(p, f->rsi, f->rdx, from);
    if (e) return e;
    e = fetch_path(p, f->r10, f->r8, to);
    if (e) return e;
    TableGuard guard(p->handles.lock);
    lens::Done d = lens::link(p->handles.domain, lens::Lens(f->rdi), from, to);
    return d.ok() ? 0 : fileabi::error_of(d.status());
}

i64 sys_file_identity(idt::Frame* f) {
    Process* p = current_process();
    fileabi::Identity id{};
    if (!user_write(p, f->rsi, &id, sizeof(id))) return userabi::ERR_FAULT;
    {
        TableGuard guard(p->handles.lock);
        lens::Result<nebula::Node> node = lens::node_of(p->handles.domain, lens::Lens(f->rdi));
        if (!node.ok()) return fileabi::error_of(node.status());
        id = { node.value().id, node.value().scope };
    }
    return user_write(p, f->rsi, &id, sizeof(id)) ? 0 : userabi::ERR_FAULT;
}

i64 sys_moment(idt::Frame* f) {
    Process* p = current_process();
    const lens::Lens disk(f->rdi);
    if (f->rsi > fileabi::MOMENT_LOOK || (f->rsi != fileabi::MOMENT_FORGET && f->rdx != 0)) return userabi::ERR_INVAL;
    if (f->rsi == fileabi::MOMENT_FORGET) {
        TableGuard guard(p->handles.lock);
        lens::Done d = lens::forget_moment(p->handles.domain, disk, f->rdx);
        return d.ok() ? 0 : d.status() == lens::Status::NoSuchEpoch ? fileabi::ERR_NOTFOUND : fileabi::error_of(d.status());
    }
    u64 made = 0;
    if (!user_write(p, f->r10, &made, sizeof(made))) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    if (f->rsi == fileabi::MOMENT_KEEP) {
        lens::Result<u64> id = lens::keep_moment(p->handles.domain, disk);
        if (!id.ok()) return fileabi::error_of(id.status());
        made = id.value();
        return user_write(p, f->r10, &made, sizeof(made)) ? 0 : userabi::ERR_FAULT;
    }
    lens::Result<lens::Lens> all = lens::look_at_moments(p->handles.domain, disk);
    if (!all.ok()) return fileabi::error_of(all.status());
    made = all.value().raw;
    if (user_write(p, f->r10, &made, sizeof(made))) return 0;
    (void)lens::close(p->handles.domain, all.value());
    return userabi::ERR_FAULT;
}

i64 sys_file_resize(idt::Frame* f) {
    Process* p = current_process();
    TableGuard guard(p->handles.lock);
    lens::Done d = lens::resize(p->handles.domain, lens::Lens(f->rdi), f->rsi);
    return d.ok() ? 0 : fileabi::error_of(d.status());
}

i64 sys_file_set_time(idt::Frame* f) {
    Process* p = current_process();
    if (!fileabi::time_ok(f->rsi)) return userabi::ERR_INVAL;
    TableGuard guard(p->handles.lock);
    lens::Done d = lens::set_time(p->handles.domain, lens::Lens(f->rdi), f->rsi == fileabi::TIME_NOW ? clock::now_ms() : f->rsi);
    return d.ok() ? 0 : fileabi::error_of(d.status());
}

i64 sys_dir_entry(idt::Frame* f) {
    Process* p = current_process();
    DirPick pick{};
    pick.index = f->rsi;
    if (!user_write(p, f->rdx, &pick.entry, sizeof(pick.entry))) return userabi::ERR_FAULT;
    {
        TableGuard guard(p->handles.lock);
        lens::Result<lens::Slot*> sr = lens::slot_of(p->handles.domain, lens::Lens(f->rdi));
        if (!sr.ok()) return fileabi::error_of(sr.status());
        if (sr.value()->kind == lens::NodeKind::Stream) {
            i64 e = listed_entry(sr.value(), &pick);
            if (e) return e;
        } else {
            lens::Result<lens::EnumSummary> r = lens::enumerate(p->handles.domain, lens::Lens(f->rdi), &dir_pick, &pick, true);
            if (!r.ok()) return fileabi::error_of(r.status());
        }
    }
    if (!pick.found) return fileabi::DIR_END;
    if (!user_write(p, f->rdx, &pick.entry, sizeof(pick.entry))) return userabi::ERR_FAULT;
    return 0;
}

i64 sys_dir_list(idt::Frame* f) {
    Process* p = current_process();
    u64 raw = 0;
    if (!user_write(p, f->rsi, &raw, sizeof(raw))) return userabi::ERR_FAULT;
    ListingObj* o = static_cast<ListingObj*>(kheap::alloc_zeroed(sizeof(ListingObj)));
    if (!o) return userabi::ERR_LIMIT;
    new (o) ListingObj();
    __atomic_add_fetch(&g_listings, 1u, __ATOMIC_RELAXED);
    TableGuard guard(p->handles.lock);
    lens::Done listed = lens::collect(p->handles.domain, lens::Lens(f->rdi), &o->listing, true, false);
    u32 held = __atomic_add_fetch(&g_listed_entries, o->listing.count, __ATOMIC_ACQ_REL);
    if (!listed.ok() || o->listing.truncated || held > fileabi::MAX_LISTED_ENTRIES) {
        o->destroy();
        return listed.ok() ? userabi::ERR_LIMIT : fileabi::error_of(listed.status());
    }
    lens::Result<lens::Lens> made = lens::alloc_slot(p->handles.domain, nullptr, nebula::Node{0, 0}, nebula::Node{0, 0},
                                                     fileabi::LISTING_RIGHTS, false, 0, "listing", o);
    if (!made.ok()) {
        o->destroy();
        return handleabi::error_of(made.status());
    }
    raw = made.value().raw;
    if (!user_write(p, f->rsi, &raw, sizeof(raw))) {
        (void)lens::close(p->handles.domain, made.value());
        return userabi::ERR_FAULT;
    }
    return static_cast<i64>(o->listing.count);
}

i64 sys_pipe_create(idt::Frame* f) {
    Process* p = current_process();
    if (f->rdi == 0 || f->rdi > fileabi::MAX_PIPE_BYTES) return userabi::ERR_INVAL;
    u64 pair[2] = { 0, 0 };
    if (!user_write(p, f->rsi, pair, sizeof(pair))) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    lens::Lens r, w;
    lens::Done d = lens::make_pipe(p->handles.domain, static_cast<usize>(f->rdi), &r, &w);
    if (!d.ok()) return fileabi::error_of(d.status());
    pair[0] = r.raw;
    pair[1] = w.raw;
    if (!user_write(p, f->rsi, pair, sizeof(pair))) {
        (void)lens::close(p->handles.domain, r);
        (void)lens::close(p->handles.domain, w);
        return userabi::ERR_FAULT;
    }
    return 0;
}

i64 sys_cord_create(idt::Frame* f) {
    Process* p = current_process();
    if (f->rdi == 0 || f->rdi > fileabi::MAX_PIPE_BYTES || (f->rsi & ~handleabi::CORD_FLAGS) != 0) return userabi::ERR_INVAL;
    u64 pair[2] = { 0, 0 };
    if (!user_write(p, f->rdx, pair, sizeof(pair))) return userabi::ERR_FAULT;
    TableGuard guard(p->handles.lock);
    lens::Lens a, b;
    lens::Done d = lens::make_cord(p->handles.domain, static_cast<usize>(f->rdi), static_cast<u32>(f->rsi), &a, &b);
    if (!d.ok()) return handleabi::error_of(d.status());
    pair[0] = a.raw;
    pair[1] = b.raw;
    if (!user_write(p, f->rdx, pair, sizeof(pair))) {
        (void)lens::close(p->handles.domain, a);
        (void)lens::close(p->handles.domain, b);
        return userabi::ERR_FAULT;
    }
    return 0;
}

i64 sys_cord_finish(idt::Frame* f) {
    Process* p = current_process();
    if (f->rsi > handleabi::CORD_BROKEN) return userabi::ERR_INVAL;
    TableGuard guard(p->handles.lock);
    return handleabi::error_of(lens::finish_cord(p->handles.domain, lens::Lens(f->rdi), f->rsi == handleabi::CORD_BROKEN).status());
}

i64 sys_process_create(idt::Frame* f) {
    Process* self = current_process();
    if (f->r10 != 0) return userabi::ERR_INVAL;
    u64 raw = 0;
    if (!user_write(self, f->rdx, &raw, sizeof(raw))) return userabi::ERR_FAULT;
    (void)sweep_detached();
    ProcessObj* obj = static_cast<ProcessObj*>(kheap::alloc_zeroed(sizeof(ProcessObj)));
    if (!obj) return userabi::ERR_LIMIT;
    new (obj) ProcessObj();
    i64 error = 0;
    Process* child = spawn_file(self->handles, lens::Lens(f->rdi), nullptr, &self->handles, lens::Lens(f->rsi), lens::Lens(), &error);
    if (!child) {
        kheap::free(obj);
        return error;
    }
    obj->proc = child;
    obj->refs = 0;
    TableGuard guard(self->handles.lock);
    lens::Result<lens::Lens> made = lens::alloc_slot(self->handles.domain, nullptr, nebula::Node{0, 0}, nebula::Node{0, 0},
                                                     fileabi::PROCESS_RIGHTS, false, 0, "process", obj);
    if (!made.ok()) {
        (void)kill(child);
        __atomic_store_n(&child->detached, 1u, __ATOMIC_RELEASE);
        kheap::free(obj);
        return handleabi::error_of(made.status());
    }
    raw = made.value().raw;
    if (!user_write(self, f->rdx, &raw, sizeof(raw))) {
        (void)lens::close(self->handles.domain, made.value());
        return userabi::ERR_FAULT;
    }
    return 0;
}

i64 sys_process_status(idt::Frame* f) {
    Process* p = current_process();
    i64 status = 0;
    if (!user_write(p, f->rsi, &status, sizeof(status))) return userabi::ERR_FAULT;
    {
        TableGuard guard(p->handles.lock);
        lens::Result<lens::Slot*> sr = lens::slot_of(p->handles.domain, lens::Lens(f->rdi));
        if (!sr.ok()) return handleabi::error_of(sr.status());
        ProcessObj* o = process_of(sr.value());
        if (!o) return userabi::ERR_INVAL;
        if (!sr.value()->rights.has(lens::Right::Read)) return handleabi::ERR_DENIED;
        if (!__atomic_load_n(&o->proc->exited, __ATOMIC_ACQUIRE)) return handleabi::ERR_AGAIN;
        status = o->proc->status;
    }
    if (!user_write(p, f->rsi, &status, sizeof(status))) return userabi::ERR_FAULT;
    return 0;
}

i64 sys_process_usage(idt::Frame* f) {
    Process* p = current_process();
    const u64 khz = timesrc::tsc_khz();
    if (khz == 0) return userabi::ERR_NOSYS;
    userabi::UsageRecord out{};
    if (!user_write(p, f->rsi, &out, sizeof(out))) return userabi::ERR_FAULT;
    orbital::Meter whole{}, own{};
    if (f->rdi == 0) {
        own = orbital::settle_meter();
        whole = orbital::read_meter(p->meter);
    } else {
        TableGuard guard(p->handles.lock);
        lens::Result<lens::Slot*> sr = lens::slot_of(p->handles.domain, lens::Lens(f->rdi));
        if (!sr.ok()) return handleabi::error_of(sr.status());
        ProcessObj* o = process_of(sr.value());
        if (!o) return userabi::ERR_INVAL;
        if (!sr.value()->rights.has(lens::Right::Read)) return handleabi::ERR_DENIED;
        whole = orbital::read_meter(o->proc->meter);
    }
    const auto ns = [khz](u64 cycles) { return timemath::muldiv(cycles, 1000000, khz); };
    out = { ns(whole.user), ns(whole.kernel), ns(own.user), ns(own.kernel) };
    if (!user_write(p, f->rsi, &out, sizeof(out))) return userabi::ERR_FAULT;
    return 0;
}

i64 sys_process_kill(idt::Frame* f) {
    Process* p = current_process();
    TableGuard guard(p->handles.lock);
    lens::Result<lens::Slot*> sr = lens::slot_of(p->handles.domain, lens::Lens(f->rdi));
    if (!sr.ok()) return handleabi::error_of(sr.status());
    ProcessObj* o = process_of(sr.value());
    if (!o) return userabi::ERR_INVAL;
    if (!sr.value()->rights.has(lens::Right::Write)) return handleabi::ERR_DENIED;
    return kill(o->proc) ? 0 : handleabi::ERR_CLOSED;
}

}
