/* reindex.c: qtag --reindex: bring the photo index file up to date without a window. */
#define _GNU_SOURCE
#include "reindex.h"

#include <glib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "index.h"
#include "layout.h"
#include "media.h"
#include "tagname.h"
#include "xmp.h"

/* A fresh row for the photo at path: its tags (normalized), date, rating, type, size and change stamp. */
static IndexRow* read_row(const char* path, const char* rel) {
    struct stat st;
    if (stat(path, &st) != 0)
        return NULL;
    GPtrArray* t      = g_ptr_array_new_with_free_func(g_free);
    char*      date   = NULL;
    char*      taken  = NULL;
    int        rating = 0;
    xmp_read_full(path, t, &date, &taken, &rating);
    tags_split_commas(t);
    GPtrArray* nt = g_ptr_array_new();
    for (guint j = 0; j < t->len; j++) {
        char* c = tag_normalize(t->pdata[j]);
        if (c)
            g_ptr_array_add(nt, c);
    }
    g_ptr_array_add(nt, NULL);
    const char* d = layout_date_key(date) ? date : taken;
    IndexRow*   r = g_new0(IndexRow, 1);
    r->path       = g_strdup(rel);
    r->size       = (gint64)st.st_size;
    r->stamp      = media_stamp(path, &st);
    r->date       = g_strdup(d && layout_date_key(d) ? d : "");
    r->rating     = rating;
    r->type       = g_strdup(media_type(path));
    r->tags       = (char**)g_ptr_array_free(nt, FALSE);
    g_ptr_array_free(t, TRUE);
    g_free(date);
    g_free(taken);
    return r;
}

/* Is the loaded row still right for the file at path? */
static int row_current(const IndexRow* r, const char* path) {
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size != r->size)
        return 0;
    char* sp = media_stamp(path, &st);
    int   ok = !strcmp(sp, r->stamp);
    g_free(sp);
    return ok;
}

/* A copy of a loaded row. */
static IndexRow* row_copy(const IndexRow* s) {
    IndexRow* r = g_new0(IndexRow, 1);
    r->path     = g_strdup(s->path);
    r->size     = s->size;
    r->stamp    = g_strdup(s->stamp);
    r->date     = g_strdup(s->date);
    r->rating   = s->rating;
    r->type     = g_strdup(s->type ? s->type : "");
    r->tags     = g_strdupv(s->tags);
    return r;
}

/* Natural path order, as the window writes the file. */
static int row_order(gconstpointer a, gconstpointer b) {
    return strverscmp((*(IndexRow* const*)a)->path, (*(IndexRow* const*)b)->path);
}

/* Update the index file. */
int reindex_run(const PhotoList* pl, const char* root, const char* cache_file, int all, int whole, FILE* out) {
    size_t      rl   = strlen(root);
    GHashTable* prev = index_load(cache_file, NULL); /* what the file holds now (NULL: none, or unreadable) */
    GHashTable* old  = all ? NULL : prev;            /* the lines that may be trusted */
    GPtrArray*  rows = g_ptr_array_new_with_free_func(index_row_free);
    GHashTable* seen = g_hash_table_new(g_str_hash, g_str_equal);
    long        kept = 0;
    long        read = 0;
    long        gone = 0;
    gboolean    tty  = isatty(2);
    gint64      t0   = g_get_monotonic_time();
    gint64      tl   = t0;
    gboolean    said = FALSE;
    for (size_t i = 0; i < pl->n; i++) {
        gint64 now = g_get_monotonic_time();
        if (now - t0 > 2 * G_USEC_PER_SEC && now - tl > (tty ? G_USEC_PER_SEC / 2 : 30 * G_USEC_PER_SEC)) {
            fprintf(stderr,
                    tty ? "\rqtag: reindexing: %zu of %zu photos (%ld read, %ld unchanged)"
                        : "qtag: reindexing: %zu of %zu photos (%ld read, %ld unchanged)\n",
                    i,
                    pl->n,
                    read,
                    kept);
            tl   = now;
            said = TRUE;
        }
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        IndexRow*   lr   = old ? g_hash_table_lookup(old, rel) : NULL;
        IndexRow*   nr   = NULL;
        if (lr && row_current(lr, path)) {
            nr = row_copy(lr);
            if (!*nr->type) { /* a line from before the type column, or one that --reindex wrote up to 1.8.0 */
                g_free(nr->type);
                nr->type = g_strdup(media_type(path));
            }
            kept++;
        }
        else if ((nr = read_row(path, rel))) {
            read++;
        }
        if (nr)
            g_ptr_array_add(rows, nr);
        g_hash_table_add(seen, (gpointer)rel);
    }
    if (said && tty)
        fprintf(stderr, "\r\033[K");
    if (!whole && prev) {
        GHashTableIter it;
        gpointer       k;
        gpointer       v;
        g_hash_table_iter_init(&it, prev);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            if (g_hash_table_contains(seen, k))
                continue;
            char* full = g_build_filename(root, k, NULL);
            if (g_file_test(full, G_FILE_TEST_EXISTS))
                g_ptr_array_add(rows, row_copy(v));
            g_free(full);
        }
        g_ptr_array_sort(rows, row_order);
    }
    else if (prev) {
        GHashTableIter it;
        gpointer       k;
        gpointer       v;
        g_hash_table_iter_init(&it, prev);
        while (g_hash_table_iter_next(&it, &k, &v))
            if (!g_hash_table_contains(seen, k))
                gone++;
    }
    char err[160] = "";
    int  rc       = index_save(cache_file, rows, err, sizeof err);
    if (rc != 0) {
        fprintf(stderr, "qtag: index file %s: %s\n", cache_file, err);
    }
    else {
        fprintf(out,
                "reindex: %zu photos, %ld read, %ld unchanged, %ld dropped; %s\n",
                pl->n,
                read,
                kept,
                gone,
                cache_file);
    }
    if (prev)
        g_hash_table_destroy(prev);
    g_hash_table_destroy(seen);
    g_ptr_array_free(rows, TRUE);
    return rc ? 1 : 0;
}
