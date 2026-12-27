use crate::mind::{Core, Look, State, Where};
use crate::outside::{place_of, read_place, wait, with};
use crate::pics::{Key as PicKey, Pics};
use alloc::format;
use alloc::string::{String, ToString};
use alloc::sync::Arc;
use alloc::vec::Vec;
use aphelion::Error;
use aphelion::file::Folder;
use aphelion::pane::canvas::paint::{paint, solid};
use aphelion::pane::canvas::path::round;
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::talk::{HELD_ALT, HELD_CTRL, HELD_SHIFT, How, Key, Shape, Tell, Touch};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::pane::{Pane, Panes};
use core::time::Duration;
use desk::face::{self, Choice, Hit, Hits, Leaf, Looks, Menu, Place, Row, Scene, Sight, Thing, Tile, hit, leaf_area, letter};
use desk::plan::{Grid, Plan, Slider, Way};
use desk::say::{Deed, can_be_said, words};
use halo::face::{EDGE, FAINT, GLOW, INK, Mark, SOFT, STOP};
use halo::rows::draw_row;
use halo::term::{PAPER, Term};
use picture::Picture;

const SIZE: (u16, u16) = (980, 640);
const LEAST: (u16, u16) = (460, 320);
const TURN: Duration = Duration::from_millis(1000);
const SOON: Duration = Duration::from_millis(150);
const HEAD: i32 = 36;
const LETTER: i32 = 15;
const THUMB_BYTES: u64 = 6 << 20;
const SIGHT_BYTES: u64 = 24 << 20;
const BIG_BYTES: usize = 64 << 20;
const SORTS: u32 = 11;
const PAGE: u8 = 0;
const PICTURE: u8 = 1;
const SONG: u8 = 2;
const FILM: u8 = 3;
const PROGRAM: u8 = 4;
const ROUTINE: u8 = 5;
const MOON: u8 = 6;
const BUNDLE: u8 = 7;
const ARCHIVE: u8 = 8;
const F2: u16 = 16;
const F4: u16 = 18;

fn told(e: Error) -> String {
    e.to_string()
}

fn mark_of(sort: u8, name: &str) -> Mark {
    match sort {
        PAGE => Mark::Page,
        PICTURE => Mark::Picture,
        SONG => Mark::Song,
        FILM => Mark::Film,
        PROGRAM => Mark::Letter(name.chars().find(|c| c.is_alphanumeric()).unwrap_or('?').to_uppercase().next().unwrap_or('?')),
        ROUTINE => Mark::Routine,
        MOON => Mark::Moon,
        BUNDLE | ARCHIVE => Mark::Box,
        _ => Mark::Data,
    }
}

/// What a choice in a menu does.
#[derive(Clone, Debug)]
enum Do {
    Say(String),
    /// Puts words on the line, for somebody to finish.
    Type(String),
    Group(String),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Grab {
    Things { from: (i32, i32), moved: bool, alone: Option<usize> },
    Band { from: (i32, i32) },
    Slider,
    Page,
}

struct Window {
    pane: Pane,
    writer: Writer<'static>,
    core: Core,
    pics: Pics,
    keyboard: bool,
    term: Term,
    cell: (f32, f32, i32),
    left: (i32, i32),
    plan: Plan,
    hits: Hits,
    way: Way,
    top: i32,
    side_top: i32,
    side: Vec<Row>,
    clock: bool,
    over: Option<Hit>,
    at: (i32, i32),
    menu: Option<(Menu, Vec<Do>)>,
    grab: Option<Grab>,
    drop: Option<Hit>,
    anchor: usize,
    slide: Option<usize>,
    words: String,
    big: Option<(String, Result<Arc<Picture>, String>)>,
    was: (Look, Where, u64, Option<usize>, u32, usize),
    said: String,
    read: bool,
    title: String,
    /// The place of the arrows is shown once somebody uses them.
    arrows: bool,
}

impl Window {
    fn by(&self, v: i32) -> i32 {
        self.pane.by(v)
    }

    fn lay(&mut self) {
        let size = self.pane.size();
        let s = self.core.state();
        self.plan = Plan::new(size, self.pane.scale(), self.clock || s.place == Where::Past, true);
        if self.keyboard {
            let edge = self.by(10);
            let real = LETTER as f32 * self.pane.scale() as f32 / 100.0;
            let wide = self.writer.wide(Face::Mono, real, "MMMMMMMMMM") / 10.0;
            let tall = round(real * 1.3);
            let (cols, rows) = ((((size.0 - 2 * edge) as f32 / wide) as usize).clamp(32, 240), ((size.1 - self.by(HEAD) - edge) / tall).clamp(12, 100) as usize);
            self.cell = (real, wide, tall);
            self.left = ((size.0 - (wide * cols as f32) as i32) / 2, self.by(HEAD) + (size.1 - self.by(HEAD) - tall * rows as i32) / 2);
            if (self.term.cols, self.term.rows) != (cols, rows) {
                self.term = Term::new(cols, rows);
            }
            let (cols, rows) = (cols as u32, rows as u32);
            self.core.resize(cols, rows);
            with(|o| o.wide = cols.saturating_sub(4) as u16);
        } else {
            let a = leaf_area(&self.plan);
            let (_, wide, tall) = letter(&self.writer, self.pane.scale());
            let (cols, rows) = ((a.w as f32 / wide) as u32 + 4, (a.h / tall.max(1)) as u32 + 4);
            self.core.resize(cols, rows);
            with(|o| o.wide = cols.saturating_sub(4) as u16);
        }
    }

    fn switch(&mut self) {
        self.keyboard = !self.keyboard;
        self.menu = None;
        self.grab = None;
        with(|o| o.wrote.clear());
        self.term = Term::new(2, 2);
        self.lay();
        aphelion::println!("{} face", if self.keyboard { "keyboard" } else { "explorer" });
    }

    /// Does what the words say and keeps them for everybody to read.
    fn act(&mut self, line: &str) {
        self.words = line.into();
        aphelion::println!("mouse: {line}");
        self.core.say(line);
        self.after();
    }

    fn deed(&mut self, chosen: &[usize], deed: &Deed) {
        match words(chosen, deed) {
            Some(line) => self.act(&line),
            None if chosen.is_empty() => {}
            None => self.core.heard("that is too much at once; choose fewer things", true, false),
        }
    }

    fn type_words(&mut self, line: &str) {
        self.core.set_line(line);
        self.after();
    }

    fn after(&mut self) {
        let s = self.core.state();
        let now = (s.look, s.place, s.moment, s.group, s.sorts, s.moments);
        if now != self.was {
            self.was = now;
            self.top = 0;
            self.anchor = 0;
        }
        if s.page != self.read {
            self.read = s.page;
            if s.page {
                aphelion::println!("[desk] page {}", self.core.leaf(20, 2).title);
            }
        }
        if s.message != self.said {
            self.said = s.message.clone();
            if !s.message.is_empty() {
                aphelion::println!("says: {}", s.message);
            }
        }
        if let Some((path, name)) = with(|o| o.picture.take()) {
            self.open_big(&path, &name);
        }
        let past = !self.plan.past.is_empty();
        if !self.keyboard && past != (self.clock || s.place == Where::Past) {
            self.lay();
        }
    }

    /// A picture as large as the window allows. Pictures of the past come through the core.
    fn open_big(&mut self, path: &str, name: &str) {
        let room = leaf_area(&self.plan);
        let bytes = if path.starts_with("disk:") {
            read_place(&place_of(path), BIG_BYTES).map_err(told)
        } else {
            let i = (0..self.core.state().items).find(|&i| self.core.path(i).as_deref() == Some(path));
            i.and_then(|i| self.core.read(i, BIG_BYTES)).ok_or("it cannot be read".into())
        };
        let shown = bytes.and_then(|b| picture::read(&b).map_err(String::from)).map(|p| Arc::new(p.fitted(room.w as usize, room.h as usize)));
        aphelion::println!("picture {name}: {}", shown.as_ref().map_or_else(|e| e.clone(), |p| format!("{}x{}", p.w, p.h)));
        self.big = Some((name.into(), shown));
    }

    /// Opens something that another program asked for.
    fn open_place(&mut self, place: &str) {
        self.big = None;
        let path = place.split_once(':').map_or(place, |p| p.1);
        let (folder, name) = path.rsplit_once('/').unwrap_or(("", path));
        if name.is_empty() {
            return;
        }
        match self.core.reveal(folder, name) {
            Some(i) => {
                self.core.unmark();
                self.deed(&[i], &Deed::Open);
            }
            None => self.core.heard(&format!("{name} is not on the desk any more"), true, false),
        }
        self.after();
    }

    fn grid(&self, s: &State) -> Grid {
        let way = match s.look {
            Look::Groups => Way::Tiles,
            Look::Moments => Way::List,
            _ => self.way,
        };
        Grid::new(&self.plan, way, s.count)
    }

    /// Numbers mean what is on the desk, so half a line that only narrows the view is finished first.
    fn settle(&mut self, i: usize) -> Option<usize> {
        let s = self.core.state();
        if !s.live {
            return Some(i).filter(|&i| i < s.count);
        }
        let star = self.core.item(i)?.star;
        self.core.press(0, 1, 0);
        self.after();
        (0..self.core.state().count).find(|&i| self.core.item(i).is_some_and(|t| t.star == star))
    }

    fn choose_only(&mut self, i: usize) {
        self.core.unmark();
        self.core.mark(i, true);
        self.core.cursor(i);
    }

    fn choose_from_anchor(&mut self, i: usize) {
        self.core.unmark();
        for n in self.anchor.min(i)..=self.anchor.max(i) {
            self.core.mark(n, true);
        }
        self.core.cursor(i);
    }

    fn open(&mut self, i: usize) {
        self.core.unmark();
        self.deed(&[i], &Deed::Open);
    }

    fn thumb(&mut self, i: usize, sort: u8, star: (u64, u64), time: u64, size: u64, room: (i32, i32), most: u64) -> Option<Result<Arc<Picture>, String>> {
        if sort != PICTURE || size > most || size == 0 {
            return None;
        }
        let key: PicKey = (star, time, room);
        let core = &self.core;
        self.pics.look(key, || core.read(i, most as usize))
    }

    fn thing(&mut self, i: usize) -> Option<Thing> {
        let t = self.core.item(i)?;
        let room = (self.by(102), self.by(66));
        let thumb = if self.way == Way::Icons { self.thumb(i, t.sort, t.star, t.time, t.size, room, THUMB_BYTES).and_then(Result::ok) } else { None };
        Some(Thing {
            mark: mark_of(t.sort, &t.name),
            marked: t.marked,
            kind: self.core.sort_words(t.sort as u32).0,
            size: self.core.size_words(t.size),
            time: self.core.time_words(t.time),
            name: t.name,
            thumb,
        })
    }

    fn sight(&mut self, s: &State, marks: &[usize]) -> Option<Sight> {
        if !matches!(s.look, Look::Home | Look::Things) || self.plan.look.is_empty() {
            return None;
        }
        let here = s.place == Where::Now;
        let mut sight = Sight { away: here && !s.inside, restore: !here, ..Sight::default() };
        if marks.len() > 1 {
            let total = marks.iter().filter_map(|&i| self.core.item(i)).map(|t| t.size).sum();
            sight.title = format!("{} things", marks.len());
            sight.facts.push(("together".into(), self.core.size_words(total)));
            sight.mark = Some((Mark::Stars, sight.title.clone()));
            return Some(sight);
        }
        let i = *marks.first()?;
        let t = self.core.item(i)?;
        sight.open = true;
        sight.away &= !t.app;
        sight.title = t.name.clone();
        sight.mark = Some((mark_of(t.sort, &t.name), t.name.clone()));
        let shines: Vec<String> = (0..s.groups).filter(|g| t.groups >> g & 1 != 0).filter_map(|g| self.core.group(g)).map(|g| g.0).collect();
        sight.facts.extend([("kind", self.core.sort_words(t.sort as u32).0), ("size", self.core.size_words(t.size)), ("changed", self.core.time_words(t.time))].map(|(a, b)| (a.into(), b)));
        if !shines.is_empty() {
            sight.facts.push(("shines in".into(), shines.join(", ")));
        }
        let room = (self.plan.look.w - self.by(32), self.by(170));
        match self.thumb(i, t.sort, t.star, t.time, t.size, room, SIGHT_BYTES) {
            Some(Ok(p)) => sight.picture = Some(p),
            Some(Err(why)) => sight.facts.push(("picture".into(), why)),
            None => {}
        }
        if matches!(t.sort, PAGE | ROUTINE | MOON) {
            let head = self.core.read(i, 1500).unwrap_or_default();
            sight.text = String::from_utf8_lossy(&head).lines().take(14).map(|l| l.chars().take(60).map(|c| if c == '\t' { ' ' } else { c }).collect()).collect();
        }
        Some(sight)
    }

    /// The side shows the constellations of the present or of the moment that is looked at, also while something else is shown.
    fn rows(&mut self, s: &State) {
        let plain = matches!(s.look, Look::Home | Look::Things) && s.place != Where::Gone && !s.inside;
        if !s.inside && s.place != Where::Gone {
            let mut all = Vec::from([Row { place: Place::Desk, label: "Everything".into(), count: s.things as u32, colour: GLOW, here: false }]);
            let line = |label: &str| Row { place: Place::Line, label: label.into(), count: 0, colour: 0, here: false };
            all.push(line("CONSTELLATIONS"));
            for g in 0..s.groups {
                if let Some((label, count, colour)) = self.core.group(g) {
                    all.push(Row { place: Place::Group(g), label, count, colour, here: false });
                }
            }
            if s.place == Where::Now {
                all.push(Row { place: Place::New, label: "new constellation".into(), count: 0, colour: 0, here: false });
            }
            all.push(line("KINDS"));
            for sort in 0..SORTS {
                let count = self.core.sorts(sort);
                if count > 0 {
                    let (_, label, colour) = self.core.sort_words(sort);
                    all.push(Row { place: Place::Sort(sort as usize), label, count, colour, here: false });
                }
            }
            all.push(line("ALSO"));
            all.push(Row { place: Place::Gone, label: "Thrown away".into(), count: 0, colour: STOP, here: false });
            self.side = all;
        }
        for r in &mut self.side {
            r.here = match r.place {
                Place::Desk => plain && s.group.is_none() && s.sorts == 0,
                Place::Group(g) => plain && s.group == Some(g),
                Place::Sort(k) => plain && s.group.is_none() && s.sorts == 1 << k,
                Place::Gone => s.place == Where::Gone,
                _ => false,
            };
        }
    }

    fn title_of(&self, s: &State) -> String {
        if s.inside {
            return s.title.clone();
        }
        match (s.look, s.place) {
            (Look::Groups, _) => "Constellations".into(),
            (Look::Moments, _) => "Moments".into(),
            (_, Where::Gone) => "Thrown away".into(),
            (Look::Home, Where::Now) => "Everything".into(),
            _ => match s.group.and_then(|g| self.core.group(g)) {
                Some(g) if s.sorts == 0 => g.0,
                _ => {
                    let words = self.core.view_words();
                    let mut c = words.chars();
                    c.next().map_or("Everything".into(), |f| f.to_uppercase().chain(c).collect())
                }
            },
        }
    }

    fn moment_at(&self, s: &State) -> usize {
        if s.place != Where::Past {
            return 0;
        }
        (0..s.moments).find(|&i| self.core.when(i).is_some_and(|w| w.id == s.moment)).map_or(0, |i| i + 1)
    }

    fn leaf(&mut self, s: &State) -> Option<Leaf> {
        if let Some((name, shown)) = &self.big {
            let mut leaf = Leaf { title: name.clone(), fixed: true, ..Leaf::default() };
            match shown {
                Ok(p) => leaf.picture = Some(p.clone()),
                Err(why) => leaf.rows.push(why.clone()),
            }
            return Some(leaf);
        }
        if !s.page {
            return None;
        }
        let a = leaf_area(&self.plan);
        let (_, wide, tall) = letter(&self.writer, self.pane.scale());
        let (cols, rows) = ((a.w as f32 / wide) as usize, (a.h / tall.max(1)) as usize);
        let p = self.core.leaf(cols, rows.max(2));
        let cursor = if s.editing {
            let row = p.from.iter().rposition(|&f| f <= p.at);
            row.map(|r| (r, self.core.page_column(p.from[r], p.at) as i32))
        } else {
            None
        };
        let part = if p.from.len() >= rows && rows > 0 || p.top > 0 { (p.top as i32, p.size as i32) } else { (0, 0) };
        Some(Leaf { title: p.title, rows: p.rows, cursor, editing: s.editing, fixed: s.fixed, picture: None, part })
    }

    fn scene(&mut self) -> Scene {
        let s = self.core.state();
        self.rows(&s);
        let grid = self.grid(&s);
        self.top = self.top.clamp(0, grid.lowest());
        let things = matches!(s.look, Look::Home | Look::Things);
        let marks = if things { self.core.marks() } else { Vec::new() };
        let seen = if things { grid.seen(self.top) } else { 0..0 };
        let at = self.moment_at(&s);
        let shown = self.slide.unwrap_or(at);
        let label = match shown {
            0 => String::from("today"),
            n => self.core.when(n - 1).map_or(String::new(), |w| self.core.time_words(w.time)),
        };
        let count = match s.look {
            Look::Groups => format!("{} of them", s.groups),
            Look::Moments => format!("{} kept", s.moments),
            _ if s.place == Where::Past => format!("{} things, {}", s.count, label),
            _ => format!("{} {}", s.count, if s.count == 1 { "thing" } else { "things" }),
        };
        Scene {
            way: self.way,
            looks: match s.look {
                Look::Groups => Looks::Groups,
                Look::Moments => Looks::Moments,
                _ => Looks::Things,
            },
            title: self.title_of(&s),
            count,
            first: seen.start,
            things: seen.filter_map(|i| self.thing(i)).collect(),
            tiles: if s.look == Look::Groups { (0..s.groups).filter_map(|g| self.core.group(g)).map(|(name, n, colour)| Tile { name, things: format!("{n} {}", if n == 1 { "thing" } else { "things" }), colour }).collect() } else { Vec::new() },
            times: if s.look == Look::Moments { (0..s.moments).filter_map(|i| self.core.when(i)).map(|w| (self.core.time_words(w.time), w.kept != 0)).collect() } else { Vec::new() },
            cursor: (s.count > 0 && self.arrows).then_some(s.cursor),
            sight: self.sight(&s, &marks),
            leaf: self.leaf(&s),
            menu: self.menu.as_ref().map(|m| m.0.clone()),
            over: self.over,
            past: (!self.plan.past.is_empty()).then_some((s.moments, shown, label)),
            in_past: s.place == Where::Past,
            drag: matches!(self.grab, Some(Grab::Things { moved: true, .. })).then(|| {
                let what = if marks.len() == 1 { self.core.item(marks[0]).map_or(String::new(), |t| t.name) } else { format!("{} things", marks.len()) };
                (self.at.0, self.at.1, what)
            }),
            drop: self.drop,
            band: match self.grab {
                Some(Grab::Band { from }) => Some(band(from, self.at)),
                _ => None,
            },
            empty: String::from(match (s.look, s.place, s.live) {
                (Look::Moments, ..) => "No moments are kept yet. The desk keeps one each day that something changes.",
                (_, Where::Gone, _) => "Nothing was thrown away.",
                (.., true) => "Nothing here is called that.",
                _ => "There is nothing here yet.",
            }),
            rows: self.side.clone(),
            side_top: self.side_top,
            top: self.top,
            caret: s.line_at,
            line: s.line,
            ghost: s.ghost,
            says: s.says,
            warns: s.warns,
            message: match (s.learning.is_empty(), s.message.is_empty()) {
                (true, true) => with(|o| o.song()),
                (true, false) => s.message,
                _ => format!("learning {}: {}", s.learning, s.message),
            },
            bad: s.bad,
            words: self.words.clone(),
        }
    }

    fn draw(&mut self) -> Result<(), Error> {
        let s = self.core.state();
        let title = match (&self.big, s.page) {
            (Some(b), _) => b.0.clone(),
            _ => format!("Desk · {}", self.title_of(&s)),
        };
        if title != self.title {
            self.pane.set_title(&title)?;
            self.title = title;
        }
        if self.keyboard && self.big.is_none() {
            return self.draw_text();
        }
        with(|o| o.wrote.clear());
        let scene = self.scene();
        let (plan, writer) = (self.plan, &mut self.writer);
        let mut hits = Hits::new();
        self.pane.draw_all(|on| hits = face::draw(on, writer, &plan, &scene))?;
        self.hits = hits;
        Ok(())
    }

    fn draw_text(&mut self) -> Result<(), Error> {
        self.core.paint();
        let wrote = with(|o| core::mem::take(&mut o.wrote));
        self.term.write(&wrote);
        let whole = self.pane.area();
        let head = Area::new(0, 0, whole.w, self.by(HEAD));
        let button = Area::new(whole.w - self.by(118), self.by(5), self.by(110), self.by(26));
        let ((size, wide, tall), left, lit) = (self.cell, self.left, self.over == Some(Hit::Switch));
        let (term, writer) = (&self.term, &mut self.writer);
        let small = size * 0.87;
        self.pane.draw_all(|on: &mut Canvas<'_>| {
            on.put(whole, solid(PAPER));
            on.put(head, solid(0x181D2E));
            on.round(button, Corners::all(button.h as f32 * 0.3), paint(EDGE, if lit { 60 } else { 30 }));
            let base = button.y + round((button.h as f32 + writer.letters().capital(Face::Strong, small)) / 2.0);
            writer.write(on, button.x as f32 + button.h as f32 * 0.45, base, Face::Strong, small, "Explorer  F4", solid(INK));
            writer.write(on, left.0 as f32 + wide, base, Face::Plain, small, "The Desk by keyboard. Say what you want; help shows how.", solid(FAINT));
            for y in 0..term.rows {
                draw_row(on, writer, term.row(y, 0), (left.0, left.1 + y as i32 * tall), (wide, tall), size);
            }
            if term.cursor {
                on.fill(Area::new(left.0 + round(term.x as f32 * wide), left.1 + term.y as i32 * tall, round(wide).max(2), tall), paint(SOFT, 130));
            }
        })?;
        self.hits = Vec::from([(button, Hit::Switch)]);
        Ok(())
    }

    fn menu_for(&mut self, h: Option<Hit>) {
        let s = self.core.state();
        let mut all: Vec<(String, String, bool, Do)> = Vec::new();
        let mut put = |label: &str, d: Do, warns: bool| {
            let words = match &d {
                Do::Say(w) => w.clone(),
                Do::Type(w) => format!("{w}…"),
                Do::Group(g) => g.clone(),
            };
            all.push((label.into(), words, warns, d));
        };
        match h {
            Some(Hit::Thing(_)) => {
                let marks = self.core.marks();
                let say = |d: &Deed| words(&marks, d).map(Do::Say);
                let one = if let [i] = marks[..] { self.core.item(i).map(|t| (i, t)) } else { None };
                if let Some((_, t)) = &one {
                    say(&Deed::Open).into_iter().for_each(|d| put(if t.sort == PROGRAM { "Start" } else { "Open" }, d, false));
                }
                let own = !marks.iter().any(|&i| self.core.item(i).is_some_and(|t| t.app));
                if s.place != Where::Now {
                    say(&Deed::Restore).into_iter().for_each(|d| put("Bring back", d, false));
                } else if own && !s.inside {
                    if let Some((i, t)) = &one {
                        if matches!(t.sort, PAGE | ROUTINE | MOON) {
                            say(&Deed::Edit).into_iter().for_each(|d| put("Change", d, false));
                        }
                        put("Rename…", Do::Type(format!("{} as ", i + 1)), false);
                    }
                    for (g, n, _) in (0..s.groups).filter(|&g| s.group != Some(g)).filter_map(|g| self.core.group(g)).take(6) {
                        if n > 0 && can_be_said(&g) {
                            say(&Deed::Into(g.clone())).into_iter().for_each(|d| put(&format!("Put into {g}"), d, false));
                        }
                    }
                    if let Some(line) = words(&marks, &Deed::Into(String::new())) {
                        put("Put into a new constellation…", Do::Type(line), false);
                    }
                    if let Some((g, ..)) = s.group.and_then(|g| self.core.group(g)) {
                        say(&Deed::Out(g.clone())).into_iter().for_each(|d| put(&format!("Take out of {g}"), d, false));
                    }
                    say(&Deed::Twice).into_iter().for_each(|d| put("Make a second one", d, false));
                    say(&Deed::Offer).into_iter().for_each(|d| put("Offer to other computers", d, false));
                }
                if one.is_some() {
                    say(&Deed::About).into_iter().for_each(|d| put("Tell everything about it", d, false));
                }
                if own && s.place == Where::Now && !s.inside {
                    say(&Deed::Away).into_iter().for_each(|d| put("Throw away", d, true));
                }
            }
            Some(Hit::Row(_) | Hit::Group(_)) => {
                let place = match h {
                    Some(Hit::Row(i)) => self.side.get(i).map(|r| r.place),
                    Some(Hit::Group(g)) => Some(Place::Group(g)),
                    _ => None,
                };
                match place {
                    Some(Place::Group(g)) => {
                        let Some((name, ..)) = self.core.group(g).filter(|_| s.place != Where::Gone && !s.inside) else { return };
                        put("Open", Do::Group(name.clone()), false);
                        if s.place == Where::Now {
                            put("Rename…", Do::Type(format!("{name} as ")), false);
                            put("Fold up, and keep its things", Do::Say(format!("fold {name}")), true);
                        }
                    }
                    Some(Place::Gone) => put("Forget all of these for good", Do::Say("empty gone".into()), true),
                    _ => return,
                }
            }
            Some(Hit::Blank) | None if s.page || self.big.is_some() => return,
            Some(Hit::Blank) => {
                put("New page…", Do::Type("new ".into()), false);
                put("New tune…", Do::Type("new song.tune".into()), false);
                put("Take back the last step", Do::Say("undo".into()), false);
                put("Do it again", Do::Say("redo".into()), false);
                put("Show the constellations", Do::Say("sky".into()), false);
                put("Show the moments", Do::Say("moments".into()), false);
                put("Keep this moment", Do::Say("keep moment".into()), false);
                put("What can I say?", Do::Say("help".into()), false);
            }
            _ => return,
        }
        let (choices, deeds) = all.into_iter().map(|(label, words, warns, d)| (Choice { label, words, warns }, d)).unzip();
        self.menu = Some((Menu { at: self.at, choices, chosen: 0 }, deeds));
    }

    fn pick(&mut self, i: usize) {
        let Some((_, deeds)) = self.menu.take() else { return };
        match deeds.into_iter().nth(i) {
            Some(Do::Say(line)) => self.act(&line),
            Some(Do::Type(line)) => {
                self.words = format!("{line}…");
                self.type_words(&line);
            }
            Some(Do::Group(name)) => self.go_group(&name),
            None => {}
        }
    }

    fn go_group(&mut self, name: &str) {
        self.words = name.into();
        self.core.show_group(name);
        self.after();
    }

    fn row(&mut self, i: usize) {
        let Some(r) = self.side.get(i).cloned() else { return };
        self.big = None;
        let past = self.core.state().place == Where::Past;
        let line = match r.place {
            Place::Desk => String::from("everything"),
            Place::Group(_) => return self.go_group(&r.label),
            Place::Sort(_) => r.label,
            Place::Gone => String::from("gone"),
            Place::New => {
                let marks = self.core.marks();
                let line = words(&marks, &Deed::Into(String::new()));
                if line.is_none() {
                    self.core.heard("choose the things for it first, then press here or drag them", false, false);
                }
                return line.into_iter().for_each(|l| self.type_words(&l));
            }
            Place::Line => return,
        };
        self.words = line.clone();
        aphelion::println!("mouse: {line}");
        if past && r.place == Place::Desk {
            self.core.say("now");
        } else {
            self.core.say_from_top(&line);
        }
        self.after();
    }

    fn let_go(&mut self, target: Option<Hit>) {
        let marks = self.core.marks();
        let s = self.core.state();
        let place = match target {
            Some(Hit::Row(i)) => self.side.get(i).map(|r| r.place),
            Some(Hit::Group(g)) => Some(Place::Group(g)),
            _ => None,
        };
        match place {
            Some(Place::Group(g)) => {
                if let Some((name, ..)) = self.core.group(g) {
                    self.deed(&marks, &Deed::Into(name));
                }
            }
            Some(Place::New) => {
                if let Some(line) = words(&marks, &Deed::Into(String::new())) {
                    self.type_words(&line);
                }
            }
            Some(Place::Gone) => self.deed(&marks, &Deed::Away),
            Some(Place::Desk) if s.place != Where::Now => self.deed(&marks, &Deed::Restore),
            Some(Place::Desk) => {
                if let Some((name, ..)) = s.group.and_then(|g| self.core.group(g)) {
                    self.deed(&marks, &Deed::Out(name));
                }
            }
            _ => {}
        }
    }

    fn may_drop(&self, h: Option<Hit>) -> bool {
        let s = self.core.state();
        let own = s.place == Where::Now && !s.inside;
        match h {
            Some(Hit::Row(i)) => match self.side.get(i).map(|r| r.place) {
                Some(Place::Group(g)) => own && self.core.group(g).is_some_and(|g| can_be_said(&g.0)),
                Some(Place::New | Place::Gone) => own,
                Some(Place::Desk) => !own && !s.inside || s.group.is_some(),
                _ => false,
            },
            Some(Hit::Group(_)) => own,
            _ => false,
        }
    }

    fn go_moment(&mut self, n: usize) {
        let s = self.core.state();
        if n == self.moment_at(&s) {
            return;
        }
        self.act(&if n == 0 { String::from("now") } else { format!("moment {n}") });
    }

    fn close_leaf(&mut self) {
        if self.big.take().is_none() {
            self.core.press(0, 4, 0);
            self.after();
        }
    }

    fn page_place(&self, x: i32, y: i32) -> Option<u64> {
        let a = leaf_area(&self.plan);
        let (_, wide, tall) = letter(&self.writer, self.pane.scale());
        let (cols, rows) = ((a.w as f32 / wide) as usize, (a.h / tall.max(1)) as usize);
        let p = self.core.leaf(cols, rows.max(2));
        let row = ((y - a.y).max(0) / tall.max(1)) as usize;
        let from = *p.from.get(row.min(p.from.len().checked_sub(1)?))?;
        Some(self.core.page_at(from, ((x - a.x).max(0) as f32 / wide + 0.5) as usize))
    }

    fn down(&mut self, h: Option<Hit>, held: u8, clicks: u8) {
        self.arrows = false;
        let (ctrl, shift) = (held & HELD_CTRL != 0, held & HELD_SHIFT != 0);
        match h {
            Some(Hit::Back) if self.big.is_some() || self.core.state().page => self.close_leaf(),
            Some(Hit::Back) => {
                self.core.set_line("");
                self.act("back");
            }
            Some(Hit::Field(n)) => {
                if self.core.state().page {
                    self.close_leaf();
                }
                self.big = None;
                self.core.line_to(n);
            }
            Some(Hit::Icons) => (self.way, self.top) = (Way::Icons, 0),
            Some(Hit::List) => (self.way, self.top) = (Way::List, 0),
            Some(Hit::Clock) => {
                self.clock = !self.clock;
                if self.core.state().place == Where::Past {
                    self.clock = false;
                    self.act("now");
                }
                self.lay();
            }
            Some(Hit::Switch) => self.switch(),
            Some(Hit::Row(i)) => self.row(i),
            Some(Hit::Thing(i)) => {
                let Some(i) = self.settle(i) else { return };
                let marked = self.core.item(i).is_some_and(|t| t.marked);
                if clicks >= 2 && !ctrl && !shift {
                    return self.open(i);
                }
                if shift {
                    return self.choose_from_anchor(i);
                }
                self.anchor = i;
                if ctrl {
                    self.core.mark(i, !marked);
                    self.core.cursor(i);
                    return;
                }
                if !marked {
                    self.choose_only(i);
                }
                self.grab = Some(Grab::Things { from: self.at, moved: false, alone: marked.then_some(i) });
            }
            Some(Hit::Group(g)) => {
                self.core.cursor(g);
                if clicks >= 2 {
                    if let Some((name, ..)) = self.core.group(g) {
                        self.go_group(&name);
                    }
                }
            }
            Some(Hit::Moment(i)) => {
                self.core.cursor(i);
                if clicks >= 2 {
                    self.go_moment(i + 1);
                }
            }
            Some(Hit::Column(i)) => {
                let order = self.core.state().order;
                let line = match i {
                    0 => "a-z",
                    2 => if order == 0 { "oldest" } else { "newest" },
                    _ => if order == 2 { "smallest" } else { "biggest" },
                };
                self.act(line);
            }
            Some(Hit::Slider) => {
                self.grab = Some(Grab::Slider);
                self.slide = Some(Slider::new(&self.plan, self.core.state().moments).at(self.at.0));
            }
            Some(Hit::Open) => {
                let marks = self.core.marks();
                self.deed(&marks, &Deed::Open);
            }
            Some(Hit::Away) => {
                let marks = self.core.marks();
                self.deed(&marks, &Deed::Away);
            }
            Some(Hit::Restore) => {
                let marks = self.core.marks();
                self.deed(&marks, &Deed::Restore);
            }
            Some(Hit::Close) => self.close_leaf(),
            Some(Hit::Edit) => self.core.press(0, 1, 0),
            Some(Hit::Page) => {
                self.grab = Some(Grab::Page);
                if self.core.state().editing {
                    if let Some(at) = self.page_place(self.at.0, self.at.1) {
                        self.core.page_go(at);
                    }
                }
            }
            Some(Hit::Blank) if !self.core.state().page && self.big.is_none() => {
                if !ctrl && !shift {
                    self.core.unmark();
                }
                if matches!(self.core.state().look, Look::Home | Look::Things) {
                    self.grab = Some(Grab::Band { from: self.at });
                }
            }
            _ => {}
        }
    }

    fn moved(&mut self, held: u8) {
        match self.grab {
            Some(Grab::Things { from, moved, alone }) => {
                let far = (self.at.0 - from.0).abs().max((self.at.1 - from.1).abs()) > self.by(6);
                self.grab = Some(Grab::Things { from, moved: moved || far, alone });
                self.drop = hit(&self.hits, self.at.0, self.at.1).filter(|&h| (moved || far) && self.may_drop(Some(h)));
            }
            Some(Grab::Band { from }) => {
                let s = self.core.state();
                let under: Vec<usize> = self.grid(&s).under(band(from, self.at), self.top).collect();
                if held & (HELD_CTRL | HELD_SHIFT) == 0 {
                    self.core.unmark();
                }
                under.into_iter().for_each(|i| self.core.mark(i, true));
            }
            Some(Grab::Slider) => self.slide = Some(Slider::new(&self.plan, self.core.state().moments).at(self.at.0)),
            Some(Grab::Page) | None => {}
        }
    }

    fn up(&mut self) {
        match self.grab.take() {
            Some(Grab::Things { moved: true, .. }) => {
                let target = self.drop.take();
                self.let_go(target);
            }
            Some(Grab::Things { alone: Some(i), .. }) => self.choose_only(i),
            Some(Grab::Slider) => {
                if let Some(n) = self.slide.take() {
                    self.go_moment(n);
                }
            }
            _ => {}
        }
        self.drop = None;
    }

    fn point(&mut self, how: Touch, button: u8, held: u8, clicks: u8, at: (i32, i32)) -> Result<bool, Error> {
        let dirty = self.touch(how, button, held, clicks, at);
        let h = if how == Touch::Out { None } else { hit(&self.hits, at.0, at.1) };
        let shape = match h {
            _ if matches!(self.grab, Some(Grab::Things { moved: true, .. })) => Shape::Move,
            Some(Hit::Field(_)) => Shape::Text,
            Some(Hit::Page) if self.core.state().editing => Shape::Text,
            Some(Hit::Blank | Hit::Page) | None => Shape::Arrow,
            Some(Hit::Thing(_) | Hit::Group(_) | Hit::Moment(_)) => Shape::Arrow,
            _ => Shape::Hand,
        };
        self.pane.set_shape(shape)?;
        Ok(dirty)
    }

    fn touch(&mut self, how: Touch, button: u8, held: u8, clicks: u8, at: (i32, i32)) -> bool {
        self.at = at;
        let h = if how == Touch::Out { None } else { hit(&self.hits, at.0, at.1) };
        let over = h.filter(|h| !matches!(h, Hit::Field(_) | Hit::Blank | Hit::Page));
        let mut dirty = core::mem::replace(&mut self.over, over) != over;
        if let (Some((m, _)), Some(Hit::Menu(i))) = (&mut self.menu, h) {
            dirty |= core::mem::replace(&mut m.chosen, i) != i;
        }
        match how {
            Touch::Move if self.grab.is_some() => self.moved(held),
            Touch::Down if self.menu.is_some() => match h {
                Some(Hit::Menu(i)) => self.pick(i),
                _ => self.menu = None,
            },
            Touch::Down if button == 1 => self.down(h, held, clicks),
            Touch::Down if button == 2 && !self.keyboard => {
                let mut h = h;
                if let Some(Hit::Thing(i)) = h {
                    let Some(i) = self.settle(i) else { return true };
                    if !self.core.item(i).is_some_and(|t| t.marked) {
                        self.choose_only(i);
                    }
                    h = Some(Hit::Thing(i));
                }
                self.menu_for(h);
            }
            Touch::Up if button == 1 => self.up(),
            _ => return dirty,
        }
        true
    }

    fn roll(&mut self, y: i32) {
        let s = self.core.state();
        if self.keyboard && self.big.is_none() {
            for _ in 0..(y.abs() / 40).clamp(1, 5) {
                self.core.press(0, if y < 0 { 5 } else { 6 }, 0);
            }
            return;
        }
        if s.page {
            let tall = letter(&self.writer, self.pane.scale()).2;
            return self.core.page_roll(if y.abs() < tall { y.signum() } else { y / tall });
        }
        if self.plan.side.holds(self.at.0, self.at.1) {
            let lowest = (self.side.len() as i32 * self.by(32) + self.by(20) - self.plan.side.h).max(0);
            self.side_top = (self.side_top + y).clamp(0, lowest);
        } else {
            self.top = (self.top + y).clamp(0, self.grid(&s).lowest());
        }
    }

    fn step(&mut self, sym: u16, shift: bool) {
        let s = self.core.state();
        let grid = self.grid(&s);
        let page = (grid.area.h / grid.cell.1 - 1).max(1);
        let from = if self.core.marks().is_empty() && matches!(s.look, Look::Home | Look::Things) && s.cursor == 0 && !shift { usize::MAX } else { s.cursor };
        let to = match sym {
            _ if s.count == 0 => return,
            _ if from == usize::MAX && !matches!(sym, 10 | 12) => 0,
            5 => grid.step(s.cursor, 0, -1),
            6 => grid.step(s.cursor, 0, 1),
            7 => grid.step(s.cursor, -1, 0),
            8 => grid.step(s.cursor, 1, 0),
            9 => 0,
            10 => s.count - 1,
            11 => grid.step(s.cursor, 0, -page.min((s.cursor / grid.across) as i32)),
            _ => grid.step(s.cursor, 0, page),
        };
        self.arrows = true;
        self.core.cursor(to);
        if matches!(s.look, Look::Home | Look::Things) {
            if shift {
                self.choose_from_anchor(to);
            } else {
                self.anchor = to;
                self.choose_only(to);
            }
        }
        self.top = grid.follow(to, self.top);
    }

    fn key(&mut self, k: &Key) {
        if k.how == How::Up {
            return;
        }
        let (ctrl, shift) = (k.held & HELD_CTRL != 0, k.held & HELD_SHIFT != 0);
        let letter = char::from_u32(k.letter).filter(|c| *c != '\0');
        if k.sym == F4 {
            return self.switch();
        }
        if self.big.is_some() {
            if matches!(k.sym, 1 | 2 | 4) {
                self.big = None;
            }
            return;
        }
        if let Some((m, _)) = &mut self.menu {
            let n = m.choices.len();
            match k.sym {
                4 => self.menu = None,
                5 => m.chosen = (m.chosen + n - 1) % n,
                6 | 3 => m.chosen = (m.chosen + 1) % n,
                1 => {
                    let i = m.chosen;
                    self.pick(i);
                }
                _ => {}
            }
            return;
        }
        let s = self.core.state();
        if k.sym == 1 && self.words.ends_with('…') && !s.line.is_empty() {
            self.words = s.line.clone();
        }
        let press = |w: &mut Self| {
            w.core.press(k.letter, k.sym, k.held & (HELD_CTRL | HELD_SHIFT | HELD_ALT));
            w.after();
        };
        if self.keyboard || s.page || s.waiting {
            return press(self);
        }
        if s.line.is_empty() {
            let things = matches!(s.look, Look::Home | Look::Things);
            match (k.sym, letter) {
                (5 | 6 | 9..=12, _) => return self.step(k.sym, shift),
                (7, _) if k.held & HELD_ALT != 0 => return self.act("back"),
                (7 | 8, _) => return self.step(k.sym, shift),
                (1, _) if things => {
                    let marks = self.core.marks();
                    match marks[..] {
                        [i] => return self.open(i),
                        [] if s.count > 0 => return self.open(s.cursor),
                        _ => {}
                    }
                }
                (1, _) if s.look == Look::Groups => {
                    if let Some((name, ..)) = self.core.group(s.cursor) {
                        self.go_group(&name);
                    }
                    return;
                }
                (2, _) => return self.act("back"),
                (14, _) if things && s.place == Where::Now => {
                    let marks = self.core.marks();
                    return self.deed(&marks, &Deed::Away);
                }
                (F2, _) if things && s.place == Where::Now => {
                    if let [i] = self.core.marks()[..] {
                        self.type_words(&format!("{} as ", i + 1));
                    }
                    return;
                }
                (0, Some('a')) if ctrl && things => {
                    (0..s.count).for_each(|i| self.core.mark(i, true));
                    return;
                }
                _ => {}
            }
        } else if s.live && matches!(k.sym, 5 | 6) {
            if self.settle(0).is_some() {
                self.step(9, false);
            }
            return;
        }
        press(self);
    }

    fn hear(&mut self, t: Tell) -> Result<(bool, bool), String> {
        let mut dirty = true;
        match t {
            Tell::Size { .. } | Tell::Missed => self.lay(),
            Tell::Key(k) => self.key(&k),
            Tell::Point { how, button, held, clicks, x, y } => dirty = self.point(how, button, held, clicks, (x as i32, y as i32)).map_err(told)?,
            Tell::Roll { y, .. } if y != 0 => self.roll(y as i32),
            Tell::Front(true) => {
                let s = self.core.state();
                if !s.page && !s.waiting && s.line.is_empty() && self.core.marks().is_empty() {
                    self.core.refresh();
                }
            }
            Tell::Close | Tell::Ended(_) => {
                while self.core.state().page {
                    let was = self.core.state();
                    self.core.press(0, 4, 0);
                    if self.core.state().page && was.editing == self.core.state().editing {
                        aphelion::println!("the page could not be kept");
                        return Ok((true, true));
                    }
                }
                return Ok((false, false));
            }
            _ => dirty = false,
        }
        Ok((true, dirty))
    }

    fn keep(&mut self) -> Result<(), String> {
        let mut dirty = true;
        loop {
            let (news, words, shown) = with(|o| {
                o.hear_shell();
                let words = o.look_after();
                let bars = core::mem::take(&mut o.bars) && self.keyboard;
                (core::mem::take(&mut o.news) | bars, words, core::mem::take(&mut o.shown))
            });
            dirty |= news || words.is_some() || !shown.is_empty();
            if let Some(w) = words {
                self.core.heard(&w.text, w.bad, w.made);
                self.after();
            }
            shown.iter().for_each(|s| self.open_place(s));
            while let Some(t) = self.pane.try_next().map_err(told)? {
                let (stay, changed) = self.hear(t)?;
                if !stay {
                    return Ok(());
                }
                dirty |= changed;
            }
            if self.core.state().leave {
                return Ok(());
            }
            dirty |= self.pics.arrived();
            if core::mem::take(&mut dirty) {
                self.draw().map_err(told)?;
                if self.pane.has_news() {
                    continue;
                }
            }
            let busy = with(|o| self.keyboard && o.busy() || o.has_words());
            wait(&[self.pane.handle(), Some(&self.pics.ear.0)], if busy { SOON } else { TURN });
        }
    }
}

fn band(a: (i32, i32), b: (i32, i32)) -> Area {
    Area::new(a.0.min(b.0), a.1.min(b.1), (a.0 - b.0).abs().max(1), (a.1 - b.1).abs().max(1))
}

pub fn run(disk: Option<Folder>, apps: Folder, panes: &Panes) -> Result<(), String> {
    let mut pane = panes.open("Desk", SIZE.0, SIZE.1).map_err(told)?;
    pane.set_limits(LEAST, (0, 0)).map_err(told)?;
    let writer = pane.writer().ok_or("there are no letters")?;
    let core = Core::open(disk, apps, 100, 30).ok_or("the Desk could not open")?;
    let plan = Plan::new(pane.size(), pane.scale(), false, true);
    let mut w = Window {
        pane,
        writer,
        core,
        pics: Pics::new().map_err(told)?,
        keyboard: false,
        term: Term::new(2, 2),
        cell: (0.0, 1.0, 1),
        left: (0, 0),
        plan,
        hits: Hits::new(),
        way: Way::Icons,
        top: 0,
        side_top: 0,
        side: Vec::new(),
        clock: false,
        over: None,
        at: (0, 0),
        menu: None,
        grab: None,
        drop: None,
        anchor: 0,
        slide: None,
        words: String::new(),
        big: None,
        was: (Look::Home, Where::Now, 0, None, 0, 0),
        said: String::new(),
        read: false,
        title: String::new(),
        arrows: false,
    };
    w.lay();
    w.after();
    aphelion::println!("is here with {} things", w.core.state().things);
    w.keep()
}
