use alloc::vec;
use alloc::vec::Vec;

pub const RATE: u32 = 48000;
const PHASES: usize = 256;
const TAPS: usize = 32;
const ONE: u64 = 1 << 32;
const EDGE: f64 = 0.94;

pub fn sine(turns: f64) -> f64 {
    let mut t = turns - turns as i64 as f64;
    if t > 0.5 {
        t -= 1.0;
    } else if t < -0.5 {
        t += 1.0;
    }
    if t > 0.25 {
        t = 0.5 - t;
    } else if t < -0.25 {
        t = -0.5 - t;
    }
    let x = t * core::f64::consts::TAU;
    let (mut term, mut sum) = (x, x);
    for n in 1..9 {
        term *= -x * x / ((2 * n) * (2 * n + 1)) as f64;
        sum += term;
    }
    sum
}

fn window(at: f64) -> f64 {
    if !(0.0..=1.0).contains(&at) {
        return 0.0;
    }
    let cosine = |turns: f64| sine(turns + 0.25);
    0.42 - 0.5 * cosine(at) + 0.08 * cosine(2.0 * at)
}

pub enum Pull {
    Frame([f32; 2]),
    Dry,
    End,
}

pub struct Stretch {
    taps: usize,
    step: u64,
    owed: u64,
    weights: Vec<f32>,
    past: Vec<[f32; 2]>,
    at: usize,
    tail: usize,
}

impl Stretch {
    pub fn new(rate: u32) -> Stretch {
        let step = ((rate as u64) << 32) / RATE as u64;
        if rate == RATE {
            return Stretch { taps: 1, step, owed: ONE, weights: Vec::new(), past: vec![[0.0; 2]], at: 0, tail: 0 };
        }
        let narrow = (rate as f64 / RATE as f64).max(1.0);
        let taps = ((TAPS as f64 * narrow) as usize).next_multiple_of(2);
        let cut = EDGE / narrow;
        let centre = (taps / 2 - 1) as f64;
        let mut weights = vec![0.0; (PHASES + 1) * taps];
        for (phase, row) in weights.chunks_exact_mut(taps).enumerate() {
            let part = phase as f64 / PHASES as f64;
            let value = |k: usize| {
                let x = k as f64 - centre - part;
                let wave = if x == 0.0 { cut } else { sine(x * cut / 2.0) / (x * core::f64::consts::PI) };
                wave * window((x + taps as f64 / 2.0) / taps as f64)
            };
            let whole: f64 = (0..taps).map(value).sum();
            row.iter_mut().enumerate().for_each(|(k, w)| *w = (value(k) / whole) as f32);
        }
        Stretch { taps, step, owed: (taps as u64 / 2 + 1) * ONE, weights, past: vec![[0.0; 2]; taps * 2], at: 0, tail: taps / 2 }
    }

    fn push(&mut self, frame: [f32; 2]) {
        self.past[self.at] = frame;
        if self.taps > 1 {
            self.past[self.at + self.taps] = frame;
        }
        self.at = (self.at + 1) % self.taps;
    }

    fn value(&self) -> [f32; 2] {
        if self.taps == 1 {
            return self.past[0];
        }
        let place = self.owed * PHASES as u64;
        let (phase, part) = ((place >> 32) as usize, (place & (ONE - 1)) as f32 / ONE as f32);
        let near = &self.weights[phase * self.taps..][..self.taps];
        let far = &self.weights[(phase + 1) * self.taps..][..self.taps];
        let mut sum = [0.0f32; 2];
        for ((frame, a), b) in self.past[self.at..][..self.taps].iter().zip(near).zip(far) {
            let w = a + (b - a) * part;
            sum[0] += frame[0] * w;
            sum[1] += frame[1] * w;
        }
        sum
    }

    pub fn fill(&mut self, source: &mut dyn FnMut() -> Pull, out: &mut [[f32; 2]]) -> (usize, bool) {
        for (made, slot) in out.iter_mut().enumerate() {
            while self.owed >= ONE {
                match source() {
                    Pull::Frame(frame) => self.push(frame),
                    Pull::Dry => return (made, false),
                    Pull::End if self.tail == 0 => return (made, true),
                    Pull::End => {
                        self.tail -= 1;
                        self.push([0.0; 2]);
                    }
                }
                self.owed -= ONE;
            }
            *slot = self.value();
            self.owed += self.step;
        }
        (out.len(), false)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn through(rate: u32, input: &[[f32; 2]], part: usize) -> Vec<[f32; 2]> {
        let mut s = Stretch::new(rate);
        let mut from = input.iter();
        let mut all = Vec::new();
        loop {
            let mut block = vec![[0.0; 2]; part];
            let (n, over) = s.fill(&mut || from.next().map_or(Pull::End, |f| Pull::Frame(*f)), &mut block);
            all.extend_from_slice(&block[..n]);
            if over {
                return all;
            }
        }
    }

    fn tone(rate: u32, hz: f64, frames: usize) -> Vec<[f32; 2]> {
        (0..frames).map(|n| [(sine(hz * n as f64 / rate as f64) * 10000.0) as f32, 0.0]).collect()
    }

    #[test]
    fn the_sine_is_the_sine() {
        for n in -5000..5000 {
            let turns = n as f64 / 777.0;
            assert!((sine(turns) - (turns * core::f64::consts::TAU).sin()).abs() < 1e-9, "{turns}");
        }
    }

    #[test]
    fn the_same_speed_changes_nothing() {
        let input: Vec<_> = (0..5000).map(|n| [n as f32, -(n as f32)]).collect();
        assert_eq!(through(RATE, &input, 512), input);
        assert_eq!(through(RATE, &input, 7), input);
        assert!(through(RATE, &[], 7).is_empty());
    }

    #[test]
    fn length_follows_the_speed() {
        for rate in [4000, 8000, 11025, 22050, 32000, 44100, 88200, 96000, 192_000] {
            let input = tone(rate, 100.0, rate as usize / 4);
            let n = through(rate, &input, 512).len();
            assert!(n.abs_diff(12000) <= 1, "{rate}: {n}");
        }
    }

    #[test]
    fn a_tone_stays_that_tone() {
        for (rate, hz) in [(8000, 1000.0), (11025, 2000.0), (22050, 440.0), (44100, 1000.0), (44100, 15000.0), (96000, 5000.0), (192_000, 5000.0)] {
            let got = through(rate, &tone(rate, hz, rate as usize / 2), 512);
            let want = tone(RATE, hz, got.len());
            let (mut wrong, mut whole) = (0.0f64, 0.0f64);
            for (a, b) in got.iter().zip(&want).skip(500).take(got.len() - 1000) {
                wrong += ((a[0] - b[0]) as f64).powi(2);
                whole += (b[0] as f64).powi(2);
            }
            let below = 10.0 * (wrong / whole).log10();
            assert!(below < -60.0, "{rate} {hz}: {below:.1} dB");
        }
    }

    #[test]
    fn a_level_stays_exactly_that_level() {
        for rate in [8000, 44100, 96000] {
            let got = through(rate, &vec![[10000.0, -5000.0]; rate as usize / 4], 512);
            assert!(got[500..got.len() - 500].iter().all(|f| (f[0] - 10000.0).abs() < 0.1 && (f[1] + 5000.0).abs() < 0.1), "{rate}: {:?}", got[1000]);
        }
    }

    #[test]
    fn what_cannot_be_heard_at_the_new_speed_is_gone() {
        for (rate, hz) in [(96000, 30000.0), (192_000, 40000.0)] {
            let got = through(rate, &tone(rate, hz, rate as usize / 4), 512);
            let loudest = got[500..got.len() - 500].iter().fold(0.0f32, |m, f| m.max(f[0].abs()));
            assert!(loudest < 10.0, "{rate} {hz}: {loudest}");
        }
    }

    #[test]
    fn waiting_for_more_loses_nothing() {
        let input = tone(44100, 700.0, 4410);
        let whole = through(44100, &input, 512);
        let mut s = Stretch::new(44100);
        let (mut at, mut calls) = (0, 0);
        let mut all = Vec::new();
        for _ in 0..10000 {
            let mut block = [[0.0; 2]; 64];
            let (n, over) = s.fill(
                &mut || {
                    calls += 1;
                    if calls % 37 == 0 {
                        return Pull::Dry;
                    }
                    at += 1;
                    input.get(at - 1).map_or(Pull::End, |f| Pull::Frame(*f))
                },
                &mut block,
            );
            all.extend_from_slice(&block[..n]);
            if over {
                break;
            }
        }
        assert_eq!(all, whole);
    }
}
