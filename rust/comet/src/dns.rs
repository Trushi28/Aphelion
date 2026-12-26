use crate::frames::{HERE, Ip, be16, be32, ip_at};
use alloc::string::String;
use alloc::vec::Vec;

pub const PORT: u16 = 53;
pub const MOST_NAME: usize = 253;
pub const MOST_ADDRESSES: usize = 16;
const HEADER: usize = 12;
const MOST_HOPS: usize = 64;
const MOST_ALIASES: usize = 12;
const ADDRESS: u16 = 1;
const ALIAS: u16 = 5;
const AUTHORITY: u16 = 6;
const LONGEST: u32 = 86_400;
const LONGEST_NO: u32 = 300;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Answer {
    Found(Vec<Ip>, u32),
    Nothing(u32),
    Cut,
    Unable,
}

pub fn tidy(name: &str) -> Option<String> {
    let name = name.strip_suffix('.').unwrap_or(name);
    if name.is_empty() || name.len() > MOST_NAME {
        return None;
    }
    let good = name.split('.').all(|part| !part.is_empty() && part.len() <= 63 && part.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_'));
    good.then(|| name.to_ascii_lowercase())
}

pub fn is_home(name: &str) -> bool {
    name == "localhost" || name.ends_with(".localhost")
}

pub fn question(id: u16, name: &str) -> Vec<u8> {
    let mut b = Vec::with_capacity(HEADER + name.len() + 6);
    b.extend_from_slice(&id.to_be_bytes());
    b.extend_from_slice(&[1, 0, 0, 1, 0, 0, 0, 0, 0, 0]);
    for part in name.split('.') {
        b.push(part.len() as u8);
        b.extend_from_slice(part.as_bytes());
    }
    b.extend_from_slice(&[0, 0, ADDRESS as u8, 0, 1]);
    b
}

fn read_name(b: &[u8], mut at: usize) -> Option<(String, usize)> {
    let mut name = String::new();
    let mut end = None;
    for _ in 0..MOST_HOPS + 128 {
        let length = *b.get(at)? as usize;
        match length >> 6 {
            0 if length == 0 => return Some((name, end.unwrap_or(at + 1))),
            0 => {
                let part = b.get(at + 1..at + 1 + length)?;
                if name.len() + length + 1 > MOST_NAME + 1 {
                    return None;
                }
                if !name.is_empty() {
                    name.push('.');
                }
                for &c in part {
                    if c == b'.' || !c.is_ascii_graphic() {
                        return None;
                    }
                    name.push(c.to_ascii_lowercase() as char);
                }
                at += 1 + length;
            }
            3 => {
                let to = (length & 63) << 8 | *b.get(at + 1)? as usize;
                end.get_or_insert(at + 2);
                if to >= at {
                    return None;
                }
                at = to;
            }
            _ => return None,
        }
    }
    None
}

pub fn read(b: &[u8], id: u16, name: &str) -> Option<Answer> {
    if b.len() < HEADER || be16(b, 0) != id || b[2] & 0xF8 != 0x80 || be16(b, 4) != 1 {
        return None;
    }
    let (asked, mut at) = read_name(b, HEADER)?;
    if asked != name || b.len() < at + 4 || be16(b, at) != ADDRESS || be16(b, at + 2) != 1 {
        return None;
    }
    at += 4;
    if b[2] & 2 != 0 {
        return Some(Answer::Cut);
    }
    let code = b[3] & 15;
    if code != 0 && code != 3 {
        return Some(Answer::Unable);
    }
    let mut wanted = String::from(name);
    let mut left = LONGEST;
    let mut aliases: Vec<(String, String, u32)> = Vec::new();
    let mut found: Vec<(String, Ip, u32)> = Vec::new();
    let mut no = None;
    let (answers, authorities) = (be16(b, 6) as usize, be16(b, 8) as usize);
    for i in 0..answers + authorities {
        let Some((owner, next)) = read_name(b, at) else { return Some(Answer::Unable) };
        if b.len() < next + 10 {
            return Some(Answer::Unable);
        }
        let (kind, class, life, length) = (be16(b, next), be16(b, next + 2), be32(b, next + 4), be16(b, next + 8) as usize);
        let life = if life >> 31 != 0 { 0 } else { life };
        let body = next + 10;
        if b.len() < body + length {
            return Some(Answer::Unable);
        }
        if class == 1 && i < answers {
            match kind {
                ADDRESS if length == 4 => found.push((owner, ip_at(b, body), life)),
                ALIAS => {
                    let Some((to, _)) = read_name(b, body) else { return Some(Answer::Unable) };
                    aliases.push((owner, to, life));
                }
                _ => {}
            }
        } else if class == 1 && kind == AUTHORITY && length >= 22 {
            no = Some(life.min(be32(b, body + length - 4)));
        }
        at = body + length;
    }
    for _ in 0..MOST_ALIASES {
        let here: Vec<Ip> = found.iter().filter(|f| f.0 == wanted).map(|f| f.1).take(MOST_ADDRESSES).collect();
        if !here.is_empty() {
            let life = found.iter().filter(|f| f.0 == wanted).map(|f| f.2).min().unwrap_or(0).min(left);
            return Some(Answer::Found(here, life));
        }
        let Some((_, to, life)) = aliases.iter().find(|a| a.0 == wanted) else { break };
        left = left.min(*life);
        wanted = to.clone();
    }
    Some(Answer::Nothing(no.unwrap_or(0).min(LONGEST_NO)))
}

pub fn reply_here(ask: &[u8]) -> Option<Vec<u8>> {
    if ask.len() < HEADER || ask[2] & 0xF8 != 0 || be16(ask, 4) != 1 {
        return None;
    }
    let (name, at) = read_name(ask, HEADER)?;
    let kind = be16(ask.get(at..at + 4)?, 0);
    if !is_home(&name) {
        return None;
    }
    let mut b = ask[..at + 4].to_vec();
    b[2] = 0x84 | ask[2] & 1;
    b[3] = 0x80;
    b[6..12].fill(0);
    if kind == ADDRESS {
        b[7] = 1;
        b.extend_from_slice(&[0xC0, HEADER as u8, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4]);
        b.extend_from_slice(&HERE);
    }
    Some(b)
}

#[derive(Debug, Default)]
pub struct Memory {
    known: Vec<(String, Vec<Ip>, u64)>,
}

impl Memory {
    const MOST: usize = 256;

    pub fn recall(&self, now: u64, name: &str) -> Option<&[Ip]> {
        self.known.iter().find(|k| k.0 == name && k.2 > now).map(|k| k.1.as_slice())
    }

    pub fn keep(&mut self, now: u64, name: &str, ips: Vec<Ip>, seconds: u32) {
        self.known.retain(|k| k.2 > now && k.0 != name);
        if seconds == 0 {
            return;
        }
        if self.known.len() == Memory::MOST {
            if let Some(first) = (0..self.known.len()).min_by_key(|&i| self.known[i].2) {
                self.known.swap_remove(first);
            }
        }
        self.known.push((name.into(), ips, now + seconds as u64 * 1_000_000));
    }

    pub fn clear(&mut self) {
        self.known.clear();
    }
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use crate::chance::Chance;

    pub fn respond(ask: &[u8], code: u8, records: &[(&[u8], u16, u32, &[u8])]) -> Vec<u8> {
        let mut b = ask.to_vec();
        b[2] = 0x81;
        b[3] = 0x80 | code;
        b[7] = records.iter().filter(|r| r.1 != AUTHORITY).count() as u8;
        b[9] = records.iter().filter(|r| r.1 == AUTHORITY).count() as u8;
        for (owner, kind, life, body) in records {
            b.extend_from_slice(owner);
            b.extend_from_slice(&kind.to_be_bytes());
            b.extend_from_slice(&[0, 1]);
            b.extend_from_slice(&life.to_be_bytes());
            b.extend_from_slice(&(body.len() as u16).to_be_bytes());
            b.extend_from_slice(body);
        }
        b
    }

    const SELF: &[u8] = &[0xC0, 12];

    #[test]
    fn names_are_tidied_or_refused() {
        assert_eq!(tidy("Example.ORG.").as_deref(), Some("example.org"));
        let long = "a".repeat(64);
        let deep = ["a"; 127].join(".");
        assert_eq!(tidy(&deep).as_deref(), Some(deep.as_str()));
        for bad in ["", ".", "a..b", ".a", "a b", "caf\u{e9}.fr", &long, &["a"; 128].join(".")] {
            assert_eq!(tidy(bad), None, "{bad}");
        }
    }

    #[test]
    fn addresses_are_read() {
        let q = question(77, "www.example.org");
        let r = respond(&q, 0, &[(SELF, 1, 300, &[1, 2, 3, 4]), (SELF, 28, 5, &[0; 16]), (SELF, 1, 200, &[1, 2, 3, 5])]);
        assert_eq!(read(&r, 77, "www.example.org"), Some(Answer::Found(vec![[1, 2, 3, 4], [1, 2, 3, 5]], 200)));
        assert_eq!(read(&r, 78, "www.example.org"), None, "another question's number");
        assert_eq!(read(&r, 77, "www.example.com"), None, "another name");
        assert_eq!(read(&q, 77, "www.example.org"), None, "a question is no answer");
    }

    #[test]
    fn aliases_are_followed_in_any_order_and_not_in_circles() {
        let q = question(1, "a.b");
        let (x, y) = (b"\x01x\x00".as_slice(), b"\x01y\x00".as_slice());
        let r = respond(&q, 0, &[(y, 1, 50, &[9, 9, 9, 9]), (x, 5, 30, y), (SELF, 5, 99, x), (b"\x01z\x00", 1, 1, &[6, 6, 6, 6])]);
        assert_eq!(read(&r, 1, "a.b"), Some(Answer::Found(vec![[9, 9, 9, 9]], 30)));
        let r = respond(&q, 0, &[(x, 5, 30, y), (y, 5, 30, x), (SELF, 5, 99, x)]);
        assert_eq!(read(&r, 1, "a.b"), Some(Answer::Nothing(0)));
    }

    #[test]
    fn no_is_remembered_as_long_as_the_zone_says() {
        let q = question(1, "no.such");
        let mut soa = b"\x01m\x00\x01r\x00".to_vec();
        soa.extend_from_slice(&[0; 16]);
        soa.extend_from_slice(&120u32.to_be_bytes());
        assert_eq!(read(&respond(&q, 3, &[(b"\x00", 6, 900, &soa)]), 1, "no.such"), Some(Answer::Nothing(120)));
        assert_eq!(read(&respond(&q, 2, &[]), 1, "no.such"), Some(Answer::Unable));
        let mut cut = respond(&q, 0, &[]);
        cut[2] |= 2;
        assert_eq!(read(&cut, 1, "no.such"), Some(Answer::Cut));
    }

    #[test]
    fn names_that_point_at_themselves_end() {
        let q = question(1, "a");
        for body in [&[0xC0u8, 15][..], &[0xC0, 40], &[0xFF, 0xFF], &[0x40, 1], &[63]] {
            let r = respond(&q, 0, &[(SELF, 5, 9, body)]);
            assert_eq!(read(&r, 1, "a"), Some(if body == [0xC0, 15] { Answer::Nothing(0) } else { Answer::Unable }), "{body:?}");
        }
    }

    #[test]
    fn this_computer_knows_its_own_name() {
        let r = reply_here(&question(5, "localhost")).unwrap();
        assert_eq!(read(&r, 5, "localhost"), Some(Answer::Found(vec![HERE], 60)));
        assert!(reply_here(&question(5, "example.org")).is_none());
        let mut six = question(5, "x.localhost");
        let at = six.len() - 3;
        six[at] = 28;
        assert_eq!(reply_here(&six).unwrap()[7], 0);
    }

    #[test]
    fn memory_forgets_in_time() {
        let mut m = Memory::default();
        m.keep(0, "a", vec![[1; 4]], 10);
        assert_eq!(m.recall(9_999_999, "a"), Some(&[[1u8; 4]][..]));
        assert_eq!(m.recall(10_000_000, "a"), None);
        for i in 0..1000 {
            m.keep(0, &format!("n{i}"), vec![], 100 + i);
        }
        assert!(m.known.len() == Memory::MOST && m.recall(1, "n999").is_some() && m.recall(1, "n0").is_none());
    }

    #[test]
    fn damaged_answers_never_panic() {
        let mut c = Chance::new([8, 8]);
        let q = question(1, "www.example.org");
        let good = respond(&q, 0, &[(SELF, 5, 9, b"\x03cdn\xC0\x10"), (b"\x03cdn\xC0\x10", 1, 300, &[1, 2, 3, 4]), (SELF, 6, 9, &[0; 22])]);
        assert!(matches!(read(&good, 1, "www.example.org"), Some(Answer::Found(..))));
        for n in 0..good.len() {
            let _ = read(&good[..n], 1, "www.example.org");
        }
        for _ in 0..300_000 {
            let mut bad = good.clone();
            for _ in 0..1 + c.below(6) {
                let at = 2 + c.below(bad.len() as u32 - 2) as usize;
                bad[at] = c.next() as u8;
            }
            if let Some(Answer::Found(ips, life)) = read(&bad, 1, "www.example.org") {
                assert!(!ips.is_empty() && ips.len() <= MOST_ADDRESSES && life <= LONGEST);
            }
            let _ = reply_here(&bad);
        }
    }
}
