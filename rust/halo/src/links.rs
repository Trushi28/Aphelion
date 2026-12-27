use alloc::string::String;
use alloc::vec::Vec;
use comet::http::unescape;

fn part<'a>(to: &'a str, name: &str) -> Option<&'a str> {
    to.split_once('?')?.1.split('#').next()?.split('&').find_map(|p| p.split_once('=').filter(|p| p.0 == name).map(|p| p.1))
}

fn six_bits(text: &str) -> Option<Vec<u8>> {
    let (mut out, mut held, mut bits) = (Vec::new(), 0u32, 0);
    for b in text.trim_end_matches('=').bytes() {
        let v = match b {
            b'A'..=b'Z' => b - b'A',
            b'a'..=b'z' => b - b'a' + 26,
            b'0'..=b'9' => b - b'0' + 52,
            b'-' | b'+' => 62,
            b'_' | b'/' => 63,
            _ => return None,
        };
        held = held << 6 | v as u32;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((held >> bits) as u8);
        }
    }
    Some(out)
}

/// Search engines put a stop of their own in front of what they found, to count who goes where. This goes straight on.
pub fn straight(to: &str) -> Option<String> {
    let rest = to.trim_start_matches("https:").trim_start_matches("http:").strip_prefix("//")?;
    let (host, path) = rest.split_at(rest.find(['/', '?']).unwrap_or(rest.len()));
    let host = host.strip_prefix("www.").unwrap_or(host);
    let found = match host {
        "bing.com" if path.starts_with("/ck/a?") => String::from_utf8(six_bits(part(path, "u")?.strip_prefix("a1")?)?).ok()?,
        "duckduckgo.com" if path.starts_with("/l/?") => unescape(part(path, "uddg")?),
        "google.com" if path.starts_with("/url?") => unescape(part(path, "q").or(part(path, "url"))?),
        _ => return None,
    };
    let good = (found.starts_with("https://") || found.starts_with("http://")) && !found.contains(|c: char| c.is_control() || c == ' ');
    good.then_some(found)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn counted_links_go_straight_on() {
        let on = |t: &str| straight(t).unwrap_or_default();
        assert_eq!(on("https://www.bing.com/ck/a?!&&p=9f&ptn=3&u=a1aHR0cHM6Ly9leGFtcGxlLm9yZy9hP2I9Yw&ntb=1"), "https://example.org/a?b=c");
        assert_eq!(on("//duckduckgo.com/l/?uddg=https%3A%2F%2Fexample.org%2Fx%2Dy&rut=1"), "https://example.org/x-y");
        assert_eq!(on("https://www.google.com/url?q=http://a.org/&sa=U"), "http://a.org/");
        for t in ["https://example.org/ck/a?u=a1aHR0", "https://www.bing.com/ck/a?u=a1!!", "https://www.bing.com/ck/a?u=a1amF2YQ", "https://bing.com/", "//duckduckgo.com/l/?uddg=javascript%3Ax", "/l/?uddg=x", "", "https:", "https://bing.com/ck/a?"] {
            assert_eq!(straight(t), None, "{t}");
        }
    }
}
