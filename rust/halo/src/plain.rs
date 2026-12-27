use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::file::Folder;
use aphelion::io::{Stream, share_out, write_out};
use aphelion::process::{Ending, Out, Process};
use aphelion::{Error, Ready, Start, Watch, time, wait_any};
use core::time::Duration;
use halo::bag::{Bag, gather, network, passes_on};
use halo::clock::{Clock, ZONE, zone};
use halo::line::{Go, Line};
use halo::mind::{Deed, HELP, Known, Sort, Sound, understand};

const TURN: Duration = Duration::from_millis(1000);

struct Plain {
    start: Start,
    disk: Option<Folder>,
    apps: Folder,
    screen: (u16, u16),
    known: Known,
    line: Line,
    at: usize,
    words: bool,
    said: String,
    heard: Vec<u8>,
}

fn out(text: &str) -> Result<(), String> {
    write_out(text.as_bytes()).map_err(|e| e.to_string())
}

fn cut(text: &str, room: usize) -> String {
    if text.chars().count() <= room { text.into() } else { text.chars().take(room.saturating_sub(1)).chain(['…']).collect() }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Press {
    Letter(char),
    Enter,
    Back,
    BackWord,
    Tab,
    Escape,
    Up,
    Down,
    Left,
    Right,
    Start,
    End,
    Delete,
    Leave,
}

/// Takes one key off the front, or `None` when the rest of it has not come yet.
fn press(b: &mut Vec<u8>) -> Option<Press> {
    let (p, n) = match *b.first()? {
        b'\r' | b'\n' => (Press::Enter, 1),
        0x7F => (Press::Back, 1),
        8 | 0x17 => (Press::BackWord, 1),
        b'\t' => (Press::Tab, 1),
        3 | 4 => (Press::Leave, 1),
        0x1B if b.len() == 1 => (Press::Escape, 1),
        0x1B if matches!(b[1], b'[' | b'O') => {
            let end = b[2..].iter().position(|c| (0x40..=0x7E).contains(c))? + 2;
            let p = match (b[end], b[2]) {
                (b'A', _) => Press::Up,
                (b'B', _) => Press::Down,
                (b'C', _) => Press::Right,
                (b'D', _) => Press::Left,
                (b'H', _) => Press::Start,
                (b'F', _) => Press::End,
                (b'~', b'3') => Press::Delete,
                _ => Press::Letter('\0'),
            };
            (p, end + 1)
        }
        0x1B => (Press::Escape, 1),
        lead => {
            let long = match lead { 0xF0.. => 4, 0xE0.. => 3, 0xC0.. => 2, _ => 1 };
            let part = b.get(..long)?;
            (Press::Letter(core::str::from_utf8(part).ok().and_then(|s| s.chars().next()).unwrap_or('\0')), long)
        }
    };
    b.drain(..n);
    Some(p)
}

impl Plain {
    fn bag(&self) -> Bag<'_> {
        Bag { disk: self.disk.as_ref(), apps: &self.apps, sound: self.start.sound.as_ref(), comet: self.start.comet.as_ref(), panes: self.start.panes.as_ref(), work: None }
    }

    fn look(&mut self) {
        let ahead = self.disk.as_ref().and_then(|d| d.read(ZONE).ok()).and_then(|f| f.read_text().ok()).map_or(0, |t| zone(&t));
        self.known.clock = time::wall().ok().map(|w| Clock::here(w.as_secs(), ahead));
        self.known.net = network(self.start.comet.as_ref());
    }

    fn paint(&mut self) -> Result<(), String> {
        let room = self.screen.0 as usize - 2;
        let mut t = String::from("\x1b[H\x1b[2J");
        let time = self.known.clock.map_or(String::new(), |c| format!("{}  {}", c.time(), c.date()));
        let sound = if self.known.sound.there { format!("sound {}", self.known.sound.loudness) } else { "no sound".into() };
        t.push_str(&format!(" \x1b[38;2;255;158;100m○\x1b[0m \x1b[1mHalo\x1b[0m   {time}   \x1b[2m{} · {sound}\x1b[0m\n\n", self.known.net.words()));
        t.push_str(&format!(" \x1b[38;2;110;168;255m›\x1b[0m {}\n\n", if self.line.text.is_empty() { "\x1b[2mSay what you want, or an address\x1b[0m" } else { &self.line.text }));
        let offers = understand(&self.line.text, &self.known);
        self.at = self.at.min(offers.len().saturating_sub(1));
        if self.words {
            for (say, does) in HELP {
                t.push_str(&format!("   \x1b[38;2;110;168;255m{say:<16}\x1b[0m {}\n", cut(does, room.saturating_sub(20))));
            }
        }
        for (i, o) in offers.iter().enumerate() {
            let mark = if i == self.at { "\x1b[1m ▸ " } else { "   " };
            t.push_str(&format!("{mark}{}\x1b[0m\n", cut(&o.title, room)));
            let paint = if o.warns { "\x1b[38;2;255;107;122m" } else { "\x1b[2m" };
            let key = if i == self.at && o.deed != Deed::Nothing { "Enter " } else { "" };
            t.push_str(&format!("     {paint}{}\x1b[0m\n", cut(&format!("{key}{}", o.does), room - 4)));
        }
        if self.line.text.is_empty() && !self.words {
            for t2 in self.known.things.iter().filter(|t| t.place.starts_with("disk:")).take(8) {
                t.push_str(&format!("   {}  \x1b[2m{}\x1b[0m\n", cut(&t2.name, 30), cut(&t2.about, room.saturating_sub(36))));
            }
            t.push_str("\n   \x1b[2mhelp shows what you can say; Escape leaves\x1b[0m\n");
        }
        if !self.said.is_empty() {
            t.push_str(&format!("\n \x1b[38;2;155;131;255m│\x1b[0m {}\n", cut(&self.said, room)));
        }
        let x = 4 + self.line.text[..self.line.at].chars().count();
        t.push_str(&format!("\x1b[3;{x}H"));
        out(&t)
    }

    /// Lets a program have the keys and the screen until it ends.
    fn wait_for(&mut self, name: &str, p: Result<Process, Error>) {
        self.said = match p.and_then(|p| self.stay_with(&p, None)) {
            Ok(Ending::Status(0)) => format!("{name} is finished"),
            Ok(Ending::Status(n)) => format!("{name} ended with trouble ({n})"),
            Ok(Ending::Killed) => format!("{name} was stopped"),
            Ok(Ending::Fault(_)) => format!("{name} fell over"),
            Err(e) => format!("{name} does not start: {e}"),
        };
    }

    /// Whoever started Halo may ask it to stop the program that it waits for.
    /// With a line, it also carries questions to the kernel and answers back.
    fn stay_with(&mut self, p: &Process, line: Option<&Channel>) -> Result<Ending, Error> {
        loop {
            if let Some(ended) = p.ending()? {
                return Ok(ended);
            }
            while let Some(Ok(m)) = self.start.parent.as_ref().map(|l| l.try_receive()) {
                match *m.bytes.as_slice() {
                    [b'v', there, loudness, voices] => self.known.sound = Sound { there: there != 0, loudness, voices },
                    _ if m.bytes == b"stop" => {
                        p.kill()?;
                        self.tell_kernel(b"stopped");
                    }
                    [b'.', ..] => {
                        if let Some(l) = line {
                            let _ = l.send(&m.bytes, m.handles);
                        }
                    }
                    _ => {}
                }
            }
            while let Some(Ok(m)) = line.map(|l| l.try_receive()) {
                if passes_on(&m.bytes) {
                    self.tell_kernel(&m.bytes);
                }
            }
            let mut all = Vec::from([Watch::new(p.handle(), Ready::READABLE | Ready::HANGUP)]);
            all.extend(line.map(|l| Watch::new(&l.0, Ready::READABLE)));
            all.extend(self.start.parent.as_ref().map(|l| Watch::new(&l.0, Ready::READABLE)));
            let _ = wait_any(&mut all, None);
        }
    }

    fn give(&self) -> Result<(Stream, Stream), Error> {
        let keys = self.start.keys.as_ref().ok_or(Error::Invalid)?;
        Ok((keys.0.narrow(keys.0.rights()?).map(Stream)?, share_out()?))
    }

    fn helper(&mut self, name: &str, args: &[&str]) {
        let (cols, rows) = self.screen;
        let p = self.give().and_then(|(keys, to)| self.bag().helper_with(name, args, |l| l.keys(keys, cols, rows).out(Out::Stream(to))));
        let _ = out("\x1b[H\x1b[2J");
        self.wait_for(args.first().unwrap_or(&name), p);
    }

    fn shell(&mut self) {
        let (cols, rows) = self.screen;
        let p = self.give().and_then(|(keys, to)| self.bag().talker("helm", |l| l.arg("first").keys(keys, cols, rows).out(Out::Stream(to))));
        let _ = out("\x1b[H\x1b[2J");
        self.said = match p.and_then(|(p, line)| self.stay_with(&p, Some(&line))) {
            Ok(_) => "the shell is closed".into(),
            Err(e) => format!("the shell does not start: {e}"),
        };
    }

    fn any_key(&mut self) -> Result<(), String> {
        out(&format!("\n\x1b[2m{}. Any key goes back to Halo.\x1b[0m", self.said))?;
        self.said.clear();
        let mut b = [0u8; 16];
        self.start.keys.as_ref().ok_or("there are no keys")?.read(&mut b).map(drop).map_err(|e| e.to_string())
    }

    fn tell_kernel(&mut self, word: &[u8]) {
        if self.start.parent.as_ref().is_none_or(|p| p.send(word, Vec::new()).is_err()) {
            self.said = "this Halo may not do that".into();
        }
    }

    /// `false` when Halo is to leave.
    fn act(&mut self, deed: Deed) -> Result<bool, String> {
        self.said.clear();
        self.line.set("");
        self.words = false;
        match deed {
            Deed::Nothing => {}
            Deed::Words => self.words = true,
            Deed::Files => return Ok(false),
            Deed::Open(t) => match t.sort {
                Sort::Program => {
                    let (cols, rows) = self.screen;
                    let _ = out("\x1b[H\x1b[2J");
                    let p = self.give().and_then(|(keys, to)| {
                        let bag = self.bag();
                        bag.start(&bag.program(&t.place)?, &[], Out::Stream(to), |l| l.keys(keys, cols, rows))
                    });
                    self.wait_for(&t.name, p);
                    let _ = out("\x1b[0m\x1b[?25h");
                    self.any_key()?;
                }
                Sort::Page => self.helper("visit", &[&t.place]),
                Sort::Song => {
                    let path = t.place.split_once(':').map_or("", |p| p.1);
                    self.helper("hear", &[path]);
                }
                Sort::Picture | Sort::Other => self.said = format!("{} opens on the Desk; `files` goes there", t.name),
            },
            Deed::Visit(place) => {
                self.helper("visit", &[&place]);
                self.said.clear();
            }
            Deed::Loudness(n) => {
                self.tell_kernel(&[b'=', n]);
                self.known.sound.loudness = n;
            }
            Deed::Hush => self.tell_kernel(b"hush"),
            Deed::Hold(on) => self.tell_kernel(if on { b"hold" } else { b"go" }),
            Deed::Music => self.said = "in plain text, name a song to hear it".into(),
            Deed::Settings => self.said = "the settings are a window, and plain text has none; `sound 5` works here".into(),
            Deed::Shell => self.shell(),
            Deed::Off => self.tell_kernel(b"off"),
            Deed::Restart => self.tell_kernel(b"restart"),
            Deed::Bring(_) | Deed::Close(_) | Deed::CloseAll | Deed::Fill(_) | Deed::Overview | Deed::Home | Deed::Space(_) => self.said = "there are no windows in plain text".into(),
        }
        Ok(true)
    }

    fn from_kernel(&mut self) -> bool {
        let mut any = false;
        while let Some(Ok(m)) = self.start.parent.as_ref().map(|p| p.try_receive()) {
            if let [b'v', there, loudness, voices] = *m.bytes.as_slice() {
                self.known.sound = Sound { there: there != 0, loudness, voices };
                any = true;
            }
        }
        any
    }

    fn keep(&mut self) -> Result<(), String> {
        let mut dirty = true;
        let mut minute = 0;
        loop {
            self.look();
            let now = self.known.clock.map_or(0, |c| c.minute + 1);
            dirty |= self.from_kernel() || core::mem::replace(&mut minute, now) != now;
            if dirty {
                self.paint()?;
            }
            dirty = false;
            let keys = self.start.keys.as_ref().ok_or("there are no keys")?;
            let mut watch = [Watch::new(&keys.0, Ready::READABLE | Ready::HANGUP)];
            let _ = wait_any(&mut watch, Some(TURN));
            let mut b = [0u8; 64];
            match keys.try_read(&mut b) {
                Ok(0) => return Ok(()),
                Ok(n) => self.heard.extend_from_slice(&b[..n]),
                Err(Error::NotReady) => {}
                Err(e) => return Err(e.to_string()),
            }
            while let Some(p) = press(&mut self.heard) {
                dirty = true;
                let l = &mut self.line;
                match p {
                    Press::Letter(c) => drop(l.put(c)),
                    Press::Back => drop(l.back()),
                    Press::BackWord => drop(l.back_word()),
                    Press::Delete => drop(l.delete()),
                    Press::Left => drop(l.go(Go::Left)),
                    Press::Right => drop(l.go(Go::Right)),
                    Press::Start => drop(l.go(Go::Start)),
                    Press::End => drop(l.go(Go::End)),
                    Press::Up => self.at = self.at.saturating_sub(1),
                    Press::Down => self.at += 1,
                    Press::Tab => {
                        if let Some(o) = understand(&self.line.text, &self.known).get(self.at) {
                            self.line.set(&o.title);
                        }
                    }
                    Press::Leave => return Ok(()),
                    Press::Escape if self.line.text.is_empty() && !self.words => return Ok(()),
                    Press::Escape => {
                        self.line.set("");
                        self.words = false;
                    }
                    Press::Enter => {
                        let deed = understand(&self.line.text, &self.known).into_iter().nth(self.at).map(|o| o.deed);
                        if !deed.map_or(Ok(true), |d| self.act(d))? {
                            return Ok(());
                        }
                    }
                }
                if !matches!(p, Press::Up | Press::Down) {
                    self.at = 0;
                }
                if matches!(p, Press::Letter(_)) {
                    self.words = false;
                }
            }
        }
    }
}

pub fn run(mut start: Start) -> Result<(), String> {
    let screen = start.screen.unwrap_or((80, 25));
    let apps = start.home.take().ok_or("I was given no programs")?;
    let disk = start.work.take();
    let mut p = Plain { screen: (screen.0.max(20), screen.1), known: Known::default(), line: Line::default(), at: 0, words: false, said: String::new(), heard: Vec::new(), start, disk, apps };
    p.known.things = gather(p.disk.as_ref(), &p.apps);
    let result = p.keep();
    out("\x1b[0m\x1b[H\x1b[2J")?;
    result
}
