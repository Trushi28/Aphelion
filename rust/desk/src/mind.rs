use crate::outside::with;
use alloc::string::String;
use alloc::vec;
use alloc::vec::Vec;
use aphelion::file::Folder;
use core::ffi::{CStr, c_char};
use core::ptr::null;

const NONE: u32 = u32::MAX;

#[repr(C)]
struct RawState {
    look: u8,
    place: u8,
    inside: u8,
    live: u8,
    page_open: u8,
    page_editing: u8,
    page_fixed: u8,
    waiting: u8,
    leave: u8,
    message_bad: u8,
    warns: u8,
    ready: u8,
    undo: u8,
    redo: u8,
    order: u8,
    loose: u8,
    count: u32,
    items: u32,
    shown: u32,
    groups: u32,
    moments: u32,
    things: u32,
    cursor: u32,
    line_len: u32,
    line_at: u32,
    sorts: u32,
    cut_short: u32,
    one_group: u32,
    zone: i32,
    row_top: u32,
    in_groups: u64,
    moment: u64,
    moment_time: u64,
    line: *const c_char,
    ghost: *const c_char,
    message: *const c_char,
    says: *const c_char,
    title: *const c_char,
    learning: *const c_char,
    needle: *const c_char,
}

#[repr(C)]
struct RawItem {
    name: *const c_char,
    star: u64,
    scope: u64,
    size: u64,
    time: u64,
    groups: u64,
    thing: u32,
    sort: u8,
    marked: bool,
    app: bool,
    loose: bool,
}

#[repr(C)]
struct RawGroup {
    name: *const c_char,
    things: u32,
    color: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct When {
    pub id: u64,
    pub time: u64,
    pub kept: u32,
}

#[repr(C)]
struct RawPage {
    title: *const c_char,
    text: *const u8,
    size: u64,
    at: u64,
    top: u64,
}

unsafe extern "C" {
    fn desk_open(disk: u64, apps: u64, cols: u32, rows: u32) -> bool;
    fn desk_close();
    fn desk_press(cp: u32, sym: u16, mods: u8);
    fn desk_type(s: *const u8, n: u32);
    fn desk_say(s: *const u8, n: u32);
    fn desk_paint();
    fn desk_repaint();
    fn desk_resize(cols: u32, rows: u32);
    fn desk_refresh();
    fn desk_heard(s: *const u8, n: u32, bad: bool, made: bool);
    fn desk_from_top(s: *const u8, n: u32);
    fn desk_show_group(s: *const u8, n: u32);
    fn desk_line_to(at: u32);
    fn desk_state(out: *mut RawState);
    fn desk_item(i: u32, out: *mut RawItem) -> bool;
    fn desk_group(i: u32, out: *mut RawGroup) -> bool;
    fn desk_when(i: u32, out: *mut When) -> bool;
    fn desk_sorts(sort: u32) -> u32;
    fn desk_sort_words(sort: u32, one: *mut *const c_char, many: *mut *const c_char, color: *mut u32);
    fn desk_mark(i: u32, on: bool);
    fn desk_unmark();
    fn desk_marks(out: *mut u32, most: u32) -> u32;
    fn desk_cursor(i: u32, top: u32);
    fn desk_read(i: u32, at: u64, to: *mut u8, room: u64) -> i64;
    fn desk_path(i: u32, to: *mut u8, cap: u32) -> i64;
    fn desk_words(what: u32, value: u64, to: *mut u8, cap: u32) -> i64;
    fn desk_page(out: *mut RawPage);
    fn desk_page_row(from: u64, cols: u32, next: *mut u64) -> u64;
    fn desk_page_at(row: u64, col: u32) -> u64;
    fn desk_page_column(row: u64, at: u64) -> u32;
    fn desk_page_go(at: u64);
    fn desk_page_roll(rows: i32);
    fn desk_reveal(folder: *const u8, folder_len: u32, name: *const u8, name_len: u32) -> u32;
}

pub fn text(p: *const c_char) -> String {
    if p.is_null() { String::new() } else { String::from_utf8_lossy(unsafe { CStr::from_ptr(p) }.to_bytes()).into_owned() }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Look {
    #[default]
    Home,
    Things,
    Groups,
    Moments,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Where {
    #[default]
    Now,
    Past,
    Gone,
}

#[derive(Clone, Debug, Default)]
pub struct State {
    pub look: Look,
    pub place: Where,
    pub inside: bool,
    /// Somebody is typing, and only what fits is shown.
    pub live: bool,
    pub page: bool,
    pub editing: bool,
    pub fixed: bool,
    pub waiting: bool,
    pub leave: bool,
    pub bad: bool,
    pub warns: bool,
    pub order: u8,
    pub count: usize,
    pub items: usize,
    pub groups: usize,
    pub moments: usize,
    pub things: usize,
    pub cursor: usize,
    pub line_at: usize,
    pub sorts: u32,
    pub group: Option<usize>,
    pub moment: u64,
    pub line: String,
    pub ghost: String,
    pub message: String,
    pub says: String,
    pub title: String,
    pub learning: String,
}

#[derive(Clone, Debug)]
pub struct Item {
    pub name: String,
    pub star: (u64, u64),
    pub size: u64,
    pub time: u64,
    pub groups: u64,
    pub sort: u8,
    pub marked: bool,
    pub app: bool,
}

pub struct Leaf {
    pub title: String,
    pub rows: Vec<String>,
    /// Where each row starts in the text.
    pub from: Vec<u64>,
    pub size: u64,
    pub at: u64,
    pub top: u64,
}

/// The one Desk of this program. Its thinking is the same as in the kernel's text Desk.
pub struct Core {
    _disk: Option<Folder>,
    _apps: Folder,
}

fn said(fill: impl FnOnce(*mut u8, u32) -> i64) -> Option<String> {
    let mut b = vec![0u8; 512];
    let n = fill(b.as_mut_ptr(), b.len() as u32);
    (n >= 0).then(|| {
        b.truncate(n as usize);
        String::from_utf8_lossy(&b).into_owned()
    })
}

impl Core {
    pub fn open(disk: Option<Folder>, apps: Folder, cols: u32, rows: u32) -> Option<Core> {
        let ok = unsafe { desk_open(disk.as_ref().map_or(0, |d| d.0.raw()), apps.0.raw(), cols, rows) };
        ok.then_some(Core { _disk: disk, _apps: apps })
    }

    pub fn press(&mut self, letter: u32, sym: u16, held: u8) {
        if sym == 1 {
            with(|o| o.read_on());
        }
        unsafe { desk_press(letter, sym, held) }
    }

    pub fn set_line(&mut self, s: &str) {
        unsafe { desk_type(s.as_ptr(), s.len() as u32) }
    }

    pub fn line_to(&mut self, at: usize) {
        unsafe { desk_line_to(at as u32) }
    }

    pub fn say(&mut self, s: &str) {
        with(|o| o.read_on());
        unsafe { desk_say(s.as_ptr(), s.len() as u32) }
    }

    /// Says something about everything, whatever is shown now; `back` returns here.
    pub fn say_from_top(&mut self, s: &str) {
        unsafe { desk_from_top(s.as_ptr(), s.len() as u32) }
    }

    pub fn show_group(&mut self, name: &str) {
        unsafe { desk_show_group(name.as_ptr(), name.len() as u32) }
    }

    pub fn repaint(&mut self) {
        unsafe { desk_repaint() }
    }

    pub fn paint(&mut self) {
        unsafe { desk_paint() }
    }

    pub fn resize(&mut self, cols: u32, rows: u32) {
        unsafe { desk_resize(cols, rows) }
    }

    pub fn refresh(&mut self) {
        unsafe { desk_refresh() }
    }

    pub fn heard(&mut self, line: &str, bad: bool, made: bool) {
        unsafe { desk_heard(line.as_ptr(), line.len() as u32, bad, made) }
    }

    pub fn state(&self) -> State {
        let mut raw = core::mem::MaybeUninit::<RawState>::uninit();
        let r = unsafe {
            desk_state(raw.as_mut_ptr());
            raw.assume_init()
        };
        State {
            look: [Look::Home, Look::Things, Look::Groups, Look::Moments][r.look as usize & 3],
            place: [Where::Now, Where::Past, Where::Gone, Where::Now][r.place as usize & 3],
            inside: r.inside != 0,
            live: r.live != 0,
            page: r.page_open != 0,
            editing: r.page_editing != 0,
            fixed: r.page_fixed != 0,
            waiting: r.waiting != 0,
            leave: r.leave != 0,
            bad: r.message_bad != 0,
            warns: r.warns != 0,
            order: r.order,
            count: r.count as usize,
            items: r.items as usize,
            groups: r.groups as usize,
            moments: r.moments as usize,
            things: r.things as usize,
            cursor: r.cursor as usize,
            line_at: r.line_at as usize,
            sorts: r.sorts,
            group: (r.one_group != NONE).then_some(r.one_group as usize),
            moment: r.moment,
            line: text(r.line),
            ghost: text(r.ghost),
            message: text(r.message),
            says: text(r.says),
            title: text(r.title),
            learning: text(r.learning),
        }
    }

    pub fn item(&self, i: usize) -> Option<Item> {
        let mut raw = core::mem::MaybeUninit::<RawItem>::uninit();
        if !unsafe { desk_item(i as u32, raw.as_mut_ptr()) } {
            return None;
        }
        let r = unsafe { raw.assume_init() };
        Some(Item { name: text(r.name), star: (r.star, r.scope), size: r.size, time: r.time, groups: r.groups, sort: r.sort, marked: r.marked, app: r.app })
    }

    pub fn group(&self, i: usize) -> Option<(String, u32, u32)> {
        let mut g = RawGroup { name: null(), things: 0, color: 0 };
        unsafe { desk_group(i as u32, &mut g) }.then(|| (text(g.name), g.things, g.color))
    }

    pub fn when(&self, i: usize) -> Option<When> {
        let mut w = When::default();
        unsafe { desk_when(i as u32, &mut w) }.then_some(w)
    }

    pub fn sorts(&self, sort: u32) -> u32 {
        unsafe { desk_sorts(sort) }
    }

    pub fn sort_words(&self, sort: u32) -> (String, String, u32) {
        let (mut one, mut many, mut color) = (null(), null(), 0);
        unsafe { desk_sort_words(sort, &mut one, &mut many, &mut color) };
        (text(one), text(many), color)
    }

    pub fn mark(&mut self, i: usize, on: bool) {
        unsafe { desk_mark(i as u32, on) }
    }

    pub fn unmark(&mut self) {
        unsafe { desk_unmark() }
    }

    /// The chosen things, by their place in what is shown.
    pub fn marks(&self) -> Vec<usize> {
        let n = unsafe { desk_marks(core::ptr::null_mut(), 0) };
        let mut all = vec![0u32; n as usize];
        let n = unsafe { desk_marks(all.as_mut_ptr(), n) };
        all.truncate(n as usize);
        all.into_iter().map(|i| i as usize).collect()
    }

    pub fn cursor(&mut self, i: usize) {
        unsafe { desk_cursor(i as u32, 0) }
    }

    pub fn read(&self, i: usize, most: usize) -> Option<Vec<u8>> {
        let mut all = Vec::new();
        while all.len() < most {
            let room = (most - all.len()).min(256 * 1024);
            let at = all.len();
            all.resize(at + room, 0);
            let n = unsafe { desk_read(i as u32, at as u64, all[at..].as_mut_ptr(), room as u64) };
            all.truncate(at + n.max(0) as usize);
            if n < 0 && at == 0 {
                return None;
            }
            if n <= 0 {
                break;
            }
        }
        Some(all)
    }

    pub fn path(&self, i: usize) -> Option<String> {
        said(|to, cap| unsafe { desk_path(i as u32, to, cap) })
    }

    pub fn size_words(&self, bytes: u64) -> String {
        said(|to, cap| unsafe { desk_words(0, bytes, to, cap) }).unwrap_or_default()
    }

    pub fn time_words(&self, at: u64) -> String {
        said(|to, cap| unsafe { desk_words(1, at, to, cap) }).unwrap_or_default()
    }

    /// What is shown now, in words.
    pub fn view_words(&self) -> String {
        said(|to, cap| unsafe { desk_words(2, 0, to, cap) }).unwrap_or_default()
    }

    pub fn leaf(&self, cols: usize, rows: usize) -> Leaf {
        let mut p = RawPage { title: null(), text: null(), size: 0, at: 0, top: 0 };
        unsafe { desk_page(&mut p) };
        let bytes = if p.text.is_null() { &[][..] } else { unsafe { core::slice::from_raw_parts(p.text, p.size as usize) } };
        let mut leaf = Leaf { title: text(p.title), rows: Vec::new(), from: Vec::new(), size: p.size, at: p.at, top: p.top };
        let mut row = p.top;
        while leaf.rows.len() < rows && row <= p.size {
            let mut next = u64::MAX;
            let end = unsafe { desk_page_row(row, cols as u32, &mut next) };
            leaf.from.push(row);
            leaf.rows.push(String::from_utf8_lossy(bytes.get(row as usize..end as usize).unwrap_or(&[])).trim_end_matches(['\n', '\r']).into());
            if next == u64::MAX {
                break;
            }
            row = next;
        }
        leaf
    }

    pub fn page_at(&self, row: u64, col: usize) -> u64 {
        unsafe { desk_page_at(row, col as u32) }
    }

    pub fn page_column(&self, row: u64, at: u64) -> usize {
        unsafe { desk_page_column(row, at) as usize }
    }

    pub fn page_go(&mut self, at: u64) {
        unsafe { desk_page_go(at) }
    }

    pub fn page_roll(&mut self, rows: i32) {
        unsafe { desk_page_roll(rows) }
    }

    /// Shows everything in this folder and chooses the thing with this name.
    pub fn reveal(&mut self, folder: &str, name: &str) -> Option<usize> {
        let i = unsafe { desk_reveal(folder.as_ptr(), folder.len() as u32, name.as_ptr(), name.len() as u32) };
        (i != NONE).then_some(i as usize)
    }
}

impl Drop for Core {
    fn drop(&mut self) {
        unsafe { desk_close() }
    }
}
