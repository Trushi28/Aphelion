use alloc::string::String;

pub const MOST: usize = 400;

/// One line of text that somebody types.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Line {
    pub text: String,
    pub at: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Go {
    Left,
    Right,
    Start,
    End,
}

impl Line {
    pub fn set(&mut self, text: &str) {
        self.text = text.into();
        self.at = self.text.len();
    }

    pub fn is_empty(&self) -> bool {
        self.text.trim().is_empty()
    }

    pub fn put(&mut self, c: char) -> bool {
        if c.is_control() || self.text.len() + c.len_utf8() > MOST {
            return false;
        }
        self.text.insert(self.at, c);
        self.at += c.len_utf8();
        true
    }

    fn before(&self) -> usize {
        self.text[..self.at].char_indices().next_back().map_or(0, |c| c.0)
    }

    pub fn back(&mut self) -> bool {
        let from = self.before();
        let gone = from < self.at;
        self.text.replace_range(from..self.at, "");
        self.at = from;
        gone
    }

    pub fn back_word(&mut self) -> bool {
        let head = self.text[..self.at].trim_end();
        let from = head.rfind(' ').map_or(0, |i| i + 1);
        let gone = from < self.at;
        self.text.replace_range(from..self.at, "");
        self.at = from;
        gone
    }

    pub fn delete(&mut self) -> bool {
        let Some(c) = self.text[self.at..].chars().next() else { return false };
        self.text.replace_range(self.at..self.at + c.len_utf8(), "");
        true
    }

    pub fn go(&mut self, to: Go) -> bool {
        let was = self.at;
        self.at = match to {
            Go::Left => self.before(),
            Go::Right => self.text[self.at..].chars().next().map_or(self.at, |c| self.at + c.len_utf8()),
            Go::Start => 0,
            Go::End => self.text.len(),
        };
        was != self.at
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn typing_and_taking_back() {
        let mut l = Line::default();
        "naïve wörds".chars().for_each(|c| assert!(l.put(c)));
        assert!(!l.put('\n') && l.at == l.text.len());
        assert!(l.back_word() && l.text == "naïve ");
        (0..3).for_each(|_| assert!(l.go(Go::Left)));
        assert!(l.delete() && l.back() && l.text == "nae " && l.at == 2);
        assert!(l.go(Go::Start) && !l.go(Go::Left) && !l.back() && !l.back_word());
        assert!(l.go(Go::End) && !l.delete());
        l.set(&"x".repeat(MOST));
        assert!(!l.put('y'));
    }
}
