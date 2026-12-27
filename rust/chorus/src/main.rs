#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::channel::{Channel, Message};
use aphelion::io::Stream;
use aphelion::shared::Shared;
use aphelion::sound::{self, Kind, Request, Ring};
use aphelion::{Error, Handle, Ready, Result, Start, Watch, wait_any};
use chorus::mix::{Gain, Limiter, STEPS, level, loudness};
use chorus::shape::{Form, Shape};
use chorus::sinc::{Pull, Stretch};

const PERIOD: usize = 512;
const FRAME: usize = 4;
const LEAST_AHEAD: u64 = 4;
const MOST_AHEAD: u64 = 12;
const MOST: usize = 24;
const BLOCK: usize = 128;
const BARS: usize = 24;
const BAR: u64 = 4800;
const FIRST_LEVEL: u8 = 7;
const AFTERWARDS: u64 = 48000;
const PATIENCE: usize = 4;

aphelion::main!(run);

struct Deck {
    talk: Stream,
    ring: Shared,
    frames: u64,
    running: bool,
}

impl Deck {
    fn new(talk: Handle, ring: Handle) -> Result<Deck> {
        let ring = Shared::open(ring)?;
        let frames = (ring.len() / FRAME) as u64;
        Ok(Deck { talk: Stream(talk), ring, frames, running: false })
    }

    fn at(&self) -> Result<u64> {
        let mut b = [0u8; 16];
        match self.talk.try_read(&mut b)? {
            16 => Ok(u64::from_le_bytes([b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]])),
            _ => Err(Error::Invalid),
        }
    }

    fn run(&mut self, on: bool) -> Result<()> {
        if self.running != on {
            self.talk.write_all(&[on as u8])?;
            self.running = on;
        }
        Ok(())
    }

    fn place(&self, frame: u64) -> usize {
        (frame % self.frames) as usize * FRAME
    }
}

struct Source {
    ring: Ring,
    shape: Shape,
    taken: u64,
    block: Vec<u8>,
    have: usize,
    used: usize,
    broken: bool,
}

impl Source {
    fn refill(&mut self) -> Option<Pull> {
        let over = self.ring.is_over();
        let there = self.ring.written().wrapping_sub(self.taken);
        if there > self.ring.frames {
            self.broken = true;
            return Some(Pull::End);
        }
        if there == 0 {
            return Some(if over { Pull::End } else { Pull::Dry });
        }
        self.have = (there as usize).min(BLOCK);
        self.used = 0;
        let bytes = self.have * self.ring.frame;
        self.ring.copy_out(self.taken, &mut self.block[..bytes]);
        self.taken += self.have as u64;
        self.ring.set_read(self.taken);
        None
    }

    fn next(&mut self) -> Pull {
        if self.used == self.have {
            if let Some(nothing) = self.refill() {
                return nothing;
            }
        }
        let from = self.used * self.ring.frame;
        self.used += 1;
        Pull::Frame(self.shape.stereo(&self.block[from..from + self.ring.frame]))
    }
}

struct Singer {
    talk: Channel,
    name: String,
    source: Source,
    stretch: Stretch,
    gain: Gain,
    loud: f32,
    paused: bool,
    /// The user stopped it for a while, whatever the program itself wants.
    held: bool,
    ends: Option<u64>,
}

struct Listener {
    talk: Channel,
    name: String,
    ring: Ring,
}

struct Chorus {
    parent: Channel,
    line: Channel,
    play: Option<Deck>,
    record: Option<Deck>,
    singers: Vec<Singer>,
    listeners: Vec<Listener>,
    limiter: Limiter,
    step: u8,
    ahead: u64,
    written: u64,
    silent_from: Option<u64>,
    heard: u64,
    bar: (u64, u8),
    bars: String,
    told: String,
}

fn refuse(talk: &Channel, why: &str) {
    let mut b = vec![sound::REFUSED];
    b.extend_from_slice(why.as_bytes());
    let _ = talk.send(&b, Vec::new());
}

fn quiet(result: Result<()>) -> bool {
    matches!(result, Ok(()) | Err(Error::NotReady))
}

impl Chorus {
    fn welcome(&mut self, message: Message) {
        let mut given = message.handles.into_iter();
        let (Some(request), Some(talk), Some(memory), None) = (Request::read(&message.bytes), given.next(), given.next(), given.next()) else { return };
        let talk = Channel(talk);
        if self.singers.len() + self.listeners.len() == MOST {
            return refuse(&talk, "too many voices already");
        }
        let shape = Form::from_code(request.form).and_then(|form| Shape::new(request.rate, request.channels as u16, form));
        let Some(shape) = shape else { return refuse(&talk, "that kind of sound makes no sense") };
        let Some(ring) = Shared::open(memory).ok().and_then(|m| Ring::new(m, shape.frame())) else { return refuse(&talk, "the memory for the sound has the wrong size") };
        match request.kind {
            Kind::Sing if self.play.is_none() => refuse(&talk, "this computer has no speaker"),
            Kind::Sing => {
                let source = Source { block: vec![0; BLOCK * ring.frame], ring, shape, taken: 0, have: 0, used: 0, broken: false };
                let loud = level(self.step);
                self.singers.push(Singer { talk, name: request.name, source, stretch: Stretch::new(shape.rate), gain: Gain::new(loud), loud: 1.0, paused: false, held: false, ends: None });
            }
            Kind::Listen if self.record.is_none() => refuse(&talk, "this computer has no microphone"),
            Kind::Listen if (shape.rate, shape.channels, shape.form) != (48000, 2, Form::S16) => refuse(&talk, "the microphone gives 48000 pairs of 16-bit samples a second"),
            Kind::Listen => self.listeners.push(Listener { talk, name: request.name, ring }),
        }
    }

    fn obey(&mut self) -> Result<bool> {
        loop {
            let message = match self.parent.try_receive() {
                Ok(m) => m,
                Err(Error::NotReady) => return Ok(true),
                Err(e) => return Err(e),
            };
            match message.bytes.as_slice() {
                [b'=', step] => self.step = (*step).min(STEPS),
                b"hush" => {
                    self.singers.iter().map(|s| &s.talk).chain(self.listeners.iter().map(|l| &l.talk)).for_each(|talk| refuse(talk, sound::HUSHED));
                    self.singers.clear();
                    self.listeners.clear();
                }
                b"rest" => return Ok(false),
                other => {
                    let text = String::from_utf8_lossy(other);
                    match text.split_once(' ') {
                        None if other == b"hold" || other == b"go" => self.singers.iter_mut().for_each(|s| s.held = other == b"hold"),
                        Some(("hold", name)) => self.singers.iter_mut().filter(|s| s.name == name).for_each(|s| s.held = true),
                        Some(("go", name)) => self.singers.iter_mut().filter(|s| s.name == name).for_each(|s| s.held = false),
                        Some(("end", name)) => {
                            self.singers.iter().filter(|s| s.name == name).map(|s| &s.talk).chain(self.listeners.iter().filter(|l| l.name == name).map(|l| &l.talk)).for_each(|talk| refuse(talk, sound::HUSHED));
                            self.singers.retain(|s| s.name != name);
                            self.listeners.retain(|l| l.name != name);
                        }
                        _ => {}
                    }
                }
            }
        }
    }

    fn mix(&mut self) -> Result<()> {
        let Some(deck) = &self.play else { return Ok(()) };
        let mut sum = [[0.0f32; 2]; PERIOD];
        for s in &mut self.singers {
            if s.paused || s.held || s.ends.is_some() {
                continue;
            }
            let mut own = [[0.0f32; 2]; PERIOD];
            let before = s.source.taken;
            let source = &mut s.source;
            let (made, over) = s.stretch.fill(&mut || source.next(), &mut own);
            s.gain.add(s.loud * level(self.step), &own[..made], &mut sum);
            if over {
                s.ends = Some(self.written + made as u64);
            }
            if s.source.taken != before {
                let _ = s.talk.send(&[sound::ROOM], Vec::new());
            }
        }
        let mut out = [[0i16; 2]; PERIOD];
        self.limiter.finish(&sum, &mut out);
        let mut bytes = [0u8; PERIOD * FRAME];
        for (b, f) in bytes.chunks_exact_mut(FRAME).zip(&out) {
            b[..2].copy_from_slice(&f[0].to_le_bytes());
            b[2..].copy_from_slice(&f[1].to_le_bytes());
        }
        deck.ring.write(deck.place(self.written), &bytes);
        self.written += PERIOD as u64;
        self.picture(loudness(&out), PERIOD as u64);
        Ok(())
    }

    fn picture(&mut self, height: u8, frames: u64) {
        self.bar = (self.bar.0 + frames, self.bar.1.max(height));
        if self.bar.0 >= BAR {
            if self.bars.len() == BARS {
                self.bars.remove(0);
            }
            self.bars.push((b'0' + self.bar.1) as char);
            self.bar = (0, 0);
        }
    }

    fn sing(&mut self) -> Result<()> {
        let Some(deck) = &mut self.play else { return Ok(()) };
        let mut at = deck.at()?;
        if self.singers.is_empty() {
            self.bars.clear();
            if at >= *self.silent_from.get_or_insert(at) + AFTERWARDS {
                deck.run(false)?;
            }
            return Ok(());
        }
        let rested = self.silent_from.take().is_some();
        if rested || self.written < at {
            if !rested {
                self.ahead = (self.ahead + 1).min(MOST_AHEAD);
            }
            self.written = (at + PERIOD as u64).next_multiple_of(PERIOD as u64);
        }
        while self.written < at + self.ahead * PERIOD as u64 {
            self.mix()?;
        }
        if let Some(deck) = &mut self.play {
            deck.run(true)?;
            at = deck.at()?;
        }
        self.singers.retain(|s| {
            if s.source.broken {
                refuse(&s.talk, "the memory for the sound was filled wrongly");
                return false;
            }
            let ended = s.ends.is_some_and(|end| at >= end);
            if ended {
                let _ = s.talk.send(&[sound::DONE], Vec::new());
            }
            !ended
        });
        Ok(())
    }

    fn listen(&mut self) -> Result<()> {
        let Some(deck) = &mut self.record else { return Ok(()) };
        let at = deck.at()?;
        if self.listeners.is_empty() {
            return deck.run(false);
        }
        if !deck.running || at - self.heard > deck.frames {
            self.heard = at;
            return deck.run(true);
        }
        let mut block = [0u8; PERIOD * FRAME];
        while self.heard < at {
            let left = (deck.frames - self.heard % deck.frames).min(at - self.heard).min(PERIOD as u64);
            let bytes = &mut block[..left as usize * FRAME];
            deck.ring.read(deck.place(self.heard), bytes);
            for l in &self.listeners {
                let written = l.ring.written();
                let room = l.ring.frames.saturating_sub(written.wrapping_sub(l.ring.read()));
                let n = left.min(room);
                l.ring.copy_in(written, &bytes[..n as usize * FRAME]);
                l.ring.set_written(written.wrapping_add(n));
            }
            self.heard += left;
        }
        self.listeners.retain(|l| quiet(l.talk.send(&[sound::ROOM], Vec::new())));
        Ok(())
    }

    fn attend(&mut self) {
        self.singers.retain_mut(|s| {
            for _ in 0..PATIENCE {
                match s.talk.try_receive() {
                    Ok(m) => match m.bytes.as_slice() {
                        [sound::LOUDNESS, much] => s.loud = (*much).min(sound::WHOLE) as f32 / sound::WHOLE as f32,
                        [sound::PAUSE] => s.paused = true,
                        [sound::RESUME] => s.paused = false,
                        _ => {}
                    },
                    Err(Error::NotReady) => return true,
                    Err(_) => return false,
                }
            }
            true
        });
        self.listeners.retain(|l| !matches!(l.talk.try_receive(), Err(e) if e != Error::NotReady));
    }

    fn tell(&mut self) -> Result<()> {
        let mut now = format!("sound\t{}\t{}\t", self.step, self.bars);
        for (sign, name) in self.singers.iter().filter(|s| !s.name.is_empty()).map(|s| (if s.paused || s.held { '=' } else { '+' }, &s.name)).chain(self.listeners.iter().map(|l| ('*', &l.name))) {
            if now.len() + name.len() + 2 > aphelion::channel::MAX_BYTES {
                break;
            }
            now.push(sign);
            now.push_str(name);
            now.push('\t');
        }
        if now != self.told {
            match self.parent.send(now.as_bytes(), Vec::new()) {
                Ok(()) => self.told = now,
                Err(Error::NotReady) => {}
                Err(e) => return Err(e),
            }
        }
        Ok(())
    }

    fn wait(&self) {
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = vec![Watch::new(&self.parent.0, want), Watch::new(&self.line.0, want)];
        watch.extend(self.play.iter().chain(&self.record).filter(|d| d.running).map(|d| Watch::new(&d.talk.0, Ready::READABLE)));
        watch.extend(self.singers.iter().map(|s| &s.talk).chain(self.listeners.iter().map(|l| &l.talk)).map(|t| Watch::new(&t.0, want)));
        let _ = wait_any(&mut watch, None);
    }

    fn keep(&mut self) -> Result<()> {
        while self.obey()? {
            match self.line.try_receive() {
                Ok(m) => self.welcome(m),
                Err(Error::NotReady) => {}
                Err(e) => return Err(e),
            }
            self.attend();
            self.sing()?;
            self.listen()?;
            self.tell()?;
            self.wait();
        }
        Ok(())
    }
}

fn run(start: Start) -> Result<()> {
    let parent = start.parent.ok_or(Error::Invalid)?;
    let step = start.args.get(1).and_then(|a| a.parse().ok()).unwrap_or(FIRST_LEVEL);
    let mut given = parent.receive()?;
    let which = given.bytes.clone();
    let mut handles = given.handles.drain(..);
    let line = Channel(handles.next().ok_or(Error::Invalid)?);
    let mut deck = |mark: u8| match which.contains(&mark) {
        true => handles.next().zip(handles.next()).map(|(talk, ring)| Deck::new(talk, ring)).transpose(),
        false => Ok(None),
    };
    let (play, record) = (deck(b'P')?, deck(b'R')?);
    let mut all = Chorus {
        parent,
        line,
        play,
        record,
        singers: Vec::new(),
        listeners: Vec::new(),
        limiter: Limiter::default(),
        step: step.min(STEPS),
        ahead: LEAST_AHEAD,
        written: 0,
        silent_from: Some(0),
        heard: 0,
        bar: (0, 0),
        bars: String::new(),
        told: String::new(),
    };
    all.keep()
}
