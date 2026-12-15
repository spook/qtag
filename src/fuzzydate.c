/* fuzzydate.c: approximate dates, decades and date ranges. See fuzzydate.h. */
#include "fuzzydate.h"

#include <glib.h>
#include <string.h>

#include "tagname.h"

/* How many digits start p. */
static int ndig(const char* p) {
    int n = 0;
    while (g_ascii_isdigit(p[n]))
        n++;
    return n;
}

/*
 * Read one date atom, YYYY[-MM[-DD]], at *pp into out (24 bytes) and advance. The digit count after each dash
 * decides what it is: exactly two digits is a month (then a day), four digits is the next date of a range and is
 * left alone. So 1950-06 is June, 1950-1960 is a range, and 1950-06-1951 is June 1950 to 1951.
 */
static int atom(const char** pp, char* out) {
    const char* p = *pp;
    if (ndig(p) != 4)
        return 0;
    char* o = out;
    memcpy(o, p, 4);
    o += 4;
    p += 4;
    for (int lvl = 0; lvl < 2; lvl++) {
        int v = ndig(p + 1) == 2 ? (p[1] - '0') * 10 + (p[2] - '0') : -1;
        if (p[0] == '-' && v >= 0 && v <= (lvl ? 31 : 12)) { /* 1950-60 is not a month: see numeric_range */
            memcpy(o, p, 3);
            o += 3;
            p += 3;
        }
        else
            break;
    }
    *o  = 0;
    *pp = p;
    return 1;
}

/* Is text a real exact date to the day, month or year (no time)? */
static int atom_valid(const char* text) {
    char* r  = date_normalize_exact(text);
    int   ok = r && !strcmp(r, text);
    g_free(r);
    return ok;
}

/* Stored form to its parts. */
FzKind fuzzy_parse(const char* s, Fuzzy* f) {
    memset(f, 0, sizeof *f);
    if (!s)
        return FZ_NONE;
    const char* p = s;
    if (*p == '~') {
        f->approx = 1;
        p++;
    }
    if (ndig(p) == 3 && p[3] && strchr("XEML", p[3]) && !p[4]) {
        int dec = (p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0');
        if (f->approx || dec < 100 || dec > 299)
            return memset(f, 0, sizeof *f), FZ_NONE;
        f->kind   = FZ_DECADE;
        f->decade = dec * 10;
        f->part   = p[3];
        g_snprintf(f->start, sizeof f->start, "%04d", f->decade);
        return FZ_DECADE;
    }
    if (!atom(&p, f->start) || !atom_valid(f->start))
        return memset(f, 0, sizeof *f), FZ_NONE;
    if (!*p) {
        if (!f->approx)
            return memset(f, 0, sizeof *f), FZ_NONE; /* plain exact date */
        f->kind = FZ_APPROX;
        return FZ_APPROX;
    }
    size_t shorter;
    if (*p != '-')
        return memset(f, 0, sizeof *f), FZ_NONE;
    p++;
    if (!atom(&p, f->end) || *p || !atom_valid(f->end))
        return memset(f, 0, sizeof *f), FZ_NONE;
    shorter = strlen(f->start) < strlen(f->end) ? strlen(f->start) : strlen(f->end);
    if (strncmp(f->start, f->end, shorter) > 0)
        return memset(f, 0, sizeof *f), FZ_NONE;
    f->kind = FZ_RANGE;
    return FZ_RANGE;
}

/* Skip a leading "approximately" word or ~ in *pp; 1 if there was one. */
static int take_approx(const char** pp) {
    static const char* const words[] = {"circa",
                                        "approximately",
                                        "approx",
                                        "about",
                                        "abt",
                                        "around",
                                        "roughly",
                                        "calc",
                                        "cal",
                                        "est",
                                        "ca",
                                        "c",
                                        NULL};
    const char*              p       = *pp;
    if (*p == '~') {
        p++;
        while (*p == ' ')
            p++;
        *pp = p;
        return 1;
    }
    for (int i = 0; words[i]; i++) {
        size_t n = strlen(words[i]);
        if (strncmp(p, words[i], n))
            continue;
        const char* q = p + n;
        if (*q == '.')
            q++;
        if (!(*q == ' ' || g_ascii_isdigit(*q) || *q == '~'))
            continue;
        while (*q == ' ' || *q == '~')
            q++;
        *pp = q;
        return 1;
    }
    return 0;
}

/* Two-digit decade ("50s", "'50s"): this century up to this year's own decade, else the last century. */
static int decade_of_two(int yy) {
    GDateTime* now = g_date_time_new_now_local();
    int        cur = g_date_time_get_year(now) % 100;
    g_date_time_unref(now);
    return yy <= cur ? 2000 + yy : 1900 + yy;
}

/* "early 1950s", "late 50s", "195E", "195XL", "1950's"... as the stored 195X / 195E / 195M / 195L, else NULL. */
static char* typed_decade(const char* r) {
    GMatchInfo* m  = NULL;
    char*       out = NULL;
    static GRegex* ra = NULL;
    static GRegex* rb = NULL;
    if (!ra) {
        ra = g_regex_new("^(?:(early|mid|middle|late)[ -]*)?(\\d{3})(x?)([xemlt]?)$", 0, 0, NULL);
        rb = g_regex_new("^(?:(early|mid|middle|late)[ -]*)?'?(\\d{2}|\\d{4})'?s$", 0, 0, NULL);
    }
    int  dec  = 0;
    char part = 0;
    if (g_regex_match(ra, r, 0, &m)) {
        char* w = g_match_info_fetch(m, 1);
        char* d = g_match_info_fetch(m, 2);
        char* x = g_match_info_fetch(m, 3);
        char* l = g_match_info_fetch(m, 4);
        dec     = atoi(d) * 10;
        if (*w && *l)
            part = 0; /* "early 195E": say it once */
        else if (*w)
            part = *x ? (*w == 'e' ? 'E' : *w == 'l' ? 'L' : 'M') : 0;
        else if (*l)
            part = *l == 'e' ? 'E' : *l == 'm' ? 'M' : 'L'; /* l and t both mean late */
        else if (*x)
            part = 'X';
        g_free(w);
        g_free(d);
        g_free(x);
        g_free(l);
    }
    else {
        g_match_info_free(m);
        m = NULL;
        if (g_regex_match(rb, r, 0, &m)) {
            char* w = g_match_info_fetch(m, 1);
            char* d = g_match_info_fetch(m, 2);
            int   v = atoi(d);
            if (strlen(d) == 4)
                dec = v % 10 ? 0 : v;
            else
                dec = v % 10 ? 0 : decade_of_two(v);
            part = !*w ? 'X' : *w == 'e' ? 'E' : *w == 'l' ? 'L' : 'M';
            g_free(w);
            g_free(d);
        }
    }
    g_match_info_free(m);
    if (dec >= 1000 && dec <= 2990 && part)
        out = g_strdup_printf("%03d%c", dec / 10, part);
    return out;
}

/* One side of a range, typed any way an exact date can be: its normal form without a time, else NULL. */
static char* side(const char* s) {
    char* t = g_strstrip(g_strdup(s));
    char* r = date_normalize_exact(t);
    g_free(t);
    if (r && strlen(r) > 10) {
        g_free(r);
        r = NULL;
    }
    return r;
}

/* Join two exact dates as a range (swapped if backwards); one date when they are the same. */
static char* join_range(char* a, char* b, int approx) {
    size_t shorter = strlen(a) < strlen(b) ? strlen(a) : strlen(b);
    if (strncmp(a, b, shorter) > 0) {
        char* t = a;
        a       = b;
        b       = t;
    }
    char* out = !strcmp(a, b) ? g_strdup_printf("%s%s", approx ? "~" : "", a)
                              : g_strdup_printf("%s%s-%s", approx ? "~" : "", a, b);
    g_free(a);
    g_free(b);
    return out;
}

/* A range typed with words or a dash that is not part of a date: "1950 to 1960", "between Mar 1950 and 1951". */
static char* typed_range(const char* r, int approx) {
    static GRegex* words = NULL;
    static GRegex* dash  = NULL;
    if (!words) {
        words = g_regex_new("\\s+(?:and|to|until|through|thru)\\s+", 0, 0, NULL);
        dash  = g_regex_new("\\s*[\\x{2013}\\x{2014}]\\s*|\\s*~\\s*", 0, 0, NULL);
    }
    char* s = g_strdup(r);
    if (g_str_has_prefix(s, "between ") || g_str_has_prefix(s, "from ") || g_str_has_prefix(s, "bet ") ||
        g_str_has_prefix(s, "bet. ")) {
        char* t = g_strdup(strchr(s, ' ') + 1);
        g_free(s);
        s = t;
    }
    char** parts = g_regex_split(words, s, 0);
    if (g_strv_length(parts) != 2) {
        g_strfreev(parts);
        parts = g_regex_split(dash, s, 0);
    }
    char* out = NULL;
    if (g_strv_length(parts) == 2) {
        char* a = side(parts[0]);
        char* b = side(parts[1]);
        if (a && b)
            out = join_range(a, b, approx);
        else {
            g_free(a);
            g_free(b);
        }
    }
    g_strfreev(parts);
    g_free(s);
    return out;
}

/* A numeric range: 1950-1960, 1950/1960, 1950-06-1951-03, 1950-60 (a two-digit end that cannot be a month). */
static char* numeric_range(const char* r, int approx) {
    static GRegex* sp = NULL;
    if (!sp)
        sp = g_regex_new("(?<=\\d)\\s+[-/]\\s+(?=\\d)", 0, 0, NULL);
    char*       s = g_regex_replace_literal(sp, r, -1, 0, "-", 0, NULL);
    const char* p = s;
    char        a[24];
    char        b[24];
    char*       out = NULL;
    if (atom(&p, a) && (*p == '-' || *p == '/')) {
        p++;
        int nd = ndig(p);
        if (nd == 4 && atom(&p, b) && !*p)
            out = join_range(side(a), side(b), approx);
        else if (nd == 2 && strlen(a) == 4 && !p[2]) {
            int nn = atoi(p);
            int ys = atoi(a);
            if (nn > 12 && nn >= ys % 100) {
                g_snprintf(b, sizeof b, "%04d", ys / 100 * 100 + nn);
                out = join_range(side(a), side(b), approx);
            }
        }
    }
    g_free(s);
    return out;
}

/* Typed to stored. */
char* fuzzy_normalize(const char* typed) {
    if (!typed)
        return NULL;
    char* l = g_ascii_strdown(typed, -1);
    g_strstrip(l);
    char* out = NULL;
    if (!*l)
        goto done;
    const char* p      = l;
    int         approx = take_approx(&p);
    out                = typed_decade(p); /* "~195X" is just 195X */
    if (out)
        goto done;
    out = numeric_range(p, approx);
    if (!out)
        out = typed_range(p, approx);
    if (!out && approx) {
        char* e = side(p);
        if (e)
            out = g_strdup_printf("~%s", e);
        g_free(e);
    }
done:
    g_free(l);
    return out;
}

/* Earliest exact date. */
const char* fuzzy_start(const char* s, char* buf, size_t n) {
    Fuzzy f;
    if (!fuzzy_parse(s, &f))
        return s;
    g_strlcpy(buf, f.start, n);
    return buf;
}

/* How to say it. */
char* fuzzy_label(const char* s) {
    Fuzzy f;
    switch (fuzzy_parse(s, &f)) {
        case FZ_APPROX:
            return g_strdup_printf("c. %s", f.start);
        case FZ_DECADE:
            return g_strdup_printf("%s%ds",
                                   f.part == 'E'   ? "early "
                                   : f.part == 'M' ? "mid "
                                   : f.part == 'L' ? "late "
                                                   : "",
                                   f.decade);
        case FZ_RANGE:
            return g_strdup_printf("%s%s–%s", f.approx ? "c. " : "", f.start, f.end);
        default:
            return g_strdup(s ? s : "");
    }
}
