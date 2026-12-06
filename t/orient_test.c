/* orient_test.c: command line driver for orient.c. Usage: orient_test make|dims|read|rot FILE [DIR] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on

#include "../src/orient.h"

/* Write a 40x24 gradient JPEG (not a multiple of the 16 px block, to exercise trimming). */
static int make(const char* path) {
    struct jpeg_compress_struct c;
    struct jpeg_error_mgr       e;
    c.err = jpeg_std_error(&e);
    jpeg_create_compress(&c);
    FILE* fp = fopen(path, "wb");
    if (!fp)
        return 1;
    jpeg_stdio_dest(&c, fp);
    c.image_width      = 40;
    c.image_height     = 24;
    c.input_components = 3;
    c.in_color_space   = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_start_compress(&c, TRUE);
    unsigned char row[40 * 3];
    while (c.next_scanline < c.image_height) {
        for (int x = 0; x < 40; x++) {
            row[x * 3]     = x * 6;
            row[x * 3 + 1] = c.next_scanline * 10;
            row[x * 3 + 2] = 128;
        }
        JSAMPROW r = row;
        jpeg_write_scanlines(&c, &r, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    fclose(fp);
    return 0;
}

static int dims(const char* path) {
    struct jpeg_decompress_struct d;
    struct jpeg_error_mgr         e;
    d.err = jpeg_std_error(&e);
    jpeg_create_decompress(&d);
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return 1;
    jpeg_stdio_src(&d, fp);
    jpeg_read_header(&d, TRUE);
    printf("%u %u\n", d.image_width, d.image_height);
    jpeg_destroy_decompress(&d);
    fclose(fp);
    return 0;
}

int main(int argc, char** argv) {
    if (argc < 3)
        return 2;
    if (!strcmp(argv[1], "make"))
        return make(argv[2]);
    if (!strcmp(argv[1], "dims"))
        return dims(argv[2]);
    if (!strcmp(argv[1], "read")) {
        printf("%d\n", orient_read(argv[2]));
        return 0;
    }
    if (!strcmp(argv[1], "rot") && argc > 3) {
        char err[200] = "";
        if (orient_rotate(argv[2], atoi(argv[3]), err, sizeof err) != 0) {
            fprintf(stderr, "%s\n", err);
            return 1;
        }
        return 0;
    }
    return 2;
}
