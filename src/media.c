/* media.c: which files qtag shows, where their tags live, and how to get a picture of each. */
#define _GNU_SOURCE
#include "media.h"

#include <fcntl.h>
#include <gst/gst.h>
#include <math.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "index.h"
#include "jpeg.h"

/* Extensions, lower case, by kind. */
static const char* const IMAGE_EXT[] = {"png", "tif", "tiff", "bmp", "gif", "webp", NULL};
static const char* const RAW_EXT[]   = {"cr2", "nef", "nrw", "dng", "arw", "pef", "srw", "orf", "rw2", NULL};
static const char* const VIDEO_EXT[] =
    {"mp4", "m4v", "mov", "3gp", "3g2", "avi", "mpg", "mpeg", "mts", "m2ts", "mkv", "webm", "wmv", "flv", "ogv", NULL};

/* Is ext (no dot) in the list, ignoring case? */
static int in_list(const char* ext, const char* const* l) {
    for (; *l; l++)
        if (!strcasecmp(ext, *l))
            return 1;
    return 0;
}

/* Kind from the extension. */
MediaKind media_kind(const char* path) {
    const char* slash = strrchr(path, '/');
    const char* dot   = strrchr(path, '.');
    if (!dot || (slash && dot < slash) || !dot[1])
        return MEDIA_NONE;
    const char* ext = dot + 1;
    if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg"))
        return MEDIA_JPEG;
    if (in_list(ext, IMAGE_EXT))
        return MEDIA_IMAGE;
    if (in_list(ext, RAW_EXT))
        return MEDIA_RAW;
    if (in_list(ext, VIDEO_EXT))
        return MEDIA_VIDEO;
    return MEDIA_NONE;
}

/* Everything but a JPEG keeps its tags beside it. */
int media_uses_sidecar(const char* path) {
    MediaKind k = media_kind(path);
    return k != MEDIA_JPEG && k != MEDIA_NONE;
}

/* name.ext -> name.ext.xmp */
char* media_sidecar(const char* path) {
    return g_strconcat(path, ".xmp", NULL);
}

/* Change stamp: the file's, then "+" and the sidecar's ("" when there is none yet). */
char* media_stamp(const char* path, const struct stat* st) {
    char* own = index_stamp(st);
    if (!media_uses_sidecar(path))
        return own;
    char*       side = media_sidecar(path);
    struct stat ss;
    char*       sst = stat(side, &ss) == 0 ? index_stamp(&ss) : g_strdup("");
    char*       r   = g_strconcat(own, "+", sst, NULL);
    g_free(own);
    g_free(side);
    g_free(sst);
    return r;
}

/* Start GStreamer. */
int media_init(int* argc, char*** argv) {
    return gst_init_check(argc, argv, NULL);
}

/*
 *  -- pictures --
 */

/* Read a 16-bit value in the TIFF byte order. */
static unsigned rd16(const unsigned char* p, int le) {
    return le ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1];
}

/* Read a 32-bit value in the TIFF byte order. */
static unsigned rd32(const unsigned char* p, int le) {
    return le ? (unsigned)p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)
              : ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/* Read len bytes at off, or NULL. */
static unsigned char* read_at(int fd, guint64 off, size_t len) {
    unsigned char* b = g_malloc(len ? len : 1);
    size_t         n = 0;
    while (n < len) {
        ssize_t r = pread(fd, b + n, len - n, (off_t)(off + n));
        if (r <= 0) {
            g_free(b);
            return NULL;
        }
        n += r;
    }
    return b;
}

typedef struct {
    guint64 off;
    guint64 len;
} Span;

/* Collect embedded JPEGs from the IFD at off and the IFDs it links to (next, SubIFDs); depth guards loops. */
static void ifd_scan(const unsigned char* h, size_t hn, unsigned off, int le, int depth, int* orient, GArray* out) {
    for (int chain = 0; off && depth < 6 && chain < 8; chain++) {
        if (off + 2 > hn)
            return;
        unsigned cnt = rd16(h + off, le);
        if (off + 2 + cnt * 12 + 4 > hn)
            return;
        guint64  jo   = 0; /* JPEGInterchangeFormat and its length */
        guint64  jl   = 0;
        guint64  so   = 0; /* a single strip and its length */
        guint64  sl   = 0;
        unsigned comp = 0;
        for (unsigned i = 0; i < cnt; i++) {
            const unsigned char* e    = h + off + 2 + i * 12;
            unsigned             tag  = rd16(e, le);
            unsigned             type = rd16(e + 2, le);
            unsigned             c    = rd32(e + 4, le);
            unsigned             v    = type == 3 ? rd16(e + 8, le) : rd32(e + 8, le);
            if (tag == 0x0112 && depth == 0 && chain == 0 && orient)
                *orient = (int)v;
            else if (tag == 0x0103)
                comp = v;
            else if (tag == 0x0201)
                jo = v;
            else if (tag == 0x0202)
                jl = v;
            else if (tag == 0x0111 && c == 1)
                so = v;
            else if (tag == 0x0117 && c == 1)
                sl = v;
            else if (tag == 0x014A) { /* SubIFDs: one offset inline, or a list of them */
                if (c == 1)
                    ifd_scan(h, hn, v, le, depth + 1, NULL, out);
                else
                    for (unsigned k = 0; k < c && k < 8 && v + 4 * k + 4 <= hn; k++)
                        ifd_scan(h, hn, rd32(h + v + 4 * k, le), le, depth + 1, NULL, out);
            }
        }
        if (jo && jl) {
            Span s = {jo, jl};
            g_array_append_val(out, s);
        }
        if (so && sl && comp == 6) { /* old-style JPEG strip: Canon's full-size preview */
            Span s = {so, sl};
            g_array_append_val(out, s);
        }
        off = rd32(h + off + 2 + cnt * 12, le);
    }
}

/* Largest first. */
static int span_cmp(gconstpointer a, gconstpointer b) {
    const Span* x = a;
    const Span* y = b;
    return x->len < y->len ? 1 : x->len > y->len ? -1 : 0;
}

/* A raw file's biggest embedded JPEG preview that decodes. */
static GdkPixbuf* raw_load(const char* path, int bw, int bh, int* fw, int* fh) {
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return NULL;
    struct stat st;
    GdkPixbuf*  pb = NULL;
    size_t      hn = 256 * 1024; /* the IFDs of every common raw format sit near the start */
    if (fstat(fd, &st) == 0 && (guint64)st.st_size < hn)
        hn = st.st_size;
    unsigned char* h = hn >= 8 ? read_at(fd, 0, hn) : NULL;
    if (h && (h[0] == 'I' || h[0] == 'M') && h[1] == h[0]) {
        int     le     = h[0] == 'I';
        int     orient = 1;
        GArray* spans  = g_array_new(FALSE, FALSE, sizeof(Span));
        ifd_scan(h, hn, rd32(h + 4, le), le, 0, &orient, spans);
        g_array_sort(spans, span_cmp);
        for (guint i = 0; i < spans->len && !pb; i++) {
            Span s = g_array_index(spans, Span, i);
            if (s.off + s.len > (guint64)st.st_size || s.len < 64 || s.len > 64u * 1024 * 1024)
                continue;
            unsigned char* j = read_at(fd, s.off, s.len);
            if (j && j[0] == 0xFF && j[1] == 0xD8)
                pb = jpeg_load_mem(j, s.len, orient, bw, bh, fw, fh);
            g_free(j);
        }
        g_array_free(spans, TRUE);
    }
    g_free(h);
    close(fd);
    return pb;
}

/* PNG, TIFF and the like, through gdk-pixbuf, upright, scaled down when it still covers the box. */
static GdkPixbuf* image_load(const char* path, int bw, int bh, int* fw, int* fh) {
    int w = 0;
    int h = 0;
    if (!gdk_pixbuf_get_file_info(path, &w, &h))
        return NULL;
    GdkPixbuf* raw = NULL;
    if (bw > 0 && bh > 0 && w > bw && h > bh) {
        double sc = fmax((double)bw / w, (double)bh / h);
        raw       = gdk_pixbuf_new_from_file_at_scale(path, (int)(w * sc + 0.5), (int)(h * sc + 0.5), TRUE, NULL);
    }
    else {
        raw = gdk_pixbuf_new_from_file(path, NULL);
    }
    if (!raw)
        return NULL;
    GdkPixbuf*  pb = gdk_pixbuf_apply_embedded_orientation(raw);
    const char* o  = gdk_pixbuf_get_option(raw, "orientation");
    int         sw = o && (!strcmp(o, "5") || !strcmp(o, "6") || !strcmp(o, "7") || !strcmp(o, "8"));
    g_object_unref(raw);
    if (fw)
        *fw = sw ? h : w;
    if (fh)
        *fh = sw ? w : h;
    return pb;
}

/* Turn a frame per the video's rotation tag ("rotate-90" and the like). Consumes pb. */
static GdkPixbuf* video_rotate(GdkPixbuf* pb, const char* o) {
    GdkPixbufRotation r;
    if (!o || !pb)
        return pb;
    if (!strcmp(o, "rotate-90"))
        r = GDK_PIXBUF_ROTATE_CLOCKWISE;
    else if (!strcmp(o, "rotate-180"))
        r = GDK_PIXBUF_ROTATE_UPSIDEDOWN;
    else if (!strcmp(o, "rotate-270"))
        r = GDK_PIXBUF_ROTATE_COUNTERCLOCKWISE;
    else
        return pb;
    GdkPixbuf* t = gdk_pixbuf_rotate_simple(pb, r);
    g_object_unref(pb);
    return t;
}

/* Wait for a pipeline to settle (5 s at most). FALSE on failure or timeout. */
static gboolean settle(GstElement* p) {
    return gst_element_get_state(p, NULL, NULL, 5 * GST_SECOND) == GST_STATE_CHANGE_SUCCESS;
}

/* A frame of a video, about a second in (sooner in a short clip), at full size and upright. */
static GdkPixbuf* video_frame(const char* path) {
    char*       uri  = g_filename_to_uri(path, NULL, NULL);
    GstElement* play = uri ? gst_element_factory_make("playbin", NULL) : NULL;
    /* RGB in plain memory: a hardware decoder (NVIDIA's) otherwise hands over GPU frames that cannot be converted */
    GstElement* sink = play ? gst_parse_bin_from_description(
                                  "videoconvert ! videoscale ! video/x-raw,format=RGB,pixel-aspect-ratio=1/1 ! "
                                  "fakesink sync=false",
                                  TRUE,
                                  NULL)
                            : NULL;
    GdkPixbuf*  pb   = NULL;
    if (!sink) {
        if (play)
            gst_object_unref(play);
        g_free(uri);
        return NULL;
    }
    g_object_set(play, "uri", uri, "video-sink", sink, "flags", 1 /* video only */, NULL);
    g_free(uri);
    if (gst_element_set_state(play, GST_STATE_PAUSED) != GST_STATE_CHANGE_FAILURE && settle(play)) {
        gint64 dur = 0;
        if (gst_element_query_duration(play, GST_FORMAT_TIME, &dur) && dur > 0) {
            gint64 at = MIN(GST_SECOND, dur / 3);
            if (at > 0 &&
                gst_element_seek_simple(play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, at))
                settle(play);
        }
        GstCaps*   caps   = gst_caps_from_string("video/x-raw,format=RGB,pixel-aspect-ratio=1/1");
        GstSample* sample = NULL;
        g_signal_emit_by_name(play, "convert-sample", caps, &sample);
        gst_caps_unref(caps);
        if (sample) {
            GstStructure* s = gst_caps_get_structure(gst_sample_get_caps(sample), 0);
            GstBuffer*    b = gst_sample_get_buffer(sample);
            int           w = 0;
            int           h = 0;
            GstMapInfo    m;
            if (gst_structure_get_int(s, "width", &w) && gst_structure_get_int(s, "height", &h) && w > 0 && h > 0 &&
                b && gst_buffer_map(b, &m, GST_MAP_READ)) {
                int stride = GST_ROUND_UP_4(w * 3);
                if (m.size >= (gsize)stride * (h - 1) + (gsize)w * 3) {
                    pb         = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, w, h);
                    guchar* px = gdk_pixbuf_get_pixels(pb);
                    int     rs = gdk_pixbuf_get_rowstride(pb);
                    for (int y = 0; y < h; y++)
                        memcpy(px + (size_t)y * rs, m.data + (size_t)y * stride, (size_t)w * 3);
                }
                gst_buffer_unmap(b, &m);
            }
            gst_sample_unref(sample);
        }
        GstTagList* tags = NULL;
        g_signal_emit_by_name(play, "get-video-tags", 0, &tags);
        if (tags) {
            gchar* o = NULL;
            if (gst_tag_list_get_string(tags, GST_TAG_IMAGE_ORIENTATION, &o))
                pb = video_rotate(pb, o);
            g_free(o);
            gst_tag_list_unref(tags);
        }
    }
    gst_element_set_state(play, GST_STATE_NULL);
    gst_object_unref(play);
    return pb;
}

/* A video frame, scaled down to cover the box. */
static GdkPixbuf* video_load(const char* path, int bw, int bh, int* fw, int* fh) {
    GdkPixbuf* pb = video_frame(path);
    if (!pb)
        return NULL;
    int w = gdk_pixbuf_get_width(pb);
    int h = gdk_pixbuf_get_height(pb);
    if (fw)
        *fw = w;
    if (fh)
        *fh = h;
    if (bw > 0 && bh > 0 && w > bw && h > bh) {
        double     sc = fmax((double)bw / w, (double)bh / h);
        GdkPixbuf* s =
            gdk_pixbuf_scale_simple(pb, MAX(1, (int)(w * sc + 0.5)), MAX(1, (int)(h * sc + 0.5)), GDK_INTERP_BILINEAR);
        g_object_unref(pb);
        pb = s;
    }
    return pb;
}

/* Picture of any kind of file. */
GdkPixbuf* media_load(const char* path, int box_w, int box_h, int* full_w, int* full_h) {
    switch (media_kind(path)) {
        case MEDIA_JPEG:
            return jpeg_load(path, box_w, box_h, full_w, full_h);
        case MEDIA_IMAGE:
            return image_load(path, box_w, box_h, full_w, full_h);
        case MEDIA_RAW:
            return raw_load(path, box_w, box_h, full_w, full_h);
        case MEDIA_VIDEO:
            return video_load(path, box_w, box_h, full_w, full_h);
        default:
            return NULL;
    }
}
