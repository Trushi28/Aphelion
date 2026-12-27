#include <cosmos/moons.hpp>
#include <cosmos/helm_rows.hpp>
#include <cosmos/nebula_realms.hpp>
#include <cosmos/blockdev.hpp>
#include <cosmos/xhci.hpp>
#include <cosmos/usbstor.hpp>
#include <cosmos/bootcfg.hpp>
#include <cosmos/stellar.hpp>
#include <cosmos/diskmap.hpp>
#include <cosmos/comet.hpp>
#include <cosmos/cornea.hpp>
#include <cosmos/input.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/klog.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/civil.hpp>
#include <cosmos/power.hpp>
#include <cosmos/pmm.hpp>
#include <cosmos/kheap.hpp>
#include <cosmos/userland_apps.hpp>
#include <cosmos/ttyline.hpp>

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

Facts g_facts{};

const char* disk_text() {
    if (nebula::disk_is_mounted()) return "Stellar volume mounted";
    return g_facts.disk_note ? g_facts.disk_note : "";
}

constexpr u32 KEY_CELLS = 9;

struct Text {
    char s[160];
    u32 n = 0;
    void put(char c) { if (n + 1 < sizeof(s)) { s[n++] = c; s[n] = 0; } }
    void str(const char* p) { while (*p) put(*p++); }
    void num(u64 v) {
        char t[24];
        u32 i = 0;
        if (!v) t[i++] = '0';
        while (v) { t[i++] = static_cast<char>('0' + v % 10); v /= 10; }
        while (i) put(t[--i]);
    }
    u32 cells() const { return utf8::cells(s, n); }
};

u32 fitting(const char* s, u32 n, u32 cells) {
    if (utf8::cells(s, n) <= cells) return n;
    u32 end = 0, gap = 0;
    for (u32 i = 1; i < n && utf8::cells(s, i) <= cells; ++i) {
        if ((static_cast<u8>(s[i]) & 0xC0) == 0x80) continue;
        end = i;
        if (s[i] == ' ') gap = i;
    }
    return gap ? gap : end ? end : n;
}

void panel_row(Writer& w, const char* key, const Text& value, u32 inner) {
    const u32 room = inner > KEY_CELLS + 1 ? inner - KEY_CELLS - 1 : 1;
    u32 at = 0;
    do {
        const char* part = value.s + at;
        const u32 n = fitting(part, value.n - at, room);
        w.rgb(palette::MIST);
        w.str("  \xE2\x94\x82 ");
        w.rgb(palette::AMBER);
        w.pad_to(at ? "" : key, KEY_CELLS);
        w.rgb(palette::TEXT);
        w.bytes(part, n);
        for (u32 i = 1 + KEY_CELLS + utf8::cells(part, n); i < inner; ++i) w.put(' ');
        w.rgb(palette::MIST);
        w.str(" \xE2\x94\x82\n");
        at += n;
        while (at < value.n && value.s[at] == ' ') ++at;
    } while (at < value.n);
    w.reset();
}

constexpr u32 PANEL_ROWS = 7;

}

void set_facts(const Facts& f) { g_facts = f; }
const Facts& facts() { return g_facts; }

void print_about(Writer& w, u32 cols) {
    cornea::Metrics m = cornea::metrics();
    Text v[PANEL_ROWS];
    const char* keys[PANEL_ROWS] = {"kernel", "console", "memory", "input", "storage", "nebula", "power"};

    v[0].str("Aphelion \xC2\xB7 x86_64 \xC2\xB7 ");
    v[0].num(g_facts.suns);
    v[0].str(g_facts.suns == 1 ? " Sun" : " Suns");

    v[1].str("Cornea ");
    v[1].num(m.cols);
    v[1].str("\xC3\x97");
    v[1].num(m.rows);
    v[1].str(" \xC2\xB7 JetBrains Mono ");
    v[1].num(m.cell_w);
    v[1].str("\xC3\x97");
    v[1].num(m.cell_h);

    v[2].num(universe::free_bytes() >> 20);
    v[2].str(" MiB free of ");
    v[2].num(universe::total_bytes() >> 20);
    v[2].str(" MiB");

    const u32 usb_boards = xhci::keyboards();
    v[3].str(g_facts.keyboard_ready ? (g_facts.keyboard_irq ? "PS/2 keyboard (interrupt)" : "PS/2 keyboard (polled)") : usb_boards ? "" : "no keyboard");
    if (usb_boards) {
        if (g_facts.keyboard_ready) v[3].str(", ");
        v[3].num(usb_boards);
        v[3].str(usb_boards == 1 ? " USB keyboard" : " USB keyboards");
    }
    if (g_facts.serial_present) v[3].str(g_facts.serial_irq ? " \xC2\xB7 serial (interrupt)" : " \xC2\xB7 serial (polled)");

    v[4].str(g_facts.storage ? g_facts.storage : "none");
    if (disk_text()[0]) {
        v[4].str(" \xC2\xB7 ");
        v[4].str(disk_text());
    }

    v[5].str("realms");
    for (u32 i = 0; i < nebula::realm_count(); ++i) {
        v[5].put(' ');
        v[5].str(nebula::realm_at(i)->name());
        if (!nebula::realm_at(i)->available()) v[5].str("(off)");
    }

    power::Capabilities caps = power::capabilities();
    v[6].str("restart ready \xC2\xB7 sunset ");
    v[6].str(caps.poweroff_supported ? "ready" : "unavailable (no ACPI S5)");

    u32 inner = 0;
    for (u32 i = 0; i < PANEL_ROWS; ++i) {
        u32 width = 1 + KEY_CELLS + v[i].cells();
        if (width > inner) inner = width;
    }
    u32 limit = cols > 8 ? cols - 8 : 1;
    if (inner > limit) inner = limit;

    w.rgb(palette::MIST);
    w.str("  \xE2\x95\xAD");
    w.repeat("\xE2\x94\x80", inner + 1);
    w.str("\xE2\x95\xAE\n");
    for (u32 i = 0; i < PANEL_ROWS; ++i) panel_row(w, keys[i], v[i], inner);
    w.rgb(palette::MIST);
    w.str("  \xE2\x95\xB0");
    w.repeat("\xE2\x94\x80", inner + 1);
    w.str("\xE2\x95\xAF\n");
    w.reset();
}

void end_of_keys(Shell&, Writer& w) {
    w.str("\n  use ");
    w.rgb(palette::ICE);
    w.str("sunset");
    w.reset();
    w.str(" or ");
    w.rgb(palette::ICE);
    w.str("restart");
    w.reset();
    w.put('\n');
}

void print_splash(Writer& w) {
    w.str("\x1b[2J\x1b[H\n");
    print_logo(w);
    w.rgb(palette::MIST);
    w.str("  a non-POSIX kernel \xC2\xB7 Helm shell \xC2\xB7 type ");
    w.rgb(palette::ICE);
    w.str("help");
    w.rgb(palette::MIST);
    w.str(", or ");
    w.rgb(palette::ICE);
    w.str("tour");
    w.rgb(palette::MIST);
    w.str(" to learn by doing\n\n");
    w.reset();
    print_about(w, cornea::metrics().cols);
    w.put('\n');
}

namespace {

const char* state_name(orbital::State s) {
    switch (s) {
        case orbital::State::Ready: return "ready";
        case orbital::State::Running: return "running";
        case orbital::State::Sleeping: return "sleeping";
        case orbital::State::Blocked: return "blocked";
    }
    return "?";
}

int cmd_about(Shell& sh, Io& io, u32, char**) { print_about(io.out, sh.cols); return 0; }

void note_number(char* out, u32 cap, u64 v, const char* tail) {
    char d[24];
    u32 n = 0, k = 0;
    if (!v) d[n++] = '0';
    while (v) { d[n++] = static_cast<char>('0' + v % 10); v /= 10; }
    while (n && k + 1 < cap) out[k++] = d[--n];
    while (*tail && k + 1 < cap) out[k++] = *tail++;
    out[k] = 0;
}

int cmd_orbit(Shell&, Io& io, u32, char**) {
    auto* info = static_cast<orbital::SatelliteInfo*>(kheap::alloc(sizeof(orbital::SatelliteInfo) * orbital::MAX_TASKS));
    if (!info) {
        rows::begin(*io.out_rows);
        rows::set_note(*io.out_rows, "no memory for the task list");
        return 1;
    }
    u32 n = orbital::snapshot(info, orbital::MAX_TASKS);
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    rows::add_column(t, "id", rows::Kind::Int);
    rows::add_column(t, "state", rows::Kind::Text);
    rows::add_column(t, "ring", rows::Kind::Int);
    rows::add_column(t, "sun", rows::Kind::Int);
    rows::add_column(t, "switches", rows::Kind::Int);
    rows::add_column(t, "name", rows::Kind::Text);
    for (u32 i = 0; i < n; ++i) {
        u32 r = rows::add_row(t);
        if (r == ~0u) break;
        rows::set_num(t, r, 0, info[i].id);
        rows::set_text(t, r, 1, state_name(info[i].state));
        rows::set_num(t, r, 2, static_cast<u64>(info[i].ring));
        rows::set_num(t, r, 3, info[i].core);
        rows::set_num(t, r, 4, info[i].switches);
        rows::set_text(t, r, 5, info[i].name);
    }
    kheap::free(info);
    rows::set_note(t, "satellites known to Orbital");
    return 0;
}

int cmd_suns(Shell&, Io& io, u32, char**) {
    orbital::CoreInfo info[64];
    u32 n = orbital::cores(info, 64);
    orbital::Stats st = orbital::stats();
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    rows::add_column(t, "sun", rows::Kind::Int);
    rows::add_column(t, "apic", rows::Kind::Int);
    rows::add_column(t, "state", rows::Kind::Text);
    rows::add_column(t, "queued", rows::Kind::Int);
    rows::add_column(t, "running", rows::Kind::Text);
    for (u32 i = 0; i < n; ++i) {
        u32 r = rows::add_row(t);
        if (r == ~0u) break;
        rows::set_num(t, r, 0, i);
        rows::set_num(t, r, 1, info[i].apic_id);
        rows::set_text(t, r, 2, info[i].idle ? "idle" : "running");
        rows::set_num(t, r, 3, info[i].queued);
        rows::set_text(t, r, 4, info[i].running);
    }
    Text note;
    note.str("preemptions ");
    note.num(st.preemptions);
    note.str("  steals ");
    note.num(st.steals);
    note.str("  ipis ");
    note.num(st.ipis_sent);
    note.str("  boosts ");
    note.num(st.boosts);
    rows::set_note(t, note.s);
    return 0;
}

int cmd_memory(Shell&, Io& io, u32, char**) {
    kheap::Stats h = kheap::stats();
    nebula::Realm* ram = nebula::ram_realm();
    rows::Table& t = *io.out_rows;
    rows::begin(t);
    rows::add_column(t, "area", rows::Kind::Text);
    rows::add_column(t, "used", rows::Kind::Size);
    rows::add_column(t, "total", rows::Kind::Size);
    rows::add_column(t, "note", rows::Kind::Text);
    char note[96];
    u32 r = rows::add_row(t);
    if (r == ~0u) return 1;
    rows::set_text(t, r, 0, "universe");
    rows::set_num(t, r, 1, universe::total_bytes() - universe::free_bytes());
    rows::set_num(t, r, 2, universe::total_bytes());
    note_number(note, sizeof(note), universe::galaxy_count(), " galaxies");
    rows::set_text(t, r, 3, note);
    r = rows::add_row(t);
    if (r == ~0u) return 1;
    rows::set_text(t, r, 0, "heap");
    rows::set_num(t, r, 1, h.live_bytes);
    rows::set_null(t, r, 2);
    Text hn;
    hn.num(h.live_objects);
    hn.str(" objects, ");
    hn.num(h.failed_allocs);
    hn.str(" failed allocations");
    rows::set_text(t, r, 3, hn.s);
    r = rows::add_row(t);
    if (r == ~0u) return 1;
    rows::set_text(t, r, 0, "ram realm");
    rows::set_num(t, r, 1, ram->space_total() - ram->space_free());
    rows::set_num(t, r, 2, ram->space_total());
    rows::set_text(t, r, 3, "");
    return t.failed ? 1 : 0;
}

int cmd_console(Shell& sh, Io& io, u32, char**) {
    lens::Domain& d = sh.cursor.domain;
    lens::Lens con = lens::text::console(sh.cursor);
    if (con.is_null()) {
        print_error(io, "this shell has no console lens");
        return 1;
    }
    lens::Result<lens::Rights> rights = lens::rights_of(d, con);
    char letters[16];
    lens::rights_text(rights.value(), letters, sizeof(letters));
    lens::Wait w{con, lens::Ready::Readable | lens::Ready::Writable, {}};
    (void)lens::await(d, &w, 1, 0);
    Writer& o = io.out;
    o.str("console: kind=");
    o.str(lens::kind_name(lens::kind_of(d, con).value()));
    o.str(" rights=");
    o.str(letters);
    o.str(" readable=");
    o.str(w.got.has(lens::Ready::Readable) ? "yes" : "no");
    o.str(" writable=");
    o.str(w.got.has(lens::Ready::Writable) ? "yes" : "no");
    o.put('\n');
    return 0;
}

int cmd_log(Shell& sh, Io& io, u32 argc, char** argv) {
    u64 want = 2048;
    if (argc > 2 || (argc == 2 && !parse_u64(argv[1], &want))) {
        print_error(io, "usage: log [bytes]");
        return 2;
    }
    if (want > 4096) want = 4096;
    nebula::Blob log{};
    nebula::Status st = lens::text::read_file(sh.cursor, "sys:/log", &log);
    if (st != nebula::Status::Ok) {
        print_status(io, "cannot read", "sys:/log", st);
        return code_of(st);
    }
    const char* text = static_cast<const char*>(static_cast<const void*>(log.data));
    u64 total = 0;
    for (u64 i = 0; i < log.size;) {
        u64 j = i;
        while (j < log.size && text[j] != ':') ++j;
        i = j + 2 < log.size ? j + 2 : log.size;
        while (i < log.size && text[i] != '\n') { ++total; ++i; }
        ++total;
        if (i < log.size) ++i;
    }
    u64 skip = total > want ? total - want : 0;
    u64 seen = 0;
    io.out.rgb(palette::MIST);
    for (u64 i = 0; i < log.size && !sh.poll();) {
        u64 j = i;
        while (j < log.size && text[j] != ':') ++j;
        i = j + 2 < log.size ? j + 2 : log.size;
        while (i < log.size && text[i] != '\n') {
            if (seen++ >= skip) io.out.put(text[i]);
            ++i;
        }
        if (seen++ >= skip) io.out.put('\n');
        if (i < log.size) ++i;
    }
    io.out.reset();
    io.out.put('\n');
    nebula::release(log);
    return sh.aborted ? 130 : 0;
}

int cmd_feel(Shell&, Io& io, u32, char**) {
    using senseabi::Kind;
    if (!input::take_senses()) { print_error(io, "somebody else is feeling already"); return 1; }
    Writer& w = io.out;
    w.rgb(palette::MIST);
    w.str("  move, click, scroll and press keys; Escape leaves\n");
    w.reset();
    w.flush();
    static constexpr const char* NAMES[] = {"", "key", "media", "button", "move", "place", "wheel", "finger", "fingers", "lost"};
    const auto number = [&w](i32 v) {
        w.put(' ');
        if (v < 0) w.put('-');
        w.num(v < 0 ? static_cast<u64>(-static_cast<i64>(v)) : static_cast<u64>(v));
    };
    for (bool over = false; !over;) {
        senseabi::Sense s;
        if (!input::sense_for(s, 1000)) continue;
        w.str("  ");
        w.rgb(palette::ICE);
        w.str(NAMES[static_cast<u32>(s.kind)]);
        w.reset();
        w.str(" from ");
        w.num(s.source);
        w.str(":");
        number(s.code);
        number(s.a);
        number(s.b);
        w.put('\n');
        if (!input::senses_waiting()) w.flush();
        over = s.kind == Kind::Key && s.a != senseabi::UP && s.extra == static_cast<u16>(input::Sym::Escape);
    }
    input::leave_senses();
    w.flush();
    return 0;
}

const char* verdict_text(diskmap::Verdict v) {
    switch (v) {
        case diskmap::Verdict::Match: return "boot stick";
        case diskmap::Verdict::NotOurs: return "other disk (untouched)";
        default: return "not identified";
    }
}

int cmd_recall(Io& io) {
    if (!comet::recall()) { print_error(io, "Comet does not answer; try again"); return 1; }
    io.out.str("  every conversation with another computer has ended\n");
    return 0;
}

int cmd_comet(Shell&, Io& io, u32 argc, char** argv) {
    if (argc > 1) {
        if (argc == 2 && same(argv[1], "recall")) return cmd_recall(io);
        if (argc == 2 && same(argv[1], "afresh")) {
            if (!comet::afresh()) { print_error(io, "Comet is resting already"); return 1; }
            io.out.str("  Comet starts afresh; every conversation is broken\n");
            return 0;
        }
        print_error(io, "comet shows the network, `comet recall` ends every conversation, and `comet afresh` starts the network anew");
        return 1;
    }
    Writer& w = io.out;
    auto* s = static_cast<comet::State*>(kheap::alloc(sizeof(comet::State)));
    if (!s) { print_error(io, "out of memory"); return 1; }
    comet::look(s);
    const bool there = comet::running();
    if (!there) w.str("  Comet is resting; it carries everything between this computer and others, and starts again by itself.\n");
    else if (s->cable == comet::Cable::NoCard) w.str("  This computer has no network card. Its programs can still talk to each other.\n");
    else if (s->cable == comet::Cable::Out) w.str("  The network cable is out.\n");
    else if (!s->address[0]) w.str("  The cable is in, but nobody has given this computer an address yet.\n");
    else { w.str("  This computer is "); w.str(s->address); w.str(" on its network.\n"); }
    if (there && !s->count) w.str("  Nobody is talking to anybody.\n");
    if (s->count) w.put('\n');
    for (u32 i = 0; i < s->count; ++i) {
        const comet::Folk& f = s->folk[i];
        const char* name = f.name[0] ? f.name : "a program";
        switch (f.doing) {
            case comet::Doing::Calling: w.str("  \xE2\x86\x92 "); w.str(name); w.str(" talks to "); break;
            case comet::Doing::Visited: w.str("  \xE2\x86\x90 "); w.str(name); w.str(" is visited by "); break;
            case comet::Doing::Waiting: w.str("  \xE2\x97\x8B "); w.str(name); w.str(" waits for visitors at port "); break;
            case comet::Doing::Posting: w.str("  \xE2\x97\x87 "); w.str(name); w.str(" takes letters at port "); break;
            case comet::Doing::Asking: w.str("  ? "); w.str(name); w.str(" is looking for "); break;
        }
        w.str(f.place);
        w.put('\n');
    }
    kheap::free(s);
    return 0;
}

int cmd_usb(Shell&, Io& io, u32, char**) {
    Writer& w = io.out;
    const u32 controllers = xhci::controller_count();
    if (controllers == 0) {
        w.str("  no USB controller here\n");
        return 0;
    }
    for (u32 i = 0; i < controllers; ++i) {
        const xhci::ControllerInfo& c = xhci::controller(i);
        w.str("  xhci ");
        w.num(i);
        w.str("  ");
        w.hex(c.vendor, 4);
        w.put(':');
        w.hex(c.device, 4);
        w.str("  ");
        w.str(c.status);
        w.str(", ");
        w.num(c.ports);
        w.str(" ports, ");
        w.str(c.signals);
        w.put('\n');
    }
    auto* found = static_cast<xhci::Listed*>(kheap::alloc(sizeof(xhci::Listed) * xhci::MAX_DEVICES));
    if (!found) { print_error(io, "out of memory"); return 1; }
    const u32 count = xhci::list(found, xhci::MAX_DEVICES);
    if (!count) w.str("  nothing is plugged in\n");
    for (u32 i = 0; i < count; ++i) {
        const xhci::Listed& d = found[i];
        w.str("  ");
        for (const char* p = d.path; *p; ++p) if (*p == '.') w.str("  ");
        w.str(d.path);
        w.str("  ");
        w.str(d.name);
        w.str("  ");
        w.hex(d.vendor, 4);
        w.put(':');
        w.hex(d.product, 4);
        w.str("  ");
        w.str(xhci::speed_name(d.speed));
        w.str("  ");
        w.str(d.note);
        w.put('\n');
    }
    kheap::free(found);
    for (u32 i = 0; i < usbstor::lun_count(); ++i) {
        const usbstor::LunInfo& l = usbstor::lun(i);
        w.str("  drive ");
        w.num(i);
        w.str("  ");
        w.str(l.vendor);
        w.put(' ');
        w.str(l.product);
        w.str("  ");
        w.num(l.blocks / 2048);
        w.str(" MiB  ");
        w.str(l.usable ? verdict_text(l.verdict) : (l.note ? l.note : "unusable"));
        w.put('\n');
    }
    return 0;
}

int storage_init_erase(Io& io, const char* typed) {
    Writer& w = io.out;
    if (!g_facts.usb_mode || !usbstor::window_present() || !blockdev::present()) {
        print_error(io, "there is no USB storage window to initialise");
        return 1;
    }
    if (nebula::disk_is_mounted()) {
        print_error(io, "the window already holds a Stellar volume; nothing to do");
        return 1;
    }
    u64 mib = blockdev::capacity_sectors() / 2048;
    u64 given = 0;
    if (!typed || !parse_u64(typed, &given) || given != mib) {
        w.rgb(palette::SAND);
        w.str("  this erases the ");
        w.num(mib);
        w.str(" MiB window after the boot image, never the image itself.\n  to confirm type: ");
        w.reset();
        w.rgb(palette::ICE);
        w.str("storage init erase ");
        w.num(mib);
        w.reset();
        w.put('\n');
        return 1;
    }
    stellar::Status why = stellar::Status::Ok;
    if (!stellar::format(blockdev::capacity_sectors(), &why)) {
        w.rgb(palette::SAND);
        w.str("  format failed: ");
        w.str(stellar::status_name(why));
        w.reset();
        w.put('\n');
        return 1;
    }
    nebula::disk_set_mounted(true);
    w.rgb(palette::MINT);
    w.str("  window formatted and mounted\n");
    w.reset();
    return 0;
}

int cmd_storage(Shell&, Io& io, u32 argc, char** argv) {
    Writer& w = io.out;
    if (argc >= 2) {
        if (argc >= 3 && same(argv[1], "init") && same(argv[2], "erase") && argc <= 4)
            return storage_init_erase(io, argc == 4 ? argv[3] : nullptr);
        return usage(io, "usage: storage [init erase <MiB>]");
    }
    w.str("  mode      ");
    w.str(bootcfg::name(bootcfg::get().storage));
    w.put('\n');
    if (g_facts.usb_mode) {
        if (!usbstor::window_present()) {
            w.str("  window    none: ");
            w.str(usbstor::window_status());
            w.str("\n  tip       write the image to the stick in DD mode (Rufus), on a stick larger than the image\n");
        } else {
            const usbstor::LunInfo* l = usbstor::window_lun();
            w.str("  stick     ");
            w.str(l->vendor);
            w.put(' ');
            w.str(l->product);
            w.str(", ");
            w.num(l->blocks / 2048);
            w.str(" MiB, boot image ");
            w.num((l->image_bytes + 1048575) >> 20);
            w.str(" MiB\n  window    ");
            w.num(l->tail_sectors / 2048);
            w.str(" MiB from sector ");
            w.num(l->tail_start);
            w.put('\n');
        }
    }
    w.str("  device    ");
    w.str(g_facts.storage ? g_facts.storage : "none");
    w.put('\n');
    w.str("  volume    ");
    if (nebula::disk_is_mounted()) {
        w.str("Stellar, mounted, ");
        print_size(w, nebula::disk_realm()->space_free());
        w.str(" free of ");
        print_size(w, nebula::disk_realm()->space_total());
    } else {
        w.str("not mounted");
    }
    w.put('\n');
    if (disk_text()[0]) {
        w.rgb(palette::MIST);
        w.str("  ");
        w.str(disk_text());
        w.reset();
        w.put('\n');
    }
    return 0;
}

void settle_disk() {
    moons::settle();
    if (nebula::disk_is_mounted() && blockdev::present()) blockdev::flush();
}

int cmd_restart(Shell&, Io& io, u32, char**) {
    io.out.str("  restarting...\n");
    io.out.flush();
    settle_disk();
    power::reboot();
}

int cmd_sunset(Shell&, Io& io, u32, char**) {
    io.out.str("  powering off...\n");
    io.out.flush();
    settle_disk();
    if (!power::poweroff()) {
        io.out.rgb(palette::SAND);
        io.out.str("  the platform did not power off (see the kernel log); it is safe to hold the power button\n");
        io.out.reset();
        return 1;
    }
    return 0;
}

constexpr u32 TYPED = 256;

struct Typed {
    input::Key key;
    u8 bytes;
};

struct RunOut {
    Shell* sh;
    Io* io;
    Typed* typed;
    u32 typed_count;
};

u32 key_bytes(const input::Key& k, bool app_keys, u8* out) {
    using input::Sym;
    static constexpr u8 ARROWS[] = {'A', 'B', 'D', 'C', 'H', 'F'};
    static constexpr u8 PAGING[] = {5, 6, 2, 3};
    static constexpr u8 FUNCTION[] = {15, 17, 18, 19, 20, 21, 23, 24};
    auto one = [&](u8 c) {
        u32 n = 0;
        if (k.alt()) out[n++] = 0x1B;
        out[n++] = c;
        return n;
    };
    u8 last = 0, number = 0;
    switch (k.sym) {
        case Sym::None: break;
        case Sym::Enter: return one('\r');
        case Sym::Backspace: return one(k.ctrl() ? 0x08 : 0x7F);
        case Sym::Escape: return one(0x1B);
        case Sym::Tab:
            if (!k.shift()) return one('\t');
            out[0] = 0x1B;
            out[1] = '[';
            out[2] = 'Z';
            return 3;
        default:
            if (k.sym <= Sym::End) last = ARROWS[static_cast<u32>(k.sym) - static_cast<u32>(Sym::Up)];
            else if (k.sym <= Sym::Delete) number = PAGING[static_cast<u32>(k.sym) - static_cast<u32>(Sym::PageUp)];
            else if (k.sym <= Sym::F4) last = static_cast<u8>('P' + (static_cast<u32>(k.sym) - static_cast<u32>(Sym::F1)));
            else number = FUNCTION[static_cast<u32>(k.sym) - static_cast<u32>(Sym::F5)];
    }
    return ttyline::encode_key(k.cp, last, number, k.shift(), k.alt(), k.ctrl(), app_keys, out);
}

userland::apps::Press next_press(void* ctx, u8* out, u32 cap, u32* length) {
    using userland::apps::Press;
    RunOut& r = *static_cast<RunOut*>(ctx);
    term::Terminal& t = cornea::terminal();
    *length = t.take_reply(reinterpret_cast<char*>(out), cap);
    if (*length) return Press::Bytes;
    input::pump();
    input::Key k;
    while (take_kept_key(k) || input::try_read(k)) {
        if (k.sym == input::Sym::None && k.ctrl() && k.cp == '\\') return Press::Stop;
        if (k.shift() && (k.sym == input::Sym::PageUp || k.sym == input::Sym::PageDown)) {
            const i32 step = static_cast<i32>(t.rows() > 2 ? t.rows() - 2 : 1);
            cornea::scroll_view(k.sym == input::Sym::PageUp ? step : -step);
            continue;
        }
        *length = key_bytes(k, t.app_cursor_keys(), out);
        if (!*length) continue;
        if (r.typed_count == TYPED) mem::move(r.typed, r.typed + 1, --r.typed_count * sizeof(Typed));
        r.typed[r.typed_count++] = Typed{k, static_cast<u8>(*length)};
        return Press::Bytes;
    }
    return Press::None;
}

void give_back(void* ctx, u32 bytes) {
    RunOut& r = *static_cast<RunOut*>(ctx);
    u32 from = r.typed_count;
    while (from && r.typed[from - 1].bytes <= bytes) bytes -= r.typed[--from].bytes;
    for (; from < r.typed_count; ++from) keep_key(r.typed[from].key);
}

void run_emit(void* ctx, const char* text, u32 length) {
    RunOut* r = static_cast<RunOut*>(ctx);
    r->io->out.bytes(text, length);
    r->io->out.flush();
}

bool run_interrupted(void* ctx) {
    RunOut* r = static_cast<RunOut*>(ctx);
    Shell& sh = *r->sh;
    if (sh.aborted) return true;
    if (sh.interrupt_poll && sh.interrupt_poll(sh.interrupt_ctx)) {
        sh.aborted = true;
        return true;
    }
    return false;
}

enum class Report { Exit, Quiet };

bool looks_runnable(Shell& sh, const char* path) {
    lens::Result<lens::Lens> file = lens::text::grant(sh.cursor, path, lens::Right::Read);
    if (!file.ok()) return false;
    u8 head[8] = {};
    lens::Result<usize> got = lens::read(sh.cursor.domain, file.value(), 0, lens::Bytes(head, sizeof(head)));
    (void)lens::close(sh.cursor.domain, file.value());
    return got.ok() && userland::apps::runnable(head, got.value());
}

bool there(Shell& sh, const char* path) {
    lens::Result<lens::Lens> file = lens::text::grant(sh.cursor, path, lens::Right::Read);
    if (file.ok()) (void)lens::close(sh.cursor.domain, file.value());
    return file.ok();
}

struct Folder {
    Shell& sh;
    lens::Lens lens;
    bool held = false;
    explicit Folder(Shell& s) : sh(s) {}
    ~Folder() { if (held) (void)lens::close(sh.cursor.domain, lens); }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    const char* open(const char* path) {
        u32 cut = 0;
        for (u32 i = 0; path[i]; ++i)
            if (path[i] == '/' || path[i] == ':') cut = i + 1;
        char place[nebula::path::TEXT_MAX];
        if (cut >= sizeof(place)) return nullptr;
        mem::copy(place, path, cut);
        place[cut] = 0;
        lens::Result<lens::Lens> got = lens::text::grant(sh.cursor, cut ? place : ".", lens::Right::Read | lens::Right::Enumerate | lens::Right::Execute | lens::Right::Delegate);
        if (!got.ok()) return nullptr;
        lens = got.value();
        held = true;
        return path + cut;
    }
};

int run_program(Shell& sh, Io& io, const char* name, u32 argc, char** argv, Report how, bool (*show)(const char* what) = nullptr) {
    RunOut ctx{ &sh, &io, nullptr, 0 };
    const char* env[] = { "SHELL=helm", "HOME=/tmp", "TERM=xterm-256color", "COLORTERM=truecolor", "LANG=C.UTF-8" };
    static const char empty[] = "";
    userland::apps::Request request;
    request.name = name;
    Folder folder(sh);
    if (!userland::apps::exists(name) && looks_runnable(sh, name)) {
        const char* leaf = folder.open(name);
        if (!leaf) { print_error(io, "the folder of that program cannot be opened"); return 1; }
        request.name = leaf;
        request.folder_domain = &sh.cursor.domain;
        request.folder = folder.lens;
    }
    const cornea::Metrics screen = cornea::metrics();
    const userland::apps::Terminal terminal{ static_cast<u16>(screen.cols), static_cast<u16>(screen.rows), &next_press, &give_back };
    if (io.out.terminal() && screen.cols && screen.rows) {
        ctx.typed = static_cast<Typed*>(kheap::alloc(sizeof(Typed) * TYPED));
        if (ctx.typed) {
            request.terminal = &terminal;
            request.env_count = 5;
            sh.keep_nothing = true;
        }
    }
    request.args = argv;
    request.arg_count = argc;
    request.env = env;
    if (!request.terminal) request.env_count = 2;
    if (io.has_in) {
        request.input = io.in_size ? reinterpret_cast<const char*>(io.in) : empty;
        request.input_length = static_cast<u32>(io.in_size > ~0u ? ~0u : io.in_size);
    }
    if (sh.cursor.ready && sh.cursor.depth <= lens::MAX_DEPTH) {
        request.work_domain = &sh.cursor.domain;
        request.work = sh.cursor.stack[sh.cursor.depth];
    }
    request.alone = sh.alone;
    request.show = show;
    request.emit = &run_emit;
    request.interrupted = &run_interrupted;
    request.ctx = &ctx;
    userland::apps::Report r = userland::apps::run(request);
    if (request.terminal) {
        if (cornea::terminal().alternate()) io.out.str("\x1b[?1049l");
        io.out.str("\x1b[!p");
        if (cornea::terminal().cursor_col()) io.out.put('\n');
        io.out.flush();
        kheap::free(ctx.typed);
    }
    using userland::apps::Outcome;
    switch (r.outcome) {
        case Outcome::Unavailable: print_error(io, "user programs are not supported on this machine"); return 1;
        case Outcome::BadName: print_error(io, there(sh, name) ? "that is not a program this system can run" : "there is nothing at that path"); return 2;
        case Outcome::NotFound: print_error(io, "no such program here or in ram:/apps"); return 1;
        case Outcome::BadArguments: print_error(io, "too many arguments, or too much text, for a program (at most 1023 arguments and 128 KiB in all)"); return 2;
        case Outcome::InputTooLarge: print_error(io, "a program can be given at most 64 KiB of input"); return 1;
        case Outcome::LaunchFailed:
            io.err.rgb(palette::SAND);
            io.err.str("  could not start it (error ");
            if (r.error < 0) io.err.put('-');
            io.err.num(static_cast<u64>(r.error < 0 ? -r.error : r.error));
            io.err.str(")\n");
            io.err.reset();
            return 1;
        case Outcome::Interrupted: print_error(io, "stopped"); return 130;
        case Outcome::Finished: break;
    }
    if (how == Report::Quiet && r.status == 0) return 0;
    Writer& w = how == Report::Exit ? io.out : io.err;
    w.rgb(palette::MIST);
    w.str("  exit status ");
    if (r.status < 0) {
        w.put('-');
        w.num(static_cast<u64>(-static_cast<i64>(r.status)));
        w.str(" (0x");
        w.hex(static_cast<u32>(r.status), 8);
        w.put(')');
    } else {
        w.num(static_cast<u64>(r.status));
    }
    w.put('\n');
    w.reset();
    return r.status == 0 ? 0 : 1;
}

int cmd_run(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc < 2) return usage(io, "usage: run name [arguments...]   (a program in ram:/apps, or a path to one; Ctrl+C asks it to stop, Ctrl+\\ stops it)");
    return run_program(sh, io, argv[1], argc - 2, argv + 2, Report::Exit);
}

void note_down(void* ctx, const char* text, u32 n) {
    Visit& v = *static_cast<Visit*>(ctx);
    u32 at = static_cast<u32>(cstr::length(v.note));
    for (u32 i = 0; i < n && at + 1 < sizeof(v.note); ++i)
        if (text[i] != '\n' && (at || text[i] != ' ')) v.note[at++] = text[i];
    v.note[at] = 0;
}

int cmd_alone(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc < 2) return usage(io, "usage: alone name [arguments...]");
    sh.alone = true;
    const int status = run_program(sh, io, argv[1], argc - 2, argv + 2, Report::Quiet);
    sh.alone = false;
    return status;
}

int cmd_program(Shell& sh, Io& io, u32 argc, char** argv) { return run_program(sh, io, argv[0], argc - 1, argv + 1, Report::Quiet); }

const Command PROGRAM_COMMAND = { "program", "name [arguments...]", "run a program from ram:/apps, or from any folder by its path, by typing its name", &cmd_program };

const Command* resolve_program(Shell& sh, const char* name) { return userland::apps::exists(name) || looks_runnable(sh, name) ? &PROGRAM_COMMAND : nullptr; }

constexpr Command COMMANDS[] = {
    {"about", "about", "the info panel again", &cmd_about},
    {"orbit", "orbit", "the Satellites known to Orbital, as rows", &cmd_orbit},
    {"suns", "suns", "per-Sun scheduler state, as rows", &cmd_suns},
    {"memory", "memory", "Universe, kernel heap and ram realm usage, as rows", &cmd_memory},
    {"log", "log [bytes]", "tail of the kernel log", &cmd_log},
    {"console", "console", "the console lens this shell holds: rights and readiness", &cmd_console},
    {"feel", "feel", "show what keyboards, mice and touchpads report, Esc leaves", &cmd_feel},
    {"usb", "usb", "xHCI controllers, devices and drives", &cmd_usb},
    {"storage", "storage [init erase <MiB>]", "the storage device and volume; in usb mode, format the window", &cmd_storage},
    {"comet", "comet [recall | afresh]", "the network: who talks to whom; `recall` ends every conversation, `afresh` starts the network anew when it is stuck", &cmd_comet},
    {"alone", "alone name [arguments...]", "run a program that cannot reach any other computer", &cmd_alone},
    {"restart", "restart", "flush the disk and restart", &cmd_restart},
    {"run", "run name [arguments...]", "run a program and show its exit status; its name on its own runs it too, without the status line", &cmd_run},
    {"sunset", "sunset", "flush the disk and power off where the platform allows it", &cmd_sunset},
};

constexpr Table TABLE{"system", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void register_sys_commands() {
    register_table(&TABLE);
    set_program_resolver(&resolve_program);
}

Visit visit(Shell& sh, const char* folder, const char* program, u32 argc, char** argv, bool (*show)(const char* what)) {
    Visit v{};
    const nebula::Status st = lens::text::change_location(sh.cursor, folder);
    if (st != nebula::Status::Ok) {
        Writer(Sink{&note_down, &v}, false, false).str(nebula::status_text(st));
        v.status = 1;
        return v;
    }
    const u32 before = cornea::terminal().alternates();
    sh.aborted = false;
    {
        Writer out(sh.terminal, true, true);
        Writer err(Sink{&note_down, &v}, false, false);
        Io io{ out, err, nullptr, 0, false, nullptr, nullptr, nullptr, 0 };
        v.status = run_program(sh, io, program, argc, argv, Report::Quiet, show);
    }
    v.drew = cornea::terminal().alternates() != before;
    if (cstr::find(v.note, "exit status")) v.note[0] = 0;
    return v;
}

}
