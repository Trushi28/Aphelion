#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use aphelion::{Error, Start, println, time};
use core::time::Duration;

aphelion::main!(run);

fn run(start: Start) -> aphelion::Result<i64> {
    let word = |at: usize| start.args.get(at).map(|s| s.as_str());
    let work = start.work.as_ref().ok_or(Error::Invalid)?;
    let write = |name: &str, text: &str| {
        let page = work.write(name)?;
        page.resize(0)?;
        page.append(text.as_bytes())
    };
    match (word(1), word(2)) {
        (Some("write"), Some(name)) => {
            println!("writing {name}");
            write(name, &format!("written {} ms after the start\n", time::since_start().as_millis()))?;
            Ok(0)
        }
        (Some("stay"), name) => {
            if let Some(name) = name {
                write(name, "ready\n")?;
            }
            println!("staying");
            loop {
                time::sleep(Duration::from_secs(1));
            }
        }
        (Some("panic"), _) => panic!("on purpose"),
        _ => Err(Error::Invalid),
    }
}
