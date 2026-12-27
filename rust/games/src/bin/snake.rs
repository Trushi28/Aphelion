#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use aphelion::pane::canvas::paint::{Sheet, paint, solid};
use aphelion::pane::canvas::path::round;
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::{Area, Canvas, Writer};
use games::beeps::{Beeps, Note};
use games::rules::{SNAKE_H, SNAKE_W, Snake, snake::*, step};
use games::table::{Card, Game, circle, mixed, play, star};

const HEAD: u32 = 0x8CF0C4;
const TAIL: u32 = 0x2C8F8A;
const DEAD: u32 = 0x6B7389;
const SUN: u32 = 0xFF9E64;
const GOLD: u32 = 0xFFD166;
const POP: u32 = 320;

const EATS: [Note; 2] = [(440.0, 560.0, 45), (660.0, 880.0, 60)];
const SHINES: [Note; 4] = [(660.0, 660.0, 60), (830.0, 830.0, 60), (990.0, 990.0, 60), (1320.0, 1320.0, 130)];
const FALLS: [Note; 2] = [(330.0, 220.0, 160), (200.0, 70.0, 380)];

struct Play {
    s: Snake,
    /// How far the step under way is, in milliseconds.
    part: u32,
    clock: u32,
    pop: Option<(i32, u32, u32)>,
    ground: Option<Sheet>,
}

fn place(cell: i32) -> (f32, f32) {
    ((cell % SNAKE_W) as f32, (cell / SNAKE_W) as f32)
}

impl Game for Play {
    const NAME: &'static str = "snake";
    const TITLE: &'static str = "Snake";
    const BOARD: (i32, i32, i32) = (SNAKE_W, SNAKE_H, 30);

    fn begin(&mut self, seed: u64) {
        self.s.begin(seed);
        (self.part, self.pop) = (0, None);
    }

    fn go(&mut self, way: i32) {
        self.s.turn(way);
    }

    fn point(&mut self, x: i32, y: i32) -> bool {
        self.s.point(x, y);
        false
    }

    fn pass(&mut self, ms: u32, beeps: &mut Beeps) {
        self.clock += ms;
        self.part += ms;
        self.pop = self.pop.filter(|p| p.1 + ms < POP).map(|p| (p.0, p.1 + ms, p.2));
        while self.s.state == RUNS && self.part >= self.s.pace() as u32 {
            self.part -= self.s.pace() as u32;
            let news = self.s.step();
            let head = self.s.cell(0);
            if news & (DIED | FULL) != 0 {
                self.part = 0;
                beeps.play(if news & DIED != 0 { &FALLS } else { &SHINES }, 0.9);
            } else if news & STAR != 0 {
                self.pop = Some((head, 0, GOLD));
                beeps.play(&SHINES, 0.7);
            } else if news & ATE != 0 {
                self.pop = Some((head, 0, SUN));
                beeps.play(&EATS, 0.7);
            }
        }
    }

    fn score(&self) -> i32 {
        self.s.score
    }

    fn is_over(&self) -> bool {
        self.s.state >= OVER
    }

    fn waits(&self) -> bool {
        self.s.state == WAITS
    }

    fn card(&self) -> Option<Card> {
        let (title, says) = match self.s.state {
            WAITS => ("Snake", "Arrows, or hold the mouse where it should go".into()),
            OVER => ("That was it", format!("{} points. Enter or a click starts again", self.s.score)),
            WON => ("Nothing left to eat!", format!("{} points. Enter or a click starts again", self.s.score)),
            _ => return None,
        };
        Some(Card { title: title.into(), says })
    }

    fn more(&self) -> String {
        format!("{} long  ·  P rests, M is for the sound", self.s.length)
    }

    fn fit(&mut self, tile: i32) {
        let (w, h) = (tile * SNAKE_W, tile * SNAKE_H);
        let mut ground = Sheet::new(w, h, solid(0x141927));
        let mut on = ground.canvas();
        for y in 0..SNAKE_H {
            for x in (y % 2..SNAKE_W).step_by(2) {
                on.put(Area::new(x * tile, y * tile, tile, tile), solid(0x171D2D));
            }
        }
        self.ground = Some(ground);
    }

    fn draw(&self, on: &mut Canvas<'_>, _: &mut Writer<'_>, b: Area, tile: i32) {
        let t = tile as f32;
        if let Some(g) = &self.ground {
            on.picture(b.x, b.y, &g.picture(true), 255);
        }
        let middle = |p: (f32, f32)| (b.x as f32 + (p.0 + 0.5) * t, b.y as f32 + (p.1 + 0.5) * t);
        let beat = (self.clock % 1000) as f32 / 1000.0;
        let beat = if beat < 0.5 { beat * 2.0 } else { 2.0 - beat * 2.0 };
        if self.s.food >= 0 {
            let (x, y) = middle(place(self.s.food));
            circle(on, x, y, t * (0.44 + 0.08 * beat), paint(SUN, 50));
            circle(on, x, y, t * 0.3, solid(SUN));
            circle(on, x - t * 0.08, y - t * 0.08, t * 0.12, paint(0xFFE3CC, 170));
        }
        if self.s.star >= 0 && (self.s.star_left > 12 || self.clock / 120 % 2 == 0) {
            let (x, y) = middle(place(self.s.star));
            circle(on, x, y, t * (0.5 + 0.1 * beat), paint(GOLD, 45));
            star(on, x, y, t * 0.46, solid(GOLD));
        }
        let over = self.s.state == OVER;
        let part = if self.s.state == RUNS { (self.part as f32 / self.s.pace() as f32).min(1.0) } else { 1.0 };
        let mix = |from: (f32, f32), to: (f32, f32), part: f32| (from.0 + (to.0 - from.0) * part, from.1 + (to.1 - from.1) * part);
        let n = self.s.length;
        let head = mix(place(self.s.cell(1)), place(self.s.cell(0)), part);
        let end = mix(place(self.s.last_tail), place(self.s.cell(n - 1)), part);
        let (thick, tight) = (t * 0.74, t * 0.44);
        for i in (0..n).rev() {
            let along = i as f32 / n as f32;
            let (from, to) = (if i == 0 { head } else { place(self.s.cell(i)) }, if i == n - 1 { end } else { place(self.s.cell(i + 1)) });
            if i == 0 {
                continue;
            }
            let from = if i == 1 { head } else { from };
            let (a, z) = (middle(place(self.s.cell(i))), middle(to));
            let from = middle(from);
            let wide = thick + (tight - thick) * (along - 0.55).max(0.0) * 2.0;
            let c = if over { mixed(0x9AA3BA, DEAD, along) } else { mixed(HEAD, TAIL, along) };
            for (p, q) in [(a, z), (from, a)] {
                if p != q || i == 1 {
                    let (x0, x1, y0, y1) = (p.0.min(q.0), p.0.max(q.0), p.1.min(q.1), p.1.max(q.1));
                    let (x, y) = (round(x0 - wide / 2.0), round(y0 - wide / 2.0));
                    on.round(Area::new(x, y, round(x1 + wide / 2.0) - x, round(y1 + wide / 2.0) - y), Corners::all(wide / 2.0), solid(c));
                }
                if i != 1 {
                    break;
                }
            }
        }
        let (x, y) = middle(head);
        circle(on, x, y, t * 0.43, solid(if over { 0x9AA3BA } else { HEAD }));
        let (dx, dy) = step(self.s.way);
        for side in [-1.0, 1.0] {
            let (ex, ey) = (x + (dx * 0.12 - dy * side * 0.2) * t, y + (dy * 0.12 + dx * side * 0.2) * t);
            circle(on, ex, ey, t * 0.12, solid(0xFFFFFF));
            circle(on, ex + dx * t * 0.04, ey + dy * t * 0.04, t * 0.065, solid(0x14202B));
        }
        if let Some((cell, at, c)) = self.pop {
            let (x, y) = middle(place(cell));
            let part = at as f32 / POP as f32;
            let r = t * (0.5 + part);
            on.ring(Area::new(round(x - r), round(y - r), round(2.0 * r), round(2.0 * r)), Corners::all(r), (t * 0.12 * (1.0 - part)).max(1.0), paint(c, ((1.0 - part) * 200.0) as u8));
        }
    }
}

aphelion::main!(run);

fn run(start: aphelion::Start) -> aphelion::Result<()> {
    play(start, Play { s: Snake::new(1), part: 0, clock: 0, pop: None, ground: None })
}
