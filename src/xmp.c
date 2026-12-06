/* xmp.c: dc:subject tags in the embedded XMP of a JPEG. No exiv2. */
#define _GNU_SOURCE
#include "xmp.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define XMP_HDR     "http://ns.adobe.com/xap/1.0/"
#define XMP_HDR_LEN 29 /* includes the trailing NUL */
#define DC_NS       "http://purl.org/dc/elements/1.1/"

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

/* "YYYY:MM:DD HH:MM:SS" -> "YYYY-MM-DD HH:MM:SS"; NULL for blank or zero dates. */
static char* exif_date(const unsigned char* d, size_t len) {
    if (len < 14 || memcmp(d, "Exif\0\0", 6))
        return NULL;
    const unsigned char* t  = d + 6;
    size_t               n  = len - 6;
    int                  le = t[0] == 'I';
    unsigned             ex = 0;
    char*                v  = ifd_ascii(t, n, rd32(t + 4, le), le, 0x0132, &ex);
    char*                o  = ex ? ifd_ascii(t, n, ex, le, 0x9003, NULL) : NULL;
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

/* Read comment, date and EXIF date from the header segments. */
int xmp_read_meta(const char* path, XmpMeta* m) {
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
        if (h[1] == 0xE1 && len >= 6 && (date || taken || len >= XMP_HDR_LEN)) {
            unsigned char* d = g_malloc(len);
            if (fread(d, 1, len, fp) != len) {
                g_free(d);
                break;
            }
            if (len >= XMP_HDR_LEN && is_xmp(d, len)) {
                parse_subject((char*)d + XMP_HDR_LEN, len - XMP_HDR_LEN, out);
                if (date && !*date)
                    *date = parse_text((char*)d + XMP_HDR_LEN, len - XMP_HDR_LEN, "photoshop:DateCreated");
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

/* A fresh XMP packet carrying only the tags. */
static char* fresh_packet(const char* elem, const char* e2, const char* e3) {
    return g_strconcat(
        "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n"
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">"
        "<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\">",
        elem,
        e2,
        e3,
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
    else {
        g_string_append(g, "<photoshop:DateCreated xmlns:photoshop=\"http://ns.adobe.com/photoshop/1.0/\">");
        xml_escape_append(g, text);
        g_string_append(g, "</photoshop:DateCreated>");
    }
    return g_string_free(g, FALSE);
}

/* Edit an existing packet. NULL if it is unusable. */
static char* edit_packet(const char* old, const char* subj, const char* desc, const char* date, int set_meta) {
    GString* g  = g_string_new(old);
    gboolean ok = !subj || set_elem(g, "<dc:subject", "</dc:subject>", subj);
    if (ok && set_meta) {
        strip_attr(g, "photoshop:DateCreated");
        ok = set_elem(g, "<dc:description", "</dc:description>", desc) &&
             set_elem(g, "<photoshop:DateCreated", "</photoshop:DateCreated>", date);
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

/* Rewrite tags, and optionally comment and date. */
int xmp_write_all(const char* path,
                  char**      tags,
                  int         n,
                  const char* comment,
                  const char* date,
                  int         set_meta,
                  char*       err,
                  size_t      errlen) {
    size_t         size = 0;
    struct stat    st;
    unsigned char* b      = slurp(path, &size, &st);
    int            rc     = -1;
    char*          elem   = NULL;
    char*          packet = NULL;
    char*          tmp    = NULL;
    char*          dir    = NULL;
    char*          delem  = NULL;
    char*          telem  = NULL;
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
    delem = text_elem("desc", set_meta ? comment : NULL);
    telem = text_elem("date", set_meta ? date : NULL);
    if (xe) {
        size_t plen = xe - xs - 4 - XMP_HDR_LEN;
        char*  old  = g_strndup((char*)b + xs + 4 + XMP_HDR_LEN, plen);
        packet      = edit_packet(old, elem, delem, telem, set_meta);
        g_free(old);
        if (!packet)
            FAIL("existing XMP not editable");
    }
    else {
        packet = fresh_packet(elem ? elem : "", delem, telem);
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
    g_free(delem);
    g_free(telem);
    g_free(packet);
    g_free(tmp);
    g_free(dir);
    return rc;
#undef FAIL
}
