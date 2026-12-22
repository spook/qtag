/* dedupe.c: finding a photo already in the library by its picture, and merging an imported copy's metadata into it. */
#define _GNU_SOURCE
#include "dedupe.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "index.h"
#include "scan.h"
#include "tagname.h"
#include "xmp.h"

/* One photo the library is known to hold. */
typedef struct {
    char*  rel;   /* path relative to the library (for a planned import: the path it would have) */
    char*  where; /* planned import only: the file it would come from */
    gint64 size;
    char*  stamp; /* change time, as in the index file */
    char*  key;   /* cheap picture key: equal pictures have equal keys */
    char*  hash;  /* SHA-256 of the picture, NULL until needed */
} Ent;

struct Dedupe {
    char*         root;
    char*         cache;
    const Policy* policy;
    int           prefer_new;
    gboolean      indexed;
    gboolean      dirty;
    gboolean      progress; /* say on stderr how reading the library goes */
    GHashTable*   ents;     /* rel -> Ent */
    GHashTable*   bykey;    /* key -> GPtrArray of Ent* (not owned) */
};

/* Free an entry. */
static void ent_free(gpointer p) {
    Ent* e = p;
    g_free(e->rel);
    g_free(e->where);
    g_free(e->stamp);
    g_free(e->key);
    g_free(e->hash);
    g_free(e);
}

/* Read n bytes into ck, or skip them; 0 on a short file. */
static int take(FILE* f, long n, GChecksum* ck) {
    unsigned char buf[65536];
    while (n > 0) {
        size_t want = n < (long)sizeof buf ? (size_t)n : sizeof buf;
        size_t got  = fread(buf, 1, want, f);
        if (ck)
            g_checksum_update(ck, buf, (gssize)got);
        if (got != want)
            return 0;
        n -= (long)got;
    }
    return 1;
}

/*
 * Walk a JPEG's segments. The ones that make up the picture (tables, frame header, and everything from the first scan
 * on) go into ck (may be NULL); APPn segments (EXIF, XMP, ICC, ...) and comments do not. *scan_len gets the bytes from
 * the first scan to the end of the file. 1 if it is a JPEG with a scan, else 0.
 */
static int jpeg_walk(const char* path, GChecksum* ck, gint64* scan_len) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0;
    struct stat   st;
    int           ok = 0;
    unsigned char b[2];
    if (fstat(fileno(f), &st) == 0 && fread(b, 1, 2, f) == 2 && b[0] == 0xFF && b[1] == 0xD8) {
        if (ck)
            g_checksum_update(ck, b, 2);
        for (;;) {
            int c = fgetc(f);
            if (c != 0xFF)
                break;
            int m;
            while ((m = fgetc(f)) == 0xFF)
                ;
            if (m == EOF || m == 0 || m == 0xD9)
                break;
            if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { /* no length */
                unsigned char mk[2] = {0xFF, (unsigned char)m};
                if (ck)
                    g_checksum_update(ck, mk, 2);
                continue;
            }
            unsigned char l[2];
            if (fread(l, 1, 2, f) != 2)
                break;
            long len = (l[0] << 8) | l[1];
            if (len < 2)
                break;
            if (m == 0xDA) { /* the scan: the rest of the file is the picture */
                long at = ftell(f) - 4;
                if (ck) {
                    unsigned char h[4] = {0xFF, 0xDA, l[0], l[1]};
                    g_checksum_update(ck, h, 4);
                    take(f, (long)(st.st_size - at - 4), ck);
                }
                if (scan_len)
                    *scan_len = st.st_size - at;
                ok = 1;
                break;
            }
            gboolean meta = (m >= 0xE0 && m <= 0xEF) || m == 0xFE;
            if (!meta && ck) {
                unsigned char h[4] = {0xFF, (unsigned char)m, l[0], l[1]};
                g_checksum_update(ck, h, 4);
            }
            if (meta) {
                if (fseek(f, len - 2, SEEK_CUR) != 0)
                    break;
            }
            else if (!take(f, len - 2, ck))
                break;
        }
    }
    fclose(f);
    return ok;
}

/* The cheap key. */
char* dedupe_key(const char* path) {
    gint64 n = 0;
    if (jpeg_walk(path, NULL, &n))
        return g_strdup_printf("J%" G_GINT64_FORMAT, n);
    struct stat st;
    if (stat(path, &st) != 0)
        return NULL;
    return g_strdup_printf("F%lld", (long long)st.st_size);
}

/* The hash: a JPEG's picture, else the whole file. */
char* dedupe_hash(const char* path) {
    GChecksum* ck = g_checksum_new(G_CHECKSUM_SHA256);
    char*      r  = NULL;
    if (jpeg_walk(path, ck, NULL)) {
        r = g_strdup_printf("J%s", g_checksum_get_string(ck));
    }
    else {
        g_checksum_free(ck);
        ck      = g_checksum_new(G_CHECKSUM_SHA256);
        FILE* f = fopen(path, "rb");
        if (f) {
            unsigned char buf[65536];
            size_t        n;
            while ((n = fread(buf, 1, sizeof buf, f)) > 0)
                g_checksum_update(ck, buf, (gssize)n);
            fclose(f);
            r = g_strdup_printf("F%s", g_checksum_get_string(ck));
        }
    }
    g_checksum_free(ck);
    return r;
}

/* A file in dir (not below it) with the same picture as src (g_free), or NULL. */
char* dedupe_same_in(const char* dir, const char* src) {
    char*       key = dedupe_key(src);
    GDir*       gd  = key ? g_dir_open(dir, 0, NULL) : NULL;
    char*       hit = NULL;
    char*       sh  = NULL;
    const char* f;
    while (gd && !hit && (f = g_dir_read_name(gd))) {
        if (f[0] == '.')
            continue;
        char* p = g_build_filename(dir, f, NULL);
        char* k = g_file_test(p, G_FILE_TEST_IS_REGULAR) ? dedupe_key(p) : NULL;
        if (k && !strcmp(k, key)) {
            if (!sh)
                sh = dedupe_hash(src);
            char* h = dedupe_hash(p);
            if (sh && h && !strcmp(h, sh)) {
                hit = p;
                p   = NULL;
            }
            g_free(h);
        }
        g_free(k);
        g_free(p);
    }
    if (gd)
        g_dir_close(gd);
    g_free(sh);
    g_free(key);
    return hit;
}

/* Path of rel in the library (g_free). */
static char* abs_of(const Dedupe* d, const char* rel) {
    return g_build_filename(d->root, rel, NULL);
}

/* path relative to the library, or NULL when it is not under it. */
static const char* rel_of(const Dedupe* d, const char* path) {
    size_t n = strlen(d->root);
    return !strncmp(path, d->root, n) && path[n] == '/' ? path + n + 1 : NULL;
}

/* Remember ent (replacing one with the same path). */
static void ent_put(Dedupe* d, Ent* e) {
    Ent* old = g_hash_table_lookup(d->ents, e->rel);
    if (old) {
        GPtrArray* l = g_hash_table_lookup(d->bykey, old->key);
        if (l)
            g_ptr_array_remove(l, old);
        g_hash_table_remove(d->ents, old->rel);
    }
    g_hash_table_replace(d->ents, e->rel, e);
    GPtrArray* l = g_hash_table_lookup(d->bykey, e->key);
    if (!l) {
        l = g_ptr_array_new();
        g_hash_table_insert(d->bykey, g_strdup(e->key), l);
    }
    g_ptr_array_add(l, e);
}

/* Open. */
Dedupe* dedupe_open(const char* root, const char* cache, const Policy* policy, int prefer_new) {
    Dedupe* d     = g_new0(Dedupe, 1);
    d->root       = g_strdup(root);
    d->cache      = cache ? g_strdup(cache) : NULL;
    d->policy     = policy;
    d->prefer_new = prefer_new;
    d->ents       = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, ent_free);
    d->bykey      = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)g_ptr_array_unref);
    return d;
}

/* Order cache rows by path. */
static gint rows_cmp(gconstpointer a, gconstpointer b) {
    return strcmp((*(Ent* const*)a)->rel, (*(Ent* const*)b)->rel);
}

/* Save the cache; rows of more (may be NULL: those not looked at yet) go in too. */
static void cache_save_with(Dedupe* d, GHashTable* more) {
    if (!d->cache || !d->dirty)
        return;
    GString*       g = g_string_new("# qtag picture keys: path,size,changed,key,hash. A cache; safe to delete.\n");
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    GPtrArray*     rows = g_ptr_array_new();
    g_hash_table_iter_init(&it, d->ents);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (!((Ent*)v)->where)
            g_ptr_array_add(rows, v);
    if (more) {
        g_hash_table_iter_init(&it, more);
        while (g_hash_table_iter_next(&it, &k, &v))
            g_ptr_array_add(rows, v);
    }
    g_ptr_array_sort(rows, rows_cmp);
    for (guint i = 0; i < rows->len; i++) {
        Ent* e = rows->pdata[i];
        index_csv_put(g, e->rel);
        g_string_append_printf(g, ",%" G_GINT64_FORMAT ",", e->size);
        index_csv_put(g, e->stamp ? e->stamp : "");
        g_string_append_c(g, ',');
        index_csv_put(g, e->key);
        g_string_append_c(g, ',');
        index_csv_put(g, e->hash ? e->hash : "");
        g_string_append_c(g, '\n');
    }
    g_ptr_array_free(rows, TRUE);
    g_file_set_contents(d->cache, g->str, (gssize)g->len, NULL);
    g_string_free(g, TRUE);
}

/* Save the cache. */
static void cache_save(Dedupe* d) {
    cache_save_with(d, NULL);
}

/* Progress on stderr. */
void dedupe_progress(Dedupe* d, int on) {
    d->progress = on != 0;
}

/* Free. */
void dedupe_free(Dedupe* d) {
    if (!d)
        return;
    cache_save(d);
    g_hash_table_destroy(d->ents);
    g_hash_table_destroy(d->bykey);
    g_free(d->root);
    g_free(d->cache);
    g_free(d);
}

/* Read the library: every photo's key, from the cache when its size and change time still match. */
static void ensure_index(Dedupe* d) {
    if (d->indexed)
        return;
    d->indexed      = TRUE;
    GHashTable* old = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, ent_free);
    char*       txt = NULL;
    if (d->cache && g_file_get_contents(d->cache, &txt, NULL, NULL)) {
        char** lines = g_strsplit(txt, "\n", -1);
        for (char** l = lines; *l; l++) {
            if (!**l || **l == '#')
                continue;
            GPtrArray* f = g_utf8_validate(*l, -1, NULL) ? index_csv_split(*l) : NULL;
            if (f && f->len == 5 && *(char*)f->pdata[0] && *(char*)f->pdata[3]) {
                Ent* e   = g_new0(Ent, 1);
                e->rel   = g_strdup(f->pdata[0]);
                e->size  = g_ascii_strtoll(f->pdata[1], NULL, 10);
                e->stamp = g_strdup(f->pdata[2]);
                e->key   = g_strdup(f->pdata[3]);
                e->hash  = *(char*)f->pdata[4] ? g_strdup(f->pdata[4]) : NULL;
                g_hash_table_replace(old, e->rel, e);
            }
            if (f)
                g_ptr_array_free(f, TRUE);
        }
        g_strfreev(lines);
        g_free(txt);
    }
    PhotoList pl = {0};
    photolist_scan(&pl, d->root, 1);
    gboolean tty   = isatty(2);
    gint64   start = g_get_monotonic_time();
    gint64   shown = start;
    gint64   saved = start;
    for (size_t i = 0; i < pl.n; i++) {
        gint64 now = g_get_monotonic_time();
        if (d->progress && now - start > 2 * G_USEC_PER_SEC &&
            now - shown > (tty ? G_USEC_PER_SEC / 2 : 30 * G_USEC_PER_SEC)) {
            fprintf(stderr,
                    tty ? "\rqtag: reading the pictures in the library: %zu of %zu (the first time only)"
                        : "qtag: reading the pictures in the library: %zu of %zu (the first time only)\n",
                    i,
                    pl.n);
            shown = now;
        }
        if (d->dirty && now - saved > 30 * G_USEC_PER_SEC) { /* an interrupted first pass keeps what it read */
            cache_save_with(d, old);
            saved = now;
        }
        const char* rel = rel_of(d, pl.paths[i]);
        struct stat st;
        if (!rel || stat(pl.paths[i], &st) != 0)
            continue;
        char* stamp = index_stamp(&st);
        Ent*  e     = g_hash_table_lookup(old, rel);
        if (e && e->size == (gint64)st.st_size && !strcmp(e->stamp, stamp)) {
            g_hash_table_steal(old, rel);
            g_free(stamp);
        }
        else {
            e        = g_new0(Ent, 1);
            e->rel   = g_strdup(rel);
            e->size  = st.st_size;
            e->stamp = stamp;
            e->key   = dedupe_key(pl.paths[i]);
            d->dirty = TRUE;
            if (!e->key) {
                ent_free(e);
                continue;
            }
        }
        ent_put(d, e);
    }
    if (d->progress && tty && g_get_monotonic_time() - start > 2 * G_USEC_PER_SEC)
        fprintf(stderr, "\rqtag: reading the pictures in the library: %zu of %zu, done%20s\n", pl.n, pl.n, "");
    if (g_hash_table_size(old)) /* photos that are gone */
        d->dirty = TRUE;
    if (d->dirty) { /* save now: a run stopped later still has it */
        g_hash_table_remove_all(old);
        cache_save(d);
        d->dirty = FALSE;
    }
    g_hash_table_destroy(old);
    photolist_free(&pl);
}

/* Are these the same file? */
static gboolean same_file(const char* a, const char* b) {
    struct stat x;
    struct stat y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/* Find. */
char* dedupe_find(Dedupe* d, const char* src, char** shown) {
    if (shown)
        *shown = NULL;
    ensure_index(d);
    char* key = dedupe_key(src);
    if (!key)
        return NULL;
    GPtrArray* c     = g_hash_table_lookup(d->bykey, key);
    char*      hash  = NULL;
    char*      found = NULL;
    for (guint i = 0; c && i < c->len && !found; i++) {
        Ent*  e  = c->pdata[i];
        char* at = e->where ? g_strdup(e->where) : abs_of(d, e->rel);
        if (!g_file_test(at, G_FILE_TEST_IS_REGULAR) || same_file(at, src)) {
            g_free(at);
            continue;
        }
        if (!hash)
            hash = dedupe_hash(src);
        if (!e->hash) {
            e->hash  = dedupe_hash(at);
            d->dirty = d->dirty || !e->where;
        }
        if (hash && e->hash && !strcmp(hash, e->hash)) {
            found = at;
            if (shown)
                *shown = g_strdup(e->rel);
        }
        else
            g_free(at);
    }
    g_free(hash);
    g_free(key);
    return found;
}

/* Add. */
void dedupe_add(Dedupe* d, const char* path) {
    ensure_index(d);
    const char* rel = rel_of(d, path);
    struct stat st;
    if (!rel || stat(path, &st) != 0)
        return;
    Ent* e   = g_new0(Ent, 1);
    e->rel   = g_strdup(rel);
    e->size  = st.st_size;
    e->stamp = index_stamp(&st);
    e->key   = dedupe_key(path);
    d->dirty = TRUE;
    if (!e->key) {
        ent_free(e);
        return;
    }
    ent_put(d, e);
}

/* Add a planned import. */
void dedupe_add_planned(Dedupe* d, const char* src, const char* shown) {
    ensure_index(d);
    const char* rel = rel_of(d, shown);
    Ent*        e   = g_new0(Ent, 1);
    e->rel          = g_strdup(rel ? rel : shown);
    e->where        = g_strdup(src);
    e->key          = dedupe_key(src);
    if (!e->key) {
        ent_free(e);
        return;
    }
    ent_put(d, e);
}

/* The photo at path was written (its tags): its size and change time moved, its picture did not. */
static void touched(Dedupe* d, const char* path) {
    const char* rel = rel_of(d, path);
    Ent*        e   = rel ? g_hash_table_lookup(d->ents, rel) : NULL;
    struct stat st;
    if (!e || e->where || stat(path, &st) != 0)
        return;
    e->size = st.st_size;
    g_free(e->stamp);
    e->stamp = index_stamp(&st);
    d->dirty = TRUE;
}

/* text split at " | " into trimmed, non-empty parts (g_strfreev). */
static char** parts(const char* t) {
    char**     v = g_strsplit(t ? t : "", " | ", -1);
    GPtrArray* o = g_ptr_array_new();
    for (char** p = v; *p; p++) {
        g_strstrip(*p);
        if (**p)
            g_ptr_array_add(o, g_strdup(*p));
    }
    g_strfreev(v);
    g_ptr_array_add(o, NULL);
    return (char**)g_ptr_array_free(o, FALSE);
}

/* Is s one of v? */
static gboolean has(char** v, const char* s) {
    for (; v && *v; v++)
        if (!strcmp(*v, s))
            return TRUE;
    return FALSE;
}

/* The comment after merging: the parts of in that ex lacks follow ex's text (or, preferring the new copy, lead it). */
static char* merge_comment(const char* ex, const char* in, int prefer_new, int* changed) {
    char**   e   = parts(ex);
    char**   n   = parts(in);
    GString* add = g_string_new(NULL);
    char**   got = g_new0(char*, g_strv_length(n) + 1);
    int      k   = 0;
    for (char** p = n; *p; p++)
        if (!has(e, *p) && !has(got, *p)) {
            got[k++] = *p;
            g_string_append_printf(add, "%s%s", add->len ? " | " : "", *p);
        }
    char* r;
    *changed = add->len > 0;
    if (!*changed)
        r = g_strdup(ex ? ex : "");
    else if (!ex || !*ex)
        r = g_strdup(add->str);
    else if (prefer_new)
        r = g_strdup_printf("%s | %s", add->str, ex);
    else
        r = g_strdup_printf("%s | %s", ex, add->str);
    g_free(got);
    g_string_free(add, TRUE);
    g_strfreev(e);
    g_strfreev(n);
    return r;
}

/* Append to note, with a comma between items. */
static void note_add(GString* note, const char* fmt, ...) G_GNUC_PRINTF(2, 3);
static void note_add(GString* note, const char* fmt, ...) {
    if (!note)
        return;
    va_list ap;
    va_start(ap, fmt);
    if (note->len)
        g_string_append(note, ", ");
    g_string_append_vprintf(note, fmt, ap);
    va_end(ap);
}

/* Merge. */
int dedupe_merge(Dedupe* d, const char* src, const char* into, int dry, GString* note, char* err, size_t errlen) {
    GPtrArray* st = g_ptr_array_new_with_free_func(g_free);
    GPtrArray* et = g_ptr_array_new_with_free_func(g_free);
    XmpMeta    sm = {0};
    XmpMeta    em = {0};
    int        rc = 0;
    if (xmp_read_tags(src, st) != 0 || xmp_read_meta(src, &sm) != 0) {
        snprintf(err, errlen, "cannot read %s", src);
        rc = -1;
    }
    else if (xmp_read_tags(into, et) != 0 || xmp_read_meta(into, &em) != 0) {
        snprintf(err, errlen, "cannot read %s", into);
        rc = -1;
    }
    if (rc == 0) {
        const char* yd    = em.date && *em.date ? em.date : sm.date;
        int         year  = yd && strlen(yd) >= 4 && isdigit((unsigned char)yd[0]) && isdigit((unsigned char)yd[1]) &&
                           isdigit((unsigned char)yd[2]) && isdigit((unsigned char)yd[3])
                                ? atoi(yd)
                                : 0;
        GString*    added = g_string_new(NULL);
        int         nadd  = 0;
        for (guint i = 0; i < st->len; i++) {
            char* t   = d && d->policy ? policy_rewrite(d->policy, st->pdata[i], year, NULL) : g_strdup(st->pdata[i]);
            int   dup = 0;
            for (guint j = 0; j < et->len && !dup; j++)
                dup = tag_same(t, et->pdata[j]);
            if (dup) {
                g_free(t);
                continue;
            }
            if (nadd++ < 4)
                g_string_append_printf(added, "%s%s", added->len ? ", " : "", t);
            g_ptr_array_add(et, t);
        }
        if (nadd)
            note_add(note, "+%d tag%s (%s%s)", nadd, nadd == 1 ? "" : "s", added->str, nadd > 4 ? ", ..." : "");
        g_string_free(added, TRUE);
        int   cchg    = 0;
        char* comment = merge_comment(em.comment, sm.comment, d ? d->prefer_new : 0, &cchg);
        if (cchg)
            note_add(note, "comment added");
        const char* ed   = em.date ? em.date : "";
        const char* sd   = sm.date ? sm.date : "";
        const char* date = ed;
        int         dchg = 0;
        if (*sd && strcmp(sd, ed)) {
            if (!*ed || (d && d->prefer_new)) {
                date = sd;
                dchg = 1;
                if (*ed)
                    note_add(note, "date changed to %s (was %s)", sd, ed);
                else
                    note_add(note, "date set to %s", sd);
            }
            else
                note_add(note, "date kept %s (the new copy has %s)", ed, sd);
        }
        int rating = em.rating;
        int rchg   = 0;
        if (sm.rating && sm.rating != em.rating) {
            if (!em.rating || (d && d->prefer_new)) {
                rating = sm.rating;
                rchg   = 1;
                note_add(note, em.rating ? "rating changed to %d (was %d)" : "rating set to %d", sm.rating, em.rating);
            }
            else
                note_add(note, "rating kept %d (the new copy has %d)", em.rating, sm.rating);
        }
        if ((nadd || cchg || dchg || rchg) && !dry) {
            rc = xmp_write_rated(into,
                                 (char**)et->pdata,
                                 nadd ? (int)et->len : -1,
                                 comment,
                                 date,
                                 cchg || dchg,
                                 rchg ? rating : XMP_RATING_KEEP,
                                 err,
                                 errlen) == 0
                     ? 1
                     : -1;
            if (rc > 0 && d)
                touched(d, into);
        }
        else
            rc = nadd || cchg || dchg || rchg;
        g_free(comment);
        if (note && !note->len)
            g_string_append(note, "nothing to merge");
    }
    g_ptr_array_free(st, TRUE);
    g_ptr_array_free(et, TRUE);
    xmp_meta_clear(&sm);
    xmp_meta_clear(&em);
    return rc;
}
