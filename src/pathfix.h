/* pathfix.h: renaming and moving photos to where the naming pattern says they belong; qtag --check-paths and
 * --fix-paths. */
#ifndef QTAG_PATHFIX_H
#define QTAG_PATHFIX_H

#include <glib.h>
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

/* Convert the still at from to a JPEG at to (quality 1-100): every XMP field from its sidecar and any EXIF it has
 * go inside; transparency goes onto white; the time is kept; then the original and its sidecar go to the Trash.
 * 0 ok, -1 error (err says why; nothing is changed). */
int pathfix_convert(const char* root, const char* from, const char* to, int quality, char* err, size_t errlen);

/* What to do with one photo. */
typedef enum {
    PF_OK,       /* where it belongs */
    PF_FIX,      /* rename and/or move */
    PF_CONVERT,  /* convert to the preferred format (and name it as the pattern says) */
    PF_CONFLICT, /* the date in its path disagrees with its own date */
    PF_TAKEN,    /* its new name is in use */
    PF_UNKNOWN,  /* cannot be read */
    PF_LEFT,     /* leave-alone */
    PF_KEPT,     /* an animation, kept in its own format */
    PF_N
} PfKind;

/*
 * Plan one photo: rel (relative to root) with its own date (NULL if none). convert: also convert stills in a
 * format that is not allowed. claimed (may be NULL) holds the new names already planned (this one's is added).
 * *target (g_free) is the new relative path, *why (g_free) the reason, when there is one.
 */
PfKind pathfix_plan(const Naming* n,
                    const char*   root,
                    const char*   rel,
                    const char*   date,
                    int           convert,
                    GHashTable*   claimed,
                    char**        target,
                    char**        why);

/*
 * qtag --check-paths (fix 0) and --fix-paths (fix 1), with --convert (convert 1): one line per photo that is not
 * where the pattern says, to out, then a summary. Dates come from the index file cache_file when its line is
 * current (may be NULL), else from the photo. Fixing does only the plain cases (not date conflicts or taken names)
 * and keeps the index file and the remembered last photo up to date. Returns the number of photos still needing
 * attention: to fix or convert (check), failed (fix), date conflicts and taken names.
 */
long pathfix_run(const PhotoList* pl,
                 const char*      root,
                 const Naming*    n,
                 const char*      cache_file,
                 int              fix,
                 int              convert,
                 FILE*            out);

/* qtag --test-only=tags: each photo's tags, from the index file when its line is current (cache_file may be NULL),
 * else from the photo: "path: tag, tag [liked]" (no tags: "path:"; the heart: [liked], [disliked], or [N stars] for
 * other ratings). */
void pathfix_dump_tags(const PhotoList* pl, const char* root, const char* cache_file, FILE* out);

/* qtag --test-only=names: for each photo, how its path reads and what would happen to it, one line each. */
void pathfix_dump(const PhotoList* pl,
                  const char*      root,
                  const Naming*    n,
                  const char*      cache_file,
                  int              convert,
                  FILE*            out);

#endif
