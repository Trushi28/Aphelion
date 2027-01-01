#pragma once
#include <cosmos/types.hpp>

namespace keyboard {

enum class Status : u8 { NotStarted, Absent, Unresponsive, Ready };

Status init(u8 vector);
Status status();
const char* status_name(Status s);
bool has_mouse();
const char* mouse_name();

void set_irq_routed(bool routed);
bool irq_routed();

void poll();
/// Looks at the keyboard by itself, for machines on which its interrupt never arrives.
bool spawn();

u64 irq_count();
u64 polled_bytes();
u8 config_byte();

}
