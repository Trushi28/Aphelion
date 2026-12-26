#include "mac.h"

int not_in_any_library(int);
int main(int argc, char** argv) {
    (void)argv;
    printf("this line comes first\n");
    fflush(stdout);
    return argc > 1 ? not_in_any_library(1) : 0;
}
