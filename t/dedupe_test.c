/* dedupe_test.c: prints the picture key and hash of a file. Usage: dedupe_test hash FILE */
#include "../src/dedupe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Entry point. */
int main(int argc, char** argv) {
    if (argc != 3 || strcmp(argv[1], "hash"))
        return 2;
    char* k = dedupe_key(argv[2]);
    char* h = dedupe_hash(argv[2]);
    printf("%s %s\n", k ? k : "-", h ? h : "-");
    return 0;
}
