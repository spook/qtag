/* media.c: which files qtag shows, where their tags live, and how to get a picture of each. */
#define _GNU_SOURCE
#include "media.h"

#include <fcntl.h>
#include <gst/gst.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "index.h"
#include "jpeg.h"

/* Extensions, lower case, by kind. */
static const char* const IMAGE_EXT[] =
    {"png", "tif", "tiff", "bmp", "gif", "webp", "heic", "heif", "hif", "avif", NULL};
static const char* const RAW_EXT[] = {"cr2", "nef", "nrw", "dng", "arw", "pef", "srw", "orf", "rw2", NULL};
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

/* Big-endian unsigned of n bytes at b. */
static guint64 be(const unsigned char* b, int n) {
    guint64 v = 0;
    for (int i = 0; i < n; i++)
        v = v << 8 | b[i];
    return v;
}

/* The extension (no dot) a file's first bytes say it should have, or NULL when they are not a picture or video qtag
 * knows. For files dropped in with no extension, or one that means nothing. */
const char* media_sniff_ext(const char* path) {
    unsigned char b[32];
    FILE*         f = fopen(path, "rb");
    if (!f)
        return NULL;
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 12)
        return NULL;
    if (b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF)
        return "jpg";
    if (!memcmp(b,
                "\x89PNG\r\n"
                "\x1a\n",
                8))
        return "png";
    if (!memcmp(b, "GIF87a", 6) || !memcmp(b, "GIF89a", 6))
        return "gif";
    if (!memcmp(b, "II*\0", 4) || !memcmp(b, "MM\0*", 4))
        return b[8] == 'C' && b[9] == 'R' ? "cr2" : "tif";
    if (!memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4))
        return "webp";
    if (!memcmp(b, "RIFF", 4) && !memcmp(b + 8, "AVI ", 4))
        return "avi";
    if (b[0] == 'B' && b[1] == 'M' &&
        (b[14] == 12 || b[14] == 40 || b[14] == 52 || b[14] == 56 || b[14] == 108 || b[14] == 124) && !b[15] &&
        !b[16] && !b[17])
        return "bmp";
    if (!memcmp(b + 4, "ftyp", 4)) {
        int heic = 0;
        int avif = 0;
        for (size_t o = 8; o + 4 <= n && o < 32;
             o += (o == 8 ? 8 : 4)) { /* the major brand, then the compatible ones */
            avif |= !memcmp(b + o, "avif", 4) || !memcmp(b + o, "avis", 4);
            heic |= !memcmp(b + o, "heic", 4) || !memcmp(b + o, "heix", 4) || !memcmp(b + o, "hevc", 4) ||
                    !memcmp(b + o, "hevx", 4) || !memcmp(b + o, "heim", 4) || !memcmp(b + o, "heis", 4) ||
                    !memcmp(b + o, "mif1", 4) || !memcmp(b + o, "msf1", 4);
        }
        if (avif)
            return "avif";
        if (heic)
            return "heic";
        if (!memcmp(b + 8, "qt  ", 4))
            return "mov";
        if (!memcmp(b + 8, "3gp", 3))
            return "3gp";
        return "mp4";
    }
    if ((!memcmp(b + 4, "pnot", 4) || !memcmp(b + 4, "moov", 4) || !memcmp(b + 4, "mdat", 4) ||
         !memcmp(b + 4, "wide", 4) || !memcmp(b + 4, "skip", 4) || !memcmp(b + 4, "free", 4)) &&
        be(b, 4) >= 8) /* an older QuickTime movie, with no ftyp box at the start */
        return "mov";
    if (!memcmp(b, "\x1a\x45\xdf\xa3", 4))
        return "mkv";
    if (!memcmp(b, "\0\0\x01\xba", 4))
        return "mpg";
    if (!memcmp(b, "FLV\x01", 4))
        return "flv";
    if (!memcmp(b, "\x30\x26\xb2\x75", 4))
        return "wmv";
    return NULL;
}

/* The kind of file an extension is for (a sniffed extension stands for its kind); NULL if not known. */
static const char* ext_family(const char* ext) {
    static const char* const fam[][9] = {
        {"jpg", "jpg", "jpeg", "jpe", "jfif", NULL},
        {"png", "png", NULL},
        {"gif", "gif", NULL},
        {"tif", "tif", "tiff", "cr2", "nef", "nrw", "dng", "arw", "pef"},
        {"tif", "srw", NULL},
        {"webp", "webp", NULL},
        {"heic", "heic", "heif", "hif", NULL},
        {"avif", "avif", NULL},
        {"bmp", "bmp", "dib", NULL},
        {"avi", "avi", NULL},
        {"mp4", "mp4", "m4v", NULL},
        {"mov", "mov", "qt", NULL},
        {"3gp", "3gp", "3g2", NULL},
        {"mkv", "mkv", "webm", NULL},
        {"mpg", "mpg", "mpeg", "mpe", "m2p", "vob", NULL},
        {"flv", "flv", NULL},
        {"wmv", "wmv", "asf", NULL},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(fam); i++)
        for (int j = 1; j < 9 && fam[i][j]; j++)
            if (!g_ascii_strcasecmp(ext, fam[i][j]))
                return fam[i][0];
    return NULL;
}

const char* media_type(const char* path) {
    const char* t = media_sniff_ext(path);
    return t ? t : "-";
}

const char* media_ext_mismatch(const char* path, const char* type) {
    const char* slash = strrchr(path, '/');
    const char* dot   = strrchr(path, '.');
    const char* ext   = dot && (!slash || dot > slash) ? dot + 1 : "";
    const char* have  = ext_family(ext);
    const char* is    = type && *type ? (strcmp(type, "-") ? type : NULL) : media_sniff_ext(path);
    const char* want  = is ? ext_family(is) : NULL;
    return have && want && strcmp(have, want) ? is : NULL;
}

/* What one MP4/MOV track says: its header's size and turn, its handler, its first sample entry's coded size. */
typedef struct {
    int tw;
    int th;
    int turned;
    int video;
    int cw;
    int ch;
} Mp4Trak;

/* MP4/MOV boxes from start to end, into t: through moov, trak, mdia, minf, stbl and stsd. 1 when a video track's
 * size is known (*w, *h: coded size, else the header's, turned as the matrix says). */
static int mp4_walk(FILE* f, off_t start, off_t end, Mp4Trak* t, int* w, int* h, int depth) {
    unsigned char b[100];
    for (off_t pos = start; pos + 8 <= end;) {
        if (fseeko(f, pos, SEEK_SET) || fread(b, 1, 8, f) != 8)
            return 0;
        off_t size = (off_t)be(b, 4);
        off_t hdr  = 8;
        if (size == 1) {
            if (fread(b + 8, 1, 8, f) != 8)
                return 0;
            size = (off_t)be(b + 8, 8);
            hdr  = 16;
        }
        else if (size == 0)
            size = end - pos;
        if (size < hdr || pos + size > end)
            return 0;
        const unsigned char* ty = b + 4;
        if (depth < 6 && !memcmp(ty, "trak", 4)) {
            Mp4Trak k = {0};
            mp4_walk(f, pos + hdr, pos + size, &k, w, h, depth + 1);
            int kw = k.cw > 0 ? k.cw : k.tw;
            int kh = k.cw > 0 ? k.ch : k.th;
            if (kw > 0 && kh > 0 && (k.video || k.tw > 0)) { /* a video track (or one with a picture size) */
                *w = k.turned ? kh : kw;
                *h = k.turned ? kw : kh;
                return 1;
            }
        }
        else if (depth < 6 && (!memcmp(ty, "moov", 4) || !memcmp(ty, "mdia", 4) || !memcmp(ty, "minf", 4) ||
                               !memcmp(ty, "stbl", 4))) {
            if (mp4_walk(f, pos + hdr, pos + size, t, w, h, depth + 1))
                return 1;
        }
        else if (t && !memcmp(ty, "tkhd", 4)) {
            if (fseeko(f, pos + hdr, SEEK_SET) || fread(b, 1, 1, f) != 1)
                return 0;
            int skip = b[0] == 1 ? 36 : 24; /* version, flags, times, track, reserved, duration */
            if (fseeko(f, pos + hdr + skip + 16, SEEK_SET) || fread(b, 1, 44, f) != 44)
                return 0;
            t->tw     = (int)(be(b + 36, 4) >> 16);
            t->th     = (int)(be(b + 40, 4) >> 16);
            t->turned = be(b, 4) == 0 && be(b + 4, 4) != 0; /* matrix a 0, b +-1: a quarter turn */
        }
        else if (t && !memcmp(ty, "hdlr", 4)) {
            if (fseeko(f, pos + hdr + 8, SEEK_SET) || fread(b, 1, 4, f) != 4)
                return 0;
            t->video = !memcmp(b, "vide", 4);
        }
        else if (t && t->video && !memcmp(ty, "stsd", 4)) { /* version, flags, count; then a VisualSampleEntry */
            if (fseeko(f, pos + hdr + 8 + 32, SEEK_SET) || fread(b, 1, 4, f) != 4)
                return 0;
            t->cw = (int)be(b, 2);
            t->ch = (int)be(b + 2, 2);
        }
        pos += size;
    }
    return 0;
}

/* An EBML number at the file's position: an ID (marker bits kept) or a size (marker gone; -1 for unknown). */
static gint64 ebml_num(FILE* f, int id) {
    int c = fgetc(f);
    if (c <= 0)
        return -2;
    int n = 1;
    while (n <= 8 && !(c & (0x80 >> (n - 1))))
        n++;
    if (n > (id ? 4 : 8))
        return -2;
    guint64 v    = id ? (guint64)c : (guint64)(c & (0xFF >> n));
    int     ones = v == (guint64)(0xFF >> n);
    for (int i = 1; i < n; i++) {
        int d = fgetc(f);
        if (d < 0)
            return -2;
        v = v << 8 | (guint64)d;
        ones &= d == 0xFF;
    }
    return !id && ones ? -1 : (gint64)v;
}

/* MKV/WebM elements from start to end: the first video track's PixelWidth and PixelHeight, through Segment,
 * Tracks, TrackEntry and Video; stops at the first Cluster. */
static int mkv_walk(FILE* f, off_t start, off_t end, int* w, int* h) {
    for (off_t pos = start; pos < end;) {
        if (fseeko(f, pos, SEEK_SET))
            return 0;
        gint64 id   = ebml_num(f, 1);
        gint64 size = ebml_num(f, 0);
        if (id < 0 || size < -1)
            return 0;
        off_t data = ftello(f);
        off_t stop = size < 0 ? end : data + size;
        if (id == 0x1F43B675) /* a Cluster: the tracks come before */
            return 0;
        if (id == 0x18538067 || id == 0x1654AE6B || id == 0xAE || id == 0xE0) {
            if (mkv_walk(f, data, stop, w, h))
                return 1;
            if (id == 0xE0 && *w > 0 && *h > 0)
                return 1;
        }
        else if ((id == 0xB0 || id == 0xBA) && size > 0 && size <= 8) {
            unsigned char b[8];
            if (fread(b, 1, (size_t)size, f) != (size_t)size)
                return 0;
            *(id == 0xB0 ? w : h) = (int)be(b, (int)size);
            if (*w > 0 && *h > 0)
                return 1;
        }
        if (size < 0)
            return 0;
        pos = stop;
    }
    return 0;
}

/* Find needle (n bytes) in the first len bytes of b; NULL if not there. */
static const unsigned char* find(const unsigned char* b, size_t len, const char* needle, size_t n) {
    for (size_t i = 0; i + n <= len; i++)
        if (!memcmp(b + i, needle, n))
            return b + i;
    return NULL;
}

/* MPEG, FLV and WMV keep the frame size near the start: the first 256 kB of f (all of a WMV's header), searched. */
static int scan_size(FILE* f, const char* is, int* w, int* h) {
    size_t        cap = 256 * 1024;
    unsigned char hd[24];
    if (!strcmp(is, "wmv") && fread(hd, 1, 24, f) == 24) { /* the whole Header Object, as long as it says */
        guint64 hs = 0;
        for (int i = 23; i >= 16; i--)
            hs = hs << 8 | hd[i];
        cap = hs < cap ? cap : hs > 16 * 1024 * 1024 ? 16 * 1024 * 1024 : (size_t)hs;
    }
    rewind(f);
    unsigned char* b   = g_malloc(cap);
    size_t         len = fread(b, 1, cap, f);
    if (!strcmp(is, "mpg")) { /* the sequence header: 12 bits of width, 12 of height */
        const unsigned char* p = find(b, len, "\0\0\1\xb3", 4);
        if (p && p + 7 <= b + len) {
            *w = p[4] << 4 | p[5] >> 4;
            *h = (p[5] & 0x0F) << 8 | p[6];
        }
    }
    else if (!strcmp(is, "flv")) { /* onMetaData: "width" and "height", each a number (a big-endian double) */
        static const char* const key[2] = {"\0\5width\0", "\0\6height\0"};
        for (int i = 0; i < 2; i++) {
            size_t               kl = i ? 9 : 8;
            const unsigned char* p  = find(b, len, key[i], kl);
            if (p && p + kl + 8 <= b + len) {
                guint64 bits = be(p + kl, 8);
                double  v;
                memcpy(&v, &bits, sizeof v);
                *(i ? h : w) = v > 0 && v < 100000 ? (int)v : 0;
            }
        }
    }
    else if (!strcmp(is, "wmv")) { /* a video Stream Properties Object: its encoded width and height */
        static const char sp[16]  = "\x91\x07\xdc\xb7\xb7\xa9\xcf\x11\x8e\xe6\x00\xc0\x0c\x20\x53\x65";
        static const char vid[16] = "\xc0\xef\x19\xbc\x4d\x5b\xcf\x11\xa8\xfd\x00\x80\x5f\x5c\x44\x2b";
        for (const unsigned char* p = b; (p = find(p, len - (size_t)(p - b), sp, 16)); p += 16)
            if (p + 86 <= b + len && !memcmp(p + 24, vid, 16)) {
                *w = p[78] | p[79] << 8 | p[80] << 16 | p[81] << 24;
                *h = p[82] | p[83] << 8 | p[84] << 16 | p[85] << 24;
                break;
            }
    }
    g_free(b);
    return *w > 0 && *h > 0;
}

int media_video_size(const char* path, int* w, int* h) {
    const char* is = media_sniff_ext(path);
    FILE*       f  = is ? fopen(path, "rb") : NULL;
    if (!f)
        return 0;
    *w = *h = 0;
    int ok  = 0;
    if (!strcmp(is, "mp4") || !strcmp(is, "mov") || !strcmp(is, "3gp")) {
        fseeko(f, 0, SEEK_END);
        ok = mp4_walk(f, 0, ftello(f), NULL, w, h, 0);
    }
    else if (!strcmp(is, "mkv")) {
        fseeko(f, 0, SEEK_END);
        ok = mkv_walk(f, 0, ftello(f), w, h);
    }
    else if (!strcmp(is, "mpg") || !strcmp(is, "flv") || !strcmp(is, "wmv"))
        ok = scan_size(f, is, w, h);
    else if (!strcmp(is, "avi")) { /* RIFF AVI, LIST hdrl, avih: the main header's width and height */
        unsigned char b[72];
        ok = fread(b, 1, 72, f) == 72 && !memcmp(b + 12, "LIST", 4) && !memcmp(b + 20, "hdrlavih", 8);
        if (ok) {
            *w = b[64] | b[65] << 8 | b[66] << 16 | b[67] << 24;
            *h = b[68] | b[69] << 8 | b[70] << 16 | b[71] << 24;
        }
    }
    fclose(f);
    return ok && *w > 0 && *h > 0;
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
