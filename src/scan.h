/* scan.h: recursive list of JPEG files, naturally sorted. */
#ifndef QTAG_SCAN_H
#define QTAG_SCAN_H

#include <stddef.h>

typedef struct {
    char **paths;
    size_t n;
} PhotoList;

/* Fill pl with every .jpg/.jpeg under root (a directory), sorted. Returns count. */
size_t photolist_scan(PhotoList *pl, const char *root);

/* Index of path in pl, or -1. */
long photolist_find(const PhotoList *pl, const char *path);

void photolist_free(PhotoList *pl);

#endif
