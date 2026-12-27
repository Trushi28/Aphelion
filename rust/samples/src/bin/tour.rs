#![no_std]
#![no_main]

extern crate alloc;

use alloc::collections::BTreeMap;
use alloc::string::ToString;
use alloc::sync::Arc;
use alloc::vec::Vec;
use aphelion::process::{Ending, Launch, Out};
use aphelion::sync::Mutex;
use aphelion::{Error, Start, io, println, thread, time};
use core::time::Duration;

aphelion::main!(run);

fn run(start: Start) -> aphelion::Result<i64> {
    if start.args.get(1).is_some_and(|a| a == "child") {
        let heard = start.input.ok_or(Error::Invalid)?.read_to_end()?;
        aphelion::print!("{} {} {}", heard.len(), start.args.len(), start.args[2].len());
        let promised = start.args.get(3).is_some_and(|a| a == "loud");
        return Ok(if start.sound.is_some() == promised { 7 } else { 8 });
    }

    let mut words = BTreeMap::new();
    for word in "one two three two one two".split(' ') {
        *words.entry(word).or_insert(0) += 1;
    }
    println!("words {words:?}");

    let total = Arc::new(Mutex::new(0u64));
    let mut threads = Vec::new();
    for part in 0..4u64 {
        let total = total.clone();
        threads.push(thread::spawn(move || {
            for i in 0..1000 {
                *total.lock() += part * i % 7;
            }
            alloc::vec![part as u8; 40_000 + part as usize].len()
        })?);
    }
    let mut sizes = Vec::new();
    for t in threads {
        sizes.push(t.join()?);
    }
    println!("threads {} {sizes:?}", *total.lock());

    let before = time::since_start();
    time::sleep(Duration::from_millis(20));
    let slept = time::since_start() - before;
    println!("slept {}", slept >= Duration::from_millis(20) && slept < Duration::from_secs(5));

    let work = start.work.as_ref().ok_or(Error::Invalid)?;
    let page = work.write("rust.txt")?;
    page.resize(0)?;
    page.append("café ₹\n".as_bytes())?;
    page.append(b"second\n")?;
    drop(page);
    work.rename("rust.txt", "crate.txt", true)?;
    println!("file {:?}", work.read("crate.txt")?.read_text()?);
    println!("missing {}", work.read("rust.txt").unwrap_err());
    println!("listed {}", work.list()?.iter().any(|e| e.name == "crate.txt" && e.size == 17));
    work.remove("crate.txt")?;

    let long = "x".to_string().repeat(9000);
    let program = start.home.as_ref().ok_or(Error::Invalid)?.program(start.args[0].as_str())?;
    let (hear, tell) = io::pipe(4096)?;
    let (answer, out) = io::pipe(4096)?;
    let mut launch = Launch::new(&program, "tour").arg("child").arg(&long).arg(if start.sound.is_some() { "loud" } else { "silent" }).input(hear).out(Out::Stream(out));
    if let Some(speaker) = &start.sound {
        launch = launch.sound(speaker);
    }
    let child = launch.start()?;
    tell.write_all(&alloc::vec![b'.'; 20_000])?;
    drop(tell);
    let said = answer.read_to_end()?;
    println!("child {} {:?}", core::str::from_utf8(&said).map_err(|_| Error::NotText)?, child.wait()? == Ending::Status(7));
    let (hear, tell) = io::pipe(4096)?;
    let (answer, out) = io::pipe(4096)?;
    drop(Launch::new(&program, "tour").arg("child").arg("x").arg("silent").input(hear).out(Out::Stream(out)).on_its_own().start()?);
    time::sleep(Duration::from_millis(50));
    let heard = tell.write_all(b"12345");
    drop(tell);
    println!("orphan {} {}", heard.is_ok(), core::str::from_utf8(&answer.read_to_end()?).map_err(|_| Error::NotText)?);
    Ok(0)
}
