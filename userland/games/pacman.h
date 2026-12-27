#ifndef GAMES_PACMAN_H
#define GAMES_PACMAN_H
#include <stdint.h>

enum { PAC_W = 21, PAC_H = 20, PAC_TILE = 256, PAC_TICKS = 60, PAC_GHOSTS = 4, PAC_LIVES = 3 };
/* How far past the middle of a tile a turn still counts. */
enum { PAC_LATE = 90 };
enum { PAC_UP, PAC_RIGHT, PAC_DOWN, PAC_LEFT, PAC_STAY };
enum { PAC_WAITS, PAC_READY, PAC_RUNS, PAC_DYING, PAC_CLEARED, PAC_OVER };
enum { PAC_ROAMS, PAC_HOME, PAC_LEAVES, PAC_EYES, PAC_ENTERS };
enum { PAC_ATE_DOT = 1, PAC_ATE_POWER = 2, PAC_ATE_GHOST = 4, PAC_ATE_PLANET = 8, PAC_CAUGHT = 16, PAC_DONE = 32, PAC_EXTRA = 64, PAC_END = 128, PAC_BEGINS = 256 };
enum { PAC_EXIT_X = 10, PAC_EXIT_Y = 8, PAC_HOUSE_Y = 10, PAC_START_X = 10, PAC_START_Y = 14 };

struct PacWalker {
    int32_t x, y;
    int32_t way;
    /* How far it is on the way to the next tile, in 256ths. */
    int32_t part;
};

struct PacGhost {
    struct PacWalker at;
    int32_t mood, wait, scared;
};

struct Pacman {
    uint8_t dot[PAC_H][PAC_W];
    int32_t left, all;
    struct PacWalker pac;
    int32_t wish;
    struct PacGhost ghost[PAC_GHOSTS];
    int32_t state, clock, wave, wave_clock;
    int32_t fright, chain, freeze, planet;
    int32_t score, lives, level, extra;
    uint64_t dice;
};

static inline char pac_map(int32_t x, int32_t y) {
    static const char HALF[PAC_H][12] = {
        "###########",
        "#....#.....",
        "#.##.#.###.",
        "#o##...###.",
        "#.###.#....",
        "#.###.#.##.",
        "#.#...#....",
        "#.#.#...###",
        "#...#.#    ",
        "###.#.# ##-",
        "   .... #  ",
        "###.#.# ###",
        "#...#.#    ",
        "#.#...#.##.",
        "#.#.#......",
        "#o#.#.###.#",
        "#.....#....",
        "#.###.#.##.",
        "#.....#....",
        "###########",
    };
    if (y < 0 || y >= PAC_H) return '#';
    x = (x % PAC_W + PAC_W) % PAC_W;
    return HALF[y][x < 11 ? x : PAC_W - 1 - x];
}

static inline int pac_in_house(int32_t x, int32_t y) { return y == PAC_HOUSE_Y && x >= 9 && x <= 11; }
static inline int pac_open(int32_t x, int32_t y) { const char c = pac_map(x, y); return c != '#' && c != '-' && !pac_in_house(x, y); }
static inline int32_t pac_dx(int32_t way) { return way == PAC_RIGHT ? 1 : way == PAC_LEFT ? -1 : 0; }
static inline int32_t pac_dy(int32_t way) { return way == PAC_DOWN ? 1 : way == PAC_UP ? -1 : 0; }
static inline int32_t pac_wrap(int32_t x) { return (x + PAC_W) % PAC_W; }
/* Where it is in 256ths of a tile. */
static inline int32_t pac_at_x(const struct PacWalker* w) { return w->x * PAC_TILE + pac_dx(w->way) * w->part; }
static inline int32_t pac_at_y(const struct PacWalker* w) { return w->y * PAC_TILE + pac_dy(w->way) * w->part; }

static inline uint32_t pac_dice(struct Pacman* p, uint32_t sides) {
    p->dice ^= p->dice << 13;
    p->dice ^= p->dice >> 7;
    p->dice ^= p->dice << 17;
    return (uint32_t)((p->dice >> 11) % sides);
}

static inline void pac_place(struct Pacman* p) {
    p->pac.x = PAC_START_X;
    p->pac.y = PAC_START_Y;
    p->pac.way = PAC_LEFT;
    p->pac.part = 0;
    p->wish = PAC_LEFT;
    for (int32_t i = 0; i < PAC_GHOSTS; ++i) {
        struct PacGhost* g = &p->ghost[i];
        g->at.x = i ? 8 + i : PAC_EXIT_X;
        g->at.y = i ? PAC_HOUSE_Y : PAC_EXIT_Y;
        g->at.way = PAC_LEFT;
        g->at.part = 0;
        g->mood = i ? PAC_HOME : PAC_ROAMS;
        g->wait = i * (p->level > 2 ? 90 : 200);
        g->scared = 0;
    }
    p->fright = p->chain = p->freeze = p->wave = p->wave_clock = 0;
}

static inline void pac_fill(struct Pacman* p) {
    p->all = 0;
    for (int32_t y = 0; y < PAC_H; ++y)
        for (int32_t x = 0; x < PAC_W; ++x) {
            const char c = pac_map(x, y);
            p->dot[y][x] = (uint8_t)(c == '.' ? 1 : c == 'o' ? 2 : 0);
            if (x == PAC_START_X && y == PAC_START_Y) p->dot[y][x] = 0;
            p->all += p->dot[y][x] != 0;
        }
    p->left = p->all;
    p->planet = 0;
}

static inline void pac_begin(struct Pacman* p, uint64_t seed) {
    p->dice = seed ? seed : 1;
    p->score = 0;
    p->lives = PAC_LIVES;
    p->level = 1;
    p->extra = 5000;
    p->state = PAC_WAITS;
    p->clock = 0;
    pac_fill(p);
    pac_place(p);
}

/* The first wish starts the game. */
static inline void pac_wish(struct Pacman* p, int32_t way) {
    if (way < 0 || way > 3) return;
    if (p->state == PAC_WAITS) { p->state = PAC_READY; p->clock = 0; }
    p->wish = way;
}

static inline int pac_can(const struct PacWalker* w, int32_t way) { return pac_open(w->x + pac_dx(way), w->y + pac_dy(way)); }

static inline void pac_turn_back(struct PacWalker* w) {
    if (w->part) {
        w->x = pac_wrap(w->x + pac_dx(w->way));
        w->y += pac_dy(w->way);
        w->part = PAC_TILE - w->part;
    }
    w->way ^= 2;
}

/* Goes on; returns 1 each time the middle of a tile is reached. */
static inline int pac_go(struct PacWalker* w, int32_t speed) {
    w->part += speed;
    if (w->part < PAC_TILE) return 0;
    w->part -= PAC_TILE;
    w->x = pac_wrap(w->x + pac_dx(w->way));
    w->y += pac_dy(w->way);
    return 1;
}

static inline int32_t pac_far(int32_t ax, int32_t ay, int32_t bx, int32_t by) { return (ax - bx) * (ax - bx) + (ay - by) * (ay - by); }

static inline int pac_scatters(const struct Pacman* p) { return !(p->wave & 1) && p->wave < 7; }

static inline void pac_target(const struct Pacman* p, int32_t who, int32_t* x, int32_t* y) {
    static const int8_t CORNER[PAC_GHOSTS][2] = {{PAC_W - 2, 1}, {1, 1}, {PAC_W - 2, PAC_H - 2}, {1, PAC_H - 2}};
    const struct PacGhost* g = &p->ghost[who];
    const int32_t px = p->pac.x, py = p->pac.y, dx = pac_dx(p->pac.way), dy = pac_dy(p->pac.way);
    *x = px;
    *y = py;
    if (g->mood == PAC_EYES) { *x = PAC_EXIT_X; *y = PAC_EXIT_Y; return; }
    if (pac_scatters(p) || (who == 3 && pac_far(g->at.x, g->at.y, px, py) < 36)) { *x = CORNER[who][0]; *y = CORNER[who][1]; return; }
    if (who == 1) { *x = px + 4 * dx; *y = py + 4 * dy; }
    if (who == 2) { *x = 2 * (px + 2 * dx) - p->ghost[0].at.x; *y = 2 * (py + 2 * dy) - p->ghost[0].at.y; }
}

/* The first step of the shortest way, or PAC_STAY. */
static inline int32_t pac_way_to(int32_t from_x, int32_t from_y, int32_t to_x, int32_t to_y) {
    int16_t queue[PAC_H * PAC_W];
    int8_t first[PAC_H * PAC_W];
    int32_t from = 0, to = 0;
    for (int32_t i = 0; i < PAC_H * PAC_W; ++i) first[i] = -1;
    first[from_y * PAC_W + from_x] = PAC_STAY;
    queue[to++] = (int16_t)(from_y * PAC_W + from_x);
    while (from < to) {
        const int32_t at = queue[from++], x = at % PAC_W, y = at / PAC_W;
        if (x == to_x && y == to_y) return first[at];
        for (int32_t way = 0; way < 4; ++way) {
            const int32_t nx = pac_wrap(x + pac_dx(way)), ny = y + pac_dy(way), n = ny * PAC_W + nx;
            if (!pac_open(nx, ny) || first[n] >= 0) continue;
            first[n] = (int8_t)(first[at] == PAC_STAY ? way : first[at]);
            queue[to++] = (int16_t)n;
        }
    }
    return PAC_STAY;
}

/* Goes to the open tile nearest to a place; returns 0 when it is there. */
static inline int pac_point(struct Pacman* p, int32_t x, int32_t y) {
    const struct PacWalker* w = &p->pac;
    pac_wish(p, w->way);
    int32_t best = 0, to_x = w->x, to_y = w->y;
    for (int32_t ty = 0; ty < PAC_H; ++ty)
        for (int32_t tx = 0; tx < PAC_W; ++tx) {
            if (!pac_open(tx, ty)) continue;
            const int32_t near_by = 1000 - pac_far(tx, ty, x, y);
            if (near_by > best) { best = near_by; to_x = tx; to_y = ty; }
        }
    const int ahead = w->part > PAC_LATE;
    const int32_t way = pac_way_to(ahead ? pac_wrap(w->x + pac_dx(w->way)) : w->x, ahead ? w->y + pac_dy(w->way) : w->y, to_x, to_y);
    if (way == PAC_STAY) return 0;
    pac_wish(p, way);
    return 1;
}

static inline void pac_choose(struct Pacman* p, int32_t who) {
    struct PacGhost* g = &p->ghost[who];
    struct PacWalker* w = &g->at;
    if (g->mood == PAC_LEAVES) {
        if (w->y == PAC_EXIT_Y) { g->mood = PAC_ROAMS; w->way = pac_dice(p, 2) ? PAC_LEFT : PAC_RIGHT; }
        else w->way = w->x < PAC_EXIT_X ? PAC_RIGHT : w->x > PAC_EXIT_X ? PAC_LEFT : PAC_UP;
        return;
    }
    if (g->mood == PAC_ENTERS) {
        if (w->y == PAC_HOUSE_Y) { g->mood = PAC_LEAVES; w->way = PAC_UP; }
        return;
    }
    if (g->mood == PAC_EYES) {
        const int32_t way = pac_way_to(w->x, w->y, PAC_EXIT_X, PAC_EXIT_Y);
        if (way == PAC_STAY) { g->mood = PAC_ENTERS; w->way = PAC_DOWN; }
        else w->way = way;
        return;
    }
    int32_t tx, ty, best = -1, near_by = 0, choices = 0;
    pac_target(p, who, &tx, &ty);
    for (int32_t way = 0; way < 4; ++way) {
        if (way == (w->way ^ 2) || !pac_can(w, way)) continue;
        ++choices;
        const int32_t far_off = g->scared ? (int32_t)pac_dice(p, 1000) : pac_far(w->x + pac_dx(way), w->y + pac_dy(way), tx, ty);
        if (best < 0 || far_off < near_by) { best = way; near_by = far_off; }
    }
    w->way = choices ? best : w->way ^ 2;
}

static inline int32_t pac_ghost_speed(const struct Pacman* p, const struct PacGhost* g) {
    const int32_t level = p->level > 8 ? 8 : p->level;
    if (g->mood == PAC_EYES || g->mood == PAC_ENTERS) return 64;
    if (g->mood == PAC_LEAVES) return 16;
    if (g->scared || (g->at.y == PAC_HOUSE_Y && (g->at.x < 3 || g->at.x > PAC_W - 4))) return 18;
    return 28 + level;
}

static inline int32_t pac_add(struct Pacman* p, int32_t points) {
    p->score += points;
    if (p->score < p->extra) return 0;
    p->extra += 10000;
    ++p->lives;
    return PAC_EXTRA;
}

static inline int32_t pac_worth_of_planet(const struct Pacman* p) { return 100 * (p->level > 10 ? 10 : p->level); }

static inline int32_t pac_eat(struct Pacman* p) {
    int32_t news = 0;
    uint8_t* dot = &p->dot[p->pac.y][p->pac.x];
    if (*dot) {
        const int power = *dot == 2;
        *dot = 0;
        --p->left;
        news |= power ? PAC_ATE_POWER : PAC_ATE_DOT;
        news |= pac_add(p, power ? 50 : 10);
        if (power) {
            const int32_t seconds = p->level > 6 ? 2 : 8 - p->level;
            p->fright = seconds * PAC_TICKS;
            p->chain = 0;
            for (int32_t i = 0; i < PAC_GHOSTS; ++i) {
                struct PacGhost* g = &p->ghost[i];
                if (g->mood == PAC_EYES || g->mood == PAC_ENTERS) continue;
                if (g->mood == PAC_ROAMS && !g->scared && g->at.part && pac_open(g->at.x + pac_dx(g->at.way), g->at.y + pac_dy(g->at.way))) pac_turn_back(&g->at);
                g->scared = 1;
            }
        }
        if (p->left == p->all * 2 / 3 || p->left == p->all / 3) p->planet = 9 * PAC_TICKS;
    }
    if (p->planet && p->pac.x == PAC_START_X && p->pac.y == PAC_START_Y) {
        news |= PAC_ATE_PLANET | pac_add(p, pac_worth_of_planet(p));
        p->planet = 0;
    }
    return news;
}

static inline void pac_move(struct Pacman* p) {
    struct PacWalker* w = &p->pac;
    if (p->wish == (w->way ^ 2)) {
        if (w->part || pac_can(w, p->wish)) pac_turn_back(w);
    } else if (w->part <= PAC_LATE && p->wish != w->way && pac_can(w, p->wish)) {
        w->way = p->wish;
    }
    if (!w->part && !pac_can(w, w->way)) return;
    if (!pac_go(w, 34)) return;
    if (p->wish != w->way && pac_can(w, p->wish)) w->way = p->wish;
    if (!pac_can(w, w->way)) w->part = 0;
}

static inline int32_t pac_meet(struct Pacman* p) {
    int32_t news = 0;
    for (int32_t i = 0; i < PAC_GHOSTS; ++i) {
        struct PacGhost* g = &p->ghost[i];
        if (g->mood == PAC_EYES || g->mood == PAC_ENTERS || g->mood == PAC_HOME) continue;
        const int32_t dx = pac_at_x(&g->at) - pac_at_x(&p->pac), dy = pac_at_y(&g->at) - pac_at_y(&p->pac);
        if ((dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy) >= 150) continue;
        if (g->scared) {
            g->scared = 0;
            g->mood = PAC_EYES;
            p->freeze = PAC_TICKS / 3;
            news |= PAC_ATE_GHOST | pac_add(p, 200 << (p->chain > 3 ? 3 : p->chain));
            ++p->chain;
        } else {
            p->state = PAC_DYING;
            p->clock = 0;
            return news | PAC_CAUGHT;
        }
    }
    return news;
}

/* One sixtieth of a second. */
static inline int32_t pac_tick(struct Pacman* p) {
    static const int16_t WAVES[7] = {7, 20, 7, 20, 5, 20, 5};
    int32_t news = 0;
    if (p->state == PAC_WAITS || p->state == PAC_OVER) return 0;
    ++p->clock;
    if (p->state == PAC_READY) {
        if (p->clock < 2 * PAC_TICKS) return 0;
        p->state = PAC_RUNS;
        return PAC_BEGINS;
    }
    if (p->state == PAC_DYING) {
        if (p->clock < 2 * PAC_TICKS) return 0;
        p->clock = 0;
        if (--p->lives <= 0) { p->state = PAC_OVER; return PAC_END; }
        p->state = PAC_READY;
        pac_place(p);
        return 0;
    }
    if (p->state == PAC_CLEARED) {
        if (p->clock < 2 * PAC_TICKS) return 0;
        ++p->level;
        p->state = PAC_READY;
        p->clock = 0;
        pac_fill(p);
        pac_place(p);
        return 0;
    }
    if (p->freeze) { --p->freeze; return 0; }
    if (p->planet) --p->planet;
    if (p->fright) {
        if (!--p->fright)
            for (int32_t i = 0; i < PAC_GHOSTS; ++i) p->ghost[i].scared = 0;
    } else if (p->wave < 7 && ++p->wave_clock >= WAVES[p->wave] * PAC_TICKS) {
        p->wave_clock = 0;
        ++p->wave;
    }
    pac_move(p);
    if (p->pac.part < PAC_TILE / 2 || p->pac.way == PAC_STAY) news |= pac_eat(p);
    news |= pac_meet(p);
    if (p->state != PAC_RUNS) return news;
    for (int32_t i = 0; i < PAC_GHOSTS; ++i) {
        struct PacGhost* g = &p->ghost[i];
        if (g->mood == PAC_HOME) {
            if (--g->wait > 0) continue;
            g->mood = PAC_LEAVES;
            pac_choose(p, i);
        }
        if (pac_go(&g->at, pac_ghost_speed(p, g))) pac_choose(p, i);
    }
    news |= pac_meet(p);
    if (!p->left && p->state == PAC_RUNS) {
        p->state = PAC_CLEARED;
        p->clock = 0;
        news |= PAC_DONE;
    }
    return news;
}

#endif
