#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec;
use alloc::vec::Vec;
use aphelion::channel::{Channel, MAX_BYTES, Message};
use aphelion::comet::{Hello, Kind, LETTER, NOBODY, NOT_CARRIED, POLITE_VISITORS, Place as Spot, SHUT, Request, State, Why, letter_head, read_letter};
use aphelion::cord::{Cord, MOST, OTHER_POLITE};
use aphelion::io::Stream;
use aphelion::sound::plain;
use aphelion::{Error, Handle, Ready, Result, Start, Watch, time, wait_any};
use comet::chance::siphash;
use comet::frames::{ANY, Ip, MARK, Place};
use comet::sky::{MOST_POST, No, Sky};
use core::arch::asm;
use core::time::Duration;

const MOST_FOLK: usize = 120;
const MOST_NEW: usize = 16;
const NEWS: u16 = 0x8000;
const READS: usize = 4;
const BATCH: usize = 60_000;
const VISITOR_ROOM: usize = 32768;
const NEXT_ADDRESS: u64 = 10_000_000;
const TELL_EVERY: u64 = 200_000;
const MOST_ADDRESSES: usize = 4;

aphelion::main!(run);

fn now() -> u64 {
    time::since_start().as_micros() as u64
}

fn why(no: No) -> Why {
    match no {
        No::Refused => Why::Refused,
        No::Silent => Why::Silent,
        No::NoWay => Why::NoWay,
        No::NoNetwork => Why::NoNetwork,
        No::NoSuchName => Why::NoSuchName,
        No::PortTaken => Why::PortTaken,
        No::TooMany => Why::TooMany,
        No::NoNamers => Why::NoNamers,
        No::Broken => Why::Broken,
    }
}

fn spot(p: Place) -> Spot {
    Spot { ip: p.ip, port: p.port }
}

struct Calling {
    ask: Option<u32>,
    left: Vec<Ip>,
    line: Option<u32>,
    until: u64,
    own: u16,
    port: u16,
    last: Why,
}

enum Deed {
    Calling(Cord, Calling),
    Talking(Cord, u32, Flow),
    Door(Channel, u32, u8),
    Post(Cord, u32, Vec<u8>),
    Find(Channel, u32),
    Knock(Channel, Option<u32>, Option<u32>, Ip),
}

#[derive(Default)]
struct Flow {
    heard_all: bool,
    said_all: bool,
    stuck: bool,
    full: bool,
}

struct Folk {
    name: String,
    place: String,
    inward: bool,
    deed: Deed,
    got: Ready,
}

const NONE: Ready = Ready(0);
const FIRST: Ready = Ready(3);

struct Card {
    stream: Stream,
    batch: Vec<u8>,
    sent: usize,
    stuck: bool,
}

struct Comet {
    parent: Channel,
    line: Channel,
    card: Option<Card>,
    sky: Sky,
    folk: Vec<Folk>,
    arrivals: Vec<Folk>,
    early: Vec<Message>,
    buffer: Vec<u8>,
    told: String,
    told_at: u64,
    /// When to tell what is held back for now.
    tell_at: Option<u64>,
    busy: bool,
}

fn has(got: Ready, what: Ready) -> bool {
    got.has(what)
}

fn answer(talk: &Channel, bytes: &[u8]) -> bool {
    talk.send(bytes, Vec::new()).is_ok()
}

enum End {
    Cord(Cord),
    Talk(Channel),
}

impl End {
    fn refuse(self, no: Why) {
        let hello = Hello::no(no).write();
        match self {
            End::Cord(cord) => {
                let _ = cord.try_write(&hello);
                let _ = cord.finish();
            }
            End::Talk(talk) => {
                answer(&talk, &hello);
            }
        }
    }
}

impl Folk {
    fn handle(&self) -> &Handle {
        match &self.deed {
            Deed::Calling(c, _) | Deed::Talking(c, ..) | Deed::Post(c, ..) => &c.0,
            Deed::Door(t, ..) | Deed::Find(t, _) | Deed::Knock(t, ..) => &t.0,
        }
    }

    fn want(&self, sky: &Sky) -> Ready {
        let mut want = Ready::HANGUP;
        match &self.deed {
            Deed::Talking(_, _, f) => {
                if !f.heard_all && !f.full {
                    want = want | Ready::READABLE;
                }
                if f.stuck {
                    want = want | Ready::WRITABLE;
                }
            }
            Deed::Door(_, _, flags) if flags & SHUT != 0 => want = want | Ready::READABLE,
            Deed::Post(_, id, _) => {
                want = want | Ready::READABLE;
                if sky.first_letter(*id).is_some() {
                    want = want | Ready::WRITABLE;
                }
            }
            _ => {}
        }
        want
    }
}

impl Comet {
    fn obey(&mut self) -> Result<bool> {
        loop {
            match self.parent.try_receive() {
                Ok(m) if m.bytes == b"rest" => return Ok(false),
                Ok(m) if m.bytes == b"recall" => self.recall(),
                Ok(_) => {}
                Err(Error::NotReady) => return Ok(true),
                Err(e) => return Err(e),
            }
        }
    }

    fn recall(&mut self) {
        let no = Hello::no(Why::Recalled).write();
        for folk in self.folk.drain(..).chain(self.arrivals.drain(..)) {
            match folk.deed {
                Deed::Calling(cord, c) => {
                    c.ask.into_iter().for_each(|id| self.sky.forget_ask(id));
                    c.line.into_iter().for_each(|id| self.sky.leave(id));
                    let _ = cord.try_write(&no);
                    let _ = cord.finish();
                }
                Deed::Talking(cord, id, _) => {
                    let _ = cord.cut();
                    if let Some(line) = self.sky.line(id) {
                        line.tcp.abort();
                    }
                    self.sky.leave(id);
                }
                Deed::Door(talk, id, _) => {
                    answer(&talk, &no);
                    self.sky.close_door(id);
                }
                Deed::Post(cord, id, _) => {
                    let _ = cord.cut();
                    self.sky.close_post(id);
                }
                Deed::Find(talk, id) => {
                    answer(&talk, &no);
                    self.sky.forget_ask(id);
                }
                Deed::Knock(talk, ask, knock, _) => {
                    answer(&talk, &no);
                    ask.into_iter().for_each(|id| self.sky.forget_ask(id));
                    knock.into_iter().for_each(|id| self.sky.forget_knock(id));
                }
            }
        }
        self.busy = true;
    }

    fn state(&self) -> State {
        let lease = self.sky.lease();
        State { card: self.sky.has_card(), cable: self.sky.is_up(), address: lease.map(|l| (l.ip, l.bits())), gate: lease.and_then(|l| l.gate), namers: lease.map(|l| l.namers.clone()).unwrap_or_default() }
    }

    fn greet(&mut self, now: u64, message: Message) {
        let waits = |r: Request| !matches!(r.kind, Kind::Answer | Kind::Post) && !comet::dns::is_home(&r.place) && !comet::frames::read_place(&r.place).is_some_and(comet::frames::is_loop);
        if self.sky.settles(now).is_some() && self.early.len() < MOST_FOLK && Request::read(&message.bytes).is_some_and(waits) {
            self.early.push(message);
        } else {
            self.welcome(now, message);
        }
    }

    fn welcome(&mut self, now: u64, message: Message) {
        let mut given = message.handles.into_iter();
        let (Some(r), Some(end), None) = (Request::read(&message.bytes), given.next(), given.next()) else { return };
        let end = if matches!(r.kind, Kind::Call | Kind::Post) { Cord::from_handle(end).map(End::Cord) } else { Channel::from_handle(end).map(End::Talk) };
        let Some(end) = end else { return };
        if self.folk.len() >= MOST_FOLK {
            return end.refuse(Why::TooMany);
        }
        let own_ip = match r.place.as_str() {
            "" => ANY,
            text => comet::frames::read_place(text).unwrap_or(ANY),
        };
        let at = Place { ip: own_ip, port: r.port };
        let place = if r.port == 0 || r.place.is_empty() { r.place.clone() } else { format!("{}:{}", r.place, r.port) };
        let mut folk = |deed, place: String| self.folk.push(Folk { name: r.name.clone(), place, inward: false, deed, got: FIRST });
        match (r.kind, end) {
            (Kind::State, End::Talk(talk)) => {
                answer(&talk, &self.state().write());
            }
            (Kind::Find, End::Talk(talk)) => {
                let id = self.sky.ask(now, &r.place);
                folk(Deed::Find(talk, id), place);
            }
            (Kind::Knock, End::Talk(talk)) => {
                let id = self.sky.ask(now, &r.place);
                folk(Deed::Knock(talk, Some(id), None, ANY), place);
            }
            (Kind::Call, End::Cord(cord)) => {
                let ask = Some(self.sky.ask(now, &r.place));
                folk(Deed::Calling(cord, Calling { ask, left: Vec::new(), line: None, until: 0, own: r.own, port: r.port, last: Why::NoWay }), place);
            }
            (Kind::Answer, End::Talk(talk)) => match self.sky.open_door(at) {
                Ok((id, at)) => {
                    if !answer(&talk, &Hello { why: None, here: spot(at), there: spot(Place { ip: ANY, port: 0 }) }.write()) {
                        return self.sky.close_door(id);
                    }
                    self.sky.shut_door(id, r.flags & SHUT != 0);
                    folk(Deed::Door(talk, id, r.flags), at.port.to_string());
                }
                Err(no) => End::Talk(talk).refuse(why(no)),
            },
            (Kind::Post, End::Cord(cord)) => match self.sky.open_post(at) {
                Ok((id, at)) => {
                    let _ = cord.try_write(&Hello { why: None, here: spot(at), there: spot(Place { ip: ANY, port: 0 }) }.write());
                    folk(Deed::Post(cord, id, Vec::new()), at.port.to_string());
                }
                Err(no) => End::Cord(cord).refuse(why(no)),
            },
            (_, end) => end.refuse(Why::Nonsense),
        }
    }

    fn hear_card(&mut self, now: u64) -> Result<()> {
        let Some(card) = &self.card else { return Ok(()) };
        for _ in 0..READS {
            let n = match card.stream.try_read(&mut self.buffer) {
                Ok(n) => n,
                Err(Error::NotReady) => return Ok(()),
                Err(e) => return Err(e),
            };
            let mut at = 0;
            while at + MARK <= n {
                let mark = u16::from_le_bytes([self.buffer[at], self.buffer[at + 1]]);
                let length = (mark & !NEWS) as usize;
                at += MARK;
                if length > n - at {
                    return Err(Error::Invalid);
                }
                let body = &self.buffer[at..at + length];
                match mark & NEWS {
                    0 => self.sky.hear(now, body),
                    _ => self.sky.cable(now, body.first() == Some(&1)),
                }
                at += length;
            }
            self.busy = true;
        }
        Ok(())
    }

    fn flush(&mut self) -> Result<()> {
        let Some(card) = &mut self.card else { return Ok(()) };
        card.stuck = false;
        loop {
            if card.sent == card.batch.len() {
                card.batch.clear();
                card.sent = 0;
                while card.batch.len() < BATCH {
                    let Some(frame) = self.sky.next_frame() else { break };
                    card.batch.extend_from_slice(&frame);
                }
                if card.batch.is_empty() {
                    return Ok(());
                }
            }
            match card.stream.try_write(&card.batch[card.sent..]) {
                Ok(n) => card.sent += n,
                Err(Error::NotReady) => {
                    card.stuck = true;
                    return Ok(());
                }
                Err(e) => return Err(e),
            }
        }
    }

    fn call_on(&mut self, now: u64, cord: Cord, mut c: Calling, gone: bool) -> Option<Deed> {
        if gone {
            if let Some(id) = c.ask {
                self.sky.forget_ask(id);
            }
            if let Some(id) = c.line {
                self.sky.leave(id);
            }
            return None;
        }
        let refuse = |cord: Cord, no: Why| {
            let _ = cord.try_write(&Hello::no(no).write());
            let _ = cord.finish();
            None
        };
        if let Some(id) = c.ask {
            match self.sky.asked(id) {
                None => return Some(Deed::Calling(cord, c)),
                Some(Err(no)) => return refuse(cord, why(no)),
                Some(Ok(ips)) => {
                    c.ask = None;
                    c.left = ips;
                    c.left.truncate(MOST_ADDRESSES);
                }
            }
        }
        if let Some(id) = c.line {
            let line = self.sky.line(id)?;
            let (here, there) = (line.here, line.there);
            if line.tcp.is_open() && line.tcp.trouble().is_none() {
                let _ = cord.try_write(&Hello { why: None, here: spot(here), there: spot(there) }.write());
                self.busy = true;
                return Some(Deed::Talking(cord, id, Flow::default()));
            }
            let trouble = line.tcp.trouble();
            if trouble.is_none() && (c.left.is_empty() || now < c.until) {
                return Some(Deed::Calling(cord, c));
            }
            c.last = trouble.map_or(Why::Silent, |t| why(t.into()));
            self.sky.leave(id);
            c.line = None;
        }
        while !c.left.is_empty() {
            let ip = c.left.remove(0);
            match self.sky.call(now, Place { ip, port: c.port }, Place { ip: ANY, port: c.own }) {
                Ok(id) => {
                    c.line = Some(id);
                    c.until = now + NEXT_ADDRESS;
                    self.busy = true;
                    return Some(Deed::Calling(cord, c));
                }
                Err(no) => c.last = why(no),
            }
        }
        refuse(cord, c.last)
    }

    fn talk_on(&mut self, cord: Cord, id: u32, mut f: Flow, got: Ready) -> Option<Deed> {
        let line = self.sky.line(id)?;
        let mut gone = false;
        if !f.stuck || has(got, Ready::WRITABLE) {
            f.stuck = false;
            while line.tcp.has_waiting() {
                match cord.try_write(line.tcp.waiting()) {
                    Ok(n) => {
                        line.tcp.taken(n);
                        self.busy = true;
                    }
                    Err(Error::NotReady) => {
                        f.stuck = true;
                        break;
                    }
                    Err(_) => {
                        gone = true;
                        break;
                    }
                }
            }
        }
        if line.tcp.trouble().is_some() && (gone || !line.tcp.has_waiting()) {
            let _ = cord.cut();
            self.sky.leave(id);
            return None;
        }
        if line.tcp.has_ended() && !f.said_all && !gone {
            f.said_all = true;
            let _ = cord.finish();
        }
        let hung = gone || has(got, Ready::HANGUP);
        if !f.heard_all && (hung || f.full || has(got, Ready::READABLE)) {
            loop {
                let room = if hung { self.buffer.len() } else { line.tcp.room().min(self.buffer.len()) };
                f.full = room == 0;
                if f.full {
                    break;
                }
                match cord.try_read(&mut self.buffer[..room]) {
                    Ok(0) => {
                        f.heard_all = true;
                        line.tcp.finish();
                        self.busy = true;
                        break;
                    }
                    Ok(n) => {
                        line.tcp.give(&self.buffer[..n]);
                        self.busy = true;
                    }
                    Err(Error::NotReady) => break,
                    Err(_) => {
                        line.tcp.abort();
                        self.sky.leave(id);
                        self.busy = true;
                        return None;
                    }
                }
            }
        }
        if hung || (f.heard_all && f.said_all) {
            if hung && cord.is_cut() {
                line.tcp.abort();
            }
            self.sky.leave(id);
            self.busy = true;
            return None;
        }
        Some(Deed::Talking(cord, id, f))
    }

    fn mind_door(&mut self, name: &str, talk: Channel, id: u32, mut flags: u8, gone: bool) -> Option<Deed> {
        if gone {
            self.sky.close_door(id);
            return None;
        }
        if flags & SHUT != 0 && talk.try_receive().is_ok_and(|m| m.bytes == b"open") {
            flags &= !SHUT;
            self.sky.shut_door(id, false);
        }
        while self.folk.len() + self.arrivals.len() < MOST_FOLK && matches!(talk.0.wait(Ready::WRITABLE, Some(Duration::ZERO)), Ok(r) if r.has(Ready::WRITABLE)) {
            let Some(line) = self.sky.visitor(id) else { break };
            let Some((here, there)) = self.sky.line(line).map(|l| (l.here, l.there)) else { break };
            let hello = Hello { why: None, here: spot(here), there: spot(there) }.write();
            let made = Cord::pair(VISITOR_ROOM, if flags & POLITE_VISITORS != 0 { OTHER_POLITE } else { 0 });
            match made.and_then(|(ours, theirs)| talk.send(&hello, vec![theirs.0]).map(|()| ours)) {
                Ok(ours) => {
                    self.arrivals.push(Folk { name: name.into(), place: spot(there).to_string(), inward: true, deed: Deed::Talking(ours, line, Flow::default()), got: FIRST });
                    self.busy = true;
                }
                Err(_) => {
                    if let Some(l) = self.sky.line(line) {
                        l.tcp.abort();
                    }
                    self.sky.leave(line);
                }
            }
        }
        Some(Deed::Door(talk, id, flags))
    }

    fn carry_letters(&mut self, now: u64, cord: Cord, id: u32, mut part: Vec<u8>, got: Ready) -> Option<Deed> {
        while let Some(letter) = self.sky.first_letter(id) {
            let data = letter.data.as_deref();
            let head = letter_head(spot(letter.from), data.map_or(NOBODY, |d| d.len() as u16));
            let whole = [&head[..], data.unwrap_or(&[])].concat();
            match cord.try_write(&whole) {
                Err(Error::NotReady) => break,
                Ok(n) if n < whole.len() => {
                    let _ = cord.cut();
                    self.sky.close_post(id);
                    return None;
                }
                _ => {}
            }
            self.sky.letter_read(id);
        }
        if has(got, Ready::READABLE) || has(got, Ready::HANGUP) {
            for _ in 0..READS {
                match cord.try_read(&mut self.buffer) {
                    Ok(n) if n > 0 => part.extend_from_slice(&self.buffer[..n]),
                    Err(Error::NotReady) => break,
                    _ => {
                        self.sky.close_post(id);
                        return None;
                    }
                }
                self.busy = true;
                let mut at = 0;
                while let Some((to, length)) = read_letter(&part[at..]) {
                    let length = length as usize;
                    if length > MOST_POST {
                        let _ = cord.cut();
                        self.sky.close_post(id);
                        return None;
                    }
                    let Some(data) = part.get(at + LETTER..at + LETTER + length) else { break };
                    if self.sky.send_letter(now, id, Place { ip: to.ip, port: to.port }, data).is_err() {
                        let _ = cord.try_write(&letter_head(to, NOT_CARRIED));
                    }
                    at += LETTER + length;
                }
                part.drain(..at);
            }
        }
        Some(Deed::Post(cord, id, part))
    }

    fn step(&mut self, now: u64, folk: Folk) -> Option<Folk> {
        let Folk { name, place, inward, deed, got } = folk;
        let gone = has(got, Ready::HANGUP);
        let deed = match deed {
            Deed::Calling(cord, c) => self.call_on(now, cord, c, gone),
            Deed::Talking(cord, id, f) => self.talk_on(cord, id, f, got),
            Deed::Door(talk, id, flags) => self.mind_door(&name, talk, id, flags, gone),
            Deed::Post(cord, id, part) => self.carry_letters(now, cord, id, part, got),
            Deed::Find(talk, id) if gone => {
                self.sky.forget_ask(id);
                drop(talk);
                None
            }
            Deed::Find(talk, id) => match self.sky.asked(id) {
                None => Some(Deed::Find(talk, id)),
                Some(Ok(ips)) => {
                    let mut b = vec![0];
                    ips.iter().take((MAX_BYTES - 1) / 4).for_each(|ip| b.extend_from_slice(ip));
                    answer(&talk, &b);
                    None
                }
                Some(Err(no)) => {
                    answer(&talk, &[why(no) as u8]);
                    None
                }
            },
            Deed::Knock(talk, ask, knock, ip) => {
                if gone {
                    ask.into_iter().for_each(|id| self.sky.forget_ask(id));
                    knock.into_iter().for_each(|id| self.sky.forget_knock(id));
                    None
                } else {
                    self.knock_on(now, talk, ask, knock, ip)
                }
            }
        }?;
        Some(Folk { name, place, inward, deed, got: NONE })
    }

    fn knock_on(&mut self, now: u64, talk: Channel, ask: Option<u32>, knock: Option<u32>, ip: Ip) -> Option<Deed> {
        if let Some(id) = knock {
            return match self.sky.knocked(id) {
                None => Some(Deed::Knock(talk, None, knock, ip)),
                Some(Ok((time, life))) => {
                    let mut b = vec![0, life];
                    b.extend_from_slice(&ip);
                    b.extend_from_slice(&(time.min(u32::MAX as u64) as u32).to_le_bytes());
                    answer(&talk, &b);
                    None
                }
                Some(Err(no)) => {
                    answer(&talk, &[why(no) as u8]);
                    None
                }
            };
        }
        let found = match self.sky.asked(ask?) {
            None => return Some(Deed::Knock(talk, ask, None, ip)),
            Some(found) => found.and_then(|ips| ips.first().copied().ok_or(No::NoSuchName)),
        };
        match found.and_then(|ip| self.sky.knock(now, ip).map(|id| (ip, id))) {
            Ok((ip, id)) => {
                self.busy = true;
                Some(Deed::Knock(talk, None, Some(id), ip))
            }
            Err(no) => {
                answer(&talk, &[why(no) as u8]);
                None
            }
        }
    }

    fn tell(&mut self, now: u64) -> Result<()> {
        self.tell_at = None;
        if now < self.told_at + TELL_EVERY && !self.told.is_empty() {
            self.tell_at = Some(self.told_at + TELL_EVERY);
            return Ok(());
        }
        let state = self.state();
        let address = state.address.map_or(String::new(), |(ip, bits)| format!("{}/{bits}", Spot { ip, port: 0 }));
        let mut text = format!("comet\t{}\t{address}\t", if !state.card { '-' } else if state.cable { '1' } else { '0' });
        for f in &self.folk {
            let sign = match &f.deed {
                Deed::Door(..) => '@',
                Deed::Post(..) => '~',
                Deed::Talking(..) if f.inward => '<',
                Deed::Talking(..) => '>',
                _ => '?',
            };
            let place = plain(&f.place);
            if text.len() + f.name.len() + place.len() + 3 > MAX_BYTES {
                break;
            }
            text.push(sign);
            text.push_str(&f.name);
            text.push('\t');
            text.push_str(&place);
            text.push('\t');
        }
        if text != self.told {
            match self.parent.send(text.as_bytes(), Vec::new()) {
                Ok(()) => {
                    self.told = text;
                    self.told_at = now;
                }
                Err(Error::NotReady) => self.tell_at = Some(now + TELL_EVERY),
                Err(e) => return Err(e),
            }
        }
        Ok(())
    }

    fn wait(&mut self, now: u64) {
        let either = Ready::READABLE | Ready::HANGUP;
        let mut watch = vec![Watch::new(&self.parent.0, either), Watch::new(&self.line.0, either)];
        if let Some(card) = &self.card {
            watch.push(Watch::new(&card.stream.0, if card.stuck { Ready::READABLE | Ready::WRITABLE } else { Ready::READABLE }));
        }
        let first = watch.len();
        watch.extend(self.folk.iter().map(|f| Watch::new(f.handle(), f.want(&self.sky))));
        let calls = self.folk.iter().filter_map(|f| if let Deed::Calling(_, c) = &f.deed { (c.line.is_some() && !c.left.is_empty()).then_some(c.until) } else { None }).min();
        let due = self.sky.due().into_iter().chain(calls).chain(self.tell_at).chain(self.sky.settles(now).filter(|_| !self.early.is_empty())).min();
        let limit = if self.busy { Some(0) } else { due.map(|d| d.saturating_sub(now)) };
        self.busy = false;
        let _ = wait_any(&mut watch, limit.map(Duration::from_micros));
        let got: Vec<Ready> = watch[first..].iter().map(Watch::got).collect();
        self.folk.iter_mut().zip(got).for_each(|(f, got)| f.got = got);
    }

    fn keep(&mut self) -> Result<()> {
        while self.obey()? {
            let now = now();
            for _ in 0..MOST_NEW {
                match self.line.try_receive() {
                    Ok(m) => self.greet(now, m),
                    Err(Error::NotReady) => break,
                    Err(e) => return Err(e),
                }
            }
            self.hear_card(now)?;
            if self.sky.settles(now).is_none() {
                for message in core::mem::take(&mut self.early) {
                    self.welcome(now, message);
                }
            }
            for folk in core::mem::take(&mut self.folk) {
                if let Some(folk) = self.step(now, folk) {
                    self.folk.push(folk);
                }
            }
            self.folk.append(&mut self.arrivals);
            self.sky.tick(now);
            self.busy |= self.sky.take_news();
            self.flush()?;
            self.tell(now)?;
            self.wait(now);
        }
        Ok(())
    }
}

fn draw() -> Option<u64> {
    #[allow(unused_unsafe)]
    let known = unsafe { core::arch::x86_64::__cpuid(1) };
    if known.ecx >> 30 & 1 == 0 {
        return None;
    }
    for _ in 0..64 {
        let (value, good): (u64, u8);
        unsafe { asm!("rdrand {0}", "setc {1}", out(reg) value, out(reg_byte) good, options(nomem, nostack)) };
        if good != 0 {
            return Some(value);
        }
    }
    None
}

fn key(mac: &[u8]) -> [u64; 2] {
    let mut mixed = [0x9E37_79B9_7F4A_7C15u64, 0xC2B2_AE3D_27D4_EB4F];
    for round in 0..64u64 {
        let tick = unsafe { core::arch::x86_64::_rdtsc() };
        let wall = time::wall().map_or(0, |w| w.as_millis() as u64);
        let mut b = Vec::from(mac);
        for n in [tick, wall, time::since_start().as_nanos() as u64, round, draw().unwrap_or(0)] {
            b.extend_from_slice(&n.to_le_bytes());
        }
        mixed = [siphash(mixed, &b), siphash([mixed[1], tick], &b)];
    }
    mixed
}

fn run(start: Start) -> Result<()> {
    let parent = start.parent.ok_or(Error::Invalid)?;
    let given = parent.receive()?;
    let mut handles = given.handles.into_iter();
    let line = Channel(handles.next().ok_or(Error::Invalid)?);
    let card = handles.next().map(|h| Card { stream: Stream(h), batch: Vec::with_capacity(BATCH + 2048), sent: 0, stuck: false });
    let mac: Option<[u8; 6]> = given.bytes.as_slice().try_into().ok().filter(|_| card.is_some());
    let mut sky = Sky::new(mac, key(&given.bytes));
    sky.wake(now());
    let mut comet = Comet { parent, line, card, sky, folk: Vec::new(), arrivals: Vec::new(), early: Vec::new(), buffer: vec![0; MOST], told: String::new(), told_at: 0, tell_at: None, busy: true };
    comet.keep()
}
