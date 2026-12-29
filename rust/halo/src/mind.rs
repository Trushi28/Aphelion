use crate::clock::Clock;
use crate::places::is_web_page;
use crate::sum::reckon;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use comet::http::{Address, escape};

pub const MOST_OFFERS: usize = 7;
pub const SPACES: u8 = 4;
pub const LOUDEST: u8 = 10;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Sort {
    Program,
    Page,
    Song,
    Picture,
    Other,
}

/// Something that can be opened by its name.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Thing {
    pub name: String,
    pub place: String,
    pub sort: Sort,
    pub about: String,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Window {
    pub id: u32,
    pub title: String,
    pub name: String,
    pub front: bool,
    pub hidden: bool,
    pub space: u8,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Sound {
    pub there: bool,
    pub loudness: u8,
    pub voices: u8,
}

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub enum Net {
    #[default]
    Unknown,
    NoCard,
    CableOut,
    Asking,
    Online(String),
}

impl Net {
    pub fn words(&self) -> &'static str {
        match self {
            Net::Unknown => "looking for the network",
            Net::NoCard => "no network",
            Net::CableOut => "cable is out",
            Net::Asking => "joining the network",
            Net::Online(_) => "online",
        }
    }
}

#[derive(Clone, Debug, Default)]
pub struct Known {
    pub things: Vec<Thing>,
    pub windows: Vec<Window>,
    pub sound: Sound,
    pub net: Net,
    pub clock: Option<Clock>,
    pub here: u8,
    pub drawn: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Deed {
    Nothing,
    Open(Thing),
    Visit(String),
    Bring(u32),
    Close(u32),
    CloseAll,
    Fill(u8),
    Loudness(u8),
    Hush,
    Files,
    Music,
    Settings,
    Shell,
    /// Holds what plays, or goes on with it.
    Hold(bool),
    Overview,
    Home,
    Space(u8),
    Off,
    Restart,
    Words,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Offer {
    pub deed: Deed,
    pub title: String,
    /// What Enter will do, in plain words.
    pub does: String,
    pub warns: bool,
}

pub const HELP: [(&str, &str); 14] = [
    ("nethack", "the name of a program, a page or a song opens it"),
    ("wikipedia.org", "an address opens that place in the web"),
    ("look up comets", "reads about it in Wikipedia"),
    ("music", "plays your songs; also pause, go on, hush"),
    ("louder", "also quieter, silence, sound 5"),
    ("close", "closes the window in front; close all closes every one"),
    ("windows", "shows everything that is open"),
    ("left", "puts the window in front on that half; also right, whole, free"),
    ("space 2", "goes to another space with its own windows"),
    ("files", "opens the Desk, where your things are"),
    ("settings", "sound, screen, sky, clock, pointer and more"),
    ("12 * 7", "works out a sum"),
    ("shell", "a window where you type and the answers stay"),
    ("turn off", "turns the computer off"),
];

fn offer(deed: Deed, title: impl Into<String>, does: impl Into<String>) -> Offer {
    Offer { deed, title: title.into(), does: does.into(), warns: false }
}

/// How well a name fits what was typed: 0 is not at all.
pub fn fit(name: &str, typed: &str) -> u32 {
    let (name, typed) = (name.to_lowercase(), typed.to_lowercase());
    if typed.is_empty() {
        return 0;
    }
    if name == typed {
        return 100;
    }
    if name.starts_with(&typed) {
        return 80;
    }
    if name.split(|c: char| !c.is_alphanumeric()).any(|w| w.starts_with(&typed)) {
        return 60;
    }
    if name.contains(&typed) {
        return 45;
    }
    let mut rest = name.chars();
    let near = typed.chars().count() >= 3 && typed.chars().all(|c| rest.any(|n| n == c));
    if near { 20 } else { 0 }
}

fn after<'a>(line: &'a str, starts: &[&str]) -> Option<&'a str> {
    starts.iter().find_map(|s| {
        let rest = line.get(..s.len()).filter(|head| head.eq_ignore_ascii_case(s)).map(|_| &line[s.len()..])?;
        rest.starts_with(' ').then(|| rest.trim()).filter(|r| !r.is_empty())
    })
}

fn is(line: &str, any: &[&str]) -> bool {
    any.iter().any(|a| line.eq_ignore_ascii_case(a))
}

pub fn address(text: &str) -> Option<Address> {
    let at = Address::read(text).ok()?;
    let spoken = text.contains("://");
    let last = at.host.rsplit('.').next().unwrap_or("");
    let numbers = at.host.split('.').count() == 4 && at.host.split('.').all(|p| p.parse::<u8>().is_ok());
    let named = at.host.contains('.') && last.len() >= 2 && last.bytes().all(|b| b.is_ascii_alphabetic()) && !at.host.split('.').any(str::is_empty);
    let file = ["txt", "md", "wav", "tune", "exe", "apx", "elf", "html", "htm", "png", "jpg", "bmp"].contains(&last) && at.path == "/";
    (spoken || numbers || named && !file || at.host == "localhost").then_some(at)
}

pub fn about(subject: &str) -> String {
    format!("https://en.wikipedia.org/w/index.php?search={}", escape(subject))
}

/// The page with what a search engine finds. It works without programs in the page.
pub fn search_page(words: &str) -> String {
    format!("https://www.bing.com/search?q={}", escape(words))
}

fn search(words: &str) -> Offer {
    offer(Deed::Visit(search_page(words)), format!("Search the web for “{words}”"), "asks Bing and shows what it finds")
}

fn visit(text: &str) -> Offer {
    offer(Deed::Visit(text.to_string()), format!("Visit {text}"), format!("opens {text} as a page to read"))
}

fn look_up(subject: &str) -> Offer {
    offer(Deed::Visit(about(subject)), format!("Look up “{subject}”"), format!("reads about “{subject}” in Wikipedia"))
}

fn open(t: &Thing) -> Offer {
    let does = match t.sort {
        Sort::Program => format!("starts {}, {}", t.name, t.about),
        Sort::Page if is_web_page(&t.name) => format!("opens {} to read, {}", t.name, t.about),
        Sort::Page => format!("opens {} to read or change, {}", t.name, t.about),
        Sort::Song => format!("plays {}, {}", t.name, t.about),
        Sort::Picture | Sort::Other => format!("shows {} on the Desk, {}", t.name, t.about),
    };
    offer(Deed::Open(t.clone()), t.name.clone(), does)
}

fn bring(w: &Window) -> Offer {
    offer(Deed::Bring(w.id), w.title.clone(), "brings that window to the front")
}

fn loudness(known: &Known, to: i32) -> Offer {
    let to = to.clamp(0, LOUDEST as i32) as u8;
    if !known.sound.there {
        return offer(Deed::Nothing, "No sound", "this computer has nothing to make sound with");
    }
    let title = if to == 0 { "Silence".into() } else { format!("Sound {to} of {LOUDEST}") };
    let now = known.sound.loudness;
    let does = match to {
        _ if to == now => format!("keeps the sound at {now}"),
        0 => format!("turns the sound off (it is at {now})"),
        _ => format!("turns the sound {} from {now} to {to}", if to > now { "up" } else { "down" }),
    };
    offer(Deed::Loudness(to), title, does)
}

fn number(text: &str) -> Option<i32> {
    match text.strip_suffix('%') {
        Some(part) => part.trim().parse::<i32>().ok().map(|n| (n + 5) / 10),
        None => text.parse().ok(),
    }
}

type Said = (&'static [&'static str], fn(&Known) -> Offer);

const SAID: [Said; 24] = [
    (&["home", "home screen", "clear the table"], |_| offer(Deed::Home, "Home", "hides every window here; nothing is closed")),
    (&["files", "desk", "my files", "my things", "the desk"], |_| offer(Deed::Files, "Files", "opens the Desk, where your things are")),
    (&["music", "player", "songs", "my music"], |_| offer(Deed::Music, "Music", "opens the player with all your songs")),
    (&["settings", "preferences", "options", "change the sky", "wallpaper", "screen size"], |_| offer(Deed::Settings, "Settings", "opens what you can change: sound, screen, clock, pointer")),
    (&["web", "the web", "browser", "browse", "visit", "surf"], |_| offer(Deed::Visit(String::new()), "Web", "opens a page to search the web from")),
    (&["shell", "terminal", "helm", "command line", "console"], |_| offer(Deed::Shell, "Shell", "opens a window where you type and the answers stay")),
    (&["pause", "hold the music"], |k| if k.sound.voices > 0 { offer(Deed::Hold(true), "Pause", "holds what plays until you say go on") } else { offer(Deed::Nothing, "Pause", "nothing is playing") }),
    (&["go on", "resume", "play"], |k| if k.sound.voices > 0 { offer(Deed::Hold(false), "Go on", "goes on with what was held") } else { offer(Deed::Music, "Music", "nothing is held; opens the player") }),
    (&["windows", "everything", "overview", "what is open"], |k| match k.windows.len() {
        0 => offer(Deed::Nothing, "Windows", "nothing is open"),
        n => offer(Deed::Overview, "Windows", format!("shows everything that is open ({n})")),
    }),
    (&["louder", "sound up", "volume up", "turn it up"], |k| loudness(k, k.sound.loudness as i32 + 1)),
    (&["quieter", "sound down", "volume down", "turn it down", "softer"], |k| loudness(k, k.sound.loudness as i32 - 1)),
    (&["silence", "mute", "quiet", "sound off"], |k| loudness(k, 0)),
    (&["sound on", "unmute"], |k| loudness(k, if k.sound.loudness == 0 { 7 } else { k.sound.loudness as i32 })),
    (&["hush", "stop the music", "stop"], |k| if k.sound.voices > 0 { offer(Deed::Hush, "Hush", "stops everything that plays") } else { offer(Deed::Nothing, "Hush", "nothing is playing") }),
    (&["left", "left half"], |k| fill(k, 2, "on the left half")),
    (&["right", "right half"], |k| fill(k, 3, "on the right half")),
    (&["whole", "full screen", "bigger"], |k| fill(k, 1, "over the whole screen")),
    (&["free", "smaller"], |k| fill(k, 0, "back to its own size")),
    (&["close all", "close everything"], |k| match k.windows.len() {
        0 => offer(Deed::Nothing, "Close all", "nothing is open"),
        n => Offer { warns: true, ..offer(Deed::CloseAll, "Close all", format!("asks all {n} windows to close")) },
    }),
    (&["restart", "reboot"], |_| Offer { warns: true, ..offer(Deed::Restart, "Restart", "closes everything and starts the computer again") }),
    (&["turn off", "shut down", "shutdown", "power off", "off", "good night", "sunset"], |_| Offer { warns: true, ..offer(Deed::Off, "Turn off", "closes everything and turns the computer off") }),
    (&["time", "date", "day", "what time is it", "clock", "what day is it", "today"], |k| match k.clock {
        Some(c) => offer(Deed::Nothing, c.time(), c.date()),
        None => offer(Deed::Nothing, "Time", "the clock of this computer is not set"),
    }),
    (&["network", "internet", "am i online", "online"], |k| match &k.net {
        Net::Online(at) => offer(Deed::Nothing, "Online", format!("the network knows this computer as {at}")),
        other => offer(Deed::Nothing, "Not online", other.words()),
    }),
    (&["help", "?", "words", "what can i say"], |_| offer(Deed::Words, "What you can say", "shows examples of what you can say here")),
];

fn fill(k: &Known, how: u8, whereto: &str) -> Offer {
    match k.windows.iter().find(|w| w.front) {
        Some(w) => offer(Deed::Fill(how), format!("{} {whereto}", w.title), format!("puts {} {whereto}", w.title)),
        None => offer(Deed::Nothing, "No window", "there is no window in front"),
    }
}

fn close(k: &Known, which: &str) -> Vec<Offer> {
    let one = |w: &Window| offer(Deed::Close(w.id), format!("Close {}", w.title), format!("asks {} to close", w.title));
    if which.is_empty() || is(which, &["this", "it", "window"]) {
        return match k.windows.iter().find(|w| w.front).or(k.windows.last()) {
            Some(w) => Vec::from([one(w)]),
            None => Vec::from([offer(Deed::Nothing, "Close", "nothing is open")]),
        };
    }
    k.windows.iter().filter(|w| fit(&w.title, which).max(fit(&w.name, which)) > 0).map(one).collect()
}

fn ranked(k: &Known, typed: &str, programs_first: bool) -> Vec<(u32, Offer)> {
    let mut all: Vec<(u32, Offer)> = k.windows.iter().map(|w| (fit(&w.title, typed).max(fit(&w.name, typed)), w)).filter(|(s, _)| *s > 0).map(|(s, w)| (s + 6, bring(w))).collect();
    for t in &k.things {
        let score = fit(&t.name, typed);
        if score > 0 {
            all.push((score + if programs_first && t.sort == Sort::Program { 5 } else { 0 }, open(t)));
        }
    }
    all
}

/// Turns what somebody said into what could be done, the likeliest first.
pub fn understand(said: &str, k: &Known) -> Vec<Offer> {
    let line = said.trim();
    if line.is_empty() {
        return Vec::new();
    }
    let mut all: Vec<(u32, Offer)> = Vec::new();
    let named = k.things.iter().any(|t| t.sort == Sort::Program && fit(&t.name, line) == 100);
    for (words, make) in SAID {
        let score = words.iter().enumerate().map(|(i, w)| match fit(w, line) { 100 => 200, 80 if line.len() >= 2 => 84 - i.min(8) as u32, _ => 0 }).max().unwrap_or(0);
        if score > 0 {
            let o = make(k);
            all.push((if named && o.deed == Deed::Nothing { score.min(99) } else { score }, o));
        }
    }
    if let Some(sum) = reckon(line) {
        all.push((190, offer(Deed::Nothing, sum, format!("is what {} comes to", line.trim_end_matches('=').trim_end()))));
    }
    if let Some(n) = after(line, &["sound", "volume", "loudness"]).and_then(number) {
        all.push((190, loudness(k, n)));
    }
    if let Some(n) = after(line, &["space", "go to space", "workspace"]).and_then(|n| n.parse::<u8>().ok()).filter(|n| (1..=SPACES).contains(n)) {
        let does = if n == k.here + 1 { "you are there already".into() } else { format!("goes to space {n}, with its own windows") };
        all.push((190, offer(Deed::Space(n - 1), format!("Space {n}"), does)));
    }
    if is(line, &["close"]) {
        all.extend(close(k, "").into_iter().map(|o| (195, o)));
    } else if let Some(which) = after(line, &["close"]) {
        all.extend(close(k, which).into_iter().map(|o| (150, o)));
    }
    if let Some(words) = after(line, &["search the web for", "search for", "search", "find on the web", "google"]) {
        all.push((181, search(words)));
    }
    let asked = after(line, &["look up", "read about", "search for", "search", "what is", "who is", "who was"]);
    if let Some(subject) = asked {
        all.push((180, look_up(subject)));
    }
    if let Some(to) = after(line, &["visit", "go to", "browse"]) {
        all.push((180, if address(to).is_some() { visit(to) } else { look_up(to) }));
    } else if address(line).is_some() {
        all.push((95, visit(line)));
    }
    if let Some(name) = after(line, &["open", "start", "run", "launch", "play", "show"]) {
        all.extend(ranked(k, name, true).into_iter().map(|(s, o)| (s + 60, o)));
    } else if let Some(name) = after(line, &["find", "where is"]) {
        let mut found: Vec<_> = ranked(k, name, false);
        if found.is_empty() {
            found.push((50, offer(Deed::Nothing, "Nothing found", format!("nothing here has “{name}” in its name"))));
        }
        all.extend(found.into_iter().map(|(s, o)| (s + 60, o)));
    } else {
        all.extend(ranked(k, line, true));
    }
    all.sort_by_key(|o| core::cmp::Reverse(o.0));
    let sure = all.first().is_some_and(|o| o.0 >= 100);
    let mut offers: Vec<Offer> = Vec::new();
    for (_, o) in all {
        if offers.len() < MOST_OFFERS && !offers.contains(&o) {
            offers.push(o);
        }
    }
    if !sure && asked.is_none() && line.chars().count() >= 2 && address(line).is_none() {
        offers.truncate(MOST_OFFERS - 1);
        offers.push(search(line));
        offers.push(look_up(line));
    }
    offers
}

#[cfg(test)]
mod tests {
    use super::*;

    fn thing(name: &str, sort: Sort) -> Thing {
        Thing { name: name.into(), place: format!("disk:/{name}"), sort, about: "on the desk".into() }
    }

    fn known() -> Known {
        let window = |id, title: &str, front| Window { id, title: title.into(), name: "p".into(), front, hidden: false, space: 0 };
        Known {
            things: vec![thing("nethack", Sort::Program), thing("swatch", Sort::Program), thing("letter to anna.txt", Sort::Page), thing("rain.wav", Sort::Song), thing("lounge.png", Sort::Picture)],
            windows: vec![window(4, "swatch 1", false), window(9, "Example Domain", true)],
            sound: Sound { there: true, loudness: 7, voices: 0 },
            net: Net::Online("10.0.2.15".into()),
            clock: Some(Clock::at(1_798_293_780)),
            here: 0,
            drawn: true,
        }
    }

    fn first(said: &str) -> Offer {
        understand(said, &known()).into_iter().next().unwrap_or_else(|| offer(Deed::Nothing, "", ""))
    }

    #[test]
    fn plain_wishes_are_understood() {
        let k = known();
        for (said, deed) in [
            ("nethack", Deed::Open(k.things[0].clone())),
            ("neth", Deed::Open(k.things[0].clone())),
            ("open NetHack", Deed::Open(k.things[0].clone())),
            ("anna", Deed::Open(k.things[2].clone())),
            ("find letter", Deed::Open(k.things[2].clone())),
            ("play rain", Deed::Open(k.things[3].clone())),
            ("wikipedia.org", Deed::Visit("wikipedia.org".into())),
            ("https://example.org/a b", Deed::Visit("https://example.org/a b".into())),
            ("visit 10.0.2.2:8000/x", Deed::Visit("10.0.2.2:8000/x".into())),
            ("look up black holes", Deed::Visit(about("black holes"))),
            ("louder", Deed::Loudness(8)),
            ("lou", Deed::Loudness(8)),
            ("quieter", Deed::Loudness(6)),
            ("volume 50%", Deed::Loudness(5)),
            ("sound 12", Deed::Loudness(10)),
            ("mute", Deed::Loudness(0)),
            ("close", Deed::Close(9)),
            ("close swatch", Deed::Close(4)),
            ("close all", Deed::CloseAll),
            ("swatch 1", Deed::Bring(4)),
            ("windows", Deed::Overview),
            ("space 3", Deed::Space(2)),
            ("left", Deed::Fill(2)),
            ("files", Deed::Files),
            ("shut down", Deed::Off),
            ("restart", Deed::Restart),
            ("help", Deed::Words),
        ] {
            assert_eq!(first(said).deed, deed, "{said}");
        }
    }

    #[test]
    fn answers_need_no_enter() {
        assert_eq!((first("12*7").title.as_str(), first("time").title.as_str()), ("84", "14:03"));
        assert_eq!(first("what time is it").does, "Saturday, 26 December 2026");
        assert!(first("am I online").does.contains("10.0.2.15"));
    }

    #[test]
    fn a_program_goes_before_an_answer_of_the_same_name() {
        let mut k = known();
        for name in ["clock", "windows", "restart"] {
            k.things.push(thing(name, Sort::Program));
        }
        k.things.push(thing("time", Sort::Page));
        let clock = understand("clock", &k);
        assert_eq!((&clock[0].deed, clock[1].title.as_str()), (&Deed::Open(k.things[5].clone()), "14:03"));
        assert_eq!(understand("time", &k)[0].title, "14:03");
        assert_eq!((&understand("windows", &k)[0].deed, &understand("restart", &k)[0].deed), (&Deed::Overview, &Deed::Restart));
        k.windows.clear();
        assert_eq!(understand("windows", &k)[0].deed, Deed::Open(k.things[6].clone()));
    }

    #[test]
    fn what_cannot_be_undone_is_marked() {
        for said in ["turn off", "restart", "close all"] {
            assert!(first(said).warns, "{said}");
        }
        assert!(!first("nethack").warns);
    }

    #[test]
    fn a_name_with_an_ending_is_no_address() {
        assert!(address("notes.txt").is_none() && address("nethack").is_none() && address("a..b").is_none() && address("1.5").is_none());
        assert!(address("wikipedia.org").is_some() && address("http://x").is_some() && address("example.org/a.txt").is_some());
    }

    #[test]
    fn something_unknown_can_be_looked_up_and_nothing_gets_nothing() {
        assert_eq!(understand("zebra crossings", &known()).last().unwrap().deed, Deed::Visit(about("zebra crossings")));
        assert!(understand("  ", &known()).is_empty());
        assert!(understand("find zzz", &known())[0].does.contains("zzz"));
        for said in ["e", "a", "é", "“", "close é", "sound é%", "visit ..", "space 9"] {
            assert!(understand(said, &known()).len() <= MOST_OFFERS, "{said}");
        }
        let empty = Known::default();
        for said in ["close", "left", "windows", "louder", "time", "hush", "close all"] {
            assert_eq!(understand(said, &empty)[0].deed, Deed::Nothing, "{said}");
        }
    }
}
