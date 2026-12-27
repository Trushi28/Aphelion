use crate::mind::text;
use alloc::alloc::{alloc, dealloc};
use alloc::collections::VecDeque;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::{File, Folder};
use aphelion::handle::Handle;
use aphelion::io::{Stream, pipe, share_out, write_out};
use aphelion::pane::Panes;
use aphelion::process::{Ending, Launch, Out, Process};
use aphelion::sound::Speaker;
use aphelion::sync::Mutex;
use aphelion::{Error, Ready, Result, Rights, Watch, time, wait_any};
use core::alloc::Layout;
use core::ffi::{c_char, c_int, c_void};
use core::time::Duration;
use halo::bag::{Bag, passes_on};
use halo::places::HELPERS;

const PIPE: usize = 8192;
const LOUDEST: u8 = 10;
const FRESH: Duration = Duration::from_millis(900);
const READ_TIME: Duration = Duration::from_millis(1500);
const PATIENCE: Duration = Duration::from_secs(4);
const MOST_ERRANDS: usize = 24;
const CLEAR: &[u8] = b"\x1b[0m\x1b[2J\x1b[H\x1b[?25h";

/// The numbers are those of the core's `errands::Kind`.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Song = 0,
    Recording = 1,
    Bring = 2,
    Knock = 3,
    Offer = 4,
    Program = 5,
}

const KINDS: [(Kind, &str); 5] = [(Kind::Song, "hear"), (Kind::Recording, "record"), (Kind::Bring, "bring"), (Kind::Knock, "knock"), (Kind::Offer, "offer")];

struct Errand {
    kind: Kind,
    name: String,
    process: Process,
    out: Option<Stream>,
    line: Vec<u8>,
    said: String,
}

pub struct Word {
    pub text: String,
    pub bad: bool,
    pub made: bool,
}

struct Moon {
    name: String,
    phase: u8,
    why: String,
}

/// Everything around the Desk: the shell that started it, programs, sound and the network.
#[derive(Default)]
pub struct Outside {
    pub line: Option<Channel>,
    pub disk: Option<Folder>,
    pub apps: Option<Folder>,
    pub sound: Option<Speaker>,
    pub comet: Option<Comet>,
    pub panes: Option<Panes>,
    pub keys: Option<Stream>,
    pub screen: (u16, u16),
    /// What the text face wrote and nobody has seen yet. Without a window it goes straight out.
    pub wrote: Vec<u8>,
    /// Things somebody else asked to see.
    pub shown: Vec<String>,
    pub picture: Option<(String, String)>,
    pub news: bool,
    /// How wide a page from the kernel may be.
    pub wide: u16,
    /// The kernel wrote between the lines of the text screen.
    pub smeared: bool,
    /// The bars of the sound moved.
    pub bars: bool,
    /// The sound in the words of the Chorus.
    song: Vec<u8>,
    told: VecDeque<Word>,
    told_at: Option<Duration>,
    stop: bool,
    speaks: (bool, u8, u8),
    /// The loudness asked for last, until the kernel says the same.
    turned: Option<(u8, Duration)>,
    errands: Vec<Errand>,
    moons: Vec<Moon>,
    moons_at: Option<Duration>,
    comet_at: Option<(Duration, bool)>,
    kept: Vec<Handle>,
}

static OUTSIDE: Mutex<Option<Outside>> = Mutex::new(None);

pub fn begin(o: Outside) {
    *OUTSIDE.lock() = Some(o);
}

/// The core must not be called from inside `run`, because it calls back out here.
pub fn with<T>(run: impl FnOnce(&mut Outside) -> T) -> T {
    let mut all = OUTSIDE.lock();
    run(all.get_or_insert_with(Outside::default))
}

/// `disk:/trip/a.txt` is what the core calls `disk:trip/a.txt`.
pub fn place_of(path: &str) -> String {
    match path.split_once(':') {
        Some(("ram", name)) => format!("apps:{}", name.trim_start_matches('/').trim_start_matches("apps/")),
        Some((realm, rest)) => format!("{realm}:{}", rest.trim_start_matches('/')),
        None => format!("apps:{path}"),
    }
}

fn read_out(s: &Stream) -> String {
    let (mut all, mut part) = (Vec::new(), [0u8; 4096]);
    while let Ok(n @ 1..) = s.read(&mut part) {
        all.extend_from_slice(&part[..n]);
    }
    String::from_utf8_lossy(&all).into_owned()
}

impl Outside {
    fn say(&self, word: &[u8]) -> bool {
        self.line.as_ref().is_some_and(|l| l.send(word, Vec::new()).is_ok())
    }

    fn take(&mut self, bytes: &[u8], handles: Vec<Handle>) {
        match bytes {
            [b'v', there, loudness, voices] => {
                let now = time::since_start();
                let mine = self.turned.filter(|t| t.0 != *loudness && now - t.1 < FRESH).map(|t| t.0);
                if mine.is_none() {
                    self.turned = None;
                }
                self.speaks = (*there != 0, mine.unwrap_or(*loudness), *voices);
                self.news = true;
            }
            b"m" => {
                self.moons_at = None;
                self.news = true;
            }
            b"p" => self.smeared = true,
            b"stop" => self.stop = true,
            _ if bytes.starts_with(b"sound\t") => {
                self.song = bytes.into();
                self.bars = true;
            }
            [b'!' | b'n', text @ ..] => self.told.push_back(Word { text: String::from_utf8_lossy(text).into_owned(), bad: bytes[0] == b'!', made: false }),
            _ if bytes.starts_with(b"show\0") => self.shown.push(String::from_utf8_lossy(&bytes[5..]).into_owned()),
            _ => self.kept.extend(handles),
        }
    }

    pub fn hear_shell(&mut self) {
        while let Some(m) = self.line.as_ref().and_then(|l| l.try_receive().ok()) {
            self.take(&m.bytes, m.handles);
        }
    }

    fn ask(&mut self, page: &str) -> Option<String> {
        self.ask_for(page, Some(PATIENCE))
    }

    fn ask_for(&mut self, page: &str, patience: Option<Duration>) -> Option<String> {
        if page.is_empty() || page.len() > 200 || !self.say(format!("?{page}").as_bytes()) {
            return None;
        }
        let end = patience.map(|p| time::since_start() + p);
        loop {
            let left = end.map(|e| e.saturating_sub(time::since_start()));
            if left == Some(Duration::ZERO) {
                return None;
            }
            let line = self.line.as_ref()?;
            let m = match line.try_receive() {
                Err(Error::NotReady) => {
                    let _ = line.0.wait(Ready::READABLE | Ready::HANGUP, left);
                    continue;
                }
                other => other.ok()?,
            };
            if m.bytes.first() == Some(&b'.') && &m.bytes[1..] == page.as_bytes() {
                return m.handles.into_iter().next().map(|h| read_out(&Stream(h)));
            }
            self.take(&m.bytes, m.handles);
        }
    }

    fn moon(&mut self, name: &str) -> Option<&Moon> {
        let now = time::since_start();
        if self.moons_at.is_none_or(|at| now - at > FRESH) {
            self.moons_at = Some(now);
            let rows = self.ask("moons").unwrap_or_default();
            self.moons = rows
                .lines()
                .filter_map(|l| {
                    let mut part = l.splitn(3, '\t');
                    Some(Moon { name: part.next()?.into(), phase: part.next()?.parse().ok()?, why: part.next()?.into() })
                })
                .collect();
        }
        self.moons.iter().find(|m| m.name == name)
    }

    fn comet_is_there(&mut self) -> bool {
        let now = time::since_start();
        if let Some((at, there)) = self.comet_at.filter(|c| now - c.0 < FRESH) {
            let _ = at;
            return there;
        }
        let there = self.comet.as_ref().is_some_and(|c| c.state().is_ok());
        self.comet_at = Some((now, there));
        there
    }

    /// How far it is. Those lines begin with a sign, and the last word of a program does not.
    fn last_line(&self, kind: Kind) -> &str {
        self.errands.iter().rev().find(|e| e.kind == kind && e.said.starts_with(['↓', '↑', '♪', '●'])).map_or("", |e| &e.said)
    }

    /// What is playing now, in the words of the program that plays it, or by the name Chorus knows.
    pub fn song(&self) -> String {
        match self.last_line(Kind::Song) {
            "" if self.speaks.2 > 0 => desk::say::singer(&String::from_utf8_lossy(&self.song)).map_or(String::new(), |name| format!("♪ {name}")),
            line => line.into(),
        }
    }

    fn folder(&self, path: &str) -> Result<Folder> {
        let disk = self.disk.as_ref().ok_or(Error::NotFound)?;
        match path.strip_prefix("disk:").ok_or(Error::NotFound)?.trim_matches('/') {
            "" => disk.share(),
            inside => disk.folder(inside),
        }
    }

    fn keep(&mut self, kind: Kind, name: &str, process: Process, out: Stream) {
        self.errands.push(Errand { kind, name: name.into(), process, out: Some(out), line: Vec::new(), said: String::new() });
        self.news = true;
    }

    fn errand(&mut self, kind: Kind, folder: &str, words: &[&str]) -> Result<()> {
        if self.errands.len() >= MOST_ERRANDS {
            return Err(Error::Limit);
        }
        let helper = KINDS.iter().find(|k| k.0 == kind).ok_or(Error::Invalid)?.1;
        let work = self.folder(folder)?;
        let work = if matches!(kind, Kind::Bring | Kind::Recording) {
            work
        } else {
            Folder(work.0.narrow(Rights::READ | Rights::ENUMERATE | Rights::DELEGATE)?)
        };
        let apps = self.apps.as_ref().ok_or(Error::NotFound)?;
        let program = apps.program(helper)?;
        let (from, to) = pipe(PIPE)?;
        let mut l = Launch::new(&program, helper).home(apps).work(&work).out(Out::Stream(to)).on_its_own();
        if let Some(s) = &self.sound {
            l = l.sound(s);
        }
        if let Some(c) = &self.comet {
            l = l.comet(c);
        }
        for w in words {
            l = l.arg(w);
        }
        let process = l.start()?;
        self.keep(kind, helper, process, from);
        Ok(())
    }

    fn bag(&self, alone: bool) -> Result<Bag<'_>> {
        Ok(Bag { disk: self.disk.as_ref(), apps: self.apps.as_ref().ok_or(Error::NotFound)?, sound: self.sound.as_ref(), comet: self.comet.as_ref().filter(|_| !alone), panes: self.panes.as_ref(), work: None })
    }

    /// Starts a program in a window of its own.
    fn open_window(&mut self, folder: &str, place: &str, args: &[&str], alone: bool) -> Result<()> {
        let inside = format!("in:{}", folder.split_once(':').map_or("", |f| f.1).trim_matches('/'));
        let mut all = Vec::from([inside.as_str(), place]);
        all.extend_from_slice(args);
        let (from, to) = pipe(PIPE)?;
        let process = self.bag(alone)?.helper_with("scroll", &all, |l| l.out(Out::Stream(to)).on_its_own())?;
        let name = place.rsplit(['/', ':']).next().unwrap_or(place).to_string();
        self.keep(Kind::Program, &name, process, from);
        Ok(())
    }

    /// Takes in what programs said. Everything that ended is told once, and every word stays long enough to be read.
    pub fn look_after(&mut self) -> Option<Word> {
        let told = &mut self.told;
        let mut part = [0u8; 512];
        let mut news = false;
        self.errands.retain_mut(|e| {
            while let Some(out) = &e.out {
                match out.try_read(&mut part) {
                    Err(Error::NotReady) => break,
                    Ok(0) | Err(_) => e.out = None,
                    Ok(n) => {
                        for &b in &part[..n] {
                            if b != b'\n' {
                                if e.line.len() < 300 && b >= b' ' {
                                    e.line.push(b);
                                }
                                continue;
                            }
                            e.said = String::from_utf8_lossy(&e.line).trim().to_string();
                            e.line.clear();
                            news = true;
                        }
                    }
                }
            }
            if e.out.is_some() {
                return true;
            }
            let ended = match e.process.ending() {
                Ok(None) => return true,
                Ok(Some(ended)) => ended,
                Err(_) => Ending::Killed,
            };
            news = true;
            let bad = !matches!(ended, Ending::Status(0) | Ending::Killed);
            let quiet = matches!(e.kind, Kind::Song | Kind::Program) && !bad;
            let text = if e.said.is_empty() && bad { format!("{} ended with trouble", e.name) } else { e.said.clone() };
            if !quiet && !text.is_empty() {
                told.push_back(Word { text, bad, made: matches!(e.kind, Kind::Bring | Kind::Recording) });
            }
            false
        });
        self.news |= news;
        let now = time::since_start();
        if self.told_at.is_some_and(|at| now - at < READ_TIME) {
            return None;
        }
        let word = self.told.pop_front()?;
        self.told_at = Some(now);
        Some(word)
    }

    /// Somebody asked for something, and the answer to that stays for a while too.
    pub fn read_on(&mut self) {
        self.told_at = Some(time::since_start());
    }

    pub fn has_words(&self) -> bool {
        !self.told.is_empty()
    }

    /// Everything that can wake this program besides its window.
    pub fn watch<'a>(&'a self, all: &mut Vec<Watch<'a>>) {
        let want = Ready::READABLE | Ready::HANGUP;
        all.extend(self.line.as_ref().map(|l| Watch::new(&l.0, want)));
        for e in &self.errands {
            all.push(match &e.out {
                Some(o) => Watch::new(&o.0, want),
                None => Watch::new(e.process.handle(), want),
            });
        }
    }

    pub fn busy(&self) -> bool {
        self.speaks.2 > 0 || !self.errands.is_empty() || self.has_words()
    }

    /// Starts a program on the same text screen and stays until it ends.
    fn run_here(&mut self, folder: &str, place: &str, args: &[&str], alone: bool) -> Result<Ending> {
        let keys = self.keys.as_ref().ok_or(Error::NotFound)?;
        let keys = Stream(keys.0.narrow(keys.0.rights()?)?);
        let (cols, rows) = self.screen;
        let work = self.folder(folder).ok();
        let bag = Bag { work: work.as_ref(), ..self.bag(alone)? };
        let out = Out::Stream(share_out()?);
        if place == "apps:halo" {
            let program = bag.apps.program("halo")?;
            let mut l = Launch::new(&program, "halo").home(bag.apps).keys(keys, cols, rows).out(out);
            if let Some(d) = self.disk.as_ref() {
                l = l.work(d).with_the_past();
            }
            if let Some(s) = bag.sound {
                l = l.sound(s);
            }
            if let Some(c) = bag.comet {
                l = l.comet(c);
            }
            let (process, line) = l.start_with_line()?;
            let (there, loudness, voices) = self.speaks;
            let _ = line.send(&[b'v', there as u8, loudness, voices], Vec::new());
            return self.stay_with(&process, Some(&line));
        }
        let process = bag.start(&bag.program(place)?, args, out, |l| l.keys(keys, cols, rows))?;
        self.stay_with(&process, None)
    }

    /// The kernel and the program may have words for each other, and somebody may want the program to stop.
    fn stay_with(&mut self, process: &Process, talk: Option<&Channel>) -> Result<Ending> {
        self.stop = false;
        loop {
            if let Some(ended) = process.ending()? {
                return Ok(ended);
            }
            let was = self.speaks;
            self.hear_shell();
            if core::mem::take(&mut self.stop) {
                match talk {
                    Some(t) => drop(t.send(b"stop", Vec::new())),
                    None => process.kill()?,
                }
                self.say(b"stopped");
            }
            if let Some(t) = talk {
                if was != self.speaks {
                    let _ = t.send(&[b'v', self.speaks.0 as u8, self.speaks.1, self.speaks.2], Vec::new());
                }
                while let Ok(m) = t.try_receive() {
                    match m.bytes.strip_prefix(b"?").map(String::from_utf8_lossy) {
                        Some(page) => {
                            let found = self.ask(&page).and_then(|all| {
                                let (from, to) = pipe(all.len().max(1)).ok()?;
                                to.write_all(all.as_bytes()).ok()?;
                                Some(from.0)
                            });
                            let _ = t.send(format!(".{page}").as_bytes(), found.into_iter().collect());
                        }
                        None if passes_on(&m.bytes) => drop(self.say(&m.bytes)),
                        None => {}
                    }
                }
            }
            let want = Ready::READABLE | Ready::HANGUP;
            let mut all = Vec::from([Watch::new(process.handle(), want)]);
            all.extend(self.line.as_ref().map(|l| Watch::new(&l.0, want)));
            all.extend(talk.map(|t| Watch::new(&t.0, Ready::READABLE)));
            let _ = wait_any(&mut all, None);
        }
    }
}

/// Waits until something happens to these or around the Desk.
pub fn wait(mine: &[Option<&Handle>], limit: Duration) {
    with(|o| {
        let mut all = Vec::new();
        all.extend(mine.iter().flatten().map(|h| Watch::new(h, Ready::READABLE | Ready::HANGUP)));
        o.watch(&mut all);
        let _ = wait_any(&mut all, Some(limit));
    });
}

pub fn read_place(place: &str, most: usize) -> Result<Vec<u8>> {
    with(|o| {
        let (folder, name) = o.bag(false)?.find(place)?;
        let file: File = folder.read(&name)?;
        let mut all = Vec::new();
        while all.len() < most {
            let at = all.len();
            all.resize((at + 256 * 1024).min(most), 0);
            let n = file.read_at(at as u64, &mut all[at..])?;
            all.truncate(at + n);
            if n == 0 {
                break;
            }
        }
        Ok(all)
    })
}

#[repr(C)]
struct Finish {
    status: c_int,
    drew: bool,
    note: [u8; 160],
    going: bool,
}

fn put(to: *mut u8, cap: usize, s: &str) {
    if cap == 0 {
        return;
    }
    let mut n = s.len().min(cap - 1);
    while !s.is_char_boundary(n) {
        n -= 1;
    }
    unsafe {
        core::ptr::copy_nonoverlapping(s.as_ptr(), to, n);
        *to.add(n) = 0;
    }
}

unsafe fn words<'a>(count: u32, from: *const *const c_char, kept: &'a mut Vec<String>) -> Vec<&'a str> {
    *kept = (0..count as usize).map(|i| text(unsafe { *from.add(i) })).collect();
    kept.iter().map(String::as_str).collect()
}

const HEAD: usize = 16;

#[unsafe(no_mangle)]
extern "C" fn desk_host_alloc(bytes: usize) -> *mut u8 {
    let Some(layout) = bytes.checked_add(HEAD).and_then(|n| Layout::from_size_align(n, 16).ok()) else { return core::ptr::null_mut() };
    unsafe {
        let p = alloc(layout);
        if p.is_null() {
            return p;
        }
        p.cast::<usize>().write(layout.size());
        p.add(HEAD)
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_free(p: *mut u8) {
    if p.is_null() {
        return;
    }
    unsafe {
        let p = p.sub(HEAD);
        dealloc(p, Layout::from_size_align_unchecked(p.cast::<usize>().read(), 16));
    }
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_now() -> u64 {
    time::wall().map_or(0, |w| w.as_millis() as u64)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_write(s: *const u8, n: u32) {
    let bytes = unsafe { core::slice::from_raw_parts(s, n as usize) };
    with(|o| {
        if o.keys.is_some() {
            let _ = write_out(bytes);
        } else {
            o.wrote.extend_from_slice(bytes);
        }
    });
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_run(folder: *const c_char, program: *const c_char, argc: u32, argv: *const *const c_char, alone: bool, out: *mut Finish) {
    let (folder, place) = (text(folder), place_of(&text(program)));
    let mut kept = Vec::new();
    let args = unsafe { words(argc, argv, &mut kept) };
    let f = unsafe { &mut *out };
    if with(|o| o.keys.is_none()) {
        match with(|o| o.open_window(&folder, &place, &args, alone)) {
            Ok(()) => f.going = true,
            Err(e) => {
                f.drew = true;
                put(f.note.as_mut_ptr(), f.note.len(), &format!("it does not start: {e}"));
            }
        }
        return;
    }
    let looks = |o: &mut Outside| o.ask("alternates");
    let before = with(looks);
    let ended = with(|o| o.run_here(&folder, &place, &args, alone));
    f.drew = place == "apps:halo" || with(looks) != before;
    match ended {
        Ok(Ending::Status(n)) => f.status = n as c_int,
        Ok(Ending::Killed) => put(f.note.as_mut_ptr(), f.note.len(), "it was stopped"),
        Ok(Ending::Fault(_)) => put(f.note.as_mut_ptr(), f.note.len(), "it fell over"),
        Err(e) => put(f.note.as_mut_ptr(), f.note.len(), &format!("it does not start: {e}")),
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_report(line: *const c_char, sink: unsafe extern "C" fn(*mut c_void, *const u8, u32), ctx: *mut c_void) -> bool {
    let page = text(line);
    let Some(answer) = with(|o| o.ask(&format!("{page} {}", o.wide))) else { return false };
    unsafe { sink(ctx, answer.as_ptr(), answer.len() as u32) };
    true
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_is_text() -> bool {
    with(|o| o.keys.is_some())
}

/// The kernel has the text screen for a while: for the stars, or for its own line shell.
#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_show(what: *const c_char) -> bool {
    let what = text(what);
    with(|o| o.keys.is_some() && o.ask_for(&what, None).is_some())
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_power(restart: bool) -> bool {
    with(|o| o.say(if restart { b"restart" } else { b"off" }))
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_moon(name: *const c_char, phase: *mut u8, why: *mut u8, cap: u32) -> bool {
    let name = text(name);
    with(|o| {
        let Some(m) = o.moon(&name) else { return false };
        unsafe { *phase = m.phase };
        put(why, cap as usize, &m.why);
        true
    })
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_tell(word: *const c_char, name: *const c_char) -> bool {
    let line = format!("{} {}", text(word), text(name));
    with(|o| {
        o.moons_at = None;
        o.say(line.as_bytes())
    })
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_sound(there: *mut bool, loudness: *mut u8, words: *mut u8, words_cap: u32, recording: *mut bool, line: *mut u8, cap: u32) -> u32 {
    with(|o| unsafe {
        (*there, *loudness) = (o.speaks.0, o.speaks.1);
        *recording = o.errands.iter().any(|e| e.kind == Kind::Recording);
        put(line, cap as usize, o.last_line(Kind::Song));
        if o.speaks.2 == 0 || o.song.len() > words_cap as usize {
            return 0;
        }
        core::ptr::copy_nonoverlapping(o.song.as_ptr(), words, o.song.len());
        o.song.len() as u32
    })
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_hush() -> bool {
    with(|o| o.say(b"hush"))
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_turn(up: bool, loudness: *mut u8) -> bool {
    with(|o| {
        let to = if up { (o.speaks.1 + 1).min(LOUDEST) } else { o.speaks.1.saturating_sub(1) };
        unsafe { *loudness = to };
        let said = o.say(&[b'=', to]);
        if said {
            o.speaks.1 = to;
            o.turned = Some((to, time::since_start()));
        }
        said
    })
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_comet(there: *mut bool, bringing: *mut u8, offering: *mut u8, cap: u32) {
    with(|o| {
        unsafe { *there = o.comet_is_there() };
        put(bringing, cap as usize, o.last_line(Kind::Bring));
        put(offering, cap as usize, o.last_line(Kind::Offer));
    });
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_errand(kind: u32, folder: *const c_char, count: u32, from: *const *const c_char) -> bool {
    let folder = text(folder);
    let mut kept = Vec::new();
    let args = unsafe { words(count, from, &mut kept) };
    let Some(&(kind, _)) = KINDS.get(kind as usize) else { return false };
    with(|o| match o.errand(kind, &folder, &args) {
        Ok(()) => true,
        Err(e) => {
            aphelion::println!("an errand could not start: {e}");
            false
        }
    })
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_recall() -> bool {
    with(|o| {
        o.comet_is_there() && o.say(b"recall")
    })
}

/// Programs that only work for others are nothing to choose from in a window.
#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_hides(name: *const c_char) -> bool {
    let name = text(name);
    with(|o| o.keys.is_none()) && HELPERS.contains(&name.as_str())
}

#[unsafe(no_mangle)]
extern "C" fn desk_host_windows() -> bool {
    with(|o| o.keys.is_none() || o.ask("halo").is_some())
}

#[unsafe(no_mangle)]
unsafe extern "C" fn desk_host_picture(path: *const c_char, name: *const c_char) -> bool {
    let (path, name) = (text(path), text(name));
    with(|o| {
        if o.keys.is_some() {
            return false;
        }
        o.picture = Some((path, name));
        true
    })
}

pub fn clear_screen() {
    let _ = write_out(CLEAR);
}
