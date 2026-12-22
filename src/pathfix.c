/* pathfix.c: rename and move photos to match the naming pattern. */
#define _GNU_SOURCE
#include "pathfix.h"

#include <errno.h>
#include <fcntl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <setjmp.h>
#include <stdio.h>
#include <unistd.h>
/* after stdio.h, which it needs */
#include <glib/gstdio.h>
#include <jpeglib.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "heif.h"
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

/* Are a and b the same file (a case-only rename on a drive that ignores case)? */
static int same_file(const char* a, const char* b) {
    struct stat x;
    struct stat y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}

/* Move one file; a rename that only changes case goes through a temporary name, so it also works where case is
 * ignored. */
static int move_case(const char* from, const char* to, char* err, size_t errlen) {
    if (!same_file(from, to))
        return move_one(from, to, err, errlen);
    char* tmp = g_strconcat(to, ".qtag-case", NULL);
    int   rc  = move_one(from, tmp, err, errlen);
    if (rc == 0 && (rc = move_one(tmp, to, err, errlen)) != 0) {
        char e2[100];
        move_one(tmp, from, e2, sizeof e2);
    }
    g_free(tmp);
    return rc;
}

/* Remove the folders from's going left empty, up to (not including) root. */
static void tidy_dirs(const char* root, const char* from) {
    char* d = g_path_get_dirname(from);
    while (inside(d, root) && g_rmdir(d) == 0) {
        char* up = g_path_get_dirname(d);
        g_free(d);
        d = up;
    }
    g_free(d);
}

/* Is something other than from (itself, under another case) at to? */
static int taken(const char* from, const char* to) {
    struct stat st;
    return lstat(to, &st) == 0 && !same_file(from, to);
}

/* Move a photo and its sidecar. */
int pathfix_move(const char* root, const char* from, const char* to, char* err, size_t errlen) {
    struct stat st;
    if (!strcmp(from, to))
        return 0;
    if (taken(from, to)) {
        g_snprintf(err, errlen, "something is already there");
        return -1;
    }
    char* fs = media_uses_sidecar(from) ? media_sidecar(from) : NULL;
    char* ts = NULL;
    if (fs && lstat(fs, &st) != 0)
        g_clear_pointer(&fs, g_free);
    if (fs) {
        ts = media_sidecar(to);
        if (taken(fs, ts)) {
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
        rc = move_case(from, to, err, errlen);
    if (rc == 0 && fs && move_case(fs, ts, err, errlen) != 0) {
        char e2[100];
        move_case(to, from, e2, sizeof e2); /* put the photo back beside its sidecar */
        rc = -1;
    }
    if (rc == 0)
        tidy_dirs(root, from);
    g_free(fs);
    g_free(ts);
    return rc;
}

/*
 *  -- Converting a still to JPEG --
 */

struct cerr {
    struct jpeg_error_mgr pub;
    jmp_buf               jb;
};

static void cerr_exit(j_common_ptr c) {
    longjmp(((struct cerr*)c->err)->jb, 1);
}

/* Encode pb (RGB, no alpha) as a JPEG into out, with an EXIF block (TIFF bytes) and an XMP packet if given. */
static int write_jpeg(GdkPixbuf*    pb,
                      FILE*         out,
                      int           quality,
                      const guint8* exif,
                      size_t        exif_len,
                      const char*   xmp,
                      size_t        xmp_len,
                      const guint8* icc,
                      size_t        icc_len,
                      char*         err,
                      size_t        errlen) {
    struct jpeg_compress_struct c;
    struct cerr                 ce;
    c.err             = jpeg_std_error(&ce.pub);
    ce.pub.error_exit = cerr_exit;
    jpeg_create_compress(&c);
    if (setjmp(ce.jb)) {
        char m[JMSG_LENGTH_MAX] = "";
        ce.pub.format_message((j_common_ptr)&c, m);
        g_snprintf(err, errlen, "JPEG error: %s", m);
        jpeg_destroy_compress(&c);
        return -1;
    }
    jpeg_stdio_dest(&c, out);
    c.image_width      = (JDIMENSION)gdk_pixbuf_get_width(pb);
    c.image_height     = (JDIMENSION)gdk_pixbuf_get_height(pb);
    c.input_components = 3;
    c.in_color_space   = JCS_RGB;
    jpeg_set_defaults(&c);
    jpeg_set_quality(&c, quality, TRUE);
    c.optimize_coding = TRUE;
    jpeg_start_compress(&c, TRUE);
    if (exif && exif_len + 6 <= 65533) {
        guint8* b = g_malloc(exif_len + 6);
        memcpy(b, "Exif\0\0", 6);
        memcpy(b + 6, exif, exif_len);
        jpeg_write_marker(&c, JPEG_APP0 + 1, b, (unsigned)(exif_len + 6));
        g_free(b);
    }
    if (xmp) {
        static const char ns[] = "http://ns.adobe.com/xap/1.0/";
        guint8*           b    = g_malloc(sizeof ns + xmp_len);
        memcpy(b, ns, sizeof ns); /* with its NUL */
        memcpy(b + sizeof ns, xmp, xmp_len);
        jpeg_write_marker(&c, JPEG_APP0 + 1, b, (unsigned)(sizeof ns + xmp_len));
        g_free(b);
    }
    if (icc && icc_len + 14 <= 65533) { /* a colour profile: ICC_PROFILE, chunk 1 of 1 */
        guint8* b = g_malloc(icc_len + 14);
        memcpy(b, "ICC_PROFILE\0\1\1", 14);
        memcpy(b + 14, icc, icc_len);
        jpeg_write_marker(&c, JPEG_APP0 + 2, b, (unsigned)(icc_len + 14));
        g_free(b);
    }
    const guint8* px     = gdk_pixbuf_read_pixels(pb);
    int           stride = gdk_pixbuf_get_rowstride(pb);
    while (c.next_scanline < c.image_height) {
        JSAMPROW row = (JSAMPROW)(px + (size_t)c.next_scanline * stride);
        jpeg_write_scanlines(&c, &row, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_destroy_compress(&c);
    return 0;
}

/* A PNG's eXIf chunk (TIFF bytes, g_free), or NULL. */
static guint8* png_exif(const char* path, size_t* len) {
    gchar* b = NULL;
    gsize  n = 0;
    if (!g_file_get_contents(path, &b, &n, NULL))
        return NULL;
    guint8* out = NULL;
    if (n > 8 && !memcmp(b,
                         "\x89PNG\r\n"
                         "\x1a\n",
                         8)) {
        for (gsize p = 8; p + 12 <= n;) {
            const guint8* c  = (const guint8*)b + p;
            guint32       cl = (guint32)c[0] << 24 | (guint32)c[1] << 16 | (guint32)c[2] << 8 | c[3];
            if (p + 12 + cl > n)
                break;
            if (!memcmp(c + 4, "eXIf", 4)) {
                out  = g_memdup2(c + 8, cl);
                *len = cl;
                break;
            }
            if (!memcmp(c + 4, "IDAT", 4) || !memcmp(c + 4, "IEND", 4))
                break;
            p += 12 + cl;
        }
    }
    g_free(b);
    return out;
}

/* The smallest EXIF that holds a date taken ("YYYY-MM-DD HH:MM:SS"): IFD0 pointing at an EXIF IFD with
 * DateTimeOriginal. TIFF bytes, big-endian (g_free). */
static guint8* exif_with_date(const char* date, size_t* len) {
    static const guint8 head[] = {
        'M',  'M',  0, 42, 0, 0, 0, 8,               /* header, IFD0 at 8 */
        0,    1,                                     /* IFD0: one entry */
        0x87, 0x69, 0, 4,  0, 0, 0, 1,  0, 0, 0, 26, /* ExifIFD pointer -> 26 */
        0,    0,    0, 0,                            /* no next IFD */
        0,    1,                                     /* EXIF IFD: one entry */
        0x90, 0x03, 0, 2,  0, 0, 0, 20, 0, 0, 0, 44, /* DateTimeOriginal, ASCII, 20 bytes at 44 */
        0,    0,    0, 0,                            /* no next IFD */
    };
    guint8* b = g_malloc0(sizeof head + 20);
    memcpy(b, head, sizeof head);
    g_strlcpy((char*)b + sizeof head, date, 20);
    b[sizeof head + 4] = b[sizeof head + 7] = ':';
    *len                                    = sizeof head + 20;
    return b;
}

/* Set the Orientation tag of EXIF (TIFF bytes) to 1 (upright), when it has one: the picture was turned already. */
static void exif_upright(guint8* t, size_t n) {
    if (n < 8 || (t[0] != 'I' && t[0] != 'M') || t[1] != t[0])
        return;
    int le = t[0] == 'I';
#define R16(p) (le ? (unsigned)((p)[0] | ((p)[1] << 8)) : (unsigned)(((p)[0] << 8) | (p)[1]))
#define R32(p)                                                                           \
    (le ? (unsigned)((p)[0] | ((p)[1] << 8) | ((p)[2] << 16) | ((unsigned)(p)[3] << 24)) \
        : (unsigned)(((unsigned)(p)[0] << 24) | ((p)[1] << 16) | ((p)[2] << 8) | (p)[3]))
    unsigned off = R32(t + 4);
    if (off + 2 > n)
        return;
    unsigned cnt = R16(t + off);
    for (unsigned i = 0; i < cnt && off + 2 + (i + 1) * 12 <= n; i++) {
        guint8* e = t + off + 2 + i * 12;
        if (R16(e) == 0x0112 && R16(e + 2) == 3) {
            if (le) {
                e[8] = 1;
                e[9] = 0;
            }
            else {
                e[8] = 0;
                e[9] = 1;
            }
        }
    }
#undef R16
#undef R32
}

/* Is the image at path an animation (a GIF or WebP with more than one frame)? */
int        pathfix_animated(const char* path);
static int animated(const char* path) {
    const char* dot = strrchr(path, '.');
    if (!dot || (g_ascii_strcasecmp(dot, ".gif") && g_ascii_strcasecmp(dot, ".webp")))
        return 0;
    GdkPixbufAnimation* a = gdk_pixbuf_animation_new_from_file(path, NULL);
    int                 r = a && !gdk_pixbuf_animation_is_static_image(a);
    if (a)
        g_object_unref(a);
    return r;
}

/* Keep from's time on to, then send from and its sidecar (side, if has_side) to the Trash; on failure to is removed
 * again. 0 ok. */
static int finish_convert(const char* root,
                          const char* from,
                          const char* to,
                          const char* side,
                          int         has_side,
                          char*       err,
                          size_t      errlen) {
    struct stat st;
    GError*     e  = NULL;
    int         rc = 0;
    if (stat(from, &st) == 0) {
        struct timespec ts[2] = {st.st_atim, st.st_mtim};
        utimensat(AT_FDCWD, to, ts, 0);
    }
    GFile* f = g_file_new_for_path(from);
    if (!g_file_trash(f, NULL, &e)) {
        g_snprintf(err, errlen, "the original could not go to the Trash: %s", e->message);
        g_clear_error(&e);
        rc = -1;
    }
    g_object_unref(f);
    if (rc == 0 && has_side) {
        GFile* sf = g_file_new_for_path(side);
        g_file_trash(sf, NULL, NULL);
        g_object_unref(sf);
    }
    if (rc == 0)
        tidy_dirs(root, from);
    return rc;
}

/* Convert the still at from to a PNG or TIFF at to, losslessly (transparency kept). Its sidecar is copied to the new
 * file's sidecar; a date the original carried only in its own EXIF goes into it as the Date field. */
static int convert_lossless(const char* root, const char* from, const char* to, char* err, size_t errlen) {
    char* nside = media_sidecar(to);
    if (taken(from, to) || g_file_test(nside, G_FILE_TEST_EXISTS)) {
        g_snprintf(err, errlen, "something is already there");
        g_free(nside);
        return -1;
    }
    GError*    e  = NULL;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file(from, &e);
    if (!pb) {
        g_snprintf(err, errlen, "cannot read the picture: %s", e ? e->message : "unknown format");
        g_clear_error(&e);
        g_free(nside);
        return -1;
    }
    GdkPixbuf* up    = gdk_pixbuf_apply_embedded_orientation(pb);
    int        w     = gdk_pixbuf_get_width(up);
    int        h     = gdk_pixbuf_get_height(up);
    int        tiff  = g_str_has_suffix(to, ".tif");
    char*      side  = media_sidecar(from);
    gchar*     xmp   = NULL;
    gsize      xl    = 0;
    int        hasx  = g_file_get_contents(side, &xmp, &xl, NULL);
    char*      odate = xmp_tiff_file_date(from);
    char*      dir   = g_path_get_dirname(to);
    char*      tmp   = g_build_filename(dir, tiff ? ".qtag-convert-XXXXXX.tif" : ".qtag-convert-XXXXXX.png", NULL);
    int        rc    = 0;
    g_object_unref(pb);
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        g_snprintf(err, errlen, "cannot make the folder: %s", g_strerror(errno));
        rc = -1;
    }
    int fd = rc == 0 ? g_mkstemp_full(tmp, O_RDWR, 0644) : -1;
    if (rc == 0 && fd < 0) {
        g_snprintf(err, errlen, "cannot write in the folder");
        rc = -1;
    }
    if (fd >= 0)
        close(fd);
    if (rc == 0) {
        char* keys[] = {"compression", NULL};
        char* vals[] = {tiff ? "8" : "9", NULL}; /* TIFF: deflate; PNG: the smallest */
        if (!gdk_pixbuf_savev(up, tmp, tiff ? "tiff" : "png", keys, vals, &e)) {
            g_snprintf(err, errlen, "cannot write the %s: %s", tiff ? "TIFF" : "PNG", e ? e->message : "?");
            g_clear_error(&e);
            rc = -1;
        }
    }
    int gw = 0;
    int gh = 0;
    if (rc == 0 && (!gdk_pixbuf_get_file_info(tmp, &gw, &gh) || gw != w || gh != h)) {
        g_snprintf(err, errlen, "the new file does not read back");
        rc = -1;
    }
    int placed = 0; /* to is ours: the new file */
    if (rc == 0 && (taken(from, to) || g_rename(tmp, to) != 0)) {
        g_snprintf(err, errlen, "something is already there");
        rc = -1;
    }
    else if (rc == 0)
        placed = 1;
    if (rc != 0 && !placed)
        g_unlink(tmp);
    int side_made = 0;
    if (rc == 0 && hasx) {
        if (g_file_set_contents(nside, xmp, (gssize)xl, NULL))
            side_made = 1;
        else {
            g_snprintf(err, errlen, "cannot write the new sidecar");
            rc = -1;
        }
    }
    if (odate && strlen(odate) > 10 && odate[10] == ' ')
        odate[10] = 'T';    /* XMP's form */
    if (rc == 0 && odate) { /* the original's own EXIF date would be lost: keep it as the Date field */
        XmpMeta m = {0};
        xmp_read_meta(to, &m);
        if (!m.date || !*m.date) {
            char e2[160] = "";
            if (xmp_write_all(to, NULL, -1, m.comment, odate, 1, e2, sizeof e2) == 0)
                side_made = 1;
            else {
                g_snprintf(err, errlen, "cannot write the date to the new sidecar: %s", e2);
                rc = -1;
            }
        }
        xmp_meta_clear(&m);
    }
    if (rc == 0 && finish_convert(root, from, to, side, hasx, err, errlen) != 0)
        rc = -1;
    if (rc != 0 && placed) { /* undo only what this made */
        g_unlink(to);
        if (side_made)
            g_unlink(nside);
    }
    g_object_unref(up);
    g_free(xmp);
    g_free(odate);
    g_free(side);
    g_free(nside);
    g_free(dir);
    g_free(tmp);
    return rc;
}

/* Public name of animated(). */
int pathfix_animated(const char* path) {
    return animated(path);
}

/* Convert the still at from to a JPEG at to. keep: the original stays where it is (else it goes to the Trash). */
static int
convert_jpeg(const char* root, const char* from, const char* to, int quality, int keep, char* err, size_t errlen) {
    if (taken(from, to)) {
        g_snprintf(err, errlen, "something is already there");
        return -1;
    }
    GError*    e  = NULL;
    GdkPixbuf* pb = gdk_pixbuf_new_from_file(from, &e);
    if (!pb) {
        g_snprintf(err, errlen, "cannot read the picture: %s", e ? e->message : "unknown format");
        g_clear_error(&e);
        return -1;
    }
    GdkPixbuf* up = gdk_pixbuf_apply_embedded_orientation(pb);
    g_object_unref(pb);
    int        w   = gdk_pixbuf_get_width(up);
    int        h   = gdk_pixbuf_get_height(up);
    GdkPixbuf* rgb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, w, h); /* transparency goes onto white */
    gdk_pixbuf_fill(rgb, 0xffffffff);
    if (gdk_pixbuf_get_has_alpha(up))
        gdk_pixbuf_composite(up, rgb, 0, 0, w, h, 0, 0, 1, 1, GDK_INTERP_NEAREST, 255);
    else
        gdk_pixbuf_copy_area(up, 0, 0, w, h, rgb, 0, 0);
    g_object_unref(up);

    size_t xlen     = 0;
    char*  side     = media_sidecar(from);
    gchar* xmp      = NULL;
    gsize  xl       = 0;
    int    has_side = g_file_get_contents(side, &xmp, &xl, NULL);
    xlen            = has_side ? xl : 0;
    size_t  elen    = 0;
    guint8* exif    = heif_is(from) ? heif_exif(from, &elen) : png_exif(from, &elen);
    guint8* icc     = NULL;
    size_t  icclen  = 0;
    if (exif && heif_is(from)) {
        exif_upright(exif, elen); /* the HEIF loader has turned the picture upright */
        if (elen + 6 > 65533) {   /* too big for a JPEG's EXIF block: keep the date */
            char* d = xmp_tiff_file_date(from);
            g_free(exif);
            exif = d ? exif_with_date(d, &elen) : NULL;
            g_free(d);
        }
    }
    if (heif_is(from))
        icc = heif_icc(from, &icclen);
    if (!exif) {
        char* d = xmp_tiff_file_date(from);
        if (d)
            exif = exif_with_date(d, &elen);
        g_free(d);
    }
    int rc = 0;
    if (xmp && xlen + 29 > 65533) {
        g_snprintf(err, errlen, "its sidecar is too big to go inside a JPEG");
        rc = -1;
    }
    char* dir = g_path_get_dirname(to);
    if (rc == 0 && g_mkdir_with_parents(dir, 0755) != 0) {
        g_snprintf(err, errlen, "cannot make the folder: %s", g_strerror(errno));
        rc = -1;
    }
    char* tmp = g_build_filename(dir, ".qtag-convert-XXXXXX", NULL);
    int   fd  = rc == 0 ? g_mkstemp(tmp) : -1;
    if (rc == 0 && fd < 0) {
        g_snprintf(err, errlen, "cannot write in the folder");
        rc = -1;
    }
    if (rc == 0) {
        FILE* fp = fdopen(fd, "wb");
        rc       = write_jpeg(rgb, fp, quality, exif, elen, xmp, xlen, icc, icclen, err, errlen);
        if (fflush(fp) != 0 || fsync(fd) != 0 || fchmod(fd, 0644) != 0) {
            if (rc == 0)
                g_snprintf(err, errlen, "cannot write the JPEG");
            rc = -1;
        }
        fclose(fp);
        int gw = 0;
        int gh = 0;
        if (rc == 0 && (!gdk_pixbuf_get_file_info(tmp, &gw, &gh) || gw != w || gh != h)) {
            g_snprintf(err, errlen, "the new JPEG does not read back");
            rc = -1;
        }
        if (rc == 0 && taken(from, to)) {
            g_snprintf(err, errlen, "something is already there");
            rc = -1;
        }
        if (rc == 0 && g_rename(tmp, to) != 0) {
            g_snprintf(err, errlen, "%s", g_strerror(errno));
            rc = -1;
        }
        if (rc != 0)
            g_unlink(tmp);
    }
    if (rc == 0 && keep) { /* the original stays; the copy has its time */
        struct stat st;
        if (stat(from, &st) == 0) {
            struct timespec ts[2] = {st.st_atim, st.st_mtim};
            utimensat(AT_FDCWD, to, ts, 0);
        }
    }
    else if (rc == 0 && finish_convert(root, from, to, side, has_side, err, errlen) != 0) {
        g_unlink(to);
        rc = -1;
    }
    g_object_unref(rgb);
    g_free(xmp);
    g_free(exif);
    g_free(icc);
    g_free(side);
    g_free(dir);
    g_free(tmp);
    return rc;
}

/* Convert the still at from to the format of to's extension. */
int pathfix_convert(const char* root, const char* from, const char* to, int quality, char* err, size_t errlen) {
    if (!g_str_has_suffix(to, ".jpg"))
        return convert_lossless(root, from, to, err, errlen);
    return convert_jpeg(root, from, to, quality, 0, err, errlen);
}

/* Convert the still at from to a JPEG at to and leave the original where it is. */
int pathfix_convert_copy(const char* from, const char* to, int quality, char* err, size_t errlen) {
    return convert_jpeg(NULL, from, to, quality, 1, err, errlen);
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

/* The index line for path when it still matches the file; NULL otherwise. */
static IndexRow* row_for(GHashTable* rows, const char* path, const char* rel) {
    IndexRow*   r = rows ? g_hash_table_lookup(rows, rel) : NULL;
    struct stat st;
    if (r && stat(path, &st) == 0 && st.st_size == r->size) {
        char* sp = media_stamp(path, &st);
        int   ok = !strcmp(sp, r->stamp);
        g_free(sp);
        if (ok)
            return r;
    }
    return NULL;
}

/* The date for path: the index line's when it is current, else read from the photo. g_free. *type gets what its
 * contents are, from a current line (NULL: not known). */
static char* date_for(GHashTable* rows, const char* path, const char* rel, const char** type) {
    IndexRow* r = row_for(rows, path, rel);
    *type       = r && r->type && *r->type && strcmp(r->type, "-") ? r->type : NULL; /* "-": look again */
    if (r)
        return *r->date ? g_strdup(r->date) : NULL;
    return pathfix_read_date(path);
}

/* strverscmp on IndexRow paths. */
static int row_cmp(gconstpointer a, gconstpointer b) {
    const IndexRow* x = *(IndexRow* const*)a;
    const IndexRow* y = *(IndexRow* const*)b;
    return strverscmp(x->path, y->path);
}

/* Plan one photo. */
PfKind pathfix_plan(const Naming* n,
                    const char*   root,
                    const char*   rel,
                    const char*   date,
                    int           convert,
                    GHashTable*   claimed,
                    char**        target,
                    char**        why,
                    char**        setdate,
                    const char*   type) {
    *target = NULL;
    *why    = NULL;
    if (setdate)
        *setdate = NULL;
    char*       abs   = g_build_filename(root, rel, NULL);
    const char* dot   = strrchr(rel, '.');
    const char* ext   = dot && !strchr(dot, '/') ? dot + 1 : "";
    const char* nexto = NULL;
    PfKind      k;
    const char* real =
        media_ext_mismatch(abs, type); /* its contents are another kind of file than its extension says */
    char* kpath = real ? g_strconcat("x.", real, NULL) : NULL;
    if (real)
        ext = real;
    if (media_kind(real ? kpath : abs) == MEDIA_IMAGE && naming_wants_convert(n, convert, ext) &&
        !naming_left_alone(n, rel)) {
        if (animated(abs)) {
            *why = g_strdup_printf("animated, kept as %s", ext);
            g_free(abs);
            g_free(kpath);
            return PF_KEPT;
        }
        nexto = naming_preferred_format(n);
    }
    char* t = NULL;
    char* w = NULL;
    g_free(kpath);
    NameCheck st = naming_check(n, rel, date, 0, 1, 1, nexto ? nexto : real, &t, &w);
    k            = st == NC_OK         ? PF_OK
                   : st == NC_LEFT     ? PF_LEFT
                   : st == NC_UNKNOWN  ? PF_UNKNOWN
                   : st == NC_CONFLICT ? PF_CONFLICT
                   : nexto             ? PF_CONVERT
                                       : PF_FIX;
    if (k == PF_FIX || k == PF_CONVERT) {
        char* tabs = g_build_filename(root, t, NULL);
        if ((claimed && g_hash_table_contains(claimed, t)) || taken(abs, tabs)) {
            k = PF_TAKEN;
            g_free(w);
            w = g_strdup("that name is already in use");
        }
        else if (claimed)
            g_hash_table_add(claimed, g_strdup(t));
        g_free(tabs);
    }
    if (k == PF_FIX && real && w) { /* "format" here is the extension its contents call for */
        char*  up    = g_ascii_strup(!strcmp(real, "jpg") ? "jpeg" : !strcmp(real, "tif") ? "tiff" : real, -1);
        char*  lo    = g_strdup_printf("extension (it is a %s file)", up);
        char** parts = g_strsplit(w, "format", 2);
        char*  w2    = g_strjoinv(lo, parts);
        g_strfreev(parts);
        g_free(w);
        w = w2;
        g_free(lo);
        g_free(up);
    }
    if (k == PF_CONVERT) { /* "convert png to jpg", then any other change */
        char*    lo = g_ascii_strdown(ext, -1);
        GString* g  = g_string_new(NULL);
        g_string_printf(g, "convert %s to %s", lo, nexto);
        char** ands = g_strsplit(w, " and ", -1);
        char*  flat = g_strjoinv(", ", ands);
        char** each = g_strsplit(flat, ", ", -1);
        for (char** q = each; *q; q++)
            if (strcmp(*q, "format"))
                g_string_append_printf(g, ", %s", *q);
        g_strfreev(ands);
        g_strfreev(each);
        g_free(flat);
        g_free(lo);
        g_free(w);
        w = g_string_free(g, FALSE);
    }
    if ((k == PF_OK || k == PF_FIX || k == PF_CONVERT) && (!date || !*date)) {
        char* pd = pathfix_path_date(n, rel);
        if (pd && k == PF_OK) {
            k = PF_DATE;
            g_free(w);
            w = g_strdup_printf("no date of its own: set %s from its path", pd);
        }
        else if (pd) {
            char* w2 = g_strdup_printf("%s; date %s from its path", w ? w : "", pd);
            g_free(w);
            w = w2;
        }
        if (setdate)
            *setdate = pd;
        else
            g_free(pd);
    }
    *target = t;
    *why    = w;
    g_free(abs);
    return k;
}

int pathfix_name_date(const Naming* n,
                      const char*   root,
                      const char*   rel,
                      int           convert,
                      GHashTable*   claimed,
                      char**        target,
                      char**        date,
                      const char*   type) {
    *target = NULL;
    *date   = pathfix_path_date(n, rel);
    if (!*date)
        return 0;
    char*       abs   = g_build_filename(root, rel, NULL);
    const char* dot   = strrchr(rel, '.');
    const char* real  = media_ext_mismatch(abs, type);
    const char* ext   = real ? real : dot && !strchr(dot, '/') ? dot + 1 : "";
    char*       kpath = g_strconcat("x.", ext, NULL);
    const char* nexto = media_kind(kpath) == MEDIA_IMAGE && naming_wants_convert(n, convert, ext) &&
                                !naming_left_alone(n, rel) && !animated(abs)
                            ? naming_preferred_format(n)
                            : NULL;
    g_free(kpath);
    char*     t  = NULL;
    NameCheck st = naming_check(n, rel, *date, 1, 1, 1, nexto ? nexto : real, &t, NULL);
    int       ok = 1;
    if (st == NC_FIX && t) {
        char* tabs = g_build_filename(root, t, NULL);
        if ((claimed && g_hash_table_contains(claimed, t)) || taken(abs, tabs))
            ok = 0;
        else if (claimed)
            g_hash_table_add(claimed, g_strdup(t));
        g_free(tabs);
        *target = t;
        t       = NULL;
    }
    g_free(t);
    g_free(abs);
    if (!ok) {
        g_clear_pointer(target, g_free);
        g_clear_pointer(date, g_free);
    }
    return ok;
}

char* pathfix_path_date(const Naming* n, const char* rel) {
    NameParts    p;
    NDate        fo = {0};
    const NDate* d;
    if (naming_match(n, rel, &p))
        d = p.fdate.prec >= p.ddate.prec ? &p.fdate : &p.ddate;
    else if (naming_file_date(n, rel, &fo)) /* the folders do not read: the file name alone */
        d = &fo;
    else
        return NULL;
    char* r = NULL;
    switch (d->prec) {
        case 0:
            break;
        case 1:
            r = g_strdup_printf("%04d", d->v[1]);
            break;
        case 2:
            r = g_strdup_printf("%04d-%02d", d->v[1], d->v[2]);
            break;
        case 3:
            r = g_strdup_printf("%04d-%02d-%02d", d->v[1], d->v[2], d->v[3]);
            break;
        case 4:
        case 5:
            r = g_strdup_printf("%04d-%02d-%02dT%02d:%02d", d->v[1], d->v[2], d->v[3], d->v[4], d->v[5]);
            break;
        default:
            r = g_strdup_printf("%04d-%02d-%02dT%02d:%02d:%02d", d->v[1], d->v[2], d->v[3], d->v[4], d->v[5], d->v[6]);
            break;
    }
    naming_parts_clear(&p);
    return r;
}

int pathfix_set_date(const char* path, const char* date, char* err, size_t errlen) {
    XmpMeta m = {0};
    if (xmp_read_meta(path, &m) != 0) {
        g_snprintf(err, errlen, "cannot read its metadata");
        return -1;
    }
    int rc = xmp_write_all(path, NULL, -1, m.comment, date, 1, err, errlen);
    xmp_meta_clear(&m);
    return rc == 0 ? 0 : -1;
}

/* --check-paths / --fix-paths. */
long pathfix_run(const PhotoList* pl,
                 const char*      root,
                 const Naming*    n,
                 const char*      cache_file,
                 int              fix,
                 int              convert,
                 FILE*            out) {
    size_t      rl        = strlen(root);
    GHashTable* rows      = cache_file ? index_load(cache_file, NULL) : NULL;
    GHashTable* claimed   = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GHashTable* moved     = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free); /* old rel -> new rel */
    GHashTable* dated     = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free); /* (new) rel -> date */
    long        cnt[PF_N] = {0};
    long        nfail     = 0;
    for (size_t i = 0; i < pl->n; i++) {
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        const char* ty   = NULL;
        char*       date = date_for(rows, path, rel, &ty);
        char*       to   = NULL;
        char*       why  = NULL;
        char*       sd   = NULL;
        PfKind      k    = pathfix_plan(n, root, rel, date, convert, claimed, &to, &why, &sd, ty);
        if (k == PF_DATE) {
            char err[200] = "";
            if (!fix)
                fprintf(out, "%s: %s\n", rel, why);
            else if (pathfix_set_date(path, sd, err, sizeof err) == 0) {
                fprintf(out, "%s: date %s from its path (done)\n", rel, sd);
                g_hash_table_replace(dated, g_strdup(rel), g_strdup(sd));
            }
            else {
                nfail++;
                cnt[k]--;
                fprintf(out, "%s: date %s from its path (FAILED: %s)\n", rel, sd, err);
            }
        }
        else if (k == PF_FIX || k == PF_CONVERT) {
            if (!fix)
                fprintf(out, "%s -> %s  (%s)\n", rel, to, why);
            else {
                char  err[200] = "";
                char* abs      = g_build_filename(root, to, NULL);
                int   rc       = k == PF_CONVERT
                                     ? pathfix_convert(root,
                                               path,
                                               abs,
                                               naming_quality_for(n, strrchr(path, '.') ? strrchr(path, '.') + 1 : ""),
                                               err,
                                               sizeof err)
                                     : pathfix_move(root, path, abs, err, sizeof err);
                if (rc == 0 && sd && pathfix_set_date(abs, sd, err, sizeof err) != 0) {
                    g_hash_table_replace(moved, g_strdup(rel), g_strdup(to));
                    nfail++;
                    cnt[k]--;
                    fprintf(out, "%s -> %s  (moved, but the date FAILED: %s)\n", rel, to, err);
                }
                else if (rc == 0) {
                    fprintf(out, "%s -> %s  (%s: done)\n", rel, to, why);
                    g_hash_table_replace(moved, g_strdup(rel), g_strdup(to));
                    if (sd)
                        g_hash_table_replace(dated, g_strdup(to), g_strdup(sd));
                }
                else {
                    nfail++;
                    cnt[k]--;
                    fprintf(out, "%s -> %s  (FAILED: %s)\n", rel, to, err);
                }
                g_free(abs);
            }
        }
        else if (k == PF_TAKEN)
            fprintf(out, "%s -> %s  (TAKEN: that name is in use; not changed)\n", rel, to);
        else if (k == PF_CONFLICT)
            fprintf(out, "%s -> %s  (CONFLICT: %s; not changed)\n", rel, to, why);
        else if (k == PF_UNKNOWN)
            fprintf(out, "%s: does not fit the naming pattern\n", rel);
        else if (k == PF_KEPT)
            fprintf(out, "%s: %s\n", rel, why);
        cnt[k]++;
        g_free(to);
        g_free(why);
        g_free(sd);
        g_free(date);
    }
    fprintf(out,
            "%zu photos: %ld fine, %ld %s, %ld %s, ",
            pl->n,
            cnt[PF_OK],
            cnt[PF_FIX],
            fix ? "moved" : "to fix",
            cnt[PF_DATE],
            fix ? "dated from their paths" : "to date from their paths");
    if (convert || cnt[PF_CONVERT] || cnt[PF_KEPT])
        fprintf(out, "%ld %s, %ld animated kept, ", cnt[PF_CONVERT], fix ? "converted" : "to convert", cnt[PF_KEPT]);
    fprintf(out,
            "%ld date conflicts, %ld names taken, %ld not in the pattern",
            cnt[PF_CONFLICT],
            cnt[PF_TAKEN],
            cnt[PF_UNKNOWN]);
    if (cnt[PF_LEFT])
        fprintf(out, ", %ld left alone", cnt[PF_LEFT]);
    if (fix && nfail)
        fprintf(out, ", %ld FAILED", nfail);
    fputc('\n', out);
    if (g_hash_table_size(moved) || g_hash_table_size(dated)) { /* keep the index file and the remembered photo right */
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
                        r->size  = st.st_size;
                    }
                    g_free(r->type); /* a converted photo is something else now */
                    r->type = g_strdup(media_type(np));
                    g_free(np);
                }
                const char* nd = g_hash_table_lookup(dated, r->path);
                if (nd) {
                    char*       np = g_build_filename(root, r->path, NULL);
                    struct stat st;
                    g_free(r->date);
                    r->date = g_strdup(nd);
                    if (stat(np, &st) == 0) {
                        g_free(r->stamp);
                        r->stamp = media_stamp(np, &st);
                        r->size  = st.st_size;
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
    g_hash_table_destroy(dated);
    return (fix ? nfail : cnt[PF_FIX] + cnt[PF_CONVERT] + cnt[PF_DATE]) + cnt[PF_CONFLICT] + cnt[PF_TAKEN];
}

/* --test-only=tags. */
void pathfix_dump_tags(const PhotoList* pl, const char* root, const char* cache_file, FILE* out) {
    size_t      rl   = strlen(root);
    GHashTable* rows = cache_file ? index_load(cache_file, NULL) : NULL;
    for (size_t i = 0; i < pl->n; i++) {
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        IndexRow*   r    = rows ? g_hash_table_lookup(rows, rel) : NULL;
        struct stat st;
        int         cur = 0;
        if (r && stat(path, &st) == 0 && st.st_size == r->size) {
            char* sp = media_stamp(path, &st);
            cur      = !strcmp(sp, r->stamp);
            g_free(sp);
        }
        fprintf(out, "%s:", rel);
        int rating = 0;
        if (cur) {
            for (char** t = r->tags; t && *t; t++)
                fprintf(out, "%s%s", t == r->tags ? " " : ", ", *t);
            rating = r->rating;
        }
        else {
            GPtrArray* t = g_ptr_array_new_with_free_func(g_free);
            if (xmp_read_full(path, t, NULL, NULL, &rating) != 0)
                fprintf(out, " (cannot read)");
            for (guint k = 0; k < t->len; k++)
                fprintf(out, "%s%s", k ? ", " : " ", (char*)t->pdata[k]);
            g_ptr_array_free(t, TRUE);
        }
        int state = xmp_rating_state(rating);
        if (state)
            fprintf(out, " [%s]", state > 0 ? "liked" : "disliked");
        else if (rating)
            fprintf(out, " [%d star%s]", rating, rating == 1 ? "" : "s");
        fputc('\n', out);
    }
    if (rows)
        g_hash_table_destroy(rows);
}

/* A date for the test dump. */
static char* dtext(const NDate* d) {
    static const char* const fmt[] = {"-",
                                      "%04d",
                                      "%04d-%02d",
                                      "%04d-%02d-%02d",
                                      "%04d-%02d-%02d %02d",
                                      "%04d-%02d-%02d %02d:%02d",
                                      "%04d-%02d-%02d %02d:%02d:%02d"};
    return g_strdup_printf(fmt[d->prec], d->v[1], d->v[2], d->v[3], d->v[4], d->v[5], d->v[6]);
}

/* --test-only=names. */
void pathfix_dump(const PhotoList* pl,
                  const char*      root,
                  const Naming*    n,
                  const char*      cache_file,
                  int              convert,
                  FILE*            out) {
    static const char* const kname[] = {"ok", "fix", "convert", "conflict", "taken", "unknown", "left", "kept", "date"};
    size_t                   rl      = strlen(root);
    GHashTable*              rows    = cache_file ? index_load(cache_file, NULL) : NULL;
    GHashTable*              claimed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    fprintf(out, "# path | own date | name date | folder date | serial | slug | ext | result | target | why\n");
    for (size_t i = 0; i < pl->n; i++) {
        const char* path = pl->paths[i];
        const char* rel  = !strncmp(path, root, rl) && path[rl] == '/' ? path + rl + 1 : path;
        const char* ty   = NULL;
        char*       date = date_for(rows, path, rel, &ty);
        NameParts   p;
        int         m   = naming_match(n, rel, &p);
        char*       fd  = m ? dtext(&p.fdate) : g_strdup("-");
        char*       dd  = m ? dtext(&p.ddate) : g_strdup("-");
        char*       to  = NULL;
        char*       why = NULL;
        PfKind      k   = pathfix_plan(n, root, rel, date, convert, claimed, &to, &why, NULL, ty);
        fprintf(out,
                "%s | %s | %s | %s | %s | %s | %s | %s | %s | %s\n",
                rel,
                date ? date : "-",
                fd,
                dd,
                m && p.serial ? p.serial : "-",
                m && p.slug ? p.slug : "-",
                m && p.ext ? p.ext : "-",
                kname[k],
                to ? to : "-",
                why ? why : "-");
        naming_parts_clear(&p);
        g_free(fd);
        g_free(dd);
        g_free(to);
        g_free(why);
        g_free(date);
    }
    if (rows)
        g_hash_table_destroy(rows);
    g_hash_table_destroy(claimed);
}
