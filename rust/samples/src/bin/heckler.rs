#![no_std]
#![no_main]

extern crate alloc;

use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::shared::Shared;
use aphelion::sound::{self, DATA, Kind, Request, Ring, Speaker};
use aphelion::{Error, Handle, Ready, Result, Start, println, time};
use core::time::Duration;

aphelion::main!(run);

const S16: u8 = 2;
const PATIENCE: Duration = Duration::from_secs(5);

struct Heckler {
    line: Speaker,
    wrong: i64,
}

fn request(kind: Kind) -> Request {
    Request { kind, form: S16, channels: 2, rate: 48000, name: String::from("heckler") }
}

fn memory(pages: usize) -> Result<Shared> {
    Shared::new(pages * 4096)
}

fn answer(talk: &Channel) -> Result<String> {
    loop {
        talk.0.wait(Ready::READABLE | Ready::HANGUP, Some(PATIENCE))?;
        let m = talk.try_receive()?;
        match m.bytes.split_first() {
            Some((&sound::ROOM, _)) => {}
            Some((_, why)) => return Ok(String::from_utf8_lossy(why).into_owned()),
            None => return Ok(String::new()),
        }
    }
}

impl Heckler {
    fn expect(&mut self, good: bool, what: &str) {
        println!("{} {what}", if good { "ok   " } else { "WRONG" });
        self.wrong += !good as i64;
    }

    fn send(&self, bytes: &[u8], make: &dyn Fn() -> Result<Vec<Handle>>) -> Result<()> {
        loop {
            let line = Channel(self.line.share()?);
            match line.send(bytes, make()?) {
                Err(Error::NotReady) => drop(line.0.wait(Ready::WRITABLE, None)?),
                other => return other,
            }
        }
    }

    fn ask(&self, request: &[u8], ring: &Shared) -> Result<Channel> {
        loop {
            let (mine, theirs) = Channel::pair()?;
            let line = Channel(self.line.share()?);
            match line.send(request, Vec::from([theirs.0, ring.share()?])) {
                Err(Error::NotReady) => drop(line.0.wait(Ready::WRITABLE, None)?),
                other => return other.map(|()| mine),
            }
        }
    }

    fn refused(&mut self, request: Request, pages: usize, wanted: &str, what: &str) -> Result<()> {
        let ring = memory(pages)?;
        let talk = self.ask(&request.write(), &ring)?;
        let said = answer(&talk)?;
        self.expect(said.contains(wanted), what);
        if !said.contains(wanted) {
            println!("      it said: {said}");
        }
        Ok(())
    }

    fn rubbish(&mut self) -> Result<()> {
        let good = request(Kind::Sing).write();
        let none = || Ok(Vec::new());
        let two_ends = || Channel::pair().map(|(a, b)| Vec::from([a.0, b.0]));
        let three = || Ok(Vec::from([memory(9)?.share()?, memory(9)?.share()?, memory(9)?.share()?]));
        let backwards = || Ok(Vec::from([memory(9)?.share()?, Channel::pair()?.0.0]));
        self.send(&[], &none)?;
        self.send(&good, &none)?;
        self.send(&good, &two_ends)?;
        self.send(&good, &three)?;
        self.send(&good, &backwards)?;
        self.send(&good[..5], &two_ends)?;
        self.send(&[0xFF; 256], &two_ends)?;
        let mut dice = 0x1234_5678u32;
        for _ in 0..300 {
            let mut b = good.clone();
            for _ in 0..3 {
                dice = dice.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                let at = (dice >> 16) as usize % b.len();
                b[at] = (dice >> 8) as u8;
            }
            self.send(&b, &two_ends)?;
        }
        println!("ok    300 damaged requests were sent");
        Ok(())
    }

    fn senseless(&mut self) -> Result<()> {
        let base = request(Kind::Sing);
        self.refused(Request { rate: 0, ..base.clone() }, 9, "makes no sense", "a rate of nothing is refused")?;
        self.refused(Request { rate: u32::MAX, ..base.clone() }, 9, "makes no sense", "a rate beyond reason is refused")?;
        self.refused(Request { channels: 0, ..base.clone() }, 9, "makes no sense", "sound without a channel is refused")?;
        self.refused(Request { channels: 255, ..base.clone() }, 9, "makes no sense", "255 channels are refused")?;
        self.refused(Request { form: 9, ..base.clone() }, 9, "makes no sense", "an unknown form is refused")?;
        self.refused(base.clone(), 1, "wrong size", "memory without room for a sample is refused")?;
        self.refused(base, 1200, "wrong size", "far too much memory is refused")?;
        self.refused(Request { rate: 44100, ..request(Kind::Listen) }, 9, "the microphone gives", "a microphone at another rate is refused")
    }

    fn liars(&mut self) -> Result<()> {
        for (written, what) in [(u64::MAX, "a count beyond the end"), (1 << 40, "a count far ahead"), (40_000, "a count just over the ring")] {
            let ring = Ring::new(memory(9)?, 4).ok_or(Error::Invalid)?;
            ring.set_written(written);
            let talk = self.ask(&request(Kind::Sing).write(), &ring.memory)?;
            let said = answer(&talk)?;
            self.expect(said.contains("filled wrongly"), what);
        }
        let ring = Ring::new(memory(9)?, 4).ok_or(Error::Invalid)?;
        let talk = self.ask(&request(Kind::Sing).write(), &ring.memory)?;
        ring.memory.write(8, &vec![0xEE; DATA - 8]);
        ring.set_written(0);
        self.expect(answer(&talk)?.is_empty(), "a scribbled header with nothing written just ends");
        Ok(())
    }

    fn crowd(&mut self) -> Result<()> {
        let mut all = Vec::new();
        for _ in 0..40 {
            let ring = memory(9)?;
            all.push((self.ask(&request(Kind::Sing).write(), &ring)?, ring));
        }
        time::sleep(Duration::from_millis(700));
        let mut turned_away = 0;
        for (talk, _) in &all {
            if let Ok(m) = talk.try_receive() {
                turned_away += m.bytes.starts_with(&[sound::REFUSED]) as u32;
            }
        }
        self.expect((16..40).contains(&turned_away), "a crowd of 40 is turned away at the limit");
        for (talk, _) in &all {
            for n in 0..40u8 {
                let _ = talk.send(&[sound::LOUDNESS, n.wrapping_mul(37)], Vec::new());
                let _ = talk.send(&[n; 200], Vec::from([memory(1)?.share()?]));
            }
        }
        drop(all);
        time::sleep(Duration::from_millis(300));
        let mut voice = self.line.sing("after", 48000, 2, S16, 4)?;
        let mut sung = Err(Error::Limit);
        for _ in 0..20 {
            sung = voice.write(&[0; 4096]).and_then(|()| voice.finish());
            if sung.is_ok() {
                break;
            }
            time::sleep(Duration::from_millis(100));
            voice = self.line.sing("after", 48000, 2, S16, 4)?;
        }
        self.expect(sung.is_ok(), "after the crowd has left, there is room again");
        Ok(())
    }
}

fn run(start: Start) -> Result<i64> {
    let mut h = Heckler { line: start.sound.ok_or(Error::Invalid)?, wrong: 0 };
    h.rubbish()?;
    h.senseless()?;
    h.liars()?;
    h.crowd()?;
    println!("{}", if h.wrong == 0 { "the heckler gives up" } else { "THE HECKLER WON" });
    Ok(h.wrong)
}
