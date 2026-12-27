use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;

/// The Desk takes no longer line than this.
pub const MOST: usize = 500;

/// The numbers of things, as somebody would type them: `1 3-6`.
pub fn numbers(chosen: &[usize]) -> String {
    let mut all: Vec<usize> = chosen.iter().map(|i| i + 1).collect();
    all.sort_unstable();
    all.dedup();
    let mut out = String::new();
    let mut at = 0;
    while at < all.len() {
        let run = all[at..].windows(2).take_while(|w| w[1] == w[0] + 1).count();
        if !out.is_empty() {
            out.push(' ');
        }
        match run {
            0 => out.push_str(&format!("{}", all[at])),
            1 => out.push_str(&format!("{} {}", all[at], all[at + 1])),
            _ => out.push_str(&format!("{}-{}", all[at], all[at + run])),
        }
        at += run + 1;
    }
    out
}

/// Everything the mouse can do with chosen things. Each has words that do the same by keyboard.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Deed {
    Open,
    Edit,
    About,
    Into(String),
    Out(String),
    Name(String),
    Twice,
    Offer,
    Away,
    Restore,
}

/// `None` when nothing is chosen or the line would be longer than the Desk takes.
pub fn words(chosen: &[usize], deed: &Deed) -> Option<String> {
    let n = numbers(chosen);
    if n.is_empty() {
        return None;
    }
    let line = match deed {
        Deed::Open => n,
        Deed::Edit => format!("edit {n}"),
        Deed::About => format!("{n} about"),
        Deed::Into(group) => format!("{n} into {group}"),
        Deed::Out(group) => format!("{n} out of {group}"),
        Deed::Name(name) => format!("{n} as {name}"),
        Deed::Twice => format!("{n} twice"),
        Deed::Offer => format!("{n} offer"),
        Deed::Away => format!("{n} away"),
        Deed::Restore => format!("{n} restore"),
    };
    (line.len() < MOST).then_some(line)
}

/// Who sings, out of the state that Chorus sends: `sound`, a step, bars, then a sign and a name for each voice.
pub fn singer(state: &str) -> Option<&str> {
    state.split('\t').skip(3).find_map(|v| v.strip_prefix(['+', '=']))
}

/// A constellation with this name can be named in a line of words.
pub fn can_be_said(group: &str) -> bool {
    !group.is_empty() && !group.contains(" and ") && group.trim() == group && !group.contains("  ")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbers_read_like_somebody_typed_them() {
        for (chosen, line) in [(&[][..], ""), (&[0], "1"), (&[2, 0], "1 3"), (&[0, 1], "1 2"), (&[4, 2, 3, 0], "1 3-5"), (&[0, 1, 2, 3, 9, 10, 20], "1-4 10 11 21"), (&[5, 5, 5], "6")] {
            assert_eq!(numbers(chosen), line);
        }
    }

    #[test]
    fn every_deed_has_words() {
        let s = |d| words(&[0, 2], &d).unwrap();
        assert_eq!(s(Deed::Into("trip".into())), "1 3 into trip");
        assert_eq!(s(Deed::Out("old trip".into())), "1 3 out of old trip");
        assert_eq!(s(Deed::Away), "1 3 away");
        assert_eq!(s(Deed::Restore), "1 3 restore");
        assert_eq!(s(Deed::Twice), "1 3 twice");
        assert_eq!(s(Deed::Offer), "1 3 offer");
        assert_eq!(words(&[1], &Deed::Open).unwrap(), "2");
        assert_eq!(words(&[1], &Deed::Edit).unwrap(), "edit 2");
        assert_eq!(words(&[1], &Deed::About).unwrap(), "2 about");
        assert_eq!(words(&[1], &Deed::Name("packing list".into())).unwrap(), "2 as packing list");
        assert_eq!(words(&[], &Deed::Away), None);
        let scattered: Vec<usize> = (0..400).map(|i| i * 2).collect();
        assert_eq!(words(&scattered, &Deed::Away), None);
        assert!(words(&(0..16000).collect::<Vec<_>>(), &Deed::Away).is_some());
    }

    #[test]
    fn the_first_voice_that_sings_has_the_name() {
        assert_eq!(singer("sound\t4\t0123\t*microphone\t+bells.tune\t+other\t"), Some("bells.tune"));
        assert_eq!(singer("sound\t4\t\t=waits.wav\t"), Some("waits.wav"));
        assert_eq!(singer("sound\t4\t+++\t*microphone\t"), None);
        assert_eq!(singer(""), None);
    }

    #[test]
    fn some_names_cannot_be_said() {
        assert!(can_be_said("trip") && can_be_said("old trip"));
        assert!(!can_be_said("") && !can_be_said("salt and pepper") && !can_be_said(" x") && !can_be_said("a  b"));
    }
}
