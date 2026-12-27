use alloc::vec::Vec;
use aphelion::sound::{Speaker, Voice};
use aphelion::time;
use core::time::Duration;

const RATE: u32 = 48_000;
const SIXTEEN: u8 = 2;
const AHEAD: u64 = RATE as u64 / 12;
const REST: Duration = Duration::from_millis(1500);

/// From one pitch to another in so many milliseconds.
pub type Note = (f32, f32, u32);

/// Short sounds that start at once; a new one takes the place of the last.
pub struct Beeps {
    speaker: Option<Speaker>,
    voice: Option<Voice>,
    wave: Vec<u8>,
    at: usize,
    sent: u64,
    last: Duration,
    pub muted: bool,
}

impl Beeps {
    pub fn new(speaker: Option<Speaker>) -> Beeps {
        Beeps { speaker, voice: None, wave: Vec::new(), at: 0, sent: 0, last: Duration::ZERO, muted: false }
    }

    pub fn play(&mut self, notes: &[Note], loud: f32) {
        let Some(speaker) = self.speaker.as_ref().filter(|_| !self.muted) else { return };
        self.wave.clear();
        self.at = 0;
        let mut turn = 0.0f32;
        for &(from, to, ms) in notes {
            let n = RATE * ms / 1000;
            for i in 0..n {
                let part = i as f32 / n as f32;
                turn += (from + (to - from) * part) / RATE as f32;
                turn -= if turn >= 1.0 { 1.0 } else { 0.0 };
                let soft = (i.min(n - i) as f32 / 160.0).min(1.0) * (1.0 - 0.5 * part);
                let shape = if turn < 0.5 { 4.0 * turn - 1.0 } else { 3.0 - 4.0 * turn };
                let v = (shape * 1.6).clamp(-1.0, 1.0) * soft * loud * 9000.0;
                self.wave.extend_from_slice(&(if from > 0.0 { v as i16 } else { 0 }).to_le_bytes());
            }
        }
        if self.voice.is_none() {
            self.voice = speaker.sing("", RATE, 1, SIXTEEN, 2).ok();
            self.sent = 0;
        }
        self.last = time::since_start();
        self.go_on();
    }

    /// Hands on a little of what is left, so that the next sound does not have to wait long.
    pub fn go_on(&mut self) {
        let Some(voice) = &mut self.voice else { return };
        let now = time::since_start();
        if voice.is_done().is_err() {
            self.voice = None;
            return;
        }
        let ahead = self.sent.saturating_sub(voice.taken());
        let frames = (AHEAD.saturating_sub(ahead) as usize).min(voice.room()).min((self.wave.len() - self.at) / 2);
        if frames > 0 {
            if voice.write(&self.wave[self.at..self.at + 2 * frames]).is_err() {
                self.voice = None;
                return;
            }
            self.at += 2 * frames;
            self.sent += frames as u64;
            self.last = now;
        } else if self.at == self.wave.len() && now - self.last > REST {
            voice.end();
            self.voice = None;
        }
    }

    pub fn is_open(&self) -> bool {
        self.voice.is_some()
    }
}
