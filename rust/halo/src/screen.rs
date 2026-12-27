use crate::places::Make;
use crate::rows::draw_row;
use crate::term::{INK, PAPER, Term, key_bytes};
use alloc::vec::Vec;
use aphelion::pane::canvas::paint::{paint, solid};
use aphelion::pane::canvas::path::round;
use aphelion::pane::canvas::shapes::Corners;
use aphelion::pane::canvas::talk::{HELD_ALT, HELD_CTRL, HELD_SHIFT, How, Key, Shape};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::pane::{Pane, Panes};
use aphelion::io::Stream;
use aphelion::process::Process;
use aphelion::{Error, Result};

const LETTER: i32 = 15;
const EDGE: i32 = 8;
const KEYS: usize = 4096;
const CTRL_C: u8 = 3;

/// A window that shows a `Term`.
pub struct Screen {
    pub pane: Pane,
    writer: Writer<'static>,
    size: f32,
    cell: (f32, i32),
    left: (i32, i32),
    /// How far somebody looks into the past, in rows.
    pub back: usize,
    rolled: i32,
}

impl Screen {
    pub fn open(panes: &Panes, title: &str, cols: usize, rows: usize) -> Result<Screen> {
        let mut pane = panes.open(title, (cols as i32 * LETTER * 3 / 5 + 2 * EDGE) as u16, (rows as i32 * LETTER * 13 / 10 + 2 * EDGE) as u16)?;
        pane.set_shape(Shape::Text)?;
        let writer = pane.writer().ok_or(Error::Invalid)?;
        let mut s = Screen { pane, writer, size: 0.0, cell: (0.0, 0), left: (0, 0), back: 0, rolled: 0 };
        s.fit(cols, rows);
        Ok(s)
    }

    /// The letters grow and shrink with the window; the number of rows and columns stays.
    pub fn fit(&mut self, cols: usize, rows: usize) {
        let (w, h) = self.pane.size();
        let edge = self.pane.by(EDGE);
        let one = self.writer.wide(Face::Mono, 100.0, "M") / 100.0;
        let size = ((w - 2 * edge) as f32 / (cols as f32 * one)).min((h - 2 * edge) as f32 / (rows as f32 * 1.3)).max(5.0);
        self.size = (size * 4.0) as i32 as f32 / 4.0;
        self.cell = (self.size * one, (self.size * 1.3) as i32);
        self.left = ((w - (self.cell.0 * cols as f32) as i32) / 2, (h - self.cell.1 * rows as i32) / 2);
    }

    /// How many columns and rows there is room for with letters of the usual size.
    pub fn room(&self) -> (usize, usize) {
        let (w, h) = self.pane.size();
        let edge = self.pane.by(EDGE);
        let size = self.pane.by(LETTER) as f32;
        let one = self.writer.wide(Face::Mono, 100.0, "M") / 100.0;
        (((w - 2 * edge) as f32 / (size * one)).max(20.0) as usize, ((h - 2 * edge) as f32 / (size * 1.3)).max(5.0) as usize)
    }

    /// Turns the view with the wheel. Returns whether it moved.
    pub fn roll(&mut self, y: i32, past: usize) -> bool {
        self.rolled -= y;
        let rows = self.rolled / self.cell.1.max(1);
        self.rolled -= rows * self.cell.1;
        self.look_back(rows, past)
    }

    pub fn look_back(&mut self, rows: i32, past: usize) -> bool {
        let back = (self.back as i32 + rows).clamp(0, past as i32) as usize;
        core::mem::replace(&mut self.back, back) != back
    }

    fn row_area(&self, y: usize) -> Area {
        Area::new(0, self.left.1 + y as i32 * self.cell.1, self.pane.size().0, self.cell.1)
    }

    pub fn draw(&mut self, term: &Term, all: bool, rows: &[usize], over: Option<&str>) -> Result<()> {
        let areas: Vec<Area> = if all || self.back > 0 { Vec::from([self.pane.area()]) } else { rows.iter().map(|&y| self.row_area(y)).collect() };
        if areas.is_empty() {
            return Ok(());
        }
        let (size, cell, left, back) = (self.size, self.cell, self.left, self.back);
        let whole = self.pane.area();
        let bar = self.pane.by(30);
        let writer = &mut self.writer;
        let paint_all = |on: &mut Canvas<'_>| {
            let clip = on.clip();
            on.put(clip, solid(PAPER));
            for y in 0..term.rows {
                let top = left.1 + y as i32 * cell.1;
                if on.shows(Area::new(0, top, whole.w, cell.1)) {
                    draw_row(on, writer, term.row(y, back), (left.0, top), cell, size);
                }
            }
            if term.cursor && back == 0 && over.is_none() {
                let x = left.0 + round(term.x as f32 * cell.0);
                let at = Area::new(x, left.1 + term.y as i32 * cell.1, round(cell.0).max(2), cell.1);
                on.fill(at, paint(INK, 110));
            }
            if back > 0 {
                let track = Area::new(whole.w - 6, 4, 3, whole.h - 8);
                let all_rows = (term.past() + term.rows) as i32;
                let long = (track.h * term.rows as i32 / all_rows).max(24);
                let from = track.y + (track.h - long) * (term.past() - back) as i32 / (term.past() as i32).max(1);
                on.round(Area::new(track.x, from, 3, long), Corners::all(1.5), paint(0xFFFFFF, 90));
            }
            if let Some(words) = over {
                let a = Area::new(0, whole.h - bar, whole.w, bar);
                on.put(a, solid(0x20263A));
                let base = a.y + round((a.h as f32 + writer.letters().capital(Face::Plain, bar as f32 * 0.44)) / 2.0);
                writer.write(on, bar as f32 * 0.4, base, Face::Plain, bar as f32 * 0.44, words, solid(0xE8ECF6));
            }
        };
        self.pane.draw(&areas, paint_all)
    }
}

/// What a key sends to a program on a terminal.
pub fn typed(k: &Key, far_arrows: bool) -> Vec<u8> {
    if k.how == How::Up {
        return Vec::new();
    }
    key_bytes(k.sym, char::from_u32(k.letter).filter(|c| *c != '\0'), (k.held & HELD_SHIFT != 0, k.held & HELD_ALT != 0, k.held & HELD_CTRL != 0), far_arrows)
}

/// A program that is typed to.
pub struct Guest {
    pub process: Process,
    pub keys: Stream,
    make: Make,
    pub held: Vec<u8>,
}

impl Guest {
    pub fn new(process: Process, keys: Stream, make: Make) -> Guest {
        Guest { process, keys, make, held: Vec::new() }
    }

    /// Ctrl+C stops programs that do not know what it means.
    pub fn type_bytes(&mut self, bytes: &[u8]) -> Result<()> {
        if bytes.contains(&CTRL_C) && !matches!(self.make, Make::Linux | Make::Mac) {
            return self.process.kill();
        }
        if self.held.len() < KEYS {
            self.held.extend_from_slice(bytes);
        }
        self.pass_on();
        Ok(())
    }

    pub fn pass_on(&mut self) {
        while !self.held.is_empty() {
            match self.keys.try_write(&self.held) {
                Ok(n) if n > 0 => drop(self.held.drain(..n)),
                Err(Error::NotReady) | Ok(_) => return,
                Err(_) => self.held.clear(),
            }
        }
    }
}
