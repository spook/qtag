/* cache.c: decoded-image cache; two worker threads decode ahead of the viewer. */
#include "cache.h"

#include <stdlib.h>

#include "media.h"

typedef struct {
    GdkPixbuf* pb;
    int        bw;
    int        bh;
    int        fw;
    int        fh;
} Entry;

typedef struct {
    Cache* c;
    long   idx;
    int    bw;
    int    bh;
    gint   gen;
} Task;

struct Cache {
    const PhotoList* pl;
    GMutex           lock;
    GHashTable*      ents;     /* idx+1 -> Entry* */
    GHashTable*      inflight; /* idx+1 -> (set) */
    GThreadPool*     pool;
    long             center;
    long             radius;
    gint             gen; /* bumped by cache_clear: older work is dropped */
};

/* Free one entry. */
static void entry_free(gpointer p) {
    Entry* e = p;
    g_object_unref(e->pb);
    g_free(e);
}

/* Worker: decode one task and file the result. */
static void worker(gpointer data, gpointer user) {
    Task*    t = data;
    Cache*   c = t->c;
    gboolean skip;
    g_mutex_lock(&c->lock);
    skip = labs(t->idx - c->center) > c->radius;
    g_mutex_unlock(&c->lock);

    Entry* e = NULL;
    if (!skip) {
        int        fw = 0;
        int        fh = 0;
        GdkPixbuf* pb = media_load(c->pl->paths[t->idx], t->bw, t->bh, &fw, &fh);
        if (pb) {
            e     = g_new0(Entry, 1);
            e->pb = pb;
            e->bw = t->bw;
            e->bh = t->bh;
            e->fw = fw;
            e->fh = fh;
        }
    }
    g_mutex_lock(&c->lock);
    if (t->gen == c->gen) {
        g_hash_table_remove(c->inflight, GSIZE_TO_POINTER(t->idx + 1));
        if (e)
            g_hash_table_insert(c->ents, GSIZE_TO_POINTER(t->idx + 1), e);
        e = NULL;
    }
    g_mutex_unlock(&c->lock);
    if (e)
        entry_free(e);
    g_free(t);
}

/* Create a cache over pl. */
Cache* cache_new(const PhotoList* pl) {
    Cache* c    = g_new0(Cache, 1);
    c->pl       = pl;
    c->ents     = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, entry_free);
    c->inflight = g_hash_table_new(g_direct_hash, g_direct_equal);
    c->radius   = 8;
    c->pool     = g_thread_pool_new(worker, NULL, 2, FALSE, NULL);
    return c;
}

/* Lookup; returns a new ref. */
GdkPixbuf* cache_get(Cache* c, long idx, int bw, int bh, int* fw, int* fh) {
    GdkPixbuf* pb = NULL;
    g_mutex_lock(&c->lock);
    Entry* e = g_hash_table_lookup(c->ents, GSIZE_TO_POINTER(idx + 1));
    if (e && e->bw == bw && e->bh == bh) {
        pb = g_object_ref(e->pb);
        if (fw)
            *fw = e->fw;
        if (fh)
            *fh = e->fh;
    }
    g_mutex_unlock(&c->lock);
    return pb;
}

/* Queue a decode. */
void cache_prefetch(Cache* c, long idx, int bw, int bh) {
    if (idx < 0 || (size_t)idx >= c->pl->n)
        return;
    g_mutex_lock(&c->lock);
    Entry*   e    = g_hash_table_lookup(c->ents, GSIZE_TO_POINTER(idx + 1));
    gboolean have = (e && e->bw == bw && e->bh == bh) || g_hash_table_contains(c->inflight, GSIZE_TO_POINTER(idx + 1));
    if (!have)
        g_hash_table_add(c->inflight, GSIZE_TO_POINTER(idx + 1));
    g_mutex_unlock(&c->lock);
    if (have)
        return;
    Task* t = g_new(Task, 1);
    t->c    = c;
    t->idx  = idx;
    t->bw   = bw;
    t->bh   = bh;
    g_mutex_lock(&c->lock);
    t->gen = c->gen;
    g_mutex_unlock(&c->lock);
    g_thread_pool_push(c->pool, t, NULL);
}

/* Evict far entries; workers skip far tasks. */
void cache_trim(Cache* c, long center, long radius) {
    g_mutex_lock(&c->lock);
    c->center = center;
    c->radius = radius;
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    g_hash_table_iter_init(&it, c->ents);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (labs((long)GPOINTER_TO_SIZE(k) - 1 - center) > radius)
            g_hash_table_iter_remove(&it);
    g_mutex_unlock(&c->lock);
}

/* Forget everything (the photo list changed): queued and running work is dropped. */
void cache_clear(Cache* c) {
    g_mutex_lock(&c->lock);
    g_hash_table_remove_all(c->ents);
    g_hash_table_remove_all(c->inflight);
    c->gen++;
    g_mutex_unlock(&c->lock);
}
