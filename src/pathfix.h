/* pathfix.h: renaming and moving photos to where the naming pattern says they belong; qtag --check-paths and
 * --fix-paths. */
#ifndef QTAG_PATHFIX_H
#define QTAG_PATHFIX_H

#include <stdio.h>

#include "naming.h"
#include "scan.h"

/*
 * Move the photo from (an absolute path) to to, with its XMP sidecar when it has one; folders are made as needed
 * and the ones from leaves empty are removed, up to (not including) root. Refuses when something is already at to.
 * 0 ok, -1 error (err says why; nothing is left half moved).
 */
int pathfix_move(const char* root, const char* from, const char* to, char* err, size_t errlen);

/* The photo's own date as the index keeps it: its Date field (photoshop:DateCreated) when valid, else the EXIF
 * date taken, from the file or its sidecar. g_free; NULL when it has none. */
char* pathfix_read_date(const char* path);

/*
 * qtag --check-paths (fix 0) and --fix-paths (fix 1): one line per photo that is not where the pattern says, to
 * out, then a summary. Dates come from the index file cache_file when its line is current (may be NULL), else from
 * the photo. Fixing moves only the plain cases (not date conflicts or taken names) and keeps the index file and
 * the remembered last photo up to date. Returns the number of photos still needing attention: to fix (check),
 * failed (fix), date conflicts and taken names.
 */
long pathfix_run(const PhotoList* pl, const char* root, const Naming* n, const char* cache_file, int fix, FILE* out);

#endif
