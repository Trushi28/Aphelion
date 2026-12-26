#include "mac.h"

int main(int argc, char** argv) {
    printf("hello from a macOS program\n");
    for (int i = 1; i < argc; ++i) printf("argument %d is %s\n", i, argv[i]);
    return argc - 1;
}
