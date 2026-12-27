#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::sync::Arc;
use alloc::vec::Vec;
use aphelion::comet::Comet;
use aphelion::file::Folder;
use aphelion::io::{Stream, pipe, write_out};
use aphelion::pane::Pane;
use aphelion::pane::canvas::paint::{paint, solid};
use aphelion::pane::canvas::path::round;
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::talk::{HELD_ALT, HELD_CTRL, HELD_SHIFT, How, Key, Shape, Tell, Touch};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::sync::Mutex;
use aphelion::{Error, Ready, Start, Watch, thread, time, wait_any};
use comet::http::{Address, Way, plain_name};
use core::time::Duration;
use fetch::{Caller, find, take};
use halo::flow::{Back, Flow, Ink, lay, letters};
use halo::html::{self, Page};
use halo::line::{Go, Line};
use halo::mind::{about, address};
use seal::Trust;

const MOST: usize = 12 << 20;
const BAR: i32 = 52;
const WIDEST: i32 = 780;
const NOTHING: &str = "this program was not given a way out of this computer";

const PAPER: u32 = 0x12151F;
const TOP: u32 = 0x1A1F2E;
const FIELD: u32 = 0x0E111A;
const INK: u32 = 0xDCE2EF;
const HEAD: u32 = 0xFFFFFF;
const SOFT: u32 = 0x98A1B8;
const LINK: u32 = 0x7FB2FF;
const BAD: u32 = 0xFF8F98;

aphelion::main!(run);

#[derive(Clone, Debug, PartialEq)]
enum Spot {
    Web(Address),
    File(String),
}

impl Spot {
    fn read(text: &str) -> Result<Spot, String> {
        if text.starts_with("disk:") || text.starts_with("apps:") {
            return Ok(Spot::File(text.into()));
        }
        match address(text) {
            Some(at) => Ok(Spot::Web(at)),
            None => Ok(Spot::Web(Address::read(&about(text))?)),
        }
    }

    fn words(&self) -> String {
        match self {
            Spot::File(place) => place.rsplit(['/', ':']).next().unwrap_or(place).into(),
            Spot::Web(at) => {
                let port = at.port.filter(|&p| p != if at.way == Way::Open { 80 } else { 443 }).map_or(String::new(), |p| format!(":{p}"));
                format!("{}{}{port}{}", if at.way == Way::Open { "http://" } else { "" }, at.host, if at.path == "/" { "" } else { &at.path })
            }
        }
    }
}

struct Loaded {
    spot: Spot,
    page: Page,
    note: Option<String>,
}

struct Means {
    comet: Option<Comet>,
    disk: Option<Folder>,
    more: Vec<u8>,
    news: Mutex<String>,
    done: Mutex<Option<(u32, Result<Loaded, String>)>>,
    bell: Stream,
}

fn load(way: &Means, spot: Spot, say: &dyn Fn(&str)) -> Result<Loaded, String> {
    let at = match &spot {
        Spot::File(place) => {
            let path = place.split_once(':').map_or(place.as_str(), |p| p.1);
            let file = way.disk.as_ref().ok_or("there is no disk to read from")?.read(path).map_err(|e| format!("{path}: {e}"))?;
            if file.about().map_err(|e| e.to_string())?.size > MOST as u64 {
                return Err("that is too long to read here".into());
            }
            let bytes = file.read_all().map_err(|e| format!("{path}: {e}"))?;
            return Ok(Loaded { page: understand(&bytes, &spot.words())?, spot, note: None });
        }
        Spot::Web(at) => at.clone(),
    };
    let today = time::wall().map_or(0, |t| t.as_secs());
    let trust = Trust::new(today, &way.more).map_err(|_| "that is no certificate I can read")?;
    let mut caller = Caller { comet: way.comet.as_ref().ok_or(NOTHING)?, trust, in_the_open: None, say };
    let (at, mut voice, head, first) = find(&mut caller, at)?;
    let mut bytes = Vec::new();
    take(&mut voice, &head, first, |part, _| {
        bytes.extend_from_slice(part);
        say(&format!("reading {}, {} KiB", at.host, bytes.len() >> 10));
        if bytes.len() > MOST { Err("that is too long to read here".into()) } else { Ok(()) }
    })?;
    voice.finish();
    let note = (at.way == Way::Open).then(|| "not private: this place has no https, so others on the way could read or change the page".into());
    let page = understand(&bytes, &plain_name(&at.name())).map_err(|e| format!("{}: {e}", at.host))?;
    Ok(Loaded { spot: Spot::Web(at), page, note })
}

fn understand(bytes: &[u8], name: &str) -> Result<Page, String> {
    if bytes.iter().take(4096).any(|&b| b == 0) {
        return Err("this is nothing to read; `bring` on the Desk can keep it".into());
    }
    let text = html::letters(bytes);
    let mut page = if html::looks_like(&text) { html::read(&text) } else { html::from_text(name, &text) };
    if page.title.is_empty() {
        page.title = name.into();
    }
    if page.blocks.is_empty() {
        return Err("there is nothing to read on that page; it may need a full browser".into());
    }
    Ok(page)
}

/// Where a link leads, seen from a page.
enum Leads {
    Inside(String),
    Out(Spot, Option<String>),
    Nowhere(String),
}

fn follow(from: &Spot, to: &str) -> Leads {
    let (path, name) = to.split_once('#').map_or((to, None), |(p, n)| (p, Some(n.to_string())));
    if path.is_empty() {
        return Leads::Inside(name.unwrap_or_default());
    }
    let scheme = path.split_once(':').map(|s| s.0).filter(|s| !s.contains(['/', '?']));
    let result = match (scheme, from) {
        (Some("http" | "https" | "HTTP" | "HTTPS"), _) => Address::read(path).map(Spot::Web),
        (Some(other), _) => return Leads::Nowhere(format!("I cannot open links that start with {other}:")),
        (None, Spot::Web(at)) => at.follow(path).map(Spot::Web),
        (None, Spot::File(place)) => Ok(Spot::File(format!("{}{path}", &place[..place.rfind(['/', ':']).map_or(0, |i| i + 1)]))),
    };
    match result {
        Ok(spot) => Leads::Out(spot, name),
        Err(why) => Leads::Nowhere(why.into()),
    }
}

struct Visit {
    pane: Pane,
    writer: Writer<'static>,
    way: Arc<Means>,
    ear: Stream,
    now: Option<Loaded>,
    flow: Flow,
    top: i32,
    to: i32,
    past: Vec<(Spot, i32)>,
    line: Line,
    typing: bool,
    turn: u32,
    loading: Option<(Spot, Option<String>, i32)>,
    said: (bool, String),
    over: Option<u16>,
    at: (i32, i32),
    marked: Option<u16>,
    thumb: Option<i32>,
}

impl Visit {
    fn body(&self) -> Area {
        let (w, h) = self.pane.size();
        let bar = self.pane.by(BAR);
        Area::new(0, bar, w, (h - bar).max(0))
    }

    fn text_area(&self) -> Area {
        let b = self.body();
        let edge = self.pane.by(24);
        let wide = (b.w - 2 * edge).min(self.pane.by(WIDEST)).max(40);
        Area::new((b.w - wide) / 2, b.y, wide, b.h)
    }

    fn back_area(&self) -> Area {
        let side = self.pane.by(36);
        Area::new(self.pane.by(10), (self.pane.by(BAR) - side) / 2, side, side)
    }

    fn field(&self) -> Area {
        let b = self.back_area();
        let x = b.right() + self.pane.by(8);
        Area::new(x, b.y, self.pane.size().0 - x - self.pane.by(12), b.h)
    }

    fn lowest(&self) -> i32 {
        (self.flow.tall + self.pane.by(64) - self.body().h).max(0)
    }

    fn lay(&mut self) {
        let part = if self.flow.tall > 0 { self.top as f32 / self.flow.tall as f32 } else { 0.0 };
        if let Some(l) = &self.now {
            self.flow = lay(&l.page, &self.writer, self.text_area().w, self.pane.scale());
        }
        self.top = ((part * self.flow.tall as f32) as i32).clamp(0, self.lowest());
        self.to = self.top;
    }

    fn go(&mut self, spot: Spot, name: Option<String>, top: i32) -> Result<(), String> {
        self.turn += 1;
        let (way, turn) = (self.way.clone(), self.turn);
        self.said = (false, format!("asking for {}", spot.words()));
        self.line.set(&spot.words());
        self.typing = false;
        self.loading = Some((spot.clone(), name, top));
        thread::spawn(move || {
            let say = |text: &str| {
                *way.news.lock() = text.into();
                let _ = way.bell.try_write(b".");
            };
            let result = load(&way, spot, &say);
            *way.done.lock() = Some((turn, result));
            let _ = way.bell.try_write(b"!");
        })
        .map(drop)
        .map_err(|e| e.to_string())
    }

    fn back(&mut self) -> Result<(), String> {
        let Some((spot, top)) = self.past.pop() else { return Ok(()) };
        self.now = None;
        self.go(spot, None, top)
    }

    fn arrived(&mut self) -> Result<bool, String> {
        let mut bells = [0u8; 256];
        while let Ok(1..) = self.ear.try_read(&mut bells) {}
        let news = core::mem::take(&mut *self.way.news.lock());
        if !news.is_empty() && self.loading.is_some() {
            self.said = (false, news);
        }
        let done = self.way.done.lock().take();
        let Some((_, result)) = done.filter(|d| d.0 == self.turn) else { return Ok(true) };
        let (asked, name, top) = self.loading.take().unwrap_or((Spot::File(String::new()), None, 0));
        match result {
            Ok(l) => {
                if let Some(was) = self.now.take() {
                    self.past.push((was.spot, self.top));
                }
                self.pane.set_title(&l.page.title).map_err(|e| e.to_string())?;
                self.line.set(&l.spot.words());
                self.said = (false, l.note.clone().unwrap_or_default());
                aphelion::println!("visit: {} is here, {} blocks and {} links", l.spot.words(), l.page.blocks.len(), l.page.links.len());
                self.now = Some(l);
                self.marked = None;
                self.flow = Flow::default();
                self.lay();
                self.top = name.and_then(|n| self.flow.names.get(&n).copied()).unwrap_or(top).clamp(0, self.lowest());
                self.to = self.top;
            }
            Err(why) => {
                aphelion::println!("visit: {}: {why}", asked.words());
                self.said = (true, why);
            }
        }
        Ok(true)
    }

    fn link_at(&self, x: i32, y: i32) -> Option<u16> {
        let a = self.text_area();
        if y < a.y {
            return None;
        }
        let y = y - a.y - self.pane.by(20) + self.top;
        let row = self.flow.rows.iter().find(|r| (r.y..r.y + r.h).contains(&y))?;
        row.pieces.iter().find_map(|p| match p.ink {
            Ink::Link(n) if (p.x..p.x + p.wide).contains(&((x - a.x) as f32)) => Some(n),
            _ => None,
        })
    }

    fn open_link(&mut self, n: u16) -> Result<(), String> {
        let Some(l) = &self.now else { return Ok(()) };
        let Some(to) = l.page.links.get(n as usize) else { return Ok(()) };
        match follow(&l.spot, to) {
            Leads::Inside(name) => {
                self.to = self.flow.names.get(&name).copied().unwrap_or(0).clamp(0, self.lowest());
                Ok(())
            }
            Leads::Out(spot, name) => self.go(spot, name, 0),
            Leads::Nowhere(why) => {
                self.said = (true, why);
                Ok(())
            }
        }
    }

    /// Steps to the next link that can be seen, for people without a mouse.
    fn mark(&mut self, back: bool) {
        let seen = self.top..self.top + self.body().h - self.pane.by(40);
        let mut all: Vec<(i32, u16)> = Vec::new();
        for r in &self.flow.rows {
            for p in &r.pieces {
                if let Ink::Link(n) = p.ink {
                    if all.last().is_none_or(|l| l.1 != n) {
                        all.push((r.y, n));
                    }
                }
            }
        }
        if back {
            all.reverse();
        }
        let from = self.marked.and_then(|m| all.iter().position(|l| l.1 == m && seen.contains(&l.0))).map(|i| i + 1);
        let next = match from {
            Some(i) => all.get(i),
            None => all.iter().find(|l| seen.contains(&l.0)).or(all.first()),
        };
        if let Some(&(y, n)) = next {
            self.marked = Some(n);
            if !seen.contains(&y) {
                self.to = (y - self.body().h / 3).clamp(0, self.lowest());
            }
        }
    }

    fn draw(&mut self) -> Result<(), String> {
        let (body, text, back, field) = (self.body(), self.text_area(), self.back_area(), self.field());
        let whole = self.pane.area();
        let scale = self.pane.scale() as i32;
        let by = |v: i32| (v * scale + 50) / 100;
        let (flow, top, over, marked, line, typing, said) = (&self.flow, self.top, self.over, self.marked, &self.line, self.typing, &self.said);
        let (loading, past, lowest) = (self.loading.is_some(), !self.past.is_empty(), self.lowest());
        let writer = &mut self.writer;
        let paint_all = |on: &mut Canvas<'_>| {
            on.put(whole, solid(PAPER));
            let mut page = on.within(body);
            let shift = body.y + by(20) - top;
            for r in &flow.rows {
                let y = r.y + shift;
                if y + r.h < body.y || y > body.bottom() {
                    continue;
                }
                match r.back {
                    Back::Code => page.fill(Area::new(text.x, y, text.w, r.h), paint(0xFFFFFF, 12)),
                    Back::Quote => page.fill(Area::new(text.x, y, by(3), r.h), solid(0x9B83FF)),
                    Back::Rule => page.fill(Area::new(text.x, y + r.h / 2, text.w, 1), paint(0xFFFFFF, 50)),
                    Back::Clear => {}
                }
                for p in &r.pieces {
                    let (x, base) = (text.x as f32 + p.x, r.base + shift);
                    let c = match p.ink {
                        Ink::Text => INK,
                        Ink::Soft => SOFT,
                        Ink::Head => HEAD,
                        Ink::Link(_) => LINK,
                    };
                    if let Ink::Link(n) = p.ink {
                        let a = Area::new(round(x), base + by(3), round(p.wide), by(1).max(1));
                        if marked == Some(n) {
                            page.round(Area::new(a.x - by(3), y, a.w + by(6), r.h), Corners::all(by(5) as f32), paint(LINK, 60));
                        }
                        page.fill(a, paint(LINK, if over == Some(n) || marked == Some(n) { 255 } else { 90 }));
                    }
                    writer.write(&mut page, x, base, p.face, p.size, &p.text, solid(c));
                }
            }
            if lowest > 0 {
                let long = (body.h as i64 * body.h as i64 / (lowest + body.h) as i64).max(by(30) as i64) as i32;
                let y = body.y + ((body.h - long) as i64 * top as i64 / lowest as i64) as i32;
                on.round(Area::new(whole.w - by(9), y + by(2), by(5), long - by(4)), Corners::all(by(3) as f32), paint(0xFFFFFF, 70));
            }
            on.put(Area::new(0, 0, whole.w, body.y), solid(TOP));
            on.put(Area::new(0, body.y - 1, whole.w, 1), paint(0xFFFFFF, 24));
            on.round(back, Corners::all(by(9) as f32), paint(0xFFFFFF, if past { 26 } else { 10 }));
            let ink = solid(if past { HEAD } else { 0x5A6278 });
            let size = by(18) as f32;
            let wide = writer.wide(Face::Strong, size, "←");
            writer.write(on, back.x as f32 + (back.w as f32 - wide) / 2.0, back.y + round(back.h as f32 * 0.67), Face::Strong, size, "←", ink);
            on.round(field, Corners::all(by(9) as f32), solid(FIELD));
            on.ring(field, Corners::all(by(9) as f32), by(1).max(1) as f32, paint(if typing { LINK } else { 0xFFFFFF }, if typing { 200 } else { 30 }));
            let size = by(15) as f32;
            let (x, room) = (field.x + by(12), field.w - by(24));
            let base = field.y + round((field.h as f32 + writer.letters().capital(Face::Plain, size)) / 2.0);
            let head = round(writer.wide(Face::Plain, size, &line.text[..line.at]));
            let shift = if typing { (head - room).max(0) } else { 0 };
            let mut part = on.within(Area::new(x, field.y, room, field.h));
            writer.write(&mut part, (x - shift) as f32, base, Face::Plain, size, &line.text, solid(if typing { HEAD } else { SOFT }));
            if typing {
                part.put(Area::new((x + head - shift).min(x + room - 2), field.y + by(8), by(2).max(1), field.h - by(16)), solid(LINK));
            }
            if !said.1.is_empty() {
                let size = by(13) as f32;
                let text = writer.cut(Face::Plain, size, &said.1, (whole.w - by(48)) as f32);
                let a = Area::new(by(10), whole.h - by(38), round(writer.wide(Face::Plain, size, &text)) + by(24), by(28));
                on.round(a, Corners::all(by(8) as f32), paint(TOP, 245));
                on.ring(a, Corners::all(by(8) as f32), 1.0, paint(if said.0 { BAD } else if loading { LINK } else { 0xFFFFFF }, if said.0 || loading { 170 } else { 50 }));
                writer.write(on, (a.x + by(12)) as f32, a.y + by(19), Face::Plain, size, &text, solid(if said.0 { BAD } else { INK }));
            }
        };
        self.pane.draw_all(paint_all).map_err(|e| e.to_string())
    }

    fn enter(&mut self) -> Result<(), String> {
        let text = self.line.text.trim().to_string();
        if text.is_empty() {
            return Ok(());
        }
        match Spot::read(&text) {
            Ok(spot) => self.go(spot, None, 0),
            Err(why) => {
                self.said = (true, why);
                Ok(())
            }
        }
    }

    fn key(&mut self, k: &Key) -> Result<bool, String> {
        if k.how == How::Up {
            return Ok(false);
        }
        let ctrl = k.held & HELD_CTRL != 0;
        let letter = char::from_u32(k.letter).filter(|c| *c != '\0');
        if ctrl && letter == Some('l') {
            self.typing = true;
            self.line.set("");
            return Ok(true);
        }
        if ctrl && letter == Some('r') {
            if let Some(l) = self.now.take() {
                let top = self.top;
                self.go(l.spot, None, top)?;
            }
            return Ok(true);
        }
        if k.held & HELD_ALT != 0 && k.sym == 7 {
            self.back()?;
            return Ok(true);
        }
        if self.typing {
            return Ok(match k.sym {
                1 => {
                    self.enter()?;
                    true
                }
                4 => {
                    self.typing = false;
                    if let Some(l) = &self.now {
                        self.line.set(&l.spot.words());
                    }
                    true
                }
                2 if ctrl => self.line.back_word(),
                2 => self.line.back(),
                14 => self.line.delete(),
                7 => self.line.go(Go::Left),
                8 => self.line.go(Go::Right),
                9 => self.line.go(Go::Start),
                10 => self.line.go(Go::End),
                0 if !ctrl => letter.is_some_and(|c| self.line.put(c)),
                _ => false,
            });
        }
        let page = self.body().h - self.pane.by(70);
        let step = self.pane.by(64);
        let to = match (k.sym, letter) {
            (5, _) => self.to - step,
            (6, _) => self.to + step,
            (9, _) => 0,
            (10, _) => i32::MAX,
            (11, _) => self.to - page,
            (12, _) | (0, Some(' ')) => self.to + page,
            (3, _) => {
                self.mark(k.held & HELD_SHIFT != 0);
                return Ok(true);
            }
            (1, _) => {
                if let Some(n) = self.marked {
                    self.open_link(n)?;
                }
                return Ok(true);
            }
            (2, _) => {
                self.back()?;
                return Ok(true);
            }
            _ => return Ok(false),
        };
        self.to = to.clamp(0, self.lowest());
        Ok(true)
    }

    fn drag_thumb(&mut self, y: i32) {
        let b = self.body();
        self.top = ((y - b.y) as i64 * self.lowest() as i64 / b.h.max(1) as i64).clamp(0, self.lowest() as i64) as i32;
        self.to = self.top;
    }

    fn hear(&mut self, t: Tell) -> Result<(bool, bool), String> {
        let mut dirty = true;
        match t {
            Tell::Size { .. } => self.lay(),
            Tell::Key(k) => dirty = self.key(&k)?,
            Tell::Point { how, button, x, y, .. } => {
                let (x, y) = (x as i32, y as i32);
                self.at = (x, y);
                if let (Touch::Move, Some(_)) = (how, self.thumb) {
                    self.drag_thumb(y);
                    return Ok((true, true));
                }
                let over = if how == Touch::Out { None } else { self.link_at(x, y) };
                dirty = over != self.over;
                self.over = over;
                let shape = if self.field().holds(x, y) { Shape::Text } else if over.is_some() || self.back_area().holds(x, y) { Shape::Hand } else { Shape::Arrow };
                self.pane.set_shape(shape).map_err(|e| e.to_string())?;
                if how == Touch::Up {
                    self.thumb = None;
                }
                if how == Touch::Down && button == 1 {
                    dirty = true;
                    let typing = self.field().holds(x, y);
                    let typed = core::mem::replace(&mut self.typing, typing);
                    if self.typing {
                        let from = self.field().x + self.pane.by(12);
                        self.line.at = if typed { self.writer.place(Face::Plain, self.pane.by(15) as f32, &self.line.text, (x - from) as f32) } else { self.line.text.len() };
                    } else if self.back_area().holds(x, y) {
                        self.back()?;
                    } else if x > self.pane.size().0 - self.pane.by(14) && y > self.body().y {
                        self.thumb = Some(y);
                        self.drag_thumb(y);
                    } else if let Some(n) = over {
                        self.open_link(n)?;
                    }
                }
            }
            Tell::Roll { y, .. } => {
                let top = (self.top + y as i32).clamp(0, self.lowest());
                dirty = top != self.top;
                (self.top, self.to) = (top, top);
                self.over = self.link_at(self.at.0, self.at.1);
            }
            Tell::Tick { .. } => {
                let left = self.to - self.top;
                self.top += if left.abs() < 4 { left } else { left / 3 + left.signum() };
            }
            Tell::Close | Tell::Ended(_) => return Ok((false, false)),
            _ => dirty = false,
        }
        Ok((true, dirty))
    }
}

fn on_letters(way: Means, keys: Stream, screen: (u16, u16), first: Spot) -> Result<(), String> {
    let out = |text: &str| write_out(text.as_bytes()).map_err(|e| e.to_string());
    let (mut spot, mut past) = (first, Vec::new());
    loop {
        let say = |text: &str| {
            let _ = write_out(format!("\r\x1b[K\x1b[2m{text}\x1b[0m").as_bytes());
        };
        let loaded = load(&way, spot.clone(), &say);
        out("\r\x1b[K")?;
        let links = match loaded {
            Ok(l) => {
                out(&format!("\n\x1b[1m{}\x1b[0m\n\x1b[2m{}\x1b[0m\n\n", l.page.title, l.spot.words()))?;
                for (head, row) in letters(&l.page, screen.0 as usize - 1) {
                    out(&if head { format!("\x1b[1m{row}\x1b[0m\n") } else { format!("{row}\n") })?;
                }
                if let Some(n) = l.note {
                    out(&format!("\n\x1b[2m{n}\x1b[0m\n"))?;
                }
                spot = l.spot;
                l.page.links
            }
            Err(why) => {
                out(&format!("\x1b[31m{why}\x1b[0m\n"))?;
                Vec::new()
            }
        };
        loop {
            out("\n\x1b[2ma number opens that link, `back` goes back, an address goes there, Enter leaves\x1b[0m\n○ ")?;
            let Some(line) = read_line(&keys)? else { return Ok(()) };
            let line = line.trim();
            let next = if line.is_empty() {
                return Ok(());
            } else if line == "back" {
                match past.pop() {
                    Some(s) => {
                        spot = s;
                        break;
                    }
                    None => Err("there is nothing to go back to".to_string()),
                }
            } else if let Some(to) = line.parse::<usize>().ok().and_then(|n| links.get(n.wrapping_sub(1))) {
                match follow(&spot, to) {
                    Leads::Out(s, _) => Ok(s),
                    Leads::Inside(_) => Err("that link stays on this page".into()),
                    Leads::Nowhere(why) => Err(why),
                }
            } else {
                Spot::read(line)
            };
            match next {
                Ok(s) => {
                    past.push(core::mem::replace(&mut spot, s));
                    break;
                }
                Err(why) => out(&format!("\x1b[31m{why}\x1b[0m\n"))?,
            }
        }
    }
}

fn read_line(keys: &Stream) -> Result<Option<String>, String> {
    let mut line = Line::default();
    let mut held = Vec::new();
    loop {
        let mut b = [0u8; 1];
        if keys.read(&mut b).map_err(|e| e.to_string())? == 0 {
            return Ok(None);
        }
        match b[0] {
            3 | 4 => return Ok(None),
            b'\r' | b'\n' => {
                let _ = write_out(b"\n");
                return Ok(Some(line.text));
            }
            0x7F | 8 => {
                if line.back() {
                    let _ = write_out(b"\x08 \x08");
                }
            }
            0..32 => {}
            b => {
                held.push(b);
                if let Ok(text) = core::str::from_utf8(&held) {
                    if text.chars().all(|c| line.put(c)) {
                        let _ = write_out(text.as_bytes());
                    }
                    held.clear();
                } else if held.len() >= 4 {
                    held.clear();
                }
            }
        }
    }
}

fn run(start: Start) -> Result<(), String> {
    let (wished, more) = match &start.args[1..] {
        [rest @ .., word, path] if word == "trusting" => (rest, start.work.as_ref().ok_or("there is no disk")?.read(path).and_then(|f| f.read_all()).map_err(|e| format!("{path}: {e}"))?),
        rest => (rest, Vec::new()),
    };
    let first = Spot::read(&if wished.is_empty() { "wikipedia.org".into() } else { wished.join(" ") })?;
    let trouble = |e: Error| e.to_string();
    let (ear, bell) = pipe(4096).map_err(trouble)?;
    let way = Means { comet: start.comet, disk: start.work, more, news: Mutex::new(String::new()), done: Mutex::new(None), bell };
    if let (Some(keys), Some(screen)) = (start.keys, start.screen) {
        return thread::spawn(move || on_letters(way, keys, screen, first)).map_err(trouble)?.join().map_err(trouble)?;
    }
    let mut pane = start.panes.ok_or("there is no screen for windows")?.open("Visit", 880, 620).map_err(trouble)?;
    pane.set_limits((360, 240), (0, 0)).map_err(trouble)?;
    let writer = pane.writer().ok_or("there are no letters")?;
    let mut v = Visit {
        pane,
        writer,
        way: Arc::new(way),
        ear,
        now: None,
        flow: Flow::default(),
        top: 0,
        to: 0,
        past: Vec::new(),
        line: Line::default(),
        typing: false,
        turn: 0,
        loading: None,
        said: (false, String::new()),
        over: None,
        at: (0, 0),
        marked: None,
        thumb: None,
    };
    v.go(first, None, 0)?;
    let mut dirty = true;
    loop {
        if v.top != v.to {
            v.pane.soon().map_err(trouble)?;
        }
        if dirty {
            v.draw()?;
        }
        let want = Ready::READABLE | Ready::HANGUP;
        let mut watch = Vec::from([Watch::new(&v.ear.0, Ready::READABLE)]);
        if let Some(h) = v.pane.handle() {
            watch.push(Watch::new(h, want));
        }
        let _ = wait_any(&mut watch, Some(if v.pane.has_news() { Duration::ZERO } else { Duration::from_secs(5) }));
        let heard = watch[0].got().has(Ready::READABLE);
        drop(watch);
        dirty = heard && v.arrived()?;
        while let Some(t) = v.pane.try_next().map_err(trouble)? {
            let (stays, more) = v.hear(t)?;
            if !stays {
                return Ok(());
            }
            dirty |= more;
        }
    }
}
