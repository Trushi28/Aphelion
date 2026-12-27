use crate::channel::Channel;
use crate::error::{Error, Result};
use crate::handle::{Handle, Ready, Rights};
use crate::shared::{Shared, seen};
use crate::time;
use alloc::collections::VecDeque;
use alloc::string::String;
use alloc::vec::Vec;
use canvas::shell::{Order, Role};
use canvas::talk::{Ask, MOST_AREAS, Say, Seat, Shape, Tell};
use canvas::{Area, Areas, Canvas, Letters, Writer};
use core::time::Duration;

pub use canvas;

const PATIENCE: Duration = Duration::from_secs(20);
const PAUSE: Duration = Duration::from_millis(20);

#[derive(Debug)]
pub struct Panes {
    line: Handle,
    name: String,
}

impl Panes {
    pub(crate) fn new(line: Handle, name: &str) -> Panes {
        Panes { line, name: String::from(name) }
    }

    /// A line that somebody handed over, such as the one only the shell gets.
    pub fn from_line(line: Handle, name: &str) -> Panes {
        Panes::new(line, name)
    }

    pub fn share(&self) -> Result<Handle> {
        self.line.narrow(Rights::WRITE | Rights::DELEGATE)
    }

    pub fn open(&self, title: &str, w: u16, h: u16) -> Result<Pane> {
        self.open_as(None, title, w, h)
    }

    pub fn open_as(&self, role: Option<Role>, title: &str, w: u16, h: u16) -> Result<Pane> {
        let mut pane = Pane {
            line: Channel(self.share()?),
            ask: Ask { w, h, seat: [0; 16], name: self.name.clone(), title: String::from(title) },
            talk: None,
            letters: None,
            sheet: None,
            size: (0, 0),
            scale: 100,
            limits: None,
            shape: Shape::Arrow,
            role,
            times: 0,
            ours: true,
            turn: 0,
            left: Areas::new(),
            heard: VecDeque::new(),
        };
        pane.ask_again()?;
        Ok(pane)
    }
}

type Limits = ((u16, u16), (u16, u16));

pub struct Pane {
    line: Channel,
    ask: Ask,
    talk: Option<Channel>,
    letters: Option<&'static [u8]>,
    sheet: Option<Shared>,
    size: (i32, i32),
    scale: u16,
    limits: Option<Limits>,
    shape: Shape,
    role: Option<Role>,
    times: u32,
    ours: bool,
    turn: u32,
    left: Areas,
    heard: VecDeque<Tell>,
}

impl Pane {
    pub fn size(&self) -> (i32, i32) {
        self.size
    }

    pub fn area(&self) -> Area {
        Area::new(0, 0, self.size.0, self.size.1)
    }

    pub fn scale(&self) -> u16 {
        self.scale
    }

    pub fn by(&self, v: i32) -> i32 {
        (v * self.scale as i32 + 50) / 100
    }

    /// The letters every program shares; they come from Cornea.
    pub fn writer(&self) -> Option<Writer<'static>> {
        Letters::open(self.letters?).map(Writer::new)
    }

    /// Something to wait on together with other handles. It changes when Cornea starts again.
    pub fn handle(&self) -> Option<&Handle> {
        self.talk.as_ref().map(|t| &t.0)
    }

    fn say(&self, say: &Say, handles: Vec<Handle>) -> Result<()> {
        let talk = self.talk.as_ref().ok_or(Error::Closed)?;
        let bytes = say.write();
        if handles.is_empty() {
            loop {
                match talk.send(&bytes, Vec::new()) {
                    Err(Error::NotReady) => talk.0.wait(Ready::WRITABLE | Ready::HANGUP, None)?,
                    other => return other,
                };
            }
        }
        talk.0.wait(Ready::WRITABLE | Ready::HANGUP, None)?;
        talk.send(&bytes, handles)
    }

    /// Asks for the window, or for the same window again when Cornea fell and came back.
    fn ask_again(&mut self) -> Result<()> {
        self.talk = None;
        let end = time::since_start() + PATIENCE;
        while time::since_start() < end {
            match self.ask_once() {
                Err(Error::Closed) => time::sleep(PAUSE),
                other => return other,
            }
        }
        Err(Error::TimedOut)
    }

    fn ask_once(&mut self) -> Result<()> {
        let (talk, theirs) = Channel::pair()?;
        loop {
            self.line.0.wait(Ready::WRITABLE, None)?;
            let copy = theirs.0.narrow(Rights::READ | Rights::WRITE | Rights::DELEGATE)?;
            match self.line.send(&self.ask.write(), Vec::from([copy])) {
                Err(Error::NotReady) => continue,
                other => break other?,
            }
        }
        drop(theirs);
        let message = talk.receive()?;
        match Tell::read(&message.bytes) {
            Some(Tell::Open { w, h, scale, seat }) => {
                if let (None, Some(letters)) = (self.letters, message.handles.first()) {
                    self.letters = Some(seen(letters)?);
                }
                self.talk = Some(talk);
                self.ask.seat = seat;
                self.times += 1;
                if let Some(role) = self.role {
                    self.say(&Say::Order(Order::Role(role)), Vec::new())?;
                }
                self.take_size((w as i32, h as i32), scale)?;
                if let Some((least, most)) = self.limits {
                    self.say(&Say::Limits { least, most }, Vec::new())?;
                }
                self.say(&Say::Shape(self.shape), Vec::new())
            }
            Some(Tell::Ended(why)) => {
                self.heard.push_back(Tell::Ended(why));
                Err(Error::Cancelled)
            }
            _ => Err(Error::Invalid),
        }
    }

    fn take_size(&mut self, size: (i32, i32), scale: u16) -> Result<()> {
        if size.0 <= 0 || size.1 <= 0 {
            return Err(Error::Invalid);
        }
        let again = self.size == size && self.scale == scale && self.sheet.is_some();
        if !again {
            self.sheet = Some(Shared::new(size.0 as usize * size.1 as usize * 4)?);
            (self.size, self.scale) = (size, scale);
            self.heard.retain(|t| !matches!(t, Tell::Size { .. }));
            self.heard.push_back(Tell::Size { w: size.0 as u16, h: size.1 as u16, scale });
        }
        self.ours = true;
        let object = self.sheet.as_ref().ok_or(Error::Invalid)?.share()?;
        self.say(&Say::Sheet { w: size.0 as u16, h: size.1 as u16 }, Vec::from([object]))?;
        if again {
            self.left.clear();
            self.send_frame(&[Area::new(0, 0, size.0, size.1)])?;
        }
        Ok(())
    }

    fn send_frame(&mut self, areas: &[Area]) -> Result<()> {
        self.turn = self.turn.wrapping_add(1);
        let areas = if areas.len() > MOST_AREAS { Vec::from([self.area()]) } else { areas.to_vec() };
        self.say(&Say::Done { turn: self.turn, areas }, Vec::new())?;
        self.ours = false;
        Ok(())
    }

    fn hear(&mut self, limit: Option<Duration>) -> Result<bool> {
        let Some(talk) = &self.talk else { return Err(Error::Closed) };
        let message = match talk.try_receive() {
            Err(Error::NotReady) => {
                match talk.0.wait(Ready::READABLE | Ready::HANGUP, limit) {
                    Err(Error::TimedOut) => return Ok(false),
                    other => other?,
                };
                match talk.try_receive() {
                    Err(Error::NotReady) => return Ok(true),
                    other => other,
                }
            }
            other => other,
        };
        let told = match message {
            Ok(m) => Tell::read(&m.bytes),
            Err(Error::Closed) => {
                self.ask_again()?;
                self.heard.push_back(Tell::Missed);
                return Ok(true);
            }
            Err(e) => return Err(e),
        };
        match told {
            Some(Tell::Back { turn }) => self.ours |= turn == self.turn,
            Some(Tell::Seat(seat)) => self.ask.seat = seat,
            Some(Tell::Size { w, h, scale }) => match self.take_size((w as i32, h as i32), scale) {
                Err(Error::Closed) => self.ask_again()?,
                other => other?,
            },
            Some(other) => self.heard.push_back(other),
            None => {}
        }
        Ok(true)
    }

    /// The next thing that happened, or `None` when the time is up. A new size means that everything has to be drawn again.
    pub fn next(&mut self, limit: Option<Duration>) -> Result<Option<Tell>> {
        let end = limit.map(|l| time::since_start() + l);
        loop {
            if let Some(told) = self.heard.pop_front() {
                return Ok(Some(told));
            }
            let left = end.map(|e| e.saturating_sub(time::since_start()));
            if !self.hear(left)? {
                return Ok(None);
            }
        }
    }

    /// Whether something was heard already and is only to be taken. Ask before going to sleep on `handle`.
    pub fn has_news(&self) -> bool {
        !self.heard.is_empty()
    }

    pub fn try_next(&mut self) -> Result<Option<Tell>> {
        self.next(Some(Duration::ZERO))
    }

    /// Draws and hands the finished frame over; nobody sees it half done. Only `areas` need to be drawn.
    pub fn draw(&mut self, areas: &[Area], mut paint: impl FnMut(&mut Canvas<'_>)) -> Result<()> {
        while !self.ours {
            self.hear(None)?;
        }
        let (w, h) = self.size;
        let mut changed = core::mem::take(&mut self.left);
        areas.iter().for_each(|a| changed.add(a.common(self.area())));
        let Some(sheet) = &mut self.sheet else { return Err(Error::Closed) };
        let mut canvas = Canvas::new(sheet.pixels(), w, h);
        for &a in changed.list() {
            paint(&mut canvas.within(a));
        }
        match self.send_frame(changed.list()) {
            Err(Error::Closed) => self.ask_again(),
            other => other,
        }
    }

    pub fn draw_all(&mut self, paint: impl FnMut(&mut Canvas<'_>)) -> Result<()> {
        self.draw(&[self.area()], paint)
    }

    /// Asks for one `Tick` when it is time for the next frame of something that moves.
    pub fn soon(&mut self) -> Result<()> {
        self.quietly(Say::Soon)
    }

    pub fn set_title(&mut self, title: &str) -> Result<()> {
        self.ask.title = String::from(title);
        self.quietly(Say::Title(String::from(title)))
    }

    pub fn set_limits(&mut self, least: (u16, u16), most: (u16, u16)) -> Result<()> {
        self.limits = Some((least, most));
        self.quietly(Say::Limits { least, most })
    }

    pub fn set_shape(&mut self, shape: Shape) -> Result<()> {
        if shape == self.shape {
            return Ok(());
        }
        self.shape = shape;
        self.quietly(Say::Shape(shape))
    }

    /// Asks for another size from inside; a `Size` follows as it does from outside.
    pub fn set_size(&mut self, w: i32, h: i32) -> Result<()> {
        while !self.ours {
            self.hear(None)?;
        }
        if self.size == (w, h) {
            return Ok(());
        }
        match self.take_size((w, h), self.scale) {
            Err(Error::Closed) => self.ask_again(),
            other => other,
        }
    }

    /// How often this window was opened; it grows when Cornea fell and came back.
    pub fn times(&self) -> u32 {
        self.times
    }

    pub fn order(&mut self, order: Order) -> Result<()> {
        self.quietly(Say::Order(order))
    }

    pub fn seat(&self) -> Seat {
        self.ask.seat
    }

    fn quietly(&mut self, say: Say) -> Result<()> {
        match self.say(&say, Vec::new()) {
            Err(Error::Closed) => Ok(()),
            other => other,
        }
    }
}
