use alloc::format;
use alloc::string::{String, ToString};
use alloc::vec::Vec;
use core::fmt;
use rustls::pki_types::UnixTime;
use rustls::{CertificateError, Error};

const MONTHS: [&str; 12] = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"];
const MOST_NAMES: usize = 2;
const MOST_LETTERS: usize = 60;

/// A day of the calendar, from seconds since 1970.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Day(pub u64);

impl fmt::Display for Day {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let days = self.0 / 86400 + 719_468;
        let era = days / 146_097;
        let of_era = days % 146_097;
        let year_of_era = (of_era - of_era / 1460 + of_era / 36_524 - of_era / 146_096) / 365;
        let of_year = of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
        let shifted = (5 * of_year + 2) / 153;
        let day = of_year - (153 * shifted + 2) / 5 + 1;
        let month = (shifted + 2) % 12;
        write!(f, "{day} {} {}", MONTHS[month as usize], year_of_era + era * 400 + u64::from(month < 2))
    }
}

fn day(t: &UnixTime) -> Day {
    Day(t.as_secs())
}

fn names(presented: &[String]) -> String {
    let clean = |n: &String| -> String {
        let inner = n.split_once("(\"").and_then(|(_, rest)| rest.strip_suffix("\")")).unwrap_or(n);
        inner.chars().map(|c| if c.is_ascii_graphic() { c } else { '?' }).take(MOST_LETTERS).collect()
    };
    let some: Vec<String> = presented.iter().take(MOST_NAMES).map(clean).collect();
    if some.is_empty() { "somebody without a name".into() } else { some.join(" or ") }
}

/// What went wrong with whoever answers at `host`, in words for somebody who does not know what a certificate is.
pub fn why(host: &str, e: &Error) -> String {
    let proof = |what: &str| format!("{host} cannot prove who it is: {what}");
    match e {
        Error::InvalidCertificate(c) => match c {
            CertificateError::ExpiredContext { not_after, .. } => proof(&format!("its proof ran out on {}", day(not_after))),
            CertificateError::NotValidYetContext { time, not_before } => proof(&format!("its proof only counts from {}, and this computer thinks it is {}", day(not_before), day(time))),
            CertificateError::NotValidForNameContext { presented, .. } => proof(&format!("its proof is for {}", names(presented))),
            CertificateError::Expired => proof("its proof ran out"),
            CertificateError::NotValidYet => proof("its proof does not count yet"),
            CertificateError::NotValidForName => proof("its proof is for somebody else"),
            CertificateError::UnknownIssuer => proof("nobody this computer trusts vouches for it"),
            CertificateError::Revoked => proof("its proof was taken back"),
            CertificateError::BadSignature => proof("its proof is forged"),
            _ => proof("its proof makes no sense"),
        },
        Error::NoCertificatesPresented => proof("it shows no proof at all"),
        Error::FailedToGetCurrentTime => "this computer does not know what day it is, so it cannot check who is who".to_string(),
        Error::FailedToGetRandomBytes => "this processor cannot make numbers that nobody can guess, and secret talk needs them".to_string(),
        Error::AlertReceived(_) | Error::PeerIncompatible(_) => format!("{host} and this computer know no secret language in common"),
        Error::DecryptError => format!("somebody on the way to {host} changed what was said"),
        _ => format!("{host} answers, but not in a way that makes sense"),
    }
}
