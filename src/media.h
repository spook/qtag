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

/* The extension (no dot) the file's contents call for (jpg, png, mp4 ...), or NULL if they are not a known picture or
 * video: for dropped files whose name says nothing. */
const char* media_sniff_ext(const char* path);

/* The extension path's contents call for when its own is for another kind of file (a PNG named .jpg gives "png");
 * NULL when they agree, or either is not known. type is what the contents are, when known already (media_type);
 * NULL reads the file. Extensions for the same kind agree: jpg and jpeg, tif and the camera
 * raws built on TIFF, mp4 and m4v, mkv and webm. */
const char* media_ext_mismatch(const char* path, const char* type);

/* What path's contents are, as an extension (media_sniff_ext), or "-" when none qtag knows. */
const char* media_type(const char* path);

/* A video's frame size as shown (a phone's rotation applied), from its container's headers alone: MP4, MOV and
 * 3GP, MKV and WebM, AVI, MPEG, FLV and WMV. 1 ok, 0 not known. */
int media_video_size(const char* path, int* w, int* h);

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
