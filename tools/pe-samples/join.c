#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *out;

static int add(const char *name) {
    char block[512];
    size_t n;
    FILE *in;
    if (name[0] == '@') {
        char word[260];
        int c, length = 0;
        in = fopen(name + 1, "r");
        if (!in) return 0;
        do {
            c = fgetc(in);
            if (c > ' ' && length < 259) {
                word[length++] = (char)c;
                continue;
            }
            word[length] = 0;
            if (length && !add(word)) return 0;
            length = 0;
        } while (c != EOF);
        fclose(in);
        return 1;
    }
    in = fopen(name, "rb");
    if (!in) {
        fprintf(stderr, "join: cannot read %s\n", name);
        return 0;
    }
    while ((n = fread(block, 1, sizeof(block), in)) != 0) fwrite(block, 1, n, out);
    fclose(in);
    return 1;
}

int main(int argc, char **argv) {
    int i;
    if (argc > 2 && !strcmp(argv[1], "--fail")) {
        printf("join: %s\n", argv[2]);
        return 3;
    }
    if (argc < 3) return 2;
    out = fopen(argv[1], "wb");
    if (!out) return 4;
    for (i = 2; i < argc; i++)
        if (!add(argv[i])) return 5;
    if (fclose(out)) return 6;
    printf("joined %d into %s\n", argc - 2, argv[1]);
    return 0;
}
