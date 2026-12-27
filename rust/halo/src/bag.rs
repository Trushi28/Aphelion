use crate::mind::{LOUDEST, Net, Sort, Thing};
use crate::places::{HELPERS, Make, called, sort_of};
use alloc::format;
use alloc::string::String;
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::{File, Folder, Kind};
use aphelion::pane::Panes;
use aphelion::process::{Launch, Out, Process, windows_hosts};
use aphelion::sound::Speaker;
use aphelion::{Error, Result};

const MOST_THINGS: usize = 4000;
const MOST_DEEP: usize = 3;

fn walk(folder: &Folder, inside: &str, root: &str, group: &str, deep: usize, all: &mut Vec<Thing>) {
    let Ok(list) = folder.list() else { return };
    for e in list {
        if all.len() >= MOST_THINGS {
            return;
        }
        if e.name.starts_with('.') || deep == 0 && e.name == "tmp" {
            continue;
        }
        let path = if inside.is_empty() { e.name.clone() } else { format!("{inside}/{}", e.name) };
        if e.kind == Kind::Folder {
            if deep < MOST_DEEP {
                if let Ok(next) = folder.folder(&e.name) {
                    walk(&next, &path, root, if deep == 0 { &e.name } else { group }, deep + 1, all);
                }
            }
            continue;
        }
        if root == "apps" && HELPERS.contains(&e.name.as_str()) {
            continue;
        }
        let look = || {
            let mut head = [0u8; 256];
            let n = folder.read(&e.name).and_then(|f| f.read_at(0, &mut head)).unwrap_or(0);
            head[..n].to_vec()
        };
        let Some((sort, what)) = sort_of(&e.name, look) else { continue };
        if root == "apps" && sort != Sort::Program {
            continue;
        }
        let taken = |name: &str| root == "apps" && all.iter().any(|t| t.name == name && t.place.starts_with("apps:"));
        let name = Some(called(&e.name)).filter(|n| sort == Sort::Program && !taken(n)).unwrap_or(&e.name);
        let about = match (root, group) {
            ("apps", _) => format!("{what} that comes with Aphelion"),
            (_, "") => format!("{what} on the desk"),
            (_, g) => format!("{what} in {g}"),
        };
        let thing = Thing { name: name.into(), place: format!("{root}:{path}"), sort, about };
        if !all.iter().any(|t| t.name == thing.name && t.sort == thing.sort && t.about.split(" in ").next() == thing.about.split(" in ").next() && root != "apps") {
            all.push(thing);
        }
    }
}

/// Everything here that can be opened.
pub fn gather(disk: Option<&Folder>, apps: &Folder) -> Vec<Thing> {
    let mut all = Vec::new();
    if let Some(disk) = disk {
        walk(disk, "", "disk", "", 0, &mut all);
    }
    walk(apps, "", "apps", "", 0, &mut all);
    all
}

/// What a program is given on its way.
#[derive(Clone, Copy)]
pub struct Bag<'a> {
    pub disk: Option<&'a Folder>,
    pub apps: &'a Folder,
    pub sound: Option<&'a Speaker>,
    pub comet: Option<&'a Comet>,
    pub panes: Option<&'a Panes>,
    /// Where a chosen program works; the whole disk when nobody says so.
    pub work: Option<&'a Folder>,
}

pub struct Found {
    pub file: File,
    pub name: String,
    pub folder: Folder,
    pub make: Make,
}

impl Bag<'_> {
    pub fn find(&self, place: &str) -> Result<(Folder, String)> {
        let (root, path) = place.split_once(':').ok_or(Error::Invalid)?;
        let base = if root == "apps" { self.apps } else { self.disk.ok_or(Error::NotFound)? };
        match path.rsplit_once('/') {
            Some((folder, name)) => Ok((base.folder(folder)?, name.into())),
            None => Ok((base.share()?, path.into())),
        }
    }

    pub fn program(&self, place: &str) -> Result<Found> {
        let (folder, name) = self.find(place)?;
        let mut head = [0u8; 32];
        let n = folder.read(&name)?.read_at(0, &mut head)?;
        let make = Make::read(&head[..n]).ok_or(Error::Invalid)?;
        Ok(Found { file: folder.program(&name)?, name, folder, make })
    }

    fn give<'b>(&'b self, mut l: Launch<'b>) -> Launch<'b> {
        if let Some(s) = self.sound {
            l = l.sound(s);
        }
        if let Some(c) = self.comet {
            l = l.comet(c);
        }
        if let Some(p) = self.panes {
            l = l.panes(p);
        }
        l
    }

    /// Starts one of Aphelion's own programs, which may look at everything.
    pub fn helper(&self, name: &str, args: &[&str]) -> Result<Process> {
        self.helper_with(name, args, |l| l)
    }

    pub fn helper_with(&self, name: &str, args: &[&str], more: impl for<'b> FnOnce(Launch<'b>) -> Launch<'b>) -> Result<Process> {
        let file = self.apps.program(name)?;
        let mut l = Launch::new(&file, name).home(self.apps);
        if let Some(d) = self.work.or(self.disk) {
            l = l.work(d);
        }
        for a in args {
            l = l.arg(a);
        }
        more(self.give(l)).start()
    }

    /// Starts one that talks back: a line to it comes along.
    pub fn talker(&self, name: &str, more: impl for<'b> FnOnce(Launch<'b>) -> Launch<'b>) -> Result<(Process, Channel)> {
        let file = self.apps.program(name)?;
        let mut l = Launch::new(&file, name).home(self.apps);
        if let Some(d) = self.disk {
            l = l.work(d).with_the_past();
        }
        more(self.give(l)).start_with_line()
    }

    /// Starts a program that somebody chose. It sees its own folder.
    pub fn start(&self, found: &Found, args: &[&str], out: Out, more: impl for<'b> FnOnce(Launch<'b>) -> Launch<'b>) -> Result<Process> {
        let windows = (found.make == Make::Windows).then(|| windows_hosts(&found.file));
        let host = windows.map(|w| w[0]).or(found.make.host()).map(|h| self.apps.program(h)).transpose()?;
        let partner = windows.and_then(|w| self.apps.program(w[1]).ok());
        let mut l = Launch::new(&found.file, &found.name).home(&found.folder).out(out);
        l = l.work(self.work.or(self.disk).unwrap_or(&found.folder));
        for a in args {
            l = l.arg(a);
        }
        for s in ["HOME=/tmp", "TERM=xterm-256color", "COLORTERM=truecolor", "LANG=C.UTF-8"] {
            l = l.setting(s);
        }
        if let Some(h) = &host {
            l = l.through(h);
        }
        if let Some(p) = &partner {
            l = l.partner(p);
        }
        more(self.give(l)).start()
    }
}

/// Whether Halo hands this word of one of its own programs to the kernel.
pub fn passes_on(word: &[u8]) -> bool {
    let starts = [&b"?"[..], b"wake ", b"rest ", b"hold ", b"go ", b"end "];
    starts.iter().any(|s| word.starts_with(s)) || matches!(word, b"recall" | b"hush" | b"hold" | b"go" | b"off" | b"restart" | [b'=', 0..=LOUDEST])
}

/// Writes a small file of the Desk's own, whole or not at all.
pub fn keep(disk: &Folder, path: &str, text: &str) -> Result<()> {
    let _ = disk.create_folder(".desk");
    let next = format!("{path}.new");
    let _ = disk.remove(&next);
    disk.create(&next)?.append(text.as_bytes())?;
    disk.rename(&next, path, true)
}

/// How this computer is connected, asked anew each time.
pub fn network(comet: Option<&Comet>) -> Net {
    let Some(comet) = comet else { return Net::NoCard };
    match comet.state() {
        Err(_) => Net::Unknown,
        Ok(s) if !s.card => Net::NoCard,
        Ok(s) if !s.cable => Net::CableOut,
        Ok(s) => s.address.map_or(Net::Asking, |([a, b, c, d], _)| Net::Online(alloc::format!("{a}.{b}.{c}.{d}"))),
    }
}
