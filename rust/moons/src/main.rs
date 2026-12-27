#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::{File, Folder, Kind};
use aphelion::io::{Stream, pipe};
use aphelion::process::{Ending, Launch, Out, Process, windows_hosts};
use aphelion::sound::Speaker;
use aphelion::{Error, Ready, Result, Start, Watch, time, wait_any};
use core::time::Duration;
use moons::page;
use moons::sky::{Act, Phase, Sky, World};

const MOST: usize = 12;
const SCAN: u64 = 2_000;
const TURN: Duration = Duration::from_millis(500);
const DIARY_GAP: u64 = 2_000;
const DIARY_MOST: u64 = 64 * 1024;
const DIARY_KEPT: u64 = 32 * 1024;
const LOOKED_AT: usize = 64 * 1024;
const PIPE: usize = 16 * 1024;
const MESSAGE: usize = 256;

struct Body {
    folder: String,
    stamp: (u64, u64),
    process: Option<Process>,
    out: Option<Stream>,
    diary: Vec<u8>,
    written: u64,
    told: bool,
}

struct Seen {
    name: String,
    folder: String,
    file: String,
    stamp: (u64, u64),
}

struct Keeper {
    speaker: Option<Speaker>,
    comet: Option<Comet>,
    disk: Folder,
    apps: Folder,
    parent: Channel,
    sky: Sky,
    body: Vec<Body>,
    gone: Vec<String>,
}

struct Eyes<'a> {
    disk: &'a Folder,
    body: &'a [Body],
}

fn path(folder: &str, name: &str) -> String {
    if folder.is_empty() { name.to_string() } else { format!("{folder}/{name}") }
}

impl World for Eyes<'_> {
    fn changed(&self, moon: usize, page: &str) -> Option<u64> {
        let about = self.disk.read(&path(&self.body[moon].folder, page)).ok()?.about().ok()?;
        Some(about.changed.as_millis() as u64)
    }

    fn says(&self, moon: usize, page: &str, text: &str) -> bool {
        let Ok(file) = self.disk.read(&path(&self.body[moon].folder, page)) else { return false };
        let mut all = alloc::vec![0u8; LOOKED_AT];
        let mut have = 0;
        while have < all.len() {
            match file.read_at(have as u64, &mut all[have..]) {
                Ok(0) => break,
                Ok(n) => have += n,
                Err(_) => return false,
            }
        }
        all[..have].windows(text.len()).any(|w| w == text.as_bytes())
    }
}

fn now() -> u64 {
    time::since_start().as_millis() as u64
}

fn wall() -> u64 {
    time::wall().map_or(0, |t| t.as_millis() as u64)
}

fn date(ms: u64) -> String {
    let seconds = ms / 1000;
    let days = (seconds / 86400) as i64 + 719_468;
    let era = days / 146_097;
    let of_era = days - era * 146_097;
    let year_of_era = (of_era - of_era / 1460 + of_era / 36_524 - of_era / 146_096) / 365;
    let of_year = of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    let shifted = (5 * of_year + 2) / 153;
    let month = if shifted < 10 { shifted + 3 } else { shifted - 9 };
    let year = year_of_era + era * 400 + (month <= 2) as i64;
    let day = of_year - (153 * shifted + 2) / 5 + 1;
    let (h, m, s) = (seconds / 3600 % 24, seconds / 60 % 60, seconds % 60);
    format!("{year}-{month:02}-{day:02} {h:02}:{m:02}:{s:02}")
}

fn how(ending: Ending) -> (bool, String) {
    match ending {
        Ending::Status(0) => (true, "it ended".into()),
        Ending::Status(n) => (false, format!("it ended with status {n}")),
        Ending::Fault(n) => (false, format!("it crashed (fault {n})")),
        Ending::Killed => (false, "it was stopped".into()),
    }
}

fn host_name(program: &File) -> Result<Option<&'static str>> {
    let mut head = [0u8; 4];
    let n = program.read_at(0, &mut head)?;
    Ok(match &head[..n] {
        [b'M', b'Z', ..] => Some(windows_hosts(program)[0]),
        [0x7F, b'E', b'L', b'F'] | [0xCF, 0xFA, 0xED, 0xFE] | [0xCA, 0xFE, 0xBA, 0xBE] => Some("elfhost"),
        _ => None,
    })
}

fn partner_name(program: &File) -> Option<&'static str> {
    let mut head = [0u8; 2];
    (program.read_at(0, &mut head) == Ok(2) && head == *b"MZ").then(|| windows_hosts(program)[1])
}

impl Keeper {
    fn note(&mut self, at: usize, text: &str) {
        let line = format!("\u{b7} {} {}\n", date(wall()), text);
        self.body[at].diary.extend_from_slice(line.as_bytes());
        self.body[at].told = false;
    }

    fn places(&self) -> Result<Vec<String>> {
        let mut all = alloc::vec![String::new()];
        all.extend(self.disk.list()?.into_iter().filter(|e| e.kind == Kind::Folder && !e.name.starts_with('.')).map(|e| e.name));
        Ok(all)
    }

    fn scan(&mut self) -> Result<()> {
        let mut seen: Vec<Seen> = Vec::new();
        for folder in self.places()? {
            let list = if folder.is_empty() { self.disk.list() } else { self.disk.folder(&folder).and_then(|f| f.list()) };
            for e in list.unwrap_or_default() {
                let Some(name) = e.name.strip_suffix(".moon") else { continue };
                if e.kind == Kind::File && !name.is_empty() && !name.starts_with('.') && !seen.iter().any(|s| s.name == name) {
                    seen.push(Seen { name: name.to_string(), folder: folder.clone(), file: e.name.clone(), stamp: (e.size, e.changed.as_millis() as u64) });
                }
            }
        }
        for at in (0..self.body.len()).rev() {
            let name = &self.sky.moons[at].name;
            let b = &self.body[at];
            if !seen.iter().any(|s| s.name == *name && s.folder == b.folder && s.stamp == b.stamp) {
                self.drop_moon(at);
            }
        }
        for s in seen {
            if !self.sky.moons.iter().any(|m| m.name == s.name) {
                self.add(s);
            }
        }
        Ok(())
    }

    fn drop_moon(&mut self, at: usize) {
        if let Some(p) = self.body[at].process.take() {
            let _ = p.kill();
            let _ = p.wait_for(Duration::from_secs(2));
        }
        self.write_diary(at, true);
        self.body.remove(at);
        self.gone.push(self.sky.moons.remove(at).name);
    }

    fn add(&mut self, s: Seen) {
        let read = self.disk.read(&path(&s.folder, &s.file)).and_then(|f| if s.stamp.0 as usize > page::MAX_BYTES { Err(Error::TooBig) } else { f.read_text() });
        let at = if self.body.len() >= MOST {
            self.sky.put_broken(&s.name, &format!("there are more than {MOST} moons"))
        } else {
            match read.map_err(|e| e.to_string()).and_then(|text| page::read(&text)) {
                Ok(page) => self.sky.put(&s.name, page),
                Err(e) => self.sky.put_broken(&s.name, &e),
            }
        };
        let body = Body { folder: s.folder, stamp: s.stamp, process: None, out: None, diary: Vec::new(), written: 0, told: false };
        self.body.push(body);
        if self.sky.moons[at].phase == Phase::Fallen {
            let why = format!("fallen: {}", self.sky.moons[at].why);
            self.note(at, &why);
        }
    }

    fn find(&self, folder: &str, name: &str) -> Result<(File, Folder, String)> {
        let mut places = alloc::vec![folder.to_string(), "tools".to_string()];
        places.extend(self.places()?.into_iter().filter(|p| p != folder && p != "tools"));
        for ending in ["", ".apx", ".exe"] {
            let full = format!("{name}{ending}");
            for place in &places {
                if let Ok(program) = self.disk.program(&path(place, &full)) {
                    let home = if place.is_empty() { self.disk.share()? } else { self.disk.folder(place)? };
                    return Ok((program, home, full));
                }
            }
            if let Ok(program) = self.apps.program(&full) {
                return Ok((program, self.apps.share()?, full));
            }
        }
        Err(Error::NotFound)
    }

    fn launch(&mut self, at: usize) -> core::result::Result<(), String> {
        let run = self.sky.moons[at].page.run.clone();
        let folder = self.body[at].folder.clone();
        let (program, home, name) = self.find(&folder, &run[0]).map_err(|_| format!("there is no program {}", run[0]))?;
        let say = |e: Error| format!("{name} did not start: {e}");
        let work = if folder.is_empty() { self.disk.share() } else { self.disk.folder(&folder) }.map_err(say)?;
        let host = host_name(&program).map_err(say)?.map(|h| self.apps.program(h)).transpose().map_err(say)?;
        let partner = partner_name(&program).and_then(|h| self.apps.program(h).ok());
        let (hear, out) = pipe(PIPE).map_err(say)?;
        let mut launch = Launch::new(&program, &name).home(&home).work(&work).out(Out::Stream(out));
        if let Some(host) = &host {
            launch = launch.through(host);
        }
        if let Some(partner) = &partner {
            launch = launch.partner(partner);
        }
        if let Some(speaker) = &self.speaker {
            launch = launch.sound(speaker);
        }
        if let Some(comet) = &self.comet {
            launch = launch.comet(comet);
        }
        for word in &run[1..] {
            launch = launch.arg(word);
        }
        self.body[at].process = Some(launch.start().map_err(say)?);
        self.body[at].out = Some(hear);
        Ok(())
    }

    fn perform(&mut self, acts: Vec<Act>) {
        for act in acts {
            match act {
                Act::Note(at, said) => self.note(at, &said),
                Act::Stop(at) => {
                    if let Some(p) = &self.body[at].process {
                        let _ = p.kill();
                    }
                }
                Act::Start(at) => {
                    if let Err(e) = self.launch(at) {
                        let more = self.sky.ended(at, now(), false, &e);
                        self.perform(more);
                    }
                }
            }
        }
    }

    fn listen(&mut self, at: usize) {
        let mut part = [0u8; 1024];
        for _ in 0..PIPE / part.len() * 2 {
            let Some(out) = &self.body[at].out else { return };
            match out.try_read(&mut part) {
                Ok(n) if n > 0 => {
                    let room = DIARY_KEPT as usize;
                    let diary = &mut self.body[at].diary;
                    diary.extend_from_slice(&part[..n]);
                    if diary.len() > room {
                        diary.drain(..diary.len() - room);
                    }
                }
                Err(Error::NotReady) => return,
                _ => self.body[at].out = None,
            }
        }
    }

    fn reap(&mut self, at: usize) {
        let Some(Ok(Some(ending))) = self.body[at].process.as_ref().map(Process::ending) else { return };
        self.listen(at);
        self.write_diary(at, true);
        self.body[at].process = None;
        let (well, said) = how(ending);
        let m = &self.sky.moons[at];
        let why = if ending == Ending::Killed && m.phase == Phase::Eclipsed && !m.why.is_empty() { m.why.clone() } else { said };
        let acts = self.sky.ended(at, now(), well, &why);
        self.perform(acts);
    }

    fn write_diary(&mut self, at: usize, at_once: bool) {
        let b = &mut self.body[at];
        if b.diary.is_empty() || (!at_once && now() - b.written < DIARY_GAP) {
            return;
        }
        b.written = now();
        let text = core::mem::take(&mut b.diary);
        let name = path(&b.folder, &format!("{}.diary", self.sky.moons[at].name));
        let _ = self.disk.write(&name).and_then(|file| {
            let size = file.about()?.size;
            if size + text.len() as u64 > DIARY_MOST {
                let all = file.read_all()?;
                let from = all.len().saturating_sub(DIARY_KEPT as usize);
                let line = all[from..].iter().position(|&c| c == b'\n').map_or(from, |n| from + n + 1);
                file.resize(0)?;
                file.append(&all[line..])?;
            }
            file.append(&text)
        });
    }

    fn tell(&self, text: &str) -> bool {
        let mut n = text.len().min(MESSAGE);
        while !text.is_char_boundary(n) {
            n -= 1;
        }
        self.parent.send(&text.as_bytes()[..n], Vec::new()).is_ok()
    }

    fn publish(&mut self) {
        while let Some(name) = self.gone.last() {
            if !self.sky.moons.iter().any(|m| m.name == *name) && !self.tell(&format!("gone\t{name}")) {
                return;
            }
            self.gone.pop();
        }
        for at in 0..self.body.len() {
            let m = &self.sky.moons[at];
            if !self.body[at].told {
                let phase = match m.phase {
                    Phase::New => 'n',
                    Phase::Waxing => 'w',
                    Phase::Full => 'f',
                    Phase::Eclipsed => 'e',
                    Phase::Fallen => 'x',
                };
                if !self.tell(&format!("moon\t{}\t{phase}\t{}", m.name, m.why)) {
                    return;
                }
                self.body[at].told = true;
            }
        }
    }

    fn obey(&mut self) -> Result<bool> {
        loop {
            let message = match self.parent.try_receive() {
                Err(Error::NotReady) => return Ok(true),
                other => other?,
            };
            let text = core::str::from_utf8(&message.bytes).map_err(|_| Error::NotText)?;
            let (word, name) = text.split_once('\t').unwrap_or((text, ""));
            let at = self.sky.moons.iter().position(|m| m.name == name);
            match (word, at) {
                ("settle", _) => return Ok(false),
                ("wake", Some(at)) => self.sky.ask(at),
                ("rest", Some(at)) => {
                    let acts = self.sky.rest(at);
                    self.perform(acts);
                }
                _ => {}
            }
        }
    }

    fn wait(&self) {
        let mut watch = alloc::vec![Watch::new(&self.parent.0, Ready::READABLE | Ready::HANGUP)];
        for b in &self.body {
            watch.extend(b.process.as_ref().map(|p| Watch::new(p.handle(), Ready::READABLE | Ready::HANGUP)));
            watch.extend(b.out.as_ref().map(|o| Watch::new(&o.0, Ready::READABLE | Ready::HANGUP)));
        }
        let _ = wait_any(&mut watch, Some(TURN));
    }

    fn keep(&mut self) -> Result<()> {
        let mut next_scan = 0;
        while self.obey()? {
            if now() >= next_scan {
                self.scan()?;
                next_scan = now() + SCAN;
            }
            for at in 0..self.body.len() {
                self.listen(at);
                self.reap(at);
            }
            let acts = self.sky.step(now(), wall(), &Eyes { disk: &self.disk, body: &self.body });
            self.perform(acts);
            for at in 0..self.body.len() {
                self.write_diary(at, false);
            }
            self.publish();
            self.wait();
        }
        for at in 0..self.body.len() {
            self.listen(at);
            self.write_diary(at, true);
        }
        Ok(())
    }
}

aphelion::main!(run);

fn run(start: Start) -> Result<()> {
    let (Some(disk), Some(apps), Some(parent)) = (start.work, start.home, start.parent) else { return Err(Error::Invalid) };
    Keeper { speaker: start.sound, comet: start.comet, disk, apps, parent, sky: Sky::default(), body: Vec::new(), gone: Vec::new() }.keep()
}
