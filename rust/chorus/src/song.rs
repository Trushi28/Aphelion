use crate::shape::Form;
use crate::sinc::RATE;
use crate::tune::{self, Player, Tune};
use crate::wave::{self, Clip};
use alloc::boxed::Box;
use alloc::rc::Rc;
use alloc::string::{String, ToString};
use alloc::vec::Vec;

const LONGEST_PAGE: u64 = 1 << 20;

/// Fills the bytes from somewhere in the file, or says that it cannot.
pub type Fetch = Box<dyn FnMut(u64, &mut [u8]) -> bool>;

enum Inside {
    Wave(Clip, Fetch),
    Tune(Rc<Tune>, Player<Rc<Tune>>),
}

/// Something that can be played from any place on, whatever it is made of.
pub struct Song {
    inside: Inside,
    pub rate: u32,
    pub channels: u8,
    pub form: u8,
    /// The bytes of one frame.
    pub frame: usize,
    /// In frames.
    pub long: u64,
    at: u64,
}

impl Song {
    pub fn open(size: u64, mut fetch: Fetch) -> Result<Song, String> {
        let mut mark = [0u8; 4];
        if size >= 4 && !fetch(0, &mut mark) {
            return Err("it cannot be read".to_string());
        }
        if &mark == b"RIFF" {
            let clip = wave::find(size, &mut fetch)?;
            let (s, frame) = (clip.shape, clip.shape.frame());
            let long = clip.bytes / frame as u64;
            return Ok(Song { rate: s.rate, channels: s.channels as u8, form: s.form as u8, frame, long, at: 0, inside: Inside::Wave(clip, fetch) });
        }
        if size > LONGEST_PAGE {
            return Err("it is neither a wave file nor a page of notes".to_string());
        }
        let mut page = alloc::vec![0u8; size as usize];
        if !fetch(0, &mut page) {
            return Err("it cannot be read".to_string());
        }
        Song::written(core::str::from_utf8(&page).map_err(|_| "it is neither a wave file nor a page of notes")?)
    }

    pub fn written(text: &str) -> Result<Song, String> {
        let tune = Rc::new(tune::read(text)?);
        Ok(Song { rate: RATE, channels: 2, form: Form::F32 as u8, frame: 8, long: tune.frames, at: 0, inside: Inside::Tune(tune.clone(), Player::new(tune)) })
    }

    /// The frame that comes next.
    pub fn at(&self) -> u64 {
        self.at
    }

    pub fn seconds(&self) -> u64 {
        self.long / self.rate.max(1) as u64
    }

    pub fn go_to(&mut self, frame: u64) {
        self.at = frame.min(self.long);
        if let Inside::Tune(_, player) = &mut self.inside {
            player.go_to(self.at);
        }
    }

    /// The line of a tune that belongs to this moment.
    pub fn words(&self, at: u64) -> Option<&str> {
        let Inside::Tune(tune, _) = &self.inside else { return None };
        tune.words.iter().rev().find(|(from, _)| *from <= at).map(|(_, line)| line.as_str())
    }

    /// Adds up to so many frames. Nothing added means that the song is over.
    pub fn next(&mut self, frames: usize, out: &mut Vec<u8>) -> Result<usize, String> {
        match &mut self.inside {
            Inside::Wave(clip, fetch) => {
                let n = (self.long - self.at).min(frames as u64) as usize;
                let from = out.len();
                out.resize(from + n * self.frame, 0);
                if n > 0 && !fetch(clip.start + self.at * self.frame as u64, &mut out[from..]) {
                    out.truncate(from);
                    return Err("the file became shorter while it played".to_string());
                }
                self.at += n as u64;
                Ok(n)
            }
            Inside::Tune(_, player) => {
                let mut block = [[0.0f32; 2]; 256];
                let mut all = 0;
                while all < frames {
                    let want = (frames - all).min(block.len());
                    let n = player.fill(&mut block[..want]);
                    block[..n].iter().flatten().for_each(|v| out.extend_from_slice(&(v / 32768.0).to_le_bytes()));
                    all += n;
                    if n < want {
                        break;
                    }
                }
                self.at = player.at();
                Ok(all)
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::shape::Shape;

    fn of(bytes: Vec<u8>) -> Result<Song, String> {
        let size = bytes.len() as u64;
        Song::open(size, Box::new(move |at, to| bytes.get(at as usize..at as usize + to.len()).map(|b| to.copy_from_slice(b)).is_some()))
    }

    fn all(song: &mut Song, step: usize) -> Vec<u8> {
        let mut out = Vec::new();
        while song.next(step, &mut out).unwrap() > 0 {}
        out
    }

    #[test]
    fn a_wave_file_plays_from_any_place() {
        let sound: Vec<u8> = (0..40_000u32).map(|i| (i * 7 % 251) as u8).collect();
        let mut file = wave::header(Shape::new(8000, 2, Form::S16).unwrap(), sound.len() as u32).to_vec();
        file.extend_from_slice(&sound);
        let mut s = of(file).unwrap();
        assert_eq!((s.long, s.seconds(), s.frame, s.words(0)), (10_000, 1, 4, None));
        assert_eq!(all(&mut s, 333), sound);
        s.go_to(9_000);
        assert_eq!(all(&mut s, 77), sound[36_000..]);
        s.go_to(u64::MAX);
        assert_eq!((all(&mut s, 77).len(), s.at()), (0, 10_000));
    }

    #[test]
    fn a_tune_goes_on_from_where_it_was_put() {
        let page = "First\npace 240\nbell: c - e -\n\nSecond\norgan: g - - - c5 - - -\n";
        let mut s = of(page.as_bytes().to_vec()).unwrap();
        let step = RATE as u64 / 4;
        assert_eq!((s.long, s.words(0), s.words(step * 4)), (step * 12, Some("First"), Some("Second")));
        let whole = all(&mut s, 1000);
        assert!(whole.len() as u64 >= s.long * 8);
        s.go_to(step * 8);
        let rest = all(&mut s, 1000);
        assert_eq!(rest, whole[(step * 8) as usize * 8..]);
        assert!(rest.chunks_exact(4).any(|b| f32::from_le_bytes(b.try_into().unwrap()).abs() > 0.05));
    }

    #[test]
    fn what_is_no_song_says_so() {
        assert!(of(Vec::new()).is_err() && of(b"RIF".to_vec()).is_err() && of(b"RIFFxxxxWAVE".to_vec()).is_err());
        assert!(of(alloc::vec![0xFF; 100]).err().unwrap().contains("neither"));
        assert!(of(alloc::vec![b'a'; LONGEST_PAGE as usize + 1]).is_err());
    }
}
