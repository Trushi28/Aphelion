//! The rules live in `userland/games`, and the Windows versions of the games use the same ones.

pub const SNAKE_W: i32 = 24;
pub const SNAKE_H: i32 = 16;
const SNAKE_CELLS: usize = (SNAKE_W * SNAKE_H) as usize;
pub const PAC_W: i32 = 21;
pub const PAC_H: i32 = 20;
pub const TILE: i32 = 256;

pub const UP: i32 = 0;
pub const RIGHT: i32 = 1;
pub const DOWN: i32 = 2;
pub const LEFT: i32 = 3;

pub mod snake {
    pub const WAITS: i32 = 0;
    pub const RUNS: i32 = 1;
    pub const OVER: i32 = 2;
    pub const WON: i32 = 3;
    pub const ATE: i32 = 1;
    pub const STAR: i32 = 2;
    pub const DIED: i32 = 4;
    pub const FULL: i32 = 8;
}

pub mod pac {
    pub const WAITS: i32 = 0;
    pub const READY: i32 = 1;
    pub const RUNS: i32 = 2;
    pub const DYING: i32 = 3;
    pub const CLEARED: i32 = 4;
    pub const OVER: i32 = 5;
    pub const EYES: i32 = 3;
    pub const ENTERS: i32 = 4;
    pub const ATE_DOT: i32 = 1;
    pub const ATE_POWER: i32 = 2;
    pub const ATE_GHOST: i32 = 4;
    pub const ATE_PLANET: i32 = 8;
    pub const CAUGHT: i32 = 16;
    pub const DONE: i32 = 32;
    pub const EXTRA: i32 = 64;
    pub const END: i32 = 128;
}

#[repr(C)]
#[derive(Clone)]
pub struct Snake {
    body: [i16; SNAKE_CELLS],
    head: i32,
    pub length: i32,
    grow: i32,
    pub way: i32,
    turn: [i32; 3],
    turns: i32,
    pub food: i32,
    pub star: i32,
    pub star_left: i32,
    pub score: i32,
    pub eaten: i32,
    pub state: i32,
    pub last_tail: i32,
    dice: u64,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Walker {
    x: i32,
    y: i32,
    pub way: i32,
    part: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct Ghost {
    pub at: Walker,
    pub mood: i32,
    wait: i32,
    pub scared: i32,
}

#[repr(C)]
#[derive(Clone)]
pub struct Pacman {
    pub dot: [[u8; PAC_W as usize]; PAC_H as usize],
    left: i32,
    all: i32,
    pub pac: Walker,
    wish: i32,
    pub ghost: [Ghost; 4],
    pub state: i32,
    pub clock: i32,
    wave: i32,
    wave_clock: i32,
    pub fright: i32,
    pub chain: i32,
    pub freeze: i32,
    pub planet: i32,
    pub score: i32,
    pub lives: i32,
    pub level: i32,
    extra: i32,
    dice: u64,
}

unsafe extern "C" {
    safe fn games_snake_size() -> u32;
    fn games_snake_begin(s: *mut Snake, seed: u64);
    fn games_snake_turn(s: *mut Snake, way: i32);
    fn games_snake_point(s: *mut Snake, x: i32, y: i32);
    fn games_snake_step(s: *mut Snake) -> i32;
    fn games_snake_pace(s: *const Snake) -> i32;
    safe fn games_pac_size() -> u32;
    fn games_pac_begin(p: *mut Pacman, seed: u64);
    fn games_pac_wish(p: *mut Pacman, way: i32);
    fn games_pac_point(p: *mut Pacman, x: i32, y: i32) -> i32;
    fn games_pac_tick(p: *mut Pacman) -> i32;
    safe fn games_pac_map(x: i32, y: i32) -> u8;
}

impl Snake {
    pub fn new(seed: u64) -> Snake {
        assert_eq!(games_snake_size() as usize, size_of::<Snake>());
        let mut s: Snake = unsafe { core::mem::zeroed() };
        s.begin(seed);
        s
    }

    pub fn begin(&mut self, seed: u64) {
        unsafe { games_snake_begin(self, seed) }
    }

    pub fn turn(&mut self, way: i32) {
        unsafe { games_snake_turn(self, way) }
    }

    pub fn point(&mut self, x: i32, y: i32) {
        unsafe { games_snake_point(self, x, y) }
    }

    pub fn step(&mut self) -> i32 {
        unsafe { games_snake_step(self) }
    }

    pub fn pace(&self) -> i32 {
        unsafe { games_snake_pace(self) }
    }

    pub fn cell(&self, at: i32) -> i32 {
        self.body[(self.head + at) as usize % SNAKE_CELLS] as i32
    }
}

impl Walker {
    /// Where it is, in tiles.
    pub fn place(&self) -> (f32, f32) {
        let part = self.part as f32 / TILE as f32;
        let (dx, dy) = step(self.way);
        (self.x as f32 + dx * part, self.y as f32 + dy * part)
    }
}

pub fn step(way: i32) -> (f32, f32) {
    match way {
        UP => (0.0, -1.0),
        RIGHT => (1.0, 0.0),
        DOWN => (0.0, 1.0),
        LEFT => (-1.0, 0.0),
        _ => (0.0, 0.0),
    }
}

impl Pacman {
    pub fn new(seed: u64) -> Pacman {
        assert_eq!(games_pac_size() as usize, size_of::<Pacman>());
        let mut p: Pacman = unsafe { core::mem::zeroed() };
        p.begin(seed);
        p
    }

    pub fn begin(&mut self, seed: u64) {
        unsafe { games_pac_begin(self, seed) }
    }

    pub fn wish(&mut self, way: i32) {
        unsafe { games_pac_wish(self, way) }
    }

    pub fn point(&mut self, x: i32, y: i32) -> bool {
        unsafe { games_pac_point(self, x, y) != 0 }
    }

    pub fn tick(&mut self) -> i32 {
        unsafe { games_pac_tick(self) }
    }
}

pub fn map(x: i32, y: i32) -> u8 {
    games_pac_map(x, y)
}
