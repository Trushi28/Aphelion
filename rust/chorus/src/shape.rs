pub const LEAST_RATE: u32 = 4000;
pub const MOST_RATE: u32 = 192_000;
pub const MOST_CHANNELS: u16 = 8;
const ASIDE: f32 = core::f32::consts::FRAC_1_SQRT_2;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Form {
    U8 = 1,
    S16,
    S24,
    S32,
    F32,
}

impl Form {
    pub const fn bytes(self) -> usize {
        match self {
            Form::U8 => 1,
            Form::S16 => 2,
            Form::S24 => 3,
            Form::S32 | Form::F32 => 4,
        }
    }

    pub const fn from_code(code: u8) -> Option<Form> {
        Some(match code {
            1 => Form::U8,
            2 => Form::S16,
            3 => Form::S24,
            4 => Form::S32,
            5 => Form::F32,
            _ => return None,
        })
    }

    fn sample(self, b: &[u8]) -> f32 {
        match self {
            Form::U8 => (b[0] as i32 - 128) as f32 * 256.0,
            Form::S16 => i16::from_le_bytes([b[0], b[1]]) as f32,
            Form::S24 => (i32::from_le_bytes([0, b[0], b[1], b[2]]) >> 8) as f32 / 256.0,
            Form::S32 => i32::from_le_bytes([b[0], b[1], b[2], b[3]]) as f32 / 65536.0,
            Form::F32 => {
                let v = f32::from_le_bytes([b[0], b[1], b[2], b[3]]);
                if v.is_finite() { v.clamp(-4.0, 4.0) * 32768.0 } else { 0.0 }
            }
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Shape {
    pub rate: u32,
    pub channels: u16,
    pub form: Form,
}

impl Shape {
    pub fn new(rate: u32, channels: u16, form: Form) -> Option<Shape> {
        ((LEAST_RATE..=MOST_RATE).contains(&rate) && (1..=MOST_CHANNELS).contains(&channels)).then_some(Shape { rate, channels, form })
    }

    pub const fn frame(self) -> usize {
        self.channels as usize * self.form.bytes()
    }

    pub fn stereo(self, frame: &[u8]) -> [f32; 2] {
        let one = |channel: usize| self.form.sample(&frame[channel * self.form.bytes()..]);
        match self.channels {
            1 => [one(0); 2],
            2 => [one(0), one(1)],
            3 => [one(0) + one(2) * ASIDE, one(1) + one(2) * ASIDE],
            4 => [one(0) + one(2) * ASIDE, one(1) + one(3) * ASIDE],
            5 => [one(0) + (one(2) + one(3)) * ASIDE, one(1) + (one(2) + one(4)) * ASIDE],
            6 => [one(0) + (one(2) + one(4)) * ASIDE, one(1) + (one(2) + one(5)) * ASIDE],
            7 => [one(0) + (one(2) + one(4) + one(5)) * ASIDE, one(1) + (one(2) + one(4) + one(6)) * ASIDE],
            _ => [one(0) + (one(2) + one(4) + one(6)) * ASIDE, one(1) + (one(2) + one(5) + one(7)) * ASIDE],
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn every_form_reaches_the_same_levels() {
        let half: [(Form, &[u8]); 5] = [(Form::U8, &[192]), (Form::S16, &[0, 64]), (Form::S24, &[0, 0, 64]), (Form::S32, &[0, 0, 0, 64]), (Form::F32, &0.5f32.to_le_bytes())];
        for (form, bytes) in half {
            assert_eq!(Shape::new(48000, 1, form).unwrap().stereo(bytes), [16384.0; 2], "{form:?}");
            assert_eq!(Form::from_code(form as u8), Some(form));
        }
        let least: [(Form, &[u8]); 4] = [(Form::U8, &[0]), (Form::S16, &[0, 128]), (Form::S24, &[0, 0, 128]), (Form::S32, &[0, 0, 0, 128])];
        for (form, bytes) in least {
            assert_eq!(form.sample(bytes), -32768.0, "{form:?}");
        }
    }

    #[test]
    fn numbers_that_are_not_numbers_are_silent() {
        for v in [f32::NAN, f32::INFINITY, f32::NEG_INFINITY] {
            assert_eq!(Form::F32.sample(&v.to_le_bytes()), 0.0);
        }
        assert_eq!(Form::F32.sample(&1e30f32.to_le_bytes()), 131072.0);
    }

    #[test]
    fn every_channel_is_heard_on_its_side() {
        for channels in 1..=MOST_CHANNELS {
            let shape = Shape::new(48000, channels, Form::S16).unwrap();
            for loud in 0..channels as usize {
                let mut frame = vec![0u8; shape.frame()];
                frame[loud * 2 + 1] = 16;
                let [l, r] = shape.stereo(&frame);
                assert!(l + r > 0.0 || channels >= 6 && loud == 3, "{channels} {loud}");
            }
        }
        assert_eq!(Shape::new(48000, 2, Form::S16).unwrap().stereo(&[1, 0, 2, 0]), [1.0, 2.0]);
    }

    #[test]
    fn senseless_shapes_are_refused() {
        for (rate, channels) in [(0, 2), (LEAST_RATE - 1, 2), (MOST_RATE + 1, 2), (48000, 0), (48000, MOST_CHANNELS + 1)] {
            assert!(Shape::new(rate, channels, Form::S16).is_none());
        }
        assert!(Form::from_code(0).is_none() && Form::from_code(6).is_none());
    }
}
