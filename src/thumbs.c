/* thumbs.c: background thumbnail loader and cache for the grid view. */
#define _GNU_SOURCE
#include "thumbs.h"

#include <stdlib.h>
#include <string.h>

#include "media.h"

#define MAX_BYTES (256u << 20)
#define MARGIN    40 /* photos beyond the window still worth loading */

static const int BUCKETS[] = {96, 160, 256, 384, 512, 768};

typedef struct {
    GdkPixbuf* pb; /* NULL: decode failed */
    int        bucket;
    guint64    stamp;
} Ent;

typedef struct {
    long       idx;
    GdkPixbuf* pb;
    int        bucket;
} Done;

struct Thumbs {
    PhotoList*   pl;
    GThreadPool* pool;
    GMutex       lock;
    GHashTable*  tbl;     /* idx -> Ent */
    GHashTable*  pending; /* idx -> bucket */
    GSList*      done;
    gboolean     idle_queued;
    /* on screen */
    gint lo;
    gint hi;
    /* read-ahead range: loads outside it are dropped */
    gint   plo;
    gint   phi;
    gint   gen;
    GMutex omap; /* guards ord/pos/on */
    /* display order (position <-> photo index); NULL = file order */
    long* ord;
    long* pos;
    /* entries in ord, pos */
    long    on;
    long    pn;
    guint64 stamp;
    gsize   bytes;
    void (*ready)(gpointer);
    gpointer ud;
};

/* Display position of photo idx. */
static long pos_of(Thumbs* t, long idx) {
    g_mutex_lock(&t->omap);
    long p = t->pos ? (idx < t->pn ? t->pos[idx] : -1) : idx;
    g_mutex_unlock(&t->omap);
    return p;
}

/* Photo shown at display position p. */
static long idx_at(Thumbs* t, long p) {
    g_mutex_lock(&t->omap);
    long i = t->ord ? (p < t->on ? t->ord[p] : -1) : p;
    g_mutex_unlock(&t->omap);
    return i;
}

/* Smallest decode bucket covering size. */
static int bucket_for(int size) {
    for (guint i = 0; i < G_N_ELEMENTS(BUCKETS); i++)
        if (BUCKETS[i] >= size)
            return BUCKETS[i];
    return BUCKETS[G_N_ELEMENTS(BUCKETS) - 1];
}

/* Free an entry. */
static void ent_free(gpointer p) {
    Ent* e = p;
    if (e->pb)
        g_object_unref(e->pb);
    g_free(e);
}

/* Oldest-first order. */
static int by_stamp(gconstpointer a, gconstpointer b) {
    guint64 x = (*(Ent* const*)a)->stamp;
    guint64 y = (*(Ent* const*)b)->stamp;
    return x < y ? -1 : x > y;
}

/* Drop the least recently used thumbnails until the cache is under three quarters of its cap. */
static void evict(Thumbs* t) {
    GPtrArray*     all = g_ptr_array_new();
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    g_hash_table_iter_init(&it, t->tbl);
    while (g_hash_table_iter_next(&it, &k, &v))
        g_ptr_array_add(all, v);
    g_ptr_array_sort(all, by_stamp);
    for (guint i = 0; i < all->len && t->bytes > MAX_BYTES / 4 * 3; i++) {
        Ent* e = all->pdata[i];
        if (e->pb)
            t->bytes -= gdk_pixbuf_get_byte_length(e->pb);
        g_hash_table_iter_init(&it, t->tbl);
        while (g_hash_table_iter_next(&it, &k, &v))
            if (v == e) {
                g_hash_table_iter_remove(&it);
                break;
            }
    }
    g_ptr_array_free(all, TRUE);
}

/* Main loop: take finished thumbnails into the cache. */
static gboolean done_idle(gpointer d) {
    Thumbs* t = d;
    g_mutex_lock(&t->lock);
    GSList* l      = t->done;
    t->done        = NULL;
    t->idle_queued = FALSE;
    for (GSList* i = l; i; i = i->next) {
        Done* dn  = i->data;
        Ent*  old = g_hash_table_lookup(t->tbl, GSIZE_TO_POINTER(dn->idx));
        if (old && old->pb)
            t->bytes -= gdk_pixbuf_get_byte_length(old->pb);
        Ent* e    = g_new0(Ent, 1);
        e->pb     = dn->pb;
        e->bucket = dn->bucket;
        e->stamp  = ++t->stamp;
        if (e->pb)
            t->bytes += gdk_pixbuf_get_byte_length(e->pb);
        g_hash_table_insert(t->tbl, GSIZE_TO_POINTER(dn->idx), e);
        g_free(dn);
    }
    g_slist_free(l);
    if (t->bytes > MAX_BYTES)
        evict(t);
    g_mutex_unlock(&t->lock);
    t->ready(t->ud);
    return G_SOURCE_REMOVE;
}

/* Nearest to the middle of the window first. */
static gint sortfn(gconstpointer a, gconstpointer b, gpointer d) {
    Thumbs* t  = d;
    long    c  = ((long)g_atomic_int_get(&t->lo) + g_atomic_int_get(&t->hi)) / 2;
    long    da = labs(pos_of(t, (long)GPOINTER_TO_SIZE(a) - 1) - c);
    long    db = labs(pos_of(t, (long)GPOINTER_TO_SIZE(b) - 1) - c);
    return da < db ? -1 : da > db;
}

/* Thread pool worker: decode one thumbnail. */
static void worker(gpointer data, gpointer d) {
    Thumbs*  t   = d;
    long     idx = (long)GPOINTER_TO_SIZE(data) - 1;
    gpointer pv  = NULL;
    g_mutex_lock(&t->lock);
    gboolean have   = g_hash_table_lookup_extended(t->pending, GSIZE_TO_POINTER(idx), NULL, &pv);
    int      bucket = GPOINTER_TO_INT(pv);
    gint     gen    = t->gen;
    long     lo     = g_atomic_int_get(&t->lo) - MARGIN;
    long     hi     = g_atomic_int_get(&t->hi) + MARGIN;
    if (g_atomic_int_get(&t->plo) < lo)
        lo = g_atomic_int_get(&t->plo);
    if (g_atomic_int_get(&t->phi) > hi)
        hi = g_atomic_int_get(&t->phi);
    long pidx = pos_of(t, idx);
    if (!have || pidx < lo || pidx > hi) {
        g_hash_table_remove(t->pending, GSIZE_TO_POINTER(idx));
        g_mutex_unlock(&t->lock);
        return;
    }
    g_mutex_unlock(&t->lock);

    GdkPixbuf* pb = media_load(t->pl->paths[idx], bucket, bucket, NULL, NULL);
    if (pb) {
        int w = gdk_pixbuf_get_width(pb);
        int h = gdk_pixbuf_get_height(pb);
        if (w > bucket || h > bucket) {
            double     sc = (double)bucket / (w > h ? w : h);
            GdkPixbuf* s  = gdk_pixbuf_scale_simple(pb,
                                                   w * sc + 0.5 < 1 ? 1 : w * sc + 0.5,
                                                   h * sc + 0.5 < 1 ? 1 : h * sc + 0.5,
                                                   GDK_INTERP_BILINEAR);
            g_object_unref(pb);
            pb = s;
        }
    }
    Done* dn   = g_new0(Done, 1);
    dn->idx    = idx;
    dn->pb     = pb;
    dn->bucket = bucket;
    g_mutex_lock(&t->lock);
    if (gen != t->gen) { /* the photo list changed while decoding */
        g_mutex_unlock(&t->lock);
        if (pb)
            g_object_unref(pb);
        g_free(dn);
        return;
    }
    g_hash_table_remove(t->pending, GSIZE_TO_POINTER(idx));
    t->done = g_slist_prepend(t->done, dn);
    if (!t->idle_queued) {
        t->idle_queued = TRUE;
        g_idle_add(done_idle, t);
    }
    g_mutex_unlock(&t->lock);
}

/* New loader with 3 worker threads. */
Thumbs* thumbs_new(PhotoList* pl, void (*ready)(gpointer), gpointer ud) {
    Thumbs* t = g_new0(Thumbs, 1);
    t->pl     = pl;
    t->ready  = ready;
    t->ud     = ud;
    g_mutex_init(&t->lock);
    g_mutex_init(&t->omap);
    t->tbl     = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, ent_free);
    t->pending = g_hash_table_new(g_direct_hash, g_direct_equal);
    t->pool    = g_thread_pool_new(worker, t, 3, FALSE, NULL);
    g_thread_pool_set_sort_function(t->pool, sortfn, t);
    return t;
}

/* Cached thumbnail, queueing a better one when needed. */
GdkPixbuf* thumbs_get(Thumbs* t, long idx, int size) {
    int want = bucket_for(size);
    g_mutex_lock(&t->lock);
    Ent*       e       = g_hash_table_lookup(t->tbl, GSIZE_TO_POINTER(idx));
    GdkPixbuf* pb      = NULL;
    gboolean   request = TRUE;
    if (e) {
        e->stamp = ++t->stamp;
        pb       = e->pb;
        if (e->bucket >= want)
            request = FALSE;
    }
    if (request) {
        gpointer pv;
        gboolean was = g_hash_table_lookup_extended(t->pending, GSIZE_TO_POINTER(idx), NULL, &pv);
        if (!was || GPOINTER_TO_INT(pv) < want)
            g_hash_table_insert(t->pending, GSIZE_TO_POINTER(idx), GINT_TO_POINTER(want));
        if (!was)
            g_thread_pool_push(t->pool, GSIZE_TO_POINTER(idx + 1), NULL);
    }
    g_mutex_unlock(&t->lock);
    return pb;
}

/* Show the photos in this order from now on: window and read-ahead are then display positions. NULL: file order. */
void thumbs_set_order(Thumbs* t, const long* ord, long nord, const long* pos, long npos) {
    g_mutex_lock(&t->omap);
    g_free(t->ord);
    g_free(t->pos);
    t->ord = ord ? g_memdup2(ord, (nord + 1) * sizeof(long)) : NULL;
    t->pos = pos ? g_memdup2(pos, (npos + 1) * sizeof(long)) : NULL;
    t->on  = nord;
    t->pn  = npos;
    g_mutex_unlock(&t->omap);
}

/* On-screen window. */
void thumbs_window(Thumbs* t, long lo, long hi) {
    g_atomic_int_set(&t->lo, (gint)lo);
    g_atomic_int_set(&t->hi, (gint)hi);
}

/* Queue thumbnails around the on-screen window, so they are ready before they scroll into view. */
void thumbs_prefetch(Thumbs* t, long n, long ahead, int size) {
    long lo   = g_atomic_int_get(&t->lo);
    long hi   = g_atomic_int_get(&t->hi);
    int  want = bucket_for(size);
    /* stay within half the cache budget (a decoded thumbnail is about 3 bytes per bucket pixel squared) */
    long cap  = (long)(MAX_BYTES / 2 / (3u * want * want));
    long vis  = hi - lo + 1;
    long side = (cap - vis) / 2;
    if (side > ahead)
        side = ahead;
    if (side < 0)
        side = 0;
    long from = lo - side < 0 ? 0 : lo - side;
    long to   = hi + side >= n ? n - 1 : hi + side;
    g_atomic_int_set(&t->plo, (gint)from);
    g_atomic_int_set(&t->phi, (gint)to);
    g_mutex_lock(&t->lock);
    for (long p = from; p <= to; p++) {
        long i = idx_at(t, p);
        if (i < 0)
            continue;
        Ent* e = g_hash_table_lookup(t->tbl, GSIZE_TO_POINTER(i));
        if (e && e->bucket >= want)
            continue;
        gpointer pv;
        gboolean was = g_hash_table_lookup_extended(t->pending, GSIZE_TO_POINTER(i), NULL, &pv);
        if (was && GPOINTER_TO_INT(pv) >= want)
            continue;
        g_hash_table_insert(t->pending, GSIZE_TO_POINTER(i), GINT_TO_POINTER(want));
        if (!was)
            g_thread_pool_push(t->pool, GSIZE_TO_POINTER(i + 1), NULL);
    }
    g_mutex_unlock(&t->lock);
}

/* Forget everything (the photo list changed): queued and running work is dropped. */
void thumbs_reset(Thumbs* t) {
    g_mutex_lock(&t->lock);
    g_hash_table_remove_all(t->tbl);
    g_hash_table_remove_all(t->pending);
    for (GSList* i = t->done; i; i = i->next) {
        Done* dn = i->data;
        if (dn->pb)
            g_object_unref(dn->pb);
        g_free(dn);
    }
    g_slist_free(t->done);
    t->done  = NULL;
    t->bytes = 0;
    t->gen++;
    g_mutex_unlock(&t->lock);
}
