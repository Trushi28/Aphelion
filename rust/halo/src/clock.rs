use alloc::format;
use alloc::string::String;

const DAYS: [&str; 7] = ["Thursday", "Friday", "Saturday", "Sunday", "Monday", "Tuesday", "Wednesday"];
const MONTHS: [&str; 12] = ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"];

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Clock {
    pub year: i64,
    pub month: u32,
    pub day: u32,
    pub weekday: u32,
    pub hour: u32,
    pub minute: u32,
}

/// Where the Desk keeps how many minutes the clocks here are ahead of the clock of the world.
pub const ZONE: &str = ".desk/zone";

pub fn zone(text: &str) -> i64 {
    text.trim().parse::<i64>().ok().filter(|m| m.abs() <= 14 * 60).unwrap_or(0)
}

impl Clock {
    pub fn here(seconds: u64, zone: i64) -> Clock {
        Clock::at(seconds.saturating_add_signed(zone * 60))
    }

    pub fn at(seconds: u64) -> Clock {
        let days = (seconds / 86400) as i64;
        let z = days + 719_468;
        let era = z.div_euclid(146_097);
        let of_era = z.rem_euclid(146_097);
        let year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146_096) / 365;
        let of_year = of_era - (365 * year + year / 4 - year / 100);
        let m = (5 * of_year + 2) / 153;
        let month = if m < 10 { m + 3 } else { m - 9 } as u32;
        Clock {
            year: year + era * 400 + (month <= 2) as i64,
            month,
            day: (of_year - (153 * m + 2) / 5 + 1) as u32,
            weekday: (days % 7) as u32,
            hour: (seconds / 3600 % 24) as u32,
            minute: (seconds / 60 % 60) as u32,
        }
    }

    pub fn time(&self) -> String {
        format!("{}:{:02}", self.hour, self.minute)
    }

    pub fn month_and_year(&self) -> String {
        format!("{} {}", MONTHS[(self.month as usize - 1) % 12], self.year)
    }

    /// On which day of the week the month begins, counted from Monday, and how many days it has.
    pub fn month_shape(&self) -> (u32, u32) {
        let leap = self.year % 4 == 0 && (self.year % 100 != 0 || self.year % 400 == 0);
        let days = match self.month {
            2 => 28 + leap as u32,
            4 | 6 | 9 | 11 => 30,
            _ => 31,
        };
        ((self.weekday + 3 + 36 - self.day) % 7, days)
    }

    pub fn date(&self) -> String {
        format!("{}, {} {} {}", DAYS[self.weekday as usize % 7], self.day, MONTHS[(self.month as usize - 1) % 12], self.year)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_clock_here_is_ahead_or_behind() {
        assert_eq!([zone("+330\n"), zone("-600"), zone("0"), zone(""), zone("x"), zone("99999")], [330, -600, 0, 0, 0, 0]);
        let c = Clock::here(1_798_293_780, 330);
        assert_eq!((c.date().as_str(), c.time().as_str()), ("Saturday, 26 December 2026", "19:33"));
        assert_eq!(Clock::here(1_798_293_780, -15 * 60).time(), "23:03");
        assert_eq!(Clock::here(0, -60).time(), "0:00");
    }

    #[test]
    fn months_begin_on_the_right_day() {
        let shape = |at| Clock::at(at).month_shape();
        assert_eq!([shape(1_798_293_780), shape(951_782_400), shape(4_107_542_399), shape(0)], [(1, 31), (1, 29), (0, 28), (3, 31)]);
        for day in 0..31u64 {
            assert_eq!(shape(1_798_293_780 - 25 * 86400 + day * 86400), (1, 31), "{day}");
        }
    }

    #[test]
    fn known_days() {
        for (at, date, time) in [(0, "Thursday, 1 January 1970", "0:00"), (951_782_400, "Tuesday, 29 February 2000", "0:00"), (1_798_293_780, "Saturday, 26 December 2026", "14:03"), (4_107_542_399, "Sunday, 28 February 2100", "23:59")] {
            assert_eq!((Clock::at(at).date().as_str(), Clock::at(at).time().as_str()), (date, time));
        }
    }
}
