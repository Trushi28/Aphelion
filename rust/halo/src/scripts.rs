use crate::html::Page;
use alloc::string::String;

const SCRIPTS: [(u32, u32, &str); 47] = [
    (0x0530, 0x058F, "Armenian"), (0x0590, 0x05FF, "Hebrew"), (0x0600, 0x06FF, "Arabic"), (0x0700, 0x074F, "Syriac"), (0x0750, 0x077F, "Arabic"), (0x0780, 0x07BF, "Thaana"), (0x07C0, 0x07FF, "N’Ko"), (0x08A0, 0x08FF, "Arabic"),
    (0x0900, 0x097F, "Devanagari"), (0x0980, 0x09FF, "Bengali"), (0x0A00, 0x0A7F, "Gurmukhi"), (0x0A80, 0x0AFF, "Gujarati"), (0x0B00, 0x0B7F, "Odia"), (0x0B80, 0x0BFF, "Tamil"), (0x0C00, 0x0C7F, "Telugu"), (0x0C80, 0x0CFF, "Kannada"),
    (0x0D00, 0x0D7F, "Malayalam"), (0x0D80, 0x0DFF, "Sinhala"), (0x0E00, 0x0E7F, "Thai"), (0x0E80, 0x0EFF, "Lao"), (0x0F00, 0x0FFF, "Tibetan"), (0x1000, 0x109F, "Burmese"), (0x10A0, 0x10FF, "Georgian"), (0x1100, 0x11FF, "Korean"),
    (0x1200, 0x139F, "Ethiopic"), (0x13A0, 0x13FF, "Cherokee"), (0x1400, 0x167F, "Inuktitut"), (0x1780, 0x17FF, "Khmer"), (0x1800, 0x18AF, "Mongolian"), (0x1B00, 0x1B7F, "Balinese"), (0x1C50, 0x1C7F, "Santali"), (0x1C90, 0x1CBF, "Georgian"),
    (0x2D00, 0x2D2F, "Georgian"), (0x2D30, 0x2D7F, "Tifinagh"), (0x2E80, 0x303F, "Chinese"), (0x3040, 0x30FF, "Japanese"), (0x3100, 0x312F, "Chinese"), (0x3130, 0x318F, "Korean"), (0x31F0, 0x31FF, "Japanese"), (0x3200, 0x9FFF, "Chinese"),
    (0xA000, 0xA4CF, "Yi"), (0xA980, 0xA9DF, "Javanese"), (0xABC0, 0xABFF, "Meitei"), (0xAC00, 0xD7FF, "Korean"), (0xF900, 0xFAFF, "Chinese"), (0xFB1D, 0xFB4F, "Hebrew"), (0xFB50, 0xFEFC, "Arabic"),
];

fn script(c: char) -> Option<&'static str> {
    let n = c as u32;
    if says_nothing(c) {
        return None;
    }
    SCRIPTS.iter().find(|s| (s.0..=s.1).contains(&n)).map(|s| s.2).or((0x20000..0x32000).contains(&n).then_some("Chinese"))
}

/// Signs that only change the one before them, and little pictures.
fn says_nothing(c: char) -> bool {
    matches!(c as u32, 0x200B..=0x200F | 0x202A..=0x202E | 0x2060..=0x206F | 0xFE00..=0xFE0F | 0xFEFF | 0x2190..=0x2BFF | 0xE000..=0xF8FF | 0x1F000..=0x1FAFF | 0xE0000..=0xE0FFF)
}

/// Gives letters that nobody drew the name of their script, so that the rest still reads well.
pub fn readable(text: &str, knows: &dyn Fn(char) -> bool) -> String {
    let plain = |c: char| c.is_whitespace() || knows(c) && !matches!(c as u32, 0x200B..=0x200F | 0xFE00..=0xFE0F);
    if text.chars().all(plain) {
        return text.into();
    }
    let mut out = String::with_capacity(text.len());
    let mut rest = text;
    while let Some(c) = rest.chars().next() {
        let Some(mut name) = (!plain(c)).then(|| script(c)).flatten() else {
            if plain(c) {
                out.push(c);
            } else if !says_nothing(c) {
                out.push('\u{FFFD}');
            }
            rest = &rest[c.len_utf8()..];
            continue;
        };
        let mut end = 0;
        for (i, c) in rest.char_indices() {
            match script(c).filter(|_| !plain(c)) {
                Some("Japanese") if name == "Chinese" => name = "Japanese",
                Some(n) if n == name || name == "Japanese" && n == "Chinese" => {}
                Some(_) => break,
                None if c == ' ' || says_nothing(c) || "-·।،".contains(c) => continue,
                None => break,
            }
            end = i + c.len_utf8();
        }
        out.push('‹');
        out.push_str(name);
        out.push('›');
        rest = &rest[end..];
    }
    out
}

impl Page {
    pub fn make_readable(&mut self, knows: &dyn Fn(char) -> bool) {
        for r in self.blocks.iter_mut().flat_map(|b| &mut b.runs) {
            r.text = readable(&r.text, knows);
        }
        self.blocks.iter_mut().for_each(|b| b.runs.retain(|r| !r.text.is_empty()));
        self.title = readable(&self.title, knows);
        for f in &mut self.fields {
            f.hint = readable(&f.hint, knows);
            if let crate::form::Sort::Choice(all) = &mut f.sort {
                all.iter_mut().for_each(|c| c.0 = readable(&c.0, knows));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn letters_nobody_drew_get_a_name() {
        let knows = |c: char| (c as u32) < 0x530 || "‹›’“”–".contains(c);
        let told = |t: &str| readable(t, &knows);
        assert_eq!(told("plain text"), "plain text");
        assert_eq!(told("हिन्दी"), "‹Devanagari›");
        assert_eq!(told("English, हिन्दी विकिपीडिया and தமிழ்"), "English, ‹Devanagari› and ‹Tamil›");
        assert_eq!(told("(中文) 日本のこと, 한국어"), "(‹Chinese›) ‹Japanese›, ‹Korean›");
        assert_eq!(told("العربية 2 a"), "‹Arabic› 2 a");
        assert_eq!(told("🎉 Thank you! 🎉\u{FE0F}"), " Thank you! ");
        assert_eq!(told("a\u{200B}b"), "ab");
        assert_eq!(told("a\u{16A0}"), "a\u{FFFD}");
    }
}
