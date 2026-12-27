use crate::plan::{Grid, HEAD, Plan, Slider, Way};
use alloc::format;
use alloc::string::String;
use alloc::sync::Arc;
use alloc::vec::Vec;
use canvas::paint::{Picture as Pixels, paint, solid};
use canvas::path::round;
use canvas::shapes::Corners;
use canvas::{Area, Canvas, Face, Writer};
use halo::face::{EDGE, FAINT, GLOW, Hand, INK, LIGHT, MINT, Mark, SOFT, STOP, VIOLET, hand};
use picture::Picture;

const BACK: u32 = 0x10131F;
const SIDE: u32 = 0x141827;
const BAR: u32 = 0x181D2E;
const PAST: u32 = 0x1B1930;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Hit {
    Back,
    Field(usize),
    Icons,
    List,
    Clock,
    Switch,
    Row(usize),
    Thing(usize),
    Group(usize),
    Moment(usize),
    Column(usize),
    Slider,
    Menu(usize),
    Open,
    Away,
    Restore,
    Close,
    Edit,
    Page,
    Blank,
}

#[derive(Clone, Debug)]
pub struct Thing {
    pub name: String,
    pub mark: Mark,
    pub marked: bool,
    pub kind: String,
    pub size: String,
    pub time: String,
    pub thumb: Option<Arc<Picture>>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Place {
    Desk,
    Group(usize),
    New,
    Sort(usize),
    Gone,
    Line,
}

/// One row of the side.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Row {
    pub place: Place,
    pub label: String,
    pub count: u32,
    pub colour: u32,
    pub here: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Tile {
    pub name: String,
    pub things: String,
    pub colour: u32,
}

/// What a menu offers, and the words that do the same.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Choice {
    pub label: String,
    pub words: String,
    pub warns: bool,
}

#[derive(Clone, Debug, Default)]
pub struct Menu {
    pub at: (i32, i32),
    pub choices: Vec<Choice>,
    pub chosen: usize,
}

#[derive(Clone, Debug, Default)]
pub struct Sight {
    pub picture: Option<Arc<Picture>>,
    pub text: Vec<String>,
    pub mark: Option<(Mark, String)>,
    pub title: String,
    pub facts: Vec<(String, String)>,
    pub open: bool,
    pub away: bool,
    pub restore: bool,
}

#[derive(Clone, Debug, Default)]
pub struct Leaf {
    pub title: String,
    pub rows: Vec<String>,
    pub cursor: Option<(usize, i32)>,
    pub editing: bool,
    pub fixed: bool,
    pub picture: Option<Arc<Picture>>,
    pub part: (i32, i32),
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Looks {
    #[default]
    Things,
    Groups,
    Moments,
}

#[derive(Clone, Debug, Default)]
pub struct Scene {
    pub way: Way,
    pub looks: Looks,
    pub title: String,
    pub count: String,
    pub line: String,
    pub caret: usize,
    pub ghost: String,
    pub says: String,
    pub warns: bool,
    pub message: String,
    pub bad: bool,
    /// The words that would have done what the mouse did last.
    pub words: String,
    pub rows: Vec<Row>,
    pub side_top: i32,
    pub first: usize,
    pub things: Vec<Thing>,
    pub tiles: Vec<Tile>,
    pub times: Vec<(String, bool)>,
    pub cursor: Option<usize>,
    pub top: i32,
    pub sight: Option<Sight>,
    pub leaf: Option<Leaf>,
    pub menu: Option<Menu>,
    pub over: Option<Hit>,
    pub past: Option<(usize, usize, String)>,
    pub in_past: bool,
    pub drag: Option<(i32, i32, String)>,
    pub drop: Option<Hit>,
    pub band: Option<Area>,
    pub empty: String,
}

pub type Hits = Vec<(Area, Hit)>;

/// Later things lie on top of earlier ones.
pub fn hit(hits: &Hits, x: i32, y: i32) -> Option<Hit> {
    hits.iter().rev().find(|h| h.0.holds(x, y)).map(|h| h.1)
}

/// The size of a letter in a page.
pub fn letter(writer: &Writer<'_>, scale: u16) -> (f32, f32, i32) {
    let size = 15.0 * scale as f32 / 100.0;
    (size, writer.wide(Face::Mono, size, "MMMMMMMMMM") / 10.0, round(size * 1.45))
}

/// Where the text of a page goes, and how many letters and rows fit.
pub fn leaf_area(plan: &Plan) -> Area {
    let whole = plan.main.around(plan.look);
    let edge = plan.by(22);
    Area::new(whole.x + edge, whole.y + plan.by(48), (whole.w - 2 * edge).max(1), (whole.h - plan.by(48) - plan.by(10)).max(1))
}

fn cut_in_two(h: &Hand<'_, '_, '_, '_>, size: i32, text: &str, room: i32) -> (String, String) {
    let real = h.size(size);
    if h.wide(Face::Plain, size, text) <= room {
        return (text.into(), String::new());
    }
    let end = h.writer.place(Face::Plain, real, text, room as f32);
    let end = if h.wide(Face::Plain, size, &text[..end]) > room { text[..end].char_indices().next_back().map_or(0, |c| c.0) } else { end };
    let cut = text[..end].rfind([' ', '-', '_']).map(|c| c + 1).filter(|&c| c * 3 > end).unwrap_or(end).max(text.chars().next().map_or(0, char::len_utf8));
    (text[..cut].trim_end().into(), text[cut..].into())
}

fn draw_picture(h: &mut Hand<'_, '_, '_, '_>, a: Area, p: &Picture) {
    let (w, tall) = (p.w as i32, p.h as i32);
    let (w2, h2) = if w <= a.w && tall <= a.h { (w, tall) } else if w as i64 * a.h as i64 > tall as i64 * a.w as i64 { (a.w, (tall as i64 * a.w as i64 / w as i64) as i32) } else { ((w as i64 * a.h as i64 / tall as i64) as i32, a.h) };
    let to = Area::new(a.x + (a.w - w2) / 2, a.y + (a.h - h2) / 2, w2.max(1), h2.max(1));
    h.on.stretched(to, &Pixels::new(&p.pixels, w, tall, false), 255);
}

struct Look<'s> {
    s: &'s Scene,
    p: Plan,
    hits: Hits,
}

impl Look<'_> {
    fn over(&self, hit: Hit) -> bool {
        self.s.over == Some(hit) && self.s.drag.is_none()
    }

    fn button(&mut self, h: &mut Hand<'_, '_, '_, '_>, a: Area, text: &str, hit: Hit, c: u32) {
        let on = self.over(hit);
        h.on.round(a, Corners::all(h.size(9)), paint(c, if on { 70 } else { 34 }));
        h.on.ring(a, Corners::all(h.size(9)), 1.0, paint(c, 90));
        let base = h.base(a, Face::Strong, 13);
        h.middle(a.grown(-h.by(4)), base, Face::Strong, 13, text, solid(if c == EDGE { INK } else { c }));
        self.hits.push((a, hit));
    }

    fn bar(&mut self, h: &mut Hand<'_, '_, '_, '_>) {
        let (s, p) = (self.s, self.p);
        let bar = p.bar;
        h.on.put(bar, solid(if s.in_past { PAST } else { BAR }));
        h.on.fill(Area::new(bar.x, bar.bottom() - 1, bar.w, 1), paint(EDGE, 22));
        let by = |v| p.by(v);
        let back = Area::new(by(12), bar.y + (bar.h - by(34)) / 2, by(34), by(34));
        if self.over(Hit::Back) {
            h.on.round(back, Corners::all(h.size(10)), paint(EDGE, 30));
        }
        let at = |x: f32, y: f32| (back.x as f32 + back.w as f32 * x, back.y as f32 + back.h as f32 * y);
        h.stroke(at(0.58, 0.28), at(0.38, 0.5), h.size(2), solid(INK));
        h.stroke(at(0.38, 0.5), at(0.58, 0.72), h.size(2), solid(INK));
        self.hits.push((back, Hit::Back));
        let x = back.right() + by(8);
        let room = (by(crate::plan::SIDE) + by(40) - x).max(0);
        if p.side.w > 0 {
            h.text(x, bar.y + by(27), Face::Strong, 16, &s.title, solid(if s.in_past { VIOLET } else { INK }), room);
            h.text(x, bar.y + by(44), Face::Plain, 12, &s.count, solid(FAINT), room);
        }
        let left = if p.side.w > 0 { by(crate::plan::SIDE) + by(52) } else { x };
        let mut right = bar.right() - by(12);
        let switch = Area::new(right - by(112), back.y, by(112), back.h);
        right = switch.x - by(8);
        self.button(h, switch, "Keyboard  F4", Hit::Switch, EDGE);
        for (hit, on) in [(Hit::Clock, s.past.is_some()), (Hit::List, s.way == Way::List), (Hit::Icons, s.way == Way::Icons)] {
            let a = Area::new(right - by(34), back.y, by(34), back.h);
            right = a.x - by(4);
            if on || self.over(hit) {
                h.on.round(a, Corners::all(h.size(10)), paint(if on { LIGHT } else { EDGE }, if on { 60 } else { 26 }));
            }
            let c = solid(if on { INK } else { SOFT });
            let at = |x: f32, y: f32| (a.x as f32 + a.w as f32 * x, a.y as f32 + a.h as f32 * y);
            match hit {
                Hit::Icons => {
                    for (x, y) in [(0.28, 0.28), (0.54, 0.28), (0.28, 0.54), (0.54, 0.54)] {
                        let q = at(x, y);
                        h.on.round(Area::new(round(q.0), round(q.1), by(7), by(7)), Corners::all(h.size(2)), c);
                    }
                }
                Hit::List => [0.32, 0.5, 0.68].into_iter().for_each(|y| h.stroke(at(0.27, y), at(0.73, y), h.size(2), c)),
                _ => {
                    h.on.ring(a.grown(-by(9)), Corners::all(a.w as f32), h.size(2), c);
                    h.stroke(at(0.5, 0.36), at(0.5, 0.52), h.size(2), c);
                    h.stroke(at(0.5, 0.52), at(0.6, 0.58), h.size(2), c);
                }
            }
            self.hits.push((a, hit));
        }
        self.field(h, Area::new(left, back.y, (right - by(8) - left).max(0), back.h));
    }

    fn field(&mut self, h: &mut Hand<'_, '_, '_, '_>, a: Area) {
        let s = self.s;
        if a.w < h.by(40) {
            return;
        }
        h.on.round(a, Corners::all(h.size(10)), paint(0x0B0E1C, 220));
        h.on.ring(a, Corners::all(h.size(10)), 1.0, if s.line.is_empty() { paint(EDGE, 36) } else { paint(if s.warns { STOP } else { LIGHT }, 170) });
        let (x, base) = (a.x + h.by(14), h.base(a, Face::Plain, 15));
        let room = a.w - h.by(28);
        self.hits.push((a, Hit::Field(s.line.len())));
        if s.line.is_empty() {
            h.text(x + h.by(5), base, Face::Plain, 15, "Name what you want to see, or say what to do", solid(FAINT), room);
        }
        let head = h.wide(Face::Plain, 15, &s.line[..s.caret]);
        let shift = (head - room).max(0);
        for (n, _) in s.line.char_indices().skip(1) {
            let from = x - shift + h.wide(Face::Plain, 15, &s.line[..n]);
            self.hits.push((Area::new(from - h.by(4), a.y, a.right() - from + h.by(4), a.h).common(a), Hit::Field(n)));
        }
        if !s.line.is_empty() {
            let end = x - shift + h.wide(Face::Plain, 15, &s.line);
            self.hits.push((Area::new(end - h.by(4), a.y, a.right() - end + h.by(4), a.h).common(a), Hit::Field(s.line.len())));
        }
        let size = h.size(15);
        let mut part = h.on.within(Area::new(x, a.y, room, a.h));
        let end = (x - shift) as f32 + h.writer.write(&mut part, (x - shift) as f32, base, Face::Plain, size, &s.line, solid(INK));
        h.writer.write(&mut part, end, base, Face::Plain, size, &s.ghost, solid(FAINT));
        if s.leaf.is_none() {
            part.put(Area::new((x + head - shift).min(x + room - 2), a.y + a.h / 4, 2, a.h / 2), solid(LIGHT));
        }
    }

    fn side(&mut self, h: &mut Hand<'_, '_, '_, '_>) {
        let (s, a) = (self.s, self.p.side);
        if a.is_empty() {
            return;
        }
        h.on.put(a, solid(SIDE));
        h.on.fill(Area::new(a.right() - 1, a.y, 1, a.h), paint(EDGE, 18));
        let mut seen = h.on.within(a);
        let mut h = hand_on(&mut seen, h.writer, h.scale);
        let h = &mut h;
        let mut y = a.y + h.by(10) - s.side_top;
        for (i, r) in s.rows.iter().enumerate() {
            if r.place == Place::Line {
                h.text(a.x + h.by(18), y + h.by(23), Face::Strong, 11, &r.label, solid(FAINT), a.w - h.by(30));
                y += h.by(32);
                continue;
            }
            let row = Area::new(a.x + h.by(8), y, a.w - h.by(16), h.by(30));
            let (over, drop) = (self.over(Hit::Row(i)), s.drop == Some(Hit::Row(i)));
            if drop {
                h.on.round(row, Corners::all(h.size(8)), paint(MINT, 70));
                h.on.ring(row, Corners::all(h.size(8)), h.size(2), solid(MINT));
            } else if r.here || over {
                h.on.round(row, Corners::all(h.size(8)), if r.here { paint(LIGHT, 52) } else { paint(EDGE, 16) });
            }
            let dot = Area::new(row.x + h.by(11), row.y + (row.h - h.by(9)) / 2, h.by(9), h.by(9));
            match r.place {
                Place::New => {
                    let m = (dot.x as f32 + dot.w as f32 / 2.0, dot.y as f32 + dot.h as f32 / 2.0);
                    let half = dot.w as f32 / 2.0;
                    h.stroke((m.0 - half, m.1), (m.0 + half, m.1), h.size(2), solid(SOFT));
                    h.stroke((m.0, m.1 - half), (m.0, m.1 + half), h.size(2), solid(SOFT));
                }
                Place::Group(_) => h.on.round(dot, Corners::all(dot.w as f32), solid(r.colour)),
                Place::Desk => h.on.ring(dot.grown(h.by(1)), Corners::all(dot.w as f32), h.size(2), solid(GLOW)),
                _ => h.on.round(dot, Corners::all(h.size(3)), paint(r.colour, 200)),
            }
            let n = if r.count > 0 { format!("{}", r.count) } else { String::new() };
            let wide = h.wide(Face::Plain, 12, &n);
            let base = h.base(row, Face::Plain, 14);
            h.text(row.right() - h.by(10) - wide, base, Face::Plain, 12, &n, solid(FAINT), wide + 2);
            let c = if r.place == Place::New { SOFT } else { INK };
            h.text(dot.right() + h.by(12), base, Face::Plain, 14, &r.label, solid(c), row.right() - h.by(18) - wide - dot.right() - h.by(12));
            self.hits.push((row.common(a), Hit::Row(i)));
            y += h.by(32);
        }
    }

    fn icon(&mut self, h: &mut Hand<'_, '_, '_, '_>, i: usize, t: &Thing, c: Area) {
        let s = self.s;
        let card = c.grown(-h.by(4));
        self.chosen(h, card, t.marked, Hit::Thing(i), 12);
        let room = Area::new(card.x + h.by(8), card.y + h.by(8), card.w - h.by(16), h.by(66));
        match &t.thumb {
            Some(p) => draw_picture(h, room, p),
            None => {
                let k = h.by(54);
                h.mark(Area::new(room.x + (room.w - k) / 2, room.y + (room.h - k) / 2, k, k), t.mark, &t.name);
            }
        }
        let (one, two) = cut_in_two(h, 13, &t.name, card.w - h.by(10));
        let c = solid(if s.cursor == Some(i) { 0xFFFFFF } else { INK });
        let line = Area::new(card.x + h.by(5), card.y, card.w - h.by(10), card.h);
        h.middle(line, card.y + h.by(90), Face::Plain, 13, &one, c);
        if !two.is_empty() {
            h.middle(line, card.y + h.by(107), Face::Plain, 13, &two, c);
        }
    }

    fn chosen(&mut self, h: &mut Hand<'_, '_, '_, '_>, a: Area, marked: bool, hit: Hit, r: i32) {
        let k = Corners::all(h.size(r));
        let (here, i) = (self.s.cursor, match hit { Hit::Thing(i) | Hit::Group(i) | Hit::Moment(i) => i, _ => usize::MAX });
        if self.s.drop == Some(hit) {
            h.on.round(a, k, paint(MINT, 60));
            h.on.ring(a, k, h.size(2), solid(MINT));
            return;
        }
        if marked {
            h.on.round(a, k, paint(LIGHT, 58));
            h.on.ring(a, k, 1.0, paint(LIGHT, 190));
        } else if self.over(hit) {
            h.on.round(a, k, paint(EDGE, 15));
        }
        if here == Some(i) && !marked {
            h.on.ring(a, k, 1.0, paint(EDGE, 70));
        }
    }

    fn row(&mut self, h: &mut Hand<'_, '_, '_, '_>, i: usize, t: &Thing, c: Area) {
        self.chosen(h, Area::new(c.x, c.y + 1, c.w, c.h - 2), t.marked, Hit::Thing(i), 7);
        let k = h.by(22);
        h.mark(Area::new(c.x + h.by(8), c.y + (c.h - k) / 2, k, k), t.mark, &t.name);
        let base = h.base(c, Face::Plain, 14);
        let [x1, x2, x3] = columns(&self.p, c);
        h.text(c.x + h.by(40), base, Face::Plain, 14, &t.name, solid(INK), x1 - c.x - h.by(50));
        for (x, to, text) in [(x1, x2, &t.kind), (x2, x3, &t.time), (x3, c.right(), &t.size)] {
            h.text(x, base, Face::Plain, 13, text, solid(SOFT), to - x - h.by(10));
        }
    }

    fn heads(&mut self, h: &mut Hand<'_, '_, '_, '_>, grid: &Grid) {
        let a = Area::new(grid.area.x + grid.edge, self.p.main.y, grid.cell.0, h.by(HEAD));
        let [x1, x2, x3] = columns(&self.p, a);
        let base = h.base(a, Face::Strong, 12);
        for (i, (x, to, text)) in [(a.x + h.by(40), x1, "Name"), (x1, x2, "Kind"), (x2, x3, "Changed"), (x3, a.right(), "Size")].into_iter().enumerate() {
            let lit = self.over(Hit::Column(i)) && i != 1;
            h.text(x, base, Face::Strong, 12, text, solid(if lit { LIGHT } else { FAINT }), to - x);
            if i != 1 {
                self.hits.push((Area::new(x, a.y, to - x, a.h), Hit::Column(i)));
            }
        }
        h.on.fill(Area::new(a.x, a.bottom() - 1, a.w, 1), paint(EDGE, 24));
    }

    fn main(&mut self, h: &mut Hand<'_, '_, '_, '_>) {
        let (s, p) = (self.s, self.p);
        h.on.put(p.main, solid(BACK));
        self.hits.push((p.main, Hit::Blank));
        let (way, count) = match s.looks {
            Looks::Things => (s.way, s.first),
            Looks::Groups => (Way::Tiles, s.tiles.len()),
            Looks::Moments => (Way::List, s.times.len()),
        };
        let mut grid = Grid::new(&p, way, count);
        if s.looks == Looks::Things {
            if way == Way::List {
                self.heads(h, &grid);
            }
            grid.count = usize::MAX;
        }
        let nothing = match s.looks { Looks::Things => s.things.is_empty(), Looks::Groups => s.tiles.is_empty(), Looks::Moments => s.times.is_empty() };
        if nothing {
            h.middle(p.main.grown(-h.by(12)), p.main.y + p.main.h / 2, Face::Plain, 16, &s.empty, solid(FAINT));
        }
        let mut seen = h.on.within(grid.area);
        let mut h = hand_on(&mut seen, h.writer, h.scale);
        let h = &mut h;
        match s.looks {
            Looks::Things => {
                for (n, t) in s.things.iter().enumerate() {
                    let i = s.first + n;
                    let c = grid.place(i, s.top);
                    if h.on.shows(c) {
                        if way == Way::List { self.row(h, i, t, c) } else { self.icon(h, i, t, c) }
                    }
                    self.hits.push((c.common(grid.area), Hit::Thing(i)));
                }
            }
            Looks::Groups => {
                for (i, t) in s.tiles.iter().enumerate() {
                    let c = grid.place(i, s.top).grown(-h.by(5));
                    h.on.round(c, Corners::all(h.size(14)), paint(t.colour, 34));
                    self.chosen(h, c, false, Hit::Group(i), 14);
                    let k = h.by(44);
                    h.mark_on(Area::new(c.x + h.by(14), c.y + (c.h - k) / 2, k, k), Mark::Stars, t.colour);
                    let x = c.x + h.by(70);
                    h.text(x, c.y + c.h / 2 - h.by(2), Face::Strong, 16, &t.name, solid(INK), c.right() - x - h.by(8));
                    h.text(x, c.y + c.h / 2 + h.by(17), Face::Plain, 13, &t.things, solid(SOFT), c.right() - x - h.by(8));
                    self.hits.push((c.common(grid.area), Hit::Group(i)));
                }
            }
            Looks::Moments => {
                for (i, (time, kept)) in s.times.iter().enumerate() {
                    let c = grid.place(i, s.top);
                    self.chosen(h, Area::new(c.x, c.y + 1, c.w, c.h - 2), false, Hit::Moment(i), 7);
                    let base = h.base(c, Face::Plain, 14);
                    let end = c.x + h.by(14) + h.text(c.x + h.by(14), base, Face::Plain, 14, time, solid(INK), c.w - h.by(200));
                    if *kept {
                        h.text(end + h.by(16), base, Face::Plain, 12, "kept by you", solid(MINT), h.by(140));
                    }
                    self.hits.push((c.common(grid.area), Hit::Moment(i)));
                }
            }
        }
        if let Some(b) = s.band {
            h.on.fill(b, paint(LIGHT, 34));
            h.on.ring(b, Corners::all(1.0), 1.0, paint(LIGHT, 150));
        }
    }

    fn sight(&mut self, h: &mut Hand<'_, '_, '_, '_>) {
        let (s, a) = (self.s, self.p.look);
        if a.is_empty() {
            return;
        }
        h.on.put(a, solid(SIDE));
        h.on.fill(Area::new(a.x, a.y, 1, a.h), paint(EDGE, 18));
        let Some(l) = &s.sight else {
            let tips = [("Click", "to look closer"), ("Double-click", "to open"), ("Drag", "to a constellation"), ("Right-click", "for everything else")];
            for (i, (what, does)) in tips.into_iter().enumerate() {
                let y = a.y + a.h / 2 - h.by(40) + i as i32 * h.by(26);
                h.text(a.x + h.by(20), y, Face::Strong, 13, what, solid(FAINT), h.by(84));
                h.text(a.x + h.by(106), y, Face::Plain, 13, does, solid(FAINT), a.w - h.by(112));
            }
            return;
        };
        let inner = a.grown(-h.by(16));
        let top = Area::new(inner.x, inner.y, inner.w, (h.by(170)).min(inner.h / 2));
        match (&l.picture, l.text.is_empty(), &l.mark) {
            (Some(p), _, _) => draw_picture(h, top, p),
            (None, false, _) => {
                h.on.round(top, Corners::all(h.size(8)), paint(0x0B0E1C, 200));
                for (i, t) in l.text.iter().enumerate().take(((top.h - h.by(14)) / h.by(15).max(1)).max(0) as usize) {
                    h.text(top.x + h.by(10), top.y + h.by(20) + i as i32 * h.by(15), Face::Mono, 11, t, solid(SOFT), top.w - h.by(18));
                }
            }
            (None, true, Some((mark, name))) => {
                let k = h.by(92).min(top.h);
                h.mark(Area::new(top.x + (top.w - k) / 2, top.y + (top.h - k) / 2, k, k), *mark, name);
            }
            _ => {}
        }
        let mut y = top.bottom() + h.by(30);
        let (one, two) = cut_in_two(h, 16, &l.title, inner.w);
        for part in [one, two] {
            if !part.is_empty() {
                h.text(inner.x, y, Face::Strong, 16, &part, solid(INK), inner.w);
                y += h.by(20);
            }
        }
        y += h.by(6);
        for (what, how) in &l.facts {
            if y > a.bottom() - h.by(60) {
                break;
            }
            h.text(inner.x, y, Face::Plain, 13, what, solid(FAINT), h.by(68));
            h.text(inner.x + h.by(70), y, Face::Plain, 13, how, solid(SOFT), inner.w - h.by(70));
            y += h.by(19);
        }
        let all = [(l.open, "Open", Hit::Open, LIGHT), (l.restore, "Restore", Hit::Restore, MINT), (l.away, "Throw away", Hit::Away, STOP)];
        let many = all.iter().filter(|b| b.0).count() as i32;
        let wide = (inner.w - h.by(8) * (many - 1).max(0)) / many.max(1);
        for (n, b) in all.iter().filter(|b| b.0).enumerate() {
            self.button(h, Area::new(inner.x + n as i32 * (wide + h.by(8)), inner.bottom() - h.by(34), wide, h.by(34)), b.1, b.2, b.3);
        }
    }

    fn leaf(&mut self, h: &mut Hand<'_, '_, '_, '_>, l: &Leaf) {
        let p = self.p;
        let whole = p.main.around(p.look);
        h.on.put(whole, solid(BACK));
        self.hits.push((whole, Hit::Blank));
        let head = Area::new(whole.x + h.by(22), whole.y + h.by(8), whole.w - h.by(44), h.by(32));
        let mut right = head.right();
        let mut put = |me: &mut Self, h: &mut Hand<'_, '_, '_, '_>, text, hit, c, wide| {
            let a = Area::new(right - h.by(wide), head.y, h.by(wide), head.h);
            right = a.x - h.by(8);
            me.button(h, a, text, hit, c);
        };
        put(self, h, if l.editing { "Keep  Esc" } else { "Close  Esc" }, Hit::Close, if l.editing { MINT } else { EDGE }, 92);
        if !l.editing && !l.fixed && l.picture.is_none() {
            put(self, h, "Change", Hit::Edit, LIGHT, 78);
        }
        let base = h.base(head, Face::Strong, 16);
        h.text(head.x, base, Face::Strong, 16, &l.title, solid(INK), right - head.x);
        let a = leaf_area(&p);
        if let Some(pic) = &l.picture {
            return draw_picture(h, a, pic);
        }
        self.hits.push((a, Hit::Page));
        let (size, wide, tall) = letter(h.writer, h.scale);
        let thin = h.by(2).max(2);
        let mut part = h.on.within(a);
        for (i, row) in l.rows.iter().enumerate() {
            let y = a.y + i as i32 * tall + round(size);
            let mut x = 0usize;
            for c in row.chars() {
                let mut b = [0; 4];
                if c == '\t' {
                    x += 4 - x % 4;
                    continue;
                }
                if c != ' ' {
                    h.writer.write(&mut part, a.x as f32 + x as f32 * wide, y, Face::Mono, size, c.encode_utf8(&mut b), solid(INK));
                }
                x += 1;
            }
        }
        if let Some((row, col)) = l.cursor {
            part.put(Area::new(a.x + round(col as f32 * wide), a.y + row as i32 * tall + thin, thin, tall - 2 * thin), solid(LIGHT));
        }
        if l.part.1 > 0 {
            let track = Area::new(whole.right() - h.by(8), a.y, h.by(4), a.h);
            let long = (track.h as i64 * a.h as i64 / (l.part.1 as i64).max(1)).max(h.by(20) as i64).min(track.h as i64) as i32;
            let y = track.y + ((track.h - long) as i64 * l.part.0 as i64 / (l.part.1 as i64).max(1)) as i32;
            h.on.round(Area::new(track.x, y.min(track.bottom() - long), track.w, long), Corners::all(h.size(2)), paint(EDGE, 60));
        }
    }

    fn past(&mut self, h: &mut Hand<'_, '_, '_, '_>, count: usize, at: usize, label: &str) {
        let a = self.p.past;
        if a.is_empty() {
            return;
        }
        h.on.put(a, solid(PAST));
        h.on.fill(Area::new(a.x, a.y, a.w, 1), paint(VIOLET, 60));
        let s = Slider::new(&self.p, count);
        h.text(a.x + h.by(16), a.y + h.by(24), Face::Strong, 13, "The desk as it was", solid(VIOLET), h.by(130));
        h.text(a.x + h.by(16), a.y + h.by(43), Face::Plain, 12, if count == 0 { "no moments yet" } else { "drag to look back" }, solid(FAINT), h.by(130));
        h.on.round(s.track, Corners::all(h.size(2)), paint(EDGE, 50));
        for i in 0..=count {
            let x = s.place(i);
            h.on.round(Area::new(x - h.by(2), s.track.y - h.by(2), h.by(4), s.track.h + h.by(4)), Corners::all(h.size(2)), paint(if i == 0 { GLOW } else { EDGE }, 150));
        }
        let x = s.place(at);
        let knob = Area::new(x - h.by(8), s.track.y + s.track.h / 2 - h.by(8), h.by(16), h.by(16));
        h.on.round(knob, Corners::all(knob.w as f32), solid(if at == 0 { GLOW } else { VIOLET }));
        h.on.ring(knob, Corners::all(knob.w as f32), h.size(2), solid(INK));
        let wide = h.wide(Face::Plain, 13, label);
        let from = (x - wide / 2).clamp(s.track.x, (s.track.right() + h.by(40) - wide).max(s.track.x));
        h.text(from, a.y + h.by(20), Face::Plain, 13, label, solid(INK), wide + 4);
        h.text(s.track.right() + h.by(16), s.track.y + h.by(7), Face::Plain, 13, "now", solid(SOFT), h.by(46));
        self.hits.push((Area::new(s.track.x - h.by(20), a.y, s.track.w + h.by(80), a.h), Hit::Slider));
    }

    fn foot(&mut self, h: &mut Hand<'_, '_, '_, '_>) {
        let (s, a) = (self.s, self.p.foot);
        h.on.put(a, solid(BAR));
        h.on.fill(Area::new(a.x, a.y, a.w, 1), paint(EDGE, 22));
        let base = h.base(a, Face::Plain, 14);
        let mut right = a.right() - h.by(14);
        if !s.words.is_empty() && s.line.is_empty() {
            let wide = (h.wide(Face::Mono, 13, &s.words) + h.by(18)).min(a.w / 2);
            let chip = Area::new(right - wide, a.y + h.by(6), wide, a.h - h.by(12));
            h.on.round(chip, Corners::all(h.size(7)), paint(LIGHT, 40));
            h.text(chip.x + h.by(9), h.base(chip, Face::Mono, 13), Face::Mono, 13, &s.words, solid(LIGHT), wide - h.by(16));
            let lead = h.wide(Face::Plain, 12, "in words");
            right = chip.x - h.by(8) - lead;
            h.text(right, base, Face::Plain, 12, "in words", solid(FAINT), lead + 2);
            right -= h.by(16);
        }
        let (text, c) = if !s.line.is_empty() { (&s.says, if s.warns { STOP } else { SOFT }) } else { (&s.message, if s.bad { STOP } else { SOFT }) };
        let (mut x, k) = (a.x + h.by(16), h.by(18));
        let text = match text.strip_prefix('♪') {
            Some(name) => {
                h.mark(Area::new(x, a.y + (a.h - k) / 2, k, k), Mark::Song, "");
                x += k + h.by(9);
                name.trim_start()
            }
            None => text,
        };
        h.text(x, base, Face::Plain, 14, text, solid(c), right - x);
    }

    fn menu(&mut self, h: &mut Hand<'_, '_, '_, '_>, whole: Area, m: &Menu) {
        let row = h.by(32);
        let label = m.choices.iter().map(|c| h.wide(Face::Plain, 14, &c.label)).max().unwrap_or(0);
        let said = m.choices.iter().map(|c| h.wide(Face::Mono, 12, &c.words)).max().unwrap_or(0).min(h.by(230));
        let (w, tall) = (label + said + h.by(58), row * m.choices.len() as i32 + h.by(12));
        let a = Area::new(m.at.0.min(whole.w - w - h.by(6)).max(0), m.at.1.min(whole.h - tall - h.by(6)).max(0), w, tall);
        self.hits.push((whole, Hit::Blank));
        h.panel(a, 11, 252);
        for (i, c) in m.choices.iter().enumerate() {
            let r = Area::new(a.x + h.by(6), a.y + h.by(6) + i as i32 * row, a.w - h.by(12), row);
            if m.chosen == i {
                h.on.round(r, Corners::all(h.size(7)), paint(if c.warns { STOP } else { LIGHT }, 56));
            }
            let base = h.base(r, Face::Plain, 14);
            h.text(r.x + h.by(11), base, Face::Plain, 14, &c.label, solid(if c.warns { STOP } else { INK }), label + 4);
            let wide = h.wide(Face::Mono, 12, &c.words).min(said);
            h.text(r.right() - h.by(11) - wide, base, Face::Mono, 12, &c.words, solid(FAINT), wide + 2);
            self.hits.push((r, Hit::Menu(i)));
        }
    }
}

fn hand_on<'c, 'p, 'w, 'l>(on: &'c mut Canvas<'p>, writer: &'w mut Writer<'l>, scale: u16) -> Hand<'c, 'p, 'w, 'l> {
    Hand { on, writer, scale }
}

fn columns(p: &Plan, a: Area) -> [i32; 3] {
    let (kind, time, size) = (p.by(96), p.by(150), p.by(78));
    let right = a.right();
    if a.w < p.by(420) { [right - size, right - size, right - size] } else { [right - size - time - kind, right - size - time, right - size] }
}

/// Draws the whole window and tells where things that can be clicked are.
pub fn draw(on: &mut Canvas<'_>, writer: &mut Writer<'_>, plan: &Plan, s: &Scene) -> Hits {
    let mut h = hand(on, writer, plan.scale);
    let h = &mut h;
    let whole = plan.bar.around(plan.foot);
    let mut l = Look { s, p: *plan, hits: Hits::new() };
    match &s.leaf {
        Some(leaf) => l.leaf(h, leaf),
        None => {
            l.main(h);
            l.sight(h);
        }
    }
    l.side(h);
    if let Some((count, at, label)) = &s.past {
        l.past(h, *count, *at, label);
    }
    l.foot(h);
    l.bar(h);
    if let Some((x, y, text)) = &s.drag {
        let wide = h.wide(Face::Strong, 13, text) + h.by(28);
        let a = Area::new(x + h.by(12), y + h.by(10), wide, h.by(30));
        h.panel(a, 9, 245);
        h.text(a.x + h.by(14), h.base(a, Face::Strong, 13), Face::Strong, 13, text, solid(INK), wide);
    }
    if let Some(m) = &s.menu {
        l.menu(h, whole, m);
    }
    l.hits.retain(|h| !h.0.is_empty());
    l.hits
}

#[cfg(test)]
mod tests {
    use super::*;
    use canvas::paint::Sheet;
    use canvas::{LETTERS, Letters};

    pub fn scene(way: Way) -> Scene {
        let thumb = Arc::new(Picture { w: 90, h: 60, pixels: (0..5400).map(|i| 0xFF00_0000 | (i % 90 * 2) << 16 | (i / 90 * 4) << 8 | 0x80).collect() });
        let names = ["harbour at dawn.png", "notes from the sea.txt", "nethack", "comet-tail.wav", "a name without any space at all, and too long.txt", "greeter.moon", "tidy.routine", "photos.bundle", "x", "raw.dat", "old film.mp4"];
        let marks = [Mark::Picture, Mark::Page, Mark::Letter('N'), Mark::Song, Mark::Page, Mark::Moon, Mark::Routine, Mark::Box, Mark::Letter('X'), Mark::Data, Mark::Film];
        let row = |place, label: &str, count, colour, here| Row { place, label: label.into(), count, colour, here };
        Scene {
            way,
            title: "Everything".into(),
            count: "11 things".into(),
            things: names.iter().zip(marks).enumerate().map(|(i, (n, mark))| Thing { name: (*n).into(), mark, marked: i == 1 || i == 3, kind: "page".into(), size: "12 KiB".into(), time: "today 14:05".into(), thumb: (i == 0).then(|| thumb.clone()) }).collect(),
            rows: vec![row(Place::Desk, "Everything", 11, GLOW, true), row(Place::Line, "CONSTELLATIONS", 0, 0, false), row(Place::Group(0), "trip", 4, MINT, false), row(Place::Group(1), "a constellation with a long name", 120, STOP, false), row(Place::New, "new constellation", 0, 0, false), row(Place::Line, "KINDS", 0, 0, false), row(Place::Sort(0), "pages", 3, LIGHT, false), row(Place::Gone, "Thrown away", 2, STOP, false)],
            cursor: Some(3),
            message: "2 things are in trip now".into(),
            words: "2 4 into trip".into(),
            sight: Some(Sight { picture: Some(thumb), title: "harbour at dawn.png".into(), facts: vec![("kind".into(), "picture".into()), ("shines in".into(), "trip, sea".into())], open: true, away: true, ..Sight::default() }),
            ..Scene::default()
        }
    }

    fn drawn(size: (i32, i32), scale: u16, s: &Scene) -> (Plan, Hits, Vec<u32>) {
        let letters = Letters::open(LETTERS).unwrap();
        let mut writer = Writer::new(letters);
        let plan = Plan::new(size, scale, s.past.is_some(), true);
        let mut sheet = Sheet::new(size.0, size.1, 0);
        let hits = draw(&mut sheet.canvas(), &mut writer, &plan, s);
        (plan, hits, sheet.pixels)
    }

    fn keep(name: &str, size: (i32, i32), pixels: &[u32]) {
        let Ok(dir) = std::env::var("DESK_PICTURES") else { return };
        let mut out = format!("P6\n{} {}\n255\n", size.0, size.1).into_bytes();
        pixels.iter().for_each(|p| out.extend([(p >> 16) as u8, (p >> 8) as u8, *p as u8]));
        std::fs::write(format!("{dir}/{name}.ppm"), out).unwrap();
    }

    fn scenes() -> Vec<(&'static str, Scene)> {
        let icons = scene(Way::Icons);
        let menu = Menu { at: (380, 260), choices: [("Open", "2"), ("Rename…", "2 as …"), ("Put into trip", "2 into trip"), ("Throw away", "2 away")].iter().map(|(l, w)| Choice { label: (*l).into(), words: (*w).into(), warns: *l == "Throw away" }).collect(), chosen: 2 };
        vec![
            ("icons", Scene { over: Some(Hit::Thing(2)), ..icons.clone() }),
            ("list", scene(Way::List)),
            ("menu", Scene { menu: Some(menu), ..icons.clone() }),
            ("drag", Scene { drag: Some((150, 170, "2 things".into())), drop: Some(Hit::Row(2)), ..icons.clone() }),
            ("typing", Scene { line: "2 into tr".into(), caret: 6, ghost: "ip".into(), says: "put notes from the sea.txt into trip".into(), ..icons.clone() }),
            ("past", Scene { in_past: true, title: "The past".into(), past: Some((6, 2, "yesterday 21:40".into())), band: Some(Area::new(300, 200, 200, 150)), ..icons.clone() }),
            ("groups", Scene { looks: Looks::Groups, tiles: (0..5).map(|i| Tile { name: format!("group {i}"), things: "4 things".into(), colour: 0x7ED9A7 }).collect(), ..icons.clone() }),
            ("moments", Scene { looks: Looks::Moments, times: (0..5).map(|i| (format!("yesterday 1{i}:00"), i == 2)).collect(), ..icons.clone() }),
            ("page", Scene { leaf: Some(Leaf { title: "notes from the sea.txt".into(), rows: vec!["The sea was calm.".into(), "\ttab and more".into(), "caf\u{e9}".into()], cursor: Some((1, 4)), editing: true, part: (3, 900), ..Leaf::default() }), ..icons.clone() }),
            ("empty", Scene { things: Vec::new(), sight: None, empty: "There is nothing here yet.".into(), ..icons }),
        ]
    }

    #[test]
    fn every_look_draws_at_every_size() {
        for (name, s) in scenes() {
            for (size, scale) in [((1000, 640), 100), ((560, 300), 100), ((300, 200), 100), ((90, 70), 100), ((1700, 1000), 150), ((1920, 1100), 200)] {
                let (_, hits, pixels) = drawn(size, scale, &s);
                assert!(hits.iter().all(|h| h.0.w >= 0 && h.0.h >= 0), "{name} {size:?}");
                if size == (1000, 640) {
                    keep(name, size, &pixels);
                }
            }
        }
    }

    #[test]
    fn what_is_seen_can_be_clicked() {
        for way in [Way::Icons, Way::List] {
            let s = scene(way);
            let (plan, hits, _) = drawn((1000, 640), 100, &s);
            let grid = Grid::new(&plan, way, s.things.len());
            for i in 0..s.things.len() {
                let p = grid.place(i, 0);
                assert_eq!(hit(&hits, p.x + p.w / 2, p.y + p.h / 2), Some(Hit::Thing(i)));
            }
            for want in [Hit::Back, Hit::Icons, Hit::List, Hit::Clock, Hit::Switch, Hit::Open, Hit::Away, Hit::Row(0), Hit::Row(2), Hit::Row(7), Hit::Field(0)] {
                assert!(hits.iter().any(|(a, h)| *h == want && hit(&hits, a.x + a.w / 2, a.y + a.h / 2) == Some(want)), "{want:?}");
            }
            assert!(!hits.iter().any(|h| matches!(h.1, Hit::Row(1) | Hit::Row(5))));
        }
    }

    #[test]
    fn an_open_menu_covers_everything_else() {
        let (_, s) = scenes().into_iter().find(|s| s.0 == "menu").unwrap();
        let (_, hits, _) = drawn((1000, 640), 100, &s);
        assert_eq!(hit(&hits, 30, 30), Some(Hit::Blank));
        assert_eq!((0..4).filter(|&i| hits.iter().any(|h| h.1 == Hit::Menu(i))).count(), 4);
        let low = Scene { menu: Some(Menu { at: (995, 635), ..s.menu.clone().unwrap() }), ..s };
        let (_, hits, _) = drawn((1000, 640), 100, &low);
        assert!(hits.iter().filter(|h| matches!(h.1, Hit::Menu(_))).all(|h| h.0.right() <= 1000 && h.0.bottom() <= 640));
    }

    #[test]
    fn a_click_in_the_line_goes_between_letters() {
        let s = Scene { line: "héllo".into(), caret: 0, ..scene(Way::Icons) };
        let (_, hits, _) = drawn((1000, 640), 100, &s);
        let mut seen: Vec<usize> = hits.iter().filter_map(|h| if let Hit::Field(n) = h.1 { Some(n) } else { None }).collect();
        seen.dedup();
        assert!(seen.iter().all(|&n| s.line.is_char_boundary(n)) && seen.contains(&6) && seen.contains(&1));
    }
}
