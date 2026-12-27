use crate::clock::Clock;
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::shell::{SKIES, SPEEDS, Taste};

/// Where they are kept on the disk.
pub const HABITS: &str = ".desk/habits";

/// How somebody likes this computer to be.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Habits {
    pub taste: Taste,
    /// Whether the clock counts to twelve twice.
    pub twelve: bool,
}

impl Habits {
    /// A line that makes no sense leaves things as they are.
    pub fn read(text: &str) -> Habits {
        let mut h = Habits::default();
        for (key, value) in text.lines().filter_map(|l| l.trim().split_once(' ')) {
            let n = value.trim().parse::<u16>().ok();
            match (key, n) {
                ("size", Some(n)) if n == 0 || (100..=250).contains(&n) => h.taste.scale = n,
                ("sky", Some(n)) if (n as usize) < SKIES.len() => h.taste.sky = n as u8,
                ("pointer", Some(n)) if (1..=SPEEDS as u16).contains(&n) => h.taste.speed = n as u8,
                ("wheel", _) => h.taste.turned = value.trim() == "page",
                ("clock", Some(n)) => h.twelve = n == 12,
                _ => {}
            }
        }
        h
    }

    pub fn write(&self) -> String {
        let t = &self.taste;
        format!("size {}\nsky {}\npointer {}\nwheel {}\nclock {}\n", t.scale, t.sky, t.speed, if t.turned { "page" } else { "view" }, if self.twelve { 12 } else { 24 })
    }

    pub fn time(&self, c: &Clock) -> String {
        if !self.twelve {
            return c.time();
        }
        format!("{}:{:02} {}", (c.hour + 11) % 12 + 1, c.minute, if c.hour < 12 { "am" } else { "pm" })
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Doing {
    Singing,
    Paused,
    Listening,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Voice {
    pub name: String,
    pub doing: Doing,
}

/// What Chorus says about itself: how loud it was lately, from 0 to 8, and who sings or listens.
pub fn voices(state: &[u8]) -> (Vec<u8>, Vec<Voice>) {
    let text = String::from_utf8_lossy(state);
    let mut part = text.split('\t').skip(2);
    let bars = part.next().unwrap_or("").bytes().filter(u8::is_ascii_digit).map(|b| (b - b'0').min(8)).collect();
    let all = part.filter_map(|v| {
        let (doing, name) = [('+', Doing::Singing), ('=', Doing::Paused), ('*', Doing::Listening)].into_iter().find_map(|(sign, d)| Some((d, v.strip_prefix(sign)?)))?;
        Some(Voice { name: name.into(), doing })
    });
    (bars, all.collect())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn habits_survive_the_way_and_nonsense_changes_nothing() {
        let h = Habits { taste: Taste { scale: 150, sky: 3, speed: 8, turned: true }, twelve: true };
        assert_eq!(Habits::read(&h.write()), h);
        assert_eq!(Habits::read(&Habits::default().write()), Habits::default());
        assert_eq!(Habits::read("size 99\nsky 77\npointer 0\npointer 10\nwheel\nclock\nsize -4\n\nrubbish"), Habits::default());
    }

    #[test]
    fn noon_and_midnight_are_twelve() {
        let h = Habits { twelve: true, ..Habits::default() };
        let at = |hour| h.time(&Clock { hour, ..Clock::at(1_798_293_780) });
        assert_eq!([at(0), at(11), at(12), at(13), at(23)], ["12:03 am", "11:03 am", "12:03 pm", "1:03 pm", "11:03 pm"]);
    }

    #[test]
    fn the_state_of_the_chorus_is_read() {
        let (bars, all) = voices(b"sound\t7\t01489\t+rain.wav\t=bells.tune\t*idea\t");
        assert_eq!(bars, [0, 1, 4, 8, 8]);
        assert_eq!(all.iter().map(|v| (v.name.as_str(), v.doing)).collect::<Vec<_>>(), [("rain.wav", Doing::Singing), ("bells.tune", Doing::Paused), ("idea", Doing::Listening)]);
        assert_eq!(voices(b"sound"), (vec![], vec![]));
        assert_eq!(voices(b"sound\t7\t\t"), (vec![], vec![]));
    }
}
