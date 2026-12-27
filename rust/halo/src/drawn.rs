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
use halo::bag::{Bag, gather, keep, network, passes_on};
use halo::clock::{Clock, ZONE, zone};
use halo::habits::{Doing, HABITS, Habits, voices};
use halo::panel::{WIDE, panel, tall};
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
/// What was opened lately, the newest first.
const USED: &str = ".desk/used";
const MOST_USED: usize = 12;
/// A constellation with this many programs is a box of tools and not a row of things to play with.
const TOOLBOX: usize = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Which {
    Home,
    Strip,
    Card,
    Notes,
    Panel,
}

const ALL: [Which; 5] = [Which::Home, Which::Strip, Which::Card, Which::Notes, Which::Panel];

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
    id: u32,
    /// Halo's own windows have one: they may ask and tell the kernel things through here.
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
    panel: Option<Sheet>,
    sliding: bool,
    used: Vec<String>,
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
    next_child: u32,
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
            Which::Panel => self.panel.as_mut(),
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
        if let Some(s) = &mut self.panel {
            s.pane.set_size(WIDE * scale / 100, tall(&self.scene) * scale / 100)?;
        }
        let (scene, writer) = (&self.scene, &mut self.writer);
        let calm = Scene { line: Line::default(), offers: Vec::new(), words: false, over: None, ..scene.clone() };
        let carded = self.card.is_some();
        let sheets = [(Some(&mut self.home), Which::Home), (Some(&mut self.strip), Which::Strip), (self.card.as_mut(), Which::Card), (self.notes.as_mut(), Which::Notes), (self.panel.as_mut(), Which::Panel)];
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
                    Which::Panel => panel(on, writer, size, scale, scene),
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

    fn open_panel(&mut self) -> Result<(), Error> {
        self.scene.sure = None;
        if self.panel.take().is_none() {
            self.panel = Some(Sheet::new(self.crown.open_as(Some(Role::Panel), "panel", WIDE as u16, tall(&self.scene) as u16)?));
        }
        Ok(())
    }

    fn close_panel(&mut self) {
        self.panel = None;
        self.sliding = false;
        self.scene.sure = None;
        self.scene.over = None;
        self.dirty(&[Which::Strip]);
    }

    /// One voice, by its place in the list.
    fn hold(&mut self, i: usize, end: bool) {
        let Some(v) = self.scene.voices.get(i) else { return };
        let word = match (end, v.doing) {
            (true, _) => "end",
            (_, Doing::Paused) => "go",
            _ => "hold",
        };
        self.tell_kernel(format!("{word} {}", v.name).as_bytes());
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
                self.children.push(Child { process, name: name.into(), out: Some(out), line: Vec::new(), said: String::new(), id: 0, talk: None });
            }
            Err(e) => self.note(&format!("{name} does not start: {e}"), true),
        }
    }

    /// There is one window of each of Halo's own programs. When it is open already, it comes to the front.
    fn open_own(&mut self, name: &str, show: &str) -> Result<(), Error> {
        let line = self.children.iter().find(|c| c.name == name).and_then(|c| c.talk.as_ref());
        if let Some(line) = line {
            if !show.is_empty() {
                line.send(format!("show\0{show}").as_bytes(), Vec::new())?;
            }
            if let Some(id) = self.scene.known.windows.iter().find(|w| w.name == name).map(|w| w.id) {
                self.order(Order::Bring(id))?;
            }
            return Ok(());
        }
        self.start_own(name, name, show)
    }

    /// Every shell is a window of its own. The first one tidies up what an earlier day left behind.
    fn open_shell(&mut self) -> Result<(), Error> {
        let first = !self.children.iter().any(|c| c.name == "Shell");
        self.start_own("helm", "Shell", if first { "first" } else { "" })
    }

    fn start_own(&mut self, name: &str, title: &str, show: &str) -> Result<(), Error> {
        let started = pipe(PIPE).and_then(|(from, to)| {
            let program = self.apps.program(name)?;
            let mut l = Launch::new(&program, name).home(&self.apps).panes(&self.panes).out(Out::Stream(to)).on_its_own();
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
                aphelion::println!("[halo] started {name} {show}");
                self.next_child += 1;
                let sound = self.scene.known.sound;
                let _ = line.send(&[b'v', sound.there as u8, sound.loudness, sound.voices], Vec::new());
                let _ = line.send(self.screen_words().as_bytes(), Vec::new());
                self.children.push(Child { process, name: title.into(), out: Some(out), line: Vec::new(), said: String::new(), id: self.next_child, talk: Some(line) });
            }
            Err(e) => self.note(&format!("{name} does not start: {e}"), true),
        }
        Ok(())
    }

    /// Halo's own programs speak to the kernel through here, in the words that Halo uses itself.
    fn from_own(&mut self) {
        let (mut habits, mut music, mut open) = (false, false, None);
        for (id, line) in self.children.iter().filter_map(|c| c.talk.as_ref().map(|t| (c.id, t))) {
          for _ in 0..16 {
            let Ok(m) = line.try_receive() else { break };
            habits |= m.bytes == b"habits";
            music |= m.bytes == b"music";
            if m.bytes.starts_with(b"open") {
                open = Some(String::from_utf8_lossy(&m.bytes[4..]).trim().to_string());
            }
            if passes_on(&m.bytes) && self.parent.send(&m.bytes, Vec::new()).is_ok() && m.bytes[0] == b'?' {
                self.asked.push_back(id);
            }
          }
        }
        if habits {
            self.look_at_habits();
        }
        if let Some(place) = open {
            let known = self.scene.known.things.iter().find(|t| t.place == place).cloned();
            let made = || {
                let name = place.rsplit(['/', ':']).next().unwrap_or("");
                let (sort, about) = halo::places::sort_of(name, Vec::new)?;
                Some(Thing { name: name.into(), place: place.clone(), sort, about: about.into() })
            };
            let deed = if place.is_empty() { Deed::Files } else { known.or_else(made).map_or(Deed::Nothing, Deed::Open) };
            if let Err(e) = self.act(deed) {
                self.note(&words(e), true);
            }
        }
        if music && let Err(e) = self.open_own("music", "") {
            self.note(&words(e), true);
        }
    }

    fn screen_words(&self) -> String {
        let (w, h) = self.home.pane.size();
        format!("screen {w} {h}")
    }

    fn tell_own(&self, bytes: &[u8]) {
        for line in self.children.iter().filter_map(|c| c.talk.as_ref()) {
            let _ = line.send(bytes, Vec::new());
        }
    }

    /// Remembers what was opened, for the tiles.
    fn remember(&mut self, place: &str) {
        self.used.retain(|p| p != place);
        self.used.insert(0, place.into());
        self.used.truncate(MOST_USED);
        if let Some(disk) = &self.disk {
            let _ = keep(disk, USED, &self.used.join("\n"));
        }
        self.tiles();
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
                self.remember(&t.place);
                match t.sort {
                    Sort::Program => self.launch(&t.name, "scroll", &[&t.place]),
                    Sort::Page if is_web_page(&t.name) => self.launch(&t.name, "visit", &[&t.place]),
                    Sort::Song => self.open_own("music", &t.place)?,
                    Sort::Page | Sort::Picture | Sort::Other => self.open_own("desk", &t.place)?,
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
            Deed::Files => self.open_own("desk", "")?,
            Deed::Music => self.open_own("music", "")?,
            Deed::Settings => self.open_own("settings", "")?,
            Deed::Shell => self.open_shell()?,
            Deed::Hold(on) => self.tell_kernel(if on { b"hold" } else { b"go" }),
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

    fn click(&mut self, which: Which, h: Hit) -> Result<(), Error> {
        match h {
            Hit::Speaker | Hit::Net | Hit::Clock | Hit::Playing if which == Which::Strip => self.open_panel()?,
            Hit::Hold(i) => self.hold(i, false),
            Hit::End(i) => self.hold(i, true),
            Hit::Music | Hit::Settings | Hit::Net => {
                self.close_panel();
                self.open_own(if h == Hit::Music { "music" } else { "settings" }, if h == Hit::Net { "Network" } else { "" })?;
            }
            Hit::Off | Hit::Restart if self.scene.sure == Some(h) => self.tell_kernel(if h == Hit::Off { b"off" } else { b"restart" }),
            Hit::Off | Hit::Restart => {
                self.scene.sure = Some(h);
                self.dirty(&[Which::Panel]);
            }
            Hit::Playing | Hit::Clock => {}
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
            Hit::Loud(n) => {
                self.sliding = true;
                self.loudness(n);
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
        } else if s.line.text.is_empty() {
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
                    Some(h @ Hit::Tile(_)) if on_tile => return self.click(Which::Home, h),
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
            Tell::Size { .. } => {
                self.dirty(&[which]);
                if which == Which::Home {
                    self.tell_own(self.screen_words().as_bytes());
                }
            }
            Tell::Key(k) if which == Which::Panel => {
                if k.sym == 4 && k.how == How::Down {
                    self.close_panel();
                }
            }
            Tell::Key(k) => self.key(&k)?,
            Tell::News(n) => self.news(n)?,
            Tell::Front(on) => {
                if which == Which::Home {
                    self.at_home = on;
                }
                if which == Which::Card && !on {
                    self.close_card();
                }
                if which == Which::Panel && !on {
                    self.close_panel();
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
                match (how, at) {
                    (Touch::Up, _) => self.sliding = false,
                    (Touch::Move, Some(Hit::Loud(n))) if self.sliding && n != self.scene.known.sound.loudness => self.loudness(n),
                    _ => {}
                }
                if how == Touch::Down && button == 1 {
                    match at {
                        Some(h) => self.click(which, h)?,
                        None if which == Which::Card => self.close_card(),
                        None => {}
                    }
                }
            }
            Tell::Roll { y, .. } if matches!(which, Which::Strip | Which::Panel) => {
                if matches!(self.scene.over, Some(Hit::Loud(_) | Hit::Speaker | Hit::Playing)) && y != 0 {
                    let now = self.scene.known.sound.loudness;
                    self.loudness(if y < 0 { now + 1 } else { now.saturating_sub(1) });
                }
            }
            Tell::Ended(why) => {
                aphelion::println!("[halo] a sheet ended: {why}");
                if which == Which::Card {
                    self.close_card();
                } else if which == Which::Panel {
                    self.close_panel();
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
                    self.tell_own(&m.bytes);
                    self.dirty(&[Which::Strip, Which::Panel]);
                }
                [b'm'] => self.tell_own(&m.bytes),
                [b's', b'o', b'u', b'n', b'd', b'\t', ..] => {
                    self.tell_own(&m.bytes);
                    let (bars, all) = voices(&m.bytes);
                    if all != self.scene.voices {
                        aphelion::println!("[halo] voices: {}", all.iter().map(|v| format!("{} {:?}", v.name, v.doing)).collect::<Vec<_>>().join(", "));
                        self.dirty(&[Which::Strip]);
                    }
                    (self.scene.bars, self.scene.voices) = (bars, all);
                    self.dirty(&[Which::Panel]);
                }
                [b'.', ..] => {
                    let whose = self.asked.pop_front();
                    if let Some(line) = self.children.iter().find(|c| Some(c.id) == whose).and_then(|c| c.talk.as_ref()) {
                        let _ = line.send(&m.bytes, m.handles);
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
        let mut all = Vec::from([
            tile(Mark::Files, "Files", Deed::Files),
            tile(Mark::Web, "Web", Deed::Visit(String::new())),
            tile(Mark::Shell, "Shell", Deed::Shell),
            tile(Mark::Song, "Music", Deed::Music),
            tile(Mark::Gear, "Settings", Deed::Settings),
        ]);
        let things = &self.scene.known.things;
        let games = things.iter().filter(|t| matches!(t.place.as_str(), "apps:snake" | "apps:pacman"));
        let own = things.iter().filter(|t| t.place.starts_with("disk:"));
        let group = |t: &Thing| t.place.split_once(':').and_then(|p| p.1.split_once('/')).map(|p| p.0.to_string());
        let programs = own.clone().filter(|t| t.sort == Sort::Program).filter(|t| {
            let g = group(t);
            g.is_none() || own.clone().filter(|o| o.sort == Sort::Program && group(o) == g).count() < TOOLBOX
        });
        let used = self.used.iter().filter_map(|p| things.iter().find(|t| t.place == *p));
        let others = own.clone().filter(|t| matches!(t.sort, Sort::Page | Sort::Song | Sort::Picture));
        let mut chosen: Vec<&Thing> = Vec::new();
        for t in games.chain(used).chain(programs).chain(others) {
            if chosen.len() < MOST_TILES - 7 && !chosen.iter().any(|c| c.place == t.place) {
                chosen.push(t);
            }
        }
        for t in chosen {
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

    /// Settings may have been changed.
    fn look_at_habits(&mut self) {
        let text = self.disk.as_ref().and_then(|d| d.read(HABITS).ok()).and_then(|f| f.read_text().ok()).unwrap_or_default();
        let now = Habits::read(&text);
        if now != self.scene.habits {
            self.scene.habits = now;
            self.dirty(&ALL);
            aphelion::println!("[halo] habits: {}", now.write().trim().replace('\n', ", "));
        }
        let _ = self.order(Order::Taste(now.taste));
        self.look_at_zone();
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
        let sheets = || [Some(&self.home), Some(&self.strip), self.card.as_ref(), self.notes.as_ref(), self.panel.as_ref()].into_iter().flatten();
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
            self.from_own();
            self.look_after_children();
            for which in ALL {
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
                self.dirty(&ALL);
                self.look_at_habits();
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
        panel: None,
        sliding: false,
        used: Vec::new(),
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
        next_child: 0,
    };
    h.scene.known.drawn = true;
    h.used = h.disk.as_ref().and_then(|d| d.read(USED).ok()).and_then(|f| f.read_text().ok()).map_or(Vec::new(), |t| t.lines().take(MOST_USED).map(String::from).collect());
    h.look_at_habits();
    h.tiles();
    let area: Area = h.home.pane.area();
    aphelion::println!("[halo] is here, {}x{} at {} percent", area.w, area.h, h.home.pane.scale());
    h.keep().map_err(words)
}
