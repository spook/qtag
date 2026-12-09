/* reindex.h: qtag --reindex: bring the photo index file up to date without a window. */
#ifndef QTAG_REINDEX_H
#define QTAG_REINDEX_H

#include <stdio.h>

#include "scan.h"

/*
 * Write the index file cache_file for the photos in pl (the library at root). Photos whose line still matches the
 * file (same size and change time) are kept as they are; the others are read. With all, every photo is read and
 * nothing is trusted. When whole is 0 (a session over part of the library) the lines of the other photos that still
 * exist are kept. A summary goes to out. 0 ok, 1 when the file could not be written.
 */
int reindex_run(const PhotoList* pl, const char* root, const char* cache_file, int all, int whole, FILE* out);

#endif
