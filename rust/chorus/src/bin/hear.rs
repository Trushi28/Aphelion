#![no_std]
#![no_main]

extern crate alloc;

use alloc::boxed::Box;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::sound::{HUSHED, Speaker, Voice};
use aphelion::{Error, Start, println};
use chorus::song::Song;

const BLOCK: usize = 2048;

aphelion::main!(run);

fn told(e: Error) -> String {
    e.to_string()
}

fn stopped(voice: &Voice, e: Error) -> String {
    match e {
        Error::Cancelled => voice.why().to_string(),
        Error::Closed => "the chorus went away".to_string(),
        other => other.to_string(),
    }
}

fn play(speaker: &Speaker, name: &str, song: &mut Song) -> Result<(), String> {
    println!("♪ {name}, {}:{:02}", song.seconds() / 60, song.seconds() % 60);
    let mut voice = speaker.sing(name, song.rate, song.channels, song.form, song.frame).map_err(told)?;
    let mut said = None;
    let mut bytes = Vec::new();
    loop {
        let words = song.words(song.at()).map(String::from);
        if words != said {
            words.iter().for_each(|w| println!("♪ {w}"));
            said = words;
        }
        bytes.clear();
        if song.next(BLOCK, &mut bytes)? == 0 {
            return voice.finish().map_err(|e| stopped(&voice, e));
        }
        voice.write(&bytes).map_err(|e| stopped(&voice, e))?;
    }
}

fn run(start: Start) -> Result<(), String> {
    let name = start.args.get(1).ok_or("tell me what to play")?;
    let work = start.work.ok_or("I was given no place to look in")?;
    let speaker = start.sound.ok_or("this computer has no sound")?;
    let file = work.read(name).map_err(|e| format!("{name}: {e}"))?;
    let size = file.about().map_err(told)?.size;
    let mut song = Song::open(size, Box::new(move |at, to| file.read_whole(at, to).is_ok())).map_err(|e| format!("{name}: {e}"))?;
    let played = play(&speaker, name, &mut song);
    match played {
        Err(why) if why != HUSHED => Err(format!("{name}: {why}")),
        _ => Ok(()),
    }
}
