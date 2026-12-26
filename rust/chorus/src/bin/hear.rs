#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use aphelion::file::File;
use aphelion::sound::{HUSHED, Speaker, Voice};
use aphelion::{Error, Start, println};
use chorus::shape::Form;
use chorus::sinc::RATE;
use chorus::{tune, wave};

const BLOCK: usize = 512;
const PART: usize = 32 * 1024;
const LONGEST_PAGE: u64 = 1 << 20;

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

fn fill(file: &File, at: u64, to: &mut [u8]) -> Result<(), String> {
    let mut have = 0;
    while have < to.len() {
        match file.read_at(at + have as u64, &mut to[have..]).map_err(told)? {
            0 => return Err("the file became shorter while it played".to_string()),
            n => have += n,
        }
    }
    Ok(())
}

fn play_wave(speaker: &Speaker, name: &str, file: &File) -> Result<(), String> {
    let size = file.about().map_err(told)?.size;
    let clip = wave::find(size, &mut |at, to| fill(file, at, to).is_ok())?;
    let frame = clip.shape.frame();
    let mut left = clip.bytes;
    let mut at = clip.start;
    let seconds = left / frame as u64 / clip.shape.rate as u64;
    println!("♪ {name}, {}:{:02}", seconds / 60, seconds % 60);
    let mut voice = speaker.sing(name, clip.shape.rate, clip.shape.channels as u8, clip.shape.form as u8, frame).map_err(told)?;
    let part = PART / frame * frame;
    let mut bytes = alloc::vec![0u8; part];
    while left > 0 {
        let want = (left as usize).min(part);
        fill(file, at, &mut bytes[..want])?;
        voice.write(&bytes[..want]).map_err(|e| stopped(&voice, e))?;
        at += want as u64;
        left -= want as u64;
    }
    voice.finish().map_err(|e| stopped(&voice, e))
}

fn play_tune(speaker: &Speaker, name: &str, text: &str) -> Result<(), String> {
    let tune = tune::read(text)?;
    let mut voice = speaker.sing(name, RATE, 2, Form::F32 as u8, 8).map_err(told)?;
    let mut player = tune::Player::new(&tune);
    let mut words = tune.words.iter().peekable();
    let mut block = [[0.0f32; 2]; BLOCK];
    loop {
        while let Some((_, line)) = words.next_if(|(when, _)| *when <= player.at()) {
            println!("♪ {line}");
        }
        let n = player.fill(&mut block);
        let mut bytes = [0u8; BLOCK * 8];
        for (b, v) in bytes.chunks_exact_mut(4).zip(block[..n].iter().flatten()) {
            b.copy_from_slice(&(v / 32768.0).to_le_bytes());
        }
        voice.write(&bytes[..n * 8]).map_err(|e| stopped(&voice, e))?;
        if n < BLOCK {
            return voice.finish().map_err(|e| stopped(&voice, e));
        }
    }
}

fn run(start: Start) -> Result<(), String> {
    let name = start.args.get(1).ok_or("tell me what to play")?;
    let work = start.work.ok_or("I was given no place to look in")?;
    let speaker = start.sound.ok_or("this computer has no sound")?;
    let file = work.read(name).map_err(|e| format!("{name}: {e}"))?;
    let mut mark = [0u8; 4];
    let got = file.read_at(0, &mut mark).map_err(told)?;
    let played = if got == 4 && &mark == b"RIFF" {
        play_wave(&speaker, name, &file)
    } else if file.about().map_err(told)?.size > LONGEST_PAGE {
        Err("it is neither a wave file nor a page of notes".to_string())
    } else {
        file.read_text().map_err(told).and_then(|text| play_tune(&speaker, name, &text))
    };
    match played {
        Err(why) if why != HUSHED => Err(format!("{name}: {why}")),
        _ => Ok(()),
    }
}
