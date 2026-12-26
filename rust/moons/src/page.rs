use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;

pub const MAX_BYTES: usize = 4096;
pub const MAX_WORDS: usize = 32;
pub const MAX_NEEDS: usize = 8;

const SECOND: u64 = 1000;
const LONGEST: u64 = 366 * 86400 * SECOND;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Promise {
    Running,
    Exists(String),
    Fresh(String, u64),
    Says(String, String),
}

impl Promise {
    pub fn needs_life(&self) -> bool {
        matches!(self, Promise::Running | Promise::Says(..))
    }
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Pull {
    Always,
    Every(u64),
    Changes(String),
    Asked,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Page {
    pub about: String,
    pub run: Vec<String>,
    pub promise: Promise,
    pub pull: Pull,
    pub needs: Vec<String>,
}

fn words(line: &str) -> Result<Vec<String>, String> {
    let mut all = Vec::new();
    let mut rest = line.trim();
    while !rest.is_empty() {
        let (word, after) = match rest.strip_prefix('"') {
            Some(inner) => inner.split_once('"').ok_or("a quotation mark is never closed")?,
            None => rest.split_once(char::is_whitespace).unwrap_or((rest, "")),
        };
        if all.len() == MAX_WORDS {
            return Err(format!("more than {MAX_WORDS} words on one line"));
        }
        all.push(word.to_string());
        rest = after.trim_start();
    }
    Ok(all)
}

fn time(number: &str, unit: &str) -> Result<u64, String> {
    let n: u64 = number.parse().map_err(|_| format!("{number} is not a whole number"))?;
    let one = match unit.strip_suffix('s').unwrap_or(unit) {
        "second" => SECOND,
        "minute" => 60 * SECOND,
        "hour" => 3600 * SECOND,
        "day" => 86400 * SECOND,
        _ => return Err(format!("{unit} is not a time; use seconds, minutes, hours or days")),
    };
    match n.checked_mul(one) {
        Some(0) => Err("the time must be longer than nothing".into()),
        Some(t) if t <= LONGEST => Ok(t),
        _ => Err("the time is longer than a year".into()),
    }
}

fn thing(name: &str) -> Result<String, String> {
    let sound = !name.is_empty() && name.len() <= 200 && !name.starts_with('.') && !name.contains(['/', ':', '\0']);
    if sound { Ok(name.to_string()) } else { Err(format!("\"{name}\" cannot be the name of a thing")) }
}

fn promise(w: &[&str]) -> Result<Promise, String> {
    match w {
        ["running"] => Ok(Promise::Running),
        ["page", p, "exists"] => Ok(Promise::Exists(thing(p)?)),
        ["page", p, "newer", "than", n, unit] => Ok(Promise::Fresh(thing(p)?, time(n, unit)?)),
        ["page", p, "says", text] if !text.is_empty() => Ok(Promise::Says(thing(p)?, text.to_string())),
        _ => Err("a promise is one of: running / page P exists / page P newer than 10 minutes / page P says \"text\"".into()),
    }
}

fn pull(w: &[&str]) -> Result<Pull, String> {
    match w {
        ["always"] => Ok(Pull::Always),
        ["asked"] => Ok(Pull::Asked),
        ["every", n, unit] => Ok(Pull::Every(time(n, unit)?)),
        ["page", p, "changes"] => Ok(Pull::Changes(thing(p)?)),
        _ => Err("it can rise: always / asked / every 2 hours / page P changes".into()),
    }
}

fn once<T>(slot: &mut Option<T>, value: T, key: &str) -> Result<(), String> {
    if slot.replace(value).is_some() { Err(format!("\"{key}\" is said twice")) } else { Ok(()) }
}

pub fn read(text: &str) -> Result<Page, String> {
    if text.len() > MAX_BYTES {
        return Err(format!("the page is longer than {MAX_BYTES} bytes"));
    }
    let (mut about, mut run, mut keeps, mut rises, mut needs) = (None, None, None, None, None);
    for (at, line) in text.lines().enumerate() {
        let line = line.trim();
        let (key, rest) = line.split_once(char::is_whitespace).unwrap_or((line, ""));
        let said = (|| {
            let all = words(rest)?;
            let w: Vec<&str> = all.iter().map(String::as_str).collect();
            match key {
                "" => Ok(()),
                "about" => once(&mut about, rest.trim().to_string(), key),
                "keeps" => once(&mut keeps, promise(&w)?, key),
                "rises" => once(&mut rises, pull(&w)?, key),
                "runs" if w.is_empty() => Err("\"runs\" needs a program".to_string()),
                "runs" => {
                    thing(w[0])?;
                    once(&mut run, all, key)
                }
                "needs" if w.is_empty() || w.len() > MAX_NEEDS => Err(format!("\"needs\" takes 1 to {MAX_NEEDS} names")),
                "needs" => {
                    let names = w.iter().map(|n| thing(n)).collect::<Result<Vec<_>, _>>()?;
                    once(&mut needs, names, key)
                }
                _ => Err(format!("\"{key}\" is not known; a moon says about, runs, keeps, rises or needs")),
            }
        })();
        said.map_err(|e| format!("line {}: {e}", at + 1))?;
    }
    let run = run.ok_or("it does not say what it runs")?;
    let pull = rises.unwrap_or(Pull::Always);
    let promise = keeps.unwrap_or(Promise::Running);
    if promise.needs_life() && pull != Pull::Always {
        return Err("a moon whose program stays (\"keeps running\", \"keeps page P says ...\") can only rise \"always\"; let it rest and wake it by hand".into());
    }
    Ok(Page { about: about.unwrap_or_default(), run, promise, pull, needs: needs.unwrap_or_default() })
}
