/* jpeg.h: fast scaled JPEG decode (libjpeg-turbo DCT scaling) with EXIF rotation. */
#ifndef QTAG_JPEG_H
#define QTAG_JPEG_H

#include <gdk-pixbuf/gdk-pixbuf.h>

/*
 * Decode path to a pixbuf, already rotated upright. If box_w/box_h > 0 the decode is
 * scaled down by 1/2, 1/4 or 1/8 as long as the result still covers the box; if 0,
 * full size. full_w/full_h (may be NULL) get the upright full-resolution size.
 * Returns NULL on any error.
 */
GdkPixbuf* jpeg_load(const char* path, int box_w, int box_h, int* full_w, int* full_h);

/* The same for a JPEG in memory (a raw file's preview); orientation (1..8) is used when the JPEG has none. */
GdkPixbuf*
jpeg_load_mem(const unsigned char* buf, size_t len, int orientation, int box_w, int box_h, int* full_w, int* full_h);

/* The JPEG's size, upright (its EXIF orientation applied), from its header alone. 1 ok, 0 not a JPEG. */
int jpeg_size(const char* path, int* w, int* h);

#endif
