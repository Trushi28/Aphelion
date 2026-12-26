use crate::chance::Chance;
use crate::dhcp::{self, Change, Dhcp, Lease};
use crate::dns::{self, Answer};
use crate::frames::*;
use crate::tcp::{Segment, Tcp, Trouble};
use alloc::collections::{BTreeMap, VecDeque};
use alloc::string::String;
use alloc::vec::Vec;

const MS: u64 = 1000;
const SECOND: u64 = 1000 * MS;
const HOME_MTU: usize = 16384;
const TCP_HEADERS: usize = 40;
pub const MOST_POST: usize = HOME_MTU - IP_HEADER - UDP_HEADER;

const MOST_LINES: usize = 192;
const MOST_CALLERS: usize = 32;
const MOST_HALF_OPEN: usize = 16;
const MOST_NEAR: usize = 64;
const MOST_HELD: usize = 16;
const MOST_LETTERS: usize = 128;
const MOST_LETTER_BYTES: usize = 256 * 1024;
const MOST_RELAYS: usize = 64;
const MOST_OUT: usize = 1024;
const FULL_OUT: usize = 512;
const REFUSALS: u32 = 50;
const ROUNDS: usize = 16;

const NEAR_ASK: u64 = SECOND;
const NEAR_TRIES: u32 = 3;
const NEAR_FRESH: u64 = 60 * SECOND;
const SETTLE: u64 = 4 * SECOND;
const RELAY_LIFE: u64 = 10 * SECOND;
const KNOCK_LIFE: u64 = 5 * SECOND;
const ASK_FIRST: u64 = 1500 * MS;
const ASK_LATER: u64 = 3 * SECOND;
const ASK_TRIES: u32 = 4;
const FIRST_FREE_PORT: u32 = 49152;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum No {
    Refused,
    Silent,
    NoWay,
    NoNetwork,
    NoSuchName,
    PortTaken,
    TooMany,
    NoNamers,
    Broken,
}

impl From<Trouble> for No {
    fn from(t: Trouble) -> No {
        match t {
            Trouble::Refused => No::Refused,
            Trouble::Broken => No::Broken,
            Trouble::Silent => No::Silent,
            Trouble::Unreachable => No::NoWay,
        }
    }
}

#[derive(Debug)]
pub struct Line {
    pub tcp: Tcp,
    pub here: Place,
    pub there: Place,
    door: Option<u32>,
    left: bool,
}

#[derive(Debug)]
struct Door {
    at: Place,
    shut: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Letter {
    pub from: Place,
    pub data: Option<Vec<u8>>,
}

#[derive(Debug)]
struct Post {
    at: Place,
    letters: VecDeque<Letter>,
    bytes: usize,
}

#[derive(Debug)]
struct Near {
    ip: Ip,
    mac: Option<Mac>,
    fresh: u64,
    tries: u32,
    at: u64,
    held: Vec<Vec<u8>>,
}

#[derive(Debug)]
struct Ask {
    name: String,
    id: u16,
    port: u16,
    server: Ip,
    tries: u32,
    at: u64,
    line: Option<u32>,
    said: bool,
    heard: Vec<u8>,
    result: Option<Result<Vec<Ip>, No>>,
}

#[derive(Debug)]
struct Relay {
    from: Place,
    id: u16,
    server: Ip,
    there_id: u16,
    port: u16,
    turn: usize,
    until: u64,
}

#[derive(Debug)]
struct Knock {
    ip: Ip,
    mark: u16,
    at: u64,
    result: Option<Result<(u64, u8), No>>,
}

#[derive(Debug)]
pub struct Sky {
    mac: Option<Mac>,
    up: bool,
    chance: Chance,
    dhcp: Dhcp,
    lease: Option<Lease>,
    near: Vec<Near>,
    lines: BTreeMap<u32, Line>,
    ends: BTreeMap<(Place, Place), u32>,
    doors: BTreeMap<u32, Door>,
    posts: BTreeMap<u32, Post>,
    asks: BTreeMap<u32, Ask>,
    knocks: BTreeMap<u32, Knock>,
    relays: Vec<Relay>,
    memory: dns::Memory,
    out: VecDeque<Vec<u8>>,
    inner: VecDeque<Vec<u8>>,
    ids: u32,
    refusals: (u64, u32),
    settled: u64,
    news: bool,
}

impl core::fmt::Debug for Chance {
    fn fmt(&self, f: &mut core::fmt::Formatter<'_>) -> core::fmt::Result {
        f.write_str("Chance")
    }
}

fn overlap(a: Place, b: Place) -> bool {
    a.port == b.port && (a.ip == b.ip || a.ip == ANY || b.ip == ANY)
}

impl Sky {
    pub fn new(mac: Option<Mac>, key: [u64; 2]) -> Sky {
        Sky {
            mac,
            up: false,
            chance: Chance::new(key),
            dhcp: Dhcp::new(mac.unwrap_or([0; 6])),
            lease: None,
            near: Vec::new(),
            lines: BTreeMap::new(),
            ends: BTreeMap::new(),
            doors: BTreeMap::new(),
            posts: BTreeMap::new(),
            asks: BTreeMap::new(),
            knocks: BTreeMap::new(),
            relays: Vec::new(),
            memory: dns::Memory::default(),
            out: VecDeque::new(),
            inner: VecDeque::new(),
            ids: 0,
            refusals: (0, 0),
            settled: 0,
            news: false,
        }
    }

    pub fn has_card(&self) -> bool {
        self.mac.is_some()
    }

    pub fn is_up(&self) -> bool {
        self.up
    }

    pub fn lease(&self) -> Option<&Lease> {
        self.lease.as_ref()
    }

    /// Until when it is worth waiting for an address, if it is.
    pub fn settles(&self, now: u64) -> Option<u64> {
        (self.mac.is_some() && self.lease.is_none() && now < self.settled).then_some(self.settled)
    }

    pub fn wake(&mut self, now: u64) {
        self.settled = now + SETTLE;
    }

    pub fn cable(&mut self, now: u64, up: bool) {
        if up && !self.up {
            self.wake(now);
            self.near.clear();
            self.dhcp.cable(now);
        }
        self.up = up;
    }

    /// Whether the last ticks brought something that somebody may be waiting for.
    pub fn take_news(&mut self) -> bool {
        core::mem::take(&mut self.news)
    }

    pub fn next_frame(&mut self) -> Option<Vec<u8>> {
        self.out.pop_front()
    }

    fn id(&mut self) -> u32 {
        self.ids = self.ids.wrapping_add(1);
        self.ids
    }

    fn is_ours(&self, ip: Ip) -> bool {
        is_loop(ip) || self.lease.as_ref().is_some_and(|l| l.ip == ip)
    }

    fn own_for(&self, there: Ip) -> Result<Ip, No> {
        if is_loop(there) {
            return Ok(HERE);
        }
        self.lease.as_ref().map(|l| l.ip).ok_or(No::NoNetwork)
    }

    fn port_used(&self, port: u16) -> bool {
        self.lines.values().any(|l| l.here.port == port) || self.doors.values().any(|d| d.at.port == port) || self.posts.values().any(|p| p.at.port == port) || self.asks.values().any(|a| a.port == port) || self.relays.iter().any(|r| r.port == port)
    }

    fn free_port(&mut self) -> u16 {
        loop {
            let port = (FIRST_FREE_PORT + self.chance.below(65536 - FIRST_FREE_PORT)) as u16;
            if !self.port_used(port) {
                return port;
            }
        }
    }

    fn put_out(&mut self, frame: Vec<u8>) {
        if self.up && self.out.len() < MOST_OUT {
            self.out.push_back(frame);
        }
    }

    fn route(&mut self, now: u64, to: Ip, mut packet: Vec<u8>) {
        if self.is_ours(to) {
            self.inner.push_back(packet);
            return;
        }
        let (Some(mac), Some(lease)) = (self.mac, &self.lease) else { return };
        if to == EVERYONE || (lease.near(to) && to == lease.everyone()) {
            address(&mut packet, EVERY_CARD, mac, IPV4);
            return self.put_out(packet);
        }
        if is_group(to) {
            address(&mut packet, [1, 0, 0x5E, to[1] & 127, to[2], to[3]], mac, IPV4);
            return self.put_out(packet);
        }
        let Some(hop) = (if lease.near(to) { Some(to) } else { lease.gate }) else { return };
        let at = match self.near.iter().position(|n| n.ip == hop) {
            Some(at) => at,
            None => {
                if self.near.len() == MOST_NEAR {
                    let old = (0..MOST_NEAR).min_by_key(|&i| (self.near[i].mac.is_none(), self.near[i].fresh)).unwrap_or(0);
                    self.near.swap_remove(old);
                }
                self.near.push(Near { ip: hop, mac: None, fresh: 0, tries: 0, at: now, held: Vec::new() });
                self.near.len() - 1
            }
        };
        let near = &mut self.near[at];
        match near.mac {
            Some(whom) => {
                if now >= near.fresh && near.tries == 0 {
                    near.at = now;
                }
                address(&mut packet, whom, mac, IPV4);
                self.put_out(packet);
            }
            None => {
                if near.held.len() == MOST_HELD {
                    near.held.remove(0);
                }
                near.held.push(packet);
            }
        }
    }

    fn tend_near(&mut self, now: u64) {
        let (Some(mac), Some(lease)) = (self.mac, &self.lease) else { return };
        let own = lease.ip;
        let (mut asks, mut gone) = (Vec::new(), Vec::new());
        self.near.retain_mut(|n| {
            if n.at > now || (n.mac.is_some() && n.tries == 0 && n.at < n.fresh) {
                return true;
            }
            if n.tries == NEAR_TRIES {
                gone.push(n.ip);
                return false;
            }
            n.tries += 1;
            n.at = now + NEAR_ASK;
            asks.push((n.ip, n.mac.unwrap_or(EVERY_CARD)));
            true
        });
        for (ip, whom) in asks {
            let mut frame = Arp { asks: true, from: (mac, own), to: ip }.write(whom);
            frame.resize(HEAD + 46, 0);
            address(&mut frame, whom, mac, ARP);
            self.put_out(frame);
        }
        for ip in gone {
            let gate = self.lease.as_ref().and_then(|l| l.gate) == Some(ip);
            let near = |l: &Lease, to: Ip| l.near(to);
            let Some(lease) = self.lease.clone() else { continue };
            for line in self.lines.values_mut().filter(|l| l.tcp.is_calling() && !is_loop(l.there.ip) && (l.there.ip == ip || (gate && !near(&lease, l.there.ip)))) {
                line.tcp.fail(Trouble::Unreachable);
                self.news = true;
            }
        }
    }

    fn near_due(&self) -> Option<u64> {
        self.near.iter().filter_map(|n| if n.mac.is_none() || n.tries != 0 { Some(n.at) } else { (n.at >= n.fresh).then_some(n.at) }).min()
    }

    fn hear_arp(&mut self, now: u64, b: &[u8]) {
        let (Some(mac), Some(arp)) = (self.mac, Arp::read(b)) else { return };
        let Some(own) = self.lease.as_ref().map(|l| l.ip) else { return };
        let (whom, ip) = arp.from;
        if whom[0] & 1 != 0 || !is_plain(ip) || ip == own {
            return;
        }
        let for_us = arp.to == own;
        let mut held = Vec::new();
        let room = self.near.len() < MOST_NEAR && self.lease.as_ref().is_some_and(|l| l.near(ip));
        match self.near.iter_mut().find(|n| n.ip == ip) {
            Some(n) => {
                if for_us || n.mac == Some(whom) {
                    n.mac = Some(whom);
                    n.fresh = now + NEAR_FRESH;
                    n.tries = 0;
                    n.at = now;
                    held = core::mem::take(&mut n.held);
                }
            }
            None if for_us && arp.asks && room => {
                self.near.push(Near { ip, mac: Some(whom), fresh: now + NEAR_FRESH, tries: 0, at: now, held: Vec::new() });
            }
            None => {}
        }
        for mut packet in held {
            address(&mut packet, whom, mac, IPV4);
            self.put_out(packet);
        }
        if for_us && arp.asks {
            let mut frame = Arp { asks: false, from: (mac, own), to: ip }.write(whom);
            frame.resize(HEAD + 46, 0);
            address(&mut frame, whom, mac, ARP);
            self.put_out(frame);
        }
    }

    pub fn hear(&mut self, now: u64, frame: &[u8]) {
        let Some(mac) = self.mac else { return };
        if frame.len() < ETHER || !(frame[..6] == mac || frame[..6] == EVERY_CARD) {
            return;
        }
        let body = &frame[ETHER..];
        match be16(frame, 12) {
            ARP => self.hear_arp(now, body),
            IPV4 => {
                let Some(p) = read_ip(body) else { return };
                if is_loop(p.from) || is_loop(p.to) || !(is_plain(p.from) || p.from == ANY) || self.is_ours(p.from) {
                    return;
                }
                let shared = frame[..6] == EVERY_CARD || p.to == EVERYONE;
                if p.protocol == UDP {
                    if let Some(d) = read_udp(&p) {
                        if d.to == dhcp::CLIENT && d.from == dhcp::SERVER {
                            return self.hear_dhcp(now, d.data);
                        }
                    }
                }
                let ours = self.lease.as_ref().is_some_and(|l| p.to == l.ip || p.to == EVERYONE || (l.near(p.to) && p.to == l.everyone()));
                if ours && p.from != ANY {
                    self.hear_ip(now, &p, shared);
                }
            }
            _ => {}
        }
    }

    fn hear_dhcp(&mut self, now: u64, b: &[u8]) {
        let change = self.dhcp.hear(now, b);
        self.adopt(now, change);
    }

    fn adopt(&mut self, now: u64, change: Change) {
        let lease = match change {
            Change::None => return,
            Change::Got(lease) => Some(lease),
            Change::Lost => None,
        };
        let old = self.lease.as_ref().map(|l| l.ip);
        if old != lease.as_ref().map(|l| l.ip) {
            for line in self.lines.values_mut().filter(|l| Some(l.here.ip) == old) {
                line.tcp.fail(Trouble::Broken);
            }
            self.near.clear();
            self.relays.clear();
        }
        self.memory.clear();
        self.lease = lease;
        if let (Some(mac), Some(own)) = (self.mac, self.lease.as_ref().map(|l| l.ip)) {
            if old != Some(own) {
                let mut frame = Arp { asks: true, from: (mac, own), to: own }.write(EVERY_CARD);
                frame.resize(HEAD + 46, 0);
                address(&mut frame, EVERY_CARD, mac, ARP);
                self.put_out(frame);
            }
        }
        let _ = now;
    }

    fn may_refuse(&mut self, now: u64, to: Ip) -> bool {
        if self.is_ours(to) {
            return true;
        }
        if now.saturating_sub(self.refusals.0) >= SECOND {
            self.refusals = (now, 0);
        }
        self.refusals.1 += 1;
        self.refusals.1 <= REFUSALS
    }

    fn hear_ip(&mut self, now: u64, p: &Packet<'_>, shared: bool) {
        match p.protocol {
            TCP if !shared => self.hear_tcp(now, p),
            UDP => self.hear_udp(now, p, shared),
            ICMP if !shared => self.hear_icmp(now, p),
            _ => {}
        }
    }

    fn hear_tcp(&mut self, now: u64, p: &Packet<'_>) {
        let Some((from, to, s, data)) = Segment::read(p.from, p.to, p.body) else { return };
        let (here, there) = (Place { ip: p.to, port: to }, Place { ip: p.from, port: from });
        let known = self.ends.get(&(here, there)).copied();
        if let Some(line) = known.and_then(|id| self.lines.get_mut(&id)) {
            if !line.tcp.may_give_way(&s) {
                if let Some(r) = line.tcp.hear(now, &s, data) {
                    self.say_segment(now, &r, here, there);
                }
                return;
            }
        }
        if s.syn && s.ack.is_none() && !s.rst {
            if let Some(door) = self.doors.iter().find(|(_, d)| !d.shut && overlap(d.at, here)).map(|(&id, _)| id) {
                let half = self.lines.values().filter(|l| l.tcp.is_answering()).count();
                let waiting = self.lines.values().filter(|l| l.door == Some(door)).count();
                if waiting >= MOST_CALLERS || (half >= MOST_HALF_OPEN && !self.is_ours(there.ip)) {
                    return;
                }
                if let Some(id) = known {
                    self.remove_line(id);
                }
                let start = self.start(now, here, there);
                let tcp = Tcp::answer(now, start, self.offer(there.ip), &s);
                let _ = self.add_line(Line { tcp, here, there, door: Some(door), left: false });
                return;
            }
        }
        if let Some(r) = s.refusal(data.len()) {
            if self.may_refuse(now, there.ip) {
                self.say_segment(now, &r, here, there);
            }
        }
    }

    fn say_segment(&mut self, now: u64, s: &Segment, here: Place, there: Place) {
        let mut out = start_ip(64);
        s.write(&mut out, (here.ip, here.port), (there.ip, there.port), (&[], &[]));
        finish_ip(&mut out, here.ip, there.ip, TCP);
        self.route(now, there.ip, out);
    }

    fn start(&self, now: u64, here: Place, there: Place) -> u32 {
        let mut b = [0u8; 12];
        b[..4].copy_from_slice(&here.ip);
        b[4..6].copy_from_slice(&here.port.to_le_bytes());
        b[6..10].copy_from_slice(&there.ip);
        b[10..].copy_from_slice(&there.port.to_le_bytes());
        (self.chance.of(&b) as u32).wrapping_add((now / 4) as u32)
    }

    fn offer(&self, there: Ip) -> usize {
        if self.is_ours(there) { HOME_MTU - TCP_HEADERS } else { self.lease.as_ref().map_or(1500, |l| l.mtu) - TCP_HEADERS }
    }

    fn add_line(&mut self, line: Line) -> Result<u32, No> {
        if self.lines.len() >= MOST_LINES {
            let old = self.lines.iter().find(|(_, l)| l.left && l.tcp.is_lingering()).map(|(&id, _)| id).ok_or(No::TooMany)?;
            self.remove_line(old);
        }
        let id = self.id();
        self.ends.insert((line.here, line.there), id);
        self.lines.insert(id, line);
        Ok(id)
    }

    fn remove_line(&mut self, id: u32) {
        if let Some(line) = self.lines.remove(&id) {
            if self.ends.get(&(line.here, line.there)) == Some(&id) {
                self.ends.remove(&(line.here, line.there));
            }
        }
    }

    pub fn call(&mut self, now: u64, there: Place, own: Place) -> Result<u32, No> {
        if there.port == 0 || !is_plain(there.ip) {
            return Err(No::NoWay);
        }
        let ip = self.own_for(there.ip)?;
        if own.ip != ANY && own.ip != ip {
            return Err(No::NoWay);
        }
        if !self.is_ours(there.ip) {
            if !self.up {
                return Err(No::NoNetwork);
            }
            if self.lease.as_ref().is_some_and(|l| !l.near(there.ip) && l.gate.is_none()) {
                return Err(No::NoWay);
            }
        }
        let here = Place { ip, port: if own.port == 0 { self.free_port() } else { own.port } };
        if self.ends.contains_key(&(here, there)) {
            return Err(No::PortTaken);
        }
        let start = self.start(now, here, there);
        let tcp = Tcp::call(now, start, self.offer(there.ip));
        self.add_line(Line { tcp, here, there, door: None, left: false })
    }

    pub fn line(&mut self, id: u32) -> Option<&mut Line> {
        self.lines.get_mut(&id)
    }

    pub fn leave(&mut self, id: u32) {
        if let Some(line) = self.lines.get_mut(&id) {
            line.left = true;
            if line.tcp.is_calling() {
                line.tcp.abort();
            } else {
                line.tcp.deafen();
                line.tcp.finish();
            }
        }
    }

    pub fn open_door(&mut self, at: Place) -> Result<(u32, Place), No> {
        if at.ip != ANY && !self.is_ours(at.ip) {
            return Err(No::NoWay);
        }
        if at.port != 0 && self.doors.values().any(|d| overlap(d.at, at)) {
            return Err(No::PortTaken);
        }
        let at = Place { port: if at.port == 0 { self.free_port() } else { at.port }, ..at };
        let id = self.id();
        self.doors.insert(id, Door { at, shut: false });
        Ok((id, at))
    }

    pub fn shut_door(&mut self, id: u32, shut: bool) {
        if let Some(door) = self.doors.get_mut(&id) {
            door.shut = shut;
        }
    }

    pub fn visitor(&mut self, door: u32) -> Option<u32> {
        let (&id, line) = self.lines.iter_mut().find(|(_, l)| l.door == Some(door) && l.tcp.is_open())?;
        line.door = None;
        Some(id)
    }

    pub fn close_door(&mut self, id: u32) {
        self.doors.remove(&id);
        for line in self.lines.values_mut().filter(|l| l.door == Some(id)) {
            line.door = None;
            line.left = true;
            line.tcp.abort();
        }
    }

    pub fn open_post(&mut self, at: Place) -> Result<(u32, Place), No> {
        if at.ip != ANY && !self.is_ours(at.ip) {
            return Err(No::NoWay);
        }
        if at.port != 0 && self.posts.values().any(|p| overlap(p.at, at)) {
            return Err(No::PortTaken);
        }
        let at = Place { port: if at.port == 0 { self.free_port() } else { at.port }, ..at };
        let id = self.id();
        self.posts.insert(id, Post { at, letters: VecDeque::new(), bytes: 0 });
        Ok((id, at))
    }

    pub fn close_post(&mut self, id: u32) {
        self.posts.remove(&id);
    }

    pub fn send_letter(&mut self, now: u64, id: u32, to: Place, data: &[u8]) -> Result<(), No> {
        let Some(at) = self.posts.get(&id).map(|p| p.at) else { return Err(No::Broken) };
        if to.port == 0 || !(is_plain(to.ip) || is_group(to.ip) || to.ip == EVERYONE) {
            return Err(No::NoWay);
        }
        let own = if at.ip == ANY { self.own_for(to.ip)? } else { at.ip };
        if is_loop(own) != is_loop(to.ip) {
            return Err(No::NoWay);
        }
        let most = if self.is_ours(to.ip) { HOME_MTU } else { self.lease.as_ref().map_or(1500, |l| l.mtu) };
        if data.len() > most - IP_HEADER - UDP_HEADER {
            return Err(No::TooMany);
        }
        let out = write_udp(Place { ip: own, port: at.port }, to, data);
        self.route(now, to.ip, out);
        Ok(())
    }

    pub fn first_letter(&self, id: u32) -> Option<&Letter> {
        self.posts.get(&id)?.letters.front()
    }

    pub fn letter_read(&mut self, id: u32) {
        if let Some(p) = self.posts.get_mut(&id) {
            if let Some(l) = p.letters.pop_front() {
                p.bytes -= l.data.map_or(0, |d| d.len());
            }
        }
    }

    fn hear_udp(&mut self, now: u64, p: &Packet<'_>, shared: bool) {
        let Some(d) = read_udp(p) else { return };
        let (here, there) = (Place { ip: p.to, port: d.to }, Place { ip: p.from, port: d.from });
        let mut taken = false;
        for post in self.posts.values_mut().filter(|x| if shared { x.at.ip == ANY && x.at.port == d.to } else { overlap(x.at, here) }) {
            taken = true;
            if post.letters.len() < MOST_LETTERS && post.bytes + d.data.len() <= MOST_LETTER_BYTES {
                post.bytes += d.data.len();
                post.letters.push_back(Letter { from: there, data: Some(d.data.to_vec()) });
            }
        }
        if taken || shared {
            return;
        }
        if d.from == dns::PORT {
            if let Some(id) = self.asks.iter().find(|(_, a)| a.port == d.to && a.server == p.from && a.line.is_none() && a.result.is_none()).map(|(&id, _)| id) {
                return self.hear_answer(now, id, d.data);
            }
            if let Some(i) = self.relays.iter().position(|r| r.port == d.to && r.server == p.from) {
                if d.data.len() >= 12 && be16(d.data, 0) == self.relays[i].there_id {
                    let r = self.relays.swap_remove(i);
                    self.pass_back(now, r.from, r.id, d.data);
                }
                return;
            }
        }
        if here == (Place { ip: HERE, port: dns::PORT }) && is_loop(p.from) {
            return self.relay(now, there, d.data);
        }
        if self.may_refuse(now, there.ip) {
            let mut rest = Vec::with_capacity(28);
            rest.extend_from_slice(&[0x45, 0, 0, 0, 0, 0, 0x40, 0, p.life, UDP, 0, 0]);
            let total = (IP_HEADER + p.body.len()) as u16;
            rest[2..4].copy_from_slice(&total.to_be_bytes());
            rest.extend_from_slice(&p.from);
            rest.extend_from_slice(&p.to);
            let sum = checksum(&rest);
            rest[10..12].copy_from_slice(&sum.to_be_bytes());
            rest.extend_from_slice(&p.body[..8]);
            let out = write_icmp(p.to, p.from, 3, 3, [0; 4], &rest);
            self.route(now, p.from, out);
        }
    }

    fn hear_icmp(&mut self, now: u64, p: &Packet<'_>) {
        let b = p.body;
        if b.len() < 8 || checksum(b) != 0 {
            return;
        }
        match b[0] {
            8 if b[1] == 0 && self.may_refuse(now, p.from) => {
                let out = write_icmp(p.to, p.from, 0, 0, [b[4], b[5], b[6], b[7]], &b[8..]);
                self.route(now, p.from, out);
            }
            0 if b[1] == 0 => {
                let mark = be16(b, 4);
                if let Some(k) = self.knocks.values_mut().find(|k| k.mark == mark && k.ip == p.from && k.result.is_none()) {
                    k.result = Some(Ok((now - k.at, p.life)));
                }
            }
            3 => self.hear_unreachable(b[1], be16(b, 6) as usize, &b[8..]),
            _ => {}
        }
    }

    fn hear_unreachable(&mut self, code: u8, mtu: usize, b: &[u8]) {
        if b.len() < IP_HEADER || b[0] >> 4 != 4 {
            return;
        }
        let header = (b[0] & 15) as usize * 4;
        if header < IP_HEADER || b.len() < header + 8 {
            return;
        }
        let here = Place { ip: ip_at(b, 12), port: be16(b, header) };
        let there = Place { ip: ip_at(b, 16), port: be16(b, header + 2) };
        match b[9] {
            TCP => {
                let seq = be32(b, header + 4);
                let Some(line) = self.ends.get(&(here, there)).and_then(|id| self.lines.get_mut(id)) else { return };
                match code {
                    4 => line.tcp.shrink(seq, mtu.saturating_sub(TCP_HEADERS)),
                    _ => line.tcp.unreachable(seq, code == 2 || code == 3),
                }
            }
            UDP if code != 4 => {
                if let Some(a) = self.asks.values_mut().find(|a| a.port == here.port && a.server == there.ip && there.port == dns::PORT) {
                    a.at = 0;
                }
                for post in self.posts.values_mut().filter(|p| overlap(p.at, here)) {
                    if post.letters.len() < MOST_LETTERS {
                        post.letters.push_back(Letter { from: there, data: None });
                    }
                }
            }
            _ => {}
        }
    }

    fn relay(&mut self, now: u64, from: Place, ask: &[u8]) {
        if ask.len() < 12 {
            return;
        }
        let id = be16(ask, 0);
        if let Some(reply) = dns::reply_here(ask) {
            return self.pass_back(now, from, id, &reply);
        }
        let namers = self.lease.as_ref().map(|l| l.namers.clone()).unwrap_or_default();
        if namers.is_empty() || !self.up {
            let mut no = ask.to_vec();
            no[2] = no[2] & 0x79 | 0x80;
            no[3] = 0x82;
            return self.pass_back(now, from, id, &no);
        }
        self.relays.retain(|r| r.until > now);
        let turn = match self.relays.iter().position(|r| r.from == from && r.id == id) {
            Some(i) => self.relays.swap_remove(i).turn + 1,
            None => 0,
        };
        if self.relays.len() == MOST_RELAYS {
            self.relays.remove(0);
        }
        let server = namers[turn % namers.len()];
        let (there_id, port) = (self.chance.next() as u16, self.free_port());
        let mut asked = ask.to_vec();
        asked[..2].copy_from_slice(&there_id.to_be_bytes());
        self.relays.push(Relay { from, id, server, there_id, port, turn, until: now + RELAY_LIFE });
        self.ask_namer(now, port, server, &asked);
    }

    fn pass_back(&mut self, now: u64, to: Place, id: u16, reply: &[u8]) {
        let mut reply = reply.to_vec();
        reply[..2].copy_from_slice(&id.to_be_bytes());
        let out = write_udp(Place { ip: HERE, port: dns::PORT }, to, &reply);
        self.route(now, to.ip, out);
    }

    fn ask_namer(&mut self, now: u64, port: u16, server: Ip, question: &[u8]) {
        if let Ok(ip) = self.own_for(server) {
            let out = write_udp(Place { ip, port }, Place { ip: server, port: dns::PORT }, question);
            self.route(now, server, out);
        }
    }

    pub fn ask(&mut self, now: u64, name: &str) -> u32 {
        let result = self.known(now, name);
        let id = self.id();
        let ask = Ask { name: dns::tidy(name).unwrap_or_default(), id: 0, port: 0, server: ANY, tries: 0, at: now, line: None, said: false, heard: Vec::new(), result };
        self.asks.insert(id, ask);
        id
    }

    fn known(&self, now: u64, name: &str) -> Option<Result<Vec<Ip>, No>> {
        if let Some(ip) = read_place(name) {
            return Some(Ok([ip].to_vec()));
        }
        let Some(name) = dns::tidy(name) else { return Some(Err(No::NoSuchName)) };
        if dns::is_home(&name) {
            return Some(Ok([HERE].to_vec()));
        }
        if let Some(ips) = self.memory.recall(now, &name) {
            return Some(if ips.is_empty() { Err(No::NoSuchName) } else { Ok(ips.to_vec()) });
        }
        match &self.lease {
            Some(_) if !self.up => Some(Err(No::NoNetwork)),
            None => Some(Err(No::NoNetwork)),
            Some(l) if l.namers.is_empty() => Some(Err(No::NoNamers)),
            Some(_) => None,
        }
    }

    pub fn asked(&mut self, id: u32) -> Option<Result<Vec<Ip>, No>> {
        self.asks.get(&id)?.result.as_ref()?;
        self.asks.remove(&id)?.result
    }

    pub fn forget_ask(&mut self, id: u32) {
        if let Some(line) = self.asks.remove(&id).and_then(|a| a.line) {
            self.leave(line);
        }
    }

    fn hear_answer(&mut self, now: u64, id: u32, b: &[u8]) {
        let Some(a) = self.asks.get_mut(&id) else { return };
        let Some(answer) = dns::read(b, a.id, &a.name) else { return };
        match answer {
            Answer::Found(ips, life) => {
                self.memory.keep(now, &a.name, ips.clone(), life);
                a.result = Some(Ok(ips));
            }
            Answer::Nothing(life) => {
                self.memory.keep(now, &a.name, Vec::new(), life);
                a.result = Some(Err(No::NoSuchName));
            }
            Answer::Unable => a.at = now,
            Answer::Cut if a.line.is_none() => {
                let server = Place { ip: a.server, port: dns::PORT };
                let line = self.call(now, server, Place { ip: ANY, port: 0 }).ok();
                if let Some(a) = self.asks.get_mut(&id) {
                    a.line = line;
                    a.said = false;
                    a.at = now + ASK_LATER;
                }
            }
            Answer::Cut => a.at = now,
        }
    }

    fn tend_asks(&mut self, now: u64) {
        let ids: Vec<u32> = self.asks.iter().filter(|(_, a)| a.result.is_none()).map(|(&id, _)| id).collect();
        for id in ids {
            let Some(mut a) = self.asks.remove(&id) else { continue };
            let mut whole = None;
            if let Some(line) = a.line.and_then(|l| self.lines.get_mut(&l)) {
                if line.tcp.is_open() && !a.said {
                    a.said = true;
                    let q = dns::question(a.id, &a.name);
                    line.tcp.give(&(q.len() as u16).to_be_bytes());
                    line.tcp.give(&q);
                }
                while line.tcp.has_waiting() && a.heard.len() < 65536 + 2 {
                    let part = line.tcp.waiting();
                    let n = part.len();
                    a.heard.extend_from_slice(part);
                    line.tcp.taken(n);
                }
                if a.heard.len() >= 2 && a.heard.len() >= 2 + be16(&a.heard, 0) as usize {
                    let n = be16(&a.heard, 0) as usize;
                    whole = Some(a.heard[2..2 + n].to_vec());
                }
                if line.tcp.trouble().is_some() || (whole.is_none() && line.tcp.has_ended()) {
                    a.at = now;
                }
            }
            if let Some(b) = whole {
                self.asks.insert(id, a);
                self.hear_answer(now, id, &b);
                let Some(back) = self.asks.remove(&id) else { continue };
                a = back;
                if a.result.is_none() {
                    a.at = now;
                }
            }
            if a.result.is_some() || now >= a.at {
                if let Some(line) = a.line.take() {
                    self.leave(line);
                    a.heard.clear();
                }
            }
            if a.result.is_none() && now >= a.at {
                let namers = self.lease.as_ref().map(|l| l.namers.clone()).unwrap_or_default();
                if namers.is_empty() {
                    a.result = Some(Err(No::NoNetwork));
                } else if a.tries == ASK_TRIES.max(2 * namers.len() as u32) {
                    a.result = Some(Err(No::NoNamers));
                } else {
                    a.server = namers[a.tries as usize % namers.len()];
                    a.at = now + if (a.tries as usize) < namers.len() { ASK_FIRST } else { ASK_LATER };
                    a.tries += 1;
                    a.id = self.chance.next() as u16;
                    a.port = self.free_port();
                    let q = dns::question(a.id, &a.name);
                    self.ask_namer(now, a.port, a.server, &q);
                }
            }
            self.news |= a.result.is_some();
            self.asks.insert(id, a);
        }
    }

    pub fn knock(&mut self, now: u64, ip: Ip) -> Result<u32, No> {
        if !is_plain(ip) {
            return Err(No::NoWay);
        }
        let own = self.own_for(ip)?;
        let mark = self.chance.next() as u16;
        let id = self.id();
        self.knocks.insert(id, Knock { ip, mark, at: now, result: None });
        let m = mark.to_be_bytes();
        let out = write_icmp(own, ip, 8, 0, [m[0], m[1], 0, 1], b"knock, knock. who is there? aphelion");
        self.route(now, ip, out);
        Ok(id)
    }

    pub fn knocked(&mut self, id: u32) -> Option<Result<(u64, u8), No>> {
        self.knocks.get(&id)?.result.as_ref()?;
        self.knocks.remove(&id)?.result
    }

    pub fn forget_knock(&mut self, id: u32) {
        self.knocks.remove(&id);
    }

    fn poll_lines(&mut self, now: u64) {
        let mut said: Vec<(Ip, Vec<u8>)> = Vec::new();
        let full = self.out.len() >= FULL_OUT;
        for line in self.lines.values_mut() {
            if full && !is_loop(line.there.ip) {
                continue;
            }
            let (here, there) = ((line.here.ip, line.here.port), (line.there.ip, line.there.port));
            let troubled = line.tcp.trouble().is_some();
            line.tcp.poll(now, &mut |s, data| {
                let mut out = start_ip(60 + data.0.len() + data.1.len());
                s.write(&mut out, here, there, data);
                finish_ip(&mut out, here.0, there.0, TCP);
                said.push((there.0, out));
            });
            self.news |= line.tcp.trouble().is_some() != troubled;
        }
        for (to, out) in said {
            self.route(now, to, out);
        }
        let over: Vec<u32> = self.lines.iter().filter(|(_, l)| l.tcp.is_over() && (l.left || (l.door.is_some() && l.tcp.trouble().is_some()))).map(|(&id, _)| id).collect();
        over.into_iter().for_each(|id| self.remove_line(id));
    }

    pub fn tick(&mut self, now: u64) {
        if self.up && self.mac.is_some() && now >= self.dhcp.due() {
            let chance = &mut self.chance;
            let (message, change) = self.dhcp.tick(now, &mut || chance.next() as u32);
            self.adopt(now, change);
            if let (Some(m), Some(mac)) = (message, self.mac) {
                let to = Place { ip: m.to.unwrap_or(EVERYONE), port: dhcp::SERVER };
                let mut out = write_udp(Place { ip: m.from, port: dhcp::CLIENT }, to, &m.bytes);
                if m.to.is_some() {
                    self.route(now, to.ip, out);
                } else {
                    address(&mut out, EVERY_CARD, mac, IPV4);
                    self.put_out(out);
                }
            }
        }
        for k in self.knocks.values_mut().filter(|k| k.result.is_none() && now >= k.at + KNOCK_LIFE) {
            k.result = Some(Err(No::Silent));
            self.news = true;
        }
        self.tend_asks(now);
        for _ in 0..ROUNDS {
            self.poll_lines(now);
            if self.inner.is_empty() {
                break;
            }
            self.news = true;
            for packet in core::mem::take(&mut self.inner) {
                if let Some(p) = read_ip(&packet[HEAD..]) {
                    self.hear_ip(now, &p, false);
                }
            }
        }
        self.tend_near(now);
    }

    pub fn due(&self) -> Option<u64> {
        if !self.inner.is_empty() {
            return Some(0);
        }
        let dhcp = (self.up && self.mac.is_some()).then(|| self.dhcp.due());
        let near = self.lease.as_ref().and_then(|_| self.near_due());
        let asks = self.asks.values().filter(|a| a.result.is_none()).map(|a| a.at).min();
        let knocks = self.knocks.values().filter(|k| k.result.is_none()).map(|k| k.at + KNOCK_LIFE).min();
        let full = self.out.len() >= FULL_OUT;
        let lines = self.lines.values().filter(|l| !full || is_loop(l.there.ip)).filter_map(|l| l.tcp.due()).min();
        [dhcp, near, asks, knocks, lines].into_iter().flatten().min()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dhcp::tests::{kind_of, serve};
    use crate::dns::tests::respond;

    const GATE: Ip = [10, 0, 2, 2];
    const NAMER: Ip = [10, 0, 2, 3];
    const GATE_MAC: Mac = [2, 9, 9, 9, 9, 9];

    struct Town {
        now: u64,
        folk: Vec<Sky>,
        air: VecDeque<(usize, Vec<u8>)>,
        loss: u32,
        chance: Chance,
        namer: fn(&str, bool) -> Option<Vec<u8>>,
        names_asked: usize,
        deaf_gate: bool,
        gate_tcp: BTreeMap<(Place, Place), (Tcp, Vec<u8>, bool)>,
        seen: Vec<Vec<u8>>,
    }

    fn name_for(name: &str, whole: bool) -> Option<Vec<u8>> {
        let q = dns::question(0, name);
        Some(match name {
            "far.example" => respond(&q, 0, &[(&[0xC0, 12], 1, 300, &[93, 184, 216, 34])]),
            "big.example" if whole => respond(&q, 0, &[(&[0xC0, 12], 1, 300, &[8, 8, 8, 8])]),
            "big.example" => {
                let mut r = respond(&q, 0, &[]);
                r[2] |= 2;
                r
            }
            "broken.example" => respond(&q, 2, &[]),
            "mute.example" => return None,
            _ => respond(&q, 3, &[]),
        })
    }

    impl Town {
        fn new(n: usize) -> Town {
            let folk = (0..n).map(|i| Sky::new(Some([2, 0, 0, 0, 0, i as u8 + 1]), [i as u64, 5])).collect();
            let mut t = Town { now: SECOND, folk, air: VecDeque::new(), loss: 0, chance: Chance::new([1, 9]), namer: name_for, names_asked: 0, deaf_gate: false, gate_tcp: BTreeMap::new(), seen: Vec::new() };
            for s in &mut t.folk {
                s.cable(t.now, true);
            }
            t
        }

        fn housed(n: usize) -> Town {
            let mut t = Town::new(n);
            t.run(|t| t.folk.iter().all(|s| s.lease().is_some()));
            t
        }

        fn gate_says(&mut self, mut packet: Vec<u8>, whom: Mac) {
            address(&mut packet, whom, GATE_MAC, IPV4);
            self.air.push_back((usize::MAX, packet));
        }

        fn gate(&mut self, f: &[u8]) {
            if self.deaf_gate {
                return;
            }
            let whom: Mac = f[6..12].try_into().unwrap();
            if be16(f, 12) == ARP {
                let a = Arp::read(&f[ETHER..]).unwrap();
                if a.asks && (a.to == GATE || a.to == NAMER) {
                    self.air.push_back((usize::MAX, Arp { asks: false, from: (GATE_MAC, a.to), to: a.from.1 }.write(whom)));
                }
                return;
            }
            let p = read_ip(&f[ETHER..]).expect("only sound packets leave");
            if p.protocol == UDP {
                let d = read_udp(&p).unwrap();
                let here = Place { ip: p.to, port: d.to };
                if d.to == 67 {
                    let ip = [10, 0, 2, 14 + whom[5]];
                    let reply = serve(d.data, if kind_of(d.data) == 1 { 2 } else { 5 }, ip, 3600, &[]);
                    let out = write_udp(Place { ip: GATE, port: 67 }, Place { ip: EVERYONE, port: 68 }, &reply);
                    self.gate_says(out, EVERY_CARD);
                } else if here == (Place { ip: NAMER, port: 53 }) {
                    self.names_asked += 1;
                    let name = self.name_in(d.data);
                    if let Some(mut r) = (self.namer)(&name, false) {
                        r[..2].copy_from_slice(&d.data[..2]);
                        let out = write_udp(here, Place { ip: p.from, port: d.from }, &r);
                        self.gate_says(out, whom);
                    }
                }
            } else if p.protocol == TCP && p.to == NAMER {
                let (from, to, s, data) = Segment::read(p.from, p.to, p.body).unwrap();
                let key = (Place { ip: p.to, port: to }, Place { ip: p.from, port: from });
                if s.syn {
                    self.gate_tcp.insert(key, (Tcp::answer(self.now, 5, 1460, &s), Vec::new(), false));
                } else if let Some(t) = self.gate_tcp.get_mut(&key) {
                    t.0.hear(self.now, &s, data);
                }
            } else if p.protocol == ICMP && p.to == GATE {
                let out = write_icmp(GATE, p.from, 0, 0, [p.body[4], p.body[5], p.body[6], p.body[7]], &p.body[8..]);
                self.gate_says(out, whom);
            }
        }

        fn name_in(&self, q: &[u8]) -> String {
            let mut name = String::new();
            let mut at = 12;
            while q[at] != 0 {
                if !name.is_empty() {
                    name.push('.');
                }
                name.push_str(core::str::from_utf8(&q[at + 1..at + 1 + q[at] as usize]).unwrap());
                at += 1 + q[at] as usize;
            }
            name
        }

        fn gate_lines(&mut self) {
            let mut said = Vec::new();
            let mut all = core::mem::take(&mut self.gate_tcp);
            for ((here, there), (t, heard, done)) in &mut all {
                while t.has_waiting() {
                    let n = t.waiting().len();
                    heard.extend_from_slice(t.waiting());
                    t.taken(n);
                }
                if !*done && heard.len() > 2 && heard.len() >= 2 + be16(heard, 0) as usize {
                    let mut r = (self.namer)(&self.name_in(&heard[2..]), true).unwrap();
                    r[..2].copy_from_slice(&heard[2..4]);
                    t.give(&(r.len() as u16).to_be_bytes());
                    t.give(&r);
                    *done = true;
                }
                t.poll(self.now, &mut |s, d| {
                    let mut out = start_ip(100);
                    s.write(&mut out, (here.ip, here.port), (there.ip, there.port), d);
                    finish_ip(&mut out, here.ip, there.ip, TCP);
                    said.push((out, [2, 0, 0, 0, 0, there.ip[3] - 14]));
                });
            }
            self.gate_tcp = all;
            said.into_iter().for_each(|(out, whom)| self.gate_says(out, whom));
        }

        fn step(&mut self) {
            if self.air.is_empty() && self.folk.iter().all(|s| s.out.is_empty()) {
                let next = self.folk.iter().filter_map(Sky::due).chain(self.gate_tcp.values().filter_map(|t| t.0.due())).min().unwrap_or(self.now);
                self.now = self.now.max(next);
            }
            for i in 0..self.folk.len() {
                self.folk[i].tick(self.now);
                while let Some(f) = self.folk[i].next_frame() {
                    assert_eq!(u16::from_le_bytes([f[0], f[1]]) as usize, f.len() - MARK);
                    assert!((42 + MARK..=1514 + MARK).contains(&f.len()), "{} bytes", f.len());
                    self.seen.push(f.clone());
                    self.air.push_back((i, f));
                }
            }
            self.gate_lines();
            self.now += 100;
            for (from, f) in core::mem::take(&mut self.air) {
                if self.loss != 0 && self.chance.below(10_000) < self.loss {
                    continue;
                }
                for (i, s) in self.folk.iter_mut().enumerate() {
                    if i != from {
                        s.hear(self.now, &f[MARK..]);
                    }
                }
                if from != usize::MAX {
                    self.gate(&f[MARK..]);
                }
            }
        }

        fn run(&mut self, until: impl Fn(&Town) -> bool) {
            for _ in 0..200_000 {
                if until(self) {
                    return;
                }
                self.step();
            }
            panic!("it never happened; it is {} s", self.now / SECOND);
        }

        fn wait(&mut self, time: u64) {
            let end = self.now + time;
            while self.now < end {
                self.step();
            }
        }

        fn say(&mut self, who: usize, line: u32, bytes: &[u8]) {
            let mut left = bytes;
            for _ in 0..400_000 {
                if left.is_empty() {
                    return;
                }
                let t = &mut self.folk[who].line(line).unwrap().tcp;
                let n = t.room().min(left.len());
                t.give(&left[..n]);
                left = &left[n..];
                self.step();
            }
            panic!("could not say everything");
        }

        fn hear(&mut self, who: usize, line: u32, bytes: usize) -> Vec<u8> {
            let mut got = Vec::new();
            for _ in 0..400_000 {
                let t = &mut self.folk[who].line(line).unwrap().tcp;
                while t.has_waiting() {
                    let n = t.waiting().len();
                    got.extend_from_slice(t.waiting());
                    t.taken(n);
                }
                if got.len() >= bytes {
                    return got;
                }
                self.step();
            }
            panic!("heard only {} of {bytes}", got.len());
        }
    }

    const FREE: Place = Place { ip: ANY, port: 0 };
    fn own(t: &Town, i: usize) -> Ip {
        t.folk[i].lease().unwrap().ip
    }

    #[test]
    fn two_computers_find_addresses_and_talk() {
        for loss in [0, 500] {
            let mut t = Town::housed(2);
            t.loss = loss;
            let (door, at) = t.folk[1].open_door(Place { ip: ANY, port: 80 }).unwrap();
            assert_eq!(at.port, 80);
            let there = Place { ip: own(&t, 1), port: 80 };
            let now = t.now;
            let a = t.folk[0].call(now, there, FREE).unwrap();
            let mut b = None;
            for _ in 0..10_000 {
                t.step();
                b = b.or_else(|| t.folk[1].visitor(door));
                if b.is_some() {
                    break;
                }
            }
            let b = b.unwrap();
            assert!(t.folk[1].visitor(door).is_none());
            let text: Vec<u8> = (0..300_000u32).map(|i| (i * 31 >> 3) as u8).collect();
            t.say(0, a, &text[..200_000]);
            assert!(t.hear(1, b, 200_000) == text[..200_000]);
            t.say(1, b, &text);
            assert!(t.hear(0, a, text.len()) == text);
            t.folk[0].leave(a);
            t.run(|t| t.folk[1].lines[&b].tcp.has_ended());
            t.folk[1].leave(b);
            t.run(|t| t.folk.iter().all(|s| s.lines.is_empty()));
            assert!(t.folk.iter().all(|s| s.ends.is_empty()));
        }
    }

    #[test]
    fn a_shut_door_turns_callers_away_until_it_opens() {
        let mut s = Sky::new(None, [5, 6]);
        let (door, at) = s.open_door(Place { ip: HERE, port: 0 }).unwrap();
        s.shut_door(door, true);
        let there = Place { ip: HERE, port: at.port };
        let a = s.call(5, there, FREE).unwrap();
        s.tick(5);
        assert_eq!(s.line(a).unwrap().tcp.trouble(), Some(Trouble::Refused));
        s.leave(a);
        assert_eq!(s.open_door(at), Err(No::PortTaken));
        let own = s.call(6, Place { ip: HERE, port: 9 }, at).unwrap();
        assert_eq!(s.line(own).unwrap().here, at);
        s.shut_door(door, false);
        let b = s.call(7, there, FREE).unwrap();
        s.tick(7);
        assert!(s.line(b).unwrap().tcp.is_open() && s.visitor(door).is_some());
    }

    #[test]
    fn a_line_that_ends_where_it_starts_talks_to_itself() {
        let mut s = Sky::new(None, [5, 7]);
        let at = Place { ip: HERE, port: 4000 };
        let a = s.call(5, at, at).unwrap();
        s.tick(5);
        s.line(a).unwrap().tcp.give(b"echo");
        s.tick(6);
        let line = s.line(a).unwrap();
        assert!(line.tcp.is_open() && line.tcp.waiting() == b"echo");
        line.tcp.taken(4);
        line.tcp.finish();
        s.tick(7);
        assert!(s.line(a).unwrap().tcp.has_ended());
    }

    #[test]
    fn a_computer_talks_to_itself_without_a_card() {
        let mut s = Sky::new(None, [3, 3]);
        let (door, at) = s.open_door(Place { ip: ANY, port: 0 }).unwrap();
        assert_eq!(s.open_door(at), Err(No::PortTaken));
        assert_eq!(s.call(5, Place { ip: [10, 0, 0, 1], port: 80 }, FREE), Err(No::NoNetwork));
        let a = s.call(5, Place { ip: HERE, port: at.port }, FREE).unwrap();
        s.tick(5);
        let b = s.visitor(door).expect("one tick is enough");
        let text = vec![9u8; 200_000];
        s.line(a).unwrap().tcp.give(&text);
        let mut got = 0;
        for now in 6..1000 {
            s.tick(now);
            let t = &mut s.line(b).unwrap().tcp;
            while t.has_waiting() {
                let n = t.waiting().len();
                got += n;
                t.taken(n);
            }
        }
        assert_eq!(got, text.len());
        assert_eq!(s.lines[&b].there, s.lines[&a].here);
        s.close_door(door);
        let c = s.call(1000, Place { ip: HERE, port: at.port }, FREE).unwrap();
        s.tick(1000);
        assert_eq!(s.line(c).unwrap().tcp.trouble(), Some(Trouble::Refused));
        assert!(s.next_frame().is_none(), "nothing of it leaves the computer");
    }

    #[test]
    fn names_are_asked_once_and_remembered() {
        let mut t = Town::housed(1);
        for round in 0..3 {
            let now = t.now;
            let id = t.folk[0].ask(now, "Far.Example.");
            t.run(|t| t.folk[0].asks[&id].result.is_some());
            assert_eq!(t.folk[0].asked(id), Some(Ok(vec![[93, 184, 216, 34]])));
            assert_eq!(t.names_asked, 1, "round {round}");
        }
        t.wait(301 * SECOND);
        for (name, result, asked) in [("far.example", Ok(vec![[93, 184, 216, 34]]), 1), ("nowhere.example", Err(No::NoSuchName), 1), ("mute.example", Err(No::NoNamers), 4), ("broken.example", Err(No::NoNamers), 4), ("big.example", Ok(vec![[8, 8, 8, 8]]), 1), ("1.2.3.4", Ok(vec![[1, 2, 3, 4]]), 0), ("localhost", Ok(vec![HERE]), 0), ("no spaces", Err(No::NoSuchName), 0)] {
            let before = t.names_asked;
            let (now, id) = (t.now, t.folk[0].ids + 1);
            assert_eq!(t.folk[0].ask(now, name), id);
            t.run(|t| t.folk[0].asks[&id].result.is_some());
            assert_eq!(t.folk[0].asked(id), Some(result), "{name}");
            assert_eq!(t.names_asked - before, asked, "{name}");
            assert!(t.now - now < 12 * SECOND, "{name}: {} ms", (t.now - now) / MS);
        }
        t.run(|t| t.folk[0].lines.is_empty());
    }

    #[test]
    fn programs_that_ask_this_computer_for_names_get_them() {
        let mut t = Town::housed(1);
        let (post, at) = t.folk[0].open_post(FREE).unwrap();
        for (name, found) in [("far.example", Some([93, 184, 216, 34])), ("localhost", Some(HERE)), ("none.example", None)] {
            let q = dns::question(4321, name);
            let now = t.now;
            t.folk[0].send_letter(now, post, Place { ip: HERE, port: 53 }, &q).unwrap();
            t.run(|t| t.folk[0].first_letter(post).is_some());
            let l = t.folk[0].first_letter(post).unwrap().clone();
            t.folk[0].letter_read(post);
            assert_eq!(l.from, Place { ip: HERE, port: 53 });
            match (dns::read(&l.data.unwrap(), 4321, name), found) {
                (Some(Answer::Found(ips, _)), Some(ip)) => assert_eq!(ips, [ip]),
                (Some(Answer::Nothing(_)), None) => {}
                other => panic!("{name}: {other:?}"),
            }
        }
        assert!(at.port >= 49152 && t.folk[0].relays.is_empty());
        let mut lone = Sky::new(None, [0, 0]);
        let (post, _) = lone.open_post(FREE).unwrap();
        lone.send_letter(1, post, Place { ip: HERE, port: 53 }, &dns::question(1, "far.example")).unwrap();
        lone.tick(1);
        let l = lone.first_letter(post).unwrap().data.clone().unwrap();
        assert_eq!(dns::read(&l, 1, "far.example"), Some(Answer::Unable), "without a network the answer is a quick no");
    }

    #[test]
    fn letters_arrive_and_closed_ports_say_so() {
        let mut t = Town::housed(2);
        let (b, _) = t.folk[1].open_post(Place { ip: ANY, port: 5000 }).unwrap();
        assert_eq!(t.folk[1].open_post(Place { ip: ANY, port: 5000 }).err(), Some(No::PortTaken));
        let mine = own(&t, 1);
        assert_eq!(t.folk[1].open_post(Place { ip: mine, port: 5000 }).err(), Some(No::PortTaken));
        let (a, from) = t.folk[0].open_post(FREE).unwrap();
        let to = own(&t, 1);
        let now = t.now;
        for n in [0usize, 1, 1472] {
            t.folk[0].send_letter(now, a, Place { ip: to, port: 5000 }, &vec![n as u8; n]).unwrap();
        }
        assert_eq!(t.folk[0].send_letter(now, a, Place { ip: to, port: 5000 }, &[0; 1473]), Err(No::TooMany));
        t.wait(SECOND / 10);
        for n in [0usize, 1, 1472] {
            assert_eq!(t.folk[1].first_letter(b), Some(&Letter { from: Place { ip: own(&t, 0), port: from.port }, data: Some(vec![n as u8; n]) }));
            t.folk[1].letter_read(b);
        }
        let now = t.now;
        t.folk[0].send_letter(now, a, Place { ip: to, port: 5001 }, b"anyone?").unwrap();
        t.wait(SECOND / 10);
        assert_eq!(t.folk[0].first_letter(a), Some(&Letter { from: Place { ip: to, port: 5001 }, data: None }));
        t.folk[0].letter_read(a);
        t.folk[0].send_letter(now, a, Place { ip: EVERYONE, port: 5000 }, b"all").unwrap();
        t.wait(SECOND / 10);
        assert_eq!(t.folk[1].first_letter(b).unwrap().data.as_deref(), Some(&b"all"[..]));
        let me = own(&t, 0);
        for (from, whom) in [(HERE, to), (me, HERE)] {
            let (id, _) = t.folk[0].open_post(Place { ip: from, port: 0 }).unwrap();
            assert_eq!(t.folk[0].send_letter(now, id, Place { ip: whom, port: 5000 }, b"x"), Err(No::NoWay), "{from:?} to {whom:?}");
        }
        for _ in 0..1000 {
            let now = t.now;
            t.folk[0].send_letter(now, a, Place { ip: to, port: 5000 }, &[1; 1000]).unwrap();
            t.step();
        }
        assert!(t.folk[1].posts[&b].letters.len() <= MOST_LETTERS && t.folk[1].posts[&b].bytes <= MOST_LETTER_BYTES);
    }

    #[test]
    fn knocking() {
        let mut t = Town::housed(1);
        for (ip, good) in [(GATE, true), (HERE, true), (own(&t, 0), true), ([10, 0, 2, 99], false), ([93, 184, 216, 34], false)] {
            let now = t.now;
            let id = t.folk[0].knock(now, ip).unwrap();
            t.run(|t| t.folk[0].knocks[&id].result.is_some());
            let r = t.folk[0].knocked(id).unwrap();
            assert_eq!(r.is_ok(), good, "{ip:?}: {r:?}");
        }
        assert_eq!(t.folk[0].knock(0, EVERYONE), Err(No::NoWay));
    }

    #[test]
    fn a_computer_that_is_not_there_is_reported_soon() {
        let mut t = Town::housed(1);
        let now = t.now;
        let id = t.folk[0].call(now, Place { ip: [10, 0, 2, 200], port: 80 }, FREE).unwrap();
        t.run(|t| t.folk[0].lines[&id].tcp.trouble().is_some());
        assert_eq!(t.folk[0].lines[&id].tcp.trouble(), Some(Trouble::Unreachable));
        assert!(t.folk[0].take_news() && !t.folk[0].take_news(), "whoever waits is told at once");
        assert!(t.now - now < 5 * SECOND, "{} ms", (t.now - now) / MS);
        t.folk[0].leave(id);
        t.wait(MS);
        assert!(t.folk[0].lines.is_empty());
    }

    #[test]
    fn a_lost_address_ends_what_used_it() {
        let mut t = Town::housed(2);
        let (_, _) = t.folk[1].open_door(Place { ip: ANY, port: 80 }).unwrap();
        let there = Place { ip: own(&t, 1), port: 80 };
        let now = t.now;
        let a = t.folk[0].call(now, there, FREE).unwrap();
        t.run(|t| t.folk[0].lines[&a].tcp.is_open());
        t.deaf_gate = true;
        t.wait(3000 * SECOND);
        assert!(t.folk[0].lease().is_some() && t.folk[0].lines[&a].tcp.trouble().is_none(), "nothing happens before the lease ends");
        t.wait(700 * SECOND);
        assert!(t.folk[0].lease().is_none() && t.folk[0].lines[&a].tcp.trouble() == Some(Trouble::Broken));
        t.deaf_gate = false;
        t.run(|t| t.folk.iter().all(|s| s.lease().is_some()));
        let now = t.now;
        t.folk[0].cable(now, false);
        assert!(t.folk[0].lease().is_some(), "a cable may come back");
        assert_eq!(t.folk[0].call(now, there, FREE), Err(No::NoNetwork));
    }

    #[test]
    fn a_door_that_closes_sends_away_who_still_waits() {
        let mut s = Sky::new(None, [5, 8]);
        let (door, at) = s.open_door(Place { ip: HERE, port: 0 }).unwrap();
        let there = Place { ip: HERE, port: at.port };
        let (a, b) = (s.call(5, there, FREE).unwrap(), s.call(5, there, FREE).unwrap());
        s.tick(5);
        let inside = s.visitor(door).unwrap();
        s.close_door(door);
        s.tick(6);
        let ended = |s: &mut Sky, id| s.line(id).unwrap().tcp.trouble().is_some();
        assert!(ended(&mut s, a) != ended(&mut s, b), "one was let in and one was not");
        assert!(!ended(&mut s, inside), "who is inside stays");
    }

    #[test]
    fn there_is_an_end_to_how_many_can_talk() {
        let mut s = Sky::new(None, [5, 9]);
        for i in 0..MOST_LINES {
            assert!(s.call(5, Place { ip: HERE, port: 9 }, FREE).is_ok(), "{i}");
        }
        assert_eq!(s.call(5, Place { ip: HERE, port: 9 }, FREE), Err(No::TooMany));
    }

    #[test]
    fn nobody_can_flood_a_door() {
        let mut t = Town::housed(1);
        t.folk[0].open_door(Place { ip: ANY, port: 80 }).unwrap();
        let me = own(&t, 0);
        let mac = t.folk[0].mac.unwrap();
        for i in 0..5000u32 {
            let from = ([10, 0, 2, 100 + (i % 100) as u8], 1024 + i as u16);
            let mut out = start_ip(60);
            Segment { seq: i, syn: true, window: 100, ..Segment::default() }.write(&mut out, from, (me, 80), (&[], &[]));
            finish_ip(&mut out, from.0, me, TCP);
            address(&mut out, mac, [2, 7, 7, 7, 7, 7], IPV4);
            let now = t.now;
            t.folk[0].hear(now, &out[MARK..]);
            assert!(t.folk[0].lines.len() <= MOST_HALF_OPEN);
        }
        let before = t.now;
        t.run(|t| t.folk[0].lines.is_empty());
        assert!(t.now - before < 300 * SECOND, "half-open calls are given up after {} s", (t.now - before) / SECOND);
    }

    #[test]
    fn strangers_do_not_change_what_is_known() {
        let mut t = Town::housed(1);
        let now = t.now;
        let id = t.folk[0].knock(now, GATE).unwrap();
        t.run(|t| t.folk[0].knocks[&id].result.is_some());
        assert_eq!(t.folk[0].near.iter().find(|n| n.ip == GATE).unwrap().mac, Some(GATE_MAC));
        let evil = [2, 6, 6, 6, 6, 6];
        for asks in [true, false] {
            let f = Arp { asks, from: (evil, GATE), to: [10, 0, 2, 77] }.write(EVERY_CARD);
            t.folk[0].hear(now, &f[MARK..]);
        }
        assert_eq!(t.folk[0].near.iter().find(|n| n.ip == GATE).unwrap().mac, Some(GATE_MAC), "news not meant for us is not believed");
        let outside = write_udp(Place { ip: HERE, port: 9 }, Place { ip: HERE, port: 53 }, &dns::question(1, "far.example"));
        let mut f = outside.clone();
        address(&mut f, t.folk[0].mac.unwrap(), evil, IPV4);
        t.folk[0].hear(now, &f[MARK..]);
        assert!(t.folk[0].relays.is_empty() && t.folk[0].inner.is_empty(), "nobody outside can speak as this computer");
        let id = t.folk[0].ask(now, "far.example");
        t.folk[0].tick(now);
        let (number, port, server) = { let q = &t.folk[0].asks[&id]; (q.id, q.port, q.server) };
        let lie = dns::tests::respond(&dns::question(number, "far.example"), 0, &[(&[0xC0, 12], 1, 300, &[6, 6, 6, 6])]);
        let me = own(&t, 0);
        for (from, to, believed) in [([10, 0, 2, 66], port, false), (server, port ^ 1, false), (server, port, true)] {
            let mut f = write_udp(Place { ip: from, port: 53 }, Place { ip: me, port: to }, &lie);
            address(&mut f, t.folk[0].mac.unwrap(), evil, IPV4);
            t.folk[0].hear(now, &f[MARK..]);
            assert_eq!(t.folk[0].asks[&id].result.is_some(), believed, "an answer from {from:?} to {to}");
        }
    }

    #[test]
    fn damaged_frames_never_panic_or_grow_without_end() {
        let mut t = Town::housed(2);
        let (door, _) = t.folk[1].open_door(Place { ip: ANY, port: 80 }).unwrap();
        t.folk[1].open_post(Place { ip: ANY, port: 5000 }).unwrap();
        let there = Place { ip: own(&t, 1), port: 80 };
        let now = t.now;
        let a = t.folk[0].call(now, there, FREE).unwrap();
        t.run(|t| t.folk[0].lines[&a].tcp.is_open());
        t.say(0, a, &[5; 10_000]);
        t.folk[0].ask(now, "far.example");
        t.folk[0].knock(now, there.ip).unwrap();
        t.wait(SECOND / 5);
        let seen = t.seen.clone();
        let mac = t.folk[1].mac.unwrap();
        let mut c = Chance::new([6, 6]);
        let s = &mut t.folk[1];
        let mut now = t.now;
        for i in 0..150_000 {
            let mut f = seen[c.below(seen.len() as u32) as usize].clone();
            f[MARK..MARK + 6].copy_from_slice(&mac);
            for _ in 0..c.below(4) {
                let at = MARK + 6 + c.below((f.len() - MARK - 6).min(90) as u32) as usize;
                f[at] = c.next() as u8;
            }
            if c.below(8) == 0 {
                f.truncate(MARK + c.below((f.len() - MARK) as u32) as usize);
            }
            if f.len() > HEAD + 40 && c.below(4) != 0 && f[HEAD] == 0x45 {
                f[HEAD + 10..HEAD + 12].fill(0);
                let sum = checksum(&f[HEAD..HEAD + 20]);
                f[HEAD + 10..HEAD + 12].copy_from_slice(&sum.to_be_bytes());
                let total = (be16(&f, HEAD + 2) as usize).min(f.len() - HEAD);
                let (protocol, offset) = (f[HEAD + 9], match f[HEAD + 9] { TCP => 16, UDP => 6, _ => 2 });
                if total > 20 + offset + 2 {
                    let at = HEAD + 20;
                    f[at + offset..at + offset + 2].fill(0);
                    let mut sum = if protocol == ICMP { Sum::default() } else { Sum::about(ip_at(&f, HEAD + 12), ip_at(&f, HEAD + 16), protocol, total - 20) };
                    sum.add(&f[at..HEAD + total]);
                    let sum = sum.finish();
                    f[at + offset..at + offset + 2].copy_from_slice(&sum.to_be_bytes());
                }
            }
            s.hear(now, &f[MARK..]);
            if i % 16 == 0 {
                s.tick(now);
                while s.next_frame().is_some() {}
                assert!(s.due().is_none_or(|d| d > now), "{:?} at {now}", s.due());
                if let Some(v) = s.visitor(door) {
                    s.leave(v);
                }
                now += c.below(20_000) as u64;
            }
            assert!(s.lines.len() <= MOST_LINES && s.near.len() <= MOST_NEAR && s.inner.len() < 100 && s.relays.len() <= MOST_RELAYS);
        }
    }
}
