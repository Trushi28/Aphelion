use crate::network;
use alloc::format;
use alloc::collections::VecDeque;
use alloc::string::{String, ToString};
use alloc::sync::Arc;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::Folder;
use aphelion::io::{Stream, pipe};
use aphelion::pane::canvas::shell::{HIDDEN, IN_FRONT, News, Order, Role};
use aphelion::pane::canvas::talk::{HELD_CTRL, How, Key, Shape, Tell, Touch};
use aphelion::pane::canvas::{Area, Writer};
use aphelion::pane::{Pane, Panes};
use aphelion::process::{Ending, Launch, Out, Process};
use aphelion::sound::Speaker;
use aphelion::sync::Mutex;
use aphelion::{Error, Ready, Start, Watch, thread, time, wait_any};
use core::time::Duration;
use halo::bag::{Bag, gather};
use halo::clock::{Clock, ZONE, zone};
use halo::places::is_web_page;
use halo::face::{CARD, Hit, Hits, MOST_TILES, Mark, NOTE, Note, STRIP, Scene, Tile, card, hit, home, mark_of, notes, strip};
use halo::line::{Go, Line};
use halo::mind::{Deed, HELP, LOUDEST, Net, Sort, Thing, Window, understand};

const NET_EVERY: Duration = Duration::from_secs(2);
const THINGS_EVERY: Duration = Duration::from_secs(20);
const NOTE_STAYS: Duration = Duration::from_secs(7);
const MOST_NOTES: usize = 4;
const PIPE: usize = 8192;
const ACROSS: usize = 5;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Which {
    Home,
    Strip,
    Card,
    Notes,
}

struct Sheet {
    pane: Pane,
    hits: Hits,
    dirty: bool,
}

impl Sheet {
    fn new(pane: Pane) -> Sheet {
        Sheet { pane, hits: Vec::new(), dirty: true }
    }
}

struct Child {
    process: Process,
    name: String,
    out: Option<Stream>,
    line: Vec<u8>,
    said: String,
    /// Only the Desk has one: it may ask and tell the kernel things through here.
    talk: Option<Channel>,
}

type Things = Arc<Mutex<Option<Vec<Thing>>>>;

struct Halo {
    crown: Panes,
    panes: Panes,
    parent: Channel,
    disk: Option<Folder>,
    apps: Folder,
    sound: Option<Speaker>,
    comet: Option<Comet>,
    writer: Writer<'static>,
    home: Sheet,
    strip: Sheet,
    card: Option<Sheet>,
    notes: Option<Sheet>,
    scene: Scene,
    children: Vec<Child>,
    last: Option<u32>,
    at_home: bool,
    quiet_from: u8,
    note_ends: Vec<(u32, Duration)>,
    next_note: u32,
    minute: u64,
    net_at: Duration,
    things_at: Duration,
    found: Things,
    ear: Stream,
    bell: Arc<Stream>,
    times: u32,
    zone: i64,
    /// Whose questions the kernel has still to answer, in their order.
    asked: VecDeque<u32>,
    next_desk: u32,
    desk: Option<u32>,
}

fn words(e: Error) -> String {
    e.to_string()
}

impl Halo {
    fn sheet(&mut self, which: Which) -> Option<&mut Sheet> {
        match which {
            Which::Home => Some(&mut self.home),
            Which::Strip => Some(&mut self.strip),
            Which::Card => self.card.as_mut(),
            Which::Notes => self.notes.as_mut(),
        }
    }

    fn dirty(&mut self, all: &[Which]) {
        for &w in all {
            if let Some(s) = self.sheet(w) {
                s.dirty = true;
            }
        }
    }

    fn note(&mut self, text: &str, bad: bool) {
        self.next_note += 1;
        let id = self.next_note;
        aphelion::println!("[halo] note: {text}");
        self.scene.notes.retain(|n| n.text != text);
        self.scene.notes.push(Note { id, text: text.into(), bad });
        if self.scene.notes.len() > MOST_NOTES {
            self.scene.notes.remove(0);
        }
        self.note_ends.push((id, time::since_start() + NOTE_STAYS));
    }

    fn drop_note(&mut self, id: u32) {
        self.scene.notes.retain(|n| n.id != id);
        self.note_ends.retain(|n| n.0 != id);
        self.dirty(&[Which::Notes]);
    }

    fn draw(&mut self) -> Result<(), Error> {
        let (many, scale) = (self.scene.notes.len() as i32, self.strip.pane.scale() as i32);
        if many == 0 {
            self.notes = None;
        } else if let Some(s) = &mut self.notes {
            s.pane.set_size(NOTE.0 * scale / 100, NOTE.1 * many * scale / 100)?;
        } else {
            self.notes = Some(Sheet::new(self.crown.open_as(Some(Role::Note), "notes", NOTE.0 as u16, (NOTE.1 * many) as u16)?));
        }
        let (scene, writer) = (&self.scene, &mut self.writer);
        let calm = Scene { line: Line::default(), offers: Vec::new(), words: false, ..scene.clone() };
        let carded = self.card.is_some();
        let sheets = [(Some(&mut self.home), Which::Home), (Some(&mut self.strip), Which::Strip), (self.card.as_mut(), Which::Card), (self.notes.as_mut(), Which::Notes)];
        for (s, which) in sheets {
            let Some(s) = s else { continue };
            if !core::mem::take(&mut s.dirty) {
                continue;
            }
            let (size, scale) = (s.pane.size(), s.pane.scale());
            let mut hits = Hits::new();
            s.pane.draw_all(|on| {
                hits = match which {
                    Which::Home => home(on, writer, size, scale, if carded { &calm } else { scene }),
                    Which::Strip => strip(on, writer, size, scale, scene),
                    Which::Card => card(on, writer, size, scale, scene),
                    Which::Notes => notes(on, writer, size, scale, scene),
                }
            })?;
            s.hits = hits;
        }
        Ok(())
    }

    fn think(&mut self) {
        let s = &mut self.scene;
        s.words = false;
        for w in &mut s.known.windows {
            w.front = self.last == Some(w.id);
        }
        s.offers = understand(&s.line.text, &s.known);
        s.at = 0;
        s.over = None;
        self.dirty(&[Which::Home, Which::Card]);
    }

    fn open_card(&mut self) -> Result<(), Error> {
        if self.card.is_none() {
            self.card = Some(Sheet::new(self.crown.open_as(Some(Role::Card), "say", CARD.0 as u16, CARD.1 as u16)?));
            self.scene.line.set("");
            self.think();
        }
        Ok(())
    }

    fn close_card(&mut self) {
        self.card = None;
        self.scene.line.set("");
        self.think();
    }

    fn star(&mut self) -> Result<(), Error> {
        if self.card.is_some() || self.at_home {
            self.close_card();
            return Ok(());
        }
        self.open_card()
    }

    fn order(&mut self, order: Order) -> Result<(), Error> {
        self.strip.pane.order(order)
    }

    fn tell_kernel(&self, word: &[u8]) {
        let _ = self.parent.send(word, Vec::new());
    }

    fn loudness(&mut self, to: u8) {
        if self.scene.known.sound.loudness > 0 {
            self.quiet_from = self.scene.known.sound.loudness;
        }
        self.tell_kernel(&[b'=', to.min(LOUDEST)]);
    }

    fn launch(&mut self, name: &str, helper: &str, args: &[&str]) {
        let bag = Bag { disk: self.disk.as_ref(), apps: &self.apps, sound: self.sound.as_ref(), comet: self.comet.as_ref(), panes: Some(&self.panes), work: None };
        let started = pipe(PIPE).and_then(|(from, to)| bag.helper_with(helper, args, |l| l.out(Out::Stream(to)).on_its_own()).map(|p| (p, from)));
        match started {
            Ok((process, out)) => {
                aphelion::println!("[halo] started {helper} {}", args.join(" "));
                self.children.push(Child { process, name: name.into(), out: Some(out), line: Vec::new(), said: String::new(), talk: None });
            }
            Err(e) => self.note(&format!("{name} does not start: {e}"), true),
        }
    }

    /// There is one window of the Desk. When it is open already, it comes to the front.
    fn open_desk(&mut self, show: &str) -> Result<(), Error> {
        let line = self.children.iter().find_map(|c| c.talk.as_ref());
        if let Some(line) = line {
            if !show.is_empty() {
                line.send(format!("show\0{show}").as_bytes(), Vec::new())?;
            }
            if let Some(id) = self.scene.known.windows.iter().find(|w| w.name == "desk").map(|w| w.id) {
                self.order(Order::Bring(id))?;
            }
            return Ok(());
        }
        let started = pipe(PIPE).and_then(|(from, to)| {
            let program = self.apps.program("desk")?;
            let mut l = Launch::new(&program, "desk").home(&self.apps).panes(&self.panes).out(Out::Stream(to)).on_its_own();
            if let Some(d) = &self.disk {
                l = l.work(d).with_the_past();
            }
            if let Some(s) = &self.sound {
                l = l.sound(s);
            }
            if let Some(c) = &self.comet {
                l = l.comet(c);
            }
            if !show.is_empty() {
                l = l.arg(show);
            }
            l.start_with_line().map(|(p, line)| (p, line, from))
        });
        match started {
            Ok((process, line, out)) => {
                aphelion::println!("[halo] started desk {show}");
                self.next_desk += 1;
                self.desk = Some(self.next_desk);
                let sound = self.scene.known.sound;
                let _ = line.send(&[b'v', sound.there as u8, sound.loudness, sound.voices], Vec::new());
                self.children.push(Child { process, name: "desk".into(), out: Some(out), line: Vec::new(), said: String::new(), talk: Some(line) });
            }
            Err(e) => self.note(&format!("the Desk does not start: {e}"), true),
        }
        Ok(())
    }

    /// The Desk speaks to the kernel through here, in the words that Halo uses itself.
    fn from_desk(&mut self) {
        let Some(line) = self.children.iter().find_map(|c| c.talk.as_ref()) else { return };
        for _ in 0..16 {
            let Ok(m) = line.try_receive() else { return };
            let known = m.bytes.starts_with(b"?") || m.bytes.starts_with(b"wake ") || m.bytes.starts_with(b"rest ") || matches!(m.bytes.as_slice(), b"recall" | b"hush" | b"off" | b"restart" | [b'=', 0..=LOUDEST]);
            if known && self.parent.send(&m.bytes, Vec::new()).is_ok() && m.bytes[0] == b'?' {
                self.asked.push_back(self.desk.unwrap_or(0));
            }
        }
    }

    fn act(&mut self, deed: Deed) -> Result<(), Error> {
        match deed {
            Deed::Nothing => return Ok(()),
            Deed::Words => {
                self.scene.line.set("");
                self.think();
                self.scene.words = true;
                self.dirty(&[Which::Home, Which::Card]);
                return Ok(());
            }
            _ => self.close_card(),
        }
        match deed {
            Deed::Open(t) => {
                let path = t.place.split_once(':').map_or("", |p| p.1).to_string();
                match t.sort {
                    Sort::Program => self.launch(&t.name, "scroll", &[&t.place]),
                    Sort::Page if is_web_page(&t.name) => self.launch(&t.name, "visit", &[&t.place]),
                    Sort::Song => {
                        self.note(&format!("playing {}", t.name), false);
                        self.launch(&t.name, "hear", &[&path]);
                    }
                    Sort::Page | Sort::Picture | Sort::Other => self.open_desk(&t.place)?,
                }
            }
            Deed::Visit(place) => self.launch("the web", "visit", &[&place]),
            Deed::Bring(id) => self.order(Order::Bring(id))?,
            Deed::Close(id) => self.order(Order::Close(id))?,
            Deed::CloseAll => {
                for id in self.scene.known.windows.iter().map(|w| w.id).collect::<Vec<_>>() {
                    self.order(Order::Close(id))?;
                }
            }
            Deed::Fill(how) => {
                if let Some(id) = self.last {
                    self.order(Order::Bring(id))?;
                    self.order(Order::Fill { id, how })?;
                }
            }
            Deed::Loudness(to) => self.loudness(to),
            Deed::Hush => self.tell_kernel(b"hush"),
            Deed::Files => self.open_desk("")?,
            Deed::Overview => self.order(Order::Overview)?,
            Deed::Home => {
                let here = self.scene.known.here;
                for id in self.scene.known.windows.iter().filter(|w| w.space == here && !w.hidden).map(|w| w.id).collect::<Vec<_>>() {
                    self.order(Order::Hide(id))?;
                }
            }
            Deed::Space(n) => self.order(Order::Space(n))?,
            Deed::Off => self.tell_kernel(b"off"),
            Deed::Restart => self.tell_kernel(b"restart"),
            Deed::Nothing | Deed::Words => {}
        }
        Ok(())
    }

    fn click(&mut self, h: Hit) -> Result<(), Error> {
        match h {
            Hit::Field(at) => {
                self.scene.line.at = at.min(self.scene.line.text.len());
                self.dirty(&[Which::Home, Which::Card]);
            }
            Hit::Offer(i) => {
                if let Some(o) = self.scene.offers.get(i) {
                    let deed = o.deed.clone();
                    self.act(deed)?;
                }
            }
            Hit::Tile(i) => {
                if let Some(t) = self.scene.tiles.get(i) {
                    let deed = t.deed.clone();
                    if deed == Deed::Off {
                        self.say("turn off");
                    } else if deed == Deed::Visit(String::new()) {
                        self.say("wikipedia.org");
                    } else {
                        self.act(deed)?;
                    }
                }
            }
            Hit::Example(i) => self.say(HELP[i.min(HELP.len() - 1)].0),
            Hit::Halo => self.star()?,
            Hit::Overview => self.order(Order::Overview)?,
            Hit::Space(n) => self.order(Order::Space(n))?,
            Hit::Window(id) if self.scene.lit == Some(id) => self.order(Order::Hide(id))?,
            Hit::Window(id) => self.order(Order::Bring(id))?,
            Hit::Speaker => {
                let to = if self.scene.known.sound.loudness == 0 { self.quiet_from.max(1) } else { 0 };
                self.loudness(to);
            }
            Hit::Loud(n) => self.loudness(n),
            Hit::Net => {
                let words = match &self.scene.known.net {
                    Net::Online(at) => format!("You are online. The network knows this computer as {at}."),
                    Net::NoCard => "This computer has no network card that I know.".into(),
                    Net::CableOut => "The network cable is out. Put it in and I go online by myself.".into(),
                    Net::Asking => "The cable is in, and I am asking the network for an address.".into(),
                    Net::Unknown => "I am looking for the network.".into(),
                };
                self.note(&words, false);
            }
            Hit::Clock => {
                let words = self.scene.known.clock.map_or("The clock of this computer is not set.".into(), |c| format!("It is {} on {}.", c.time(), c.date()));
                self.note(&words, false);
            }
            Hit::Note(id) => self.drop_note(id),
            Hit::Nothing => {}
        }
        Ok(())
    }

    /// Puts words on the line and shows what they would do, without doing it.
    fn say(&mut self, text: &str) {
        self.scene.line.set(text);
        self.think();
    }

    fn choose(&mut self, way: i32) {
        let s = &mut self.scene;
        if !s.offers.is_empty() {
            s.at = (s.at as i32 + way.signum()).rem_euclid(s.offers.len() as i32) as usize;
        } else if s.line.text.is_empty() && self.card.is_none() {
            let most = s.tiles.len().min(MOST_TILES) as i32;
            let next = match s.over {
                Some(Hit::Tile(i)) => i as i32 + way,
                _ => 0,
            };
            s.over = (0..most).contains(&next).then_some(Hit::Tile(next as usize));
        }
        self.dirty(&[Which::Home, Which::Card]);
    }

    fn key(&mut self, k: &Key) -> Result<(), Error> {
        if k.how == How::Up {
            return Ok(());
        }
        let ctrl = k.held & HELD_CTRL != 0;
        let letter = char::from_u32(k.letter).filter(|c| *c != '\0' && !ctrl);
        let on_tile = matches!(self.scene.over, Some(Hit::Tile(_))) && self.scene.line.text.is_empty();
        let line = &mut self.scene.line;
        let changed = match k.sym {
            1 => {
                let deed = match self.scene.over {
                    Some(h @ Hit::Tile(_)) if on_tile => return self.click(h),
                    _ => self.scene.offers.get(self.scene.at).map(|o| o.deed.clone()),
                };
                return deed.map_or(Ok(()), |d| self.act(d));
            }
            4 if line.text.is_empty() && !self.scene.words => {
                if self.card.is_some() {
                    self.close_card();
                }
                self.scene.over = None;
                self.dirty(&[Which::Home]);
                return Ok(());
            }
            4 => {
                line.set("");
                true
            }
            5 => return Ok(self.choose(if on_tile { -(ACROSS as i32) } else { -1 })),
            6 => return Ok(self.choose(if on_tile { ACROSS as i32 } else { 1 })),
            7 if on_tile => return Ok(self.choose(-1)),
            8 if on_tile => return Ok(self.choose(1)),
            3 => match self.scene.offers.get(self.scene.at) {
                Some(o) => {
                    let title = match &o.deed {
                        Deed::Visit(at) => at.clone(),
                        _ => o.title.clone(),
                    };
                    line.set(&title);
                    true
                }
                None => return Ok(self.choose(1)),
            },
            2 if ctrl => line.back_word(),
            2 => line.back(),
            14 => line.delete(),
            7 => line.go(Go::Left),
            8 => line.go(Go::Right),
            9 => line.go(Go::Start),
            10 => line.go(Go::End),
            0 => letter.is_some_and(|c| line.put(c)),
            _ => false,
        };
        if changed {
            self.think();
        }
        Ok(())
    }

    fn news(&mut self, n: News) -> Result<(), Error> {
        let known = &mut self.scene.known;
        match n {
            News::Window { id, state, space, name, title } => {
                let front = state & IN_FRONT != 0;
                if front {
                    self.last = Some(id);
                    self.scene.lit = Some(id);
                } else if self.scene.lit == Some(id) {
                    self.scene.lit = None;
                }
                let w = Window { id, title, name, front, hidden: state & HIDDEN != 0, space };
                match known.windows.iter_mut().find(|o| o.id == id) {
                    Some(o) => *o = w,
                    None => {
                        aphelion::println!("[halo] window {id} is {:?}", w.title);
                        known.windows.push(w);
                    }
                }
            }
            News::Gone(id) => {
                known.windows.retain(|w| w.id != id);
                aphelion::println!("[halo] window {id} is gone");
                self.last = self.last.filter(|l| *l != id);
                self.scene.lit = self.scene.lit.filter(|l| *l != id);
            }
            News::Space(n) => {
                known.here = n;
                aphelion::println!("[halo] space {}", n + 1);
            }
            News::Star => return self.star(),
        }
        self.dirty(&[Which::Strip]);
        Ok(())
    }

    fn hear(&mut self, which: Which, t: Tell) -> Result<(), Error> {
        match t {
            Tell::Size { .. } => self.dirty(&[which]),
            Tell::Key(k) => self.key(&k)?,
            Tell::News(n) => self.news(n)?,
            Tell::Front(on) => {
                if which == Which::Home {
                    self.at_home = on;
                }
                if which == Which::Card && !on {
                    self.close_card();
                }
            }
            Tell::Point { how, button, x, y, .. } => {
                let Some(s) = self.sheet(which) else { return Ok(()) };
                let at = if how == Touch::Out { None } else { hit(&s.hits, x as i32, y as i32) };
                s.pane.set_shape(match at {
                    Some(Hit::Field(_)) => Shape::Text,
                    Some(_) => Shape::Hand,
                    None => Shape::Arrow,
                })?;
                let over = at.filter(|h| !matches!(h, Hit::Field(_)));
                if over != self.scene.over && !(over.is_none() && how == Touch::Out && which == Which::Home) {
                    self.scene.over = over;
                    self.dirty(&[which]);
                }
                if how == Touch::Down && button == 1 {
                    match at {
                        Some(h) => self.click(h)?,
                        None if which == Which::Card => self.close_card(),
                        None => {}
                    }
                }
            }
            Tell::Roll { y, .. } if which == Which::Strip => {
                if matches!(self.scene.over, Some(Hit::Loud(_) | Hit::Speaker)) && y != 0 {
                    let now = self.scene.known.sound.loudness;
                    self.loudness(if y < 0 { now + 1 } else { now.saturating_sub(1) });
                }
            }
            Tell::Ended(why) => {
                aphelion::println!("[halo] a sheet ended: {why}");
                if which == Which::Card {
                    self.close_card();
                } else if which != Which::Notes {
                    return Err(Error::Closed);
                }
            }
            _ => {}
        }
        Ok(())
    }

    fn from_kernel(&mut self) -> Result<(), Error> {
        loop {
            let m = match self.parent.try_receive() {
                Err(Error::NotReady) => return Ok(()),
                other => other?,
            };
            match *m.bytes.as_slice() {
                [b'v', there, loudness, voices] => {
                    let known = &mut self.scene.known;
                    if known.sound.loudness != loudness {
                        aphelion::println!("[halo] sound {loudness}");
                    }
                    known.sound = halo::mind::Sound { there: there != 0, loudness, voices };
                    if let Some(line) = self.children.iter().find_map(|c| c.talk.as_ref()) {
                        let _ = line.send(&m.bytes, Vec::new());
                    }
                    self.dirty(&[Which::Strip]);
                }
                [b'm'] | [b's', b'o', b'u', b'n', b'd', b'\t', ..] => {
                    if let Some(line) = self.children.iter().find_map(|c| c.talk.as_ref()) {
                        let _ = line.send(&m.bytes, Vec::new());
                    }
                }
                [b'.', ..] => {
                    let whose = self.asked.pop_front();
                    if whose.is_some() && whose == self.desk {
                        if let Some(line) = self.children.iter().find_map(|c| c.talk.as_ref()) {
                            let _ = line.send(&m.bytes, m.handles);
                        }
                    }
                }
                [bad @ (b'!' | b'n'), ref text @ ..] => {
                    let text = String::from_utf8_lossy(text).into_owned();
                    self.note(&text, bad == b'!');
                }
                _ => {}
            }
        }
    }

    fn look_after_children(&mut self) {
        let mut told = Vec::new();
        let mut part = [0u8; 512];
        self.children.retain_mut(|c| {
            while let Some(out) = &c.out {
                match out.try_read(&mut part) {
                    Err(Error::NotReady) => break,
                    Ok(0) | Err(_) => c.out = None,
                    Ok(n) => {
                        for &b in &part[..n] {
                            if b != b'\n' {
                                if c.line.len() < 300 {
                                    c.line.push(b);
                                }
                                continue;
                            }
                            let line = String::from_utf8_lossy(&c.line).trim().to_string();
                            c.line.clear();
                            if !line.is_empty() {
                                aphelion::println!("[{}] {line}", c.name);
                                c.said = line;
                            }
                        }
                    }
                }
            }
            let ended = match c.process.ending() {
                Ok(None) => return true,
                Ok(Some(e)) => e,
                Err(_) => Ending::Killed,
            };
            if c.out.is_some() {
                return true;
            }
            match ended {
                Ending::Status(0) | Ending::Killed => {}
                Ending::Status(_) if !c.said.is_empty() => told.push(c.said.clone()),
                _ => told.push(format!("{} ended with trouble", c.name)),
            }
            false
        });
        told.iter().for_each(|t| self.note(t, true));
    }

    fn tiles(&mut self) {
        let tile = |mark, label: &str, deed| Tile { mark, label: label.into(), deed };
        let mut all = Vec::from([tile(Mark::Files, "Files", Deed::Files), tile(Mark::Web, "Web", Deed::Visit(String::new()))]);
        let things = &self.scene.known.things;
        let own = things.iter().filter(|t| t.place.starts_with("disk:"));
        let programs = own.clone().filter(|t| t.sort == Sort::Program);
        let others = own.filter(|t| matches!(t.sort, Sort::Page | Sort::Song));
        for t in programs.chain(others).take(MOST_TILES - 4) {
            all.push(tile(mark_of(t), &t.name, Deed::Open(t.clone())));
        }
        all.push(tile(Mark::Help, "What to say", Deed::Words));
        all.push(tile(Mark::Off, "Turn off", Deed::Off));
        self.scene.tiles = all;
        self.dirty(&[Which::Home]);
    }

    /// The Desk may have been told what time it is here.
    fn look_at_zone(&mut self) {
        let text = self.disk.as_ref().and_then(|d| d.read(ZONE).ok()).and_then(|f| f.read_text().ok()).unwrap_or_default();
        let now = zone(&text);
        if core::mem::replace(&mut self.zone, now) != now {
            self.minute = 0;
        }
    }

    fn look_around(&mut self) {
        let (Ok(apps), disk) = (self.apps.share(), self.disk.as_ref().and_then(|d| d.share().ok())) else { return };
        let (found, bell) = (self.found.clone(), self.bell.clone());
        let _ = thread::spawn(move || {
            let all = gather(disk.as_ref(), &apps);
            *found.lock() = Some(all);
            let _ = bell.try_write(b".");
        });
    }

    fn pass_time(&mut self) {
        let now = time::since_start();
        if now >= self.net_at {
            self.look_at_zone();
        }
        if let Ok(wall) = time::wall() {
            let minute = wall.as_secs() / 60;
            if minute != self.minute {
                self.minute = minute;
                self.scene.known.clock = Some(Clock::here(wall.as_secs(), self.zone));
                self.dirty(&[Which::Home, Which::Strip]);
            }
        }
        if now >= self.net_at {
            self.net_at = now + NET_EVERY;
            let net = network(self.comet.as_ref());
            let was = core::mem::replace(&mut self.scene.known.net, net);
            let net = &self.scene.known.net;
            if *net != was {
                aphelion::println!("[halo] {}", net.words());
                let news = match (&was, net) {
                    (Net::Online(_) | Net::Asking, Net::CableOut) => Some(("the network cable is out", true)),
                    (Net::CableOut, Net::Online(_)) => Some(("the cable is in again, and you are online", false)),
                    _ => None,
                };
                if let Some((text, bad)) = news {
                    self.note(text, bad);
                }
                self.dirty(&[Which::Strip]);
            }
        }
        if now >= self.things_at {
            self.things_at = now + THINGS_EVERY;
            self.look_around();
        }
        let old: Vec<u32> = self.note_ends.iter().filter(|n| n.1 <= now).map(|n| n.0).collect();
        old.into_iter().for_each(|id| self.drop_note(id));
        let mut bells = [0u8; 16];
        while let Ok(1..) = self.ear.try_read(&mut bells) {}
        let found = self.found.lock().take();
        if let Some(things) = found {
            if things != self.scene.known.things {
                aphelion::println!("[halo] {} things can be opened", things.len());
                self.scene.known.things = things;
                self.tiles();
                let at = self.scene.at;
                if !self.scene.line.text.is_empty() {
                    self.think();
                    self.scene.at = at.min(self.scene.offers.len().saturating_sub(1));
                }
            }
        }
    }

    fn wait(&self) {
        let sheets = || [Some(&self.home), Some(&self.strip), self.card.as_ref(), self.notes.as_ref()].into_iter().flatten();
        if sheets().any(|s| s.pane.has_news()) {
            return;
        }
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = Vec::from([Watch::new(&self.parent.0, want), Watch::new(&self.ear.0, Ready::READABLE)]);
        for s in sheets() {
            watch.extend(s.pane.handle().map(|h| Watch::new(h, want)));
        }
        for c in &self.children {
            watch.extend(c.talk.as_ref().map(|t| Watch::new(&t.0, Ready::READABLE)));
            match &c.out {
                Some(o) => watch.push(Watch::new(&o.0, want)),
                None => watch.push(Watch::new(c.process.handle(), want)),
            }
        }
        let _ = wait_any(&mut watch, Some(Duration::from_millis(1000)));
    }

    fn keep(&mut self) -> Result<(), Error> {
        loop {
            self.pass_time();
            self.from_kernel()?;
            self.from_desk();
            self.look_after_children();
            for which in [Which::Home, Which::Strip, Which::Card, Which::Notes] {
                while let Some(s) = self.sheet(which) {
                    let Some(t) = s.pane.try_next()? else { break };
                    self.hear(which, t)?;
                }
            }
            let times = self.home.pane.times() + self.strip.pane.times();
            if times != self.times {
                self.times = times;
                self.scene.known.windows.clear();
                self.scene.lit = None;
                self.last = None;
                self.dirty(&[Which::Home, Which::Strip, Which::Card, Which::Notes]);
                continue;
            }
            self.draw()?;
            self.wait();
        }
    }
}

pub fn run(start: Start) -> Result<(), String> {
    let parent = start.parent.ok_or("nobody gave me the screen")?;
    let line = parent.receive().map_err(words)?.handles.into_iter().next().ok_or("nobody gave me the screen")?;
    let crown = Panes::from_line(line, "halo");
    let panes = start.panes.ok_or("there is no screen for windows")?;
    let home = crown.open_as(Some(Role::Home), "home", 640, 400).map_err(words)?;
    let writer = home.writer().ok_or("there are no letters")?;
    let strip = crown.open_as(Some(Role::Strip), "strip", 640, STRIP as u16).map_err(words)?;
    let (ear, bell) = pipe(256).map_err(words)?;
    let mut h = Halo {
        crown,
        panes,
        parent,
        disk: start.work,
        apps: start.home.ok_or("I was given no programs")?,
        sound: start.sound,
        comet: start.comet,
        writer,
        home: Sheet::new(home),
        strip: Sheet::new(strip),
        card: None,
        notes: None,
        scene: Scene::default(),
        children: Vec::new(),
        last: None,
        at_home: true,
        quiet_from: 7,
        note_ends: Vec::new(),
        next_note: 0,
        minute: 0,
        net_at: Duration::ZERO,
        things_at: Duration::ZERO,
        found: Arc::new(Mutex::new(None)),
        ear,
        bell: Arc::new(bell),
        times: 2,
        zone: 0,
        asked: VecDeque::new(),
        next_desk: 0,
        desk: None,
    };
    h.scene.known.drawn = true;
    h.tiles();
    let area: Area = h.home.pane.area();
    aphelion::println!("[halo] is here, {}x{} at {} percent", area.w, area.h, h.home.pane.scale());
    h.keep().map_err(words)
}
