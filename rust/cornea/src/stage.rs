use crate::look::{self, Look, Pointer};
use crate::motion::{Box, Glide, Motion, View};
use crate::sense::{Kind, SURE, Sense, TOUCHPAD, TOUCHSCREEN};
use crate::touch::{Act, Finger, Touch};
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{Canvas, Sheet, paint, solid};
use canvas::path::{floor, round};
use canvas::shapes::Corners;
use canvas::talk::{Ask, HELD_ALT, HELD_CTRL, HELD_STAR, How, Key, Say, Seat, Shape, Step, Tell, Touch as Point};
use canvas::{Area, Areas, Face, Writer};

pub type Id = u32;

pub const MOST_WINDOWS: usize = 48;
const MOST_TURNS: u32 = 1 << 30;
pub const SCALES: [u16; 6] = [100, 125, 150, 175, 200, 250];

const MS: u64 = 1_000_000;
const OPENING: u64 = 180;
const FILLING: u64 = 200;
const LEAVING: u64 = 130;
const DOUBLE: u64 = 400 * MS;
const PATIENCE: u64 = 1000 * MS;
const LEAST: (i32, i32) = (140, 60);
const SEAT_VERSION: u8 = 1;

const LEFT: u8 = 1;
const RIGHT: u8 = 2;
const TOP: u8 = 4;
const BOTTOM: u8 = 8;

mod code {
    pub const W: u16 = 0x1A;
    pub const ZERO: u16 = 0x27;
    pub const TAB: u16 = 0x2B;
    pub const ESCAPE: u16 = 0x29;
    pub const MINUS: u16 = 0x2D;
    pub const PLUS: u16 = 0x2E;
    pub const F4: u16 = 0x3D;
    pub const RIGHT: u16 = 0x4F;
    pub const LEFT: u16 = 0x50;
    pub const DOWN: u16 = 0x51;
    pub const UP: u16 = 0x52;
    pub const LEFT_ALT: u16 = 0xE2;
    pub const LEFT_STAR: u16 = 0xE3;
    pub const RIGHT_ALT: u16 = 0xE6;
    pub const RIGHT_STAR: u16 = 0xE7;
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Fill {
    Free = 0,
    Whole = 1,
    Left = 2,
    Right = 3,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Knob {
    Close,
    Whole,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Part {
    Body,
    Bar,
    Knob(Knob),
    Edge(u8),
}

#[derive(Clone, Copy, Debug, PartialEq)]
enum Hold {
    Nothing,
    Body(Id),
    Knob(Id, Knob),
    Move { id: Id, grab: (i32, i32), from: (i32, i32), going: bool },
    Size { id: Id, edge: u8, body: Area, from: (i32, i32) },
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Out {
    Tell(Id, Tell),
    Drop(Id),
}

pub struct Window {
    id: Id,
    title: String,
    sheet: Sheet,
    body: Area,
    free: Area,
    fill: Fill,
    told: (i32, i32),
    waiting: bool,
    next: Option<(i32, i32)>,
    least: (i32, i32),
    most: (i32, i32),
    shape: Shape,
    soon: bool,
    shown: bool,
    leaving: bool,
    fresh: bool,
    motion: Option<Motion>,
    shot: Option<Sheet>,
    seen: Area,
    turn: u32,
    seat: Seat,
    asked: Option<u64>,
}

struct Switch {
    list: Vec<Id>,
    at: usize,
}

pub struct Stage<'a> {
    screen: Area,
    look: Look,
    writer: Writer<'a>,
    sky: Sheet,
    windows: Vec<Window>,
    front: Option<Id>,
    next_id: Id,
    turn: u32,
    damage: Areas,
    now: u64,
    pointer: (f32, f32),
    pointers: Vec<(Shape, Pointer)>,
    shape: Shape,
    pointed: Area,
    visible: bool,
    over: Option<Id>,
    knob: Option<(Id, Knob)>,
    hold: Hold,
    buttons: u32,
    click: (u64, u8, (i32, i32), u8),
    held: u8,
    star: bool,
    down: Vec<(u16, Id)>,
    touch: Touch,
    fingers: Vec<Finger>,
    screen_touch: bool,
    coast: (f32, f32),
    glide: Glide,
    ghost: Option<(Fill, Motion)>,
    switch: Option<Switch>,
    pub out: Vec<Out>,
}

fn within(v: i32, least: i32, most: i32) -> i32 {
    v.min(most).max(least)
}

fn half(v: i32) -> [u8; 2] {
    (v.clamp(i16::MIN as i32, u16::MAX as i32) as u16).to_le_bytes()
}

impl Window {
    fn opaque(&self, frame: Area, r: i32, area: Area) -> bool {
        if !self.shown || self.motion.is_some() {
            return false;
        }
        let r = if self.fill == Fill::Whole { 0 } else { r };
        Area::new(frame.x, frame.y + r, frame.w, frame.h - 2 * r).covers(area) || Area::new(frame.x + r, frame.y, frame.w - 2 * r, frame.h).covers(area)
    }

    fn usable(&self) -> bool {
        self.shown && !self.leaving
    }
}

impl<'a> Stage<'a> {
    pub fn new(w: i32, h: i32, scale: u16, writer: Writer<'a>) -> Stage<'a> {
        let screen = Area::new(0, 0, w, h);
        let mut damage = Areas::new();
        damage.add(screen);
        Stage {
            screen,
            look: Look::new(scale),
            writer,
            sky: look::sky(w, h),
            windows: Vec::new(),
            front: None,
            next_id: 1,
            turn: 1,
            damage,
            now: 0,
            pointer: (w as f32 / 2.0, h as f32 / 2.0),
            pointers: Vec::new(),
            shape: Shape::Arrow,
            pointed: Area::NONE,
            visible: true,
            over: None,
            knob: None,
            hold: Hold::Nothing,
            buttons: 0,
            click: (0, 0, (0, 0), 0),
            held: 0,
            star: false,
            down: Vec::new(),
            touch: Touch::default(),
            fingers: Vec::new(),
            screen_touch: false,
            coast: (0.0, 0.0),
            glide: Glide::default(),
            ghost: None,
            switch: None,
            out: Vec::new(),
        }
    }

    pub fn scale_for(h: i32) -> u16 {
        match h {
            ..1300 => 100,
            1300..1800 => 150,
            _ => 200,
        }
    }

    pub fn is_empty(&self) -> bool {
        self.windows.is_empty()
    }

    pub fn len(&self) -> usize {
        self.windows.len()
    }

    fn find(&self, id: Id) -> Option<usize> {
        self.windows.iter().position(|w| w.id == id)
    }

    fn tell(&mut self, id: Id, tell: Tell) {
        if self.windows.iter().any(|w| w.id == id && !w.leaving) {
            self.out.push(Out::Tell(id, tell));
        }
    }

    fn frame_of(&self, body: Area) -> Area {
        Area::new(body.x, body.y - self.look.bar, body.w, body.h + self.look.bar)
    }

    fn frame(&self, i: usize) -> Area {
        self.frame_of(self.windows[i].body)
    }

    fn view(&self, i: usize) -> View {
        match &self.windows[i].motion {
            Some(m) => m.view(self.now),
            None => View { at: self.frame(i), alpha: 255 },
        }
    }

    fn outer(&self, frame: Area) -> Area {
        frame.around(frame.moved(0, self.look.drop).grown(self.look.soft))
    }

    fn refresh(&mut self, i: usize) {
        let now = if self.windows[i].shown { self.outer(self.view(i).at) } else { Area::NONE };
        let was = core::mem::replace(&mut self.windows[i].seen, now);
        self.damage.add(was);
        self.damage.add(now);
    }

    fn place(&self, fill: Fill, free: Area) -> Area {
        let (s, gap, bar) = (self.screen, self.look.gap, self.look.bar);
        let side = (s.w - 3 * gap) / 2;
        let tall = s.h - 2 * gap - bar;
        match fill {
            Fill::Free => free,
            Fill::Whole => Area::new(0, bar, s.w, s.h - bar),
            Fill::Left => Area::new(gap, gap + bar, side, tall),
            Fill::Right => Area::new(s.w - gap - side, gap + bar, side, tall),
        }
    }

    fn fitted(&self, a: Area, least: (i32, i32), most: (i32, i32)) -> Area {
        let (s, bar) = (self.screen, self.look.bar);
        let (w, h) = (within(a.w, least.0, most.0.min(s.w).max(least.0)), within(a.h, least.1, most.1.min(s.h - bar).max(least.1)));
        let keep = self.look.by(60);
        Area::new(within(a.x, keep - w, s.w - keep), within(a.y, bar, (s.h - self.look.gap).max(bar)), w, h)
    }

    pub fn open(&mut self, ask: &Ask) -> Option<Id> {
        if self.windows.len() >= MOST_WINDOWS {
            return None;
        }
        let id = self.next_id;
        self.next_id += 1;
        let (s, look) = (self.screen, self.look);
        let least = (look.by(LEAST.0), look.by(LEAST.1));
        let most = (i32::MAX, i32::MAX);
        let size = (look.by(ask.w as i32).min(s.w - 2 * look.gap), look.by(ask.h as i32).min(s.h - 2 * look.gap - look.bar));
        let shift = (self.windows.iter().filter(|w| !w.leaving).count() as i32 % 7) * look.by(30);
        let middle = Area::new((s.w - size.0) / 2 + shift, (s.h - size.1 + look.bar) / 2 + shift - look.by(20), size.0, size.1);
        let (free, fill, turn) = self.seated(&ask.seat).unwrap_or((middle, Fill::Free, u32::MAX));
        let free = self.fitted(free, least, most);
        let body = self.place(fill, free);
        let place = if turn == u32::MAX { self.next_turn() } else { turn };
        self.turn = self.turn.max(place);
        let w = Window {
            id,
            title: ask.title.clone(),
            sheet: Sheet::default(),
            body,
            free,
            fill,
            told: (body.w, body.h),
            waiting: true,
            next: None,
            least,
            most,
            shape: Shape::Arrow,
            soon: false,
            shown: false,
            leaving: false,
            fresh: turn == u32::MAX,
            motion: None,
            shot: None,
            seen: Area::NONE,
            turn: place,
            seat: [0; 16],
            asked: None,
        };
        let at = self.windows.iter().position(|o| o.turn > place).unwrap_or(self.windows.len());
        self.windows.insert(at, w);
        let seat = self.seat(at);
        self.windows[at].seat = seat;
        self.tell(id, Tell::Open { w: body.w as u16, h: body.h as u16, scale: look.scale, seat });
        Some(id)
    }

    fn seat(&self, i: usize) -> Seat {
        let w = &self.windows[i];
        let mut s = [0; 16];
        s[0] = SEAT_VERSION;
        s[1] = w.fill as u8;
        s[2..4].copy_from_slice(&self.look.scale.to_le_bytes());
        for (k, v) in [w.free.x, w.free.y, w.free.w, w.free.h].into_iter().enumerate() {
            s[4 + 2 * k..6 + 2 * k].copy_from_slice(&half(v));
        }
        s[12..].copy_from_slice(&w.turn.to_le_bytes());
        s
    }

    fn seated(&self, s: &Seat) -> Option<(Area, Fill, u32)> {
        let word = |at: usize| u16::from_le_bytes([s[at], s[at + 1]]);
        let fill = *[Fill::Free, Fill::Whole, Fill::Left, Fill::Right].get(s[1] as usize)?;
        let turn = u32::from_le_bytes([s[12], s[13], s[14], s[15]]);
        if s[0] != SEAT_VERSION || word(2) != self.look.scale || word(8) == 0 || word(10) == 0 || turn > self.turn.saturating_add(1 << 20) {
            return None;
        }
        Some((Area::new(word(4) as i16 as i32, word(6) as i16 as i32, word(8) as i32, word(10) as i32), fill, turn))
    }

    /// Counts on. When programs that made up their seats drove the count too far, it begins again with the windows in the same order.
    fn next_turn(&mut self) -> u32 {
        if self.turn >= MOST_TURNS {
            for i in 0..self.windows.len() {
                self.windows[i].turn = i as u32 + 1;
                self.tell_seat(i);
            }
            self.turn = self.windows.len() as u32;
        }
        self.turn += 1;
        self.turn
    }

    fn tell_seat(&mut self, i: usize) {
        let seat = self.seat(i);
        if seat != self.windows[i].seat {
            self.windows[i].seat = seat;
            let id = self.windows[i].id;
            self.tell(id, Tell::Seat(seat));
        }
    }

    fn tell_size(&mut self, i: usize) {
        let w = &mut self.windows[i];
        let size = (w.body.w, w.body.h);
        if w.waiting || w.leaving || size == w.told {
            return;
        }
        w.told = size;
        w.waiting = true;
        let id = w.id;
        self.tell(id, Tell::Size { w: size.0 as u16, h: size.1 as u16, scale: self.look.scale });
    }

    pub fn say(&mut self, id: Id, say: Say, read: &mut dyn FnMut(usize, &mut [u32])) {
        let Some(i) = self.find(id).filter(|&i| !self.windows[i].leaving) else { return };
        if matches!(say, Say::Done { .. } | Say::Title(_)) {
            let list = self.switch_area();
            self.damage.add(list);
        }
        match say {
            Say::Sheet { w, h } => self.windows[i].next = Some((w as i32, h as i32)),
            Say::Done { turn, areas } => {
                self.done(i, &areas, read);
                self.tell(id, Tell::Back { turn });
            }
            Say::Title(title) => {
                self.windows[i].title = title;
                self.windows[i].shot = None;
                if self.windows[i].shown {
                    let f = self.frame(i);
                    self.damage.add(Area::new(f.x, f.y, f.w, self.look.bar));
                }
            }
            Say::Limits { least, most } => {
                let look = self.look;
                let side = |v: u16, or: i32| if v == 0 { or } else { look.by(v as i32) };
                let w = &mut self.windows[i];
                w.least = (side(least.0, 0).max(look.by(LEAST.0)), side(least.1, 0).max(look.by(LEAST.1)));
                w.most = (side(most.0, i32::MAX).max(w.least.0), side(most.1, i32::MAX).max(w.least.1));
            }
            Say::Shape(shape) => {
                self.windows[i].shape = shape;
                self.look_at_pointer();
            }
            Say::Soon => self.windows[i].soon = true,
        }
    }

    fn done(&mut self, i: usize, areas: &[Area], read: &mut dyn FnMut(usize, &mut [u32])) {
        let size = self.windows[i].next.take();
        let whole = [Area::new(0, 0, i32::MAX, i32::MAX)];
        let changed = size.filter(|&s| s != (self.windows[i].sheet.w, self.windows[i].sheet.h));
        let areas = if let Some((w, h)) = changed {
            self.windows[i].sheet = Sheet::new(w, h, 0);
            &whole
        } else {
            areas
        };
        let body = self.windows[i].body;
        if self.windows[i].sheet.pixels.is_empty() {
            return;
        }
        let still = self.windows[i].motion.is_none() && self.windows[i].shown;
        let sheet = &mut self.windows[i].sheet;
        let mut fresh = Areas::new();
        for a in areas {
            let a = a.common(sheet.area());
            for y in a.y..a.bottom() {
                let at = (y * sheet.w + a.x) as usize;
                read(at, &mut sheet.pixels[at..at + a.w as usize]);
            }
            fresh.add(a);
        }
        self.windows[i].shot = None;
        if still && changed.is_none() {
            fresh.list().iter().for_each(|a| self.damage.add(a.moved(body.x, body.y).common(body)));
        }
        if changed.is_some() {
            self.resized(i);
        } else if !still && self.windows[i].shown {
            self.refresh(i);
        }
        if !self.windows[i].shown {
            self.appear(i);
        }
    }

    fn resized(&mut self, i: usize) {
        let w = &mut self.windows[i];
        let size = (w.sheet.w, w.sheet.h);
        let obeyed = size == w.told;
        w.waiting = false;
        let sizing = matches!(self.hold, Hold::Size { id, .. } if id == w.id);
        if !obeyed && w.fill == Fill::Free && !sizing && (w.body.w, w.body.h) == w.told {
            (w.body.w, w.body.h) = size;
            (w.free.w, w.free.h) = size;
            w.told = size;
        } else if !obeyed {
            w.told = (w.body.w, w.body.h);
        }
        self.refresh(i);
        self.tell_size(i);
        self.tell_seat(i);
    }

    fn appear(&mut self, i: usize) {
        let frame = self.frame(i);
        let w = &mut self.windows[i];
        w.shown = true;
        w.motion = Some(Motion::new(Box::shrunk(frame, 0.94), Box::of(frame), (0.0, 1.0), self.now, OPENING));
        let id = w.id;
        self.refresh(i);
        let latest = self.windows.iter().filter(|w| w.usable()).map(|w| w.turn).max();
        if self.windows[i].fresh {
            self.bring(id);
        } else if latest == Some(self.windows[i].turn) {
            self.set_front(id);
        }
        self.look_at_pointer();
    }

    pub fn gone(&mut self, id: Id) {
        let Some(i) = self.find(id) else { return };
        if self.windows[i].leaving {
            return;
        }
        self.down.retain(|k| k.1 != id);
        if self.over == Some(id) {
            self.over = None;
        }
        if self.knob.is_some_and(|k| k.0 == id) {
            self.knob = None;
        }
        if matches!(self.hold, Hold::Body(o) | Hold::Knob(o, _) | Hold::Move { id: o, .. } | Hold::Size { id: o, .. } if o == id) {
            self.hold = Hold::Nothing;
            self.drop_ghost();
        }
        if let Some(s) = &mut self.switch {
            s.list.retain(|&o| o != id);
            s.at = s.at.min(s.list.len().saturating_sub(1));
            let a = self.switch_area();
            self.damage.add(a);
        }
        if self.front == Some(id) {
            self.front = None;
        }
        if !self.windows[i].shown {
            self.windows.remove(i);
        } else {
            let (at, now) = (self.view(i).at, self.now);
            let w = &mut self.windows[i];
            w.leaving = true;
            w.motion = Some(Motion::new(Box::of(at), Box::shrunk(at, 0.95), (1.0, 0.0), now, LEAVING));
            self.refresh(i);
        }
        if self.front.is_none() {
            if let Some(next) = self.windows.iter().rev().find(|w| w.usable()).map(|w| w.id) {
                self.bring(next);
            }
        }
        self.look_at_pointer();
    }

    fn bring(&mut self, id: Id) {
        let Some(i) = self.find(id) else { return };
        if self.front == Some(id) && i + 1 == self.windows.len() {
            return;
        }
        self.set_front(id);
        let mut w = self.windows.remove(i);
        self.next_turn();
        w.turn = self.turn;
        w.shot = None;
        self.windows.push(w);
        let last = self.windows.len() - 1;
        self.refresh(last);
        self.tell_seat(last);
    }

    fn set_front(&mut self, id: Id) {
        let old = self.front.replace(id);
        if old == Some(id) {
            return;
        }
        for (id, front) in old.map(|id| (id, false)).into_iter().chain([(id, true)]) {
            self.let_keys_go(id);
            if let Some(i) = self.find(id) {
                self.windows[i].shot = None;
                self.refresh(i);
                self.tell(id, Tell::Front(front));
            }
        }
    }

    pub fn pointer(&self) -> (i32, i32) {
        self.spot()
    }

    pub fn start_at(&mut self, x: i32, y: i32) {
        self.pointer = (within(x, 0, self.screen.w - 1) as f32, within(y, 0, self.screen.h - 1) as f32);
    }

    fn let_keys_go(&mut self, id: Id) {
        let held = self.held;
        let codes: Vec<u16> = self.down.iter().filter(|k| k.1 == id).map(|k| k.0).collect();
        self.down.retain(|k| k.1 != id);
        for code in codes {
            self.tell(id, Tell::Key(Key { code, how: How::Up, held, sym: 0, letter: 0 }));
        }
    }

    fn set_fill(&mut self, i: usize, fill: Fill) {
        if self.windows[i].fill == fill {
            return;
        }
        let from = self.view(i).at;
        if self.windows[i].fill == Fill::Free {
            self.windows[i].free = self.windows[i].body;
        }
        self.windows[i].fill = fill;
        let (free, least, most) = (self.windows[i].free, self.windows[i].least, self.windows[i].most);
        let body = self.place(fill, self.fitted(free, least, most));
        self.windows[i].body = body;
        self.windows[i].motion = Some(Motion::new(Box::of(from), Box::of(self.frame(i)), (1.0, 1.0), self.now, FILLING));
        self.refresh(i);
        self.tell_size(i);
        self.tell_seat(i);
        self.look_at_pointer();
    }

    fn close(&mut self, id: Id) {
        let Some(i) = self.find(id) else { return };
        match self.windows[i].asked {
            Some(at) if self.now > at + PATIENCE => {
                self.tell(id, Tell::Ended(String::from("closed")));
                self.out.push(Out::Drop(id));
                self.gone(id);
            }
            Some(_) => {}
            None => {
                self.windows[i].asked = Some(self.now);
                self.tell(id, Tell::Close);
            }
        }
    }

    fn set_scale(&mut self, scale: u16) {
        let old = self.look.scale;
        if scale == old {
            return;
        }
        self.look = Look::new(scale);
        self.pointers.clear();
        let by = |v: i32| (v as i64 * scale as i64 / old as i64) as i32;
        for i in 0..self.windows.len() {
            let w = &self.windows[i];
            let free = Area::new(w.free.x, w.free.y, by(w.free.w), by(w.free.h));
            let (least, most) = ((by(w.least.0), by(w.least.1)), (if w.most.0 == i32::MAX { i32::MAX } else { by(w.most.0) }, if w.most.1 == i32::MAX { i32::MAX } else { by(w.most.1) }));
            let free = self.fitted(free, least, most);
            let body = self.place(w.fill, free);
            let w = &mut self.windows[i];
            (w.free, w.body, w.least, w.most, w.shot, w.waiting) = (free, body, least, most, None, false);
            w.told = (0, 0);
            self.refresh(i);
            self.tell_size(i);
            self.tell_seat(i);
        }
        self.damage.add(self.screen);
        self.look_at_pointer();
    }

    fn other_scale(&mut self, way: i32) {
        let at = SCALES.iter().position(|&s| s >= self.look.scale).unwrap_or(0) as i32;
        let next = if way == 0 { Stage::scale_for(self.screen.h) } else { SCALES[within(at + way, 0, SCALES.len() as i32 - 1) as usize] };
        self.set_scale(next);
    }

    fn knob_area(&self, frame: Area, knob: Knob) -> Area {
        let size = self.look.button;
        let edge = (self.look.bar - size) / 2;
        let n = if knob == Knob::Close { 0 } else { 1 };
        Area::new(frame.right() - edge - size - n * (size + self.look.by(4)), frame.y + edge, size, size)
    }

    fn part(&self, i: usize, x: i32, y: i32) -> Option<Part> {
        let (w, f, look) = (&self.windows[i], self.frame(i), &self.look);
        let grip = if w.fill == Fill::Whole || w.least == w.most { 0 } else { look.grip };
        if !f.grown(grip).holds(x, y) {
            return None;
        }
        if let Some(knob) = [Knob::Close, Knob::Whole].into_iter().find(|&k| self.knob_area(f, k).holds(x, y)) {
            return Some(Part::Knob(knob));
        }
        let inside = look.by(3).min(grip);
        if grip > 0 && !f.grown(-inside).holds(x, y) {
            let reach = look.reach;
            let side = |near: bool, far: bool, a: u8, b: u8| if near { a } else if far { b } else { 0 };
            let across = side(x < f.x + inside, x >= f.right() - inside, LEFT, RIGHT);
            let along = side(y < f.y + inside, y >= f.bottom() - inside, TOP, BOTTOM);
            let across = if along != 0 { side(x < f.x + reach, x >= f.right() - reach, LEFT, RIGHT) } else { across };
            let along = if across != 0 { side(y < f.y + reach, y >= f.bottom() - reach, TOP, BOTTOM) } else { along };
            return Some(Part::Edge(across | along));
        }
        Some(if y < w.body.y { Part::Bar } else { Part::Body })
    }

    fn hit(&self, x: i32, y: i32) -> Option<(usize, Part)> {
        (0..self.windows.len()).rev().filter(|&i| self.windows[i].usable()).find_map(|i| self.part(i, x, y).map(|p| (i, p)))
    }

    fn spot(&self) -> (i32, i32) {
        (floor(self.pointer.0), floor(self.pointer.1))
    }

    fn inside(&self, id: Id) -> (i16, i16) {
        let (x, y) = self.spot();
        let body = self.find(id).map_or(Area::NONE, |i| self.windows[i].body);
        ((x - body.x) as i16, (y - body.y) as i16)
    }

    fn point(&mut self, id: Id, how: Point, button: u8, clicks: u8) {
        let ((x, y), held) = (self.inside(id), self.held_now());
        self.tell(id, Tell::Point { how, button, held, clicks, x, y });
    }

    fn held_now(&self) -> u8 {
        self.held | if self.star { HELD_STAR } else { 0 }
    }

    fn look_at_pointer(&mut self) {
        let (x, y) = self.spot();
        let hit = self.hit(x, y);
        let (over, knob) = match (self.hold, hit) {
            (Hold::Nothing, Some((i, Part::Body))) => (Some(self.windows[i].id), None),
            (Hold::Nothing, Some((i, Part::Knob(k)))) => (None, Some((self.windows[i].id, k))),
            (Hold::Knob(id, k), Some((i, Part::Knob(o)))) if self.windows[i].id == id && k == o => (None, Some((id, k))),
            (Hold::Body(id), _) => (Some(id), None),
            _ => (None, None),
        };
        if over != self.over {
            if let Some(old) = core::mem::replace(&mut self.over, over) {
                self.point(old, Point::Out, 0, 0);
            }
            if let Some(new) = over {
                self.point(new, Point::In, 0, 0);
            }
        }
        if knob != self.knob {
            for (id, _) in [self.knob, knob].into_iter().flatten() {
                if let Some(i) = self.find(id) {
                    let f = self.frame(i);
                    self.damage.add(Area::new(f.x, f.y, f.w, self.look.bar));
                }
            }
            self.knob = knob;
        }
        let edge = |e: u8| match e {
            LEFT | RIGHT => Shape::Wide,
            TOP | BOTTOM => Shape::Tall,
            5 | 10 => Shape::Falling,
            _ => Shape::Rising,
        };
        let shape = match (self.hold, hit) {
            (Hold::Move { going: true, .. }, _) => Shape::Move,
            (Hold::Size { edge: e, .. }, _) => edge(e),
            (Hold::Body(id), _) => self.find(id).map_or(Shape::Arrow, |i| self.windows[i].shape),
            (Hold::Nothing, Some((_, Part::Edge(e)))) => edge(e),
            (Hold::Nothing, Some((i, Part::Body))) => self.windows[i].shape,
            _ => Shape::Arrow,
        };
        if shape != self.shape {
            self.shape = shape;
            self.move_pointer_picture();
        }
    }

    fn move_pointer_picture(&mut self) {
        if !self.pointers.iter().any(|p| p.0 == self.shape) {
            self.pointers.push((self.shape, Pointer::new(self.shape, self.look.scale)));
        }
        let (x, y) = self.spot();
        let area = self.pointers.iter().find(|p| p.0 == self.shape).map_or(Area::NONE, |p| p.1.area());
        let now = if self.visible && !area.is_empty() { area.moved(x, y) } else { Area::NONE };
        if now != self.pointed {
            self.damage.add(self.pointed);
            self.damage.add(now);
            self.pointed = now;
        }
    }

    fn go(&mut self, x: f32, y: f32) {
        let to = (x.clamp(0.0, (self.screen.w - 1) as f32), y.clamp(0.0, (self.screen.h - 1) as f32));
        let was = self.spot();
        self.pointer = to;
        self.visible = true;
        if self.spot() == was {
            return;
        }
        let (x, y) = self.spot();
        match self.hold {
            Hold::Move { id, grab, from, going } => self.drag(id, grab, from, going, x, y),
            Hold::Size { id, edge, body, from } => self.pull(id, edge, body, (x - from.0, y - from.1)),
            _ => {}
        }
        self.look_at_pointer();
        self.move_pointer_picture();
        if let Some(id) = self.over {
            self.point(id, Point::Move, 0, 0);
        }
    }

    fn drag(&mut self, id: Id, grab: (i32, i32), from: (i32, i32), going: bool, x: i32, y: i32) {
        let Some(i) = self.find(id) else { return };
        let mut grab = grab;
        if !going {
            let far = self.look.by(5);
            if (x - from.0).abs() < far && (y - from.1).abs() < far {
                return;
            }
            if self.windows[i].fill != Fill::Free {
                let (frame, free) = (self.frame(i), self.windows[i].free);
                grab.0 = (grab.0 as i64 * free.w as i64 / frame.w.max(1) as i64) as i32;
                self.windows[i].free = Area::new(x - grab.0, y - grab.1 + self.look.bar, free.w, free.h);
                self.windows[i].fill = Fill::Free;
            }
        }
        self.hold = Hold::Move { id, grab, from, going: true };
        let bar = self.look.bar;
        let w = &mut self.windows[i];
        w.free = Area::new(x - grab.0, (y - grab.1).max(0) + bar, w.free.w, w.free.h);
        w.body = w.free;
        w.motion = None;
        self.refresh(i);
        self.tell_size(i);
        let edge = self.look.by(6);
        let s = self.screen;
        let fill = if y < edge { Fill::Whole } else if x < edge { Fill::Left } else if x >= s.w - edge { Fill::Right } else { Fill::Free };
        self.show_ghost(i, fill);
    }

    fn show_ghost(&mut self, i: usize, fill: Fill) {
        if self.ghost.as_ref().map_or(Fill::Free, |g| g.0) == fill {
            return;
        }
        self.drop_ghost();
        if fill != Fill::Free {
            let to = self.frame_of(self.place(fill, Area::NONE));
            self.ghost = Some((fill, Motion::new(Box::of(self.frame(i)), Box::of(to), (0.0, 1.0), self.now, FILLING)));
            self.damage.add(to.around(self.frame(i)));
        }
    }

    fn drop_ghost(&mut self) {
        if let Some((_, m)) = self.ghost.take() {
            self.damage.add(m.from.area().around(m.to.area()));
        }
    }

    fn pull(&mut self, id: Id, edge: u8, body: Area, (dx, dy): (i32, i32)) {
        let Some(i) = self.find(id) else { return };
        let (least, most) = (self.windows[i].least, self.windows[i].most);
        let most = (most.0.min(self.screen.w), most.1.min(self.screen.h - self.look.bar));
        let mut to = body;
        if edge & RIGHT != 0 {
            to.w = within(body.w + dx, least.0, most.0);
        }
        if edge & BOTTOM != 0 {
            to.h = within(body.h + dy, least.1, most.1);
        }
        if edge & LEFT != 0 {
            to.w = within(body.w - dx, least.0, most.0);
            to.x = body.right() - to.w;
        }
        if edge & TOP != 0 {
            let room = body.bottom() - self.look.bar;
            to.h = within(body.h - dy, least.1, most.1.min(room));
            to.y = body.bottom() - to.h;
        }
        let w = &mut self.windows[i];
        w.fill = Fill::Free;
        w.motion = None;
        (w.body, w.free) = (to, to);
        self.refresh(i);
        self.tell_size(i);
    }

    fn press(&mut self, button: u8, at: u64) {
        let bit = 1u32 << (button & 31);
        if self.buttons & bit != 0 {
            return;
        }
        let first = self.buttons == 0;
        self.buttons |= bit;
        self.glide.stop();
        let (x, y) = self.spot();
        let near = self.look.by(5);
        let (last, which, place, n) = self.click;
        let again = which == button && at.saturating_sub(last) < DOUBLE && (place.0 - x).abs() <= near && (place.1 - y).abs() <= near;
        let clicks = if again { n % 3 + 1 } else { 1 };
        self.click = (at, button, (x, y), clicks);
        if !first {
            if let Hold::Body(id) = self.hold {
                self.point(id, Point::Down, button, clicks);
            }
            return;
        }
        let Some((i, part)) = self.hit(x, y) else { return };
        let id = self.windows[i].id;
        self.bring(id);
        let i = self.find(id).unwrap_or(0);
        match part {
            Part::Body => {
                self.hold = Hold::Body(id);
                self.point(id, Point::Down, button, clicks);
            }
            Part::Knob(knob) if button == 1 => self.hold = Hold::Knob(id, knob),
            Part::Bar if button == 1 && clicks == 2 => {
                let whole = self.windows[i].fill == Fill::Whole;
                self.set_fill(i, if whole { Fill::Free } else { Fill::Whole });
            }
            Part::Bar if button == 1 => {
                let f = self.frame(i);
                self.hold = Hold::Move { id, grab: (x - f.x, y - f.y), from: (x, y), going: false };
            }
            Part::Edge(edge) if button == 1 => self.hold = Hold::Size { id, edge, body: self.windows[i].body, from: (x, y) },
            _ => {}
        }
        self.look_at_pointer();
    }

    fn release(&mut self, button: u8) {
        let bit = 1u32 << (button & 31);
        if self.buttons & bit == 0 {
            return;
        }
        self.buttons &= !bit;
        if let Hold::Body(id) = self.hold {
            let clicks = self.click.3;
            self.point(id, Point::Up, button, clicks);
        }
        if self.buttons != 0 {
            return;
        }
        let hold = core::mem::replace(&mut self.hold, Hold::Nothing);
        let ghost = self.ghost.as_ref().map(|g| g.0);
        self.drop_ghost();
        match hold {
            Hold::Knob(id, knob) if self.knob == Some((id, knob)) => match (knob, self.find(id)) {
                (Knob::Close, _) => self.close(id),
                (Knob::Whole, Some(i)) => {
                    let whole = self.windows[i].fill == Fill::Whole;
                    self.set_fill(i, if whole { Fill::Free } else { Fill::Whole });
                }
                _ => {}
            },
            Hold::Move { id, going: true, .. } => {
                if let Some(i) = self.find(id) {
                    let w = &self.windows[i];
                    self.windows[i].free = self.fitted(w.free, w.least, w.most);
                    self.windows[i].body = self.windows[i].free;
                    self.refresh(i);
                    match ghost {
                        Some(fill) => self.set_fill(i, fill),
                        None => self.tell_seat(i),
                    }
                }
            }
            Hold::Size { id, .. } => {
                if let Some(i) = self.find(id) {
                    self.tell_size(i);
                    self.tell_seat(i);
                }
            }
            _ => {}
        }
        self.look_at_pointer();
    }

    fn roll(&mut self, x: f32, y: f32) {
        self.coast = (self.coast.0 + x, self.coast.1 + y);
    }

    fn roll_now(&mut self, x: i32, y: i32) {
        if let Some(id) = self.over.filter(|_| (x, y) != (0, 0)) {
            self.tell(id, Tell::Roll { x: x.clamp(-30000, 30000) as i16, y: y.clamp(-30000, 30000) as i16 });
        }
    }

    fn turn_to(&mut self, way: i32) {
        if self.switch.is_none() {
            let list: Vec<Id> = self.windows.iter().rev().filter(|w| w.usable()).map(|w| w.id).collect();
            if list.is_empty() {
                return;
            }
            self.switch = Some(Switch { list, at: 0 });
        }
        if let Some(s) = &mut self.switch {
            let n = s.list.len() as i32;
            s.at = (s.at as i32 + way).rem_euclid(n.max(1)) as usize;
        }
        let a = self.switch_area();
        self.damage.add(a);
    }

    fn end_switch(&mut self, choose: bool) {
        let a = self.switch_area();
        self.damage.add(a);
        if let Some(s) = self.switch.take().filter(|_| choose) {
            if let Some(&id) = s.list.get(s.at) {
                self.bring(id);
                self.look_at_pointer();
            }
        }
    }

    fn key(&mut self, s: &Sense) {
        let (how, typed) = match s.a {
            0 => (How::Up, false),
            1 => (How::Down, false),
            2 => (How::Again, false),
            _ => (How::Down, true),
        };
        self.held = s.held;
        let letter = s.b as u32;
        if s.code == code::LEFT_STAR || s.code == code::RIGHT_STAR {
            self.star = how != How::Up;
        }
        if how == How::Up {
            let let_go = matches!(s.code, code::LEFT_ALT | code::RIGHT_ALT | code::LEFT_STAR | code::RIGHT_STAR);
            if let_go && self.switch.is_some() {
                self.end_switch(true);
            }
            if let Some(at) = self.down.iter().position(|k| k.0 == s.code) {
                let (code, id) = self.down.swap_remove(at);
                self.tell(id, Tell::Key(Key { code, how, held: self.held_now(), sym: s.extra, letter }));
            }
            return;
        }
        if self.shortcut(s.code, how == How::Again) {
            return;
        }
        let Some(id) = self.front else { return };
        let held = self.held_now();
        let already = s.code != 0 && self.down.contains(&(s.code, id));
        if how == How::Again && !already {
            return;
        }
        let how = if already { How::Again } else { how };
        self.tell(id, Tell::Key(Key { code: s.code, how, held, sym: s.extra, letter }));
        if typed {
            self.tell(id, Tell::Key(Key { code: s.code, how: How::Up, held, sym: s.extra, letter }));
        } else if how == How::Down {
            self.down.push((s.code, id));
        }
    }

    fn shortcut(&mut self, code: u16, again: bool) -> bool {
        let both = HELD_CTRL | HELD_ALT;
        let strong = self.star || self.held & both == both;
        let alt = self.held & both == HELD_ALT;
        if code == code::TAB && (strong || alt) {
            self.turn_to(if self.held & 1 != 0 { -1 } else { 1 });
            return true;
        }
        if code == code::ESCAPE && self.switch.is_some() {
            self.end_switch(false);
            return true;
        }
        if code == code::F4 && alt && !again {
            if let Some(id) = self.front {
                self.close(id);
            }
            return true;
        }
        if !strong {
            return false;
        }
        let front = self.front.and_then(|id| self.find(id));
        match (code, front) {
            (code::W, Some(i)) if !again => self.close(self.windows[i].id),
            (code::LEFT, Some(i)) if !again => self.set_fill(i, if self.windows[i].fill == Fill::Right { Fill::Free } else { Fill::Left }),
            (code::RIGHT, Some(i)) if !again => self.set_fill(i, if self.windows[i].fill == Fill::Left { Fill::Free } else { Fill::Right }),
            (code::UP, Some(i)) if !again => self.set_fill(i, Fill::Whole),
            (code::DOWN, Some(i)) if !again => self.set_fill(i, Fill::Free),
            (code::W | code::LEFT | code::RIGHT | code::UP | code::DOWN, _) => {}
            (code::PLUS, _) => self.other_scale(1),
            (code::MINUS, _) => self.other_scale(-1),
            (code::ZERO, _) => self.other_scale(0),
            _ => return false,
        }
        true
    }

    pub fn feel(&mut self, s: &Sense) {
        match s.kind {
            Kind::Key => self.key(s),
            Kind::Button if s.tool == TOUCHPAD => {
                let mut acts = Vec::new();
                self.touch.press(s.a != 0, &mut acts);
                self.act(&acts, s.at_ns);
            }
            Kind::Button if s.a != 0 => self.press(s.code as u8, s.at_ns),
            Kind::Button => self.release(s.code as u8),
            Kind::Move => {
                let gone = canvas::path::root((s.a as f32) * (s.a as f32) + (s.b as f32) * (s.b as f32));
                let gain = (0.9 + gone / 14.0).min(2.6) * self.look.scale as f32 / 100.0;
                self.go(self.pointer.0 + s.a as f32 * gain, self.pointer.1 + s.b as f32 * gain);
            }
            Kind::Place => self.go(s.a as f32 * self.screen.w as f32 / 65536.0, s.b as f32 * self.screen.h as f32 / 65536.0),
            Kind::Wheel => {
                let step = self.look.by(60) as f32 / 120.0;
                self.glide.stop();
                self.roll(s.b as f32 * step, -s.a as f32 * step);
            }
            Kind::Finger if s.code & SURE != 0 => {
                let id = s.code as u8;
                self.fingers.retain(|f| f.id != id);
                self.fingers.push(Finger { id, x: s.a as f32, y: s.b as f32 });
            }
            Kind::Fingers => {
                let fingers = core::mem::take(&mut self.fingers);
                if s.tool == TOUCHSCREEN {
                    self.touch_screen(&fingers, s);
                } else {
                    let mut acts = Vec::new();
                    self.touch.feel(s.at_ns, &fingers, &mut acts);
                    self.act(&acts, s.at_ns);
                }
            }
            Kind::Lost => self.lost(),
            Kind::Finger | Kind::Media => {}
        }
    }

    fn touch_screen(&mut self, fingers: &[Finger], s: &Sense) {
        if let (Some(f), true) = (fingers.first(), s.a > 0 && s.b > 0) {
            self.go(f.x * self.screen.w as f32 / s.a as f32, f.y * self.screen.h as f32 / s.b as f32);
            if !core::mem::replace(&mut self.screen_touch, true) {
                self.press(1, s.at_ns);
            }
        } else if core::mem::take(&mut self.screen_touch) {
            self.release(1);
        }
    }

    fn act(&mut self, acts: &[Act], at: u64) {
        for a in acts {
            let scale = self.look.scale as f32 / 100.0;
            match *a {
                Act::Move { x, y } => self.go(self.pointer.0 + x * scale, self.pointer.1 + y * scale),
                Act::Press(b) => self.press(b, at),
                Act::Release(b) => self.release(b),
                Act::Roll { x, y } => {
                    let (x, y) = (x * 13.0 * scale, y * 13.0 * scale);
                    self.glide.push(x, y, at);
                    self.coast = (self.coast.0 + x, self.coast.1 + y);
                    let (dx, dy) = (self.coast.0 as i32, self.coast.1 as i32);
                    self.coast = (self.coast.0 - dx as f32, self.coast.1 - dy as f32);
                    self.roll_now(dx, dy);
                }
                Act::Rolled => self.glide.let_go(at),
                Act::Pinch { step, scale } => {
                    if let Some(id) = self.over {
                        self.tell(id, Tell::Pinch { step, scale: (scale * 1000.0) as u16 });
                    }
                }
                Act::Swipe { step: Step::End, x, y } => self.swiped(x, y),
                Act::Swipe { .. } => {}
            }
        }
    }

    fn swiped(&mut self, x: f32, y: f32) {
        const FAR: f32 = 12.0;
        if x.abs() > FAR && x.abs() > y.abs() {
            self.turn_to(if x < 0.0 { 1 } else { -1 });
            self.end_switch(true);
        } else if y.abs() > FAR {
            if let Some(i) = self.front.and_then(|id| self.find(id)) {
                self.set_fill(i, if y < 0.0 { Fill::Whole } else { Fill::Free });
            }
        }
    }

    fn lost(&mut self) {
        for b in 0..32 {
            self.release(b);
        }
        self.star = false;
        self.held = 0;
        self.fingers.clear();
        if self.switch.is_some() {
            self.end_switch(false);
        }
        if let Some(id) = self.front {
            self.let_keys_go(id);
            self.tell(id, Tell::Missed);
        }
    }

    pub fn step(&mut self, now: u64) {
        self.now = self.now.max(now);
        let mut acts = Vec::new();
        self.touch.tick(self.now, &mut acts);
        self.act(&acts, self.now);
        for i in (0..self.windows.len()).rev() {
            let Some(m) = self.windows[i].motion else { continue };
            self.refresh(i);
            if m.over(self.now) {
                if self.windows[i].leaving {
                    self.windows.remove(i);
                    continue;
                }
                self.windows[i].motion = None;
                self.windows[i].shot = None;
                self.refresh(i);
            }
        }
        if let Some((_, m)) = &self.ghost {
            if !m.over(self.now) {
                self.damage.add(m.from.area().around(m.to.area()));
            }
        }
    }

    pub fn beat(&mut self) {
        let part = |v: f32| if v.abs() <= 1.5 { round(v) } else { round(v * 0.35 + if v > 0.0 { 0.5 } else { -0.5 }) };
        let (x, y) = (part(self.coast.0), part(self.coast.1));
        self.coast = (self.coast.0 - x as f32, self.coast.1 - y as f32);
        if x == 0 && y == 0 {
            self.coast = (0.0, 0.0);
        }
        let (gx, gy) = self.glide.step(self.now);
        self.roll_now(x + gx, y + gy);
        for i in 0..self.windows.len() {
            if self.windows[i].usable() && core::mem::take(&mut self.windows[i].soon) {
                let (id, at_ns) = (self.windows[i].id, self.now);
                self.tell(id, Tell::Tick { at_ns });
            }
        }
    }

    pub fn moving(&self) -> bool {
        self.coast != (0.0, 0.0) || self.glide.running || self.ghost.as_ref().is_some_and(|g| !g.1.over(self.now)) || self.windows.iter().any(|w| w.motion.is_some() || w.soon && w.usable())
    }

    pub fn waits_until(&self) -> Option<u64> {
        self.touch.waits_until()
    }

    pub fn is_dirty(&self) -> bool {
        !self.damage.is_empty()
    }

    pub fn draw(&mut self, pixels: &mut [u32]) -> Vec<Area> {
        self.move_pointer_picture();
        let mut fresh = Areas::new();
        for a in self.damage.list() {
            fresh.add(a.common(self.screen));
        }
        self.damage.clear();
        for i in 0..self.windows.len() {
            if self.windows[i].motion.is_some() && self.windows[i].shot.is_none() {
                self.take_shot(i);
            }
        }
        let areas = fresh.list().to_vec();
        let mut on = Canvas::new(pixels, self.screen.w, self.screen.h);
        for &a in &areas {
            self.compose(&mut on.within(a), a);
        }
        areas
    }

    fn compose(&mut self, on: &mut Canvas<'_>, a: Area) {
        let r = floor(self.look.corner) + 1;
        let from = (0..self.windows.len()).rev().find(|&i| self.windows[i].opaque(self.frame(i), r, a));
        if from.is_none() {
            on.picture(0, 0, &self.sky.picture(true), 255);
        }
        for i in from.unwrap_or(0)..self.windows.len() {
            if i + 1 == self.windows.len() {
                self.draw_ghost(on);
            }
            self.draw_window(on, i);
        }
        self.draw_switch(on);
        let (x, y) = self.spot();
        if let Some((_, p)) = self.pointers.iter().find(|p| p.0 == self.shape).filter(|_| self.visible) {
            p.draw(on, x, y);
        }
    }

    fn draw_ghost(&self, on: &mut Canvas<'_>) {
        let Some((_, m)) = &self.ghost else { return };
        let v = m.view(self.now);
        on.round(v.at, self.look.corners(), paint(look::LIGHT, (v.alpha as u32 * 46 / 255) as u8));
        on.ring(v.at, self.look.corners(), self.look.by(2) as f32, paint(look::LIGHT, (v.alpha as u32 * 150 / 255) as u8));
    }

    fn draw_window(&mut self, on: &mut Canvas<'_>, i: usize) {
        let w = &self.windows[i];
        let view = self.view(i);
        if !w.shown || view.alpha == 0 || !on.shows(self.outer(view.at)) {
            return;
        }
        let front = self.front == Some(w.id);
        let square = w.fill == Fill::Whole && w.motion.is_none();
        if !square {
            let strong = if front { 150 } else { 80 };
            let hole = if w.motion.is_some() && view.alpha < 255 { Area::NONE } else { view.at.grown(-floor(self.look.corner) - 1) };
            on.shadow(view.at.moved(0, self.look.drop), self.look.corners(), self.look.soft, hole, paint(0x02030A, (strong * view.alpha as u32 / 255) as u8));
        }
        match &w.shot {
            Some(shot) if w.motion.is_some() => on.stretched(view.at, &shot.picture(false), view.alpha),
            _ => self.dress(on, i, view.at, w_size(view.at, self.look.bar), square),
        }
    }

    fn take_shot(&mut self, i: usize) {
        let w = &self.windows[i];
        let size = (w.sheet.w, w.sheet.h);
        let frame = Area::new(0, 0, size.0, size.1 + self.look.bar);
        let mut shot = Sheet::new(frame.w, frame.h, 0);
        self.dress(&mut shot.canvas(), i, frame, size, false);
        self.windows[i].shot = Some(shot);
    }

    fn dress(&mut self, on: &mut Canvas<'_>, i: usize, f: Area, size: (i32, i32), square: bool) {
        let look = self.look;
        let id = self.windows[i].id;
        let front = self.front == Some(id);
        let k = if square { Corners::SQUARE } else { look.corners() };
        let (bar, body) = (Area::new(f.x, f.y, f.w, look.bar), Area::new(f.x, f.y + look.bar, size.0, size.1));
        on.round(bar, Corners { top: k.top, bottom: 0.0 }, solid(if front { look::BAR } else { look::BAR_BEHIND }));
        let w = &self.windows[i];
        let below = Corners { top: 0.0, bottom: k.bottom };
        if (w.sheet.w, w.sheet.h) != size {
            on.round(body, below, solid(look::PAPER));
        }
        on.round_picture(body, below, body.x, body.y, &w.sheet.picture(true));
        if on.shows(bar) {
            let ink = if front { look::INK } else { look::INK_BEHIND };
            let side = f.right() - self.knob_area(f, Knob::Whole).x + look.gap;
            let room = (f.w - 2 * side) as f32;
            let title = self.writer.cut(Face::Strong, look.letter, &self.windows[i].title, room);
            let wide = self.writer.wide(Face::Strong, look.letter, &title);
            let base = f.y + round((look.bar as f32 + self.writer.letters().capital(Face::Strong, look.letter)) / 2.0);
            self.writer.write(on, f.x as f32 + (f.w as f32 - wide) / 2.0, base, Face::Strong, look.letter, &title, solid(ink));
            for knob in [Knob::Whole, Knob::Close] {
                let a = self.knob_area(f, knob);
                let lit = self.knob == Some((id, knob));
                let pressed = matches!(self.hold, Hold::Knob(..));
                let round_ = Corners::all(a.w as f32 / 2.0);
                if lit {
                    on.round(a, round_, paint(if knob == Knob::Close { look::STOP } else { look::EDGE }, if knob == Knob::Close { 255 } else if pressed { 56 } else { 34 }));
                }
                let mark = a.grown(-look.by(8));
                let c = solid(if lit && knob == Knob::Close { look::NIGHT } else { ink });
                match knob {
                    Knob::Close => look::cross(on, mark, look.by(16) as f32 / 10.0, c),
                    Knob::Whole => on.ring(mark, Corners::all(look.by(3) as f32), look.by(15) as f32 / 10.0, c),
                }
            }
        }
        if !square {
            on.ring(f, k, 1.0, paint(look::EDGE, if front { 34 } else { 20 }));
        }
    }

    fn switch_cells(&self) -> (Area, i32, Area) {
        let n = self.switch.as_ref().map_or(0, |s| s.list.len()) as i32;
        let (look, s) = (&self.look, self.screen);
        let pad = look.by(18);
        let across = within(n, 1, ((s.w - look.by(80)) / look.by(220)).max(1));
        let cell = Area::new(0, 0, look.by(220), look.by(176));
        let rows = (n + across - 1) / across;
        let (w, h) = (across * cell.w + 2 * pad, rows * cell.h + 2 * pad);
        (Area::new((s.w - w) / 2, (s.h - h) / 2, w, h), across, cell)
    }

    fn switch_area(&self) -> Area {
        if self.switch.is_none() {
            return Area::NONE;
        }
        self.outer(self.switch_cells().0).grown(self.look.by(230))
    }

    fn draw_switch(&mut self, on: &mut Canvas<'_>) {
        let Some(s) = &self.switch else { return };
        let (list, at) = (s.list.clone(), s.at);
        let (panel, across, cell) = self.switch_cells();
        let look = self.look;
        if !on.shows(self.outer(panel)) {
            return;
        }
        on.shadow(panel.moved(0, look.drop), Corners::all(look.corner * 1.5), look.soft, panel.grown(-look.by(20)), paint(0, 170));
        on.round(panel, Corners::all(look.corner * 1.5), paint(0x161B2B, 238));
        on.ring(panel, Corners::all(look.corner * 1.5), 1.0, paint(look::EDGE, 30));
        let pad = look.by(18);
        for (n, id) in list.iter().enumerate() {
            let Some(i) = self.find(*id) else { continue };
            let n = n as i32;
            let a = cell.moved(panel.x + pad + n % across * cell.w, panel.y + pad + n / across * cell.h);
            if n as usize == at {
                on.round(a, look.corners(), paint(look::LIGHT, 60));
                on.ring(a, look.corners(), look.by(2) as f32, solid(look::LIGHT));
            }
            let inner = a.grown(-look.by(12));
            let room = Area::new(inner.x, inner.y, inner.w, inner.h - look.by(24));
            let sheet = &self.windows[i].sheet;
            if sheet.w > 0 && sheet.h > 0 && !room.is_empty() {
                let by = (room.w as f32 / sheet.w as f32).min(room.h as f32 / sheet.h as f32).min(1.0);
                let (w, h) = (round(sheet.w as f32 * by).max(1), round(sheet.h as f32 * by).max(1));
                on.stretched(Area::new(room.x + (room.w - w) / 2, room.y + (room.h - h) / 2, w, h), &sheet.picture(true), 255);
            }
            let title = self.writer.cut(Face::Plain, look.letter, &self.windows[i].title, inner.w as f32);
            let wide = self.writer.wide(Face::Plain, look.letter, &title);
            self.writer.write(on, inner.x as f32 + (inner.w as f32 - wide) / 2.0, inner.bottom() - look.by(4), Face::Plain, look.letter, &title, solid(look::INK));
        }
    }
}

fn w_size(frame: Area, bar: i32) -> (i32, i32) {
    (frame.w, frame.h - bar)
}

#[cfg(test)]
#[path = "stage_tests.rs"]
mod tests;
