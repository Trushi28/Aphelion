#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use aphelion::comet::{Place, Why};
use aphelion::{Start, println};

aphelion::main!(run);

fn run(start: Start) -> Result<(), String> {
    let whom = start.args.get(1).ok_or("knock where? tell me the name of a place")?;
    let comet = start.comet.ok_or("this program was not given a way out of this computer")?;
    match comet.knock(whom) {
        Ok((ip, time, _)) => {
            let us = time.as_micros();
            println!("somebody is home at {whom} ({}); the knock came back in {}.{} ms", Place { ip, port: 0 }, us / 1000, us % 1000 / 100);
            Ok(())
        }
        Err(Why::Silent) => Err(format!("nobody answers at {whom}; some places never do")),
        Err(why) => Err(format!("{whom}: {why}")),
    }
}
