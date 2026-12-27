#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::Folder;
use aphelion::io::Stream;
use aphelion::pane::Pane;
use aphelion::pane::canvas::talk::{How, Key, Tell, Touch};
use aphelion::pane::canvas::{Area, Writer};
use aphelion::sound::{Speaker, Voice};
use aphelion::{Error, Ready, Start, Watch, time, wait_any};
use chorus::song::Song;
use core::time::Duration;
use halo::bag::{keep, network};
use halo::clock::{Clock, ZONE, zone};
use halo::habits::{Doing, HABITS, Habits, voices};
use halo::mind::{LOUDEST, Net};
use halo::settings::{LEAST, Look, PAGES, PARTS, Part, Press, draw, press_at};
use halo::term::Term;

const TURN: Duration = Duration::from_millis(50);
const REST: Duration = Duration::from_secs(1);
const COLS: usize = 72;
const ROWS: usize = 60;
const MOST_AHEAD: i64 = 14 * 60;
const PAGE_AGAIN: Duration = Duration::from_secs(5);
const NET_AGAIN: Duration = Duration::from_secs(2);
const TRIAL: &str = "pace 480\nbell: c5 e5 g5 c6 | - - . .\n";

aphelion::main!(run);

struct Settings {
    pane: Pane,
    writer: Writer<'static>,
    disk: Option<Folder>,
    comet: Option<Comet>,
    speaker: Option<Speaker>,
    line: Option<Channel>,
    look: Look,
    hits: Vec<(Area, Press)>,
    sliding: bool,
    trial: Option<(Voice, Song)>,
    asked: Option<Duration>,
    net_at: Option<Duration>,
}

fn told(e: Error) -> String {
    e.to_string()
}

impl Settings {
    fn tell(&self, word: &[u8]) {
        if let Some(l) = &self.line {
            let _ = l.send(word, Vec::new());
        }
    }

    fn keep(&mut self, path: &str, text: &str) {
        let kept = self.disk.as_ref().is_some_and(|d| keep(d, path, text).map_err(|e| aphelion::println!("{path}: {e}")).is_ok());
        self.look.keeps = kept;
        aphelion::println!("{path}: {}", text.trim().replace('\n', ", "));
        self.tell(b"habits");
    }

    fn change(&mut self, change: impl FnOnce(&mut Habits)) {
        let before = self.look.habits;
        change(&mut self.look.habits);
        if self.look.habits != before {
            self.keep(HABITS, &self.look.habits.write());
        }
    }

    fn move_clock(&mut self, to: i64) {
        self.look.zone = to.clamp(-MOST_AHEAD, MOST_AHEAD);
        self.keep(ZONE, &format!("{}\n", self.look.zone));
        self.look_at_clock();
    }

    fn look_at_clock(&mut self) -> bool {
        let now = time::wall().ok().map(|w| Clock::here(w.as_secs(), self.look.zone));
        let same = now.map(|c| (c.minute, c.hour)) == self.look.clock.map(|c| (c.minute, c.hour));
        self.look.clock = now;
        !same
    }

    fn look_at_net(&mut self) -> bool {
        if self.net_at.is_some_and(|at| time::since_start() - at < NET_AGAIN) {
            return false;
        }
        self.net_at = Some(time::since_start());
        let words = match network(self.comet.as_ref()) {
            Net::Online(at) => format!("Online as {at}"),
            other => other.words().to_string(),
        };
        let news = words != self.look.online;
        self.look.online = words;
        news
    }

    fn page(&self) -> Option<&'static str> {
        match self.look.part {
            Part::Network => Some("comet"),
            Part::About => Some(PAGES[self.look.page].0),
            _ => None,
        }
    }

    fn ask(&mut self) {
        if let Some(page) = self.page() {
            self.tell(format!("?{page} {COLS}").as_bytes());
            self.asked = Some(time::since_start());
        }
    }

    fn show(&mut self, part: Part) {
        if self.look.part != part {
            self.look.told = None;
        }
        self.look.part = part;
        self.ask();
    }

    fn loudness(&mut self, to: u8) {
        self.look.loud = to.min(LOUDEST);
        self.tell(&[b'=', self.look.loud]);
    }

    fn press(&mut self, p: Press) {
        let sure = core::mem::take(&mut self.look.sure) == Some(p);
        match p {
            Press::Part(part) => self.show(part),
            Press::Loud(n) => self.loudness(n),
            Press::Speaker => self.loudness(if self.look.loud == 0 { 6 } else { 0 }),
            Press::Try => {
                let voice = |k: &Speaker, s: &Song| k.sing("a trial", s.rate, s.channels, s.form, s.frame).ok();
                self.trial = Song::written(TRIAL).ok().and_then(|s| Some((self.speaker.as_ref().and_then(|k| voice(k, &s))?, s)));
            }
            Press::Music => self.tell(b"music"),
            Press::Hold(i) | Press::End(i) => {
                if let Some(v) = self.look.voices.get(i) {
                    let word = match (p, v.doing) {
                        (Press::End(_), _) => "end",
                        (_, Doing::Paused) => "go",
                        _ => "hold",
                    };
                    self.tell(format!("{word} {}", v.name).as_bytes());
                }
            }
            Press::Size(n) => self.change(|h| h.taste.scale = n),
            Press::Sky(n) => self.change(|h| h.taste.sky = n),
            Press::Twelve(on) => self.change(|h| h.twelve = on),
            Press::Speed(n) => self.change(|h| h.taste.speed = n),
            Press::Turned(on) => self.change(|h| h.taste.turned = on),
            Press::Zone(z) => self.move_clock(z),
            Press::Ahead(by) => self.move_clock(self.look.zone + by),
            Press::Recall => {
                self.tell(b"recall");
                self.ask();
            }
            Press::Page(i) => {
                self.look.page = i;
                self.look.told = None;
                self.ask();
            }
            Press::Off | Press::Restart if sure => self.tell(if p == Press::Off { b"off" } else { b"restart" }),
            Press::Off | Press::Restart => self.look.sure = Some(p),
        }
    }

    fn key(&mut self, k: &Key) {
        let here = PARTS.iter().position(|p| p.0 == self.look.part).unwrap_or(0);
        match (k.how, k.sym) {
            (How::Up, _) => {}
            (_, 5) => self.show(PARTS[here.saturating_sub(1)].0),
            (_, 6) => self.show(PARTS[(here + 1).min(PARTS.len() - 1)].0),
            (_, 7 | 8) => {
                let by = |v: u8, most: u8| if k.sym == 7 { v.saturating_sub(1) } else { (v + 1).min(most) };
                match self.look.part {
                    Part::Sound => self.loudness(by(self.look.loud, LOUDEST)),
                    Part::Pointer => self.change(|h| h.taste.speed = by(h.taste.speed, 9).max(1)),
                    Part::Sky => self.change(|h| h.taste.sky = by(h.taste.sky, 4)),
                    _ => {}
                }
            }
            _ => {}
        }
    }

    /// Returns whether to stay, and whether to draw.
    fn hear(&mut self, t: Tell) -> (bool, bool) {
        match t {
            Tell::Close => return (false, false),
            Tell::Key(k) => self.key(&k),
            Tell::Point { how, button, x, y, .. } => {
                let at = if how == Touch::Out { None } else { press_at(&self.hits, x as i32, y as i32) };
                let before = core::mem::replace(&mut self.look.over, at);
                match (how, at) {
                    (Touch::Down, Some(p)) if button == 1 => {
                        self.sliding = matches!(p, Press::Loud(_) | Press::Speed(_));
                        self.press(p);
                    }
                    (Touch::Up, _) => self.sliding = false,
                    (Touch::Move, Some(p @ (Press::Loud(_) | Press::Speed(_)))) if self.sliding && before != at => self.press(p),
                    _ => return (true, before != at),
                }
            }
            Tell::Size { .. } | Tell::Missed => {}
            _ => return (true, false),
        }
        (true, true)
    }

    fn from_parent(&mut self) -> bool {
        let mut any = false;
        while let Some(m) = self.line.as_ref().and_then(|l| l.try_receive().ok()) {
            any = true;
            match m.bytes.as_slice() {
                [b'v', there, loud, _] => (self.look.speaks, self.look.loud) = (*there != 0, *loud),
                b if b.starts_with(b"sound\t") => {
                    let all = voices(b).1;
                    any = all != self.look.voices;
                    self.look.voices = all;
                }
                b if b.starts_with(b"screen ") => {
                    let mut n = b[7..].split(|b| *b == b' ').filter_map(|n| core::str::from_utf8(n).ok()?.parse().ok());
                    self.look.screen = (n.next().unwrap_or(0), n.next().unwrap_or(0));
                }
                b if b.starts_with(b"show\0") => {
                    let wish = String::from_utf8_lossy(&b[5..]).into_owned();
                    self.show_named(&wish);
                }
                [b'.', page @ ..] => {
                    let wanted = self.page().is_some_and(|p| page == format!("{p} {COLS}").as_bytes());
                    if let (true, Some(h)) = (wanted, m.handles.into_iter().next()) {
                        let mut term = Term::new(COLS, ROWS);
                        let (from, mut part) = (Stream(h), [0u8; 4096]);
                        while let Ok(n @ 1..) = from.read(&mut part) {
                            for row in part[..n].split_inclusive(|b| *b == b'\n') {
                                let end = row.strip_suffix(b"\n").unwrap_or(row);
                                term.write(end);
                                if end.len() < row.len() && term.y + 1 < ROWS {
                                    term.write(b"\r\n");
                                }
                            }
                        }
                        self.look.told = Some(term);
                    }
                }
                _ => {}
            }
        }
        any
    }

    fn show_named(&mut self, name: &str) {
        if let Some((part, _)) = PARTS.iter().find(|p| p.1 == name) {
            self.show(*part);
        }
    }

    fn sing(&mut self) {
        let Some((voice, song)) = &mut self.trial else { return };
        let mut bytes = Vec::new();
        let ended = match voice.is_done() {
            Ok(false) => match song.next(voice.room(), &mut bytes) {
                Ok(0) => {
                    if voice.room() > 0 {
                        voice.end();
                    }
                    false
                }
                Ok(_) => voice.write(&bytes).is_err(),
                Err(_) => true,
            },
            _ => true,
        };
        if ended {
            self.trial = None;
        }
    }

    fn draw(&mut self) -> Result<(), Error> {
        let (size, scale) = (self.pane.size(), self.pane.scale());
        self.look.scale = scale;
        let (writer, look) = (&mut self.writer, &self.look);
        let mut hits = Vec::new();
        self.pane.draw_all(|on| hits = draw(on, writer, size, scale, look))?;
        self.hits = hits;
        Ok(())
    }
}

fn run(start: Start) -> Result<(), String> {
    let mut pane = start.panes.ok_or("there is no screen for windows")?.open("Settings", 780, 560).map_err(told)?;
    pane.set_limits(LEAST, (0, 0)).map_err(told)?;
    let writer = pane.writer().ok_or("there are no letters")?;
    let text = |path: &str| start.work.as_ref().and_then(|d| d.read(path).ok()).and_then(|f| f.read_text().ok()).unwrap_or_default();
    let look = Look { habits: Habits::read(&text(HABITS)), zone: zone(&text(ZONE)), speaks: start.sound.is_some(), loud: 6, keeps: start.work.is_some(), ..Look::default() };
    let mut s = Settings { pane, writer, disk: start.work, comet: start.comet, speaker: start.sound, line: start.parent, look, hits: Vec::new(), sliding: false, trial: None, asked: None, net_at: None };
    s.look_at_clock();
    s.look_at_net();
    if let Some(name) = start.args.get(1) {
        s.show_named(name);
    }
    let mut dirty = true;
    loop {
        if dirty {
            s.draw().map_err(told)?;
        }
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = Vec::new();
        watch.extend(s.pane.handle().map(|h| Watch::new(h, want)));
        watch.extend(s.line.as_ref().map(|l| Watch::new(&l.0, want)));
        let _ = wait_any(&mut watch, Some(if s.pane.has_news() { Duration::ZERO } else if s.trial.is_some() { TURN } else { REST }));
        let gone = watch.get(1).is_some_and(|w| w.got().has(Ready::HANGUP));
        drop(watch);
        if gone {
            s.line = None;
        }
        s.sing();
        dirty = s.from_parent();
        dirty |= s.look_at_clock();
        dirty |= s.look_at_net();
        if s.asked.is_some_and(|a| time::since_start() - a > PAGE_AGAIN) {
            s.ask();
        }
        while let Some(t) = s.pane.try_next().map_err(told)? {
            let (stays, more) = s.hear(t);
            if !stays {
                return Ok(());
            }
            dirty |= more;
        }
    }
}
