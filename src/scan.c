/* scan.c: directory walk for photos and videos (see media.h for the kinds). */
#define _GNU_SOURCE
#include "scan.h"

#include <glib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "media.h"

/* A file qtag shows: a JPEG, another image, a raw file or a video. */
static int is_media_name(const char* n) {
    return media_kind(n) != MEDIA_NONE;
}

/* Walk dir, appending matches; skips hidden entries and symlinked dirs. Goes into subdirectories only if recurse. */
static void walk(const char* dir, GPtrArray* out, int recurse) {
    GDir* d = g_dir_open(dir, 0, NULL);
    if (!d)
        return;
    const char* name;
    while ((name = g_dir_read_name(d))) {
        if (name[0] == '.')
            continue;
        char*       p = g_build_filename(dir, name, NULL);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) {
            if (recurse)
                walk(p, out, recurse);
            g_free(p);
        }
        else if (is_media_name(name) && stat(p, &st) == 0 && S_ISREG(st.st_mode)) {
            g_ptr_array_add(out, p);
        }
        else {
            g_free(p);
        }
    }
    g_dir_close(d);
}

/* qsort comparator: natural order, so img2 < img10. */
static int cmp(const void* a, const void* b) {
    return strverscmp(*(char* const*)a, *(char* const*)b);
}

/* Scan root and sort. */
size_t photolist_scan(PhotoList* pl, const char* root, int recurse) {
    GPtrArray* a = g_ptr_array_new();
    walk(root, a, recurse);
    qsort(a->pdata, a->len, sizeof(char*), cmp);
    pl->n     = a->len;
    pl->paths = (char**)g_ptr_array_free(a, FALSE);
    return pl->n;
}

/* Append a directory's photos. */
size_t photolist_add_dir(PhotoList* pl, const char* dir, int recurse) {
    GPtrArray* a = g_ptr_array_new();
    walk(dir, a, recurse);
    pl->paths = g_renew(char*, pl->paths, pl->n + a->len + 1);
    memcpy(pl->paths + pl->n, a->pdata, a->len * sizeof(char*));
    pl->n += a->len;
    size_t n = a->len;
    g_ptr_array_free(a, TRUE);
    return n;
}

/* Append one file. */
void photolist_add(PhotoList* pl, const char* path) {
    pl->paths          = g_renew(char*, pl->paths, pl->n + 2);
    pl->paths[pl->n++] = g_strdup(path);
}

/* Sort and drop duplicates. */
void photolist_sort(PhotoList* pl) {
    if (!pl->n)
        return;
    qsort(pl->paths, pl->n, sizeof(char*), cmp);
    size_t w = 1;
    for (size_t r = 1; r < pl->n; r++) {
        if (!strcmp(pl->paths[r], pl->paths[w - 1]))
            g_free(pl->paths[r]);
        else
            pl->paths[w++] = pl->paths[r];
    }
    pl->n = w;
}

/* Binary search by the same comparator. */
long photolist_find(const PhotoList* pl, const char* path) {
    size_t lo = 0;
    size_t hi = pl->n;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int    c   = strverscmp(pl->paths[mid], path);
        if (c == 0)
            return (long)mid;
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return -1;
}

/* Release the list. */
void photolist_free(PhotoList* pl) {
    for (size_t i = 0; i < pl->n; i++)
        g_free(pl->paths[i]);
    g_free(pl->paths);
    pl->paths = NULL;
    pl->n     = 0;
}
