#![no_std]
#![no_main]

extern crate alloc;

use alloc::boxed::Box;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::file::Folder;
use aphelion::pane::Pane;
use aphelion::pane::canvas::Writer;
use aphelion::pane::canvas::talk::{HELD_CTRL, How, Key, Tell, Touch};
use aphelion::sound::{HUSHED, Speaker, Voice, plain};
use aphelion::{Error, Ready, Start, Watch, time, wait_any};
use chorus::song::Song;
use core::time::Duration;
use halo::bag::gather;
use halo::habits::{Doing, voices};
use halo::mind::{LOUDEST, Sort};
use halo::music::{BUILT_IN, LEAST, Look, Playing, Press, Row, draw, list, lowest, press_at, rows_seen, showing};

const TURN: Duration = Duration::from_millis(50);
const REST: Duration = Duration::from_secs(5);
const LOOK_AGAIN: Duration = Duration::from_secs(4);
const PART: usize = 4096;
const JUMP: u64 = 10;
const BUILT: &str = "with:";

aphelion::main!(run);

struct Now {
    row: usize,
    place: String,
    song: Song,
    voice: Option<Voice>,
    /// The name that Chorus knows it by.
    name: String,
    /// Where in the song the voice began.
    from: u64,
    /// Everything was written, and only has to be played.
    over: bool,
    /// Somebody moved it while it was held.
    wish: Option<u64>,
}

struct Music {
    pane: Pane,
    writer: Writer<'static>,
    disk: Option<Folder>,
    apps: Option<Folder>,
    speaker: Option<Speaker>,
    line: Option<Channel>,
    places: Vec<String>,
    look: Look,
    hits: Vec<(aphelion::pane::canvas::Area, Press)>,
    now: Option<Now>,
    drag: Option<Press>,
    /// What was playing before `hush`, for the button that goes on.
    said: Option<(String, u64)>,
}

fn told(e: Error) -> String {
    e.to_string()
}

impl Music {
    fn tell(&self, word: &[u8]) {
        if let Some(l) = &self.line {
            let _ = l.send(word, Vec::new());
        }
    }

    /// The songs on the disk, and those that come along.
    fn gather(&mut self) -> bool {
        let all = self.apps.as_ref().map_or(Vec::new(), |apps| gather(self.disk.as_ref(), apps));
        let mut songs: Vec<_> = all.into_iter().filter(|t| t.sort == Sort::Song).map(|t| (t.place, t.name, t.about)).collect();
        songs.sort_by(|a, b| a.1.to_lowercase().cmp(&b.1.to_lowercase()));
        songs.extend(BUILT_IN.iter().map(|(name, _)| (format!("{BUILT}{name}"), name.to_string(), "comes with Aphelion".to_string())));
        if songs.iter().map(|s| &s.0).eq(self.places.iter()) {
            return false;
        }
        let known: Vec<_> = self.places.iter().cloned().zip(self.look.rows.iter().map(|r| r.seconds)).collect();
        let chosen = self.places.get(self.look.chosen).cloned();
        self.look.rows = songs.iter().map(|(place, name, about)| Row { name: name.clone(), about: about.clone(), seconds: known.iter().find(|k| k.0 == *place).and_then(|k| k.1) }).collect();
        self.places = songs.into_iter().map(|s| s.0).collect();
        self.look.chosen = chosen.and_then(|c| self.places.iter().position(|p| *p == c)).unwrap_or(0);
        if let Some(now) = &mut self.now {
            now.row = self.places.iter().position(|p| *p == now.place).unwrap_or(usize::MAX);
        }
        self.look.top = self.look.top.clamp(0, lowest(self.places.len(), self.pane.size(), self.pane.scale()));
        true
    }

    fn open(&self, place: &str) -> Result<Song, String> {
        if let Some(name) = place.strip_prefix(BUILT) {
            return BUILT_IN.iter().find(|b| b.0 == name).ok_or("it is gone".to_string()).and_then(|b| Song::written(b.1));
        }
        let path = place.split_once(':').map_or(place, |p| p.1);
        let file = self.disk.as_ref().ok_or("there is no disk")?.read(path).map_err(told)?;
        let size = file.about().map_err(told)?.size;
        Song::open(size, Box::new(move |at, to| file.read_whole(at, to).is_ok()))
    }

    /// Reads how long the songs are that can be seen now.
    fn measure(&mut self) {
        for i in rows_seen(self.places.len(), self.look.top, self.pane.size(), self.pane.scale()) {
            if self.look.rows[i].seconds.is_none() {
                self.look.rows[i].seconds = Some(self.open(&self.places[i]).map_or(0, |s| s.seconds()));
            }
        }
    }

    fn play(&mut self, row: usize, from: u64) {
        let Some(place) = self.places.get(row).cloned() else { return };
        self.look.chosen = row;
        self.look.top = showing(row, self.look.top, self.pane.size(), self.pane.scale());
        self.look.trouble.clear();
        self.now = None;
        match self.open(&place) {
            Ok(mut song) => {
                song.go_to(from);
                let name = plain(&self.look.rows[row].name);
                aphelion::println!("plays {name} from {}", song.at() / song.rate as u64);
                self.now = Some(Now { row, place, voice: None, name, from: song.at(), over: false, wish: None, song });
                self.sing();
            }
            Err(why) => self.fails(&place, &why),
        }
    }

    fn fails(&mut self, name: &str, why: &str) {
        aphelion::println!("{name}: {why}");
        self.look.trouble = why.to_string();
        self.now = None;
    }

    /// Asks Chorus for a voice at the place where the song stands.
    fn sing(&mut self) {
        let Some(now) = &mut self.now else { return };
        now.voice = None;
        now.from = now.song.at();
        now.over = false;
        let s = &now.song;
        let voice = self.speaker.as_ref().ok_or("this computer has no sound".to_string()).and_then(|k| k.sing(&now.name, s.rate, s.channels, s.form, s.frame).map_err(told));
        match voice {
            Ok(v) => {
                now.voice = Some(v);
                self.feed();
            }
            Err(why) => {
                let name = now.name.clone();
                self.fails(&name, &why);
            }
        }
    }

    /// Writes as much as Chorus has room for. Returns whether something changed that is to be seen.
    fn feed(&mut self) -> bool {
        let Some(now) = &mut self.now else { return false };
        let Some(voice) = &mut now.voice else { return false };
        let done = voice.is_done();
        let mut bytes = Vec::new();
        let result = match done {
            Ok(false) => loop {
                let room = voice.room().min(PART);
                if now.over || room < 256 {
                    break Ok(false);
                }
                bytes.clear();
                match now.song.next(room, &mut bytes) {
                    Ok(0) => {
                        voice.end();
                        now.over = true;
                    }
                    Ok(_) => if let Err(e) = voice.write(&bytes) {
                        break Err(e);
                    },
                    Err(why) => {
                        let name = now.name.clone();
                        self.fails(&name, &why);
                        return true;
                    }
                }
            },
            other => other,
        };
        match result {
            Ok(false) => false,
            Ok(true) => {
                let next = now.row.wrapping_add(1);
                aphelion::println!("{} is over", now.name);
                self.now = None;
                if next < self.places.len() {
                    self.play(next, 0);
                }
                true
            }
            Err(Error::Cancelled) => {
                let why = voice.why().to_string();
                self.said = Some((now.place.clone(), now.song.at()));
                aphelion::println!("was stopped: {why}");
                self.now = None;
                if why != HUSHED {
                    self.look.trouble = why;
                }
                true
            }
            Err(Error::Closed) => {
                let at = now.from + voice.taken();
                now.song.go_to(at);
                self.sing();
                true
            }
            Err(e) => {
                let name = now.name.clone();
                self.fails(&name, &told(e));
                true
            }
        }
    }

    fn at(&self) -> u64 {
        self.now.as_ref().map_or(0, |n| n.wish.unwrap_or_else(|| (n.from + n.voice.as_ref().map_or(0, |v| v.taken())).min(n.song.long)))
    }

    fn paused(&self) -> bool {
        self.look.playing.as_ref().is_some_and(|p| p.paused)
    }

    fn seek(&mut self, frame: u64) {
        let paused = self.paused();
        let Some(now) = &mut self.now else { return };
        if paused {
            now.wish = Some(frame.min(now.song.long));
        } else {
            now.song.go_to(frame);
            self.sing();
        }
    }

    fn play_or_pause(&mut self) {
        let paused = self.paused();
        let Some(now) = &mut self.now else {
            let last = self.said.take().and_then(|(place, at)| Some((self.places.iter().position(|p| *p == place)?, at)));
            let (row, at) = last.filter(|l| l.0 == self.look.chosen).unwrap_or((self.look.chosen, 0));
            return self.play(row, at);
        };
        if let Some(to) = now.wish.take() {
            now.song.go_to(to);
            self.sing();
            return self.show(false);
        }
        let word = format!("{} {}", if paused { "go" } else { "hold" }, now.name);
        self.tell(word.as_bytes());
        self.show(!paused);
    }

    /// Puts the state on the page before Chorus has told it, so that the button answers at once.
    fn show(&mut self, paused: bool) {
        if let Some(p) = &mut self.look.playing {
            p.paused = paused;
        }
    }

    fn stop(&mut self) {
        self.now = None;
        self.said = None;
        self.look.trouble.clear();
    }

    fn step(&mut self, by: isize) {
        let row = self.now.as_ref().map_or(self.look.chosen, |n| if n.row < self.places.len() { n.row } else { 0 });
        if by < 0 && self.now.as_ref().is_some_and(|n| self.at() > 3 * n.song.rate as u64) {
            return self.seek(0);
        }
        self.play(row.saturating_add_signed(by).min(self.places.len().saturating_sub(1)), 0);
    }

    fn loudness(&mut self, to: u8) {
        self.look.loud = to.min(LOUDEST);
        self.tell(&[b'=', self.look.loud]);
    }

    fn press(&mut self, p: Press) {
        match p {
            Press::Row(i) if self.now.as_ref().is_some_and(|n| n.row == i) => self.play_or_pause(),
            Press::Row(i) => self.play(i, 0),
            Press::Play => self.play_or_pause(),
            Press::Stop => self.stop(),
            Press::Back => self.step(-1),
            Press::Next => self.step(1),
            Press::Place(part) => {
                let long = self.now.as_ref().map_or(0, |n| n.song.long);
                self.seek(long * part as u64 / 1000);
            }
            Press::Loud(n) => self.loudness(n),
            Press::Speaker => self.loudness(if self.look.loud == 0 { 6 } else { 0 }),
            Press::Bar => {}
        }
    }

    fn key(&mut self, k: &Key) -> bool {
        if k.how == How::Up || k.held & HELD_CTRL != 0 {
            return true;
        }
        let rate = self.now.as_ref().map_or(0, |n| n.song.rate as u64);
        let chosen = self.look.chosen;
        let last = self.places.len().saturating_sub(1);
        let page = (list(self.pane.size(), self.pane.scale()).h / self.pane.by(52).max(1)).max(1) as usize;
        match (k.sym, char::from_u32(k.letter)) {
            (1, _) => self.press(Press::Row(chosen)),
            (5, _) => self.look.chosen = chosen.saturating_sub(1),
            (6, _) => self.look.chosen = (chosen + 1).min(last),
            (9, _) => self.look.chosen = 0,
            (10, _) => self.look.chosen = last,
            (11, _) => self.look.chosen = chosen.saturating_sub(page),
            (12, _) => self.look.chosen = (chosen + page).min(last),
            (7, _) => self.seek(self.at().saturating_sub(JUMP * rate)),
            (8, _) => self.seek(self.at() + JUMP * rate),
            (_, Some(' ')) if k.how == How::Down => self.play_or_pause(),
            (_, Some('n')) => self.step(1),
            (_, Some('b')) => self.step(-1),
            (_, Some('s')) => self.stop(),
            (_, Some('+' | '=')) => self.loudness(self.look.loud + 1),
            (_, Some('-')) => self.loudness(self.look.loud.saturating_sub(1)),
            _ => return true,
        }
        if self.look.chosen != chosen {
            self.look.top = showing(self.look.chosen, self.look.top, self.pane.size(), self.pane.scale());
        }
        true
    }

    fn drag_bar(&mut self, y: i32) {
        let (size, scale) = (self.pane.size(), self.pane.scale());
        let a = list(size, scale);
        self.look.top = ((y - a.y) as i64 * lowest(self.places.len(), size, scale) as i64 / a.h.max(1) as i64).clamp(0, lowest(self.places.len(), size, scale) as i64) as i32;
    }

    /// Returns whether to stay, and whether to draw.
    fn hear(&mut self, t: Tell) -> (bool, bool) {
        match t {
            Tell::Close => return (false, false),
            Tell::Key(k) => return (self.key(&k), true),
            Tell::Size { .. } => self.look.top = self.look.top.clamp(0, lowest(self.places.len(), self.pane.size(), self.pane.scale())),
            Tell::Roll { y, .. } => self.look.top = (self.look.top + y as i32).clamp(0, lowest(self.places.len(), self.pane.size(), self.pane.scale())),
            Tell::Point { how, button, x, y, .. } => {
                let (x, y) = (x as i32, y as i32);
                let at = if how == Touch::Out { None } else { press_at(&self.hits, x, y) };
                let before = core::mem::replace(&mut self.look.over, at);
                match (how, at, self.drag) {
                    (Touch::Down, Some(p), _) if button == 1 => {
                        if matches!(p, Press::Place(_) | Press::Loud(_) | Press::Bar) {
                            self.drag = Some(p);
                        }
                        if p == Press::Bar {
                            self.drag_bar(y);
                        }
                        self.press(p);
                    }
                    (Touch::Up, _, _) => self.drag = None,
                    (Touch::Move, _, Some(Press::Bar)) => self.drag_bar(y),
                    (Touch::Move, Some(p @ Press::Place(_)), Some(Press::Place(_))) if before != at => self.press(p),
                    (Touch::Move, Some(p @ Press::Loud(_)), Some(Press::Loud(_))) if before != at => self.press(p),
                    _ => return (true, before != at),
                }
            }
            Tell::Missed | Tell::Front(_) => {}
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
                    let (bars, all) = voices(b);
                    self.look.bars = bars;
                    let mine = self.now.as_ref().and_then(|n| all.iter().find(|v| v.name == n.name)).map(|v| v.doing);
                    if let Some(doing) = mine {
                        self.show(doing == Doing::Paused);
                    }
                }
                b if b.starts_with(b"show\0") => self.show_place(&String::from_utf8_lossy(&b[5..])),
                _ => {}
            }
        }
        any
    }

    fn show_place(&mut self, place: &str) {
        self.gather();
        match self.places.iter().position(|p| p == place) {
            Some(row) => self.play(row, 0),
            None => self.look.trouble = "that song is not here".into(),
        }
    }

    fn draw(&mut self) -> Result<(), Error> {
        self.measure();
        let at = self.at();
        let paused = self.paused();
        let before = self.look.playing.as_ref().map(|p| p.row);
        self.look.playing = self.now.as_ref().map(|n| {
            let rate = n.song.rate.max(1) as u64;
            let words = n.song.words(at).unwrap_or("").to_string();
            Playing { row: n.row, name: n.name.clone(), words, at: at / rate, long: n.song.long / rate, paused: paused && before == Some(n.row) }
        });
        let (size, scale) = (self.pane.size(), self.pane.scale());
        let (writer, look) = (&mut self.writer, &self.look);
        let mut hits = Vec::new();
        self.pane.draw_all(|on| hits = draw(on, writer, size, scale, look))?;
        self.hits = hits;
        Ok(())
    }
}

fn run(start: Start) -> Result<(), String> {
    let mut pane = start.panes.ok_or("there is no screen for windows")?.open("Music", 720, 520).map_err(told)?;
    pane.set_limits(LEAST, (0, 0)).map_err(told)?;
    let writer = pane.writer().ok_or("there are no letters")?;
    let look = Look { speaks: start.sound.is_some(), loud: 6, ..Look::default() };
    let mut m = Music { pane, writer, disk: start.work, apps: start.home, speaker: start.sound, line: start.parent, places: Vec::new(), look, hits: Vec::new(), now: None, drag: None, said: None };
    m.gather();
    if let Some(place) = start.args.get(1) {
        m.show_place(place);
    }
    let (mut dirty, mut looked) = (true, time::since_start());
    loop {
        let playing = m.now.is_some();
        if dirty {
            m.draw().map_err(told)?;
        }
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = Vec::new();
        watch.extend(m.pane.handle().map(|h| Watch::new(h, want)));
        watch.extend(m.line.as_ref().map(|l| Watch::new(&l.0, want)));
        let _ = wait_any(&mut watch, Some(if m.pane.has_news() { Duration::ZERO } else if playing { TURN } else { REST }));
        let gone = watch.get(1).is_some_and(|w| w.got().has(Ready::HANGUP));
        drop(watch);
        if gone {
            m.line = None;
        }
        dirty = m.from_parent();
        dirty |= m.feed() || playing;
        if time::since_start() - looked > LOOK_AGAIN {
            looked = time::since_start();
            dirty |= m.gather();
        }
        while let Some(t) = m.pane.try_next().map_err(told)? {
            let (stays, more) = m.hear(t);
            if !stays {
                return Ok(());
            }
            dirty |= more;
        }
    }
}
