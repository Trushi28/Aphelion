#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec;
use alloc::vec::Vec;
use aphelion::comet::{Comet, Line};
use aphelion::file::{File, Folder};
use aphelion::{Error, Start, println, time};
use comet::http::{Address, Chunks, Extent, Head, plain_name, words_for};

const PART: usize = 64 * 1024;
const MOST_TURNS: u32 = 8;
const MOST_NAMES: u32 = 1000;
const TELL_EVERY: u64 = 500;
const BROKE: &str = "the line broke before everything was here; nothing was kept";

aphelion::main!(run);

fn fresh(work: &Folder, wanted: &str) -> Result<(String, File), String> {
    let (base, ending) = wanted.rfind('.').filter(|i| *i > 0).map_or((wanted, ""), |i| wanted.split_at(i));
    for n in 1..MOST_NAMES {
        let name = if n == 1 { wanted.to_string() } else { format!("{base} {n}{ending}") };
        match work.create(&name) {
            Ok(file) => return Ok((name, file)),
            Err(Error::Exists) => {}
            Err(e) => return Err(format!("{name}: {e}")),
        }
    }
    Err(format!("there are too many things called {wanted}"))
}

fn size(bytes: u64) -> String {
    match bytes {
        0..1024 => format!("{bytes} bytes"),
        1024..1_048_576 => format!("{} KiB", bytes / 1024),
        _ => format!("{}.{} MiB", bytes >> 20, (bytes % (1 << 20)) * 10 >> 20),
    }
}

fn now() -> u64 {
    time::since_start().as_millis() as u64
}

fn find(comet: &Comet, mut at: Address) -> Result<(Address, Line, Head, Vec<u8>), String> {
    for _ in 0..MOST_TURNS {
        println!("↓ asking {}", at.host);
        let line = comet.call(&at.host, at.port).map_err(|why| format!("{}: {why}", at.host))?;
        line.cord.write_all(at.ask().as_bytes()).map_err(|_| BROKE)?;
        let mut have = Vec::new();
        let mut part = vec![0; 4096];
        let head = loop {
            if let Some(head) = Head::read(&have)? {
                if !(100..200).contains(&head.code) {
                    break head;
                }
                have.drain(..head.bytes);
                continue;
            }
            match line.cord.read(&mut part).map_err(|_| BROKE)? {
                0 => return Err(format!("{} hung up without an answer", at.host)),
                n => have.extend_from_slice(&part[..n]),
            }
        };
        have.drain(..head.bytes);
        match (head.code, &head.to) {
            (301 | 302 | 303 | 307 | 308, Some(to)) => at = at.follow(to)?,
            (200, _) => return Ok((at, line, head, have)),
            (code, _) => return Err(format!("{}: {}", at.host, words_for(code))),
        }
    }
    Err("that address only sends me from one place to the next".to_string())
}

struct Keep<'a> {
    file: &'a File,
    name: &'a str,
    held: Vec<u8>,
    bytes: u64,
    whole: Option<u64>,
    told: u64,
}

impl Keep<'_> {
    fn write(&mut self, least: usize) -> Result<(), String> {
        if self.held.len() >= least && !self.held.is_empty() {
            self.file.write_at(self.bytes, &self.held).map_err(|e| format!("{}: {e}", self.name))?;
            self.bytes += self.held.len() as u64;
            self.held.clear();
        }
        if now() >= self.told + TELL_EVERY {
            self.told = now();
            match self.whole.filter(|w| *w > 0) {
                Some(whole) => println!("↓ {}: {}% of {}", self.name, self.bytes * 100 / whole, size(whole)),
                None => println!("↓ {}: {}", self.name, size(self.bytes)),
            }
        }
        Ok(())
    }
}

fn take(line: &Line, head: &Head, first: Vec<u8>, keep: &mut Keep<'_>) -> Result<(), String> {
    let mut chunks = Chunks::default();
    let mut left = match head.extent {
        Extent::Bytes(n) => n,
        _ => u64::MAX,
    };
    let mut part = first;
    let mut n = part.len();
    let mut over = false;
    loop {
        if head.extent == Extent::Chunks {
            chunks.feed(&part[..n], |b| keep.held.extend_from_slice(b))?;
            over = over || chunks.is_over();
        } else {
            let take = left.min(n as u64);
            keep.held.extend_from_slice(&part[..take as usize]);
            left -= take;
            over = over || left == 0;
        }
        keep.write(if over { 0 } else { PART })?;
        if over {
            return Ok(());
        }
        part.resize(PART, 0);
        n = line.cord.read(&mut part).map_err(|_| BROKE)?;
        if n == 0 {
            if head.extent != Extent::ToTheEnd {
                return Err(BROKE.to_string());
            }
            over = true;
        }
    }
}

fn run(start: Start) -> Result<(), String> {
    let at = Address::read(start.args.get(1).ok_or("bring what? tell me an address")?)?;
    let work = start.work.ok_or("I was given no place to put things")?;
    let comet = start.comet.ok_or("this program was not given a way out of this computer")?;
    let wished = start.args.get(2).map(|n| plain_name(n)).filter(|n| !n.is_empty());
    let from = now();
    let (at, line, head, first) = find(&comet, at)?;
    let (name, file) = fresh(&work, &wished.unwrap_or_else(|| at.name()))?;
    let whole = if let Extent::Bytes(n) = head.extent { Some(n) } else { None };
    let mut keep = Keep { file: &file, name: &name, held: Vec::with_capacity(2 * PART), bytes: 0, whole, told: from };
    if let Err(why) = take(&line, &head, first, &mut keep) {
        drop(file);
        return Err(match work.remove(&name) {
            Ok(()) => why,
            Err(e) => format!("{why}, but {name} could not be thrown away: {e}"),
        });
    }
    let _ = line.cord.finish();
    let time = now() - from;
    println!("{name} is on the desk, {} in {}.{} s", size(keep.bytes), time / 1000, time % 1000 / 100);
    Ok(())
}
