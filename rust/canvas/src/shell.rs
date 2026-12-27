use crate::talk::{In, MOST_NAME, MOST_TITLE, Out, plain};
use alloc::string::String;
use alloc::vec::Vec;

pub const MOST_SPACES: u8 = 4;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Role {
    Home = 0,
    Strip = 1,
    Note = 2,
    Card = 3,
    /// Opens over the end of the strip.
    Panel = 4,
}

const ROLES: [Role; 5] = [Role::Home, Role::Strip, Role::Note, Role::Card, Role::Panel];

pub const SKIES: [&str; 5] = ["Dusk", "Aurora", "Dawn", "Deep", "Quiet"];
pub const SPEEDS: u8 = 9;

/// How somebody likes the screen and the pointer.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Taste {
    /// In percent; 0 is what suits the screen.
    pub scale: u16,
    pub sky: u8,
    /// Of the pointer, from 1 to `SPEEDS`; the middle is ordinary.
    pub speed: u8,
    /// Whether the wheel moves the page instead of the view.
    pub turned: bool,
}

impl Default for Taste {
    fn default() -> Taste {
        Taste { scale: 0, sky: 0, speed: 5, turned: false }
    }
}

/// What the shell may ask for, and nobody else.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Order {
    Role(Role),
    Bring(u32),
    Close(u32),
    Hide(u32),
    Fill { id: u32, how: u8 },
    Space(u8),
    Send { id: u32, space: u8 },
    Overview,
    Taste(Taste),
}

pub const IN_FRONT: u8 = 1;
pub const HIDDEN: u8 = 2;

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum News {
    Window { id: u32, state: u8, space: u8, name: String, title: String },
    Gone(u32),
    Space(u8),
    Star,
}

impl Order {
    pub fn write(&self) -> Vec<u8> {
        let one = |tag: u8, id: u32| Out::new(tag).bytes(&id.to_le_bytes());
        match *self {
            Order::Role(r) => Out::new(b'R').byte(r as u8).0,
            Order::Bring(id) => one(b'B', id).0,
            Order::Close(id) => one(b'C', id).0,
            Order::Hide(id) => one(b'H', id).0,
            Order::Fill { id, how } => one(b'F', id).byte(how).0,
            Order::Space(n) => Out::new(b'N').byte(n).0,
            Order::Send { id, space } => one(b'M', id).byte(space).0,
            Order::Overview => Out::new(b'O').0,
            Order::Taste(t) => Out::new(b'Y').bytes(&t.scale.to_le_bytes()).bytes(&[t.sky, t.speed, t.turned as u8]).0,
        }
    }

    pub fn read(b: &[u8]) -> Option<Order> {
        let mut r = In(b);
        let space = |n: u8| (n < MOST_SPACES).then_some(n);
        let order = match r.byte()? {
            b'R' => Order::Role(*ROLES.get(r.byte()? as usize)?),
            b'B' => Order::Bring(r.word()?),
            b'C' => Order::Close(r.word()?),
            b'H' => Order::Hide(r.word()?),
            b'F' => Order::Fill { id: r.word()?, how: r.byte().filter(|&h| h < 4)? },
            b'N' => Order::Space(space(r.byte()?)?),
            b'M' => Order::Send { id: r.word()?, space: space(r.byte()?)? },
            b'O' => Order::Overview,
            b'Y' => {
                let scale = u16::from_le_bytes([r.byte()?, r.byte()?]);
                let (sky, speed, turned) = (r.byte()?, r.byte()?, r.byte()?);
                if scale != 0 && !(100..=250).contains(&scale) || sky as usize >= SKIES.len() || !(1..=SPEEDS).contains(&speed) || turned > 1 {
                    return None;
                }
                Order::Taste(Taste { scale, sky, speed, turned: turned == 1 })
            }
            _ => return None,
        };
        r.end(order)
    }
}

impl News {
    pub fn write(&self) -> Vec<u8> {
        match self {
            News::Window { id, state, space, name, title } => {
                let name = plain(name, MOST_NAME);
                Out::new(b'w').bytes(&id.to_le_bytes()).bytes(&[*state, *space, name.len() as u8]).bytes(name.as_bytes()).bytes(plain(title, MOST_TITLE).as_bytes()).0
            }
            News::Gone(id) => Out::new(b'g').bytes(&id.to_le_bytes()).0,
            News::Space(n) => Out::new(b'n').byte(*n).0,
            News::Star => Out::new(b'h').0,
        }
    }

    pub fn read(b: &[u8]) -> Option<News> {
        let mut r = In(b);
        let news = match r.byte()? {
            b'w' => {
                let (id, state, space, long) = (r.word()?, r.byte()?, r.byte()?, r.byte()? as usize);
                let name = In(r.take(long)?).text(MOST_NAME)?;
                return Some(News::Window { id, state, space, name, title: r.text(MOST_TITLE)? });
            }
            b'g' => News::Gone(r.word()?),
            b'n' => News::Space(r.byte()?),
            b'h' => News::Star,
            _ => return None,
        };
        r.end(news)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::talk::{Say, Tell};

    #[test]
    fn orders_and_news_survive_the_way() {
        for o in [Order::Role(Role::Card), Order::Bring(7), Order::Close(8), Order::Hide(9), Order::Fill { id: 1, how: 3 }, Order::Space(3), Order::Send { id: 70000, space: 1 }, Order::Overview, Order::Role(Role::Panel), Order::Taste(Taste { scale: 150, sky: 4, speed: 9, turned: true }), Order::Taste(Taste::default())] {
            assert_eq!(Order::read(&o.write()), Some(o));
            assert_eq!(Say::read(&Say::Order(o).write()), Some(Say::Order(o)));
        }
        let w = News::Window { id: 5, state: IN_FRONT, space: 2, name: String::from("swatch"), title: String::from("Ä b") };
        for n in [w, News::Gone(4), News::Space(1), News::Star] {
            assert_eq!(News::read(&n.write()), Some(n.clone()));
            assert_eq!(Tell::read(&Tell::News(n.clone()).write()), Some(Tell::News(n)));
        }
    }

    #[test]
    fn nonsense_is_no_order() {
        for b in [&b"R\x05"[..], b"Y\0\0\x05\x05\0", b"Y\0\0\0\0\0", b"Y\0\0\0\x0A\0", b"Y\0\0\0\x05\x02", b"Y\x01\0\0\x05\0", b"Y\0\0\0\x05", b"R", b"N\x04", b"B\0\0\0", b"B\0\0\0\0\0", b"F\0\0\0\0\x04", b"M\0\0\0\0\x09", b"OO", b""] {
            assert_eq!(Order::read(b), None);
        }
        assert_eq!(News::read(b"w\0\0\0\0\0\0\x09abc"), None);
        assert_eq!(News::read(b"w\0\0\0\0\0\0\x01\xFFabc"), None);
    }
}
