/* import.c: bring photos from outside a library into it. */
#define _GNU_SOURCE
#include "import.h"

#include <errno.h>
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <limits.h>
#include <signal.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "dedupe.h"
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

int import_trash(const char* src, const char* kept, char* err, size_t errlen) {
    struct stat a;
    struct stat b;
    if (stat(src, &a) != 0 || (kept && stat(kept, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino))
        return 0;
    GFile*  f  = g_file_new_for_path(src);
    GError* e  = NULL;
    int     rc = 1;
    if (!g_file_trash(f, NULL, &e)) {
        g_snprintf(err, errlen, "it could not go to the Trash: %s", e->message);
        g_error_free(e);
        rc = -1;
    }
    g_object_unref(f);
    if (rc > 0 && media_uses_sidecar(src)) {
        char* sc = media_sidecar(src);
        if (g_file_test(sc, G_FILE_TEST_EXISTS)) {
            GFile* sf = g_file_new_for_path(sc);
            g_file_trash(sf, NULL, NULL);
            g_object_unref(sf);
        }
        g_free(sc);
    }
    return rc;
}

/* The end of an import line for a source that --move takes away: what happened to it. kept counts the failures. */
static const char* gone_note(int r, const char* err, long* kept) {
    static char b[260];
    if (r > 0)
        return ", moved to the Trash";
    if (r == 0)
        return "";
    (*kept)++;
    g_snprintf(b, sizeof b, ", left where it is: %s", err);
    return b;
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

/* The extension of src, from its name or else its contents (g_free), "" if neither says. */
static char* src_ext(const char* src) {
    if (media_kind(src) == MEDIA_NONE) {
        const char* sn = media_sniff_ext(src);
        return g_strdup(sn ? sn : "");
    }
    const char* dot = strrchr(src, '.');
    return g_strdup(dot ? dot + 1 : "");
}

/* Converted on the way in? */
int import_converts(const Naming* n, int convert, const char* src) {
    char* ext = src_ext(src);
    char* kp  = g_strconcat("x.", ext, NULL);
    int   r = *ext && media_kind(kp) == MEDIA_IMAGE && naming_wants_convert(n, convert, ext) && !pathfix_animated(src);
    g_free(kp);
    g_free(ext);
    return r;
}

/* Convert to a JPEG in a private folder. */
/* The working folder and file of the conversion under way, for the signal handler: an interrupted run leaves neither.
 */
static char cur_dir[PATH_MAX];
static char cur_file[PATH_MAX];

/* SIGINT, SIGTERM, SIGHUP during a command-line import: remove the working file and folder, then die of the signal. */
static void on_signal(int sig) {
    if (cur_file[0])
        unlink(cur_file);
    if (cur_dir[0])
        rmdir(cur_dir);
    signal(sig, SIG_DFL);
    raise(sig);
}

/* Working folders left by a run that was killed outright: remove those over an hour old. */
void import_clear_stale(const char* root) {
    GDir*       d = g_dir_open(root, 0, NULL);
    const char* f;
    while (d && (f = g_dir_read_name(d))) {
        if (strncmp(f, ".qtag-import-", 13))
            continue;
        char*       p = g_build_filename(root, f, NULL);
        struct stat st;
        if (stat(p, &st) == 0 && S_ISDIR(st.st_mode) && time(NULL) - st.st_mtime > 3600)
            import_tmp_clear(g_strdup(p));
        g_free(p);
    }
    if (d)
        g_dir_close(d);
}

char* import_convert(const Naming* n, const char* root, const char* src, char** tmpdir, char* err, size_t errlen) {
    char* dir = g_build_filename(root ? root : g_get_tmp_dir(), ".qtag-import-XXXXXX", NULL);
    if (!g_mkdtemp(dir)) {
        g_snprintf(err, errlen, "cannot make a working folder: %s", g_strerror(errno));
        g_free(dir);
        return NULL;
    }
    char* base = g_path_get_basename(src);
    char* dot  = strrchr(base, '.');
    if (dot && dot != base)
        *dot = 0;
    char* name = g_strconcat(base, ".jpg", NULL);
    char* to   = g_build_filename(dir, name, NULL);
    char* ext  = src_ext(src);
    g_strlcpy(cur_dir, dir, sizeof cur_dir);
    g_strlcpy(cur_file, to, sizeof cur_file);
    int rc = pathfix_convert_copy(src, to, naming_quality_for(n, ext), err, errlen);
    g_free(ext);
    g_free(name);
    g_free(base);
    if (rc != 0) {
        import_tmp_clear(dir);
        g_free(to);
        return NULL;
    }
    *tmpdir = dir;
    return to;
}

/* Remove the working folder. */
void import_tmp_clear(char* tmpdir) {
    if (!tmpdir)
        return;
    if (!strcmp(tmpdir, cur_dir))
        cur_dir[0] = cur_file[0] = 0;
    GDir*       d = g_dir_open(tmpdir, 0, NULL);
    const char* f;
    while (d && (f = g_dir_read_name(d))) {
        char* p = g_build_filename(tmpdir, f, NULL);
        g_remove(p);
        g_free(p);
    }
    if (d)
        g_dir_close(d);
    g_rmdir(tmpdir);
    g_free(tmpdir);
}

/* Bring the photos among srcs into the library (see import.h). */
long import_run(const GPtrArray* srcs, const char* root, const Naming* n, const ImportOpts* o, FILE* out) {
    PhotoList   pl  = {0};
    GHashTable* cl  = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    long        ok  = 0;
    long        du  = 0;
    long        mg  = 0;
    long        cv  = 0;
    long        bad = 0;
    long        kp  = 0; /* --move: sources that could not go to the Trash */
    size_t      rl  = strlen(root);
    Dedupe*     dd  = o->dedupe ? dedupe_open(root, o->cache, o->policy, o->prefer_new) : NULL;
    if (dd)
        dedupe_progress(dd, 1);
    struct sigaction sa = {0};
    struct sigaction was[3];
    const int        sigs[3] = {SIGINT, SIGTERM, SIGHUP};
    sa.sa_handler            = on_signal;
    for (int k = 0; k < 3; k++)
        sigaction(sigs[k], &sa, &was[k]);
    if (!o->dry_run)
        import_clear_stale(root);
    import_collect(srcs, &pl);
    for (guint i = 0; i < srcs->len;
         i++) { /* a file given by name that is not a photo or video is said, not silently dropped */
        const char* p = srcs->pdata[i];
        if (g_file_test(p, G_FILE_TEST_IS_REGULAR) && media_kind(p) == MEDIA_NONE && !media_sniff_ext(p)) {
            fprintf(out, "%s: not a photo or video qtag knows: skipped\n", p);
            bad++;
        }
    }
    if (!pl.n && !bad)
        fprintf(out, "no photos or videos found\n");
    for (size_t i = 0; i < pl.n; i++) {
        const char* src      = pl.paths[i];
        char        err[200] = "";
        char*       tdir     = NULL;
        char*       work     = NULL; /* what is brought in: src, or its JPEG */
        int         conv     = import_converts(n, o->convert, src);
        if (conv) {
            work = import_convert(n,
                                  o->dry_run ? NULL : root,
                                  src,
                                  &tdir,
                                  err,
                                  sizeof err); /* a dry run writes no photo */
            if (!work) {
                fprintf(out, "%s: FAILED: %s\n", src, err);
                bad++;
                continue;
            }
        }
        else
            work = g_strdup(src);
        char* same = NULL;
        char* into = dd ? dedupe_find(dd, work, &same) : NULL;
        if (into && o->dedupe) { /* the picture is already in: its tags and the rest go into that one */
            GString* note = g_string_new(NULL);
            int      rc   = dedupe_merge(dd, work, into, o->dry_run, note, err, sizeof err);
            if (rc < 0) {
                fprintf(out, "%s: FAILED: %s\n", src, err);
                bad++;
            }
            else {
                fprintf(out,
                        "%s: same picture as %s: %s%s%s\n",
                        src,
                        same,
                        o->dry_run && rc > 0 ? "would merge " : "",
                        note->str,
                        !o->move     ? ""
                        : o->dry_run ? ", would move it to the Trash"
                                     : gone_note(import_trash(src, into, err, sizeof err), err, &kp));
                mg++;
            }
            g_string_free(note, TRUE);
        }
        else {
            int   dup = 0;
            char* to  = import_target(n, root, work, cl, &dup);
            if (conv && !dup) { /* converted again it is not the same file: the same picture where it would go is */
                char* dir = g_path_get_dirname(to);
                char* hit = dedupe_same_in(dir, work);
                dup       = hit != NULL;
                g_free(hit);
                g_free(dir);
            }
            if (dup) {
                fprintf(out,
                        "%s: already there%s\n",
                        src,
                        !o->move     ? ""
                        : o->dry_run ? ", would move it to the Trash"
                                     : gone_note(import_trash(src, to, err, sizeof err), err, &kp));
                du++;
            }
            else if (o->dry_run || import_file(work, to, conv ? 1 : o->move, err, sizeof err) == 0) {
                const char* g = !o->dry_run && conv && o->move /* the original HEIC: kept, in the Trash */
                                    ? gone_note(import_trash(src, to, err, sizeof err), err, &kp)
                                    : "";
                fprintf(out,
                        "%s -> %s%s%s\n",
                        src,
                        !strncmp(to, root, rl) && to[rl] == '/' ? to + rl + 1 : to,
                        o->dry_run ? (conv ? (o->move ? "  (would convert; the original to the Trash)"
                                                      : "  (would convert and copy)")
                                           : (o->move ? "  (would move)" : "  (would copy)"))
                        : conv     ? "  (converted)"
                                   : "",
                        g);
                if (dd && !(o->dry_run && conv)) {
                    if (o->dry_run)
                        dedupe_add_planned(dd, src, to);
                    else
                        dedupe_add(dd, to);
                }
                ok++;
                cv += conv;
            }
            else {
                fprintf(out, "%s: FAILED: %s\n", src, err);
                bad++;
            }
            g_free(to);
        }
        g_free(into);
        g_free(same);
        g_free(work);
        import_tmp_clear(tdir);
    }
    char what[80];
    g_snprintf(what,
               sizeof what,
               "%s",
               o->dry_run ? (o->move ? "would be moved in" : "would be copied in")
               : o->move  ? "moved in"
                          : "copied in");
    fprintf(out, "%ld %s", ok, what);
    if (cv)
        fprintf(out, " (%ld converted)", cv);
    if (o->dedupe)
        fprintf(out, ", %ld merged", mg);
    fprintf(out, ", %ld already there, %ld failed", du, bad);
    if (kp)
        fprintf(out, ", %ld left where they were (no Trash)", kp);
    fputc('\n', out);
    dedupe_free(dd);
    for (int k = 0; k < 3; k++)
        sigaction(sigs[k], &was[k], NULL);
    g_hash_table_destroy(cl);
    photolist_free(&pl);
    return bad + kp;
}
