/* unit_test.c: tagname, vocab and tagfile tests (no GUI). */
#define _GNU_SOURCE
#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../src/tagfile.h"
#include "../src/tagname.h"
#include "../src/vocab.h"

static int fails = 0, tests = 0;

/* TAP-style check. */
static void ok(int cond, const char *name) {
    printf("%s %d - %s\n", cond ? "ok" : "not ok", ++tests, name);
    if (!cond)
        fails++;
}

/* normalize(in) == want (NULL means rejected)? */
static void norm(const char *in, const char *want) {
    char *r    = tag_normalize(in);
    char *name = g_strdup_printf("normalize \"%s\" -> %s", in, want ? want : "(reject)");
    ok(want ? (r && !strcmp(r, want)) : r == NULL, name);
    g_free(name);
    g_free(r);
}

/* Entry point. */
int main(void) {
    norm("/Noella Novotny", "Noella Novotny");
    norm("  a   b  ", "a b");
    norm("#barn,", "barn");
    norm("a\tb\nc", "a b c"); /* tabs and newlines become spaces */
    norm("", NULL);
    norm("///", NULL);
    norm(" , ; ", NULL);
    norm("St. Paul", "St. Paul");
    norm("Jos\xc3\xa9", "Jos\xc3\xa9");
    char *long_tag = g_strnfill(101, 'x');
    norm(long_tag, NULL);
    g_free(long_tag);
    norm("Critters / Dogs//Tyler/", "Critters/Dogs/Tyler");
    norm("/Critters/Dogs", "Critters/Dogs");
    GPtrArray *sp = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(sp, g_strdup("Dogs, critters, Tyler"));
    g_ptr_array_add(sp, g_strdup("TYLER"));
    g_ptr_array_add(sp, g_strdup("barn"));
    ok(tags_split_commas(sp) == 1 && sp->len == 4 && !strcmp(sp->pdata[1], "critters") &&
           !strcmp(sp->pdata[2], "Tyler") && !strcmp(sp->pdata[3], "barn"),
       "comma tag splits and dedupes");
    g_ptr_array_free(sp, TRUE);
    {
        const char *in[] =
            {"1987", "1987-6", "1987/06/05", "1987:06:05 14:30:09", "2001-02-30", "87", "June 1987", "1987-13", NULL};
        const char *want[] = {"1987", "1987-06", "1987-06-05", "1987-06-05T14:30:09", NULL, NULL, NULL, NULL};
        for (int i = 0; in[i]; i++) {
            char *r  = date_normalize(in[i]);
            char *nm = g_strdup_printf("date \"%s\" -> %s", in[i], want[i] ? want[i] : "(reject)");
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
    char *c = vocab_canon("noella NOVOTNY");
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
        GPtrArray *r          = vocab_sorted(-1);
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

    GPtrArray *s = vocab_sorted(-1);
    ok(s->len == 2 && !strcmp(s->pdata[0], "Noella Novak"), "sorted: most used first");
    g_ptr_array_free(s, TRUE);

    char path[] = "/tmp/qtag-unit-XXXXXX";
    int  fd     = g_mkstemp(path);
    close(fd);
    g_file_set_contents(path, "zebra\n  /Apple \nbanana\nAPPLE\n\n\xff\xfe\n", -1, NULL);
    vocab_reset();
    int n = tagfile_load(path);
    ok(n >= 3, "load reads unsorted, messy lines");
    GPtrArray *all   = vocab_sorted(-1);
    int        apple = 0;
    for (guint i = 0; i < all->len; i++)
        if (tag_same(all->pdata[i], "apple"))
            apple++;
    ok(apple == 1, "load folds case duplicates");
    g_ptr_array_free(all, TRUE);
    char err[100] = "";
    ok(tagfile_save(path, err, sizeof err) == 0, "save ok");
    char *txt = NULL;
    g_file_get_contents(path, &txt, NULL, NULL);
    ok(strstr(txt, "banana\n") && strstr(txt, "zebra\n") && strstr(txt, "Apple\n"), "saved all tags");
    ok(strstr(txt, "Apple") < strstr(txt, "banana") && strstr(txt, "banana") < strstr(txt, "zebra"), "saved sorted");
    g_free(txt);
    unlink(path);

    printf("1..%d\n", tests);
    return fails ? 1 : 0;
}
