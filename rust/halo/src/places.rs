use crate::mind::Sort;
use alloc::vec::Vec;

const APX: u32 = 0x3158_5041;
const ELF: u32 = 0x464C_457F;
const MACH: u32 = 0xFEED_FACF;

/// Programs that work for others and are nothing to open.
pub const HELPERS: [&str; 30] = [
    "halo", "desk", "music", "settings", "helm", "scroll", "visit", "moons", "chorus", "comet", "cornea", "sextant", "sysfuzz", "pehost", "pehost32", "argv32.exe", "procs32.exe", "typing32.exe", "elfhost", "machhost", "hear", "record", "bring", "knock", "offer", "echo", "teb.exe", "tlscb.exe", "crt.exe", "ucrt.exe",
];
const SONGS: [&str; 2] = [".wav", ".tune"];
const PICTURES: [&str; 7] = [".png", ".jpg", ".jpeg", ".bmp", ".gif", ".ppm", ".webp"];
const PAGES: [&str; 17] = [".txt", ".md", ".page", ".html", ".htm", ".log", ".csv", ".json", ".xml", ".ini", ".toml", ".c", ".h", ".cpp", ".rs", ".py", ".diary"];
const PLAIN: [&str; 12] = [".mp3", ".ogg", ".flac", ".mp4", ".zip", ".tar", ".gz", ".xz", ".zst", ".bin", ".dat", ".img"];
const PARTS: [&str; 5] = [".dll", ".dylib", ".so", ".o", ".a"];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Make {
    Native,
    Windows,
    Linux,
    Mac,
}

impl Make {
    pub fn read(head: &[u8]) -> Option<Make> {
        let word = |at: usize| head.get(at..at + 4).map(|b| u32::from_le_bytes([b[0], b[1], b[2], b[3]]));
        match word(0) {
            Some(APX) => Some(Make::Native),
            Some(ELF) => matches!(head.get(16), Some(2 | 3)).then_some(Make::Linux),
            Some(MACH) => (word(12) == Some(2)).then_some(Make::Mac),
            _ => head.starts_with(b"MZ").then_some(Make::Windows),
        }
    }

    pub fn host(self) -> Option<&'static str> {
        match self {
            Make::Native => None,
            Make::Windows => Some("pehost"),
            Make::Linux | Make::Mac => Some("elfhost"),
        }
    }

    fn words(self) -> &'static str {
        match self {
            Make::Native => "a program",
            Make::Windows => "a Windows program",
            Make::Linux => "a Linux program",
            Make::Mac => "a macOS program",
        }
    }
}

fn ends(name: &str, any: &[&str]) -> bool {
    let name = name.to_ascii_lowercase();
    any.iter().any(|e| name.len() > e.len() && name.ends_with(e))
}

/// Pages of the web are read by `visit`; any other page opens on the Desk, where it can be changed.
pub fn is_web_page(name: &str) -> bool {
    ends(name, &[".html", ".htm"])
}

/// `None` is a part of something else. `look` reads the first bytes, and only when the name does not tell.
pub fn sort_of(name: &str, look: impl FnOnce() -> Vec<u8>) -> Option<(Sort, &'static str)> {
    if ends(name, &PARTS) || name.contains(".so.") {
        return None;
    }
    if ends(name, &SONGS) {
        return Some((Sort::Song, "a song"));
    }
    if ends(name, &PICTURES) {
        return Some((Sort::Picture, "a picture"));
    }
    if ends(name, &PAGES) {
        return Some((Sort::Page, "a page"));
    }
    if ends(name, &PLAIN) {
        return Some((Sort::Other, "something"));
    }
    let head = look();
    if let Some(make) = Make::read(&head) {
        return Some((Sort::Program, make.words()));
    }
    let odd = head.iter().filter(|&&b| b < 32 && !b"\n\r\t\x1B".contains(&b)).count();
    Some(if head.contains(&0) || odd * 20 > head.len() { (Sort::Other, "something") } else { (Sort::Page, "a page") })
}

/// What a program is called when its ending says nothing new.
pub fn called(name: &str) -> &str {
    [".apx", ".exe", ".elf"].iter().find_map(|e| name.strip_suffix(e)).filter(|n| !n.is_empty()).unwrap_or(name)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn elf(kind: u8) -> Vec<u8> {
        let mut b = vec![0u8; 64];
        b[..4].copy_from_slice(b"\x7FELF");
        b[16] = kind;
        b
    }

    #[test]
    fn things_are_sorted_by_name_and_then_by_what_is_inside() {
        let never = || -> Vec<u8> { panic!("the name says it all") };
        assert_eq!(sort_of("rain.WAV", never).unwrap().0, Sort::Song);
        assert_eq!(sort_of("a.png", never).unwrap().0, Sort::Picture);
        assert_eq!(sort_of("notes.md", never).unwrap().0, Sort::Page);
        assert_eq!(sort_of("a.zip", never).unwrap().0, Sort::Other);
        assert!(sort_of("libc.so.6", never).is_none() && sort_of("x.dll", never).is_none());
        assert_eq!(sort_of("nethack", || elf(3)), Some((Sort::Program, "a Linux program")));
        assert_eq!(sort_of("thing", || elf(1)).unwrap().0, Sort::Other);
        assert_eq!(sort_of("setup.exe", || b"MZ\0\0".to_vec()), Some((Sort::Program, "a Windows program")));
        assert_eq!(sort_of("swatch.apx", || b"APX1".to_vec()), Some((Sort::Program, "a program")));
        assert_eq!(sort_of("letter", || b"Dear Anna,\n".to_vec()).unwrap().0, Sort::Page);
        assert_eq!(sort_of("empty", Vec::new).unwrap().0, Sort::Page);
        assert!(Make::read(b"").is_none() && Make::read(b"\xCF\xFA\xED\xFE").is_none());
    }

    #[test]
    fn endings_that_say_nothing_are_left_out() {
        assert_eq!((called("swatch.apx"), called("k32.exe"), called("bash"), called(".exe")), ("swatch", "k32", "bash", ".exe"));
    }
}
