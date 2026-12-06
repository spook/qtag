/* vocab.c: tag vocabulary keyed by case-folded name. */
#include "vocab.h"

#include <string.h>

#include "tagname.h"

typedef struct {
    char* display;
    int   n;
} V;

static GMutex      lock;
static GHashTable* tbl;   /* fold -> V* */
static GHashTable* alias; /* fold(old) -> spelling of the tag it was renamed to */

/* Free a V. */
static void v_free(gpointer p) {
    V* v = p;
    g_free(v->display);
    g_free(v);
}

/* Create the tables on first use; lock held. */
static void init(void) {
    if (!tbl) {
        tbl   = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, v_free);
        alias = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    }
}

/* Follow rename aliases to the live name; returns fold key (g_free) and spelling in *disp (not owned). */
static char* resolve(const char* tag, const char** disp) {
    char* f = tag_fold(tag);
    *disp   = tag;
    for (int i = 0; i < 8; i++) {
        const char* to = g_hash_table_lookup(alias, f);
        if (!to)
            break;
        g_free(f);
        f     = tag_fold(to);
        *disp = to;
    }
    return f;
}

/* Find or create the entry for tag; lock held. */
static V* entry(const char* tag, gboolean create) {
    const char* disp;
    char*       f = resolve(tag, &disp);
    V*          v = g_hash_table_lookup(tbl, f);
    if (!v && create) {
        v          = g_new0(V, 1);
        v->display = g_strdup(disp);
        g_hash_table_insert(tbl, f, v);
        return v;
    }
    g_free(f);
    return v;
}

/* One more use. */
void vocab_add(const char* tag) {
    g_mutex_lock(&lock);
    init();
    entry(tag, TRUE)->n++;
    g_mutex_unlock(&lock);
}

/* One fewer use (never below 0). */
void vocab_remove(const char* tag) {
    g_mutex_lock(&lock);
    init();
    V* v = entry(tag, FALSE);
    if (v && v->n > 0)
        v->n--;
    g_mutex_unlock(&lock);
}

/* Ensure known. */
void vocab_touch(const char* tag) {
    g_mutex_lock(&lock);
    init();
    entry(tag, TRUE);
    g_mutex_unlock(&lock);
}

/* Stored spelling. */
char* vocab_canon(const char* tag) {
    g_mutex_lock(&lock);
    init();
    V*    v = entry(tag, FALSE);
    char* r = v ? g_strdup(v->display) : NULL;
    g_mutex_unlock(&lock);
    return r;
}

/* Count. */
int vocab_count(const char* tag) {
    g_mutex_lock(&lock);
    init();
    V*  v = entry(tag, FALSE);
    int n = v ? v->n : 0;
    g_mutex_unlock(&lock);
    return n;
}

/* Rename or merge. */
void vocab_rename(const char* oldname, const char* newname) {
    g_mutex_lock(&lock);
    init();
    char* fo = tag_fold(oldname);
    char* fn = tag_fold(newname);
    if (strcmp(fo, fn) == 0) {
        V* v = g_hash_table_lookup(tbl, fn);
        if (v) {
            g_free(v->display);
            v->display = g_strdup(newname);
        }
        else
            entry(newname, TRUE);
    }
    else {
        V*  vo    = g_hash_table_lookup(tbl, fo);
        int moved = vo ? vo->n : 0;
        g_hash_table_remove(tbl, fo);
        g_hash_table_insert(alias, g_strdup(fo), g_strdup(newname));
        V* vn = g_hash_table_lookup(tbl, fn);
        if (!vn) {
            vn = g_new0(V, 1);
            g_hash_table_insert(tbl, g_strdup(fn), vn);
        }
        g_free(vn->display);
        vn->display = g_strdup(newname);
        vn->n += moved;
    }
    g_free(fo);
    g_free(fn);
    g_mutex_unlock(&lock);
}

/* Tags in use by at least one photo. */
int vocab_used(void) {
    g_mutex_lock(&lock);
    init();
    int            n = 0;
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    g_hash_table_iter_init(&it, tbl);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (((V*)v)->n > 0)
            n++;
    g_mutex_unlock(&lock);
    return n;
}

/* Drop zero-count tags. */
void vocab_prune_zero(void) {
    g_mutex_lock(&lock);
    init();
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    g_hash_table_iter_init(&it, tbl);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (((V*)v)->n == 0)
            g_hash_table_iter_remove(&it);
    g_mutex_unlock(&lock);
}

/* Snapshot row for sorting. */
typedef struct {
    char* name;
    int   n;
} Ent;

/* Count desc, then name. */
static int ent_cmp(gconstpointer a, gconstpointer b) {
    const Ent* x = a;
    const Ent* y = b;
    if (x->n != y->n)
        return y->n - x->n;
    return g_utf8_collate(x->name, y->name);
}

/* Sorted names. */
GPtrArray* vocab_sorted(int max) {
    GArray* ents = g_array_new(FALSE, FALSE, sizeof(Ent));
    g_mutex_lock(&lock);
    init();
    GHashTableIter it;
    gpointer       k;
    gpointer       v;
    g_hash_table_iter_init(&it, tbl);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Ent e = {g_strdup(((V*)v)->display), ((V*)v)->n};
        g_array_append_val(ents, e);
    }
    g_mutex_unlock(&lock);
    g_array_sort(ents, ent_cmp);
    GPtrArray* out = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < ents->len; i++) {
        Ent* e = &g_array_index(ents, Ent, i);
        if (max < 0 || (int)i < max)
            g_ptr_array_add(out, e->name);
        else
            g_free(e->name);
    }
    g_array_free(ents, TRUE);
    return out;
}

/* Wipe (tests). */
void vocab_reset(void) {
    g_mutex_lock(&lock);
    init();
    g_hash_table_remove_all(tbl);
    g_hash_table_remove_all(alias);
    g_mutex_unlock(&lock);
}
