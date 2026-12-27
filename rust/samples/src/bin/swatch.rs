#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use aphelion::pane::Pane;
use aphelion::pane::canvas::paint::solid;
use aphelion::pane::canvas::shell::Order;
use aphelion::pane::canvas::talk::{How, Shape, Tell, Touch};
use aphelion::pane::canvas::{Area, Canvas, Face, Writer};
use aphelion::{Error, Start, println};
use core::time::Duration;

aphelion::main!(run);

const COLOURS: [u32; 6] = [0x2F6F4F, 0x6F2F4F, 0x2F4F7F, 0x7F5F2F, 0x4F2F7F, 0x2F7F7F];

struct Card {
    pane: Pane,
    writer: Writer<'static>,
    colour: u32,
    title: String,
    marks: Vec<(i32, i32)>,
    turns: u32,
    rolled: i32,
}

impl Card {
    fn draw(&mut self, areas: &[Area]) -> aphelion::Result<()> {
        let (w, h) = self.pane.size();
        let (size, by) = (self.pane.by(20) as f32, self.pane.by(1));
        let (writer, colour, title, marks) = (&mut self.writer, self.colour, &self.title, &self.marks);
        let paint = |c: &mut Canvas<'_>| {
            c.put(Area::new(0, 0, w, h), solid(colour));
            writer.write(c, 16.0 * by as f32, 40 * by, Face::Plain, size, title, solid(0xFFFFFF));
            c.put(Area::new(w - 10, h - 10, 10, 10), solid(0xFFFFFF));
            marks.iter().for_each(|m| c.put(Area::new(m.0 - 3, m.1 - 3, 6, 6), solid(0xFFD166)));
        };
        self.pane.draw(areas, paint)
    }

    fn tell(&self, text: &str) {
        println!("{}: {text}", self.title);
    }

    fn hear(&mut self, told: Tell) -> aphelion::Result<bool> {
        match told {
            Tell::Size { w, h, scale } => {
                self.tell(&format!("size {w} {h} at {scale}"));
                self.draw(&[Area::new(0, 0, w as i32, h as i32)])?;
            }
            Tell::Key(k) if k.how == How::Down && k.letter == 'q' as u32 => return Ok(false),
            Tell::Key(k) if k.how == How::Down && k.letter == 'p' as u32 => panic!("on purpose"),
            Tell::Key(k) if k.how == How::Down && k.letter == 'o' as u32 => {
                self.tell("gives an order that only the shell may give");
                self.pane.order(Order::Space(3))?;
            }
            Tell::Key(k) => self.tell(&format!("key {:#x} {:?} {}", k.code, k.how, char::from_u32(k.letter).filter(|c| !c.is_control()).unwrap_or('-'))),
            Tell::Point { how: how @ (Touch::Down | Touch::Up), button, clicks, x, y, .. } => {
                self.tell(&format!("button {button} {how:?} {clicks} at {x} {y}"));
                if how == Touch::Down {
                    let (x, y) = (x as i32, y as i32);
                    self.marks.push((x, y));
                    self.draw(&[Area::new(x - 3, y - 3, 6, 6)])?;
                }
            }
            Tell::Roll { y, .. } => {
                self.rolled += y as i32;
                self.tell(&format!("rolled {}", self.rolled));
            }
            Tell::Tick { .. } if self.turns > 0 => {
                self.turns -= 1;
                self.colour = self.colour.wrapping_add(0x010203) & 0x7F7F7F;
                self.draw(&[self.pane.area()])?;
                if self.turns > 0 { self.pane.soon()? } else { self.tell("turned") }
            }
            Tell::Front(on) => self.tell(if on { "in front" } else { "behind" }),
            Tell::Missed => self.tell("missed something"),
            Tell::Close => {
                self.tell("closing");
                return Ok(false);
            }
            Tell::Ended(why) => {
                self.tell(&format!("ended: {why}"));
                return Ok(false);
            }
            _ => {}
        }
        Ok(true)
    }
}

fn run(start: Start) -> aphelion::Result<()> {
    let panes = start.panes.ok_or(Error::Invalid)?;
    let number = |at: usize, or: usize| start.args.get(at).and_then(|a| a.parse().ok()).unwrap_or(or);
    let (count, turns) = (number(1, 1).clamp(1, COLOURS.len()), number(2, 0) as u32);
    let mut cards = Vec::new();
    for (i, &colour) in COLOURS[..count].iter().enumerate() {
        let title = format!("swatch {}", i + 1);
        let mut pane = panes.open(&title, 360, 240)?;
        pane.set_shape(if i % 2 == 0 { Shape::Cross } else { Shape::Hand })?;
        if turns > 0 {
            pane.soon()?;
        }
        let writer = pane.writer().ok_or(Error::Invalid)?;
        cards.push(Card { pane, writer, colour, title, marks: Vec::new(), turns, rolled: 0 });
    }
    while !cards.is_empty() {
        let mut watch: Vec<_> = cards.iter().filter_map(|c| c.pane.handle()).map(|h| aphelion::Watch::new(h, aphelion::Ready::READABLE | aphelion::Ready::HANGUP)).collect();
        let limit = if cards.iter().any(|c| c.pane.has_news()) { Duration::ZERO } else { Duration::from_secs(1) };
        let _ = aphelion::wait_any(&mut watch, Some(limit));
        drop(watch);
        let mut i = 0;
        while i < cards.len() {
            let mut stays = true;
            while let Some(told) = if stays { cards[i].pane.try_next()? } else { None } {
                stays = cards[i].hear(told)?;
            }
            if stays { i += 1 } else { drop(cards.remove(i)) }
        }
    }
    println!("every swatch is closed");
    Ok(())
}
