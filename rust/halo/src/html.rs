use crate::form::{Field, Form, Sort};
use alloc::collections::BTreeMap;
use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;

pub const MOST_LINKS: usize = 4000;
const MOST_FIELDS: usize = 1000;
const MOST_CHOICES: usize = 500;
const SOON: u32 = 10;
const MOST_BLOCKS: usize = 20_000;
const MOST_DEEP: usize = 8;
const MANY_LINKS: usize = 20;
const MUCH_TO_READ: usize = 2000;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Style {
    pub strong: bool,
    pub mono: bool,
    pub soft: bool,
    pub link: Option<u16>,
    pub field: Option<u16>,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Run {
    pub text: String,
    pub style: Style,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    Text,
    Heading(u8),
    Item(u8),
    Quote,
    Code,
    Rule,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Block {
    pub kind: Kind,
    pub runs: Vec<Run>,
    /// The number or dot in front of an item.
    pub mark: String,
    /// The name that a link inside the page can jump to.
    pub names: Vec<String>,
}

/// A page made plain: text, headings, lists and links.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Page {
    pub title: String,
    pub blocks: Vec<Block>,
    pub links: Vec<String>,
    pub forms: Vec<Form>,
    pub fields: Vec<Field>,
    /// The address that the page sends everybody on to.
    pub onward: Option<String>,
}

const NAMES: [(&str, &str); 46] = [
    ("amp", "&"), ("lt", "<"), ("gt", ">"), ("quot", "\""), ("apos", "'"), ("nbsp", "\u{A0}"), ("copy", "©"), ("reg", "®"), ("trade", "™"), ("hellip", "…"), ("mdash", "—"), ("ndash", "–"), ("lsquo", "‘"), ("rsquo", "’"), ("ldquo", "“"), ("rdquo", "”"),
    ("bull", "•"), ("middot", "·"), ("deg", "°"), ("plusmn", "±"), ("times", "×"), ("divide", "÷"), ("euro", "€"), ("pound", "£"), ("yen", "¥"), ("cent", "¢"), ("sect", "§"), ("para", "¶"), ("laquo", "«"), ("raquo", "»"), ("larr", "←"), ("rarr", "→"),
    ("uarr", "↑"), ("darr", "↓"), ("eacute", "é"), ("egrave", "è"), ("agrave", "à"), ("auml", "ä"), ("ouml", "ö"), ("uuml", "ü"), ("Auml", "Ä"), ("Ouml", "Ö"), ("Uuml", "Ü"), ("szlig", "ß"), ("ccedil", "ç"), ("shy", ""),
];

pub fn plain(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut rest = text;
    while let Some(at) = rest.find('&') {
        out.push_str(&rest[..at]);
        rest = &rest[at..];
        let end = rest.bytes().take(12).position(|b| b == b';');
        let known = end.and_then(|end| {
            let name = &rest[1..end];
            let number = name.strip_prefix('#').and_then(|n| match n.strip_prefix(['x', 'X']) {
                Some(hex) => u32::from_str_radix(hex, 16).ok(),
                None => n.parse().ok(),
            });
            match number {
                Some(n) => Some(char::from_u32(n).filter(|c| !c.is_control()).unwrap_or('\u{FFFD}').to_string()),
                None => NAMES.iter().find(|n| n.0 == name).map(|n| n.1.into()),
            }
            .map(|t| (t, end + 1))
        });
        let (text, long) = known.unwrap_or(("&".into(), 1));
        out.push_str(&text);
        rest = &rest[long..];
    }
    out.push_str(rest);
    out
}

struct Tag<'a> {
    name: String,
    ends: bool,
    parts: &'a str,
}

impl Tag<'_> {
    fn part(&self, wanted: &str) -> Option<String> {
        let mut rest = self.parts;
        loop {
            rest = rest.trim_start_matches(|c: char| c.is_whitespace() || c == '/');
            if rest.is_empty() {
                return None;
            }
            let end = rest.find(|c: char| c.is_whitespace() || c == '=' || c == '/').unwrap_or(rest.len()).max(1);
            let end = (end..=rest.len()).find(|&i| rest.is_char_boundary(i))?;
            let (name, after) = rest.split_at(end);
            let (value, after) = match after.trim_start().strip_prefix('=') {
                None => ("", after),
                Some(v) => {
                    let v = v.trim_start();
                    match v.chars().next().filter(|c| "\"'".contains(*c)) {
                        Some(q) => v[1..].split_once(q).unwrap_or((&v[1..], "")),
                        None => v.split_at(v.find(char::is_whitespace).unwrap_or(v.len())),
                    }
                }
            };
            if name.eq_ignore_ascii_case(wanted) {
                return Some(plain(value));
            }
            rest = after;
        }
    }
}

struct Reader {
    page: Page,
    now: Block,
    style: Vec<(String, Style)>,
    lists: Vec<Option<u32>>,
    in_code: u32,
    in_quote: u32,
    main: Vec<core::ops::Range<usize>>,
    main_from: Option<usize>,
    side: Vec<core::ops::Range<usize>>,
    side_from: Option<(usize, String, u32)>,
    known: BTreeMap<String, u16>,
    space: bool,
    raised: Option<bool>,
    form: Option<u16>,
}

const SILENT: [&str; 11] = ["script", "style", "template", "svg", "math", "iframe", "object", "video", "audio", "select", "textarea"];
const BLOCKS: [&str; 26] = [
    "p", "div", "section", "article", "main", "header", "footer", "aside", "nav", "table", "tr", "ul", "ol", "li", "dl", "dt", "dd", "pre", "blockquote", "figure", "figcaption", "form", "address", "details", "summary", "center",
];

const ALONE: [&str; 9] = ["br", "hr", "img", "input", "link", "meta", "source", "area", "wbr"];

fn is_aside(t: &Tag<'_>) -> bool {
    matches!(t.name.as_str(), "nav" | "footer" | "aside")
        || t.part("role").is_some_and(|r| r == "navigation")
        || t.part("hidden").is_some()
        || t.part("style").is_some_and(|s| s.replace(' ', "").contains("display:none"))
}

/// Ten to the power of eleven must not read as 1011, so raised and lowered text gets letters of its own, or a sign.
fn shifted(text: &str, up: bool) -> String {
    let t = text.trim();
    let one = |c: char| {
        let at = "0123456789+-=()n".find(if c == '\u{2212}' || c == '\u{2013}' { '-' } else { c })?;
        let row = if up { "⁰¹²³⁴⁵⁶⁷⁸⁹⁺⁻⁼⁽⁾ⁿ" } else { "₀₁₂₃₄₅₆₇₈₉₊₋₌₍₎" };
        row.chars().nth(at)
    };
    match t.chars().map(one).collect::<Option<String>>() {
        Some(s) => s,
        None if up && (t.chars().count() == 1 || t.contains(|c: char| c.is_ascii_digit())) && !t.starts_with(['[', '*', '†', '‡', '®', '™']) => format!("^{t}"),
        None => text.into(),
    }
}

/// The text between tags.
fn bare(inside: &str) -> String {
    let mut out = String::new();
    let mut rest = inside;
    while let Some(at) = rest.find('<') {
        out.push_str(&rest[..at]);
        out.push(' ');
        rest = rest[at..].find('>').map_or("", |i| &rest[at + i + 1..]);
    }
    out.push_str(rest);
    plain(&out).split_whitespace().collect::<Vec<_>>().join(" ")
}

fn choices(inside: &str) -> (Vec<(String, String)>, String) {
    let (mut all, mut chosen) = (Vec::new(), None);
    let mut rest = inside;
    while let Some(at) = find_loosely(rest, "<option").filter(|_| all.len() < MOST_CHOICES) {
        rest = &rest[at + 7..];
        let (parts, after) = rest.split_once('>').unwrap_or((rest, ""));
        let tag = Tag { name: String::new(), ends: false, parts };
        let words = bare(&after[..find_loosely(after, "<option").unwrap_or(after.len())]);
        let value = tag.part("value").unwrap_or_else(|| words.clone());
        if tag.part("selected").is_some() {
            chosen = Some(value.clone());
        }
        all.push((words, value));
        rest = after;
    }
    let value = chosen.or_else(|| all.first().map(|c| c.1.clone())).unwrap_or_default();
    (all, value)
}

fn empty(kind: Kind) -> Block {
    Block { kind, runs: Vec::new(), mark: String::new(), names: Vec::new() }
}

impl Reader {
    fn here(&self) -> Style {
        self.style.last().map(|s| s.1).unwrap_or_default()
    }

    fn end_block(&mut self) {
        let kind = if self.in_code > 0 { Kind::Code } else if self.in_quote > 0 { Kind::Quote } else { Kind::Text };
        let mut b = core::mem::replace(&mut self.now, empty(kind));
        if b.kind != Kind::Code {
            if let Some(r) = b.runs.last_mut() {
                r.text.truncate(r.text.trim_end_matches(' ').len());
            }
        }
        b.runs.retain(|r| !r.text.is_empty());
        self.space = true;
        self.raised = None;
        if b.runs.iter().any(|r| !r.text.trim().is_empty()) && self.page.blocks.len() < MOST_BLOCKS {
            self.page.blocks.push(b);
        } else {
            self.now.names = b.names;
            if !b.mark.is_empty() {
                (self.now.mark, self.now.kind) = (b.mark, b.kind);
            }
        }
    }

    fn put(&mut self, text: &str) {
        let style = self.here();
        let moved = self.raised.filter(|_| self.in_code == 0 && style.link.is_none() && !text.trim().is_empty()).map(|up| shifted(text, up));
        let text = moved.as_deref().unwrap_or(text);
        let mut out = String::new();
        for c in text.chars() {
            if self.in_code > 0 {
                match c {
                    '\r' => {}
                    '\t' => out.push_str("    "),
                    '\n' => out.push('\n'),
                    c if c.is_control() => {}
                    c => out.push(c),
                }
            } else if c.is_whitespace() && c != '\u{A0}' || c.is_control() {
                if !self.space {
                    out.push(' ');
                }
                self.space = true;
            } else {
                out.push(if c == '\u{A0}' { ' ' } else { c });
                self.space = false;
            }
        }
        if out.is_empty() {
            return;
        }
        if let (Some(_), Some(c)) = (style.link, out.chars().next()) {
            if self.now.runs.last().is_some_and(|r| r.style.link != style.link) {
                self.keep_apart(c);
            }
        }
        match self.now.runs.last_mut().filter(|r| r.style == style) {
            Some(r) => r.text.push_str(&out),
            None => self.now.runs.push(Run { text: out, style }),
        }
    }

    /// Two links side by side are two things, even where only the looks of the page kept them apart.
    fn keep_apart(&mut self, next: char) {
        let last = self.now.runs.last().filter(|r| r.style.link.is_some() || r.style.field.is_some());
        if last.and_then(|r| r.text.chars().next_back()).is_some_and(|c| c.is_alphanumeric()) && next.is_alphanumeric() && !self.space {
            self.now.runs.push(Run { text: " ".into(), style: Style::default() });
            self.space = true;
        }
    }

    fn field(&mut self, sort: Sort, t: &Tag<'_>, value: String, hint: String) {
        let Some(form) = self.form.filter(|_| self.page.fields.len() < MOST_FIELDS && t.part("disabled").is_none()) else { return };
        let hint = Some(hint).filter(|h| !h.is_empty()).or_else(|| ["placeholder", "aria-label", "title", "alt"].iter().find_map(|p| t.part(p).filter(|v| !v.trim().is_empty())));
        let hint = hint.unwrap_or_else(|| if sort == Sort::Button { "Send".into() } else { String::new() });
        let seen = sort != Sort::Hidden;
        self.page.fields.push(Field { form, sort, name: t.part("name").unwrap_or_default(), value, hint, on: t.part("checked").is_some() });
        if seen && self.in_code == 0 {
            if !self.space && !self.now.runs.is_empty() {
                self.put(" ");
            }
            self.now.runs.push(Run { text: "□".into(), style: Style { field: Some(self.page.fields.len() as u16 - 1), ..Style::default() } });
            self.space = false;
            self.put(" ");
        }
    }

    fn input(&mut self, t: &Tag<'_>) {
        let value = t.part("value").unwrap_or_default();
        let or_on = |v: String| if t.part("value").is_none() { "on".into() } else { v };
        match t.part("type").unwrap_or_default().to_ascii_lowercase().as_str() {
            "hidden" => self.field(Sort::Hidden, t, value, String::new()),
            "submit" | "image" => self.field(Sort::Button, t, value.clone(), value),
            "checkbox" => self.field(Sort::Tick, t, or_on(value), String::new()),
            "radio" => self.field(Sort::Pick, t, or_on(value), String::new()),
            "password" => self.field(Sort::Secret, t, value, String::new()),
            "button" | "reset" | "file" | "range" | "color" => {}
            _ => self.field(Sort::Text, t, value, String::new()),
        }
    }

    fn enter(&mut self, name: &str, change: impl FnOnce(&mut Style)) {
        let mut s = self.here();
        change(&mut s);
        if self.style.len() < 200 {
            self.style.push((name.into(), s));
        }
    }

    fn leave(&mut self, name: &str) {
        if let Some(at) = self.style.iter().rposition(|s| s.0 == name) {
            self.style.remove(at);
        }
    }

    fn link(&mut self, to: String) -> Option<u16> {
        if to.is_empty() || to.starts_with("javascript:") || to.starts_with("data:") {
            return None;
        }
        if let Some(&n) = self.known.get(&to) {
            return Some(n);
        }
        if self.page.links.len() >= MOST_LINKS {
            return None;
        }
        let n = self.page.links.len() as u16;
        self.known.insert(to.clone(), n);
        self.page.links.push(to);
        Some(n)
    }

    fn tag(&mut self, t: &Tag<'_>) {
        let name = t.name.as_str();
        if let Some(id) = (!t.ends).then(|| t.part("id")).flatten() {
            self.now.names.push(id);
        }
        let heading = name.strip_prefix('h').and_then(|n| n.parse::<u8>().ok()).filter(|n| (1..=6).contains(n));
        if let Some(n) = heading {
            self.end_block();
            if !t.ends {
                self.now.kind = Kind::Heading(n);
            }
            return;
        }
        if BLOCKS.contains(&name) {
            self.end_block();
        }
        match (name, t.ends) {
            ("br", _) if self.in_code > 0 => self.put("\n"),
            ("br", _) => {
                let (kind, mark) = (self.now.kind, self.now.mark.is_empty());
                self.end_block();
                if mark || matches!(kind, Kind::Item(_)) {
                    self.now.kind = kind;
                }
            }
            ("hr", false) => {
                self.end_block();
                self.page.blocks.push(empty(Kind::Rule));
            }
            ("ul" | "ol", false) => {
                if self.lists.len() < 40 {
                    self.lists.push((name == "ol").then(|| t.part("start").and_then(|s| s.parse().ok()).unwrap_or(1)));
                }
            }
            ("ul" | "ol", true) => drop(self.lists.pop()),
            ("li", false) => {
                self.now.kind = Kind::Item((self.lists.len().clamp(1, MOST_DEEP) - 1) as u8);
                self.now.mark = match self.lists.last_mut() {
                    Some(Some(n)) => {
                        *n = n.saturating_add(1);
                        format!("{}.", *n - 1)
                    }
                    _ => "•".into(),
                };
            }
            ("td" | "th", true) => {
                self.leave(name);
                if !self.space {
                    self.put("  ");
                    self.now.runs.last_mut().into_iter().for_each(|r| r.text.push(' '));
                }
            }
            ("pre", false) => {
                self.in_code += 1;
                self.now.kind = Kind::Code;
            }
            ("pre", true) => {
                self.in_code = self.in_code.saturating_sub(1);
                self.now = empty(if self.in_code > 0 { Kind::Code } else { Kind::Text });
            }
            ("blockquote", false) => {
                self.in_quote += 1;
                self.now.kind = Kind::Quote;
            }
            ("blockquote", true) => {
                self.in_quote = self.in_quote.saturating_sub(1);
                self.now.kind = if self.in_quote > 0 { Kind::Quote } else { Kind::Text };
            }
            ("b" | "strong" | "th" | "dt" | "summary", false) => self.enter(name, |s| s.strong = true),
            ("code" | "tt" | "kbd" | "samp", false) => self.enter(name, |s| s.mono = true),
            ("i" | "em" | "cite" | "figcaption" | "small", false) => self.enter(name, |s| s.soft = true),
            ("sup" | "sub", ends) => self.raised = (!ends).then_some(name == "sup"),
            ("a", false) => {
                self.leave("a");
                let link = t.part("href").and_then(|to| self.link(to.trim().into()));
                self.enter("a", |s| s.link = link);
            }
            ("b" | "strong" | "dt" | "summary" | "code" | "tt" | "kbd" | "samp" | "i" | "em" | "cite" | "figcaption" | "small" | "a", true) => self.leave(name),
            ("form", false) => {
                let posts = t.part("method").is_some_and(|m| m.trim().eq_ignore_ascii_case("post"));
                self.form = (self.page.forms.len() < MOST_FIELDS).then(|| self.page.forms.len() as u16);
                if self.form.is_some() {
                    self.page.forms.push(Form { to: t.part("action").unwrap_or_default().trim().into(), posts });
                }
            }
            ("form", true) => self.form = None,
            ("input", false) => self.input(t),
            ("meta", false) if t.part("http-equiv").is_some_and(|e| e.eq_ignore_ascii_case("refresh")) => {
                let to = t.part("content").and_then(|c| {
                    let (wait, to) = c.split_once([';', ','])?;
                    let to = to.trim();
                    let to = if find_loosely(to, "url") == Some(0) { to[3..].trim_start().strip_prefix('=')?.trim() } else { to };
                    wait.trim().split('.').next()?.parse::<u32>().ok().filter(|w| *w <= SOON)?;
                    Some(to.trim_matches(['\'', '"']).to_string()).filter(|to| !to.is_empty())
                });
                self.page.onward = self.page.onward.take().or(to);
            }
            ("img", false) => {
                if let Some(alt) = t.part("alt").filter(|a| a.trim().len() > 2) {
                    self.enter("img", |s| s.soft = true);
                    self.put(&format!("[{}]", alt.trim()));
                    self.leave("img");
                }
            }
            _ => {}
        }
        let at = self.page.blocks.len();
        match (name, t.ends) {
            ("main" | "article", false) if self.main_from.is_none() => self.main_from = Some(at),
            ("main" | "article", true) => {
                if let Some(from) = self.main_from.take() {
                    self.main.push(from..at);
                }
            }
            _ => {}
        }
        match &mut self.side_from {
            None if !t.ends && !ALONE.contains(&name) && is_aside(t) => self.side_from = Some((at, name.into(), 1)),
            Some((_, side, deep)) if side == name && !t.ends => *deep += 1,
            Some((from, side, deep)) if side == name => {
                *deep -= 1;
                if *deep == 0 {
                    self.side.push(*from..at);
                    self.side_from = None;
                }
            }
            _ => {}
        }
    }

    /// Keeps what the page is about and leaves menus and small print away, unless that is all there is.
    fn finish(mut self) -> Page {
        self.end_block();
        let all = self.page.blocks.len();
        if let Some(from) = self.main_from {
            self.main.push(from..all);
        }
        let long = |keep: &dyn Fn(usize) -> bool| self.page.blocks.iter().enumerate().filter(|b| keep(b.0)).flat_map(|b| &b.1.runs).map(|r| r.text.len()).sum::<usize>();
        let aside = |i: usize| self.side.iter().any(|s| s.contains(&i));
        let chosen = |i: usize| self.main.iter().any(|m| m.contains(&i)) && !aside(i);
        let mut keep: Vec<bool> = if long(&chosen) > 200 {
            (0..all).map(chosen).collect()
        } else if long(&|i| !aside(i)) > 200 {
            (0..all).map(|i| !aside(i)).collect()
        } else {
            alloc::vec![true; all]
        };
        let searches = |b: &Block| b.runs.iter().filter_map(|r| r.style.field).any(|n| {
            let f = &self.page.fields[n as usize];
            f.sort == Sort::Text && !f.name.is_empty() && !self.page.forms[f.form as usize].posts
        });
        if !self.page.blocks.iter().zip(&keep).any(|b| *b.1 && searches(b.0)) {
            if let Some(i) = self.page.blocks.iter().position(searches) {
                keep[i] = true;
            }
        }
        let told = |b: &Block, linked: bool| b.runs.iter().filter(|r| r.style.link.is_some() == linked).map(|r| r.text.trim().len()).sum::<usize>();
        let blocks = &self.page.blocks;
        if blocks.iter().zip(&keep).filter(|b| *b.1 && b.0.kind == Kind::Text).map(|b| told(b.0, false)).filter(|n| *n > 80).sum::<usize>() > MUCH_TO_READ {
            let bare = |i: usize| matches!(blocks[i].kind, Kind::Item(_)) && told(&blocks[i], false) * 10 < told(&blocks[i], true);
            let mut from = 0;
            while from < all {
                let many = (from..all).take_while(|&i| bare(i)).count();
                if many >= MANY_LINKS {
                    keep[from..from + many].fill(false);
                }
                from += many + 1;
            }
        }
        let mut i = 0;
        self.page.blocks.retain(|_| {
            i += 1;
            keep[i - 1]
        });
        let mut links = Vec::new();
        let mut new = BTreeMap::new();
        for r in self.page.blocks.iter_mut().flat_map(|b| &mut b.runs) {
            if let Some(n) = &mut r.style.link {
                *n = *new.entry(*n).or_insert_with(|| {
                    links.push(core::mem::take(&mut self.page.links[*n as usize]));
                    links.len() as u16 - 1
                });
            }
        }
        self.page.links = links;
        self.page
    }
}

pub fn letters(bytes: &[u8]) -> String {
    let bytes = bytes.strip_prefix(b"\xEF\xBB\xBF").unwrap_or(bytes);
    match core::str::from_utf8(bytes) {
        Ok(text) => text.into(),
        Err(e) if e.error_len().is_none() || String::from_utf8_lossy(bytes).matches('\u{FFFD}').count() * 50 < bytes.len() && bytes.windows(5).any(|w| w.eq_ignore_ascii_case(b"utf-8")) => String::from_utf8_lossy(bytes).into_owned(),
        Err(_) => bytes.iter().map(|&b| match b { 0x91 | 0x92 => '’', 0x93 => '“', 0x94 => '”', 0x96 => '–', 0x97 => '—', 0x85 => '…', 0x80 => '€', b => b as char }).collect(),
    }
}

fn find_loosely(hay: &str, needle: &str) -> Option<usize> {
    hay.as_bytes().windows(needle.len()).position(|w| w.eq_ignore_ascii_case(needle.as_bytes()))
}

pub fn looks_like(text: &str) -> bool {
    let mut end = text.len().min(1024);
    while !text.is_char_boundary(end) {
        end -= 1;
    }
    let head = &text[..end];
    ["<!doctype html", "<html", "<head", "<body", "<title", "<p>", "<h1"].iter().any(|t| find_loosely(head, t).is_some())
}

/// A page that is just text: every line stays a line.
pub fn from_text(name: &str, text: &str) -> Page {
    let mut blocks = Vec::new();
    for line in text.lines().take(MOST_BLOCKS) {
        let clean: String = line.chars().map(|c| if c == '\t' { ' ' } else { c }).filter(|c| !c.is_control()).collect();
        blocks.push(Block { runs: Vec::from([Run { text: if clean.is_empty() { " ".into() } else { clean }, style: Style::default() }]), ..empty(Kind::Code) });
    }
    Page { title: name.into(), blocks, ..Page::default() }
}

pub fn read(text: &str) -> Page {
    let mut r = Reader {
        page: Page::default(),
        now: empty(Kind::Text),
        style: Vec::new(),
        lists: Vec::new(),
        in_code: 0,
        in_quote: 0,
        main: Vec::new(),
        main_from: None,
        side: Vec::new(),
        side_from: None,
        known: BTreeMap::new(),
        space: true,
        raised: None,
        form: None,
    };
    let mut rest = text;
    while let Some(at) = rest.find('<') {
        r.put(&plain(&rest[..at]));
        rest = &rest[at..];
        if rest.starts_with("<!--") {
            rest = rest.find("-->").map_or("", |i| &rest[i + 3..]);
            continue;
        }
        let ends = rest[1..].starts_with('/');
        let body = &rest[1 + ends as usize..];
        if !body.starts_with(|c: char| c.is_ascii_alphabetic()) {
            if body.starts_with(['!', '?']) || ends {
                rest = rest.find('>').map_or("", |i| &rest[i + 1..]);
            } else {
                r.put("<");
                rest = &rest[1..];
            }
            continue;
        }
        let mut quote = None;
        let end = body.bytes().position(|b| match quote {
            Some(q) => {
                if b == q {
                    quote = None;
                }
                false
            }
            None if b == b'>' => true,
            None => {
                if b == b'"' || b == b'\'' {
                    quote = Some(b);
                }
                false
            }
        });
        let end = end.or_else(|| body.find('>')).unwrap_or(body.len());
        let whole = &body[..end];
        rest = body.get(end + 1..).unwrap_or("");
        let cut = whole.find(|c: char| c.is_whitespace() || c == '/').unwrap_or(whole.len());
        let tag = Tag { name: whole[..cut].to_ascii_lowercase(), ends, parts: &whole[cut..] };
        if !ends && (SILENT.contains(&tag.name.as_str()) || tag.name == "title" || tag.name == "button") {
            let close = find_loosely(rest, &format!("</{}", tag.name));
            let (inside, after) = rest.split_at(close.unwrap_or(rest.len()));
            if tag.name == "title" && r.page.title.is_empty() {
                r.page.title = plain(inside).split_whitespace().collect::<Vec<_>>().join(" ");
            }
            match tag.name.as_str() {
                "select" => {
                    let (all, value) = choices(inside);
                    r.field(Sort::Choice(all), &tag, value, String::new());
                }
                "textarea" => r.field(Sort::Text, &tag, plain(inside).trim().into(), String::new()),
                "button" if tag.part("type").is_none_or(|t| t.eq_ignore_ascii_case("submit")) => r.field(Sort::Button, &tag, tag.part("value").unwrap_or_default(), bare(inside)),
                _ => {}
            }
            rest = after;
            continue;
        }
        r.tag(&tag);
    }
    r.put(&plain(rest));
    r.finish()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn told(p: &Page) -> Vec<String> {
        p.blocks.iter().map(|b| format!("{:?}{}|{}", b.kind, b.mark, b.runs.iter().map(|r| match r.style.link { Some(n) => format!("<{}:{n}>", r.text), None => r.text.clone() }).collect::<String>())).collect()
    }

    #[test]
    fn a_page_becomes_plain() {
        let p = read("<!DOCTYPE html><html><head><title>A &amp; B\n page</title><style>p{x:1}</style></head><body><h1 id=top>Hello</h1>\n<p>Some <b>bold</b> and\n   <a href=\"/x?a=1&amp;b=2\">a link</a>, 1 &lt; 2 &copy;&#8364;&#x20B9; &nope;<script>if (a<b) alert('</p>')</script></p><ul><li>one<li>two<ol start=3><li>deep</ol></ul><pre>a\n  b</pre><hr><blockquote>said</blockquote></body>");
        assert_eq!(p.title, "A & B page");
        assert_eq!(p.links, ["/x?a=1&b=2"]);
        assert_eq!(told(&p), ["Heading(1)|Hello", "Text|Some bold and <a link:0>, 1 < 2 ©€₹ &nope;", "Item(0)•|one", "Item(0)•|two", "Item(1)3.|deep", "Code|a\n  b", "Rule|", "Quote|said"]);
        assert_eq!(p.blocks[0].names, ["top"]);
        assert!(p.blocks[1].runs[1].style.strong);
    }

    #[test]
    fn menus_are_left_away_when_there_is_something_to_read() {
        let long = "word ".repeat(80);
        let p = read(&format!("<nav><a href=/m>menu</a></nav><main><p>{long}<a href=/b>b</a> <a href=/a>a</a> <a href=/b>b</a></p><aside>ad</aside></main><footer>small print</footer>"));
        assert_eq!(p.blocks.len(), 1);
        assert_eq!(p.links, ["/b", "/a"]);
        assert_eq!(p.blocks[0].runs.iter().filter_map(|r| r.style.link).collect::<Vec<_>>(), [0, 1, 0]);
        let p = read("<nav><a href=/m>menu</a></nav><p>short</p>");
        assert_eq!(told(&p), ["Text|<menu:0>", "Text|short"]);
    }

    #[test]
    fn hidden_things_and_long_lists_of_bare_links_are_left_away() {
        let long = "word ".repeat(500);
        let list: String = (0..30).map(|i| format!("<li><a href=/{i}>l{i}</a>")).collect();
        let p = read(&format!("<div hidden>no<div>no</div>no</div><div role=navigation>no</div><div style='display: none'>no</div><ul>{list}</ul><p>{long}</p><ul><li><a href=/x>x</a></ul>"));
        assert_eq!((p.blocks.len(), p.links), (2, Vec::from([String::from("/x")])));
        assert_eq!(read(&format!("<ul>{list}</ul>")).blocks.len(), 30);
        assert_eq!(read(&format!("<div hidden>open <p>{long}")).blocks.len(), 2);
    }

    #[test]
    fn odd_pages_are_still_pages() {
        assert_eq!(told(&read("a < b and <3 <> </> <a href='q>\">z")).len(), 1);
        assert_eq!(told(&read("<a href=x>1<a href=y>2</a>3")), ["Text|<1:0> <2:1>3"]);
        assert_eq!(read("<title>only").title, "only");
        assert_eq!(told(&read("x<br>y<table><tr><td>1</td><td>2</td></tr></table>")), ["Text|x", "Text|y", "Text|1  2"]);
        assert!(read("<a href=\"javascript:x()\">n</a>").links.is_empty());
        let p = read("<table><tr><th>head</th><td>cell</td></tr></table>");
        assert_eq!(p.blocks[0].runs.iter().map(|r| (r.text.trim(), r.style.strong)).collect::<Vec<_>>(), [("head", true), ("cell", false)]);
    }

    #[test]
    fn links_side_by_side_stay_apart() {
        assert_eq!(told(&read("<a href=x>News</a><a href=y>Sport</a><span><a href=z><b>TV</b></a></span>")), ["Text|<News:0> <Sport:1> <TV:2>"]);
        assert_eq!(told(&read("so<sup><a href=x>[1]</a></sup><sup><a href=y>[2]</a></sup> it<a href=z>s</a>")), ["Text|so<[1]:0><[2]:1> it<s:2>"]);
        assert_eq!(told(&read("<a href=x>one <b>big</b>gest</a>")), ["Text|<one :0><big:0><gest:0>"]);
    }

    #[test]
    fn a_search_box_stays_even_when_menus_go() {
        let long = "word ".repeat(80);
        let p = read(&format!("<nav><form action=/s><input name=q></form></nav><nav><form action=/s2><input name=q></form></nav><main><p>{long}</main>"));
        assert_eq!((p.blocks.len(), p.blocks[0].runs[0].style.field), (2, Some(0)));
        assert_eq!(read("<input name=lost><button>lost</button><p>x").fields.len(), 0);
        assert_eq!(read("<form><button type=submit aria-label='Find it'><svg></svg></button>").fields[0].hint, "Find it");
    }

    #[test]
    fn a_page_can_send_people_on() {
        let on = |c: &str| read(&format!("<meta http-equiv=Refresh content=\"{c}\">x")).onward;
        assert_eq!(on("0; URL='https://a.org/?b=1&amp;c'").as_deref(), Some("https://a.org/?b=1&c"));
        assert_eq!(on("0;/next").as_deref(), Some("/next"));
        assert_eq!((on("300; url=/later"), on("5"), on("0;url=")), (None, None, None));
    }

    #[test]
    fn raised_numbers_stay_what_they_mean() {
        let one = |s: &str| told(&read(s)).join("/");
        assert_eq!(one("10<sup>11</sup> kg, 10<sup>\u{2212}3</sup>, H<sub>2</sub>O, 2<sup>n</sup>"), "Text|10¹¹ kg, 10⁻³, H₂O, 2ⁿ");
        assert_eq!(one("e<sup>x</sup> 2<sup>k+1</sup> 19<sup>th</sup> a<sub>max</sub> done<sup>*</sup>"), "Text|e^x 2^k+1 19th amax done*");
        assert_eq!(one("said<sup><a href=#n><span>[</span>1<span>]</span></a></sup> so"), "Text|said<[1]:0> so");
        assert_eq!(one("<p>x<sup>2<p>12"), "Text|x²/Text|12");
        assert_eq!(one("<pre>x<sup>2</sup></pre>"), "Code|x2");
    }

    #[test]
    fn letters_of_old_pages_are_understood() {
        assert_eq!(letters(b"caf\xE9 \x93q\x94"), "café “q”");
        assert_eq!(letters("₹".as_bytes()), "₹");
        assert!(looks_like("\n<!DOCTYPE HTML>") && !looks_like("just text < 3"));
        assert_eq!(from_text("n", "a\n\n\tb").blocks.len(), 3);
    }

    #[test]
    fn random_pages_never_break_it() {
        let words = ["<", ">", "</", "<p", "<a href=", "\"", "'", "<li>", "<ul>", "</ul>", "<pre>", "</pre>", "&", "&#", ";", "x41", "é", "₹", "<!--", "-->", "<title>", "<script>", "</script", " ", "\n", "=", "/", "<h2>", "<br/>", "<main>", "</main>", "<nav>", "</nav>", "id", "<td>", "</td>", "<sup>", "</sup>", "<sub>", "12", "<blockquote>", "\u{0}", "<form action=", "<form>", "</form>", "<input name=q>", "<input type=radio", "<select name=s>", "<option value=", "<option>", "</select>", "<button>", "</button", "<textarea>", "<meta http-equiv=refresh content=", "0;url"];
        let mut state = 0x9E37_79B9_7F4A_7C15u64;
        let mut next = |n: usize| {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            (state % n as u64) as usize
        };
        for _ in 0..30_000 {
            let text: String = (0..1 + next(40)).map(|_| words[next(words.len())]).collect();
            let p = read(&text);
            assert!(p.blocks.iter().flat_map(|b| &b.runs).all(|r| !r.text.is_empty() && r.style.link.is_none_or(|n| (n as usize) < p.links.len()) && r.style.field.is_none_or(|n| (n as usize) < p.fields.len())), "{text}");
            assert!(p.fields.iter().all(|f| (f.form as usize) < p.forms.len()), "{text}");
            (0..p.forms.len() as u16).for_each(|f| assert!(p.send(f, None).is_some()));
            letters(text.as_bytes());
        }
    }
}
