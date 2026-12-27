use alloc::collections::{BTreeMap, VecDeque};
use alloc::string::String;
use alloc::sync::Arc;
use alloc::vec::Vec;
use aphelion::io::Stream;
use aphelion::sync::{Mutex, Signal};
use aphelion::thread;
use picture::Picture;

const MOST_KEPT: usize = 160;

/// One picture in one size: which thing, when it last changed, and how large.
pub type Key = ((u64, u64), u64, (i32, i32));
type Answer = Result<Arc<Picture>, String>;

struct Shared {
    jobs: Mutex<VecDeque<(Key, Vec<u8>)>>,
    more: Signal,
    done: Mutex<Vec<(Key, Answer)>>,
    bell: Stream,
}

/// Pictures are unpacked apart from the window, so that it never waits for them.
pub struct Pics {
    shared: Arc<Shared>,
    pub ear: Stream,
    kept: BTreeMap<Key, Option<Answer>>,
    order: VecDeque<Key>,
    going: usize,
}

fn work(s: &Shared) {
    loop {
        let mut jobs = s.jobs.lock();
        let (key, bytes) = loop {
            match jobs.pop_front() {
                Some(j) => break j,
                None => jobs = s.more.wait(jobs, None).0,
            }
        };
        drop(jobs);
        let answer = picture::read(&bytes).map(|p| Arc::new(p.fitted(key.2.0.max(1) as usize, key.2.1.max(1) as usize))).map_err(String::from);
        drop(bytes);
        s.done.lock().push((key, answer));
        let _ = s.bell.try_write(b".");
    }
}

impl Pics {
    pub fn new() -> aphelion::Result<Pics> {
        let (ear, bell) = aphelion::io::pipe(256)?;
        let shared = Arc::new(Shared { jobs: Mutex::new(VecDeque::new()), more: Signal::new(), done: Mutex::new(Vec::new()), bell });
        let theirs = shared.clone();
        thread::spawn(move || work(&theirs)).map(drop)?;
        Ok(Pics { shared, ear, kept: BTreeMap::new(), order: VecDeque::new(), going: 0 })
    }

    /// The picture, or why there is none. When it was never asked for, `read` brings its bytes; only two are on their way at once.
    pub fn look(&mut self, key: Key, read: impl FnOnce() -> Option<Vec<u8>>) -> Option<Answer> {
        if let Some(have) = self.kept.get(&key) {
            return have.clone();
        }
        if self.going >= 2 {
            return None;
        }
        self.order.push_back(key);
        if self.order.len() > MOST_KEPT {
            if let Some(old) = self.order.pop_front() {
                self.kept.remove(&old);
            }
        }
        let Some(bytes) = read() else {
            let bad = Some(Err(String::from("it cannot be read")));
            self.kept.insert(key, bad.clone());
            return bad;
        };
        self.kept.insert(key, None);
        self.going += 1;
        self.shared.jobs.lock().push_back((key, bytes));
        self.shared.more.one();
        None
    }

    pub fn arrived(&mut self) -> bool {
        let mut bells = [0u8; 64];
        while let Ok(1..) = self.ear.try_read(&mut bells) {}
        let done = core::mem::take(&mut *self.shared.done.lock());
        let any = !done.is_empty();
        for (key, answer) in done {
            self.going -= 1;
            if self.order.contains(&key) {
                self.kept.insert(key, Some(answer));
            }
        }
        any
    }
}
