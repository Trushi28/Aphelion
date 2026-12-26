#![no_std]
#![no_main]

extern crate alloc;

use alloc::format;
use alloc::string::{String, ToString};
use alloc::sync::Arc;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::comet::{Line, Place, Why};
use aphelion::file::File;
use aphelion::thread::{self, Thread};
use aphelion::{Error, Ready, Start, println};
use comet::http::{Wish, escape, page_text};
use core::sync::atomic::{AtomicBool, Ordering};
use core::time::Duration;

const PORTS: core::ops::Range<u16> = 8000..8010;
const PART: usize = 32 * 1024;
const MOST_AT_ONCE: usize = 8;
const PATIENCE: Duration = Duration::from_secs(30);

aphelion::main!(run);

struct Thing {
    name: String,
    file: File,
}

fn page(things: &[Thing]) -> String {
    let mut out = String::from("<!doctype html><meta charset=utf-8><title>offered</title><style>body{font:18px sans-serif;margin:3em;background:#10121c;color:#dde}a{color:#8cf}</style><h1>These things are offered</h1><ul>");
    for t in things {
        out.push_str(&format!("<li><a href=\"/{}\">{}</a>", escape(&t.name), page_text(&t.name)));
    }
    out + "</ul>"
}

fn kind_of(name: &str) -> &'static str {
    let ending = name.rsplit('.').next().unwrap_or("").to_ascii_lowercase();
    match ending.as_str() {
        "txt" | "md" | "moon" | "tune" => "text/plain; charset=utf-8",
        "htm" | "html" => "text/html; charset=utf-8",
        "png" => "image/png",
        "jpg" | "jpeg" => "image/jpeg",
        "wav" => "audio/wav",
        _ => "application/octet-stream",
    }
}

fn say(line: &Line, bytes: &[u8]) -> Result<(), Error> {
    let mut left = bytes;
    while !left.is_empty() {
        match line.cord.try_write(left) {
            Err(Error::NotReady) => {
                line.cord.0.wait(Ready::WRITABLE, Some(PATIENCE))?;
            }
            other => left = &left[other?..],
        }
    }
    Ok(())
}

fn head(code: u16, words: &str, kind: &str, bytes: u64) -> String {
    format!("HTTP/1.1 {code} {words}\r\nContent-Type: {kind}\r\nContent-Length: {bytes}\r\nConnection: close\r\n\r\n")
}

fn serve(line: &Line, things: &[Thing]) -> Result<Option<String>, Error> {
    let mut have = Vec::new();
    let mut part = vec![0; PART];
    let wish = loop {
        match Wish::read(&have) {
            Ok(Some(wish)) => break wish,
            Err(code) => {
                say(line, head(code, "No", "text/plain", 0).as_bytes())?;
                return Ok(None);
            }
            Ok(None) => {}
        }
        match line.cord.try_read(&mut part) {
            Err(Error::NotReady) => {
                line.cord.0.wait(Ready::READABLE, Some(PATIENCE))?;
            }
            Ok(0) => return Ok(None),
            other => have.extend_from_slice(&part[..other?]),
        }
    };
    if wish.path == "/" {
        let page = page(things);
        say(line, head(200, "OK", "text/html; charset=utf-8", page.len() as u64).as_bytes())?;
        if !wish.only_head {
            say(line, page.as_bytes())?;
        }
        return Ok(None);
    }
    let Some(thing) = things.iter().find(|t| t.name == wish.path[1..]) else {
        say(line, head(404, "Not Here", "text/plain", 0).as_bytes())?;
        return Ok(None);
    };
    let whole = thing.file.about()?.size;
    say(line, head(200, "OK", kind_of(&thing.name), whole).as_bytes())?;
    let mut at = 0;
    while at < whole && !wish.only_head {
        let want = (whole - at).min(PART as u64) as usize;
        match thing.file.read_at(at, &mut part[..want])? {
            0 => return Err(Error::Closed),
            n => {
                say(line, &part[..n])?;
                at += n as u64;
            }
        }
    }
    Ok((!wish.only_head).then(|| thing.name.clone()))
}

fn run(start: Start) -> Result<(), String> {
    let work = start.work.ok_or("I was given no place to look in")?;
    let comet = start.comet.ok_or("this program was not given a way out of this computer")?;
    let mut things = Vec::new();
    for path in &start.args[1..] {
        let file = work.read(path).map_err(|e| format!("{path}: {e}"))?;
        let base = path.rsplit('/').next().unwrap_or(path).to_string();
        let mut name = base.clone();
        let mut n = 2;
        while things.iter().any(|t: &Thing| t.name == name) {
            name = format!("{n} {base}");
            n += 1;
        }
        things.push(Thing { name, file });
    }
    if things.is_empty() {
        return Err("offer what? tell me which things".to_string());
    }
    let ip = comet.state().map_err(|e| e.to_string())?.address.ok_or(Why::NoNetwork.words())?.0;
    let mut door = Err(Why::PortTaken);
    for port in PORTS {
        door = comet.answer(port);
        if !matches!(door, Err(Why::PortTaken)) {
            break;
        }
    }
    let door = door.map_err(|e| e.to_string())?;
    let at = Place { ip, port: door.at.port };
    println!("↑ offered at http://{at}; `recall` ends it");
    let things = Arc::new(things);
    let mut busy: Vec<(Thread<()>, Arc<AtomicBool>)> = Vec::new();
    loop {
        let line = match door.visitor() {
            Ok(line) => line,
            Err(Why::Recalled) => {
                println!("nothing is offered any more");
                return Ok(());
            }
            Err(_) => return Err("Comet went away, so nothing is offered any more; offer it again".to_string()),
        };
        for (thread, _) in busy.extract_if(.., |(_, over)| over.load(Ordering::Acquire)) {
            let _ = thread.join();
        }
        if busy.len() >= MOST_AT_ONCE {
            let _ = line.cord.cut();
            continue;
        }
        let over = Arc::new(AtomicBool::new(false));
        let (theirs, done) = (things.clone(), over.clone());
        let begun = thread::spawn(move || {
            if let Ok(Some(name)) = serve(&line, &theirs) {
                println!("↑ {} took {name}; still offered at http://{at}", Place { port: 0, ..line.there });
            }
            let _ = line.cord.finish();
            done.store(true, Ordering::Release);
        });
        if let Ok(thread) = begun {
            busy.push((thread, over));
        }
    }
}
