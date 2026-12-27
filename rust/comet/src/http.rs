use crate::frames::read_place;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;

pub const MOST_HEAD: usize = 64 * 1024;
const MOST_HOST: usize = 200;
const MOST_PATH: usize = 2048;
const MOST_CHUNK_LINE: usize = 1024;

/// How to talk to a place: nobody said, so that only the two can read it, or so that everybody on the way can.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Way {
    Any,
    Sealed,
    Open,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Address {
    pub way: Way,
    pub host: String,
    pub port: Option<u16>,
    pub path: String,
}

const SEALED_PORT: u16 = 443;
const OPEN_PORT: u16 = 80;

fn starts(text: &str, with: &str) -> bool {
    text.get(..with.len()).is_some_and(|t| t.eq_ignore_ascii_case(with))
}

impl Address {
    pub fn read(text: &str) -> Result<Address, &'static str> {
        let (way, rest) = match text.split_once("://") {
            Some((scheme, rest)) if scheme.eq_ignore_ascii_case("https") => (Way::Sealed, rest),
            Some((scheme, rest)) if scheme.eq_ignore_ascii_case("http") => (Way::Open, rest),
            Some(_) => return Err("I only know addresses that start with https:// or http://"),
            None => (Way::Any, text),
        };
        let end = rest.find(['/', '?', '#']).unwrap_or(rest.len());
        let (whom, path) = rest.split_at(end);
        if whom.contains('@') {
            return Err("I do not send names and passwords");
        }
        let (host, port) = match whom.rsplit_once(':') {
            None => (whom, None),
            Some((host, port)) => (host, Some(port.parse().ok().filter(|p| *p != 0 && port.bytes().all(|b| b.is_ascii_digit())).ok_or("the number after : must be between 1 and 65535")?)),
        };
        let plain = |b: u8| b.is_ascii_alphanumeric() || b"-._".contains(&b);
        if host.is_empty() || host.len() > MOST_HOST || !host.bytes().all(plain) {
            return Err("that is not the address of a place");
        }
        let path = path.split('#').next().unwrap_or("");
        let mut clean = String::from(if path.starts_with('/') { "" } else { "/" });
        for b in path.bytes() {
            if b <= b' ' || b >= 0x7F || b == b'"' {
                clean.push_str(&format!("%{b:02X}"));
            } else {
                clean.push(b as char);
            }
        }
        if clean.len() > MOST_PATH {
            return Err("that address is too long");
        }
        let way = match (way, port) {
            (Way::Any, Some(SEALED_PORT)) => Way::Sealed,
            (Way::Any, Some(OPEN_PORT)) => Way::Open,
            _ => way,
        };
        Ok(Address { way, host: host.to_ascii_lowercase(), port, path: clean })
    }

    pub fn port(&self) -> u16 {
        self.port.unwrap_or(if self.way == Way::Open { OPEN_PORT } else { SEALED_PORT })
    }

    fn scheme(&self) -> &'static str {
        if self.way == Way::Open { "http" } else { "https" }
    }

    /// Where the place sends us on. It never leads from a sealed line to an open one.
    pub fn follow(&self, to: &str) -> Result<Address, &'static str> {
        if starts(to, "https://") {
            return Address::read(to);
        }
        if starts(to, "http://") {
            return if self.way == Way::Open { Address::read(to) } else { Err("it wants to go on where everybody on the way can read and change things; with http:// in front I do that") };
        }
        if to.starts_with("//") {
            return Address::read(&format!("{}:{to}", self.scheme()));
        }
        let path = self.path.split('?').next().unwrap_or("/");
        let path = match to.as_bytes().first() {
            Some(b'/') => to.to_string(),
            Some(b'?') => format!("{path}{to}"),
            _ => format!("{}{to}", &path[..path.rfind('/').map_or(0, |i| i + 1)]),
        };
        Address::read(&format!("{}://{}:{}{path}", self.scheme(), self.host, self.port()))
    }

    pub fn ask(&self) -> String {
        self.ask_with(None)
    }

    /// Asks, or hands over the answers of a form.
    pub fn ask_with(&self, body: Option<&str>) -> String {
        let usual = if self.way == Way::Open { OPEN_PORT } else { SEALED_PORT };
        let host = if self.port() == usual { self.host.clone() } else { format!("{}:{}", self.host, self.port()) };
        let (verb, extent) = match body {
            Some(b) => ("POST", format!("Content-Type: application/x-www-form-urlencoded\r\nContent-Length: {}\r\n", b.len())),
            None => ("GET", String::new()),
        };
        format!("{verb} {} HTTP/1.1\r\nHost: {host}\r\nUser-Agent: Mozilla/5.0 (compatible; Visit/1.0)\r\nAccept: */*\r\nAccept-Encoding: identity\r\n{extent}Connection: close\r\n\r\n{}", self.path, body.unwrap_or(""))
    }

    /// What to call the thing that comes from here.
    pub fn name(&self) -> String {
        let path = self.path.split('?').next().unwrap_or("");
        let last = path.trim_end_matches('/').rsplit('/').next().unwrap_or("");
        let name = plain_name(&unescape(last));
        if name.is_empty() { if read_place(&self.host).is_some() { "index.html".into() } else { format!("{}.html", self.host) } } else { name }
    }
}

pub fn plain_name(name: &str) -> String {
    const MOST: usize = 40;
    let clean: String = name.chars().map(|c| if c.is_control() || "/\\:".contains(c) { ' ' } else { c }).collect();
    let clean = clean.trim_start_matches(['.', ' ']).trim_end();
    if clean.len() <= MOST {
        return clean.into();
    }
    let ending = clean.rfind('.').map(|i| &clean[i..]).filter(|e| e.len() <= 8).unwrap_or("");
    let mut end = MOST - ending.len();
    while !clean.is_char_boundary(end) {
        end -= 1;
    }
    format!("{}{ending}", &clean[..end])
}

pub fn unescape(text: &str) -> String {
    let b = text.as_bytes();
    let digit = |i: usize| b.get(i).and_then(|c| (*c as char).to_digit(16));
    let (mut out, mut at) = (Vec::with_capacity(b.len()), 0);
    while at < b.len() {
        match (b[at], digit(at + 1), digit(at + 2)) {
            (b'%', Some(h), Some(l)) => {
                out.push((h * 16 + l) as u8);
                at += 3;
            }
            (c, ..) => {
                out.push(c);
                at += 1;
            }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

pub fn escape(text: &str) -> String {
    text.bytes().map(|b| if b.is_ascii_alphanumeric() || b"-._~".contains(&b) { (b as char).to_string() } else { format!("%{b:02X}") }).collect()
}

pub fn page_text(text: &str) -> String {
    text.chars().map(|c| match c { '<' => "&lt;".into(), '>' => "&gt;".into(), '&' => "&amp;".into(), '"' => "&quot;".into(), c => c.to_string() }).collect()
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Extent {
    Bytes(u64),
    Chunks,
    ToTheEnd,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Head {
    pub code: u16,
    pub extent: Extent,
    pub to: Option<String>,
    pub bytes: usize,
}

fn end_of_head(b: &[u8]) -> Option<usize> {
    let mut from = 0;
    loop {
        let line = from + b[from..].iter().position(|c| *c == b'\n')?;
        if b[from..line].iter().all(|c| *c == b'\r') && line - from <= 1 && from != 0 {
            return Some(line + 1);
        }
        from = line + 1;
    }
}

const NONSENSE: &str = "the answer makes no sense";

impl Head {
    /// `None` while the head has not arrived in full.
    pub fn read(b: &[u8]) -> Result<Option<Head>, &'static str> {
        let known = b.len().min(5);
        if b[..known] != b"HTTP/"[..known] {
            return Err("somebody answers there, but does not speak http");
        }
        let Some(bytes) = end_of_head(b) else {
            return if b.len() >= MOST_HEAD { Err(NONSENSE) } else { Ok(None) };
        };
        let mut lines = b[..bytes].split(|c| *c == b'\n').map(|l| l.strip_suffix(b"\r").unwrap_or(l));
        let first = lines.next().unwrap_or(b"");
        let mut words = first.split(|c| *c == b' ');
        if !matches!(words.next(), Some(b"HTTP/1.0" | b"HTTP/1.1")) {
            return Err("that place speaks a kind of http I do not know");
        }
        let code = words.next().filter(|c| c.len() == 3).and_then(|c| core::str::from_utf8(c).ok()).and_then(|c| c.parse().ok()).filter(|c| (100..600).contains(c)).ok_or(NONSENSE)?;
        let (mut length, mut chunks, mut to) = (None, false, None);
        for line in lines.filter(|l| !l.is_empty()) {
            let Some(colon) = line.iter().position(|c| *c == b':') else { return Err(NONSENSE) };
            let (name, value) = (&line[..colon], line[colon + 1..].trim_ascii());
            if name.eq_ignore_ascii_case(b"content-length") {
                let n: u64 = core::str::from_utf8(value).ok().filter(|v| !v.is_empty() && v.bytes().all(|b| b.is_ascii_digit())).and_then(|v| v.parse().ok()).ok_or(NONSENSE)?;
                if length.is_some_and(|l| l != n) {
                    return Err(NONSENSE);
                }
                length = Some(n);
            } else if name.eq_ignore_ascii_case(b"transfer-encoding") {
                if !value.eq_ignore_ascii_case(b"chunked") || chunks {
                    return Err("the answer is packed in a way I do not know");
                }
                chunks = true;
            } else if name.eq_ignore_ascii_case(b"content-encoding") {
                if !value.eq_ignore_ascii_case(b"identity") {
                    return Err("the answer is packed in a way I do not know");
                }
            } else if name.eq_ignore_ascii_case(b"location") {
                to = core::str::from_utf8(value).ok().map(String::from);
            }
        }
        let extent = if (100..200).contains(&code) || code == 204 || code == 304 { Extent::Bytes(0) } else if chunks { Extent::Chunks } else { length.map_or(Extent::ToTheEnd, Extent::Bytes) };
        Ok(Some(Head { code, extent, to, bytes }))
    }
}

pub fn words_for(code: u16) -> String {
    let words = match code {
        400 => "it did not understand the question",
        401 | 403 => "it is not for everybody",
        404 => "there is no such thing there",
        410 => "it is gone for good",
        429 => "it asks for some quiet; try later",
        500..=599 => "that place has trouble of its own",
        _ => "it answered with something unexpected",
    };
    format!("{words} ({code})")
}

#[derive(Debug, PartialEq, Eq)]
enum Part {
    Size,
    Data(u64),
    After,
    Trailer,
    Over,
}

#[derive(Debug)]
pub struct Chunks {
    part: Part,
    line: Vec<u8>,
}

impl Default for Chunks {
    fn default() -> Chunks {
        Chunks { part: Part::Size, line: Vec::new() }
    }
}

impl Chunks {
    pub fn is_over(&self) -> bool {
        self.part == Part::Over
    }

    pub fn feed(&mut self, mut b: &[u8], mut keep: impl FnMut(&[u8])) -> Result<(), &'static str> {
        while !b.is_empty() && !self.is_over() {
            if let Part::Data(left) = &mut self.part {
                let n = (*left).min(b.len() as u64) as usize;
                keep(&b[..n]);
                b = &b[n..];
                *left -= n as u64;
                if *left == 0 {
                    self.part = Part::After;
                }
                continue;
            }
            let end = b.iter().position(|c| *c == b'\n');
            self.line.extend_from_slice(&b[..end.unwrap_or(b.len())]);
            if self.line.len() > MOST_CHUNK_LINE {
                return Err(NONSENSE);
            }
            let Some(end) = end else { return Ok(()) };
            b = &b[end + 1..];
            let whole = core::mem::take(&mut self.line);
            let line = whole.strip_suffix(b"\r").unwrap_or(&whole);
            self.part = match self.part {
                Part::Size => {
                    let digits = line.split(|c| *c == b';').next().unwrap_or(b"").trim_ascii();
                    let good = !digits.is_empty() && digits.len() <= 15 && digits.iter().all(u8::is_ascii_hexdigit);
                    let size = core::str::from_utf8(digits).ok().filter(|_| good).and_then(|d| u64::from_str_radix(d, 16).ok()).ok_or(NONSENSE)?;
                    if size == 0 { Part::Trailer } else { Part::Data(size) }
                }
                Part::After if line.is_empty() => Part::Size,
                Part::Trailer if line.is_empty() => Part::Over,
                Part::Trailer => Part::Trailer,
                _ => return Err(NONSENSE),
            };
        }
        Ok(())
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Wish {
    pub only_head: bool,
    pub path: String,
}

impl Wish {
    /// `None` while the wish has not arrived in full; an error is the code to answer with.
    pub fn read(b: &[u8]) -> Result<Option<Wish>, u16> {
        if b.first().is_some_and(|c| !c.is_ascii_alphabetic()) {
            return Err(400);
        }
        let Some(end) = end_of_head(b) else {
            return if b.len() >= MOST_HEAD { Err(431) } else { Ok(None) };
        };
        let first = b[..end].split(|c| *c == b'\n').next().map(|l| l.strip_suffix(b"\r").unwrap_or(l)).and_then(|l| core::str::from_utf8(l).ok()).ok_or(400u16)?;
        let mut words = first.split(' ');
        let (Some(verb), Some(path), Some(kind), None) = (words.next(), words.next(), words.next(), words.next()) else { return Err(400) };
        if !kind.starts_with("HTTP/1.") || !path.starts_with('/') {
            return Err(400);
        }
        let only_head = match verb {
            "GET" => false,
            "HEAD" => true,
            _ => return Err(405),
        };
        Ok(Some(Wish { only_head, path: unescape(path.split('?').next().unwrap_or("/")) }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::chance::Chance;

    #[test]
    fn addresses() {
        let good = |text: &str, host: &str, port, path: &str, name: &str| {
            let a = Address::read(text).unwrap();
            assert_eq!((a.host.as_str(), a.port(), a.path.as_str(), a.name().as_str()), (host, port, path, name), "{text}");
        };
        good("http://example.org", "example.org", 80, "/", "example.org.html");
        good("Example.ORG/a/b.txt", "example.org", 443, "/a/b.txt", "b.txt");
        good("10.0.2.2:8000/my%20book.txt?x=1#y", "10.0.2.2", 8000, "/my%20book.txt?x=1", "my book.txt");
        good("HTTP://10.0.2.2?q", "10.0.2.2", 80, "/?q", "index.html");
        good("a.b/x y", "a.b", 443, "/x%20y", "x y");
        good("a.b/%2e%2e%2fetc%2Fsecret", "a.b", 443, "/%2e%2e%2fetc%2Fsecret", "etc secret");
        good("a.b/caf\u{e9}/", "a.b", 443, "/caf%C3%A9/", "caf\u{e9}");
        good(&format!("a.b/{}.tar", "\u{e9}".repeat(60)), "a.b", 443, &format!("/{}.tar", "%C3%A9".repeat(60)), &format!("{}.tar", "\u{e9}".repeat(18)));
        good("https://a.b", "a.b", 443, "/", "a.b.html");
        good("HTTPS://a.b:8443/c", "a.b", 8443, "/c", "c");
        for (text, way) in [("a.b", Way::Any), ("a.b:8000", Way::Any), ("a.b:80", Way::Open), ("a.b:443", Way::Sealed), ("http://a.b:443", Way::Open), ("https://a.b:80", Way::Sealed)] {
            assert_eq!(Address::read(text).unwrap().way, way, "{text}");
        }
        for bad in ["", "http://", "https://", "ftp://a.b", "a.b:0/", "a.b:70000", "a.b:+1", "me:pw@a.b", "a b.c", "a\r\nX: y", "/x"] {
            assert!(Address::read(bad).is_err(), "{bad:?}");
        }
    }

    #[test]
    fn following() {
        let read = |t: &str| Address::read(t);
        let a = read("http://a.b:8000/one/two?x=/y").unwrap();
        for (to, text) in [("/z", "http://a.b:8000/z"), ("z", "http://a.b:8000/one/z"), ("?k", "http://a.b:8000/one/two?k"), ("//c.d/e", "http://c.d/e"), ("http://c.d/e", "http://c.d/e"), ("HTTP://c.d:81", "http://c.d:81/"), ("https://c.d/", "https://c.d")] {
            assert_eq!(a.follow(to), read(text), "{to}");
        }
        assert!(a.ask_with(Some("q=1")).starts_with("POST /one/two?x=/y HTTP/1.1\r\n") && a.ask_with(Some("q=1")).ends_with("\r\nContent-Length: 3\r\nConnection: close\r\n\r\nq=1"));
        assert_eq!(a.ask(), "GET /one/two?x=/y HTTP/1.1\r\nHost: a.b:8000\r\nUser-Agent: Mozilla/5.0 (compatible; Visit/1.0)\r\nAccept: */*\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n");
        let sealed = read("https://a.b/one/two").unwrap();
        for (to, text) in [("/z", "https://a.b:443/z"), ("z", "https://a.b:443/one/z"), ("//c.d/e", "https://c.d/e"), ("https://c.d:1/e", "https://c.d:1/e")] {
            assert_eq!(sealed.follow(to), read(text), "{to}");
        }
        for to in ["http://a.b/", "HTTP://c.d/x"] {
            assert!(sealed.follow(to).is_err() && read("a.b").unwrap().follow(to).is_err(), "a sealed line never leads to an open one");
        }
        for (text, host) in [("https://a.b", "a.b"), ("https://a.b:80", "a.b:80"), ("http://a.b:443", "a.b:443"), ("http://a.b:80", "a.b")] {
            assert!(read(text).unwrap().ask().contains(&format!("\r\nHost: {host}\r\n")), "{text}");
        }
    }

    #[test]
    fn heads() {
        let text = b"HTTP/1.1 200 OK\r\nContent-Length: 12\r\nX: y\r\n\r\nbody";
        for n in 0..text.len() - 4 {
            assert_eq!(Head::read(&text[..n]), Ok(None), "{n}");
        }
        assert_eq!(Head::read(text), Ok(Some(Head { code: 200, extent: Extent::Bytes(12), to: None, bytes: text.len() - 4 })));
        let read = |t: &str| Head::read(t.as_bytes()).map(Option::unwrap);
        assert_eq!(read("HTTP/1.0 200\n\n").unwrap().extent, Extent::ToTheEnd);
        assert_eq!(read("HTTP/1.1 200 OK\r\ntransfer-ENCODING:chunked\r\nContent-Length: 5\r\n\r\n").unwrap().extent, Extent::Chunks);
        assert_eq!(read("HTTP/1.1 302 Found\r\nLocation: /x\r\n\r\n").unwrap().to.as_deref(), Some("/x"));
        assert_eq!(read("HTTP/1.1 204 None\r\n\r\n").unwrap().extent, Extent::Bytes(0));
        for bad in ["SSH-2.0-x\r\n", "HTTP/2 200\r\n\r\n", "HTTP/1.1 20 OK\r\n\r\n", "HTTP/1.1 999 OK\r\n\r\n", "HTTP/1.1 200 OK\r\nbroken\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: -1\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\n", "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\n\r\n", "HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n"] {
            assert!(Head::read(bad.as_bytes()).is_err(), "{bad:?}");
        }
    }

    #[test]
    fn chunks_in_every_cut() {
        let text = b"4\r\nWiki\r\n6;x=y\r\npedia \r\nE\r\nin \r\n\r\nchunks.\r\n0\r\nTrailer: 1\r\n\r\nmore";
        for size in 1..text.len() {
            let (mut c, mut got) = (Chunks::default(), Vec::new());
            for part in text.chunks(size) {
                c.feed(part, |b| got.extend_from_slice(b)).unwrap();
            }
            assert!(c.is_over() && got == b"Wikipedia in \r\n\r\nchunks.", "{size}");
        }
        for bad in ["\r\n", "g\r\n", "-1\r\n", "+1\r\n", "1\r\nab\r\n", "ffffffffffffffff\r\n"] {
            assert!(Chunks::default().feed(bad.as_bytes(), |_| ()).is_err(), "{bad:?}");
        }
        assert!(Chunks::default().feed(&[b'1'; 2000], |_| ()).is_err());
    }

    #[test]
    fn wishes() {
        assert_eq!(Wish::read(b"GET /a%20b?c HTTP/1.1\r\nHost: x\r\n\r\n"), Ok(Some(Wish { only_head: false, path: "/a b".into() })));
        assert_eq!(Wish::read(b"HEAD / HTTP/1.0\r\n\r\n"), Ok(Some(Wish { only_head: true, path: "/".into() })));
        assert_eq!(Wish::read(b"GET / HTTP/1.1\r\n"), Ok(None));
        assert_eq!(Wish::read(&[22, 3, 1, 2, 0, 1]), Err(400), "somebody who wants to talk in secret is told at once");
        for (bad, code) in [(&b"POST / HTTP/1.1\r\n\r\n"[..], 405), (b"GET /\r\n\r\n", 400), (b"GET x HTTP/1.1\r\n\r\n", 400), (b"\xFF\xFF\r\n\r\n", 400)] {
            assert_eq!(Wish::read(bad), Err(code));
        }
        assert_eq!(Wish::read(&[b'a'; MOST_HEAD]), Err(431));
        assert_eq!(unescape(&escape("a b/\u{e9}%")), "a b/\u{e9}%");
        assert_eq!(page_text("<a & \"b\">"), "&lt;a &amp; &quot;b&quot;&gt;");
    }

    #[test]
    fn damaged_answers_never_panic() {
        let seeds: [&[u8]; 4] = [b"HTTP/1.1 200 OK\r\nContent-Length: 12\r\nTransfer-Encoding: chunked\r\nLocation: /\r\n\r\n", b"4\r\nWiki\r\n0\r\n\r\n", b"GET /%41%4 HTTP/1.1\r\n\r\n", b"http://a.b:80/%41?#"];
        let mut c = Chance::new([7, 7]);
        for i in 0..200_000 {
            let mut b = seeds[i % 4].to_vec();
            for _ in 0..1 + c.below(4) {
                let at = c.below(b.len() as u32) as usize;
                match c.below(3) {
                    0 => b[at] = c.next() as u8,
                    1 => b.truncate(at + 1),
                    _ => b.insert(at, b"\r\n:/%;0 "[c.below(8) as usize]),
                }
            }
            let _ = Head::read(&b);
            let _ = Wish::read(&b);
            let _ = Chunks::default().feed(&b, |_| ());
            if let Ok(text) = core::str::from_utf8(&b) {
                if let Ok(a) = Address::read(text) {
                    assert!(!a.name().contains(['/', '\n']) && a.name().len() <= 220 && !a.ask()[..a.ask().len() - 4].contains("\r\n\r\n"));
                }
            }
        }
    }
}
