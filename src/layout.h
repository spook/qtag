/* layout.h: where each photo sits in the thumbnail grid, in file order or grouped by date. */
#ifndef QTAG_LAYOUT_H
#define QTAG_LAYOUT_H

/* Photos are shown in display positions 0..n-1; ord/pos convert to and from photo indexes. */
typedef struct {
    long long day;   /* YYYYMMDD of the section, 0 = undated */
    long      first; /* first display position */
    long      count;
    long      y; /* top of its divider line */
} LaySection;

typedef struct {
    long        n;     /* photos shown */
    long        total; /* photos in the list */
    long*       ord;   /* display position -> photo index */
    long*       pos;   /* photo index -> display position, -1 when not shown */
    int*        col;   /* display position -> column */
    long*       row;   /* display position -> row number */
    long        nrows;
    long *      rstart, *rcount, *ry; /* per row: first position, photos in it, top y (px) */
    long        nsec;                 /* 0 in file order: no divider lines */
    LaySection* sec;
    long        height; /* total height in px */
} Layout;

/*
 * Lay out the photos (all `total` of them, or only the n photo indexes in subset, ascending) in `cols` columns of rows
 * `ch` px tall. dkey (by photo index, may be NULL) holds each photo's date as YYYYMMDDHHMMSS (0 = unknown, parts may be
 * zero): with it the photos are sorted by date (ties keep file order), each day starts a new row under a `divh` px
 * divider, and unknown dates go last. Without it the photos stay in file order and there are no dividers.
 */
void layout_build(Layout* L, long total, const long* subset, long n, int cols, int ch, int divh, const long long* dkey);

void layout_free(Layout* L);

/* Row containing y (px), or -1 when y is above the first row, on a divider or below the last row. */
long layout_row_at(const Layout* L, int ch, double y);

/* Display positions of the rows touching y0..y1; *lo > *hi when none. */
void layout_visible(const Layout* L, int ch, double y0, double y1, long* lo, long* hi);

/* Position `rows` rows down (up if negative), same column if the row is long enough; clamped at the ends.
 * p < 0 (not shown) gives the first position, or p when nothing is shown. */
long layout_vmove(const Layout* L, long p, long rows);

/* Parse a date such as "2026-10-05 13:04:05", "2026-10-05" or "1985" into a dkey value; 0 when it is not a date. */
long long layout_date_key(const char* s);

#endif
