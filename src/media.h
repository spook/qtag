/* media.h: the kinds of file qtag shows (JPEG, other images, raw, video), their sidecars and their pictures. */
#ifndef QTAG_MEDIA_H
#define QTAG_MEDIA_H

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <sys/stat.h>

typedef enum {
    MEDIA_NONE = 0, /* not shown */
    MEDIA_JPEG,     /* tags inside the file */
    MEDIA_IMAGE,    /* PNG, TIFF, BMP, GIF, WebP: tags in a sidecar */
    MEDIA_RAW,      /* camera raw (CR2, NEF, DNG, ...): tags in a sidecar, picture from its embedded preview */
    MEDIA_VIDEO,    /* tags in a sidecar, picture from a frame */
} MediaKind;

/* Kind of a file, from its name. */
MediaKind media_kind(const char* path);

/* Does this file keep its tags in a sidecar (path + ".xmp", digiKam style) rather than inside it? */
int media_uses_sidecar(const char* path);

/* The sidecar path for path (g_free). */
char* media_sidecar(const char* path);

/*
 * Picture of path, upright, as jpeg_load does for JPEGs: scaled down to still cover box_w x box_h (0 for full
 * size); full_w/full_h (may be NULL) get the full size. A video gives a frame from about a second in.
 * NULL on any error. Any thread.
 */
GdkPixbuf* media_load(const char* path, int box_w, int box_h, int* full_w, int* full_h);

/* Change stamp for the index: the file's change time, plus its sidecar's when it uses one (g_free). */
char* media_stamp(const char* path, const struct stat* st);

/* Start GStreamer (main thread, once, before any video is loaded). FALSE if it cannot. */
int media_init(int* argc, char*** argv);

#endif
