/* unit_test.c: tagname, vocab and tagfile tests (no GUI). */
#define _GNU_SOURCE
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../src/index.h"
#include "../src/layout.h"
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

/* Entry point. */
int main(void) {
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
        const char* want[] = {"1987", "1987-06", "1987-06-05", "1987-06-05T14:30:09", NULL, NULL, NULL, NULL};
        for (int i = 0; in[i]; i++) {
            char* r  = date_normalize(in[i]);
            char* nm = g_strdup_printf("date \"%s\" -> %s", in[i], want[i] ? want[i] : "(reject)");
            ok(want[i] ? (r && !strcmp(r, want[i])) : r == NULL, nm);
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
        layout_build(&L, 7, NULL, 0, 3, 100, 30, NULL);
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
        layout_build(&L, 7, NULL, 0, 3, 100, 30, dk);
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
        layout_build(&L, 7, sub, 3, 3, 100, 30, dk);
        ok(L.n == 3 && L.ord[0] == 5 && L.ord[1] == 0 && L.ord[2] == 2 && L.pos[1] == -1 && L.pos[2] == 2,
           "subset: only those photos, by date; others have pos -1");
        ok(L.nsec == 2 && L.sec[0].count == 2 && L.sec[1].day == 0, "subset: sections recounted");
        ok(layout_vmove(&L, -1, 1) == 0, "vmove from a hidden photo goes to the first shown");
        layout_free(&L);
        layout_build(&L, 0, NULL, 0, 3, 100, 30, NULL);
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
        char* tg[]      = {"People/Jane Doe", "barn", NULL};
        r->tags         = g_strdupv(tg);
        g_ptr_array_add(rows, r);
        char ierr[100] = "";
        ok(index_save(ipath, rows, ierr, sizeof ierr) == 0, "index save");
        char* itxt = NULL;
        g_file_get_contents(ipath, &itxt, NULL, NULL);
        ok(strstr(itxt, "\"sub dir/a, b.jpg\",123,1733420000.000000001,1985-06,People/Jane Doe,barn\n") != NULL,
           "index line is plain CSV");
        g_free(itxt);
        g_file_set_contents(ipath,
                            "# comment\n"
                            "\"sub dir/a, b.jpg\",123,1733420000.000000001,1985-06,People/Jane Doe,barn\n"
                            "nofields\n"
                            "b.jpg,-5,1,\n"
                            "c.jpg,7,1.2,\n",
                            -1,
                            NULL);
        int         bad = 0;
        GHashTable* t   = index_load(ipath, &bad);
        IndexRow*   a   = t ? g_hash_table_lookup(t, "sub dir/a, b.jpg") : NULL;
        IndexRow*   cr  = t ? g_hash_table_lookup(t, "c.jpg") : NULL;
        ok(a && a->size == 123 && !strcmp(a->date, "1985-06") && g_strv_length(a->tags) == 2 &&
               !strcmp(a->tags[1], "barn"),
           "index load");
        ok(cr && !*cr->date && g_strv_length(cr->tags) == 0 && bad == 2, "index load: no tags, bad lines skipped");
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
        char* sp = state_path();
        g_remove(sp);
        g_free(sp);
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
        ok(!policy_parse("[groups\n", perr, sizeof perr), "broken INI rejected");
        ok(!policy_parse("[rewrite]\n"
                         "A =\n",
                         perr,
                         sizeof perr) &&
               strstr(perr, "target"),
           "empty target rejected");
    }

    printf("1..%d\n", tests);
    return fails ? 1 : 0;
}
