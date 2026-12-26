#pragma once
#include <cosmos/pci.hpp>
#include <cosmos/types.hpp>

namespace virtio {

constexpr u16 VENDOR = 0x1AF4;
constexpr u8 ACKNOWLEDGE = 1;
constexpr u8 DRIVER = 2;
constexpr u8 DRIVER_OK = 4;
constexpr u8 FEATURES_OK = 8;
constexpr u8 FAILED = 128;
constexpr u16 NEXT = 1;
constexpr u16 WRITE = 2;
constexpr u16 NO_INTERRUPT = 1;
constexpr u16 NO_VECTOR = 0xFFFF;
constexpr u32 ENTRIES = 256;

struct PACKED Common {
    u32 device_feature_select, device_feature, driver_feature_select, driver_feature;
    u16 msix_config, num_queues;
    u8 device_status, config_generation;
    u16 queue_select, queue_size, queue_msix_vector, queue_enable, queue_notify_off;
    u64 queue_desc, queue_driver, queue_device;
};
struct PACKED Descriptor { u64 address; u32 length; u16 flags, next; };
struct PACKED Available { u16 flags, index; u16 ring[ENTRIES]; };
struct PACKED UsedOne { u32 id, length; };
struct PACKED Used { u16 flags, index; UsedOne ring[ENTRIES]; };
static_assert(sizeof(Descriptor) * ENTRIES <= 4096 && sizeof(Available) <= 4096 && sizeof(Used) <= 4096);

struct Parts {
    volatile Common* common = nullptr;
    volatile u8* notify = nullptr;
    volatile u8* facts = nullptr;
    u32 multiplier = 0;
};

const char* find(pci::Address a, u64 hhdm, Parts* out);
bool reset(volatile Common* c);
const char* agree(volatile Common* c, u32 wanted, u32* got);

}
