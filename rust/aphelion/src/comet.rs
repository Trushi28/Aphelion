use crate::channel::{Channel, MAX_BYTES, Message};
use crate::cord::{self, Cord};
use crate::error::{Error, Result};
use crate::handle::{Handle, Ready, Rights};
use crate::time;
use alloc::string::String;
use alloc::vec::Vec;
use core::fmt;
use core::time::Duration;

pub const VERSION: u8 = 0xC1;
pub const HEADER: usize = 8;
pub const MOST_NAME: usize = 32;
pub const MOST_PLACE: usize = MAX_BYTES - HEADER;
pub const HELLO: usize = 16;
pub const LETTER: usize = 8;
pub const MOST_LETTER: usize = 16356;
pub const NOBODY: u16 = 0xFFFF;
pub const NOT_CARRIED: u16 = 0xFFFE;
pub const POLITE_VISITORS: u8 = 1;
pub const SHUT: u8 = 2;
const ROOM: usize = 32768;

pub type Ip = [u8; 4];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Kind {
    Call = b'c',
    Answer = b'a',
    Post = b'p',
    Find = b'f',
    Knock = b'k',
    State = b's',
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Request {
    pub kind: Kind,
    pub flags: u8,
    pub port: u16,
    pub own: u16,
    pub name: String,
    pub place: String,
}

impl Request {
    pub fn new(kind: Kind, name: &str, place: &str, port: u16) -> Request {
        Request { kind, flags: 0, port, own: 0, name: name.into(), place: place.into() }
    }

    pub fn write(&self) -> Option<Vec<u8>> {
        if self.place.len() > MOST_PLACE {
            return None;
        }
        let mut name = crate::sound::plain(&self.name);
        while name.len() > MOST_NAME.min(MOST_PLACE - self.place.len()) {
            name.pop();
        }
        let mut b = Vec::with_capacity(MAX_BYTES);
        b.extend_from_slice(&[VERSION, self.kind as u8, self.flags, name.len() as u8]);
        b.extend_from_slice(&self.port.to_le_bytes());
        b.extend_from_slice(&self.own.to_le_bytes());
        b.extend_from_slice(name.as_bytes());
        b.extend_from_slice(self.place.as_bytes());
        Some(b)
    }

    pub fn read(b: &[u8]) -> Option<Request> {
        if b.len() < HEADER || b[0] != VERSION || b[3] as usize > MOST_NAME {
            return None;
        }
        let kind = [Kind::Call, Kind::Answer, Kind::Post, Kind::Find, Kind::Knock, Kind::State].into_iter().find(|k| *k as u8 == b[1])?;
        let (name, place) = b[HEADER..].split_at_checked(b[3] as usize)?;
        let text = |b: &[u8]| core::str::from_utf8(b).ok().map(crate::sound::plain);
        let whole = core::str::from_utf8(place).ok()?;
        if whole.chars().any(char::is_control) {
            return None;
        }
        Some(Request { kind, flags: b[2], port: u16::from_le_bytes([b[4], b[5]]), own: u16::from_le_bytes([b[6], b[7]]), name: text(name)?, place: whole.into() })
    }
}

macro_rules! reasons {
    ($($name:ident = $code:literal, $words:literal;)*) => {
        #[derive(Clone, Copy, Debug, PartialEq, Eq)]
        #[repr(u8)]
        pub enum Why { $($name = $code),* }

        impl Why {
            pub fn from_code(code: u8) -> Why {
                match code { $($code => Why::$name,)* _ => Why::Broken }
            }

            pub fn words(self) -> &'static str {
                match self { $(Why::$name => $words),* }
            }
        }
    };
}

reasons! {
    Refused = 1, "somebody is there, but nobody answers at that port";
    Silent = 2, "no answer";
    NoWay = 3, "there is no way to that place";
    NoNetwork = 4, "this computer is not connected to a network";
    NoSuchName = 5, "no place has that name";
    PortTaken = 6, "another program is using that port";
    TooMany = 7, "too many conversations at once";
    NoNamers = 8, "the computers that know the names do not answer";
    Broken = 9, "the line broke";
    Nonsense = 10, "the request makes no sense";
    Recalled = 12, "it was called back";
    NoComet = 11, "this program was not given a way out of this computer";
}

impl fmt::Display for Why {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.words())
    }
}

impl From<Error> for Why {
    fn from(e: Error) -> Why {
        if e == Error::Limit { Why::TooMany } else { Why::Broken }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Place {
    pub ip: Ip,
    pub port: u16,
}

impl fmt::Display for Place {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let [a, b, c, d] = self.ip;
        write!(f, "{a}.{b}.{c}.{d}")?;
        if self.port != 0 { write!(f, ":{}", self.port) } else { Ok(()) }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Hello {
    pub why: Option<Why>,
    pub here: Place,
    pub there: Place,
}

impl Hello {
    pub fn write(&self) -> [u8; HELLO] {
        let mut b = [0; HELLO];
        b[0] = self.why.map_or(0, |w| w as u8);
        b[4..8].copy_from_slice(&self.here.ip);
        b[8..10].copy_from_slice(&self.here.port.to_le_bytes());
        b[10..12].copy_from_slice(&self.there.port.to_le_bytes());
        b[12..].copy_from_slice(&self.there.ip);
        b
    }

    pub fn read(b: &[u8]) -> Option<Hello> {
        let b: &[u8; HELLO] = b.try_into().ok()?;
        let place = |at: usize, port: usize| Place { ip: [b[at], b[at + 1], b[at + 2], b[at + 3]], port: u16::from_le_bytes([b[port], b[port + 1]]) };
        Some(Hello { why: (b[0] != 0).then(|| Why::from_code(b[0])), here: place(4, 8), there: place(12, 10) })
    }

    pub fn no(why: Why) -> Hello {
        let none = Place { ip: [0; 4], port: 0 };
        Hello { why: Some(why), here: none, there: none }
    }
}

pub fn letter_head(place: Place, length: u16) -> [u8; LETTER] {
    let (n, p, i) = (length.to_le_bytes(), place.port.to_le_bytes(), place.ip);
    [n[0], n[1], p[0], p[1], i[0], i[1], i[2], i[3]]
}

pub fn read_letter(b: &[u8]) -> Option<(Place, u16)> {
    let h = b.get(..LETTER)?;
    Some((Place { ip: [h[4], h[5], h[6], h[7]], port: u16::from_le_bytes([h[2], h[3]]) }, u16::from_le_bytes([h[0], h[1]])))
}

/// The way out of this computer.
#[derive(Debug)]
pub struct Comet {
    line: Handle,
    name: String,
}

/// A conversation with another computer.
#[derive(Debug)]
pub struct Line {
    pub cord: Cord,
    pub here: Place,
    pub there: Place,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct State {
    pub card: bool,
    pub cable: bool,
    pub address: Option<(Ip, u8)>,
    pub gate: Option<Ip>,
    pub namers: Vec<Ip>,
}

type Outcome<T> = core::result::Result<T, Why>;

impl Comet {
    pub(crate) fn new(line: Handle, name: &str) -> Comet {
        Comet { line, name: name.into() }
    }

    pub fn share(&self) -> Result<Handle> {
        self.line.narrow(Rights::WRITE | Rights::DELEGATE)
    }

    fn send(&self, request: Request, mut give: impl FnMut() -> Result<Handle>) -> Outcome<()> {
        let bytes = Request { name: self.name.clone(), ..request }.write().ok_or(Why::NoSuchName)?;
        loop {
            let line = Channel(self.share()?);
            match line.send(&bytes, Vec::from([give()?])) {
                Ok(()) => return Ok(()),
                Err(Error::NotReady) => line.0.wait(Ready::WRITABLE, None)?,
                Err(_) => return Err(Why::NoComet),
            };
        }
    }

    fn talk(&self, request: Request) -> Outcome<Channel> {
        let mut kept = None;
        self.send(request, || {
            let (mine, theirs) = Channel::pair()?;
            kept = Some(mine);
            Ok(theirs.0)
        })?;
        kept.ok_or(Why::Broken)
    }

    pub fn call(&self, place: &str, port: u16) -> Outcome<Line> {
        self.call_within(place, port, None)
    }

    /// Gives up as `Why::Silent` when nobody has answered in that time.
    pub fn call_within(&self, place: &str, port: u16, limit: Option<Duration>) -> Outcome<Line> {
        let end = limit.map(|l| time::since_start().saturating_add(l));
        let mut kept = None;
        self.send(Request::new(Kind::Call, "", place, port), || {
            let (mine, theirs) = Cord::pair(ROOM, 0)?;
            kept = Some(mine);
            Ok(theirs.0)
        })?;
        let cord = kept.ok_or(Why::Broken)?;
        let mut b = [0; HELLO];
        let mut have = 0;
        while have < HELLO {
            match cord.try_read(&mut b[have..]) {
                Err(Error::NotReady) => {
                    let left = end.map(|e| e.saturating_sub(time::since_start()));
                    if left.is_some_and(|l| l.is_zero()) {
                        return Err(Why::Silent);
                    }
                    let _ = cord.0.wait(Ready::READABLE, left);
                }
                Ok(0) | Err(_) => return Err(Why::Broken),
                Ok(n) => have += n,
            }
        }
        let hello = Hello::read(&b).ok_or(Why::Broken)?;
        match hello.why {
            Some(why) => Err(why),
            None => Ok(Line { cord, here: hello.here, there: hello.there }),
        }
    }

    /// Port 0 lets Comet choose one.
    pub fn answer(&self, port: u16) -> Outcome<Door> {
        let talk = self.talk(Request::new(Kind::Answer, "", "", port))?;
        let hello = Hello::read(&talk.receive()?.bytes).ok_or(Why::Broken)?;
        match hello.why {
            Some(why) => Err(why),
            None => Ok(Door { talk, at: hello.here }),
        }
    }

    pub fn post(&self, port: u16) -> Outcome<Post> {
        let mut kept = None;
        self.send(Request::new(Kind::Post, "", "", port), || {
            let (mine, theirs) = Cord::pair(cord::MOST, cord::WHOLE)?;
            kept = Some(mine);
            Ok(theirs.0)
        })?;
        let cord = kept.ok_or(Why::Broken)?;
        let mut b = [0; HELLO];
        let n = cord.read(&mut b)?;
        let hello = Hello::read(&b[..n]).ok_or(Why::Broken)?;
        match hello.why {
            Some(why) => Err(why),
            None => Ok(Post { cord, at: hello.here }),
        }
    }

    pub fn find(&self, name: &str) -> Outcome<Vec<Ip>> {
        let reply = self.talk(Request::new(Kind::Find, "", name, 0))?.receive()?.bytes;
        match reply.split_first() {
            Some((0, ips)) => Ok(ips.chunks_exact(4).map(|c| [c[0], c[1], c[2], c[3]]).collect()),
            Some((&code, _)) => Err(Why::from_code(code)),
            None => Err(Why::Broken),
        }
    }

    pub fn knock(&self, place: &str) -> Outcome<(Ip, Duration, u8)> {
        let b = self.talk(Request::new(Kind::Knock, "", place, 0))?.receive()?.bytes;
        match *b.as_slice() {
            [0, life, a, b, c, d, w, x, y, z] => Ok(([a, b, c, d], Duration::from_micros(u32::from_le_bytes([w, x, y, z]) as u64), life)),
            [code, ..] if code != 0 => Err(Why::from_code(code)),
            _ => Err(Why::Broken),
        }
    }

    pub fn state(&self) -> Outcome<State> {
        State::read(&self.talk(Request::new(Kind::State, "", "", 0))?.receive()?.bytes).ok_or(Why::Broken)
    }
}

impl State {
    pub fn write(&self) -> Vec<u8> {
        let (ip, bits) = self.address.unwrap_or_default();
        let mut b = Vec::from([0, self.card as u8 | (self.cable as u8) << 1 | (self.address.is_some() as u8) << 2 | (self.gate.is_some() as u8) << 3, bits]);
        b.extend_from_slice(&ip);
        b.extend_from_slice(&self.gate.unwrap_or_default());
        self.namers.iter().for_each(|n| b.extend_from_slice(n));
        b
    }

    pub fn read(b: &[u8]) -> Option<State> {
        let ip = |at: usize| [b[at], b[at + 1], b[at + 2], b[at + 3]];
        if b.len() < 11 || b[0] != 0 || b[2] > 32 {
            return None;
        }
        Some(State { card: b[1] & 1 != 0, cable: b[1] & 2 != 0, address: (b[1] & 4 != 0).then(|| (ip(3), b[2])), gate: (b[1] & 8 != 0).then(|| ip(7)), namers: b[11..].chunks_exact(4).map(|c| [c[0], c[1], c[2], c[3]]).collect() })
    }
}

/// A port of this computer that other computers can call.
#[derive(Debug)]
pub struct Door {
    talk: Channel,
    pub at: Place,
}

impl Door {
    pub fn visitor(&self) -> Outcome<Line> {
        let Message { bytes, handles } = self.talk.receive()?;
        let hello = Hello::read(&bytes).ok_or(Why::Broken)?;
        if let Some(why) = hello.why {
            return Err(why);
        }
        let cord = handles.into_iter().next().and_then(Cord::from_handle).ok_or(Why::Broken)?;
        Ok(Line { cord, here: hello.here, there: hello.there })
    }
}

/// A port for single letters, which may get lost on the way.
#[derive(Debug)]
pub struct Post {
    cord: Cord,
    pub at: Place,
}

impl Post {
    pub fn send(&self, to: Place, data: &[u8]) -> Result<()> {
        if data.len() > MOST_LETTER {
            return Err(Error::TooBig);
        }
        let mut b = Vec::with_capacity(LETTER + data.len());
        b.extend_from_slice(&letter_head(to, data.len() as u16));
        b.extend_from_slice(data);
        self.cord.write_all(&b)
    }

    /// `None` in place of the letter: nobody is at that place, or the letter could not be carried.
    pub fn receive(&self) -> Result<(Place, Option<Vec<u8>>)> {
        let mut head = [0; LETTER];
        if self.cord.read(&mut head)? != LETTER {
            return Err(Error::Closed);
        }
        let (from, length) = read_letter(&head).ok_or(Error::Invalid)?;
        if length >= NOT_CARRIED {
            return Ok((from, None));
        }
        let mut data = alloc::vec![0; length as usize];
        if length != 0 && self.cord.read(&mut data)? != data.len() {
            return Err(Error::Invalid);
        }
        Ok((from, Some(data)))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_request_is_read_back() {
        for (name, place) in [("fetch", "example.org"), ("", ""), ("caf\u{e9}", "10.0.2.2")] {
            let r = Request { flags: 1, own: 5, ..Request::new(Kind::Call, name, place, 443) };
            assert_eq!(Request::read(&r.write().unwrap()), Some(r));
        }
        let long = "x".repeat(MOST_PLACE);
        let r = Request::new(Kind::Find, "program", &long, 0);
        assert_eq!(Request::read(&r.write().unwrap()).unwrap(), Request { name: "".into(), ..r }, "the place matters more than the name");
        assert_eq!(Request::new(Kind::Find, "", &"x".repeat(MOST_PLACE + 1), 0).write(), None);
    }

    #[test]
    fn broken_requests_are_refused() {
        let good = Request::new(Kind::Call, "abc", "example.org", 80).write().unwrap();
        for (at, value) in [(0, 0), (1, b'z'), (3, 33), (3, 200), (HEADER, 0xFF), (HEADER + 5, 7), (HEADER + 5, 0xFF)] {
            let mut bad = good.clone();
            bad[at] = value;
            assert_eq!(Request::read(&bad), None, "byte {at}");
        }
        for n in 0..HEADER + 3 {
            assert_eq!(Request::read(&good[..n]), None);
        }
    }

    #[test]
    fn greetings_letters_and_states() {
        let h = Hello { why: None, here: Place { ip: [10, 0, 2, 15], port: 50000 }, there: Place { ip: [1, 2, 3, 4], port: 80 } };
        assert_eq!(Hello::read(&h.write()), Some(h));
        assert_eq!(Hello::read(&Hello::no(Why::Silent).write()).unwrap().why, Some(Why::Silent));
        assert_eq!(Hello::read(&[0; 15]), None);
        assert_eq!(read_letter(&letter_head(h.there, 700)), Some((h.there, 700)));
        for s in [State::default(), State { card: true, cable: true, address: Some(([10, 0, 2, 15], 24)), gate: Some([10, 0, 2, 2]), namers: vec![[10, 0, 2, 3], [8; 4]] }] {
            assert_eq!(State::read(&s.write()), Some(s));
        }
        assert_eq!(State::read(&[0; 10]), None);
    }

    #[test]
    fn every_reason_has_its_own_code_and_words() {
        for code in 1..=12 {
            assert!(Why::from_code(code) as u8 == code && !Why::from_code(code).words().is_empty());
        }
        assert_eq!(Why::from_code(200), Why::Broken);
        assert_eq!(alloc::format!("{}", Place { ip: [1, 2, 3, 4], port: 80 }), "1.2.3.4:80");
    }
}
