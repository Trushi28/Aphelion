#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::rc::Rc;
use alloc::string::{String, ToString};
use alloc::vec;
use alloc::vec::Vec;
use aphelion::comet::{Comet, Why};
use aphelion::cord::Cord;
use aphelion::file::{File, Folder};
use aphelion::{Error, Ready, Start, println, thread, time};
use comet::http::{Address, Chunks, Extent, Head, Way, plain_name, words_for};
use core::cell::Cell;
use core::time::Duration;
use seal::{Carrier, Stop, Talk, Trust, why};

const PART: usize = 64 * 1024;
const MOST_TURNS: u32 = 8;
const MOST_NAMES: u32 = 1000;
const TELL_EVERY: u64 = 500;
const BROKE: &str = "the line broke before everything was here; nothing was kept";

const TRY_SEALED: Duration = Duration::from_secs(6);
const SHAKE_HANDS: Duration = Duration::from_secs(30);
const SEALED_ALERT: u8 = 21;
const SEALED_GREETING: u8 = 22;

aphelion::main!(on_a_thread);

enum Trouble {
    Silent,
    Broke,
}

struct Wire {
    cord: Cord,
    patience: Cell<Option<Duration>>,
    first: Rc<Cell<Option<u8>>>,
}

impl Carrier for Wire {
    type Trouble = Trouble;

    fn read(&self, to: &mut [u8]) -> Result<usize, Trouble> {
        let end = self.patience.get().map(|p| time::since_start().saturating_add(p));
        loop {
            match self.cord.try_read(to) {
                Err(Error::NotReady) => {
                    let left = end.map(|e| e.saturating_sub(time::since_start()));
                    if left.is_some_and(|l| l.is_zero()) {
                        return Err(Trouble::Silent);
                    }
                    let _ = self.cord.0.wait(Ready::READABLE, left);
                }
                Err(_) => return Err(Trouble::Broke),
                Ok(n) => {
                    if self.first.get().is_none() {
                        self.first.set(to[..n].first().copied());
                    }
                    return Ok(n);
                }
            }
        }
    }

    fn write_all(&self, from: &[u8]) -> Result<(), Trouble> {
        self.cord.write_all(from).map_err(|_| Trouble::Broke)
    }
}

enum Voice {
    Open(Wire),
    Sealed(Talk<Wire>, String),
}

fn told(host: &str, stop: Stop<Trouble>) -> String {
    match stop {
        Stop::Seal(e) => why(host, &e),
        Stop::Line(_) | Stop::Cut => BROKE.to_string(),
    }
}

impl Voice {
    fn read(&mut self, to: &mut [u8]) -> Result<usize, String> {
        match self {
            Voice::Open(wire) => wire.read(to).map_err(|_| BROKE.to_string()),
            Voice::Sealed(talk, host) => talk.read(to).map_err(|s| told(host, s)),
        }
    }

    fn write_all(&mut self, text: &[u8]) -> Result<(), String> {
        match self {
            Voice::Open(wire) => wire.write_all(text).map_err(|_| BROKE.to_string()),
            Voice::Sealed(talk, host) => talk.write_all(text).map_err(|s| told(host, s)),
        }
    }

    fn finish(&self) {
        let wire = match self {
            Voice::Open(wire) => wire,
            Voice::Sealed(talk, _) => talk.line(),
        };
        let _ = wire.cord.finish();
    }
}

/// Why there is no sealed line: the place has none to offer, or something is wrong that an open line would only hide.
enum No {
    Secret(String),
    Way(String),
}

struct Caller {
    comet: Comet,
    trust: Trust,
    in_the_open: Option<String>,
}

impl Caller {
    fn wire(&self, at: &Address, limit: Option<Duration>) -> Result<Wire, Why> {
        let line = self.comet.call_within(&at.host, at.port(), limit)?;
        Ok(Wire { cord: line.cord, patience: Cell::new(None), first: Rc::default() })
    }

    fn sealed(&self, at: &Address, limit: Option<Duration>) -> Result<Voice, No> {
        let host = &at.host;
        let wire = self.wire(at, limit).map_err(|why| {
            let words = format!("{host}: {why}");
            if matches!(why, Why::Refused | Why::Silent | Why::Broken) { No::Secret(words) } else { No::Way(words) }
        })?;
        wire.patience.set(Some(limit.unwrap_or(SHAKE_HANDS)));
        let first = wire.first.clone();
        match Talk::open(wire, host, &self.trust) {
            Ok(talk) => {
                talk.line().patience.set(None);
                Ok(Voice::Sealed(talk, host.clone()))
            }
            Err(stop) => Err(match (first.get(), stop) {
                (None, _) => No::Secret(format!("{host} says nothing when it is asked in secret (https)")),
                (Some(b), _) if b != SEALED_ALERT && b != SEALED_GREETING => No::Secret(format!("{host} does not talk in secret (https) at that port")),
                (_, Stop::Seal(e)) if matches!(e, seal::Error::AlertReceived(_) | seal::Error::PeerIncompatible(_)) => No::Secret(why(host, &e)),
                (_, Stop::Seal(e)) => No::Way(why(host, &e)),
                (_, Stop::Line(_) | Stop::Cut) => No::Way(format!("{host}: {}", Why::Broken)),
            }),
        }
    }

    fn reach(&mut self, at: &mut Address) -> Result<Voice, String> {
        println!("↓ asking {}", at.host);
        if at.way != Way::Open {
            match self.sealed(at, (at.way == Way::Any).then_some(TRY_SEALED)) {
                Ok(voice) => {
                    at.way = Way::Sealed;
                    return Ok(voice);
                }
                Err(No::Secret(_)) if at.way == Way::Any => {
                    at.way = Way::Open;
                    self.in_the_open.get_or_insert_with(|| at.host.clone());
                    println!("↓ {} does not talk in secret, asking in the open", at.host);
                }
                Err(No::Secret(words) | No::Way(words)) => return Err(words),
            }
        }
        self.wire(at, None).map(Voice::Open).map_err(|why| format!("{}: {why}", at.host))
    }
}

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

fn find(caller: &mut Caller, mut at: Address) -> Result<(Address, Voice, Head, Vec<u8>), String> {
    for _ in 0..MOST_TURNS {
        let mut voice = caller.reach(&mut at)?;
        voice.write_all(at.ask().as_bytes())?;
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
            match voice.read(&mut part)? {
                0 => return Err(format!("{} hung up without an answer", at.host)),
                n => have.extend_from_slice(&part[..n]),
            }
        };
        have.drain(..head.bytes);
        match (head.code, &head.to) {
            (301 | 302 | 303 | 307 | 308, Some(to)) => at = at.follow(to).map_err(|why| format!("{}: {why}", at.host))?,
            (200, _) => return Ok((at, voice, head, have)),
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

fn take(voice: &mut Voice, head: &Head, first: Vec<u8>, keep: &mut Keep<'_>) -> Result<(), String> {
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
        n = voice.read(&mut part)?;
        if n == 0 {
            if head.extent != Extent::ToTheEnd {
                return Err(BROKE.to_string());
            }
            over = true;
        }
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
    let mut caller = Caller { comet, trust, in_the_open: None };
    let from = now();
    let (at, mut voice, head, first) = find(&mut caller, at)?;
    let (name, file) = fresh(&work, &wished.unwrap_or_else(|| at.name()))?;
    let whole = if let Extent::Bytes(n) = head.extent { Some(n) } else { None };
    let mut keep = Keep { file: &file, name: &name, held: Vec::with_capacity(2 * PART), bytes: 0, whole, told: from };
    if let Err(why) = take(&mut voice, &head, first, &mut keep) {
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
