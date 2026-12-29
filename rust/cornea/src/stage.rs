use crate::look::{self, Look, Pointer};
use crate::motion::{Box, Glide, Motion, View};
use crate::sense::{Kind, SURE, Sense, TOUCHPAD, TOUCHSCREEN};
use crate::touch::{Act, Finger, Touch};
use alloc::string::String;
use alloc::vec::Vec;
use canvas::paint::{Canvas, Sheet, paint, solid};
use canvas::path::{floor, round};
use canvas::shapes::Corners;
use canvas::shell::{HIDDEN, IN_FRONT, MOST_SPACES, News, Order, Role, Taste};
use canvas::talk::{Ask, HELD_ALT, HELD_CTRL, HELD_SHIFT, HELD_STAR, How, Key, Leaf, Say, Seat, Shape, Side, Step, Tell, Touch as Point};
use canvas::{Area, Areas, Face, Writer};

pub type Id = u32;

pub const MOST_WINDOWS: usize = 48;
const MOST_TURNS: u32 = 1 << 30;
pub const SCALES: [u16; 6] = [100, 125, 150, 175, 200, 250];

const MS: u64 = 1_000_000;
const OPENING: u64 = 180;
const FILLING: u64 = 200;
const LEAVING: u64 = 130;
const TURNING: u64 = 80;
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
    pub const ONE: u16 = 0x1E;
    pub const FOUR: u16 = 0x21;
    pub const ZERO: u16 = 0x27;
    pub const ENTER: u16 = 0x28;
    pub const TAB: u16 = 0x2B;
    pub const ESCAPE: u16 = 0x29;
    pub const SPACE: u16 = 0x2C;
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
    Hide,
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
    name: String,
    title: String,
    role: Option<Role>,
    tie: Option<Tie>,
    space: u8,
    hidden: bool,
    away: bool,
    sheet: Sheet,
    body: Area,
    free: Area,
    wished: (i32, i32),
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

/// What a leaf belongs to, and how far from its corner it lies.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Tie {
    to: Id,
    at: (i32, i32),
}

struct Switch {
    list: Vec<Id>,
    at: usize,
    stays: bool,
}

pub struct Stage<'a> {
    screen: Area,
    look: Look,
    writer: Writer<'a>,
    sky: Sheet,
    taste: Taste,
    windows: Vec<Window>,
    front: Option<Id>,
    given: Option<u64>,
    taker: Option<(Id, u64)>,
    shell: Option<Id>,
    here: u8,
    star_alone: bool,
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
        if !self.shown || self.away || !self.plain() || self.motion.is_some() {
            return false;
        }
        let r = if self.fill == Fill::Whole { 0 } else { r };
        Area::new(frame.x, frame.y + r, frame.w, frame.h - 2 * r).covers(area) || Area::new(frame.x + r, frame.y, frame.w - 2 * r, frame.h).covers(area)
    }

    /// An ordinary window, which has a frame and can be moved.
    fn plain(&self) -> bool {
        self.role.is_none() && self.tie.is_none()
    }

    fn fixed(&self) -> bool {
        self.least == self.most
    }

    fn usable(&self) -> bool {
        self.shown && !self.leaving && !self.away
    }

    fn layer(&self) -> u8 {
        match self.role {
            Some(Role::Home) => 0,
            None => 1,
            Some(Role::Strip) => 2,
            Some(Role::Note) => 3,
            Some(Role::Panel) => 4,
            Some(Role::Card) => 5,
        }
    }

    fn state(&self, front: Option<Id>) -> u8 {
        (if front == Some(self.id) { IN_FRONT } else { 0 }) | if self.hidden { HIDDEN } else { 0 }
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
            sky: look::sky(w, h, 0),
            taste: Taste::default(),
            windows: Vec::new(),
            front: None,
            given: None,
            taker: None,
            shell: None,
            here: 0,
            star_alone: false,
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

    pub fn tell(&mut self, id: Id, tell: Tell) {
        if self.windows.iter().any(|w| w.id == id && !w.leaving) {
            self.out.push(Out::Tell(id, tell));
        }
    }

    fn frame_of(&self, body: Area) -> Area {
        Area::new(body.x, body.y - self.look.bar, body.w, body.h + self.look.bar)
    }

    fn frame(&self, i: usize) -> Area {
        let w = &self.windows[i];
        if w.plain() { self.frame_of(w.body) } else { w.body }
    }

    /// The part of the screen that windows share; the shell's strip keeps the rest.
    fn room(&self) -> Area {
        let s = self.screen;
        let taken = self.windows.iter().filter(|w| w.role == Some(Role::Strip) && w.tie.is_none() && !w.leaving).map(|w| w.body.h).max().unwrap_or(0);
        Area::new(s.x, s.y, s.w, (s.h - taken).max(s.h / 2))
    }

    fn role_area(&self, role: Role, (w, h): (i32, i32)) -> Area {
        let (s, gap) = (self.screen, self.look.gap);
        let (w, h) = (w.min(s.w), h.min(s.h));
        match role {
            Role::Home => s,
            Role::Strip => Area::new(0, s.h - h.min(s.h / 4), s.w, h.min(s.h / 4)),
            Role::Note => Area::new(s.w - w - gap, gap, w, h),
            Role::Card => Area::new((s.w - w) / 2, (s.h - h) / 3, w, h),
            Role::Panel => {
                let room = self.room();
                let h = h.min(room.h - 2 * gap);
                Area::new(s.w - w - gap, room.bottom() - h - gap, w, h)
            }
        }
    }

    fn become_role(&mut self, id: Id, role: Role) {
        let Some(i) = self.find(id).filter(|&i| self.windows[i].tie.is_none()) else { return };
        let mut w = self.windows.remove(i);
        w.role = Some(role);
        w.body = self.role_area(role, w.wished);
        w.fill = Fill::Free;
        w.motion = None;
        let at = self.windows.iter().position(|o| o.layer() > w.layer()).unwrap_or(self.windows.len());
        self.windows.insert(at, w);
        self.refresh(at);
        self.tell_size(at);
        self.gather();
        if self.shell.is_none() {
            self.shell = Some(id);
            self.damage.add(self.screen);
            self.tell(id, Tell::News(News::Space(self.here)));
            (0..self.windows.len()).for_each(|i| self.tell_shell(i));
        }
        self.make_room();
    }

    fn make_room(&mut self) {
        for i in 0..self.windows.len() {
            let w = &self.windows[i];
            if !w.plain() || w.leaving {
                continue;
            }
            let body = self.place(w.fill, self.fitted(w.free, w.least, w.most));
            if body != w.body {
                self.windows[i].body = body;
                self.refresh(i);
                self.tell_size(i);
                self.tell_seat(i);
            }
        }
        self.look_at_pointer();
    }

    fn tell_shell(&mut self, i: usize) {
        let w = &self.windows[i];
        let (Some(shell), true, true, false) = (self.shell, w.plain(), w.shown, w.leaving) else { return };
        let news = News::Window { id: w.id, state: w.state(self.front), space: w.space, name: w.name.clone(), title: w.title.clone() };
        self.tell(shell, Tell::News(news));
    }

    fn set_away(&mut self, i: usize) {
        let w = &self.windows[i];
        let away = match w.tie {
            Some(t) => self.find(t.to).is_some_and(|p| self.windows[p].away),
            None => w.hidden || w.role.is_none() && w.space != self.here,
        };
        if away != w.away {
            self.windows[i].away = away;
            self.windows[i].motion = None;
            self.refresh(i);
            for leaf in self.leaves_of(self.windows[i].id) {
                if let Some(i) = self.find(leaf) {
                    self.set_away(i);
                }
            }
        }
    }

    fn leaves_of(&self, id: Id) -> Vec<Id> {
        self.windows.iter().filter(|w| w.tie.is_some_and(|t| t.to == id)).map(|w| w.id).collect()
    }

    /// The window at the end of the chain of leaves; for anything else itself.
    fn root(&self, id: Id) -> Id {
        let mut at = id;
        while let Some(t) = self.find(at).and_then(|i| self.windows[i].tie) {
            at = t.to;
        }
        at
    }

    fn grows_from(&self, leaf: Id, from: Id) -> bool {
        let mut at = leaf;
        while let Some(t) = self.find(at).and_then(|i| self.windows[i].tie) {
            at = t.to;
            if at == from {
                return true;
            }
        }
        false
    }

    /// Puts every leaf right above what it belongs to.
    fn gather(&mut self) {
        if self.windows.iter().all(|w| w.tie.is_none()) {
            return;
        }
        let (mut leaves, mut all): (Vec<Window>, Vec<Window>) = core::mem::take(&mut self.windows).into_iter().partition(|w| w.tie.is_some());
        while !leaves.is_empty() {
            let leaf = leaves.remove(0);
            let to = leaf.tie.map_or(0, |t| t.to);
            let Some(parent) = all.iter().position(|w| w.id == to) else {
                if leaves.iter().any(|w| w.id == to) {
                    leaves.push(leaf);
                } else {
                    self.damage.add(leaf.seen);
                }
                continue;
            };
            let mut at = parent + 1;
            let mut below = Vec::from([to]);
            while let Some(w) = all.get(at).filter(|w| w.tie.is_some_and(|t| below.contains(&t.to))) {
                below.push(w.id);
                at += 1;
            }
            all.insert(at, leaf);
        }
        self.windows = all;
        self.follow();
        (0..self.windows.len()).filter(|&i| self.windows[i].tie.is_some()).collect::<Vec<_>>().into_iter().for_each(|i| self.refresh(i));
    }

    /// Leaves go where their windows go.
    fn follow(&mut self) {
        for i in 0..self.windows.len() {
            let Some(t) = self.windows[i].tie else { continue };
            let Some(p) = self.find(t.to) else { continue };
            let (from, body) = (self.windows[p].body, self.windows[i].body);
            let to = Area::new(from.x + t.at.0, from.y + t.at.1, body.w, body.h);
            if to != body {
                (self.windows[i].body, self.windows[i].free) = (to, to);
                self.refresh(i);
            }
        }
    }

    fn leaf_area(&self, parent: Area, l: &Leaf) -> Area {
        let room = self.room();
        let from = l.from.moved(parent.x, parent.y);
        let (w, h) = ((l.w as i32).min(room.w), (l.h as i32).min(room.h));
        let slide = |at: i32, long: i32, most: i32| at.min(most - long).max(0);
        match l.side {
            Side::Below => {
                let (above, below) = (from.y.min(room.h), room.h - from.bottom());
                let (y, h) = if h <= below || below >= above { (from.bottom(), h.min(below.max(1))) } else { (from.y - h.min(above), h.min(above)) };
                let y = if below <= 0 && above <= 0 { slide(y, h, room.h) } else { y };
                Area::new(slide(from.x, w, room.w), y.max(0), w, h)
            }
            Side::Beside => {
                let x = if from.right() + w <= room.w || from.x < w { from.right() } else { from.x - w };
                Area::new(slide(x, w, room.w), slide(from.y, h, room.h), w, h)
            }
        }
    }

    pub fn open_leaf(&mut self, to: Id, l: &Leaf) -> Option<Id> {
        let p = self.find(to).filter(|&p| self.windows.len() < MOST_WINDOWS && !self.windows[p].leaving)?;
        let parent = &self.windows[p];
        let body = self.leaf_area(parent.body, l);
        let at = (body.x - parent.body.x, body.y - parent.body.y);
        let id = self.next_id;
        self.next_id += 1;
        let mut seat = [0; 16];
        for (k, v) in [at.0, at.1].into_iter().enumerate() {
            seat[2 * k..2 * k + 2].copy_from_slice(&(v.clamp(i16::MIN as i32, i16::MAX as i32) as i16).to_le_bytes());
        }
        let w = Window {
            id,
            name: parent.name.clone(),
            title: String::new(),
            role: parent.role,
            tie: Some(Tie { to, at }),
            space: parent.space,
            hidden: false,
            away: parent.away,
            sheet: Sheet::default(),
            body,
            free: body,
            wished: (body.w, body.h),
            fill: Fill::Free,
            told: (body.w, body.h),
            waiting: true,
            next: None,
            least: (1, 1),
            most: (i32::MAX, i32::MAX),
            shape: Shape::Arrow,
            soon: false,
            shown: false,
            leaving: false,
            fresh: false,
            motion: None,
            shot: None,
            seen: Area::NONE,
            turn: parent.turn,
            seat,
            asked: None,
        };
        self.windows.insert(p + 1, w);
        self.gather();
        self.tell(id, Tell::Open { w: body.w as u16, h: body.h as u16, scale: self.look.scale, seat });
        Some(id)
    }

    /// Asks the leaves to go that a press at this window has nothing to do with.
    fn shake(&mut self, pressed: Option<(Id, bool)>) {
        let leaves: Vec<Id> = self.windows.iter().rev().filter(|w| w.tie.is_some() && w.shown && !w.leaving).map(|w| w.id).collect();
        for leaf in leaves {
            let hears = pressed.is_some_and(|(id, body)| id == leaf || self.grows_from(id, leaf) || body && self.grows_from(leaf, id));
            if !hears {
                self.tell(leaf, Tell::Close);
            }
        }
    }

    pub fn is_front(&self, id: Id) -> bool {
        self.front == Some(self.root(id))
    }

    pub fn space_for_windows(&self) -> (i32, i32) {
        let r = self.room();
        (r.w, r.h - self.look.bar)
    }

    fn front_from_the_top(&mut self) {
        let next = self.windows.iter().rev().find(|w| w.usable() && w.tie.is_none() && matches!(w.role, None | Some(Role::Card | Role::Panel)));
        let next = next.or_else(|| self.windows.iter().find(|w| w.usable() && w.tie.is_none() && w.role == Some(Role::Home))).map(|w| w.id);
        match next {
            Some(id) => self.bring(id),
            None => {
                if let Some(old) = self.front.take() {
                    self.let_keys_go(old);
                    self.tell(old, Tell::Front(false));
                }
            }
        }
    }

    fn hide(&mut self, id: Id) {
        let Some(i) = self.find(id).filter(|&i| self.windows[i].plain() && !self.windows[i].hidden) else { return };
        self.shake(None);
        self.windows[i].hidden = true;
        self.set_away(i);
        if self.front == Some(id) {
            self.front_from_the_top();
        }
        if let Some(i) = self.find(id) {
            self.tell_shell(i);
        }
        self.look_at_pointer();
    }

    fn go_to_space(&mut self, space: u8) {
        if space >= MOST_SPACES || space == self.here {
            return;
        }
        self.shake(None);
        self.here = space;
        (0..self.windows.len()).for_each(|i| self.set_away(i));
        self.front_from_the_top();
        self.look_at_pointer();
        if let Some(shell) = self.shell {
            self.tell(shell, Tell::News(News::Space(space)));
        }
    }

    fn send_to_space(&mut self, id: Id, space: u8) {
        let Some(i) = self.find(id).filter(|&i| self.windows[i].plain() && space < MOST_SPACES) else { return };
        self.windows[i].space = space;
        self.set_away(i);
        self.tell_shell(i);
        if self.windows[i].away && self.front == Some(id) {
            self.front_from_the_top();
        }
        self.look_at_pointer();
    }

    /// Brings a window back from wherever it is: hidden, or in another space.
    fn fetch(&mut self, id: Id) {
        let Some(i) = self.find(id).filter(|&i| self.windows[i].plain() && self.windows[i].shown && !self.windows[i].leaving) else { return };
        let space = self.windows[i].space;
        self.windows[i].hidden = false;
        self.go_to_space(space);
        if let Some(i) = self.find(id) {
            self.set_away(i);
            self.tell_shell(i);
        }
        self.bring(id);
        self.look_at_pointer();
    }

    fn obey(&mut self, id: Id, order: Order) {
        match order {
            Order::Role(role) => self.become_role(id, role),
            Order::Bring(id) => self.fetch(id),
            Order::Close(id) => {
                if self.find(id).is_some_and(|i| self.windows[i].plain()) {
                    self.close(id);
                }
            }
            Order::Hide(id) => self.hide(id),
            Order::Fill { id, how } => {
                if let Some(i) = self.find(id).filter(|&i| self.windows[i].plain()) {
                    self.set_fill(i, [Fill::Free, Fill::Whole, Fill::Left, Fill::Right][how as usize & 3]);
                }
            }
            Order::Space(space) => self.go_to_space(space),
            Order::Send { id, space } => self.send_to_space(id, space),
            Order::Overview => self.overview(),
            Order::Taste(taste) => self.take_taste(taste),
        }
    }

    fn overview(&mut self) {
        if self.switch.is_some() {
            self.end_switch(false);
            return;
        }
        self.turn_to(0);
        if let Some(s) = &mut self.switch {
            s.stays = true;
        }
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
        let w = &self.windows[i];
        let now = if !w.shown || w.away { Area::NONE } else if w.role.is_some() && w.tie.is_none() { self.view(i).at } else { self.outer(self.view(i).at) };
        let was = core::mem::replace(&mut self.windows[i].seen, now);
        self.damage.add(was);
        self.damage.add(now);
    }

    fn place(&self, fill: Fill, free: Area) -> Area {
        let (s, gap, bar) = (self.room(), self.look.gap, self.look.bar);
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
        let (s, bar) = (self.room(), self.look.bar);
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
        let (s, look) = (self.room(), self.look);
        let least = (look.by(LEAST.0), look.by(LEAST.1));
        let most = (i32::MAX, i32::MAX);
        let size = (look.by(ask.w as i32).min(s.w - 2 * look.gap), look.by(ask.h as i32).min(s.h - 2 * look.gap - look.bar));
        let step = look.by(30);
        let (x, y) = ((s.w - size.0) / 2, ((s.h - size.1 + look.bar) / 2 - look.by(20)).max(look.bar));
        let steps = 1 + ((s.w - look.gap - x - size.0).min(s.h - look.gap - y - size.1).max(0) / step).min(6);
        let shift = (self.windows.iter().filter(|w| !w.leaving && w.plain()).count() as i32 % steps) * step;
        let middle = Area::new(x + shift, y + shift, size.0, size.1);
        let (free, fill, turn) = self.seated(&ask.seat).unwrap_or((middle, Fill::Free, u32::MAX));
        let free = self.fitted(free, least, most);
        let body = self.place(fill, free);
        let place = if turn == u32::MAX { self.next_turn() } else { turn };
        self.turn = self.turn.max(place);
        let w = Window {
            id,
            name: ask.name.clone(),
            title: ask.title.clone(),
            role: None,
            tie: None,
            space: self.here,
            hidden: false,
            away: false,
            sheet: Sheet::default(),
            body,
            free,
            wished: (look.by(ask.w as i32), look.by(ask.h as i32)),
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
        let at = self.windows.iter().position(|o| o.layer() > w.layer() || o.layer() == w.layer() && o.turn > place).unwrap_or(self.windows.len());
        self.windows.insert(at, w);
        let seat = self.seat(at);
        self.windows[at].seat = seat;
        self.gather();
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
        if self.windows[i].tie.is_some() {
            return;
        }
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
                self.new_bar(i);
                self.tell_shell(i);
            }
            Say::Limits { least, most } => {
                let look = self.look;
                let side = |v: u16, or: i32| if v == 0 { or } else { look.by(v as i32) };
                let w = &mut self.windows[i];
                let was = w.fixed();
                w.least = (side(least.0, 0).max(look.by(LEAST.0)), side(least.1, 0).max(look.by(LEAST.1)));
                w.most = (side(most.0, i32::MAX).max(w.least.0), side(most.1, i32::MAX).max(w.least.1));
                if was != w.fixed() {
                    self.new_bar(i);
                }
            }
            Say::Shape(shape) => {
                self.windows[i].shape = shape;
                self.look_at_pointer();
            }
            Say::Soon => self.windows[i].soon = true,
            Say::Give { word } if self.is_front(id) => {
                self.given = Some(word);
                self.pass_front();
            }
            Say::Take { word } => {
                self.taker = Some((id, word));
                self.pass_front();
            }
            Say::Leaf(_) | Say::Keep { .. } | Say::Fetch | Say::Give { .. } => {}
            Say::Order(order) => self.obey(id, order),
        }
    }

    fn new_bar(&mut self, i: usize) {
        self.windows[i].shot = None;
        if self.windows[i].shown {
            let f = self.frame(i);
            self.damage.add(Area::new(f.x, f.y, f.w, self.look.bar));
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
            if let (Some(role), None) = (w.role, w.tie) {
                w.wished = size;
                self.windows[i].body = self.role_area(role, size);
            }
        } else if !obeyed {
            w.told = (w.body.w, w.body.h);
        }
        self.refresh(i);
        self.tell_size(i);
        self.tell_seat(i);
    }

    /// Each window has its own line, so the first picture of a window may come after that of its dialog.
    fn appear(&mut self, i: usize) {
        let frame = self.frame(i);
        let w = &mut self.windows[i];
        w.shown = true;
        w.motion = Some(match w.tie {
            Some(_) => Motion::new(Box::of(frame), Box::of(frame), (0.4, 1.0), self.now, TURNING),
            None => Motion::new(Box::shrunk(frame, 0.94), Box::of(frame), (0.0, 1.0), self.now, OPENING),
        });
        let id = w.id;
        self.refresh(i);
        if self.windows[i].tie.is_some() {
            self.look_at_pointer();
            return;
        }
        self.tell_shell(i);
        let role = self.windows[i].role;
        let latest = self.windows.iter().filter(|w| w.usable() && w.plain()).map(|w| w.turn).max();
        let front = self.front.and_then(|f| self.windows.iter().find(|w| w.id == f));
        let overtaken = role.is_none() && front.is_some_and(|f| f.role.is_none() && f.id > id && f.name == self.windows[i].name);
        if overtaken || matches!(role, Some(Role::Strip | Role::Note)) || role == Some(Role::Home) && self.front.is_some() {
        } else if role.is_some() || self.windows[i].fresh {
            self.bring(id);
        } else if latest == Some(self.windows[i].turn) {
            self.set_front(id);
        }
        if role == Some(Role::Strip) {
            self.make_room();
        }
        self.look_at_pointer();
    }

    pub fn gone(&mut self, id: Id) {
        if self.find(id).is_none_or(|i| self.windows[i].leaving) {
            return;
        }
        let family: Vec<Id> = self.windows.iter().filter(|w| !w.leaving && self.grows_from(w.id, id)).map(|w| w.id).collect();
        for &leaf in &family {
            self.tell(leaf, Tell::Ended(String::from("what it belonged to is gone")));
            self.out.push(Out::Drop(leaf));
        }
        let all = || family.iter().rev().copied().chain([id]);
        for w in &mut self.windows {
            w.leaving |= all().any(|a| a == w.id);
        }
        all().for_each(|id| self.take_down(id));
    }

    fn take_down(&mut self, id: Id) {
        let Some(i) = self.find(id) else { return };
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
        let (role, tied) = (self.windows[i].role, self.windows[i].tie.is_some());
        if let (Some(shell), None, false) = (self.shell, role, tied) {
            self.tell(shell, Tell::News(News::Gone(id)));
        }
        if self.shell == Some(id) {
            self.shell = self.windows.iter().find(|w| w.role.is_some() && w.tie.is_none() && w.id != id && !w.leaving).map(|w| w.id);
            self.damage.add(self.screen);
        }
        if !self.windows[i].shown || self.windows[i].away {
            self.windows.remove(i);
        } else {
            let (at, now) = (self.view(i).at, self.now);
            let w = &mut self.windows[i];
            w.motion = Some(if tied { Motion::new(Box::of(at), Box::of(at), (1.0, 0.0), now, TURNING) } else { Motion::new(Box::of(at), Box::shrunk(at, 0.95), (1.0, 0.0), now, LEAVING) });
            self.refresh(i);
        }
        if self.front.is_none() {
            self.front_from_the_top();
        }
        if role == Some(Role::Strip) && !tied {
            self.make_room();
        }
        self.look_at_pointer();
    }

    fn bring(&mut self, id: Id) {
        let id = self.root(id);
        let Some(i) = self.find(id) else { return };
        let layer = self.windows[i].layer();
        if self.front == Some(id) && self.windows[i + 1..].iter().find(|w| w.tie.is_none()).is_none_or(|w| w.layer() > layer) {
            return;
        }
        self.set_front(id);
        let mut w = self.windows.remove(i);
        self.next_turn();
        w.turn = self.turn;
        w.shot = None;
        let last = self.windows.iter().position(|o| o.layer() > layer).unwrap_or(self.windows.len());
        self.windows.insert(last, w);
        self.refresh(last);
        self.tell_seat(last);
        self.gather();
    }

    /// The two words may come in any order, for they come on two lines.
    fn pass_front(&mut self) {
        let Some((id, _)) = self.taker.filter(|t| self.given == Some(t.1)) else { return };
        (self.given, self.taker) = (None, None);
        if self.find(id).is_some_and(|i| self.windows[i].usable() && self.windows[i].plain() && self.windows[i].tie.is_none()) {
            self.bring(id);
        }
    }

    fn set_front(&mut self, id: Id) {
        self.given = None;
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
                self.tell_shell(i);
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

    fn take_taste(&mut self, taste: Taste) {
        let old = core::mem::replace(&mut self.taste, taste);
        if old.sky != taste.sky {
            self.sky = look::sky(self.screen.w, self.screen.h, taste.sky);
            self.damage.add(self.screen);
        }
        if old.scale != taste.scale {
            self.set_scale(self.own_scale());
        }
    }

    fn own_scale(&self) -> u16 {
        if self.taste.scale == 0 { Stage::scale_for(self.screen.h) } else { self.taste.scale }
    }

    fn set_scale(&mut self, scale: u16) {
        if scale != self.look.scale {
            self.arrange(self.screen, scale);
        }
    }

    pub fn scale(&self) -> u16 {
        self.look.scale
    }

    /// The screen has another size now, and everything on it finds a place there.
    pub fn resize(&mut self, w: i32, h: i32) {
        if self.switch.is_some() {
            self.end_switch(false);
        }
        self.hold = Hold::Nothing;
        self.ghost = None;
        self.sky = look::sky(w, h, self.taste.sky);
        self.damage = Areas::new();
        let scale = if h == self.screen.h { self.look.scale } else { Stage::scale_for(h) };
        let scale = if self.taste.scale == 0 { scale } else { self.look.scale };
        self.pointer = (self.pointer.0 * w as f32 / self.screen.w as f32, self.pointer.1 * h as f32 / self.screen.h as f32);
        self.arrange(Area::new(0, 0, w, h), scale);
    }

    fn arrange(&mut self, screen: Area, scale: u16) {
        let (old, bar, before) = (self.look.scale, self.look.bar, self.room());
        let was = core::mem::replace(&mut self.screen, screen);
        self.look = Look::new(scale);
        self.pointers.clear();
        let by = |v: i32| (v as i64 * scale as i64 / old as i64) as i32;
        let (shell, others): (Vec<usize>, Vec<usize>) = (0..self.windows.len()).partition(|&i| self.windows[i].role.is_some());
        for i in shell.into_iter().chain(others) {
            if self.windows[i].tie.is_some() {
                continue;
            }
            let w = &self.windows[i];
            let in_sight = w.free.x >= 0 && w.free.y >= bar && w.free.right() <= before.w && w.free.bottom() <= before.h;
            let along = |at: i32, long: i32, was: i32, now: i32| at + ((now - was) as i64 * (at + long / 2).clamp(0, was) as i64 / was.max(1) as i64) as i32;
            let (wide, high) = (by(w.free.w), by(w.free.h));
            let free = Area::new(along(w.free.x, w.free.w, was.w, screen.w) - (wide - w.free.w) / 2, along(w.free.y, w.free.h, was.h, screen.h) - (high - w.free.h) / 2, wide, high);
            let (least, most) = ((by(w.least.0), by(w.least.1)), (if w.most.0 == i32::MAX { i32::MAX } else { by(w.most.0) }, if w.most.1 == i32::MAX { i32::MAX } else { by(w.most.1) }));
            let free = if w.role.is_some() { free } else { self.fitted(free, least, most) };
            let room = self.room();
            let free = if was == screen && !in_sight { free } else { Area::new(free.x.min(room.w - free.w - self.look.gap).max(0), free.y.min(room.h - free.h - self.look.gap).max(self.look.bar), free.w, free.h) };
            let body = w.role.map_or_else(|| self.place(w.fill, free), |r| self.role_area(r, (by(w.wished.0), by(w.wished.1))));
            let w = &mut self.windows[i];
            w.wished = (by(w.wished.0), by(w.wished.1));
            (w.free, w.body, w.least, w.most, w.shot, w.waiting) = (free, body, least, most, None, false);
            w.told = (0, 0);
            self.refresh(i);
            self.tell_size(i);
            self.tell_seat(i);
        }
        self.make_room();
        self.damage.add(self.screen);
        self.look_at_pointer();
        self.shake(None);
    }

    fn other_scale(&mut self, way: i32) {
        let at = SCALES.iter().position(|&s| s >= self.look.scale).unwrap_or(0) as i32;
        let next = if way == 0 { self.own_scale() } else { SCALES[within(at + way, 0, SCALES.len() as i32 - 1) as usize] };
        self.set_scale(next);
    }

    fn knob_area(&self, frame: Area, n: usize) -> Area {
        let size = self.look.button;
        let edge = (self.look.bar - size) / 2;
        let n = n as i32;
        Area::new(frame.right() - edge - size - n * (size + self.look.by(4)), frame.y + edge, size, size)
    }

    /// From the right. A window of one size has no use for the knob that makes it fill the screen.
    fn knobs(&self, i: usize) -> &'static [Knob] {
        match (self.shell.is_some(), self.windows[i].fixed()) {
            (true, false) => &[Knob::Close, Knob::Whole, Knob::Hide],
            (true, true) => &[Knob::Close, Knob::Hide],
            (false, false) => &[Knob::Close, Knob::Whole],
            (false, true) => &[Knob::Close],
        }
    }

    fn part(&self, i: usize, x: i32, y: i32) -> Option<Part> {
        let (w, f, look) = (&self.windows[i], self.frame(i), &self.look);
        if !w.plain() {
            return f.holds(x, y).then_some(Part::Body);
        }
        let grip = if w.fill == Fill::Whole || w.fixed() { 0 } else { look.grip };
        if !f.grown(grip).holds(x, y) {
            return None;
        }
        let knobs = self.knobs(i);
        if let Some(n) = (0..knobs.len()).find(|&n| self.knob_area(f, n).holds(x, y)) {
            return Some(Part::Knob(knobs[n]));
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
        self.follow();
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
        let most = (most.0.min(self.screen.w), most.1.min(self.room().h - self.look.bar));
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
        self.star_alone = false;
        if self.switch.as_ref().is_some_and(|s| s.stays) {
            let chosen = self.switch_cell_at(x, y);
            if let (Some(n), Some(s)) = (chosen, &mut self.switch) {
                s.at = n;
            }
            self.end_switch(chosen.is_some());
            return;
        }
        if !first {
            if let Hold::Body(id) = self.hold {
                self.point(id, Point::Down, button, clicks);
            }
            return;
        }
        let hit = self.hit(x, y);
        self.shake(hit.map(|(i, part)| (self.windows[i].id, part == Part::Body)));
        let Some((i, part)) = hit else { return };
        let id = self.windows[i].id;
        if !matches!(self.windows[i].role, Some(Role::Strip | Role::Note)) {
            self.bring(id);
        }
        let i = self.find(id).unwrap_or(0);
        match part {
            Part::Body => {
                self.hold = Hold::Body(id);
                self.point(id, Point::Down, button, clicks);
            }
            Part::Knob(knob) if button == 1 => self.hold = Hold::Knob(id, knob),
            Part::Bar if button == 1 && clicks == 2 && !self.windows[i].fixed() => {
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
                (Knob::Hide, _) => self.hide(id),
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
            let list: Vec<Id> = self.windows.iter().rev().filter(|w| w.usable() && w.plain()).map(|w| w.id).collect();
            if list.is_empty() {
                return;
            }
            self.switch = Some(Switch { list, at: 0, stays: false });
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
            if how == How::Down {
                self.star_alone = true;
            } else if let (How::Up, true, Some(shell)) = (how, self.star_alone, self.shell) {
                self.star_alone = false;
                self.tell(shell, Tell::News(News::Star));
            }
        } else if how != How::Up {
            self.star_alone = false;
        }
        if how == How::Up {
            let let_go = matches!(s.code, code::LEFT_ALT | code::RIGHT_ALT | code::LEFT_STAR | code::RIGHT_STAR);
            if let_go && self.switch.as_ref().is_some_and(|s| !s.stays) {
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

    fn front_window(&self) -> Option<Id> {
        self.front.filter(|&id| self.find(id).is_some_and(|i| self.windows[i].plain()))
    }

    fn shortcut(&mut self, code: u16, again: bool) -> bool {
        let both = HELD_CTRL | HELD_ALT;
        let strong = self.star || self.held & both == both;
        let alt = self.held & both == HELD_ALT;
        if let (code::SPACE, true, Some(shell)) = (code, strong || alt, self.shell) {
            if !again {
                self.tell(shell, Tell::News(News::Star));
            }
            return true;
        }
        if code == code::TAB && (strong || alt) {
            self.turn_to(if self.held & 1 != 0 { -1 } else { 1 });
            return true;
        }
        if self.switch.as_ref().is_some_and(|s| s.stays) && matches!(code, code::LEFT | code::RIGHT | code::UP | code::DOWN | code::ENTER) {
            match code {
                code::ENTER => self.end_switch(true),
                code::LEFT | code::UP => self.turn_to(-1),
                _ => self.turn_to(1),
            }
            return true;
        }
        if code == code::ESCAPE && self.switch.is_some() {
            self.end_switch(false);
            return true;
        }
        if code == code::F4 && alt && !again {
            if let Some(id) = self.front_window() {
                self.close(id);
            }
            return true;
        }
        if !strong {
            return false;
        }
        if (code::ONE..=code::FOUR).contains(&code) && self.shell.is_some() {
            let space = (code - code::ONE) as u8;
            if let (Some(id), true) = (self.front_window(), self.held & HELD_SHIFT != 0) {
                self.send_to_space(id, space);
            }
            self.go_to_space(space);
            return true;
        }
        let front = self.front_window().and_then(|id| self.find(id));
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

    fn speed(&self) -> f32 {
        const SPEED: [f32; 9] = [0.35, 0.5, 0.65, 0.8, 1.0, 1.25, 1.55, 1.95, 2.5];
        SPEED[(self.taste.speed.max(1) as usize - 1).min(SPEED.len() - 1)]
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
                let gain = (0.9 + gone / 14.0).min(2.6) * self.look.scale as f32 / 100.0 * self.speed();
                self.go(self.pointer.0 + s.a as f32 * gain, self.pointer.1 + s.b as f32 * gain);
            }
            Kind::Place => self.go(s.a as f32 * self.screen.w as f32 / 65536.0, s.b as f32 * self.screen.h as f32 / 65536.0),
            Kind::Wheel => {
                let step = self.look.by(60) as f32 / 120.0 * if self.taste.turned { -1.0 } else { 1.0 };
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
            Kind::Media | Kind::Finger => {}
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
                Act::Move { x, y } => {
                    let scale = scale * self.speed();
                    self.go(self.pointer.0 + x * scale, self.pointer.1 + y * scale);
                }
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
            if let Some(i) = self.front_window().and_then(|id| self.find(id)) {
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
        self.follow();
        self.move_pointer_picture();
        let mut fresh = Areas::new();
        for a in self.damage.list() {
            fresh.add(a.common(self.screen));
        }
        self.damage.clear();
        for i in 0..self.windows.len() {
            if self.windows[i].motion.is_some() && self.windows[i].shot.is_none() && self.windows[i].plain() {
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
        let last = self.windows.iter().rposition(|w| w.plain() && !w.away);
        for i in from.unwrap_or(0)..self.windows.len() {
            if Some(i) == last {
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
        if !w.shown || w.away || view.alpha == 0 || !on.shows(self.outer(view.at)) {
            return;
        }
        if w.tie.is_some() {
            let k = Corners::all(self.look.corner / 2.0);
            on.shadow(view.at.moved(0, self.look.drop / 2), k, self.look.soft / 2, Area::NONE, paint(0x02030A, (120 * view.alpha as u32 / 255) as u8));
            match w.motion {
                Some(_) => on.stretched(view.at, &w.sheet.picture(false), view.alpha),
                None => on.round_picture(view.at, k, view.at.x, view.at.y, &w.sheet.picture(true)),
            }
            on.ring(view.at, k, 1.0, paint(look::EDGE, (40 * view.alpha as u32 / 255) as u8));
            return;
        }
        if w.role.is_some() {
            let picture = w.sheet.picture(false);
            match w.motion {
                Some(_) => on.stretched(view.at, &picture, view.alpha),
                None => on.within(view.at).picture(view.at.x, view.at.y, &picture, 255),
            }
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
            let knobs = self.knobs(i);
            let side = f.right() - self.knob_area(f, knobs.len() - 1).x + look.gap;
            let left = look.by(12);
            let title = self.writer.cut(Face::Strong, look.letter, &self.windows[i].title, (f.w - side - left) as f32);
            let wide = self.writer.wide(Face::Strong, look.letter, &title);
            let x = ((f.w as f32 - wide) / 2.0).min(f.w as f32 - side as f32 - wide).max(left as f32);
            let base = f.y + round((look.bar as f32 + self.writer.letters().capital(Face::Strong, look.letter)) / 2.0);
            self.writer.write(on, f.x as f32 + x, base, Face::Strong, look.letter, &title, solid(ink));
            for (n, &knob) in knobs.iter().enumerate() {
                let a = self.knob_area(f, n);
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
                    Knob::Hide => on.put(Area::new(mark.x, mark.bottom() - look.by(2), mark.w, look.by(2).max(1)), c),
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

    fn switch_cell_at(&self, x: i32, y: i32) -> Option<usize> {
        let (panel, across, cell) = self.switch_cells();
        let pad = self.look.by(18);
        let count = self.switch.as_ref()?.list.len();
        (0..count).find(|&n| cell.moved(panel.x + pad + n as i32 % across * cell.w, panel.y + pad + n as i32 / across * cell.h).holds(x, y))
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
