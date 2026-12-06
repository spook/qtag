/* cache.h: small decoded-image cache with background prefetch. */
#ifndef QTAG_CACHE_H
#define QTAG_CACHE_H

#include "jpeg.h"
#include "scan.h"

typedef struct Cache Cache;

Cache* cache_new(const PhotoList* pl);

/* Ref'd pixbuf for idx decoded for exactly this box, or NULL on a miss. */
GdkPixbuf* cache_get(Cache* c, long idx, int bw, int bh, int* fw, int* fh);

/* Queue a background decode of idx for this box (no-op if cached or queued). */
void cache_prefetch(Cache* c, long idx, int bw, int bh);

/* Drop entries farther than radius from center; also cancels far-away queued work. */
void cache_trim(Cache* c, long center, long radius);

/* Forget everything: for when the photo list changed under it. */
void cache_clear(Cache* c);

#endif
