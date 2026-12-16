/* jpeg.c: fast scaled JPEG decode with EXIF orientation. */
#define _GNU_SOURCE
#include "jpeg.h"

// clang-format off
#include <stdio.h>
#include <jpeglib.h> /* needs stdio.h first; keep this order */
// clang-format on
#include <setjmp.h>
#include <string.h>

struct qerr {
    struct jpeg_error_mgr pub;
    jmp_buf               jb;
};

/* libjpeg fatal error: jump back instead of exit(). */
static void qerr_exit(j_common_ptr c) {
    longjmp(((struct qerr*)c->err)->jb, 1);
}

/* libjpeg warnings: ignore. */
static void qerr_emit(j_common_ptr c, int level) {
}

/* libjpeg messages: ignore. */
static void qerr_msg(j_common_ptr c) {
}

/* Read a 16-bit value in the TIFF byte order. */
static unsigned rd16(const unsigned char* p, int le) {
    return le ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1];
}

/* Read a 32-bit value in the TIFF byte order. */
static unsigned rd32(const unsigned char* p, int le) {
    return le ? (unsigned)p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)
              : ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/* EXIF orientation (1..8) from the saved APP1 markers, 1 if absent. */
static int exif_orientation(jpeg_saved_marker_ptr m) {
    for (; m; m = m->next) {
        if (m->marker != JPEG_APP0 + 1 || m->data_length < 14 || memcmp(m->data, "Exif\0\0", 6))
            continue;
        const unsigned char* t   = m->data + 6;
        unsigned             len = m->data_length - 6;
        int                  le  = t[0] == 'I';
        unsigned             off = rd32(t + 4, le);
        if (off + 2 > len)
            return 1;
        unsigned n = rd16(t + off, le);
        for (unsigned i = 0; i < n; i++) {
            unsigned e = off + 2 + i * 12;
            if (e + 12 > len)
                break;
            if (rd16(t + e, le) == 0x0112) {
                unsigned v = rd16(t + e + 8, le);
                return v >= 1 && v <= 8 ? (int)v : 1;
            }
        }
    }
    return 1;
}

/* Rotate / flip a pixbuf per EXIF orientation; consumes src. */
static GdkPixbuf* orient(GdkPixbuf* src, int o) {
    GdkPixbuf* a = NULL;
    GdkPixbuf* b = NULL;
    switch (o) {
        case 2:
            a = gdk_pixbuf_flip(src, TRUE);
            break;
        case 3:
            a = gdk_pixbuf_rotate_simple(src, GDK_PIXBUF_ROTATE_UPSIDEDOWN);
            break;
        case 4:
            a = gdk_pixbuf_flip(src, FALSE);
            break;
        case 5:
            b = gdk_pixbuf_rotate_simple(src, GDK_PIXBUF_ROTATE_COUNTERCLOCKWISE);
            a = gdk_pixbuf_flip(b, TRUE);
            g_object_unref(b);
            break;
        case 6:
            a = gdk_pixbuf_rotate_simple(src, GDK_PIXBUF_ROTATE_CLOCKWISE);
            break;
        case 7:
            b = gdk_pixbuf_rotate_simple(src, GDK_PIXBUF_ROTATE_CLOCKWISE);
            a = gdk_pixbuf_flip(b, TRUE);
            g_object_unref(b);
            break;
        case 8:
            a = gdk_pixbuf_rotate_simple(src, GDK_PIXBUF_ROTATE_COUNTERCLOCKWISE);
            break;
        default:
            return src;
    }
    g_object_unref(src);
    return a;
}

/* Decode from the open file fp or, when fp is NULL, from mem; scaled to cover the box, upright. o_def is the
 * orientation used when the JPEG has none of its own. Closes fp. */
static GdkPixbuf*
load(FILE* fp, const unsigned char* mem, size_t len, int o_def, int box_w, int box_h, int* full_w, int* full_h) {
    struct jpeg_decompress_struct ci;
    struct qerr                   er;
    GdkPixbuf* volatile pb = NULL;

    ci.err                = jpeg_std_error(&er.pub);
    er.pub.error_exit     = qerr_exit;
    er.pub.emit_message   = qerr_emit;
    er.pub.output_message = qerr_msg;
    if (setjmp(er.jb)) {
        jpeg_destroy_decompress(&ci);
        if (fp)
            fclose(fp);
        if (pb)
            g_object_unref(pb);
        return NULL;
    }

    jpeg_create_decompress(&ci);
    if (fp)
        jpeg_stdio_src(&ci, fp);
    else
        jpeg_mem_src(&ci, mem, len);
    jpeg_save_markers(&ci, JPEG_APP0 + 1, 0xFFFF);
    jpeg_read_header(&ci, TRUE);

    int o = exif_orientation(ci.marker_list);
    if (o == 1 && o_def >= 1 && o_def <= 8)
        o = o_def;
    int swap = o >= 5;
    int dw   = swap ? ci.image_height : ci.image_width;
    int dh   = swap ? ci.image_width : ci.image_height;
    if (full_w)
        *full_w = dw;
    if (full_h)
        *full_h = dh;

    int denom = 1;
    if (box_w > 0 && box_h > 0)
        for (int d = 8; d >= 2; d /= 2)
            if (dw / d >= box_w && dh / d >= box_h) {
                denom = d;
                break;
            }
    ci.scale_num           = 1;
    ci.scale_denom         = denom;
    ci.out_color_space     = JCS_RGB;
    ci.dct_method          = JDCT_IFAST;
    ci.do_fancy_upsampling = FALSE;

    jpeg_start_decompress(&ci);
    pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, ci.output_width, ci.output_height);
    if (!pb)
        longjmp(er.jb, 1);
    guchar* px = gdk_pixbuf_get_pixels(pb);
    int     rs = gdk_pixbuf_get_rowstride(pb);
    while (ci.output_scanline < ci.output_height) {
        JSAMPROW row = px + (size_t)ci.output_scanline * rs;
        jpeg_read_scanlines(&ci, &row, 1);
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    if (fp)
        fclose(fp);

    return orient(pb, o);
}

/* Decode a file, scaled to cover the box, upright. */
GdkPixbuf* jpeg_load(const char* path, int box_w, int box_h, int* full_w, int* full_h) {
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    return load(fp, NULL, 0, 1, box_w, box_h, full_w, full_h);
}

/* Decode a JPEG held in memory. */
GdkPixbuf*
jpeg_load_mem(const unsigned char* buf, size_t len, int orientation, int box_w, int box_h, int* full_w, int* full_h) {
    if (!buf || len < 4)
        return NULL;
    return load(NULL, buf, len, orientation, box_w, box_h, full_w, full_h);
}

int jpeg_size(const char* path, int* w, int* h) {
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return 0;
    struct jpeg_decompress_struct ci;
    struct qerr                   er;
    ci.err                = jpeg_std_error(&er.pub);
    er.pub.error_exit     = qerr_exit;
    er.pub.emit_message   = qerr_emit;
    er.pub.output_message = qerr_msg;
    if (setjmp(er.jb)) {
        jpeg_destroy_decompress(&ci);
        fclose(fp);
        return 0;
    }
    jpeg_create_decompress(&ci);
    jpeg_stdio_src(&ci, fp);
    jpeg_save_markers(&ci, JPEG_APP0 + 1, 0xFFFF);
    jpeg_read_header(&ci, TRUE);
    int swap = exif_orientation(ci.marker_list) >= 5;
    *w       = swap ? ci.image_height : ci.image_width;
    *h       = swap ? ci.image_width : ci.image_height;
    jpeg_destroy_decompress(&ci);
    fclose(fp);
    return 1;
}
