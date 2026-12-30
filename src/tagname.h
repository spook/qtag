/* tagname.h: tag validation, auto-fixing and case-insensitive comparison. */
#ifndef QTAG_TAGNAME_H
#define QTAG_TAGNAME_H

#include <glib.h>

/*
 * Clean up a typed tag: invalid UTF-8 repaired, control chars and runs of whitespace
 * become one space, leading/trailing space and junk ( / \ | , ; : # ) removed, max 100
 * characters. Returns a g_malloc'd string, or NULL if nothing usable is left.
 * Commas separate tags, so a tag never contains one. A slash makes a hierarchy
 * ("Critters/Dogs/Rex"): spaces around slashes and empty parts are removed.
 */
char* tag_normalize(const char* raw);

/* Case-folded copy, the key for case-insensitive matching (g_free it). */
char* tag_fold(const char* s);

/* Same tag ignoring case? */
int tag_same(const char* a, const char* b);

/* If t lies under parent in the hierarchy (parent + "/" + more, ignoring case): the "/more"
 * part (a pointer into t). Otherwise NULL. A tag is not under itself. */
const char* tag_under(const char* t, const char* parent);

/* Is the tag Hide, or anything under it: why a photo is out of sight (Hide/PoorQuality), ignoring case? */
int tag_hide_reason(const char* t);

/* Does the tag hide a photo: a reason to hide, or the older Hidden or anything under it (Hidden/People)? View/... does
 * not: it says who else may see a photo, for programs with more than one user. */
int tag_hides(const char* t);

/* Tidy a typed date to YYYY[-MM[-DD[THH:MM[:SS]]]] ("/", ":" and "." also accepted as
 * separators); NULL if it is not a plausible date. g_free the result. */
char* date_normalize(const char* raw);

/* The same for an exact date only: no ~, decade or range. */
char* date_normalize_exact(const char* raw);

/*
 * Set part of a date. typed is YYYY[-MM[-DD[ HH:MM[:SS]]]] with 00 allowed for the month or the day; current is the
 * photo's date (may be NULL or ""). A part that is typed replaces that part; a part that is left out stays as it
 * is: "2007" keeps month and day, "2007-06" keeps the day, "2007-06-15" replaces all. 00 forces the part to unknown:
 * "2007-00-00" gives "2007", "2007-06-00" gives "2007-06". The time stays when the day does, unless a time is typed.
 * NULL when typed is not a date, or the kept day does not exist in the new month (31 kept into June). g_free it.
 */
char* date_merge(const char* typed, const char* current);

/* Split tags that contain commas into separate tags, in place (dedupes). 1 if changed. */
int tags_split_commas(GPtrArray* tags);

#endif
