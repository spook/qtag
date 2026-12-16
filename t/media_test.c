/* media_test.c: a video's size from its headers (media_video_size). */
#include <stdio.h>

#include "../src/media.h"

/* media_test FILE: prints "W H", or exits 1 when the size is not known. */
int main(int argc, char** argv) {
    int w = 0;
    int h = 0;
    if (argc < 2 || !media_video_size(argv[1], &w, &h))
        return 1;
    printf("%d %d\n", w, h);
    return 0;
}
