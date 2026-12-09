/* naming.c: the file naming pattern. One pattern both writes names (render) and reads them back (match): every way
 * a name can come out (each date precision, with or without a serial, slug or extension) is rendered once as a
 * regular expression, so reading is the exact inverse of writing. */
#include "naming.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
            return x >= 1 && x <= 9999;
        case 2:
            return x >= 1 && x <= 12;
        case 3:
            return x >= 1 && x <= mdays(d->v[1], d->v[2]);
        case 4:
            return x >= 0 && x <= 23;
        case 5:
            return x >= 0 && x <= 59;
        default:
            return x >= 0 && x <= 60;
    }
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
    Naming* n  = g_new0(Naming, 1);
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

/* The [naming] section of a file. */
Naming* naming_load(const char* file, char* err, size_t errlen) {
    char*     pattern = g_strdup(NAMING_DEFAULT_PATTERN);
    char*     undated = g_strdup(NAMING_DEFAULT_UNDATED);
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
                    else {
                        bad = g_strdup_printf("[naming]: unknown key \"%s\" (known: pattern, undated-string)", keys[k]);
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
    }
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
    while (d->prec < 6 && (d->have & (1u << (d->prec + 1))))
        d->prec++;
    for (int L = 1; L <= d->prec; L++)
        if (!level_ok(d, L))
            return 0;
    return 1;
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

/* Read a path back. */
int naming_match(const Naming* n, const char* rel, NameParts* p) {
    memset(p, 0, sizeof *p);
    if (!naming_on(n))
        return 0;
    const char* slash = strrchr(rel, '/');
    char*       dir   = slash ? g_strndup(rel, (gsize)(slash - rel)) : g_strdup("");
    const char* file  = slash ? slash + 1 : rel;
    int         ok    = match_side(n->dirc, dir, &p->ddate, NULL) && match_side(n->filec, file, &p->fdate, p);
    g_free(dir);
    if (!ok)
        naming_parts_clear(p);
    return ok;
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

/* Where should rel go? */
NameCheck naming_check(const Naming* n,
                       const char*   rel,
                       const char*   date,
                       int           explicit_date,
                       int           use_dir,
                       int           use_file,
                       char**        target,
                       char**        why) {
    if (target)
        *target = NULL;
    if (why)
        *why = NULL;
    if (!naming_on(n))
        return NC_OK;
    NameParts p;
    if (!naming_match(n, rel, &p)) {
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
    char*       full = naming_render(n, &use, p.serial, p.slug, p.ext);
    const char* tf;
    const char* rf;
    char*       td  = dir_of(full, &tf);
    char*       rd  = dir_of(rel, &rf);
    char*       nd  = use_dir ? td : rd;
    const char* nf  = use_file ? tf : rf;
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
    else if (why && st == NC_FIX)
        *why = g_strdup(dch && fch ? "file name and folder" : dch ? "folder" : "file name");
    if (target && st != NC_OK)
        *target = out;
    else
        g_free(out);
    g_free(full);
    g_free(td);
    g_free(rd);
    naming_parts_clear(&p);
    return st;
}
