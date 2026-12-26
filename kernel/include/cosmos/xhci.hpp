#pragma once
#include <cosmos/types.hpp>
#include <cosmos/dma.hpp>
#include <cosmos/usbproto.hpp>

namespace xhci {

constexpr u32 MAX_CONTROLLERS = 2;
constexpr u32 MAX_DEVICES = 32;
constexpr u32 MAX_STORAGE = 4;
constexpr u32 NAME_BYTES = 40;
constexpr u32 PATH_BYTES = 24;
constexpr u32 PIPE_TRANSFERS = 4;
constexpr u32 PIPE_BYTES = 1024;
constexpr u32 MOST_PIPES = 4;

enum class Speed : u8 { Unknown = 0, Full = 1, Low = 2, High = 3, Super = 4, SuperPlus = 5 };

enum class Result : u8 { Ok, Stall, Timeout, Error, Disconnected };

enum class Kind : u8 { Other, Hub, Keyboard, Pointer, Remote, Storage };

struct Ring {
    dma::Buffer mem;
    u32 enqueue = 0;
    u8 cycle = 1;
};

struct Place {
    u8 controller = 0;
    u8 root_port = 0;
    i8 parent = -1;
    u8 parent_port = 0;
    u8 hubs = 0;
    u8 tt_slot = 0;
    u8 tt_port = 0;
    u32 route = 0;
    Speed speed = Speed::Unknown;
};

struct Pipe {
    usbproto::Pipe facts{};
    u8 dci = 0;
    u8 next = 0;
    u8 errors = 0;
    bool broken = false;
    i8 face = -1;
    u16 length = 0;
    Ring ring;
    dma::Buffer memory;
    u64 trb[PIPE_TRANSFERS] = {};
    u64 repair_due = 0;
};

struct Device {
    bool in_use = false;
    bool dead = false;
    bool kept = false;
    Kind kind = Kind::Other;
    u8 slot = 0;
    Place place;
    u16 vendor = 0;
    u16 product = 0;
    u8 device_class = 0;
    char name[NAME_BYTES] = {};
    const char* note = "";
    usbproto::MassStorage storage{};
    u8 in_dci = 0;
    u8 out_dci = 0;
    dma::Buffer out_context;
    dma::Buffer in_context;
    dma::Buffer small;
    dma::Buffer bounce;
    Ring ep0;
    Ring bulk_in;
    Ring bulk_out;

    Pipe pipe[MOST_PIPES];
    u32 pipes = 0;

    usbproto::HubFacts hub{};
    u64 port_due[usbproto::MOST_HUB_PORTS + 1] = {};
    bool port_settling[usbproto::MOST_HUB_PORTS + 1] = {};
};

struct Listed {
    char path[PATH_BYTES];
    char name[NAME_BYTES];
    Speed speed;
    u16 vendor;
    u16 product;
    Kind kind;
    const char* note;
};

struct ControllerInfo {
    bool started;
    u16 vendor;
    u16 device;
    u8 bus, slot, function;
    u32 ports;
    u32 slots;
    bool context64;
    bool took_over_from_firmware;
    const char* signals;
    const char* status;
};

struct Word {
    bool bad;
    char text[96];
};

constexpr u32 BOUNCE_BYTES = 65536;
constexpr u32 SMALL_BYTES = 4096;

bool on_this_machine();
bool init(u64 hhdm_offset, bool claim_storage);
void settle();
bool spawn();

u32 controller_count();
const ControllerInfo& controller(u32 index);
u32 list(Listed* out, u32 room);
u32 keyboards();
u32 pointers();
bool take_word(Word* out);
u32 storage_count();
Device* storage_device(u32 index);

Result control(Device& dev, const usbproto::Setup& setup, void* data, u32 length, u32* actual, u32 timeout_ms);
Result bulk_out(Device& dev, const void* data, u32 length, u32 timeout_ms);
Result bulk_in(Device& dev, void* data, u32 length, u32* actual, u32 timeout_ms);
bool clear_halt(Device& dev, bool in);

const char* speed_name(Speed s);

}
