#include <cosmos/diskmap.hpp>
#include <cosmos/usbproto.hpp>
#include <cosmos/usbkeys.hpp>
#include <cosmos/hid.hpp>
#include <cosmos/ps2mouse.hpp>
#include <initializer_list>
#include <string>
#include <cosmos/keymap.hpp>
#include <stdio.h>
#include <stdlib.h>


static int g_failures = 0;

static void expect(bool cond, const char* what) {
    printf("%-76s %s\n", what, cond ? "ok" : "FAIL");
    if (!cond) ++g_failures;
}

struct Disk {
    u8* data;
    u64 sectors;
    u64 reads = 0;
};

static bool read_cb(void* ctx, u64 lba, void* buf) {
    Disk* d = static_cast<Disk*>(ctx);
    ++d->reads;
    if (lba >= d->sectors) return false;
    __builtin_memcpy(buf, d->data + lba * 512, 512);
    return true;
}

static void put32(u8* p, u32 v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void put64(u8* p, u64 v) { put32(p, static_cast<u32>(v)); put32(p + 4, static_cast<u32>(v >> 32)); }

static Disk make_disk(u64 mib) {
    Disk d;
    d.sectors = mib * 2048;
    d.data = static_cast<u8*>(calloc(d.sectors, 512));
    return d;
}

static void add_pvd(Disk& d, const char* id, u64 blocks) {
    u8* p = d.data + 64 * 512;
    p[0] = 1;
    __builtin_memcpy(p + 1, "CD001", 5);
    p[6] = 1;
    __builtin_memset(p + 40, ' ', 32);
    __builtin_memcpy(p + 40, id, __builtin_strlen(id));
    put32(p + 80, static_cast<u32>(blocks));
    p[128] = 0x00;
    p[129] = 0x08;
}

static void add_gpt(Disk& d, const u8 guid[16], u64 alternate_lba, u32 parts, const u64 (*ranges)[2], bool fix_crc = true) {
    u8* e = d.data + 2 * 512;
    for (u32 i = 0; i < parts; ++i) {
        u8* ent = e + i * 128;
        __builtin_memset(ent, 0xA5, 16);
        put64(ent + 32, ranges[i][0]);
        put64(ent + 40, ranges[i][1]);
    }
    u8* h = d.data + 512;
    __builtin_memcpy(h, "EFI PART", 8);
    put32(h + 8, 0x10000);
    put32(h + 12, 92);
    put64(h + 24, 1);
    put64(h + 32, alternate_lba);
    __builtin_memcpy(h + 56, guid, 16);
    put64(h + 72, 2);
    put32(h + 80, 128);
    put32(h + 84, 128);
    put32(h + 88, diskmap::crc32(e, 128 * 128));
    put32(h + 16, 0);
    put32(h + 16, diskmap::crc32(h, 92));
    if (!fix_crc) h[20] ^= 1;
}

static const u8 GUID_A[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
static const u8 GUID_B[16] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9};

static void crc_tests() {
    const u8 s[] = "123456789";
    expect(diskmap::crc32(s, 9) == 0xCBF43926u, "crc32: the standard check value");
    expect(diskmap::crc32(s, 4, 0) != diskmap::crc32(s, 5, 0), "crc32: different input, different value");
}

static void iso_hybrid_tests() {
    Disk d = make_disk(256);
    add_pvd(d, "APH0123456789AB", 10 * 512);
    u64 ranges[2][2] = {{64, 40000}, {70000, 71000}};
    add_gpt(d, GUID_A, 71500, 2, ranges);
    diskmap::Image img;
    diskmap::scan(read_cb, &d, d.sectors, img);
    expect(img.readable && img.gpt && !img.gpt_damaged && img.pvd && img.partitions == 2, "scan: a hybrid ISO shows a GPT, two partitions and a volume descriptor");
    expect(__builtin_strcmp(img.volume_id, "APH0123456789AB") == 0, "scan: the volume id is read and trimmed");
    expect(img.used_bytes == 71501ull * 512, "scan: the image ends at the backup GPT, past the last partition");
    diskmap::Tail t = diskmap::tail(img, d.sectors);
    u64 expect_start = (diskmap::align_up(71501ull * 512, diskmap::MIB) + diskmap::GUARD_BYTES) / 512;
    expect(t.ok && t.start_sector == expect_start && t.start_sector * 512 % diskmap::MIB == 0, "tail: starts a megabyte-aligned guard gap after the image");
    expect(t.start_sector + t.sectors == d.sectors, "tail: runs to the end of the stick");
    expect(diskmap::identify(img, GUID_A, "APH0123456789AB") == diskmap::Verdict::Match, "identify: the Limine disk GUID matches");
    expect(diskmap::identify(img, GUID_B, "APH0123456789AB") == diskmap::Verdict::NotOurs, "identify: a different GUID is rejected even when the volume id matches");
    expect(diskmap::identify(img, nullptr, "APH0123456789AB") == diskmap::Verdict::Match, "identify: without a GUID the build's volume id decides");
    expect(diskmap::identify(img, nullptr, "APHFFFFFFFFFFFF") == diskmap::Verdict::NotOurs, "identify: another build's volume id is rejected");
    expect(diskmap::identify(img, nullptr, nullptr) == diskmap::Verdict::NotOurs, "identify: nothing to compare against never matches");
    free(d.data);
}

static void pvd_only_tests() {
    Disk d = make_disk(128);
    add_pvd(d, "APH0123456789AB", 30 * 512);
    diskmap::Image img;
    diskmap::scan(read_cb, &d, d.sectors, img);
    expect(!img.gpt && img.pvd && img.used_bytes == 30ull * 512 * 2048, "scan: an ISO without partition tables ends at its volume size");
    expect(diskmap::identify(img, GUID_A, "APH0123456789AB") == diskmap::Verdict::Match, "identify: a stick with no GPT falls back to the volume id even if Limine reported a GUID");
    diskmap::Tail t = diskmap::tail(img, d.sectors);
    expect(t.ok && t.start_sector * 512 >= 30ull * 512 * 2048 + diskmap::GUARD_BYTES, "tail: leaves the guard gap after the volume");
    free(d.data);
}

static void protective_tests() {
    Disk d = make_disk(64);
    diskmap::Image img;
    diskmap::scan(read_cb, &d, d.sectors, img);
    expect(img.readable && img.used_bytes == 0 && !diskmap::tail(img, d.sectors).ok, "tail: a blank stick has no recognisable image and gets no window");
    expect(diskmap::identify(img, GUID_A, "x") == diskmap::Verdict::NotOurs, "identify: a blank stick is not ours");
    free(d.data);
}

static void refusal_tests() {
    {
        Disk d = make_disk(64);
        d.data[510] = 0x55; d.data[511] = 0xAA;
        u8* e = d.data + 446;
        e[4] = 0x0C;
        put32(e + 8, 2048);
        put32(e + 12, d.sectors - 2048);
        diskmap::Image img;
        diskmap::scan(read_cb, &d, d.sectors, img);
        expect(img.mbr_signature && img.partitions == 1 && img.used_bytes == d.sectors * 512, "scan: an MBR partition covering the stick uses all of it");
        expect(!diskmap::tail(img, d.sectors).ok, "tail: a Rufus ISO-mode stick (one big FAT partition) gets no window");
        free(d.data);
    }
    {
        Disk d = make_disk(128);
        u64 ranges[1][2] = {{2048, 20000}};
        add_gpt(d, GUID_A, d.sectors - 1, 1, ranges);
        diskmap::Image img;
        diskmap::scan(read_cb, &d, d.sectors, img);
        expect(img.gpt && img.used_bytes == d.sectors * 512, "scan: a GPT whose backup header is at the end of the stick claims the whole stick");
        diskmap::Tail t = diskmap::tail(img, d.sectors);
        expect(!t.ok && t.why, "tail: and so leaves no window, with a reason");
        free(d.data);
    }
    {
        Disk d = make_disk(128);
        u64 ranges[1][2] = {{2048, 20000}};
        add_gpt(d, GUID_A, 25000, 1, ranges, false);
        diskmap::Image img;
        diskmap::scan(read_cb, &d, d.sectors, img);
        expect(img.gpt_damaged && !img.gpt && !diskmap::tail(img, d.sectors).ok, "scan: a GPT header with a bad checksum is treated as damaged and gets no window");
        free(d.data);
    }
    {
        Disk d = make_disk(128);
        u64 ranges[1][2] = {{2048, 20000}};
        add_gpt(d, GUID_A, 25000, 1, ranges);
        d.data[2 * 512 + 3] ^= 0xFF;
        diskmap::Image img;
        diskmap::scan(read_cb, &d, d.sectors, img);
        expect(img.gpt_damaged && !diskmap::tail(img, d.sectors).ok, "scan: a bad partition-array checksum is treated as damaged");
        free(d.data);
    }
    {
        Disk d = make_disk(20);
        add_pvd(d, "X", 4 * 512);
        diskmap::Image img;
        diskmap::scan(read_cb, &d, d.sectors, img);
        expect(!diskmap::tail(img, d.sectors).ok, "tail: less than 16 MiB of free space is not worth a window");
        free(d.data);
    }
    {
        Disk d = make_disk(1);
        diskmap::Image img;
        diskmap::scan(read_cb, &d, 1, img);
        expect(!img.readable, "scan: a one-sector stick is unreadable, not a crash");
        free(d.data);
    }
}

static void config_tests() {
    const u8 cfg[] = {
        9, 2, 44, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 8, 6, 0x50, 0,
        7, 5, 0x81, 2, 0x00, 0x02, 0,
        6, 0x30, 4, 0, 0, 0,
        7, 5, 0x02, 2, 0x00, 0x02, 0,
        6, 0x30, 15, 0, 0, 0,
    };
    usbproto::MassStorage m = usbproto::find_mass_storage(cfg, sizeof(cfg));
    expect(m.found && m.bulk_in == 1 && m.bulk_out == 2 && m.interface_number == 0 && m.configuration == 1, "usb: a SuperSpeed mass-storage configuration yields both bulk endpoints");
    expect(m.in_max_packet == 512 && m.out_max_packet == 512 && m.in_burst == 4 && m.out_burst == 15, "usb: packet sizes and burst values come from the endpoint companions");

    const u8 hs[] = {
        9, 2, 32, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 8, 6, 0x50, 0,
        7, 5, 0x02, 2, 0x00, 0x02, 0,
        7, 5, 0x81, 2, 0x00, 0x02, 0,
    };
    m = usbproto::find_mass_storage(hs, sizeof(hs));
    expect(m.found && m.bulk_in == 1 && m.bulk_out == 2 && m.in_burst == 0, "usb: a high-speed configuration with endpoints in the other order");

    const u8 uas[] = {
        9, 2, 55, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 8, 6, 0x50, 0,
        7, 5, 0x81, 2, 0x00, 0x02, 0,
        7, 5, 0x02, 2, 0x00, 0x02, 0,
        9, 4, 0, 1, 2, 8, 6, 0x62, 0,
        7, 5, 0x83, 2, 0x00, 0x02, 0,
        7, 5, 0x04, 2, 0x00, 0x02, 0,
    };
    m = usbproto::find_mass_storage(uas, sizeof(uas));
    expect(m.found && m.bulk_in == 1 && m.bulk_out == 2 && m.interface_number == 0, "usb: a bulk-only first setting is used and the UAS alternate is never selected");

    const u8 uas_only[] = {
        9, 2, 41, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 8, 6, 0x62, 0,
        7, 5, 0x81, 2, 0x00, 0x02, 0,
        7, 5, 0x02, 2, 0x00, 0x02, 0,
    };
    expect(!usbproto::find_mass_storage(uas_only, sizeof(uas_only)).found, "usb: a UAS-only device is not claimed");

    const u8 hid[] = {
        9, 2, 25, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 1, 3, 1, 1, 0,
        7, 5, 0x81, 3, 8, 0, 10,
    };
    expect(!usbproto::find_mass_storage(hid, sizeof(hid)).found, "usb: a keyboard is not a mass-storage device");
    expect(!usbproto::find_mass_storage(cfg, 5).found, "usb: a truncated descriptor is not a crash");
    u8 broken[sizeof(cfg)];
    __builtin_memcpy(broken, cfg, sizeof(cfg));
    broken[9] = 0;
    expect(!usbproto::find_mass_storage(broken, sizeof(broken)).found, "usb: a zero-length descriptor stops the walk");
}

static void bot_tests() {
    u8 cdb[16];
    u8 n = usbproto::scsi::rw(cdb, false, 0x12345678, 8);
    expect(n == 10 && cdb[0] == 0x28 && cdb[2] == 0x12 && cdb[5] == 0x78 && cdb[8] == 8, "scsi: READ(10) encodes the block address and count big-endian");
    n = usbproto::scsi::rw(cdb, true, 0x1'0000'0000ull, 8);
    expect(n == 16 && cdb[0] == 0x8A && cdb[5] == 1 && cdb[9] == 0 && cdb[13] == 8, "scsi: addresses past 2 TiB switch to WRITE(16)");
    n = usbproto::scsi::rw(cdb, false, 0xFFFFFFF0ull, 0x20);
    expect(n == 16 && cdb[0] == 0x88, "scsi: a transfer that crosses the 32-bit boundary uses READ(16)");
    n = usbproto::scsi::rw(cdb, true, 5, 128);
    expect(n == 10 && cdb[0] == 0x2A && cdb[7] == 0 && cdb[8] == 128, "scsi: WRITE(10) of 128 blocks");
    n = usbproto::scsi::read_capacity_16(cdb, 32);
    expect(n == 16 && cdb[0] == 0x9E && cdb[1] == 0x10 && cdb[13] == 32, "scsi: READ CAPACITY(16)");

    u8 cbw[31];
    usbproto::build_cbw(cbw, 0xAABBCCDD, 65536, true, 2, cdb, 10);
    expect(cbw[0] == 'U' && cbw[1] == 'S' && cbw[2] == 'B' && cbw[3] == 'C' && cbw[4] == 0xDD && cbw[7] == 0xAA, "bot: the CBW starts with USBC and the tag");
    expect(cbw[8] == 0 && cbw[9] == 0 && cbw[10] == 1 && cbw[12] == 0x80 && cbw[13] == 2 && cbw[14] == 10, "bot: length, direction, LUN and CDB length");

    u8 csw[13] = {'U', 'S', 'B', 'S', 0x01, 0, 0, 0, 0, 2, 0, 0, 0};
    usbproto::Csw c = usbproto::parse_csw(csw, 13, 1);
    expect(c.result == usbproto::CswResult::Passed && c.residue == 0x200, "bot: a good CSW carries its residue");
    csw[12] = 1;
    expect(usbproto::parse_csw(csw, 13, 1).result == usbproto::CswResult::Failed, "bot: status 1 is a failed command");
    csw[12] = 2;
    expect(usbproto::parse_csw(csw, 13, 1).result == usbproto::CswResult::PhaseError, "bot: status 2 is a phase error");
    csw[12] = 0;
    expect(usbproto::parse_csw(csw, 13, 2).result == usbproto::CswResult::Invalid, "bot: a wrong tag is invalid");
    expect(usbproto::parse_csw(csw, 12, 1).result == usbproto::CswResult::Invalid, "bot: a short CSW is invalid");
    csw[0] = 'X';
    expect(usbproto::parse_csw(csw, 13, 1).result == usbproto::CswResult::Invalid, "bot: a wrong signature is invalid");

    u8 cap10[8] = {0x00, 0x1D, 0x1A, 0xFF, 0, 0, 2, 0};
    usbproto::scsi::Capacity cap = usbproto::scsi::parse_capacity_10(cap10);
    expect(cap.ok && cap.blocks == 0x1D1B00ull && cap.block_size == 512, "scsi: capacity from READ CAPACITY(10)");
    u8 big[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0, 0, 2, 0};
    expect(!usbproto::scsi::parse_capacity_10(big).ok, "scsi: a saturated READ CAPACITY(10) asks for the 16-byte form");
    u8 cap16[32] = {0, 0, 0, 1, 0, 0, 0, 0xFF, 0, 0, 0x10, 0};
    cap = usbproto::scsi::parse_capacity_16(cap16);
    expect(cap.ok && cap.blocks == 0x1'0000'0100ull && cap.block_size == 4096, "scsi: capacity from READ CAPACITY(16)");

    u8 inq[36] = {0};
    inq[1] = 0x80;
    __builtin_memcpy(inq + 8, "SanDisk ", 8);
    __builtin_memcpy(inq + 16, "Ultra Fit       ", 16);
    usbproto::scsi::Inquiry q = usbproto::scsi::parse_inquiry(inq);
    expect(q.device_type == 0 && q.removable && __builtin_strcmp(q.vendor, "SanDisk") == 0 && __builtin_strcmp(q.product, "Ultra Fit") == 0, "scsi: INQUIRY vendor and product are trimmed");
    u8 sense[18] = {0x70, 0, 0x06, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x28, 0x00};
    usbproto::scsi::Sense s = usbproto::scsi::parse_sense(sense, 18);
    expect(s.key == 6 && s.asc == 0x28 && s.ascq == 0, "scsi: fixed-format sense data");
    expect(usbproto::scsi::parse_sense(sense, 8).key == 0, "scsi: truncated sense data reads as no sense");

    usbproto::Setup su = usbproto::setup_packet(0x80, 6, 0x0100, 0, 18);
    expect(sizeof(su) == 8 && reinterpret_cast<u8*>(&su)[0] == 0x80 && reinterpret_cast<u8*>(&su)[3] == 0x01 && reinterpret_cast<u8*>(&su)[6] == 18, "usb: the setup packet is eight packed bytes");
}

static void pipe_tests() {
    const u8 board[] = {
        9, 2, 66, 0, 2, 7, 0, 0xA0, 50,
        9, 4, 0, 0, 1, 3, 1, 2, 0,
        9, 0x21, 0x11, 1, 0, 1, 0x22, 63, 0,
        7, 5, 0x81, 3, 4, 0, 2,
        9, 4, 1, 0, 2, 3, 1, 1, 0,
        9, 0x21, 0x11, 1, 0, 1, 0x22, 63, 0,
        7, 5, 0x02, 3, 8, 0, 10,
        7, 5, 0x83, 3, 8, 0, 10,
    };
    usbproto::Pipe p = usbproto::find_pipe(board, sizeof(board), 3, 1, 1);
    expect(p.found && p.configuration == 7 && p.interface_number == 1 && p.endpoint == 3 && p.max_packet == 8 && p.interval == 10, "usb: the keyboard half of a combined device, past its output endpoint");
    expect(usbproto::find_pipe(board, sizeof(board), 3, 1, 2).endpoint == 1, "usb: the mouse half of the same device");
    expect(!usbproto::find_pipe(board, sizeof(board), 9, 0, usbproto::ANY).found, "usb: a keyboard is no hub");
    for (u32 cut = 0; cut < sizeof(board); ++cut) {
        u8* part = static_cast<u8*>(malloc(cut ? cut : 1));
        __builtin_memcpy(part, board, cut);
        if (usbproto::find_pipe(part, cut, 3, 1, 1).found) expect(false, "usb: a cut configuration yields no keyboard");
        free(part);
    }
    u8 odd[sizeof(board)];
    const auto with = [&](u32 at, u8 v) { __builtin_memcpy(odd, board, sizeof(board)); odd[at] = v; return usbproto::find_pipe(odd, sizeof(odd), 3, 1, 1).found; };
    expect(!with(63, 0), "usb: an endpoint without room for a packet is refused");
    expect(!with(61, 0x80) && !with(61, 0x03) && !with(62, 2), "usb: endpoint 0, an output endpoint and a bulk endpoint are refused");
    expect(!with(37, 1), "usb: an alternate setting is not used");
    expect(!with(34, 0) && !with(34, 1), "usb: a part of length 0 or 1 ends the walk");

    const u8 hub[] = {9, 2, 41, 0, 1, 1, 0, 0xE0, 0, 9, 4, 0, 0, 1, 9, 0, 1, 0, 7, 5, 0x81, 3, 1, 0, 12, 9, 4, 0, 1, 1, 9, 0, 2, 0, 7, 5, 0x81, 3, 1, 0, 12};
    p = usbproto::find_pipe(hub, sizeof(hub), 9, 0, usbproto::ANY);
    expect(p.found && p.endpoint == 1 && p.max_packet == 1 && p.interval == 12, "usb: a hub with two settings is used in the first");
    const u8 facts[] = {9, 0x29, 4, 0x60, 0, 50, 100, 0, 0xFF};
    usbproto::HubFacts h = usbproto::parse_hub(facts, sizeof(facts));
    expect(h.ok && h.ports == 4 && h.think_time == 3 && h.power_ms == 100, "usb: what a hub says about itself");
    const u8 none[] = {9, 0x29, 0, 0, 0, 50, 100, 0, 0xFF};
    expect(!usbproto::parse_hub(none, 9).ok && !usbproto::parse_hub(facts, 6).ok, "usb: a hub without sockets or a cut answer is refused");
    expect(usbproto::route_through(0, 0, 3) == 0x3 && usbproto::route_through(0x3, 1, 2) == 0x23 && usbproto::route_through(0x23, 2, 15) == 0xF23, "usb: the route through hubs, nearest hub in the lowest digit");
    expect(usbproto::pipe_interval(false, 0) == 3 && usbproto::pipe_interval(false, 1) == 3 && usbproto::pipe_interval(false, 8) == 6 && usbproto::pipe_interval(false, 10) == 6 && usbproto::pipe_interval(false, 255) == 10, "usb: slow devices ask in milliseconds");
    expect(usbproto::pipe_interval(true, 0) == 0 && usbproto::pipe_interval(true, 1) == 0 && usbproto::pipe_interval(true, 7) == 6 && usbproto::pipe_interval(true, 16) == 15 && usbproto::pipe_interval(true, 200) == 15, "usb: fast devices ask in powers of two");

    char name[8];
    const u8 text[] = {18, 3, ' ', 0, 'K', 0, 0x1B, 0, 'e', 0, 0xE9, 0, 'y', 0, 's', 0, ' ', 0};
    expect(usbproto::parse_text(text, sizeof(text), name, sizeof(name)) == 4 && !__builtin_strcmp(name, "Keys"), "usb: a name keeps plain letters and drops control characters");
    const u8 wide[] = {30, 3, 'a', 0, 'b', 0, 'c', 0, 'd', 0, 'e', 0, 'f', 0, 'g', 0, 'h', 0, 'i', 0, 'j', 0, 'k', 0, 'l', 0, 'm', 0, 'n', 0};
    expect(usbproto::parse_text(wide, sizeof(wide), name, sizeof(name)) == 7 && !__builtin_strcmp(name, "abcdefg"), "usb: a long name is cut to its room");
    expect(usbproto::parse_text(text, 1, name, sizeof(name)) == 0 && name[0] == 0, "usb: a cut name is empty");
}

static u32 g_dice = 77;
static u32 roll(u32 n) { g_dice = g_dice * 1664525u + 1013904223u; return (g_dice >> 8) % n; }

static void malformed_usb_tests() {
    const u8 kinds[] = {0, 2, 3, 4, 5, 9, 7, 8, 0x29, 0x30, 0x80, 0x81, 0xFF};
    for (u32 round = 0; round < 200000; ++round) {
        const u32 n = roll(80);
        u8* d = static_cast<u8*>(malloc(n ? n : 1));
        for (u32 i = 0; i < n; ++i) d[i] = roll(3) ? kinds[roll(sizeof(kinds))] : static_cast<u8>(roll(256));
        if (n > 1 && roll(4)) { d[0] = 9; d[1] = roll(2) ? 2 : 3; }
        const usbproto::Pipe p = usbproto::find_pipe(d, n, roll(2) ? 3 : 9, roll(2), roll(2) ? usbproto::ANY : 1);
        if (p.found && (!p.endpoint || p.endpoint > 15 || !p.max_packet || p.max_packet > 1024)) expect(false, "usb: random bytes never yield an impossible endpoint");
        (void)usbproto::find_mass_storage(d, n);
        const usbproto::HubFacts h = usbproto::parse_hub(d, n);
        if (h.ok && !h.ports) expect(false, "usb: random bytes never yield a hub without sockets");
        char name[12];
        const u32 k = usbproto::parse_text(d, n, name, sizeof(name));
        if (k >= sizeof(name) || name[k]) expect(false, "usb: a random name stays inside its room");
        free(d);
    }
    expect(true, "usb: 200000 random answers");
}

struct Typed {
    hid::Device hid;
    usbkeys::Board keys;
    input::Key got[64];
    u32 count = 0;
    u32 changes = 0;

    Typed() { (void)hid.learn(hid::BOOT_KEYBOARD, sizeof(hid::BOOT_KEYBOARD)); }
    void take(const hid::Change& c) {
        input::Key k;
        ++changes;
        if (keys.change(static_cast<u8>(c.code), c.a, &k) && count < 64) got[count++] = k;
    }
    void raw(const u8* r, u32 n) { hid.feed(r, n, [this](const hid::Change& c) { take(c); }); }
    void let_go() { hid.let_go([this](const hid::Change& c) { take(c); }); }
    void report(u8 held, u8 a = 0, u8 b = 0, u8 c = 0, u8 d = 0, u8 e = 0, u8 f = 0) {
        const u8 r[8] = {held, 0, a, b, c, d, e, f};
        raw(r, 8);
    }
    void again() {
        input::Key k;
        if (keys.again(&k) && count < 64) got[count++] = k;
    }
};

static void key_tests() {
    using input::Sym;
    using input::sym_key;
    using input::text_key;
    const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890";
    const char shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()";
    bool ok = true;
    for (u32 i = 0; plain[i]; ++i) {
        Typed t;
        t.report(0, 4 + i);
        t.report(0);
        t.report(0x20);
        t.report(0x20, 4 + i);
        ok = ok && t.count == 2 && t.got[0] == text_key(plain[i]) && t.got[1] == text_key(shifted[i], input::MOD_SHIFT);
    }
    expect(ok, "keys: every letter and digit, alone and with shift");
    const struct { u8 usage; input::Key key; } others[] = {
        {0x28, sym_key(Sym::Enter)}, {0x29, sym_key(Sym::Escape)}, {0x2A, sym_key(Sym::Backspace)}, {0x2B, sym_key(Sym::Tab)}, {0x2C, text_key(' ')},
        {0x2D, text_key('-')}, {0x2E, text_key('=')}, {0x2F, text_key('[')}, {0x30, text_key(']')}, {0x31, text_key('\\')}, {0x32, text_key('\\')},
        {0x33, text_key(';')}, {0x34, text_key('\'')}, {0x35, text_key('`')}, {0x36, text_key(',')}, {0x37, text_key('.')}, {0x38, text_key('/')},
        {0x3A, sym_key(Sym::F1)}, {0x43, sym_key(Sym::F10)}, {0x44, sym_key(Sym::F11)}, {0x45, sym_key(Sym::F12)},
        {0x49, sym_key(Sym::Insert)}, {0x4A, sym_key(Sym::Home)}, {0x4B, sym_key(Sym::PageUp)}, {0x4C, sym_key(Sym::Delete)}, {0x4D, sym_key(Sym::End)},
        {0x4E, sym_key(Sym::PageDown)}, {0x4F, sym_key(Sym::Right)}, {0x50, sym_key(Sym::Left)}, {0x51, sym_key(Sym::Down)}, {0x52, sym_key(Sym::Up)},
        {0x54, text_key('/')}, {0x55, text_key('*')}, {0x56, text_key('-')}, {0x57, text_key('+')}, {0x58, sym_key(Sym::Enter)},
        {0x59, text_key('1')}, {0x5D, text_key('5')}, {0x61, text_key('9')}, {0x62, text_key('0')}, {0x63, text_key('.')},
    };
    for (const auto& o : others) {
        Typed t;
        t.report(0, o.usage);
        if (t.count != 1 || !(t.got[0] == o.key)) { printf("usage %02x\n", o.usage); ok = false; }
    }
    expect(ok, "keys: signs, arrows, function keys and the number pad");

    Typed t;
    t.report(0, 4);
    t.report(0, 4, 5);
    t.report(0, 5);
    t.report(0, 5, 4);
    t.report(0);
    expect(t.count == 3 && t.got[0].cp == 'a' && t.got[1].cp == 'b' && t.got[2].cp == 'a', "keys: keys that overlap are typed once each");
    t.count = 0;
    t.report(0, 6);
    t.report(0, 1, 1, 1, 1, 1, 1);
    t.report(0, 6);
    expect(t.count == 1, "keys: too many keys at once changes nothing");
    t.count = 0;
    t.report(0, 7, 7, 7);
    expect(t.count == 1, "keys: the same key named three times is one key");
    t.report(0);
    t.count = 0;
    t.again();
    expect(t.count == 0 && !t.keys.holding(), "keys: nothing repeats once all keys are up");
    t.report(0, 8);
    expect(t.keys.holding() && t.keys.fresh(), "keys: a pressed key can repeat");
    t.again();
    t.again();
    t.report(2, 8);
    expect(!t.keys.fresh() && t.keys.holding(), "keys: shift does not start the repeat anew");
    t.again();
    expect(t.count == 4 && t.got[2].cp == 'e' && t.got[3].cp == 'E', "keys: a repeat follows shift");
    t.report(0, 8, 9);
    t.report(0, 8);
    t.count = 0;
    t.again();
    expect(t.count == 0, "keys: letting go of the newest key ends the repeat");
    Typed lock;
    lock.report(0, 0x39);
    expect(!lock.keys.holding() && (lock.keys.lights() & 2), "keys: caps lock turns on and does not repeat");
    lock.report(0);
    lock.report(0, 4);
    expect(lock.count == 1 && lock.got[0].cp == 'A', "keys: caps lock turns letters over");
    Typed held;
    held.report(0x11, 6);
    expect(held.count == 1 && held.got[0] == text_key('c', input::MOD_CTRL), "keys: both control keys");
    held.report(0x01, 6);
    held.report(0x01);
    held.report(0x01, 6);
    expect(held.count == 2 && held.got[1].ctrl(), "keys: one control key is let go, the other still counts");
    const u8 bytes[8] = {0xFF, 0, 4, 5, 6, 7, 8, 9};
    Typed cut;
    cut.raw(bytes, 0);
    const u32 none = cut.changes;
    cut.raw(bytes, 3);
    expect(!none && cut.changes == 9 && cut.count == 1, "keys: a cut report is ignored or read as far as it goes");

    for (u32 round = 0; round < 20000; ++round) {
        Typed r;
        bool most = true;
        for (u32 i = 0; i < 20; ++i) {
            u8* d = static_cast<u8*>(malloc(9));
            const u32 n = roll(10);
            for (u32 j = 0; j < 9; ++j) d[j] = static_cast<u8>(roll(4) ? roll(0x70) : roll(256));
            const u32 before = r.changes;
            r.raw(d, n);
            most = most && r.changes - before <= 8 + 6 + 6;
            r.again();
            free(d);
        }
        r.let_go();
        const u32 before = r.changes;
        r.let_go();
        if (!most || r.keys.holding() || r.changes != before) expect(false, "keys: random reports stay in bounds and can all be let go");
    }
    expect(true, "keys: 20000 keyboards with random reports");
}

static void scan_tests() {
    bool ok = true;
    for (u32 usage = 4; usage < 256; ++usage) {
        const u16 code = usbkeys::code_of(static_cast<u8>(usage));
        if (!code || usage == 0x32) continue;
        for (bool up : {false, true}) {
            usbkeys::ScanReader r;
            u8 got = 0;
            bool down = up;
            if (code & usbkeys::E0) ok = ok && !r.feed(0xE0, &got, &down);
            ok = ok && r.feed(static_cast<u8>((code & 0x7F) | (up ? 0x80 : 0)), &got, &down) && got == usage && down == !up;
        }
    }
    expect(ok, "scan: every key of the old kind has the name it has on USB");
    usbkeys::ScanReader r;
    u8 usage = 0;
    bool down = false, told = false;
    for (u8 b : {0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5, 0xE0, 0x2A, 0xE0, 0xB6, 0xFA, 0xFE, 0x00, 0xFF}) told = told || r.feed(b, &usage, &down);
    expect(!told && r.feed(0x1E, &usage, &down) && usage == 4 && down, "scan: pause, made-up shifts and answers of the keyboard are no keys");
}

static std::string g_told;
static void tell(const hid::Change& c) {
    const char* names[] = {"key", "media", "button", "move", "place", "wheel"};
    g_told += std::string(names[static_cast<int>(c.event)]) + " " + std::to_string(c.code) + " " + std::to_string(c.a) + " " + std::to_string(c.b) + ";";
}
static std::string mouse(ps2mouse::Decoder& m, std::initializer_list<u8> bytes, u64 at = 0) {
    g_told.clear();
    for (u8 b : bytes) m.feed(b, at, &tell);
    return g_told;
}

static void mouse_tests() {
    ps2mouse::Decoder m;
    m.become(ps2mouse::PLAIN);
    expect(mouse(m, {0x09, 5, 3}) == "move 0 5 -3;button 1 1 0;", "mouse: up is up, and it moves before it presses");
    expect(mouse(m, {0x38, 0xFF, 0xFE}) == "move 0 -1 2;button 1 0 0;", "mouse: left and down");
    expect(mouse(m, {0xC8, 9, 9, 0x08, 0, 0}).empty(), "mouse: a step that ran over is no step");
    expect(mouse(m, {0x01, 0x02, 0x08, 1, 0}) == "move 0 1 0;", "mouse: bytes that cannot start a packet are skipped");
    expect(mouse(m, {0x08, 1}, 1000).empty() && mouse(m, {0x08, 2, 0}, 1000 + ps2mouse::GAP_NS + 1) == "move 0 2 0;", "mouse: after a pause a new packet starts");
    m.become(ps2mouse::WHEEL);
    expect(mouse(m, {0x08, 0, 0, 0xFF, 0x08, 0, 0, 1}) == "wheel 0 120 0;wheel 0 -120 0;", "mouse: the wheel away from you is up");
    m.become(ps2mouse::FIVE_BUTTONS);
    expect(mouse(m, {0x08, 0, 0, 0x3F, 0x08, 0, 0, 0x02, 0x08, 0, 0, 0x0E}) == "button 4 1 0;button 5 1 0;wheel 0 120 0;button 4 0 0;button 5 0 0;wheel 0 0 120;wheel 0 0 -120;", "mouse: five buttons and a wheel that tilts");
    u64 told = 0;
    for (u32 i = 0; i < 300000; ++i) {
        if (!roll(1000)) m.become(static_cast<u8>(roll(5)));
        m.feed(static_cast<u8>(roll(256)), roll(3) ? 0 : i * 100000000ull, [&told](const hid::Change& c) { told += c.a >= -15360 && c.a <= 15360 ? 1 : 1000000000; });
    }
    expect(told > 10000 && told < 1000000000, "mouse: 300,000 random bytes");
}

int main() {
    crc_tests();
    iso_hybrid_tests();
    pvd_only_tests();
    protective_tests();
    refusal_tests();
    config_tests();
    bot_tests();
    pipe_tests();
    malformed_usb_tests();
    key_tests();
    scan_tests();
    mouse_tests();
    return g_failures ? 1 : 0;
}
