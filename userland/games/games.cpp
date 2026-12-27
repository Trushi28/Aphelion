#include "pacman.h"
#include "snake.h"

extern "C" {

unsigned games_snake_size() { return sizeof(Snake); }
void games_snake_begin(Snake* s, uint64_t seed) { snake_begin(s, seed); }
void games_snake_turn(Snake* s, int32_t way) { snake_turn(s, way); }
void games_snake_point(Snake* s, int32_t x, int32_t y) { snake_point(s, x, y); }
int32_t games_snake_step(Snake* s) { return snake_step(s); }
int32_t games_snake_pace(const Snake* s) { return snake_pace(s); }

unsigned games_pac_size() { return sizeof(Pacman); }
void games_pac_begin(Pacman* p, uint64_t seed) { pac_begin(p, seed); }
void games_pac_wish(Pacman* p, int32_t way) { pac_wish(p, way); }
int32_t games_pac_point(Pacman* p, int32_t x, int32_t y) { return pac_point(p, x, y); }
int32_t games_pac_tick(Pacman* p) { return pac_tick(p); }
char games_pac_map(int32_t x, int32_t y) { return pac_map(x, y); }

}
