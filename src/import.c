/* import.c: bring photos from outside a library into it. */
#define _GNU_SOURCE
#include "import.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <string.h>
#include <sys/stat.h>

#include "media.h"
#include "pathfix.h"

/* Files and folders to a sorted list of photos and videos. */
void import_collect(const GPtrArray* paths, PhotoList* out) {
    for (guint i = 0; paths && i < paths->len; i++) {
        const char* p = paths->pdata[i];
        if (g_file_test(p, G_FILE_TEST_IS_DIR))
            photolist_add_dir(out, p, 1);
        else if (g_file_test(p, G_FILE_TEST_IS_REGULAR) && (media_kind(p) != MEDIA_NONE || media_sniff_ext(p)))
            photolist_add(out, p);
    }
    photolist_sort(out);
}

/* Do the two files hold the same bytes? */
static gboolean same_bytes(const char* a, const char* b) {
    struct stat x;
    struct stat y;
    if (stat(a, &x) != 0 || stat(b, &y) != 0 || x.st_size != y.st_size)
        return FALSE;
    if (x.st_dev == y.st_dev && x.st_ino == y.st_ino)
        return TRUE;
    FILE*    f    = fopen(a, "rb");
    FILE*    g    = fopen(b, "rb");
    gboolean same = f && g;
    char     u[65536];
    char     v[65536];
    while (same) {
        size_t m = fread(u, 1, sizeof u, f);
        size_t k = fread(v, 1, sizeof v, g);
        if (m != k || memcmp(u, v, m)) {
            same = FALSE;
            break;
        }
        if (!m)
            break;
    }
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    return same;
}

/* The pattern's name for a photo with this date and slug (relative path, g_free): the pattern's own spelling rules
 * (case, extension) applied. */
static char* render_rel(const Naming* n,
                        const NDate*  d,
                        const char*   date,
                        const char*   serial,
                        const char*   slug,
                        const char*   ext) {
    char* rel = naming_render(n, d, serial, slug, ext);
    char* t   = NULL;
    char* w   = NULL;
    if (naming_check(n, rel, date, 1, 1, 1, NULL, &t, &w) == NC_FIX) {
        g_free(rel);
        rel = t;
    }
    else
        g_free(t);
    g_free(w);
    return rel;
}

char* import_target(const Naming* n, const char* root, const char* src, GHashTable* claimed, int* dup) {
    *dup = 0;
    /* a file whose name does not say what it is (no extension, or a meaningless one): the contents decide */
    const char* sn     = media_kind(src) == MEDIA_NONE ? media_sniff_ext(src) : NULL;
    char*       base   = g_path_get_basename(src);
    char*       abs    = NULL;
    char*       dstamp = NULL;
    if (!naming_on(n)) {
        if (sn) {
            char* nb = g_strdup_printf("%s.%s", base, sn);
            g_free(base);
            base = nb;
        }
        for (int k = 1;; k++) {
            char* name = base;
            if (k > 1) {
                char* dot  = strrchr(base, '.');
                char* stem = dot && dot != base ? g_strndup(base, dot - base) : g_strdup(base);
                name       = g_strdup_printf("%s-%d%s", stem, k, dot && dot != base ? dot : "");
                g_free(stem);
            }
            abs = g_build_filename(root, name, NULL);
            if (name != base)
                g_free(name);
            if (g_file_test(abs, G_FILE_TEST_EXISTS) && same_bytes(src, abs)) {
                *dup = 1;
                break;
            }
            if (!g_file_test(abs, G_FILE_TEST_EXISTS) && !(claimed && g_hash_table_contains(claimed, abs)))
                break;
            g_free(abs);
        }
        if (claimed && !*dup)
            g_hash_table_add(claimed, g_strdup(abs));
        g_free(base);
        return abs;
    }
    char*     own  = pathfix_read_date(src);
    NDate     d    = {0};
    char*     slug = NULL;
    char*     ser  = NULL;
    char*     ext  = NULL;
    NameParts p    = {0};
    if (naming_match(n, base, &p)) { /* a name the reader understands: its date, serial and slug carry over */
        slug = g_strdup(p.slug ? p.slug : "");
        ser  = p.serial ? g_strdup(p.serial) : NULL;
        ext  = g_strdup(p.ext ? p.ext : "");
        if (!own && p.fdate.prec > 0)
            d = p.fdate;
        if (sn) {
            g_free(ext);
            ext = g_strdup(sn);
        }
    }
    else if (sn) {
        slug = g_strdup(base);
        ext  = g_strdup(sn);
    }
    else {
        char* dot = strrchr(base, '.');
        slug      = dot && dot != base ? g_strndup(base, dot - base) : g_strdup(base);
        ext       = g_strdup(dot && dot != base ? dot + 1 : "");
    }
    if (own)
        ndate_parse(own, &d);
    if (d.prec > 0) {
        GString* s = g_string_new(NULL);
        g_string_printf(s, "%04d", d.v[1]);
        if (d.prec >= 2)
            g_string_append_printf(s, "-%02d", d.v[2]);
        if (d.prec >= 3)
            g_string_append_printf(s, "-%02d", d.v[3]);
        if (d.prec >= 4)
            g_string_append_printf(s, "T%02d:%02d", d.v[4], d.prec >= 5 ? d.v[5] : 0);
        if (d.prec >= 6)
            g_string_append_printf(s, ":%02d", d.v[6]);
        dstamp = g_string_free(s, FALSE);
    }
    if (!*slug) {
        g_free(slug);
        slug = g_strdup("photo");
    }
    for (int k = 1;; k++) {
        char* sl  = k == 1 ? g_strdup(slug) : g_strdup_printf("%s-%d", slug, k);
        char* rel = render_rel(n, &d, dstamp, ser, sl, ext);
        g_free(sl);
        abs = g_build_filename(root, rel, NULL);
        g_free(rel);
        if (g_file_test(abs, G_FILE_TEST_EXISTS) && same_bytes(src, abs)) {
            *dup = 1;
            break;
        }
        if (!g_file_test(abs, G_FILE_TEST_EXISTS) && !(claimed && g_hash_table_contains(claimed, abs)))
            break;
        g_free(abs);
    }
    if (claimed && !*dup)
        g_hash_table_add(claimed, g_strdup(abs));
    naming_parts_clear(&p);
    g_free(own);
    g_free(dstamp);
    g_free(slug);
    g_free(ser);
    g_free(ext);
    g_free(base);
    return abs;
}

int import_discard(const char* src, const char* dup_to) {
    struct stat a;
    struct stat b;
    if (stat(src, &a) != 0 || stat(dup_to, &b) != 0 || (a.st_dev == b.st_dev && a.st_ino == b.st_ino))
        return 0;
    g_remove(src);
    if (media_uses_sidecar(src)) {
        char* sc = media_sidecar(src);
        g_remove(sc);
        g_free(sc);
    }
    return 1;
}

/* Copy or move one file, never over another. */
static int put(const char* from, const char* to, int move, char* err, size_t errlen) {
    GFile*         s  = g_file_new_for_path(from);
    GFile*         d  = g_file_new_for_path(to);
    GError*        e  = NULL;
    GFileCopyFlags fl = G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_ALL_METADATA;
    gboolean ok = move ? g_file_move(s, d, fl, NULL, NULL, NULL, &e) : g_file_copy(s, d, fl, NULL, NULL, NULL, &e);
    if (!ok) {
        g_snprintf(err, errlen, "%s", e->message);
        g_error_free(e);
    }
    g_object_unref(s);
    g_object_unref(d);
    return ok ? 0 : -1;
}

int import_file(const char* src, const char* to, int move, char* err, size_t errlen) {
    struct stat st;
    char*       fs = media_uses_sidecar(src) ? media_sidecar(src) : NULL;
    char*       ts = NULL;
    if (fs && stat(fs, &st) != 0)
        g_clear_pointer(&fs, g_free);
    if (fs) {
        ts = media_sidecar(to);
        if (g_file_test(ts, G_FILE_TEST_EXISTS)) {
            g_snprintf(err, errlen, "its sidecar's name is taken");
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
        rc = put(src, to, 0, err, errlen);
    if (rc == 0 && fs && put(fs, ts, 0, err, errlen) != 0) {
        g_remove(to); /* a photo without the sidecar that came with it is not what was asked for */
        rc = -1;
    }
    if (rc == 0 && move) { /* the originals go only once every copy is in place */
        g_remove(src);
        if (fs)
            g_remove(fs);
    }
    g_free(fs);
    g_free(ts);
    return rc;
}

long import_run(const GPtrArray* srcs, const char* root, const Naming* n, int move, FILE* out) {
    PhotoList   pl  = {0};
    GHashTable* cl  = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    long        ok  = 0;
    long        du  = 0;
    long        bad = 0;
    size_t      rl  = strlen(root);
    import_collect(srcs, &pl);
    for (size_t i = 0; i < pl.n; i++) {
        int   dup      = 0;
        char* to       = import_target(n, root, pl.paths[i], cl, &dup);
        char  err[200] = "";
        if (dup) {
            fprintf(out,
                    "%s: already there%s\n",
                    pl.paths[i],
                    move && import_discard(pl.paths[i], to) ? ", removed" : "");
            du++;
        }
        else if (import_file(pl.paths[i], to, move, err, sizeof err) == 0) {
            fprintf(out, "%s -> %s\n", pl.paths[i], !strncmp(to, root, rl) && to[rl] == '/' ? to + rl + 1 : to);
            ok++;
        }
        else {
            fprintf(out, "%s: FAILED: %s\n", pl.paths[i], err);
            bad++;
        }
        g_free(to);
    }
    fprintf(out, "%ld %s, %ld already there, %ld failed\n", ok, move ? "moved in" : "copied in", du, bad);
    g_hash_table_destroy(cl);
    photolist_free(&pl);
    return bad;
}
