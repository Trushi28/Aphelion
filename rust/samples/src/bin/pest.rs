#![no_std]
#![no_main]

extern crate alloc;

use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::{Comet, HELLO, Hello, Kind, MOST_LETTER, NOBODY, Place, Request, Why, letter_head};
use aphelion::cord::{self, Cord};
use aphelion::shared::Shared;
use aphelion::{Error, Handle, Ready, Result, Start, println, time};
use core::time::Duration;

aphelion::main!(run);

const HOME: [u8; 4] = [127, 0, 0, 1];
const PATIENCE: Duration = Duration::from_secs(5);
const ROOM: usize = 32768;
const CROWD: usize = 50;

struct Dice(u32);

impl Dice {
    fn roll(&mut self, below: usize) -> usize {
        self.0 = self.0.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
        (self.0 >> 12) as usize % below
    }
}

struct Pest {
    comet: Comet,
    wrong: i64,
    dice: Dice,
}

fn hello(cord: &Cord) -> Option<Hello> {
    cord.0.wait(Ready::READABLE | Ready::HANGUP, Some(PATIENCE)).ok()?;
    let mut b = [0; HELLO];
    let n = cord.try_read(&mut b).ok()?;
    Hello::read(&b[..n])
}

fn why(cord: &Cord) -> Option<Why> {
    hello(cord)?.why
}

impl Pest {
    fn expect(&mut self, good: bool, what: &str) {
        println!("{} {what}", if good { "ok   " } else { "WRONG" });
        self.wrong += !good as i64;
    }

    fn send(&self, bytes: &[u8], make: &dyn Fn() -> Result<Vec<Handle>>) -> Result<()> {
        loop {
            let line = Channel(self.comet.share()?);
            match line.send(bytes, make()?) {
                Err(Error::NotReady) => drop(line.0.wait(Ready::WRITABLE, None)?),
                other => return other,
            }
        }
    }

    fn ask(&self, request: &Request, flags: u64) -> Result<Cord> {
        let bytes = request.write().ok_or(Error::Invalid)?;
        loop {
            let (mine, theirs) = Cord::pair(ROOM, flags)?;
            let line = Channel(self.comet.share()?);
            match line.send(&bytes, Vec::from([theirs.0])) {
                Err(Error::NotReady) => drop(line.0.wait(Ready::WRITABLE, None)?),
                other => return other.map(|()| mine),
            }
        }
    }

    fn rubbish(&mut self) -> Result<()> {
        let nothing = || Ok(Vec::new());
        let channel = || Channel::pair().map(|(a, _)| Vec::from([a.0]));
        let cord = || Cord::pair(4096, 0).map(|(a, _)| Vec::from([a.0]));
        let memory = || Ok(Vec::from([Shared::new(4096)?.share()?]));
        let many = || Ok(Vec::from([Channel::pair()?.0.0, Cord::pair(4096, 0)?.0.0, Shared::new(4096)?.share()?]));
        let makers: [&dyn Fn() -> Result<Vec<Handle>>; 5] = [&nothing, &channel, &cord, &memory, &many];
        let kinds = [Kind::Call, Kind::Answer, Kind::Post, Kind::Find, Kind::Knock, Kind::State];
        for kind in kinds {
            let good = Request::new(kind, "pest", "127.0.0.1", 9).write().ok_or(Error::Invalid)?;
            for make in makers {
                self.send(&good, make)?;
                self.send(&good[..5], make)?;
            }
        }
        for make in makers {
            self.send(&[], make)?;
            self.send(&[0xFF; 256], make)?;
        }
        for i in 0..400 {
            let mut b = Request::new(kinds[i % 6], "pest", "10.0.2.2", 80).write().ok_or(Error::Invalid)?;
            for _ in 0..3 {
                let at = self.dice.roll(b.len());
                b[at] = self.dice.roll(256) as u8;
            }
            let make = makers[self.dice.roll(5)];
            self.send(&b, make)?;
        }
        println!("ok    470 broken requests were sent");
        Ok(())
    }

    /// A door whose owner can never be told anything must not stay open.
    fn unheard(&mut self) -> Result<()> {
        let memory = || Ok(Vec::from([Shared::new(4096)?.share()?]));
        let cord = || Cord::pair(4096, 0).map(|(a, _)| Vec::from([a.0]));
        let gone = || Channel::pair().map(|(a, _)| Vec::from([a.0]));
        let makers: [(&dyn Fn() -> Result<Vec<Handle>>, &str); 3] = [(&memory, "memory"), (&cord, "a cord"), (&gone, "a channel nobody holds")];
        for (i, (make, what)) in makers.into_iter().enumerate() {
            let port = 4010 + i as u16;
            self.send(&Request::new(Kind::Answer, "pest", "", port).write().ok_or(Error::Invalid)?, make)?;
            let said = hello(&self.ask(&Request::new(Kind::Call, "pest", "127.0.0.1", port), 0)?).map(|h| h.why);
            self.expect(said == Some(Some(Why::Refused)), what);
            if said != Some(Some(Why::Refused)) {
                println!("      opened a door that stayed: {said:?}");
            }
        }
        Ok(())
    }

    fn refused(&mut self) -> Result<()> {
        let call = |place: &str, port| Request::new(Kind::Call, "pest", place, port);
        for (request, flags, wanted, what) in [
            (call("127.0.0.1", 9), 0, Why::Refused, "a call to nobody is refused"),
            (call("127.0.0.1", 0), 0, Why::NoWay, "a call to no port has no way there"),
            (call("", 80), 0, Why::NoSuchName, "a call to no place names no place"),
            (call("two words", 80), 0, Why::NoSuchName, "a name with a space names no place"),
            (Request::new(Kind::Post, "pest", "9.9.9.9", 0), cord::WHOLE, Why::NoWay, "a post box elsewhere has no way there"),
        ] {
            let said = why(&self.ask(&request, flags)?);
            self.expect(said == Some(wanted), what);
            if said != Some(wanted) {
                println!("      it said: {said:?}");
            }
        }
        Ok(())
    }

    fn letters(&mut self) -> Result<()> {
        let box_ = self.ask(&Request::new(Kind::Post, "pest", "", 0), cord::WHOLE)?;
        let at = hello(&box_).ok_or(Error::Invalid)?.here;
        let to = Place { ip: HOME, port: at.port };
        box_.write_all(&[&letter_head(to, 4)[..], b"mine"].concat())?;
        let mut back = [0; 64];
        box_.0.wait(Ready::READABLE, Some(PATIENCE))?;
        let n = box_.try_read(&mut back)?;
        self.expect(n == 12 && &back[8..12] == b"mine", "a letter to oneself arrives");
        for (length, place) in [(NOBODY, to), (0xFFFE, to), (9, Place { ip: [0; 4], port: 0 }), (1472, Place { ip: [255; 4], port: 1 })] {
            box_.write_all(&letter_head(place, length))?;
        }
        drop(box_);
        let mut ended = 0;
        for bytes in [&[1u8, 2, 3][..], &letter_head(to, 200)[..], &letter_head(to, u16::MAX)[..], &[0; 8]] {
            let cord = self.ask(&Request::new(Kind::Post, "pest", "", 0), cord::WHOLE)?;
            let _ = hello(&cord);
            for _ in 0..20 {
                let _ = cord.try_write(bytes);
            }
            ended += (cord.0.wait(Ready::HANGUP, Some(Duration::from_millis(300))).is_ok()) as u32;
        }
        println!("ok    letters cut short were sent, {ended} boxes were taken away for it");
        let whole = self.comet.post(0).map_err(|_| Error::Invalid)?;
        whole.send(Place { ip: HOME, port: whole.at.port }, &vec![7; MOST_LETTER])?;
        self.expect(whole.receive()?.1.is_some_and(|d| d.len() == MOST_LETTER), "the longest letter still arrives whole");
        Ok(())
    }

    fn crowd(&mut self) -> Result<()> {
        let door = self.comet.answer(0).map_err(|_| Error::Invalid)?;
        let mut held = Vec::new();
        let mut answers = 0;
        for i in 0..CROWD {
            let cord = self.ask(&Request::new(Kind::Call, "pest", "127.0.0.1", if i % 2 == 0 { door.at.port } else { 9 }), 0)?;
            if i % 3 == 0 {
                drop(cord);
            } else {
                held.push(cord);
            }
        }
        for cord in &held {
            answers += hello(cord).is_some() as usize;
        }
        self.expect(answers == held.len(), "everybody in a crowd gets an answer");
        for (i, cord) in held.iter().enumerate() {
            let _ = cord.try_write(&[i as u8; 4096]);
            if i % 2 == 0 {
                let _ = cord.cut();
            }
        }
        drop(door);
        drop(held);
        let mut posts = Vec::new();
        let mut last = None;
        while posts.len() < CROWD {
            match self.comet.post(0) {
                Ok(p) => posts.push(p),
                Err(why) => {
                    last = Some(why);
                    break;
                }
            }
        }
        self.expect(last.is_none_or(|w| w == Why::TooMany), "too many post boxes is said to be too many");
        println!("ok    {} post boxes at once", posts.len());
        Ok(())
    }

    fn calm(&mut self) -> Result<()> {
        let mut good = false;
        for _ in 0..20 {
            good = self.talk_to_itself().is_ok();
            if good {
                break;
            }
            time::sleep(Duration::from_millis(100));
        }
        self.expect(good, "after all that an ordinary conversation works");
        self.expect(self.comet.state().is_ok_and(|s| s.card && s.address.is_some()), "and Comet knows where it is");
        Ok(())
    }

    fn talk_to_itself(&self) -> core::result::Result<(), Why> {
        let door = self.comet.answer(0)?;
        let near = self.comet.call("127.0.0.1", door.at.port)?;
        let far = door.visitor()?;
        near.cord.write_all(b"is it still quiet here?")?;
        near.cord.finish()?;
        let mut said = Vec::new();
        let mut part = [0; 16];
        loop {
            match far.cord.read(&mut part)? {
                0 => break,
                n => said.extend_from_slice(&part[..n]),
            }
        }
        if said == b"is it still quiet here?" { Ok(()) } else { Err(Why::Broken) }
    }
}

fn run(start: Start) -> Result<i64> {
    let mut p = Pest { comet: start.comet.ok_or(Error::Invalid)?, wrong: 0, dice: Dice(0x1234_5678) };
    p.rubbish()?;
    p.unheard()?;
    p.refused()?;
    p.letters()?;
    p.crowd()?;
    p.calm()?;
    let last = String::from(if p.wrong == 0 { "the pest gives up" } else { "THE PEST WON" });
    println!("{last}");
    Ok(p.wrong)
}
