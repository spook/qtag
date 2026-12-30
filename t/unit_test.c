/* unit_test.c: tagname, vocab and tagfile tests (no GUI). */
#define _GNU_SOURCE
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../src/fuzzydate.h"
#include "../src/index.h"
#include "../src/layout.h"
#include "../src/naming.h"
#include "../src/policy.h"
#include "../src/state.h"
#include "../src/tagfile.h"
#include "../src/tagname.h"
#include "../src/vocab.h"

static int fails = 0;
static int tests = 0;

/* TAP-style check. */
static void ok(int cond, const char* name) {
    printf("%s %d - %s\n", cond ? "ok" : "not ok", ++tests, name);
    if (!cond)
        fails++;
}

/* normalize(in) == want (NULL means rejected)? */
static void norm(const char* in, const char* want) {
    char* r    = tag_normalize(in);
    char* name = g_strdup_printf("normalize \"%s\" -> %s", in, want ? want : "(reject)");
    ok(want ? (r && !strcmp(r, want)) : r == NULL, name);
    g_free(name);
    g_free(r);
}

/* render(pattern, date, serial, slug, ext) == want? */
static void rend(const Naming* n,
                 const char*   date,
                 const char*   serial,
                 const char*   slug,
                 const char*   ext,
                 const char*   want) {
    NDate d;
    ndate_parse(date, &d);
    char* r    = naming_render(n, &d, serial, slug, ext);
    char* name = g_strdup_printf("render %s -> %s (got %s)", date ? date : "no date", want, r);
    ok(!strcmp(r, want), name);
    g_free(name);
    g_free(r);
}

/* rel reads back as serial / slug / ext with the given file-name and folder dates? */
static void readback(const Naming* n,
                     const char*   rel,
                     const char*   serial,
                     const char*   slug,
                     const char*   ext,
                     int           fprec,
                     int           dprec) {
    NameParts p;
    int       m    = naming_match(n, rel, &p);
    char*     name = g_strdup_printf("read back %s", rel);
    ok(m && !g_strcmp0(p.serial, serial) && !g_strcmp0(p.slug, slug) && !g_strcmp0(p.ext, ext) &&
           p.fdate.prec == fprec && p.ddate.prec == dprec,
       name);
    g_free(name);
    naming_parts_clear(&p);
}

/* naming_check(rel, date) gives st and (for a move) target? */
static void
nchk(const Naming* n, const char* rel, const char* date, int expl, int ud, int uf, NameCheck st, const char* target) {
    char*     t    = NULL;
    NameCheck r    = naming_check(n, rel, date, expl, ud, uf, NULL, &t, NULL);
    char*     name = g_strdup_printf("check %s (%s) -> %d %s (got %d %s)",
                                 rel,
                                 date ? date : "-",
                                 st,
                                 target ? target : "",
                                 r,
                                 t ? t : "");
    ok(r == st && !g_strcmp0(t, target), name);
    g_free(name);
    g_free(t);
}

/* Is the pattern refused, with err mentioning what? */
static void nbad(const char* pattern, const char* what) {
    char    err[300] = "";
    Naming* n        = naming_new(pattern, NULL, err, sizeof err);
    char*   name     = g_strdup_printf("pattern %s refused (%s)", pattern, err);
    ok(!n && strstr(err, what), name);
    g_free(name);
    naming_free(n);
}

/* The naming pattern: render, read back, check, refuse. */
static void naming_tests(void) {
    NDate d;
    ok(ndate_parse("2019-05-11T12:53:31+02:00", &d) == 6 && d.v[6] == 31, "date with a zone: to the second");
    ok(ndate_parse("2019:05:11 12:53:31", &d) == 6, "EXIF date");
    ok(ndate_parse("2019-05-11T12:53-07:00", &d) == 5 && d.v[5] == 53, "zone after the minutes is not seconds");
    ok(ndate_parse("0000:00:00 00:00:00", &d) == 0, "blank EXIF date: none");
    ok(ndate_parse("2019-02-30", &d) == 2, "no such day: to the month");
    ok(ndate_parse("1979", &d) == 1 && ndate_parse("", &d) == 0 && ndate_parse(NULL, &d) == 0, "year; empty");

    char    err[300] = "";
    Naming* n        = naming_new("%Y/%Y%m%d/%Y%m%d-{serial}-{slug}.{ext}", NULL, err, sizeof err);
    ok(n && naming_on(n) && naming_dir_dated(n) && naming_file_dated(n), "a day-folder pattern compiles");
    rend(n, "2019-05-11 12:53:31", "125331", "img", "jpg", "2019/20190511/20190511-125331-img.jpg");
    rend(n, "1979-06-12", NULL, "scan-009406-p1", "jpg", "1979/19790612/19790612-scan-009406-p1.jpg");
    rend(n, "1979-08", NULL, "scan-009414-p1", "jpg", "1979/1979-undated/197908-scan-009414-p1.jpg");
    rend(n, "1979", NULL, "scan-008258-p1", "jpg", "1979/1979-undated/1979-scan-008258-p1.jpg");
    rend(n, NULL, NULL, "scan-006100-p4", "jpg", "undated/scan-006100-p4.jpg");
    rend(n, NULL, "000423", "scan", "jpg", "undated/000423-scan.jpg");
    rend(n, "2019-07-30", NULL, NULL, "jpg", "2019/20190730/20190730.jpg");
    rend(n, "2019-07-30", NULL, "file1", NULL, "2019/20190730/20190730-file1");
    readback(n, "2019/20190511/20190511-125331-img.jpg", "125331", "img", "jpg", 3, 3);
    readback(n, "2019/20190730/20190730-file1.jpg", NULL, "file1", "jpg", 3, 3);
    readback(n, "1979/19790612/19790612-scan-009406-p1.jpg", NULL, "scan-009406-p1", "jpg", 3, 3);
    readback(n, "1979/1979-undated/197908-scan-009414-p1.jpg", NULL, "scan-009414-p1", "jpg", 2, 1);
    readback(n, "1979/1979-undated/1979-scan-008258-p1.jpg", NULL, "scan-008258-p1", "jpg", 1, 1);
    readback(n, "undated/scan-006100-p4.jpg", NULL, "scan-006100-p4", "jpg", 0, 0);
    readback(n, "2019/20190511/IMG_1234.JPG", NULL, "IMG_1234", "JPG", 0, 3);
    NameParts p;
    ok(!naming_match(n, "misc/screenshots/20240220-184312-screenshot.png", &p), "misc/ does not fit");
    ok(!naming_match(n, "2019/20191399/x.jpg", &p), "a folder that is no date does not fit");

    nchk(n, "2019/20190511/20190511-125331-img.jpg", "2019-05-11 12:53:31", 0, 1, 1, NC_OK, NULL);
    nchk(n, "2019/20190511/20190511-125331-img.jpg", NULL, 0, 1, 1, NC_OK, NULL);
    nchk(n, "1979/1979-undated/197908-scan.jpg", "1979-08-15", 0, 1, 1, NC_FIX, "1979/19790815/19790815-scan.jpg");
    nchk(n, "1979/19790612/19790612-scan.jpg", "1979", 0, 1, 1, NC_OK, NULL); /* the path knows more and agrees */
    nchk(n, "undated/scan.jpg", "1980-01-06", 0, 1, 1, NC_FIX, "1980/19800106/19800106-scan.jpg");
    nchk(n, "2019/20190512/20190511-x.jpg", "2019-05-11", 0, 1, 1, NC_FIX, "2019/20190511/20190511-x.jpg");
    nchk(n, "2019/20190511/20190511-x.jpg", "2012-03-21", 0, 1, 1, NC_CONFLICT, "2012/20120321/20120321-x.jpg");
    nchk(n, "2019/20190511/20190511-x.jpg", "2012-03-21", 1, 1, 1, NC_FIX, "2012/20120321/20120321-x.jpg");
    nchk(n, "2019/20190511/20190511-x.jpg", "2012-03-21", 1, 0, 1, NC_FIX, "2019/20190511/20120321-x.jpg");
    nchk(n, "2019/20190511/20190511-x.jpg", "2012-03-21", 1, 1, 0, NC_FIX, "2012/20120321/20190511-x.jpg");
    nchk(n, "2019/20190511/20190511-x.jpg", "1979-08", 1, 1, 1, NC_FIX, "1979/1979-undated/197908-x.jpg");
    nchk(n, "misc/x.jpg", "2019-05-11", 1, 1, 1, NC_UNKNOWN, NULL);
    naming_free(n);

    n = naming_new("%Y/%Y%m%d-%H.%M.%S-{slug}.{ext}", "sans-date", err, sizeof err);
    ok(n && naming_dir_dated(n) && naming_file_dated(n), "pattern with a time compiles");
    rend(n, "2019-05-11 12:53:31", NULL, "x", "jpg", "2019/20190511-12.53.31-x.jpg");
    rend(n, "2019-05-11 12:53", NULL, "x", "jpg", "2019/20190511-12.53-x.jpg");
    rend(n, "2019-05-11", NULL, "x", "jpg", "2019/20190511-x.jpg");
    rend(n, NULL, NULL, "x", "jpg", "sans-date/x.jpg");
    readback(n, "2019/20190511-12.53.31-x.jpg", NULL, "x", "jpg", 6, 1);
    readback(n, "2019/20190511-125331-x.jpg", NULL, "125331-x", "jpg", 3, 1);
    naming_free(n);

    n = naming_new("photos/{slug}.{ext}", NULL, err, sizeof err);
    ok(n && !naming_dir_dated(n) && !naming_file_dated(n), "no date anywhere: both boxes would be dimmed");
    naming_free(n);
    n = naming_new("  ", NULL, err, sizeof err);
    ok(n && !naming_on(n), "empty pattern: off");
    naming_free(n);
    nbad("%Y/%Y%m%d-%H%M%S-{slug}.{ext}", "separator");
    nbad("%Y/%Y%m%d{serial}-{slug}.{ext}", "separator");
    nbad("%Y/{slug}/%d.{ext}", "only be in the file name");
    nbad("%Y/%Y%m%d-{slug}", "needs {slug} and {ext}");
    nbad("%Y/%q-{slug}.{ext}", "not supported");
    nbad("%Y/{name}.{ext}", "unknown token");
    nbad("/%Y/{slug}.{ext}", "relative");
    nbad("%Y//{slug}.{ext}", "empty");
    nbad("%Y/%d%m-{slug}.{ext}", "year, month, day");
    ok(!naming_new(NAMING_DEFAULT_PATTERN, "a/b", err, sizeof err), "undated-string with a / refused");

    /* the default pattern: year folder, then month-day */
    n = naming_new(NAMING_DEFAULT_PATTERN, NULL, err, sizeof err);
    rend(n, "2019-05-11 12:53:31", "125331", "img", "jpg", "2019/0511/20190511-125331-img.jpg");
    rend(n, "1979-08", NULL, "scan", "jpg", "1979/undated/197908-scan.jpg");
    rend(n, "1979", NULL, "scan", "jpg", "1979/undated/1979-scan.jpg");
    rend(n, NULL, NULL, "scan", "jpg", "undated/scan.jpg");
    readback(n, "2019/0511/20190511-125331-img.jpg", "125331", "img", "jpg", 3, 3);
    /* the smart reader: the old day-folder layout, camera names */
    readback(n, "2019/20190511/20190511-125331-img.jpg", "125331", "img", "jpg", 3, 3);
    readback(n, "1979/1979-undated/197908-scan-009414-p1.jpg", NULL, "scan-009414-p1", "jpg", 2, 1);
    readback(n, "undated/IMG_20190511_125331.JPG", "125331", "IMG", "JPG", 3, 0);
    readback(n, "undated/PXL_2019-05-11 12.53.31_party.jpg", NULL, "PXL-party", "jpg", 6, 0);
    readback(n, "undated/19790000-scan.jpg", NULL, "scan", "jpg", 1, 0);
    readback(n, "undated/19790800-scan.jpg", NULL, "scan", "jpg", 2, 0);
    readback(n, "undated/0042-g.jpg", "0042", "g", "jpg", 0, 0);         /* year 42: a serial, not a date */
    readback(n, "undated/125331-img.jpg", "125331", "img", "jpg", 0, 0); /* year 1253: a serial */
    readback(n, "undated/12345678-x.jpg", "12345678", "x", "jpg", 0, 0);
    readback(n, "undated/19791301-x.jpg", "19791301", "x", "jpg", 0, 0);             /* month 13: a serial */
    readback(n, "undated/20190511-27.05.06-x.jpg", NULL, "27.05.06-x", "jpg", 3, 0); /* hour 27: not a time */
    readback(n, "undated/trip2019.jpg", NULL, "trip2019", "jpg", 0, 0);              /* inside a word */
    readback(n, "undated/DSC_1234.JPG", NULL, "DSC_1234", "JPG", 0, 0);
    readback(n, "2019/0511/x-20190511-200512-y.jpg", "200512", "x-y", "jpg", 3, 3); /* only the first number */
    ok(!naming_match(n, "2019/hawaii/x.jpg", &p), "a folder that is not a date: not read");
    nchk(n,
         "2019/20190511/20190511-125331-img.jpg",
         "2019-05-11",
         0,
         1,
         1,
         NC_FIX,
         "2019/0511/20190511-125331-img.jpg");
    nchk(n, "undated/IMG_20190511_125331.JPG", NULL, 0, 1, 1, NC_FIX, "2019/0511/20190511-125331-img.jpg");
    nchk(n, "2019/0511/20190511-Party.JPEG", "2019-05-11", 0, 1, 1, NC_FIX, "2019/0511/20190511-party.jpg");
    nchk(n, "2019/0511/20190511-clip.MPEG", "2019-05-11", 0, 1, 1, NC_FIX, "2019/0511/20190511-clip.mpg");
    nchk(n, "2019/0511/20190511-scan.tiff", "2019-05-11", 0, 1, 1, NC_FIX, "2019/0511/20190511-scan.tif");
    char* t = NULL;
    char* w = NULL;
    naming_check(n, "2019/0511/20190511-Party.jpg", "2019-05-11", 0, 1, 1, NULL, &t, &w);
    ok(w && !strcmp(w, "case"), "reason: case");
    g_free(t);
    g_free(w);
    naming_check(n, "2019/0511/20190511-party.JPG", "2019-05-11", 0, 1, 1, NULL, &t, &w);
    ok(w && !strcmp(w, "extension"), "reason: extension");
    g_free(t);
    g_free(w);
    naming_check(n, "2019/0511/20190511-party.png", "2019-05-11", 0, 1, 1, "jpg", &t, &w);
    ok(t && !strcmp(t, "2019/0511/20190511-party.jpg") && !strcmp(w, "format"), "conversion: new extension");
    g_free(t);
    g_free(w);
    ok(naming_format_allowed(n, "JPEG") && !naming_format_allowed(n, "png"), "allowed formats: jpg only by default");
    naming_free(n);

    char* f = g_build_filename(g_get_tmp_dir(), "qtag-naming-test.cfg", NULL);
    g_file_set_contents(f,
                        "[naming]\n"
                        "leave-alone = misc, scans/*/raw\n"
                        "slug-case = title\n"
                        "ext-style = lower\n"
                        "allowed-formats = jpg, PNG, tiff\n"
                        "jpeg-quality = 85\n",
                        -1,
                        NULL);
    n = naming_load(f, err, sizeof err);
    ok(n && naming_jpeg_quality(n) == 85, "options read");
    ok(n && naming_format_allowed(n, "png") && naming_format_allowed(n, "tif") && !naming_format_allowed(n, "bmp"),
       "allowed formats as listed (spellings folded)");
    nchk(n, "misc/20190511-x.jpg", "2019-05-11", 0, 1, 1, NC_LEFT, NULL);
    nchk(n, "scans/1979/raw/x.jpg", "2019-05-11", 0, 1, 1, NC_LEFT, NULL);
    nchk(n, "miscellany/x.jpg", "2019-05-11", 0, 1, 1, NC_UNKNOWN, NULL);
    nchk(n,
         "undated/waldo canyon_fire.JPEG",
         "2012-06-29",
         0,
         1,
         1,
         NC_FIX,
         "2012/0629/20120629-Waldo Canyon_Fire.jpeg");
    naming_free(n);
    g_file_set_contents(f,
                        "[naming]\n"
                        "slug-case = shouty\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "slug-case"), "bad slug-case refused");
    g_file_set_contents(f,
                        "[naming]\n"
                        "preferred-format = gif\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "jpg, png or tif"), "preferred-format gif refused");
    g_file_set_contents(f,
                        "[naming]\n"
                        "preferred-format = PNG\n",
                        -1,
                        NULL);
    n = naming_load(f, err, sizeof err);
    ok(n && !strcmp(naming_preferred_format(n), "png") && naming_format_allowed(n, "jpg") &&
           naming_format_allowed(n, "png") && !naming_format_allowed(n, "bmp"),
       "preferred-format png: png and jpg allowed");
    naming_free(n);
    g_file_set_contents(f,
                        "[naming]\n"
                        "preferred-format = tiff\n"
                        "allowed-formats = tif, png\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "must include jpg"), "JPEGs may not be converted");
    g_file_set_contents(f,
                        "[naming]\n"
                        "jpeg-quality = 120\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "jpeg-quality"), "bad quality refused");
    ok(ndate_parse("1499-01-01", &d) == 0 && ndate_parse("2201", &d) == 0, "years outside 1500-2200: no date");

    g_file_set_contents(f, policy_default_text(), -1, NULL);
    n = naming_load(f, err, sizeof err);
    ok(n && !strcmp(naming_pattern(n), NAMING_DEFAULT_PATTERN), "default config text: the default pattern");
    naming_free(n);
    g_file_set_contents(f,
                        "[groups]\n"
                        "People =\n",
                        -1,
                        NULL);
    n = naming_load(f, err, sizeof err);
    ok(n && !strcmp(naming_pattern(n), NAMING_DEFAULT_PATTERN), "no [naming]: the built-in pattern");
    naming_free(n);
    g_file_set_contents(f,
                        "[naming]\n"
                        "what = 1\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "unknown key"), "unknown [naming] key refused");
    g_file_set_contents(f,
                        "[naming]\n"
                        "pattern = %Y/%H%M-{slug}.{ext}\n",
                        -1,
                        NULL);
    ok(!naming_load(f, err, sizeof err) && strstr(err, "[naming]"), "bad pattern refused, naming the section");
    ok(naming_load(NULL, err, sizeof err) != NULL, "no file: the defaults");
    char perr[300] = "";
    ok(policy_parse(policy_default_text(), perr, sizeof perr) != NULL, "the tag policy reads past [naming]");
    g_unlink(f);
    g_free(f);
}

/* Entry point. */
int main(void) {
    naming_tests();
    norm("/Noella Novotny", "Noella Novotny");
    norm("  a   b  ", "a b");
    norm("#barn,", "barn");
    norm(
        "a\tb\n"
        "c",
        "a b c"); /* tabs and newlines become spaces */
    norm("", NULL);
    norm("///", NULL);
    norm(" , ; ", NULL);
    norm("St. Paul", "St. Paul");
    norm("Jos\xc3\xa9", "Jos\xc3\xa9");
    char* long_tag = g_strnfill(101, 'x');
    norm(long_tag, NULL);
    g_free(long_tag);
    norm("Critters / Dogs//Rex/", "Critters/Dogs/Rex");
    norm("/Critters/Dogs", "Critters/Dogs");
    GPtrArray* sp = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(sp, g_strdup("Dogs, critters, Rex"));
    g_ptr_array_add(sp, g_strdup("REX"));
    g_ptr_array_add(sp, g_strdup("barn"));
    ok(tags_split_commas(sp) == 1 && sp->len == 4 && !strcmp(sp->pdata[1], "critters") &&
           !strcmp(sp->pdata[2], "Rex") && !strcmp(sp->pdata[3], "barn"),
       "comma tag splits and dedupes");
    g_ptr_array_free(sp, TRUE);
    {
        const char* in[] =
            {"1987", "1987-6", "1987/06/05", "1987:06:05 14:30:09", "2001-02-30", "87", "June 1987", "1987-13", NULL};
        const char* want[] = {"1987", "1987-06", "1987-06-05", "1987-06-05T14:30:09", NULL, NULL, "1987-06", NULL};
        for (int i = 0; in[i]; i++) {
            char* r  = date_normalize(in[i]);
            char* nm = g_strdup_printf("date \"%s\" -> %s", in[i], want[i] ? want[i] : "(reject)");
            ok(want[i] ? (r && !strcmp(r, want[i])) : r == NULL, nm);
            g_free(nm);
            g_free(r);
        }
    }
    {
        const char* l[][2] = {
            {"1/2/26", "2026-01-02"},
            {"1/2/2026", "2026-01-02"},
            {"01/02/26", "2026-01-02"},
            {"13/1/26", "2026-01-13"},
            {"31/12/1999", "1999-12-31"},
            {"12/31/99", "1999-12-31"},
            {"6/1987", "1987-06"},
            {"6/87", "1987-06"},
            {"Mar 13 61", "1961-03-13"},
            {"Jun 5th 53", "1953-06-05"},
            {"June 5, 1987", "1987-06-05"},
            {"5 Jun 1987", "1987-06-05"},
            {"5th of June 1987", "1987-06-05"},
            {"1987 Jun 5", "1987-06-05"},
            {"Sept 3 1990", "1990-09-03"},
            {"Jun 1987", "1987-06"},
            {"June 87", "1987-06"},
            {"20260102", "2026-01-02"},
            {"1/2/26 3:45pm", "2026-01-02T15:45"},
            {"1/2/26 12:05 AM", "2026-01-02T00:05"},
            {"Mar 13 61 14:30:09", "1961-03-13T14:30:09"},
            {"1/2", NULL},
            {"2/30/26", NULL},
            {"13/13/26", NULL},
            {"1/2/226", NULL},
            {"Foo 5 1987", NULL},
            {"Jun 5", NULL},
            {"5 87 Jun", NULL},
            {"Jun 1987 3:00pm", NULL},
            {"1/2/26/4", NULL},
        };
        for (size_t i = 0; i < sizeof l / sizeof l[0]; i++) {
            char* r  = date_normalize(l[i][0]);
            char* nm = g_strdup_printf("date \"%s\" -> %s", l[i][0], l[i][1] ? l[i][1] : "(reject)");
            ok(l[i][1] ? (r && !strcmp(r, l[i][1])) : r == NULL, nm);
            g_free(nm);
            g_free(r);
        }
        char* m1 = date_merge("Jun 87", "1999-03-15");
        ok(m1 && !strcmp(m1, "1987-06-15"), "date_merge reads a loose date, keeps the day");
        g_free(m1);
    }
    {
        const char* c[][3] = {
            {"2007-00-00", "1999-03-15T10:20:30", "2007"},
            {"2007-06", "1999-03-15", "2007-06-15"},
            {"2007-06", "1999-03-15T10:20:30", "2007-06-15T10:20:30"},
            {"2007", "1999-03-15", "2007-03-15"},
            {"2007", "", "2007"},
            {"2007-06", "", "2007-06"},
            {"2007-06-00", "1999-03-15", "2007-06"},
            {"2007-06-20", "1999-03-15T10:20:30", "2007-06-20"},
            {"2007-06-20 08:00", "1999-03-15", "2007-06-20T08:00"},
            {"2007-00", "1999-03-15", "2007"},
            {"2007-06", "1999-03", "2007-06"},
            {"2007-06", "1999-03-31", NULL},
            {"2007-00-15", "1999-03-15", NULL},
            {"07-06", "1999-03-15", NULL},
            {"June", "1999-03-15", NULL},
        };
        for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
            char* r  = date_merge(c[i][0], c[i][1]);
            char* nm = g_strdup_printf("date_merge \"%s\" into \"%s\" -> %s",
                                       c[i][0],
                                       c[i][1],
                                       c[i][2] ? c[i][2] : "(reject)");
            ok(c[i][2] ? (r && !strcmp(r, c[i][2])) : r == NULL, nm);
            g_free(nm);
            g_free(r);
        }
    }
    ok(tag_same("Noella", "nOELLA"), "tag_same ignores case");
    ok(!tag_same("Noella", "Noela"), "tag_same spots spelling");

    vocab_reset();
    vocab_add("Noella Novotny");
    vocab_add("noella novotny");
    vocab_add("barn");
    ok(vocab_count("NOELLA NOVOTNY") == 2, "counts merge across case");
    char* c = vocab_canon("noella NOVOTNY");
    ok(c && !strcmp(c, "Noella Novotny"), "first spelling is canonical");
    g_free(c);
    ok(vocab_canon("zzz") == NULL, "unknown tag has no canon");
    vocab_remove("barn");
    vocab_remove("barn");
    ok(vocab_count("barn") == 0, "count floors at 0");
    vocab_prune_zero();
    ok(vocab_canon("barn") == NULL, "zero-count tag pruned");

    vocab_rename("noella novotny", "Noella Novak");
    {
        GPtrArray* r          = vocab_sorted(-1);
        int        old_listed = 0;
        for (guint i = 0; i < r->len; i++)
            if (!strcmp(r->pdata[i], "Noella Novotny"))
                old_listed++;
        ok(vocab_count("Noella Novak") == 2 && !old_listed, "rename moves count, old name unlisted");
        g_ptr_array_free(r, TRUE);
    }
    vocab_add("Noella Novotny");
    ok(vocab_count("Noella Novak") == 3, "late add of old name lands on new name");
    vocab_add("Zed");
    vocab_rename("zed", "Zed");
    c = vocab_canon("ZED");
    ok(c && !strcmp(c, "Zed"), "case-only rename updates spelling");
    g_free(c);
    vocab_add("Solo");
    vocab_rename("Solo", "Noella Novak");
    ok(vocab_count("noella novak") == 4, "merge adds counts");

    GPtrArray* s = vocab_sorted(-1);
    ok(s->len == 2 && !strcmp(s->pdata[0], "Noella Novak"), "sorted: most used first");
    g_ptr_array_free(s, TRUE);

    char path[] = "/tmp/qtag-unit-XXXXXX";
    int  fd     = g_mkstemp(path);
    close(fd);
    g_file_set_contents(path,
                        "zebra\n"
                        "  /Apple \n"
                        "banana\n"
                        "APPLE\n"
                        "\n"
                        "\xff\xfe\n",
                        -1,
                        NULL);
    vocab_reset();
    int n = tagfile_load(path);
    ok(n >= 3, "load reads unsorted, messy lines");
    GPtrArray* all   = vocab_sorted(-1);
    int        apple = 0;
    for (guint i = 0; i < all->len; i++)
        if (tag_same(all->pdata[i], "apple"))
            apple++;
    ok(apple == 1, "load folds case duplicates");
    g_ptr_array_free(all, TRUE);
    char err[100] = "";
    ok(tagfile_save(path, err, sizeof err) == 0, "save ok");
    char* txt = NULL;
    g_file_get_contents(path, &txt, NULL, NULL);
    ok(strstr(txt, "banana\n") && strstr(txt, "zebra\n") && strstr(txt, "Apple\n"), "saved all tags");
    ok(strstr(txt, "Apple") < strstr(txt, "banana") && strstr(txt, "banana") < strstr(txt, "zebra"), "saved sorted");
    g_free(txt);
    unlink(path);

    /* grid layout: 7 photos, 3 columns, rows 100 px, dividers 30 px */
    {
        Layout L;
        layout_build(&L, 7, NULL, 0, 3, 100, 30, NULL, 0);
        ok(L.nsec == 0 && L.nrows == 3 && L.height == 300, "layout file order: 3 rows, no dividers");
        ok(L.ord[4] == 4 && L.col[4] == 1 && L.row[4] == 1, "layout file order: photo 4 is row 1 col 1");
        ok(layout_vmove(&L, 4, 1) == 6 && layout_vmove(&L, 5, 1) == 6 && layout_vmove(&L, 1, -1) == 1,
           "vmove: short last row, top edge");
        long lo;
        long hi;
        layout_visible(&L, 100, 110, 150, &lo, &hi);
        ok(lo == 3 && hi == 5, "visible: only row 1");
        ok(layout_row_at(&L, 100, 250) == 2 && layout_row_at(&L, 100, 300) == -1, "row_at: inside and below");
        layout_free(&L);

        /* dates (by photo index): 0 and 3 on Oct 5th, 1 on Oct 4th, 2 unknown, 4 and 6 on Oct 6th, 5 on Oct 5th earlier
         */
        long long dk[7] = {20261005120000LL,
                           20261004090000LL,
                           0,
                           20261005130000LL,
                           20261006080000LL,
                           20261005080000LL,
                           20261006080000LL};
        layout_build(&L, 7, NULL, 0, 3, 100, 30, dk, 0);
        long want[7] = {1, 5, 0, 3, 4, 6, 2};
        int  same    = 1;
        for (int i = 0; i < 7; i++)
            same &= L.ord[i] == want[i];
        ok(same, "date order: by time, ties by file order, unknown last");
        ok(L.pos[2] == 6 && L.pos[1] == 0, "pos is the inverse of ord");
        ok(L.nsec == 4 && L.sec[0].day == 20261004 && L.sec[1].count == 3 && L.sec[3].day == 0,
           "four sections: Oct 4th, 5th, 6th, unknown");
        ok(L.sec[0].y == 0 && L.ry[0] == 30 && L.sec[1].y == 130 && L.ry[1] == 160 && L.height == 4 * 30 + 4 * 100,
           "dividers take 30 px, every day starts a new row");
        ok(layout_row_at(&L, 100, 140) == -1 && layout_row_at(&L, 100, 165) == 1, "a divider is not a row");
        ok(layout_vmove(&L, 0, 1) == 1 && layout_vmove(&L, 3, -1) == 0, "vmove between dates");
        layout_free(&L);
        ok(layout_date_key("2026-10-05 13:04:05") == 20261005130405LL &&
               layout_date_key("2026:10:05 13:04:05") == 20261005130405LL,
           "date key: full date and EXIF form");
        ok(layout_date_key("1985") == 19850000000000LL && layout_date_key("1985-06") == 19850600000000LL &&
               layout_date_key("2026-10-05T08:00:00") == 20261005080000LL,
           "date key: partial dates and T separator");
        ok(layout_date_key("") == 0 && layout_date_key("junk") == 0 && layout_date_key("2026-13-01") == 0 &&
               layout_date_key(NULL) == 0,
           "date key: rejects junk");
        long sub[3] = {0, 2, 5};
        layout_build(&L, 7, sub, 3, 3, 100, 30, dk, 0);
        ok(L.n == 3 && L.ord[0] == 5 && L.ord[1] == 0 && L.ord[2] == 2 && L.pos[1] == -1 && L.pos[2] == 2,
           "subset: only those photos, by date; others have pos -1");
        ok(L.nsec == 2 && L.sec[0].count == 2 && L.sec[1].day == 0, "subset: sections recounted");
        ok(layout_vmove(&L, -1, 1) == 0, "vmove from a hidden photo goes to the first shown");
        layout_free(&L);
        layout_build(&L, 0, NULL, 0, 3, 100, 30, NULL, 0);
        ok(L.nrows == 0 && layout_vmove(&L, 0, 1) == 0, "empty layout");
        layout_free(&L);
    }

    /* index file */
    {
        GString* g = g_string_new(NULL);
        index_csv_put(g, "a b/c.jpg");
        g_string_append_c(g, ',');
        index_csv_put(g, "x,\"y\".jpg");
        g_string_append_c(g, ',');
        index_csv_put(g, " lead");
        ok(!strcmp(g->str, "a b/c.jpg,\"x,\"\"y\"\".jpg\",\" lead\""), "csv quoting only when needed");
        GPtrArray* f = index_csv_split(g->str);
        ok(f && f->len == 3 && !strcmp(f->pdata[1], "x,\"y\".jpg") && !strcmp(f->pdata[2], " lead"),
           "csv split round trip");
        g_ptr_array_free(f, TRUE);
        ok(index_csv_split("\"open,") == NULL && index_csv_split("\"a\"b") == NULL, "csv rejects bad quoting");
        g_string_free(g, TRUE);

        char ipath[] = "/tmp/qtag-index-XXXXXX";
        int  ifd     = g_mkstemp(ipath);
        close(ifd);
        GPtrArray* rows = g_ptr_array_new_with_free_func(index_row_free);
        IndexRow*  r    = g_new0(IndexRow, 1);
        r->path         = g_strdup("sub dir/a, b.jpg");
        r->size         = 123;
        r->stamp        = g_strdup("1733420000.000000001");
        r->date         = g_strdup("1985-06");
        r->rating       = 4;
        char* tg[]      = {"People/Jane Doe", "barn", NULL};
        r->tags         = g_strdupv(tg);
        g_ptr_array_add(rows, r);
        char ierr[100] = "";
        ok(index_save(ipath, rows, ierr, sizeof ierr) == 0, "index save");
        char* itxt = NULL;
        g_file_get_contents(ipath, &itxt, NULL, NULL);
        ok(strstr(itxt, "\"sub dir/a, b.jpg\",123,1733420000.000000001,1985-06,4,,People/Jane Doe,barn\n") != NULL &&
               strstr(itxt, "date,rating,type,tag"),
           "index line is plain CSV, with the rating and the type");
        g_free(itxt);
        g_file_set_contents(ipath,
                            "# qtag photo index: path,size,changed,date,rating,tag,...\n"
                            "\"sub dir/a, b.jpg\",123,1733420000.000000001,1985-06,4,,People/Jane Doe,barn\n"
                            "nofields\n"
                            "b.jpg,-5,1,,,\n"
                            "c.jpg,7,1.2,,-1\n"
                            "d.jpg,7,1.2,,9,x\n",
                            -1,
                            NULL);
        int         bad = 0;
        GHashTable* t   = index_load(ipath, &bad);
        IndexRow*   a   = t ? g_hash_table_lookup(t, "sub dir/a, b.jpg") : NULL;
        IndexRow*   cr  = t ? g_hash_table_lookup(t, "c.jpg") : NULL;
        IndexRow*   dr  = t ? g_hash_table_lookup(t, "d.jpg") : NULL;
        ok(a && a->size == 123 && !strcmp(a->date, "1985-06") && a->rating == 4 && g_strv_length(a->tags) == 2 &&
               !strcmp(a->tags[1], "barn"),
           "index load");
        ok(cr && !*cr->date && cr->rating == -1 && g_strv_length(cr->tags) == 0 && bad == 2,
           "index load: no tags, rejected, bad lines skipped");
        ok(dr && dr->rating == 5, "index load: a rating beyond 5 is held at 5");
        g_hash_table_destroy(t);
        g_file_set_contents(ipath,
                            "# qtag photo index: path,size,changed,date,tag,tag,...\n"
                            "a.jpg,1,1.0,1999,barn\n",
                            -1,
                            NULL);
        t = index_load(ipath, &bad);
        ok(t && g_hash_table_size(t) == 0, "an index file from before the rating column is read as empty");
        g_hash_table_destroy(t);
        g_ptr_array_free(rows, TRUE);
        unlink(ipath);
        ok(index_load("/nonexistent/qtag-index.csv", NULL) == NULL, "missing index file");
    }

    /* remembered view */
    {
        char* tmp = g_dir_make_tmp("qtag-state-XXXXXX", NULL);
        g_setenv("XDG_STATE_HOME", tmp, TRUE);
        char* ph = NULL;
        int   gr = 7;
        ok(!state_load("/lib/a", &ph, &gr), "nothing remembered yet");
        state_save("/lib/a", "2019/img 01.jpg", 1);
        state_save("/lib/b", "x.jpg", 0);
        ok(state_load("/lib/a", &ph, &gr) && !strcmp(ph, "2019/img 01.jpg") && gr == 1, "library a remembered");
        g_free(ph);
        ok(state_load("/lib/b", &ph, &gr) && !strcmp(ph, "x.jpg") && gr == 0, "library b kept beside it");
        g_free(ph);
        ok(state_get_flag("sync-name", 1) == 1 && state_get_flag("sync-dir", 0) == 0, "flags: the default when unset");
        state_set_flag("sync-name", 0);
        ok(state_get_flag("sync-name", 1) == 0, "flag remembered");
        ok(state_load("/lib/a", &ph, &gr) && gr == 1, "a flag leaves the libraries alone");
        g_free(ph);
        char* spath = state_path();
        g_remove(spath);
        g_free(spath);
        char* sd = g_build_filename(tmp, "qtag", NULL);
        g_rmdir(sd);
        g_rmdir(tmp);
        g_free(sd);
        g_free(tmp);
    }

    /* tagging policy */
    {
        char    perr[200] = "";
        Policy* p         = policy_parse(policy_default_text(), perr, sizeof perr);
        ok(p && policy_ngroups(p) == 6 && policy_nrules(p) == 1 && policy_nsynonyms(p) == 1, "default policy parses");
        const GPtrArray* pls = policy_places(p);
        ok(pls && pls->len == 15 && !strcmp(pls->pdata[0], "~/Pictures/library") && !strcmp(pls->pdata[5], "~/Pics") &&
               !strcmp(pls->pdata[10], "~/Dropbox/Camera Uploads"),
           "default places, in order");
        Policy* p2 = policy_parse(
            "[places]\n"
            "/mnt/big photos =\n"
            "~/x =\n",
            perr,
            sizeof perr);
        ok(p2 && policy_places(p2)->len == 2 && !strcmp(policy_places(p2)->pdata[0], "/mnt/big photos"),
           "custom places");
        policy_free(p2);
        p2 = policy_parse(
            "[groups]\n"
            "People =\n",
            perr,
            sizeof perr);
        ok(p2 && !policy_places(p2), "no [places]: none");
        policy_free(p2);
        ok(tag_hides("Hidden") && tag_hides("hidden") && tag_hides("Hidden/People") && !tag_hides("Hidden Falls") &&
               !tag_hides("Places/Hidden"),
           "Hidden and what is under it hide a photo; other tags do not");
        ok(tag_hides("Hide") && tag_hides("hide/poorquality") && tag_hides("Hide/Xyz") && !tag_hides("Hideout") &&
               !tag_hides("Places/Hide"),
           "Hide and any reason under it hide a photo too");
        ok(!tag_hides("View") && !tag_hides("View/Kin") && !tag_hides("View/I0071"), "View/... does not");
        ok(tag_hide_reason("hide") && tag_hide_reason("Hide/Duplicate") && !tag_hide_reason("Hidden") &&
               !tag_hide_reason("Hidden/People"),
           "a reason to hide is Hide or under it, not the older Hidden");
        ok(policy_bare_group(p, "people") && policy_bare_group(p, "Events/Holidays") &&
               !policy_bare_group(p, "People/Jane Doe") && !policy_bare_group(p, "Barn"),
           "bare group tags, ignoring case");
        const char* rule = NULL;
        char*       r    = policy_rewrite(p, "events/christmas", 2026, &rule);
        ok(!strcmp(r, "Events/Holidays/Christmas/2026") && rule, "rewrite with the year");
        g_free(r);
        r = policy_rewrite(p, "Events/Christmas/Morning", 0, NULL);
        ok(!strcmp(r, "Events/Holidays/Christmas/Morning"), "rewrite without a date drops YYYY, keeps the rest");
        g_free(r);
        r = policy_rewrite(p, "critters/Dogs/Rex", 0, &rule);
        ok(!strcmp(r, "Animals/Dogs/Rex") && rule, "synonym, with what is under it");
        g_free(r);
        r = policy_rewrite(p, "Critters", 0, NULL);
        ok(!strcmp(r, "Animals") && policy_bare_group(p, r), "a synonym of a group is a bare group too");
        g_free(r);
        r = policy_synonym(p, "Crittersome", NULL);
        ok(!strcmp(r, "Crittersome"), "synonyms match whole parts only");
        g_free(r);
        r = policy_rewrite(p, "Events/Christmas Party", 2026, &rule);
        ok(!strcmp(r, "Events/Christmas Party") && !rule, "no rule: unchanged");
        g_free(r);
        policy_free(p);
        p = policy_parse(
            "[rewrite]\n"
            "A = X\n"
            "A/B = Y/YYYY\n",
            perr,
            sizeof perr);
        r = policy_rewrite(p, "a/b/c", 1999, NULL);
        ok(!strcmp(r, "Y/1999/c"), "the most specific rule wins");
        g_free(r);
        policy_free(p);
        ok(!policy_parse("[colours]\n"
                         "red =\n",
                         perr,
                         sizeof perr) &&
               strstr(perr, "unknown section"),
           "unknown section rejected");
        Policy* ph = policy_parse(
            "[groups]\n"
            "Hidden =\n"
            "People =\n",
            perr,
            sizeof perr);
        ok(ph && !policy_bare_group(ph, "hidden") && policy_bare_group(ph, "People"),
           "Hidden on its own is never a bare group");
        policy_free(ph);
        ph = policy_parse(
            "[groups]\n"
            "Hide =\n"
            "View =\n",
            perr,
            sizeof perr);
        ok(ph && !policy_bare_group(ph, "Hide") && !policy_bare_group(ph, "Hide/Duplicate") &&
               policy_bare_group(ph, "View"),
           "nor is Hide");
        policy_free(ph);
        ok(!policy_parse("[groups\n", perr, sizeof perr), "broken INI rejected");
        ok(!policy_parse("[rewrite]\n"
                         "A =\n",
                         perr,
                         sizeof perr) &&
               strstr(perr, "target"),
           "empty target rejected");
    }

    /* approximate dates, decades and ranges */
    {
        const char* in[][2] = {
            {"~1950", "~1950"},
            {"about 1950", "~1950"},
            {"circa Mar 1950", "~1950-03"},
            {"c1950", "~1950"},
            {"est. 1950", "~1950"},
            {"195X", "195X"},
            {"195e", "195E"},
            {"195XM", "195M"},
            {"195t", "195L"},
            {"1950s", "195X"},
            {"1950's", "195X"},
            {"late 1950's", "195L"},
            {"mid-1950s", "195M"},
            {"early 50s", "195E"},
            {"1950-1960", "1950-1960"},
            {"1950~1960", "1950-1960"},
            {"1950/1960", "1950-1960"},
            {"1950 - 1960", "1950-1960"},
            {"1950 to 1960", "1950-1960"},
            {"BET 1950 AND 1960", "1950-1960"},
            {"1950-60", "1950-1960"},
            {"1960-1950", "1950-1960"},
            {"1950-06-1951-03", "1950-06-1951-03"},
            {"~1950-1960", "~1950-1960"},
            {"1950-1950", "1950"},
            {"1950-06", "1950-06"},
            {"1950-12", "1950-12"},
            {"1950-06-05", "1950-06-05"},
            {"195", NULL},
            {"1955s", NULL},
            {"1950-30", NULL},
            {"1950-13", NULL},
            {"~", NULL},
            {NULL, NULL}};
        for (int i = 0; in[i][0]; i++) {
            char* r  = date_normalize(in[i][0]);
            char* nm = g_strdup_printf("fuzzy date \"%s\" -> %s", in[i][0], in[i][1] ? in[i][1] : "(reject)");
            ok(in[i][1] ? (r && !strcmp(r, in[i][1])) : r == NULL, nm);
            g_free(nm);
            g_free(r);
        }
        char  buf[24];
        char* lab = fuzzy_label("195L");
        ok(!strcmp(fuzzy_start("195L", buf, sizeof buf), "1950") && !strcmp(lab, "late 1950s"), "195L files under 1950");
        g_free(lab);
        ok(!strcmp(fuzzy_start("~1950-06", buf, sizeof buf), "1950-06") &&
               !strcmp(fuzzy_start("1950-06-1951-03", buf, sizeof buf), "1950-06") &&
               !strcmp(fuzzy_start("1950-06-05", buf, sizeof buf), "1950-06-05"),
           "start of approximate, range and exact dates");
        lab = fuzzy_label("1950-1960");
        ok(!strcmp(lab, "1950\u20131960"), "range label");
        g_free(lab);
        NDate nd;
        ok(ndate_parse("195M", &nd) == 1 && nd.v[1] == 1950 && ndate_parse("~1950-06", &nd) == 2 && nd.v[2] == 6 &&
               ndate_parse("1950-1960", &nd) == 1 && nd.v[1] == 1950,
           "file naming reads the earliest year or month of a fuzzy date");
        ok(layout_date_key("195E") < layout_date_key("195M") && layout_date_key("195M") < layout_date_key("195L") &&
               layout_date_key("1950") < layout_date_key("195E") && layout_date_key("195L") < layout_date_key("1958") &&
               layout_date_key("195M") > layout_date_key("1953") && layout_date_key("195M") < layout_date_key("1953-01"),
           "decade parts sort into the decade");
        ok(layout_date_key("~1950") > layout_date_key("1950") && layout_date_key("~1950") < layout_date_key("1950-01") &&
               layout_date_key("1950-1960") == layout_date_key("1950"),
           "approximate year groups after the plain year; a range sorts at its start");
        char* mg = date_merge("~1950", "2001-02-03");
        ok(mg && !strcmp(mg, "~1950"), "typed fuzzy date replaces the whole date");
        g_free(mg);
        mg = date_merge("1960-05-06", "195L");
        ok(mg && !strcmp(mg, "1960-05-06"), "typed exact date replaces a fuzzy one");
        g_free(mg);
    }

    printf("1..%d\n", tests);
    return fails ? 1 : 0;
}
