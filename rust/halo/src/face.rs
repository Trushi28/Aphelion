use crate::habits::{Doing, Habits, Voice};
use crate::line::Line;
use crate::panel::Knob;
use crate::mind::{Deed, HELP, Known, Net, Offer, SPACES, Sort, Thing};
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{paint, solid};
use canvas::path::round;
use canvas::shapes::Corners;
use canvas::{Area, Canvas, Face, Path, Writer};

pub const NIGHT: u32 = 0x0B0E1C;
pub const PANEL: u32 = 0x161B2B;
pub const INK: u32 = 0xE8ECF6;
pub const SOFT: u32 = 0xA3ACC4;
pub const FAINT: u32 = 0x7A839C;
pub const LIGHT: u32 = 0x6EA8FF;
pub const GLOW: u32 = 0xFF9E64;
pub const VIOLET: u32 = 0x9B83FF;
pub const STOP: u32 = 0xFF6B7A;
pub const MINT: u32 = 0x7ED9A7;
pub const EDGE: u32 = 0xFFFFFF;

pub const STRIP: i32 = 46;
pub const CARD: (i32, i32) = (680, 560);
pub const NOTE: (i32, i32) = (360, 74);
pub const MOST_TILES: usize = 15;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Hit {
    Field(usize),
    Offer(usize),
    Tile(usize),
    Halo,
    Overview,
    Space(u8),
    Window(u32),
    Speaker,
    Loud(u8),
    Net,
    Clock,
    Note(u32),
    Example(usize),
    /// Holds or goes on with a voice, and ends one.
    Hold(usize),
    End(usize),
    Playing,
    Music,
    Settings,
    Restart,
    Off,
    Nothing,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Mark {
    Files,
    Web,
    Help,
    Off,
    Letter(char),
    Song,
    Page,
    Picture,
    Film,
    Moon,
    Box,
    Data,
    Routine,
    Stars,
    Gear,
    Shell,
    Snake,
    Pac,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Tile {
    pub mark: Mark,
    pub label: String,
    pub deed: Deed,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Note {
    pub id: u32,
    pub text: String,
    pub bad: bool,
}

/// Everything the drawn faces show.
#[derive(Clone, Debug, Default)]
pub struct Scene {
    pub known: Known,
    pub line: Line,
    pub offers: Vec<Offer>,
    pub at: usize,
    pub tiles: Vec<Tile>,
    pub notes: Vec<Note>,
    pub voices: Vec<Voice>,
    pub bars: Vec<u8>,
    pub habits: Habits,
    /// A button that wants to be pressed twice, and was pressed once.
    pub sure: Option<Hit>,
    pub words: bool,
    pub over: Option<Hit>,
    /// The window that gets the keys.
    pub lit: Option<u32>,
}

pub fn mark_of(t: &Thing) -> Mark {
    match t.sort {
        Sort::Song => Mark::Song,
        Sort::Page => Mark::Page,
        Sort::Picture => Mark::Picture,
        Sort::Program if matches!(t.place.as_str(), "apps:snake" | "apps:snake.exe") => Mark::Snake,
        Sort::Program if matches!(t.place.as_str(), "apps:pacman" | "apps:pacman.exe") => Mark::Pac,
        _ => Mark::Letter(t.name.chars().find(|c| c.is_alphanumeric()).unwrap_or('?').to_uppercase().next().unwrap_or('?')),
    }
}

fn colour_of(name: &str) -> u32 {
    const COLOURS: [u32; 7] = [0x5B7CFA, 0xB8588F, 0x3E9C82, 0xC9803F, 0x8A63D2, 0x3C8DBC, 0xC25B5B];
    let n = name.bytes().fold(7u32, |n, b| n.wrapping_mul(31).wrapping_add(b as u32));
    COLOURS[(n % COLOURS.len() as u32) as usize]
}

/// Draws and remembers where things that can be clicked are.
pub struct Hand<'c, 'p, 'w, 'l> {
    pub on: &'c mut Canvas<'p>,
    pub writer: &'w mut Writer<'l>,
    pub scale: u16,
}

impl Hand<'_, '_, '_, '_> {
    pub fn by(&self, v: i32) -> i32 {
        (v * self.scale as i32 + 50) / 100
    }

    pub fn size(&self, v: i32) -> f32 {
        self.by(v * 10) as f32 / 10.0
    }

    pub fn text(&mut self, x: i32, base: i32, face: Face, size: i32, text: &str, c: u32, room: i32) -> i32 {
        let size = self.size(size);
        let text = self.writer.cut(face, size, text, room.max(0) as f32);
        round(self.writer.write(self.on, x as f32, base, face, size, &text, c))
    }

    pub fn wide(&self, face: Face, size: i32, text: &str) -> i32 {
        round(self.writer.wide(face, self.size(size), text))
    }

    pub fn middle(&mut self, a: Area, base: i32, face: Face, size: i32, text: &str, c: u32) {
        let wide = self.wide(face, size, text).min(a.w);
        self.text(a.x + (a.w - wide) / 2, base, face, size, text, c, a.w);
    }

    pub fn base(&self, a: Area, face: Face, size: i32) -> i32 {
        a.y + round((a.h as f32 + self.writer.letters().capital(face, self.size(size))) / 2.0)
    }

    pub fn stroke(&mut self, a: (f32, f32), b: (f32, f32), wide: f32, c: u32) {
        Path::new().stroke(a, b, wide).mask().draw(self.on, 0, 0, c);
    }

    fn halo(&mut self, a: Area, lit: bool) {
        let soft = self.by(9);
        self.on.shadow(a, Corners::all(a.w as f32), soft, Area::NONE, paint(GLOW, if lit { 130 } else { 70 }));
        self.on.round(a, Corners::all(a.w as f32), solid(NIGHT));
        self.on.ring(a, Corners::all(a.w as f32), self.size(3), solid(GLOW));
    }

    pub fn mark(&mut self, a: Area, mark: Mark, name: &str) {
        let back = match mark {
            Mark::Files => 0xD98E3F,
            Mark::Web => 0x3F7BD9,
            Mark::Help => 0x6B5BD2,
            Mark::Off => 0xB84A57,
            Mark::Song => 0x3E9C82,
            Mark::Page => 0x5A6B8C,
            Mark::Picture => 0xB8588F,
            Mark::Film => 0xC25B5B,
            Mark::Moon => 0x4A4F86,
            Mark::Box => 0x9A7447,
            Mark::Data => 0x4C5468,
            Mark::Routine => 0x3C8DBC,
            Mark::Stars => colour_of(name),
            Mark::Gear => 0x5D677F,
            Mark::Shell => 0x2B3247,
            Mark::Snake => 0x3F9A5F,
            Mark::Pac => 0x2F3E9E,
            Mark::Letter(_) => colour_of(name),
        };
        self.mark_on(a, mark, back);
    }

    pub fn mark_on(&mut self, a: Area, mark: Mark, back: u32) {
        let k = Corners::all(a.w as f32 * 0.28);
        self.on.round(a, k, solid(back));
        let at = |x: f32, y: f32| (a.x as f32 + a.w as f32 * x, a.y as f32 + a.h as f32 * y);
        let (thin, white) = (a.w as f32 * 0.07, solid(0xFFFFFF));
        match mark {
            Mark::Files => {
                let part = |x: f32, y: f32, w: f32, h: f32| Area::new(round(at(x, y).0), round(at(x, y).1), round(a.w as f32 * w), round(a.h as f32 * h));
                self.on.round(part(0.24, 0.28, 0.24, 0.2), Corners::all(a.w as f32 * 0.05), white);
                self.on.round(part(0.24, 0.36, 0.52, 0.36), Corners::all(a.w as f32 * 0.06), white);
            }
            Mark::Web => {
                let ring = Area::new(round(at(0.24, 0.0).0), round(at(0.0, 0.24).1), round(a.w as f32 * 0.52), round(a.h as f32 * 0.52));
                self.on.ring(ring, Corners::all(a.w as f32), thin, white);
                let thin_ring = Area::new(round(at(0.39, 0.0).0), ring.y, round(a.w as f32 * 0.22), ring.h);
                self.on.ring(thin_ring, Corners::all(a.w as f32), thin * 0.8, white);
                self.stroke(at(0.27, 0.5), at(0.73, 0.5), thin * 0.8, white);
            }
            Mark::Off => {
                let ring = a.grown(-round(a.w as f32 * 0.27));
                self.on.ring(ring, Corners::all(a.w as f32), thin, white);
                self.stroke(at(0.5, 0.2), at(0.5, 0.52), thin * 2.4, solid(back));
                self.stroke(at(0.5, 0.2), at(0.5, 0.5), thin, white);
            }
            Mark::Song => {
                Path::new().circle(at(0.38, 0.66), a.w as f32 * 0.1).mask().draw(self.on, 0, 0, white);
                self.stroke(at(0.46, 0.66), at(0.46, 0.28), thin * 0.8, white);
                self.stroke(at(0.46, 0.29), at(0.64, 0.38), thin * 1.3, white);
            }
            Mark::Page => {
                for (y, to) in [(0.32, 0.7), (0.44, 0.7), (0.56, 0.7), (0.68, 0.54)] {
                    self.stroke(at(0.3, y), at(to, y), thin * 0.9, white);
                }
            }
            Mark::Picture => {
                Path::new().circle(at(0.66, 0.34), a.w as f32 * 0.08).mask().draw(self.on, 0, 0, white);
                let mut p = Path::new();
                p.start(at(0.18, 0.74)).line(at(0.4, 0.4)).line(at(0.54, 0.6)).line(at(0.63, 0.5)).line(at(0.82, 0.74)).close();
                p.mask().draw(self.on, 0, 0, white);
            }
            Mark::Film => {
                let mut p = Path::new();
                p.start(at(0.37, 0.28)).line(at(0.72, 0.5)).line(at(0.37, 0.72)).close();
                p.mask().draw(self.on, 0, 0, white);
            }
            Mark::Moon => {
                Path::new().circle(at(0.5, 0.5), a.w as f32 * 0.26).mask().draw(self.on, 0, 0, white);
                Path::new().circle(at(0.62, 0.42), a.w as f32 * 0.22).mask().draw(self.on, 0, 0, solid(back));
            }
            Mark::Box => {
                let part = |x: f32, y: f32, w: f32, h: f32| Area::new(round(at(x, y).0), round(at(x, y).1), round(a.w as f32 * w), round(a.h as f32 * h));
                self.on.round(part(0.24, 0.27, 0.52, 0.14), Corners::all(a.w as f32 * 0.03), white);
                self.on.round(part(0.28, 0.45, 0.44, 0.28), Corners::all(a.w as f32 * 0.03), white);
                self.stroke(at(0.43, 0.54), at(0.57, 0.54), thin * 0.8, solid(back));
            }
            Mark::Data => {
                for (i, on) in [true, false, true, false, true, true, true, true, false].into_iter().enumerate() {
                    let c = at(0.32 + 0.18 * (i % 3) as f32, 0.32 + 0.18 * (i / 3) as f32);
                    Path::new().circle(c, a.w as f32 * if on { 0.06 } else { 0.03 }).mask().draw(self.on, 0, 0, white);
                }
            }
            Mark::Routine => {
                for x in [0.3, 0.5] {
                    self.stroke(at(x, 0.32), at(x + 0.18, 0.5), thin, white);
                    self.stroke(at(x + 0.18, 0.5), at(x, 0.68), thin, white);
                }
            }
            Mark::Stars => {
                let dots = [(0.26, 0.62), (0.42, 0.34), (0.6, 0.52), (0.76, 0.28)];
                for w in dots.windows(2) {
                    self.stroke(at(w[0].0, w[0].1), at(w[1].0, w[1].1), thin * 0.4, paint(0xFFFFFF, 150));
                }
                for (i, (x, y)) in dots.into_iter().enumerate() {
                    Path::new().circle(at(x, y), a.w as f32 * if i % 2 == 0 { 0.06 } else { 0.08 }).mask().draw(self.on, 0, 0, white);
                }
            }
            Mark::Gear => {
                for i in 0..8 {
                    let turn = [(1.0, 0.0), (0.707, 0.707), (0.0, 1.0), (-0.707, 0.707), (-1.0, 0.0), (-0.707, -0.707), (0.0, -1.0), (0.707, -0.707)][i];
                    self.stroke(at(0.5 + turn.0 * 0.18, 0.5 + turn.1 * 0.18), at(0.5 + turn.0 * 0.27, 0.5 + turn.1 * 0.27), thin * 1.5, white);
                }
                Path::new().circle(at(0.5, 0.5), a.w as f32 * 0.2).mask().draw(self.on, 0, 0, white);
                Path::new().circle(at(0.5, 0.5), a.w as f32 * 0.085).mask().draw(self.on, 0, 0, solid(back));
            }
            Mark::Shell => {
                let warm = solid(GLOW);
                self.stroke(at(0.28, 0.34), at(0.44, 0.5), thin, warm);
                self.stroke(at(0.44, 0.5), at(0.28, 0.66), thin, warm);
                self.stroke(at(0.5, 0.68), at(0.73, 0.68), thin, white);
            }
            Mark::Snake => {
                for w in [(0.24, 0.66), (0.42, 0.66), (0.42, 0.44), (0.62, 0.44), (0.62, 0.3), (0.74, 0.3)].windows(2) {
                    self.stroke(at(w[0].0, w[0].1), at(w[1].0, w[1].1), thin * 1.7, white);
                }
                Path::new().circle(at(0.74, 0.64), a.w as f32 * 0.07).mask().draw(self.on, 0, 0, solid(STOP));
            }
            Mark::Pac => {
                Path::new().circle(at(0.42, 0.5), a.w as f32 * 0.24).mask().draw(self.on, 0, 0, solid(0xFFD54A));
                let mut p = Path::new();
                p.start(at(0.42, 0.5)).line(at(0.72, 0.33)).line(at(0.72, 0.67)).close();
                p.mask().draw(self.on, 0, 0, solid(back));
                for x in [0.66, 0.8] {
                    Path::new().circle(at(x, 0.5), a.w as f32 * 0.045).mask().draw(self.on, 0, 0, white);
                }
            }
            Mark::Help | Mark::Letter(_) => {
                let mut b = [0; 4];
                let c = if let Mark::Letter(c) = mark { c } else { '?' };
                let size = a.w as f32 * 0.52;
                let text = c.encode_utf8(&mut b);
                let wide = self.writer.wide(Face::Strong, size, text);
                let base = a.y + round((a.h as f32 + self.writer.letters().capital(Face::Strong, size)) / 2.0);
                self.writer.write(self.on, a.x as f32 + (a.w as f32 - wide) / 2.0, base, Face::Strong, size, text, white);
            }
        }
    }

    pub fn panel(&mut self, a: Area, r: i32, strong: u8) {
        let k = Corners::all(self.size(r));
        let soft = self.by(26);
        self.on.shadow(a.moved(0, self.by(8)), k, soft, a.grown(-self.by(r)), paint(0x02030A, 120));
        self.on.round(a, k, paint(PANEL, strong));
        self.on.ring(a, k, 1.0, paint(EDGE, 34));
    }

    fn field(&mut self, a: Area, s: &Scene, hits: &mut Vec<(Area, Hit)>) {
        self.panel(a, 16, 250);
        let ring = Area::new(a.x + self.by(18), a.y + (a.h - self.by(20)) / 2, self.by(20), self.by(20));
        self.halo(ring, true);
        let (x, base) = (ring.right() + self.by(16), self.base(a, Face::Plain, 19));
        let room = a.right() - self.by(18) - x;
        if s.line.text.is_empty() {
            self.text(x, base, Face::Plain, 19, "Say what you want, or an address", solid(FAINT), room);
        }
        let head = self.wide(Face::Plain, 19, &s.line.text[..s.line.at]);
        let shift = (head - room).max(0);
        let mut part = self.on.within(Area::new(x, a.y, room, a.h));
        let size = self.scale as f32 * 19.0 / 100.0;
        self.writer.write(&mut part, (x - shift) as f32, base, Face::Plain, size, &s.line.text, solid(INK));
        part.put(Area::new((x + head - shift).min(x + room - 2), a.y + a.h / 4, (self.scale as i32 / 50).max(2), a.h / 2), solid(LIGHT));
        let place = |px: i32| self.writer.place(Face::Plain, size, &s.line.text, (px - x + shift) as f32);
        for (n, _) in s.line.text.char_indices().chain([(s.line.text.len(), ' ')]) {
            let from = x - shift + round(self.writer.wide(Face::Plain, size, &s.line.text[..n]));
            debug_assert!(place(from) <= s.line.text.len());
            hits.push((Area::new(from - self.scale as i32 / 25, a.y, a.right() - from, a.h), Hit::Field(n)));
        }
        hits.insert(0, (a, Hit::Field(s.line.text.len())));
    }

    fn offers(&mut self, a: Area, s: &Scene, hits: &mut Vec<(Area, Hit)>) -> i32 {
        let row = self.by(54);
        let pad = self.by(8);
        let tall = s.offers.len() as i32 * row + 2 * pad;
        let panel = Area::new(a.x, a.y, a.w, tall);
        self.panel(panel, 16, 250);
        for (i, o) in s.offers.iter().enumerate() {
            let r = Area::new(a.x + pad, a.y + pad + i as i32 * row, a.w - 2 * pad, row);
            let chosen = i == s.at;
            if chosen {
                self.on.round(r, Corners::all(self.size(11)), paint(if o.warns { STOP } else { LIGHT }, 46));
                self.on.ring(r, Corners::all(self.size(11)), 1.0, paint(if o.warns { STOP } else { LIGHT }, 120));
            } else if s.over == Some(Hit::Offer(i)) {
                self.on.round(r, Corners::all(self.size(11)), paint(EDGE, 16));
            }
            let icon = Area::new(r.x + self.by(10), r.y + (row - self.by(32)) / 2, self.by(32), self.by(32));
            self.mark(icon, mark_for(o), &o.title);
            let x = icon.right() + self.by(14);
            let key = if chosen && o.deed != Deed::Nothing { "Enter" } else { "" };
            let keyed = self.wide(Face::Strong, 12, key) + self.by(if key.is_empty() { 0 } else { 24 });
            let room = r.right() - self.by(12) - x - keyed;
            self.text(x, r.y + self.by(23), Face::Strong, 16, &o.title, solid(INK), room);
            self.text(x, r.y + self.by(42), Face::Plain, 13, &o.does, solid(if o.warns { STOP } else { SOFT }), room);
            if !key.is_empty() {
                let cap = Area::new(r.right() - self.by(10) - keyed + self.by(6), r.y + (row - self.by(24)) / 2, keyed - self.by(6), self.by(24));
                self.on.round(cap, Corners::all(self.size(6)), paint(EDGE, 28));
                let base = self.base(cap, Face::Strong, 12);
                self.middle(cap, base, Face::Strong, 12, key, solid(INK));
            }
            hits.push((r, Hit::Offer(i)));
        }
        tall
    }

    fn examples(&mut self, a: Area, s: &Scene, hits: &mut Vec<(Area, Hit)>) {
        let row = self.by(27);
        let pad = self.by(14);
        let panel = Area::new(a.x, a.y, a.w, HELP.len() as i32 * row + 2 * pad);
        self.panel(panel, 16, 250);
        for (i, (say, does)) in HELP.iter().enumerate() {
            let r = Area::new(a.x + pad, a.y + pad + i as i32 * row, a.w - 2 * pad, row);
            if s.over == Some(Hit::Example(i)) {
                self.on.round(r, Corners::all(self.size(8)), paint(EDGE, 18));
            }
            let base = self.base(r, Face::Plain, 14);
            self.text(r.x + self.by(8), base, Face::Strong, 14, say, solid(LIGHT), self.by(150));
            self.text(r.x + self.by(164), base, Face::Plain, 14, does, solid(SOFT), r.w - self.by(172));
            hits.push((r, Hit::Example(i)));
        }
    }

    fn tiles(&mut self, a: Area, s: &Scene, hits: &mut Vec<(Area, Hit)>) {
        let (cell, icon) = ((self.by(128).min(a.w / 5).max(self.by(112)), self.by(116)), self.by(60));
        let across = (a.w / cell.0).clamp(1, 5) as usize;
        for (i, t) in s.tiles.iter().take(MOST_TILES).enumerate() {
            let in_row = (s.tiles.len().min(MOST_TILES) - i / across * across).min(across) as i32;
            let left = a.x + (a.w - in_row * cell.0) / 2;
            let r = Area::new(left + (i % across) as i32 * cell.0, a.y + (i / across) as i32 * cell.1, cell.0, cell.1);
            if r.bottom() > a.bottom() {
                break;
            }
            if s.over == Some(Hit::Tile(i)) {
                self.on.round(r.grown(-self.by(4)), Corners::all(self.size(16)), paint(EDGE, 20));
            }
            self.mark(Area::new(r.x + (r.w - icon) / 2, r.y + self.by(14), icon, icon), t.mark, &t.label);
            self.middle(r.grown(-self.by(6)), r.y + self.by(98), Face::Plain, 14, &t.label, solid(INK));
            hits.push((r, Hit::Tile(i)));
        }
    }

    pub fn speaker(&mut self, a: Area, silent: bool) {
        let at = |x: f32, y: f32| (a.x as f32 + a.w as f32 * x, a.y as f32 + a.h as f32 * y);
        let c = solid(if silent { FAINT } else { INK });
        let mut p = Path::new();
        p.start(at(0.05, 0.36)).line(at(0.25, 0.36)).line(at(0.5, 0.14)).line(at(0.5, 0.86)).line(at(0.25, 0.64)).line(at(0.05, 0.64)).close();
        p.mask().draw(self.on, 0, 0, c);
        if silent {
            self.stroke(at(0.64, 0.36), at(0.92, 0.64), a.w as f32 * 0.09, solid(STOP));
            self.stroke(at(0.64, 0.64), at(0.92, 0.36), a.w as f32 * 0.09, solid(STOP));
        } else {
            self.stroke(at(0.66, 0.36), at(0.66, 0.64), a.w as f32 * 0.09, c);
            self.stroke(at(0.84, 0.24), at(0.84, 0.76), a.w as f32 * 0.09, c);
        }
    }
}

fn mark_for(o: &Offer) -> Mark {
    match &o.deed {
        Deed::Open(t) => mark_of(t),
        Deed::Visit(_) => Mark::Web,
        Deed::Files => Mark::Files,
        Deed::Music => Mark::Song,
        Deed::Settings => Mark::Gear,
        Deed::Shell => Mark::Shell,
        Deed::Off | Deed::Restart => Mark::Off,
        Deed::Words => Mark::Help,
        Deed::Loudness(_) | Deed::Hush | Deed::Hold(_) => Mark::Song,
        _ => Mark::Letter(o.title.chars().next().unwrap_or('?').to_uppercase().next().unwrap_or('?')),
    }
}

pub fn hand<'c, 'p, 'w, 'l>(on: &'c mut Canvas<'p>, writer: &'w mut Writer<'l>, scale: u16) -> Hand<'c, 'p, 'w, 'l> {
    let clip = on.clip();
    on.put(clip, 0);
    Hand { on, writer, scale }
}

fn below(h: &mut Hand<'_, '_, '_, '_>, a: Area, s: &Scene, hits: &mut Vec<(Area, Hit)>) -> bool {
    if s.words {
        h.examples(a, s, hits);
    } else if !s.offers.is_empty() {
        h.offers(a, s, hits);
    } else {
        return false;
    }
    true
}

pub type Hits = Vec<(Area, Hit)>;

/// The home screen: the time, the line where you say what you want, and things to click.
pub fn home(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, tall): (i32, i32), scale: u16, s: &Scene) -> Hits {
    let mut h = hand(on, writer, scale);
    let mut hits = Vec::new();
    let room = tall - h.by(STRIP);
    let wide = h.by(640).min(w - h.by(48));
    let tight = room < h.by(560);
    let top = if tight { h.by(20) } else { room / 7 };
    let whole = Area::new(0, 0, w, room);
    if let Some(c) = s.known.clock {
        h.middle(whole, top + h.by(62), Face::Strong, 72, &s.habits.time(&c), solid(INK));
        h.middle(whole, top + h.by(96), Face::Plain, 18, &c.date(), solid(SOFT));
    } else {
        h.middle(whole, top + h.by(62), Face::Strong, 56, "Aphelion", solid(INK));
    }
    let field = Area::new((w - wide) / 2, top + h.by(126), wide, h.by(56));
    h.field(field, s, &mut hits);
    let rest = Area::new(field.x, field.bottom() + h.by(14), wide, room - field.bottom() - h.by(14));
    if !below(&mut h, rest, s, &mut hits) {
        let tiles = Area::new((w - h.by(680).min(w)) / 2, field.bottom() + h.by(30), h.by(680).min(w), room - field.bottom() - h.by(64));
        h.tiles(tiles, s, &mut hits);
        h.middle(whole, room - h.by(18), Face::Plain, 13, "The Star key brings you back to this line from anywhere", solid(FAINT));
    }
    hits
}

/// The same line, over the windows.
pub fn card(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, _): (i32, i32), scale: u16, s: &Scene) -> Hits {
    let mut h = hand(on, writer, scale);
    let mut hits = Vec::new();
    let edge = h.by(28);
    let field = Area::new(edge, edge, w - 2 * edge, h.by(56));
    h.field(field, s, &mut hits);
    let rest = Area::new(edge, field.bottom() + h.by(12), field.w, 0);
    if !below(&mut h, rest, s, &mut hits) && !s.tiles.is_empty() {
        let rows = s.tiles.len().min(MOST_TILES).div_ceil(5) as i32;
        let back = Area { h: rows * h.by(116) + h.by(20), ..rest };
        h.panel(back, 18, 250);
        h.tiles(back.grown(-h.by(8)), s, &mut hits);
    }
    hits
}

/// The strip along the lower edge of the screen.
pub fn strip(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, tall): (i32, i32), scale: u16, s: &Scene) -> Hits {
    let mut h = hand(on, writer, scale);
    let mut hits = Vec::new();
    h.on.put(Area::new(0, 0, w, tall), paint(NIGHT, 225));
    h.on.put(Area::new(0, 0, w, 1), paint(EDGE, 26));
    let lit = |hit: Hit| s.over == Some(hit);
    let cell = |x: i32, wide: i32| Area::new(x, 0, wide, tall);
    let ring = h.by(20);
    let start = cell(0, h.by(54));
    h.halo(Area::new((start.w - ring) / 2, (tall - ring) / 2, ring, ring), lit(Hit::Halo));
    hits.push((start, Hit::Halo));
    let mut x = start.right();
    let boxes = cell(x, h.by(40));
    let c = solid(if lit(Hit::Overview) { INK } else { SOFT });
    let side = h.by(9);
    for (dx, dy) in [(0, 0), (1, 0), (0, 1), (1, 1)] {
        let gap = side + h.by(3);
        h.on.ring(Area::new(boxes.x + (boxes.w - gap - side) / 2 + dx * gap, (tall - gap - side) / 2 + dy * gap, side, side), Corners::all(h.size(2)), h.size(2).max(1.0) * 0.8, c);
    }
    hits.push((boxes, Hit::Overview));
    x = boxes.right() + h.by(4);
    for n in 0..SPACES {
        let a = cell(x, h.by(24));
        let dot = Area::new(a.x + h.by(2), (tall - h.by(20)) / 2, h.by(20), h.by(20));
        let (here, used) = (n == s.known.here, s.known.windows.iter().any(|w| w.space == n));
        if here || lit(Hit::Space(n)) {
            h.on.round(dot, Corners::all(h.size(6)), paint(if here { LIGHT } else { EDGE }, if here { 90 } else { 28 }));
        }
        let base = h.base(dot, Face::Strong, 12);
        h.middle(dot, base, Face::Strong, 12, &format!("{}", n + 1), solid(if here { INK } else if used { SOFT } else { FAINT }));
        hits.push((a, Hit::Space(n)));
        x = a.right();
    }
    let from = x + h.by(12);

    let mut right = w - h.by(10);
    let time = s.known.clock.map_or(String::from("--:--"), |c| s.habits.time(&c));
    let wide = h.wide(Face::Strong, 15, &time) + h.by(20);
    let a = cell(right - wide, wide);
    let base = h.base(a, Face::Strong, 15);
    h.middle(a, base, Face::Strong, 15, &time, solid(INK));
    hits.push((a, Hit::Clock));
    right = a.x;

    let words = s.known.net.words();
    let wide = h.wide(Face::Plain, 13, words) + h.by(34);
    let a = cell(right - wide, wide);
    let c = match s.known.net {
        Net::Online(_) => MINT,
        Net::Asking | Net::Unknown => GLOW,
        _ => STOP,
    };
    let dot = Area::new(a.x + h.by(8), (tall - h.by(8)) / 2, h.by(8), h.by(8));
    h.on.round(dot, Corners::all(dot.w as f32), solid(c));
    let base = h.base(a, Face::Plain, 13);
    h.text(dot.right() + h.by(7), base, Face::Plain, 13, words, solid(if lit(Hit::Net) { INK } else { SOFT }), wide);
    hits.push((a, Hit::Net));
    right = a.x - h.by(4);

    if s.known.sound.there {
        let icon = cell(right - h.by(34), h.by(34));
        if lit(Hit::Speaker) {
            h.on.round(Area::new(icon.x, h.by(7), icon.w, tall - h.by(14)), Corners::all(h.size(8)), paint(EDGE, 26));
        }
        h.speaker(Area::new(icon.x + h.by(8), (tall - h.by(18)) / 2, h.by(18), h.by(18)), s.known.sound.loudness == 0);
        hits.push((icon, Hit::Speaker));
        right = icon.x - h.by(4);
    }

    if let Some(v) = s.voices.first() {
        let long = h.wide(Face::Plain, 13, &v.name).min(h.by(150));
        let r = h.by(26);
        let a = cell(right - long - r - h.by(18), long + r + h.by(18));
        let knob = Area::new(a.x + h.by(2), (tall - r) / 2, r, r);
        h.knob(knob, if v.doing == Doing::Paused { Knob::Play } else if v.doing == Doing::Singing { Knob::Pause } else { Knob::Stop }, lit(Hit::Hold(0)), false);
        let base = h.base(a, Face::Plain, 13);
        h.text(knob.right() + h.by(8), base, Face::Plain, 13, &v.name, solid(if lit(Hit::Playing) { INK } else { SOFT }), long + 2);
        hits.push((a, Hit::Playing));
        hits.push((Area::new(a.x, 0, r + h.by(4), tall), if v.doing == Doing::Listening { Hit::End(0) } else { Hit::Hold(0) }));
        right = a.x - h.by(4);
    }

    let here: Vec<_> = s.known.windows.iter().filter(|w| w.space == s.known.here).collect();
    let room = right - h.by(12) - from;
    let each = (room / (here.len() as i32).max(1)).min(h.by(190));
    if each > h.by(20) {
        for (i, w) in here.iter().enumerate() {
            let a = Area::new(from + i as i32 * each, h.by(6), each - h.by(6), tall - h.by(12));
            let front = s.lit == Some(w.id);
            let strong = if front { 44 } else if lit(Hit::Window(w.id)) { 28 } else { 13 };
            h.on.round(a, Corners::all(h.size(8)), paint(EDGE, strong));
            if front {
                h.on.round(Area::new(a.x + h.by(10), a.bottom() - h.by(3), a.w - h.by(20), h.by(2).max(1)), Corners::all(1.0), solid(LIGHT));
            }
            let base = h.base(a, Face::Plain, 13);
            h.text(a.x + h.by(10), base, Face::Plain, 13, &w.title, solid(if w.hidden { FAINT } else { INK }), a.w - h.by(20));
            hits.push((a, Hit::Window(w.id)));
        }
    }
    hits
}

pub fn notes(on: &mut Canvas<'_>, writer: &mut Writer<'_>, (w, _): (i32, i32), scale: u16, s: &Scene) -> Hits {
    let mut h = hand(on, writer, scale);
    let mut hits = Vec::new();
    for (i, n) in s.notes.iter().enumerate() {
        let a = Area::new(0, i as i32 * h.by(NOTE.1), w, h.by(NOTE.1)).grown(-h.by(5));
        let k = Corners::all(h.size(12));
        h.on.round(a, k, paint(PANEL, 246));
        h.on.ring(a, k, 1.0, paint(if n.bad { STOP } else { VIOLET }, 150));
        h.on.round(Area::new(a.x + h.by(12), a.y + h.by(14), h.by(4), a.h - h.by(28)), Corners::all(h.size(2)), solid(if n.bad { STOP } else { VIOLET }));
        let (x, room) = (a.x + h.by(28), a.w - h.by(40));
        let (first, second) = fold(h.writer, h.scale as f32 * 0.14, &n.text, room as f32);
        if second.is_empty() {
            let base = h.base(a, Face::Plain, 14);
            h.text(x, base, Face::Plain, 14, first, solid(INK), room);
        } else {
            h.text(x, a.y + h.by(28), Face::Plain, 14, first, solid(INK), room);
            h.text(x, a.y + h.by(47), Face::Plain, 14, second, solid(INK), room);
        }
        hits.push((a, Hit::Note(n.id)));
    }
    hits
}

fn fold<'t>(writer: &Writer<'_>, size: f32, text: &'t str, room: f32) -> (&'t str, &'t str) {
    if writer.wide(Face::Plain, size, text) <= room {
        return (text, "");
    }
    let end = writer.place(Face::Plain, size, text, room);
    let cut = text[..end].rfind(' ').unwrap_or(end);
    (&text[..cut], text[cut..].trim_start())
}

pub fn hit(hits: &Hits, x: i32, y: i32) -> Option<Hit> {
    hits.iter().rev().find(|(a, _)| a.holds(x, y)).map(|h| h.1)
}

#[cfg(test)]
pub mod tests {
    use super::*;
    use crate::clock::Clock;
    use crate::mind::{Sound, Window, understand};
    use canvas::paint::Sheet;
    use canvas::{LETTERS, Letters};

    pub fn scene() -> Scene {
        let thing = |name: &str, sort| Thing { name: name.into(), place: format!("disk:/{name}"), sort, about: "a Linux program in games".into() };
        let window = |id, title: &str, front, space| Window { id, title: title.into(), name: "p".into(), front, hidden: id == 5, space };
        let mut s = Scene {
            known: Known {
                things: vec![thing("nethack", Sort::Program), thing("swatch", Sort::Program), thing("notes from the sea.txt", Sort::Page)],
                windows: vec![window(4, "swatch 1", false, 0), window(5, "Example Domain, a page with a long name", false, 0), window(6, "bash", true, 0)],
                sound: Sound { there: true, loudness: 7, voices: 0 },
                net: Net::Online("10.0.2.15".into()),
                clock: Some(Clock::at(1_798_293_780)),
                here: 0,
                drawn: true,
            },
            notes: vec![Note { id: 1, text: "the cable is out".into(), bad: true }, Note { id: 2, text: "comet-tail.wav is on the desk, 12 MiB in 3.2 s, which is a rather long thing to say".into(), bad: false }],
            lit: Some(6),
            voices: vec![Voice { name: "rain.wav".into(), doing: Doing::Singing }],
            ..Scene::default()
        };
        let tile = |mark, label: &str| Tile { mark, label: label.into(), deed: Deed::Files };
        s.tiles = vec![tile(Mark::Files, "Files"), tile(Mark::Web, "Web"), tile(Mark::Letter('N'), "nethack"), tile(Mark::Letter('S'), "swatch"), tile(Mark::Song, "rain.wav"), tile(Mark::Page, "notes from the sea.txt"), tile(Mark::Help, "What to say"), tile(Mark::Off, "Turn off")];
        s
    }

    fn save(name: &str, s: &Sheet) {
        let Ok(folder) = std::env::var("HALO_PICTURES") else { return };
        let mut b = format!("P6 {} {} 255\n", s.w, s.h).into_bytes();
        for (i, p) in s.pixels.iter().enumerate() {
            let c = canvas::paint::over(solid(0x1B1537 + (i as u32 / s.w as u32 / 40 % 2) * 0x020202), *p);
            b.extend_from_slice(&[(c >> 16) as u8, (c >> 8) as u8, c as u8]);
        }
        std::fs::write(format!("{folder}/{name}.ppm"), b).unwrap();
    }

    pub fn picture<R>(name: &str, size: (i32, i32), draw: impl FnOnce(&mut Canvas<'_>, &mut Writer<'_>) -> R) -> R {
        let mut writer = Writer::new(Letters::open(LETTERS).unwrap());
        let mut sheet = Sheet::new(size.0, size.1, 0);
        let result = draw(&mut sheet.canvas(), &mut writer);
        save(name, &sheet);
        result
    }

    pub type Draw = fn(&mut Canvas<'_>, &mut Writer<'_>, (i32, i32), u16, &Scene) -> Hits;

    pub fn drawn(name: &str, draw: Draw, size: (i32, i32), scale: u16, s: &Scene) -> (Sheet, Hits) {
        let mut writer = Writer::new(Letters::open(LETTERS).unwrap());
        let mut sheet = Sheet::new(size.0, size.1, 0);
        let hits = draw(&mut sheet.canvas(), &mut writer, size, scale, s);
        save(name, &sheet);
        (sheet, hits)
    }

    #[test]
    fn every_face_draws_at_every_size_and_what_it_shows_can_be_clicked() {
        for (w, h, scale) in [(1024, 768, 100), (1920, 1080, 100), (3840, 2160, 200), (800, 600, 100), (640, 400, 100), (1280, 720, 250)] {
            let mut s = scene();
            let tag = format!("{w}x{h}");
            let (_, hits) = drawn(&format!("home-{tag}"), home, (w, h), scale, &s);
            assert!(hits.iter().any(|h| h.1 == Hit::Field(0)), "{tag}");
            assert!(hits.iter().filter(|h| matches!(h.1, Hit::Tile(_))).count() >= if h > 700 && scale < 250 { 8 } else { 0 }, "{tag}");
            s.line.set("net");
            s.offers = understand("net", &s.known);
            let (_, hits) = drawn(&format!("say-{tag}"), home, (w, h), scale, &s);
            assert_eq!(hits.iter().filter(|h| matches!(h.1, Hit::Offer(_))).count(), s.offers.len());
            let strip_size = (w, STRIP * scale as i32 / 100);
            let (_, hits) = drawn(&format!("strip-{tag}"), strip, strip_size, scale, &s);
            for want in [Hit::Halo, Hit::Overview, Hit::Space(3), Hit::Net, Hit::Clock, Hit::Speaker, Hit::Playing, Hit::Hold(0)] {
                let (a, _) = hits.iter().find(|h| h.1 == want).unwrap();
                assert_eq!(hit(&hits, a.x + if want == Hit::Playing { a.w - 9 } else { a.w / 2 }, a.y + a.h / 2), Some(want), "{tag}");
                assert!(Area::new(0, 0, w, strip_size.1).covers(*a), "{tag} {want:?} {a:?}");
            }
            if w >= 800 && scale < 250 {
                assert!([4, 5, 6].iter().all(|&id| hits.iter().any(|h| h.1 == Hit::Window(id))), "{tag}");
            }
        }
    }

    #[test]
    fn the_card_holds_everything_it_can_show() {
        let mut s = scene();
        s.words = true;
        let (sheet, hits) = drawn("words", card, CARD, 100, &s);
        assert_eq!(hits.iter().filter(|h| matches!(h.1, Hit::Example(_))).count(), HELP.len());
        assert!(hits.iter().all(|h| h.0.bottom() <= sheet.h));
        s.words = false;
        (s.offers, s.tiles) = (Vec::new(), (0..MOST_TILES + 3).map(|i| Tile { mark: Mark::Page, label: format!("page {i} with a long name"), deed: Deed::Files }).collect());
        s.line.set("");
        for (scale, size) in [(100, CARD), (200, (CARD.0 * 2, CARD.1 * 2))] {
            let (sheet, hits) = drawn(&format!("menu-{scale}"), card, size, scale, &s);
            assert_eq!(hits.iter().filter(|h| matches!(h.1, Hit::Tile(_))).count(), MOST_TILES);
            assert!(hits.iter().all(|h| Area::new(0, 0, sheet.w, sheet.h).covers(h.0)));
        }
        s.offers = vec![Offer { deed: Deed::Off, title: "Turn off".into(), does: "turns it off".into(), warns: true }; crate::mind::MOST_OFFERS];
        let (sheet, hits) = drawn("offers", card, CARD, 100, &s);
        assert!(hits.iter().all(|h| h.0.bottom() <= sheet.h));
        let (_, hits) = drawn("notes", notes, (NOTE.0, NOTE.1 * 2), 100, &s);
        assert_eq!(hit(&hits, 100, NOTE.1 + 20), Some(Hit::Note(2)));
    }

    #[test]
    fn a_click_in_the_text_finds_the_letter() {
        let mut s = scene();
        s.line.set("naïve");
        let (_, hits) = drawn("click", card, CARD, 100, &s);
        let (field, _) = hits[0];
        assert_eq!(hit(&hits, field.right() - 5, field.y + 9), Some(Hit::Field(s.line.text.len())));
        assert!(matches!(hit(&hits, field.x + 60, field.y + 9), Some(Hit::Field(n)) if n <= 1));
        let long = "x".repeat(300);
        s.line.set(&long);
        let (_, hits) = drawn("long", card, CARD, 100, &s);
        assert_eq!(hit(&hits, field.right() - 5, field.y + 9), Some(Hit::Field(300)));
    }
}
