/* pathfix.c: rename and move photos to match the naming pattern. */
#define _GNU_SOURCE
#include "pathfix.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "index.h"
#include "media.h"
#include "state.h"
#include "xmp.h"

/* rename(2), or a copy and delete across file systems. */
static int move_one(const char* from, const char* to, char* err, size_t errlen) {
    if (g_rename(from, to) == 0)
        return 0;
    if (errno != EXDEV) {
        g_snprintf(err, errlen, "%s", g_strerror(errno));
        return -1;
    }
    GFile*   s  = g_file_new_for_path(from);
    GFile*   d  = g_file_new_for_path(to);
    GError*  e  = NULL;
    gboolean ok = g_file_move(s, d, G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA, NULL, NULL, NULL, &e);
    if (!ok) {
        g_snprintf(err, errlen, "%s", e->message);
        g_error_free(e);
    }
    g_object_unref(s);
    g_object_unref(d);
    return ok ? 0 : -1;
}

/* Is dir strictly inside root? */
static int inside(const char* dir, const char* root) {
    size_t n = strlen(root);
    return !strncmp(dir, root, n) && dir[n] == '/';
}

/* Move a photo and its sidecar. */
int pathfix_move(const char* root, const char* from, const char* to, char* err, size_t errlen) {
    struct stat st;
    if (!strcmp(from, to))
        return 0;
    if (lstat(to, &st) == 0) {
        g_snprintf(err, errlen, "something is already there");
        return -1;
    }
    char* fs = media_uses_sidecar(from) ? media_sidecar(from) : NULL;
    char* ts = NULL;
    if (fs && lstat(fs, &st) != 0)
        g_clear_pointer(&fs, g_free);
    if (fs) {
        ts = media_sidecar(to);
        if (lstat(ts, &st) == 0) {
            g_snprintf(err, errlen, "its sidecar's new name is taken");
            g_free(fs);
            g_free(ts);
            return -1;
        }
    }
    char* dir = g_path_get_dirname(to);
    int   rc  = g_mkdir_with_parents(dir, 0755);
    if (rc != 0)
        g_snprintf(err, errlen, "cannot make the folder: %s", g_strerror(errno));
    g_free(dir);
    if (rc == 0)
        rc = move_one(from, to, err, errlen);
    if (rc == 0 && fs && move_one(fs, ts, err, errlen) != 0) {
        char e2[100];
        move_one(to, from, e2, sizeof e2); /* put the photo back beside its sidecar */
        rc = -1;
    }
    if (rc == 0) { /* tidy away folders this left empty */
        char* d = g_path_get_dirname(from);
        while (inside(d, root) && g_rmdir(d) == 0) {
            char* up = g_path_get_dirname(d);
            g_free(d);
            d = up;
        }
        g_free(d);
    }
    g_free(fs);
    g_free(ts);
    return rc;
}

/* The photo's own date. */
char* pathfix_read_date(const char* path) {
    GPtrArray* t     = g_ptr_array_new_with_free_func(g_free);
    char*      date  = NULL;
    char*      taken = NULL;
    xmp_read_index(path, t, &date, &taken);
    g_ptr_array_free(t, TRUE);
    NDate d;
    if (ndate_parse(date, &d)) {
        g_free(taken);
        return date;
    }
    g_free(date);
    if (ndate_parse(taken, &d))
        return taken;
    g_free(taken);
    return NULL;
}

/* The date for path: the index line's when it is current, else read from the photo. g_free. */
static char* date_for(GHashTable* rows, const char* path, const char* rel) {
    IndexRow*   r = rows ? g_hash_table_lookup(rows, rel) : NULL;
    struct stat st;
    if (r && stat(path, &st) == 0 && st.st_size == r->size) {
        char* sp = media_stamp(path, &st);
        int   ok = !strcmp(sp, r->stamp);
        g_free(sp);
        if (ok)
            return *r->date ? g_strdup(r->date) : NULL;
    }
    return pathfix_read_date(path);
}

/* strverscmp on IndexRow paths. */
static int row_cmp(gconstpointer a, gconstpointer b) {
    const IndexRow* x = *(IndexRow* const*)a;
    const IndexRow* y = *(IndexRow* const*)b;
    return strverscmp(x->path, y->path);
}

/* --check-paths / --fix-paths. */
long pathfix_run(const PhotoList* pl, const char* root, const Naming* n, const char* cache_file, int fix, FILE* out) {
    size_t      rl      = strlen(root);
    GHashTable* rows    = cache_file ? index_load(cache_file, NULL) : NULL;
    GHashTable* claimed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GHashTable* moved   = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free); /* old rel -> new rel */
    long        nfine   = 0;
    long        nfix    = 0;
    long        ncon    = 0;
    long        ncol    = 0;
    long        nunk    = 0;
    long        nfail   = 0;
    for (size_t i = 0; i < pl->n; i++) {
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        char*       date = date_for(rows, path, rel);
        char*       to   = NULL;
        char*       why  = NULL;
        NameCheck   st   = naming_check(n, rel, date, 0, 1, 1, &to, &why);
        char*       abs  = to ? g_build_filename(root, to, NULL) : NULL;
        struct stat sb;
        if (st == NC_FIX && (g_hash_table_contains(claimed, to) || lstat(abs, &sb) == 0)) {
            ncol++;
            fprintf(out, "%s -> %s  (TAKEN: that name is in use; not changed)\n", rel, to);
        }
        else if (st == NC_FIX && !fix) {
            nfix++;
            g_hash_table_add(claimed, g_strdup(to));
            fprintf(out, "%s -> %s  (%s)\n", rel, to, why);
        }
        else if (st == NC_FIX) {
            char err[200] = "";
            g_hash_table_add(claimed, g_strdup(to));
            if (pathfix_move(root, path, abs, err, sizeof err) == 0) {
                nfix++;
                fprintf(out, "%s -> %s  (%s: moved)\n", rel, to, why);
                g_hash_table_replace(moved, g_strdup(rel), g_strdup(to));
            }
            else {
                nfail++;
                fprintf(out, "%s -> %s  (FAILED: %s)\n", rel, to, err);
            }
        }
        else if (st == NC_CONFLICT) {
            ncon++;
            fprintf(out, "%s -> %s  (CONFLICT: %s; not changed)\n", rel, to, why);
        }
        else if (st == NC_UNKNOWN) {
            nunk++;
            fprintf(out, "%s: does not fit the naming pattern\n", rel);
        }
        else
            nfine++;
        g_free(abs);
        g_free(to);
        g_free(why);
        g_free(date);
    }
    fprintf(out,
            "%zu photos: %ld fine, %ld %s, %ld date conflicts, %ld names taken, %ld not in the pattern%s",
            pl->n,
            nfine,
            nfix,
            fix ? "moved" : "to fix",
            ncon,
            ncol,
            nunk,
            fix && nfail ? "" : "\n");
    if (fix && nfail)
        fprintf(out, ", %ld FAILED\n", nfail);
    if (g_hash_table_size(moved)) { /* keep the index file and the remembered photo pointing at the right files */
        if (rows) {
            GHashTableIter it;
            gpointer       k;
            gpointer       v;
            GPtrArray*     keep = g_ptr_array_new_with_free_func(index_row_free);
            g_hash_table_iter_init(&it, rows);
            while (g_hash_table_iter_next(&it, &k, &v)) {
                IndexRow*   r  = v;
                const char* nr = g_hash_table_lookup(moved, r->path);
                if (nr) {
                    char*       np = g_build_filename(root, nr, NULL);
                    struct stat st;
                    g_free(r->path);
                    r->path = g_strdup(nr);
                    if (stat(np, &st) == 0) {
                        g_free(r->stamp);
                        r->stamp = media_stamp(np, &st);
                    }
                    g_free(np);
                }
                g_hash_table_iter_steal(&it);
                g_ptr_array_add(keep, r);
            }
            g_ptr_array_sort(keep, row_cmp);
            char err[200] = "";
            if (index_save(cache_file, keep, err, sizeof err) != 0)
                fprintf(stderr, "qtag: index file %s: %s\n", cache_file, err);
            g_ptr_array_free(keep, TRUE);
        }
        char* photo = NULL;
        int   grid  = 0;
        if (state_load(root, &photo, &grid)) {
            const char* nr = g_hash_table_lookup(moved, photo);
            if (nr)
                state_save(root, nr, grid);
            g_free(photo);
        }
    }
    if (rows)
        g_hash_table_destroy(rows);
    g_hash_table_destroy(claimed);
    g_hash_table_destroy(moved);
    return (fix ? nfail : nfix) + ncon + ncol;
}
