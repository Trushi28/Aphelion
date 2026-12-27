#include "board.h"
#include "pacman.h"

enum { WIDE = 2 * PAC_W, HIGH = PAC_H + 1 };

static const Note CHOMP[2][1] = {{{300, 420, 55}}, {{420, 300, 55}}};
static const Note POWER[] = {{260, 520, 90}, {260, 520, 90}, {260, 780, 140}};
static const Note GULP[] = {{300, 1300, 260}};
static const Note PLANET[] = {{660, 660, 70}, {880, 880, 70}, {1100, 1100, 140}};
static const Note CAUGHT[] = {{620, 440, 180}, {520, 340, 180}, {400, 220, 220}, {220, 60, 380}};
static const Note ALL_EATEN[] = {{523, 523, 110}, {659, 659, 110}, {784, 784, 110}, {659, 659, 110}, {1046, 1046, 260}};
static const Note OPENS[] = {{392, 392, 130}, {523, 523, 130}, {659, 659, 130}, {784, 784, 200}, {0, 0, 40}, {659, 659, 120}, {784, 784, 320}};

static void walker(const struct PacWalker *w, const char *text, WORD colour) {
    const int x = (2 * pac_at_x(w) + PAC_TILE / 2) / PAC_TILE, y = (pac_at_y(w) + PAC_TILE / 2) / PAC_TILE;
    const char one[2][2] = {{text[0], 0}, {text[1], 0}};
    for (int i = 0; i < 2; ++i) put((x + i + WIDE) % WIDE, 1 + y, one[i], colour);
}

static void draw(const struct Pacman *p, int best, int rests) {
    static const WORD GHOSTS[PAC_GHOSTS] = {CORAL, PINK, AQUA, OLIVE};
    char line[80];
    for (int x = 0; x < WIDE; ++x) put(x, 0, " ", ON(BLACK, SILVER));
    snprintf(line, sizeof(line), " Score %d  Best %d", (int)p->score, best);
    put(0, 0, line, ON(BLACK, YELLOW));
    snprintf(line, sizeof(line), "Level %d  Lives %d ", (int)p->level, (int)p->lives);
    put(WIDE - (int)strlen(line), 0, line, ON(BLACK, WHITE));
    for (int y = 0; y < PAC_H; ++y)
        for (int x = 0; x < PAC_W; ++x) {
            const char c = pac_map(x, y);
            const int dot = p->dot[y][x];
            put(2 * x, 1 + y, c == '-' ? "--" : dot == 2 ? "()" : dot ? ". " : "  ", c == '#' ? ON(NAVY, BLUE) : c == '-' ? ON(BLACK, PINK) : ON(BLACK, dot == 2 ? WHITE : SILVER));
        }
    if (p->planet) put(2 * PAC_START_X, 1 + PAC_START_Y, "@@", ON(BLACK, LIME));
    if (p->state != PAC_CLEARED && p->state != PAC_DYING)
        for (int i = 0; i < PAC_GHOSTS; ++i) {
            const struct PacGhost *g = &p->ghost[i];
            if (g->mood == PAC_EYES || g->mood == PAC_ENTERS) walker(&g->at, "\"\"", ON(BLACK, WHITE));
            else if (g->scared) walker(&g->at, "~~", p->fright < 120 && p->fright / 12 % 2 ? ON(SILVER, RED) : ON(BLUE, WHITE));
            else walker(&g->at, "\"\"", ON(GHOSTS[i], BLACK));
        }
    static const char *const FACES[4] = {"\\/", " <", "/\\", "> "};
    const int shut = p->clock / 8 % 2 && p->state == PAC_RUNS;
    if (p->state == PAC_DYING) walker(&p->pac, p->clock < 40 ? "\\/" : p->clock < 80 ? "||" : "..", p->clock < 80 ? ON(YELLOW, BLACK) : ON(BLACK, YELLOW));
    else if (p->state != PAC_OVER) walker(&p->pac, shut ? "  " : FACES[p->pac.way], ON(YELLOW, BLACK));
    const char *title = rests ? "  Resting  " : p->state == PAC_WAITS ? "  Pacman  " : p->state == PAC_READY ? " Ready! " : p->state == PAC_CLEARED ? " All eaten! " : p->state == PAC_OVER ? "  Caught  " : NULL;
    if (!title) return;
    middle(13, title, CARD);
    if (rests || p->state == PAC_WAITS || p->state == PAC_OVER) middle(14, rests ? "  P goes on  " : p->state == PAC_WAITS ? "  An arrow key starts, Esc ends  " : "  Enter starts again  ", CARD);
}

int main(void) {
    static struct Pacman p;
    int best = 0, rests = 0, more = 1, bite = 0;
    if (!open_board(WIDE, HIGH, "Pacman")) return 1;
    pac_begin(&p, GetTickCount() | 1);
    for (DWORD last = GetTickCount(), changed = 1; more;) {
        for (int key; (key = next_key()) != 0; changed = 1) {
            const int way = way_of(key);
            if (key == VK_ESCAPE || key == 'Q') more = 0;
            else if (p.state == PAC_OVER) { if (key == VK_RETURN || key == VK_SPACE) pac_begin(&p, GetTickCount() | 1); }
            else if (key == 'P') rests = p.state != PAC_WAITS && !rests;
            else if (way >= 0) {
                if (p.state == PAC_WAITS) { last = GetTickCount(); PLAY(OPENS, 60); }
                rests = 0;
                pac_wish(&p, way);
            }
        }
        const int runs = p.state != PAC_WAITS && p.state != PAC_OVER && !rests;
        if (!runs) last = GetTickCount();
        while (runs && GetTickCount() - last >= 17) {
            last += 17;
            const int news = pac_tick(&p);
            changed = 1;
            if (news & PAC_CAUGHT) PLAY(CAUGHT, 90);
            else if (news & PAC_DONE) PLAY(ALL_EATEN, 80);
            else if (news & PAC_ATE_GHOST) PLAY(GULP, 80);
            else if (news & (PAC_ATE_PLANET | PAC_EXTRA)) PLAY(PLANET, 80);
            else if (news & PAC_ATE_POWER) PLAY(POWER, 70);
            else if (news & PAC_ATE_DOT) PLAY(CHOMP[bite ^= 1], 45);
        }
        if (p.score > best) best = p.score;
        if (changed) { draw(&p, best, rests); show(); changed = 0; }
        Sleep(10);
    }
    close_board();
    printf("pacman: best %d\n", best);
    return 0;
}
