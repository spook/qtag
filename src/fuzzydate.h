/* fuzzydate.h: approximate dates, decades and date ranges, as stored in the Date field.
 *
 * Stored forms (what the Date field and the XMP hold):
 *   1950  1950-06  1950-06-05      exact to the year, month or day (not handled here)
 *   ~1950  ~1950-06                approximately that year or month
 *   195X                           the 1950s       195E early 1950s   195M mid 1950s   195L late 1950s
 *   1950-1960  1950-06-1951-03     a range: from the first date to the second, each to any precision
 *   ~1950-1960                     an approximate range
 * Photo files and folders are named from the earliest date only (fuzzy_start), so they never contain ~ or /.
 */
#ifndef QTAG_FUZZYDATE_H
#define QTAG_FUZZYDATE_H

#include <stddef.h>

typedef enum {
    FZ_NONE = 0, /* not a fuzzy date (exact, or not a date) */
    FZ_APPROX,   /* ~ before one exact date */
    FZ_DECADE,   /* 195X 195E 195M 195L */
    FZ_RANGE     /* first date, dash, second date (approx may be set too) */
} FzKind;

typedef struct {
    FzKind kind;
    int    approx;    /* the ~ is there */
    char   start[24]; /* earliest exact date, YYYY[-MM[-DD]]; for a decade, its first year */
    char   end[24];   /* the range's last date, "" otherwise */
    int    decade;    /* decade: first year, 1950 */
    char   part;      /* decade: 'X' whole, 'E' early, 'M' mid, 'L' late */
} Fuzzy;

/* Take a stored date apart; the kind, or FZ_NONE when it is not one of the fuzzy forms. */
FzKind fuzzy_parse(const char* stored, Fuzzy* f);

/* A typed date (any accepted spelling: "about 1950", "c1950", "1950's", "late 50s", "1950 to 1960", "BET 1950 AND
 * 1960"...) as the stored form; NULL if it is not a fuzzy date (it may still be an exact one). g_free the result. */
char* fuzzy_normalize(const char* typed);

/* The earliest exact date of a stored date: for a fuzzy date written into buf (n bytes) and returned; any other date
 * is returned as it is. This is what file and folder names, and the path check, use. */
const char* fuzzy_start(const char* stored, char* buf, size_t n);

/* How to say it: "c. 1950", "1950s", "late 1950s", "1950–1960". A date that is not fuzzy comes back as it is. g_free. */
char* fuzzy_label(const char* stored);

#endif
