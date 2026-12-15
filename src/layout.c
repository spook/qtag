/* layout.c: thumbnail grid layout, in file order or grouped by date. */
#define _GNU_SOURCE
#include "layout.h"

#include "fuzzydate.h"

#include <stdlib.h>
#include <string.h>

/* qsort_r comparator: unknown dates last, then by date, then by photo index. */
static int by_date(const void* a, const void* b, void* d) {
    const long long* k  = ((void**)d)[0];
    int              dn = *(int*)((void**)d)[1];
    long             x  = *(const long*)a;
    long             y  = *(const long*)b;
    long long        kx = k[x];
    long long        ky = k[y];
    if ((kx == 0) != (ky == 0))
        return kx == 0 ? 1 : -1;
    if (kx != ky)
        return (kx < ky ? -1 : 1) * (dn ? -1 : 1);
    return x < y ? -1 : x > y;
}

/* Build the layout. */
void layout_build(Layout*          L,
                  long             total,
                  const long*      subset,
                  long             n,
                  int              cols,
                  int              ch,
                  int              divh,
                  const long long* dkey,
                  int              desc) {
    memset(L, 0, sizeof *L);
    if (cols < 1)
        cols = 1;
    if (!subset)
        n = total;
    L->n      = n;
    L->total  = total;
    L->ord    = malloc((n + 1) * sizeof(long));
    L->pos    = malloc((total + 1) * sizeof(long));
    L->col    = malloc((n + 1) * sizeof(int));
    L->row    = malloc((n + 1) * sizeof(long));
    L->rstart = malloc((n + 1) * sizeof(long));
    L->rcount = malloc((n + 1) * sizeof(long));
    L->ry     = malloc((n + 1) * sizeof(long));
    for (long i = 0; i < n; i++)
        L->ord[i] = subset ? subset[i] : i;
    for (long i = 0; i < total; i++)
        L->pos[i] = -1;
    if (dkey) {
        void* ctx[2] = {(void*)dkey, &desc};
        qsort_r(L->ord, n, sizeof(long), by_date, ctx);
    }
    for (long p = 0; p < n; p++)
        L->pos[L->ord[p]] = p;

    L->sec = dkey ? malloc((n + 1) * sizeof(LaySection)) : NULL;
    long y = 0;
    long p = 0;
    while (p < n) {
        long end = n; /* end of this block of photos, exclusive */
        if (dkey) {
            long long day = dkey[L->ord[p]] / 1000000;
            end           = p + 1;
            while (end < n && dkey[L->ord[end]] / 1000000 == day)
                end++;
            LaySection* s = &L->sec[L->nsec++];
            s->day        = day;
            s->first      = p;
            s->count      = end - p;
            s->y          = y;
            y += divh;
        }
        for (long q = p; q < end; q += cols) {
            long c              = end - q < cols ? end - q : cols;
            L->rstart[L->nrows] = q;
            L->rcount[L->nrows] = c;
            L->ry[L->nrows]     = y;
            for (long k = 0; k < c; k++) {
                L->row[q + k] = L->nrows;
                L->col[q + k] = (int)k;
            }
            L->nrows++;
            y += ch;
        }
        p = end;
    }
    L->height = y;
}

/* Release the arrays. */
void layout_free(Layout* L) {
    free(L->ord);
    free(L->pos);
    free(L->col);
    free(L->row);
    free(L->rstart);
    free(L->rcount);
    free(L->ry);
    free(L->sec);
    memset(L, 0, sizeof *L);
}

/* First row whose bottom is below y. */
static long first_row_below(const Layout* L, int ch, double y) {
    long lo = 0;
    long hi = L->nrows;
    while (lo < hi) {
        long mid = (lo + hi) / 2;
        if (L->ry[mid] + ch > y)
            hi = mid;
        else
            lo = mid + 1;
    }
    return lo;
}

/* Row at y, or -1. */
long layout_row_at(const Layout* L, int ch, double y) {
    if (y < 0)
        return -1;
    long r = first_row_below(L, ch, y);
    return r < L->nrows && L->ry[r] <= y ? r : -1;
}

/* Positions of the rows touching y0..y1. */
void layout_visible(const Layout* L, int ch, double y0, double y1, long* lo, long* hi) {
    long r0 = first_row_below(L, ch, y0);
    long r1 = r0;
    while (r1 < L->nrows && L->ry[r1] <= y1)
        r1++;
    r1--;
    if (r0 > r1 || r0 >= L->nrows) {
        *lo = 0;
        *hi = -1;
        return;
    }
    *lo = L->rstart[r0];
    *hi = L->rstart[r1] + L->rcount[r1] - 1;
}

/* Move p by whole rows, keeping the column where possible. */
long layout_vmove(const Layout* L, long p, long rows) {
    if (L->n == 0)
        return p;
    if (p < 0)
        return L->n ? 0 : p;
    long r = L->row[p] + rows;
    if (r < 0)
        r = 0;
    if (r >= L->nrows)
        r = L->nrows - 1;
    long c = L->col[p] < L->rcount[r] ? L->col[p] : L->rcount[r] - 1;
    return L->rstart[r] + c;
}

/* Up to n digits at *p, or -1 if the first is not a digit. */
static long digits(const char** p, int n) {
    long v = -1;
    for (int i = 0; i < n && **p >= '0' && **p <= '9'; i++, (*p)++)
        v = (v < 0 ? 0 : v * 10) + (**p - '0');
    return v;
}

/* "YYYY[-MM[-DD[ HH[:MM[:SS]]]]]" (also T, / or : as separators) -> YYYYMMDDHHMMSS; missing parts are 0. */
long long layout_date_key(const char* s) {
    if (!s)
        return 0;
    Fuzzy fz;
    if (fuzzy_parse(s, &fz)) {
        if (fz.kind == FZ_DECADE) { /* its own group, in the year it starts: day field 1 whole, 2 early, 3 mid, 4 late */
            int       d  = fz.part == 'X' ? 1 : fz.part == 'E' ? 2 : fz.part == 'M' ? 3 : 4;
            int       y  = fz.decade + (fz.part == 'M' ? 3 : fz.part == 'L' ? 7 : 0);
            return (long long)y * 10000000000LL + d * 1000000LL;
        }
        long long k = layout_date_key(fz.start);
        if (fz.kind == FZ_APPROX && k && !(k / 100000000 % 100))
            k += 5 * 1000000LL; /* a year known only roughly: its own group, "c. 1950" */
        return k;
    }
    while (*s == ' ')
        s++;
    long y = digits(&s, 4);
    if (y < 1000)
        return 0;
    long              f[5]   = {0, 0, 0, 0, 0}; /* month day hour minute second */
    static const char sep[5] = {'-', '-', ' ', ':', ':'};
    for (int i = 0; i < 5; i++) {
        if (i == 2 && *s == 'T')
            s++;
        else if (*s == sep[i] || (i < 2 && *s == '/') || (i < 2 && *s == ':'))
            s++;
        else
            break;
        long v = digits(&s, 2);
        if (v < 0)
            break;
        f[i] = v;
    }
    if (f[0] > 12 || f[1] > 31 || f[2] > 23 || f[3] > 59 || f[4] > 59)
        return 0;
    return (long long)y * 10000000000LL + f[0] * 100000000LL + f[1] * 1000000LL + f[2] * 10000LL + f[3] * 100LL + f[4];
}
