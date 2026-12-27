use alloc::alloc::{alloc, dealloc};
use alloc::collections::VecDeque;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use aphelion::channel::Channel;
use aphelion::comet::Comet;
use aphelion::file::Folder;
use aphelion::handle::Handle;
use aphelion::io::{Stream, pipe, share_out, write_out};
use aphelion::pane::Panes;
use aphelion::pane::canvas::talk::{HELD_CTRL, HELD_SHIFT, How, Tell};
use aphelion::process::{Ending, Out};
use aphelion::sound::Speaker;
use aphelion::sync::Mutex;
use aphelion::{Error, Ready, Result, Watch, time, wait_any};
use core::alloc::Layout;
use core::ffi::{CStr, c_char, c_void};
use core::time::Duration;
use halo::bag::Bag;
use halo::screen::{Guest, Screen, typed};
use halo::term::{Term, key_of};

const PIPE: usize = 16 * 1024;
const KEYS: usize = 4096;
const SMOOTH: Duration = Duration::from_millis(40);
const PATIENCE: Duration = Duration::from_secs(4);
const TURN: Duration = Duration::from_secs(5);
const MOST_KEYS: usize = 4096;
const CTRL_BACKSLASH: u32 = b'\\' as u32;

pub enum Face {
    Window { screen: Screen, term: Term, all: bool, drew: Duration },
    Text { keys: Stream, heard: Vec<u8>, size: (u16, u16) },
}

type Pressed = (u32, u16, u8);

pub struct World {
    pub face: Face,
    /// The way to Halo and the kernel.
    pub line: Option<Channel>,
    pub disk: Option<Folder>,
    pub apps: Folder,
    pub sound: Option<Speaker>,
    pub comet: Option<Comet>,
    pub panes: Option<Panes>,
    pub waiting: VecDeque<Pressed>,
}

static WORLD: Mutex<Option<World>> = Mutex::new(None);

pub fn begin(w: World) {
    *WORLD.lock() = Some(w);
}

/// Helm's core must not be called from inside `run`, because it calls back out here.
fn with<T>(run: impl FnOnce(&mut World) -> T) -> T {
    run(WORLD.lock().as_mut().expect("the world has begun"))
}

impl World {
    fn write(&mut self, bytes: &[u8]) {
        let Face::Window { term, drew, .. } = &mut self.face else {
            let _ = write_out(bytes);
            return;
        };
        for part in bytes.split_inclusive(|b| *b == b'\n') {
            match part.strip_suffix(b"\n") {
                Some(row) => {
                    term.write(row);
                    term.write(b"\r\n");
                }
                None => term.write(part),
            }
        }
        if time::since_start() - *drew > SMOOTH {
            self.show();
        }
    }

    fn show(&mut self) {
        let Face::Window { screen, term, all, drew } = &mut self.face else { return };
        let rows = term.take_changed();
        if let Err(e) = screen.draw(term, core::mem::take(all), &rows, None) {
            aphelion::println!("the window is gone: {e}");
            aphelion::exit(1);
        }
        *drew = time::since_start();
    }

    /// Takes in what happened to the window. Keys go to the guest, or wait for Helm.
    fn hear(&mut self, mut guest: Option<&mut Guest>) {
        while let Some(line) = &self.line {
            match line.try_receive() {
                Ok(_) => {}
                Err(Error::NotReady) => break,
                Err(_) => self.line = None,
            }
        }
        let Face::Window { screen, term, all, .. } = &mut self.face else { return };
        while let Ok(Some(told)) = screen.pane.try_next() {
            match told {
                Tell::Size { .. } => {
                    if guest.is_none() && !term.on_other() {
                        let (cols, rows) = screen.room();
                        term.resize(cols, rows);
                        self.waiting.push_back((0, 0, 0));
                    }
                    screen.fit(term.cols, term.rows);
                    *all = true;
                }
                Tell::Key(k) if k.how == How::Up => {}
                Tell::Key(k) if k.held & HELD_SHIFT != 0 && matches!(k.sym, 11 | 12) => {
                    let page = term.rows as i32 - 2;
                    *all |= screen.look_back(if k.sym == 11 { page } else { -page }, term.past());
                }
                Tell::Key(k) => {
                    *all |= core::mem::take(&mut screen.back) > 0;
                    match &mut guest {
                        Some(g) if k.held & HELD_CTRL != 0 && k.letter == CTRL_BACKSLASH => drop(g.process.kill()),
                        Some(g) => drop(g.type_bytes(&typed(&k, term.far_arrows))),
                        None => {
                            if k.sym == 1 {
                                let row: String = term.row(term.y, 0).iter().map(|c| c.c).collect();
                                aphelion::println!("{}", row.trim_end());
                            }
                            if self.waiting.len() < MOST_KEYS {
                                self.waiting.push_back((k.letter, k.sym, k.held));
                            }
                        }
                    }
                }
                Tell::Roll { y, .. } => *all |= screen.roll(y as i32, term.past()),
                Tell::Close | Tell::Ended(_) => {
                    if let Some(g) = guest {
                        let _ = g.process.kill();
                    }
                    aphelion::exit(0);
                }
                Tell::Missed => *all = true,
                _ => {}
            }
        }
    }

    fn read_keys(&mut self) {
        let Face::Text { keys, heard, .. } = &mut self.face else { return };
        let mut b = [0u8; 256];
        match keys.try_read(&mut b) {
            Ok(0) => aphelion::exit(0),
            Ok(n) => heard.extend_from_slice(&b[..n]),
            Err(_) => {}
        }
        while let Some(k) = key_of(heard) {
            if k != (0, 0, 0) {
                self.waiting.push_back(k);
            }
        }
    }

    fn wait(&self, more: &[(&Handle, Ready)], limit: Duration) {
        let want = Ready::READABLE | Ready::HANGUP;
        let mut all: Vec<Watch> = more.iter().map(|(h, r)| Watch::new(h, *r)).collect();
        let mut limit = limit;
        match &self.face {
            Face::Window { screen, .. } => {
                all.extend(screen.pane.handle().map(|h| Watch::new(h, want)));
                if screen.pane.has_news() {
                    limit = Duration::ZERO;
                }
            }
            Face::Text { keys, .. } => all.push(Watch::new(&keys.0, want)),
        }
        all.extend(self.line.as_ref().map(|l| Watch::new(&l.0, want)));
        let _ = wait_any(&mut all, Some(limit));
    }

    fn press(&mut self) -> Option<Pressed> {
        self.hear(None);
        self.read_keys();
        self.waiting.pop_front()
    }

    fn ask(&mut self, page: &str) -> Option<String> {
        self.hear(None);
        let line = self.line.as_ref()?;
        line.send(format!("?{page}").as_bytes(), Vec::new()).ok()?;
        let end = time::since_start() + PATIENCE;
        loop {
            match line.try_receive() {
                Ok(m) if m.bytes.first() == Some(&b'.') && &m.bytes[1..] == page.as_bytes() => {
                    let all = Stream(m.handles.into_iter().next()?).read_to_end().ok()?;
                    return Some(String::from_utf8_lossy(&all).into_owned());
                }
                Ok(_) => {}
                Err(Error::NotReady) => {
                    let left = end.saturating_sub(time::since_start());
                    if left.is_zero() {
                        return None;
                    }
                    let _ = line.0.wait(Ready::READABLE | Ready::HANGUP, Some(left));
                }
                Err(_) => return None,
            }
        }
    }

    fn folder(&self, place: &str) -> Option<Folder> {
        let disk = self.disk.as_ref()?;
        match place.strip_prefix("disk:")? {
            "" => disk.share().ok(),
            inside => disk.folder(inside).ok(),
        }
    }

    fn start(&self, run: &Run, args: &[&str], input: Option<Stream>) -> Result<Started> {
        let place = text(run.place);
        let work = self.folder(&text(run.work));
        let bag = Bag { disk: self.disk.as_ref(), apps: &self.apps, sound: self.sound.as_ref(), comet: self.comet.as_ref().filter(|_| !run.alone), panes: self.panes.as_ref(), work: work.as_ref() };
        let found = bag.program(&place)?;
        if let (true, Face::Text { keys, size, .. }) = (run.on_screen, &self.face) {
            let keys = Stream(keys.0.narrow(keys.0.rights()?)?);
            let process = bag.start(&found, args, Out::Stream(share_out()?), |l| l.keys(keys, size.0, size.1))?;
            let (_, unused) = pipe(16)?;
            return Ok(Started { guest: Guest::new(process, unused, found.make), out: None });
        }
        let (from, to) = pipe(PIPE)?;
        let (theirs, keys) = pipe(KEYS)?;
        let process = bag.start(&found, args, Out::Stream(to), |l| match (&self.face, input) {
            (Face::Window { term, .. }, _) if run.on_screen => l.keys(theirs, term.cols as u16, term.rows as u16),
            (_, Some(i)) => l.input(i),
            _ => l,
        })?;
        Ok(Started { guest: Guest::new(process, keys, found.make), out: Some(from) })
    }
}

struct Started {
    guest: Guest,
    out: Option<Stream>,
}

/// The same as `HelmRun` in `host.hpp`.
#[repr(C)]
pub struct Run {
    place: *const c_char,
    work: *const c_char,
    argc: u32,
    argv: *const *const c_char,
    input: *const u8,
    input_size: u64,
    has_input: bool,
    on_screen: bool,
    alone: bool,
    emit: extern "C" fn(*mut c_void, *const u8, u32),
    ctx: *mut c_void,
    status: i64,
    why: [u8; 96],
}

fn text(p: *const c_char) -> String {
    if p.is_null() { String::new() } else { unsafe { CStr::from_ptr(p) }.to_string_lossy().into_owned() }
}

fn go(run: &Run) -> Result<Ending> {
    let args: Vec<String> = (0..run.argc as usize).map(|i| text(unsafe { *run.argv.add(i) })).collect();
    let args: Vec<&str> = args.iter().map(String::as_str).collect();
    let mut left: &[u8] = if run.has_input && run.input_size > 0 { unsafe { core::slice::from_raw_parts(run.input, run.input_size as usize) } } else { &[] };
    let (theirs, ours) = if run.has_input { pipe(PIPE).map(|(a, b)| (Some(a), Some(b)))? } else { (None, None) };
    let mut feed = ours;
    let Started { mut guest, mut out } = with(|w| w.start(run, &args, theirs))?;
    let screened = run.on_screen;
    let mut part = [0u8; 4096];
    loop {
        if let Some(f) = &feed {
            match f.try_write(left) {
                Ok(n) if !left.is_empty() => left = &left[n..],
                Err(Error::NotReady) => {}
                _ => left = &[],
            }
            if left.is_empty() {
                feed = None;
            }
        }
        let ended = guest.process.ending()?;
        for _ in 0..if ended.is_some() { 4096 } else { 16 } {
            let Some(from) = &out else { break };
            match from.try_read(&mut part) {
                Ok(n @ 1..) if screened => with(|w| {
                    w.write(&part[..n]);
                    if let Face::Window { term, .. } = &mut w.face {
                        let reply = core::mem::take(&mut term.reply);
                        let _ = guest.type_bytes(&reply);
                    }
                }),
                Ok(n @ 1..) => (run.emit)(run.ctx, part.as_ptr(), n as u32),
                Err(Error::NotReady) => break,
                _ => out = None,
            }
        }
        if let Some(e) = ended {
            return Ok(e);
        }
        guest.pass_on();
        with(|w| {
            if screened {
                w.hear(Some(&mut guest));
            } else if let Some((letter, _, held)) = w.press() {
                if held & HELD_CTRL != 0 && matches!(letter as u8, b'c' | b'\\') {
                    let _ = guest.process.kill();
                }
            }
            if !screened || matches!(w.face, Face::Window { .. }) {
                w.show();
            }
            let mut more = Vec::from([(guest.process.handle(), Ready::READABLE | Ready::HANGUP)]);
            more.extend(out.as_ref().map(|o| (&o.0, Ready::READABLE | Ready::HANGUP)));
            if !guest.held.is_empty() {
                more.push((&guest.keys.0, Ready::WRITABLE | Ready::HANGUP));
            }
            more.extend(feed.as_ref().map(|f| (&f.0, Ready::WRITABLE | Ready::HANGUP)));
            if screened && matches!(w.face, Face::Text { .. }) {
                let mut all: Vec<Watch> = more.iter().map(|(h, r)| Watch::new(h, *r)).collect();
                let _ = wait_any(&mut all, Some(TURN));
            } else {
                w.wait(&more, TURN);
            }
        });
    }
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_run(run: *mut Run) -> u32 {
    let run = unsafe { &mut *run };
    aphelion::println!("runs {}", text(run.place));
    let end = go(run);
    if run.on_screen {
        with(|w| {
            let (other, x) = match &w.face {
                Face::Window { term, .. } => (term.on_other(), term.x),
                Face::Text { .. } => (false, 0),
            };
            if other {
                w.write(b"\x1b[?1049l");
            }
            w.write(b"\x1b[0m\x1b[?25h\x1b[?7h");
            if x > 0 && !other {
                w.write(b"\n");
            }
        });
    }
    match end {
        Ok(Ending::Status(n)) => {
            run.status = n;
            0
        }
        Ok(Ending::Killed) => 1,
        Ok(Ending::Fault(_)) => 2,
        Err(e) => {
            let why = format!("it does not start: {e}");
            let n = why.len().min(run.why.len() - 1);
            run.why[..n].copy_from_slice(&why.as_bytes()[..n]);
            run.why[n] = 0;
            3
        }
    }
}

const HEAD: usize = 16;

#[unsafe(no_mangle)]
extern "C" fn helm_host_alloc(bytes: usize) -> *mut u8 {
    let Some(whole) = bytes.checked_add(HEAD) else { return core::ptr::null_mut() };
    let Ok(layout) = Layout::from_size_align(whole, HEAD) else { return core::ptr::null_mut() };
    let p = unsafe { alloc(layout) };
    if p.is_null() {
        return p;
    }
    unsafe {
        p.cast::<usize>().write(whole);
        p.add(HEAD)
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn helm_host_free(p: *mut u8) {
    if !p.is_null() {
        unsafe {
            let p = p.sub(HEAD);
            dealloc(p, Layout::from_size_align_unchecked(p.cast::<usize>().read(), HEAD));
        }
    }
}

fn pages(count: usize) -> Option<Layout> {
    Layout::from_size_align(count.checked_mul(4096)?, 4096).ok()
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_pages(count: usize) -> *mut u8 {
    pages(count).map_or(core::ptr::null_mut(), |l| unsafe { alloc(l) })
}

#[unsafe(no_mangle)]
unsafe extern "C" fn helm_host_free_pages(p: *mut u8, count: usize) {
    if let (false, Some(l)) = (p.is_null(), pages(count)) {
        unsafe { dealloc(p, l) };
    }
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_now() -> u64 {
    time::wall().map_or(0, |w| w.as_millis() as u64)
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_uptime() -> u64 {
    time::since_start().as_millis() as u64
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_sleep(ms: u64) {
    with(World::show);
    time::sleep(Duration::from_millis(ms));
}

#[unsafe(no_mangle)]
unsafe extern "C" fn helm_host_write(bytes: *const u8, n: u32) {
    let bytes = unsafe { core::slice::from_raw_parts(bytes, n as usize) };
    with(|w| w.write(bytes));
}

#[unsafe(no_mangle)]
unsafe extern "C" fn helm_host_size(cols: *mut u32, rows: *mut u32) {
    let (c, r) = with(|w| match &w.face {
        Face::Window { term, .. } => (term.cols as u32, term.rows as u32),
        Face::Text { size, .. } => (size.0 as u32, size.1 as u32),
    });
    unsafe {
        cols.write(c);
        rows.write(r);
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn helm_host_key(wait_ms: u64, letter: *mut u32, sym: *mut u16, held: *mut u8) -> bool {
    let end = Duration::from_millis(wait_ms.min(1 << 50)) + time::since_start();
    loop {
        if let Some(k) = with(World::press) {
            unsafe {
                letter.write(k.0);
                sym.write(k.1);
                held.write(k.2);
            }
            return true;
        }
        let left = end.saturating_sub(time::since_start());
        if left.is_zero() {
            return false;
        }
        with(|w| {
            w.show();
            w.wait(&[], left.min(TURN));
        });
    }
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_keys_waiting() -> u32 {
    with(|w| {
        w.hear(None);
        w.read_keys();
        w.waiting.len() as u32
    })
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_roll(rows: i32) {
    with(|w| {
        if let Face::Window { screen, term, all, .. } = &mut w.face {
            *all |= screen.look_back(rows, term.past());
        }
    });
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_note(words: *const c_char) {
    aphelion::println!("{}", text(words).trim_end());
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_ask(page: *const c_char, sink: extern "C" fn(*mut c_void, *const u8, u32), ctx: *mut c_void) -> bool {
    let page = text(page);
    let Some(all) = with(|w| w.ask(&page)) else { return false };
    sink(ctx, all.as_ptr(), all.len() as u32);
    true
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_tell(word: *const c_char) -> bool {
    let word = text(word).to_string();
    with(|w| w.line.as_ref().is_some_and(|l| l.send(word.as_bytes(), Vec::new()).is_ok()))
}

#[unsafe(no_mangle)]
extern "C" fn helm_host_windows() -> bool {
    with(|w| matches!(w.face, Face::Window { .. }))
}
