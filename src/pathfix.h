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

/* Is the image at path an animation (a GIF or WebP with more than one frame)? */
int pathfix_animated(const char* path);

/* The same to a JPEG, leaving the original and its sidecar where they are: for importing. 0 ok, -1 error. */
int pathfix_convert_copy(const char* from, const char* to, int quality, char* err, size_t errlen);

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
    PF_DATE,     /* where it belongs, but it has no date of its own: the one its path says goes in its Date field */
    PF_N
} PfKind;

/* The date rel's path says (file name, else folders; the more precise), in the Date field's form ("1979",
 * "2019-05-11", "2019-05-11T12:53:31"). g_free; NULL when the path has none or does not read. */
char* pathfix_path_date(const Naming* n, const char* rel);

/* Write date into the photo's Date field (photoshop:DateCreated), keeping its comment, tags and rating. 0 ok, -1
 * error (err says why). */
int pathfix_set_date(const char* path, const char* date, char* err, size_t errlen);

/*
 * Plan one photo: rel (relative to root) with its own date (NULL if none). convert: also convert stills in a
 * format that is not allowed. claimed (may be NULL) holds the new names already planned (this one's is added).
 * *target (g_free) is the new relative path, *why (g_free) the reason, when there is one. *setdate (may be NULL;
 * g_free) gets the date to write into the photo's Date field when it has none of its own and its path has one
 * (PF_DATE when that is all there is to do; with PF_FIX or PF_CONVERT it is written once the photo is moved).
 * type is what its contents are when already known (the index file's type), else NULL: the file is read for it.
 */
PfKind pathfix_plan(const Naming* n,
                    const char*   root,
                    const char*   rel,
                    const char*   date,
                    int           convert,
                    GHashTable*   claimed,
                    char**        target,
                    char**        why,
                    char**        setdate,
                    const char*   type);

/*
 * For a date conflict, the other way round: the date in rel's path is right and goes into the photo's Date field
 * (*date, g_free; as precise as the path: a time only when the name gives one). *target (g_free) is where the photo
 * then belongs, or NULL when it stays. 0 if the path has no date, or that name is in use (claimed, as in
 * pathfix_plan, may be NULL).
 */
int pathfix_name_date(const Naming* n,
                      const char*   root,
                      const char*   rel,
                      int           convert,
                      GHashTable*   claimed,
                      char**        target,
                      char**        date,
                      const char*   type);

/*
 * qtag --check-paths (fix 0) and --fix-paths (fix 1), with --convert (convert 1): one line per photo that is not
 * where the pattern says, to out, then a summary. Dates come from the index file cache_file when its line is
 * current (may be NULL), else from the photo. A photo with no date of its own gets the date its path says, in its
 * Date field. Fixing does only the plain cases (not date conflicts or taken names) and keeps the index file and the
 * remembered last photo up to date. Returns the number of photos still needing attention: to fix or convert (check),
 * failed (fix), date conflicts and taken names.
 */
long pathfix_run(const PhotoList* pl,
                 const char*      root,
                 const Naming*    n,
                 const char*      cache_file,
                 int              fix,
                 int              convert,
                 FILE*            out);

/* qtag --test-only=tags: each photo's tags, from the index file when its line is current (cache_file may be NULL),
 * else from the photo: "path: tag, tag [liked]" (no tags: "path:"; the rating: [liked], [disliked], or [N stars] for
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
