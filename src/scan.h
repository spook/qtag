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

/* Append the photos and videos in dir (and below it if recurse) to pl, unsorted; photolist_sort afterwards. */
size_t photolist_add_dir(PhotoList* pl, const char* dir, int recurse);

/* Append one file (a copy of path) to pl, unsorted. */
void photolist_add(PhotoList* pl, const char* path);

/* Sort pl naturally and drop duplicates. */
void photolist_sort(PhotoList* pl);

/* Index of path in pl, or -1. */
long photolist_find(const PhotoList* pl, const char* path);

void photolist_free(PhotoList* pl);

#endif
