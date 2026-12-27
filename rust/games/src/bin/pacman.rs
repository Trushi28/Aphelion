#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use aphelion::pane::canvas::paint::{Sheet, paint, solid};
use aphelion::pane::canvas::path::{Path, round};
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use games::beeps::{Beeps, Note};
use games::rules::{LEFT, PAC_H, PAC_W, Pacman, Walker, map, pac::*, step};
use games::table::{Card, Game, around, circle, play, write_middle};

const GROUND: u32 = 0x0D101A;
const EDGE: u32 = 0x4B74E0;
const INSIDE: u32 = 0x151D36;
const DOT: u32 = 0xFFE0C2;
const SUN: u32 = 0xFFD23F;
const GHOSTS: [u32; 4] = [0xFF6B7A, 0xF7A8E0, 0x5CE1E6, 0xFFA552];
const SCARED: u32 = 0x3B57D6;
const TICK: u32 = 1000;

const CHOMP: [[Note; 1]; 2] = [[(300.0, 420.0, 55)], [(420.0, 300.0, 55)]];
const POWER: [Note; 3] = [(260.0, 520.0, 90), (260.0, 520.0, 90), (260.0, 780.0, 140)];
const GULP: [Note; 1] = [(300.0, 1300.0, 260)];
const PLANET: [Note; 3] = [(660.0, 660.0, 70), (880.0, 880.0, 70), (1100.0, 1100.0, 140)];
const CAUGHT_BY: [Note; 4] = [(620.0, 440.0, 180), (520.0, 340.0, 180), (400.0, 220.0, 220), (220.0, 60.0, 380)];
const ALL_EATEN: [Note; 5] = [(523.0, 523.0, 110), (659.0, 659.0, 110), (784.0, 784.0, 110), (659.0, 659.0, 110), (1046.0, 1046.0, 260)];
const OPENS: [Note; 7] = [(392.0, 392.0, 130), (523.0, 523.0, 130), (659.0, 659.0, 130), (784.0, 784.0, 200), (0.0, 0.0, 40), (659.0, 659.0, 120), (784.0, 784.0, 320)];

struct Play {
    p: Pacman,
    part: u32,
    clock: u32,
    bite: bool,
    pop: Option<((f32, f32), String, u32)>,
    maze: Option<Sheet>,
}

fn wall(x: i32, y: i32) -> bool {
    (0..PAC_W).contains(&x) && (0..PAC_H).contains(&y) && map(x, y) == b'#'
}

impl Play {
    fn walls(&self, on: &mut Canvas<'_>, tile: i32, thin: i32, c: u32) {
        let half = tile / 2;
        let r = (tile * 23 / 100 - thin).max(1);
        for y in 0..PAC_H {
            for x in (0..PAC_W).filter(|&x| wall(x, y)) {
                let (cx, cy) = (x * tile + half, y * tile + half);
                on.round(Area::new(cx - r, cy - r, 2 * r, 2 * r), Corners::all(r as f32), solid(c));
                if wall(x + 1, y) {
                    on.put(Area::new(cx, cy - r, tile, 2 * r), solid(c));
                }
                if wall(x, y + 1) {
                    on.put(Area::new(cx - r, cy, 2 * r, tile), solid(c));
                }
                if wall(x + 1, y) && wall(x, y + 1) && wall(x + 1, y + 1) {
                    on.put(Area::new(cx, cy, tile, tile), solid(c));
                }
            }
        }
    }

    fn pac(&self, on: &mut Canvas<'_>, x: f32, y: f32, r: f32, way: i32, open: f32) {
        if open >= 0.49 {
            return;
        }
        let face = way as f32 * 0.25 - 0.25;
        let mut p = Path::new();
        p.start((x, y));
        for i in 0..=28 {
            let (cos, sin) = around(face + open + (1.0 - 2.0 * open) * i as f32 / 28.0);
            p.line((x + cos * r, y + sin * r));
        }
        p.close().mask().draw(on, 0, 0, solid(SUN));
    }

    fn eyes(&self, on: &mut Canvas<'_>, x: f32, y: f32, r: f32, way: i32) {
        let (dx, dy) = step(way);
        for side in [-1.0, 1.0] {
            let (ex, ey) = (x + side * r * 0.38 + dx * r * 0.1, y - r * 0.18 + dy * r * 0.1);
            circle(on, ex, ey, r * 0.28, solid(0xFFFFFF));
            circle(on, ex + dx * r * 0.12, ey + dy * r * 0.12, r * 0.14, solid(0x1B2A6B));
        }
    }

    fn ghost(&self, on: &mut Canvas<'_>, who: usize, x: f32, y: f32, r: f32) {
        let g = &self.p.ghost[who];
        if g.mood == EYES || g.mood == ENTERS {
            return self.eyes(on, x, y, r, g.at.way);
        }
        let blinks = g.scared != 0 && self.p.fright < 120 && self.p.fright / 12 % 2 == 0;
        let c = if blinks { 0xE6EAF5 } else if g.scared != 0 { SCARED } else { GHOSTS[who] };
        let mut p = Path::new();
        p.start((x - r, y));
        for i in 0..=16 {
            let (cos, sin) = around(0.5 + i as f32 / 32.0);
            p.line((x + cos * r, y + sin * r));
        }
        let sway = self.clock / 140 % 2;
        for i in 0..=6 {
            let low = if (i + sway) % 2 == 0 { 1.0 } else { 0.72 };
            p.line((x + r - i as f32 * r / 3.0, y + r * low));
        }
        p.close().mask().draw(on, 0, 0, solid(c));
        if g.scared == 0 {
            return self.eyes(on, x, y, r, g.at.way);
        }
        let ink = solid(if blinks { 0xD64545 } else { 0xFFE0C2 });
        for side in [-1.0, 1.0] {
            circle(on, x + side * r * 0.35, y - r * 0.18, r * 0.13, ink);
        }
        let mut mouth = Path::new();
        for i in 0..4 {
            let at = |i: i32| (x + (i as f32 - 2.0) * r * 0.3, y + r * if i % 2 == 0 { 0.42 } else { 0.24 });
            mouth.stroke(at(i), at(i + 1), (r * 0.12).max(1.0));
        }
        mouth.mask().draw(on, 0, 0, ink);
    }
}

impl Game for Play {
    const NAME: &'static str = "pacman";
    const TITLE: &'static str = "Pacman";
    const BOARD: (i32, i32, i32) = (PAC_W, PAC_H, 28);

    fn begin(&mut self, seed: u64) {
        self.p.begin(seed);
        (self.part, self.pop) = (0, None);
    }

    fn go(&mut self, way: i32) {
        self.p.wish(way);
    }

    fn point(&mut self, x: i32, y: i32) -> bool {
        self.p.point(x, y)
    }

    fn pass(&mut self, ms: u32, beeps: &mut Beeps) {
        if self.p.state == READY && self.p.clock == 0 && self.part == 0 && self.p.score == 0 {
            beeps.play(&OPENS, 0.6);
        }
        self.clock += ms;
        self.pop = self.pop.take().filter(|p| p.2 > ms).map(|p| (p.0, p.1, p.2 - ms));
        self.part += ms * 60;
        while self.part >= TICK {
            self.part -= TICK;
            let (score, before) = (self.p.score, self.p.pac);
            let news = self.p.tick();
            let won = (self.p.score - score).to_string();
            if news & CAUGHT != 0 {
                beeps.play(&CAUGHT_BY, 0.9);
            } else if news & DONE != 0 {
                beeps.play(&ALL_EATEN, 0.8);
            } else if news & ATE_GHOST != 0 {
                self.pop = Some((before.place(), won, 700));
                beeps.play(&GULP, 0.8);
            } else if news & (ATE_PLANET | EXTRA) != 0 {
                self.pop = Some((before.place(), won, 900));
                beeps.play(&PLANET, 0.8);
            } else if news & ATE_POWER != 0 {
                beeps.play(&POWER, 0.7);
            } else if news & ATE_DOT != 0 {
                self.bite = !self.bite;
                beeps.play(&CHOMP[self.bite as usize], 0.45);
            }
        }
    }

    fn score(&self) -> i32 {
        self.p.score
    }

    fn is_over(&self) -> bool {
        self.p.state == OVER
    }

    fn waits(&self) -> bool {
        self.p.state == WAITS
    }

    fn card(&self) -> Option<Card> {
        match self.p.state {
            WAITS => Some(Card { title: "Pacman".into(), says: "Arrows, or click where it should go".into() }),
            OVER => Some(Card { title: "Caught".into(), says: format!("{} points. Enter or a click starts again", self.p.score) }),
            _ => None,
        }
    }

    fn more(&self) -> String {
        let lives = match self.p.lives {
            1 => "last life".into(),
            n => format!("{n} lives"),
        };
        format!("Level {}  ·  {lives}", self.p.level)
    }

    fn fit(&mut self, tile: i32) {
        let mut maze = Sheet::new(tile * PAC_W, tile * PAC_H, solid(GROUND));
        let mut on = maze.canvas();
        self.walls(&mut on, tile, 0, EDGE);
        self.walls(&mut on, tile, (tile / 14).max(1), INSIDE);
        for x in (0..PAC_W).filter(|&x| map(x, 9) == b'-') {
            on.put(Area::new(x * tile - tile / 4, 9 * tile + tile / 2 - tile / 14, tile + tile / 2, (tile / 7).max(1)), solid(0xF7A8E0));
        }
        self.maze = Some(maze);
    }

    fn draw(&self, on: &mut Canvas<'_>, writer: &mut Writer<'_>, b: Area, tile: i32) {
        let t = tile as f32;
        let mut inner = on.within(b);
        let on = &mut inner;
        if let Some(m) = &self.maze {
            on.picture(b.x, b.y, &m.picture(true), 255);
        }
        let middle = |p: (f32, f32)| (b.x as f32 + (p.0 + 0.5) * t, b.y as f32 + (p.1 + 0.5) * t);
        let beat = (self.clock % 600) as f32 / 600.0;
        let beat = if beat < 0.5 { beat * 2.0 } else { 2.0 - beat * 2.0 };
        for (y, row) in self.p.dot.iter().enumerate() {
            for (x, &dot) in row.iter().enumerate().filter(|d| *d.1 != 0) {
                let (px, py) = middle((x as f32, y as f32));
                circle(on, px, py, if dot == 2 { t * (0.22 + 0.08 * beat) } else { t * 0.09 }, solid(DOT));
            }
        }
        if self.p.planet > 0 {
            let (x, y) = middle((10.0, 14.0));
            circle(on, x, y, t * 0.32, solid(0x7ED9A7));
            let mut ring = Path::new();
            ring.stroke((x - t * 0.46, y + t * 0.16), (x + t * 0.46, y - t * 0.16), t * 0.09);
            ring.mask().draw(on, 0, 0, solid(0xE9C46A));
        }
        let whole = PAC_W as f32;
        let mut twice = |w: &Walker, draw: &mut dyn FnMut(&mut Canvas<'_>, f32, f32)| {
            let at = w.place();
            for x in [at.0, at.0 - whole, at.0 + whole] {
                if x > -1.0 && x < whole {
                    let (x, y) = middle((x, at.1));
                    draw(on, x, y);
                }
            }
        };
        let state = self.p.state;
        if state != DYING && state != CLEARED || state == DYING && self.p.clock < 20 {
            for who in 0..4 {
                twice(&self.p.ghost[who].at, &mut |on, x, y| self.ghost(on, who, x, y, t * 0.44));
            }
        }
        let open = match state {
            DYING => 0.1 + (self.p.clock - 20).max(0) as f32 / 70.0 * 0.4,
            RUNS => 0.02 + 0.1 * if self.clock % 240 < 120 { (self.clock % 240) as f32 / 120.0 } else { 2.0 - (self.clock % 240) as f32 / 120.0 },
            _ => 0.08,
        };
        if state != OVER && self.pop.as_ref().is_none_or(|_| self.p.freeze == 0) {
            let way = if state == WAITS { LEFT } else { self.p.pac.way };
            twice(&self.p.pac, &mut |on, x, y| self.pac(on, x, y, t * 0.45, way, open));
        }
        if let Some((at, text, _)) = &self.pop {
            let (x, y) = middle(*at);
            write_middle(on, writer, x, round(y + t * 0.2), Face::Strong, t * 0.62, text, solid(0xFFFFFF));
        }
        let note = match state {
            READY => "Ready!",
            CLEARED => "All eaten!",
            _ => return,
        };
        let (x, y) = middle((10.0, 12.0));
        let wide = writer.wide(Face::Strong, t * 0.72, note) + t;
        on.round(Area::new(round(x - wide / 2.0), round(y - t * 0.55), round(wide), round(t * 1.1)), Corners::all(t * 0.4), paint(GROUND, 220));
        write_middle(on, writer, x, round(y + t * 0.26), Face::Strong, t * 0.72, note, solid(SUN));
    }
}

aphelion::main!(run);

fn run(start: aphelion::Start) -> aphelion::Result<()> {
    play(start, Play { p: Pacman::new(1), part: 0, clock: 0, bite: false, pop: None, maze: None })
}
