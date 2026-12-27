#pragma once
#include <cosmos/types.hpp>

namespace bootcfg {

enum class Mode : u8 { Test, Shell };
enum class Storage : u8 { Auto, Off, Usb };
enum class Face : u8 { Halo, Desk, Line };
enum class TimerPref : u8 { Auto, Hpet, Pm, Pit };

struct Config {
    Mode mode = Mode::Test;
    Storage storage = Storage::Auto;
    TimerPref timer = TimerPref::Auto;
    Face face = Face::Halo;
    bool usb = true;
    u64 sysfuzz_seed = 0;
    u32 rejected = 0;
};

Config parse(const char* cmdline);

void set(const Config& c);
const Config& get();

const char* name(Mode m);
const char* name(Storage s);
const char* name(TimerPref t);
const char* name(Face f);

}
