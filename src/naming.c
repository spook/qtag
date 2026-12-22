/* naming.c: the file naming pattern. One pattern both writes names (render) and reads them back (match): every way
 * a name can come out (each date precision, with or without a serial, slug or extension) is rendered once as a
 * regular expression, so reading is the exact inverse of writing. Names the pattern did not write (another layout,
 * a camera's IMG_20190511_125331.JPG) are read by a smart reader that looks for a plausible date. */
#include "naming.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fuzzydate.h"

/* Item kinds: literal text, the six date and time tokens (their kind is their level), serial, slug, extension. */
enum { K_LIT, K_Y, K_MO, K_D, K_H, K_MI, K_S, K_SERIAL, K_SLUG, K_EXT };

typedef struct {
    int   kind;
    char* lit; /* K_LIT only */
} Item;

typedef struct {
    GArray* items; /* Item */
    int     ndate; /* date and time tokens in this part */
} Comp;

/* One way a folder path or file name can come out, as a regular expression. */
typedef struct {
    GRegex* re;
    GArray* kinds; /* int: the kind of each capture group, in order */
} Cand;

struct Naming {
    char*      pattern;
    char*      undated;
    GPtrArray* leave;     /* leave-alone: folders (or globs) never touched */
    int        ext_style; /* 0 canonical, 1 lower, 2 keep */
    int        slug_case; /* 0 lower, 1 upper, 2 title, 3 keep */
    char*      preferred; /* preferred-format */
    GPtrArray* allowed;   /* allowed-formats (canonical extensions) */
    int        quality;   /* jpeg-quality */
    GPtrArray* always;    /* always-convert: formats converted to preferred-format without --convert */
    int        hquality;  /* heif-jpeg-quality: the quality for converting HEIC and AVIF */
    int        on;
    int        dir_dated;
    int        file_dated;
    GPtrArray* comps; /* Comp*; the last is the file name */
    GPtrArray* dirc;  /* Cand*, most precise first */
    GPtrArray* filec; /* Cand*, most precise first, with a serial, slug and extension before without */
};

/* What a render fills in: real values, or (regex) capture groups for the parts that are there. */
typedef struct {
    int          regex;
    const NDate* d;
    const char*  serial;
    const char*  slug;
    const char*  ext;
    int          prec;  /* regex: date tokens up to this level are there */
    int          has_s; /* regex: serial, slug, extension there */
    int          has_g;
    int          has_e;
    GArray*      kinds; /* regex: the groups, in order */
} RCtx;

static int is_date(int k) {
    return k >= K_Y && k <= K_S;
}

static int is_time(int k) {
    return k >= K_H && k <= K_S;
}

/* Days in a month. */
static int mdays(int y, int m) {
    static const int dm[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return dm[m - 1];
}

/* Is level L of d a valid value (given the levels above it)? */
static int level_ok(const NDate* d, int L) {
    int x = d->v[L];
    switch (L) {
        case 1:
            return x >= 1500 && x <= 2200;
        case 2:
            return x >= 1 && x <= 12;
        case 3:
            return x >= 1 && x <= mdays(d->v[1], d->v[2]);
        case 4:
            return x >= 0 && x <= 23;
        case 5:
            return x >= 0 && x <= 59;
        default:
            return x >= 0 && x <= 59;
    }
}

/* Make d a date from its values v[1..top]: a 00 month or day means unknown from there on (everything after must be
 * 00 too). 1 if it is a plausible date (year 1500-2200, real month, day and time). */
static int settle(NDate* d, int top) {
    d->prec = 0;
    d->have = 0;
    for (int L = 1; L <= top; L++) {
        if ((L == 2 || L == 3) && d->v[L] == 0) {
            for (int M = L + 1; M <= top; M++)
                if (d->v[M])
                    return 0;
            break;
        }
        if (!level_ok(d, L))
            return 0;
        d->prec = L;
        d->have |= 1u << L;
    }
    for (int L = d->prec + 1; L <= 6; L++)
        d->v[L] = 0;
    return d->prec > 0;
}

/* Exactly n digits at *p (and no more); advances. -1 if not. */
static int digits(const char** p, int n) {
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (!g_ascii_isdigit((*p)[i]))
            return -1;
        v = v * 10 + ((*p)[i] - '0');
    }
    if (g_ascii_isdigit((*p)[n]))
        return -1;
    *p += n;
    return v;
}

/* Parse a date. */
int ndate_parse(const char* s, NDate* d) {
    memset(d, 0, sizeof *d);
    if (!s)
        return 0;
    char fz[24];
    s = fuzzy_start(s, fz, sizeof fz); /* a fuzzy date files by its earliest year, month or day */
    while (*s == ' ')
        s++;
    const char* p = s;
    int         v = digits(&p, 4);
    if (v < 0)
        return 0;
    d->v[1] = v;
    int L   = 1;
    while (L < 6) {
        char sep = *p;
        int  ok  = L < 3    ? (sep == '-' || sep == ':' || sep == '/' || sep == '.')
                   : L == 3 ? (sep == 'T' || sep == ' ')
                            : sep == ':';
        if (!ok)
            break;
        const char* q = p + 1;
        v             = digits(&q, 2);
        if (v < 0)
            break;
        d->v[++L] = v;
        p         = q;
    }
    for (int i = 1; i <= L; i++) {
        if (!level_ok(d, i))
            break;
        d->prec = i;
        d->have |= 1u << i;
    }
    for (int i = d->prec + 1; i <= 6; i++)
        d->v[i] = 0;
    return d->prec;
}

/* Date as text, to its precision. */
static char* ndate_text(const NDate* d) {
    static const char* const fmt[] = {"",
                                      "%04d",
                                      "%04d-%02d",
                                      "%04d-%02d-%02d",
                                      "%04d-%02d-%02d %02d",
                                      "%04d-%02d-%02d %02d:%02d",
                                      "%04d-%02d-%02d %02d:%02d:%02d"};
    return g_strdup_printf(fmt[d->prec], d->v[1], d->v[2], d->v[3], d->v[4], d->v[5], d->v[6]);
}

/* Do a and b agree on every level both have? */
static int ndate_agree(const NDate* a, const NDate* b) {
    for (int L = 1; L <= 6; L++)
        if ((a->have & b->have & (1u << L)) && a->v[L] != b->v[L])
            return 0;
    return 1;
}

static void comp_free(gpointer p) {
    Comp* c = p;
    for (guint i = 0; i < c->items->len; i++)
        g_free(g_array_index(c->items, Item, i).lit);
    g_array_free(c->items, TRUE);
    g_free(c);
}

static void cand_free(gpointer p) {
    Cand* c = p;
    g_regex_unref(c->re);
    g_array_free(c->kinds, TRUE);
    g_free(c);
}

/* Free. */
void naming_free(Naming* n) {
    if (!n)
        return;
    g_free(n->pattern);
    g_free(n->undated);
    g_free(n->preferred);
    if (n->leave)
        g_ptr_array_free(n->leave, TRUE);
    if (n->allowed)
        g_ptr_array_free(n->allowed, TRUE);
    if (n->always)
        g_ptr_array_free(n->always, TRUE);
    if (n->comps)
        g_ptr_array_free(n->comps, TRUE);
    if (n->dirc)
        g_ptr_array_free(n->dirc, TRUE);
    if (n->filec)
        g_ptr_array_free(n->filec, TRUE);
    g_free(n);
}

/* Is the token of kind k there in this render? */
static int present(const RCtx* x, int k) {
    if (is_date(k))
        return x->regex ? k <= x->prec : (k <= x->d->prec && (x->d->have & (1u << k)));
    const char* s = k == K_SERIAL ? x->serial : k == K_SLUG ? x->slug : x->ext;
    int         h = k == K_SERIAL ? x->has_s : k == K_SLUG ? x->has_g : x->has_e;
    return x->regex ? h : s && *s;
}

/* Append literal text (escaped for a regex). Returns the bytes appended. */
static size_t put_lit(GString* o, const RCtx* x, const char* s, size_t len) {
    size_t before = o->len;
    if (x->regex) {
        char* e = g_regex_escape_string(s, (gint)len);
        g_string_append(o, e);
        g_free(e);
    }
    else
        g_string_append_len(o, s, (gssize)len);
    return o->len - before;
}

/* Append a token's value (or its capture group). */
static void put_val(GString* o, RCtx* x, int k) {
    if (x->regex) {
        g_array_append_val(x->kinds, k);
        g_string_append(o,
                        k == K_Y        ? "(\\d{4})"
                        : is_date(k)    ? "(\\d{2})"
                        : k == K_SERIAL ? "(\\d+)"
                        : k == K_SLUG   ? "([^/]+)"
                                        : "([^./]+)");
        return;
    }
    if (is_date(k))
        g_string_append_printf(o, k == K_Y ? "%04d" : "%02d", x->d->v[k]);
    else
        g_string_append(o, k == K_SERIAL ? x->serial : k == K_SLUG ? x->slug : x->ext);
}

/*
 * Render one part. A token that is not there takes one separator with it: the literal character just before it,
 * or, at the start of the part, the one just after it. A folder part whose date is only partly known keeps just
 * its year and gets -undated; one with none of its date known is NULL (the caller writes the undated word, once
 * for a run of them).
 */
static char* comp_render(const Naming* n, const Comp* c, RCtx* x, int is_dir) {
    int year_only = 0;
    if (is_dir && c->ndate) {
        int np = 0;
        for (guint i = 0; i < c->items->len; i++) {
            int k = g_array_index(c->items, Item, i).kind;
            if (is_date(k) && present(x, k))
                np++;
        }
        if (!np)
            return NULL;
        year_only = np < c->ndate;
    }
    GString* o    = g_string_new(NULL);
    size_t   last = 0; /* bytes of the literal character just written, 0 if the last thing was a value */
    int      eat  = 0; /* drop the next literal character */
    for (guint i = 0; i < c->items->len; i++) {
        const Item* it = &g_array_index(c->items, Item, i);
        if (it->kind == K_LIT) {
            for (const char* s = it->lit; *s; s = g_utf8_next_char(s)) {
                size_t len = (size_t)(g_utf8_next_char(s) - s);
                if (eat) {
                    eat = 0;
                    continue;
                }
                last = put_lit(o, x, s, len);
            }
            continue;
        }
        int there = present(x, it->kind) && !(year_only && is_date(it->kind) && it->kind != K_Y);
        if (there) {
            put_val(o, x, it->kind);
            last = 0;
            eat  = 0;
        }
        else if (last) {
            g_string_truncate(o, o->len - last);
            last = 0;
        }
        else if (!o->len)
            eat = 1;
    }
    if (year_only) {
        if (o->len)
            put_lit(o, x, "-", 1);
        put_lit(o, x, n->undated, strlen(n->undated));
    }
    return g_string_free(o, FALSE);
}

/* The folder part (no trailing slash; "" when the pattern has no folders). */
static char* dirs_render(const Naming* n, RCtx* x) {
    GString* o        = g_string_new(NULL);
    int      prev_und = 0;
    for (guint i = 0; i + 1 < n->comps->len; i++) {
        char* s = comp_render(n, n->comps->pdata[i], x, 1);
        if (!s && prev_und)
            continue;
        if (o->len)
            g_string_append_c(o, '/');
        if (s)
            g_string_append(o, s);
        else
            put_lit(o, x, n->undated, strlen(n->undated));
        prev_und = !s;
        g_free(s);
    }
    return g_string_free(o, FALSE);
}

static char* file_render(const Naming* n, RCtx* x) {
    return comp_render(n, n->comps->pdata[n->comps->len - 1], x, 0);
}

/* Render a path. */
char* naming_render(const Naming* n, const NDate* d, const char* serial, const char* slug, const char* ext) {
    NDate none = {0};
    RCtx  x    = {0};
    x.d        = d ? d : &none;
    x.serial   = serial;
    x.slug     = slug;
    x.ext      = ext;
    char* dp   = dirs_render(n, &x);
    char* fp   = file_render(n, &x);
    char* r    = *dp ? g_strconcat(dp, "/", fp, NULL) : g_strdup(fp);
    g_free(dp);
    g_free(fp);
    return r;
}

/* Add a candidate regex unless an identical one is there already. */
static void cand_add(GPtrArray* to, char* body, GArray* kinds) {
    char* src = g_strconcat("^", body, "$", NULL);
    for (guint i = 0; i < to->len; i++)
        if (!strcmp(g_regex_get_pattern(((Cand*)to->pdata[i])->re), src)) {
            g_free(src);
            g_array_free(kinds, TRUE);
            return;
        }
    Cand* c  = g_new0(Cand, 1);
    c->re    = g_regex_new(src, G_REGEX_OPTIMIZE, 0, NULL);
    c->kinds = kinds;
    g_free(src);
    if (c->re)
        g_ptr_array_add(to, c);
    else
        cand_free(c);
}

/* Every way names can come out. */
static void build_cands(Naming* n) {
    n->dirc        = g_ptr_array_new_with_free_func(cand_free);
    n->filec       = g_ptr_array_new_with_free_func(cand_free);
    int has_serial = 0;
    for (guint i = 0; i < n->comps->len; i++) {
        const Comp* c = n->comps->pdata[i];
        for (guint j = 0; j < c->items->len; j++)
            if (g_array_index(c->items, Item, j).kind == K_SERIAL)
                has_serial = 1;
    }
    for (int p = 6; p >= 0; p--) {
        RCtx  x = {.regex = 1, .prec = p, .kinds = g_array_new(FALSE, FALSE, sizeof(int))};
        char* s = dirs_render(n, &x);
        cand_add(n->dirc, s, x.kinds);
        g_free(s);
    }
    for (int p = 6; p >= 0; p--)
        for (int s = has_serial; s >= 0; s--)
            for (int g = 1; g >= 0; g--)
                for (int e = 1; e >= 0; e--) {
                    RCtx  x = {.regex = 1,
                               .prec  = p,
                               .has_s = s,
                               .has_g = g,
                               .has_e = e,
                               .kinds = g_array_new(FALSE, FALSE, sizeof(int))};
                    char* r = file_render(n, &x);
                    cand_add(n->filec, r, x.kinds);
                    g_free(r);
                }
}

/* Parse one part of the pattern into items. */
static Comp* comp_parse(const char* s, char* err, size_t errlen) {
    Comp* c      = g_new0(Comp, 1);
    c->items     = g_array_new(FALSE, TRUE, sizeof(Item));
    GString* lit = g_string_new(NULL);
    for (const char* p = s; *p;) {
        int k = -1;
        if (p[0] == '%') {
            const char* map = "YmdHMS";
            const char* at  = p[1] ? strchr(map, p[1]) : NULL;
            if (p[1] == '%') {
                g_string_append_c(lit, '%');
                p += 2;
                continue;
            }
            if (!at) {
                g_snprintf(err,
                           errlen,
                           "%%%c is not supported (use %%Y %%m %%d %%H %%M %%S, or %%%% for a %%)",
                           p[1] ? p[1] : ' ');
                g_string_free(lit, TRUE);
                comp_free(c);
                return NULL;
            }
            k = K_Y + (int)(at - map);
            p += 2;
        }
        else if (p[0] == '{') {
            const char* e = strchr(p, '}');
            char*       w = e ? g_strndup(p + 1, (gsize)(e - p - 1)) : NULL;
            k             = !w                     ? -2
                            : !strcmp(w, "serial") ? K_SERIAL
                            : !strcmp(w, "slug")   ? K_SLUG
                            : !strcmp(w, "ext")    ? K_EXT
                                                   : -2;
            g_free(w);
            if (k == -2) {
                g_snprintf(err, errlen, "unknown token at \"%s\" (known: {serial}, {slug}, {ext})", p);
                g_string_free(lit, TRUE);
                comp_free(c);
                return NULL;
            }
            p = e + 1;
        }
        else {
            g_string_append_c(lit, *p++);
            continue;
        }
        if (lit->len) {
            Item it = {K_LIT, g_strdup(lit->str)};
            g_array_append_val(c->items, it);
            g_string_truncate(lit, 0);
        }
        Item it = {k, NULL};
        g_array_append_val(c->items, it);
        if (is_date(k))
            c->ndate++;
    }
    if (lit->len) {
        Item it = {K_LIT, g_strdup(lit->str)};
        g_array_append_val(c->items, it);
    }
    g_string_free(lit, TRUE);
    return c;
}

static const char* const token_name[] = {"", "%Y", "%m", "%d", "%H", "%M", "%S", "{serial}", "{slug}", "{ext}"};

/* The rules a part must keep so that names can be read back. */
static int comp_check(const Comp* c, int is_file, char* err, size_t errlen) {
    int seen[K_EXT + 1] = {0};
    int lastdate        = 0;
    for (guint i = 0; i < c->items->len; i++) {
        int k = g_array_index(c->items, Item, i).kind;
        if (k == K_LIT)
            continue;
        if (!is_file && !is_date(k)) {
            g_snprintf(err, errlen, "%s can only be in the file name (the last part)", token_name[k]);
            return 0;
        }
        if (seen[k]++) {
            g_snprintf(err, errlen, "%s is in one part twice", token_name[k]);
            return 0;
        }
        if (is_date(k)) {
            if (k < lastdate) {
                g_snprintf(err,
                           errlen,
                           "%s comes after %s: in a part, the date goes year, month, day, hour, minute, second",
                           token_name[lastdate],
                           token_name[k]);
                return 0;
            }
            lastdate = k;
        }
        int next = i + 1 < c->items->len ? g_array_index(c->items, Item, i + 1).kind : K_LIT;
        if (next != K_LIT && (is_time(k) || is_time(next) || !is_date(k) || !is_date(next))) {
            g_snprintf(err,
                       errlen,
                       "%s and %s need a separator (such as : or -) between them: without one, a time or serial "
                       "number cannot be told apart",
                       token_name[k],
                       token_name[next]);
            return 0;
        }
    }
    if (is_file && (!seen[K_SLUG] || !seen[K_EXT])) {
        g_snprintf(err, errlen, "the file name (the last part) needs {slug} and {ext}");
        return 0;
    }
    return 1;
}

/* Compile. */
Naming* naming_new(const char* pattern_in, const char* undated_in, char* err, size_t errlen) {
    Naming* n    = g_new0(Naming, 1);
    n->leave     = g_ptr_array_new_with_free_func(g_free);
    n->preferred = g_strdup("jpg");
    n->allowed   = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(n->allowed, g_strdup("jpg"));
    n->quality  = 92;
    n->hquality = 97;
    n->always   = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(n->always, g_strdup("heic"));
    g_ptr_array_add(n->always, g_strdup("avif"));
    n->pattern = g_strstrip(g_strdup(pattern_in ? pattern_in : ""));
    n->undated = g_strstrip(g_strdup(undated_in ? undated_in : NAMING_DEFAULT_UNDATED));
    if (!*n->undated || strchr(n->undated, '/')) {
        g_snprintf(err, errlen, "undated-string \"%s\" must not be empty or contain a /", n->undated);
        naming_free(n);
        return NULL;
    }
    if (!*n->pattern)
        return n;
    char* why = NULL;
    if (n->pattern[0] == '/')
        why = g_strdup("it must be relative to the library (no leading /)");
    n->comps     = g_ptr_array_new_with_free_func(comp_free);
    char** parts = why ? NULL : g_strsplit(n->pattern, "/", -1);
    for (char** q = parts; q && *q && !why; q++) {
        if (!**q || !strcmp(*q, ".") || !strcmp(*q, "..")) {
            why = g_strdup("it has an empty, . or .. part");
            break;
        }
        char  e[200] = "";
        Comp* c      = comp_parse(*q, e, sizeof e);
        if (c && !comp_check(c, !q[1], e, sizeof e)) {
            comp_free(c);
            c = NULL;
        }
        if (!c) {
            why = g_strdup(e);
            break;
        }
        g_ptr_array_add(n->comps, c);
        if (c->ndate) {
            if (q[1])
                n->dir_dated = 1;
            else
                n->file_dated = 1;
        }
    }
    g_strfreev(parts);
    if (why) {
        g_snprintf(err, errlen, "pattern \"%s\": %s", n->pattern, why);
        g_free(why);
        naming_free(n);
        return NULL;
    }
    n->on = 1;
    build_cands(n);
    return n;
}

static const char* const OPTION_KEYS[] = {"leave-alone",
                                          "ext-style",
                                          "slug-case",
                                          "preferred-format",
                                          "allowed-formats",
                                          "jpeg-quality",
                                          "always-convert",
                                          "heif-jpeg-quality",
                                          NULL};

static int is_option(const char* k) {
    for (const char* const* o = OPTION_KEYS; *o; o++)
        if (!g_ascii_strcasecmp(k, *o))
            return 1;
    return 0;
}

/* The extension as written: lower case, and jpeg / jpe -> jpg, mpeg -> mpg, tiff -> tif (style 0); lower case only
 * (1); as it is (2). g_free. */
static char* canon_ext(const char* e, int style) {
    if (!e)
        return NULL;
    if (style == 2)
        return g_strdup(e);
    char* l = g_ascii_strdown(e, -1);
    if (style == 1)
        return l;
    static const char* const map[][2] =
        {{"jpeg", "jpg"}, {"jpe", "jpg"}, {"mpeg", "mpg"}, {"tiff", "tif"}, {"heif", "heic"}, {"hif", "heic"}};
    for (size_t i = 0; i < G_N_ELEMENTS(map); i++)
        if (!strcmp(l, map[i][0])) {
            g_free(l);
            return g_strdup(map[i][1]);
        }
    return l;
}

/* Comma-separated words, trimmed, empty ones dropped. */
static GPtrArray* words(const char* v) {
    GPtrArray* a = g_ptr_array_new_with_free_func(g_free);
    char**     w = g_strsplit(v ? v : "", ",", -1);
    for (char** q = w; *q; q++) {
        char* t = g_strstrip(g_strdup(*q));
        if (*t)
            g_ptr_array_add(a, t);
        else
            g_free(t);
    }
    g_strfreev(w);
    return a;
}

/* Apply the optional keys; 0 on a bad value (err says why). */
static int set_options(Naming* n, GKeyFile* o, char* err, size_t errlen) {
    char* v;
    if ((v = g_key_file_get_string(o, "o", "leave-alone", NULL))) {
        g_ptr_array_free(n->leave, TRUE);
        n->leave = words(v);
        for (guint i = 0; i < n->leave->len; i++) { /* folders as written, without a trailing / */
            char* e = n->leave->pdata[i];
            while (*e && e[strlen(e) - 1] == '/')
                e[strlen(e) - 1] = 0;
        }
        g_free(v);
    }
    if ((v = g_key_file_get_string(o, "o", "ext-style", NULL))) {
        g_strstrip(v);
        n->ext_style = !g_ascii_strcasecmp(v, "canonical") ? 0
                       : !g_ascii_strcasecmp(v, "lower")   ? 1
                       : !g_ascii_strcasecmp(v, "keep")    ? 2
                                                           : -1;
        if (n->ext_style < 0)
            g_snprintf(err, errlen, "ext-style \"%s\": use canonical, lower or keep", v);
        g_free(v);
        if (n->ext_style < 0)
            return 0;
    }
    if ((v = g_key_file_get_string(o, "o", "slug-case", NULL))) {
        g_strstrip(v);
        n->slug_case = !g_ascii_strcasecmp(v, "lower")   ? 0
                       : !g_ascii_strcasecmp(v, "upper") ? 1
                       : !g_ascii_strcasecmp(v, "title") ? 2
                       : !g_ascii_strcasecmp(v, "keep")  ? 3
                                                         : -1;
        if (n->slug_case < 0)
            g_snprintf(err, errlen, "slug-case \"%s\": use lower, upper, title or keep", v);
        g_free(v);
        if (n->slug_case < 0)
            return 0;
    }
    if ((v = g_key_file_get_string(o, "o", "preferred-format", NULL))) {
        char* f = canon_ext(g_strstrip(v), 0);
        g_free(v);
        if (strcmp(f, "jpg") && strcmp(f, "png") && strcmp(f, "tif")) {
            g_snprintf(err, errlen, "preferred-format \"%s\": use jpg, png or tif", f);
            g_free(f);
            return 0;
        }
        g_free(n->preferred);
        n->preferred = f;
    }
    GPtrArray* al     = NULL;
    int        listed = 0;
    if ((v = g_key_file_get_string(o, "o", "allowed-formats", NULL))) {
        listed = 1;
        al     = words(v);
        g_free(v);
        for (guint i = 0; i < al->len; i++) {
            char* c = canon_ext(al->pdata[i], 0);
            g_free(al->pdata[i]);
            al->pdata[i] = c;
        }
    }
    else
        al = g_ptr_array_new_with_free_func(g_free);
    int has_pref = 0;
    for (guint i = 0; i < al->len; i++)
        has_pref |= !strcmp(al->pdata[i], n->preferred);
    if (!has_pref)
        g_ptr_array_insert(al, 0, g_strdup(n->preferred));
    int has_jpg = 0;
    for (guint i = 0; i < al->len; i++)
        has_jpg |= !strcmp(al->pdata[i], "jpg");
    if (!has_jpg && !listed) { /* not listed: the preferred format and JPEG */
        g_ptr_array_add(al, g_strdup("jpg"));
        has_jpg = 1;
    }
    if (!has_jpg) { /* JPEGs are never converted: a lossless copy of one is bigger and no better */
        g_snprintf(err,
                   errlen,
                   "allowed-formats must include jpg (with preferred-format = %s, JPEGs would be converted, which "
                   "makes them several times bigger and no better)",
                   n->preferred);
        g_ptr_array_free(al, TRUE);
        return 0;
    }
    g_ptr_array_free(n->allowed, TRUE);
    n->allowed = al;
    if ((v = g_key_file_get_string(o, "o", "jpeg-quality", NULL))) {
        char* end = NULL;
        long  q   = strtol(g_strstrip(v), &end, 10);
        int   ok  = end && !*end && q >= 1 && q <= 100;
        if (!ok)
            g_snprintf(err, errlen, "jpeg-quality \"%s\": use a number from 1 to 100", v);
        g_free(v);
        if (!ok)
            return 0;
        n->quality = (int)q;
    }
    if ((v = g_key_file_get_string(o, "o", "heif-jpeg-quality", NULL))) {
        char* end = NULL;
        long  q   = strtol(g_strstrip(v), &end, 10);
        int   ok  = end && !*end && q >= 1 && q <= 100;
        if (!ok)
            g_snprintf(err, errlen, "heif-jpeg-quality \"%s\": use a number from 1 to 100", v);
        g_free(v);
        if (!ok)
            return 0;
        n->hquality = (int)q;
    }
    if ((v = g_key_file_get_string(o, "o", "always-convert", NULL))) {
        GPtrArray* ac = words(v);
        g_free(v);
        for (guint i = 0; i < ac->len; i++) {
            char* c = canon_ext(ac->pdata[i], 0);
            g_free(ac->pdata[i]);
            ac->pdata[i] = c;
            if (!strcmp(c, "jpg") || !strcmp(c, n->preferred) || naming_format_allowed(n, c)) {
                g_snprintf(err, errlen, "always-convert \"%s\": that format is kept (it is in allowed-formats)", c);
                g_ptr_array_free(ac, TRUE);
                return 0;
            }
        }
        g_ptr_array_free(n->always, TRUE);
        n->always = ac;
    }
    return 1;
}

/* The [naming] section of a file. */
Naming* naming_load(const char* file, char* err, size_t errlen) {
    char*     pattern = g_strdup(NAMING_DEFAULT_PATTERN);
    char*     undated = g_strdup(NAMING_DEFAULT_UNDATED);
    GKeyFile* opts    = g_key_file_new(); /* the other keys, applied once the pattern compiles */
    GKeyFile* kf      = g_key_file_new();
    GError*   e       = NULL;
    Naming*   n       = NULL;
    char*     bad     = NULL;
    if (file && g_file_test(file, G_FILE_TEST_EXISTS)) {
        if (!g_key_file_load_from_file(kf, file, G_KEY_FILE_NONE, &e)) {
            bad = g_strdup(e->message);
            g_error_free(e);
        }
        else {
            gsize  ng;
            char** secs = g_key_file_get_groups(kf, &ng);
            for (gsize s = 0; s < ng && !bad; s++) {
                if (g_ascii_strcasecmp(secs[s], "naming"))
                    continue;
                gsize  nk;
                char** keys = g_key_file_get_keys(kf, secs[s], &nk, NULL);
                for (gsize k = 0; k < nk && !bad; k++) {
                    char* v = g_key_file_get_string(kf, secs[s], keys[k], NULL);
                    if (!g_ascii_strcasecmp(keys[k], "pattern")) {
                        g_free(pattern);
                        pattern = v;
                    }
                    else if (!g_ascii_strcasecmp(keys[k], "undated-string")) {
                        g_free(undated);
                        undated = v;
                    }
                    else if (is_option(keys[k])) {
                        char* lk = g_ascii_strdown(keys[k], -1);
                        g_key_file_set_string(opts, "o", lk, v ? v : "");
                        g_free(lk);
                        g_free(v);
                    }
                    else {
                        bad = g_strdup_printf(
                            "[naming]: unknown key \"%s\" (known: pattern, undated-string, "
                            "leave-alone, ext-style, slug-case, preferred-format, "
                            "allowed-formats, jpeg-quality, always-convert, heif-jpeg-quality)",
                            keys[k]);
                        g_free(v);
                    }
                }
                g_strfreev(keys);
            }
            g_strfreev(secs);
        }
    }
    if (!bad) {
        char e2[300] = "";
        n            = naming_new(pattern, undated, e2, sizeof e2);
        if (!n)
            bad = g_strdup_printf("[naming]: %s", e2);
        else if (!set_options(n, opts, e2, sizeof e2)) {
            bad = g_strdup_printf("[naming]: %s", e2);
            naming_free(n);
            n = NULL;
        }
    }
    g_key_file_free(opts);
    if (bad) {
        g_snprintf(err, errlen, "%s", bad);
        g_free(bad);
    }
    g_key_file_free(kf);
    g_free(pattern);
    g_free(undated);
    return n;
}

int naming_on(const Naming* n) {
    return n && n->on;
}
int naming_dir_dated(const Naming* n) {
    return naming_on(n) && n->dir_dated;
}
int naming_file_dated(const Naming* n) {
    return naming_on(n) && n->file_dated;
}
const char* naming_pattern(const Naming* n) {
    return n ? n->pattern : "";
}
const char* naming_undated(const Naming* n) {
    return n ? n->undated : NAMING_DEFAULT_UNDATED;
}
const char* naming_preferred_format(const Naming* n) {
    return n ? n->preferred : "jpg";
}
int naming_jpeg_quality(const Naming* n) {
    return n ? n->quality : 92;
}

/* Is a still in this format converted to the preferred format whenever photos are filed (always-convert)? */
int naming_always_convert(const Naming* n, const char* ext) {
    char* c  = canon_ext(ext ? ext : "", 0);
    int   ok = 0;
    for (guint i = 0; n && i < n->always->len && !ok; i++)
        ok = !strcmp(c, n->always->pdata[i]);
    if (!n)
        ok = !strcmp(c, "heic") || !strcmp(c, "avif");
    g_free(c);
    return ok;
}

/* Is a still with this extension to be converted: it is in always-convert, or convert is on and it is not allowed? */
int naming_wants_convert(const Naming* n, int convert, const char* ext) {
    return naming_always_convert(n, ext) || (convert && !naming_format_allowed(n, ext));
}

/* The JPEG quality for converting a file with this extension: HEIC and AVIF have their own (heif-jpeg-quality). */
int naming_quality_for(const Naming* n, const char* ext) {
    char* c = canon_ext(ext ? ext : "", 0);
    int   q = !strcmp(c, "heic") || !strcmp(c, "avif") ? (n ? n->hquality : 97) : naming_jpeg_quality(n);
    g_free(c);
    return q;
}

/* Is a file with this extension in an allowed format? */
int naming_format_allowed(const Naming* n, const char* ext) {
    char* c  = canon_ext(ext ? ext : "", 0);
    int   ok = 0;
    for (guint i = 0; n && i < n->allowed->len && !ok; i++)
        ok = !strcmp(c, n->allowed->pdata[i]);
    g_free(c);
    return ok;
}

/* The allowed formats, comma separated (g_free). */
char* naming_allowed_text(const Naming* n) {
    GString* g = g_string_new(NULL);
    for (guint i = 0; n && i < n->allowed->len; i++)
        g_string_append_printf(g,
                               "%s%s",
                               i == 0                     ? ""
                               : i + 1 == n->allowed->len ? " or "
                                                          : ", ",
                               (char*)n->allowed->pdata[i]);
    return g_string_free(g, FALSE);
}

/* As used. */
void naming_dump(const Naming* n, FILE* out) {
    static const char* const es[] = {"canonical", "lower", "keep"};
    static const char* const sc[] = {"lower", "upper", "title", "keep"};
    fprintf(out, "[naming]\n");
    if (!n) {
        fprintf(out, "(wrong in the config file: off)\n");
        return;
    }
    fprintf(out, "pattern = %s%s\n", n->pattern, n->on ? "" : "   (empty: off)");
    fprintf(out, "undated-string = %s\n", n->undated);
    fprintf(out, "leave-alone =");
    for (guint i = 0; i < n->leave->len; i++)
        fprintf(out, "%s%s", i ? ", " : " ", (char*)n->leave->pdata[i]);
    fprintf(out,
            "\n"
            "ext-style = %s\n"
            "slug-case = %s\n"
            "preferred-format = %s\n"
            "allowed-formats =",
            es[n->ext_style],
            sc[n->slug_case],
            n->preferred);
    for (guint i = 0; i < n->allowed->len; i++)
        fprintf(out, "%s%s", i ? ", " : " ", (char*)n->allowed->pdata[i]);
    fprintf(out,
            "\n"
            "jpeg-quality = %d\n"
            "heif-jpeg-quality = %d\n"
            "always-convert =",
            n->quality,
            n->hquality);
    for (guint i = 0; i < n->always->len; i++)
        fprintf(out, "%s%s", i ? ", " : " ", (char*)n->always->pdata[i]);
    fprintf(out,
            "\n"
            "# date in the folders: %s; date in the file name: %s\n",
            naming_dir_dated(n) ? "yes" : "no",
            naming_file_dated(n) ? "yes" : "no");
}

/* Is rel in a leave-alone folder (or does it match a leave-alone glob)? */
int naming_left_alone(const Naming* n, const char* rel) {
    for (guint i = 0; n && i < n->leave->len; i++) {
        const char* e    = n->leave->pdata[i];
        size_t      el   = strlen(e);
        int         glob = strpbrk(e, "*?") != NULL;
        if (!glob && !strncmp(rel, e, el) && (rel[el] == '/' || rel[el] == 0))
            return 1;
        if (glob) { /* against each leading part of the path */
            for (const char* p = rel;; p++) {
                if (*p == '/' || *p == 0) {
                    char* pre = g_strndup(rel, (gsize)(p - rel));
                    int   hit = g_pattern_match_simple(e, pre);
                    g_free(pre);
                    if (hit)
                        return 1;
                }
                if (!*p)
                    break;
            }
        }
    }
    return 0;
}

/* Fill d (and the strings) from a match; 0 if a date in it is not a real date. */
static int take(const Cand* c, GMatchInfo* mi, NDate* d, NameParts* p) {
    memset(d, 0, sizeof *d);
    for (guint g = 0; g < c->kinds->len; g++) {
        int   k = g_array_index(c->kinds, int, g);
        char* s = g_match_info_fetch(mi, (gint)g + 1);
        if (is_date(k)) {
            d->v[k] = atoi(s);
            d->have |= 1u << k;
            g_free(s);
        }
        else if (p) {
            char** slot = k == K_SERIAL ? &p->serial : k == K_SLUG ? &p->slug : &p->ext;
            g_free(*slot);
            *slot = s;
        }
        else
            g_free(s);
    }
    int top = 0;
    while (top < 6 && (d->have & (1u << (top + 1))))
        top++;
    if (!top) {
        d->have = 0;
        return 1;
    }
    return settle(d, top);
}

/* Match one side against its candidates. */
static int match_side(GPtrArray* cands, const char* s, NDate* d, NameParts* p) {
    for (guint i = 0; i < cands->len; i++) {
        const Cand* c  = cands->pdata[i];
        GMatchInfo* mi = NULL;
        int         ok = g_regex_match(c->re, s, 0, &mi) && take(c, mi, d, p);
        g_match_info_free(mi);
        if (ok)
            return 1;
        if (p) {
            g_clear_pointer(&p->serial, g_free);
            g_clear_pointer(&p->slug, g_free);
            g_clear_pointer(&p->ext, g_free);
        }
    }
    return 0;
}

/* Folder fit. */
int naming_dir_fits(const Naming* n, const char* reldir) {
    NDate d;
    return naming_on(n) && *reldir && match_side(n->dirc, reldir, &d, NULL);
}

/*
 *  -- The smart reader: names the pattern did not write --
 */

static int is_sep(char c) {
    return c == '-' || c == '_' || c == '.' || c == ' ';
}

/* Length of the run of ASCII digits at s. */
static size_t digit_run(const char* s) {
    size_t n = 0;
    while (g_ascii_isdigit(s[n]))
        n++;
    return n;
}

static int num(const char* s, int n) {
    int v = 0;
    for (int i = 0; i < n; i++)
        v = v * 10 + (s[i] - '0');
    return v;
}

/*
 * A plausible date at s: YYYYMMDD, YYYYMM or YYYY (a run of exactly 8, 6 or 4 digits), or YYYY-MM[-DD] with one
 * separator (- _ . or space). Returns the characters it takes (0: no date there).
 */
static size_t date_at(const char* s, NDate* d) {
    memset(d, 0, sizeof *d);
    size_t r = digit_run(s);
    if (r == 8 || r == 6) {
        d->v[1] = num(s, 4);
        d->v[2] = num(s + 4, 2);
        if (r == 8)
            d->v[3] = num(s + 6, 2);
        return settle(d, r == 8 ? 3 : 2) ? r : 0;
    }
    if (r != 4)
        return 0;
    d->v[1]    = num(s, 4);
    size_t k   = 4;
    int    top = 1;
    char   sep = s[4];
    if (is_sep(sep) && digit_run(s + 5) == 2) {
        d->v[2] = num(s + 5, 2);
        k       = 7;
        top     = 2;
        if (s[7] == sep && digit_run(s + 8) == 2) {
            d->v[3] = num(s + 8, 2);
            k       = 10;
            top     = 3;
        }
    }
    if (settle(d, top))
        return k;
    memset(d, 0, sizeof *d); /* 1979-13: the year alone */
    d->v[1] = num(s, 4);
    return settle(d, 1) ? 4 : 0;
}

/* A time right after a full date: a separator (or T), then HH:MM[:SS] with : . or - between (the same each time).
 * Returns the characters it takes (0: none); d gains the time. */
static size_t time_at(const char* s, NDate* d) {
    if (d->prec != 3 || !(is_sep(s[0]) || s[0] == 'T') || digit_run(s + 1) != 2)
        return 0;
    char t = s[3];
    if (!(t == ':' || t == '.' || t == '-') || digit_run(s + 4) != 2)
        return 0;
    NDate e    = *d;
    e.v[4]     = num(s + 1, 2);
    e.v[5]     = num(s + 4, 2);
    int    top = 5;
    size_t k   = 6;
    if (s[6] == t && digit_run(s + 7) == 2) {
        e.v[6] = num(s + 7, 2);
        top    = 6;
        k      = 9;
    }
    if (!settle(&e, top) || e.prec != top)
        return 0;
    *d = e;
    return k;
}

/* s without separators at either end (g_free; NULL if nothing is left). */
static char* trim_seps(const char* s, size_t n) {
    while (n && is_sep(*s)) {
        s++;
        n--;
    }
    while (n && is_sep(s[n - 1]))
        n--;
    return n ? g_strndup(s, n) : NULL;
}

/* Read a file name: its extension, then the first number in it, if that is a plausible date (with a time and a
 * serial number after it); everything else is the slug. */
static void smart_file(const char* name, NameParts* p) {
    const char* dot  = strrchr(name, '.');
    char*       stem = dot && dot != name && dot[1] ? g_strndup(name, (gsize)(dot - name)) : g_strdup(name);
    p->ext           = dot && dot != name && dot[1] ? g_strdup(dot + 1) : NULL;
    memset(&p->fdate, 0, sizeof p->fdate);
    const char* f = stem;
    while (*f && !g_ascii_isdigit(*f))
        f++;
    size_t k = 0;
    if (*f && (f == stem || !g_ascii_isalnum(f[-1])))
        k = date_at(f, &p->fdate);
    if (!k) {
        memset(&p->fdate, 0, sizeof p->fdate);
        p->slug = trim_seps(stem, strlen(stem));
        g_free(stem);
        return;
    }
    const char* after = f + k;
    after += time_at(after, &p->fdate);
    if (is_sep(after[0])) {
        size_t r = digit_run(after + 1);
        if (r && (!after[1 + r] || is_sep(after[1 + r]))) {
            p->serial = g_strndup(after + 1, r);
            after += 1 + r;
        }
    }
    char* pre  = trim_seps(stem, (size_t)(f - stem));
    char* post = trim_seps(after, strlen(after));
    p->slug    = pre && post ? g_strconcat(pre, "-", post, NULL) : g_strdup(pre ? pre : post);
    g_free(pre);
    g_free(post);
    g_free(stem);
}

/* Names some tools write, where the six digits after the date are a time, not a serial: YYYYMMDD-HHMMSS-screenshot
 * (Ubuntu's screenshots). Groups: the date, then the hours, minutes and seconds. */
static const char* const known_timed[] = {"^(\\d{8})-(\\d{2})(\\d{2})(\\d{2})-screenshot\\.[^.]+$", NULL};

/* For a file name in known_timed whose date is d (a full date), d gains the time in it. */
static void known_time(const char* file, NDate* d) {
    if (d->prec != 3)
        return;
    for (const char* const* k = known_timed; *k; k++) {
        GRegex*     re = g_regex_new(*k, G_REGEX_CASELESS, 0, NULL);
        GMatchInfo* mi = NULL;
        if (re && g_regex_match(re, file, 0, &mi)) {
            char* ds = g_match_info_fetch(mi, 1);
            NDate e  = *d;
            for (int i = 2; i <= 4; i++) {
                char* t    = g_match_info_fetch(mi, i);
                e.v[i + 2] = atoi(t);
                g_free(t);
            }
            if (num(ds, 4) == d->v[1] && num(ds + 4, 2) == d->v[2] && num(ds + 6, 2) == d->v[3] && settle(&e, 6) &&
                e.prec == 6)
                *d = e;
            g_free(ds);
        }
        g_match_info_free(mi);
        if (re)
            g_regex_unref(re);
    }
}

/* Read a file name alone: through the pattern's file side, else with the smart reader. */
static void file_parts(const Naming* n, const char* file, NameParts* p) {
    memset(p, 0, sizeof *p);
    if (!(match_side(n->filec, file, &p->fdate, p) && p->fdate.prec)) {
        naming_parts_clear(p);
        smart_file(file, p);
    }
    known_time(file, &p->fdate);
}

/* Read a folder path: every part must be a date, the undated word, or DATE-undated. 1 if so (d gets the deepest
 * date); "" (the library's top) is fine too. */
static int smart_dir(const char* dir, const char* undated, NDate* d) {
    memset(d, 0, sizeof *d);
    if (!*dir)
        return 1;
    char** parts = g_strsplit(dir, "/", -1);
    int    ok    = 1;
    for (char** q = parts; *q && ok; q++) {
        if (!strcmp(*q, undated))
            continue;
        NDate  e;
        size_t k = date_at(*q, &e);
        if (k && (!(*q)[k] || (is_sep((*q)[k]) && !strcmp(*q + k + 1, undated))))
            *d = e;
        else
            ok = 0;
    }
    g_strfreev(parts);
    return ok;
}

/* Read a path back: through the pattern when it fits; else (or for a name with no date where the smart reader
 * finds one) with the smart reader. */
int naming_match(const Naming* n, const char* rel, NameParts* p) {
    memset(p, 0, sizeof *p);
    if (!naming_on(n))
        return 0;
    const char* slash = strrchr(rel, '/');
    char*       dir   = slash ? g_strndup(rel, (gsize)(slash - rel)) : g_strdup("");
    const char* file  = slash ? slash + 1 : rel;
    int         ok    = match_side(n->dirc, dir, &p->ddate, NULL) || smart_dir(dir, n->undated, &p->ddate);
    if (ok && !(match_side(n->filec, file, &p->fdate, p) && p->fdate.prec)) {
        NameParts sm = {0};
        smart_file(file, &sm);
        if (sm.fdate.prec || !p->slug) { /* the smart reader found a date, or the pattern did not fit at all */
            g_free(p->serial);
            g_free(p->slug);
            g_free(p->ext);
            p->fdate  = sm.fdate;
            p->serial = sm.serial;
            p->slug   = sm.slug;
            p->ext    = sm.ext;
        }
        else
            naming_parts_clear(&sm);
    }
    if (ok)
        known_time(file, &p->fdate);
    g_free(dir);
    if (!ok)
        naming_parts_clear(p);
    return ok;
}

int naming_file_date(const Naming* n, const char* rel, NDate* d) {
    memset(d, 0, sizeof *d);
    if (!naming_on(n))
        return 0;
    const char* slash = strrchr(rel, '/');
    const char* file  = slash ? slash + 1 : rel;
    NameParts   p;
    file_parts(n, file, &p);
    *d = p.fdate;
    naming_parts_clear(&p);
    return d->prec > 0;
}

void naming_parts_clear(NameParts* p) {
    g_free(p->serial);
    g_free(p->slug);
    g_free(p->ext);
    memset(p, 0, sizeof *p);
}

/* The folder part of a relative path (g_free; "" for none) and its file name (pointer into rel). */
static char* dir_of(const char* rel, const char** file) {
    const char* s = strrchr(rel, '/');
    *file         = s ? s + 1 : rel;
    return s ? g_strndup(rel, (gsize)(s - rel)) : g_strdup("");
}

/* s in the slug case: 0 lower, 1 upper, 2 title (capital after the start and each - _ . or space), 3 as it is. */
static char* recase(const char* s, int mode) {
    if (!s)
        return NULL;
    if (mode == 0)
        return g_utf8_strdown(s, -1);
    if (mode == 1)
        return g_utf8_strup(s, -1);
    if (mode == 3)
        return g_strdup(s);
    GString* g     = g_string_new(NULL);
    int      start = 1;
    for (const char* q = s; *q; q = g_utf8_next_char(q)) {
        gunichar c = g_utf8_get_char(q);
        g_string_append_unichar(g, start ? g_unichar_toupper(c) : g_unichar_tolower(c));
        start = c == '-' || c == '_' || c == '.' || c == ' ';
    }
    return g_string_free(g, FALSE);
}

/* Join reasons: "a", "a and b", "a, b and c". */
static char* reasons(GPtrArray* r) {
    GString* g = g_string_new(NULL);
    for (guint i = 0; i < r->len; i++)
        g_string_append_printf(g, "%s%s", i == 0 ? "" : i + 1 == r->len ? " and " : ", ", (char*)r->pdata[i]);
    return g_string_free(g, FALSE);
}

/* Where should rel go? */
NameCheck naming_check(const Naming* n,
                       const char*   rel,
                       const char*   date,
                       int           explicit_date,
                       int           use_dir,
                       int           use_file,
                       const char*   new_ext,
                       char**        target,
                       char**        why) {
    if (target)
        *target = NULL;
    if (why)
        *why = NULL;
    if (!naming_on(n))
        return NC_OK;
    if (naming_left_alone(n, rel)) {
        if (why)
            *why = g_strdup("left alone ([naming] leave-alone)");
        return NC_LEFT;
    }
    NameParts p;
    int       ok = naming_match(n, rel, &p);
    if (!ok && use_dir) { /* not in a date folder, but its file name has a date: it moves to where that belongs */
        const char* slash = strrchr(rel, '/');
        file_parts(n, slash ? slash + 1 : rel, &p);
        ok = p.fdate.prec > 0;
        if (!ok)
            naming_parts_clear(&p);
    }
    if (!ok) {
        if (why)
            *why = g_strdup("does not fit the naming pattern");
        return NC_UNKNOWN;
    }
    NDate        own;
    const NDate* pd  = p.fdate.prec ? &p.fdate : &p.ddate; /* the path's own date */
    NDate        use = *pd;
    NameCheck    st  = NC_FIX;
    ndate_parse(date, &own);
    if (own.prec) {
        use = own;
        if (!explicit_date && pd->prec) {
            if (!ndate_agree(&own, pd))
                st = NC_CONFLICT;
            else if (pd->prec > own.prec)
                use = *pd; /* the path knows more, and agrees */
        }
    }
    char*       ext  = new_ext ? g_strdup(new_ext) : canon_ext(p.ext, n->ext_style);
    char*       slug = recase(p.slug, n->slug_case);
    char*       full = naming_render(n, &use, p.serial, slug, ext);
    const char* tf;
    const char* rf;
    char*       td  = dir_of(full, &tf);
    char*       rd  = dir_of(rel, &rf);
    char*       nd  = use_dir ? td : rd;
    const char* nf  = use_file || new_ext ? tf : rf;
    char*       out = *nd ? g_strconcat(nd, "/", nf, NULL) : g_strdup(nf);
    int         dch = strcmp(nd, rd) != 0;
    int         fch = strcmp(nf, rf) != 0;
    if (!dch && !fch)
        st = NC_OK;
    if (why && st == NC_CONFLICT) {
        char* a = ndate_text(pd);
        char* b = ndate_text(&own);
        *why    = g_strdup_printf("the date in its path (%s) is not the photo's date (%s)", a, b);
        g_free(a);
        g_free(b);
    }
    else if (why && st == NC_FIX) {
        GPtrArray*  r    = g_ptr_array_new();
        const char* rdot = strrchr(rf, '.');
        const char* ndot = strrchr(nf, '.');
        size_t      rl   = rdot ? (size_t)(rdot - rf) : strlen(rf);
        size_t      nl   = ndot ? (size_t)(ndot - nf) : strlen(nf);
        if (fch) {
            if (rl != nl || strncmp(rf, nf, rl))
                g_ptr_array_add(r, rl == nl && !g_ascii_strncasecmp(rf, nf, rl) ? "case" : "file name");
            if (g_strcmp0(rdot, ndot))
                g_ptr_array_add(r, new_ext ? "format" : "extension");
        }
        if (dch)
            g_ptr_array_add(r, "folder");
        *why = reasons(r);
        g_ptr_array_free(r, TRUE);
    }
    if (target && st != NC_OK)
        *target = out;
    else
        g_free(out);
    g_free(full);
    g_free(td);
    g_free(rd);
    g_free(ext);
    g_free(slug);
    naming_parts_clear(&p);
    return st;
}
