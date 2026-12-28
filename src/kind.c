/* kind.c: which kinds of file qtag knows, and where each keeps its tags. */
#include "kind.h"

#include <glib.h>
#include <string.h>
#include <strings.h>

/* Extensions, lower case, by kind. */
static const char* const IMAGE_EXT[] =
    {"png", "tif", "tiff", "bmp", "gif", "webp", "heic", "heif", "hif", "avif", NULL};
static const char* const RAW_EXT[] = {"cr2", "nef", "nrw", "dng", "arw", "pef", "srw", "orf", "rw2", NULL};
static const char* const VIDEO_EXT[] =
    {"mp4", "m4v", "mov", "3gp", "3g2", "avi", "mpg", "mpeg", "mts", "m2ts", "mkv", "webm", "wmv", "flv", "ogv", NULL};

/* Is ext (no dot) in the list, ignoring case? */
static int in_list(const char* ext, const char* const* l) {
    for (; *l; l++)
        if (!strcasecmp(ext, *l))
            return 1;
    return 0;
}

/* Kind from the extension. */
MediaKind media_kind(const char* path) {
    const char* slash = strrchr(path, '/');
    const char* dot   = strrchr(path, '.');
    if (!dot || (slash && dot < slash) || !dot[1])
        return MEDIA_NONE;
    const char* ext = dot + 1;
    if (!strcasecmp(ext, "jpg") || !strcasecmp(ext, "jpeg"))
        return MEDIA_JPEG;
    if (in_list(ext, IMAGE_EXT))
        return MEDIA_IMAGE;
    if (in_list(ext, RAW_EXT))
        return MEDIA_RAW;
    if (in_list(ext, VIDEO_EXT))
        return MEDIA_VIDEO;
    return MEDIA_NONE;
}

/* Everything but a JPEG keeps its tags beside it. */
int media_uses_sidecar(const char* path) {
    MediaKind k = media_kind(path);
    return k != MEDIA_JPEG && k != MEDIA_NONE;
}

/* name.ext -> name.ext.xmp */
char* media_sidecar(const char* path) {
    return g_strconcat(path, ".xmp", NULL);
}
