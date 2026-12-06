/* fix_test.c: command line driver for fix.c. Usage: fix_test make|range|fix FILE */
#include <stdlib.h>
#include <string.h>
// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on

#include "../src/fix.h"

/* A 64x48 low-contrast picture with a yellow cast: R 90..190, G 80..170, B 40..110. */
static int make(const char* path) {
    struct jpeg_compress_struct c;
    struct jpeg_error_mgr       e;
    c.err = jpeg_std_error(&e);
    jpeg_create_compress(&c);
    FILE* fp = fopen(path, "wb");
    if (!fp)
        return 1;
    jpeg_stdio_dest(&c, fp);
    c.image_width      = 64;
    c.image_height     = 48;
    c.input_components = 3;
    c.in_color_space   = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, 95, TRUE);
    jpeg_start_compress(&c, TRUE);
    unsigned char row[64 * 3];
    while (c.next_scanline < c.image_height) {
        for (int x = 0; x < 64; x++) {
            int t          = (x * 100 / 63 + c.next_scanline * 100 / 47) / 2; /* 0..100 */
            row[x * 3]     = 90 + t;
            row[x * 3 + 1] = 80 + t * 9 / 10;
            row[x * 3 + 2] = 40 + t * 7 / 10;
        }
        JSAMPROW r = row;
        jpeg_write_scanlines(&c, &r, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    fclose(fp);
    return 0;
}

/* Decode to RGB (malloc'd), sizes out. */
static unsigned char* decode(const char* path, int* w, int* h) {
    struct jpeg_decompress_struct d;
    struct jpeg_error_mgr         e;
    d.err = jpeg_std_error(&e);
    jpeg_create_decompress(&d);
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    jpeg_stdio_src(&d, fp);
    jpeg_read_header(&d, TRUE);
    d.out_color_space = JCS_RGB;
    jpeg_start_decompress(&d);
    *w                = d.output_width;
    *h                = d.output_height;
    unsigned char* px = malloc((size_t)*w * *h * 3);
    while (d.output_scanline < d.output_height) {
        JSAMPROW r = px + (size_t)d.output_scanline * *w * 3;
        jpeg_read_scanlines(&d, &r, 1);
    }
    jpeg_finish_decompress(&d);
    jpeg_destroy_decompress(&d);
    fclose(fp);
    return px;
}

int main(int argc, char** argv) {
    if (argc < 3)
        return 2;
    if (!strcmp(argv[1], "make"))
        return make(argv[2]);
    int            w;
    int            h;
    unsigned char* px = decode(argv[2], &w, &h);
    if (!px)
        return 1;
    if (!strcmp(argv[1], "range")) { /* "w h rmin rmax gmin gmax bmin bmax" */
        int mn[3] = {255, 255, 255}, mx[3] = {0, 0, 0};
        for (int i = 0; i < w * h; i++)
            for (int c = 0; c < 3; c++) {
                int v = px[i * 3 + c];
                if (v < mn[c])
                    mn[c] = v;
                if (v > mx[c])
                    mx[c] = v;
            }
        printf("%d %d %d %d %d %d %d %d\n", w, h, mn[0], mx[0], mn[1], mx[1], mn[2], mx[2]);
        return 0;
    }
    if (!strcmp(argv[1], "fix")) {
        guint8 lut[3][256];
        if (!fix_levels_lut(px, w, h, w * 3, 3, lut)) {
            printf("nothing to do\n");
            return 3;
        }
        char err[200] = "";
        if (fix_file(argv[2], lut, "qtag: levels + white balance", FALSE, err, sizeof err) != 0) {
            fprintf(stderr, "%s\n", err);
            return 1;
        }
        return 0;
    }
    return 2;
}
