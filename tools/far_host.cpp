#include <cosmos/clock.hpp>
#include <cosmos/fileabi.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/lens_channel.hpp>
#include <cosmos/lens_text.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/stellar.hpp>
#include <aphelion.hpp>

static lens::Table g_table;
static u64 g_calls;

static bool text_of(u64 at, u64 bytes, char* out) {
    if (!fileabi::path_text_ok(reinterpret_cast<const char*>(at), bytes)) return false;
    mem::copy(out, reinterpret_cast<const char*>(at), bytes);
    out[bytes] = 0;
    return true;
}

template <typename T>
static i64 hand(lens::Result<T> r, u64 to) {
    if (!r.ok()) return fileabi::error_of(r.status());
    *reinterpret_cast<u64*>(to) = r.value().raw;
    return 0;
}

static i64 done(lens::Done d) { return d.ok() ? 0 : fileabi::error_of(d.status()); }

struct Listed {
    u64 raw;
    nebula::Listing all;
    bool used;
};
static Listed g_list[8];
constexpr u64 LISTED = 1ull << 62;

namespace sys {

i64 call(u64 nr, u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) {
    lens::Domain& mine = g_table.domain;
    char one[fileabi::MAX_PATH + 1], two[fileabi::MAX_PATH + 1];
    ++g_calls;
    switch (nr) {
        case userabi::SYS_HANDLE_CLOSE:
            if (a & LISTED) {
                nebula::release(g_list[a & 7].all);
                g_list[a & 7].used = false;
                return 0;
            }
            return done(lens::close(mine, lens::Lens(a)));
        case userabi::SYS_FILE_OPEN: return text_of(b, c, one) ? hand(lens::open_at(mine, lens::Lens(a), one, lens::Rights::from_bits(static_cast<u32>(d))), e) : userabi::ERR_INVAL;
        case userabi::SYS_FILE_CREATE:
            if (!text_of(b, c, one)) return userabi::ERR_INVAL;
            if (e & fileabi::CREATE_DIRECTORY) {
                const lens::Done made = lens::mkdir(mine, lens::Lens(a), one, false);
                return done(made);
            }
            return hand(lens::create(mine, lens::Lens(a), one, lens::Rights::from_bits(static_cast<u32>(d))), f);
        case userabi::SYS_FILE_READ: {
            lens::Result<usize> r = lens::read(mine, lens::Lens(a), b, lens::Bytes(reinterpret_cast<u8*>(c), fileabi::clamp_io(d)));
            return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
        }
        case userabi::SYS_FILE_WRITE: {
            lens::Result<usize> r = lens::write(mine, lens::Lens(a), b, lens::ConstBytes(reinterpret_cast<const u8*>(c), fileabi::clamp_io(d)));
            return r.ok() ? static_cast<i64>(r.value()) : fileabi::error_of(r.status());
        }
        case userabi::SYS_FILE_RESIZE: return done(lens::resize(mine, lens::Lens(a), b));
        case userabi::SYS_FILE_SET_TIME: return done(lens::set_time(mine, lens::Lens(a), b));
        case userabi::SYS_FILE_STAT: {
            lens::Result<nebula::Info> r = lens::stat(mine, lens::Lens(a));
            if (!r.ok()) return fileabi::error_of(r.status());
            const nebula::Info& i = r.value();
            *reinterpret_cast<fileabi::Stat*>(b) = {i.size, i.mtime_ms, i.kind == nebula::Kind::Dir ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE, i.links, fileabi::stat_flags(i.read_only, i.dynamic), 0};
            return 0;
        }
        case userabi::SYS_FILE_IDENTITY: {
            lens::Result<nebula::Node> r = lens::node_of(mine, lens::Lens(a));
            if (!r.ok()) return fileabi::error_of(r.status());
            *reinterpret_cast<fileabi::Identity*>(b) = {r.value().id, r.value().scope};
            return 0;
        }
        case userabi::SYS_FILE_UNLINK: {
            if (!text_of(b, c, one)) return userabi::ERR_INVAL;
            const lens::Result<lens::Lens> probe = lens::open_at(mine, lens::Lens(a), one, lens::Right::Read);
            if (!probe.ok()) return fileabi::error_of(probe.status());
            const bool folder = lens::kind_of(mine, probe.value()).value() == lens::NodeKind::Folder;
            (void)lens::close(mine, probe.value());
            if (folder != ((d & fileabi::UNLINK_DIRECTORY) != 0)) return fileabi::ERR_WRONGTYPE;
            return done(lens::unlink(mine, lens::Lens(a), one));
        }
        case userabi::SYS_FILE_RENAME: return text_of(b, c, one) && text_of(d, e, two) ? done(lens::rename(mine, lens::Lens(a), one, lens::Lens(a), two, f & fileabi::RENAME_REPLACE)) : userabi::ERR_INVAL;
        case userabi::SYS_FILE_LINK: return text_of(b, c, one) && text_of(d, e, two) ? done(lens::link(mine, lens::Lens(a), one, two)) : userabi::ERR_INVAL;
        case userabi::SYS_MOMENT: {
            if (b == fileabi::MOMENT_FORGET) return done(lens::forget_moment(mine, lens::Lens(a), c));
            if (b == fileabi::MOMENT_LOOK) return hand(lens::look_at_moments(mine, lens::Lens(a)), d);
            lens::Result<u64> r = lens::keep_moment(mine, lens::Lens(a));
            if (!r.ok()) return fileabi::error_of(r.status());
            *reinterpret_cast<u64*>(d) = r.value();
            return 0;
        }
        case userabi::SYS_DIR_LIST:
            for (u64 i = 0; i < 8; ++i) {
                if (g_list[i].used) continue;
                const lens::Done r = lens::collect(mine, lens::Lens(a), &g_list[i].all, true, false);
                if (!r.ok()) return fileabi::error_of(r.status());
                g_list[i].used = true;
                *reinterpret_cast<u64*>(b) = LISTED | i;
                return g_list[i].all.count;
            }
            return userabi::ERR_LIMIT;
        case userabi::SYS_DIR_ENTRY: {
            const nebula::Listing& all = g_list[a & 7].all;
            if (b >= all.count) return fileabi::DIR_END;
            const nebula::Entry& x = all.items[b];
            fileabi::DirEntry& to = *reinterpret_cast<fileabi::DirEntry*>(c);
            to = {x.size, x.mtime_ms, x.kind == nebula::Kind::Dir ? fileabi::KIND_DIRECTORY : fileabi::KIND_FILE, static_cast<u32>(cstr::length(x.name)), {}, x.star};
            mem::copy(to.name, x.name, to.name_len);
            return 0;
        }
        default: return userabi::ERR_NOSYS;
    }
}

}

bool far_host_begin(u64 sectors, u64 (*now)(), u64* disk, u64* apps) {
    stellar::init(0);
    if (!stellar::format(sectors)) return false;
    nebula::disk_set_mounted(true);
    stellar::set_clock(now);
    if (!nebula::register_realm(nebula::ram_realm()) || !nebula::register_realm(nebula::disk_realm()) || !nebula::register_realm(nebula::snap_realm())) return false;
    nebula::Session s;
    nebula::init_session(s, "disk");
    if (nebula::make_path(s, "ram:/apps") != nebula::Status::Ok || nebula::write_file(s, "ram:/apps/snake.exe", "MZ......", 8) != nebula::Status::Ok) return false;
    new (&g_table) lens::Table();
    using lens::Right;
    const lens::Result<lens::Lens> d = lens::mint(g_table.domain, "disk:/", lens::RIGHTS_READ_WRITE | Right::Execute | Right::Delegate | Right::Freeze);
    const lens::Result<lens::Lens> a = lens::mint(g_table.domain, "ram:/apps", Right::Read | Right::Enumerate | Right::Execute | Right::Delegate);
    if (!d.ok() || !a.ok()) return false;
    *disk = d.value().raw;
    *apps = a.value().raw;
    return true;
}

bool far_host_moment(u64* id) { return nebula::disk_snapshot(id) == nebula::Status::Ok; }

bool far_host_clean() {
    u32 open = 0;
    for (const Listed& l : g_list) open += l.used;
    return open == 0;
}

u64 far_host_calls() { return g_calls; }
