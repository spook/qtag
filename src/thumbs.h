/* thumbs.h: background thumbnail loader and cache for the grid view. */
#ifndef QTAG_THUMBS_H
#define QTAG_THUMBS_H

#include <gdk-pixbuf/gdk-pixbuf.h>

#include "scan.h"

typedef struct Thumbs Thumbs;

/* ready(ud) runs on the main loop whenever new thumbnails have arrived. */
Thumbs *thumbs_new(PhotoList *pl, void (*ready)(gpointer), gpointer ud);

/*
 * Cached thumbnail of photo idx, decoded for at least `size` px if possible; may be smaller
 * (scale it) while a better one loads, or NULL while loading. Main thread only; the pixbuf
 * stays valid until the main loop next runs.
 */
GdkPixbuf *thumbs_get(Thumbs *t, long idx, int size);

/* Photos in lo..hi are the ones on screen: loads for others are dropped, nearest first. */
void thumbs_window(Thumbs *t, long lo, long hi);

/* Forget everything: for when the photo list changed under it. */
void thumbs_reset(Thumbs *t);

#endif
