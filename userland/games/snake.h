#ifndef GAMES_SNAKE_H
#define GAMES_SNAKE_H
#include <stdint.h>

enum { SNAKE_W = 24, SNAKE_H = 16, SNAKE_CELLS = SNAKE_W * SNAKE_H, SNAKE_TURNS = 3 };
enum { SNAKE_UP, SNAKE_RIGHT, SNAKE_DOWN, SNAKE_LEFT };
enum { SNAKE_WAITS, SNAKE_RUNS, SNAKE_OVER, SNAKE_WON };
enum { SNAKE_ATE = 1, SNAKE_STAR = 2, SNAKE_DIED = 4, SNAKE_FULL = 8 };
enum { SNAKE_NONE = -1, SNAKE_GROWS = 2, SNAKE_STAR_EVERY = 5, SNAKE_STAR_STAYS = 45 };

struct Snake {
    int16_t body[SNAKE_CELLS];
    int32_t head, length, grow;
    int32_t way, turn[SNAKE_TURNS], turns;
    int32_t food, star, star_left;
    int32_t score, eaten, state, last_tail;
    uint64_t dice;
};

static inline uint32_t snake_dice(struct Snake* s, uint32_t sides) {
    s->dice ^= s->dice << 13;
    s->dice ^= s->dice >> 7;
    s->dice ^= s->dice << 17;
    return (uint32_t)((s->dice >> 11) % sides);
}

static inline int32_t snake_cell(const struct Snake* s, int32_t at) { return s->body[(s->head + at) % SNAKE_CELLS]; }

static inline int snake_on(const struct Snake* s, int32_t cell, int32_t length) {
    for (int32_t i = 0; i < length; ++i)
        if (snake_cell(s, i) == cell) return 1;
    return 0;
}

static inline int32_t snake_free(struct Snake* s) {
    int32_t left = SNAKE_CELLS - s->length - (s->food != SNAKE_NONE) - (s->star != SNAKE_NONE);
    if (left <= 0) return SNAKE_NONE;
    left = (int32_t)snake_dice(s, (uint32_t)left);
    for (int32_t c = 0; c < SNAKE_CELLS; ++c)
        if (c != s->food && c != s->star && !snake_on(s, c, s->length) && !left--) return c;
    return SNAKE_NONE;
}

static inline void snake_begin(struct Snake* s, uint64_t seed) {
    s->dice = seed ? seed : 1;
    s->head = 0;
    s->length = 4;
    s->grow = 0;
    s->way = SNAKE_RIGHT;
    s->turns = 0;
    for (int32_t i = 0; i < SNAKE_CELLS; ++i) s->body[i] = 0;
    for (int32_t i = 0; i < s->length; ++i) s->body[i] = (int16_t)(SNAKE_H / 2 * SNAKE_W + 7 - i);
    s->last_tail = snake_cell(s, s->length - 1);
    s->food = s->star = SNAKE_NONE;
    s->star_left = s->score = s->eaten = 0;
    s->state = SNAKE_WAITS;
    s->food = snake_free(s);
}

/* The first turn starts the game. Quick turns are kept and taken one by one. */
static inline void snake_turn(struct Snake* s, int32_t way) {
    if (s->state == SNAKE_WAITS) s->state = SNAKE_RUNS;
    if (s->state != SNAKE_RUNS || way < 0 || way > 3 || s->turns == SNAKE_TURNS) return;
    const int32_t last = s->turns ? s->turn[s->turns - 1] : s->way;
    if ((last ^ way) & 1) s->turn[s->turns++] = way;
}

static inline int32_t snake_next(int32_t cell, int32_t way) {
    int32_t x = cell % SNAKE_W, y = cell / SNAKE_W;
    if (way == SNAKE_UP) --y;
    else if (way == SNAKE_DOWN) ++y;
    else if (way == SNAKE_LEFT) --x;
    else ++x;
    return x < 0 || y < 0 || x >= SNAKE_W || y >= SNAKE_H ? SNAKE_NONE : y * SNAKE_W + x;
}

static inline int snake_hits(const struct Snake* s, int32_t next) { return next == SNAKE_NONE || snake_on(s, next, s->length - (s->grow ? 0 : 1)); }

/* Goes towards a place with the nearest step that hits nothing. */
static inline void snake_point(struct Snake* s, int32_t x, int32_t y) {
    int32_t best = s->way, near_by = 1 << 30;
    if (s->state == SNAKE_WAITS) s->state = SNAKE_RUNS;
    if (s->turns || snake_cell(s, 0) == y * SNAKE_W + x) return;
    for (int32_t way = 0; way < 4; ++way) {
        const int32_t next = snake_next(snake_cell(s, 0), way);
        if (way == (s->way ^ 2) || snake_hits(s, next)) continue;
        const int32_t dx = next % SNAKE_W - x, dy = next / SNAKE_W - y, far_off = dx * dx + dy * dy;
        if (far_off < near_by) { near_by = far_off; best = way; }
    }
    snake_turn(s, best);
}

static inline int32_t snake_step(struct Snake* s) {
    int32_t news = 0;
    if (s->state != SNAKE_RUNS) return 0;
    if (s->turns) {
        s->way = s->turn[0];
        --s->turns;
        for (int32_t i = 0; i < s->turns; ++i) s->turn[i] = s->turn[i + 1];
    }
    const int32_t next = snake_next(snake_cell(s, 0), s->way);
    if (snake_hits(s, next)) {
        s->state = SNAKE_OVER;
        return SNAKE_DIED;
    }
    s->last_tail = snake_cell(s, s->length - 1);
    s->head = (s->head + SNAKE_CELLS - 1) % SNAKE_CELLS;
    s->body[s->head] = (int16_t)next;
    if (s->grow) { --s->grow; ++s->length; }
    if (next == s->star) {
        s->score += 50;
        s->star = SNAKE_NONE;
        news |= SNAKE_STAR;
    } else if (s->star != SNAKE_NONE && --s->star_left <= 0) {
        s->star = SNAKE_NONE;
    }
    if (next == s->food) {
        s->score += 10;
        s->grow += SNAKE_GROWS;
        if (s->grow > SNAKE_CELLS - s->length) s->grow = SNAKE_CELLS - s->length;
        news |= SNAKE_ATE;
        s->food = SNAKE_NONE;
        s->food = snake_free(s);
        if (++s->eaten % SNAKE_STAR_EVERY == 0 && s->star == SNAKE_NONE) {
            s->star = snake_free(s);
            s->star_left = SNAKE_STAR_STAYS;
        }
    }
    if (s->food == SNAKE_NONE) s->food = snake_free(s);
    if (s->length == SNAKE_CELLS) {
        s->state = SNAKE_WON;
        news |= SNAKE_FULL;
    }
    return news;
}

/* Milliseconds between two steps. */
static inline int32_t snake_pace(const struct Snake* s) {
    const int32_t ms = 150 - s->eaten * 2;
    return ms < 70 ? 70 : ms;
}

#endif
