use crate::frames::{Ip, Sum, TCP, be16, be32};
use alloc::collections::VecDeque;
use alloc::vec::Vec;

pub const HEADER: usize = 20;
pub const ROOM: usize = 256 * 1024;
const SCALE: u8 = 3;
const LEAST_MSS: usize = 88;
const PLAIN_MSS: usize = 536;

const MS: u64 = 1000;
const SECOND: u64 = 1000 * MS;
const FIRST_TIMEOUT: u64 = SECOND;
const LEAST_TIMEOUT: u64 = 200 * MS;
const MOST_TIMEOUT: u64 = 60 * SECOND;
const LATE_ACK: u64 = 40 * MS;
const LEAST_PROBE: u64 = 10 * MS;
const LINGER: u64 = 60 * SECOND;
const IDLE: u64 = 2 * 3600 * SECOND;
const IDLE_AGAIN: u64 = 75 * SECOND;
const IDLE_TRIES: u32 = 9;
const PATIENCE: u64 = 300 * SECOND;
const CALL_TRIES: u32 = 6;
const TRIES: u32 = 12;
const CHALLENGES: u32 = 10;
const DUPLICATES: u32 = 3;
const MOST_PARTS: usize = 64;

fn after(a: u32, b: u32) -> bool {
    (a.wrapping_sub(b) as i32) > 0
}

fn until(a: u32, b: u32) -> bool {
    !after(a, b)
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Segment {
    pub seq: u32,
    pub ack: Option<u32>,
    pub syn: bool,
    pub fin: bool,
    pub rst: bool,
    pub push: bool,
    pub window: u16,
    pub mss: Option<u16>,
    pub scale: Option<u8>,
    pub picks: bool,
    pub kept: [(u32, u32); 3],
    pub kept_count: usize,
}

impl Segment {
    pub fn read<'a>(from: Ip, to: Ip, b: &'a [u8]) -> Option<(u16, u16, Segment, &'a [u8])> {
        if b.len() < HEADER {
            return None;
        }
        let header = (b[12] >> 4) as usize * 4;
        if header < HEADER || header > b.len() {
            return None;
        }
        let mut sum = Sum::about(from, to, TCP, b.len());
        sum.add(b);
        if sum.finish() != 0 {
            return None;
        }
        let flags = b[13];
        let mut s = Segment {
            seq: be32(b, 4),
            ack: (flags & 16 != 0).then(|| be32(b, 8)),
            fin: flags & 1 != 0,
            syn: flags & 2 != 0,
            rst: flags & 4 != 0,
            push: flags & 8 != 0,
            window: be16(b, 14),
            ..Segment::default()
        };
        let mut options = &b[HEADER..header];
        while let Some(&kind) = options.first() {
            if kind == 0 {
                break;
            }
            if kind == 1 {
                options = &options[1..];
                continue;
            }
            let length = *options.get(1)? as usize;
            if length < 2 || length > options.len() {
                return None;
            }
            let body = &options[2..length];
            match (kind, body.len()) {
                (2, 2) if s.syn => s.mss = Some(be16(body, 0)),
                (3, 1) if s.syn => s.scale = Some(body[0].min(14)),
                (4, 0) if s.syn => s.picks = true,
                (5, n) if n % 8 == 0 => {
                    for pair in body.chunks_exact(8).take(s.kept.len()) {
                        s.kept[s.kept_count] = (be32(pair, 0), be32(pair, 4));
                        s.kept_count += 1;
                    }
                }
                _ => {}
            }
            options = &options[length..];
        }
        Some((be16(b, 0), be16(b, 2), s, &b[header..]))
    }

    pub fn write(&self, out: &mut Vec<u8>, from: (Ip, u16), to: (Ip, u16), data: (&[u8], &[u8])) {
        let at = out.len();
        out.extend_from_slice(&from.1.to_be_bytes());
        out.extend_from_slice(&to.1.to_be_bytes());
        out.extend_from_slice(&self.seq.to_be_bytes());
        out.extend_from_slice(&self.ack.unwrap_or(0).to_be_bytes());
        let flags = self.fin as u8 | (self.syn as u8) << 1 | (self.rst as u8) << 2 | (self.push as u8) << 3 | (self.ack.is_some() as u8) << 4;
        out.extend_from_slice(&[0, flags]);
        out.extend_from_slice(&self.window.to_be_bytes());
        out.extend_from_slice(&[0; 4]);
        if let Some(mss) = self.mss {
            out.extend_from_slice(&[2, 4, (mss >> 8) as u8, mss as u8]);
        }
        if let Some(scale) = self.scale {
            out.extend_from_slice(&[1, 3, 3, scale]);
        }
        if self.picks {
            out.extend_from_slice(&[1, 1, 4, 2]);
        }
        if self.kept_count != 0 {
            out.extend_from_slice(&[1, 1, 5, 2 + 8 * self.kept_count as u8]);
            for (left, right) in &self.kept[..self.kept_count] {
                out.extend_from_slice(&left.to_be_bytes());
                out.extend_from_slice(&right.to_be_bytes());
            }
        }
        out[at + 12] = (((out.len() - at) / 4) << 4) as u8;
        out.extend_from_slice(data.0);
        out.extend_from_slice(data.1);
        let mut sum = Sum::about(from.0, to.0, TCP, out.len() - at);
        sum.add(&out[at..]);
        let sum = sum.finish();
        out[at + 16..at + 18].copy_from_slice(&sum.to_be_bytes());
    }

    pub fn length(&self, data: usize) -> u32 {
        data as u32 + self.syn as u32 + self.fin as u32
    }

    pub fn refusal(&self, data: usize) -> Option<Segment> {
        if self.rst {
            return None;
        }
        Some(match self.ack {
            Some(ack) => Segment { seq: ack, rst: true, ..Segment::default() },
            None => Segment { seq: 0, ack: Some(self.seq.wrapping_add(self.length(data))), rst: true, ..Segment::default() },
        })
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Trouble {
    Refused,
    Broken,
    Silent,
    Unreachable,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Stage {
    Calling,
    Answering,
    Open,
    Lingering,
    Over,
}

#[derive(Clone, Copy, Debug)]
struct Sent {
    seq: u32,
    data: u32,
    syn: bool,
    fin: bool,
    at: u64,
    tries: u32,
    kept: bool,
    lost: bool,
}

impl Sent {
    fn length(&self) -> u32 {
        self.data + self.syn as u32 + self.fin as u32
    }

    fn end(&self) -> u32 {
        self.seq.wrapping_add(self.length())
    }

    fn flying(&self) -> bool {
        !self.kept && !self.lost
    }
}

#[derive(Debug)]
struct Pace {
    window: f64,
    threshold: f64,
    peak: f64,
    since: Option<u64>,
    rise: f64,
    friendly: f64,
}

fn cube_root(n: f64) -> f64 {
    if n <= 0.0 {
        return 0.0;
    }
    let mut x = if n > 1.0 { n } else { 1.0 };
    for _ in 0..64 {
        let next = (2.0 * x + n / (x * x)) / 3.0;
        if next >= x {
            break;
        }
        x = next;
    }
    x
}

impl Pace {
    const KEEP: f64 = 0.7;
    const CURVE: f64 = 0.4;
    const LEAST: f64 = 2.0;

    fn new() -> Pace {
        Pace { window: 10.0, threshold: f64::MAX, peak: 0.0, since: None, rise: 0.0, friendly: 0.0 }
    }

    fn acknowledged(&mut self, now: u64, trip: u64, segments: f64) {
        if self.window < self.threshold {
            self.window += segments;
            return;
        }
        let since = *self.since.get_or_insert_with(|| {
            self.rise = cube_root((self.peak - self.window).max(0.0) / Pace::CURVE);
            self.peak = self.peak.max(self.window);
            self.friendly = self.window;
            now
        });
        let t = (now - since + trip) as f64 / SECOND as f64 - self.rise;
        let target = (Pace::CURVE * t * t * t + self.peak).clamp(self.window, self.window * 1.5);
        self.friendly += 3.0 * (1.0 - Pace::KEEP) / (1.0 + Pace::KEEP) * segments / self.window;
        self.window = (self.window + (target - self.window) * segments / self.window).max(self.friendly);
    }

    fn lost(&mut self) {
        self.peak = if self.window < self.peak { self.window * (1.0 + Pace::KEEP) / 2.0 } else { self.window };
        self.threshold = (self.window * Pace::KEEP).max(Pace::LEAST);
        self.window = self.threshold;
        self.since = None;
    }
}

#[derive(Debug)]
pub struct Tcp {
    stage: Stage,
    trouble: Option<Trouble>,
    farewell: Option<Segment>,

    una: u32,
    nxt: u32,
    started: bool,
    peer_window: u32,
    peer_most: u32,
    window_seq: u32,
    window_ack: u32,
    peer_scale: Option<u8>,
    offer: usize,
    mss: usize,
    picks: bool,
    out: VecDeque<u8>,
    sent: VecDeque<Sent>,
    ending: bool,
    end_sent: bool,
    ended_first: bool,

    next: u32,
    edge: u32,
    inbox: VecDeque<u8>,
    later: Vec<(u32, Vec<u8>)>,
    newest: Option<u32>,
    peer_end: Option<u32>,
    peer_ended: bool,
    deaf: bool,

    ack_now: bool,
    ack_at: Option<u64>,
    unsaid: usize,
    challenges: (u64, u32),

    trip: Option<u64>,
    wobble: u64,
    shortest: u64,
    timeout: u64,
    backoff: u32,
    base: u64,
    probed: bool,
    probe: bool,

    pace: Pace,
    recover: Option<(u32, bool)>,
    duplicates: u32,
    latest: Option<(u64, u32)>,
    latest_trip: u64,
    reorder_at: Option<u64>,

    persist_at: Option<u64>,
    persists: u32,
    heard: u64,
    idle_asked: u32,
    idle_at: u64,
    linger_until: u64,
}

impl Tcp {
    fn new(stage: Stage, now: u64, start: u32, offer: usize) -> Tcp {
        Tcp {
            stage,
            trouble: None,
            farewell: None,
            una: start,
            nxt: start,
            started: false,
            peer_window: 0,
            peer_most: 0,
            window_seq: 0,
            window_ack: 0,
            peer_scale: None,
            offer,
            mss: PLAIN_MSS.min(offer),
            picks: false,
            out: VecDeque::new(),
            sent: VecDeque::new(),
            ending: false,
            end_sent: false,
            ended_first: false,
            next: 0,
            edge: 0,
            inbox: VecDeque::new(),
            later: Vec::new(),
            newest: None,
            peer_end: None,
            peer_ended: false,
            deaf: false,
            ack_now: false,
            ack_at: None,
            unsaid: 0,
            challenges: (0, 0),
            trip: None,
            wobble: 0,
            shortest: u64::MAX,
            timeout: FIRST_TIMEOUT,
            backoff: 0,
            base: now,
            probed: false,
            probe: false,
            pace: Pace::new(),
            recover: None,
            duplicates: 0,
            latest: None,
            latest_trip: 0,
            reorder_at: None,
            persist_at: None,
            persists: 0,
            heard: now,
            idle_asked: 0,
            idle_at: now + IDLE,
            linger_until: 0,
        }
    }

    pub fn call(now: u64, start: u32, offer: usize) -> Tcp {
        Tcp::new(Stage::Calling, now, start, offer)
    }

    pub fn answer(now: u64, start: u32, offer: usize, s: &Segment) -> Tcp {
        let mut t = Tcp::new(Stage::Answering, now, start, offer);
        t.meet(s);
        t.peer_window = s.window as u32;
        t
    }

    fn meet(&mut self, s: &Segment) {
        self.next = s.seq.wrapping_add(1);
        self.edge = self.next;
        self.mss = (s.mss.map_or(PLAIN_MSS, |m| m as usize)).max(LEAST_MSS).min(self.offer);
        self.peer_scale = s.scale;
        self.picks = s.picks;
        self.window_seq = s.seq;
    }

    pub fn is_open(&self) -> bool {
        matches!(self.stage, Stage::Open | Stage::Lingering) || (self.stage == Stage::Over && self.trouble.is_none())
    }

    pub fn is_calling(&self) -> bool {
        self.stage == Stage::Calling
    }

    pub fn is_answering(&self) -> bool {
        self.stage == Stage::Answering
    }

    pub fn is_lingering(&self) -> bool {
        self.stage == Stage::Lingering
    }

    pub fn is_over(&self) -> bool {
        self.stage == Stage::Over && self.farewell.is_none()
    }

    pub fn trouble(&self) -> Option<Trouble> {
        self.trouble
    }

    pub fn may_give_way(&self, s: &Segment) -> bool {
        self.stage == Stage::Lingering && s.syn && s.ack.is_none() && !s.rst && after(s.seq, self.next)
    }

    pub fn past(&self) -> u32 {
        self.nxt
    }

    pub fn room(&self) -> usize {
        if self.ending || self.trouble.is_some() { 0 } else { ROOM - self.out.len().min(ROOM) }
    }

    pub fn give(&mut self, bytes: &[u8]) {
        if !self.ending && self.trouble.is_none() {
            self.out.extend(bytes);
        }
    }

    pub fn finish(&mut self) {
        self.ending = true;
    }

    pub fn deafen(&mut self) {
        self.deaf = true;
        if !self.inbox.is_empty() {
            self.abort();
        }
    }

    pub fn waiting(&self) -> &[u8] {
        self.inbox.as_slices().0
    }

    pub fn has_waiting(&self) -> bool {
        !self.inbox.is_empty()
    }

    pub fn taken(&mut self, bytes: usize) {
        self.inbox.drain(..bytes);
        let gain = self.open_edge().wrapping_sub(self.edge) as usize;
        if self.stage == Stage::Open && !self.peer_ended && gain >= 2 * self.mss.min(ROOM / 4) && (self.edge.wrapping_sub(self.next) as usize) < ROOM / 4 {
            self.ack_now = true;
        }
    }

    pub fn has_ended(&self) -> bool {
        self.peer_ended && self.inbox.is_empty()
    }

    pub fn unsent(&self) -> usize {
        self.out.len()
    }

    pub fn abort(&mut self) {
        if self.stage == Stage::Over {
            return;
        }
        if !matches!(self.stage, Stage::Calling) {
            self.farewell = Some(Segment { seq: self.nxt, ack: Some(self.next), rst: true, ..Segment::default() });
        }
        self.fail(Trouble::Broken);
    }

    pub fn fail(&mut self, why: Trouble) {
        if self.stage != Stage::Over {
            self.trouble = Some(why);
            self.stage = Stage::Over;
        }
        self.out.clear();
        self.sent.clear();
        self.later.clear();
    }

    pub fn unreachable(&mut self, seq: u32, refused: bool) {
        if self.stage == Stage::Calling && self.started && until(self.una, seq) && until(seq, self.nxt) {
            self.fail(if refused { Trouble::Refused } else { Trouble::Unreachable });
        }
    }

    pub fn shrink(&mut self, seq: u32, mss: usize) {
        if after(self.una, seq) || after(seq, self.nxt) || mss >= self.mss || mss < LEAST_MSS {
            return;
        }
        self.mss = mss;
        self.sent.iter_mut().filter(|s| s.data as usize > mss && !s.kept).for_each(|s| s.lost = true);
    }

    fn open_edge(&self) -> u32 {
        let free = ROOM - self.inbox.len().min(ROOM);
        let edge = self.next.wrapping_add(free as u32);
        if after(edge, self.edge) { edge } else { self.edge }
    }

    fn window(&self) -> u32 {
        self.edge.wrapping_sub(self.next)
    }

    fn challenge(&mut self, now: u64) {
        if now.saturating_sub(self.challenges.0) >= SECOND {
            self.challenges = (now, 0);
        }
        if self.challenges.1 < CHALLENGES {
            self.challenges.1 += 1;
            self.ack_now = true;
        }
    }

    pub fn hear(&mut self, now: u64, s: &Segment, data: &[u8]) -> Option<Segment> {
        match self.stage {
            Stage::Over => return s.refusal(data.len()),
            Stage::Calling => return self.hear_reply(now, s, data),
            _ => {}
        }
        let window = self.window();
        let ahead = s.seq.wrapping_sub(self.next);
        let length = s.length(data.len());
        let starts_inside = ahead < window || ahead == 0;
        let inside = if length == 0 { starts_inside } else { starts_inside || s.seq.wrapping_add(length - 1).wrapping_sub(self.next) < window };
        if s.rst && self.stage == Stage::Lingering {
            return None;
        }
        if s.rst {
            if ahead == 0 {
                self.fail(if self.stage == Stage::Answering { Trouble::Refused } else { Trouble::Broken });
            } else if inside {
                self.challenge(now);
            }
            return None;
        }
        if !inside {
            if self.stage == Stage::Lingering && s.fin {
                self.linger_until = now + LINGER;
            }
            if length == 0 { self.challenge(now) } else { self.ack_now = true }
            return None;
        }
        if s.syn {
            self.challenge(now);
            return None;
        }
        let ack = s.ack?;
        if self.stage == Stage::Answering {
            if !after(ack, self.una) || after(ack, self.nxt) {
                return s.refusal(data.len());
            }
            self.stage = Stage::Open;
            self.window_seq = s.seq.wrapping_sub(1);
        }
        if after(ack, self.nxt) || after(self.una.wrapping_sub(self.peer_most.max(65535)), ack) {
            self.challenge(now);
            return None;
        }
        self.heard = now;
        self.idle_asked = 0;
        self.idle_at = now + IDLE;
        self.hear_ack(now, s, ack, data.len());
        if self.stage == Stage::Over {
            return None;
        }
        if !data.is_empty() || s.fin {
            if self.deaf && !data.is_empty() {
                self.abort();
                return None;
            }
            self.hear_data(now, s, data);
        }
        self.settle(now);
        None
    }

    fn hear_reply(&mut self, now: u64, s: &Segment, data: &[u8]) -> Option<Segment> {
        if let Some(ack) = s.ack {
            if !self.started || ack != self.nxt {
                return s.refusal(data.len());
            }
        }
        if s.rst {
            if s.ack.is_some() {
                self.fail(Trouble::Refused);
            }
            return None;
        }
        if !s.syn {
            return None;
        }
        self.meet(s);
        self.heard = now;
        self.idle_at = now + IDLE;
        self.peer_window = s.window as u32;
        self.peer_most = self.peer_window;
        self.ack_now = true;
        match s.ack {
            Some(ack) => {
                self.stage = Stage::Open;
                self.window_ack = ack;
                self.hear_ack(now, s, ack, 0);
            }
            None => {
                self.stage = Stage::Answering;
                self.sent.iter_mut().for_each(|s| s.lost = true);
            }
        }
        None
    }

    fn hear_ack(&mut self, now: u64, s: &Segment, ack: u32, data: usize) {
        let window = (s.window as u32) << if s.syn || self.peer_scale.is_none() { 0 } else { self.peer_scale.unwrap_or(0) };
        let was_flying = self.flying();
        let mut delivered = 0u32;
        let (una, nxt) = (self.una, self.nxt);
        let mut best: Option<Sent> = None;
        let mut news = |sent: &Sent| {
            if best.is_none_or(|b| (sent.at, sent.end().wrapping_sub(una)) > (b.at, b.end().wrapping_sub(una))) {
                best = Some(*sent);
            }
        };
        if self.picks {
            for &(left, right) in &s.kept[..s.kept_count] {
                if !after(right, left) || after(una, left) || after(right, nxt) {
                    continue;
                }
                for sent in self.sent.iter_mut().filter(|x| !x.kept && until(left, x.seq) && until(x.end(), right)) {
                    sent.kept = true;
                    sent.lost = false;
                    delivered += sent.length();
                    news(sent);
                }
            }
        }
        let advanced = after(ack, self.una);
        if advanced {
            while let Some(front) = self.sent.front_mut() {
                if until(front.end(), ack) {
                    if !front.kept {
                        delivered += front.length();
                        news(front);
                    }
                    let Some(front) = self.sent.pop_front() else { break };
                    self.out.drain(..(front.data as usize).min(self.out.len()));
                } else {
                    if after(ack, front.seq) {
                        let part = ack.wrapping_sub(front.seq);
                        front.seq = ack;
                        front.data -= part;
                        delivered += part;
                        self.out.drain(..part as usize);
                    }
                    break;
                }
            }
            self.una = ack;
            self.base = now;
            self.backoff = 0;
            self.probed = false;
            self.probe = false;
            self.duplicates = 0;
        } else if ack == self.una && data == 0 && !s.fin && !self.sent.is_empty() && window == self.peer_window {
            self.duplicates += 1;
        }
        if after(s.seq, self.window_seq) || (s.seq == self.window_seq && until(self.window_ack, ack)) {
            self.peer_window = window;
            self.peer_most = self.peer_most.max(window);
            self.window_seq = s.seq;
            self.window_ack = ack;
        }
        if let Some(b) = best {
            let trip = (now - b.at).max(1);
            if b.tries == 1 {
                self.measure(trip);
            }
            if b.tries == 1 || trip >= self.shortest {
                self.latest_trip = trip;
                if self.latest.is_none_or(|(at, end)| b.at > at || (b.at == at && after(b.end(), end))) {
                    self.latest = Some((b.at, b.end()));
                }
            }
        }
        self.recover = self.recover.filter(|&(point, _)| after(point, self.una));
        let recovering = self.recover.is_some_and(|(_, again)| !again);
        if !recovering {
            if delivered != 0 && was_flying as f64 * 2.0 >= self.pace.window * self.mss as f64 {
                self.pace.acknowledged(now, self.trip.unwrap_or(0), delivered as f64 / self.mss as f64);
            }
        }
        if !self.picks && (self.duplicates == DUPLICATES || (recovering && advanced)) {
            if let Some(front) = self.sent.front_mut() {
                front.lost = true;
            }
        }
        self.look_for_losses(now);
    }

    fn measure(&mut self, trip: u64) {
        self.shortest = self.shortest.min(trip);
        match self.trip {
            None => {
                self.trip = Some(trip);
                self.wobble = trip / 2;
            }
            Some(old) => {
                self.wobble = (3 * self.wobble + old.abs_diff(trip)) / 4;
                self.trip = Some((7 * old + trip) / 8);
            }
        }
        self.timeout = (self.trip.unwrap_or(0) + (4 * self.wobble).max(MS)).clamp(LEAST_TIMEOUT, MOST_TIMEOUT);
    }

    fn look_for_losses(&mut self, now: u64) {
        self.reorder_at = None;
        if self.picks {
            if let Some((at, end)) = self.latest {
                let kept = self.sent.iter().filter(|s| s.kept).count();
                let slack = if kept >= DUPLICATES as usize { 0 } else { self.shortest.min(self.latest_trip) / 4 };
                for s in self.sent.iter_mut().filter(|s| s.flying()) {
                    if s.at < at || (s.at == at && after(end, s.end())) {
                        let due = s.at + self.latest_trip + slack;
                        if now >= due {
                            s.lost = true;
                        } else {
                            self.reorder_at = Some(self.reorder_at.map_or(due, |r| r.min(due)));
                        }
                    }
                }
            }
        }
        if self.recover.is_none() && self.sent.iter().any(|s| s.lost) && self.started && self.stage != Stage::Answering {
            self.recover = Some((self.nxt, false));
            self.pace.lost();
        }
    }

    fn hear_data(&mut self, now: u64, s: &Segment, data: &[u8]) {
        let mut seq = s.seq;
        let end = s.seq.wrapping_add(data.len() as u32);
        let mut data = data;
        if after(self.next, seq) {
            let old = (self.next.wrapping_sub(seq) as usize).min(data.len());
            data = &data[old..];
            seq = seq.wrapping_add(old as u32);
            self.ack_now = true;
        }
        let room = self.edge.wrapping_sub(seq) as usize;
        let cut = data.len() > room;
        if cut {
            data = &data[..room];
            self.ack_now = true;
        }
        if s.fin && !cut && self.peer_end.is_none() {
            self.peer_end = Some(end);
        }
        if self.peer_ended {
            self.ack_now = true;
            return;
        }
        if seq == self.next {
            let had_gaps = !self.later.is_empty();
            self.inbox.extend(data);
            self.next = self.next.wrapping_add(data.len() as u32);
            self.join();
            self.unsaid += data.len();
            if had_gaps || self.unsaid >= 2 * self.mss {
                self.ack_now = true;
            } else if !data.is_empty() && self.ack_at.is_none() {
                self.ack_at = Some(now + LATE_ACK);
            }
        } else {
            self.ack_now = true;
            self.newest = Some(seq);
            self.keep(seq, data);
        }
        if self.peer_end == Some(self.next) {
            self.peer_ended = true;
            self.next = self.next.wrapping_add(1);
            if !after(self.edge, self.next) {
                self.edge = self.next;
            }
            self.ack_now = true;
        }
    }

    fn keep(&mut self, seq: u32, data: &[u8]) {
        if data.is_empty() {
            return;
        }
        let base = self.next;
        let far = |s: u32| s.wrapping_sub(base);
        let (from, to) = (far(seq), far(seq) + data.len() as u32);
        let first = self.later.partition_point(|(s, d)| far(*s) + (d.len() as u32) < from);
        let last = self.later.partition_point(|(s, _)| far(*s) <= to);
        if first == last {
            if self.later.len() < MOST_PARTS {
                self.later.insert(first, (seq, data.to_vec()));
            }
            return;
        }
        if last == first + 1 && far(self.later[first].0) <= from {
            let (start, part) = &mut self.later[first];
            let have = far(*start) + part.len() as u32;
            if have < to {
                part.extend_from_slice(&data[(have - from) as usize..]);
            }
            return;
        }
        let start = from.min(far(self.later[first].0));
        let end = to.max(self.later[last - 1..last].iter().map(|(s, d)| far(*s) + d.len() as u32).max().unwrap_or(to));
        let mut whole = Vec::new();
        whole.resize((end - start) as usize, 0);
        for (s, d) in self.later.drain(first..last) {
            let at = (far(s) - start) as usize;
            whole[at..at + d.len()].copy_from_slice(&d);
        }
        let at = (from - start) as usize;
        whole[at..at + data.len()].copy_from_slice(data);
        self.later.insert(first, (base.wrapping_add(start), whole));
    }

    fn join(&mut self) {
        while let Some((seq, data)) = self.later.first() {
            if after(*seq, self.next) {
                break;
            }
            let old = self.next.wrapping_sub(*seq) as usize;
            if old < data.len() {
                self.inbox.extend(&data[old..]);
                self.next = self.next.wrapping_add((data.len() - old) as u32);
            }
            self.later.remove(0);
        }
    }

    fn end_acknowledged(&self) -> bool {
        self.end_sent && self.una == self.nxt
    }

    fn settle(&mut self, now: u64) {
        if self.stage != Stage::Open {
            return;
        }
        if self.end_acknowledged() && self.peer_ended {
            if self.ended_first {
                self.stage = Stage::Lingering;
                self.linger_until = now + LINGER;
            } else {
                self.stage = Stage::Over;
            }
        }
    }

    fn flying(&self) -> usize {
        self.sent.iter().filter(|s| s.flying()).map(|s| s.length() as usize).sum()
    }

    fn unsent_bytes(&self) -> usize {
        self.out.len() - self.sent.iter().map(|s| s.data as usize).sum::<usize>()
    }

    fn tick(&mut self, now: u64) {
        if self.stage == Stage::Lingering && now >= self.linger_until {
            self.stage = Stage::Over;
            return;
        }
        if self.stage == Stage::Open && self.deaf && self.end_acknowledged() && now >= self.heard.max(self.base) + LINGER {
            self.fail(Trouble::Silent);
            return;
        }
        if self.reorder_at.is_some_and(|at| now >= at) {
            self.look_for_losses(now);
        }
        if !self.sent.is_empty() {
            if now >= self.base + self.wait() {
                let tries = if matches!(self.stage, Stage::Calling | Stage::Answering) { CALL_TRIES } else { TRIES };
                self.backoff += 1;
                if self.backoff > tries {
                    self.fail(Trouble::Silent);
                    return;
                }
                if self.sent.front().is_some_and(|s| s.kept) {
                    self.sent.iter_mut().for_each(|s| s.kept = false);
                }
                self.sent.iter_mut().filter(|s| !s.kept).for_each(|s| s.lost = true);
                if self.backoff == 1 && self.stage == Stage::Open {
                    self.pace.lost();
                }
                self.pace.window = 1.0;
                self.recover = Some((self.nxt, true));
                self.base = now;
                self.latest = None;
                self.reorder_at = None;
            } else if self.probe_at().is_some_and(|at| now >= at) {
                self.probed = true;
                self.probe = true;
            }
        }
        if self.persist_at.is_some_and(|at| now >= at) {
            if now >= self.heard + PATIENCE {
                self.fail(Trouble::Silent);
                return;
            }
            self.persists += 1;
            self.persist_at = Some(now + (self.timeout << self.persists.min(9)).min(MOST_TIMEOUT));
            self.probe = true;
        }
        if self.stage == Stage::Open && now >= self.idle_at {
            self.idle_asked += 1;
            if self.idle_asked > IDLE_TRIES {
                self.fail(Trouble::Silent);
                return;
            }
            self.idle_at = now + IDLE_AGAIN;
            self.probe = true;
        }
    }

    fn wait(&self) -> u64 {
        (self.timeout << self.backoff.min(9)).min(MOST_TIMEOUT)
    }

    fn probe_at(&self) -> Option<u64> {
        let trip = self.trip?;
        if self.probed || self.backoff != 0 || !self.picks || self.stage != Stage::Open || self.recover.is_some() {
            return None;
        }
        let last = self.sent.back().filter(|s| s.flying())?;
        let late = if self.sent.len() == 1 { LATE_ACK * 2 } else { 0 };
        let at = last.at + (2 * trip).max(LEAST_PROBE) + late;
        (at < self.base + self.wait()).then_some(at)
    }

    pub fn due(&self) -> Option<u64> {
        if self.farewell.is_some() || self.ack_now || self.probe {
            return Some(0);
        }
        match self.stage {
            Stage::Over => return None,
            Stage::Lingering => return Some(self.ack_at.map_or(self.linger_until, |a| a.min(self.linger_until))),
            _ => {}
        }
        let again = (!self.sent.is_empty()).then(|| self.base + self.wait());
        let goodbye = (self.stage == Stage::Open && self.deaf && self.end_acknowledged()).then(|| self.heard.max(self.base) + LINGER);
        let idle = (self.stage == Stage::Open).then_some(self.idle_at);
        let first = (!self.started).then_some(0);
        [again, self.probe_at(), self.ack_at, self.reorder_at, self.persist_at, goodbye, idle, first].into_iter().flatten().min()
    }

    fn header(&mut self, seq: u32) -> Segment {
        if self.stage == Stage::Calling {
            return Segment { seq, ..Segment::default() };
        }
        self.edge = self.open_edge();
        self.ack_now = false;
        self.ack_at = None;
        self.unsaid = 0;
        let scale = if self.peer_scale.is_some() { SCALE } else { 0 };
        let mut s = Segment { seq, ack: Some(self.next), window: (self.window() >> scale).min(65535) as u16, ..Segment::default() };
        if self.picks {
            let newest = self.newest.and_then(|n| self.later.iter().position(|(seq, data)| n.wrapping_sub(*seq) < data.len() as u32));
            for i in newest.into_iter().chain((0..self.later.len()).rev().filter(|&i| Some(i) != newest)).take(s.kept.len()) {
                let (seq, data) = &self.later[i];
                s.kept[s.kept_count] = (*seq, seq.wrapping_add(data.len() as u32));
                s.kept_count += 1;
            }
        }
        s
    }

    fn emit(&mut self, now: u64, what: Sent, send: &mut dyn FnMut(&Segment, (&[u8], &[u8]))) {
        let mut h = self.header(what.seq);
        if what.syn {
            h.syn = true;
            h.mss = Some(self.offer.min(65535) as u16);
            if self.stage == Stage::Calling || self.peer_scale.is_some() {
                h.scale = Some(SCALE);
            }
            h.picks = self.stage == Stage::Calling || self.picks;
            h.window = ROOM.min(65535) as u16;
            h.kept_count = 0;
            if self.stage != Stage::Calling {
                self.edge = self.next.wrapping_add(h.window as u32);
            }
        }
        h.fin = what.fin;
        let at = if what.data == 0 { 0 } else { what.seq.wrapping_sub(self.una) as usize };
        let end = at + what.data as usize;
        let (a, b) = self.out.as_slices();
        let first = &a[at.min(a.len())..end.min(a.len())];
        let second = &b[at.max(a.len()) - a.len()..end.max(a.len()) - a.len()];
        h.push = what.data != 0 && end == self.out.len();
        if self.sent.iter().filter(|s| s.flying()).count() == 0 {
            self.base = now;
        }
        send(&h, (first, second));
    }

    pub fn poll(&mut self, now: u64, send: &mut dyn FnMut(&Segment, (&[u8], &[u8]))) {
        self.tick(now);
        if let Some(last) = self.farewell.take() {
            send(&last, (&[], &[]));
        }
        if self.stage == Stage::Over {
            if self.ack_now && self.trouble.is_none() {
                let h = self.header(self.nxt);
                send(&h, (&[], &[]));
            }
            self.ack_now = false;
            self.probe = false;
            return;
        }
        if !self.started {
            self.started = true;
            let first = Sent { seq: self.nxt, data: 0, syn: true, fin: false, at: now, tries: 1, kept: false, lost: false };
            self.emit(now, first, send);
            self.nxt = self.nxt.wrapping_add(1);
            self.sent.push_back(first);
        }
        self.repeat_lost(now, send);
        if self.stage == Stage::Open {
            self.send_new(now, send);
        }
        if self.probe {
            self.probe = false;
            if self.sent.iter().any(|s| s.flying()) && self.persist_at.is_none() {
                if let Some(i) = self.sent.iter().rposition(|s| s.flying()) {
                    self.repeat(now, i, send);
                }
            } else if self.stage == Stage::Open {
                let h = self.header(self.una.wrapping_sub(1));
                send(&h, (&[], &[]));
            }
        }
        if self.ack_at.is_some_and(|at| now >= at) {
            self.ack_now = true;
        }
        if self.ack_now && self.stage != Stage::Calling {
            let h = self.header(self.nxt);
            send(&h, (&[], &[]));
        }
    }

    fn repeat(&mut self, now: u64, i: usize, send: &mut dyn FnMut(&Segment, (&[u8], &[u8]))) {
        let mut s = self.sent[i];
        if s.data as usize > self.mss {
            let rest = Sent { seq: s.seq.wrapping_add(s.syn as u32 + self.mss as u32), data: s.data - self.mss as u32, syn: false, ..s };
            s.data = self.mss as u32;
            s.fin = false;
            self.sent.insert(i + 1, rest);
        }
        s.lost = false;
        s.tries += 1;
        self.emit(now, s, send);
        if i == 0 {
            self.base = now;
        }
        s.at = now;
        self.sent[i] = s;
    }

    fn repeat_lost(&mut self, now: u64, send: &mut dyn FnMut(&Segment, (&[u8], &[u8]))) {
        let limit = (self.pace.window * self.mss as f64) as usize;
        let mut flying = self.flying();
        let mut i = 0;
        while i < self.sent.len() {
            if self.sent[i].lost {
                let length = (self.sent[i].length() as usize).min(self.mss + 1);
                if i != 0 && flying != 0 && flying + length > limit {
                    return;
                }
                self.repeat(now, i, send);
                flying += length;
            }
            i += 1;
        }
    }

    fn send_new(&mut self, now: u64, send: &mut dyn FnMut(&Segment, (&[u8], &[u8]))) {
        let limit = (self.pace.window * self.mss as f64) as usize;
        let mut flying = self.flying();
        let mut unsent = self.unsent_bytes();
        if self.sent.iter().any(|s| s.lost) {
            return;
        }
        loop {
            let used = self.nxt.wrapping_sub(self.una);
            let open = self.peer_window.saturating_sub(used) as usize;
            let n = unsent.min(self.mss).min(open);
            let last = n == unsent;
            let fin = last && self.ending && !self.end_sent;
            if n == 0 && !fin {
                break;
            }
            if n != 0 && flying + n > limit && flying != 0 {
                break;
            }
            if !last && n < self.mss && !self.sent.is_empty() && n < self.peer_most as usize / 2 {
                break;
            }
            let s = Sent { seq: self.nxt, data: n as u32, syn: false, fin, at: now, tries: 1, kept: false, lost: false };
            self.emit(now, s, send);
            self.nxt = s.end();
            self.sent.push_back(s);
            flying += s.length() as usize;
            unsent -= n;
            if fin {
                self.end_sent = true;
                self.ended_first = !self.peer_ended;
                break;
            }
        }
        if unsent != 0 && self.sent.is_empty() {
            if self.persist_at.is_none() {
                self.persists = 0;
                self.persist_at = Some(now + self.timeout);
            }
        } else {
            self.persist_at = None;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::chance::Chance;

    const A: (Ip, u16) = ([10, 0, 0, 1], 1000);
    const B: (Ip, u16) = ([10, 0, 0, 2], 80);

    #[derive(Clone, Copy)]
    struct Weather {
        loss: u32,
        twice: u32,
        delay: u64,
        wander: u64,
        spoil: u32,
        speed: u64,
        queue: u64,
    }

    const CALM: Weather = Weather { loss: 0, twice: 0, delay: 5 * MS, wander: 0, spoil: 0, speed: 0, queue: u64::MAX };

    struct World {
        now: u64,
        chance: Chance,
        weather: Weather,
        air: Vec<(u64, u64, usize, Vec<u8>)>,
        order: u64,
        end: [Option<Tcp>; 2],
        carried: [usize; 2],
        busy_until: [u64; 2],
        offer: usize,
        silenced: bool,
        waves: usize,
    }

    impl World {
        fn new(seed: u64, weather: Weather, offer: usize) -> World {
            let mut chance = Chance::new([seed, 7]);
            let start = chance.next() as u32;
            World { now: SECOND, weather, air: Vec::new(), order: 0, end: [Some(Tcp::call(SECOND, start, offer)), None], carried: [0; 2], busy_until: [0; 2], offer, silenced: false, waves: 0, chance }
        }

        fn roll(&mut self, in_ten_thousand: u32) -> bool {
            self.chance.below(10_000) < in_ten_thousand
        }

        fn send(&mut self, side: usize, bytes: Vec<u8>) {
            self.waves += 1;
            if self.silenced || self.roll(self.weather.loss) {
                return;
            }
            let copies = 1 + self.roll(self.weather.twice) as usize;
            let mut leave = self.now;
            if self.weather.speed != 0 {
                let start = self.busy_until[side].max(self.now);
                if start - self.now > self.weather.queue {
                    return;
                }
                leave = start + bytes.len() as u64 * SECOND / self.weather.speed;
                self.busy_until[side] = leave;
            }
            for _ in 0..copies {
                let mut b = bytes.clone();
                if self.roll(self.weather.spoil) {
                    let at = self.chance.below(b.len() as u32) as usize;
                    b[at] ^= 1 << self.chance.below(8);
                }
                let wander = if self.weather.wander == 0 { 0 } else { self.chance.below(self.weather.wander as u32) as u64 };
                self.order += 1;
                self.air.push((leave + self.weather.delay + wander, self.order, side ^ 1, b));
            }
        }

        fn poll(&mut self) {
            for side in 0..2 {
                let Some(mut t) = self.end[side].take() else { continue };
                let (from, to) = if side == 0 { (A, B) } else { (B, A) };
                let mut out = Vec::new();
                t.poll(self.now, &mut |h, data| {
                    let mut b = Vec::new();
                    h.write(&mut b, from, to, data);
                    out.push(b);
                });
                self.end[side] = Some(t);
                out.into_iter().for_each(|b| self.send(side, b));
            }
        }

        fn arrive(&mut self) {
            let mut here: Vec<_> = Vec::new();
            let now = self.now;
            self.air.retain_mut(|x| {
                let due = x.0 <= now;
                if due {
                    here.push((x.0, x.1, x.2, core::mem::take(&mut x.3)));
                }
                !due
            });
            here.sort();
            for (_, _, side, b) in here {
                let (from, to) = if side == 1 { (A, B) } else { (B, A) };
                let Some((_, _, s, data)) = Segment::read(from.0, to.0, &b) else { continue };
                self.carried[side] += data.len();
                if side == 1 && self.end[1].is_none() {
                    if s.syn && s.ack.is_none() && !s.rst {
                        let start = self.chance.next() as u32;
                        self.end[1] = Some(Tcp::answer(self.now, start, self.offer, &s));
                    }
                    continue;
                }
                let reply = self.end[side].as_mut().and_then(|t| t.hear(now, &s, data));
                if let Some(r) = reply {
                    let mut b = Vec::new();
                    r.write(&mut b, to, from, (&[], &[]));
                    self.send(side, b);
                }
            }
        }

        fn step(&mut self) -> bool {
            self.poll();
            let next = self.air.iter().map(|x| x.0).chain(self.end.iter().flatten().filter_map(Tcp::due)).min();
            let Some(next) = next else { return false };
            self.now = self.now.max(next);
            self.arrive();
            true
        }
    }

    struct Talk {
        whole: Vec<u8>,
        given: usize,
        got: Vec<u8>,
        ended: bool,
    }

    fn talk(seed: u64, bytes: usize) -> Talk {
        let mut c = Chance::new([seed, 99]);
        let mut whole = Vec::with_capacity(bytes + 8);
        while whole.len() < bytes {
            whole.extend_from_slice(&c.next().to_le_bytes());
        }
        whole.truncate(bytes);
        Talk { whole, given: 0, got: Vec::new(), ended: false }
    }

    fn converse(w: &mut World, talks: &mut [Talk; 2], slow_reader: bool, limit: u64) {
        let mut steps = 0u64;
        let stop = w.now + limit;
        loop {
            for side in 0..2 {
                let Some(t) = w.end[side].as_mut() else { continue };
                assert_eq!(t.trouble(), None, "side {side} at {} ms", w.now / MS);
                if !t.is_open() {
                    continue;
                }
                let mine = &mut talks[side];
                let n = t.room().min(mine.whole.len() - mine.given).min(1 + w.chance.below(20_000) as usize);
                t.give(&mine.whole[mine.given..mine.given + n]);
                mine.given += n;
                if mine.given == mine.whole.len() {
                    t.finish();
                }
                if !slow_reader || w.chance.below(20) == 0 {
                    while t.has_waiting() {
                        let part = t.waiting();
                        let n = part.len().min(5000);
                        mine.got.extend_from_slice(&part[..n]);
                        t.taken(n);
                        if slow_reader {
                            break;
                        }
                    }
                }
                mine.ended |= t.has_ended();
            }
            steps += 1;
            assert!(steps < 5_000_000 && w.now < stop, "stuck at {} ms after {steps} steps: {:?}", w.now / MS, w.end.iter().map(|t| t.as_ref().map(|t| (t.stage, t.unsent(), t.due()))).collect::<Vec<_>>());
            let done = talks.iter().all(|t| t.ended) && w.end.iter().flatten().all(|t| t.is_over() || t.is_lingering());
            if done {
                return;
            }
            if !w.step() || slow_reader {
                w.now += MS;
                w.arrive();
            }
        }
    }

    fn check(seed: u64, weather: Weather, offer: usize, sizes: [usize; 2], slow_reader: bool) -> World {
        let mut w = World::new(seed, weather, offer);
        let mut talks = [talk(seed, sizes[0]), talk(seed + 1, sizes[1])];
        converse(&mut w, &mut talks, slow_reader, 4 * 3600 * SECOND);
        assert!(talks[1].got == talks[0].whole && talks[0].got == talks[1].whole, "seed {seed}: what was said is what was heard");
        w
    }

    #[test]
    fn a_calm_line_carries_both_ways_and_sends_nothing_twice() {
        let w = check(1, CALM, 1460, [3_000_000, 1_000_000], false);
        assert_eq!(w.carried, [1_000_000, 3_000_000], "no byte crosses twice");
        assert!(w.now < 3 * SECOND, "took {} ms", w.now / MS);
    }

    #[test]
    fn empty_talks_open_and_close() {
        let w = check(2, CALM, 1460, [0, 0], false);
        assert!(w.waves <= 8, "{} segments", w.waves);
    }

    #[test]
    fn stormy_lines_carry_everything() {
        for seed in 0..150 {
            let mut c = Chance::new([seed, 3]);
            let weather = Weather {
                loss: c.below(2000),
                twice: c.below(1000),
                delay: 1 + c.below(100_000) as u64,
                wander: if c.below(2) == 0 { 0 } else { c.below(60_000) as u64 },
                spoil: c.below(500),
                speed: 0,
                queue: u64::MAX,
            };
            let sizes = [c.below(200_000) as usize, c.below(60_000) as usize];
            check(seed, weather, [200, 536, 1460, 16344][c.below(4) as usize], sizes, seed % 3 == 0);
        }
    }

    #[test]
    fn a_little_loss_costs_little() {
        let weather = Weather { loss: 100, delay: 10 * MS, ..CALM };
        let w = check(5, weather, 1460, [4_000_000, 0], false);
        assert!(w.carried[1] < 4_100_000, "{} bytes crossed for 4,000,000", w.carried[1]);
        assert!(w.now < 25 * SECOND, "took {} ms", w.now / MS);
    }

    #[test]
    fn a_narrow_line_is_filled_and_not_flooded() {
        let weather = Weather { delay: 10 * MS, speed: 1_250_000, queue: 50 * MS, ..CALM };
        let w = check(6, weather, 1460, [5_000_000, 0], false);
        assert!(w.now < 7 * SECOND, "5 MB over 10 Mbit/s took {} ms", w.now / MS);
        assert!(w.waves < 5_000_000 / 1460 * 2, "{} segments", w.waves);
    }

    #[test]
    fn reordering_alone_is_not_taken_for_loss() {
        let weather = Weather { delay: 20 * MS, wander: 3 * MS, ..CALM };
        let w = check(7, weather, 1460, [2_000_000, 0], false);
        assert!(w.carried[1] < 2_400_000, "{} bytes crossed for 2,000,000", w.carried[1]);
    }

    fn open_pair(seed: u64) -> World {
        let mut w = World::new(seed, CALM, 1460);
        while !(w.end[1].as_ref().is_some_and(Tcp::is_open) && w.end[0].as_ref().is_some_and(Tcp::is_open)) {
            assert!(w.step());
        }
        for _ in 0..6 {
            w.now += 50 * MS;
            w.arrive();
            w.poll();
        }
        w
    }

    #[test]
    fn a_reader_that_stops_closes_the_window_and_opens_it_again() {
        let mut w = open_pair(8);
        let say = vec![7u8; ROOM];
        w.end[0].as_mut().unwrap().give(&say);
        for _ in 0..2000 {
            w.now += 5 * MS;
            w.arrive();
            w.poll();
        }
        let a = w.end[0].as_mut().unwrap();
        a.give(&vec![8u8; 100_000]);
        for _ in 0..200_000 {
            w.now += 5 * MS;
            w.arrive();
            w.poll();
        }
        assert_eq!(w.end[1].as_ref().unwrap().inbox.len(), ROOM, "exactly the room that was offered is filled");
        assert_eq!(w.end[0].as_ref().unwrap().unsent(), 100_000);
        assert_eq!(w.end[0].as_ref().unwrap().trouble(), None, "a full reader that answers is not a dead one");
        let before = w.now;
        w.end[1].as_mut().unwrap().taken(ROOM / 2);
        w.end[1].as_mut().unwrap().taken(ROOM / 2);
        while w.end[0].as_ref().unwrap().unsent() != 0 {
            assert!(w.step());
        }
        assert!(w.now - before < 200 * MS, "it goes on at once, not at the next probe: {} ms", (w.now - before) / MS);
    }

    #[test]
    fn a_peer_that_vanishes_is_given_up() {
        for speaking in [false, true] {
            let mut w = open_pair(9);
            w.silenced = true;
            if speaking {
                w.end[0].as_mut().unwrap().give(b"hello?");
            }
            let from = w.now;
            let mut waves = 0;
            loop {
                w.poll();
                if w.end[0].as_ref().unwrap().trouble().is_some() {
                    break;
                }
                w.step();
                waves += 1;
                assert!(waves < 200);
            }
            assert_eq!(w.end[0].as_ref().unwrap().trouble(), Some(Trouble::Silent));
            let took = (w.now - from) / SECOND;
            assert!(if speaking { (60..900).contains(&took) } else { (7190..8000).contains(&took) }, "after {took} s");
        }
    }

    #[test]
    fn a_call_nobody_answers_ends() {
        let mut w = World::new(10, CALM, 1460);
        w.silenced = true;
        while w.step() {}
        assert_eq!(w.end[0].as_ref().unwrap().trouble(), Some(Trouble::Silent));
        assert!((30 * SECOND..200 * SECOND).contains(&w.now) && w.waves == 1 + CALL_TRIES as usize, "{} s, {} calls", w.now / SECOND, w.waves);
    }

    #[test]
    fn a_refusal_ends_a_call() {
        let mut t = Tcp::call(0, 100, 1460);
        let mut first = None;
        t.poll(0, &mut |h, _| first = Some(*h));
        let first = first.unwrap();
        assert!(first.syn && first.ack.is_none() && first.mss == Some(1460) && first.picks);
        let wrong = Segment { seq: 0, ack: Some(first.seq), rst: true, ..Segment::default() };
        assert_eq!(t.hear(1, &wrong, &[]), None);
        assert!(t.trouble().is_none(), "a refusal of something else is not believed");
        let stray = Segment { seq: 5, ack: Some(first.seq.wrapping_add(9)), syn: true, ..Segment::default() };
        assert!(t.hear(1, &stray, &[]).is_some_and(|r| r.rst && r.seq == first.seq.wrapping_add(9)), "an answer to another call is refused");
        t.hear(1, &first.refusal(0).unwrap(), &[]);
        assert_eq!(t.trouble(), Some(Trouble::Refused));
    }

    #[test]
    fn breaking_off_reaches_the_other_side() {
        let mut w = open_pair(11);
        w.end[0].as_mut().unwrap().give(b"half a sen");
        w.end[0].as_mut().unwrap().abort();
        for _ in 0..5 {
            w.step();
        }
        assert_eq!(w.end[1].as_ref().unwrap().trouble(), Some(Trouble::Broken));
        assert!(w.end[0].as_ref().unwrap().is_over());
    }

    #[test]
    fn a_stranger_cannot_break_a_line_by_guessing_roughly() {
        let mut w = open_pair(12);
        let t = w.end[1].as_mut().unwrap();
        let (next, nxt) = (t.next, t.nxt);
        for off in [1u32, 100, 60_000, 1 << 20, u32::MAX, 1 << 31] {
            t.hear(w.now, &Segment { seq: next.wrapping_add(off), rst: true, ..Segment::default() }, &[]);
            t.hear(w.now, &Segment { seq: next.wrapping_add(off), syn: true, ..Segment::default() }, &[]);
            t.hear(w.now, &Segment { seq: next, ack: Some(nxt.wrapping_add(off.min(1 << 31))), ..Segment::default() }, b"evil");
        }
        assert!(t.trouble().is_none() && !t.has_waiting());
        t.hear(w.now, &Segment { seq: next, rst: true, ..Segment::default() }, &[]);
        assert_eq!(t.trouble(), Some(Trouble::Broken), "the exact number is believed");
    }

    #[test]
    fn both_sides_may_call_at_once() {
        let mut a = Tcp::call(0, 1000, 1460);
        let mut b = Tcp::call(0, 9000, 1460);
        let run = |t: &mut Tcp| {
            let mut all = Vec::new();
            t.poll(1, &mut |h, d| all.push((*h, d.0.to_vec())));
            all
        };
        let (mut from_a, mut from_b) = (run(&mut a), run(&mut b));
        for _ in 0..4 {
            from_b.drain(..).for_each(|(h, d)| assert!(a.hear(1, &h, &d).is_none()));
            from_a.drain(..).for_each(|(h, d)| assert!(b.hear(1, &h, &d).is_none()));
            (from_a, from_b) = (run(&mut a), run(&mut b));
        }
        assert!(a.is_open() && b.is_open());
        a.give(b"hi");
        for (h, d) in run(&mut a) {
            b.hear(2, &h, &d);
        }
        assert_eq!(b.waiting(), b"hi");
    }

    #[test]
    fn parts_out_of_order_join_whatever_the_order() {
        for seed in 0..3000 {
            let mut c = Chance::new([seed, 5]);
            let mut t = open_pair_cheap();
            let start = t.next;
            let whole: Vec<u8> = (0..400).map(|i| (i * 13) as u8).collect();
            let mut held = [false; 400];
            for _ in 0..1000 {
                let from = c.below(400) as usize;
                let n = (1 + c.below(60) as usize).min(400 - from);
                let seq = start.wrapping_add(from as u32);
                if after(seq.wrapping_add(n as u32), t.next) {
                    t.hear(1, &Segment { seq, ack: Some(t.una), window: 1000, ..Segment::default() }, &whole[from..from + n]);
                    held[from..from + n].fill(true);
                }
                let ready = held.iter().take_while(|&&h| h).count();
                assert_eq!(t.inbox.len(), ready);
                assert!(t.later.windows(2).all(|w| after(w[1].0, w[0].0.wrapping_add(w[0].1.len() as u32))), "parts are sorted and apart");
                let apart: usize = t.later.iter().map(|(_, d)| d.len()).sum();
                assert_eq!(ready + apart, held.iter().filter(|&&h| h).count());
                if ready == 400 {
                    break;
                }
            }
            let got: Vec<u8> = t.inbox.iter().copied().collect();
            assert!(got == whole[..got.len()], "seed {seed}");
        }
    }

    fn open_pair_cheap() -> Tcp {
        let hello = Segment { seq: 0u32.wrapping_sub(100), syn: true, mss: Some(1460), picks: true, window: 1000, ..Segment::default() };
        let mut t = Tcp::answer(0, 77, 1460, &hello);
        t.poll(0, &mut |_, _| {});
        t.hear(0, &Segment { seq: hello.seq.wrapping_add(1), ack: Some(78), window: 1000, ..Segment::default() }, &[]);
        t.poll(0, &mut |_, _| {});
        assert!(t.is_open());
        t
    }

    #[test]
    fn a_flood_of_crumbs_is_kept_small() {
        let mut t = open_pair_cheap();
        for i in 0..20_000u32 {
            t.hear(1, &Segment { seq: t.next.wrapping_add(1 + 2 * i), ack: Some(78), window: 1000, ..Segment::default() }, b"x");
        }
        assert!(t.later.len() <= MOST_PARTS);
    }

    #[test]
    fn random_segments_never_panic_or_spin() {
        for seed in 0..400 {
            let mut c = Chance::new([seed, 17]);
            let mut t = if seed % 2 == 0 { open_pair_cheap() } else { Tcp::call(0, c.next() as u32, 1460) };
            let mut now = 1;
            let bytes = [0x55u8; 3000];
            for _ in 0..400 {
                let near = |c: &mut Chance, base: u32| base.wrapping_add(match c.below(6) { 0 => 0, 1 => 1, 2 => c.below(3000), 3 => c.below(3000).wrapping_neg(), 4 => c.below(400_000), _ => c.next() as u32 });
                let flags = c.next();
                let mut s = Segment { seq: near(&mut c, t.next), ack: (flags & 7 != 0).then(|| near(&mut c, t.una)), syn: flags >> 8 & 15 == 0, fin: flags >> 12 & 15 == 0, rst: flags >> 16 & 63 == 0, push: false, window: c.next() as u16, mss: (flags >> 24 & 1 == 0).then(|| c.next() as u16), scale: Some(c.below(15) as u8), picks: flags >> 25 & 1 == 0, ..Segment::default() };
                s.kept_count = c.below(4) as usize;
                for i in 0..s.kept_count {
                    s.kept[i] = (near(&mut c, t.una), near(&mut c, t.una));
                }
                let n = if c.below(2) == 0 { 0 } else { c.below(3000) as usize };
                t.hear(now, &s, &bytes[..n]);
                match c.below(12) {
                    0 => t.give(&bytes[..t.room().min(3000)]),
                    1 => t.finish(),
                    2 => { let n = t.waiting().len(); t.taken(n) }
                    3 if c.below(20) == 0 => t.deafen(),
                    4 => t.shrink(near(&mut c, t.una), c.below(2000) as usize),
                    _ => {}
                }
                let mut sent = 0;
                t.poll(now, &mut |h, d| {
                    sent += 1;
                    let mut b = Vec::new();
                    h.write(&mut b, A, B, d);
                    let (_, _, back, data) = Segment::read(A.0, B.0, &b).expect("what is written can be read");
                    assert!(back == *h && data.len() == d.0.len() + d.1.len());
                });
                assert!(sent < 700);
                assert!(t.due().is_none_or(|d| d > now), "asks to be woken at {:?} when it is {now}: {t:?}", t.due());
                assert!(t.inbox.len() <= ROOM);
                now = if c.below(3) == 0 { t.due().unwrap_or(now + 1).min(now + 100 * SECOND) } else { now + c.below(300_000) as u64 };
            }
        }
    }

    #[test]
    fn damaged_bytes_are_refused_or_read_and_never_panic() {
        let mut c = Chance::new([4, 4]);
        for _ in 0..200_000 {
            let n = c.below(80) as usize;
            let mut b: Vec<u8> = (0..n).map(|_| c.next() as u8).collect();
            if n >= 20 {
                b[12] = (5 + c.below(11) as u8) << 4;
                b[16] = 0;
                b[17] = 0;
                let mut sum = Sum::about(A.0, B.0, TCP, n);
                sum.add(&b);
                let sum = sum.finish();
                b[16..18].copy_from_slice(&sum.to_be_bytes());
            }
            let _ = Segment::read(A.0, B.0, &b);
        }
    }

    const ACK: Segment = Segment { seq: 5001, ack: Some(1001), syn: false, fin: false, rst: false, push: false, window: 60000, mss: None, scale: None, picks: false, kept: [(0, 0); 3], kept_count: 0 };

    fn said(t: &mut Tcp, now: u64) -> Vec<(Segment, usize)> {
        let mut out = Vec::new();
        t.poll(now, &mut |s, (a, b)| out.push((*s, a.len() + b.len())));
        out
    }

    fn open(trip: u64) -> Tcp {
        let mut t = Tcp::call(0, 1000, 1460);
        assert_eq!(said(&mut t, 0).len(), 1);
        t.hear(trip, &Segment { seq: 5000, syn: true, mss: Some(1000), ..ACK }, &[]);
        assert!(t.is_open() && said(&mut t, trip).len() == 1);
        t
    }

    #[test]
    fn the_third_same_answer_repeats_the_missing_piece() {
        let mut t = open(10 * MS);
        t.give(&[1; 8000]);
        assert_eq!(said(&mut t, 20 * MS).len(), 8);
        for i in 1..=2 {
            t.hear(30 * MS + i, &ACK, &[]);
            assert!(said(&mut t, 30 * MS + i).is_empty(), "answer {i} may only be out of order");
        }
        t.hear(30 * MS + 3, &ACK, &[]);
        let again = said(&mut t, 30 * MS + 3);
        assert!(again.len() == 1 && again[0].0.seq == 1001 && again[0].1 == 1000, "{again:?}");
    }

    #[test]
    fn an_answer_to_a_repeated_piece_measures_nothing() {
        let mut t = open(100 * MS);
        let (trip, wait) = (t.trip, t.timeout);
        t.give(&[1; 500]);
        assert_eq!(said(&mut t, SECOND).len(), 1);
        assert_eq!(said(&mut t, SECOND + wait).len(), 1);
        t.hear(SECOND + wait + MS, &Segment { ack: Some(1501), ..ACK }, &[]);
        assert_eq!((t.unsent(), t.trip, t.timeout), (0, trip, wait), "nobody knows which of the two was answered");
        t.give(&[1; 500]);
        assert_eq!(said(&mut t, 9 * SECOND).len(), 1);
        t.hear(9 * SECOND + 20 * MS, &Segment { ack: Some(2001), ..ACK }, &[]);
        assert_eq!(t.trip, Some((7 * 100 * MS + 20 * MS) / 8));
    }

    #[test]
    fn no_more_is_taken_than_was_offered() {
        let mut t = open(10 * MS);
        let mut seq = 5001u32;
        while (t.window() as usize) > 60000 {
            t.hear(20 * MS, &Segment { seq, ..ACK }, &[7; 60000]);
            seq += 60000;
            said(&mut t, 20 * MS);
        }
        let left = t.window();
        assert!(left != 0 && left < 60000);
        t.hear(30 * MS, &Segment { seq, fin: true, ..ACK }, &[7; 60000]);
        assert_eq!((t.inbox.len(), t.peer_ended, t.peer_end), (ROOM, false, None), "the rest and the end were not for us yet");
        let told = said(&mut t, 30 * MS);
        assert!(told.len() == 1 && told[0].0.ack == Some(5001 + ROOM as u32) && told[0].0.window == 0, "{told:?}");
    }

    #[test]
    fn one_small_piece_is_answered_a_little_later() {
        let mut t = open(10 * MS);
        t.hear(20 * MS, &ACK, b"hello");
        assert!(said(&mut t, 20 * MS).is_empty(), "perhaps there is something to say with it");
        assert_eq!(t.due(), Some(20 * MS + LATE_ACK));
        let told = said(&mut t, 20 * MS + LATE_ACK);
        assert!(told.len() == 1 && told[0].0.ack == Some(5006), "{told:?}");
        t.hear(70 * MS, &Segment { seq: 5006, ..ACK }, &[1; 1000]);
        t.hear(70 * MS, &Segment { seq: 6006, ..ACK }, &[1; 1000]);
        assert_eq!(said(&mut t, 70 * MS).len(), 1, "two whole ones are answered at once");
    }

    #[test]
    fn an_old_piece_does_not_bring_back_an_old_window() {
        let mut t = open(10 * MS);
        t.hear(20 * MS, &ACK, b"hello");
        t.hear(21 * MS, &Segment { seq: 5006, window: 100, ..ACK }, &[]);
        t.hear(22 * MS, &ACK, b"hello, late");
        said(&mut t, 22 * MS);
        t.give(&[1; 8000]);
        let told = said(&mut t, 23 * MS);
        assert!(told.len() == 1 && told[0].1 == 100, "{told:?}");
    }

    #[test]
    fn cube_roots() {
        for n in [0.0, 0.001, 0.5, 1.0, 8.0, 27.0, 1e6, 1e9] {
            let r = cube_root(n);
            assert!((r * r * r - n).abs() <= n * 1e-9 + 1e-12, "{n}: {r}");
        }
    }
}
