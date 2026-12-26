//! Runs the code in the firmware's tables to learn what they say about the machine.
//!
//! Nothing is ever changed: what that code writes to the machine is only remembered here, and it reads back what it wrote.

use alloc::collections::BTreeMap;
use alloc::rc::Rc;
use alloc::vec;
use alloc::vec::Vec;
use core::cell::RefCell;

pub const ROOT: u32 = 0;
const NOWHERE: u32 = u32::MAX;
const MOST_NODES: usize = 50_000;
const MOST_DEPTH: u32 = 160;
const STEPS_TO_LOAD: u32 = 4_000_000;
const STEPS_TO_ANSWER: u32 = 400_000;
const MOST_BYTES: usize = 64 * 1024;
const MOST_ITEMS: usize = 4096;
const MOST_WRITTEN: usize = 8192;
const MOST_FIELD_BITS: u64 = 8 * 1024;

pub trait Machine {
    fn peek(&mut self, space: u8, address: u64, bytes: u8) -> Option<u64>;
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Trouble {
    Short,
    Unknown(u16),
    Missing,
    Deep,
    Long,
    Wrong,
}

pub type Answer<T> = Result<T, Trouble>;
pub type Cell = Rc<RefCell<Value>>;
pub type Bytes = Rc<RefCell<Vec<u8>>>;
pub type Items = Rc<RefCell<Vec<Value>>>;

#[derive(Debug, Clone, Default)]
pub enum Value {
    #[default]
    None,
    Int(u64),
    Text(Bytes),
    Bytes(Bytes),
    Pack(Items),
    Part { of: Bytes, bit: usize, bits: usize },
    Node(u32),
    Cell(Cell),
    Item(Items, usize),
    Byte(Bytes, usize),
}

impl Value {
    pub fn text(s: &str) -> Value {
        Value::Text(shared(s.as_bytes().to_vec()))
    }

    pub fn bytes(b: &[u8]) -> Value {
        Value::Bytes(shared(b.to_vec()))
    }

    fn copy(&self, depth: u32) -> Answer<Value> {
        Ok(match self {
            Value::Text(b) => Value::Text(shared(b.borrow().clone())),
            Value::Bytes(b) => Value::Bytes(shared(b.borrow().clone())),
            Value::Pack(p) => {
                if depth == 0 {
                    return Err(Trouble::Deep);
                }
                let items = p.borrow().iter().map(|v| v.copy(depth - 1)).collect::<Answer<Vec<_>>>()?;
                Value::Pack(shared(items))
            }
            other => other.clone(),
        })
    }
}

fn shared<T>(v: T) -> Rc<RefCell<T>> {
    Rc::new(RefCell::new(v))
}

#[derive(Debug, Clone, Copy)]
struct Code<'a>(&'a [u8]);

#[derive(Debug, Clone, Default)]
struct Path {
    root: bool,
    up: u32,
    parts: Vec<[u8; 4]>,
}

impl<'a> Code<'a> {
    fn byte(&mut self) -> Answer<u8> {
        let (&first, rest) = self.0.split_first().ok_or(Trouble::Short)?;
        self.0 = rest;
        Ok(first)
    }

    fn peek(&self) -> Option<u8> {
        self.0.first().copied()
    }

    fn take(&mut self, n: usize) -> Answer<&'a [u8]> {
        if n > self.0.len() {
            return Err(Trouble::Short);
        }
        let (taken, rest) = self.0.split_at(n);
        self.0 = rest;
        Ok(taken)
    }

    fn number(&mut self, bytes: usize) -> Answer<u64> {
        Ok(self.take(bytes)?.iter().rev().fold(0, |v, &b| v << 8 | u64::from(b)))
    }

    fn length(&mut self) -> Answer<usize> {
        let lead = self.byte()?;
        let more = usize::from(lead >> 6);
        if more == 0 {
            return Ok(usize::from(lead & 0x3F));
        }
        let mut v = usize::from(lead & 0x0F);
        for i in 0..more {
            v |= usize::from(self.byte()?) << (4 + 8 * i);
        }
        Ok(v)
    }

    fn package(&mut self) -> Answer<Code<'a>> {
        let before = self.0.len();
        let length = self.length()?;
        let used = before - self.0.len();
        Ok(Code(self.take(length.checked_sub(used).ok_or(Trouble::Short)?)?))
    }

    fn part(&mut self) -> Answer<[u8; 4]> {
        let p: [u8; 4] = self.take(4)?.try_into().map_err(|_| Trouble::Short)?;
        let good = |b: u8, first: bool| b == b'_' || b.is_ascii_uppercase() || (!first && b.is_ascii_digit());
        if p.iter().enumerate().all(|(i, &b)| good(b, i == 0)) { Ok(p) } else { Err(Trouble::Unknown(p[0].into())) }
    }

    fn path(&mut self) -> Answer<Path> {
        let mut p = Path::default();
        if self.peek() == Some(b'\\') {
            self.byte()?;
            p.root = true;
        }
        while self.peek() == Some(b'^') {
            self.byte()?;
            p.up += 1;
        }
        let count = match self.peek().ok_or(Trouble::Short)? {
            0x00 => {
                self.byte()?;
                0
            }
            0x2E => {
                self.byte()?;
                2
            }
            0x2F => {
                self.byte()?;
                self.byte()?
            }
            _ => 1,
        };
        for _ in 0..count {
            p.parts.push(self.part()?);
        }
        Ok(p)
    }
}

fn starts_name(b: u8) -> bool {
    matches!(b, b'\\' | b'^' | b'_' | b'A'..=b'Z' | 0x2E | 0x2F)
}

#[derive(Debug, Clone)]
enum Thing<'a> {
    Space,
    Device,
    Name { code: Code<'a>, value: Option<Cell> },
    Method { code: Code<'a>, args: u8 },
    Osi,
    Region { space: u8, at: u64, bytes: u64 },
    Field { region: u32, bit: u64, bits: u64, width: u8 },
    Unreadable,
    Alias(u32),
    Other,
}

#[derive(Debug)]
struct Node<'a> {
    name: [u8; 4],
    parent: u32,
    first: u32,
    last: u32,
    next: u32,
    thing: Thing<'a>,
}

struct Frame {
    scope: u32,
    args: [Cell; 7],
    locals: [Cell; 8],
}

impl Frame {
    fn new(scope: u32) -> Frame {
        Frame { scope, args: core::array::from_fn(|_| Cell::default()), locals: core::array::from_fn(|_| Cell::default()) }
    }
}

enum Flow {
    On,
    Break,
    Again,
    Return(Value),
}

enum Place {
    Nothing,
    Local(Cell),
    Cell(Cell),
    Node(u32),
    Item(Items, usize),
    Byte(Bytes, usize),
}

pub struct World<'a, M: Machine> {
    pub machine: M,
    nodes: Vec<Node<'a>>,
    written: BTreeMap<(u8, u64), u8>,
    steps: u32,
    most_steps: u32,
    depth: u32,
    wide: bool,
    /// How many pieces of the tables could not be used.
    pub skipped: u32,
    /// How often something was asked of the machine that it was not told.
    pub unknown: u32,
}

impl<'a, M: Machine> World<'a, M> {
    pub fn new(machine: M) -> Self {
        let mut w = World { machine, nodes: Vec::new(), written: BTreeMap::new(), steps: 0, most_steps: STEPS_TO_LOAD, depth: 0, wide: true, skipped: 0, unknown: 0 };
        w.nodes.push(Node { name: *b"\\___", parent: NOWHERE, first: NOWHERE, last: NOWHERE, next: NOWHERE, thing: Thing::Space });
        for name in [b"_GPE", b"_PR_", b"_SB_", b"_SI_", b"_TZ_"] {
            let _ = w.add(ROOT, *name, Thing::Space);
        }
        let _ = w.add(ROOT, *b"_OSI", Thing::Osi);
        let _ = w.add(ROOT, *b"_GL_", Thing::Other);
        for (name, value) in [(b"_REV", Value::Int(2)), (b"_OS_", Value::text("Microsoft Windows NT"))] {
            let _ = w.add(ROOT, *name, Thing::Name { code: Code(&[]), value: Some(shared(value)) });
        }
        w
    }

    /// Takes in one whole table, its 36 byte head included.
    pub fn load(&mut self, table: &'a [u8]) -> Answer<()> {
        let mut code = Code(table);
        let head = code.take(36)?;
        if &head[..4] == b"DSDT" {
            self.wide = head[8] >= 2;
        }
        (self.steps, self.most_steps) = (0, STEPS_TO_LOAD);
        self.depth = 0;
        let mut frame = Frame::new(ROOT);
        self.run_loose(code, &mut frame);
        Ok(())
    }

    fn run_loose(&mut self, code: Code<'a>, frame: &mut Frame) {
        let depth = self.depth;
        if self.run(code, frame).is_err() {
            self.skipped += 1;
        }
        self.depth = depth;
    }

    fn add(&mut self, parent: u32, name: [u8; 4], thing: Thing<'a>) -> Answer<u32> {
        if let Some(old) = self.child(parent, name) {
            let keep = matches!(thing, Thing::Space | Thing::Device) && matches!(self.nodes[old as usize].thing, Thing::Space | Thing::Device);
            if !keep {
                self.nodes[old as usize].thing = thing;
            }
            return Ok(old);
        }
        if self.nodes.len() >= MOST_NODES {
            return Err(Trouble::Long);
        }
        let me = self.nodes.len() as u32;
        self.nodes.push(Node { name, parent, first: NOWHERE, last: NOWHERE, next: NOWHERE, thing });
        let p = &mut self.nodes[parent as usize];
        let before = core::mem::replace(&mut p.last, me);
        if before == NOWHERE {
            p.first = me;
        } else {
            self.nodes[before as usize].next = me;
        }
        Ok(me)
    }

    fn child(&self, of: u32, name: [u8; 4]) -> Option<u32> {
        self.children(of).find(|&n| self.nodes[n as usize].name == name)
    }

    pub fn children(&self, of: u32) -> impl Iterator<Item = u32> + '_ {
        let mut at = self.nodes[of as usize].first;
        core::iter::from_fn(move || {
            let me = at;
            (me != NOWHERE).then(|| {
                at = self.nodes[me as usize].next;
                me
            })
        })
    }

    pub fn parent(&self, of: u32) -> Option<u32> {
        Some(self.nodes[of as usize].parent).filter(|&p| p != NOWHERE)
    }

    pub fn is_device(&self, n: u32) -> bool {
        matches!(self.nodes[n as usize].thing, Thing::Device)
    }

    pub fn count(&self) -> usize {
        self.nodes.len()
    }

    /// Everything below the root, with what holds a thing before the thing itself.
    pub fn devices(&self) -> Vec<u32> {
        (0..self.nodes.len() as u32).filter(|&n| self.is_device(n)).collect()
    }

    pub fn path_of(&self, n: u32) -> alloc::string::String {
        let mut names = Vec::new();
        let mut at = n;
        while at != ROOT && at != NOWHERE {
            names.push(self.nodes[at as usize].name);
            at = self.nodes[at as usize].parent;
        }
        let mut s = alloc::string::String::from("\\");
        for (i, name) in names.iter().rev().enumerate() {
            if i > 0 {
                s.push('.');
            }
            let end = name.iter().rposition(|&b| b != b'_').map_or(1, |p| p + 1);
            s.extend(name[..end].iter().map(|&b| char::from(b)));
        }
        s
    }

    /// Finds a thing by a path as a person writes it, such as `\_SB.I2CA`.
    pub fn named(&self, from: u32, path: &str) -> Option<u32> {
        let mut p = Path::default();
        let mut rest = path;
        if let Some(r) = rest.strip_prefix('\\') {
            p.root = true;
            rest = r;
        }
        while let Some(r) = rest.strip_prefix('^') {
            p.up += 1;
            rest = r;
        }
        for part in rest.split('.').filter(|s| !s.is_empty()) {
            let mut name = [b'_'; 4];
            if part.len() > 4 {
                return None;
            }
            name[..part.len()].copy_from_slice(part.as_bytes());
            p.parts.push(name);
        }
        self.find(from, &p)
    }

    fn base(&self, from: u32, p: &Path) -> Option<u32> {
        let mut at = if p.root { ROOT } else { from };
        for _ in 0..p.up {
            at = self.parent(at)?;
        }
        Some(at)
    }

    fn follow(&self, mut n: u32) -> u32 {
        for _ in 0..8 {
            match self.nodes[n as usize].thing {
                Thing::Alias(to) => n = to,
                _ => break,
            }
        }
        n
    }

    fn find(&self, from: u32, p: &Path) -> Option<u32> {
        let mut at = self.base(from, p)?;
        if let ([only], false, 0) = (p.parts.as_slice(), p.root, p.up) {
            loop {
                if let Some(n) = self.child(at, *only) {
                    return Some(self.follow(n));
                }
                at = self.parent(at)?;
            }
        }
        for part in &p.parts {
            at = self.follow(self.child(at, *part)?);
        }
        Some(at)
    }

    fn define(&mut self, frame: &Frame, p: &Path, thing: Thing<'a>) -> Answer<u32> {
        let (last, before) = p.parts.split_last().ok_or(Trouble::Wrong)?;
        let mut at = self.base(frame.scope, p).ok_or(Trouble::Missing)?;
        for part in before {
            at = self.follow(self.child(at, *part).ok_or(Trouble::Missing)?);
        }
        self.add(at, *last, thing)
    }

    /// Asks for what a named thing below `of` says, running it if it is code.
    pub fn ask(&mut self, of: u32, name: &[u8; 4], args: &[Value]) -> Answer<Value> {
        let n = self.child(of, *name).ok_or(Trouble::Missing)?;
        (self.steps, self.most_steps) = (0, STEPS_TO_ANSWER);
        self.depth = 0;
        let n = self.follow(n);
        let v = match self.nodes[n as usize].thing {
            Thing::Method { .. } | Thing::Osi => self.call(n, args.to_vec())?,
            _ => self.value(n)?,
        };
        self.plain(v)
    }

    pub fn has(&self, of: u32, name: &[u8; 4]) -> bool {
        self.child(of, *name).is_some()
    }

    fn step(&mut self) -> Answer<()> {
        self.charge(0)
    }

    fn charge(&mut self, bytes: usize) -> Answer<()> {
        self.steps = self.steps.saturating_add(1 + (bytes / 8) as u32);
        if self.steps > self.most_steps { Err(Trouble::Long) } else { Ok(()) }
    }

    fn deeper<T>(&mut self, f: impl FnOnce(&mut Self) -> Answer<T>) -> Answer<T> {
        if self.depth >= MOST_DEPTH {
            return Err(Trouble::Deep);
        }
        self.depth += 1;
        let r = f(self);
        self.depth -= 1;
        r
    }

    fn call(&mut self, n: u32, args: Vec<Value>) -> Answer<Value> {
        self.step()?;
        let (code, count) = match self.nodes[n as usize].thing {
            Thing::Osi => {
                let first = args.into_iter().next().unwrap_or_default();
                let known = matches!(self.plain(first)?, Value::Text(t) if t.borrow().starts_with(b"Windows 2"));
                return Ok(Value::Int(if known { self.ones() } else { 0 }));
            }
            Thing::Method { code, args } => (code, args),
            _ => return Err(Trouble::Wrong),
        };
        let mut frame = Frame::new(n);
        for (i, v) in args.into_iter().take(count.into()).enumerate() {
            frame.args[i] = shared(v);
        }
        let before = (self.nodes[n as usize].first, self.nodes[n as usize].last);
        let r = self.deeper(|w| w.run(code, &mut frame));
        let me = &mut self.nodes[n as usize];
        (me.first, me.last) = before;
        if before.1 != NOWHERE {
            self.nodes[before.1 as usize].next = NOWHERE;
        }
        match r? {
            Flow::Return(v) => Ok(v),
            _ => Ok(Value::Int(0)),
        }
    }

    fn run(&mut self, mut code: Code<'a>, frame: &mut Frame) -> Answer<Flow> {
        while let Some(b) = code.peek() {
            self.step()?;
            match b {
                0xA0 => {
                    code.byte()?;
                    let mut body = code.package()?;
                    let yes = self.number(&mut body, frame)? != 0;
                    let other = if code.peek() == Some(0xA1) {
                        code.byte()?;
                        Some(code.package()?)
                    } else {
                        None
                    };
                    let chosen = if yes { Some(body) } else { other };
                    if let Some(chosen) = chosen {
                        match self.deeper(|w| w.run(chosen, frame))? {
                            Flow::On => {}
                            flow => return Ok(flow),
                        }
                    }
                }
                0xA1 => {
                    code.byte()?;
                    code.package()?;
                }
                0xA2 => {
                    code.byte()?;
                    let body = code.package()?;
                    loop {
                        self.step()?;
                        let mut turn = body;
                        if self.number(&mut turn, frame)? == 0 {
                            break;
                        }
                        match self.deeper(|w| w.run(turn, frame))? {
                            Flow::On | Flow::Again => {}
                            Flow::Break => break,
                            flow => return Ok(flow),
                        }
                    }
                }
                0xA4 => {
                    code.byte()?;
                    let v = self.term(&mut code, frame)?;
                    return Ok(Flow::Return(self.settle(v)?));
                }
                0xA5 => return Ok(Flow::Break),
                0x9F => return Ok(Flow::Again),
                0xA3 | 0xCC => {
                    code.byte()?;
                }
                _ => {
                    if !self.definition(&mut code, frame)? {
                        self.term(&mut code, frame)?;
                    }
                }
            }
        }
        Ok(Flow::On)
    }

    fn within(&mut self, code: Code<'a>, scope: u32, frame: &mut Frame) {
        let before = core::mem::replace(&mut frame.scope, scope);
        if self.depth < MOST_DEPTH {
            self.depth += 1;
            self.run_loose(code, frame);
            self.depth -= 1;
        } else {
            self.skipped += 1;
        }
        frame.scope = before;
    }

    fn definition(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<bool> {
        let mut c = *code;
        let op = match c.byte()? {
            0x5B => 0x5B00 | u16::from(c.byte()?),
            b => b.into(),
        };
        match op {
            0x06 => {
                let (from, to) = (c.path()?, c.path()?);
                let target = self.find(frame.scope, &from).ok_or(Trouble::Missing)?;
                let made = self.define(frame, &to, Thing::Other)?;
                if made != target {
                    self.nodes[made as usize].thing = Thing::Alias(target);
                }
            }
            0x08 => {
                let p = c.path()?;
                let from = c;
                self.pass(&mut c, frame)?;
                let used = from.0.len() - c.0.len();
                let made = self.define(frame, &p, Thing::Name { code: Code(&from.0[..used]), value: None })?;
                if matches!(self.nodes[frame.scope as usize].thing, Thing::Method { .. }) {
                    let v = self.term(&mut Code(&from.0[..used]), frame)?;
                    self.nodes[made as usize].thing = Thing::Name { code: Code(&[]), value: Some(shared(v)) };
                }
            }
            0x10 => {
                let mut body = c.package()?;
                let p = body.path()?;
                match self.find(frame.scope, &p) {
                    Some(n) => self.within(body, n, frame),
                    None => self.skipped += 1,
                }
            }
            0x14 => {
                let mut body = c.package()?;
                let p = body.path()?;
                let flags = body.byte()?;
                self.define(frame, &p, Thing::Method { code: body, args: flags & 7 })?;
            }
            0x15 => {
                c.path()?;
                c.take(2)?;
            }
            0x8A | 0x8B | 0x8C | 0x8D | 0x8F | 0x5B13 => {
                let from = self.term(&mut c, frame)?;
                let from = self.plain(from)?;
                let at = self.number(&mut c, frame)?;
                let (bit, bits) = match op {
                    0x8A => (at.wrapping_mul(8), 32),
                    0x8B => (at.wrapping_mul(8), 16),
                    0x8C => (at.wrapping_mul(8), 8),
                    0x8F => (at.wrapping_mul(8), 64),
                    0x8D => (at, 1),
                    _ => (at, self.number(&mut c, frame)?),
                };
                let p = c.path()?;
                let Value::Bytes(of) = from else { return Err(Trouble::Wrong) };
                let room = of.borrow().len() as u64 * 8;
                if bits == 0 || bit > room || bits > room - bit {
                    return Err(Trouble::Wrong);
                }
                let part = Value::Part { of, bit: bit as usize, bits: bits as usize };
                self.define(frame, &p, Thing::Name { code: Code(&[]), value: Some(shared(part)) })?;
            }
            0x5B01 => {
                let p = c.path()?;
                c.byte()?;
                self.define(frame, &p, Thing::Other)?;
            }
            0x5B02 => {
                let p = c.path()?;
                self.define(frame, &p, Thing::Other)?;
            }
            0x5B80 => {
                let p = c.path()?;
                let space = c.byte()?;
                let (at, bytes) = (self.number(&mut c, frame)?, self.number(&mut c, frame)?);
                self.define(frame, &p, Thing::Region { space, at, bytes })?;
            }
            0x5B88 => {
                let p = c.path()?;
                for _ in 0..3 {
                    self.term(&mut c, frame)?;
                }
                self.define(frame, &p, Thing::Other)?;
            }
            0x5B81 => {
                let mut body = c.package()?;
                let p = body.path()?;
                let region = self.find(frame.scope, &p);
                self.fields(body, frame, region)?;
            }
            0x5B86 | 0x5B87 => {
                let mut body = c.package()?;
                body.path()?;
                body.path()?;
                if op == 0x5B87 {
                    self.term(&mut body, frame)?;
                }
                self.fields(body, frame, None)?;
            }
            0x5B82 | 0x5B83 | 0x5B84 | 0x5B85 => {
                let mut body = c.package()?;
                let p = body.path()?;
                match op {
                    0x5B83 => drop(body.take(6)?),
                    0x5B84 => drop(body.take(3)?),
                    _ => {}
                }
                let n = self.define(frame, &p, if op == 0x5B82 { Thing::Device } else { Thing::Space })?;
                self.within(body, n, frame);
            }
            _ => return Ok(false),
        }
        *code = c;
        Ok(true)
    }

    /// Steps over the value of a name. Buffers and packages are only made when somebody asks for them.
    fn pass(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<()> {
        match code.peek().ok_or(Trouble::Short)? {
            0x11 | 0x12 | 0x13 => {
                code.byte()?;
                code.package()?;
            }
            _ => drop(self.term(code, frame)?),
        }
        Ok(())
    }

    fn fields(&mut self, mut code: Code<'a>, frame: &mut Frame, region: Option<u32>) -> Answer<()> {
        let region = region.filter(|&r| matches!(self.nodes[r as usize].thing, Thing::Region { .. }));
        let width_of = |kind: u8| match kind & 15 {
            2 => 2,
            3 => 4,
            4 => 8,
            _ => 1,
        };
        let mut width = width_of(code.byte()?);
        let mut bit = 0u64;
        while let Some(b) = code.peek() {
            self.step()?;
            match b {
                0x00 => {
                    code.byte()?;
                    bit += code.length()? as u64;
                }
                0x01 => {
                    code.byte()?;
                    width = width_of(code.byte()?);
                    code.byte()?;
                }
                0x02 => {
                    code.byte()?;
                    if code.peek() == Some(0x11) {
                        code.byte()?;
                        code.package()?;
                    } else {
                        code.path()?;
                    }
                }
                0x03 => {
                    code.byte()?;
                    width = width_of(code.byte()?);
                    code.take(2)?;
                }
                _ => {
                    let name = code.part()?;
                    let bits = code.length()? as u64;
                    let thing = match region {
                        Some(region) if bits > 0 && bits <= MOST_FIELD_BITS => Thing::Field { region, bit, bits, width },
                        _ => Thing::Unreadable,
                    };
                    self.add(frame.scope, name, thing)?;
                    bit += bits;
                }
            }
        }
        Ok(())
    }

    fn ones(&self) -> u64 {
        if self.wide { u64::MAX } else { u32::MAX.into() }
    }

    fn cut(&self, v: u64) -> u64 {
        v & self.ones()
    }

    fn unit(&mut self, space: u8, at: u64, width: u8) -> u64 {
        let known = (0..u64::from(width)).all(|i| self.written.contains_key(&(space, at.wrapping_add(i))));
        let mut v = if known {
            0
        } else {
            match self.machine.peek(space, at, width) {
                Some(v) => v,
                None => {
                    self.unknown += 1;
                    0
                }
            }
        };
        for i in 0..u64::from(width) {
            if let Some(&b) = self.written.get(&(space, at.wrapping_add(i))) {
                v = v & !(0xFF << (8 * i)) | u64::from(b) << (8 * i);
            }
        }
        v
    }

    fn field(&self, n: u32) -> Answer<(u8, u64, u64, u64, u8)> {
        let Thing::Field { region, bit, bits, width } = self.nodes[n as usize].thing else { return Err(Trouble::Wrong) };
        let Thing::Region { space, at, bytes } = self.nodes[region as usize].thing else { return Err(Trouble::Wrong) };
        if (bit + bits).div_ceil(8) > bytes || at.checked_add(bytes).is_none() {
            return Err(Trouble::Wrong);
        }
        Ok((space, at, bit, bits, width))
    }

    fn read_field(&mut self, n: u32) -> Answer<Value> {
        let (space, at, bit, bits, width) = self.field(n)?;
        let step = u64::from(width);
        let mut out = vec![0u8; bits.div_ceil(8) as usize];
        let mut have: Option<(u64, u64)> = None;
        for i in 0..bits {
            let place = bit + i;
            let unit = place / 8 / step;
            let v = match have {
                Some((u, v)) if u == unit => v,
                _ => {
                    self.step()?;
                    let v = self.unit(space, at + unit * step, width);
                    have = Some((unit, v));
                    v
                }
            };
            if v >> (place - unit * step * 8) & 1 != 0 {
                out[(i / 8) as usize] |= 1 << (i % 8);
            }
        }
        if bits <= if self.wide { 64 } else { 32 } {
            return Ok(Value::Int(out.iter().rev().fold(0, |v, &b| v << 8 | u64::from(b))));
        }
        Ok(Value::Bytes(shared(out)))
    }

    fn write_field(&mut self, n: u32, v: &Value) -> Answer<()> {
        let (space, at, bit, bits, width) = self.field(n)?;
        let from = self.raw(v)?;
        let step = u64::from(width);
        for i in 0..bits {
            let place = bit + i;
            let key = (space, at + place / 8);
            if !self.written.contains_key(&key) {
                self.step()?;
                if self.written.len() >= MOST_WRITTEN {
                    return Err(Trouble::Long);
                }
                let unit = place / 8 / step * step;
                let was = self.unit(space, at + unit, width) >> (8 * (place / 8 - unit));
                self.written.insert(key, was as u8);
            }
            let on = from.get((i / 8) as usize).is_some_and(|b| b >> (i % 8) & 1 != 0);
            if let Some(b) = self.written.get_mut(&key) {
                *b = *b & !(1 << (place % 8)) | u8::from(on) << (place % 8);
            }
        }
        Ok(())
    }

    fn value(&mut self, n: u32) -> Answer<Value> {
        let n = self.follow(n);
        match &self.nodes[n as usize].thing {
            Thing::Name { value: Some(v), .. } => Ok(v.borrow().clone()),
            Thing::Name { code, value: None } => {
                let mut code = *code;
                let mut frame = Frame::new(self.nodes[n as usize].parent);
                let v = self.deeper(|w| w.term(&mut code, &mut frame))?;
                if let Thing::Name { value, .. } = &mut self.nodes[n as usize].thing {
                    *value = Some(shared(v.clone()));
                }
                Ok(v)
            }
            Thing::Field { .. } => self.read_field(n),
            Thing::Unreadable => {
                self.unknown += 1;
                Ok(Value::Int(0))
            }
            Thing::Method { .. } | Thing::Osi => self.call(n, Vec::new()),
            _ => Ok(Value::Node(n)),
        }
    }

    /// Follows references until there is a value.
    fn plain(&mut self, mut v: Value) -> Answer<Value> {
        for _ in 0..16 {
            v = match v {
                Value::Cell(c) => c.borrow().clone(),
                Value::Item(p, i) => p.borrow().get(i).cloned().ok_or(Trouble::Wrong)?,
                Value::Byte(b, i) => Value::Int(b.borrow().get(i).copied().ok_or(Trouble::Wrong)?.into()),
                Value::Part { of, bit, bits } => {
                    let all = of.borrow();
                    let mut out = vec![0u8; bits.div_ceil(8)];
                    for i in 0..bits {
                        let on = all.get((bit + i) / 8).is_some_and(|b| b >> ((bit + i) % 8) & 1 != 0);
                        out[i / 8] |= u8::from(on) << (i % 8);
                    }
                    if bits > 64 {
                        return Ok(Value::Bytes(shared(out)));
                    }
                    Value::Int(self.cut(out.iter().rev().fold(0, |v, &b| v << 8 | u64::from(b))))
                }
                Value::Node(n) => match self.nodes[self.follow(n) as usize].thing {
                    Thing::Name { .. } | Thing::Field { .. } | Thing::Unreadable => self.value(n)?,
                    _ => return Ok(v),
                },
                _ => return Ok(v),
            }
        }
        Err(Trouble::Deep)
    }

    /// What a method gives back must not change when its own names are used again.
    fn settle(&mut self, v: Value) -> Answer<Value> {
        match v {
            Value::Part { .. } => self.plain(v),
            other => Ok(other),
        }
    }

    fn double(&mut self, v: &Value) -> Answer<Value> {
        self.charge(match v {
            Value::Text(b) | Value::Bytes(b) => b.borrow().len(),
            Value::Pack(p) => p.borrow().len() * 32,
            _ => 0,
        })?;
        v.copy(8)
    }

    fn as_int(&mut self, v: Value) -> Answer<u64> {
        let v = self.plain(v)?;
        Ok(match v {
            Value::Int(i) => i,
            Value::Bytes(b) => self.cut(b.borrow().iter().take(8).rev().fold(0, |v, &b| v << 8 | u64::from(b))),
            Value::Text(t) => {
                let t = t.borrow();
                let digits = t.strip_prefix(b"0x").or(t.strip_prefix(b"0X")).unwrap_or(&t);
                self.cut(digits.iter().map_while(|&b| char::from(b).to_digit(16)).fold(0u64, |v, d| v << 4 | u64::from(d)))
            }
            _ => return Err(Trouble::Wrong),
        })
    }

    fn raw(&mut self, v: &Value) -> Answer<Vec<u8>> {
        Ok(match self.plain(v.clone())? {
            Value::Int(i) => i.to_le_bytes()[..if self.wide { 8 } else { 4 }].to_vec(),
            Value::Bytes(b) | Value::Text(b) => b.borrow().clone(),
            _ => return Err(Trouble::Wrong),
        })
    }

    fn number(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<u64> {
        let v = self.term(code, frame)?;
        self.as_int(v)
    }

    fn place(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Place> {
        let b = code.peek().ok_or(Trouble::Short)?;
        Ok(match b {
            0x00 => {
                code.byte()?;
                Place::Nothing
            }
            0x60..=0x67 => {
                code.byte()?;
                Place::Local(frame.locals[usize::from(b - 0x60)].clone())
            }
            0x68..=0x6E => {
                code.byte()?;
                Place::Cell(frame.args[usize::from(b - 0x68)].clone())
            }
            0x5B if code.0.get(1) == Some(&0x31) => {
                code.take(2)?;
                Place::Nothing
            }
            b if starts_name(b) => {
                let p = code.path()?;
                Place::Node(self.find(frame.scope, &p).ok_or(Trouble::Missing)?)
            }
            _ => match self.term(code, frame)? {
                Value::Item(p, i) => Place::Item(p, i),
                Value::Byte(b, i) => Place::Byte(b, i),
                Value::Cell(c) => Place::Cell(c),
                Value::Node(n) => Place::Node(n),
                _ => return Err(Trouble::Wrong),
            },
        })
    }

    fn put(&mut self, v: &Value, place: &Place) -> Answer<()> {
        let v = match v {
            Value::Part { .. } => self.plain(v.clone())?,
            v => v.clone(),
        };
        match place {
            Place::Nothing => {}
            Place::Local(c) => {
                let v = self.double(&v)?;
                *c.borrow_mut() = v;
            }
            Place::Cell(c) => {
                let inner = c.borrow().clone();
                match inner {
                    Value::Cell(to) => {
                        let v = self.double(&v)?;
                        *to.borrow_mut() = v;
                    }
                    Value::Node(n) if !matches!(self.nodes[n as usize].thing, Thing::Device | Thing::Space) => self.put_node(n, &v)?,
                    Value::Item(p, i) => self.put(&v, &Place::Item(p, i))?,
                    Value::Byte(b, i) => self.put(&v, &Place::Byte(b, i))?,
                    _ => {
                        let v = self.double(&v)?;
                        *c.borrow_mut() = v;
                    }
                }
            }
            Place::Item(p, i) => {
                let v = self.plain(v)?;
                let v = self.double(&v)?;
                *p.borrow_mut().get_mut(*i).ok_or(Trouble::Wrong)? = v;
            }
            Place::Byte(b, i) => {
                let v = self.as_int(v)? as u8;
                *b.borrow_mut().get_mut(*i).ok_or(Trouble::Wrong)? = v;
            }
            Place::Node(n) => self.put_node(*n, &v)?,
        }
        Ok(())
    }

    fn put_node(&mut self, n: u32, v: &Value) -> Answer<()> {
        let n = self.follow(n);
        let old = match &self.nodes[n as usize].thing {
            Thing::Field { .. } => return self.write_field(n, v),
            Thing::Unreadable => return Ok(()),
            Thing::Name { .. } => self.value(n)?,
            _ => return Err(Trouble::Wrong),
        };
        let new = match old {
            Value::Part { of, bit, bits } => {
                let from = self.raw(v)?;
                let mut all = of.borrow_mut();
                for i in 0..bits {
                    let on = from.get(i / 8).is_some_and(|b| b >> (i % 8) & 1 != 0);
                    if let Some(b) = all.get_mut((bit + i) / 8) {
                        *b = *b & !(1 << ((bit + i) % 8)) | u8::from(on) << ((bit + i) % 8);
                    }
                }
                return Ok(());
            }
            Value::Int(_) => Value::Int(self.as_int(v.clone())?),
            Value::Bytes(b) => {
                let mut from = self.raw(v)?;
                from.resize(b.borrow().len().max(from.len()), 0);
                *b.borrow_mut() = from;
                return Ok(());
            }
            _ => {
                let v = self.plain(v.clone())?;
                self.double(&v)?
            }
        };
        if let Thing::Name { value: Some(cell), .. } = &self.nodes[n as usize].thing {
            *cell.borrow_mut() = new;
        }
        Ok(())
    }

    fn term(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        self.step()?;
        self.deeper(|w| w.term_here(code, frame))
    }

    fn two(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<(u64, u64)> {
        Ok((self.number(code, frame)?, self.number(code, frame)?))
    }

    fn done(&mut self, v: Value, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        let to = self.place(code, frame)?;
        self.put(&v, &to)?;
        Ok(v)
    }

    fn truth(&self, yes: bool) -> Value {
        Value::Int(if yes { self.ones() } else { 0 })
    }

    fn term_here(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        let first = code.peek().ok_or(Trouble::Short)?;
        if starts_name(first) {
            return self.by_name(code, frame);
        }
        code.byte()?;
        let op = if first == 0x5B { 0x5B00 | u16::from(code.byte()?) } else { first.into() };
        Ok(match op {
            0x00 => Value::Int(0),
            0x01 => Value::Int(1),
            0xFF => Value::Int(self.ones()),
            0x0A => Value::Int(code.number(1)?),
            0x0B => Value::Int(code.number(2)?),
            0x0C => Value::Int(code.number(4)?),
            0x0E => {
                let v = code.number(8)?;
                Value::Int(self.cut(v))
            },
            0x0D => {
                let end = code.0.iter().position(|&b| b == 0).ok_or(Trouble::Short)?;
                let text = code.take(end)?.to_vec();
                code.byte()?;
                Value::Text(shared(text))
            }
            0x11 => self.buffer(code, frame)?,
            0x12 | 0x13 => self.pack(code, frame, op == 0x13)?,
            0x60..=0x67 => frame.locals[usize::from(op - 0x60)].borrow().clone(),
            0x68..=0x6E => frame.args[usize::from(op - 0x68)].borrow().clone(),
            0x70 | 0x9D => {
                let v = self.term(code, frame)?;
                let v = match v {
                    Value::Item(..) | Value::Byte(..) | Value::Cell(_) | Value::Node(_) => v,
                    v => self.plain(v)?,
                };
                self.done(v, code, frame)?
            }
            0x71 => self.reference(code, frame)?.ok_or(Trouble::Missing)?,
            0x5B12 => {
                let r = self.reference(code, frame)?;
                let to = self.place(code, frame)?;
                if let Some(r) = &r {
                    self.put(r, &to)?;
                }
                self.truth(r.is_some())
            }
            0x72 | 0x74 | 0x77 | 0x79..=0x7F | 0x85 => {
                let (a, b) = self.two(code, frame)?;
                let v = match op {
                    0x72 => a.wrapping_add(b),
                    0x74 => a.wrapping_sub(b),
                    0x77 => a.wrapping_mul(b),
                    0x79 => u32::try_from(b).ok().and_then(|b| a.checked_shl(b)).unwrap_or(0),
                    0x7A => u32::try_from(b).ok().and_then(|b| a.checked_shr(b)).unwrap_or(0),
                    0x7B => a & b,
                    0x7C => !(a & b),
                    0x7D => a | b,
                    0x7E => !(a | b),
                    0x7F => a ^ b,
                    _ => a.checked_rem(b).ok_or(Trouble::Wrong)?,
                };
                let v = Value::Int(self.cut(v));
                self.done(v, code, frame)?
            }
            0x78 => {
                let (a, b) = self.two(code, frame)?;
                let (rest, whole) = (a.checked_rem(b).ok_or(Trouble::Wrong)?, a / b);
                self.done(Value::Int(rest), code, frame)?;
                self.done(Value::Int(whole), code, frame)?
            }
            0x73 | 0x84 => {
                let (a, b) = (self.term(code, frame)?, self.term(code, frame)?);
                let v = self.join(a, b, op == 0x84)?;
                self.done(v, code, frame)?
            }
            0x75 | 0x76 => {
                let to = self.place(code, frame)?;
                let v = self.at_place(&to)?;
                let v = self.as_int(v)?;
                let v = Value::Int(self.cut(if op == 0x75 { v.wrapping_add(1) } else { v.wrapping_sub(1) }));
                self.put(&v, &to)?;
                v
            }
            0x80 | 0x81 | 0x82 | 0x5B28 | 0x5B29 => {
                let a = self.number(code, frame)?;
                let v = match op {
                    0x80 => self.cut(!a),
                    0x81 => (64 - a.leading_zeros()).into(),
                    0x82 => if a == 0 { 0 } else { (a.trailing_zeros() + 1).into() },
                    0x5B28 => (0..16).rev().fold(0u64, |v, i| v.wrapping_mul(10).wrapping_add(a >> (4 * i) & 15)),
                    _ => {
                        let (mut left, mut v) = (a, 0);
                        for i in 0..16 {
                            v |= (left % 10) << (4 * i);
                            left /= 10;
                        }
                        v
                    }
                };
                self.done(Value::Int(v), code, frame)?
            }
            0x83 => {
                let v = self.term(code, frame)?;
                match v {
                    Value::Text(t) => {
                        let path = alloc::string::String::from_utf8_lossy(&t.borrow()).into_owned();
                        let n = self.named(frame.scope, &path).ok_or(Trouble::Missing)?;
                        self.value(n)?
                    }
                    v => self.plain(v)?,
                }
            }
            0x86 => {
                self.place(code, frame)?;
                self.number(code, frame)?;
                Value::Int(0)
            }
            0x87 | 0x8E => {
                let to = self.place(code, frame)?;
                let v = self.at_place(&to)?;
                let v = self.plain(v)?;
                let (size, kind) = match &v {
                    Value::None => (None, 0),
                    Value::Int(_) => (Some(if self.wide { 8 } else { 4 }), 1),
                    Value::Text(t) => (Some(t.borrow().len()), 2),
                    Value::Bytes(b) => (Some(b.borrow().len()), 3),
                    Value::Pack(p) => (Some(p.borrow().len()), 4),
                    Value::Node(n) => (None, match self.nodes[*n as usize].thing {
                        Thing::Device => 6,
                        Thing::Method { .. } => 8,
                        _ => 0,
                    }),
                    _ => (None, 0),
                };
                Value::Int(if op == 0x8E { kind } else { size.ok_or(Trouble::Wrong)? as u64 })
            }
            0x88 => {
                let of = self.term(code, frame)?;
                let of = self.plain(of)?;
                let at = usize::try_from(self.number(code, frame)?).map_err(|_| Trouble::Wrong)?;
                let v = match of {
                    Value::Pack(p) if at < p.borrow().len() => Value::Item(p.clone(), at),
                    Value::Bytes(b) | Value::Text(b) if at < b.borrow().len() => Value::Byte(b.clone(), at),
                    _ => return Err(Trouble::Wrong),
                };
                self.done(v, code, frame)?
            }
            0x89 => self.matching(code, frame)?,
            0x90 | 0x91 => {
                let (a, b) = self.two(code, frame)?;
                self.truth(if op == 0x90 { a != 0 && b != 0 } else { a != 0 || b != 0 })
            }
            0x92 => {
                let a = self.number(code, frame)?;
                self.truth(a == 0)
            }
            0x93..=0x95 => {
                let (a, b) = (self.term(code, frame)?, self.term(code, frame)?);
                let (a, b) = (self.plain(a)?, self.plain(b)?);
                let order = match &a {
                    Value::Text(t) | Value::Bytes(t) => {
                        let a = t.borrow().clone();
                        a.cmp(&self.raw(&b)?)
                    }
                    _ => self.as_int(a)?.cmp(&self.as_int(b)?),
                };
                self.truth(match op {
                    0x93 => order.is_eq(),
                    0x94 => order.is_gt(),
                    _ => order.is_lt(),
                })
            }
            0x96 => {
                let v = self.term(code, frame)?;
                let v = Value::Bytes(shared(self.raw(&v)?));
                self.done(v, code, frame)?
            }
            0x97 | 0x98 => {
                let v = self.term(code, frame)?;
                let v = match self.plain(v)? {
                    Value::Text(t) => Value::Text(t),
                    Value::Bytes(b) => {
                        let words: Vec<_> = b.borrow().iter().map(|b| if op == 0x97 { alloc::format!("{b}") } else { alloc::format!("0x{b:02X}") }).collect();
                        Value::text(&words.join(","))
                    }
                    v => {
                        let i = self.as_int(v)?;
                        Value::text(&if op == 0x97 { alloc::format!("{i}") } else { alloc::format!("0x{i:X}") })
                    }
                };
                self.done(v, code, frame)?
            }
            0x99 => {
                let v = self.number(code, frame)?;
                self.done(Value::Int(v), code, frame)?
            }
            0x9C => {
                let v = self.term(code, frame)?;
                let mut text = self.raw(&v)?;
                let most = usize::try_from(self.number(code, frame)?).unwrap_or(usize::MAX);
                let end = text.iter().position(|&b| b == 0).unwrap_or(text.len()).min(most);
                text.truncate(end);
                self.done(Value::Text(shared(text)), code, frame)?
            }
            0x9E => {
                let v = self.term(code, frame)?;
                let v = self.plain(v)?;
                let (at, most) = self.two(code, frame)?;
                let all = self.raw(&v)?;
                let from = usize::try_from(at).unwrap_or(usize::MAX).min(all.len());
                let to = from + usize::try_from(most).unwrap_or(usize::MAX).min(all.len() - from);
                let cut = shared(all[from..to].to_vec());
                self.done(if matches!(v, Value::Text(_)) { Value::Text(cut) } else { Value::Bytes(cut) }, code, frame)?
            }
            0x5B1F => {
                for _ in 0..6 {
                    self.term(code, frame)?;
                }
                Value::Int(0)
            }
            0x5B20 => {
                code.path()?;
                self.place(code, frame)?;
                Value::Int(0)
            }
            0x5B21 | 0x5B22 => {
                self.number(code, frame)?;
                Value::Int(0)
            }
            0x5B23 => {
                self.place(code, frame)?;
                code.take(2)?;
                Value::Int(0)
            }
            0x5B24 | 0x5B26 | 0x5B27 | 0x5B2A => {
                self.place(code, frame)?;
                Value::Int(0)
            }
            0x5B25 => {
                self.place(code, frame)?;
                self.number(code, frame)?;
                Value::Int(0)
            }
            0x5B30 => Value::Int(2),
            0x5B31 => Value::None,
            0x5B32 => return Err(Trouble::Wrong),
            0x5B33 => Value::Int(u64::from(self.steps) * 10),
            op => return Err(Trouble::Unknown(op)),
        })
    }

    fn at_place(&mut self, place: &Place) -> Answer<Value> {
        Ok(match place {
            Place::Nothing => Value::None,
            Place::Local(c) | Place::Cell(c) => c.borrow().clone(),
            Place::Node(n) => match self.nodes[*n as usize].thing {
                Thing::Method { .. } => Value::Node(*n),
                _ => self.value(*n)?,
            },
            Place::Item(p, i) => Value::Item(p.clone(), *i),
            Place::Byte(b, i) => Value::Byte(b.clone(), *i),
        })
    }

    fn reference(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Option<Value>> {
        if code.peek().is_some_and(starts_name) {
            let p = code.path()?;
            return Ok(self.find(frame.scope, &p).map(Value::Node));
        }
        Ok(match self.place(code, frame)? {
            Place::Local(c) | Place::Cell(c) => Some(Value::Cell(c)),
            Place::Item(p, i) => Some(Value::Item(p, i)),
            Place::Byte(b, i) => Some(Value::Byte(b, i)),
            Place::Node(n) => Some(Value::Node(n)),
            Place::Nothing => None,
        })
    }

    fn by_name(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        let p = code.path()?;
        let n = self.find(frame.scope, &p).ok_or(Trouble::Missing)?;
        let count = match self.nodes[n as usize].thing {
            Thing::Method { args, .. } => args,
            Thing::Osi => 1,
            _ => return self.value(n),
        };
        let mut args = Vec::new();
        for _ in 0..count {
            args.push(self.term(code, frame)?);
        }
        self.call(n, args)
    }

    fn buffer(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        let mut body = code.package()?;
        let size = usize::try_from(self.number(&mut body, frame)?).map_err(|_| Trouble::Long)?;
        let size = size.max(body.0.len());
        if size > MOST_BYTES {
            return Err(Trouble::Long);
        }
        self.charge(size)?;
        let mut all = body.0.to_vec();
        all.resize(size, 0);
        Ok(Value::Bytes(shared(all)))
    }

    fn pack(&mut self, code: &mut Code<'a>, frame: &mut Frame, counted: bool) -> Answer<Value> {
        let mut body = code.package()?;
        let count = if counted { self.number(&mut body, frame)? } else { body.byte()?.into() };
        if count > MOST_ITEMS as u64 {
            return Err(Trouble::Long);
        }
        let mut items = Vec::new();
        while !body.0.is_empty() && (items.len() as u64) < count {
            self.step()?;
            items.push(if body.peek().is_some_and(starts_name) {
                let p = body.path()?;
                self.find(frame.scope, &p).map_or(Value::None, Value::Node)
            } else {
                let v = self.term(&mut body, frame)?;
                self.plain(v)?
            });
        }
        items.resize(count as usize, Value::None);
        Ok(Value::Pack(shared(items)))
    }

    fn join(&mut self, a: Value, b: Value, resources: bool) -> Answer<Value> {
        let (a, b) = (self.plain(a)?, self.plain(b)?);
        let (mut all, more) = (self.raw(&a)?, self.raw(&b)?);
        if all.len() + more.len() > MOST_BYTES {
            return Err(Trouble::Long);
        }
        self.charge(all.len() + more.len())?;
        if resources {
            let end = |v: &[u8]| if v.len() >= 2 && v[v.len() - 2] == 0x79 { v.len() - 2 } else { v.len() };
            all.truncate(end(&all));
            all.extend_from_slice(&more[..end(&more)]);
            all.extend_from_slice(&[0x79, 0]);
            return Ok(Value::Bytes(shared(all)));
        }
        if let Value::Text(_) = a {
            let more = match &b {
                Value::Int(i) => alloc::format!("{i:X}").into_bytes(),
                _ => more,
            };
            all.extend(more);
            return Ok(Value::Text(shared(all)));
        }
        all.extend(more);
        Ok(Value::Bytes(shared(all)))
    }

    fn matching(&mut self, code: &mut Code<'a>, frame: &mut Frame) -> Answer<Value> {
        let of = self.term(code, frame)?;
        let Value::Pack(of) = self.plain(of)? else { return Err(Trouble::Wrong) };
        let one = code.byte()?;
        let a = self.number(code, frame)?;
        let two = code.byte()?;
        let b = self.number(code, frame)?;
        let from = usize::try_from(self.number(code, frame)?).unwrap_or(usize::MAX);
        let fits = |how: u8, v: u64, than: u64| match how {
            0 => true,
            1 => v == than,
            2 => v <= than,
            3 => v < than,
            4 => v >= than,
            5 => v > than,
            _ => false,
        };
        let items = of.borrow().clone();
        for (i, v) in items.into_iter().enumerate().skip(from) {
            self.step()?;
            if let Value::Int(v) = self.plain(v)?
                && fits(one, v, a)
                && fits(two, v, b)
            {
                return Ok(Value::Int(i as u64));
            }
        }
        Ok(Value::Int(self.ones()))
    }
}
