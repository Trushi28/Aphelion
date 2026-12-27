#![no_std]
#![no_main]

extern crate alloc;

mod drawn;
mod plain;

use alloc::string::String;
use aphelion::Start;

aphelion::main!(run);

fn run(start: Start) -> Result<(), String> {
    if start.keys.is_some() { plain::run(start) } else { drawn::run(start) }
}
