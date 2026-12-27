#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::file::{File, Folder};
use aphelion::{Error, Start, println, thread, time};
use comet::http::{Address, Extent, plain_name};
use fetch::{Caller, find, take};
use seal::Trust;

const PART: usize = 64 * 1024;
const MOST_NAMES: u32 = 1000;
const TELL_EVERY: u64 = 500;

aphelion::main!(on_a_thread);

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

fn on_a_thread(start: Start) -> Result<(), String> {
    let trouble = |e: Error| e.to_string();
    thread::spawn(move || run(start)).map_err(trouble)?.join().map_err(trouble)?
}

fn run(start: Start) -> Result<(), String> {
    let at = Address::read(start.args.get(1).ok_or("bring what? tell me an address")?)?;
    let work = start.work.ok_or("I was given no place to put things")?;
    let comet = start.comet.ok_or("this program was not given a way out of this computer")?;
    let (wished, more) = match &start.args[2..] {
        [wished @ .., word, path] if word == "trusting" => (wished.first(), work.read(path).and_then(|f| f.read_all()).map_err(|e| format!("{path}: {e}"))?),
        rest => (rest.first(), Vec::new()),
    };
    let wished = wished.map(|n| plain_name(n)).filter(|n| !n.is_empty());
    let today = time::wall().map_or(0, |t| t.as_secs());
    let trust = Trust::new(today, &more).map_err(|_| "that is no certificate I can read")?;
    let say = |what: &str| println!("↓ {what}");
    let mut caller = Caller { comet: &comet, trust, in_the_open: None, say: &say };
    let from = now();
    let (at, mut voice, head, first) = find(&mut caller, at)?;
    let (name, file) = fresh(&work, &wished.unwrap_or_else(|| at.name()))?;
    let whole = if let Extent::Bytes(n) = head.extent { Some(n) } else { None };
    let mut keep = Keep { file: &file, name: &name, held: Vec::with_capacity(2 * PART), bytes: 0, whole, told: from };
    if let Err(why) = take(&mut voice, &head, first, |part, over| {
        keep.held.extend_from_slice(part);
        keep.write(if over { 0 } else { PART })
    }) {
        drop(file);
        return Err(match work.remove(&name) {
            Ok(()) => why,
            Err(e) => format!("{why}, but {name} could not be thrown away: {e}"),
        });
    }
    voice.finish();
    let time = now() - from;
    let note = caller.in_the_open.map_or(String::new(), |host| format!("; {host} does not talk in secret, so others could read or change it"));
    println!("{name} is on the desk, {} in {}.{} s{note}", size(keep.bytes), time / 1000, time % 1000 / 100);
    Ok(())
}
