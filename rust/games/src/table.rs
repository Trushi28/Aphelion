use crate::beeps::Beeps;
use crate::rules::{DOWN, LEFT, RIGHT, UP};
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::file::Folder;
use aphelion::pane::Pane;
use aphelion::pane::canvas::paint::{paint, solid};
use aphelion::pane::canvas::path::{Path, round};
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::talk::{HELD_ALT, HELD_CTRL, How, Key, Tell, Touch};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::{Error, Ready, Result, Start, Watch, time, wait_any};
use core::time::Duration;
use halo::bag::keep;

pub const BAR: i32 = 46;
pub const EDGE: i32 = 12;
const LONGEST: u32 = 100;
const NIGHT: u32 = 0x0D101A;
const INK: u32 = 0xE6EAF5;
const SOFT: u32 = 0x8E98B3;
const SUN: u32 = 0xFF9E64;

/// What stands in the middle when the game does not run.
pub struct Card {
    pub title: String,
    pub says: String,
}

/// One game on the table.
pub trait Game {
    const NAME: &'static str;
    const TITLE: &'static str;
    /// Columns and rows of the board, and how big one is at first.
    const BOARD: (i32, i32, i32);

    fn begin(&mut self, seed: u64);
    fn go(&mut self, way: i32);
    /// A place to go to; returns whether it should be told again until it is there.
    fn point(&mut self, x: i32, y: i32) -> bool;
    /// Lets so many milliseconds pass.
    fn pass(&mut self, ms: u32, beeps: &mut Beeps);
    fn score(&self) -> i32;
    fn is_over(&self) -> bool;
    fn waits(&self) -> bool;
    fn card(&self) -> Option<Card>;
    /// More words for the bar, such as the level.
    fn more(&self) -> String;
    /// The board has another size now.
    fn fit(&mut self, tile: i32);
    fn draw(&self, on: &mut Canvas<'_>, writer: &mut Writer<'_>, board: Area, tile: i32);
}

pub fn circle(on: &mut Canvas<'_>, x: f32, y: f32, r: f32, c: u32) {
    let side = round(2.0 * r).max(1);
    on.round(Area::new(round(x - r), round(y - r), side, side), Corners::all(side as f32 / 2.0), c);
}

/// The cosine and sine of an angle between minus and plus three quarters of a turn.
pub fn around(turns: f32) -> (f32, f32) {
    let wave = |t: f32| {
        let t = t - aphelion::pane::canvas::path::floor(t) as f32;
        let (t, sign) = if t >= 0.5 { (t - 0.5, -1.0) } else { (t, 1.0) };
        let near = 16.0 * t * (0.5 - t);
        sign * 4.0 * near / (5.0 - near)
    };
    (wave(turns + 0.25), wave(turns))
}

/// A star with five points.
pub fn star(on: &mut Canvas<'_>, x: f32, y: f32, r: f32, c: u32) {
    let mut p = Path::new();
    for i in 0..10 {
        let (cos, sin) = around(i as f32 / 10.0 - 0.25);
        let r = if i % 2 == 0 { r } else { r * 0.45 };
        let at = (x + cos * r, y + sin * r);
        if i == 0 { p.start(at) } else { p.line(at) };
    }
    let m = p.close().mask();
    m.draw(on, 0, 0, c);
}

pub fn mixed(a: u32, b: u32, part: f32) -> u32 {
    let one = |shift: u32| {
        let (a, b) = ((a >> shift & 255) as f32, (b >> shift & 255) as f32);
        ((a + (b - a) * part.clamp(0.0, 1.0)) as u32) << shift
    };
    one(16) | one(8) | one(0)
}

pub fn write_middle(on: &mut Canvas<'_>, writer: &mut Writer<'_>, x: f32, base: i32, face: Face, size: f32, text: &str, c: u32) {
    let wide = writer.wide(face, size, text);
    writer.write(on, x - wide / 2.0, base, face, size, text, c);
}

struct Table<G: Game> {
    pane: Pane,
    writer: Writer<'static>,
    disk: Option<Folder>,
    beeps: Beeps,
    game: G,
    best: i32,
    held: bool,
    pressed: bool,
    aim: Option<(i32, i32)>,
    last: Duration,
    told: bool,
}

fn best_of<G: Game>(disk: Option<&Folder>) -> i32 {
    disk.and_then(|d| d.read(&format!(".desk/best-{}", G::NAME)).ok()).and_then(|f| f.read_text().ok()).and_then(|t| t.trim().parse().ok()).unwrap_or(0)
}

impl<G: Game> Table<G> {
    fn tile(&self) -> i32 {
        let (w, h) = self.pane.size();
        let edge = self.pane.by(EDGE);
        ((w - 2 * edge) / G::BOARD.0).min((h - self.pane.by(BAR) - edge) / G::BOARD.1).max(4)
    }

    fn board(&self) -> Area {
        let ((w, h), tile) = (self.pane.size(), self.tile());
        let top = self.pane.by(BAR);
        let (bw, bh) = (tile * G::BOARD.0, tile * G::BOARD.1);
        Area::new((w - bw) / 2, top + ((h - top - self.pane.by(EDGE) - bh) / 2).max(0), bw, bh)
    }

    fn runs(&self) -> bool {
        !self.held && !self.game.waits() && !self.game.is_over()
    }

    fn begin(&mut self) {
        let now = time::since_start();
        self.game.begin(now.as_nanos() as u64 | 1);
        self.told = false;
    }

    fn wake(&mut self) {
        if self.held {
            self.held = false;
        } else if self.game.waits() {
            aphelion::println!("{}: begins", G::NAME);
        }
    }

    fn go(&mut self, way: i32) {
        if !self.game.is_over() {
            self.wake();
            self.aim = None;
            self.game.go(way);
        }
    }

    fn enter(&mut self) {
        if self.game.is_over() {
            self.begin();
        } else if self.game.waits() {
            self.go(RIGHT);
        } else {
            self.held = !self.held;
            aphelion::println!("{}: {}", G::NAME, if self.held { "rests" } else { "goes on" });
        }
    }

    fn key(&mut self, k: &Key) {
        if k.how != How::Down || k.held & (HELD_ALT | HELD_CTRL) != 0 {
            return;
        }
        let letter = char::from_u32(k.letter).unwrap_or('\0').to_ascii_lowercase();
        match (k.sym, letter) {
            (5, _) | (_, 'w') => self.go(UP),
            (6, _) | (_, 's') => self.go(DOWN),
            (7, _) | (_, 'a') => self.go(LEFT),
            (8, _) | (_, 'd') => self.go(RIGHT),
            (1 | 4, _) | (_, ' ' | 'p') => self.enter(),
            (_, 'm') => self.beeps.muted = !self.beeps.muted,
            _ => {}
        }
    }

    /// The player goes to where the pointer is, for as long as the button is down or until it is there.
    fn point(&mut self, x: i32, y: i32) {
        let (b, tile) = (self.board(), self.tile());
        self.aim = Some(((x - b.x).div_euclid(tile).clamp(0, G::BOARD.0 - 1), (y - b.y).div_euclid(tile).clamp(0, G::BOARD.1 - 1)));
        self.wake();
        self.follow();
    }

    fn follow(&mut self) {
        let Some((x, y)) = self.aim else { return };
        if !self.game.point(x, y) && !self.pressed {
            self.aim = None;
        }
    }

    fn hear(&mut self, told: Tell) -> bool {
        match told {
            Tell::Size { .. } => self.game.fit(self.tile()),
            Tell::Key(k) => self.key(&k),
            Tell::Point { how: Touch::Down, button: 1, x, y, .. } => {
                self.pressed = true;
                if self.game.is_over() || self.held {
                    self.enter();
                } else {
                    self.point(x as i32, y as i32);
                }
            }
            Tell::Point { how: Touch::Move, x, y, .. } if self.pressed && self.runs() => self.point(x as i32, y as i32),
            Tell::Point { how: Touch::Up | Touch::Out, .. } => {
                self.pressed = false;
                self.follow();
            }
            Tell::Front(false) if self.runs() => self.held = true,
            Tell::Close | Tell::Ended(_) => return false,
            _ => {}
        }
        true
    }

    fn pass(&mut self) {
        let now = time::since_start();
        let ms = (now - self.last).as_millis() as u32;
        if ms == 0 {
            return;
        }
        self.last = now;
        if self.runs() {
            self.follow();
            self.game.pass(ms.min(LONGEST), &mut self.beeps);
        }
        if self.game.is_over() && !self.told {
            self.told = true;
            self.aim = None;
            aphelion::println!("{}: over with {}", G::NAME, self.game.score());
            if self.game.score() > self.best {
                self.best = self.game.score();
                if let Some(d) = &self.disk {
                    let _ = keep(d, &format!(".desk/best-{}", G::NAME), &self.best.to_string());
                }
            }
        }
        self.beeps.go_on();
    }

    fn draw(&mut self) -> Result<()> {
        let (board, tile, whole, scale) = (self.board(), self.tile(), self.pane.area(), self.pane.scale() as i32);
        let by = |v: i32| (v * scale + 50) / 100;
        let (game, writer, best) = (&self.game, &mut self.writer, self.best.max(self.game.score()));
        let card = if self.held { Some(Card { title: "Resting".into(), says: "Enter or a click goes on".into() }) } else { game.card() };
        let muted = self.beeps.muted;
        self.pane.draw_all(|on| {
            on.put(whole, solid(NIGHT));
            let (base, small) = (by(29), by(13) as f32);
            let mut x = board.x as f32;
            for (what, much, c) in [("Score", game.score(), SUN), ("Best", best, INK)] {
                x += writer.write(on, x, base, Face::Plain, small, what, solid(SOFT)) + by(7) as f32;
                x += writer.write(on, x, base, Face::Strong, by(18) as f32, &much.to_string(), solid(c)) + by(22) as f32;
            }
            let more = format!("{}{}", game.more(), if muted { "  ·  no sound" } else { "" });
            let wide = writer.wide(Face::Plain, small, &more);
            writer.write(on, board.right() as f32 - wide, base, Face::Plain, small, &more, solid(SOFT));
            game.draw(on, writer, board, tile);
            if let Some(c) = &card {
                let (w, h) = (by(330).min(board.w), by(104));
                let a = Area::new(board.x + (board.w - w) / 2, board.y + board.h / 4 - h / 2, w, h);
                on.round(a, Corners::all(by(16) as f32), paint(0x1B2136, 240));
                on.ring(a, Corners::all(by(16) as f32), by(1).max(1) as f32, paint(0xFFFFFF, 50));
                let middle = a.x as f32 + a.w as f32 / 2.0;
                write_middle(on, writer, middle, a.y + by(46), Face::Strong, by(25) as f32, &c.title, solid(INK));
                write_middle(on, writer, middle, a.y + by(76), Face::Plain, by(14) as f32, &c.says, solid(SOFT));
            }
        })
    }
}

pub fn play<G: Game>(start: Start, game: G) -> Result<()> {
    let panes = start.panes.ok_or(Error::NotFound)?;
    let (cols, rows, tile) = G::BOARD;
    let mut pane = panes.open(G::TITLE, (cols * tile + 2 * EDGE) as u16, (rows * tile + BAR + EDGE) as u16)?;
    pane.set_limits(((cols * 10 + 2 * EDGE) as u16, (rows * 10 + BAR + EDGE) as u16), (0, 0))?;
    let writer = pane.writer().ok_or(Error::Invalid)?;
    let best = best_of::<G>(start.work.as_ref());
    let mut t = Table { pane, writer, disk: start.work, beeps: Beeps::new(start.sound), game, best, held: false, pressed: false, aim: None, last: time::since_start(), told: false };
    let tile = t.tile();
    t.game.fit(tile);
    t.begin();
    aphelion::println!("{}: is here, best {}", G::NAME, t.best);
    let mut dirty = true;
    loop {
        if dirty {
            t.draw()?;
        }
        if t.runs() {
            t.pane.soon()?;
        }
        let limit = if t.pane.has_news() { Duration::ZERO } else if t.beeps.is_open() { Duration::from_millis(40) } else { Duration::from_secs(5) };
        let mut watch: Vec<Watch> = t.pane.handle().map(|h| Watch::new(h, Ready::READABLE | Ready::HANGUP)).into_iter().collect();
        let _ = wait_any(&mut watch, Some(limit));
        drop(watch);
        let ran = t.runs();
        while let Some(told) = t.pane.try_next()? {
            dirty = true;
            if !t.hear(told) {
                return Ok(());
            }
        }
        if !ran {
            t.last = time::since_start();
        }
        t.pass();
        dirty |= t.runs();
    }
}
