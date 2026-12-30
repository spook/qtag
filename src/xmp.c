/* xmp.c: dc:subject tags in the embedded XMP of a JPEG. No exiv2. */
#define _GNU_SOURCE
#include "xmp.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "heif.h"
#include "kind.h"

#define XMP_HDR     "http://ns.adobe.com/xap/1.0/"
#define XMP_HDR_LEN 29 /* includes the trailing NUL */
#define DC_NS       "http://purl.org/dc/elements/1.1/"
#define LR_NS       "http://ns.adobe.com/lightroom/1.0/"

/* Is this APP1 payload an XMP packet? */
static int is_xmp(const unsigned char* p, size_t len) {
    return len >= XMP_HDR_LEN && memcmp(p, XMP_HDR, XMP_HDR_LEN) == 0;
}

/* Replace the XML entities qtag cares about. */
static char* xml_unescape(const char* s, size_t n) {
    GString* g = g_string_sized_new(n);
    for (size_t i = 0; i < n;) {
        if (s[i] == '&') {
            if (!strncmp(s + i, "&amp;", 5)) {
                g_string_append_c(g, '&');
                i += 5;
                continue;
            }
            if (!strncmp(s + i, "&lt;", 4)) {
                g_string_append_c(g, '<');
                i += 4;
                continue;
            }
            if (!strncmp(s + i, "&gt;", 4)) {
                g_string_append_c(g, '>');
                i += 4;
                continue;
            }
            if (!strncmp(s + i, "&quot;", 6)) {
                g_string_append_c(g, '"');
                i += 6;
                continue;
            }
            if (!strncmp(s + i, "&apos;", 6)) {
                g_string_append_c(g, '\'');
                i += 6;
                continue;
            }
            if (s[i + 1] == '#') { /* numeric character reference: &#39; or &#x27; */
                const char* semi = memchr(s + i, ';', n - i < 12 ? n - i : 12);
                if (semi) {
                    gboolean hex  = s[i + 2] == 'x' || s[i + 2] == 'X';
                    char*    end  = NULL;
                    char*    num  = g_strndup(s + i + 2 + hex, semi - (s + i + 2 + hex));
                    guint64  v    = g_ascii_strtoull(num, &end, hex ? 16 : 10);
                    gboolean good = *num && !*end && v > 0 && g_unichar_validate((gunichar)v);
                    g_free(num);
                    if (good) {
                        g_string_append_unichar(g, (gunichar)v);
                        i = semi - s + 1;
                        continue;
                    }
                }
            }
        }
        g_string_append_c(g, s[i++]);
    }
    return g_string_free(g, FALSE);
}

/* Append s to g with XML escaping. */
static void xml_escape_append(GString* g, const char* s) {
    for (; *s; s++) {
        switch (*s) {
            case '&':
                g_string_append(g, "&amp;");
                break;
            case '<':
                g_string_append(g, "&lt;");
                break;
            case '>':
                g_string_append(g, "&gt;");
                break;
            case '"':
                g_string_append(g, "&quot;");
                break;
            default:
                g_string_append_c(g, *s);
        }
    }
}

/* Pull every rdf:li inside the dc:subject element of an XMP packet. */
static void parse_subject(const char* xml, size_t len, GPtrArray* out) {
    char* buf = g_strndup(xml, len);
    char* st  = strstr(buf, "<dc:subject");
    char* en  = st ? strstr(st, "</dc:subject>") : NULL;
    if (st && en) {
        char* p = st;
        while ((p = strstr(p, "<rdf:li")) && p < en) {
            char* gt = strchr(p, '>');
            if (!gt || gt >= en)
                break;
            if (gt[-1] == '/') {
                p = gt;
                continue;
            }
            char* close = strstr(gt, "</rdf:li>");
            if (!close || close > en)
                break;
            char* tag = xml_unescape(gt + 1, close - gt - 1);
            g_strstrip(tag);
            if (*tag)
                g_ptr_array_add(out, tag);
            else
                g_free(tag);
            p = close;
        }
    }
    g_free(buf);
}

/* Text of the first rdf:li inside element `name` (e.g. "dc:description"), or the plain element text. */
static char* parse_text(const char* xml, size_t len, const char* name) {
    char* buf   = g_strndup(xml, len);
    char* res   = NULL;
    char* open  = g_strdup_printf("<%s", name);
    char* close = g_strdup_printf("</%s>", name);
    char* st    = strstr(buf, open);
    char* gt    = st ? strchr(st, '>') : NULL;
    char* en    = gt ? strstr(gt, close) : NULL;
    if (st && gt && gt[-1] != '/' && en) {
        char* in = gt + 1;
        char* li = strstr(in, "<rdf:li");
        if (li && li < en) {
            char* g2 = strchr(li, '>');
            char* c2 = g2 ? strstr(g2, "</rdf:li>") : NULL;
            if (g2 && c2 && c2 <= en)
                res = xml_unescape(g2 + 1, c2 - g2 - 1);
        }
        else if (!strchr(in, '<') || strchr(in, '<') == en) {
            res = xml_unescape(in, en - in);
        }
    }
    if (!res) { /* attribute form on rdf:Description */
        char* a = g_strdup_printf(" %s=\"", name);
        char* p = strstr(buf, a);
        if (p) {
            p += strlen(a);
            char* q = strchr(p, '"');
            if (q)
                res = xml_unescape(p, q - p);
        }
        g_free(a);
    }
    g_free(open);
    g_free(close);
    g_free(buf);
    if (res) {
        g_strstrip(res);
        if (!*res) {
            g_free(res);
            res = NULL;
        }
    }
    return res;
}

/* Read a 16/32-bit value in the TIFF byte order. */
static unsigned rd16(const unsigned char* p, int le) {
    return le ? p[0] | (p[1] << 8) : (p[0] << 8) | p[1];
}
static unsigned rd32(const unsigned char* p, int le) {
    return le ? (unsigned)p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24)
              : ((unsigned)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/* ASCII value of tag `want` in the IFD at off (also reports the Exif sub-IFD offset). */
static char* ifd_ascii(const unsigned char* t, size_t n, unsigned off, int le, unsigned want, unsigned* exif_off) {
    if (off + 2 > n)
        return NULL;
    unsigned cnt = rd16(t + off, le);
    char*    res = NULL;
    for (unsigned i = 0; i < cnt && off + 2 + (i + 1) * 12 <= n; i++) {
        const unsigned char* e    = t + off + 2 + i * 12;
        unsigned             tag  = rd16(e, le);
        unsigned             type = rd16(e + 2, le);
        unsigned             c    = rd32(e + 4, le);
        if (tag == 0x8769 && exif_off)
            *exif_off = rd32(e + 8, le);
        if (tag == want && type == 2 && c >= 19 && c < 64) {
            unsigned v = rd32(e + 8, le);
            if (v + c <= n)
                res = g_strndup((const char*)t + v, 19);
        }
    }
    return res;
}

/* Date taken from a TIFF structure (EXIF block or raw file): "YYYY:MM:DD HH:MM:SS" -> "YYYY-MM-DD HH:MM:SS";
 * NULL for blank or zero dates. */
static char* tiff_date(const unsigned char* t, size_t n) {
    if (n < 8 || (t[0] != 'I' && t[0] != 'M') || t[1] != t[0])
        return NULL;
    int      le = t[0] == 'I';
    unsigned ex = 0;
    char*    v  = ifd_ascii(t, n, rd32(t + 4, le), le, 0x0132, &ex);
    char*    o  = ex ? ifd_ascii(t, n, ex, le, 0x9003, NULL) : NULL;
    if (o) {
        g_free(v);
        v = o;
    }
    if (v && (strlen(v) < 19 || v[0] < '1' || v[0] > '2')) {
        g_free(v);
        return NULL;
    }
    if (v) {
        v[4] = v[7] = '-';
    }
    return v;
}

/* Date taken from an APP1 EXIF payload. */
static char* exif_date(const unsigned char* d, size_t len) {
    if (len < 14 || memcmp(d, "Exif\0\0", 6))
        return NULL;
    return tiff_date(d + 6, len - 6);
}

/* Date taken from TIFF bytes (an EXIF block): "YYYY-MM-DD HH:MM:SS", or NULL. */
char* xmp_exif_date(const unsigned char* t, size_t n) {
    return tiff_date(t, n);
}

/* Date taken from a raw file's or TIFF image's own TIFF header, or a HEIC or AVIF file's EXIF (NULL for other files).
 */
static char* raw_date(const char* path) {
    if (heif_named(path))
        return heif_date(path);
    const char* dot  = strrchr(path, '.');
    int         tiff = dot && (!g_ascii_strcasecmp(dot, ".tif") || !g_ascii_strcasecmp(dot, ".tiff"));
    if (media_kind(path) != MEDIA_RAW && !tiff) /* a TIFF image is a TIFF structure too */
        return NULL;
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    unsigned char* b = g_malloc(256 * 1024);
    size_t         n = fread(b, 1, 256 * 1024, fp);
    fclose(fp);
    char* d = tiff_date(b, n);
    g_free(b);
    return d;
}

/* Date taken from any file that is a TIFF structure (TIFF images, most raw files), as "YYYY-MM-DD HH:MM:SS". */
char* xmp_tiff_file_date(const char* path) {
    if (heif_named(path))
        return heif_date(path);
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    unsigned char* b = g_malloc(256 * 1024);
    size_t         n = fread(b, 1, 256 * 1024, fp);
    fclose(fp);
    char* d = tiff_date(b, n);
    g_free(b);
    return d;
}

/* xmp:Rating from XMP text: -1 to 5, 0 when absent or unreadable. */
static int parse_rating(const char* xml, size_t len) {
    char* t = parse_text(xml, len, "xmp:Rating");
    if (!t)
        return 0;
    char* end = NULL;
    long  v   = strtol(t, &end, 10);
    int   ok  = end != t;
    g_free(t);
    return ok ? (v < -1 ? -1 : v > 5 ? 5 : (int)v) : 0;
}

/* The liked / disliked state of a rating. */
int xmp_rating_state(int rating) {
    return rating >= XMP_LIKE_STARS ? 1 : rating == -1 ? -1 : 0;
}

/* The rating for a liked / disliked state. */
int xmp_rating_for(int state) {
    return state > 0 ? XMP_LIKE_STARS : state < 0 ? -1 : 0;
}

/* The sidecar's XMP text: g_malloc'd, or NULL when there is no sidecar yet (or it cannot be read). */
static char* sidecar_text(const char* path, size_t* len) {
    char* side = media_sidecar(path);
    char* txt  = NULL;
    gsize n    = 0;
    if (!g_file_get_contents(side, &txt, &n, NULL))
        txt = NULL;
    g_free(side);
    *len = txt ? n : 0;
    return txt;
}

/* Tags, comment and dates of a file whose tags live in a sidecar (any out pointer may be NULL). 0 if the file
 * itself is there, with or without a sidecar. */
static int sidecar_read(const char* path, GPtrArray* tags, XmpMeta* m, char** date, char** taken, int* rating) {
    if (access(path, R_OK) != 0)
        return -1;
    size_t len = 0;
    char*  x   = sidecar_text(path, &len);
    if (x) {
        if (tags)
            parse_subject(x, len, tags);
        if (m) {
            m->comment = parse_text(x, len, "dc:description");
            m->date    = parse_text(x, len, "photoshop:DateCreated");
            m->rating  = parse_rating(x, len);
        }
        if (date && !*date)
            *date = parse_text(x, len, "photoshop:DateCreated");
        if (rating)
            *rating = parse_rating(x, len);
        g_free(x);
    }
    if (m)
        m->taken = raw_date(path);
    if (taken && !*taken)
        *taken = raw_date(path);
    return 0;
}

/* Read comment, date and EXIF date from the header segments (or the sidecar). */
int xmp_read_meta(const char* path, XmpMeta* m) {
    memset(m, 0, sizeof *m); /* as promised: a file without a sidecar leaves it empty */
    if (media_uses_sidecar(path))
        return sidecar_read(path, NULL, m, NULL, NULL, NULL);
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return -1;
    unsigned char h[4];
    int           rc = -1;
    if (fread(h, 1, 2, fp) != 2 || h[0] != 0xFF || h[1] != 0xD8)
        goto done;
    rc = 0;
    for (;;) {
        if (fread(h, 1, 4, fp) != 4 || h[0] != 0xFF)
            break;
        if (h[1] == 0xDA || h[1] == 0xD9)
            break;
        size_t len = ((size_t)h[2] << 8) | h[3];
        if (len < 2)
            break;
        len -= 2;
        if (h[1] == 0xE1 && len >= 6) {
            unsigned char* d = g_malloc(len);
            if (fread(d, 1, len, fp) != len) {
                g_free(d);
                break;
            }
            if (len >= XMP_HDR_LEN && is_xmp(d, len)) {
                const char* x  = (char*)d + XMP_HDR_LEN;
                size_t      xl = len - XMP_HDR_LEN;
                if (!m->comment)
                    m->comment = parse_text(x, xl, "dc:description");
                if (!m->date)
                    m->date = parse_text(x, xl, "photoshop:DateCreated");
                if (!m->rating)
                    m->rating = parse_rating(x, xl);
            }
            else if (!m->taken) {
                m->taken = exif_date(d, len);
            }
            g_free(d);
        }
        else if (fseek(fp, (long)len, SEEK_CUR) != 0) {
            break;
        }
    }
done:
    fclose(fp);
    return rc;
}

/* Free the strings. */
void xmp_meta_clear(XmpMeta* m) {
    g_free(m->comment);
    g_free(m->date);
    g_free(m->taken);
    memset(m, 0, sizeof *m);
}

/* Read tags (and, when asked, the XMP and EXIF dates) from the header segments in one pass. */
int xmp_read_index(const char* path, GPtrArray* out, char** date, char** taken) {
    return xmp_read_full(path, out, date, taken, NULL);
}

/* The same, with the rating too. */
int xmp_read_full(const char* path, GPtrArray* out, char** date, char** taken, int* rating) {
    if (rating)
        *rating = 0;
    if (media_uses_sidecar(path))
        return sidecar_read(path, out, NULL, date, taken, rating);
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return -1;
    unsigned char h[4];
    int           rc = -1;
    if (fread(h, 1, 2, fp) != 2 || h[0] != 0xFF || h[1] != 0xD8)
        goto done;
    rc = 0;
    for (;;) {
        if (fread(h, 1, 4, fp) != 4 || h[0] != 0xFF)
            break;
        if (h[1] == 0xDA || h[1] == 0xD9)
            break;
        size_t len = ((size_t)h[2] << 8) | h[3];
        if (len < 2)
            break;
        len -= 2;
        if (h[1] == 0xE1 && len >= 6 && (date || taken || rating || len >= XMP_HDR_LEN)) {
            unsigned char* d = g_malloc(len);
            if (fread(d, 1, len, fp) != len) {
                g_free(d);
                break;
            }
            if (len >= XMP_HDR_LEN && is_xmp(d, len)) {
                if (out)
                    parse_subject((char*)d + XMP_HDR_LEN, len - XMP_HDR_LEN, out);
                if (date && !*date)
                    *date = parse_text((char*)d + XMP_HDR_LEN, len - XMP_HDR_LEN, "photoshop:DateCreated");
                if (rating && !*rating)
                    *rating = parse_rating((char*)d + XMP_HDR_LEN, len - XMP_HDR_LEN);
            }
            else if (taken && !*taken) {
                *taken = exif_date(d, len);
            }
            g_free(d);
        }
        else if (fseek(fp, (long)len, SEEK_CUR) != 0) {
            break;
        }
    }
done:
    fclose(fp);
    return rc;
}

/* Read tags from the header segments only; stops at start of scan. */
int xmp_read_tags(const char* path, GPtrArray* out) {
    return xmp_read_index(path, out, NULL, NULL);
}

/* Build the dc:subject element for these tags (empty string if n == 0). */
static char* subject_element(char** tags, int n) {
    if (n <= 0)
        return g_strdup("");
    GString* g = g_string_new("<dc:subject xmlns:dc=\"" DC_NS "\"><rdf:Bag>");
    for (int i = 0; i < n; i++) {
        g_string_append(g, "<rdf:li>");
        xml_escape_append(g, tags[i]);
        g_string_append(g, "</rdf:li>");
    }
    g_string_append(g, "</rdf:Bag></dc:subject>");
    return g_string_free(g, FALSE);
}

/* Build the lr:hierarchicalSubject element (Lightroom and digiKam: "|" between levels) for these tags. */
static char* hier_element(char** tags, int n) {
    if (n <= 0)
        return g_strdup("");
    GString* g = g_string_new("<lr:hierarchicalSubject xmlns:lr=\"" LR_NS "\"><rdf:Bag>");
    for (int i = 0; i < n; i++) {
        char* bar = g_strdup(tags[i]);
        g_strdelimit(bar, "/", '|');
        g_string_append(g, "<rdf:li>");
        xml_escape_append(g, bar);
        g_string_append(g, "</rdf:li>");
        g_free(bar);
    }
    g_string_append(g, "</rdf:Bag></lr:hierarchicalSubject>");
    return g_string_free(g, FALSE);
}

/* A fresh XMP packet carrying only the tags. */
static char* fresh_packet(const char* elem, const char* e2, const char* e3, const char* e4) {
    return g_strconcat(
        "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
        "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\">",
        elem,
        e2,
        e3,
        e4,
        "</rdf:Description></rdf:RDF></x:xmpmeta>\n"
        "<?xpacket end=\"w\"?>",
        NULL);
}

/* Replace (or insert, or with an empty elem delete) the element opened by `open` ("<dc:subject")
 * and closed by `close`. FALSE if the packet is unusable. */
static gboolean set_elem(GString* g, const char* open, const char* close, const char* elem) {
    char* st = strstr(g->str, open);
    while (st && !strchr(" >/\t\n", st[strlen(open)]))
        st = strstr(st + 1, open);
    if (st) {
        char*  en   = strstr(st, close);
        size_t from = st - g->str;
        size_t to;
        char*  gt = strchr(st, '>');
        if (gt && gt[-1] == '/' && (!en || gt < en)) {
            to = (gt - g->str) + 1;
        }
        else if (en) {
            to = (en - g->str) + strlen(close);
        }
        else {
            return FALSE;
        }
        g_string_erase(g, from, to - from);
        g_string_insert(g, from, elem);
    }
    else if (*elem) {
        char* d = strstr(g->str, "<rdf:Description");
        if (!d)
            return FALSE;
        char* gt = strchr(d, '>');
        if (!gt)
            return FALSE;
        if (gt[-1] == '/') {
            size_t at = gt - 1 - g->str;
            g_string_erase(g, at, 2);
            g_string_insert(g, at, ">");
            g_string_insert(g, at + 1, "</rdf:Description>");
            g_string_insert(g, at + 1, elem);
        }
        else {
            char* cl = strstr(gt, "</rdf:Description>");
            if (!cl)
                return FALSE;
            g_string_insert(g, cl - g->str, elem);
        }
    }
    return TRUE;
}

/* Drop an attribute-form property (name="...") from the packet. */
static void strip_attr(GString* g, const char* name) {
    char* a = g_strdup_printf("%s=\"", name);
    char* p = strstr(g->str, a);
    if (p) {
        char* q = strchr(p + strlen(a), '"');
        if (q) {
            size_t from = p - g->str;
            size_t to   = q - g->str + 1;
            while (from > 0 && g_ascii_isspace(g->str[from - 1]))
                from--;
            g_string_erase(g, from, to - from);
        }
    }
    g_free(a);
}

/* Element carrying text (empty string for none). */
static char* text_elem(const char* kind, const char* text) {
    if (!text || !*text)
        return g_strdup("");
    GString* g = g_string_new(NULL);
    if (!strcmp(kind, "desc")) {
        g_string_append(g, "<dc:description xmlns:dc=\"" DC_NS "\"><rdf:Alt><rdf:li xml:lang=\"x-default\">");
        xml_escape_append(g, text);
        g_string_append(g, "</rdf:li></rdf:Alt></dc:description>");
    }
    else if (!strcmp(kind, "rating")) {
        g_string_append(g, "<xmp:Rating xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\">");
        xml_escape_append(g, text);
        g_string_append(g, "</xmp:Rating>");
    }
    else {
        g_string_append(g, "<photoshop:DateCreated xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\">");
        xml_escape_append(g, text);
        g_string_append(g, "</photoshop:DateCreated>");
    }
    return g_string_free(g, FALSE);
}

/* Edit an existing packet. NULL if it is unusable. */
static char* edit_packet(const char* old,
                         const char* subj,
                         const char* hier,
                         const char* desc,
                         const char* date,
                         int         set_meta,
                         const char* rate) {
    GString* g  = g_string_new(old);
    gboolean ok = !subj || set_elem(g, "<dc:subject", "</dc:subject>", subj);
    /* a packet that also has the hierarchical list (digiKam, Lightroom, exiftool) keeps it in step */
    if (ok && subj && hier && strstr(g->str, "<lr:hierarchicalSubject"))
        ok = set_elem(g, "<lr:hierarchicalSubject", "</lr:hierarchicalSubject>", hier);
    if (ok && set_meta) {
        strip_attr(g, "photoshop:DateCreated");
        ok = set_elem(g, "<dc:description", "</dc:description>", desc) &&
             set_elem(g, "<photoshop:DateCreated", "</photoshop:DateCreated>", date);
    }
    if (ok && rate) { /* xmp:Rating: replace the element or the attribute form; "" removes it */
        strip_attr(g, "xmp:Rating");
        ok = set_elem(g, "<xmp:Rating", "</xmp:Rating>", rate);
    }
    if (!ok) {
        g_string_free(g, TRUE);
        return NULL;
    }
    return g_string_free(g, FALSE);
}

/* Slurp a whole file. */
static unsigned char* slurp(const char* path, size_t* size, struct stat* st) {
    FILE* fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    if (fstat(fileno(fp), st) != 0) {
        fclose(fp);
        return NULL;
    }
    unsigned char* b = g_malloc(st->st_size > 0 ? st->st_size : 1);
    size_t         n = fread(b, 1, st->st_size, fp);
    fclose(fp);
    if ((off_t)n != st->st_size) {
        g_free(b);
        return NULL;
    }
    *size = n;
    return b;
}

/* Write all of buf to fd. */
static int write_all(int fd, const void* buf, size_t n) {
    const unsigned char* p = buf;
    while (n) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        p += w;
        n -= w;
    }
    return 0;
}

/* Rewrite the JPEG with a new dc:subject, keeping all else, atomically. */
int xmp_write_tags(const char* path, char** tags, int n, char* err, size_t errlen) {
    return xmp_write_all(path, tags, n, NULL, NULL, 0, err, errlen);
}

/* The rating element for a value (empty string: remove); NULL when it is to be kept. */
static char* rating_elem(int rating) {
    if (rating == XMP_RATING_KEEP)
        return NULL;
    char* v = g_strdup_printf("%d", rating);
    char* e = rating == 0 ? g_strdup("") : text_elem("rating", v);
    g_free(v);
    return e;
}

/* Write tags (n < 0: leave them), and when set_meta comment and date, to the sidecar of path, creating it when
 * there is none. The file itself is not touched. Atomic. */
static int sidecar_write(const char* path,
                         char**      tags,
                         int         n,
                         const char* comment,
                         const char* date,
                         int         set_meta,
                         int         rating,
                         char*       err,
                         size_t      errlen) {
    struct stat st;
    if (stat(path, &st) != 0) {
        g_strlcpy(err, "cannot read file", errlen);
        return -1;
    }
    size_t      len    = 0;
    char*       old    = sidecar_text(path, &len);
    char*       side   = media_sidecar(path);
    char*       elem   = n < 0 ? NULL : subject_element(tags, n);
    char*       hier   = n < 0 ? NULL : hier_element(tags, n);
    char*       delem  = text_elem("desc", set_meta ? comment : NULL);
    char*       telem  = text_elem("date", set_meta ? date : NULL);
    char*       relem  = rating_elem(rating);
    char*       packet = old ? edit_packet(old, elem, hier, delem, telem, set_meta, relem)
                             : fresh_packet(elem ? elem : "", delem, telem, relem ? relem : "");
    char*       dir    = g_path_get_dirname(side);
    char*       tmp    = g_build_filename(dir, ".qtag-XXXXXX", NULL);
    int         rc     = -1;
    struct stat ss;
    mode_t      mode = stat(side, &ss) == 0 ? (ss.st_mode & 07777) : (st.st_mode & 0666);
    if (!packet) {
        g_strlcpy(err, "existing sidecar XMP not editable", errlen);
    }
    else {
        int fd = mkstemp(tmp);
        if (fd < 0) {
            g_strlcpy(err, "cannot create temp file (directory not writable?)", errlen);
        }
        else if (write_all(fd, packet, strlen(packet)) || write_all(fd, "\n", old ? 0 : 1) || fchmod(fd, mode) ||
                 fsync(fd)) {
            close(fd);
            unlink(tmp);
            g_strlcpy(err, "write failed", errlen);
        }
        else {
            close(fd);
            if (rename(tmp, side) != 0) {
                unlink(tmp);
                g_strlcpy(err, "rename failed", errlen);
            }
            else {
                rc = 0;
            }
        }
    }
    g_free(old);
    g_free(side);
    g_free(elem);
    g_free(hier);
    g_free(delem);
    g_free(telem);
    g_free(relem);
    g_free(packet);
    g_free(dir);
    g_free(tmp);
    return rc;
}

/* Rewrite tags, and optionally comment and date. */
int xmp_write_all(const char* path,
                  char**      tags,
                  int         n,
                  const char* comment,
                  const char* date,
                  int         set_meta,
                  char*       err,
                  size_t      errlen) {
    return xmp_write_rated(path, tags, n, comment, date, set_meta, XMP_RATING_KEEP, err, errlen);
}

/* Rewrite tags, optionally comment and date, and optionally the rating. */
int xmp_write_rated(const char* path,
                    char**      tags,
                    int         n,
                    const char* comment,
                    const char* date,
                    int         set_meta,
                    int         rating,
                    char*       err,
                    size_t      errlen) {
    if (media_uses_sidecar(path))
        return sidecar_write(path, tags, n, comment, date, set_meta, rating, err, errlen);
    size_t         size = 0;
    struct stat    st;
    unsigned char* b      = slurp(path, &size, &st);
    int            rc     = -1;
    char*          elem   = NULL;
    char*          hier   = NULL;
    char*          packet = NULL;
    char*          tmp    = NULL;
    char*          dir    = NULL;
    char*          delem  = NULL;
    char*          telem  = NULL;
    char*          relem  = NULL;
#define FAIL(msg)                    \
    do {                             \
        g_strlcpy(err, msg, errlen); \
        goto out;                    \
    }                                \
    while (0)

    if (!b)
        FAIL("cannot read file");
    if (size < 4 || b[0] != 0xFF || b[1] != 0xD8)
        FAIL("not a JPEG");

    size_t pos     = 2;
    size_t xs      = 0;
    size_t xe      = 0;
    size_t ins     = 2;
    int    leading = 1;
    while (pos + 4 <= size && b[pos] == 0xFF) {
        unsigned m = b[pos + 1];
        if (m == 0xDA || m == 0xD9)
            break;
        size_t len = ((size_t)b[pos + 2] << 8) | b[pos + 3];
        if (len < 2 || pos + 2 + len > size)
            break;
        size_t end = pos + 2 + len;
        if (m == 0xE1 && !xe && is_xmp(b + pos + 4, len - 2)) {
            xs = pos;
            xe = end;
        }
        if (leading && (m == 0xE0 || m == 0xE1))
            ins = end;
        else
            leading = 0;
        pos = end;
    }

    elem  = n < 0 ? NULL : subject_element(tags, n);
    hier  = n < 0 ? NULL : hier_element(tags, n);
    delem = text_elem("desc", set_meta ? comment : NULL);
    telem = text_elem("date", set_meta ? date : NULL);
    relem = rating_elem(rating);
    if (xe) {
        size_t plen = xe - xs - 4 - XMP_HDR_LEN;
        char*  old  = g_strndup((char*)b + xs + 4 + XMP_HDR_LEN, plen);
        packet      = edit_packet(old, elem, hier, delem, telem, set_meta, relem);
        g_free(old);
        if (!packet)
            FAIL("existing XMP not editable");
    }
    else {
        packet = fresh_packet(elem ? elem : "", delem, telem, relem ? relem : "");
    }
    size_t paylen = XMP_HDR_LEN + strlen(packet);
    if (paylen + 2 > 65535)
        FAIL("XMP packet too large");

    unsigned char seghdr[4 + XMP_HDR_LEN];
    seghdr[0] = 0xFF;
    seghdr[1] = 0xE1;
    seghdr[2] = (paylen + 2) >> 8;
    seghdr[3] = (paylen + 2) & 0xFF;
    memcpy(seghdr + 4, XMP_HDR, XMP_HDR_LEN);

    dir    = g_path_get_dirname(path);
    tmp    = g_build_filename(dir, ".qtag-XXXXXX", NULL);
    int fd = mkstemp(tmp);
    if (fd < 0)
        FAIL("cannot create temp file (directory not writable?)");

    size_t cut_from = xe ? xs : ins;
    size_t cut_to   = xe ? xe : ins;
    if (write_all(fd, b, cut_from) || write_all(fd, seghdr, sizeof seghdr) || write_all(fd, packet, strlen(packet)) ||
        write_all(fd, b + cut_to, size - cut_to) || fchmod(fd, st.st_mode & 07777) || fsync(fd)) {
        close(fd);
        unlink(tmp);
        FAIL("write failed");
    }
    close(fd);
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        FAIL("rename failed");
    }
    struct timespec ts[2] = {st.st_atim, st.st_mtim};
    utimensat(AT_FDCWD, path, ts, 0);
    rc = 0;
out:
    g_free(b);
    g_free(elem);
    g_free(hier);
    g_free(delem);
    g_free(telem);
    g_free(relem);
    g_free(packet);
    g_free(tmp);
    g_free(dir);
    return rc;
#undef FAIL
}
