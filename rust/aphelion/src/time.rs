use crate::error::{Error, Result, check};
use crate::raw::sys;
use crate::sync::wait_while;
use core::sync::atomic::AtomicU32;
use core::time::Duration;

#[repr(C)]
#[derive(Default)]
struct Record {
    uptime_ms: u64,
    wall_ms: u64,
    tsc_khz: u64,
    flags: u64,
}

pub fn since_start() -> Duration {
    Duration::from_nanos(sys!(CLOCK_NS).max(0) as u64)
}

pub fn wall() -> Result<Duration> {
    let mut record = Record::default();
    check(sys!(CLOCK, &raw mut record))?;
    if record.flags & 1 == 0 { Err(Error::NotReady) } else { Ok(Duration::from_millis(record.wall_ms)) }
}

pub fn sleep(time: Duration) {
    let end = since_start().saturating_add(time);
    let word = AtomicU32::new(0);
    while let Some(left) = end.checked_sub(since_start()).filter(|left| !left.is_zero()) {
        wait_while(&word, 0, Some(left));
    }
}
