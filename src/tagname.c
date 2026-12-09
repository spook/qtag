/* tagname.c: tag validation and case folding. */
#include "tagname.h"

#include <glib.h>
#include <string.h>

#define JUNK    " /\\|,;:#"
#define MAX_LEN 100

/* Clean a typed tag; NULL if empty or too long. */
char* tag_normalize(const char* raw) {
    char*    v     = g_utf8_make_valid(raw, -1);
    GString* g     = g_string_new(NULL);
    int      space = 0;
    for (const char* p = v; *p; p = g_utf8_next_char(p)) {
        gunichar c = g_utf8_get_char(p);
        if (g_unichar_isspace(c) || g_unichar_iscntrl(c)) {
            space = 1;
            continue;
        }
        if (space && g->len)
            g_string_append_c(g, ' ');
        space = 0;
        g_string_append_unichar(g, c);
    }
    g_free(v);

    size_t st  = 0;
    size_t len = g->len;
    while (len > st && strchr(JUNK, g->str[len - 1]))
        len--;
    while (st < len && strchr(JUNK, g->str[st]))
        st++;
    char* out = g_strndup(g->str + st, len - st);
    g_string_free(g, TRUE);
    if (strchr(out, '/')) {
        /* hierarchy: trim each part, drop empty parts, re-join with single slashes */
        char**   parts = g_strsplit(out, "/", -1);
        GString* j     = g_string_new(NULL);
        for (char** q = parts; *q; q++) {
            g_strstrip(*q);
            if (!**q)
                continue;
            if (j->len)
                g_string_append_c(j, '/');
            g_string_append(j, *q);
        }
        g_strfreev(parts);
        g_free(out);
        out = g_string_free(j, FALSE);
    }
    if (!*out || g_utf8_strlen(out, -1) > MAX_LEN) {
        g_free(out);
        return NULL;
    }
    return out;
}

/* Case-folded copy. */
char* tag_fold(const char* s) {
    return g_utf8_casefold(s, -1);
}

/* Equal ignoring case. */
int tag_same(const char* a, const char* b) {
    char* x = tag_fold(a);
    char* y = tag_fold(b);
    int   r = strcmp(x, y) == 0;
    g_free(x);
    g_free(y);
    return r;
}

/* Is s already in a (ignoring case)? */
static int has_tag(GPtrArray* a, const char* s) {
    for (guint i = 0; i < a->len; i++)
        if (tag_same(a->pdata[i], s))
            return 1;
    return 0;
}

/* Replace any tag containing commas by its comma-separated parts. */
int tags_split_commas(GPtrArray* tags) {
    int        changed = 0;
    GPtrArray* out     = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < tags->len; i++) {
        const char* t = tags->pdata[i];
        if (!strchr(t, ',')) {
            if (!has_tag(out, t))
                g_ptr_array_add(out, g_strdup(t));
            continue;
        }
        changed      = 1;
        char** parts = g_strsplit(t, ",", -1);
        for (char** q = parts; *q; q++) {
            char* c = tag_normalize(*q);
            if (c && !has_tag(out, c))
                g_ptr_array_add(out, c);
            else
                g_free(c);
        }
        g_strfreev(parts);
    }
    if (changed) {
        g_ptr_array_set_size(tags, 0);
        for (guint i = 0; i < out->len; i++)
            g_ptr_array_add(tags, g_strdup(out->pdata[i]));
    }
    g_ptr_array_free(out, TRUE);
    return changed;
}

/* Parse digits at *p (1..maxd of them) into *v, advancing; 0 if none. */
static int num(const char** p, int maxd, int* v) {
    int n = 0;
    *v    = 0;
    while (n < maxd && g_ascii_isdigit(**p)) {
        *v = *v * 10 + (**p - '0');
        (*p)++;
        n++;
    }
    return n;
}

/* Tidy a typed date: YYYY, YYYY-MM, YYYY-MM-DD, optionally THH:MM[:SS]. */
char* date_normalize(const char* raw) {
    char*       t   = g_strstrip(g_strdup(raw));
    const char* p   = t;
    char*       out = NULL;
    int         y;
    int         mo =  0;
    int         d  =  0;
    int         hh = -1;
    int         mi =  0;
    int         ss = -1;
    if (num(&p, 4, &y) != 4 || y < 1000 || y > 2999)
        goto done;
    if (*p && strchr("-/:.", *p)) {
        p++;
        if (!num(&p, 2, &mo) || mo < 1 || mo > 12)
            goto done;
        if (*p && strchr("-/:.", *p)) {
            p++;
            if (!num(&p, 2, &d) || d < 1 || !g_date_valid_dmy(d, mo, y))
                goto done;
            while (*p == ' ' || *p == 'T')
                p++;
            if (*p) {
                if (!num(&p, 2, &hh) || hh > 23 || *p != ':')
                    goto done;
                p++;
                if (!num(&p, 2, &mi) || mi > 59)
                    goto done;
                if (*p == ':') {
                    p++;
                    if (!num(&p, 2, &ss) || ss > 59)
                        goto done;
                }
            }
        }
    }
    if (*p)
        goto done;
    GString* g = g_string_new(NULL);
    g_string_printf(g, "%04d", y);
    if (mo)
        g_string_append_printf(g, "-%02d", mo);
    if (d)
        g_string_append_printf(g, "-%02d", d);
    if (hh >= 0)
        g_string_append_printf(g, "T%02d:%02d", hh, mi);
    if (ss >= 0)
        g_string_append_printf(g, ":%02d", ss);
    out = g_string_free(g, FALSE);
done:
    g_free(t);
    return out;
}

/* "/rest" part when t lies under parent in the hierarchy (ignoring case), else NULL. */
const char* tag_under(const char* t, const char* parent) {
    for (const char* p = strchr(t, '/'); p; p = strchr(p + 1, '/')) {
        char* pre  = g_strndup(t, p - t);
        int   same = tag_same(pre, parent);
        g_free(pre);
        if (same)
            return p;
    }
    return NULL;
}

/* A date taken apart; -1 for a part that is not there (as opposed to 0: unknown, written 00). */
typedef struct {
    int y;
    int mo;
    int d;
    int hh;
    int mi;
    int ss;
} DateParts;

/* Take YYYY[-MM[-DD[ THH:MM[:SS]]]] apart (00 allowed for a month or day); 0 if it is not that. */
static int date_parts(const char* raw, DateParts* o) {
    char*       t  = g_strstrip(g_strdup(raw ? raw : ""));
    const char* p  = t;
    int         ok = 0;
    o->y = o->mo = o->d = o->hh = o->mi = o->ss = -1;
    if (num(&p, 4, &o->y) != 4 || o->y < 1000 || o->y > 2999)
        goto done;
    if (*p && strchr("-/:.", *p)) {
        p++;
        if (!num(&p, 2, &o->mo) || o->mo > 12)
            goto done;
        if (*p && strchr("-/:.", *p)) {
            p++;
            if (!num(&p, 2, &o->d) || o->d > 31 || (o->d && !o->mo) || (o->d && !g_date_valid_dmy(o->d, o->mo, o->y)))
                goto done;
            while (*p == ' ' || *p == 'T')
                p++;
            if (*p) {
                if (!o->d || !num(&p, 2, &o->hh) || o->hh > 23 || *p != ':')
                    goto done;
                p++;
                if (!num(&p, 2, &o->mi) || o->mi > 59)
                    goto done;
                if (*p == ':') {
                    p++;
                    if (!num(&p, 2, &o->ss) || o->ss > 59)
                        goto done;
                }
            }
        }
    }
    ok = !*p;
done:
    g_free(t);
    return ok;
}

/* Typed parts replace the date's parts; the parts not typed stay. See tagname.h. */
char* date_merge(const char* typed, const char* current) {
    DateParts t;
    DateParts c;
    if (!date_parts(typed, &t))
        return NULL;
    if (!current || !date_parts(current, &c))
        c.y = c.mo = c.d = c.hh = c.mi = c.ss = -1;
    DateParts r;
    r.y  = t.y;
    r.mo = t.mo >= 0 ? t.mo : c.mo >= 0 ? c.mo : 0;
    r.d  = t.d >= 0 ? t.d : (t.mo == 0 ? 0 : c.d >= 0 ? c.d : 0); /* month forced unknown: no day either */
    if (!r.mo)
        r.d = 0;
    if (r.d && !g_date_valid_dmy(r.d, r.mo, r.y))
        return NULL; /* the kept day does not exist in the new month */
    r.hh = -1;
    r.mi = r.ss = 0;
    if (r.d) {
        if (t.hh >= 0) {
            r.hh = t.hh;
            r.mi = t.mi;
            r.ss = t.ss;
        }
        else if (t.d < 0 && c.hh >= 0) { /* the day stays, so does its time */
            r.hh = c.hh;
            r.mi = c.mi;
            r.ss = c.ss;
        }
    }
    GString* g = g_string_new(NULL);
    g_string_printf(g, "%04d", r.y);
    if (r.mo)
        g_string_append_printf(g, "-%02d", r.mo);
    if (r.d)
        g_string_append_printf(g, "-%02d", r.d);
    if (r.hh >= 0)
        g_string_append_printf(g, "T%02d:%02d", r.hh, r.mi);
    if (r.hh >= 0 && r.ss >= 0)
        g_string_append_printf(g, ":%02d", r.ss);
    return g_string_free(g, FALSE);
}
