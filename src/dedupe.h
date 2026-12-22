/* dedupe.h: find a photo that is already in the library by what the picture is (tags and other metadata ignored), and
 * merge an imported copy's tags, comment, date and rating into it. */
#ifndef QTAG_DEDUPE_H
#define QTAG_DEDUPE_H

#include <glib.h>

#include "policy.h"

typedef struct Dedupe Dedupe;

/*
 * Start looking for duplicates in the library at root. cache is the file that remembers each library photo's picture
 * key and hash between runs (NULL: none kept). policy (may be NULL) rewrites the tags that are merged in. prefer_new:
 * when the two copies disagree on the date or the rating, the imported one wins (else the one already in the library).
 * The library is read lazily, on the first dedupe_find.
 */
Dedupe* dedupe_open(const char* root, const char* cache, const Policy* policy, int prefer_new);

/* Save the cache (if it changed) and free. */
void dedupe_free(Dedupe* d);

/* Say on stderr how reading the library goes, when it takes more than a moment (the command line). */
void dedupe_progress(Dedupe* d, int on);

/* A file in dir itself (not in folders below) with the same picture as src (g_free), or NULL. No cache. */
char* dedupe_same_in(const char* dir, const char* src);

/*
 * Is the picture of src already in the library? "The picture" is a JPEG's tables and scan data (its APPn and comment
 * segments, where tags, EXIF and XMP live, are ignored); for any other file, all its bytes (its tags are in a sidecar).
 * Returns the path of the library photo it matches (g_free), else NULL. *shown (may be NULL) gets that photo's path
 * relative to the library. A file that is the same file as src is never a match.
 */
char* dedupe_find(Dedupe* d, const char* src, char** shown);

/* A photo was brought into the library at path: later files can match it. */
void dedupe_add(Dedupe* d, const char* path);

/* A planned (dry run) import: later files can match it. src is where it would come from, shown the library path it
 * would have. */
void dedupe_add_planned(Dedupe* d, const char* src, const char* shown);

/*
 * Merge src's tags, comment, date and rating into into (a photo found by dedupe_find): the tags it lacks are added; the
 * comment gains src's text after " | " unless it already has it; a date or rating only one of them has is taken; when
 * both have one and they differ, the preferred copy's is kept. note (may be NULL) gets a one-line account. With dry,
 * nothing is written. 1 into was (or would be) changed, 0 nothing to merge, -1 error (err says why). The caller holds
 * the write lock.
 */
int dedupe_merge(Dedupe* d, const char* src, const char* into, int dry, GString* note, char* err, size_t errlen);

/* The key and the hash behind dedupe_find, exposed for tests: g_free. */
char* dedupe_key(const char* path);
char* dedupe_hash(const char* path);

#endif
