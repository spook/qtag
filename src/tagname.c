/* tagname.c: tag validation and case folding. */
#include "tagname.h"

#include "fuzzydate.h"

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

/* Two-digit years: up to this year's last two digits is 20yy, above it 19yy (26 is 2026, 53 is 1953 in 2026). */
static int year_of(int n, int digits) {
    if (digits >= 4)
        return n;
    GDateTime* now = g_date_time_new_now_local();
    int        cur = g_date_time_get_year(now) % 100;
    g_date_time_unref(now);
    return n <= cur ? 2000 + n : 1900 + n;
}

/* Month 1..12 of a month name or its abbreviation ("mar", "Sept", "march."), 0 if it is not one. */
static int month_word(const char* w) {
    static const char* const names[12] = {"january",
                                          "february",
                                          "march",
                                          "april",
                                          "may",
                                          "june",
                                          "july",
                                          "august",
                                          "september",
                                          "october",
                                          "november",
                                          "december"};
    size_t                   n         = strlen(w);
    if (n < 3 || n > 9)
        return 0;
    for (int m = 0; m < 12; m++)
        if (!g_ascii_strncasecmp(w, names[m], n) || (m == 8 && !g_ascii_strcasecmp(w, "sept")))
            return m + 1;
    return 0;
}

/* Split a trailing time (H:MM[:SS], optionally am or pm) off s in place; it comes back as "THH:MM[:SS]" (g_free),
 * "" when there is none, NULL when it is there but wrong. */
static char* take_time(char* s) {
    char* col = strchr(s, ':');
    if (!col)
        return g_strdup("");
    char* b = col;
    while (b > s && g_ascii_isdigit(b[-1]))
        b--;
    int         hh;
    int         mi;
    int         ss = -1;
    const char* p  = b;
    if (!num(&p, 2, &hh) || *p != ':')
        return NULL;
    p++;
    if (num(&p, 2, &mi) != 2)
        return NULL;
    if (*p == ':') {
        p++;
        if (num(&p, 2, &ss) != 2)
            return NULL;
    }
    while (*p == ' ')
        p++;
    if (*p) {
        gboolean pm = g_ascii_tolower(*p) == 'p';
        if (!((g_ascii_tolower(*p) == 'a' || pm) && g_ascii_tolower(p[1]) == 'm' && !p[2]) || hh < 1 || hh > 12)
            return NULL;
        hh = hh % 12 + (pm ? 12 : 0);
    }
    if (hh > 23 || mi > 59 || ss > 59)
        return NULL;
    *b = 0;
    g_strchomp(s);
    return ss >= 0 ? g_strdup_printf("T%02d:%02d:%02d", hh, mi, ss) : g_strdup_printf("T%02d:%02d", hh, mi);
}

/*
 * Turn a typed date into YYYY[-MM[-DD]][THH:MM[:SS]], or NULL. A date that starts with a four-digit year is left to
 * the strict parser. Otherwise: M/D/YY, M/D/YYYY and M/YYYY (US order; D/M/YY when the first number is above 12:
 * 13/1/26), month names in any usual order ("Mar 13 61", "Jun 5th 53", "5 Jun 1987", "June 5, 1987", "Jun 1987"),
 * YYYYMMDD, and a time after any of them (3:45pm). Two-digit years: see year_of.
 */
static char* date_canon(const char* raw) {
    char* t = g_strstrip(g_strdup(raw ? raw : ""));
    if (!*t) {
        return t;
    }
    size_t nd = 0;
    while (g_ascii_isdigit(t[nd]))
        nd++;
    if (nd == 8 && !t[8]) { /* 20260102 */
        char* r = g_strdup_printf("%.4s-%.2s-%.2s", t, t + 4, t + 6);
        g_free(t);
        return r;
    }
    if (nd == 4) {
        gboolean words = FALSE;
        for (const char* c = t; *c; c++)
            if (g_ascii_isalpha(*c) && !((*c == 'T' || *c == 't') && g_ascii_isdigit(c[-1]) && g_ascii_isdigit(c[1])))
                words = TRUE;
        if (!words)
            return t;
    }

    char* tm = take_time(t);
    if (!tm) {
        g_free(t);
        return NULL;
    }
    int         nums[3];
    int         ndig[3];
    int         nn       =  0;
    int         month    =  0;
    int         mpos     = -1; /* how many numbers came before the month word */
    int         bad      =  0;
    gboolean    afternum = FALSE;
    const char* p        = t;
    while (*p && !bad) {
        if (g_ascii_isdigit(*p)) {
            if (nn == 3) {
                bad = 1;
                break;
            }
            const char* q = p;
            int         v = 0;
            while (g_ascii_isdigit(*p)) {
                v = v * 10 + (*p - '0');
                p++;
                if (v > 99999)
                    bad = 1;
            }
            nums[nn]   = v;
            ndig[nn++] = (int)(p - q);
            afternum   = TRUE;
        }
        else if (g_ascii_isalpha(*p)) {
            const char* q = p;
            while (g_ascii_isalpha(*p))
                p++;
            if (*p == '.')
                p++;
            char* w = g_strndup(q, p - q);
            g_strchomp(g_strdelimit(w, ".", ' '));
            int m = month_word(w);
            if (m && !month) {
                month = m;
                mpos  = nn;
            }
            else if (!(afternum && (!g_ascii_strcasecmp(w, "st") || !g_ascii_strcasecmp(w, "nd") ||
                                    !g_ascii_strcasecmp(w, "rd") || !g_ascii_strcasecmp(w, "th"))) &&
                     g_ascii_strcasecmp(w, "of") && g_ascii_strcasecmp(w, "the"))
                bad = 1;
            g_free(w);
            afternum = FALSE;
        }
        else if (strchr(" ,/-.", *p)) {
            p++;
            afternum = FALSE;
        }
        else
            bad = 1;
    }
    int y  = 0;
    int mo = 0;
    int d  = 0;
    if (!bad && !month && nn == 3) {
        int a = nums[0];
        int b = nums[1];
        if (ndig[0] > 2 || ndig[1] > 2 || (ndig[2] != 2 && ndig[2] != 4))
            bad = 1;
        else if (a > 12 && b <= 12) { /* day first */
            d  = a;
            mo = b;
        }
        else {
            mo = a;
            d  = b;
        }
        y = year_of(nums[2], ndig[2]);
    }
    else if (!bad && !month && nn == 2) { /* month and year: 6/1987, 6/87 */
        if (ndig[0] > 2 || (ndig[1] != 4 && !(ndig[1] == 2 && nums[1] > 31)))
            bad = 1;
        mo = nums[0];
        y  = year_of(nums[1], ndig[1]);
    }
    else if (!bad && month && nn >= 1 && nn <= 2) {
        mo = month;
        if (nn == 2) {
            int di = mpos == 2 ? -1 : 0; /* the month after both numbers: not a form we read */
            if (di < 0)
                bad = 1;
            else if (ndig[0] == 4 && ndig[1] <= 2) { /* 1987 Jun 5 */
                y = nums[0];
                d = nums[1];
            }
            else if (ndig[0] <= 2 && (ndig[1] == 2 || ndig[1] == 4)) { /* Mar 13 61, 5 Jun 1987 */
                d = nums[0];
                y = year_of(nums[1], ndig[1]);
            }
            else
                bad = 1;
        }
        else if (ndig[0] == 4 || (ndig[0] == 2 && nums[0] > 31)) { /* Jun 1987, Jun 87 */
            y = year_of(nums[0], ndig[0]);
        }
        else
            bad = 1;
    }
    else
        bad = 1;
    char* out = NULL;
    if (!bad && y >= 1000 && y <= 2999 && mo >= 1 && mo <= 12 && (!d || g_date_valid_dmy(d, mo, y))) {
        out = d ? g_strdup_printf("%04d-%02d-%02d%s", y, mo, d, tm) : g_strdup_printf("%04d-%02d", y, mo);
        if (!d && *tm) {
            g_free(out);
            out = NULL;
        }
    }
    g_free(tm);
    g_free(t);
    return out;
}

/* Tidy a typed date: an approximate date, decade or range (see fuzzydate.h), else an exact one. */
char* date_normalize(const char* raw) {
    char* f = fuzzy_normalize(raw);
    return f ? f : date_normalize_exact(raw);
}

/* Tidy a typed exact date: YYYY, YYYY-MM, YYYY-MM-DD, optionally THH:MM[:SS]. */
char* date_normalize_exact(const char* raw) {
    char* t = date_canon(raw);
    if (!t)
        return NULL;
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

/* Hide, or under it? */
int tag_hide_reason(const char* t) {
    return tag_same(t, "Hide") || tag_under(t, "Hide") != NULL;
}

/* A reason to hide, or the older Hidden, or under that? */
int tag_hides(const char* t) {
    return tag_hide_reason(t) || tag_same(t, "Hidden") || tag_under(t, "Hidden") != NULL;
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
    char* t = date_canon(raw);
    if (!t)
        return 0;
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
    char* fz = fuzzy_normalize(typed); /* approximate, decade or range: replaces the whole date */
    if (fz)
        return fz;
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
