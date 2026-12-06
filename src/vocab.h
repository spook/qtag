/* vocab.h: in-memory tag vocabulary, case-insensitive, with usage counts (thread safe). */
#ifndef QTAG_VOCAB_H
#define QTAG_VOCAB_H

#include <glib.h>

/* Count one more / one fewer use. Matching ignores case; the first spelling seen is kept. */
void vocab_add(const char* tag);
void vocab_remove(const char* tag);

/* Make sure tag is known (count unchanged). */
void vocab_touch(const char* tag);

/* The stored spelling of tag (g_malloc'd), or NULL if unknown. */
char* vocab_canon(const char* tag);

/* Use count of tag, 0 if unknown. */
int vocab_count(const char* tag);

/* Rename/merge old into newname everywhere: counts move, and later vocab_add(old) lands on newname. */
void vocab_rename(const char* oldname, const char* newname);

/* Number of distinct tags used by at least one photo (counted so far, while a scan runs). */
int vocab_used(void);

/* Forget tags whose count is 0 (call after a complete scan). */
void vocab_prune_zero(void);

/* Spellings by count desc then alphabetical (g_malloc'd strings); max < 0 means all. */
GPtrArray* vocab_sorted(int max);

/* Forget everything (tests). */
void vocab_reset(void);

#endif
