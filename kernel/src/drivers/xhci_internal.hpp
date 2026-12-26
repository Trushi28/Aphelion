#pragma once
#include <cosmos/xhci.hpp>
#include <cosmos/orbital.hpp>

namespace xhci {

struct Trb {
    u64 param;
    u32 status;
    u32 control;
};
static_assert(sizeof(Trb) == 16, "a TRB is 16 bytes");

constexpr u32 TRB_NORMAL = 1;
constexpr u32 TRB_ENABLE_SLOT = 9;
constexpr u32 TRB_DISABLE_SLOT = 10;
constexpr u32 TRB_ADDRESS_DEVICE = 11;
constexpr u32 TRB_CONFIGURE_ENDPOINT = 12;
constexpr u32 TRB_EVALUATE_CONTEXT = 13;

constexpr u32 CC_SUCCESS = 1;
constexpr u32 CC_SHORT_PACKET = 13;
constexpr u32 CC_STOPPED = 26;
constexpr u32 CC_STOPPED_LENGTH = 27;
constexpr u32 CC_STOPPED_SHORT = 28;
constexpr bool was_stopped(u32 code) { return code == CC_STOPPED || code == CC_STOPPED_LENGTH || code == CC_STOPPED_SHORT; }

constexpr u32 CTRL_ISP = 1u << 2;
constexpr u32 CTRL_IOC = 1u << 5;

constexpr u32 PORT_REGS = 0x400;
constexpr u32 PORT_CCS = 1u << 0;
constexpr u32 PORT_PED = 1u << 1;
constexpr u32 PORT_PR = 1u << 4;
constexpr u32 PORT_PP = 1u << 9;
constexpr u32 PORT_CSC = 1u << 17;
constexpr u32 PORT_WRC = 1u << 19;
constexpr u32 PORT_PRC = 1u << 21;
constexpr u32 PORT_WPR = 1u << 31;
constexpr u32 PORT_CHANGE_MASK = 0xFEu << 16;

struct Awaited {
    bool active = false;
    bool done = false;
    u32 slot = 0;
    u32 dci = 0;
    u64 final_phys = 0;
    u64 data_phys = 0;
    u32 code = 0;
    u32 residual = 0;
};

struct Controller {
    bool used = false;
    bool signals = false;
    volatile u8* cap = nullptr;
    volatile u8* op = nullptr;
    volatile u8* rt = nullptr;
    volatile u32* doorbells = nullptr;
    u32 hcsparams1 = 0;
    u32 hcsparams2 = 0;
    u32 hccparams1 = 0;
    u32 slots = 0;
    u32 ports = 0;
    u32 context_size = 32;
    u8 usb3_ports[256] = {};
    u8 slot_types[256] = {};
    u64 port_due[256] = {};
    bool port_settling[256] = {};
    dma::Buffer dcbaa;
    dma::Buffer scratch_array;
    dma::Buffer scratch_pages;
    Ring commands;
    dma::Buffer events;
    dma::Buffer erst;
    u32 event_dequeue = 0;
    u8 event_cycle = 1;
    Awaited command;
    Awaited transfer;
};

extern Controller g_ctrl[MAX_CONTROLLERS];
extern u32 g_ctrl_count;
extern orbital::Mutex g_io;

u64 now_ms();
void pause_ms(u32 ms);
void clock_moved_to_thread();

u32 rd32(volatile u8* base, u32 off);
void wr32(volatile u8* base, u32 off, u32 v);
u32 portsc_neutral(u32 v);

bool ring_init(Ring& r);
void ring_free(Ring& r);
u64 ring_push(Ring& r, u64 param, u32 status, u32 control);

void drain(Controller& c);
bool failed(Controller& c);
bool command(Controller& c, u64 param, u32 status, u32 control, u32* code, u32* slot_out, u32 timeout_ms = 2000);
u32* ctx_dword(Controller& c, void* base, u32 index);
bool reset_endpoint(Controller& c, Device& d, Ring& ring, u32 dci);
Result request(Controller& c, Device& d, u8 type, u8 code, u16 value, u16 index, u16 length, u32* actual = nullptr);

void wait_for_signal(u64 ms);

void pipe_event(Controller& c, u32 slot, u32 dci, u64 trb, u32 code, u32 residual);
bool pipe_owns(const Controller& c, u32 slot, u32 dci);
void tree_reset(bool claim_storage);

}
