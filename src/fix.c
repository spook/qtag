/* fix.c: levels per colour channel (auto contrast and white balance), on screen and in the file. */
#define _GNU_SOURCE
#include "fix.h"

#include <fcntl.h>
#include <gio/gio.h>
#include <setjmp.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on

#define CLIP 0.005 /* fraction clipped at each end */

/* Build the per-channel lookup tables. */
gboolean fix_levels_lut(const guint8* pix, int w, int h, int stride, int nch, guint8 lut[3][256]) {
    guint64 hist[3][256];
    memset(hist, 0, sizeof hist);
    for (int y = 0; y < h; y++) {
        const guint8* p = pix + (size_t)y * stride;
        for (int x = 0; x < w; x++, p += nch)
            for (int c = 0; c < 3; c++)
                hist[c][p[c]]++;
    }
    guint64  total = (guint64)w * h;
    guint64  cut   = (guint64)(total * CLIP);
    gboolean any   = FALSE;
    for (int c = 0; c < 3; c++) {
        int     lo =   0;
        int     hi = 255;
        guint64 s  =   0;
        while (lo < 255 && (s += hist[c][lo]) <= cut)
            lo++;
        s = 0;
        while (hi > 0 && (s += hist[c][hi]) <= cut)
            hi--;
        gboolean keep = hi - lo < 32 || (lo <= 4 && hi >= 251); /* flat, or already (nearly) full range */
        for (int v = 0; v < 256; v++) {
            int o     = keep ? v : (v - lo) * 255 / (hi - lo);
            lut[c][v] = (guint8)(o < 0 ? 0 : o > 255 ? 255 : o);
        }
        any |= !keep;
    }
    return any;
}

/* Apply in place. */
void fix_apply(guint8* pix, int w, int h, int stride, int nch, const guint8 lut[3][256]) {
    for (int y = 0; y < h; y++) {
        guint8* p = pix + (size_t)y * stride;
        for (int x = 0; x < w; x++, p += nch) {
            p[0] = lut[0][p[0]];
            p[1] = lut[1][p[1]];
            p[2] = lut[2][p[2]];
        }
    }
}

struct ferr {
    struct jpeg_error_mgr pub;
    jmp_buf               jb;
};

/* libjpeg error: jump back. */
static void ferr_exit(j_common_ptr c) {
    longjmp(((struct ferr*)c->err)->jb, 1);
}

/* Decode path, apply lut, encode into out (an open file). 0 ok. */
static int recode(const char* path, FILE* out, const guint8 lut[3][256], const char* note, char* err, size_t errlen) {
    struct jpeg_decompress_struct d;
    struct jpeg_compress_struct   c;
    struct ferr                   de;
    struct ferr                   ce;
    FILE*                         in   = fopen(path, "rb");
    JSAMPROW*                     rowp = g_new0(JSAMPROW, 1); /* in memory: survives the longjmp */
    volatile int                  rc   = -1;
    if (!in) {
        g_snprintf(err, errlen, "cannot read the photo");
        return -1;
    }
    d.err             = jpeg_std_error(&de.pub);
    de.pub.error_exit = ferr_exit;
    c.err             = jpeg_std_error(&ce.pub);
    ce.pub.error_exit = ferr_exit;
    jpeg_create_decompress(&d);
    jpeg_create_compress(&c);
    if (setjmp(de.jb) || setjmp(ce.jb)) {
        char m[JMSG_LENGTH_MAX] = "";
        if (de.pub.msg_code)
            de.pub.format_message((j_common_ptr)&d, m);
        else
            ce.pub.format_message((j_common_ptr)&c, m);
        g_snprintf(err, errlen, "JPEG error: %s", m);
        goto out;
    }
    jpeg_stdio_src(&d, in);
    jpeg_save_markers(&d, JPEG_COM, 0xFFFF);
    for (int m = 0; m < 16; m++)
        jpeg_save_markers(&d, JPEG_APP0 + m, 0xFFFF);
    jpeg_read_header(&d, TRUE);
    if (d.jpeg_color_space != JCS_YCbCr && d.jpeg_color_space != JCS_RGB && d.jpeg_color_space != JCS_GRAYSCALE) {
        g_snprintf(err, errlen, "only RGB and greyscale JPEGs can be fixed (this one is CMYK or unusual)");
        goto out;
    }
    gboolean gray     = d.jpeg_color_space == JCS_GRAYSCALE;
    d.out_color_space = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_start_decompress(&d);

    jpeg_stdio_dest(&c, out);
    c.image_width      = d.output_width;
    c.image_height     = d.output_height;
    c.input_components = gray ? 1 : 3;
    c.in_color_space   = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&c);
    c.write_JFIF_header  = FALSE; /* the original's own APP0 (if any) is copied below */
    c.write_Adobe_marker = FALSE;
    for (int t = 0; t < NUM_QUANT_TBLS; t++)
        if (d.quant_tbl_ptrs[t]) {
            unsigned int q[DCTSIZE2];
            for (int k = 0; k < DCTSIZE2; k++)
                q[k] = d.quant_tbl_ptrs[t]->quantval[k];
            jpeg_add_quant_table(&c, t, q, 100, FALSE);
        }
    if (c.num_components == d.num_components)
        for (int k = 0; k < c.num_components; k++) {
            c.comp_info[k].quant_tbl_no  = d.comp_info[k].quant_tbl_no;
            c.comp_info[k].h_samp_factor = d.comp_info[k].h_samp_factor;
            c.comp_info[k].v_samp_factor = d.comp_info[k].v_samp_factor;
        }
    if (d.progressive_mode)
        jpeg_simple_progression(&c);
    c.optimize_coding = TRUE;
    jpeg_start_compress(&c, TRUE);
    for (jpeg_saved_marker_ptr m = d.marker_list; m; m = m->next)
        jpeg_write_marker(&c, m->marker, m->data, m->data_length);
    if (note)
        jpeg_write_marker(&c, JPEG_COM, (const JOCTET*)note, (unsigned)strlen(note));

    int n        = d.output_components;
    *rowp        = g_malloc((size_t)d.output_width * n);
    JSAMPROW row = *rowp;
    while (d.output_scanline < d.output_height) {
        jpeg_read_scanlines(&d, &row, 1);
        if (gray)
            for (JDIMENSION x = 0; x < d.output_width; x++)
                row[x] = lut[0][row[x]];
        else
            fix_apply(row, (int)d.output_width, 1, 0, 3, lut);
        jpeg_write_scanlines(&c, &row, 1);
    }
    jpeg_finish_compress(&c);
    jpeg_finish_decompress(&d);
    rc = 0;
out:
    g_free(*rowp);
    g_free(rowp);
    jpeg_destroy_compress(&c);
    jpeg_destroy_decompress(&d);
    fclose(in);
    return rc;
}

/* Write the corrected file. */
int fix_file(const char*  path,
             const guint8 lut[3][256],
             const char*  note,
             gboolean     trash_original,
             char*        err,
             size_t       errlen) {
    struct stat st;
    if (stat(path, &st) != 0) {
        g_snprintf(err, errlen, "cannot read the photo");
        return -1;
    }
    char* dir = g_path_get_dirname(path);
    char* tmp = g_build_filename(dir, ".qtag-fix-XXXXXX", NULL);
    g_free(dir);
    int fd = mkstemp(tmp);
    if (fd < 0) {
        g_snprintf(err, errlen, "cannot create a temp file (directory not writable?)");
        g_free(tmp);
        return -1;
    }
    FILE* out = fdopen(fd, "wb");
    int   rc  = recode(path, out, lut, note, err, errlen);
    if (rc == 0 && (fflush(out) != 0 || fchmod(fd, st.st_mode & 07777) != 0 || fsync(fd) != 0)) {
        g_snprintf(err, errlen, "cannot write the corrected file");
        rc = -1;
    }
    fclose(out);
    if (rc == 0 && trash_original) {
        GFile*  f = g_file_new_for_path(path);
        GError* e = NULL;
        if (!g_file_trash(f, NULL, &e)) {
            g_snprintf(err, errlen, "cannot move the original to the Trash: %s", e->message);
            g_error_free(e);
            rc = -1;
        }
        g_object_unref(f);
    }
    if (rc == 0 && rename(tmp, path) != 0) {
        g_snprintf(err, errlen, "rename failed%s", trash_original ? " (the original is in the Trash)" : "");
        rc = -1;
    }
    if (rc == 0) {
        struct timespec ts[2] = {st.st_atim, st.st_mtim};
        utimensat(AT_FDCWD, path, ts, 0);
    }
    else
        unlink(tmp);
    g_free(tmp);
    return rc;
}
