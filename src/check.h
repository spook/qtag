/* check.h: qtag --check: report tags that break the tagging policy or are untidy, without changing anything. */
#ifndef QTAG_CHECK_H
#define QTAG_CHECK_H

#include <stdio.h>

#include "policy.h"
#include "scan.h"

/*
 * Read every photo's tags (from the files themselves) and print one line per problem to out:
 *     relative/path.jpg: "Tag": what is wrong (and what it should be)
 * then tags spelled several ways across the library, then a summary line. policy may be NULL (only the checks
 * that need no policy run). Returns the number of problems found.
 */
long check_run(const PhotoList *pl, const char *root, const Policy *policy, FILE *out);

#endif
