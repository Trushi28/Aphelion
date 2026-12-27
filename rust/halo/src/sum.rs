use alloc::format;
use alloc::string::{String, ToString};

struct Sum<'a> {
    rest: &'a str,
    deep: u32,
    did: bool,
}

const DEEPEST: u32 = 40;

impl Sum<'_> {
    fn next(&mut self) -> Option<char> {
        self.rest = self.rest.trim_start();
        self.rest.chars().next()
    }

    fn take(&mut self, any: &str) -> Option<char> {
        let c = self.next().filter(|c| any.contains(*c))?;
        self.rest = &self.rest[c.len_utf8()..];
        Some(c)
    }

    fn all(&mut self) -> Option<f64> {
        let mut v = self.product()?;
        while let Some(op) = self.take("+-−") {
            let w = self.product()?;
            v = if op == '+' { v + w } else { v - w };
            self.did = true;
        }
        Some(v)
    }

    fn product(&mut self) -> Option<f64> {
        let mut v = self.one()?;
        while let Some(op) = self.take("*x×/÷") {
            let w = self.one()?;
            v = if "*x×".contains(op) { v * w } else { v / w };
            self.did = true;
        }
        Some(v)
    }

    fn one(&mut self) -> Option<f64> {
        self.deep += 1;
        if self.deep > DEEPEST {
            return None;
        }
        let v = if self.take("-−").is_some() {
            -self.one()?
        } else if self.take("(").is_some() {
            let v = self.all()?;
            self.take(")")?;
            v
        } else {
            self.next();
            let end = self.rest.find(|c: char| !c.is_ascii_digit() && c != '.').unwrap_or(self.rest.len());
            let (n, rest) = self.rest.split_at(end);
            self.rest = rest;
            n.parse().ok()?
        };
        self.deep -= 1;
        Some(if self.take("%").is_some() { self.did = true; v / 100.0 } else { v })
    }
}

/// What a small sum comes to, or `None` when the text is no sum.
pub fn reckon(text: &str) -> Option<String> {
    let mut s = Sum { rest: text.trim().trim_end_matches('=').trim_end(), deep: 0, did: false };
    let v = s.all().filter(|_| s.rest.trim().is_empty() && s.did)?;
    if !v.is_finite() {
        return Some("nothing sensible".into());
    }
    let whole = v as i64;
    if whole as f64 == v && whole.unsigned_abs() < 1 << 53 {
        return Some(whole.to_string());
    }
    let text = format!("{v:.6}");
    Some(text.trim_end_matches('0').trim_end_matches('.').into())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn small_sums() {
        for (text, is) in [("12*7", "84"), ("2 + 3 × 4", "14"), ("(2+3)*4 =", "20"), ("10/4", "2.5"), ("1/3", "0.333333"), ("-3 - -5", "2"), ("20% * 50", "10"), ("1/0", "nothing sensible")] {
            assert_eq!(reckon(text).as_deref(), Some(is), "{text}");
        }
        for text in ["", "12", "nethack", "3 +", "1.2.3+1", "(1+2", "example.org", &"(".repeat(500), "-5"] {
            assert_eq!(reckon(text), None, "{text}");
        }
    }
}
