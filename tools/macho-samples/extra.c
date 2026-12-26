#include "mac.h"

static __thread int t_count = 40;
static __thread char t_text[32] = "from the library";
static int g_started;
int extra_value = 1234;
int* extra_pointer = &extra_value;

__attribute__((constructor)) static void start(int argc, char** argv, char** env, char** apple) {
    g_started = argc > 0 && argv[0] && env && apple[0] && strncmp(apple[0], "executable_path=", 16) == 0 ? 7 : -1;
}
__attribute__((destructor)) static void end(void) {
    const char* note = getenv("EXTRA_NOTE");
    if (note) printf("the library ended (%s)\n", note);
}

int extra_started(void) { return g_started; }
int extra_count(void) { return ++t_count; }
const char* extra_text(void) { return t_text; }
int extra_add(int a, int b) { return a + b; }
__attribute__((weak)) const char* extra_choice(void) { return "library"; }
const char* extra_chosen(void) { return extra_choice(); }
