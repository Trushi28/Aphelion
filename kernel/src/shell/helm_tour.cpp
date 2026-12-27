#include <cosmos/helm.hpp>

namespace helm {

namespace {

struct Lesson {
    const char* about;
    const char* type;
    const char* need;
};

constexpr Lesson LESSONS[] = {
    {"Commands are plain words, and | hands the result of one to the next. Write a note:", "say remember the milk | write ram:/note", "write"},
    {"A listing is a table, and every row has a number. List the ram realm:", "list ram:/", "list"},
    {"@ and a number means that row of the last table. Read the note by its number:", "read @2", "@"},
    {"Tables can be sorted, cut and filtered by column. The five biggest programs:", "list " HELM_PROGRAMS " | order size down: yes | first 5", "order"},
    {"'that' is the last result, so nothing has to run twice. Draw it:", "that | bars size", "bars"},
    {"Now delete the note.", "delete ram:/note", "delete"},
    {"That was a mistake? Take it back. This works for write, copy and move too:", "undo", "undo"},
    {"Sums start with = and know sizes, times and percentages:", "= 3GiB / 700MiB", "="},
    {"A { block } holds commands. Run one for each round, or for each row with 'each':", "repeat 3 { say round @it }", "repeat"},
    {"Teach the shell a word of your own. It is kept on the disk:", "teach greet who { say hello @who }", "teach"},
    {"And use it:", "greet world", "greet"},
};

constexpr u32 LESSON_COUNT = sizeof(LESSONS) / sizeof(LESSONS[0]);

bool same(const char* a, const char* b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

bool holds(const char* text, const char* part) {
    for (; *text; ++text) {
        u32 k = 0;
        while (part[k] && text[k] == part[k]) ++k;
        if (!part[k]) return true;
    }
    return false;
}

void show(Writer& w, u32 at) {
    w.put('\n');
    w.rgb(palette::MIST);
    w.str("  ");
    w.num(at + 1);
    w.str(" of ");
    w.num(LESSON_COUNT);
    w.str("  ");
    w.reset();
    w.str(LESSONS[at].about);
    w.str("\n      ");
    w.rgb(palette::ICE);
    w.str(LESSONS[at].type);
    w.reset();
    w.put('\n');
}

int cmd_tour(Shell& sh, Io& io, u32 argc, char** argv) {
    if (argc == 2 && same(argv[1], "stop")) {
        sh.lesson = 0;
        return 0;
    }
    if (argc != 1) { print_error(io, "usage: tour [stop]"); return 2; }
    sh.keep_nothing = true;
    sh.lesson = 1;
    io.out.str("  A short tour. Type what is shown, or anything else in between; tour stop ends it.\n");
    show(io.out, 0);
    return 0;
}

constexpr Command COMMANDS[] = {
    {"tour", "tour [stop]", "learn the shell by typing, in eleven small steps", &cmd_tour},
};

constexpr Table TABLE{"learning", COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0])};

}

void tour_after(Shell& sh, Writer& w, const char* line) {
    if (!sh.lesson || sh.status != 0 || !holds(line, LESSONS[sh.lesson - 1].need)) return;
    if (sh.lesson == LESSON_COUNT) {
        sh.lesson = 0;
        w.rgb(palette::MINT);
        w.str("\n  That is the whole tour. ");
        w.reset();
        w.str("help lists every command, and help syntax the rules.\n");
        return;
    }
    show(w, sh.lesson++);
}

void register_tour_commands() { register_table(&TABLE); }

}
