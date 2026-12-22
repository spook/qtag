/* import.h: bringing photos from outside a library into it, filed where the [naming] pattern says. */
#ifndef QTAG_IMPORT_H
#define QTAG_IMPORT_H

#include <glib.h>
#include <stdio.h>

#include "naming.h"
#include "policy.h"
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

/* Is the still at src converted to a JPEG on its way in: its format is in always-convert (HEIC, AVIF), or convert is
 * on and the format is not allowed? (The format is read from its contents when its name says nothing.) */
int import_converts(const Naming* n, int convert, const char* src);

/* Convert src to a JPEG, named like src, in a new private folder inside the library at root (or the system's temporary
 * folder when root is NULL); *tmpdir gets the folder: remove it with import_tmp_clear. Returns the JPEG's path
 * (g_free), or NULL (err says why). The original is untouched. */
char* import_convert(const Naming* n, const char* root, const char* src, char** tmpdir, char* err, size_t errlen);

/* Remove working folders left in the library at root by a run that was killed, over an hour old. */
void import_clear_stale(const char* root);

/* Remove a folder made by import_convert, and what is left in it. */
void import_tmp_clear(char* tmpdir);

/* The original of a converted photo, and its sidecar, are no longer needed (a move). */
void import_remove_original(const char* src);

/* What qtag --import does besides copying. */
typedef struct {
    int           move;       /* move the photos in (the originals are removed) instead of copying */
    int           dry_run;    /* say what would happen; change nothing */
    int           convert;    /* also convert every still whose format is not allowed (HEIC and AVIF always are) */
    int           dedupe;     /* a photo whose picture is already in the library is merged into that one (dedupe.h) */
    int           prefer_new; /* with dedupe: the imported copy wins a disagreement about the date or rating */
    const Policy* policy;     /* with dedupe: rewrites the tags merged in (may be NULL) */
    const char*   cache;      /* with dedupe: file that keeps the library's picture hashes (NULL: none) */
} ImportOpts;

/* qtag --import: bring the photos among srcs (files or folders) into the library at root, one line each to out
 * ("src -> relative path", "src: already there", "src: same picture as REL: what was merged" or "src: FAILED: why"),
 * then a summary. Returns the number that failed. */
long import_run(const GPtrArray* srcs, const char* root, const Naming* n, const ImportOpts* o, FILE* out);

#endif
