/* kind.h: which kinds of file qtag knows, by name, and where each keeps its tags. Needs no picture library. */
#ifndef QTAG_KIND_H
#define QTAG_KIND_H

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

#endif
