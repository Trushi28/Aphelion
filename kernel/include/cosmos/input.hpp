#pragma once
#include <cosmos/types.hpp>
#include <cosmos/hid.hpp>
#include <cosmos/keymap.hpp>
#include <cosmos/senseabi.hpp>
#include <cosmos/usbkeys.hpp>

namespace input {

void init();
bool ready();
void set_wake_hook(void (*hook)());
void set_rescue(bool (*hook)());

bool push(const Key& key);
void feed_scancode(u8 byte);
void feed_change(const hid::Change& change, u8 source);
void press(usbkeys::Board& board, u8 usage, bool down, u8 source);
void press_again(usbkeys::Board& board, u8 source);
u16 take_media();
void feed_serial(u8 byte, u64 arrived_ns);

bool try_read(Key& out);
void read(Key& out);
bool read_for(Key& out, u64 timeout_ms);

u32 pending();
u64 dropped();
u64 total();

void pump();
void flush();

bool take_senses(bool with_line = true);
void leave_senses();
bool senses_taken();
u32 senses_waiting();
bool next_sense(senseabi::Sense& out);
bool sense_for(senseabi::Sense& out, u64 timeout_ms);

bool selftest();

}
