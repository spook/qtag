/* xmp_test.c: round-trip test for xmp.c. Usage: xmp_test <scratch.jpg> */
#define _GNU_SOURCE
#include "../src/xmp.h"

// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../src/media.h"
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

/* Does the file hold this text? */
static int file_has(const char* path, const char* text) {
    char* s    = NULL;
    int   good = g_file_get_contents(path, &s, NULL, NULL) && strstr(s, text);
    g_free(s);
    return good;
}

/* Files whose tags live in a sidecar (name.ext.xmp): a video beside the scratch JPEG at jpg. */
static void sidecar_tests(const char* jpg) {
    char  err[128] = "";
    char* dir      = g_path_get_dirname(jpg);
    char* v        = g_build_filename(dir, "clip.MP4", NULL);
    char* side     = g_build_filename(dir, "clip.MP4.xmp", NULL);
    g_file_set_contents(v, "not really a video", -1, NULL);
    struct stat before;
    stat(v, &before);

    ok(media_kind(v) == MEDIA_VIDEO && media_kind(jpg) == MEDIA_JPEG && media_kind("a/b.CR2") == MEDIA_RAW &&
           media_kind("x.png") == MEDIA_IMAGE && media_kind("x.xmp") == MEDIA_NONE && media_kind("dir.mp4/x") == 0,
       "media kinds by extension");
    ok(media_uses_sidecar(v) && !media_uses_sidecar(jpg), "only non-JPEGs use sidecars");
    ok(tags_are(v, NULL, 0), "video without a sidecar reads as untagged");
    char* s0 = media_stamp(v, &before);

    char* t1[] = {"Places/Ireland", "People/Jane Doe"};
    ok(xmp_write_tags(v, t1, 2, err, sizeof err) == 0, "write tags: sidecar created");
    ok(g_file_test(side, G_FILE_TEST_EXISTS) && tags_are(v, t1, 2), "read back from the new sidecar");
    struct stat after;
    stat(v, &after);
    ok(after.st_size == before.st_size && after.st_mtim.tv_sec == before.st_mtim.tv_sec &&
           after.st_mtim.tv_nsec == before.st_mtim.tv_nsec,
       "the video itself is untouched");
    char* s1 = media_stamp(v, &after);
    ok(strcmp(s0, s1) != 0, "index stamp changes when only the sidecar changes");
    g_free(s0);
    g_free(s1);

    /* a sidecar as exiftool and digiKam write it: hierarchical list and other properties */
    g_file_set_contents(side,
                        "<?xpacket begin='\xEF\xBB\xBF' id='W5M0MpCehiHzreSzNTczkc9d'?>\n"
                        "<x:xmpmeta xmlns:x='adobe:ns:meta/'>\n"
                        "<rdf:RDF xmlns:rdf='http://www.w3.org/1999/02/22-rdf-syntax-ns#'>\n"
                        " <rdf:Description rdf:about='' xmlns:dc='http://purl.org/dc/elements/1.1/'>\n"
                        "  <dc:subject><rdf:Bag><rdf:li>Places/Ireland</rdf:li></rdf:Bag></dc:subject>\n"
                        " </rdf:Description>\n"
                        " <rdf:Description rdf:about='' xmlns:lr='http://ns.adobe.com/lightroom/1.0/'>\n"
                        "  <lr:hierarchicalSubject><rdf:Bag><rdf:li>Places|Ireland</rdf:li></rdf:Bag>"
                        "</lr:hierarchicalSubject>\n"
                        " </rdf:Description>\n"
                        " <rdf:Description rdf:about='' xmlns:xmpMM='http://ns.adobe.com/xap/1.0/mm/'>\n"
                        "  <xmpMM:PreservedFileName>VID_0001.mp4</xmpMM:PreservedFileName>\n"
                        " </rdf:Description>\n"
                        "</rdf:RDF>\n"
                        "</x:xmpmeta>\n"
                        "<?xpacket end='w'?>\n",
                        -1,
                        NULL);
    ok(tags_are(v, (char*[]){"Places/Ireland"}, 1), "reads an exiftool sidecar");
    char* t2[] = {"Places/US/CO/USAFA", "Events/Views"};
    ok(xmp_write_tags(v, t2, 2, err, sizeof err) == 0 && tags_are(v, t2, 2), "rewrite an exiftool sidecar");
    ok(file_has(side, "<rdf:li>Places|US|CO|USAFA</rdf:li>") && file_has(side, "<rdf:li>Events|Views</rdf:li>") &&
           !file_has(side, "Places|Ireland"),
       "lr:hierarchicalSubject kept in step");
    ok(file_has(side, "<xmpMM:PreservedFileName>VID_0001.mp4</xmpMM:PreservedFileName>"), "other properties kept");
    ok(retag_file(v, "Places/US/CO", "Places/US/Colorado", err, sizeof err) == 1 &&
           tags_are(v, (char*[]){"Places/US/Colorado/USAFA", "Events/Views"}, 2) &&
           file_has(side, "Places|US|Colorado|USAFA"),
       "rename a tag in a sidecar");

    ok(xmp_write_all(v, NULL, -1, "Fog rolling in", "2011-08-03", 1, err, sizeof err) == 0, "comment and date");
    XmpMeta m = {0};
    ok(xmp_read_meta(v, &m) == 0 && m.comment && !strcmp(m.comment, "Fog rolling in") && m.date &&
           !strcmp(m.date, "2011-08-03") && !m.taken,
       "read comment and date from the sidecar");
    xmp_meta_clear(&m);
    char*      date  = NULL;
    char*      taken = NULL;
    GPtrArray* a     = g_ptr_array_new_with_free_func(g_free);
    ok(xmp_read_index(v, a, &date, &taken) == 0 && a->len == 2 && date && !strcmp(date, "2011-08-03"),
       "index read: tags and date in one pass");
    g_ptr_array_free(a, TRUE);
    g_free(date);
    g_free(taken);

    ok(xmp_write_tags(v, NULL, 0, err, sizeof err) == 0 && tags_are(v, NULL, 0) &&
           !file_has(side, "hierarchicalSubject") && file_has(side, "PreservedFileName"),
       "clearing the tags keeps the sidecar and its other properties");
    unlink(side);
    unlink(v);
    ok(xmp_read_tags(v, NULL) != 0, "a missing file is an error, sidecar or not");
    char* k = g_build_filename(dir, "keep.MOV", NULL); /* left for 10-xmp.t to check with exiftool */
    g_file_set_contents(k, "x", -1, NULL);
    ok(xmp_write_all(k,
                     (char*[]){"Places/US/CO", "Haunts/Haunted Mines"},
                     2,
                     "a & b",
                     "2012-10-31",
                     1,
                     err,
                     sizeof err) == 0,
       "fresh sidecar with tags, comment and date");
    g_free(k);
    char* r1 = g_build_filename(dir, "rated.MOV", NULL); /* a sidecar with the rating, for 10-xmp.t */
    g_file_set_contents(r1, "x", -1, NULL);
    int rr = 0;
    ok(xmp_write_rated(r1, NULL, -1, NULL, NULL, 0, XMP_LIKE_STARS, err, sizeof err) == 0 &&
           xmp_read_full(r1, NULL, NULL, NULL, &rr) == 0 && rr == 4,
       "rating in a fresh sidecar");
    ok(xmp_write_all(r1, (char*[]){"Barn"}, 1, NULL, NULL, 0, err, sizeof err) == 0 &&
           xmp_read_full(r1, NULL, NULL, NULL, &rr) == 0 && rr == 4,
       "sidecar: tags written, rating kept");
    ok(xmp_write_rated(r1, NULL, -1, NULL, NULL, 0, -1, err, sizeof err) == 0 &&
           xmp_read_full(r1, NULL, NULL, NULL, &rr) == 0 && rr == -1,
       "sidecar: disliked");
    g_free(r1);
    g_free(dir);
    g_free(v);
    g_free(side);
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
    ok(xmp_write_all(p, t5, 2, "Rex & Zed, \"summer\"", "1987-06", 1, err, sizeof err) == 0, "write comment and date");
    XmpMeta m = {0};
    ok(xmp_read_meta(p, &m) == 0 && m.comment && !strcmp(m.comment, "Rex & Zed, \"summer\"") && m.date &&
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
    char* h1[] = {"Critters", "critters/Dogs/Rex", "Critters/Cats", "barn", "Crittersville"};
    xmp_write_tags(p, h1, 5, err, sizeof err);
    ok(retag_file(p, "CRITTERS", "Animals", err, sizeof err) == 1, "parent rename changes file");
    ok(tags_are(p, (char*[]){"Animals", "Animals/Dogs/Rex", "Animals/Cats", "barn", "Crittersville"}, 5),
       "parent rename carries every tag beneath it, not look-alikes");
    ok(retag_file(p, "Animals/Dogs", "Pets", err, sizeof err) == 1 &&
           tags_are(p, (char*[]){"Animals", "Pets/Rex", "Animals/Cats", "barn", "Crittersville"}, 5),
       "sub-parent rename");
    unsigned am;
    unsigned rm;
    ok(retag_apply(p, (char*[]){"new", "BARN"}, 2, (char*[]){"ANIMALS", "nothere"}, 2, &am, &rm, err, sizeof err) ==
               1 &&
           am == 1u && rm == 1u,
       "apply: add new, skip existing, remove one");
    ok(tags_are(p, (char*[]){"Pets/Rex", "Animals/Cats", "barn", "Crittersville", "new"}, 5), "apply result");
    ok(retag_apply(p, (char*[]){"new"}, 1, NULL, 0, &am, &rm, err, sizeof err) == 0, "apply: nothing to do");
    ok(xmp_write_all(p, NULL, -1, "meta only", "2000", 1, err, sizeof err) == 0 &&
           tags_are(p, (char*[]){"Pets/Rex", "Animals/Cats", "barn", "Crittersville", "new"}, 5),
       "n<0 leaves tags alone");
    xmp_write_all(p, (char*[]){"NOELLA", "barn"}, 2, "keep me", "2001-02-03T04:05:06", 1, err, sizeof err);

    /* the rating (xmp:Rating), the heart */
    int r = -9;
    ok(xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == 0, "no rating: 0");
    ok(xmp_write_rated(p, NULL, -1, NULL, NULL, 0, XMP_LIKE_STARS, err, sizeof err) == 0, "write a rating alone");
    ok(xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == 4 && xmp_rating_state(r) == 1, "read 4 stars: liked");
    ok(xmp_read_meta(p, &m) == 0 && m.rating == 4 && m.comment && !strcmp(m.comment, "keep me"),
       "rating in the meta; comment kept");
    xmp_meta_clear(&m);
    ok(tags_are(p, (char*[]){"NOELLA", "barn"}, 2), "tags kept");
    ok(xmp_write_all(p, (char*[]){"NOELLA", "barn", "x"}, 3, "keep me", "2001-02-03T04:05:06", 1, err, sizeof err) ==
               0 &&
           xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == 4,
       "a write that says nothing about the rating keeps it");
    ok(xmp_write_rated(p, NULL, -1, NULL, NULL, 0, -1, err, sizeof err) == 0 &&
           xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == -1 && xmp_rating_state(r) == -1,
       "-1: disliked (rejected)");
    ok(xmp_write_rated(p, NULL, -1, NULL, NULL, 0, 3, err, sizeof err) == 0 &&
           xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == 3 && xmp_rating_state(r) == 0,
       "3 stars: neither");
    ok(xmp_write_rated(p, NULL, -1, NULL, NULL, 0, 5, err, sizeof err) == 0 && xmp_rating_state(5) == 1 &&
           xmp_rating_state(2) == 0,
       "5 stars: liked");
    ok(xmp_write_rated(p, NULL, -1, NULL, NULL, 0, 0, err, sizeof err) == 0 &&
           xmp_read_full(p, NULL, NULL, NULL, &r) == 0 && r == 0,
       "0 removes the rating");
    ok(xmp_rating_for(1) == 4 && xmp_rating_for(-1) == -1 && xmp_rating_for(0) == 0, "state to rating");
    xmp_write_all(p, (char*[]){"NOELLA", "barn"}, 2, "keep me", "2001-02-03T04:05:06", 1, err, sizeof err);

    sidecar_tests(p);

    printf("1..%d\n", tests);
    return fails ? 1 : 0;
}
