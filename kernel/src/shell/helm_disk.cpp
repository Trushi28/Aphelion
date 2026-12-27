#include <cosmos/helm.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/stellar.hpp>

namespace helm {

namespace {

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int usage(Io& io, const char* text) {
    print_error(io, text);
    return 2;
}

int cmd_audit(Shell&, Io& io, u32 argc, char**) {
    if (!nebula::disk_is_mounted()) { print_error(io, "no disk volume is mounted"); return 1; }
    if (argc != 1) return usage(io, "usage: audit  deep: yes   (deep verifies every checksum and is slow on large volumes)");
    bool deep = false;
    if (!opt_bool(io, "deep", &deep)) return 2;
    stellar::CheckReport rep{};
    stellar::Status why = stellar::Status::Ok;
    bool ok = stellar::check(&rep, deep, &why);
    Writer& w = io.out;
    auto line = [&](const char* k, u64 v) { w.str("  "); w.pad_to(k, 14); w.num(v); w.put('\n'); };
    line("epochs", rep.snapshots);
    line("nodes", rep.nodes);
    line("directories", rep.dirs);
    line("files", rep.files);
    line("entries", rep.entries);
    line("bad checksums", rep.bad_crc);
    line("bad files", rep.bad_files);
    line("bad links", rep.bad_links);
    line("bad structure", rep.bad_structure);
    line("bad bitmap", rep.bad_bitmap);
    w.str("  ");
    if (ok && rep.ok()) { w.rgb(palette::MINT); w.str("volume is consistent"); }
    else { w.rgb(palette::SAND); w.str("volume has problems"); if (!ok) { w.str(" ("); w.str(stellar::status_name(why)); w.put(')'); } }
    w.reset();
    w.put('\n');
    return ok && rep.ok() ? 0 : 1;
}

int cmd_settle(Shell&, Io& io, u32 argc, char**) {
    if (argc != 1) return usage(io, "usage: settle");
    if (!blockdev::present()) { print_error(io, "no block device"); return 1; }
    if (!blockdev::flush()) { print_error(io, "the device refused the flush"); return 1; }
    return 0;
}

int cmd_kindle(Shell&, Io& io, u32 argc, char** argv) {
    if (argc != 2 || !same(argv[1], "erase"))
        return usage(io, "usage: kindle erase   (creates an empty Stellar volume; only on a blank disk or one that already holds a Stellar volume)");
    if (!blockdev::present()) { print_error(io, "no block device"); return 1; }
    if (nebula::disk_is_confirmed_only()) {
        print_error(io, "this disk needs a typed confirmation; use: storage init erase <MiB>");
        return 1;
    }
    if (nebula::disk_is_mounted()) { print_error(io, "the disk volume is mounted; refusing to erase it"); return 1; }
    if (!stellar::can_auto_format()) {
        print_error(io, "the disk is not blank and holds no Stellar volume; refusing to touch it");
        return 1;
    }
    stellar::Status why = stellar::Status::Ok;
    if (!stellar::format(blockdev::capacity_sectors(), &why)) {
        print_status(io, "cannot format", "disk", nebula::status_from_stellar(why));
        return 1;
    }
    nebula::disk_set_mounted(true);
    io.out.str("  ");
    io.out.rgb(palette::MINT);
    io.out.str("new Stellar volume created and mounted as disk:");
    io.out.reset();
    io.out.put('\n');
    return 0;
}

constexpr Command COMMANDS[] = {
    {"audit", "audit  deep: yes", "verify the Stellar volume's structures", &cmd_audit, "deep"},
    {"settle", "settle", "ask the disk to flush its write cache", &cmd_settle},
    {"kindle", "kindle erase", "create an empty Stellar volume on a blank disk", &cmd_kindle},
};

constexpr Table TABLE{"the disk itself", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void register_disk_commands() { register_table(&TABLE); }

}
