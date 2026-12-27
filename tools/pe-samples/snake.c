#include "board.h"
#include "snake.h"

enum { WIDE = 2 * SNAKE_W + 2, HIGH = SNAKE_H + 3 };

static const Note EATS[] = {{440, 560, 45}, {660, 880, 60}};
static const Note SHINES[] = {{660, 660, 60}, {830, 830, 60}, {990, 990, 60}, {1320, 1320, 130}};
static const Note FALLS[] = {{330, 220, 160}, {200, 70, 380}};

static void cell(int at, const char *text, WORD colour) {
    if (at != SNAKE_NONE) put(1 + 2 * (at % SNAKE_W), 2 + at / SNAKE_W, text, colour);
}

static void draw(const struct Snake *s, int best, int rests) {
    char line[64];
    for (int y = 0; y < HIGH; ++y)
        for (int x = 0; x < WIDE; ++x) put(x, y, " ", y && (y == 1 || y == HIGH - 1 || !x || x == WIDE - 1) ? ON(TEAL, WHITE) : ON(BLACK, SILVER));
    snprintf(line, sizeof(line), " Score %d   Best %d", (int)s->score, best);
    put(0, 0, line, ON(BLACK, YELLOW));
    snprintf(line, sizeof(line), "P rests, Esc ends ");
    put(WIDE - (int)strlen(line), 0, line, ON(BLACK, GRAY));
    cell(s->food, "()", ON(BLACK, CORAL));
    cell(s->star, "**", ON(BLACK, s->star_left % 2 ? WHITE : YELLOW));
    const int over = s->state == SNAKE_OVER;
    for (int i = s->length - 1; i > 0; --i) cell(snake_cell(s, i), "  ", ON(over ? SILVER : i % 2 ? GREEN : LIME, BLACK));
    cell(snake_cell(s, 0), s->way == SNAKE_LEFT ? ": " : s->way == SNAKE_RIGHT ? " :" : "''", ON(over ? SILVER : LIME, BLACK));
    const char *title = s->state == SNAKE_WAITS ? "  Snake  " : s->state == SNAKE_WON ? "  Nothing left to eat!  " : over ? "  That was it  " : rests ? "  Resting  " : NULL;
    if (!title) return;
    middle(5, title, CARD);
    middle(6, s->state == SNAKE_WAITS ? "  An arrow key starts  " : rests ? "  P goes on  " : "  Enter starts again  ", CARD);
}

int main(void) {
    static struct Snake s;
    int best = 0, rests = 0, more = 1;
    if (!open_board(WIDE, HIGH, "Snake")) return 1;
    snake_begin(&s, GetTickCount() | 1);
    for (DWORD last = GetTickCount(), changed = 1; more;) {
        for (int key; (key = next_key()) != 0; changed = 1) {
            const int way = way_of(key);
            if (key == VK_ESCAPE || key == 'Q') more = 0;
            else if (s.state >= SNAKE_OVER) { if (key == VK_RETURN || key == VK_SPACE) snake_begin(&s, GetTickCount() | 1); }
            else if (key == 'P') rests = s.state == SNAKE_RUNS && !rests;
            else if (way >= 0) { if (s.state == SNAKE_WAITS) last = GetTickCount(); rests = 0; snake_turn(&s, way); }
        }
        if (s.state != SNAKE_RUNS || rests) last = GetTickCount();
        while (GetTickCount() - last >= (DWORD)snake_pace(&s)) {
            last += (DWORD)snake_pace(&s);
            const int news = snake_step(&s);
            changed = 1;
            if (news & SNAKE_DIED) PLAY(FALLS, 90);
            else if (news & (SNAKE_STAR | SNAKE_FULL)) PLAY(SHINES, 70);
            else if (news & SNAKE_ATE) PLAY(EATS, 70);
        }
        if (s.score > best) best = s.score;
        if (changed) { draw(&s, best, rests); show(); changed = 0; }
        Sleep(10);
    }
    close_board();
    printf("snake: best %d\n", best);
    return 0;
}
