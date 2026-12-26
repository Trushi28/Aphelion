#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use aphelion::file::{File, Folder};
use aphelion::sound::HUSHED;
use aphelion::{Error, Start, println};
use chorus::shape::{Form, Shape};
use chorus::sinc::RATE;
use chorus::wave;

const HEAD: u64 = 44;
const PART: usize = 16 * 1024;
const LONGEST: u64 = RATE as u64 * 4 * 60 * 60;
const MOST_NAMES: u32 = 1000;

aphelion::main!(run);

fn fresh(work: &Folder, wanted: &str) -> Result<(String, File), String> {
    let base = wanted.strip_suffix(".wav").unwrap_or(wanted);
    for n in 1..MOST_NAMES {
        let name = if n == 1 { format!("{base}.wav") } else { format!("{base} {n}.wav") };
        match work.create(&name) {
            Ok(file) => return Ok((name, file)),
            Err(Error::Exists) => {}
            Err(e) => return Err(format!("{name}: {e}")),
        }
    }
    Err(format!("there are too many recordings called {base}"))
}

fn run(start: Start) -> Result<(), String> {
    let wanted = start.args.get(1).ok_or("tell me what to call the recording")?;
    let work = start.work.ok_or("I was given no place to write in")?;
    let line = start.sound.ok_or("this computer has no sound")?;
    let shape = Shape::new(RATE, 2, Form::S16).ok_or("the microphone gives no sound I know")?;
    let mut voice = line.listen(wanted).map_err(|e| e.to_string())?;
    let mut bytes = alloc::vec![0u8; PART];
    let first = match voice.read(&mut bytes) {
        Ok(n) => n,
        Err(Error::Cancelled) if voice.why() == HUSHED => return Err("the microphone gave nothing to keep".to_string()),
        Err(Error::Cancelled) => return Err(voice.why().to_string()),
        Err(e) => return Err(e.to_string()),
    };
    let (name, file) = fresh(&work, wanted)?;
    println!("● {name}");
    let mut whole = 0u64;
    let mut have = first;
    let ended = file.write_at(0, &wave::header(shape, 0)).and_then(|()| {
        loop {
            file.write_at(HEAD + whole, &bytes[..have])?;
            whole += have as u64;
            if whole >= LONGEST {
                return Ok(());
            }
            have = match voice.read(&mut bytes) {
                Err(Error::Cancelled | Error::Closed) => return Ok(()),
                other => other?,
            };
        }
    });
    let kept = file.write_at(0, &wave::header(shape, whole as u32)).map_err(|e| format!("{name}: {e}"));
    ended.map_err(|e| format!("{name}: {e}"))?;
    kept?;
    let seconds = whole / 4 / RATE as u64;
    println!("{name} is on the desk, {}:{:02}", seconds / 60, seconds % 60);
    Ok(())
}
