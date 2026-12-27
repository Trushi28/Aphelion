#include "../userland/games/pacman.h"
#include "../userland/games/snake.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <queue>
#include <vector>

static int failures = 0, checks = 0;

static void check(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL: %s\n", what); }
}

static bool snake_is_sound(const Snake& s) {
    if (s.length < 4 || s.length > SNAKE_CELLS || s.grow < 0 || s.turns < 0 || s.turns > SNAKE_TURNS) return false;
    std::vector<char> on(SNAKE_CELLS);
    for (int i = 0; i < s.length; ++i) {
        const int c = snake_cell(&s, i);
        if (c < 0 || c >= SNAKE_CELLS || on[c]) return false;
        on[c] = 1;
        if (i) {
            const int p = snake_cell(&s, i - 1), far = std::abs(p % SNAKE_W - c % SNAKE_W) + std::abs(p / SNAKE_W - c / SNAKE_W);
            if (far != 1) return false;
        }
    }
    if (s.food != SNAKE_NONE && on[s.food]) return false;
    if (s.star != SNAKE_NONE && (on[s.star] || s.star == s.food)) return false;
    return s.food != SNAKE_NONE || s.length + (s.star != SNAKE_NONE) == SNAKE_CELLS;
}

static int around(int cell) {
    const int x = cell % SNAKE_W, y = cell / SNAKE_W;
    if (y == 0) return x ? SNAKE_LEFT : SNAKE_DOWN;
    if (x % 2 == 0) return y == SNAKE_H - 1 ? SNAKE_RIGHT : SNAKE_DOWN;
    if (x == SNAKE_W - 1) return SNAKE_UP;
    return y == 1 ? SNAKE_RIGHT : SNAKE_UP;
}

static void test_snake() {
    Snake s;
    snake_begin(&s, 7);
    check(snake_is_sound(s) && s.state == SNAKE_WAITS && !snake_step(&s), "the snake waits for a first turn");
    snake_turn(&s, SNAKE_LEFT);
    check(s.state == SNAKE_RUNS && !s.turns, "it does not turn back into itself");
    snake_turn(&s, SNAKE_UP);
    snake_turn(&s, SNAKE_UP);
    snake_turn(&s, SNAKE_LEFT);
    check(s.turns == 2, "two quick turns are both kept, the same one twice is not");
    const int from = snake_cell(&s, 0);
    snake_step(&s);
    snake_step(&s);
    check(snake_cell(&s, 0) == from - SNAKE_W - 1, "they are taken one by one");
    int news = 0;
    for (int i = 0; i < 40 && s.state == SNAKE_RUNS; ++i) news |= snake_step(&s);
    check(s.state == SNAKE_OVER && (news & SNAKE_DIED), "the edge ends the game");
    check(snake_is_sound(s) && !snake_step(&s), "and nothing moves after that");

    snake_begin(&s, 3);
    s.food = snake_cell(&s, 0) + 1;
    snake_turn(&s, SNAKE_RIGHT);
    check(snake_step(&s) == SNAKE_ATE && s.score == 10 && s.length == 4, "food counts ten");
    snake_step(&s);
    snake_step(&s);
    snake_step(&s);
    check(s.length == 6 && snake_is_sound(s), "and makes it two longer");

    snake_begin(&s, 4);
    s.food = 0;
    snake_turn(&s, SNAKE_DOWN);
    snake_turn(&s, SNAKE_LEFT);
    snake_turn(&s, SNAKE_UP);
    for (int i = 0; i < 3; ++i) snake_step(&s);
    check(s.state == SNAKE_RUNS && snake_is_sound(s), "it may go where the end of its tail just was");
    s.star = SNAKE_CELLS / 3;
    bool free = true;
    for (int i = 0; i < 20000; ++i) {
        const int c = snake_free(&s);
        free = free && c != s.star && c != s.food && !snake_on(&s, c, s.length);
    }
    check(free, "new things never lie on others");

    bool sound = true;
    for (unsigned seed = 1; seed <= 300; ++seed) {
        snake_begin(&s, seed);
        std::srand(seed);
        for (int i = 0; i < 4000 && s.state < SNAKE_OVER; ++i) {
            snake_turn(&s, std::rand() % 6 - 1);
            snake_step(&s);
            sound = sound && snake_is_sound(s) && snake_pace(&s) >= 70;
        }
    }
    check(sound, "random games never break it");

    int lost = 0;
    for (unsigned seed = 1; seed <= 500; ++seed) {
        snake_begin(&s, seed * 7919);
        for (int i = 0; i < 2000 && s.eaten < 5 && s.state != SNAKE_OVER; ++i) {
            snake_point(&s, s.food % SNAKE_W, s.food / SNAKE_W);
            snake_step(&s);
        }
        lost += s.eaten < 5;
    }
    std::printf("  a snake that follows the pointer gets five pieces of food in %d of 500 games\n", 500 - lost);
    check(lost < 25, "a snake that follows the pointer finds its food");

    snake_begin(&s, 11);
    int news_full = 0, steps = 0, stars = 0;
    for (; s.state < SNAKE_OVER && steps < 400000; ++steps) {
        const int way = around(snake_cell(&s, 0));
        snake_turn(&s, way);
        const int n = snake_step(&s);
        stars += (n & SNAKE_STAR) != 0;
        news_full |= n;
    }
    check(s.state == SNAKE_WON && (news_full & SNAKE_FULL) && s.length == SNAKE_CELLS, "a snake that fills everything has won");
    check(stars > 0, "stars can be reached");
}

struct Tile { int x, y; };

static void test_maze() {
    std::vector<int> far(PAC_H * PAC_W, -1);
    std::queue<Tile> q;
    q.push({PAC_START_X, PAC_START_Y});
    far[int(PAC_START_Y) * int(PAC_W) + int(PAC_START_X)] = 0;
    while (!q.empty()) {
        const Tile t = q.front();
        q.pop();
        for (int way = 0; way < 4; ++way) {
            const int x = pac_wrap(t.x + pac_dx(way)), y = t.y + pac_dy(way);
            if (!pac_open(x, y) || far[y * PAC_W + x] >= 0) continue;
            far[y * PAC_W + x] = far[t.y * PAC_W + t.x] + 1;
            q.push({x, y});
        }
    }
    bool reached = true, ends = false, rooms = false;
    int powers = 0;
    for (int y = 0; y < PAC_H; ++y)
        for (int x = 0; x < PAC_W; ++x) {
            if (!pac_open(x, y)) continue;
            powers += pac_map(x, y) == 'o';
            if (far[y * PAC_W + x] < 0) { reached = false; std::printf("  %d,%d is not reached\n", x, y); }
            int ways = 0;
            for (int way = 0; way < 4; ++way) ways += pac_open(x + pac_dx(way), y + pac_dy(way));
            if (ways < 2) { ends = true; std::printf("  %d,%d is a dead end\n", x, y); }
            if (pac_open(x + 1, y) && pac_open(x, y + 1) && pac_open(x + 1, y + 1)) { rooms = true; std::printf("  %d,%d is a room\n", x, y); }
        }
    check(reached, "every open tile can be reached");
    check(!ends, "there are no dead ends");
    check(!rooms, "every way is one tile wide");
    check(powers == 4, "there are four big dots");
    check(pac_open(PAC_EXIT_X, PAC_EXIT_Y) && pac_map(PAC_EXIT_X, PAC_EXIT_Y + 1) == '-' && pac_in_house(PAC_EXIT_X, PAC_HOUSE_Y), "the house opens to its door");
    check(pac_open(0, PAC_HOUSE_Y) && pac_open(PAC_W - 1, PAC_HOUSE_Y), "the tunnel goes through");
}

static bool pac_is_sound(const Pacman& p) {
    int left = 0;
    for (int y = 0; y < PAC_H; ++y) for (int x = 0; x < PAC_W; ++x) left += p.dot[y][x] != 0;
    if (left != p.left || p.left > p.all || p.lives < 0 || p.chain < 0 || p.chain > 4) return false;
    if (!pac_open(p.pac.x, p.pac.y) || p.pac.part < 0 || p.pac.part >= PAC_TILE) return false;
    if (p.pac.part && !pac_can(&p.pac, p.pac.way)) return false;
    for (const PacGhost& g : p.ghost) {
        if (g.scared && !p.fright) return false;
        const bool inside = pac_in_house(g.at.x, g.at.y) || pac_map(g.at.x, g.at.y) == '-';
        if (!inside && !pac_open(g.at.x, g.at.y)) return false;
        if (inside && (g.mood == PAC_ROAMS || (g.mood == PAC_EYES && pac_in_house(g.at.x, g.at.y)))) return false;
        if (g.at.part < 0 || g.at.part >= PAC_TILE || g.at.way < 0 || g.at.way > 3) return false;
        if (g.mood == PAC_ROAMS && g.at.part && !pac_can(&g.at, g.at.way)) return false;
    }
    return true;
}

/* Whether it came to another tile, or stands still. */
struct Eye {
    int x = -1, y = -1;
    bool sees(const Pacman& p) {
        const bool news = p.pac.x != x || p.pac.y != y || !p.pac.part;
        x = p.pac.x;
        y = p.pac.y;
        return news;
    }
};

/* Goes to the nearest dot. */
static int towards_dot(const Pacman& p, bool careful) {
    std::vector<int> first(PAC_H * PAC_W, -1);
    std::queue<Tile> q;
    q.push({p.pac.x, p.pac.y});
    first[p.pac.y * PAC_W + p.pac.x] = PAC_STAY;
    while (!q.empty()) {
        const Tile t = q.front();
        q.pop();
        const int f = first[t.y * PAC_W + t.x];
        if (p.dot[t.y][t.x] && f != PAC_STAY) return f;
        for (int way = 0; way < 4; ++way) {
            const int x = pac_wrap(t.x + pac_dx(way)), y = t.y + pac_dy(way);
            if (!pac_open(x, y) || first[y * PAC_W + x] >= 0) continue;
            bool near = false;
            if (careful) for (const PacGhost& g : p.ghost) near = near || (!g.scared && g.mood == PAC_ROAMS && pac_far(g.at.x, g.at.y, x, y) < 6);
            if (near) continue;
            first[y * PAC_W + x] = f == PAC_STAY ? way : f;
            q.push({x, y});
        }
    }
    return p.pac.way ^ 2;
}

static void test_pacman() {
    Pacman p;
    pac_begin(&p, 5);
    check(pac_is_sound(p) && !pac_tick(&p) && p.state == PAC_WAITS, "it waits for a first wish");
    pac_wish(&p, PAC_LEFT);
    int news = 0;
    for (int i = 0; i < 2 * PAC_TICKS; ++i) news |= pac_tick(&p);
    check(p.state == PAC_RUNS && news == PAC_BEGINS, "it begins after a moment");
    for (int i = 0; i < 40; ++i) news |= pac_tick(&p);
    check((news & PAC_ATE_DOT) && p.score > 0 && p.pac.x < PAC_START_X, "it goes left and eats");

    bool sound = true, out[PAC_GHOSTS] = {};
    int ghosts = 0, powers = 0, caught = 0, over = 0, planets = 0, done = 0, extra = 0;
    for (unsigned seed = 1; seed <= 60; ++seed) {
        pac_begin(&p, seed);
        std::srand(seed);
        pac_wish(&p, PAC_RIGHT);
        Eye eye;
        for (int i = 0; i < 60 * 240 && p.state != PAC_OVER; ++i) {
            if (seed % 2) { if (std::rand() % 12 == 0) pac_wish(&p, std::rand() % 5); }
            else if (eye.sees(p)) pac_wish(&p, towards_dot(p, true));
            const int n = pac_tick(&p);
            ghosts += (n & PAC_ATE_GHOST) != 0;
            powers += (n & PAC_ATE_POWER) != 0;
            caught += (n & PAC_CAUGHT) != 0;
            planets += (n & PAC_ATE_PLANET) != 0;
            done += (n & PAC_DONE) != 0;
            extra += (n & PAC_EXTRA) != 0;
            over += (n & PAC_END) != 0;
            for (int g = 0; g < PAC_GHOSTS; ++g) out[g] = out[g] || p.ghost[g].mood == PAC_ROAMS;
            if (!pac_is_sound(p)) { if (sound) std::printf("  seed %u at tick %d\n", seed, i); sound = false; }
        }
    }
    std::printf("  60 games: %d ghosts, %d big dots, %d planets, %d times caught, %d levels, %d extra lives, %d games over\n", ghosts, powers, planets, caught, done, extra, over);
    check(sound, "random and careful games never break it");
    check(out[0] && out[1] && out[2] && out[3], "every ghost leaves the house");
    check(ghosts && powers && caught && planets && done && extra && over, "everything that can happen does happen");

    pac_begin(&p, 9);
    pac_wish(&p, PAC_LEFT);
    news = 0;
    Eye eye;
    for (int i = 0; i < 60 * 600 && p.level == 1; ++i) {
        for (PacGhost& g : p.ghost) { g.mood = PAC_HOME; g.wait = 1000; g.at.x = 10; g.at.y = PAC_HOUSE_Y; g.at.part = 0; }
        if (eye.sees(p)) pac_wish(&p, towards_dot(p, false));
        news |= pac_tick(&p);
    }
    check(p.level == 2 && (news & PAC_DONE) && p.left == p.all, "eating everything leads to the next level");

    pac_begin(&p, 9);
    pac_wish(&p, PAC_LEFT);
    p.state = PAC_RUNS;
    PacGhost& g = p.ghost[0];
    p.pac.x = 1; p.pac.y = 18; p.pac.way = p.wish = PAC_LEFT;
    g.scared = 1;
    g.at.x = 1; g.at.y = 18; g.at.way = PAC_RIGHT;
    check((pac_tick(&p) & PAC_ATE_GHOST) && g.mood == PAC_EYES, "a scared ghost is eaten");
    int ticks = 0;
    for (; ticks < 60 * 20 && g.mood != PAC_ROAMS; ++ticks) {
        for (int i = 1; i < PAC_GHOSTS; ++i) p.ghost[i].wait = 1000;
        p.state = PAC_RUNS;
        pac_tick(&p);
        if (!pac_is_sound(p)) break;
    }
    check(g.mood == PAC_ROAMS && !g.scared && ticks < 60 * 12, "its eyes go home and it comes out again");

    bool there = true;
    for (int y = 0; y < PAC_H; ++y)
        for (int x = 0; x < PAC_W; ++x) {
            pac_begin(&p, 4);
            pac_wish(&p, PAC_LEFT);
            p.state = PAC_RUNS;
            for (PacGhost& o : p.ghost) { o.mood = PAC_HOME; o.wait = 100000; }
            int n = 0;
            for (; n < 2000 && pac_point(&p, x, y); ++n) pac_tick(&p);
            if (n == 2000 || (pac_open(x, y) && pac_wrap(p.pac.x - x + 1) > 2)) { there = false; std::printf("  %d,%d was not reached, it is at %d,%d\n", x, y, p.pac.x, p.pac.y); }
        }
    check(there, "it goes where it is pointed to");

    pac_begin(&p, 2);
    pac_wish(&p, PAC_LEFT);
    p.state = PAC_RUNS;
    p.pac.x = 1; p.pac.y = PAC_HOUSE_Y; p.pac.way = p.wish = PAC_LEFT;
    for (PacGhost& o : p.ghost) { o.mood = PAC_HOME; o.wait = 1000; }
    for (int i = 0; i < 30; ++i) pac_tick(&p);
    check(p.pac.x > PAC_W / 2 && pac_at_x(&p.pac) > 0, "the tunnel leads to the other side");
}

int main() {
    test_snake();
    test_maze();
    test_pacman();
    std::printf("games: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
