use crate::frames::{ANY, Ip, Mac, be16, be32, ip_at, is_plain};
use alloc::vec::Vec;

const SECOND: u64 = 1_000_000;
const COOKIE: [u8; 4] = [99, 130, 83, 99];
const FIXED: usize = 236;
const FIRST_WAIT: u64 = SECOND;
const LONGEST_WAIT: u64 = 64 * SECOND;
const OFFER_TRIES: u32 = 4;
const LEAST_LEASE: u32 = 60;
const LEAST_RETRY: u64 = 60 * SECOND;
const FOREVER: u32 = u32::MAX;
pub const MOST_NAMERS: usize = 3;

pub const CLIENT: u16 = 68;
pub const SERVER: u16 = 67;

const DISCOVER: u8 = 1;
const OFFER: u8 = 2;
const REQUEST: u8 = 3;
const ACK: u8 = 5;
const NAK: u8 = 6;

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Lease {
    pub ip: Ip,
    pub mask: Ip,
    pub gate: Option<Ip>,
    pub namers: Vec<Ip>,
    pub mtu: usize,
    server: Ip,
    seconds: u32,
    renew: u32,
    rebind: u32,
}

impl Lease {
    pub fn by_hand(ip: Ip, bits: u32, gate: Option<Ip>, namers: Vec<Ip>) -> Lease {
        Lease { ip, mask: u32::MAX.checked_shl(32 - bits.min(32)).unwrap_or(0).to_be_bytes(), gate, namers, mtu: 1500, seconds: FOREVER, ..Lease::default() }
    }

    pub fn near(&self, ip: Ip) -> bool {
        (0..4).all(|i| ip[i] & self.mask[i] == self.ip[i] & self.mask[i])
    }

    pub fn bits(&self) -> u8 {
        u32::from_be_bytes(self.mask).leading_ones() as u8
    }

    pub fn everyone(&self) -> Ip {
        [0, 1, 2, 3].map(|i| self.ip[i] | !self.mask[i])
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
struct Reply {
    kind: u8,
    lease: Lease,
}

fn read(b: &[u8], talk: u32, mac: Mac) -> Option<Reply> {
    if b.len() < FIXED + 4 || b[..3] != [2, 1, 6] || be32(b, 4) != talk || b[28..34] != mac || b[FIXED..FIXED + 4] != COOKIE {
        return None;
    }
    let mut kind = 0;
    let mut lease = Lease { ip: ip_at(b, 16), mtu: 1500, ..Lease::default() };
    let mut options = &b[FIXED + 4..];
    while let Some(&code) = options.first() {
        if code == 255 {
            break;
        }
        if code == 0 {
            options = &options[1..];
            continue;
        }
        let length = *options.get(1)? as usize;
        let body = options.get(2..2 + length)?;
        match (code, length) {
            (1, 4) => lease.mask = ip_at(body, 0),
            (3, 4..) => lease.gate = Some(ip_at(body, 0)).filter(|&ip| is_plain(ip)),
            (6, _) => lease.namers = body.chunks_exact(4).map(|c| ip_at(c, 0)).filter(|&ip| is_plain(ip)).take(MOST_NAMERS).collect(),
            (26, 2) => lease.mtu = (be16(body, 0) as usize).clamp(576, 1500),
            (51, 4) => lease.seconds = be32(body, 0),
            (53, 1) => kind = body[0],
            (54, 4) => lease.server = ip_at(body, 0),
            (58, 4) => lease.renew = be32(body, 0),
            (59, 4) => lease.rebind = be32(body, 0),
            _ => {}
        }
        options = &options[2 + length..];
    }
    if kind == NAK {
        return Some(Reply { kind, lease });
    }
    let mask = u32::from_be_bytes(lease.mask);
    if mask == 0 {
        lease.mask = match lease.ip[0] {
            0..128 => [255, 0, 0, 0],
            128..192 => [255, 255, 0, 0],
            _ => [255, 255, 255, 0],
        };
    } else if mask.leading_ones() + mask.trailing_zeros() != 32 {
        return None;
    }
    if !(kind == OFFER || kind == ACK) || !is_plain(lease.ip) || lease.ip[0] == 127 || lease.server == ANY || lease.seconds == 0 {
        return None;
    }
    lease.seconds = lease.seconds.max(LEAST_LEASE);
    if lease.renew == 0 || lease.renew >= lease.seconds {
        lease.renew = lease.seconds / 2;
    }
    if lease.rebind <= lease.renew || lease.rebind >= lease.seconds {
        lease.rebind = lease.renew + (lease.seconds - lease.renew) / 4 * 3;
    }
    Some(Reply { kind, lease })
}

#[derive(Clone, Debug, PartialEq, Eq)]
enum Step {
    Seeking,
    Asking(Lease),
    Holding,
}

#[derive(Debug)]
pub struct Dhcp {
    mac: Mac,
    talk: u32,
    step: Step,
    lease: Option<Lease>,
    since: u64,
    began: u64,
    at: u64,
    wait: u64,
    tries: u32,
}

#[derive(Debug, PartialEq, Eq)]
pub struct Message {
    pub bytes: Vec<u8>,
    pub from: Ip,
    pub to: Option<Ip>,
}

#[derive(Debug, PartialEq, Eq)]
pub enum Change {
    None,
    Got(Lease),
    Lost,
}

impl Dhcp {
    pub fn new(mac: Mac) -> Dhcp {
        Dhcp { mac, talk: 0, step: Step::Seeking, lease: None, since: 0, began: 0, at: 0, wait: FIRST_WAIT, tries: 0 }
    }

    pub fn cable(&mut self, now: u64) {
        self.at = now;
        self.wait = FIRST_WAIT;
        self.tries = 0;
        self.began = now;
        self.step = match self.lease.clone() {
            Some(lease) => Step::Asking(lease),
            None => Step::Seeking,
        };
    }

    pub fn due(&self) -> u64 {
        self.at
    }

    fn write(&self, now: u64, kind: u8, holds: Ip, wants: Option<Ip>, server: Option<Ip>) -> Vec<u8> {
        let mut b = Vec::with_capacity(300);
        b.extend_from_slice(&[1, 1, 6, 0]);
        b.extend_from_slice(&self.talk.to_be_bytes());
        b.extend_from_slice(&(((now - self.began) / SECOND).min(65535) as u16).to_be_bytes());
        b.extend_from_slice(&[0, 0]);
        b.extend_from_slice(&holds);
        b.resize(28, 0);
        b.extend_from_slice(&self.mac);
        b.resize(FIXED, 0);
        b.extend_from_slice(&COOKIE);
        b.extend_from_slice(&[53, 1, kind]);
        if let Some(ip) = wants {
            b.extend_from_slice(&[50, 4]);
            b.extend_from_slice(&ip);
        }
        if let Some(ip) = server {
            b.extend_from_slice(&[54, 4]);
            b.extend_from_slice(&ip);
        }
        b.extend_from_slice(&[55, 8, 1, 3, 6, 26, 51, 54, 58, 59, 57, 2, 5, 0xDC, 12, 8]);
        b.extend_from_slice(b"aphelion");
        b.push(255);
        b.resize(b.len().max(300), 0);
        b
    }

    fn forget(&mut self) -> Change {
        self.step = Step::Seeking;
        self.tries = 0;
        self.wait = FIRST_WAIT;
        if self.lease.take().is_some() { Change::Lost } else { Change::None }
    }

    pub fn tick(&mut self, now: u64, chance: &mut dyn FnMut() -> u32) -> (Option<Message>, Change) {
        if now < self.at {
            return (None, Change::None);
        }
        let mut change = Change::None;
        let ends = |s: u32| self.since + s as u64 * SECOND;
        if self.step == Step::Holding {
            let Some(lease) = self.lease.clone() else { return (None, self.forget()) };
            if now < ends(lease.seconds) {
                if self.tries == 0 {
                    self.began = now;
                }
                self.tries += 1;
                self.talk = chance();
                let late = now >= ends(lease.rebind);
                let limit = if late { ends(lease.seconds) } else { ends(lease.rebind) };
                self.at = (now + ((limit - now) / 2).max(LEAST_RETRY)).min(limit);
                let bytes = self.write(now, REQUEST, lease.ip, None, None);
                return (Some(Message { bytes, from: lease.ip, to: (!late).then_some(lease.server) }), change);
            }
            change = self.forget();
        }
        if let Step::Asking(_) = self.step {
            if self.tries >= OFFER_TRIES {
                change = self.forget();
            }
        }
        if self.tries == 0 {
            self.talk = chance();
            self.began = if self.step == Step::Seeking { now } else { self.began };
        }
        self.tries += 1;
        self.at = now + self.wait + chance() as u64 % SECOND;
        self.wait = (self.wait * 2).min(LONGEST_WAIT);
        let bytes = match &self.step {
            Step::Asking(l) if self.lease.is_some() => self.write(now, REQUEST, ANY, Some(l.ip), None),
            Step::Asking(l) => self.write(now, REQUEST, ANY, Some(l.ip), Some(l.server)),
            _ => self.write(now, DISCOVER, ANY, None, None),
        };
        (Some(Message { bytes, from: ANY, to: None }), change)
    }

    pub fn hear(&mut self, now: u64, b: &[u8]) -> Change {
        let Some(reply) = read(b, self.talk, self.mac) else { return Change::None };
        match (&self.step, reply.kind) {
            (_, _) if self.tries == 0 => Change::None,
            (Step::Seeking, OFFER) => {
                self.step = Step::Asking(reply.lease);
                self.tries = 1;
                self.wait = FIRST_WAIT;
                self.at = now;
                Change::None
            }
            (Step::Asking(_) | Step::Holding, ACK) => {
                if let Step::Asking(l) = &self.step {
                    if l.ip != reply.lease.ip {
                        return Change::None;
                    }
                }
                let lease = reply.lease;
                self.since = now;
                self.at = if lease.seconds == FOREVER { u64::MAX } else { now + lease.renew as u64 * SECOND };
                self.step = Step::Holding;
                self.tries = 0;
                self.wait = FIRST_WAIT;
                let same = self.lease.as_ref() == Some(&lease);
                self.lease = Some(lease.clone());
                if same { Change::None } else { Change::Got(lease) }
            }
            (Step::Asking(_) | Step::Holding, NAK) => {
                self.at = now + SECOND;
                self.forget()
            }
            _ => Change::None,
        }
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use crate::chance::Chance;

    const MAC: Mac = [2, 0, 0, 0, 0, 9];

    pub fn serve(b: &[u8], kind: u8, ip: Ip, seconds: u32, extra: &[u8]) -> Vec<u8> {
        let mut r = vec![2, 1, 6, 0];
        r.extend_from_slice(&b[4..8]);
        r.resize(16, 0);
        r.extend_from_slice(&ip);
        r.resize(28, 0);
        r.extend_from_slice(&b[28..34]);
        r.resize(FIXED, 0);
        r.extend_from_slice(&COOKIE);
        r.extend_from_slice(&[53, 1, kind, 54, 4, 10, 0, 2, 2, 1, 4, 255, 255, 255, 0, 3, 4, 10, 0, 2, 2, 6, 4, 10, 0, 2, 3, 51, 4]);
        r.extend_from_slice(&seconds.to_be_bytes());
        r.extend_from_slice(extra);
        r.push(255);
        r
    }

    pub fn kind_of(b: &[u8]) -> u8 {
        assert_eq!(b[FIXED + 4..FIXED + 6], [53, 1]);
        b[FIXED + 6]
    }

    fn settle(d: &mut Dhcp, c: &mut Chance, now: u64, seconds: u32) -> Lease {
        let (m, change) = d.tick(now, &mut || c.next() as u32);
        let m = m.unwrap();
        assert!(kind_of(&m.bytes) == DISCOVER && m.from == ANY && m.to.is_none() && change == Change::None && m.bytes.len() >= 300);
        assert_eq!(d.hear(now + 10, &serve(&m.bytes, OFFER, [10, 0, 2, 15], seconds, &[])), Change::None);
        let (m, _) = d.tick(now + 10, &mut || c.next() as u32);
        let m = m.unwrap();
        assert_eq!(kind_of(&m.bytes), REQUEST);
        assert!(m.bytes.windows(6).any(|w| w == [50, 4, 10, 0, 2, 15]) && m.bytes.windows(6).any(|w| w == [54, 4, 10, 0, 2, 2]));
        match d.hear(now + 20, &serve(&m.bytes, ACK, [10, 0, 2, 15], seconds, &[])) {
            Change::Got(l) => l,
            other => panic!("{other:?}"),
        }
    }

    #[test]
    fn an_address_is_found_kept_and_lost() {
        let (mut d, mut c) = (Dhcp::new(MAC), Chance::new([1, 1]));
        d.cable(0);
        let l = settle(&mut d, &mut c, 0, 3600);
        assert!(l.ip == [10, 0, 2, 15] && l.bits() == 24 && l.gate == Some([10, 0, 2, 2]) && l.namers == [[10, 0, 2, 3]] && l.near([10, 0, 2, 200]) && !l.near([10, 0, 3, 1]) && l.everyone() == [10, 0, 2, 255]);
        let half = 1800 * SECOND + 20;
        assert_eq!(d.due(), half);
        assert_eq!(d.tick(half - 1, &mut || 0), (None, Change::None));
        let (m, _) = d.tick(half, &mut || c.next() as u32);
        let m = m.unwrap();
        assert!(kind_of(&m.bytes) == REQUEST && m.from == l.ip && m.to == Some([10, 0, 2, 2]) && m.bytes[12..16] == l.ip);
        assert_eq!(d.hear(half + 5, &serve(&m.bytes, ACK, l.ip, 3600, &[])), Change::None, "the same lease again is no change");
        let from = half + 5;
        let mut asked = Vec::new();
        loop {
            let now = d.due();
            let (m, change) = d.tick(now, &mut || c.next() as u32);
            if change == Change::Lost {
                assert_eq!(now, from + 3600 * SECOND, "the address is given up exactly when the lease ends");
                assert_eq!(kind_of(&m.unwrap().bytes), DISCOVER);
                break;
            }
            asked.push((now - from, m.unwrap().to.is_some()));
            assert!(asked.len() < 100);
        }
        assert!(asked.iter().any(|a| a.1) && asked.iter().any(|a| !a.1) && asked.len() < 60, "first the server is asked, then everyone: {asked:?}");
    }

    #[test]
    fn silence_is_met_with_patience() {
        let (mut d, mut c) = (Dhcp::new(MAC), Chance::new([1, 2]));
        d.cable(0);
        let mut times = Vec::new();
        while times.len() < 12 {
            let now = d.due();
            assert!(d.tick(now, &mut || c.next() as u32).0.is_some());
            times.push(now);
        }
        assert!(times[11] > 300 * SECOND && times.windows(2).all(|w| w[1] - w[0] <= 65 * SECOND && w[1] > w[0]));
    }

    #[test]
    fn a_refusal_starts_over() {
        let (mut d, mut c) = (Dhcp::new(MAC), Chance::new([1, 3]));
        d.cable(0);
        settle(&mut d, &mut c, 0, 3600);
        d.cable(100 * SECOND);
        let (m, _) = d.tick(100 * SECOND, &mut || c.next() as u32);
        let m = m.unwrap();
        assert!(kind_of(&m.bytes) == REQUEST && m.to.is_none() && m.from == ANY);
        assert_eq!(d.hear(100 * SECOND, &serve(&m.bytes, NAK, ANY, 0, &[])), Change::Lost);
        let (m, _) = d.tick(d.due(), &mut || c.next() as u32);
        assert_eq!(kind_of(&m.unwrap().bytes), DISCOVER);
    }

    #[test]
    fn other_peoples_answers_and_nonsense_are_ignored() {
        let (mut d, mut c) = (Dhcp::new(MAC), Chance::new([1, 4]));
        d.cable(0);
        let m = d.tick(0, &mut || c.next() as u32).0.unwrap();
        let good = serve(&m.bytes, OFFER, [10, 0, 2, 15], 60, &[]);
        for (at, value) in [(0usize, 1u8), (4, good[4] ^ 1), (28, 9), (FIXED, 0), (16, 0), (16, 127), (16, 230)] {
            let mut bad = good.clone();
            bad[at] = value;
            assert_eq!(read(&bad, d.talk, MAC), None, "byte {at} = {value}");
        }
        assert_eq!(read(&serve(&m.bytes, OFFER, [10, 0, 2, 15], 60, &[1, 4, 255, 0, 255, 0]), d.talk, MAC), None, "a mask with a hole");
        for n in 0..good.len() - 1 {
            let _ = read(&good[..n], d.talk, MAC);
        }
        for _ in 0..200_000 {
            let mut bad = good.clone();
            for _ in 0..1 + c.below(5) {
                let at = FIXED + 4 + c.below((good.len() - FIXED - 4) as u32) as usize;
                bad[at] = c.next() as u8;
            }
            if let Some(r) = read(&bad, d.talk, MAC) {
                assert!(r.kind == NAK || (r.lease.renew < r.lease.rebind && r.lease.rebind < r.lease.seconds && r.lease.namers.len() <= MOST_NAMERS), "{r:?}");
            }
        }
    }
}
