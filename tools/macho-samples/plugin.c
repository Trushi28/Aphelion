#include "mac.h"

int extra_add(int a, int b);
static __thread int t_calls;
static int (*g_table[])(int, int) = { extra_add };

int plugin_run(int v) {
    ++t_calls;
    return g_table[0](v, 100) + t_calls;
}
