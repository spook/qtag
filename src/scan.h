/* scan.h: list of photo and video files, naturally sorted. */
#ifndef QTAG_SCAN_H
#define QTAG_SCAN_H

#include <stddef.h>

typedef struct {
    char** paths;
    size_t n;
} PhotoList;

/* Fill pl with every photo and video (media_kind) in root (a directory), and in its subdirectories if recurse; sorted.
 * Returns count. */
size_t photolist_scan(PhotoList* pl, const char* root, int recurse);

/* Index of path in pl, or -1. */
long photolist_find(const PhotoList* pl, const char* path);

void photolist_free(PhotoList* pl);

#endif
