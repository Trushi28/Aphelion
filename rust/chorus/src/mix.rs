pub const STEPS: u8 = 10;
const LOUDEST: f32 = 32767.0;
const TURN: usize = 64;
const RECOVERY: f32 = 1.03;
const LEVELS: [f32; STEPS as usize + 1] = [0.0, 0.0316, 0.0473, 0.0708, 0.1059, 0.1585, 0.2371, 0.3548, 0.5309, 0.7286, 1.0];

pub fn level(step: u8) -> f32 {
    LEVELS[step.min(STEPS) as usize]
}

#[derive(Clone, Copy, Debug)]
pub struct Gain {
    now: f32,
}

impl Gain {
    pub const fn new(level: f32) -> Gain {
        Gain { now: level }
    }

    pub fn add(&mut self, level: f32, from: &[[f32; 2]], into: &mut [[f32; 2]]) {
        let (first, turn) = (self.now, TURN.min(from.len().max(1)));
        for (n, (f, t)) in from.iter().zip(into).enumerate() {
            let g = if n >= turn { level } else { first + (level - first) * (n + 1) as f32 / turn as f32 };
            t[0] += f[0] * g;
            t[1] += f[1] * g;
        }
        if !from.is_empty() {
            self.now = level;
        }
    }
}

pub struct Limiter {
    gain: f32,
}

impl Default for Limiter {
    fn default() -> Limiter {
        Limiter { gain: 1.0 }
    }
}

fn whole(v: f32) -> i16 {
    (if v < 0.0 { v - 0.5 } else { v + 0.5 }) as i16
}

impl Limiter {
    pub fn finish(&mut self, sum: &[[f32; 2]], out: &mut [[i16; 2]]) {
        let peak = sum.iter().flatten().fold(0.0f32, |m, v| m.max(v.abs()));
        let safe = if peak > LOUDEST { LOUDEST / peak } else { 1.0 };
        let (first, next) = (self.gain, safe.min(self.gain * RECOVERY));
        let turn = TURN.min(sum.len().max(1));
        for (n, (f, o)) in sum.iter().zip(out).enumerate() {
            let g = if n >= turn { next } else { first + (next - first) * (n + 1) as f32 / turn as f32 };
            *o = f.map(|v| whole((v * g).clamp(-LOUDEST - 1.0, LOUDEST)));
        }
        self.gain = next;
    }
}

pub fn loudness(block: &[[i16; 2]]) -> u8 {
    let peak = block.iter().flatten().fold(0u32, |m, v| m.max(v.unsigned_abs() as u32));
    let bits = 32 - peak.leading_zeros();
    bits.saturating_sub(7).min(8) as u8
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn one_quiet_voice_comes_out_as_it_went_in() {
        let from: Vec<[f32; 2]> = (-32768..32768).step_by(7).map(|n| [n as f32, -(n as f32) - 1.0]).collect();
        let mut sum = vec![[0.0; 2]; from.len()];
        Gain::new(1.0).add(1.0, &from, &mut sum);
        let quiet: Vec<[f32; 2]> = sum.iter().map(|f| f.map(|v| v.clamp(-32767.0, 32767.0))).collect();
        let mut out = vec![[0; 2]; from.len()];
        Limiter::default().finish(&quiet, &mut out);
        assert!(out.iter().zip(&quiet).all(|(a, b)| a[0] as f32 == b[0] && a[1] as f32 == b[1]));
    }

    #[test]
    fn voices_add_up() {
        let mut sum = [[0.0; 2]; 100];
        for n in 1..=3 {
            Gain::new(1.0).add(1.0, &[[n as f32 * 100.0, 5.0]; 100], &mut sum);
        }
        let mut out = [[0; 2]; 100];
        Limiter::default().finish(&sum, &mut out);
        assert_eq!(out, [[600, 15]; 100]);
    }

    #[test]
    fn a_change_of_loudness_is_a_slope_not_a_step() {
        let mut gain = Gain::new(1.0);
        let mut sum = vec![[0.0; 2]; 512];
        gain.add(0.0, &[[10000.0; 2]; 512], &mut sum);
        let steepest = sum.windows(2).map(|w| (w[1][0] - w[0][0]).abs()).fold(0.0, f32::max);
        assert!(steepest <= 10000.0 / TURN as f32 + 1.0 && sum[511] == [0.0; 2], "{steepest}");
        assert!(sum[0][0] > 9000.0);
    }

    #[test]
    fn a_new_loudness_stays() {
        let mut gain = Gain::new(1.0);
        gain.add(0.5, &[[10000.0; 2]; 512], &mut [[0.0; 2]; 512]);
        let mut sum = [[0.0; 2]; 512];
        gain.add(0.5, &[[10000.0; 2]; 512], &mut sum);
        assert_eq!(sum, [[5000.0; 2]; 512]);
    }

    #[test]
    fn samples_go_to_the_nearest_whole_number() {
        let mut out = [[0; 2]; 2];
        Limiter::default().finish(&[[0.6, -0.6], [0.4, -0.4]], &mut out);
        assert_eq!(out, [[1, -1], [0, 0]]);
    }

    #[test]
    fn it_comes_back_slowly() {
        let mut limiter = Limiter::default();
        let mut out = [[0i16; 2]; 512];
        limiter.finish(&[[65534.0; 2]; 512], &mut out);
        let mut last = 0.5;
        for _ in 0..20 {
            limiter.finish(&[[10000.0; 2]; 512], &mut out);
            let now = out[511][0] as f32 / 10000.0;
            assert!(now > last && now < last * RECOVERY + 0.001, "{last} {now}");
            last = now;
        }
    }

    #[test]
    fn too_much_is_turned_down_and_let_up_again() {
        let mut limiter = Limiter::default();
        let mut out = [[0i16; 2]; 512];
        let loud: Vec<[f32; 2]> = (0..512).map(|n| [if n % 2 == 0 { 60000.0 } else { -60000.0 }, 30000.0]).collect();
        for _ in 0..3 {
            limiter.finish(&loud, &mut out);
        }
        assert!(out.iter().all(|f| f[0].unsigned_abs() >= 32766 && (16383..=16384).contains(&f[1])), "{:?}", out[0]);
        for _ in 0..40 {
            limiter.finish(&[[1000.0; 2]; 512], &mut out);
        }
        assert_eq!(out[511], [1000; 2]);
    }

    #[test]
    fn levels_climb_from_silence_to_whole() {
        assert!(level(0) == 0.0 && level(STEPS) == 1.0 && level(200) == 1.0);
        assert!((0..STEPS).all(|n| level(n) < level(n + 1)));
    }

    #[test]
    fn loudness_is_a_picture_of_the_peak() {
        assert_eq!(loudness(&[[0; 2]; 4]), 0);
        assert_eq!(loudness(&[]), 0);
        assert_eq!(loudness(&[[0, i16::MIN]]), 8);
        assert_eq!(loudness(&[[0, i16::MAX]]), 8);
        let steps: Vec<u8> = (0..15).map(|n| loudness(&[[1 << n, 0]])).collect();
        assert_eq!(steps, [0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8]);
    }
}
