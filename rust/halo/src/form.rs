use crate::html::Page;
use alloc::string::String;
use alloc::vec::Vec;
use comet::http::escape;

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Form {
    /// Where its answers go; empty means the page itself.
    pub to: String,
    pub posts: bool,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Sort {
    Text,
    Secret,
    Hidden,
    Button,
    Tick,
    Pick,
    /// What it says and what it sends.
    Choice(Vec<(String, String)>),
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Field {
    pub form: u16,
    pub sort: Sort,
    pub name: String,
    pub value: String,
    /// What it is for, or what a button says.
    pub hint: String,
    pub on: bool,
}

impl Field {
    pub fn is_typed(&self) -> bool {
        matches!(self.sort, Sort::Text | Sort::Secret)
    }

    pub fn is_seen(&self) -> bool {
        self.sort != Sort::Hidden
    }

    /// What stands on it.
    pub fn shown(&self) -> String {
        match &self.sort {
            Sort::Secret if !self.value.is_empty() => "•".repeat(self.value.chars().count()),
            Sort::Text | Sort::Secret if self.value.is_empty() => self.hint.clone(),
            Sort::Text | Sort::Secret => self.value.clone(),
            Sort::Choice(all) => all.iter().find(|c| c.1 == self.value).or(all.first()).map_or(String::new(), |c| c.0.clone()),
            _ => self.hint.clone(),
        }
    }
}

/// What goes out when a form is sent.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Sent {
    pub to: String,
    pub body: Option<String>,
    pub secret: bool,
}

fn coded(text: &str) -> String {
    escape(text).replace("%20", "+")
}

impl Page {
    /// Sends a form, as if the button `by` was pressed.
    pub fn send(&self, form: u16, by: Option<usize>) -> Option<Sent> {
        let f = self.forms.get(form as usize)?;
        let mut pairs = Vec::new();
        for (i, a) in self.fields.iter().enumerate().filter(|a| a.1.form == form && !a.1.name.is_empty()) {
            let goes = match a.sort {
                Sort::Button => by == Some(i),
                Sort::Tick | Sort::Pick => a.on,
                _ => true,
            };
            if goes {
                pairs.push(alloc::format!("{}={}", coded(&a.name), coded(&a.value)));
            }
        }
        let all = pairs.join("&");
        let secret = self.fields.iter().any(|a| a.form == form && a.sort == Sort::Secret && !a.value.is_empty());
        let to = f.to.split('#').next().unwrap_or("");
        Some(if f.posts {
            Sent { to: to.into(), body: Some(all), secret }
        } else {
            Sent { to: alloc::format!("{}?{all}", to.split('?').next().unwrap_or("")), body: None, secret }
        })
    }

    /// Presses a tick or one of several picks.
    pub fn press(&mut self, at: usize) {
        let Some(f) = self.fields.get(at).cloned() else { return };
        match f.sort {
            Sort::Tick => self.fields[at].on = !f.on,
            Sort::Pick => {
                for a in self.fields.iter_mut().filter(|a| a.form == f.form && a.sort == Sort::Pick && a.name == f.name) {
                    a.on = false;
                }
                self.fields[at].on = true;
            }
            _ => {}
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::html::read;

    #[test]
    fn a_form_says_what_it_sends() {
        let mut p = read("<form action='/find?old=1#x'><input type=hidden name=in value='a b'><input name=q placeholder='Search here'><input type=checkbox name=t value=1 checked><input type=radio name=r value=x checked><input type=radio name=r value=y><select name=l><option value=en>English<option value=de selected>Deutsch</select><button name=go value=1><b>Go</b></button><button type=button>nothing</button></form>");
        assert_eq!(p.fields.len(), 7);
        assert_eq!(p.fields.iter().filter(|f| f.is_seen()).map(Field::shown).collect::<Vec<_>>(), ["Search here", "", "", "", "Deutsch", "Go"]);
        p.fields[1].value = "sun & moon ₹".into();
        assert_eq!(p.send(0, None).unwrap(), Sent { to: "/find?in=a+b&q=sun+%26+moon+%E2%82%B9&t=1&r=x&l=de".into(), body: None, secret: false });
        p.press(2);
        p.press(4);
        assert_eq!(p.send(0, Some(6)).unwrap().to, "/find?in=a+b&q=sun+%26+moon+%E2%82%B9&r=y&l=de&go=1");
        assert_eq!(p.send(1, None), None);
    }

    #[test]
    fn a_form_may_post_and_knows_its_secrets() {
        let mut p = read("<form method=POST action=/in><input name=who><input type=password name=word></form>");
        assert_eq!(p.send(0, None).unwrap(), Sent { to: "/in".into(), body: Some("who=&word=".into()), secret: false });
        p.fields[1].value = "abc".into();
        assert!(p.send(0, None).unwrap().secret);
        assert_eq!(p.fields[1].shown(), "•••");
    }
}
