#include <cosmos/hda.hpp>
#include <cosmos/hdacodec.hpp>
#include <cosmos/apic.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/cpu.hpp>
#include <cosmos/dma.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/pci.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/timesrc.hpp>
#include <cosmos/vmm.hpp>

namespace hda {

namespace {

constexpr u8 CLASS_MULTIMEDIA = 0x04;
constexpr u8 SUBCLASS_HDA = 0x03;
constexpr u8 CAP_ID_MSI = 0x05;
constexpr u32 MAP_BYTES = 0x4000;
constexpr u32 MOST_CONTROLLERS = 4;

constexpr u32 GCAP = 0x00;
constexpr u32 GCTL = 0x08;
constexpr u32 STATESTS = 0x0E;
constexpr u32 INTCTL = 0x20;
constexpr u32 INTSTS = 0x24;
constexpr u32 CORBLBASE = 0x40;
constexpr u32 CORBWP = 0x48;
constexpr u32 CORBRP = 0x4A;
constexpr u32 CORBCTL = 0x4C;
constexpr u32 CORBSIZE = 0x4E;
constexpr u32 RIRBLBASE = 0x50;
constexpr u32 RIRBWP = 0x58;
constexpr u32 RINTCNT = 0x5A;
constexpr u32 RIRBCTL = 0x5C;
constexpr u32 RIRBSTS = 0x5D;
constexpr u32 RIRBSIZE = 0x5E;
constexpr u32 STREAMS = 0x80;
constexpr u32 STREAM_STRIDE = 0x20;

constexpr u32 SD_CTL = 0x00;
constexpr u32 SD_STS = 0x03;
constexpr u32 SD_LPIB = 0x04;
constexpr u32 SD_CBL = 0x08;
constexpr u32 SD_LVI = 0x0C;
constexpr u32 SD_FMT = 0x12;
constexpr u32 SD_BDPL = 0x18;
constexpr u32 SD_BDPU = 0x1C;

constexpr u32 CTL_RESET = 1u << 0;
constexpr u32 CTL_RUN = 1u << 1;
constexpr u32 CTL_INTERRUPTS = 7u << 2;
constexpr u8 STS_ALL = 0x1C;
constexpr u8 STS_FAULTS = 0x18;
constexpr u32 INT_GLOBAL = 1u << 31;

constexpr u32 COMMAND_TIMEOUT_MS = 100;
constexpr u32 BDL_OFFSET = 0x1000;
constexpr u32 RIRB_OFFSET = 0x800;

struct Descriptor {
    u64 address;
    u32 bytes;
    u32 flags;
};

class Deck final : public lens::Stream {
public:
    Side side = Side::Play;
    u32 index = 0;
    u32 number = 0;
    bool usable = false;
    memobj::Object* samples = nullptr;
    codec::Way way[codec::MOST_WAYS] = {};
    u32 ways = 0;

    const char* name() const override { return side == Side::Play ? "speaker" : "microphone"; }
    lens::Result<usize> read(lens::Bytes dst) override;
    lens::Result<usize> write(lens::ConstBytes src) override;
    lens::Readiness ready() override;
    void retain() override { __atomic_add_fetch(&refs_, 1u, __ATOMIC_ACQ_REL); }
    void release() override {
        if (__atomic_sub_fetch(&refs_, 1u, __ATOMIC_ACQ_REL) == 0) run(false);
    }

    bool set_up();
    void run(bool on);
    bool interrupted();

    u32 rings = 0;

private:
    u32 list_place() const { return side == Side::Play ? 0 : PERIODS * sizeof(Descriptor); }
    bool rewind();
    void advance();
    void clear(u32 from, u32 bytes);

    cpu::Spinlock lock_;
    u32 refs_ = 0;
    u32 last_ = 0;
    u32 faults_ = 0;
    u64 played_ = 0;
    u64 told_ = 0;
    bool running_ = false;
};

struct Quiet {
    explicit Quiet(cpu::Spinlock& l) : lock_(l), flags_(cpu::irq_save()) { lock_.lock(); }
    ~Quiet() {
        lock_.unlock();
        cpu::irq_restore(flags_);
    }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;
private:
    cpu::Spinlock& lock_;
    u64 flags_;
};

u64 g_hhdm = 0;
volatile u8* g_regs = nullptr;
pci::Address g_addr{};
dma::Buffer g_rings;
u32 g_corb = 0;
u32 g_rirb = 0;
u32 g_corb_entries = 0;
u32 g_rirb_entries = 0;
u32 g_codec = 0;
u32 g_vendor = 0;
const char* g_status = "no sound device found";
codec::Graph g_graph;
Deck g_play;
Deck g_record;
Deck* const g_decks[] = { &g_play, &g_record };

template <class T>
T get(u32 off) { return *reinterpret_cast<volatile T*>(g_regs + off); }
template <class T>
void put(u32 off, T v) { *reinterpret_cast<volatile T*>(g_regs + off) = v; }

u64 now_us() {
    const u64 khz = timesrc::tsc_khz();
    return cpu::rdtsc() / ((khz ? khz : 2000000) / 1000);
}

void pause_us(u64 us) {
    for (const u64 end = now_us() + us; now_us() < end;) asm volatile("pause");
}

template <class T>
bool settles(u32 off, T mask, T value, u32 timeout_ms) {
    for (const u64 end = now_us() + timeout_ms * 1000ull;;) {
        if ((get<T>(off) & mask) == value) return true;
        if (now_us() >= end) return false;
        asm volatile("pause");
    }
}

u32 stream_base(const Deck& d) { return STREAMS + d.index * STREAM_STRIDE; }

bool command(u32 node, u32 payload, u32* answer) {
    u32* corb = static_cast<u32*>(g_rings.virt);
    volatile u32* rirb = reinterpret_cast<volatile u32*>(static_cast<u8*>(g_rings.virt) + RIRB_OFFSET);
    g_corb = (g_corb + 1) % g_corb_entries;
    corb[g_corb] = g_codec << 28 | node << 20 | payload;
    asm volatile("" ::: "memory");
    put<u16>(CORBWP, static_cast<u16>(g_corb));
    for (const u64 end = now_us() + COMMAND_TIMEOUT_MS * 1000ull;;) {
        while (g_rirb != (get<u16>(RIRBWP) & 0xFFu)) {
            g_rirb = (g_rirb + 1) % g_rirb_entries;
            const u32 value = rirb[g_rirb * 2], from = rirb[g_rirb * 2 + 1];
            put<u8>(RIRBSTS, 5);
            if ((from & 0x10) || (from & 15) != g_codec) continue;
            *answer = value;
            return true;
        }
        if (now_us() >= end) return false;
        asm volatile("pause");
    }
}

bool ask(u32 node, u32 verb, u32 value, u32* out) { return command(node, verb << 8 | value, out); }

bool tell(u32 node, u32 verb, u32 value) {
    u32 ignored = 0;
    return command(node, verb < 0x10 ? verb << 16 | value : verb << 8 | value, &ignored);
}

bool map_region(u64 base) {
    for (u64 off = 0; off < MAP_BYTES; off += 0x1000)
        if (!constellation::map_4k(g_hhdm + base + off, base + off, constellation::WRITABLE | constellation::NO_CACHE | constellation::NO_EXECUTE)) return false;
    return true;
}

void isr(idt::Frame*) {
    apic::eoi();
    bool news = false;
    for (u32 round = 0; round < 8; ++round) {
        const u32 pending = get<u32>(INTSTS) & ~INT_GLOBAL;
        bool any = false;
        for (Deck* d : g_decks)
            if (d->usable && (pending >> d->index & 1)) any = d->interrupted() || any;
        if (!any) break;
        news = true;
    }
    if (news) lens::stream_event();
}

bool enable_interrupts() {
    if (!(pci::read16(g_addr, 0x06) & 0x10)) return false;
    u8 cap = pci::read8(g_addr, 0x34) & 0xFC;
    for (u32 hops = 0; cap && hops < 48 && pci::read8(g_addr, cap) != CAP_ID_MSI; ++hops) cap = pci::read8(g_addr, static_cast<u8>(cap + 1)) & 0xFC;
    if (!cap || pci::read8(g_addr, cap) != CAP_ID_MSI) return false;
    const u16 ctrl = pci::read16(g_addr, static_cast<u8>(cap + 2));
    const bool wide = (ctrl & 0x80) != 0;
    idt::set_handler(idt::VEC_SOUND, &isr);
    pci::write32(g_addr, static_cast<u8>(cap + 4), 0xFEE00000u | (apic::id() << 12));
    if (wide) pci::write32(g_addr, static_cast<u8>(cap + 8), 0);
    pci::write16(g_addr, static_cast<u8>(cap + (wide ? 12 : 8)), idt::VEC_SOUND);
    pci::write16(g_addr, static_cast<u8>(cap + 2), static_cast<u16>((ctrl & ~0x70u) | 1u));
    return true;
}

u32 choose_entries(u32 reg) {
    const u8 can = get<u8>(reg) >> 4;
    const u8 size = can & 4 ? 2 : can & 2 ? 1 : 0;
    put<u8>(reg, static_cast<u8>((get<u8>(reg) & ~3u) | size));
    return size == 2 ? 256 : size == 1 ? 16 : 2;
}

bool start_commands() {
    put<u8>(CORBCTL, 0);
    put<u8>(RIRBCTL, 0);
    if (!settles<u8>(CORBCTL, 2, 0, 10) || !settles<u8>(RIRBCTL, 2, 0, 10)) return false;
    g_corb_entries = choose_entries(CORBSIZE);
    g_rirb_entries = choose_entries(RIRBSIZE);
    put<u32>(CORBLBASE, static_cast<u32>(g_rings.phys));
    put<u32>(CORBLBASE + 4, static_cast<u32>(g_rings.phys >> 32));
    put<u32>(RIRBLBASE, static_cast<u32>(g_rings.phys + RIRB_OFFSET));
    put<u32>(RIRBLBASE + 4, static_cast<u32>((g_rings.phys + RIRB_OFFSET) >> 32));
    put<u16>(CORBWP, 0);
    put<u16>(CORBRP, 0x8000);
    (void)settles<u16>(CORBRP, 0x8000, 0x8000, 1);
    put<u16>(CORBRP, 0);
    if (!settles<u16>(CORBRP, 0x8000, 0, 10)) return false;
    put<u16>(RIRBWP, 0x8000);
    put<u16>(RINTCNT, 1);
    g_corb = g_rirb = 0;
    put<u8>(CORBCTL, 2);
    put<u8>(RIRBCTL, 3);
    return true;
}

bool Deck::rewind() {
    const u32 base = stream_base(*this);
    put<u8>(base + SD_CTL, 0);
    if (!settles<u8>(base + SD_CTL, CTL_RUN, 0, 10)) return false;
    put<u8>(base + SD_CTL, CTL_RESET);
    if (!settles<u8>(base + SD_CTL, CTL_RESET, CTL_RESET, 10)) return false;
    put<u8>(base + SD_CTL, 0);
    if (!settles<u8>(base + SD_CTL, CTL_RESET, 0, 10)) return false;
    const u64 list = g_rings.phys + BDL_OFFSET + list_place();
    put<u32>(base + SD_BDPL, static_cast<u32>(list));
    put<u32>(base + SD_BDPU, static_cast<u32>(list >> 32));
    put<u32>(base + SD_CBL, RING_BYTES);
    put<u16>(base + SD_LVI, PERIODS - 1);
    put<u16>(base + SD_FMT, codec::FORMAT_48000_16_STEREO);
    put<u8>(base + SD_CTL + 2, static_cast<u8>(number << 4));
    put<u8>(base + SD_STS, STS_ALL);
    constexpr u64 ROUND = RING_BYTES / FRAME_BYTES;
    played_ = (played_ + ROUND - 1) / ROUND * ROUND;
    last_ = 0;
    clear(0, RING_BYTES);
    return true;
}

bool Deck::set_up() {
    samples = memobj::create(RING_PAGES);
    if (!samples) return false;
    samples->retain();
    Descriptor* entries = reinterpret_cast<Descriptor*>(static_cast<u8*>(g_rings.virt) + BDL_OFFSET + list_place());
    for (u32 i = 0; i < PERIODS; ++i) entries[i] = Descriptor{ memobj::frame(samples, i * PERIOD_BYTES / 4096) + i * PERIOD_BYTES % 4096, PERIOD_BYTES, 1 };
    return rewind();
}

void Deck::clear(u32 from, u32 bytes) {
    while (bytes) {
        const u32 inside = from % 4096;
        const u32 n = bytes < 4096 - inside ? bytes : 4096 - inside;
        memset(reinterpret_cast<void*>(g_hhdm + memobj::frame(samples, from / 4096) + inside), 0, n);
        from = (from + n) % RING_BYTES;
        bytes -= n;
    }
}

void Deck::advance() {
    const u32 at = get<u32>(stream_base(*this) + SD_LPIB) % RING_BYTES & ~(FRAME_BYTES - 1);
    const u32 moved = (at + RING_BYTES - last_) % RING_BYTES;
    if (side == Side::Play) clear(last_, moved);
    played_ += moved / FRAME_BYTES;
    last_ = at;
}

bool Deck::interrupted() {
    Quiet quiet(lock_);
    const u32 base = stream_base(*this);
    const u8 why = get<u8>(base + SD_STS) & STS_ALL;
    if (!why) return false;
    put<u8>(base + SD_STS, why);
    if (why & STS_FAULTS) ++faults_;
    ++rings;
    if (running_) advance();
    return true;
}

void Deck::run(bool on) {
    Quiet quiet(lock_);
    if (!usable || on == running_) return;
    const u32 base = stream_base(*this);
    if (on) {
        put<u32>(INTCTL, get<u32>(INTCTL) | INT_GLOBAL | 1u << index);
        put<u8>(base + SD_CTL, CTL_INTERRUPTS | CTL_RUN);
    } else {
        advance();
        put<u32>(INTCTL, get<u32>(INTCTL) & ~(1u << index));
        if (!rewind()) {
            usable = false;
            g_status = "the sound device stopped answering";
        }
    }
    running_ = on;
}

lens::Readiness Deck::ready() {
    Quiet quiet(lock_);
    lens::Readiness r = lens::Ready::Writable;
    if (played_ / (PERIOD_BYTES / FRAME_BYTES) != told_ / (PERIOD_BYTES / FRAME_BYTES)) r = r | lens::Ready::Readable;
    return r;
}

lens::Result<usize> Deck::read(lens::Bytes dst) {
    if (dst.size() < sizeof(Position)) return lens::Result<usize>::fail(lens::Status::Unsupported);
    Position p{};
    {
        Quiet quiet(lock_);
        if (running_) advance();
        told_ = played_;
        p = Position{ played_, running_ ? 1u : 0u, faults_ };
    }
    memcpy(dst.data(), &p, sizeof(p));
    return lens::Result<usize>::success(sizeof(p));
}

lens::Result<usize> Deck::write(lens::ConstBytes src) {
    if (src.size() != 1 || src.data()[0] > 1) return lens::Result<usize>::fail(lens::Status::Unsupported);
    run(src.data()[0] == 1);
    return lens::Result<usize>::success(1);
}

struct Found {
    pci::Address at[MOST_CONTROLLERS];
    u32 count;
};

bool refuse(const char* why) {
    g_status = why;
    return false;
}

bool start(pci::Address addr) {
    g_addr = addr;
    pci::write16(addr, 0x04, static_cast<u16>(pci::read16(addr, 0x04) | 0x0406));
    const u64 bar = pci::bar_address(addr, 0);
    if (bar == 0 || (bar & 0xFFF) || !map_region(bar)) return refuse("the sound device's registers could not be mapped");
    g_regs = reinterpret_cast<volatile u8*>(g_hhdm + bar);
    put<u32>(GCTL, get<u32>(GCTL) & ~1u);
    if (!settles<u32>(GCTL, 1, 0, 100)) return refuse("the sound device would not reset");
    pause_us(200);
    put<u32>(GCTL, get<u32>(GCTL) | 1u);
    if (!settles<u32>(GCTL, 1, 1, 100)) return refuse("the sound device would not leave reset");
    pause_us(1000);
    const u16 caps = get<u16>(GCAP);
    const u32 inputs = caps >> 8 & 15, outputs = caps >> 12 & 15;
    if (STREAMS + (inputs + outputs) * STREAM_STRIDE > MAP_BYTES) return refuse("the sound device reports an implausible number of streams");
    const u16 codecs = get<u16>(STATESTS) & 0x7FFF;
    if (!codecs) return refuse("the sound device has no codec attached");
    if (!g_rings.ok()) g_rings = dma::alloc(2 * 4096);
    if (!g_rings.ok()) return refuse("no memory for the sound device");
    if (!(caps & 1) && ((g_rings.phys + g_rings.bytes) >> 32)) return refuse("the sound device cannot reach its memory");
    if (!start_commands()) return refuse("the sound device's command rings would not start");
    for (g_codec = 0; g_codec < 15; ++g_codec) {
        if (!(codecs >> g_codec & 1)) continue;
        if (!codec::explore(&ask, &g_graph)) continue;
        g_play.ways = outputs ? codec::ways_out(g_graph, g_play.way) : 0;
        g_record.ways = inputs && codec::way_in(g_graph, g_record.way) ? 1 : 0;
        if (g_play.ways || g_record.ways) break;
    }
    if (g_codec == 15) return refuse("no codec has a usable speaker or microphone");
    (void)ask(0, codec::ASK_PARAMETER, 0, &g_vendor);
    if (!enable_interrupts()) return refuse("the sound device cannot send message-signalled interrupts");
    g_play.side = Side::Play;
    g_play.index = inputs;
    g_record.side = Side::Record;
    g_record.index = 0;
    u32 number = 1;
    for (Deck* d : g_decks) {
        if (!d->ways) continue;
        d->number = number;
        bool ok = d->set_up();
        for (u32 i = 0; ok && i < d->ways; ++i) ok = codec::prepare(&tell, g_graph, d->way[i], number, codec::FORMAT_48000_16_STEREO);
        for (u32 i = 0; ok && !(caps & 1) && i < RING_PAGES; ++i) ok = (memobj::frame(d->samples, i) >> 32) == 0;
        d->usable = ok;
        ++number;
    }
    if (!g_play.usable && !g_record.usable) return refuse("the sound device's streams would not start");
    g_status = "ready";
    return true;
}

}

bool init(u64 hhdm) {
    g_hhdm = hhdm;
    new (&g_play) Deck();
    new (&g_record) Deck();
    static Found found;
    found.count = 0;
    pci::scan([](const pci::Device& d, void* ctx) {
        Found* f = static_cast<Found*>(ctx);
        if (d.class_code == CLASS_MULTIMEDIA && d.subclass == SUBCLASS_HDA && f->count < MOST_CONTROLLERS) f->at[f->count++] = d.addr;
    }, &found);
    for (u32 i = 0; i < found.count; ++i) {
        if (!start(found.at[i])) {
            serial::printf("[hda] %s\n", g_status);
            continue;
        }
        serial::printf("[hda] codec %x: %s%s%s\n", g_vendor, g_play.usable ? "speaker" : "", g_play.usable && g_record.usable ? " and " : "", g_record.usable ? "microphone" : "");
        return true;
    }
    return false;
}

bool present(Side side) { return side == Side::Play ? g_play.usable : g_record.usable; }
const char* status() { return g_status; }
u32 codec_vendor() { return g_vendor; }

bool selftest() {
    constexpr u64 WANTED = RING_BYTES / FRAME_BYTES * 2;
    constexpr u64 PATIENCE_MS = 10000;
    bool all = true;
    for (u32 round = 0; round < 4; ++round) {
        Deck* d = g_decks[round / 2];
        if (!d->usable) continue;
        const u32 words = 4096 / sizeof(u32);
        const auto fill = [&] {
            for (u32 page = 0; page < RING_PAGES; ++page) {
                u32* p = reinterpret_cast<u32*>(g_hhdm + memobj::frame(d->samples, page));
                for (u32 i = 0; i < words; ++i) p[i] = 0x00010001;
            }
        };
        fill();
        d->retain();
        u8 on = 1, wrong = 2, pair[2] = { 1, 1 };
        Position from{}, at{}, still{};
        u8 room[sizeof(Position)];
        const auto position = [&](Position* out) {
            const bool ok = d->read(lens::Bytes(room, sizeof(room))).ok();
            memcpy(out, room, sizeof(room));
            return ok;
        };
        bool ok = !d->read(lens::Bytes(room, sizeof(room) - 1)).ok() && !d->write(lens::ConstBytes(&wrong, 1)).ok() && !d->write(lens::ConstBytes(pair, 2)).ok();
        ok = position(&from) && !from.running && d->write(lens::ConstBytes(&on, 1)).ok() && ok;
        const u64 started = clock::uptime_ms();
        const u32 rung = __atomic_load_n(&d->rings, __ATOMIC_ACQUIRE);
        bool woke = false;
        orbital::sleep_ms(5);
        u32 wiped = 0;
        const u32* ahead = reinterpret_cast<const u32*>(g_hhdm + memobj::frame(d->samples, RING_PAGES - 1));
        for (u32 i = 0; i < words; ++i) wiped += ahead[i] == 0;
        const bool kept = position(&at) && (wiped == 0 || at.frames - from.frames > RING_BYTES / FRAME_BYTES - words);
        while (position(&at) && (at.frames - from.frames < WANTED || !woke) && clock::uptime_ms() - started < PATIENCE_MS) {
            orbital::sleep_ms(5);
            woke = d->ready().has(lens::Ready::Readable) || woke;
        }
        const u64 took = clock::uptime_ms() - started, moved = at.frames - from.frames;
        const bool pace = moved >= WANTED && moved <= (took + 20) * (RATE / 1000) + RING_BYTES / FRAME_BYTES;
        d->release();
        const u32 rang = __atomic_load_n(&d->rings, __ATOMIC_ACQUIRE) - rung;
        const u64 periods = moved / (PERIOD_BYTES / FRAME_BYTES);
        const bool told = rang >= periods / 4 && rang <= periods + 2;
        ok = position(&at) && !at.running && ok;
        orbital::sleep_ms(30);
        ok = position(&still) && still.frames == at.frames && !d->ready().has(lens::Ready::Readable) && ok;
        fill();
        d->retain();
        ok = d->write(lens::ConstBytes(&on, 1)).ok() && ok;
        orbital::sleep_ms(20);
        d->release();
        bool quiet = true;
        for (u32 page = 0; page < RING_PAGES; ++page) {
            const u32* p = reinterpret_cast<const u32*>(g_hhdm + memobj::frame(d->samples, page));
            for (u32 i = 0; i < words; ++i) quiet = p[i] == 0 && quiet;
        }
        serial::printf("[hda] %s: %lu frames in %lu ms, %u interrupt(s), %u fault(s)%s%s%s%s%s%s\n", d->name(), moved, took, rang, at.faults, told ? "" : ", interrupts WRONG", pace ? "" : ", pace WRONG", woke ? "" : ", never READY", quiet ? "" : ", ring NOT CLEARED", kept ? "" : ", samples LOST at the start", ok ? "" : ", control WRONG");
        all = ok && told && pace && woke && quiet && kept && at.faults == 0 && all;
    }
    return all;
}

lens::Stream* deck(Side side) { return present(side) ? (side == Side::Play ? &g_play : &g_record) : nullptr; }
memobj::Object* ring(Side side) { return present(side) ? (side == Side::Play ? g_play.samples : g_record.samples) : nullptr; }

}
