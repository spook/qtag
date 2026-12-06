/* xmp_test.c: round-trip test for xmp.c. Usage: xmp_test <scratch.jpg> */
#define _GNU_SOURCE
#include "../src/xmp.h"

// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on
#include <string.h>

#include "../src/retag.h"

static int fails = 0;
static int tests = 0;

/* TAP-style check. */
static void ok(int cond, const char* name) {
    printf("%s %d - %s\n", cond ? "ok" : "not ok", ++tests, name);
    if (!cond)
        fails++;
}

/* Write a small gradient JPEG. */
static void make_jpeg(const char* path) {
    struct jpeg_compress_struct c;
    struct jpeg_error_mgr       e;
    c.err = jpeg_std_error(&e);
    jpeg_create_compress(&c);
    FILE* fp = fopen(path, "wb");
    jpeg_stdio_dest(&c, fp);
    c.image_width      = 64;
    c.image_height     = 48;
    c.input_components = 3;
    c.in_color_space   = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_start_compress(&c, TRUE);
    unsigned char row[64 * 3];
    while (c.next_scanline < c.image_height) {
        for (int x = 0; x < 64; x++) {
            row[x * 3]     = x * 4;
            row[x * 3 + 1] = c.next_scanline * 5;
            row[x * 3 + 2] = 128;
        }
        JSAMPROW r = row;
        jpeg_write_scanlines(&c, &r, 1);
    }
    jpeg_finish_compress(&c);
    fclose(fp);
    jpeg_destroy_compress(&c);
}

/* Do the tags read from path equal want[0..n)? */
static int tags_are(const char* path, char** want, int n) {
    GPtrArray* a    = g_ptr_array_new_with_free_func(g_free);
    int        good = xmp_read_tags(path, a) == 0 && (int)a->len == n;
    for (int i = 0; good && i < n; i++)
        good = strcmp(a->pdata[i], want[i]) == 0;
    g_ptr_array_free(a, TRUE);
    return good;
}

/* Entry point. */
int main(int argc, char** argv) {
    char err[128] = "";
    if (argc < 2)
        return 2;
    const char* p = argv[1];
    make_jpeg(p);

    GPtrArray* a = g_ptr_array_new_with_free_func(g_free);
    ok(xmp_read_tags(p, a) == 0 && a->len == 0, "fresh jpeg has no tags");
    g_ptr_array_free(a, TRUE);

    char* t1[] = {"barn", "fall & winter", "<odd> \"q\""};
    ok(xmp_write_tags(p, t1, 3, err, sizeof err) == 0, "write 3 tags (no prior XMP)");
    ok(tags_are(p, t1, 3), "read back 3 tags incl. escapes");

    char* t2[] = {"pumpkin", "barn"};
    ok(xmp_write_tags(p, t2, 2, err, sizeof err) == 0, "rewrite with 2 tags (replace)");
    ok(tags_are(p, t2, 2), "read back 2 tags");

    ok(xmp_write_tags(p, NULL, 0, err, sizeof err) == 0, "clear all tags");
    ok(tags_are(p, NULL, 0), "no tags after clear");

    char* t3[] = {"again"};
    ok(xmp_write_tags(p, t3, 1, err, sizeof err) == 0, "write after clear");
    ok(tags_are(p, t3, 1), "read back after clear");

    char* t4[] = {"Noela", "barn", "noela"};
    xmp_write_tags(p, t4, 3, err, sizeof err);
    ok(retag_file(p, "NOELA", "Noella", err, sizeof err) == 1, "retag reports a change");
    char* w4[] = {"Noella", "barn"};
    ok(tags_are(p, w4, 2), "retag renames and dedupes case variants");
    ok(retag_file(p, "nothing", "x", err, sizeof err) == 0, "retag with no match changes nothing");
    ok(retag_file(p, "Noella", "Noella", err, sizeof err) == 0, "retag to identical spelling is a no-op");
    ok(retag_file(p, "noella", "NOELLA", err, sizeof err) == 1 && tags_are(p, (char*[]){"NOELLA", "barn"}, 2),
       "case-only retag");

    /* comment and date */
    char* t5[] = {"barn", "Critters/Dogs"};
    ok(xmp_write_all(p, t5, 2, "Tyler & Zed, \"summer\"", "1987-06", 1, err, sizeof err) == 0,
       "write comment and date");
    XmpMeta m = {0};
    ok(xmp_read_meta(p, &m) == 0 && m.comment && !strcmp(m.comment, "Tyler & Zed, \"summer\"") && m.date &&
           !strcmp(m.date, "1987-06"),
       "read comment and date back");
    ok(tags_are(p, t5, 2), "tags intact after meta write");
    xmp_meta_clear(&m);
    ok(xmp_write_tags(p, t3, 1, err, sizeof err) == 0, "tag-only rewrite");
    ok(xmp_read_meta(p, &m) == 0 && m.comment && m.date, "tag-only rewrite keeps comment and date");
    xmp_meta_clear(&m);
    ok(xmp_write_all(p, t3, 1, "second", "", 1, err, sizeof err) == 0, "replace comment, clear date");
    ok(xmp_read_meta(p, &m) == 0 && m.comment && !strcmp(m.comment, "second") && !m.date,
       "date removed, comment replaced");
    xmp_meta_clear(&m);
    ok(xmp_write_all(p, t3, 1, "", "", 1, err, sizeof err) == 0 && xmp_read_meta(p, &m) == 0 && !m.comment && !m.date,
       "clear both");
    xmp_meta_clear(&m);
    xmp_write_all(p, (char*[]){"NOELLA", "barn"}, 2, "keep me", "2001-02-03T04:05:06", 1, err, sizeof err);

    /* hierarchy rename and set edits */
    char* h1[] = {"Critters", "critters/Dogs/Tyler", "Critters/Cats", "barn", "Crittersville"};
    xmp_write_tags(p, h1, 5, err, sizeof err);
    ok(retag_file(p, "CRITTERS", "Animals", err, sizeof err) == 1, "parent rename changes file");
    ok(tags_are(p, (char*[]){"Animals", "Animals/Dogs/Tyler", "Animals/Cats", "barn", "Crittersville"}, 5),
       "parent rename carries every tag beneath it, not look-alikes");
    ok(retag_file(p, "Animals/Dogs", "Pets", err, sizeof err) == 1 &&
           tags_are(p, (char*[]){"Animals", "Pets/Tyler", "Animals/Cats", "barn", "Crittersville"}, 5),
       "sub-parent rename");
    unsigned am;
    unsigned rm;
    ok(retag_apply(p, (char*[]){"new", "BARN"}, 2, (char*[]){"ANIMALS", "nothere"}, 2, &am, &rm, err, sizeof err) ==
               1 &&
           am == 1u && rm == 1u,
       "apply: add new, skip existing, remove one");
    ok(tags_are(p, (char*[]){"Pets/Tyler", "Animals/Cats", "barn", "Crittersville", "new"}, 5), "apply result");
    ok(retag_apply(p, (char*[]){"new"}, 1, NULL, 0, &am, &rm, err, sizeof err) == 0, "apply: nothing to do");
    ok(xmp_write_all(p, NULL, -1, "meta only", "2000", 1, err, sizeof err) == 0 &&
           tags_are(p, (char*[]){"Pets/Tyler", "Animals/Cats", "barn", "Crittersville", "new"}, 5),
       "n<0 leaves tags alone");
    xmp_write_all(p, (char*[]){"NOELLA", "barn"}, 2, "keep me", "2001-02-03T04:05:06", 1, err, sizeof err);

    printf("1..%d\n", tests);
    return fails ? 1 : 0;
}
