/* heif.c: the boxes of a HEIC, HEIF or AVIF file that hold its EXIF and colour profile. */
#define _GNU_SOURCE
#include "heif.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "xmp.h"

#define META_MAX (32u * 1024 * 1024)

/* A run of bytes. */
typedef struct {
    const guint8* p;
    size_t        n;
} Span;

/* Big-endian number of n bytes at p. */
static guint64 be(const guint8* p, int n) {
    guint64 v = 0;
    for (int i = 0; i < n; i++)
        v = v << 8 | p[i];
    return v;
}

/* The next box in s from *pos: its type and body. 0 at the end or when it does not fit. */
static int box_next(Span s, size_t* pos, guint32* type, Span* body) {
    if (*pos + 8 > s.n)
        return 0;
    guint64 size = be(s.p + *pos, 4);
    size_t  hdr  = 8;
    *type        = (guint32)be(s.p + *pos + 4, 4);
    if (size == 1) {
        if (*pos + 16 > s.n)
            return 0;
        size = be(s.p + *pos + 8, 8);
        hdr  = 16;
    }
    else if (size == 0)
        size = s.n - *pos;
    if (size < hdr || *pos + size > s.n)
        return 0;
    body->p = s.p + *pos + hdr;
    body->n = (size_t)size - hdr;
    *pos += (size_t)size;
    return 1;
}

#define FOURCC(a, b, c, d) ((guint32)(a) << 24 | (guint32)(b) << 16 | (guint32)(c) << 8 | (guint32)(d))

/* The first child of type t in s (after skip bytes of a full box's version and flags). */
static int child(Span s, size_t skip, guint32 t, Span* out) {
    size_t  pos = skip;
    guint32 ty;
    Span    b;
    Span    in = {s.p, s.n};
    while (box_next(in, &pos, &ty, &b))
        if (ty == t) {
            *out = b;
            return 1;
        }
    return 0;
}

/* The meta box of the file, read whole (g_free *buf). */
static int read_meta(FILE* f, guint8** buf, Span* meta) {
    guint8 h[16];
    long   pos = 0;
    for (int guard = 0; guard < 64; guard++) {
        if (fseek(f, pos, SEEK_SET) != 0 || fread(h, 1, 8, f) != 8)
            return 0;
        guint64 size = be(h, 4);
        size_t  hdr  = 8;
        if (size == 1) {
            if (fread(h + 8, 1, 8, f) != 8)
                return 0;
            size = be(h + 8, 8);
            hdr  = 16;
        }
        if (!memcmp(h + 4, "meta", 4)) {
            if (size < hdr + 4 || size - hdr > META_MAX)
                return 0;
            size_t n = (size_t)(size - hdr);
            *buf     = g_malloc(n);
            if (fread(*buf, 1, n, f) != n) {
                g_free(*buf);
                *buf = NULL;
                return 0;
            }
            meta->p = *buf + 4; /* past version and flags */
            meta->n = n - 4;
            return 1;
        }
        if (size < hdr)
            return 0;
        pos += (long)size;
    }
    return 0;
}

/* Is the file named like a HEIF file? */
int heif_named(const char* path) {
    const char* dot = strrchr(path, '.');
    return dot && (!strcasecmp(dot, ".heic") || !strcasecmp(dot, ".heif") || !strcasecmp(dot, ".hif") ||
                   !strcasecmp(dot, ".avif"));
}

/* Is it a HEIC, HEIF or AVIF file: named like one, or its first bytes say so? */
int heif_is(const char* path) {
    if (heif_named(path))
        return 1;
    FILE* f = fopen(path, "rb");
    if (!f)
        return 0;
    guint8 b[32];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    if (n < 16 || memcmp(b + 4, "ftyp", 4))
        return 0;
    static const char* const brands[] =
        {"heic", "heix", "hevc", "hevx", "heim", "heis", "mif1", "msf1", "avif", "avis"};
    for (size_t o = 8; o + 4 <= n; o += (o == 8 ? 8 : 4))
        for (size_t k = 0; k < G_N_ELEMENTS(brands); k++)
            if (!memcmp(b + o, brands[k], 4))
                return 1;
    return 0;
}

/* The id of the item of type want (iinf), 0 if none. */
static guint32 item_of_type(Span meta, guint32 want) {
    Span iinf;
    if (!child(meta, 0, FOURCC('i', 'i', 'n', 'f'), &iinf) || iinf.n < 6)
        return 0;
    int     ver = iinf.p[0];
    size_t  pos = 4 + (ver == 0 ? 2 : 4);
    Span    in  = {iinf.p, iinf.n};
    guint32 ty;
    Span    b;
    while (box_next(in, &pos, &ty, &b)) {
        if (ty != FOURCC('i', 'n', 'f', 'e') || b.n < 12 || b.p[0] < 2)
            continue;
        int     idsz = b.p[0] == 2 ? 2 : 4;
        guint32 id   = (guint32)be(b.p + 4, idsz);
        size_t  o    = 4 + idsz + 2;
        if (o + 4 <= b.n && be(b.p + o, 4) == want)
            return id;
    }
    return 0;
}

/* Where item id's data is (iloc, file-offset construction only): offset and length of its first extent... all extents
 * are read by the caller; here the first and the total. 0 if not found. */
typedef struct {
    guint64 off;
    guint64 len;
} Extent;

/* Fill ext (up to max) with item id's extents; returns how many. */
static int item_extents(Span meta, guint32 id, Extent* ext, int max) {
    Span iloc;
    if (!child(meta, 0, FOURCC('i', 'l', 'o', 'c'), &iloc) || iloc.n < 8)
        return 0;
    int     ver = iloc.p[0];
    int     osz = iloc.p[4] >> 4;
    int     lsz = iloc.p[4] & 15;
    int     bsz = iloc.p[5] >> 4;
    int     isz = ver >= 1 ? iloc.p[5] & 15 : 0;
    size_t  o   = 6;
    guint32 count;
    if (ver < 2) {
        count = (guint32)be(iloc.p + o, 2);
        o += 2;
    }
    else {
        if (o + 4 > iloc.n)
            return 0;
        count = (guint32)be(iloc.p + o, 4);
        o += 4;
    }
    for (guint32 i = 0; i < count; i++) {
        int idsz = ver < 2 ? 2 : 4;
        if (o + idsz > iloc.n)
            return 0;
        guint32 iid = (guint32)be(iloc.p + o, idsz);
        o += idsz;
        int method = 0;
        if (ver >= 1) {
            if (o + 2 > iloc.n)
                return 0;
            method = iloc.p[o + 1] & 15;
            o += 2;
        }
        o += 2; /* data reference index */
        if (o + bsz + 2 > iloc.n)
            return 0;
        guint64 base = bsz ? be(iloc.p + o, bsz) : 0;
        o += bsz;
        unsigned ne = (unsigned)be(iloc.p + o, 2);
        o += 2;
        int got = 0;
        for (unsigned e = 0; e < ne; e++) {
            if (o + isz + osz + lsz > iloc.n)
                return 0;
            o += isz;
            guint64 eo = osz ? be(iloc.p + o, osz) : 0;
            o += osz;
            guint64 el = lsz ? be(iloc.p + o, lsz) : 0;
            o += lsz;
            if (iid == id && method == 0 && got < max) {
                ext[got].off = base + eo;
                ext[got].len = el;
                got++;
            }
        }
        if (iid == id)
            return got;
    }
    return 0;
}

/* The EXIF. */
guint8* heif_exif(const char* path, size_t* len) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return NULL;
    guint8* mb = NULL;
    Span    meta;
    guint8* res = NULL;
    if (read_meta(f, &mb, &meta)) {
        guint32 id = item_of_type(meta, FOURCC('E', 'x', 'i', 'f'));
        Extent  ex[8];
        int     ne = id ? item_extents(meta, id, ex, 8) : 0;
        if (ne > 0) {
            guint64 total = 0;
            for (int i = 0; i < ne; i++)
                total += ex[i].len;
            if (total > 8 && total <= 4u * 1024 * 1024) {
                guint8* d  = g_malloc((size_t)total);
                size_t  at = 0;
                int     ok = 1;
                for (int i = 0; i < ne && ok; i++)
                    ok = fseek(f, (long)ex[i].off, SEEK_SET) == 0 &&
                         fread(d + at, 1, (size_t)ex[i].len, f) == ex[i].len && (at += (size_t)ex[i].len, 1);
                guint64 skip = ok ? 4 + be(d, 4) : 0; /* exif_tiff_header_offset */
                if (ok && skip + 8 <= total && (d[skip] == 'I' || d[skip] == 'M') && d[skip + 1] == d[skip]) {
                    res  = g_memdup2(d + skip, (gsize)(total - skip));
                    *len = (size_t)(total - skip);
                }
                g_free(d);
            }
        }
    }
    g_free(mb);
    fclose(f);
    return res;
}

/* The colour profile. */
guint8* heif_icc(const char* path, size_t* len) {
    FILE* f = fopen(path, "rb");
    if (!f)
        return NULL;
    guint8* mb = NULL;
    Span    meta;
    guint8* res = NULL;
    if (read_meta(f, &mb, &meta)) {
        Span iprp;
        Span ipco;
        Span pitm;
        Span ipma;
        if (child(meta, 0, FOURCC('i', 'p', 'r', 'p'), &iprp) && child(iprp, 0, FOURCC('i', 'p', 'c', 'o'), &ipco)) {
            /* the properties of the primary image, in the order ipma lists them; else every colr in ipco */
            guint32 primary = 0;
            if (child(meta, 0, FOURCC('p', 'i', 't', 'm'), &pitm) && pitm.n >= 6)
                primary = (guint32)(pitm.p[0] == 0 ? be(pitm.p + 4, 2) : pitm.n >= 8 ? be(pitm.p + 4, 4) : 0);
            GArray* want = g_array_new(FALSE, FALSE, sizeof(guint));
            if (primary && child(iprp, 0, FOURCC('i', 'p', 'm', 'a'), &ipma) && ipma.n >= 8) {
                int     ver   = ipma.p[0];
                int     wide  = ipma.p[3] & 1;
                guint32 count = (guint32)be(ipma.p + 4, 4);
                size_t  o     = 8;
                for (guint32 i = 0; i < count && o + 3 <= ipma.n; i++) {
                    int     idsz = ver < 1 ? 2 : 4;
                    guint32 id   = (guint32)be(ipma.p + o, idsz);
                    o += idsz;
                    unsigned na = ipma.p[o++];
                    for (unsigned a = 0; a < na && o + (wide ? 2 : 1) <= ipma.n; a++) {
                        guint idx = wide ? (guint)(be(ipma.p + o, 2) & 0x7fff) : (guint)(ipma.p[o] & 0x7f);
                        o += wide ? 2 : 1;
                        if (id == primary)
                            g_array_append_val(want, idx);
                    }
                }
            }
            size_t  pos = 0;
            guint32 ty;
            Span    b;
            guint   idx = 0;
            while (!res && box_next(ipco, &pos, &ty, &b)) {
                idx++;
                gboolean listed = !want->len;
                for (guint w = 0; w < want->len && !listed; w++)
                    listed = g_array_index(want, guint, w) == idx;
                if (listed && ty == FOURCC('c', 'o', 'l', 'r') && b.n > 4 &&
                    (!memcmp(b.p, "prof", 4) || !memcmp(b.p, "rICC", 4))) {
                    res  = g_memdup2(b.p + 4, b.n - 4);
                    *len = b.n - 4;
                }
            }
            g_array_free(want, TRUE);
        }
    }
    g_free(mb);
    fclose(f);
    return res;
}

/* The date taken. */
char* heif_date(const char* path) {
    size_t  n = 0;
    guint8* e = heif_exif(path, &n);
    if (!e)
        return NULL;
    char* d = xmp_exif_date(e, n);
    g_free(e);
    return d;
}
