#![no_std]
#![no_main]

extern crate alloc;

mod drawn;
mod plain;

use alloc::string::String;
use aphelion::Start;
use aphelion::comet::Comet;
use halo::mind::Net;

aphelion::main!(run);

/// How this computer is connected, asked anew each time.
fn network(comet: Option<&Comet>) -> Net {
    let Some(comet) = comet else { return Net::NoCard };
    match comet.state() {
        Err(_) => Net::Unknown,
        Ok(s) if !s.card => Net::NoCard,
        Ok(s) if !s.cable => Net::CableOut,
        Ok(s) => s.address.map_or(Net::Asking, |([a, b, c, d], _)| Net::Online(alloc::format!("{a}.{b}.{c}.{d}"))),
    }
}

fn run(start: Start) -> Result<(), String> {
    if start.keys.is_some() { plain::run(start) } else { drawn::run(start) }
}
