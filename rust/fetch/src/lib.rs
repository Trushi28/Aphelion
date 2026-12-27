#![no_std]

extern crate alloc;

use alloc::format;
use alloc::rc::Rc;
use alloc::string::{String, ToString};
use alloc::vec;
use alloc::vec::Vec;
use aphelion::comet::{Comet, Why};
use aphelion::cord::Cord;
use aphelion::{Error, Ready, time};
use comet::http::{Address, Chunks, Extent, Head, Way, words_for};
use core::cell::Cell;
use core::time::Duration;
use seal::{Carrier, Stop, Talk, Trust, why};

const PART: usize = 64 * 1024;
const MOST_TURNS: u32 = 8;
pub const BROKE: &str = "the line broke before everything was here; nothing was kept";

const TRY_SEALED: Duration = Duration::from_secs(6);
const SHAKE_HANDS: Duration = Duration::from_secs(30);
const SEALED_ALERT: u8 = 21;
const SEALED_GREETING: u8 = 22;

pub enum Trouble {
    Silent,
    Broke,
}

pub struct Wire {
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

pub enum Voice {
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

    pub fn finish(&self) {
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

/// Somebody who asks. `say` hears what is going on meanwhile.
pub struct Caller<'a> {
    pub comet: &'a Comet,
    pub trust: Trust,
    pub in_the_open: Option<String>,
    pub say: &'a dyn Fn(&str),
}

impl Caller<'_> {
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
        (self.say)(&format!("asking {}", at.host));
        if at.way != Way::Open {
            match self.sealed(at, (at.way == Way::Any).then_some(TRY_SEALED)) {
                Ok(voice) => {
                    at.way = Way::Sealed;
                    return Ok(voice);
                }
                Err(No::Secret(_)) if at.way == Way::Any => {
                    at.way = Way::Open;
                    self.in_the_open.get_or_insert_with(|| at.host.clone());
                    (self.say)(&format!("{} does not talk in secret, asking in the open", at.host));
                }
                Err(No::Secret(words) | No::Way(words)) => return Err(words),
            }
        }
        self.wire(at, None).map(Voice::Open).map_err(|why| format!("{}: {why}", at.host))
    }
}

pub fn find(caller: &mut Caller<'_>, at: Address) -> Result<(Address, Voice, Head, Vec<u8>), String> {
    find_with(caller, at, None)
}

/// Asks with the answers of a form, if there are any. They go no further than the place they were meant for asks for.
pub fn find_with(caller: &mut Caller<'_>, mut at: Address, mut body: Option<&str>) -> Result<(Address, Voice, Head, Vec<u8>), String> {
    for _ in 0..MOST_TURNS {
        let mut voice = caller.reach(&mut at)?;
        voice.write_all(at.ask_with(body).as_bytes())?;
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
            (code @ (301 | 302 | 303 | 307 | 308), Some(to)) => {
                let next = at.follow(to).map_err(|why| format!("{}: {why}", at.host))?;
                if code < 307 || next.host != at.host {
                    body = None;
                }
                at = next;
            }
            (200, _) => return Ok((at, voice, head, have)),
            (code, _) => return Err(format!("{}: {}", at.host, words_for(code))),
        }
    }
    Err("that address only sends me from one place to the next".to_string())
}

/// Reads the rest of the answer; `keep` gets each part and whether it was the last.
pub fn take(voice: &mut Voice, head: &Head, first: Vec<u8>, mut keep: impl FnMut(&[u8], bool) -> Result<(), String>) -> Result<(), String> {
    let mut held = Vec::with_capacity(PART);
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
            chunks.feed(&part[..n], |b| held.extend_from_slice(b))?;
            over = over || chunks.is_over();
        } else {
            let take = left.min(n as u64);
            held.extend_from_slice(&part[..take as usize]);
            left -= take;
            over = over || left == 0;
        }
        keep(&held, over)?;
        held.clear();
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
