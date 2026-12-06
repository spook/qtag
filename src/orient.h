/* orient.h: lossless 90-degree rotation of a JPEG file (pixels really change), via jpegtran. */
#ifndef QTAG_ORIENT_H
#define QTAG_ORIENT_H

#include <stddef.h>

/* EXIF orientation (1..8) of the file, 1 when absent or unreadable. */
int orient_read(const char* path);

/*
 * Rotate the picture as shown by 90 degrees: dir +1 clockwise (right), -1 counter-clockwise (left).
 * The pixel data is rewritten losslessly (an existing EXIF orientation is applied to the pixels too and
 * reset to 1); all metadata is kept. Edge blocks that do not fill a whole 8x8 / 16x16 block are trimmed
 * (a few pixels). Atomic; keeps mode and mtime. 0 ok, -1 error (err says why).
 */
int orient_rotate(const char* path, int dir, char* err, size_t errlen);

#endif
