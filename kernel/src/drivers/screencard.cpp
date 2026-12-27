#include <cosmos/screencard.hpp>
#include <cosmos/apic.hpp>
#include <cosmos/clock.hpp>
#include <cosmos/dma.hpp>
#include <cosmos/idt.hpp>
#include <cosmos/orbital.hpp>
#include <cosmos/serial.hpp>
#include <cosmos/virtio.hpp>

namespace screencard {

namespace {

using namespace virtio;

constexpr u16 GRAPHICS = 0x1050;
constexpr u8 CLASS_DISPLAY = 0x03;
constexpr u8 SUBCLASS_VGA = 0x00;
constexpr u32 PAGE = 4096;
constexpr u32 PIXEL = 4;
constexpr u32 SLOT_BYTES = 512;
constexpr u32 REQUEST_BYTES = 64;
constexpr u32 MOST_SLOTS = 32;
constexpr u32 MOST_RUNS = 16384;
constexpr u32 LEAST_WIDTH = 800;
constexpr u32 LEAST_HEIGHT = 600;
constexpr u32 PATIENCE_MS = 2000;
constexpr u32 LOOK_MS = 10;
constexpr u32 FIRST_PICTURE = 1;
constexpr u32 EITHER_PICTURE = 3;
constexpr u32 DISPLAY_CHANGED = 1;
constexpr u32 CALM_MS = 250;
constexpr u32 COLOURS_BGRX = 2;
constexpr u32 PANIC_SPINS = 1000000;

enum Ask : u32 { DISPLAYS = 0x100, CREATE = 0x101, FORGET = 0x102, SCANOUT = 0x103, FLUSH = 0x104, TRANSFER = 0x105, ATTACH = 0x106 };
enum Answer : u32 { FINE = 0x1100, DISPLAYS_ARE = 0x1101 };

struct PACKED Head { u32 kind, flags; u64 fence; u32 context, ring; };
struct PACKED Rect { u32 x, y, width, height; };
struct PACKED Display { Rect rect; u32 on, flags; };
struct PACKED Displays { Head head; Display one[16]; };
struct PACKED Create { Head head; u32 picture, colours, width, height; };
struct PACKED Scanout { Head head; Rect rect; u32 display, picture; };
struct PACKED Flush { Head head; Rect rect; u32 picture, zero; };
struct PACKED Transfer { Head head; Rect rect; u64 offset; u32 picture, zero; };
struct PACKED Attach { Head head; u32 picture, runs; };
struct PACKED Forget { Head head; u32 picture, zero; };
struct PACKED Run { u64 address; u32 bytes, zero; };
static_assert(sizeof(Head) == 24 && sizeof(Transfer) == 56 && sizeof(Transfer) <= REQUEST_BYTES);
static_assert(sizeof(Displays) == 408 && sizeof(Displays) <= SLOT_BYTES - REQUEST_BYTES);

Parts g_parts;
orbital::WaitQueue g_wait;
dma::Buffer g_rings;
dma::Buffer g_slots;
volatile Descriptor* g_descriptors = nullptr;
volatile Available* g_available = nullptr;
volatile Used* g_used = nullptr;
volatile u16* g_bell = nullptr;
bool g_found = false;
bool g_messages = false;
bool g_awake = false;
bool g_lit = false;
bool g_panicked = false;
u32 g_picture = FIRST_PICTURE;
u32 g_old_picture = 0;
u64 g_changed_at = 0;
u32 g_width = 0;
u32 g_height = 0;
u16 g_most = 0;
u16 g_waiting = 0;
u16 g_offered = 0;

void isr(idt::Frame*) {
    apic::eoi();
    g_wait.wake_all();
}

bool panicked() { return __atomic_load_n(&g_panicked, __ATOMIC_ACQUIRE); }

u8* slot(u32 i) { return static_cast<u8*>(g_slots.virt) + i * SLOT_BYTES; }

bool give_up(const char* why) {
    if (panicked()) return false;
    (void)reset(g_parts.common);
    g_awake = g_lit = g_found = false;
    serial::printf("[glass] graphics card: %s; the plain framebuffer is used from now on\n", why);
    return false;
}

bool all_answered(void*) { return g_used->index == g_offered; }

bool finish(u32 answer = FINE) {
    if (!g_waiting) return true;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    *g_bell = 0;
    for (u32 waited = 0; !g_wait.wait_until_for(&all_answered, nullptr, LOOK_MS); waited += LOOK_MS)
        if (waited >= PATIENCE_MS || panicked()) return give_up("it stopped answering");
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    const u32 count = g_waiting;
    g_waiting = 0;
    for (u32 i = 0; i < count; ++i) {
        const u32 kind = reinterpret_cast<const volatile Head*>(slot(i) + REQUEST_BYTES)->kind;
        if (kind != answer) return give_up("it refused a picture");
    }
    return true;
}

bool offer(u64 address, u32 bytes) {
    const u16 at = static_cast<u16>(g_waiting * 2);
    memset(slot(g_waiting) + REQUEST_BYTES, 0, sizeof(Head));
    g_descriptors[at].address = address;
    g_descriptors[at].length = bytes;
    g_descriptors[at].flags = NEXT;
    g_descriptors[at].next = static_cast<u16>(at + 1);
    g_descriptors[at + 1].address = g_slots.phys + g_waiting * SLOT_BYTES + REQUEST_BYTES;
    g_descriptors[at + 1].length = SLOT_BYTES - REQUEST_BYTES;
    g_descriptors[at + 1].flags = WRITE;
    g_descriptors[at + 1].next = 0;
    g_available->ring[g_offered % g_most] = at;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    g_available->index = ++g_offered;
    ++g_waiting;
    return true;
}

template <typename Request>
bool ask(const Request& r) {
    static_assert(sizeof(Request) <= REQUEST_BYTES);
    if (g_waiting * 2u + 2 > g_most || g_waiting == MOST_SLOTS)
        if (!finish()) return false;
    memcpy(slot(g_waiting), &r, sizeof(r));
    return offer(g_slots.phys + g_waiting * SLOT_BYTES, sizeof(r));
}

constexpr Head head(u32 kind) { return Head{ kind, 0, 0, 0, 0 }; }

bool set_up_queue() {
    volatile Common* c = g_parts.common;
    c->queue_select = 0;
    g_most = c->queue_size < ENTRIES ? c->queue_size : static_cast<u16>(ENTRIES);
    if (g_most < 2 || (g_most & (g_most - 1))) return false;
    memset(g_rings.virt, 0, 3 * PAGE);
    g_waiting = g_offered = 0;
    c->queue_size = g_most;
    c->queue_desc = g_rings.phys;
    c->queue_driver = g_rings.phys + PAGE;
    c->queue_device = g_rings.phys + 2 * PAGE;
    if (g_messages) {
        c->msix_config = NO_VECTOR;
        c->queue_msix_vector = 0;
        if (c->queue_msix_vector == NO_VECTOR) return false;
    } else {
        g_available->flags = NO_INTERRUPT;
    }
    g_bell = reinterpret_cast<volatile u16*>(g_parts.notify + static_cast<u64>(c->queue_notify_off) * g_parts.multiplier);
    c->queue_enable = 1;
    return true;
}

bool fits(u32 width, u32 height) {
    return width >= LEAST_WIDTH && height >= LEAST_HEIGHT && width <= glass::MOST_SIDE && height <= glass::MOST_SIDE &&
           static_cast<u64>(width) * height * PIXEL <= static_cast<u64>(memobj::MAX_PAGES) * PAGE;
}

bool measure(u32* width, u32* height) {
    if (!ask(head(DISPLAYS)) || !finish(DISPLAYS_ARE)) return false;
    Displays d;
    memcpy(&d, slot(0) + REQUEST_BYTES, sizeof(d));
    const Rect& r = d.one[0].rect;
    if (!d.one[0].on || !fits(r.width, r.height)) return true;
    *width = r.width;
    *height = r.height;
    return true;
}

volatile u32* events() { return reinterpret_cast<volatile u32*>(g_parts.facts); }

u32 runs_of(const memobj::Object& sheet, Run* out) {
    u32 n = 0;
    u64 end = 0;
    for (u32 i = 0; i < sheet.pages; ++i) {
        const u64 at = memobj::frame(&sheet, i);
        if (n && at == end) {
            if (out) out[n - 1].bytes += PAGE;
        } else {
            if (out) out[n] = Run{ at, PAGE, 0 };
            ++n;
        }
        end = at + PAGE;
    }
    return n;
}

}

bool find(u64 hhdm) {
    struct Found { pci::Address at; bool any; } found{};
    pci::scan([](const pci::Device& d, void* ctx) {
        Found* f = static_cast<Found*>(ctx);
        if (!f->any && d.vendor_id == VENDOR && d.device_id == GRAPHICS && d.class_code == CLASS_DISPLAY && d.subclass == SUBCLASS_VGA) *f = Found{ d.addr, true };
    }, &found);
    if (!found.any) return false;
    if (const char* why = virtio::find(found.at, hhdm, &g_parts)) {
        serial::printf("[glass] graphics card: %s\n", why);
        return false;
    }
    g_rings = dma::alloc(3 * PAGE);
    g_slots = dma::alloc(MOST_SLOTS * SLOT_BYTES);
    if (!g_rings.ok() || !g_slots.ok()) return false;
    u8* rings = static_cast<u8*>(g_rings.virt);
    g_descriptors = reinterpret_cast<volatile Descriptor*>(rings);
    g_available = reinterpret_cast<volatile Available*>(rings + PAGE);
    g_used = reinterpret_cast<volatile Used*>(rings + 2 * PAGE);
    idt::set_handler(idt::VEC_SCREEN, &isr);
    g_messages = pci::send_messages(found.at, hhdm, idt::VEC_SCREEN) == pci::Message::MsiX;
    g_found = true;
    serial::printf("[glass] virtio graphics card, %s\n", g_messages ? "MSI-X" : "polled");
    return true;
}

bool present() { return g_found; }

bool start(u32* width, u32* height) {
    if (!g_found || panicked()) return false;
    u32 got = 0;
    if (const char* why = agree(g_parts.common, 0, &got)) return give_up(why);
    if (!set_up_queue()) return give_up("its queue could not be set up");
    g_parts.common->device_status = ACKNOWLEDGE | DRIVER | FEATURES_OK | DRIVER_OK;
    g_awake = true;
    g_lit = false;
    g_picture = FIRST_PICTURE;
    g_old_picture = 0;
    g_changed_at = 0;
    events()[1] = DISPLAY_CHANGED;
    return measure(width, height);
}

bool wants(u32* width, u32* height) {
    if (!g_awake || panicked() || g_old_picture) return false;
    const u64 now = clock::uptime_ms();
    if (events()[0] & DISPLAY_CHANGED) {
        events()[1] = DISPLAY_CHANGED;
        g_changed_at = now ? now : 1;
        return false;
    }
    if (!g_changed_at || now - g_changed_at < CALM_MS) return false;
    g_changed_at = 0;
    u32 w = g_width, h = g_height;
    if (!measure(&w, &h) || (w == g_width && h == g_height)) return false;
    *width = w;
    *height = h;
    return true;
}

bool hold(const memobj::Object& sheet, u32 width, u32 height) {
    if (!g_awake || static_cast<u64>(width) * height * PIXEL > static_cast<u64>(sheet.pages) * PAGE) return false;
    const u32 runs = runs_of(sheet, nullptr);
    if (runs > MOST_RUNS) return give_up("the picture lies in too many pieces");
    const u32 bytes = static_cast<u32>(sizeof(Attach) + runs * sizeof(Run));
    dma::Buffer list = dma::alloc(bytes);
    if (!list.ok()) return give_up("out of memory");
    const Attach attach{ head(ATTACH), g_picture, runs };
    memcpy(list.virt, &attach, sizeof(attach));
    (void)runs_of(sheet, reinterpret_cast<Run*>(static_cast<u8*>(list.virt) + sizeof(attach)));
    const bool ok = ask(Create{ head(CREATE), g_picture, COLOURS_BGRX, width, height }) && finish() && offer(list.phys, bytes) && finish();
    if (!panicked()) dma::release(list);
    g_width = width;
    g_height = height;
    return ok;
}

bool swap(const memobj::Object& sheet, u32 width, u32 height) {
    if (!g_awake || g_old_picture) return false;
    if (g_lit) g_old_picture = g_picture;
    g_picture ^= g_lit ? EITHER_PICTURE : 0;
    if (!g_lit && !(ask(Forget{ head(FORGET), g_picture, 0 }) && finish())) return false;
    g_lit = false;
    return hold(sheet, width, height);
}

bool draw(const glass::Area* areas, u32 count) {
    if (!g_awake || panicked()) return false;
    const glass::Area whole{ 0, 0, static_cast<u16>(g_width), static_cast<u16>(g_height) };
    const bool first = !g_lit;
    if (first) {
        areas = &whole;
        count = 1;
    }
    const auto rect = [](const glass::Area& a) { return Rect{ a.x, a.y, a.width, a.height }; };
    for (u32 i = 0; i < count; ++i)
        if (!ask(Transfer{ head(TRANSFER), rect(areas[i]), (static_cast<u64>(areas[i].y) * g_width + areas[i].x) * PIXEL, g_picture, 0 })) return false;
    if (first && !ask(Scanout{ head(SCANOUT), rect(whole), 0, g_picture })) return false;
    for (u32 i = 0; i < count; ++i)
        if (!ask(Flush{ head(FLUSH), rect(areas[i]), g_picture, 0 })) return false;
    g_lit = true;
    if (g_old_picture && !(finish() && ask(Forget{ head(FORGET), g_old_picture, 0 }))) return false;
    g_old_picture = 0;
    return finish();
}

void stop() {
    if (!g_awake || panicked()) return;
    g_awake = g_lit = false;
    g_waiting = 0;
    if (!reset(g_parts.common)) (void)give_up("it did not reset");
}

void enter_panic() {
    if (__atomic_exchange_n(&g_panicked, true, __ATOMIC_ACQ_REL) || !g_awake) return;
    g_parts.common->device_status = 0;
    for (u32 i = 0; i < PANIC_SPINS && g_parts.common->device_status != 0; ++i) asm volatile("pause");
}

}
