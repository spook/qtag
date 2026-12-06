/* check.c: qtag --check. */
#define _GNU_SOURCE
#include "check.h"

#include <glib.h>
#include <string.h>
#include <unistd.h>

#include "layout.h"
#include "tagname.h"
#include "xmp.h"

typedef struct {
    char* spelling;
    long  n;
} Spelling;

/* Free a Spelling. */
static void spelling_free(gpointer p) {
    Spelling* s = p;
    g_free(s->spelling);
    g_free(s);
}

/* Alphabetical, for sorting an array of strings. */
static int by_str(gconstpointer a, gconstpointer b) {
    return strcmp(*(char* const*)a, *(char* const*)b);
}

/* Spellings by count (most used first), then alphabetically. */
static int by_count(gconstpointer a, gconstpointer b) {
    const Spelling* x = *(Spelling* const*)a;
    const Spelling* y = *(Spelling* const*)b;
    if (x->n != y->n)
        return x->n > y->n ? -1 : 1;
    return strcmp(x->spelling, y->spelling);
}

/* One problem line. */
static void report(FILE* out, const char* rel, const char* tag, const char* fmt, ...) G_GNUC_PRINTF(4, 5);
static void report(FILE* out, const char* rel, const char* tag, const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char* m = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    fprintf(out, "%s: \"%s\": %s\n", rel, tag, m);
    g_free(m);
}

/* Run the checks. */
long check_run(const PhotoList* pl, const char* root, const Policy* policy, FILE* out) {
    size_t      rl         = strlen(root);
    long        problems   = 0;
    long        bad_photos = 0;
    GHashTable* spell      = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);
    gboolean    tty        = isatty(fileno(stderr));
    for (size_t i = 0; i < pl->n; i++) {
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        if (tty && i % 500 == 0)
            fprintf(stderr, "\rchecking %zu / %zu…", i, pl->n);
        GPtrArray* raw   = g_ptr_array_new_with_free_func(g_free);
        char*      date  = NULL;
        char*      taken = NULL;
        if (xmp_read_index(path, raw, &date, &taken) != 0) {
            fprintf(out, "%s: cannot read the photo\n", rel);
            problems++;
            bad_photos++;
            g_ptr_array_free(raw, TRUE);
            continue;
        }
        long long k = layout_date_key(date);
        if (!k)
            k = layout_date_key(taken);
        int  year   = (int)(k / 10000000000LL);
        long before = problems;
        for (guint t = 0; t < raw->len; t++) {
            const char* tag = raw->pdata[t];
            if (strchr(tag, ',')) {
                report(out, rel, tag, "several tags in one (commas); qtag --split-commas separates them");
                problems++;
                continue;
            }
            char* clean = tag_normalize(tag);
            if (!clean) {
                report(out, rel, tag, "not a usable tag");
                problems++;
                continue;
            }
            if (strcmp(clean, tag)) {
                report(out, rel, tag, "untidy; would be \"%s\"", clean);
                problems++;
            }
            for (guint u = 0; u < t; u++)
                if (tag_same(raw->pdata[u], tag)) {
                    report(out, rel, tag, "on the photo twice");
                    problems++;
                    break;
                }
            const char* rule = NULL;
            char*       want = policy_rewrite(policy, clean, year, &rule);
            if (rule) {
                report(out, rel, tag, "the policy writes \"%s\" (rule: %s)", want, rule);
                problems++;
            }
            const char* grp = policy_bare_group(policy, want);
            if (grp) {
                report(out, rel, tag, "a group on its own; needs a tag under it (%s/…)", grp);
                problems++;
            }
            g_free(want);
            /* spellings across the library */
            char*      f = tag_fold(clean);
            GPtrArray* s = g_hash_table_lookup(spell, f);
            if (!s) {
                s = g_ptr_array_new_with_free_func(spelling_free);
                g_hash_table_insert(spell, f, s);
            }
            else
                g_free(f);
            Spelling* found = NULL;
            for (guint q = 0; q < s->len && !found; q++)
                if (!strcmp(((Spelling*)s->pdata[q])->spelling, clean))
                    found = s->pdata[q];
            if (!found) {
                found           = g_new0(Spelling, 1);
                found->spelling = g_strdup(clean);
                g_ptr_array_add(s, found);
            }
            found->n++;
            g_free(clean);
        }
        if (problems > before)
            bad_photos++;
        g_ptr_array_free(raw, TRUE);
        g_free(date);
        g_free(taken);
    }
    if (tty)
        fprintf(stderr, "\r%*s\r", 40, "");

    /* the same tag in different case: the photos disagree on its spelling */
    GPtrArray*     keys = g_ptr_array_new();
    GHashTableIter it;
    gpointer       kk;
    gpointer       vv;
    g_hash_table_iter_init(&it, spell);
    while (g_hash_table_iter_next(&it, &kk, &vv))
        if (((GPtrArray*)vv)->len > 1)
            g_ptr_array_add(keys, kk);
    g_ptr_array_sort(keys, by_str);
    for (guint i = 0; i < keys->len; i++) {
        GPtrArray* s = g_hash_table_lookup(spell, keys->pdata[i]);
        g_ptr_array_sort(s, by_count);
        GString* g = g_string_new(NULL);
        for (guint q = 0; q < s->len; q++) {
            Spelling* sp = s->pdata[q];
            g_string_append_printf(g, "%s\"%s\" (%ld)", q ? ", " : "", sp->spelling, sp->n);
        }
        fprintf(out,
                "spelled %u ways: %s; rename the others to \"%s\"\n",
                s->len,
                g->str,
                ((Spelling*)s->pdata[0])->spelling);
        g_string_free(g, TRUE);
        problems++;
    }
    g_ptr_array_free(keys, TRUE);
    g_hash_table_destroy(spell);
    fprintf(out,
            "checked %zu photos: %ld problem%s in %ld photo%s%s\n",
            pl->n,
            problems,
            problems == 1 ? "" : "s",
            bad_photos,
            bad_photos == 1 ? "" : "s",
            policy ? "" : " (tagging policy not checked: --no-policy)");
    return problems;
}
