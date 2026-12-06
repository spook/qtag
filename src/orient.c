/* orient.c: lossless JPEG rotation with jpegtran, keeping metadata. */
#define _GNU_SOURCE
#include "orient.h"

#include <fcntl.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned rd16(const unsigned char* p, int le) {
    return le ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1];
}

static unsigned rd32(const unsigned char* p, int le) {
    return le ? (unsigned)p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)
              : ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/*
 * Find the EXIF orientation entry. Returns 0 when there is none, 1 when found (*val is the value,
 * *vpos the file offset of its 2 value bytes, *le the byte order), -1 for an entry we cannot rewrite.
 */
static int find_orient(const char* path, int* val, long* vpos, int* le) {
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return 0;
    int           rc = 0;
    unsigned char h[4];
    if (fread(h, 1, 2, fp) != 2 || h[0] != 0xFF || h[1] != 0xD8)
        goto out;
    while (fread(h, 1, 4, fp) == 4 && h[0] == 0xFF) {
        unsigned m   = h[1];
        unsigned len = (h[2] << 8) | h[3];
        if (m == 0xDA || m == 0xD9 || len < 2)
            break;
        long start = ftell(fp); /* first payload byte */
        if (m == 0xE1 && len >= 2 + 14) {
            unsigned char* buf = g_malloc(len - 2);
            if (fread(buf, 1, len - 2, fp) == len - 2 && !memcmp(buf, "Exif\0\0", 6)) {
                const unsigned char* t = buf + 6;
                unsigned             n = len - 2 - 6;
                unsigned             off;
                int                  l = t[0] == 'I';
                off                    = rd32(t + 4, l);
                if (off + 2 <= n) {
                    unsigned cnt = rd16(t + off, l);
                    for (unsigned i = 0; i < cnt; i++) {
                        unsigned e = off + 2 + i * 12;
                        if (e + 12 > n)
                            break;
                        if (rd16(t + e, l) == 0x0112) {
                            if (rd16(t + e + 2, l) != 3 || rd32(t + e + 4, l) != 1) {
                                rc = -1;
                            }
                            else {
                                unsigned v = rd16(t + e + 8, l);
                                *val       = v >= 1 && v <= 8 ? (int)v : 1;
                                *vpos      = start + 6 + e + 8;
                                *le        = l;
                                rc         = 1;
                            }
                            g_free(buf);
                            goto out;
                        }
                    }
                }
                g_free(buf);
                goto out; /* Exif segment without an orientation entry */
            }
            g_free(buf);
        }
        if (fseek(fp, start + (long)len - 2, SEEK_SET) != 0)
            break;
    }
out:
    fclose(fp);
    return rc;
}

int orient_read(const char* path) {
    int  v = 1;
    int  le;
    long pos;
    return find_orient(path, &v, &pos, &le) == 1 ? v : 1;
}

/* Set an existing orientation entry to 1, in place. */
static int set_upright(const char* path) {
    int  v;
    int  le;
    long pos;
    int  f = find_orient(path, &v, &pos, &le);
    if (f < 0)
        return -1;
    if (f == 0 || v == 1)
        return 0;
    FILE* fp = fopen(path, "r+b");
    if (!fp)
        return -1;
    unsigned char b[2] = {le ? 1 : 0, le ? 0 : 1};
    int           ok   = fseek(fp, pos, SEEK_SET) == 0 && fwrite(b, 1, 2, fp) == 2;
    ok                 = fclose(fp) == 0 && ok;
    return ok ? 0 : -1;
}

/* Orientation after turning the shown picture clockwise / counter-clockwise. */
static const int CW[9]  = {0, 6, 7, 8, 5, 2, 3, 4, 1};
static const int CCW[9] = {0, 8, 5, 6, 7, 4, 1, 2, 3};

/* jpegtran option(s) that make an orientation-o picture upright; NULL for none. */
static const char* const OP[9][2] = {{NULL, NULL},
                                     {NULL, NULL},
                                     {"-flip", "horizontal"},
                                     {"-rotate", "180"},
                                     {"-flip", "vertical"},
                                     {"-transpose", NULL},
                                     {"-rotate", "90"},
                                     {"-transverse", NULL},
                                     {"-rotate", "270"}};

int orient_rotate(const char* path, int dir, char* err, size_t errlen) {
#define FAIL(...)                             \
    do {                                      \
        g_snprintf(err, errlen, __VA_ARGS__); \
        goto out;                             \
    }                                         \
    while (0)
    int         rc   = -1;
    char*       tmp  = NULL;
    char*       dirn = NULL;
    struct stat st;
    if (stat(path, &st) != 0)
        FAIL("cannot read file");
    int  v = 1;
    int  le;
    long pos;
    if (find_orient(path, &v, &pos, &le) < 0)
        FAIL("unusual EXIF orientation entry: not rotating");
    int target = dir > 0 ? CW[v] : CCW[v];

    if (!OP[target][0]) { /* the pixels are already right: only the tag changes */
        if (set_upright(path) != 0)
            FAIL("cannot update the orientation tag");
        struct timespec ts[2] = {st.st_atim, st.st_mtim};
        utimensat(AT_FDCWD, path, ts, 0);
        rc = 0;
        goto out;
    }

    dirn   = g_path_get_dirname(path);
    tmp    = g_build_filename(dirn, ".qtag-XXXXXX", NULL);
    int fd = mkstemp(tmp);
    if (fd < 0)
        FAIL("cannot create temp file (directory not writable?)");
    close(fd);

    const char* argv[12];
    int         n = 0;
    argv[n++]     = "jpegtran";
    argv[n++]     = OP[target][0];
    if (OP[target][1])
        argv[n++] = OP[target][1];
    argv[n++]      = "-trim";
    argv[n++]      = "-copy";
    argv[n++]      = "all";
    argv[n++]      = "-outfile";
    argv[n++]      = tmp;
    argv[n++]      = path;
    argv[n]        = NULL;
    gint    status = 0;
    char*   errtxt = NULL;
    GError* ge     = NULL;
    if (!g_spawn_sync(NULL,
                      (char**)argv,
                      NULL,
                      G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL,
                      NULL,
                      NULL,
                      NULL,
                      &errtxt,
                      &status,
                      &ge)) {
        g_snprintf(err, errlen, "cannot run jpegtran (install libjpeg-turbo-progs): %s", ge->message);
        g_error_free(ge);
        g_free(errtxt);
        goto out;
    }
    if (!g_spawn_check_wait_status(status, NULL)) {
        g_snprintf(err, errlen, "jpegtran failed: %s", errtxt ? g_strstrip(errtxt) : "?");
        g_free(errtxt);
        goto out;
    }
    g_free(errtxt);
    if (set_upright(tmp) != 0)
        FAIL("cannot reset the orientation tag");
    fd = open(tmp, O_RDWR);
    if (fd < 0 || fchmod(fd, st.st_mode & 07777) != 0 || fsync(fd) != 0) {
        if (fd >= 0)
            close(fd);
        FAIL("cannot finish the rotated file");
    }
    close(fd);
    if (rename(tmp, path) != 0)
        FAIL("rename failed");
    g_free(tmp);
    tmp                   = NULL;
    struct timespec ts[2] = {st.st_atim, st.st_mtim};
    utimensat(AT_FDCWD, path, ts, 0);
    rc = 0;
out:
    if (tmp) {
        unlink(tmp);
        g_free(tmp);
    }
    g_free(dirn);
    return rc;
#undef FAIL
}
