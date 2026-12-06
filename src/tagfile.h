/* tagfile.h: the plain-text tag cache (one tag per line). */
#include <stddef.h>
#ifndef QTAG_TAGFILE_H
#define QTAG_TAGFILE_H

/* Read path (any order, any case, junk tolerated) into the vocabulary. Returns tags read, -1 if unreadable. */
int tagfile_load(const char* path);

/* Write the vocabulary, one per line, sorted. Skips the write if the file is already identical.
 * Returns 0 ok, -1 error (err filled). */
int tagfile_save(const char* path, char* err, size_t errlen);

#endif
