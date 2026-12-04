/* tagname.h: tag validation, auto-fixing and case-insensitive comparison. */
#ifndef QTAG_TAGNAME_H
#define QTAG_TAGNAME_H

#include <glib.h>

/*
 * Clean up a typed tag: invalid UTF-8 repaired, control chars and runs of whitespace
 * become one space, leading/trailing space and junk ( / \ | , ; : # ) removed, max 100
 * characters. Returns a g_malloc'd string, or NULL if nothing usable is left.
 * Commas separate tags, so a tag never contains one. A slash makes a hierarchy
 * ("Critters/Dogs/Tyler"): spaces around slashes and empty parts are removed.
 */
char *tag_normalize(const char *raw);

/* Case-folded copy, the key for case-insensitive matching (g_free it). */
char *tag_fold(const char *s);

/* Same tag ignoring case? */
int tag_same(const char *a, const char *b);


/* If t lies under parent in the hierarchy (parent + "/" + more, ignoring case): the "/more"
 * part (a pointer into t). Otherwise NULL. A tag is not under itself. */
const char *tag_under(const char *t, const char *parent);

/* Tidy a typed date to YYYY[-MM[-DD[THH:MM[:SS]]]] ("/", ":" and "." also accepted as
 * separators); NULL if it is not a plausible date. g_free the result. */
char *date_normalize(const char *raw);

/* Split tags that contain commas into separate tags, in place (dedupes). 1 if changed. */
int tags_split_commas(GPtrArray *tags);

#endif
