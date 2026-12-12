/* import.h: bringing photos from outside a library into it, filed where the [naming] pattern says. */
#ifndef QTAG_IMPORT_H
#define QTAG_IMPORT_H

#include <glib.h>
#include <stdio.h>

#include "naming.h"
#include "scan.h"

/* Every photo and video among paths (files, or folders searched below): appended to out (sorted, no duplicates). */
void import_collect(const GPtrArray* paths, PhotoList* out);

/*
 * Where does the photo at src go in the library at root? Its own date (Date field, else EXIF, or its sidecar), else
 * the date in its file name, else undated; its name becomes the pattern's slug and serial. With the pattern off,
 * the photo keeps its name and goes in root. claimed (may be NULL) holds the names already planned; the one
 * returned is added. A name in use gets -2, -3 ... after the slug, unless the file there is identical: then *dup is
 * 1 and the name of the identical file is returned. Absolute path (g_free).
 */
char* import_target(const Naming* n, const char* root, const char* src, GHashTable* claimed, int* dup);

/* Copy (move: move) src to to, and its sidecar beside it; folders are made as needed; never overwrites. 0 ok, -1
 * error (err says why; nothing is left half done). */
int import_file(const char* src, const char* to, int move, char* err, size_t errlen);

/* A move of a photo that is already in the library (identical, at dup_to): the original and its sidecar are
 * removed, unless they are that very file. 1 if removed. */
int import_discard(const char* src, const char* dup_to);

/* qtag --import: bring the photos among srcs (files or folders) into the library at root, one line each to out
 * ("src -> relative path", "src: already there" or "src: FAILED: why"), then a summary. Returns the number that
 * failed. */
long import_run(const GPtrArray* srcs, const char* root, const Naming* n, int move, FILE* out);

#endif
