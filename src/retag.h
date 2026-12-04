/* retag.h: rename a tag inside one photo. */
#ifndef QTAG_RETAG_H
#define QTAG_RETAG_H

#include <stddef.h>

/*
 * If the photo has a tag equal (ignoring case) to oldname, or any tag beneath it in the
 * hierarchy (oldname/...), replace it with newname (keeping the part below), dropping
 * duplicates, and rewrite the file. Returns 1 changed, 0 nothing to do,
 * -1 error (err filled).
 */
int retag_file(const char *path, const char *oldname, const char *newname, char *err, size_t errlen);

/* Add the tags in adds and remove those in removes. 1 changed, 0 nothing to do, -1 error. */
int retag_apply(const char *path,
                char      **adds,
                int         na,
                char      **removes,
                int         nr,
                unsigned   *add_mask,
                unsigned   *rem_mask,
                char       *err,
                size_t      errlen);

/* Split comma-containing tags in one file into separate tags. 1 changed, 0 none, -1 error. */
int retag_split_file(const char *path, char *err, size_t errlen);

#endif
