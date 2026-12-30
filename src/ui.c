/* ui.c: qtag main window: canvas with zoom/pan, tag panel, hotkeys, background jobs. */
#define _GNU_SOURCE
#include "ui.h"

#include <glib-unix.h>
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "cache.h"
#include "dedupe.h"
#include "fix.h"
#include "import.h"
#include "index.h"
#include "jpeg.h"
#include "layout.h"
#include "lowprio.h"
#include "media.h"
#include "naming.h"
#include "orient.h"
#include "pathfix.h"
#include "player.h"
#include "retag.h"
#include "state.h"
#include "tagname.h"
#include "thumbs.h"
#include "version.h"
#include "vocab.h"
#include "xmp.h"

#define NSUG     60  /* suggestion buttons */
#define NREC     16  /* recently used tags shown */
#define MINCOLS  2   /* tag columns at the least (3 from about 510 px of panel) */
#define COLW     170 /* about this many px per tag column */
#define PREFETCH 3   /* photos prefetched ahead */
#define ZOOM_MAX 16.0
#define PANEL_W  560

typedef struct {
    char* old; /* renamed tag; its descendants move with it */
    char* new_name;
    int   gen;
} RenameRec;

/* The reasons to hide a photo, in button order (kinfolk uses the same tags and icons). */
#define NHIDE 7
static const struct {
    const char* tag;
    const char* tip;
} HIDES[NHIDE] = {
    {"Hide/PoorQuality", "Poor quality"},
    {"Hide/Duplicate", "Near duplicate: one of many shots of the same thing, a second scan, a smaller copy"},
    {"Hide/PersonalData", "Personal data"},
    {"Hide/Embarrassing", "Embarrassing"},
    {"Hide/Business", "Work: business papers, designs, pictures of a job"},
    {"Hide/OffTopic", "Not family: a receipt, an inventory shot, a view that means something only to you"},
    {"Hide", "Another reason, or none given"},
};

/* A queued operation. */
enum { JOB_RENAME, JOB_SET, JOB_DELETE, JOB_MOVE, JOB_RATE, JOB_ROTATE, JOB_DATE, JOB_IMPORT, JOB_COMMENT };
typedef struct Job {
    int kind;
    /* rename */
    char*      old;
    char*      new_name;
    int        gen;   /* rename: its RenameRec generation */
    char*      desc;  /* what it does, for the status bar and the queue window */
    GPtrArray* paths; /* the photos it works on (copies; a rename takes all photos when it starts) */
    GPtrArray* adds;
    GPtrArray* removes;
    gboolean   hide;    /* tag edit: every other reason to hide (Hide, Hide/...) a photo has goes */
    guint8*    ok;      /* delete: which files went to the Trash; move: which were moved */
    GPtrArray* targets; /* move: where each of paths goes */
    int        move;    /* import: move the originals in (else copy) */
    guint8*    conv;    /* move: 1 where the photo is converted to JPEG (NULL: none) */
    int        rate;    /* rating job: the xmp:Rating to write (0 removes it) */
    int        dir;     /* rotate job: +1 right, -1 left */
    char*      typed;   /* date job: the date as typed (date_merge); comment job: the text to add */
    GPtrArray* dates;   /* date job (instead of typed): each photo's own new date, for photos that have none */
    int        force;   /* with dates: written even over a date the photo has */
    gpointer*  infos;   /* move: each moved photo's Info, read at its new path */
    Dedupe*    dd;      /* import: looks for the picture in the library, merges into it (NULL: not asked) */
    GPtrArray* merged;  /* import with dd: the library photos that had a copy's tags merged in */
    int        nmerged; /* import with dd: how many dropped photos were merged instead of brought in */
    int        nthere;  /* import: how many converted photos were already in the library */
    int        nkept;   /* import, move: sources that could not go to the Trash */
    int        merge;   /* import: dedupe is on (dd is open): merge a photo whose picture is there */
    char*      first_err;
    long       total;
    GThread*   th;
    gint       done;
    gint       changed;
    gint       failed;
    gint       cancel;
    gint       finished;
} Job;

typedef struct {
    char* name;
    int   n;
} SetTag;

/* Tags across the selected photos: how many photos carry each. */
typedef struct {
    GHashTable* by;    /* folded name -> SetTag */
    GPtrArray*  names; /* spellings, sorted */
    long        total;
} SetInfo;

typedef struct {
    PhotoList*  pl;
    long        cur;
    Cache*      cache;
    const char* cache_path;     /* index file, or NULL */
    Policy*     policy;         /* tagging policy, NULL when off */
    gboolean    read_only;      /* -r: a viewer only; nothing is ever written */
    gboolean    start_grid;     /* begin in the grid */
    gboolean    save_state;     /* remember the last photo and view (never in read-only) */
    char*       state_photo;    /* what was last written to the state file: the photo (relative) ... */
    gboolean    state_grid;     /* ... and whether the grid was showing */
    gboolean    set_date_shown; /* the date box is empty and sets the date of every selected photo */
    gboolean    set_cmt_shown;  /* the comment box is empty and appends to the comment of every selected photo */
    int         state_gsize;    /* the grid thumbnail size last written to the state file */
    const char* policy_path;
    Naming*     naming;      /* the file naming pattern ([naming]); NULL when its config was wrong */
    const char* cfg_warning; /* config problems, shown once the window is up */
    const char* root;        /* the browsed directory */
    size_t      rootlen;
    gboolean    whole;     /* the session holds the whole library (not some files or folders of it) */
    GHashTable* irows;     /* rows loaded from the index file (read only after startup) */
    gint        scan_read; /* photos the scan had to read (index line missing or out of date) */

    GtkWidget* win;
    GtkWidget* canvas;
    GtkWidget* lbl_file;
    GtkWidget* lbl_lib; /* the library's top folder, top right */
    GtkWidget* lbl_info;
    GtkWidget* lbl_status;
    GtkWidget* lbl_scan;
    GtkWidget* cur_box;
    GtkWidget* sug_box;
    GtkWidget* entry;
    GtkWidget* lbl_match;
    GtkWidget* pop;
    GtkWidget* pop_list;
    /* the entry the tag drop-down serves (Add Tags or the grid filter) and its hint line */
    GtkWidget* pe;
    GtkWidget* pe_lbl;
    /* grid filter bar */
    GtkWidget* fentry;
    GtkWidget* fchips;
    GtkWidget* fhint;
    GtkWidget* fcount;
    GtkWidget* btn_fany;
    GtkWidget* btn_funt;
    GtkWidget* btn_fkind;
    GPtrArray* m_names; /* tags matching the typed piece, best first */
    /* their match levels; highlighted row or -1 */
    int*           m_lev;
    int            m_sel;
    GtkWidget*     date_entry;
    GtkWidget*     chk_name; /* keep the file name in step with the date */
    GtkWidget*     chk_dir;  /* keep the folder in step with the date */
    GtkWidget*     btn_tools;
    GtkWidget*     tools_dlg;
    GtkListStore*  tools_store;
    GtkWidget*     tools_sum;
    GtkWidget*     tools_fix;
    GtkWidget*     tools_conv;
    GtkWidget*     tools_tv; /* the Tools list */
    GtkWidget*     comment_view;
    GtkWidget*     lbl_taken;
    GtkWidget*     lbl_px;    /* Pixel Size of the photo shown */
    GtkWidget*     lbl_fsize; /* and its File Size */
    GtkWidget*     btn_path;
    GtkWidget*     panel;
    GtkWidget*     stack;
    Player*        player; /* video playback, NULL without GStreamer's GTK sink */
    GtkWidget*     grid_area;
    GtkWidget*     grid_scale;
    GtkWidget*     btn_grid;
    GtkWidget*     btn_sort;
    GtkWidget*     lbl_tags_head;
    GtkWidget*     det_tab;
    GtkWidget*     det_content;
    GtkWidget*     restore_dlg;
    gboolean       det_open;
    gboolean       restoring;
    int            det_pos;
    guint          restore_timer;
    GtkWidget*     rot_box;
    GtkWidget*     btn_zoom;
    GtkWidget*     btn_prev;
    GtkWidget*     btn_next;
    GtkWidget*     paned;
    GtkWidget*     tab_btn;
    GtkWidget*     btn_clear;
    GtkWidget*     btn_undo;
    GtkWidget*     btn_reset;
    GtkWidget*     btn_delete;
    GtkWidget*     btn_restore;
    gboolean       panel_open;
    int            panel_w;   /* width of the open tag panel, remembered while collapsed */
    GPtrArray*     undo_tags; /* what "clear all" removed */
    GPtrArray*     orig_tags; /* the photo's tags as first shown */
    GPtrArray*     trashed;   /* paths moved to the Trash during this run (strings are never freed) */
    GtkAdjustment* gadj;
    Thumbs*        thumbs;
    gboolean       grid_mode;
    int            gsize; /* thumbnail size in the grid */

    /* grid layout: file order, or grouped by photo date */
    Layout      L;
    gboolean    lay_ok;
    gboolean    lay_dated;
    long        lay_n;
    int         lay_cols;
    int         lay_ch;
    int         lay_fgen;
    gboolean    date_sort; /* the user wants the grid by date */
    gboolean    sort_desc; /* ... newest first */
    gboolean    lay_desc;
    GHashTable* info; /* path -> Info, filled by the index scan */
    GMutex      info_lock;
    gboolean    index_applied; /* the grid has been regrouped / refiltered after the scan */

    /* grid filter */
    GPtrArray*     filt;          /* chips: tags (a parent also matches everything under it) */
    gboolean       filt_any;      /* match any chip instead of all */
    gboolean       filt_untagged; /* the "untagged" criterion */
    int            filt_kind;     /* 0 stills and videos, 1 stills only, 2 videos only */
    long*          filt_set;      /* photos shown (ascending indexes), when filtering */
    long           filt_m;
    gboolean       filt_dirty;  /* recompute filt_set at the next layout */
    gboolean       show_hidden; /* photos tagged Hide or Hide/... (or Hidden) are shown like any other */
    long*          hid;         /* the photos left out because they are hidden (ascending indexes) */
    long           hid_n;
    gint           hid_pending; /* hidden_sync is on its way */
    GtkWidget*     btn_hidden;
    GtkWidget*     btn_hide[NHIDE]; /* one for each reason to hide a photo */
    int            filt_gen;
    guint8*        sel; /* selected photos */
    long           sel_n;
    long           anchor;
    guint          coll_timer; /* deferred "click on a member collapses the set" */
    gint           sel_gen;    /* bumps whenever the selection changes */
    long           drag_idx;   /* photo under a pressed button that may turn into a drag, else -1 */
    double         drag_x;     /* where it was pressed */
    double         drag_y;
    long           rel_sel;     /* on release, without a drag: select just this photo (index + 1; 0 none) */
    gboolean       press_video; /* a video was pressed: play it on release, unless it was dragged */
    GPtrArray*     drag_paths;  /* the files of the drag in progress (photos and their sidecars) */
    long           drag_icon;   /* the photo whose thumbnail is the drag icon */
    gboolean       date_gen_set;
    guint64        date_sig; /* the selection a date being typed for a set belongs to (see sel_signature) */
    gboolean       cmt_gen_set;
    GPtrArray*     cmt_paths;   /* the photos selected when the comment being typed for a set was begun */
    GtkWidget*     lbl_cmt_set; /* "Multiple images selected ..." above the comment box */
    guint          info_timer;
    SetInfo*       sinfo;     /* tag counts over the selection, when ready */
    gint           info_done; /* photos read so far */
    gboolean       show_path;
    GtkTextBuffer* comment_buf;
    int            ncols;     /* suggestion columns: follows the panel width, at least MINCOLS */
    int            ccols;     /* columns for the photo's own tag chips (wider: fewer) */
    GHashTable*    collapsed; /* "c:Group" / "s:Group" -> collapsed */
    gboolean       meta_dirty;
    int            rating;     /* the on-screen photo's xmp:Rating (-1 to 5, 0 none) */
    gboolean       rate_dirty; /* rating changed, not saved yet */
    GtkWidget*     btn_rate;   /* the star */
    GtkWidget*     rot_pair;   /* rotate left, rotate right (beside the star) */
    GtkWidget*     btn_frate;  /* grid filter: by rating */
    int            filt_rate;  /* 0 any, 1 liked, 2 disliked, 3 not disliked */
    gboolean       meta_updating;
    char*          orig_date;
    int            entry_prev_len;
    gboolean       entry_guard;
    gboolean       complete_pending;

    /* the photo on screen */
    GdkPixbuf* pb;
    /* upright full-resolution size */
    int      ow;
    int      oh;
    gboolean pb_full; /* pb is the full-resolution decode */
    /* zoom in screen px per original px */
    double z;
    double fit;
    /* top-left of the image in canvas coords */
    double   ox;
    double   oy;
    gboolean fit_mode;

    /* fix preview: the photo as it is and as it would be */
    GdkPixbuf*  fix_orig;
    GdkPixbuf*  fix_new;
    guint8      fix_lut[3][256];
    GtkWidget*  fix_box;
    GtkWidget*  btn_fix;
    GHashTable* fixed; /* paths fixed this run (original in the Trash; Restore swaps it back) */

    /* tags of the photo on screen */
    GPtrArray* tags;
    GPtrArray* prev_tags;
    gboolean   dirty;
    int        loaded_gen; /* rename generation when these tags were read */

    /* suggestions */
    GPtrArray* sug;
    GtkWidget* sug_btn[NSUG];

    /* recently used tags, most recent first; the row is rebuilt when the photo changes */
    GPtrArray* recent;
    char*      rec_key[10]; /* tag on key 1..9, 0 (slot 0 = key 1); sticky until all ten are taken */
    GtkWidget* rec_box;
    GtkWidget* rec_btn[NREC];
    GtkWidget* rec_kbtn[10];
    gboolean   rec_dirty;
    long       rec_cur;
    gboolean   updating;

    /* pointer state */
    gboolean panning;
    double   px;
    double   py;

    /* background tag scan */
    gint     scan_pos;
    gint     scan_done;
    gint     scan_cancel;
    GThread* scan_thr;

    /* operations queue: A.job runs, A.queue waits (first in, first out) */
    GQueue*     queue;
    int         queue_gen;
    int         queue_dlg_gen;
    GHashTable* pending_del; /* paths queued for the Trash */
    int         renames_pending;
    int         rename_done_gen;
    int         set_jobs;
    int         sigs;
    GtkWidget*  btn_queue;
    GtkWidget*  queue_dlg;
    GtkWidget*  queue_box;
    GtkWidget*  queue_prog;
    Job*        job;
    int         rename_gen;
    GArray*     renames; /* RenameRec */
    gboolean    quit_pending;
    GtkWidget*  quit_dlg;
    GtkWidget*  quit_lbl;
} App;

static App         A;
static GMutex      write_lock; /* serialises every file rewrite */
static GHashTable* moved;      /* old path -> new path of photos moved this run (under write_lock) */
static GMutex      tagcache_lock;
static GHashTable* tagcache; /* photo index -> GPtrArray of its tags (for set editing) */

static void     show_photo(long idx);
static void     load_photo_data(long idx);
static void     rotate_photo(int dir);
static void     flush(void);
static void     comment_commit(void);
static gboolean no_target(void);
static void     delete_photos(void);
static void     update_trash_buttons(void);
static void     do_quit(void);
static void     job_finish(void);
static gpointer job_thread(gpointer p);
static void     suggest_new(const char* name);
static void     selection_changed(void);
static void     update_info_label(void);
static void     update_name_label(void);
static gboolean set_mode(void);
static void     tagcache_drop(long idx);
static long     sticky_section(double val, double* ypos);
static void     tagcache_clear(void);
static void     update_name_label(void);
static void     load_meta(long idx);
static void     refresh_tag_ui(void);
static void     hide_sync(void);
static void     suggest_new(const char* name);
static void     request_quit(void);

/* Message in the status label. */
static void status(const char* fmt, ...) G_GNUC_PRINTF(1, 2);
static void status(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char* s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    gtk_label_set_text(GTK_LABEL(A.lbl_status), s);
    gtk_widget_set_tooltip_text(A.lbl_status, s); /* the whole message when the bar cuts it short */
    g_free(s);
}

/* A timer ran out: close the pop-up error. */
static gboolean toast_expire(gpointer w) {
    gtk_widget_destroy(GTK_WIDGET(w));
    return G_SOURCE_REMOVE;
}

/* The pop-up was destroyed (by the timer or by a click): its timer is no longer needed. */
static void toast_gone(GtkWidget* w, gpointer id) {
    g_source_remove(GPOINTER_TO_UINT(id));
}

/* A click on the pop-up error closes it early. */
static gboolean toast_click(GtkWidget* w, GdkEventButton* ev, gpointer d) {
    gtk_widget_destroy(w);
    return TRUE;
}

/* An error too important for the status bar alone: a small pop-up over the window that goes away by itself after a
 * few seconds (or on a click), and also goes to the status bar. */
static void toast_error(const char* fmt, ...) G_GNUC_PRINTF(1, 2);
static void toast_error(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char* s = g_strdup_vprintf(fmt, ap);
    va_end(ap);
    status("%s", s);
    GtkWidget* w = gtk_window_new(GTK_WINDOW_POPUP);
    gtk_window_set_transient_for(GTK_WINDOW(w), GTK_WINDOW(A.win));
    gtk_window_set_position(GTK_WINDOW(w), GTK_WIN_POS_CENTER_ON_PARENT);
    gtk_widget_add_events(w, GDK_BUTTON_PRESS_MASK);
    GtkWidget* l = gtk_label_new(s);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 60);
    gtk_widget_set_margin_start(l, 24);
    gtk_widget_set_margin_end(l, 24);
    gtk_widget_set_margin_top(l, 16);
    gtk_widget_set_margin_bottom(l, 16);
    GtkWidget* f = gtk_frame_new(NULL);
    gtk_container_add(GTK_CONTAINER(f), l);
    gtk_container_add(GTK_CONTAINER(w), f);
    guint id = g_timeout_add_seconds(5, toast_expire, w);
    g_signal_connect(w, "destroy", G_CALLBACK(toast_gone), GUINT_TO_POINTER(id));
    g_signal_connect(w, "button-press-event", G_CALLBACK(toast_click), NULL);
    gtk_widget_show_all(w);
    g_free(s);
}

/* In read-only mode: say so and return TRUE, and the caller does nothing. */
static gboolean ro_refuse(void) {
    if (!A.read_only)
        return FALSE;
    status("read-only: nothing can be changed (run qtag without -r to edit)");
    return TRUE;
}

/* In read-only mode: dim (and disable) a part of the window that is only for changing things. */
static void ro_dim(GtkWidget* w) {
    if (A.read_only)
        gtk_widget_set_sensitive(w, FALSE);
}

/* Index of tag (ignoring case) in the on-screen photo's tags, or -1. */
static int tag_index(const char* name) {
    for (guint i = 0; i < A.tags->len; i++)
        if (tag_same(A.tags->pdata[i], name))
            return (int)i;
    return -1;
}

/* Does the vocabulary already count this photo? (else the startup scan will) */
static gboolean counted(void) {
    return g_atomic_int_get(&A.scan_done) || A.cur < g_atomic_int_get(&A.scan_pos);
}

/*
 *  -- Per-photo tag cache (thread safe) --
 */

/* Forget one photo's cached tags. */
static void tagcache_drop(long idx) {
    g_mutex_lock(&tagcache_lock);
    g_hash_table_remove(tagcache, GSIZE_TO_POINTER(idx));
    g_mutex_unlock(&tagcache_lock);
}

/* Forget everything cached. */
static void tagcache_clear(void) {
    g_mutex_lock(&tagcache_lock);
    g_hash_table_remove_all(tagcache);
    g_mutex_unlock(&tagcache_lock);
}

/* A private copy of photo idx's tags, reading the file the first time. */
static GPtrArray* tagcache_copy(long idx) {
    g_mutex_lock(&tagcache_lock);
    GPtrArray* c = g_hash_table_lookup(tagcache, GSIZE_TO_POINTER(idx));
    g_mutex_unlock(&tagcache_lock);
    if (!c) {
        GPtrArray* n = g_ptr_array_new_with_free_func(g_free);
        xmp_read_tags(A.pl->paths[idx], n);
        tags_split_commas(n);
        g_mutex_lock(&tagcache_lock);
        c = g_hash_table_lookup(tagcache, GSIZE_TO_POINTER(idx));
        if (c)
            g_ptr_array_free(n, TRUE);
        else {
            g_hash_table_insert(tagcache, GSIZE_TO_POINTER(idx), n);
            c = n;
        }
        g_mutex_unlock(&tagcache_lock);
    }
    g_mutex_lock(&tagcache_lock);
    GPtrArray* out = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < c->len; i++)
        g_ptr_array_add(out, g_strdup(c->pdata[i]));
    g_mutex_unlock(&tagcache_lock);
    return out;
}

/*
 *  -- Set editing: tag counts over the selected photos --
 */

/* More than one photo selected in the grid: tag edits apply to all of them. */
static gboolean set_mode(void) {
    return A.grid_mode && A.sel_n >= 2;
}

/* Free one SetTag. */
static void settag_free(gpointer p) {
    SetTag* t = p;
    g_free(t->name);
    g_free(t);
}

/* Free a SetInfo. */
static void set_info_free(SetInfo* si) {
    if (!si)
        return;
    g_hash_table_destroy(si->by);
    g_ptr_array_free(si->names, TRUE);
    g_free(si);
}

/* Order names alphabetically, ignoring case. */
static int name_cmp(gconstpointer a, gconstpointer b) {
    char* x = tag_fold(*(char* const*)a);
    char* y = tag_fold(*(char* const*)b);
    int   r = g_utf8_collate(x, y);
    g_free(x);
    g_free(y);
    return r;
}

/* 2: every selected photo has the tag, 1: some do, 0: none (or counts not ready). */
static int set_state(const char* tag) {
    if (!A.sinfo)
        return 0;
    char*   f  = tag_fold(tag);
    SetTag* st = g_hash_table_lookup(A.sinfo->by, f);
    g_free(f);
    if (!st)
        return 0;
    return st->n >= A.sinfo->total ? 2 : 1;
}

/* How many selected photos have the tag. */
static int set_count(const char* tag) {
    if (!A.sinfo)
        return 0;
    char*   f  = tag_fold(tag);
    SetTag* st = g_hash_table_lookup(A.sinfo->by, f);
    g_free(f);
    return st ? st->n : 0;
}

typedef struct {
    GArray* idx;
    gint    gen;
} SetReq;

typedef struct {
    SetInfo* si;
    gint     gen;
} SetRes;

/* Main loop: take the finished counts if the selection has not changed since. */
static gboolean setinfo_done(gpointer p) {
    SetRes* r = p;
    if (r->gen == g_atomic_int_get(&A.sel_gen) && set_mode()) {
        set_info_free(A.sinfo);
        A.sinfo = r->si;
        refresh_tag_ui();
    }
    else {
        set_info_free(r->si);
    }
    g_free(r);
    return G_SOURCE_REMOVE;
}

/* Background: count tags over the selection (giving up as soon as it changes). */
static gpointer setinfo_thread(gpointer p) {
    SetReq*  r  = p;
    SetInfo* si = g_new0(SetInfo, 1);
    si->by      = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, settag_free);
    si->names   = g_ptr_array_new();
    gboolean ok = TRUE;
    for (guint k = 0; k < r->idx->len; k++) {
        if (g_atomic_int_get(&A.sel_gen) != r->gen) {
            ok = FALSE;
            break;
        }
        GPtrArray* t = tagcache_copy(g_array_index(r->idx, long, k));
        for (guint i = 0; i < t->len; i++) {
            char*   f  = tag_fold(t->pdata[i]);
            SetTag* st = g_hash_table_lookup(si->by, f);
            if (!st) {
                st       = g_new0(SetTag, 1);
                st->name = g_strdup(t->pdata[i]);
                g_hash_table_insert(si->by, f, st);
            }
            else {
                g_free(f);
            }
            st->n++;
        }
        g_ptr_array_free(t, TRUE);
        g_atomic_int_set(&A.info_done, (gint)k + 1);
    }
    si->total = r->idx->len;
    if (ok) {
        GHashTableIter it;
        gpointer       k;
        gpointer       v;
        g_hash_table_iter_init(&it, si->by);
        while (g_hash_table_iter_next(&it, &k, &v))
            g_ptr_array_add(si->names, ((SetTag*)v)->name);
        g_ptr_array_sort(si->names, name_cmp);
        SetRes* res = g_new0(SetRes, 1);
        res->si     = si;
        res->gen    = r->gen;
        g_idle_add(setinfo_done, res);
    }
    else {
        g_hash_table_destroy(si->by);
        g_ptr_array_free(si->names, TRUE);
        g_free(si);
    }
    g_array_free(r->idx, TRUE);
    g_free(r);
    return NULL;
}

/* Timer: start counting the selection's tags. */
static gboolean info_timer_cb(gpointer d) {
    A.info_timer = 0;
    if (!set_mode())
        return G_SOURCE_REMOVE;
    SetReq* r = g_new0(SetReq, 1);
    r->idx    = g_array_new(FALSE, FALSE, sizeof(long));
    for (long i = 0; i < (long)A.pl->n; i++)
        if (A.sel[i])
            g_array_append_val(r->idx, i);
    r->gen = g_atomic_int_get(&A.sel_gen);
    g_atomic_int_set(&A.info_done, 0);
    g_thread_unref(g_thread_new("setinfo", setinfo_thread, r));
    return G_SOURCE_REMOVE;
}

/* The selection changed: redraw, and count the set's tags again after a short pause. */
static void selection_changed(void) {
    g_atomic_int_inc(&A.sel_gen);
    set_info_free(A.sinfo);
    A.sinfo = NULL;
    if (A.info_timer) {
        g_source_remove(A.info_timer);
        A.info_timer = 0;
    }
    update_info_label();
    update_name_label();
    if (A.grid_area)
        gtk_widget_queue_draw(A.grid_area);
    if (A.cmt_gen_set)
        comment_commit(); /* text typed for the old selection goes to it (a button click leaves focus in the box) */
    if (A.comment_view &&
        set_mode() != A.set_cmt_shown) { /* the comment box is for text to append to all, or shows one photo's */
        if (set_mode() && A.meta_dirty)
            flush(); /* a comment waiting to be saved belongs to the photo shown, not to the set */
        A.set_cmt_shown = set_mode();
        A.cmt_gen_set   = FALSE;
        if (!A.meta_dirty) {
            A.meta_updating = TRUE;
            if (A.set_cmt_shown)
                gtk_text_buffer_set_text(A.comment_buf, "", -1);
            A.meta_updating = FALSE;
            if (!A.set_cmt_shown && A.cur >= 0)
                load_meta(A.cur);
        }
    }
    if (A.date_entry &&
        set_mode() != A.set_date_shown) { /* the date box is for typing a date for all, or shows one photo's */
        A.set_date_shown = set_mode();
        if (!A.meta_dirty) { /* an edit still waiting to be saved keeps its text */
            A.meta_updating = TRUE;
            if (A.set_date_shown)
                gtk_entry_set_text(GTK_ENTRY(A.date_entry), "");
            A.meta_updating = FALSE;
            if (!A.set_date_shown && A.cur >= 0)
                load_meta(A.cur);
        }
    }
    refresh_tag_ui();
    if (set_mode())
        A.info_timer = g_timeout_add(120, info_timer_cb, NULL);
}

static long long date_key_of(const char* path);

/* Year of the photo on screen for YYYY in rewrite rules: the Date field as typed, else its indexed date. 0 if none. */
static int photo_year(void) {
    if (A.cur < 0)
        return 0;
    long long k = A.date_entry ? layout_date_key(gtk_entry_get_text(GTK_ENTRY(A.date_entry))) : 0;
    if (!k)
        k = date_key_of(A.pl->paths[A.cur]);
    return (int)(k / 10000000000LL);
}

/* Refuse a bare group tag (policy): TRUE (and a status message) if tag is one. */
static gboolean policy_refuses(const char* tag) {
    const char* g = policy_bare_group(A.policy, tag);
    if (!g)
        return FALSE;
    status("\"%s\" is a group (tagging policy): add a tag under it, such as %s/\u2026", g, g);
    return TRUE;
}

/* A set edit is queued or running: tag edits would race with it. */
static gboolean busy_set_job(void) {
    return A.set_jobs > 0;
}

static void queue_add(Job* j);
static void queue_dialog(void);
static void update_trash_buttons(void);

static void recent_note(const char* name);
/* Add and remove tags on every selected photo, in the background; with hide, take off any other reason to hide too. */
static void set_apply(GPtrArray* adds_in, GPtrArray* removes, gboolean hide) {
    if (ro_refuse())
        return;
    GPtrArray* adds = NULL;
    if (adds_in) { /* group tags on their own are refused */
        adds = g_ptr_array_new();
        for (guint i = 0; i < adds_in->len; i++)
            if (!policy_refuses(adds_in->pdata[i]))
                g_ptr_array_add(adds, adds_in->pdata[i]);
    }
    if ((!adds || !adds->len) && (!removes || !removes->len) && !hide) {
        if (adds)
            g_ptr_array_free(adds, TRUE);
        return;
    }
    for (guint i = 0; adds && i < adds->len; i++)
        recent_note(adds->pdata[i]);
    flush();
    Job* j   = g_new0(Job, 1);
    j->kind  = JOB_SET;
    j->hide  = hide;
    j->paths = g_ptr_array_new_with_free_func(g_free);
    for (long i = 0; i < (long)A.pl->n; i++)
        if (A.sel[i])
            g_ptr_array_add(j->paths, g_strdup(A.pl->paths[i]));
    j->total   = j->paths->len;
    j->adds    = g_ptr_array_new_with_free_func(g_free);
    j->removes = g_ptr_array_new_with_free_func(g_free);
    if (adds)
        for (guint i = 0; i < adds->len; i++)
            g_ptr_array_add(j->adds, g_strdup(adds->pdata[i]));
    if (removes)
        for (guint i = 0; i < removes->len; i++)
            g_ptr_array_add(j->removes, g_strdup(removes->pdata[i]));
    GString* d = g_string_new(NULL);
    for (guint i = 0; i < j->adds->len; i++)
        g_string_append_printf(d, "%s+%s", d->len ? ", " : "", (char*)j->adds->pdata[i]);
    for (guint i = 0; i < j->removes->len; i++)
        g_string_append_printf(d, "%s\u2212%s", d->len ? ", " : "", (char*)j->removes->pdata[i]);
    if (hide && !j->adds->len)
        g_string_append_printf(d, "%s\u2212Hide", d->len ? ", " : "");
    j->desc = g_strdup_printf("tags %s on %ld photos", d->str, j->total);
    g_string_free(d, TRUE);
    if (adds)
        g_ptr_array_free(adds, TRUE);
    A.set_jobs++;
    queue_add(j);
}

/* Add (or remove) one tag on the whole set. */
static void set_apply_one(const char* name, gboolean add) {
    GPtrArray* one = g_ptr_array_new_with_free_func(g_free);
    g_ptr_array_add(one, g_strdup(name));
    if (add)
        set_apply(one, NULL, FALSE);
    else
        set_apply(NULL, one, FALSE);
    g_ptr_array_free(one, TRUE);
}

/* Apply logged renames newer than after_gen to the on-screen tags; TRUE if any changed. */
static gboolean apply_renames(int after_gen) {
    gboolean changed = FALSE;
    for (guint r = 0; r < A.renames->len; r++) {
        RenameRec* rr = &g_array_index(A.renames, RenameRec, r);
        if (rr->gen <= after_gen)
            continue;
        for (guint i = 0; i < A.tags->len;) {
            const char* t    = A.tags->pdata[i];
            const char* rest = tag_same(t, rr->old) ? "" : tag_under(t, rr->old);
            if (!rest) {
                i++;
                continue;
            }
            changed        = TRUE;
            char* nn       = g_strconcat(rr->new_name, rest, NULL);
            int   existing = tag_index(nn);
            if (existing >= 0 && existing != (int)i) {
                g_free(nn);
                g_ptr_array_remove_index(A.tags, i); /* merge into the one already there */
            }
            else {
                g_free(A.tags->pdata[i]);
                A.tags->pdata[i] = nn;
                i++;
            }
        }
    }
    return changed;
}

/* Add one typed or pasted tag to the on-screen photo, validating and fixing it. 1 if added. */
static int tag_add(const char* raw) {
    if (ro_refuse())
        return 0;
    if (no_target())
        return 0;
    if (busy_set_job()) {
        status("wait: the set edit is still running");
        return 0;
    }
    char* clean = tag_normalize(raw);
    if (!clean) {
        char* t = g_strstrip(g_strdup(raw));
        if (*t)
            status("not a valid tag: \"%s\"", t);
        g_free(t);
        return 0;
    }
    const char* rule = NULL;
    char*       rw   = policy_rewrite(A.policy, clean, photo_year(), &rule);
    if (rule) {
        g_free(clean);
        clean = rw;
    }
    else
        g_free(rw);
    char*       canon   = vocab_canon(clean);
    const char* use     = canon ? canon : clean;
    char*       trimmed = g_strstrip(g_strdup(raw));
    gboolean    fixed   = !rule && strcmp(trimmed, use) != 0;
    int         added   = 0;
    if (policy_refuses(use)) {
        g_free(trimmed);
        g_free(canon);
        g_free(clean);
        return 0;
    }
    if (rule)
        status("tagging policy: \"%s\" \u2192 \"%s\"", trimmed, use);
    if (tag_index(use) < 0) {
        g_ptr_array_add(A.tags, g_strdup(use));
        A.dirty = TRUE;
        if (counted())
            vocab_add(use);
        else
            vocab_touch(use);
        suggest_new(use);
        recent_note(use);
        refresh_tag_ui();
        added = 1;
    }
    if (fixed)
        status("fixed \"%s\" → \"%s\"", trimmed, use);
    g_free(trimmed);
    g_free(canon);
    g_free(clean);
    return added;
}

/* Add several comma-separated tags. */
static void tags_add_list(const char* text) {
    if (ro_refuse())
        return;
    if (no_target())
        return;
    char** parts = g_strsplit(text, ",", -1);
    if (set_mode()) { /* every selected photo gets them */
        GPtrArray* ad = g_ptr_array_new_with_free_func(g_free);
        for (char** p = parts; *p; p++) {
            char* clean = tag_normalize(*p);
            if (!clean) {
                char* t = g_strstrip(g_strdup(*p));
                if (*t)
                    status("not a valid tag: \"%s\"", t);
                g_free(t);
                continue;
            }
            char*       canon = vocab_canon(clean);
            const char* use   = canon ? canon : clean;
            gboolean    dup   = FALSE;
            for (guint i = 0; i < ad->len; i++)
                dup |= tag_same(ad->pdata[i], use);
            if (!dup)
                g_ptr_array_add(ad, g_strdup(use));
            g_free(canon);
            g_free(clean);
        }
        g_strfreev(parts);
        set_apply(ad, NULL, FALSE);
        g_ptr_array_free(ad, TRUE);
        return;
    }
    for (char** p = parts; *p; p++)
        tag_add(*p);
    g_strfreev(parts);
}

/* Remove a tag from the on-screen photo. */
static void tag_remove(const char* name) {
    if (ro_refuse())
        return;
    if (no_target())
        return;
    if (busy_set_job()) {
        status("wait: the set edit is still running");
        return;
    }
    int i = tag_index(name);
    if (i < 0)
        return;
    if (counted())
        vocab_remove(A.tags->pdata[i]);
    g_ptr_array_remove_index(A.tags, i);
    A.dirty = TRUE;
    refresh_tag_ui();
}

/* Toggle by name. */
static void tag_toggle(const char* name) {
    if (ro_refuse())
        return;
    if (no_target())
        return;
    if (set_mode()) {
        set_apply_one(name, set_state(name) != 2);
        return;
    }
    if (tag_index(name) >= 0)
        tag_remove(name);
    else
        tag_add(name);
}

/* Show "a | b | c" as lines ending in the bar: "a |", "b |", "c". */
static char* comment_wrap(const char* t) {
    GString* g = g_string_new(NULL);
    for (const char* p = t; *p;) {
        if (!strncmp(p, " | ", 3)) {
            g_string_append(g, " |\n");
            p += 3;
        }
        else
            g_string_append_c(g, *p++);
    }
    return g_string_free(g, FALSE);
}

/* Undo comment_wrap: a bar at the end of a line goes back to " | ". */
static char* comment_unwrap(const char* t) {
    GString* g = g_string_new(NULL);
    for (const char* p = t; *p;) {
        if (!strncmp(p, " |\n", 3)) {
            g_string_append(g, " | ");
            p += 3;
        }
        else
            g_string_append_c(g, *p++);
    }
    return g_string_free(g, FALSE);
}

/* Comment text from the box, stripped, capped. g_free it. */
static char* comment_text(void) {
    GtkTextIter i0;
    GtkTextIter i1;
    gtk_text_buffer_get_bounds(A.comment_buf, &i0, &i1);
    char* raw = gtk_text_buffer_get_text(A.comment_buf, &i0, &i1, FALSE);
    char* t   = comment_unwrap(raw);
    g_free(raw);
    g_strstrip(t);
    if (strlen(t) > 4000) {
        char* e = g_utf8_find_prev_char(t, t + 4000);
        if (e)
            *e = 0;
    }
    return t;
}

/* Write pending tag, comment and date edits to disk. */
static void     date_refresh(const char* path);
static void     info_refresh(const char* path);
static gboolean photo_hidden(const char* path);
static long     step(long idx, long d);
static long     shown_near(long idx);
static void     hidden_changed(void);
static gboolean hidden_sync(gpointer d);
static void     filter_compute(void);
static void     name_sync(long idx, gboolean typed);

/* Where path is now, if it was moved this run (call with write_lock held). */
static const char* moved_to(const char* path) {
    for (int hops = 0; moved && hops < 20; hops++) {
        const char* n = g_hash_table_lookup(moved, path);
        if (!n)
            break;
        path = n;
    }
    return path;
}

static void flush(void) {
    if (A.read_only) { /* nothing is ever written */
        A.dirty      = FALSE;
        A.meta_dirty = FALSE;
        A.rate_dirty = FALSE;
        return;
    }
    if (A.cmt_gen_set)
        comment_commit(); /* quitting, or anything that saves, takes the comment typed for a set too */
    if (A.cur < 0 || (!A.dirty && !A.meta_dirty && !A.rate_dirty))
        return;
    apply_renames(A.loaded_gen);
    A.loaded_gen = A.rename_gen;
    char* cm     = NULL;
    char* dt     = NULL;
    if (A.meta_dirty) {
        cm          = comment_text();
        char* typed = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(A.date_entry))));
        if (!*typed) {
            dt = g_strdup("");
        }
        else if (!(dt = date_normalize(typed))) {
            status("date \"%s\" not valid: not saved (use YYYY-MM-DD, 1/2/26, Mar 13 1961 ...)", typed);
            dt = g_strdup(A.orig_date ? A.orig_date : "");
        }
        g_free(typed);
    }
    char err[160] = "";
    g_mutex_lock(&write_lock);
    int rc = xmp_write_rated(moved_to(A.pl->paths[A.cur]),
                             (char**)A.tags->pdata,
                             A.dirty ? (int)A.tags->len : -1,
                             cm,
                             dt,
                             A.meta_dirty,
                             A.rate_dirty ? A.rating : XMP_RATING_KEEP,
                             err,
                             sizeof err);
    g_mutex_unlock(&write_lock);
    if (rc == 0) {
        if (A.meta_dirty) {
            date_refresh(A.pl->paths[A.cur]);
            name_sync(A.cur, dt && *dt);
        }
        else
            info_refresh(A.pl->paths[A.cur]);
        A.dirty      = FALSE;
        A.meta_dirty = FALSE;
        A.rate_dirty = FALSE;
        tagcache_drop(A.cur);
    }
    else
        status("SAVE FAILED: %s", err);
    g_free(cm);
    g_free(dt);
}

/* Remove every child of a container. */
static void clear_children(GtkWidget* c) {
    GList* l = gtk_container_get_children(GTK_CONTAINER(c));
    for (GList* i = l; i; i = i->next)
        gtk_widget_destroy(i->data);
    g_list_free(l);
}

/* Chip click: drop that tag. */
static void on_chip(GtkButton* b, gpointer d) {
    const char* t = g_object_get_data(G_OBJECT(b), "tag");
    if (set_mode()) {
        set_apply_one(t, set_state(t) != 2);
        return;
    } /* all: remove; some: add to the rest */
    tag_remove(t);
}

/* Suggestion toggle click. */
static void on_sug(GtkToggleButton* b, gpointer d) {
    if (A.updating)
        return;
    tag_toggle(g_object_get_data(G_OBJECT(b), "tag"));
}

/* Plain button that never steals keyboard focus. */
static GtkWidget* nofocus(GtkWidget* w) {
    gtk_widget_set_can_focus(w, FALSE);
    gtk_widget_set_focus_on_click(w, FALSE);
    return w;
}

/* Button that joins the Tab chain but does not take focus when clicked. */
static GtkWidget* focusable(GtkWidget* w) {
    gtk_widget_set_can_focus(w, TRUE);
    gtk_widget_set_focus_on_click(w, FALSE);
    return w;
}

/* Keyboard focus back to the image (or the grid). */
static void focus_main(void) {
    if (!A.grid_mode && player_active(A.player))
        gtk_widget_grab_focus(player_widget(A.player));
    else
        gtk_widget_grab_focus(A.grid_mode ? A.grid_area : A.canvas);
}

/* Empty the Add Tags box (when moving to another image). */
static void pop_close(void);

static void clear_add_box(void) {
    if (!A.entry)
        return;
    pop_close();
    A.entry_guard = TRUE;
    gtk_entry_set_text(GTK_ENTRY(A.entry), "");
    A.entry_guard    = FALSE;
    A.entry_prev_len = 0;
    if (A.lbl_match)
        gtk_label_set_text(GTK_LABEL(A.lbl_match), "");
}

static void start_rename(const char* oldname, const char* newname);

/* Ask for the corrected tag text, then rename in every photo. */
static void edit_tag(const char* old_in) {
    if (ro_refuse())
        return;
    char*      old = g_strdup(old_in); /* the button that owns old_in may be rebuilt meanwhile */
    GtkWidget* dlg = gtk_dialog_new_with_buttons("Edit tag",
                                                 GTK_WINDOW(A.win),
                                                 GTK_DIALOG_MODAL,
                                                 "Cancel",
                                                 GTK_RESPONSE_CANCEL,
                                                 "Change in all photos",
                                                 GTK_RESPONSE_OK,
                                                 NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget* box = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_box_set_spacing(GTK_BOX(box), 8);
    char* msg = g_strdup_printf(
        "Correct the spelling or case of \"%s\".\n"
        "The change is applied to every photo that has this tag,\n"
        "and to every tag beneath it in the hierarchy (%s/…).",
        old,
        old);
    gtk_container_add(GTK_CONTAINER(box), gtk_label_new(msg));
    g_free(msg);
    GtkWidget* e = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e), old);
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    gtk_widget_set_size_request(e, 380, -1);
    gtk_container_add(GTK_CONTAINER(box), e);
    gtk_widget_show_all(dlg);
    gtk_editable_select_region(GTK_EDITABLE(e), 0, -1);
    int   resp = gtk_dialog_run(GTK_DIALOG(dlg));
    char* text = g_strdup(gtk_entry_get_text(GTK_ENTRY(e)));
    gtk_widget_destroy(dlg);
    if (resp == GTK_RESPONSE_OK) {
        char* clean = tag_normalize(text);
        if (clean) {
            char* sy = policy_synonym(A.policy, clean, NULL);
            g_free(clean);
            clean = sy;
        }
        if (!clean) {
            status("not a valid tag: \"%s\"", text);
        }
        else if (strcmp(clean, old) != 0 && policy_bare_group(A.policy, clean) && !policy_bare_group(A.policy, old)) {
            status("cannot rename to \"%s\": it is a group (tagging policy); rename to a tag under it", clean);
        }
        else if (strcmp(clean, old) != 0) {
            gboolean go    = TRUE;
            char*    other = vocab_canon(clean);
            if (other && !tag_same(other, old)) {
                GtkWidget* q = gtk_message_dialog_new(GTK_WINDOW(A.win),
                                                      GTK_DIALOG_MODAL,
                                                      GTK_MESSAGE_QUESTION,
                                                      GTK_BUTTONS_YES_NO,
                                                      "\"%s\" already exists. Merge \"%s\" into it?",
                                                      other,
                                                      old);
                go           = gtk_dialog_run(GTK_DIALOG(q)) == GTK_RESPONSE_YES;
                gtk_widget_destroy(q);
                if (go) {
                    g_free(clean);
                    clean = g_strdup(other);
                }
            }
            g_free(other);
            if (go)
                start_rename(old, clean);
        }
        g_free(clean);
    }
    g_free(text);
    g_free(old);
}

/* Menu: Edit. */
static void on_menu_edit(GtkMenuItem* m, gpointer tag) {
    edit_tag(tag);
}

/* Menu: remove from this photo. */
static void on_menu_remove(GtkMenuItem* m, gpointer tag) {
    if (set_mode())
        set_apply_one(tag, FALSE);
    else
        tag_remove(tag);
}

/* Menu: add to every selected photo. */
static void on_menu_addall(GtkMenuItem* m, gpointer tag) {
    set_apply_one(tag, TRUE);
}

/* Right-click on a tag button: Edit / Remove menu. */
static gboolean on_tag_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->button != 3 || A.read_only)
        return FALSE;
    char*      tag  = g_strdup(g_object_get_data(G_OBJECT(w), "tag"));
    GtkWidget* menu = gtk_menu_new();
    g_object_set_data_full(G_OBJECT(menu), "tag", tag, g_free);
    char*      l1 = g_strdup_printf("Edit \"%s\" in all photos…", tag);
    GtkWidget* i1 = gtk_menu_item_new_with_label(l1);
    char*      l2 = set_mode() ? g_strdup_printf("Remove from all %ld selected photos", A.sel_n)
                               : g_strdup("Remove from this photo");
    GtkWidget* i2 = gtk_menu_item_new_with_label(l2);
    g_free(l2);
    g_free(l1);
    g_signal_connect(i1, "activate", G_CALLBACK(on_menu_edit), tag);
    g_signal_connect(i2, "activate", G_CALLBACK(on_menu_remove), tag);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), i1);
    if (set_mode() && set_state(tag) != 2) {
        char*      l3 = g_strdup_printf("Add to all %ld selected photos", A.sel_n);
        GtkWidget* i3 = gtk_menu_item_new_with_label(l3);
        g_free(l3);
        g_signal_connect(i3, "activate", G_CALLBACK(on_menu_addall), tag);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), i3);
    }
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), i2);
    gtk_widget_show_all(menu);
    g_signal_connect(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent*)e);
    return TRUE;
}

static GtkWidget* flow(void);
static void       layout_chips(void);
static void       layout_sug(void);

typedef struct {
    char*      name; /* top-level part, "" for flat tags */
    GPtrArray* idx;  /* indices into the names array (GUINT_TO_POINTER) */
} Group;

/* Free a Group. */
static void group_free(gpointer p) {
    Group* g = p;
    g_free(g->name);
    g_ptr_array_free(g->idx, TRUE);
    g_free(g);
}

/* Order groups: flat first, then alphabetical ignoring case. */
static int group_cmp(gconstpointer a, gconstpointer b) {
    const Group* x = *(Group* const*)a;
    const Group* y = *(Group* const*)b;
    if (!*x->name || !*y->name)
        return (*x->name ? 1 : 0) - (*y->name ? 1 : 0);
    char* fx = tag_fold(x->name);
    char* fy = tag_fold(y->name);
    int   r  = g_utf8_collate(fx, fy);
    g_free(fx);
    g_free(fy);
    return r;
}

/* Find or create the group with this (case-insensitive) name. */
static Group* group_for(GHashTable* by, GPtrArray* out, const char* top) {
    char*  key = tag_fold(top);
    Group* g   = g_hash_table_lookup(by, key);
    if (!g) {
        g       = g_new0(Group, 1);
        g->name = g_strdup(top);
        g->idx  = g_ptr_array_new();
        g_hash_table_insert(by, key, g);
        g_ptr_array_add(out, g);
    }
    else {
        g_free(key);
    }
    return g;
}

/* Split names into groups by their first path part. A flat tag that is also a parent joins its group. */
static GPtrArray* build_groups(GPtrArray* names) {
    GHashTable* by  = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray*  out = g_ptr_array_new_with_free_func(group_free);
    for (guint i = 0; i < names->len; i++) { /* hierarchical tags first */
        const char* t  = names->pdata[i];
        const char* sl = strchr(t, '/');
        if (!sl)
            continue;
        char* top = g_strndup(t, sl - t);
        g_ptr_array_add(group_for(by, out, top)->idx, GUINT_TO_POINTER(i));
        g_free(top);
    }
    for (guint i = 0; i < names->len; i++) { /* then flat ones */
        const char* t = names->pdata[i];
        if (strchr(t, '/'))
            continue;
        char*  key = tag_fold(t);
        Group* g   = g_hash_table_lookup(by, key);
        g_free(key);
        if (g)
            g_ptr_array_insert(g->idx, 0, GUINT_TO_POINTER(i)); /* the parent itself, first */
        else
            g_ptr_array_add(group_for(by, out, "")->idx, GUINT_TO_POINTER(i));
    }
    g_hash_table_destroy(by);
    g_ptr_array_sort(out, group_cmp);
    return out;
}

/* Label text of tag t inside group g: the part below the group name. */
static const char* tag_rest(const Group* g, const char* t) {
    if (!*g->name)
        return t;
    size_t n = strlen(g->name);
    return (t[n] == '/' && !strncasecmp(t, g->name, n)) ? t + n + 1 : t;
}

/* Collapse key for a group in mode 0 (chips) or 1 (suggestions). */
static char* coll_key(int mode, const char* name) {
    char* f = tag_fold(name);
    char* k = g_strdup_printf("%c:%s", mode == 1 ? 's' : 'c', f);
    g_free(f);
    return k;
}

/* Group header click: collapse or expand. */
static void on_group(GtkButton* b, gpointer d) {
    int   mode = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "mode"));
    char* k    = coll_key(mode, g_object_get_data(G_OBJECT(b), "group"));
    if (g_hash_table_contains(A.collapsed, k))
        g_hash_table_remove(A.collapsed, k);
    else
        g_hash_table_add(A.collapsed, g_strdup(k));
    g_free(k);
    if (mode == 1)
        layout_sug();
    else
        layout_chips();
}

/* Right-click on a group header: edit the parent tag everywhere. */
static gboolean on_group_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->button != 3)
        return FALSE;
    char*      name = g_strdup(g_object_get_data(G_OBJECT(w), "group"));
    GtkWidget* menu = gtk_menu_new();
    g_object_set_data_full(G_OBJECT(menu), "tag", name, g_free);
    char*      l = g_strdup_printf("Edit \"%s\" and everything under it in all photos…", name);
    GtkWidget* i = gtk_menu_item_new_with_label(l);
    g_free(l);
    g_signal_connect(i, "activate", G_CALLBACK(on_menu_edit), name);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), i);
    gtk_widget_show_all(menu);
    g_signal_connect(menu, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), (GdkEvent*)e);
    return TRUE;
}

/* A long label on button b may be cut short with "…" when space is tight (its tooltip has the full name). */
static void shrinkable(GtkWidget* b) {
    GtkWidget* l = gtk_bin_get_child(GTK_BIN(b));
    if (GTK_IS_LABEL(l)) {
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_label_set_width_chars(GTK_LABEL(l), 6);
    }
}

/* One tag button in the grouped view. */
static GtkWidget* tag_button(int mode, guint i, const char* full, const char* base) {
    GtkWidget* b;
    if (mode == 2) { /* a tag across the selected set: ✕ when all have it, + (count) when only some */
        int   st  = set_state(full);
        char* lab = A.read_only ? g_strdup_printf("%s  (%d/%ld)", base, set_count(full), A.sinfo ? A.sinfo->total : 0L)
                    : st == 2
                        ? g_strdup_printf("%s  ✕", base)
                        : g_strdup_printf("%s  (%d/%ld)  +", base, set_count(full), A.sinfo ? A.sinfo->total : 0L);
        b         = focusable(gtk_button_new_with_label(lab));
        g_free(lab);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "chip");
        if (st != 2)
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "part");
        if (A.read_only)
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "ro");
        gtk_widget_set_tooltip_text(b,
                                    A.read_only ? (st == 2 ? "On every selected photo" : "On some selected photos")
                                    : st == 2   ? "On every selected photo. Click: remove from all"
                                                : "On some selected photos. Click: add to the rest");
        g_signal_connect(b, "clicked", G_CALLBACK(on_chip), NULL);
    }
    else if (mode == 0) {
        char* lab = A.read_only ? g_strdup(base) : g_strdup_printf("%s  ✕", base);
        b         = focusable(gtk_button_new_with_label(lab));
        g_free(lab);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "chip");
        if (A.read_only)
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "ro");
        if (policy_bare_group(A.policy, full)) {
            char* tt = g_strdup_printf(
                "%s\n"
                "A group tag on its own (tagging policy): replace it with a tag under it. "
                "It stays until you remove or edit it.",
                full);
            gtk_widget_set_tooltip_text(b, tt);
            g_free(tt);
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "warn");
        }
        else
            gtk_widget_set_tooltip_text(b, full);
        g_signal_connect(b, "clicked", G_CALLBACK(on_chip), NULL);
    }
    else {
        b = focusable(gtk_toggle_button_new_with_label(base));
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "sug");
        gtk_widget_set_tooltip_text(b, full);
        g_signal_connect(b, "toggled", G_CALLBACK(on_sug), NULL);
        A.sug_btn[i] = b;
    }
    g_object_set_data_full(G_OBJECT(b), "tag", g_strdup(full), g_free);
    g_object_set_data_full(G_OBJECT(b), "base", g_strdup(base), g_free);
    g_object_set_data(G_OBJECT(b), "i", GUINT_TO_POINTER(i));
    g_object_set_data_full(G_OBJECT(b), "fkey", g_strdup_printf("t:%s", full), g_free);
    g_signal_connect(b, "button-press-event", G_CALLBACK(on_tag_press), NULL);
    shrinkable(b);
    return b;
}

/* Add a button to a flow box; the flow box's own wrapper must not take Tab focus. */
static void flow_add(GtkWidget* f, GtkWidget* b) {
    gtk_flow_box_insert(GTK_FLOW_BOX(f), b, -1);
    gtk_widget_set_can_focus(gtk_widget_get_parent(b), FALSE);
}

/* Draw names into box, grouped by hierarchy, in columns (A.ncols for suggestions, A.ccols for chips). */
typedef struct {
    const char* key;
    GtkWidget*  found;
} FindKey;

/* Find the widget carrying a given "fkey". */
static void find_key_cb(GtkWidget* w, gpointer d) {
    FindKey* f = d;
    if (f->found)
        return;
    const char* k = g_object_get_data(G_OBJECT(w), "fkey");
    if (k && !strcmp(k, f->key)) {
        f->found = w;
        return;
    }
    if (GTK_IS_CONTAINER(w))
        gtk_container_forall(GTK_CONTAINER(w), find_key_cb, d);
}

static void render_groups(GtkWidget* box, GPtrArray* names, int mode) {
    char*      fkey = NULL; /* keep keyboard focus on the same tag across the rebuild */
    GtkWidget* fw   = A.win ? gtk_window_get_focus(GTK_WINDOW(A.win)) : NULL;
    if (fw && gtk_widget_is_ancestor(fw, box)) {
        const char* k = g_object_get_data(G_OBJECT(fw), "fkey");
        if (k)
            fkey = g_strdup(k);
    }
    clear_children(box);
    GPtrArray* groups = build_groups(names);
    GtkWidget* cols   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(cols), TRUE);
    GtkWidget* colv[8];
    int        weight[8] = {0};
    int        ncols     = mode == 1 ? A.ncols : A.ccols;
    for (int c = 0; c < ncols; c++) {
        colv[c] = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
        gtk_widget_set_valign(colv[c], GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(cols), colv[c], TRUE, TRUE, 0);
    }
    gboolean any_cols = FALSE;
    for (guint gi = 0; gi < groups->len; gi++) {
        Group* g = groups->pdata[gi];
        if (!*g->name) { /* flat tags across the full width */
            GtkWidget* f = flow();
            if (mode == 1)
                gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(f), MINCOLS);
            for (guint k = 0; k < g->idx->len; k++) {
                guint i = GPOINTER_TO_UINT(g->idx->pdata[k]);
                flow_add(f, tag_button(mode, i, names->pdata[i], names->pdata[i]));
            }
            gtk_box_pack_start(GTK_BOX(box), f, FALSE, FALSE, 0);
            continue;
        }
        any_cols      = TRUE;
        char*    key  = coll_key(mode, g->name);
        gboolean coll = g_hash_table_contains(A.collapsed, key);
        g_free(key);
        GtkWidget* gv = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
        char*      hl = g_strdup_printf("%s %s  (%u)", coll ? "▸" : "▾", g->name, g->idx->len);
        GtkWidget* h  = focusable(gtk_button_new_with_label(hl));
        g_free(hl);
        shrinkable(h);
        gtk_widget_set_halign(h, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(h), "grp");
        gtk_widget_set_tooltip_text(h, "Click: collapse / expand");
        g_object_set_data_full(G_OBJECT(h), "group", g_strdup(g->name), g_free);
        g_object_set_data(G_OBJECT(h), "mode", GINT_TO_POINTER(mode));
        g_object_set_data_full(G_OBJECT(h), "fkey", g_strdup_printf("g:%s", g->name), g_free);
        g_signal_connect(h, "clicked", G_CALLBACK(on_group), NULL);
        g_signal_connect(h, "button-press-event", G_CALLBACK(on_group_press), NULL);
        gtk_box_pack_start(GTK_BOX(gv), h, FALSE, FALSE, 0);
        if (!coll) {
            GtkWidget* f = flow();
            for (guint k = 0; k < g->idx->len; k++) {
                guint       i    = GPOINTER_TO_UINT(g->idx->pdata[k]);
                const char* full = names->pdata[i];
                flow_add(f, tag_button(mode, i, full, tag_rest(g, full)));
            }
            gtk_box_pack_start(GTK_BOX(gv), f, FALSE, FALSE, 0);
        }
        int w    = 1 + (coll ? 0 : (int)g->idx->len / 2 + 1);
        int best = 0;
        for (int c = 1; c < ncols; c++)
            if (weight[c] < weight[best])
                best = c;
        weight[best] += w;
        gtk_box_pack_start(GTK_BOX(colv[best]), gv, FALSE, FALSE, 0);
    }
    if (any_cols)
        gtk_box_pack_start(GTK_BOX(box), cols, FALSE, FALSE, 0);
    else
        gtk_widget_destroy(cols);
    g_ptr_array_free(groups, TRUE);
    gtk_widget_show_all(box);
    if (fkey) {
        FindKey f = {fkey, NULL};
        find_key_cb(box, &f);
        if (f.found)
            gtk_widget_grab_focus(f.found);
        else
            focus_main();
        g_free(fkey);
    }
}

/* Sync suggestion buttons (checked state, check mark, partial mark) with the tags on screen or the set. */
static void sync_sug(void) {
    A.updating  = TRUE;
    gboolean sm = set_mode();
    for (int i = 0; i < NSUG; i++) {
        if (!A.sug_btn[i])
            continue;
        const char* t    = g_object_get_data(G_OBJECT(A.sug_btn[i]), "tag");
        const char* base = g_object_get_data(G_OBJECT(A.sug_btn[i]), "base");
        int         st   = sm ? set_state(t) : (tag_index(t) >= 0 ? 2 : 0);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.sug_btn[i]), st == 2);
        GtkStyleContext* sc = gtk_widget_get_style_context(A.sug_btn[i]);
        if (st == 1)
            gtk_style_context_add_class(sc, "part");
        else
            gtk_style_context_remove_class(sc, "part");
        char* num = i < 10 ? g_strdup_printf("%d ", (i + 1) % 10) : g_strdup("");
        char* lab = g_strdup_printf("%s%s%s", st == 2 ? "✓ " : st == 1 ? "◐ " : "", num, base);
        gtk_button_set_label(GTK_BUTTON(A.sug_btn[i]), lab);
        shrinkable(A.sug_btn[i]); /* setting the label made a new GtkLabel */
        g_free(lab);
        g_free(num);
    }
    A.updating = FALSE;
}

/* Rebuild the photo's tag buttons. */
static void layout_chips(void) {
    if (set_mode()) {
        if (A.sinfo) {
            render_groups(A.cur_box, A.sinfo->names, 2);
        }
        else {
            clear_children(A.cur_box);
            GtkWidget* l = gtk_label_new("reading the selected photos' tags…");
            gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim");
            gtk_widget_set_halign(l, GTK_ALIGN_START);
            gtk_box_pack_start(GTK_BOX(A.cur_box), l, FALSE, FALSE, 0);
            gtk_widget_show(l);
        }
        return;
    }
    render_groups(A.cur_box, A.tags, 0);
    if (!A.tags->len) {
        GtkWidget* l = gtk_label_new("(no tags)");
        gtk_style_context_add_class(gtk_widget_get_style_context(l), "dim");
        gtk_widget_set_halign(l, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(A.cur_box), l, FALSE, FALSE, 0);
        gtk_widget_show(l);
    }
}

/* Rebuild the suggestion buttons from A.sug. */
static void layout_sug(void) {
    memset(A.sug_btn, 0, sizeof A.sug_btn);
    if (A.sug)
        render_groups(A.sug_box, A.sug, 1);
    sync_sug();
}

/* Position of name in the recent list, or -1. */
static int recent_pos(const char* name) {
    for (guint i = 0; i < A.recent->len; i++)
        if (tag_same(A.recent->pdata[i], name))
            return (int)i;
    return -1;
}

/*
 * A tag was just used: it moves to the front of the recent list (shown from the next photo on) and gets a key
 * 1..9, 0 if it has none. Keys are sticky: a tag keeps its key while it is in use; only when all ten are taken
 * does a new tag take the key of the keyed tag used longest ago (one that has left the list first).
 */
static void recent_note(const char* name) {
    int at = recent_pos(name);
    if (at >= 0)
        g_ptr_array_remove_index(A.recent, at);
    g_ptr_array_insert(A.recent, 0, g_strdup(name));
    if (A.recent->len > NREC)
        g_ptr_array_set_size(A.recent, NREC);
    A.rec_dirty = TRUE;
    for (int k = 0; k < 10; k++)
        if (A.rec_key[k] && tag_same(A.rec_key[k], name))
            return; /* keeps its key */
    int slot = -1;
    for (int k = 0; k < 10 && slot < 0; k++)
        if (!A.rec_key[k])
            slot = k;
    if (slot < 0) { /* all taken: the keyed tag used longest ago gives its key up */
        int worst = -1;
        for (int k = 0; k < 10; k++) {
            int p = recent_pos(A.rec_key[k]);
            if (p < 0)
                p = NREC + 1; /* gone from the list: oldest of all */
            if (p > worst) {
                worst = p;
                slot  = k;
            }
        }
    }
    g_free(A.rec_key[slot]);
    A.rec_key[slot] = g_strdup(name);
}

/* Recent-tag button click. */
static void on_rec(GtkToggleButton* b, gpointer d) {
    if (A.updating)
        return;
    tag_toggle(g_object_get_data(G_OBJECT(b), "tag"));
}

/* One recent-tag button; key is 0..9 for keys 1..9, 0, or -1. */
static GtkWidget* rec_button(const char* tag, int key) {
    GtkWidget* b = focusable(gtk_toggle_button_new_with_label(tag));
    gtk_style_context_add_class(gtk_widget_get_style_context(b), "sug");
    g_object_set_data_full(G_OBJECT(b), "tag", g_strdup(tag), g_free);
    g_object_set_data(G_OBJECT(b), "key", GINT_TO_POINTER(key));
    g_object_set_data_full(G_OBJECT(b), "fkey", g_strdup_printf("r:%s", tag), g_free);
    g_signal_connect(b, "toggled", G_CALLBACK(on_rec), NULL);
    g_signal_connect(b, "button-press-event", G_CALLBACK(on_tag_press), NULL);
    shrinkable(b);
    if (key >= 0) {
        char* tt = g_strdup_printf(
            "%s\n"
            "key %d toggles it (the key stays with this tag)",
            tag,
            (key + 1) % 10);
        gtk_widget_set_tooltip_text(b, tt);
        g_free(tt);
    }
    else
        gtk_widget_set_tooltip_text(b, tag);
    flow_add(A.rec_box, b);
    return b;
}

/* Check marks on the recent buttons; rebuild the row first if the photo changed since tags were used.
 * Keyed tags come first in key order (1..9, 0), so they keep their places; then the others, newest first. */
static void sync_recent(void) {
    if (!A.rec_box)
        return;
    if (A.rec_dirty && A.cur != A.rec_cur) { /* never reorder under the mouse while working on one photo */
        A.rec_dirty = FALSE;
        clear_children(A.rec_box);
        memset(A.rec_btn, 0, sizeof A.rec_btn);
        memset(A.rec_kbtn, 0, sizeof A.rec_kbtn);
        int nb = 0;
        for (int k = 0; k < 10; k++)
            if (A.rec_key[k])
                A.rec_btn[nb++] = A.rec_kbtn[k] = rec_button(A.rec_key[k], k);
        for (guint i = 0; i < A.recent->len && nb < NREC; i++) {
            gboolean keyed = FALSE;
            for (int k = 0; k < 10; k++)
                keyed |= A.rec_key[k] && tag_same(A.rec_key[k], A.recent->pdata[i]);
            if (!keyed)
                A.rec_btn[nb++] = rec_button(A.recent->pdata[i], -1);
        }
        gtk_widget_show_all(A.rec_box);
        GtkWidget* rv = gtk_widget_get_parent(A.rec_box);
        if (nb)
            gtk_widget_show_all(rv);
        else
            gtk_widget_hide(rv);
    }
    A.rec_cur   = A.cur;
    A.updating  = TRUE;
    gboolean sm = set_mode();
    for (int i = 0; i < NREC && A.rec_btn[i]; i++) {
        const char* t   = g_object_get_data(G_OBJECT(A.rec_btn[i]), "tag");
        int         key = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(A.rec_btn[i]), "key"));
        int         st  = sm ? set_state(t) : (tag_index(t) >= 0 ? 2 : 0);
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.rec_btn[i]), st == 2);
        GtkStyleContext* sc = gtk_widget_get_style_context(A.rec_btn[i]);
        if (st == 1)
            gtk_style_context_add_class(sc, "part");
        else
            gtk_style_context_remove_class(sc, "part");
        char num[4] = "";
        if (key >= 0)
            g_snprintf(num, sizeof num, "%d ", (key + 1) % 10);
        char* lab = g_strdup_printf("%s%s%s", st == 2 ? "✓ " : st == 1 ? "◐ " : "", num, t);
        gtk_button_set_label(GTK_BUTTON(A.rec_btn[i]), lab);
        shrinkable(A.rec_btn[i]);
        g_free(lab);
    }
    A.updating = FALSE;
}

/* Copy of a tag array. */
static GPtrArray* copy_tags(GPtrArray* a) {
    GPtrArray* o = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < a->len; i++)
        g_ptr_array_add(o, g_strdup(a->pdata[i]));
    return o;
}

/* Does the photo have exactly the tags it had when first shown? */
static gboolean tags_match_orig(void) {
    if (!A.orig_tags)
        return TRUE;
    if (A.orig_tags->len != A.tags->len)
        return FALSE;
    for (guint i = 0; i < A.tags->len; i++) {
        gboolean f = FALSE;
        for (guint j = 0; j < A.orig_tags->len && !f; j++)
            f = tag_same(A.tags->pdata[i], A.orig_tags->pdata[j]);
        if (!f)
            return FALSE;
    }
    return TRUE;
}

/* In the grid with nothing selected there is nothing to edit. */
static gboolean no_target(void) {
    return A.cur < 0 || (A.grid_mode && A.sel_n == 0);
}

/* Light the Clear all / Undo / Reset buttons as appropriate. */
static void update_tag_buttons(void) {
    if (!A.btn_clear)
        return;
    if (A.panel)
        gtk_widget_set_sensitive(A.panel, !no_target());
    gboolean off = set_mode() || busy_set_job() || A.read_only;
    gtk_widget_set_sensitive(A.btn_clear, !off && A.tags->len > 0);
    gtk_widget_set_sensitive(A.btn_undo, !off && A.undo_tags != NULL);
    gtk_widget_set_sensitive(A.btn_reset, !off && !tags_match_orig());
}

/* Remove every tag from the photo, remembering them for Undo. */
static void clear_all_tags(void) {
    if (ro_refuse())
        return;
    if (set_mode() || !A.tags->len)
        return;
    GPtrArray* old = copy_tags(A.tags);
    for (guint i = 0; i < old->len; i++)
        tag_remove(old->pdata[i]);
    if (A.tags->len) {
        g_ptr_array_free(old, TRUE);
        return;
    } /* blocked */
    if (A.undo_tags)
        g_ptr_array_free(A.undo_tags, TRUE);
    A.undo_tags = old;
    update_tag_buttons();
    status("cleared %u tags: Undo brings them back", old->len);
}

/* Put back what Clear all removed. */
static void undo_clear(void) {
    if (ro_refuse())
        return;
    if (!A.undo_tags || set_mode())
        return;
    GPtrArray* u = A.undo_tags;
    A.undo_tags  = NULL;
    for (guint i = 0; i < u->len; i++)
        tag_add(u->pdata[i]);
    status("restored %u tags", u->len);
    g_ptr_array_free(u, TRUE);
    refresh_tag_ui();
}

/* Back to the tags the photo had when it was first shown. */
static void reset_tags(void) {
    if (ro_refuse())
        return;
    if (!A.orig_tags || set_mode())
        return;
    GPtrArray* cur = copy_tags(A.tags);
    for (guint i = 0; i < cur->len; i++) {
        gboolean keep = FALSE;
        for (guint j = 0; j < A.orig_tags->len && !keep; j++)
            keep = tag_same(cur->pdata[i], A.orig_tags->pdata[j]);
        if (!keep)
            tag_remove(cur->pdata[i]);
    }
    g_ptr_array_free(cur, TRUE);
    for (guint j = 0; j < A.orig_tags->len; j++)
        if (tag_index(A.orig_tags->pdata[j]) < 0)
            tag_add(A.orig_tags->pdata[j]);
    status("tags reset to how they were when this photo was shown");
    refresh_tag_ui();
}

/*
 *  -- Why a photo is hidden: a button for each reason (Hide/...), one reason at a time --
 */

/* 2: this is the reason the photo (or every selected photo) is hidden, 1: some selected photos have it, or it is not
 * the only reason, 0: no. */
static int hide_state(const char* tag) {
    int      st    = set_mode() ? set_state(tag) : no_target() ? 0 : tag_index(tag) >= 0 ? 2 : 0;
    gboolean other = FALSE;
    if (st < 2)
        return st;
    GPtrArray* t = set_mode() ? A.sinfo->names : A.tags;
    for (guint i = 0; i < t->len && !other; i++)
        other = tag_hide_reason(t->pdata[i]) && !tag_same(t->pdata[i], tag);
    return other ? 1 : 2;
}

/* A button's icon, drawn here like the rating's: r is half its height. */
static void draw_hide_icon(cairo_t* cr, int which, double cx, double cy, double r) {
    cairo_set_line_width(cr, MAX(1.2, r / 6));
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (which == 0) { /* a trashcan */
        cairo_move_to(cr, cx - r * 0.85, cy - r * 0.60);
        cairo_line_to(cr, cx + r * 0.85, cy - r * 0.60);
        cairo_move_to(cr, cx - r * 0.30, cy - r * 0.62);
        cairo_line_to(cr, cx - r * 0.30, cy - r * 0.95);
        cairo_line_to(cr, cx + r * 0.30, cy - r * 0.95);
        cairo_line_to(cr, cx + r * 0.30, cy - r * 0.62);
        cairo_move_to(cr, cx - r * 0.65, cy - r * 0.58);
        cairo_line_to(cr, cx - r * 0.50, cy + r * 0.95);
        cairo_line_to(cr, cx + r * 0.50, cy + r * 0.95);
        cairo_line_to(cr, cx + r * 0.65, cy - r * 0.58);
        for (int i = -1; i <= 1; i += 2) {
            cairo_move_to(cr, cx + i * r * 0.20, cy - r * 0.20);
            cairo_line_to(cr, cx + i * r * 0.17, cy + r * 0.55);
        }
        cairo_stroke(cr);
    }
    else if (which == 1) { /* two photos, one over the other */
        cairo_move_to(cr, cx - r * 0.45, cy + r * 0.35);
        cairo_line_to(cr, cx - r * 1.10, cy + r * 0.35);
        cairo_line_to(cr, cx - r * 1.10, cy - r * 0.85);
        cairo_line_to(cr, cx + r * 0.50, cy - r * 0.85);
        cairo_line_to(cr, cx + r * 0.50, cy - r * 0.35);
        cairo_rectangle(cr, cx - r * 0.45, cy - r * 0.35, r * 1.60, r * 1.20);
        cairo_stroke(cr);
        cairo_move_to(cr, cx - r * 0.20, cy + r * 0.60); /* a hill */
        cairo_line_to(cr, cx + r * 0.25, cy + r * 0.02);
        cairo_line_to(cr, cx + r * 0.75, cy + r * 0.60);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    else if (which == 2) { /* an ID card */
        cairo_rectangle(cr, cx - r * 1.15, cy - r * 0.80, r * 2.30, r * 1.60);
        cairo_stroke(cr);
        cairo_arc(cr, cx - r * 0.50, cy - r * 0.22, r * 0.24, 0, 2 * G_PI);
        cairo_fill(cr);
        cairo_arc(cr, cx - r * 0.50, cy + r * 0.48, r * 0.40, G_PI, 2 * G_PI);
        cairo_fill(cr);
        for (int i = -1; i <= 1; i++) {
            cairo_move_to(cr, cx + r * 0.20, cy + i * r * 0.36);
            cairo_line_to(cr, cx + r * (i == 1 ? 0.55 : 0.80), cy + i * r * 0.36);
        }
        cairo_stroke(cr);
    }
    else if (which == 3) { /* a blushing face */
        cairo_arc(cr, cx, cy, r * 0.98, 0, 2 * G_PI);
        cairo_stroke(cr);
        for (int i = -1; i <= 1; i += 2) {
            cairo_arc(cr, cx + i * r * 0.34, cy - r * 0.25, r * 0.13, 0, 2 * G_PI);
            cairo_fill(cr);
        }
        cairo_move_to(cr, cx - r * 0.22, cy + r * 0.50);
        cairo_line_to(cr, cx + r * 0.22, cy + r * 0.50);
        cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0.96, 0.45, 0.52);
        for (int i = -1; i <= 1; i += 2) {
            cairo_arc(cr, cx + i * r * 0.55, cy + r * 0.18, r * 0.23, 0, 2 * G_PI);
            cairo_fill(cr);
        }
    }
    else if (which == 4) { /* a briefcase */
        cairo_rectangle(cr, cx - r * 1.10, cy - r * 0.45, r * 2.20, r * 1.35);
        cairo_move_to(cr, cx - r * 0.42, cy - r * 0.45);
        cairo_line_to(cr, cx - r * 0.42, cy - r * 0.90);
        cairo_line_to(cr, cx + r * 0.42, cy - r * 0.90);
        cairo_line_to(cr, cx + r * 0.42, cy - r * 0.45);
        cairo_move_to(cr, cx - r * 1.10, cy + r * 0.12);
        cairo_line_to(cr, cx + r * 1.10, cy + r * 0.12);
        cairo_stroke(cr);
    }
    else if (which == 5) { /* a person, struck out: not family */
        cairo_arc(cr, cx, cy - r * 0.42, r * 0.36, 0, 2 * G_PI);
        cairo_new_sub_path(cr);
        cairo_arc(cr, cx, cy + r * 0.90, r * 0.68, G_PI, 2 * G_PI);
        cairo_stroke(cr);
        cairo_move_to(cr, cx - r * 0.95, cy + r * 0.90);
        cairo_line_to(cr, cx + r * 0.95, cy - r * 0.90);
        cairo_stroke(cr);
    }
    else { /* a closed eye */
        cairo_move_to(cr, cx - r * 1.10, cy - r * 0.25);
        cairo_curve_to(cr, cx - r * 0.50, cy + r * 0.50, cx + r * 0.50, cy + r * 0.50, cx + r * 1.10, cy - r * 0.25);
        for (int i = -1; i <= 1; i++) { /* lashes */
            cairo_move_to(cr, cx + i * r * 0.55, cy + r * (i ? 0.20 : 0.32));
            cairo_line_to(cr, cx + i * r * 0.80, cy + r * (i ? 0.62 : 0.80));
        }
        cairo_stroke(cr);
    }
}

/* Paint a button's icon: white on a lit button. */
static gboolean on_hide_draw(GtkWidget* w, cairo_t* cr, gpointer d) {
    int    which = GPOINTER_TO_INT(d);
    int    vw    = gtk_widget_get_allocated_width(w);
    int    vh    = gtk_widget_get_allocated_height(w);
    double c     = hide_state(HIDES[which].tag) ? 1.0 : 0.38;
    cairo_set_source_rgb(cr, c, c, c);
    draw_hide_icon(cr, which, vw / 2.0, vh / 2.0, vh * 0.40);
    return FALSE;
}

/* Light the button of the reason the photo is hidden for. */
static void hide_sync(void) {
    for (int i = 0; i < NHIDE && A.btn_hide[i]; i++) {
        GtkStyleContext* sc = gtk_widget_get_style_context(A.btn_hide[i]);
        int              st = hide_state(HIDES[i].tag);
        gtk_style_context_remove_class(sc, "on");
        gtk_style_context_remove_class(sc, "part");
        if (st)
            gtk_style_context_add_class(sc, st == 2 ? "on" : "part");
        gtk_widget_queue_draw(A.btn_hide[i]);
    }
}

/* A reason clicked: it replaces any other the photo (or each selected photo) has; the one it has is taken off. */
static void on_hide_reason(GtkButton* b, gpointer d) {
    const char* tag = HIDES[GPOINTER_TO_INT(d)].tag;
    gboolean    off = hide_state(tag) == 2;
    if (ro_refuse() || no_target())
        return;
    if (set_mode()) {
        GPtrArray* one = g_ptr_array_new();
        if (!off)
            g_ptr_array_add(one, (gpointer)tag);
        set_apply(one, NULL, TRUE);
        g_ptr_array_free(one, TRUE);
        return;
    }
    if (busy_set_job()) {
        status("wait: the set edit is still running");
        return;
    }
    GPtrArray* old = copy_tags(A.tags);
    for (guint i = 0; i < old->len; i++)
        if (tag_hide_reason(old->pdata[i]) && (off || !tag_same(old->pdata[i], tag)))
            tag_remove(old->pdata[i]);
    g_ptr_array_free(old, TRUE);
    if (!off)
        tag_add(tag);
    if (off)
        status("no longer hidden");
    else if (A.show_hidden)
        status("hidden: %s", tag);
    else
        status("hidden: %s  (out of sight when you move on; click again to undo)", tag);
}

/* Redraw everything that shows the on-screen photo's tags. */
static void refresh_tag_ui(void) {
    gboolean sm = set_mode();
    if (A.lbl_tags_head) {
        char* h = sm && A.read_only ? g_strdup_printf("%ld IMAGES SELECTED", A.sel_n)
                  : sm
                      ? g_strdup_printf("%ld IMAGES SELECTED  (✕ all have it, + only some; click to make all)", A.sel_n)
                  : A.cur < 0   ? g_strdup("NO PHOTOS")
                  : no_target() ? g_strdup("SELECT ONE OR MORE IMAGES")
                  : A.read_only ? g_strdup("TAGS ON THIS PHOTO")
                                : g_strdup("TAGS ON THIS PHOTO  (click: remove, right-click: edit)");
        gtk_label_set_text(GTK_LABEL(A.lbl_tags_head), h);
        g_free(h);
    }
    if (A.date_entry) {
        gtk_widget_set_sensitive(A.date_entry, !(A.read_only && sm));
        gtk_widget_set_sensitive(A.comment_view, !(A.read_only && sm));
        if (A.lbl_cmt_set)
            gtk_widget_set_visible(A.lbl_cmt_set, sm && !A.read_only);
        gtk_entry_set_placeholder_text(GTK_ENTRY(A.date_entry), sm ? "date for all (Enter or Tab)" : "YYYY-MM-DD");
        gtk_widget_set_tooltip_text(
            A.date_entry,
            sm ? "Set the date of every selected photo: type it and press Enter or Tab. A part you "
                 "type replaces that part, a part you leave out stays: 2007 keeps month and "
                 "day, 2007-06 keeps the day, 2007-06-15 replaces all, 00 clears a part "
                 "(2007-00-00 leaves just the year)"
               : "YYYY, YYYY-MM or YYYY-MM-DD, or 1/2/26, Mar 13 1961 and the like (month/day/year; 13/1/26 is day "
                 "first), with an optional time");
    }
    layout_chips();
    hide_sync();
    sync_sug();
    sync_recent();
    update_tag_buttons();
}

/* Rebuild the suggestions from the vocabulary (hotkey order stays stable otherwise). */
static void build_suggestions(void) {
    if (A.sug)
        g_ptr_array_free(A.sug, TRUE);
    A.sug = vocab_sorted(NSUG);
    layout_sug();
}

/* A tag the user just created joins the end of the suggestions, if there is room. */
static void suggest_new(const char* name) {
    if (!A.sug || A.sug->len >= NSUG)
        return;
    for (guint i = 0; i < A.sug->len; i++)
        if (tag_same(A.sug->pdata[i], name))
            return;
    g_ptr_array_add(A.sug, g_strdup(name));
    layout_sug();
}

/* Zoom as a percentage of the fitted view (fitted = 100%). */
static void update_zoom_btn(void) {
    if (!A.btn_zoom)
        return;
    double pct = (A.pb && A.fit > 0) ? A.z / A.fit * 100.0 : 100.0;
    char*  l   = g_strdup_printf("%d%%", (int)(pct + 0.5));
    gtk_button_set_label(GTK_BUTTON(A.btn_zoom), l);
    g_free(l);
    GtkStyleContext* sc = gtk_widget_get_style_context(A.btn_zoom);
    if (pct > 100.5)
        gtk_style_context_add_class(sc, "zoomed");
    else
        gtk_style_context_remove_class(sc, "zoomed");
}

/* Keep image offsets valid for the current zoom and canvas size. */
static void clamp_view(void) {
    int    vw = gtk_widget_get_allocated_width(A.canvas);
    int    vh = gtk_widget_get_allocated_height(A.canvas);
    double iw = A.ow * A.z;
    double ih = A.oh * A.z;
    if (iw <= vw)
        A.ox = (vw - iw) / 2;
    else
        A.ox = fmin(0, fmax(vw - iw, A.ox));
    if (ih <= vh)
        A.oy = (vh - ih) / 2;
    else
        A.oy = fmin(0, fmax(vh - ih, A.oy));
    update_zoom_btn();
}

/* Recompute the fit zoom (never magnify past 1:1) and, in fit mode, apply it. */
static void refit(void) {
    int vw = gtk_widget_get_allocated_width(A.canvas);
    int vh = gtk_widget_get_allocated_height(A.canvas);
    if (!A.pb || vw < 2 || vh < 2)
        return;
    A.fit = fmin(1.0, fmin((double)vw / A.ow, (double)vh / A.oh));
    if (A.fit_mode || A.z < A.fit) {
        A.z        = A.fit;
        A.fit_mode = TRUE;
    }
    clamp_view();
}

/* Swap in the full-resolution decode when the zoom needs more pixels than the preview has. */
static void ensure_resolution(void) {
    if (!A.pb || A.pb_full || A.fix_orig)
        return;
    double have = (double)gdk_pixbuf_get_width(A.pb) / A.ow;
    if (have + 1e-9 >= fmin(A.z, 1.0))
        return;
    GdkPixbuf* full = media_load(A.pl->paths[A.cur], 0, 0, NULL, NULL);
    if (!full)
        return;
    g_object_unref(A.pb);
    A.pb      = full;
    A.pb_full = TRUE;
}

/* A play sign: a dark disc of radius r with a white triangle, centred on (cx, cy). */
static void draw_play_badge(cairo_t* cr, double cx, double cy, double r) {
    cairo_save(cr);
    cairo_arc(cr, cx, cy, r, 0, 2 * G_PI);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.55);
    cairo_fill(cr);
    cairo_move_to(cr, cx - r * 0.35, cy - r * 0.5);
    cairo_line_to(cr, cx + r * 0.55, cy);
    cairo_line_to(cr, cx - r * 0.35, cy + r * 0.5);
    cairo_close_path(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
    cairo_fill(cr);
    cairo_restore(cr);
}

/* Is the file on screen a video? */
static gboolean cur_is_video(void) {
    return A.cur >= 0 && media_kind(A.pl->paths[A.cur]) == MEDIA_VIDEO;
}

/* Player errors go to the status bar. */
static void player_msg(const char* text) {
    status("%s", text);
}

/* Stop any video and show the photo canvas again. */
static void video_stop(void) {
    if (!player_active(A.player))
        return;
    player_stop(A.player);
    if (!A.grid_mode) {
        gtk_stack_set_visible_child_name(GTK_STACK(A.stack), "single");
        gtk_widget_grab_focus(A.canvas);
    }
}

/* v: play the video on screen; once it is playing, pause or carry on. */
static void video_play(void) {
    if (A.grid_mode || !cur_is_video())
        return;
    if (!A.player) {
        status("cannot play videos: GStreamer's GTK video sink is missing (package gstreamer1.0-gtk3)");
        return;
    }
    if (player_active(A.player)) {
        player_toggle(A.player);
        return;
    }
    gtk_stack_set_visible_child_name(GTK_STACK(A.stack), "video");
    gtk_widget_grab_focus(player_widget(A.player)); /* the canvas is hidden: keep the keys on the viewer */
    player_play(A.player, A.pl->paths[A.cur]);
}

/* Paint the photo. */
static gboolean on_draw(GtkWidget* w, cairo_t* cr, gpointer d) {
    int vw = gtk_widget_get_allocated_width(w);
    int vh = gtk_widget_get_allocated_height(w);
    if (A.pl->n)
        cairo_set_source_rgb(cr, 0.10, 0.10, 0.11);
    else
        cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_paint(cr);
    if (!A.pb)
        return TRUE;
    double s = A.z * A.ow / gdk_pixbuf_get_width(A.pb);
    cairo_rectangle(cr, 0, 0, vw, vh);
    cairo_clip(cr);
    cairo_translate(cr, A.ox, A.oy);
    cairo_scale(cr, s, s);
    gdk_cairo_set_source_pixbuf(cr, A.pb, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), s >= 1.0 ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_GOOD);
    gboolean gone = A.cur >= 0 && g_hash_table_contains(A.pending_del, A.pl->paths[A.cur]);
    cairo_paint_with_alpha(cr, gone ? 0.25 : 1.0); /* queued for the Trash: greyed out until you move on */
    if (gone) {
        cairo_identity_matrix(cr);
        cairo_select_font_face(cr, "sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 22);
        const char*          msg = "Moving to Trash";
        cairo_text_extents_t te;
        cairo_text_extents(cr, msg, &te);
        cairo_set_source_rgba(cr, 0.85, 0.85, 0.85, 0.9);
        cairo_move_to(cr, (vw - te.width) / 2 - te.x_bearing, vh / 2);
        cairo_show_text(cr, msg);
    }
    else if (cur_is_video()) { /* a frame of the video: v or a click plays it */
        cairo_identity_matrix(cr);
        draw_play_badge(cr, vw / 2.0, vh / 2.0, 40);
    }
    return TRUE;
}

/* Window resized: refit. */
static void on_size(GtkWidget* w, GdkRectangle* r, gpointer d) {
    refit();
}

/* Zoom to z keeping canvas point (cx, cy) fixed. */
static void zoom_at(double z, double cx, double cy) {
    z = fmax(A.fit, fmin(ZOOM_MAX, z));
    if (z == A.z)
        return;
    A.ox       = cx - (cx - A.ox) * z / A.z;
    A.oy       = cy - (cy - A.oy) * z / A.z;
    A.z        = z;
    A.fit_mode = (z <= A.fit + 1e-9);
    ensure_resolution();
    clamp_view();
    gtk_widget_queue_draw(A.canvas);
}

/* Zoom around the canvas centre. */
static void zoom_center(double factor) {
    zoom_at(A.z * factor,
            gtk_widget_get_allocated_width(A.canvas) / 2.0,
            gtk_widget_get_allocated_height(A.canvas) / 2.0);
}

/* Mouse wheel zooms about the pointer. */
static gboolean on_scroll(GtkWidget* w, GdkEventScroll* e, gpointer d) {
    double dir = 0;
    if (e->direction == GDK_SCROLL_UP)
        dir = 1;
    else if (e->direction == GDK_SCROLL_DOWN)
        dir = -1;
    else if (e->direction == GDK_SCROLL_SMOOTH)
        dir = -e->delta_y;
    if (dir != 0)
        zoom_at(A.z * pow(1.25, dir), e->x, e->y);
    return TRUE;
}

/*
 *  -- Dragging photos out to a file manager or any other drop target --
 */

/* The files a drag that started on photo idx carries: with a set of 2 or more selected (grid), the set and idx too if
 * it is not in it; otherwise idx alone. Each photo's sidecar goes with it. Photos queued for the Trash are left out. */
static GPtrArray* drag_files_for(long idx, gboolean use_set) {
    GPtrArray* r = g_ptr_array_new_with_free_func(g_free);
    for (size_t i = 0; i < A.pl->n; i++) {
        gboolean take = (long)i == idx || (use_set && A.sel_n >= 2 && A.sel[i]);
        if (!take || g_hash_table_contains(A.pending_del, A.pl->paths[i]))
            continue;
        g_ptr_array_add(r, g_strdup(A.pl->paths[i]));
        if (media_uses_sidecar(A.pl->paths[i])) {
            char* sc = media_sidecar(A.pl->paths[i]);
            if (g_file_test(sc, G_FILE_TEST_EXISTS))
                g_ptr_array_add(r, sc);
            else
                g_free(sc);
        }
    }
    return r;
}

/* The drop target asks for the data: file URIs, or the paths as text (for terminals and editors). */
static void on_drag_data_get(GtkWidget* w, GdkDragContext* c, GtkSelectionData* sd, guint info, guint t, gpointer d) {
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr,
                "qtag dnd: data-get info=%u target=%s files=%u\n",
                info,
                gdk_atom_name(gtk_selection_data_get_target(sd)),
                A.drag_paths ? A.drag_paths->len : 0);
    if (!A.drag_paths)
        return;
    flush(); /* the copies carry the tags as shown */
    if (info == 0) {
        char** uris = g_new0(char*, A.drag_paths->len + 1);
        for (guint i = 0; i < A.drag_paths->len; i++)
            uris[i] = g_filename_to_uri(A.drag_paths->pdata[i], NULL, NULL);
        gtk_selection_data_set_uris(sd, uris);
        g_strfreev(uris);
    }
    else {
        char** v = g_new0(char*, A.drag_paths->len + 1);
        for (guint i = 0; i < A.drag_paths->len; i++)
            v[i] = A.drag_paths->pdata[i];
        char* txt = g_strjoinv("\n", v);
        gtk_selection_data_set_text(sd, txt, -1);
        g_free(txt);
        g_free(v);
    }
}

/* The picture that follows the pointer: the photo's thumbnail, with the number of photos when there are several. */
static void on_drag_begin(GtkWidget* w, GdkDragContext* c, gpointer d) {
    if (!A.drag_paths || !A.thumbs || A.drag_icon < 0)
        return;
    GdkPixbuf* pb = thumbs_get(A.thumbs, A.drag_icon, 128);
    if (!pb)
        return;
    int    pw = gdk_pixbuf_get_width(pb);
    int    ph = gdk_pixbuf_get_height(pb);
    double sc = 96.0 / MAX(pw, ph);
    int    iw = MAX(1, (int)(pw * sc));
    int    ih = MAX(1, (int)(ph * sc));
    int    n  = 0;
    for (guint i = 0; i < A.drag_paths->len; i++)
        if (media_kind(A.drag_paths->pdata[i]) != MEDIA_NONE) /* a sidecar is not a photo */
            n++;
    cairo_surface_t* sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, iw + 12, ih + 12);
    cairo_t*         cr = cairo_create(sf);
    cairo_save(cr);
    cairo_scale(cr, sc, sc);
    gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint_with_alpha(cr, 0.9);
    cairo_restore(cr);
    if (n > 1) {
        char* t = g_strdup_printf("%d", n);
        cairo_set_font_size(cr, 13);
        cairo_text_extents_t te;
        cairo_text_extents(cr, t, &te);
        double r = MAX(10.0, te.width / 2 + 5);
        cairo_arc(cr, iw - 2 + 0.0, 8 + 0.0, r, 0, 2 * G_PI);
        cairo_set_source_rgb(cr, 0.85, 0.2, 0.2);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_move_to(cr, iw - 2 - te.width / 2 - te.x_bearing, 8 + te.height / 2);
        cairo_show_text(cr, t);
        g_free(t);
    }
    cairo_destroy(cr);
    GdkPixbuf* ic = gdk_pixbuf_get_from_surface(sf, 0, 0, iw + 12, ih + 12);
    cairo_surface_destroy(sf);
    if (ic) {
        gtk_drag_set_icon_pixbuf(c, ic, iw / 2, ih / 2);
        g_object_unref(ic);
    }
}

/* Debugging aid (QTAG_DND_DEBUG=1): why the target refused or the drag was cancelled. */
static gboolean on_drag_failed(GtkWidget* w, GdkDragContext* c, GtkDragResult r, gpointer d) {
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr,
                "qtag dnd: failed result=%d (0 no-target 1 user-cancelled 2 timeout 3 grab-broken 4 error)\n",
                (int)r);
    return FALSE;
}

/* Over (dropped, cancelled or refused): forget the files. */
static void on_drag_end(GtkWidget* w, GdkDragContext* c, gpointer d) {
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr, "qtag dnd: end action=%d\n", (int)gdk_drag_context_get_selected_action(c));
    if (A.drag_paths)
        g_ptr_array_free(A.drag_paths, TRUE);
    A.drag_paths = NULL;
}

/* Start dragging photo idx (and the selected set, in the grid) out of the window; ev is the motion event that
 * crossed the drag threshold. */
static void drag_files_start(GtkWidget* w, GdkEventMotion* ev, long idx, gboolean use_set) {
    A.drag_idx = -1;
    A.rel_sel  = 0;
    if (A.coll_timer) {
        g_source_remove(A.coll_timer);
        A.coll_timer = 0;
    }
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr, "qtag dnd: start idx=%ld use_set=%d busy=%d\n", idx, use_set, A.drag_paths != NULL);
    if (idx < 0 || idx >= (long)A.pl->n || A.drag_paths)
        return;
    GPtrArray* f = drag_files_for(idx, use_set);
    if (!f->len) {
        g_ptr_array_free(f, TRUE);
        status("nothing to drag: the photo is queued for the Trash");
        return;
    }
    A.drag_paths         = f;
    A.drag_icon          = idx;
    A.press_video        = FALSE;
    GtkTargetEntry tg[2] = {{"text/uri-list", 0, 0}, {"text/plain", 0, 1}};
    GtkTargetList* tl    = gtk_target_list_new(tg, 2);
    gtk_drag_begin_with_coordinates(w, tl, GDK_ACTION_COPY, 1, (GdkEvent*)ev, (int)ev->x, (int)ev->y);
    gtk_target_list_unref(tl);
}

/* MB2 starts a pan; side buttons page; double click toggles fit / 1:1. A left press on the photo that fits the window
 * (or with Ctrl, when zoomed in) may become a drag of the file out of the window; a video then plays on release
 * instead. */
static gboolean on_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    gtk_widget_grab_focus(w);
    if (e->type == GDK_BUTTON_PRESS && e->button == 1 && A.cur >= 0 && (A.fit_mode || (e->state & GDK_CONTROL_MASK))) {
        A.drag_idx    = A.cur; /* the motion handler starts the drag once the pointer has moved far enough */
        A.drag_x      = e->x;
        A.drag_y      = e->y;
        A.press_video = cur_is_video() && A.fit_mode;
    }
    else if (e->type == GDK_BUTTON_PRESS && e->button == 1 && cur_is_video() && A.fit_mode) {
        video_play(); /* a click on a video's frame plays it */
    }
    else if (e->type == GDK_2BUTTON_PRESS && e->button == 1) {
        if (A.fit_mode)
            zoom_at(1.0, e->x, e->y);
        else
            zoom_at(A.fit, e->x, e->y);
    }
    else if (e->button == 2 || e->button == 1) {
        A.panning = TRUE;
        A.px      = e->x;
        A.py      = e->y;
        gdk_window_set_cursor(gtk_widget_get_window(w),
                              gdk_cursor_new_for_display(gdk_display_get_default(), GDK_FLEUR));
    }
    else if (e->button == 8) {
        show_photo(step(A.cur, -1));
    }
    else if (e->button == 9) {
        show_photo(step(A.cur, 1));
    }
    return TRUE;
}

/* End a pan. */
static gboolean on_release(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->button == 1 && A.drag_idx >= 0) { /* pressed, not dragged */
        A.drag_idx = -1;
        if (A.press_video) {
            A.press_video = FALSE;
            video_play(); /* a click on a video's frame plays it */
        }
    }
    if (A.panning) {
        A.panning = FALSE;
        gdk_window_set_cursor(gtk_widget_get_window(w), NULL);
    }
    return TRUE;
}

/* Drag pans the zoomed photo. */
static gboolean on_motion(GtkWidget* w, GdkEventMotion* e, gpointer d) {
    if (A.drag_idx >= 0 && (e->state & GDK_BUTTON1_MASK) &&
        gtk_drag_check_threshold(w, A.drag_x, A.drag_y, e->x, e->y)) {
        drag_files_start(w, e, A.drag_idx, FALSE);
        return TRUE;
    }
    if (!A.panning)
        return FALSE;
    A.ox += e->x - A.px;
    A.oy += e->y - A.py;
    A.px = e->x;
    A.py = e->y;
    clamp_view();
    gtk_widget_queue_draw(w);
    return TRUE;
}

/* Name shown above the image: full path or file name; in the grid, what is selected. */
static void update_name_label(void) {
    if (A.cur < 0) {
        gtk_label_set_text(GTK_LABEL(A.lbl_file), "");
        return;
    }
    gboolean sm = A.grid_mode && A.sel_n != 1;
    if (A.grid_mode && A.sel_n == 0) {
        gtk_label_set_text(GTK_LABEL(A.lbl_file), "Select one or more images");
    }
    else if (A.grid_mode && A.sel_n >= 2) {
        char* t = g_strdup_printf("%ld images selected", A.sel_n);
        gtk_label_set_text(GTK_LABEL(A.lbl_file), t);
        g_free(t);
    }
    else {
        char* base = g_path_get_basename(A.pl->paths[A.cur]);
        char* t    = g_strdup_printf(
            "%s%s",
            A.show_path ? A.pl->paths[A.cur] : base,
            g_hash_table_contains(A.pending_del, A.pl->paths[A.cur]) ? "   (queued for the Trash)" : "");
        gtk_label_set_text(GTK_LABEL(A.lbl_file), t);
        g_free(t);
        g_free(base);
    }
    gtk_widget_set_tooltip_text(A.lbl_file, sm ? NULL : A.pl->paths[A.cur]);
}

/* Zoom button: back to the whole image in the window (100%). */
static void on_zoom_reset(GtkButton* b, gpointer d) {
    A.fit_mode = TRUE;
    A.z        = A.fit;
    clamp_view();
    gtk_widget_queue_draw(A.canvas);
}

/* Toggle: full path / file name only. */
static void on_toggle_path(GtkToggleButton* b, gpointer d) {
    A.show_path = gtk_toggle_button_get_active(b);
    if (A.lbl_lib)
        gtk_widget_set_visible(A.lbl_lib, !A.show_path); /* the room is for the path */
    update_name_label();
}

/* Copy the shown name (full path when shown, else the basename) to the clipboard. */
static void on_copy_name(GtkButton* b, gpointer d) {
    if (A.cur < 0)
        return;
    char*       base = g_path_get_basename(A.pl->paths[A.cur]);
    const char* txt  = A.show_path ? A.pl->paths[A.cur] : base;
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), txt, -1);
    status("copied %s", txt);
    g_free(base);
}

/* Show the on-screen photo's comment and dates. */
static void load_meta(long idx) {
    XmpMeta m = {0};
    xmp_read_meta(A.pl->paths[idx], &m);
    A.meta_updating = TRUE;
    gtk_entry_set_text(GTK_ENTRY(A.date_entry), m.date ? m.date : "");
    char* wrapped = comment_wrap(m.comment ? m.comment : "");
    gtk_text_buffer_set_text(A.comment_buf, wrapped, -1);
    g_free(wrapped);
    char* tk = g_strdup_printf("camera date: %s", m.taken ? m.taken : "none in file");
    gtk_label_set_text(GTK_LABEL(A.lbl_taken), tk);
    g_free(tk);
    g_free(A.orig_date);
    A.orig_date     = g_strdup(m.date ? m.date : "");
    A.meta_updating = FALSE;
    A.meta_dirty    = FALSE;
    A.rating        = m.rating;
    A.rate_dirty    = FALSE;
    if (A.btn_rate)
        gtk_widget_queue_draw(A.btn_rate);
    gtk_style_context_remove_class(gtk_widget_get_style_context(A.date_entry), "bad");
    xmp_meta_clear(&m);
}

/* A number that is the same for the same set of selected photos (and different, in practice, for another set). */
static guint64 sel_signature(void) {
    guint64 h = 1469598103934665603ULL ^ (guint64)A.sel_n;
    for (size_t i = 0; i < A.pl->n; i++)
        if (A.sel[i])
            h = (h ^ (guint64)(i + 1)) * 1099511628211ULL;
    return h;
}

/* Date or comment edited. */
static void on_meta_changed(GtkEditable* e, gpointer d) {
    if (A.meta_updating)
        return;
    const char* t = gtk_entry_get_text(GTK_ENTRY(A.date_entry));
    char* n = set_mode() ? (*t ? date_merge(t, "2000-01-01") : g_strdup("")) : *t ? date_normalize(t) : g_strdup("");
    if (!set_mode())
        A.meta_dirty = TRUE; /* with a set selected the box is typed into, not loaded from a photo */
    else if (!A.date_gen_set) {
        A.date_sig     = sel_signature();
        A.date_gen_set = TRUE;
    }
    GtkStyleContext* sc = gtk_widget_get_style_context(A.date_entry);
    if (n)
        gtk_style_context_remove_class(sc, "bad");
    else
        gtk_style_context_add_class(sc, "bad");
    g_free(n);
}

/* Comment buffer edited. */
static void on_comment_changed(GtkTextBuffer* b, gpointer d) {
    if (A.meta_updating)
        return;
    if (!set_mode())
        A.meta_dirty = TRUE; /* with a set selected the box is typed into, not loaded from a photo */
    else if (!A.cmt_gen_set) {
        A.cmt_paths = g_ptr_array_new_with_free_func(g_free);
        for (size_t i = 0; i < A.pl->n; i++)
            if (A.sel[i])
                g_ptr_array_add(A.cmt_paths, g_strdup(A.pl->paths[i]));
        A.cmt_gen_set = TRUE;
    }
}

/* Set the date of every selected photo, in the background: the parts typed replace the photo's, the parts left out
 * stay (date_merge). */
static void set_date_apply(const char* text) {
    A.date_gen_set = FALSE;
    if (ro_refuse())
        return;
    char* typed = g_strstrip(g_strdup(text));
    if (!*typed) {
        g_free(typed);
        return;
    }
    char* ok = date_merge(typed, "2000-01-01");
    if (!ok) {
        status("date \"%s\" not valid: use YYYY-MM-DD, 1/2/26, Mar 13 1961 ..., 00 clears a part", typed);
        g_free(typed);
        return;
    }
    g_free(ok);
    flush();
    Job* j   = g_new0(Job, 1);
    j->kind  = JOB_DATE;
    j->typed = typed;
    j->paths = g_ptr_array_new_with_free_func(g_free);
    for (size_t i = 0; i < A.pl->n; i++)
        if (A.sel[i])
            g_ptr_array_add(j->paths, g_strdup(A.pl->paths[i]));
    j->total = j->paths->len;
    j->ok    = g_malloc0(j->total + 1);
    j->desc  = g_strdup_printf("set the date of %ld photos to %s", j->total, typed);
    gtk_entry_set_text(GTK_ENTRY(A.date_entry), "");
    queue_add(j);
}

/* Append the text waiting in the comment box to the comment of the photos it was typed for (the ones selected when
 * typing began), in the background: after " | " when a photo has a comment, as its comment when it has none. Called
 * when the box is left, the selection changes, or anything is saved. */
static void comment_commit(void) {
    GPtrArray* paths = A.cmt_paths;
    A.cmt_paths      = NULL;
    if (!A.cmt_gen_set || !paths) {
        A.cmt_gen_set = FALSE;
        if (paths)
            g_ptr_array_free(paths, TRUE);
        return;
    }
    A.cmt_gen_set   = FALSE;
    char* typed     = comment_text();
    A.meta_updating = TRUE;
    gtk_text_buffer_set_text(A.comment_buf, "", -1);
    A.meta_updating = FALSE;
    if (!*typed || A.read_only || !paths->len) {
        g_free(typed);
        g_ptr_array_free(paths, TRUE);
        return;
    }
    Job* j   = g_new0(Job, 1);
    j->kind  = JOB_COMMENT;
    j->typed = typed;
    j->paths = paths;
    j->total = j->paths->len;
    j->ok    = g_malloc0(j->total + 1);
    j->desc  = g_strdup_printf("append a comment to %ld photos", j->total);
    queue_add(j);
}

/* Leaving the comment box with text typed for a set (Tab, Esc or a click elsewhere) appends it. Losing the window's
 * focus (switching to another program) does not. */
static gboolean on_comment_focus_out(GtkWidget* w, GdkEvent* ev, gpointer d) {
    if (!A.cmt_gen_set)
        return FALSE;
    GtkWidget* top = gtk_widget_get_toplevel(w);
    if (GTK_IS_WINDOW(top) && !gtk_window_has_toplevel_focus(GTK_WINDOW(top)))
        return FALSE;
    comment_commit();
    return FALSE;
}

/* Leaving the date box with a date typed for a set (Tab or a click elsewhere) applies it, as Enter does, unless the
 * selection changed since it was typed. */
static gboolean on_date_focus_out(GtkWidget* w, GdkEvent* ev, gpointer d) {
    if (!set_mode() || !A.date_gen_set)
        return FALSE;
    const char* t = gtk_entry_get_text(GTK_ENTRY(w));
    if (!*t) {
        A.date_gen_set = FALSE;
    }
    else if (A.date_sig != sel_signature()) {
        A.date_gen_set = FALSE;
        gtk_entry_set_text(GTK_ENTRY(w), "");
        status("date not applied: the selection changed after it was typed (type it again, then Enter)");
    }
    else {
        set_date_apply(t);
    }
    return FALSE;
}

/* Enter in the date box: tidy it and return to the photo (with a set selected: set the date on all of them). */
static void on_date_activate(GtkEntry* e, gpointer d) {
    const char* t = gtk_entry_get_text(e);
    if (set_mode()) {
        set_date_apply(t);
        return;
    }
    char* n = *t ? date_normalize(t) : NULL;
    if (n) {
        gtk_entry_set_text(e, n);
        gtk_widget_grab_focus(A.canvas);
    }
    else if (*t) {
        status("date not valid: use YYYY-MM-DD, 1/2/26, Mar 13 1961 ... (time optional)");
    }
    else {
        gtk_widget_grab_focus(A.canvas);
    }
    g_free(n);
}

/* Photo idx's position text; in the grid also how many are selected. */
/* "NNN.N kB": decimal units (kB, MB, GB). g_free. */
static char* size_text(long long b) {
    if (b < 1000)
        return g_strdup_printf("%lld bytes", b);
    static const char* const u[] = {"kB", "MB", "GB", "TB"};
    double                   v   = b / 1000.0;
    int                      i   = 0;
    while (v >= 1000 && i < 3) {
        v /= 1000;
        i++;
    }
    return g_strdup_printf("%.1f %s", v, u[i]);
}

/* The Pixel Size (a video's Resolution) and File Size of the photo shown; dimmed and empty with no photo or several
 * selected. */
static void file_info_update(void) {
    if (!A.lbl_px)
        return;
    gboolean one   = A.pl->n && A.cur >= 0 && A.cur < (long)A.pl->n && !set_mode() && !(A.grid_mode && A.sel_n == 0);
    char*    px    = NULL;
    char*    fs    = NULL;
    gboolean video = FALSE;
    if (one) {
        const char* path = A.pl->paths[A.cur];
        int         w    = 0;
        int         h    = 0;
        MediaKind   k    = media_kind(path);
        video            = k == MEDIA_VIDEO;
        if (k == MEDIA_JPEG    ? jpeg_size(path, &w, &h)
            : k == MEDIA_IMAGE ? gdk_pixbuf_get_file_info(path, &w, &h) != NULL
                               : video && media_video_size(path, &w, &h))
            px = g_strdup_printf("%d \u00D7 %d", w, h);
        else if (!A.grid_mode && A.ow > 0 && A.oh > 0) /* a video or raw on the canvas: the size it has there */
            px = g_strdup_printf("%d \u00D7 %d", A.ow, A.oh);
        struct stat st;
        if (stat(path, &st) == 0)
            fs = size_text((long long)st.st_size);
    }
    char* a = g_strdup_printf("%s: %s", video ? "Resolution" : "Pixel Size", px ? px : "");
    char* b = g_strdup_printf("File Size: %s", fs ? fs : "");
    gtk_label_set_text(GTK_LABEL(A.lbl_px), a);
    gtk_label_set_text(GTK_LABEL(A.lbl_fsize), b);
    gtk_widget_set_sensitive(A.lbl_px, one);
    gtk_widget_set_sensitive(A.lbl_fsize, one);
    g_free(a);
    g_free(b);
    g_free(px);
    g_free(fs);
}

static void update_info_label(void) {
    file_info_update();
    if (!A.pl->n) {
        gtk_label_set_text(GTK_LABEL(A.lbl_info), "0 / 0");
        if (A.btn_prev) {
            gtk_widget_set_sensitive(A.btn_prev, FALSE);
            gtk_widget_set_sensitive(A.btn_next, FALSE);
        }
        return;
    }
    if (A.filt_dirty)
        filter_compute();
    long shown = A.cur + 1;
    long of    = (long)A.pl->n - A.hid_n;
    for (long i = 0; i < A.hid_n && A.hid[i] < A.cur; i++) /* hidden photos are not counted */
        shown--;
    if (A.grid_mode && A.lay_ok && A.cur >= 0 && A.cur < A.L.total) {
        shown = A.L.pos[A.cur] + 1;
        of    = A.L.n;
    }
    char* t = (A.grid_mode && A.sel_n > 1) ? g_strdup_printf("%ld / %ld  ·  %ld selected", shown, of, A.sel_n)
                                           : g_strdup_printf("%ld / %ld", shown, of);
    gtk_label_set_text(GTK_LABEL(A.lbl_info), t);
    g_free(t);
    if (A.btn_prev) { /* nothing before the first photo or after the last */
        gtk_widget_set_sensitive(A.btn_prev, A.grid_mode ? A.cur > 0 : step(A.cur, -1) >= 0);
        gtk_widget_set_sensitive(A.btn_next,
                                 A.cur >= 0 && (A.grid_mode ? A.cur < (long)A.pl->n - 1 : step(A.cur, 1) >= 0));
    }
}

/* Read photo idx's tags, comment and dates into the panel (no image). */
static void load_photo_data(long idx) {
    g_ptr_array_set_size(A.tags, 0);
    xmp_read_tags(A.pl->paths[idx], A.tags);
    A.dirty = FALSE;
    if (tags_split_commas(A.tags)) {
        for (guint i = 0; i < A.tags->len; i++)
            vocab_touch(A.tags->pdata[i]);
        A.dirty = TRUE;
        if (!A.read_only)
            status("split comma tags into separate tags");
    }
    /* an edit job may not have reached this file yet: show and later save the new spelling */
    if (A.renames_pending > 0) {
        A.loaded_gen = A.rename_done_gen;
        apply_renames(A.loaded_gen);
    }
    else {
        A.loaded_gen = A.rename_gen;
    }
    if (A.orig_tags)
        g_ptr_array_free(A.orig_tags, TRUE);
    A.orig_tags = copy_tags(A.tags);
    if (A.undo_tags) {
        g_ptr_array_free(A.undo_tags, TRUE);
        A.undo_tags = NULL;
    }
    update_info_label();
    update_name_label();
    load_meta(idx);
}

/* Decode photo idx for the canvas box into A.pb and fit it. Returns the pixbuf (NULL if undecodable). */
static GdkPixbuf* load_image(long idx, int bw, int bh, int* fw, int* fh) {
    GdkPixbuf* pb = cache_get(A.cache, idx, bw, bh, fw, fh);
    if (!pb)
        pb = media_load(A.pl->paths[idx], bw, bh, fw, fh);
    if (A.pb)
        g_object_unref(A.pb);
    A.pb       = pb;
    A.pb_full  = FALSE;
    A.ow       = *fw;
    A.oh       = *fh;
    A.fit_mode = TRUE;
    if (pb)
        refit();
    else
        A.ow = A.oh = 0;
    gtk_widget_queue_draw(A.canvas);
    return pb;
}

/* Rotate button: its "dir" data says which way. */
static void on_rotate_btn(GtkButton* b, gpointer d) {
    rotate_photo(GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "dir")));
}

/* Keep the photos around idx decoded and ready. */
static void prefetch_around(long idx, int bw, int bh) {
    cache_trim(A.cache, idx, 8);
    for (int i = 1; i <= PREFETCH; i++)
        cache_prefetch(A.cache, idx + i, bw, bh);
    cache_prefetch(A.cache, idx - 1, bw, bh);
    cache_prefetch(A.cache, idx - 2, bw, bh);
}

static void     fix_reject(void);
static gboolean entry_accept(gboolean as_typed);
static void     update_matches(const char* txt);

/* Text left in Add Tags (typed, but no Enter or Tab) is added before moving to another photo or selection.
 * FALSE (and the hint says why) when it cannot be added as it stands: several tags match and none is picked,
 * or it is a group on its own; the move is then not made, so nothing typed is lost. */
static gboolean commit_add_box(void) {
    if (!A.entry || !*gtk_entry_get_text(GTK_ENTRY(A.entry)) || no_target())
        return TRUE;
    pop_close(); /* match afresh against this box (the list may have closed when focus left it) */
    A.pe     = A.entry;
    A.pe_lbl = A.lbl_match;
    gtk_popover_set_relative_to(GTK_POPOVER(A.pop), A.entry);
    gint  s0;
    gint  s1;
    char* typed = gtk_editable_get_selection_bounds(GTK_EDITABLE(A.entry), &s0, &s1)
                      ? g_strndup(gtk_entry_get_text(GTK_ENTRY(A.entry)),
                                  g_utf8_offset_to_pointer(gtk_entry_get_text(GTK_ENTRY(A.entry)), s0) -
                                      gtk_entry_get_text(GTK_ENTRY(A.entry)))
                      : g_strdup(gtk_entry_get_text(GTK_ENTRY(A.entry)));
    update_matches(typed);
    g_free(typed);
    if (entry_accept(FALSE))
        return TRUE;
    pop_close();
    status(
        "Add Tags still holds text that cannot be added as it is: pick a match, or Shift+Enter to add it as "
        "typed, or clear the box");
    gtk_widget_grab_focus(A.entry);
    gtk_editable_set_position(GTK_EDITABLE(A.entry), -1);
    return FALSE;
}

/* Show the photo at idx, saving edits to the one we leave. */
static void show_photo(long idx) {
    if (idx < 0 || idx >= (long)A.pl->n)
        return;
    if (idx != A.cur && !commit_add_box())
        return;
    fix_reject();
    if (idx != A.cur)
        video_stop();
    int bw = gtk_widget_get_allocated_width(A.canvas);
    int bh = gtk_widget_get_allocated_height(A.canvas);
    if (bw < 2 || bh < 2)
        return;
    if (idx != A.cur) {
        flush();
        clear_add_box();
        if (A.cur >= 0) {
            if (A.prev_tags)
                g_ptr_array_free(A.prev_tags, TRUE);
            A.prev_tags = A.tags;
            A.tags      = g_ptr_array_new_with_free_func(g_free);
        }
    }
    A.cur = idx;

    int        fw = 0;
    int        fh = 0;
    GdkPixbuf* pb = load_image(idx, bw, bh, &fw, &fh);

    load_photo_data(idx);
    if (!pb)
        status(cur_is_video() ? "cannot read a frame of this video" : "cannot decode this file");
    else if (cur_is_video())
        status("video, %d x %d: v or a click plays it", fw, fh);
    else
        status("%d x %d", fw, fh);
    refresh_tag_ui();

    prefetch_around(idx, bw, bh);
}

/* Rotate the photo on screen by 90 degrees (dir +1 right, -1 left): the file itself is rewritten, losslessly. */
static void rotate_photo(int dir) {
    if (ro_refuse())
        return;
    if (A.cur < 0 || no_target())
        return;
    if (A.grid_mode) { /* every selected photo, in the background */
        Job* j   = g_new0(Job, 1);
        j->kind  = JOB_ROTATE;
        j->dir   = dir;
        j->paths = g_ptr_array_new_with_free_func(g_free);
        for (size_t i = 0; i < A.pl->n; i++)
            if (A.sel[i])
                g_ptr_array_add(j->paths, g_strdup(A.pl->paths[i]));
        j->total = j->paths->len;
        j->desc  = g_strdup_printf("rotate %ld photos %s", j->total, dir > 0 ? "right" : "left");
        queue_add(j);
        return;
    }
    if (media_kind(A.pl->paths[A.cur]) != MEDIA_JPEG) {
        status("only JPEG photos can be rotated here");
        return;
    }
    flush();
    char err[200] = "";
    g_mutex_lock(&write_lock);
    int rc = orient_rotate(A.pl->paths[A.cur], dir, err, sizeof err);
    g_mutex_unlock(&write_lock);
    if (rc != 0) {
        status("ROTATE FAILED: %s", err);
        return;
    }
    info_refresh(A.pl->paths[A.cur]);
    cache_clear(A.cache);
    if (A.thumbs)
        thumbs_reset(A.thumbs);
    int bw = gtk_widget_get_allocated_width(A.canvas);
    int bh = gtk_widget_get_allocated_height(A.canvas);
    int fw = 0;
    int fh = 0;
    if (!load_image(A.cur, bw, bh, &fw, &fh))
        status("rotated, but cannot decode the file");
    else
        status("rotated %s: %d x %d", dir > 0 ? "right" : "left", fw, fh);
    prefetch_around(A.cur, bw, bh);
}

/*
 *  -- Fix: levels + white balance --
 */

/* Normal buttons again after a preview. */
static void fix_ui(gboolean previewing) {
    gtk_widget_set_visible(A.fix_box, previewing);
    gtk_widget_set_visible(A.rot_box, !previewing && !A.grid_mode);
    if (A.rot_pair)
        gtk_widget_set_sensitive(A.rot_pair, !previewing);
}

/* Drop the preview, showing the photo as it is. */
static void fix_reject(void) {
    if (!A.fix_orig)
        return;
    if (A.pb)
        g_object_unref(A.pb);
    A.pb = A.fix_orig;
    g_object_unref(A.fix_new);
    A.fix_orig = A.fix_new = NULL;
    fix_ui(FALSE);
    gtk_widget_queue_draw(A.canvas);
    status("fix rejected: the photo is unchanged");
}

/* Show the photo with levels + white balance applied, for Accept / Reject. */
static void fix_start(void) {
    if (ro_refuse())
        return;
    if (A.cur < 0 || A.grid_mode || !A.pb || A.fix_orig || no_target())
        return;
    if (media_kind(A.pl->paths[A.cur]) != MEDIA_JPEG) {
        status("Fix works on JPEG photos only");
        return;
    }
    if (g_hash_table_contains(A.pending_del, A.pl->paths[A.cur])) {
        status("this photo is queued for the Trash");
        return;
    }
    GdkPixbuf* pb = A.pb;
    if (!fix_levels_lut(gdk_pixbuf_read_pixels(pb),
                        gdk_pixbuf_get_width(pb),
                        gdk_pixbuf_get_height(pb),
                        gdk_pixbuf_get_rowstride(pb),
                        gdk_pixbuf_get_n_channels(pb),
                        A.fix_lut)) {
        status("levels are already full range: nothing to fix");
        return;
    }
    GdkPixbuf* nw = gdk_pixbuf_copy(pb);
    fix_apply(gdk_pixbuf_get_pixels(nw),
              gdk_pixbuf_get_width(nw),
              gdk_pixbuf_get_height(nw),
              gdk_pixbuf_get_rowstride(nw),
              gdk_pixbuf_get_n_channels(nw),
              A.fix_lut);
    A.fix_orig = pb; /* keeps A.pb's reference */
    A.fix_new  = nw;
    A.pb       = g_object_ref(nw);
    fix_ui(TRUE);
    gtk_widget_queue_draw(A.canvas);
    status(
        "FIX PREVIEW (levels + white balance): Enter accept (the original goes to the Trash), Esc reject, "
        "l compare");
}

/* Preview: switch between before and after. */
static void fix_compare(void) {
    if (!A.fix_orig)
        return;
    gboolean showing_new = A.pb == A.fix_new;
    g_object_unref(A.pb);
    A.pb = g_object_ref(showing_new ? A.fix_orig : A.fix_new);
    gtk_widget_queue_draw(A.canvas);
    status(showing_new ? "showing the ORIGINAL  (l: the fixed version)"
                       : "showing the FIXED version  (l: the original)");
}

/* Write the fixed photo; the original goes to the Trash. */
static void fix_accept(void) {
    if (!A.fix_orig)
        return;
    flush();
    const char* path = A.pl->paths[A.cur];
    GDateTime*  now  = g_date_time_new_now_local();
    char*       when = g_date_time_format(now, "%Y-%m-%d %H:%M");
    g_date_time_unref(now);
    char* note = g_strdup_printf("qtag %s: levels + white balance applied %s; the original went to the Trash",
                                 QTAG_VERSION,
                                 when);
    g_free(when);
    char err[300] = "";
    g_mutex_lock(&write_lock);
    int rc = fix_file(path, (const guint8(*)[256])A.fix_lut, note, TRUE, err, sizeof err);
    g_mutex_unlock(&write_lock);
    g_free(note);
    if (rc != 0) {
        fix_reject();
        status("FIX FAILED: %s", err);
        return;
    }
    g_object_unref(A.pb);
    A.pb = A.fix_new; /* shown until the reload below */
    g_object_unref(A.fix_orig);
    A.fix_orig = A.fix_new = NULL;
    fix_ui(FALSE);
    g_hash_table_add(A.fixed, g_strdup(path));
    g_ptr_array_add(A.trashed, g_strdup(path));
    update_trash_buttons();
    info_refresh(path);
    cache_clear(A.cache);
    if (A.thumbs)
        thumbs_reset(A.thumbs);
    int bw = gtk_widget_get_allocated_width(A.canvas);
    int bh = gtk_widget_get_allocated_height(A.canvas);
    int fw = 0;
    int fh = 0;
    load_image(A.cur, bw, bh, &fw, &fh);
    status("fixed: levels + white balance; the original is in the Trash (Restore puts it back)");
}

/* Fix button. */
static void on_fix_btn(GtkButton* b, gpointer d) {
    fix_start();
}

/*
 *  -- Grid view --
 */
#define GGAP 8
#define DIVH 30 /* height of a date divider */

/* What the index scan learned about a photo. */
typedef struct {
    long long dkey;  /* layout_date_key of its date, 0 if none */
    char**    tags;  /* its tags, normalized (NULL-terminated) */
    char**    ftags; /* the same, case-folded */
    int       nt;
    gboolean  hidden; /* one of its tags hides it (tag_hides) */
    gint64    size;   /* for the index file */
    char*     stamp;  /* change time when read */
    char*     date;   /* the date used ("" none) */
    int       rating; /* xmp:Rating, 0 when none */
    char*     type;   /* what its contents are, as an extension ("-" none known) */
} Info;

/* Free an Info. */
static void info_free(gpointer p) {
    Info* in = p;
    if (!in)
        return;
    g_strfreev(in->tags);
    g_strfreev(in->ftags);
    g_free(in->stamp);
    g_free(in->date);
    g_free(in->type);
    g_free(in);
}

/* An Info from normalized tags (taken) and a date. */
static Info* info_make(GPtrArray* tags, const char* date, gint64 size, char* stamp, int rating) {
    Info* in   = g_new0(Info, 1);
    in->rating = rating;
    in->dkey   = layout_date_key(date);
    in->date   = g_strdup(in->dkey ? date : "");
    in->size   = size;
    in->stamp  = stamp;
    in->nt     = (int)tags->len;
    in->ftags  = g_new0(char*, tags->len + 1);
    for (guint j = 0; j < tags->len; j++) {
        in->ftags[j] = tag_fold(tags->pdata[j]);
        in->hidden   = in->hidden || tag_hides(tags->pdata[j]);
    }
    g_ptr_array_add(tags, NULL);
    in->tags = (char**)g_ptr_array_free(tags, FALSE);
    return in;
}

/* Read a photo's tags and date in one pass; norm (may be NULL) also gets its normalized tags. */
static Info* info_read(const char* path, GPtrArray* norm) {
    struct stat st;
    gboolean    have_st = stat(path, &st) == 0;
    GPtrArray*  t       = g_ptr_array_new_with_free_func(g_free);
    char*       date    = NULL;
    char*       taken   = NULL;
    int         rating  = 0;
    xmp_read_full(path, t, &date, &taken, &rating);
    tags_split_commas(t);
    GPtrArray* nt = g_ptr_array_new();
    for (guint j = 0; j < t->len; j++) {
        char* c = tag_normalize(t->pdata[j]);
        if (!c)
            continue;
        g_ptr_array_add(nt, c);
        if (norm)
            g_ptr_array_add(norm, g_strdup(c));
    }
    Info* in = info_make(nt,
                         layout_date_key(date) ? date : taken,
                         have_st ? (gint64)st.st_size : -1,
                         have_st ? media_stamp(path, &st) : g_strdup(""),
                         rating);
    in->type = g_strdup(media_type(path));
    g_ptr_array_free(t, TRUE);
    g_free(date);
    g_free(taken);
    return in;
}

/* path relative to the browsed directory. */
static const char* relpath(const char* path) {
    if (!strncmp(path, A.root, A.rootlen) && path[A.rootlen] == '/')
        return path + A.rootlen + 1;
    return path;
}

/* The index file's line for path, if it still matches the file (same size and change time); NULL otherwise. */
static Info* info_from_index(const char* path, GPtrArray* norm) {
    IndexRow*   r = A.irows ? g_hash_table_lookup(A.irows, relpath(path)) : NULL;
    struct stat st;
    if (!r || stat(path, &st) != 0 || st.st_size != r->size)
        return NULL;
    char* sp = media_stamp(path, &st);
    if (strcmp(sp, r->stamp)) {
        g_free(sp);
        return NULL;
    }
    GPtrArray* nt = g_ptr_array_new();
    for (char** t = r->tags; *t; t++) {
        g_ptr_array_add(nt, g_strdup(*t));
        if (norm)
            g_ptr_array_add(norm, g_strdup(*t));
    }
    Info* in = info_make(nt, r->date, r->size, sp, r->rating);
    /* a line from before the type column, or one qtag did not know (a newer qtag may): look again */
    in->type = g_strdup(r->type && *r->type && strcmp(r->type, "-") ? r->type : media_type(path));
    return in;
}

/* Is path hidden, as far as we know: what was read from it, else what the index file says (call with info_lock held).
 */
static gboolean hidden_locked(const char* path) {
    Info* in = g_hash_table_lookup(A.info, path);
    if (in)
        return in->hidden;
    IndexRow* r = A.irows ? g_hash_table_lookup(A.irows, relpath(path)) : NULL;
    for (char** t = r ? r->tags : NULL; t && *t; t++)
        if (tag_hides(*t))
            return TRUE;
    return FALSE;
}

/* Is path to be left out: one of its tags hides it, and hidden photos are not being shown? Any thread. */
static gboolean photo_hidden(const char* path) {
    if (A.show_hidden)
        return FALSE;
    g_mutex_lock(&A.info_lock);
    gboolean r = hidden_locked(path);
    g_mutex_unlock(&A.info_lock);
    return r;
}

/* Remember what we know about path (takes in). */
static void info_store(const char* path, Info* in) {
    g_mutex_lock(&A.info_lock);
    gboolean change = hidden_locked(path) != in->hidden;
    g_hash_table_replace(A.info, g_strdup(path), in);
    g_mutex_unlock(&A.info_lock);
    if (change)
        hidden_changed();
}

/* The file was written: read it again (any thread). */
static void info_refresh(const char* path) {
    info_store(path, info_read(path, NULL));
}

/*
 *  -- The star rating: liked, disliked, or neither (xmp:Rating: 4 stars, rejected, anything else) --
 */

/* The indexed rating of path (0 when not indexed). */
static int info_rating(const char* path) {
    g_mutex_lock(&A.info_lock);
    Info* in = g_hash_table_lookup(A.info, path);
    int   r  = in ? in->rating : 0;
    g_mutex_unlock(&A.info_lock);
    return r;
}

/* A five-pointed star centred at cx,cy, about 2r wide. */
static void star_path(cairo_t* cr, double cx, double cy, double r) {
    cairo_new_path(cr);
    for (int i = 0; i < 10; i++) { /* points and notches in turn, from the top */
        double a = i * G_PI / 5;
        double d = i % 2 ? r * 0.46 : r * 1.05;
        cairo_line_to(cr, cx + d * sin(a), cy + r * 0.08 - d * cos(a));
    }
    cairo_close_path(cr);
}

/*
 * The rating's icon, drawn here so it looks the same on every system: 1 a filled gold star (liked), 0 a grey
 * outline star (not rated), -1 a sick green face (disliked).
 */
static void draw_rating_icon(cairo_t* cr, int state, double cx, double cy, double r) {
    cairo_save(cr);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    if (state > 0) {
        star_path(cr, cx, cy, r);
        cairo_set_source_rgb(cr, 1.00, 0.78, 0.10);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.62, 0.42, 0.00);
        cairo_set_line_width(cr, MAX(1.0, r / 9));
        cairo_stroke(cr);
    }
    else if (state == 0) {
        star_path(cr, cx, cy, r);
        cairo_set_source_rgb(cr, 0.58, 0.58, 0.60);
        cairo_set_line_width(cr, MAX(1.2, r / 7));
        cairo_stroke(cr);
    }
    else {
        double lw = MAX(1.0, r / 8);
        cairo_arc(cr, cx, cy, r * 0.98, 0, 2 * G_PI);
        cairo_set_source_rgb(cr, 0.60, 0.77, 0.20);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.28, 0.42, 0.07);
        cairo_set_line_width(cr, lw);
        cairo_stroke(cr);
        for (int sgn = -1; sgn <= 1; sgn += 2) { /* x eyes */
            double ex = cx + sgn * r * 0.36;
            double ey = cy - r * 0.22;
            double d  = r * 0.17;
            cairo_move_to(cr, ex - d, ey - d);
            cairo_line_to(cr, ex + d, ey + d);
            cairo_move_to(cr, ex + d, ey - d);
            cairo_line_to(cr, ex - d, ey + d);
        }
        cairo_move_to(cr, cx - r * 0.5, cy + r * 0.42); /* a queasy wobbly mouth */
        cairo_curve_to(cr, cx - r * 0.3, cy + r * 0.12, cx - r * 0.1, cy + r * 0.72, cx + r * 0.08, cy + r * 0.42);
        cairo_curve_to(cr, cx + r * 0.24, cy + r * 0.16, cx + r * 0.38, cy + r * 0.62, cx + r * 0.5, cy + r * 0.36);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

/* The on-screen photo's rating state. */
static int rate_shown(void) {
    return A.cur >= 0 ? xmp_rating_state(A.rating) : 0;
}

/* Paint the star button's icon. */
static gboolean on_rate_draw(GtkWidget* w, cairo_t* cr, gpointer d) {
    int vw = gtk_widget_get_allocated_width(w);
    int vh = gtk_widget_get_allocated_height(w);
    draw_rating_icon(cr, rate_shown(), vw / 2.0, vh / 2.0 + 0.5, MIN(vw, vh) * 0.40);
    return FALSE;
}

/* Make the on-screen photo (and every selected photo, in the grid) liked (1), disliked (-1) or neither (0). */
static void rate_set(int state) {
    if (ro_refuse() || A.cur < 0)
        return;
    int r = xmp_rating_for(state);
    if (set_mode()) {
        Job* j   = g_new0(Job, 1);
        j->kind  = JOB_RATE;
        j->rate  = r;
        j->paths = g_ptr_array_new_with_free_func(g_free);
        for (size_t i = 0; i < A.pl->n; i++)
            if (A.sel[i])
                g_ptr_array_add(j->paths, g_strdup(A.pl->paths[i]));
        j->total = j->paths->len;
        j->desc  = g_strdup_printf("mark %ld photos as %s",
                                  j->total,
                                  state > 0   ? "liked"
                                   : state < 0 ? "disliked"
                                               : "not rated");
        queue_add(j);
        return;
    }
    if (xmp_rating_state(A.rating) == state && (state || !A.rating)) /* nothing to change (other stars stay) */
        return;
    A.rating     = r;
    A.rate_dirty = TRUE;
    flush(); /* the rating saves at once, with anything else waiting */
    gtk_widget_queue_draw(A.btn_rate);
    gtk_widget_queue_draw(A.grid_area);
    status("%s", state > 0 ? "liked" : state < 0 ? "disliked (marked to remove)" : "not rated");
}

/* h and y: make it that state, or back to neither when it already is. */
static void rate_toggle(int target) {
    int now = rate_shown();
    rate_set(now == target ? 0 : target);
}

/* The star button: neither, liked, disliked, neither ... */
static void on_rate_click(GtkButton* b, gpointer d) {
    int now = rate_shown();
    rate_set(now == 0 ? 1 : now > 0 ? -1 : 0);
}

/* Might path carry tag (or one under it)? TRUE when it is not indexed yet, so it gets read. */
static gboolean info_may_have_tag(const char* path, const char* tag) {
    g_mutex_lock(&A.info_lock);
    Info*    in = g_hash_table_lookup(A.info, path);
    gboolean r  = in == NULL;
    for (int t = 0; in && t < in->nt && !r; t++)
        r = tag_same(in->tags[t], tag) || tag_under(in->tags[t], tag);
    g_mutex_unlock(&A.info_lock);
    return r;
}

/* Make sure path is in the index once the scan is done (photos restored from the Trash are not). */
static void info_need(const char* path) {
    if (!g_atomic_int_get(&A.scan_done))
        return;
    g_mutex_lock(&A.info_lock);
    gboolean have = g_hash_table_contains(A.info, path);
    g_mutex_unlock(&A.info_lock);
    if (!have)
        info_refresh(path);
}

/* Date key of a photo; 0 when unknown or not read yet. */
static long long date_key_of(const char* path) {
    info_need(path);
    g_mutex_lock(&A.info_lock);
    Info*     in = g_hash_table_lookup(A.info, path);
    long long k  = in ? in->dkey : 0;
    g_mutex_unlock(&A.info_lock);
    return k;
}

/* Is the grid filter on? */
static gboolean filter_on(void) {
    return (A.filt && A.filt->len) || A.filt_untagged || A.filt_kind || A.filt_rate;
}

/* Does photo `path` pass the filter? Photos not indexed yet do not. ff: the chips, case-folded. */
static gboolean filter_match(const char* path, char** ff, int nf) {
    if (A.filt_kind && (media_kind(path) == MEDIA_VIDEO) != (A.filt_kind == 2))
        return FALSE;
    if (!nf && !A.filt_untagged && !A.filt_rate) /* only the stills / videos choice is on */
        return TRUE;
    info_need(path);
    g_mutex_lock(&A.info_lock);
    Info*    in = g_hash_table_lookup(A.info, path);
    gboolean r  = FALSE;
    if (in && A.filt_rate) {
        int st = xmp_rating_state(in->rating);
        if (A.filt_rate == 1 ? st <= 0 : A.filt_rate == 2 ? st >= 0 : st < 0) {
            g_mutex_unlock(&A.info_lock);
            return FALSE;
        }
        if (!nf && !A.filt_untagged) {
            g_mutex_unlock(&A.info_lock);
            return TRUE;
        }
    }
    if (in) {
        int want = nf + (A.filt_untagged ? 1 : 0);
        int hits = 0;
        for (int c = 0; c < nf; c++) {
            size_t l = strlen(ff[c]);
            for (int t = 0; t < in->nt; t++) {
                const char* x = in->ftags[t];
                if (!strncmp(x, ff[c], l) && (x[l] == 0 || x[l] == '/')) {
                    hits++;
                    break;
                }
            }
        }
        if (A.filt_untagged && in->nt == 0)
            hits++;
        r = A.filt_any ? hits > 0 : hits == want;
    }
    g_mutex_unlock(&A.info_lock);
    return r;
}

/* Work out which photos the filter shows, and which are left out as hidden. With no filter and none hidden there is
 * no set: everything is shown. */
static void filter_compute(void) {
    gboolean on  = filter_on();
    A.filt_dirty = FALSE;
    A.filt_gen++;
    g_free(A.filt_set);
    g_free(A.hid);
    A.filt_set = NULL;
    A.filt_m   = 0;
    A.hid      = NULL;
    A.hid_n    = 0;
    if (!on && A.show_hidden)
        return;
    int    nf = (int)A.filt->len;
    char** ff = g_new0(char*, nf + 1);
    for (int c = 0; c < nf; c++)
        ff[c] = tag_fold(A.filt->pdata[c]);
    A.filt_set = g_new(long, A.pl->n + 1);
    A.hid      = g_new(long, A.pl->n + 1);
    for (size_t i = 0; i < A.pl->n; i++)
        if (photo_hidden(A.pl->paths[i]))
            A.hid[A.hid_n++] = (long)i;
        else if (!on || filter_match(A.pl->paths[i], ff, nf))
            A.filt_set[A.filt_m++] = (long)i;
    g_strfreev(ff);
    if (!on && !A.hid_n) {
        g_free(A.filt_set);
        A.filt_set = NULL;
        A.filt_m   = 0;
    }
}

/* Take photos that are hidden now out of what is shown. A filter is not applied again: photos that no longer match it
 * stay until the user asks (r). */
static void hidden_trim(void) {
    if (A.filt_dirty || !filter_on() || !A.filt_set) {
        A.filt_dirty = TRUE;
        return;
    }
    long m = 0;
    for (long i = 0; i < A.filt_m; i++)
        if (!photo_hidden(A.pl->paths[A.filt_set[i]]))
            A.filt_set[m++] = A.filt_set[i];
    A.filt_m = m;
    A.hid_n  = 0;
    for (size_t i = 0; i < A.pl->n; i++)
        if (photo_hidden(A.pl->paths[i]))
            A.hid[A.hid_n++] = (long)i;
    A.filt_gen++;
}

/* A photo's date or tags were saved: re-index it; a date change regroups the grid next time it is drawn. */
static void date_refresh(const char* path) {
    info_refresh(path);
    A.lay_ok = FALSE;
}

/* The layout must be rebuilt (photos added or removed): the filter is worked out again too. */
static void lay_invalidate(void) {
    A.lay_ok     = FALSE;
    A.filt_dirty = TRUE;
    hidden_changed(); /* a photo that came in may be a hidden one */
}

static void grid_geom(int* cols, int* cw, int* ch, int* lab);

/* Rebuild the layout when the width, thumbnail size, photo count or sort has changed. */
static void lay_ensure(void) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    gboolean dated = A.date_sort && g_atomic_int_get(&A.scan_done);
    if (A.filt_dirty)
        filter_compute();
    if (A.lay_ok && A.lay_cols == cols && A.lay_ch == ch && A.lay_n == (long)A.pl->n && A.lay_dated == dated &&
        A.lay_desc == A.sort_desc && A.lay_fgen == A.filt_gen)
        return;
    long long* dk = NULL;
    if (dated) {
        dk = g_new(long long, A.pl->n + 1);
        for (size_t i = 0; i < A.pl->n; i++)
            dk[i] = date_key_of(A.pl->paths[i]);
    }
    layout_free(&A.L);
    gboolean f = A.filt_set != NULL;
    layout_build(&A.L, (long)A.pl->n, f ? A.filt_set : NULL, f ? A.filt_m : 0, cols, ch, DIVH, dk, A.sort_desc);
    g_free(dk);
    A.lay_ok         = TRUE;
    A.lay_cols       = cols;
    A.lay_ch         = ch;
    A.lay_n          = (long)A.pl->n;
    A.lay_dated      = dated;
    A.lay_desc       = A.sort_desc;
    A.lay_fgen       = A.filt_gen;
    gboolean ordered = dated || f;
    thumbs_set_order(A.thumbs, ordered ? A.L.ord : NULL, A.L.n, ordered ? A.L.pos : NULL, A.L.total);
}

/* The photo `d` places after (or before) idx in the order shown, or idx itself at the ends. */
static long neigh(long idx, long d) {
    lay_ensure();
    if (!A.L.n)
        return idx;
    if (A.L.pos[idx] < 0)
        return A.L.ord[0];
    long p = A.L.pos[idx] + d;
    if (p < 0)
        p = 0;
    if (p >= A.L.n)
        p = A.L.n - 1;
    return A.L.ord[p];
}

/* The photo d places after (or before) idx in the list, hidden ones not counted; -1 when there is none. */
static long step(long idx, long d) {
    long dir  = d < 0 ? -1 : 1;
    long left = labs(d);
    long i    = idx;
    while (left) {
        i += dir;
        if (i < 0 || i >= (long)A.pl->n)
            return -1;
        if (!photo_hidden(A.pl->paths[i]))
            left--;
    }
    return i;
}

/* idx if it is not hidden, else the next photo in the list that is not, else the one before; -1 when all are. */
static long shown_near(long idx) {
    if (idx < 0 || idx >= (long)A.pl->n || !photo_hidden(A.pl->paths[idx]))
        return idx;
    long i = step(idx, 1);
    return i >= 0 ? i : step(idx, -1);
}

/* The photo `rows` rows below idx (above if negative), in the same column where possible. */
static long vneigh(long idx, long rows) {
    lay_ensure();
    if (!A.L.n)
        return idx;
    return A.L.ord[layout_vmove(&A.L, A.L.pos[idx], rows)];
}

/* idx if the grid shows it, else the first photo shown (or idx when none is). */
static long shown_or_first(long idx) {
    lay_ensure();
    return A.L.pos[idx] >= 0 || !A.L.n ? idx : A.L.ord[0];
}

/* Cell geometry for the current thumbnail size and width. */
static void grid_geom(int* cols, int* cw, int* ch, int* lab) {
    int vw = gtk_widget_get_allocated_width(A.grid_area);
    *lab   = A.gsize >= 120 ? 16 : 0;
    *cw    = A.gsize + GGAP;
    *ch    = A.gsize + GGAP + *lab;
    *cols  = (vw - GGAP) / *cw;
    if (*cols < 1)
        *cols = 1;
}

/* Display positions of the photos in the visible rows (lo > hi: none). */
static void grid_range(long* lo, long* hi) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    lay_ensure();
    double v    = gtk_adjustment_get_value(A.gadj);
    double page = gtk_widget_get_allocated_height(A.grid_area);
    layout_visible(&A.L, ch, v, v + page, lo, hi);
}

/* Size the scroll range for the photo count. */
static void grid_adjust(void) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    lay_ensure();
    double page = gtk_widget_get_allocated_height(A.grid_area);
    gtk_adjustment_configure(A.gadj,
                             gtk_adjustment_get_value(A.gadj),
                             0,
                             A.L.height + GGAP,
                             ch * 0.5,
                             page * 0.9,
                             page);
}

/* Scroll so photo idx is in view. */
static void grid_ensure_visible(long idx) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    double v    = gtk_adjustment_get_value(A.gadj);
    double page = gtk_widget_get_allocated_height(A.grid_area);
    lay_ensure();
    if (idx < 0 || A.L.pos[idx] < 0)
        return;
    long   r  = A.L.row[A.L.pos[idx]];
    double y0 = (double)A.L.ry[r];
    if (A.L.nsec > 0)
        y0 -= DIVH; /* the pinned heading covers the top strip; the first row under a divider shows it too */
    if (y0 < v)
        gtk_adjustment_set_value(A.gadj, y0);
    else if (A.L.ry[r] + ch > v + page)
        gtk_adjustment_set_value(A.gadj, A.L.ry[r] + ch - page);
}

/* Scroll so photo idx is in the middle. */
static void grid_center(long idx) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    double page = gtk_widget_get_allocated_height(A.grid_area);
    lay_ensure();
    if (idx < 0 || A.L.pos[idx] < 0)
        return;
    gtk_adjustment_set_value(A.gadj, (double)A.L.ry[A.L.row[A.L.pos[idx]]] + ch / 2.0 - page / 2);
}

/* Photo under window position (x, y), or -1. */
static long grid_hit(double x, double y) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    int vw  = gtk_widget_get_allocated_width(A.grid_area);
    int pad = (vw - cols * cw) / 2;
    if (pad < 0)
        pad = 0;
    double fx = x - pad - GGAP / 2.0;
    double fy = y + gtk_adjustment_get_value(A.gadj) - GGAP / 2.0;
    if (fx < 0 || fy < 0)
        return -1;
    lay_ensure();
    double sy;
    if (sticky_section(gtk_adjustment_get_value(A.gadj), &sy) >= 0 && y < sy + DIVH)
        return -1; /* the pinned heading is over this spot */
    long col = (long)(fx / cw);
    long row = layout_row_at(&A.L, ch, fy);
    if (col >= cols || row < 0 || col >= A.L.rcount[row])
        return -1;
    return A.L.ord[A.L.rstart[row] + col];
}

/* "2026-10-05 Sat  ·  12 photos" for a day section; partial dates give "2026-10" or "1985". */
static char* section_label(long long day, long count) {
    static const char* wd[] = {"", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};
    int                y    = (int)(day / 10000);
    int                m    = (int)(day / 100 % 100);
    int                d    = (int)(day % 100);
    char*              when;
    if (!day)
        when = g_strdup("No date");
    else if (!m && d == 5)
        when = g_strdup_printf("c. %04d", y);
    else if (!m && d >= 1 && d <= 4) {
        static const char* const part[] = {"", "", "early ", "mid ", "late "};
        when                            = g_strdup_printf("%s%ds", part[d], y / 10 * 10);
    }
    else if (!m)
        when = g_strdup_printf("%04d", y);
    else if (!d || !g_date_valid_dmy(d, m, y))
        when = g_strdup_printf("%04d-%02d", y, m);
    else {
        GDate* g = g_date_new_dmy(d, m, y);
        when     = g_strdup_printf("%04d-%02d-%02d %s", y, m, d, wd[g_date_get_weekday(g)]);
        g_date_free(g);
    }
    char* r = g_strdup_printf("%s  \u00B7  %ld photo%s", when, count, count == 1 ? "" : "s");
    g_free(when);
    return r;
}

/* Draw the heading of section k (date, photo count and the grey line) with its top at y. */
static void draw_divider_at(cairo_t* cr, PangoLayout* lay, long k, double y, int vw, int pad) {
    char* t = section_label(A.L.sec[k].day, A.L.sec[k].count);
    pango_layout_set_text(lay, t, -1);
    g_free(t);
    int tw;
    int th;
    pango_layout_get_pixel_size(lay, &tw, &th);
    double ty = y + (DIVH - GGAP - th) / 2.0 + 4;
    cairo_set_source_rgb(cr, 0.88, 0.88, 0.9);
    cairo_move_to(cr, pad + GGAP / 2.0, ty);
    pango_cairo_show_layout(cr, lay);
    cairo_set_source_rgb(cr, 0.4, 0.4, 0.44);
    cairo_set_line_width(cr, 1);
    double ly = ty + th / 2.0 + 0.5;
    cairo_move_to(cr, pad + GGAP / 2.0 + tw + 10, ly);
    cairo_line_to(cr, vw - pad - GGAP / 2.0, ly);
    cairo_stroke(cr);
}

/* The section whose heading has scrolled off the top and so stays pinned there, or -1 (also in file order). *ypos is
 * where its heading's top goes: 0, or higher while the next section's heading pushes it up and out. */
static long sticky_section(double val, double* ypos) {
    long k = -1;
    for (long i = 0; i < A.L.nsec; i++)
        if (A.L.sec[i].y + GGAP / 2.0 - val < 0)
            k = i;
    if (k < 0)
        return -1;
    *ypos = 0;
    if (k + 1 < A.L.nsec) {
        double ny = A.L.sec[k + 1].y + GGAP / 2.0 - val;
        if (ny < DIVH)
            *ypos = ny - DIVH;
    }
    return k;
}

/* Draw the date divider lines in the visible part of the grid. */
static void draw_dividers(cairo_t* cr, int vw, int vh, int cw) {
    if (!A.L.nsec)
        return;
    int cols = A.lay_cols;
    int pad  = (vw - cols * cw) / 2;
    if (pad < 0)
        pad = 0;
    double                val = gtk_adjustment_get_value(A.gadj);
    PangoLayout*          lay = pango_cairo_create_layout(cr);
    PangoFontDescription* fd  = pango_font_description_from_string("Sans Bold 10");
    pango_layout_set_font_description(lay, fd);
    pango_font_description_free(fd);
    for (long k = 0; k < A.L.nsec; k++) {
        double y = A.L.sec[k].y - val + GGAP / 2.0;
        if (y > vh || y + DIVH < 0)
            continue;
        draw_divider_at(cr, lay, k, y, vw, pad);
    }
    g_object_unref(lay);
}

/* The heading of the section being scrolled through, pinned over the top of the grid (on an opaque band, so the
 * thumbnails slide under it). */
static void draw_sticky_divider(cairo_t* cr, int vw, int cw) {
    double ypos;
    long   k = sticky_section(gtk_adjustment_get_value(A.gadj), &ypos);
    if (k < 0)
        return;
    int pad = (vw - A.lay_cols * cw) / 2;
    if (pad < 0)
        pad = 0;
    cairo_set_source_rgb(cr, 0.13, 0.13, 0.14);
    cairo_rectangle(cr, 0, ypos, vw, DIVH);
    cairo_fill(cr);
    PangoLayout*          lay = pango_cairo_create_layout(cr);
    PangoFontDescription* fd  = pango_font_description_from_string("Sans Bold 10");
    pango_layout_set_font_description(lay, fd);
    pango_font_description_free(fd);
    draw_divider_at(cr, lay, k, ypos, vw, pad);
    g_object_unref(lay);
}

/* Paint the visible thumbnails with selection and cursor marks. */
static gboolean on_grid_draw(GtkWidget* w, cairo_t* cr, gpointer d) {
    int vw = gtk_widget_get_allocated_width(w);
    int vh = gtk_widget_get_allocated_height(w);
    cairo_set_source_rgb(cr, 0.13, 0.13, 0.14);
    cairo_paint(cr);
    if (!A.pl->n)
        return TRUE;
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    long lo;
    long hi;
    grid_range(&lo, &hi);
    thumbs_window(A.thumbs, lo, hi);
    thumbs_prefetch(A.thumbs, A.L.n, 6 * (hi - lo + 1), A.gsize);
    draw_dividers(cr, vw, vh, cw);
    if (!A.L.n) {
        PangoLayout* el = gtk_widget_create_pango_layout(
            w,
            A.hid_n && A.hid_n == (long)A.pl->n ? "Every photo here is hidden  (Ctrl+H shows them)"
            : g_atomic_int_get(&A.scan_done)    ? "No photos match the filter"
                                                : "No photos match the filter yet (still indexing)");
        cairo_set_source_rgb(cr, 0.75, 0.75, 0.75);
        cairo_move_to(cr, 20, 20);
        pango_cairo_show_layout(cr, el);
        g_object_unref(el);
    }
    double val = gtk_adjustment_get_value(A.gadj);
    int    pad = (vw - cols * cw) / 2;
    int    S   = A.gsize;
    if (pad < 0)
        pad = 0;
    PangoLayout* lay = NULL;
    if (lab) {
        lay                      = gtk_widget_create_pango_layout(w, NULL);
        PangoFontDescription* fd = pango_font_description_from_string("Sans 8");
        pango_layout_set_font_description(lay, fd);
        pango_font_description_free(fd);
        pango_layout_set_width(lay, S * PANGO_SCALE);
        pango_layout_set_ellipsize(lay, PANGO_ELLIPSIZE_MIDDLE);
    }
    for (long p = lo; p <= hi; p++) {
        long   i = A.L.ord[p];
        double x = pad + A.L.col[p] * cw + GGAP / 2.0;
        double y = A.L.ry[A.L.row[p]] - val + GGAP / 2.0;
        if (y > vh || y + ch < 0)
            continue;
        if (A.sel[i]) {
            cairo_set_source_rgb(cr, 0.18, 0.44, 0.69);
            cairo_rectangle(cr, x - 4, y - 4, S + 8, S + 8 + lab);
            cairo_fill(cr);
        }
        GdkPixbuf* pb = thumbs_get(A.thumbs, i, S);
        if (pb) {
            int    pw = gdk_pixbuf_get_width(pb);
            int    ph = gdk_pixbuf_get_height(pb);
            double sc = (double)S / pw < (double)S / ph ? (double)S / pw : (double)S / ph;
            cairo_save(cr);
            cairo_translate(cr, x + (S - pw * sc) / 2, y + (S - ph * sc) / 2);
            cairo_scale(cr, sc, sc);
            gdk_cairo_set_source_pixbuf(cr, pb, 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        else {
            cairo_set_source_rgb(cr, 0.2, 0.2, 0.22);
            cairo_rectangle(cr, x, y, S, S);
            cairo_fill(cr);
        }
        if (media_kind(A.pl->paths[i]) == MEDIA_VIDEO)
            draw_play_badge(cr, x + S / 2.0, y + S / 2.0, MAX(8, S / 8));
        int rate = xmp_rating_state(info_rating(A.pl->paths[i]));
        if (rate < 0) { /* disliked: faded, so the bad ones recede */
            cairo_set_source_rgba(cr, 0.13, 0.13, 0.14, 0.45);
            cairo_rectangle(cr, x, y, S, S);
            cairo_fill(cr);
        }
        if (rate) {
            double hr = MAX(7.0, S / 11.0);
            cairo_arc(cr, x + S - hr - 4, y + hr + 4, hr + 3, 0, 2 * G_PI);
            cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
            cairo_fill(cr);
            draw_rating_icon(cr, rate, x + S - hr - 4, y + hr + 4.5, hr);
        }
        if (g_hash_table_contains(A.pending_del, A.pl->paths[i])) { /* queued for the Trash: a red cross */
            cairo_set_source_rgba(cr, 0.85, 0.15, 0.1, 0.85);
            cairo_set_line_width(cr, 4);
            cairo_move_to(cr, x + 6, y + 6);
            cairo_line_to(cr, x + S - 6, y + S - 6);
            cairo_move_to(cr, x + S - 6, y + 6);
            cairo_line_to(cr, x + 6, y + S - 6);
            cairo_stroke(cr);
        }
        if (i == A.cur) {
            cairo_set_source_rgb(cr, 0.96, 0.65, 0.14);
            cairo_set_line_width(cr, 2.5);
            cairo_rectangle(cr, x - 2, y - 2, S + 4, S + 4);
            cairo_stroke(cr);
        }
        if (lay) {
            char* b = g_path_get_basename(A.pl->paths[i]);
            pango_layout_set_text(lay, b, -1);
            g_free(b);
            if (A.sel[i])
                cairo_set_source_rgb(cr, 1, 1, 1);
            else
                cairo_set_source_rgb(cr, 0.75, 0.75, 0.75);
            cairo_move_to(cr, x, y + S + 2);
            pango_cairo_show_layout(cr, lay);
        }
    }
    if (lay)
        g_object_unref(lay);
    draw_sticky_divider(cr, vw, cw);
    return TRUE;
}

/* New thumbnails arrived. */
static void grid_ready(gpointer d) {
    if (A.grid_mode)
        gtk_widget_queue_draw(A.grid_area);
}

/* Make photo idx the one whose tags the panel shows (no image is loaded). */
static void focus_photo(long idx) {
    if (idx < 0 || idx >= (long)A.pl->n || idx == A.cur)
        return;
    flush();
    clear_add_box();
    A.cur = idx;
    load_photo_data(idx);
}

/* Empty the selection. */
static void sel_clear(void) {
    memset(A.sel, 0, A.pl->n);
    A.sel_n = 0;
}

/* Select just idx. */
static void sel_only(long idx) {
    sel_clear();
    A.sel[idx] = 1;
    A.sel_n    = 1;
    A.anchor   = idx;
    focus_photo(idx);
    selection_changed();
}

/* Select everything from photo a to photo b in the order shown (replacing the selection); the cursor goes to `cursor`.
 */
static void sel_range(long a, long b, long cursor) {
    lay_ensure();
    a = A.L.pos[a];
    b = A.L.pos[b];
    if (b < 0)
        return;
    if (a < 0)
        a = b;
    if (a > b) {
        long t = a;
        a      = b;
        b      = t;
    }
    sel_clear();
    for (long p = a; p <= b; p++)
        A.sel[A.L.ord[p]] = 1;
    A.sel_n = b - a + 1;
    focus_photo(cursor);
    selection_changed();
}

/* Add or remove idx. */
static void sel_toggle(long idx) {
    A.sel[idx] ^= 1;
    A.sel_n += A.sel[idx] ? 1 : -1;
    A.anchor = idx;
    focus_photo(idx);
    selection_changed();
}

/* Move the cursor to `to`, extending the selection from the anchor or replacing it. */
static void grid_move(long to, gboolean extend) {
    if (!commit_add_box())
        return;
    if (to < 0)
        to = 0;
    if (to >= (long)A.pl->n)
        to = (long)A.pl->n - 1;
    if (extend)
        sel_range(A.anchor >= 0 ? A.anchor : A.cur, to, to);
    else
        sel_only(to);
    grid_ensure_visible(to);
}

/* Show or hide the tag panel. */
static void show_panel(gboolean on) {
    if (on == A.panel_open)
        return;
    int total = gtk_widget_get_allocated_width(A.paned);
    if (!on)
        A.panel_w = gtk_widget_get_allocated_width(A.panel);
    A.panel_open = on;
    gtk_widget_set_visible(A.panel, on);
    gtk_widget_set_tooltip_text(A.tab_btn, on ? "Collapse the tag panel  (e)" : "Expand the tag panel  (e)");
    if (on) {
        int w = A.panel_w > 200 ? A.panel_w : 560;
        gtk_paned_set_position(GTK_PANED(A.paned), total - w - 24);
    }
    else {
        gtk_paned_set_position(GTK_PANED(A.paned), total);
    }
}

/* "Tags on this photo" always gets at least a quarter of the pane's height (more when the photo has many tags). */
static void on_tagspane_size(GtkWidget* w, GdkRectangle* r, gpointer d) {
    static int last = -1;
    int        h    = r->height / 4 - 40; /* less the heading row and the panel's padding */
    if (h < 0)
        h = 0;
    if (abs(h - last) > 2) {
        last = h;
        gtk_widget_set_size_request(A.cur_box, -1, h);
    }
}

/* Collapse or expand the details pane, keeping its tab. */
static void show_details(gboolean on) {
    if (on == A.det_open)
        return;
    int total = gtk_widget_get_allocated_height(A.panel);
    if (!on)
        A.det_pos = gtk_paned_get_position(GTK_PANED(A.panel));
    A.det_open = on;
    gtk_widget_set_visible(A.det_content, on);
    gtk_widget_set_tooltip_text(A.det_tab, on ? "Collapse the details pane" : "Expand the details pane");
    gtk_paned_set_position(GTK_PANED(A.panel), on ? (A.det_pos > 100 ? A.det_pos : 560) : total);
}

/* The little tab on the stacked divider. */
static void on_det_tab(GtkButton* b, gpointer d) {
    show_details(!A.det_open);
}

/* The little tab on the divider. */
static void on_tab(GtkButton* b, gpointer d) {
    show_panel(!A.panel_open);
}

/* Timer: a plain click on a member of a set, not followed by a double click, collapses the set to it. */
static gboolean coll_cb(gpointer d) {
    A.coll_timer = 0;
    if (A.drag_idx >= 0) /* the button is still down: it may be a drag of the whole set; decide on release */
        A.rel_sel = (long)GPOINTER_TO_SIZE(d);
    else if (A.grid_mode)
        sel_only((long)GPOINTER_TO_SIZE(d) - 1);
    return G_SOURCE_REMOVE;
}

/* After leaving the grid: load the photo once the image area has its size. */
static gboolean back_idle(gpointer d) {
    if (A.grid_mode)
        return G_SOURCE_REMOVE;
    if (gtk_widget_get_allocated_width(A.canvas) < 50)
        return G_SOURCE_CONTINUE;
    show_photo(A.cur);
    return G_SOURCE_REMOVE;
}

static long grid_pending = -1; /* photo to centre once the grid has its size */

/* Switch between the single photo and the grid. */
static void set_grid_mode(gboolean on) {
    if (on == A.grid_mode || A.cur < 0)
        return;
    if (!commit_add_box()) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_grid), A.grid_mode);
        return;
    }
    fix_reject();
    video_stop();
    flush();
    if (!on) { /* never on to a hidden photo */
        long v = shown_near(A.cur);
        if (v < 0) {
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_grid), TRUE);
            status("every photo here is hidden  (Ctrl+H shows them)");
            return;
        }
        focus_photo(v);
    }
    A.grid_mode = on;
    if (A.coll_timer) {
        g_source_remove(A.coll_timer);
        A.coll_timer = 0;
    }
    gtk_stack_set_visible_child_name(GTK_STACK(A.stack), on ? "grid" : "single");
    gtk_widget_set_visible(A.grid_scale, on);
    gtk_widget_set_visible(A.btn_sort, on);
    gtk_widget_set_visible(A.btn_tools, on);
    gtk_widget_set_visible(A.btn_zoom, !on);
    gtk_widget_set_visible(A.rot_box, !on);
    gtk_widget_set_visible(A.fix_box, FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_grid), on);
    if (on) {
        long sc = shown_or_first(A.cur);
        if (sc != A.cur)
            focus_photo(sc);
        sel_clear();
        A.sel[A.cur] = 1;
        A.sel_n      = 1;
        A.anchor     = A.cur;
        grid_pending = A.cur;
        if (gtk_widget_get_allocated_width(A.grid_area) > 50) {
            grid_adjust();
            grid_center(A.cur);
            grid_pending = -1;
        }
        gtk_widget_grab_focus(A.grid_area);
    }
    else {
        gtk_widget_grab_focus(A.canvas);
        g_idle_add(back_idle, NULL);
    }
    selection_changed();
}

/* Rebuild the layout for the current sort, keeping the current photo in view. */
static void regroup(void) {
    A.lay_ok = FALSE;
    grid_adjust();
    if (A.cur >= 0)
        grid_center(A.cur);
    gtk_widget_queue_draw(A.grid_area);
}

/* The sort button's label for the current order. */
static const char* sort_label(void) {
    return !A.date_sort ? "by file" : A.sort_desc ? "by date \u2193" : "by date \u2191";
}

/* Set the grid order: file order, or by date oldest first (\u2191) or newest first (\u2193). */
static void set_sort(gboolean dated, gboolean desc) {
    desc = dated && desc;
    if (dated == A.date_sort && desc == A.sort_desc)
        return;
    A.date_sort = dated;
    A.sort_desc = desc;
    gtk_button_set_label(GTK_BUTTON(A.btn_sort), sort_label());
    regroup();
    if (dated && !g_atomic_int_get(&A.scan_done))
        status("the grid groups by date when indexing finishes");
    else
        status(!dated ? "grid in file name order"
               : desc ? "grid by photo date, newest first"
                      : "grid by photo date, oldest first");
}

/* Next order: date up, date down, filename. */
static void sort_next(void) {
    if (!A.date_sort)
        set_sort(TRUE, FALSE);
    else if (!A.sort_desc)
        set_sort(TRUE, TRUE);
    else
        set_sort(FALSE, FALSE);
}

/* After the shown set changed: keep the cursor on a shown photo, the selection within what is shown. */
static void grid_fix_cursor(void) {
    lay_ensure();
    if (!A.L.n) {
        sel_clear();
        selection_changed();
    }
    else {
        long c = A.cur >= 0 ? shown_or_first(A.cur) : A.L.ord[0];
        sel_only(c);
        grid_adjust();
        grid_center(c);
    }
    gtk_widget_queue_draw(A.grid_area);
}

/* "212 of 100000 shown" beside the filter. */
static void filter_count(void) {
    if (!A.fcount)
        return;
    lay_ensure();
    if (!filter_on()) {
        char* h = A.hid_n ? g_strdup_printf("%ld hidden", A.hid_n) : g_strdup("");
        gtk_label_set_text(GTK_LABEL(A.fcount), h);
        g_free(h);
        return;
    }
    char* t = g_strdup_printf("%ld of %ld shown%s",
                              A.L.n,
                              (long)A.pl->n - A.hid_n,
                              g_atomic_int_get(&A.scan_done) ? "" : "  (indexing: more may match)");
    gtk_label_set_text(GTK_LABEL(A.fcount), t);
    g_free(t);
}

static void render_fchips(void);

/* The filter changed: work out what is shown and redraw. */
static void filter_changed(void) {
    A.filt_dirty = TRUE;
    render_fchips();
    regroup();
    grid_fix_cursor();
    filter_count();
}

/* Drop every filter criterion. */
static void filter_clear(void) {
    g_ptr_array_set_size(A.filt, 0);
    A.filt_untagged = FALSE;
    A.filt_kind     = 0;
    A.filt_rate     = 0;
    gtk_button_set_label(GTK_BUTTON(A.btn_fkind), "stills + videos");
    gtk_button_set_label(GTK_BUTTON(A.btn_frate), "any rating");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_funt), FALSE); /* its handler refilters */
    filter_changed();
}

/* Apply the filter again (photos whose tags were changed may drop out or come in). */
static void filter_refresh(void) {
    if (filter_on())
        filter_changed();
}

/*
 *  -- Hidden photos: tagged Hide, or anything under it (or the older Hidden) --
 */

/* Some photo became hidden, or stopped being: bring the view up to date soon. Any thread. */
static void hidden_changed(void) {
    if (!A.show_hidden && g_atomic_int_compare_and_exchange(&A.hid_pending, 0, 1))
        g_timeout_add(50, hidden_sync, NULL);
}

/* Take hidden photos out of the grid and the selection, and move on from one that is on screen. */
static gboolean hidden_sync(gpointer d) {
    if (A.job && (A.job->kind == JOB_SET || A.job->kind == JOB_RENAME))
        return G_SOURCE_CONTINUE; /* a set of photos goes together, once all are written */
    g_atomic_int_set(&A.hid_pending, 0);
    if (A.show_hidden || A.cur < 0 || !A.pl->n)
        return G_SOURCE_REMOVE;
    long     c    = A.cur;
    gboolean gone = photo_hidden(A.pl->paths[c]);
    if (gone) { /* the next one in the order shown, else the one before */
        c = -1;
        if (A.grid_mode && A.lay_ok && A.lay_n == (long)A.pl->n && A.L.pos[A.cur] >= 0) {
            long p = A.L.pos[A.cur];
            for (long i = p + 1; i < A.L.n && c < 0; i++)
                if (!photo_hidden(A.pl->paths[A.L.ord[i]]))
                    c = A.L.ord[i];
            for (long i = p - 1; i >= 0 && c < 0; i--)
                if (!photo_hidden(A.pl->paths[A.L.ord[i]]))
                    c = A.L.ord[i];
        }
        else
            c = shown_near(A.cur);
    }
    hidden_trim();
    if (!A.grid_mode) {
        if (gone && c >= 0)
            show_photo(c);
        else if (gone)
            set_grid_mode(TRUE); /* nothing left to show: an empty grid, below */
        else
            update_info_label();
        if (!A.grid_mode) {
            filter_count();
            return G_SOURCE_REMOVE;
        }
    }
    long n = 0;
    for (size_t i = 0; i < A.pl->n; i++)
        if (A.sel[i] && photo_hidden(A.pl->paths[i])) {
            A.sel[i] = 0;
            A.sel_n--;
            n++;
        }
    lay_ensure();
    if (!A.L.n) {
        sel_clear();
        selection_changed();
        if (A.hid_n == (long)A.pl->n)
            status("every photo here is hidden  (Ctrl+H shows them)");
    }
    else if (gone || (n && !A.sel_n)) {
        sel_only(shown_or_first(c >= 0 ? c : A.cur));
        grid_adjust();
        grid_ensure_visible(A.cur);
    }
    else {
        if (n)
            selection_changed();
        grid_adjust();
        update_info_label();
    }
    filter_count();
    gtk_widget_queue_draw(A.grid_area);
    return G_SOURCE_REMOVE;
}

/* The hidden button (Ctrl+H): show hidden photos like any other, or leave them out. Remembered for next time. */
static void on_hidden(GtkToggleButton* b, gpointer d) {
    gboolean on = gtk_toggle_button_get_active(b);
    if (on == A.show_hidden)
        return;
    if (!on)
        flush(); /* a Hide tag just added counts */
    A.show_hidden = on;
    if (A.save_state)
        state_set_flag("show-hidden", on);
    if (on) {
        long n       = A.hid_n;
        A.filt_dirty = TRUE;
        regroup();
        if (A.grid_mode && !A.sel_n)
            grid_fix_cursor();
        filter_count();
        update_info_label();
        status("hidden photos are shown (%ld)", n);
    }
    else {
        if (hidden_sync(NULL)) /* a job is still tagging: when it is done */
            hidden_changed();
        if (A.hid_n < (long)A.pl->n)
            status("hidden photos are not shown (%ld)", A.hid_n);
    }
}

/* Add the comma-separated tags in txt as filter chips. */
static void filter_add_list(const char* txt) {
    char**   bits = g_strsplit(txt, ",", -1);
    gboolean any  = FALSE;
    for (char** b = bits; *b; b++) {
        char* t0 = tag_normalize(*b);
        if (!t0)
            continue;
        char* t = t0; /* typed names are used as they are: no synonyms in the filter */
        char* c = vocab_canon(t);
        if (c) {
            g_free(t);
            t = c;
        }
        gboolean dup = FALSE;
        for (guint i = 0; i < A.filt->len; i++)
            dup |= tag_same(A.filt->pdata[i], t);
        if (dup)
            g_free(t);
        else {
            g_ptr_array_add(A.filt, t);
            any = TRUE;
        }
    }
    g_strfreev(bits);
    if (any)
        filter_changed();
}

/* A filter chip was clicked: remove it. */
static void on_fchip(GtkButton* b, gpointer d) {
    const char* t = g_object_get_data(G_OBJECT(b), "tag");
    for (guint i = 0; i < A.filt->len; i++)
        if (!strcmp(A.filt->pdata[i], t)) {
            g_ptr_array_remove_index(A.filt, i);
            break;
        }
    filter_changed();
}

/* Show the chips. */
static void render_fchips(void) {
    GList* l = gtk_container_get_children(GTK_CONTAINER(A.fchips));
    for (GList* i = l; i; i = i->next)
        gtk_widget_destroy(i->data);
    g_list_free(l);
    for (guint i = 0; i < A.filt->len; i++) {
        char*      lab = g_strdup_printf("%s  \u00D7", (char*)A.filt->pdata[i]);
        GtkWidget* b   = nofocus(gtk_button_new_with_label(lab));
        g_free(lab);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "chip");
        gtk_widget_set_tooltip_text(b, "Remove from the filter  (Backspace in the empty filter box removes the last)");
        g_object_set_data_full(G_OBJECT(b), "tag", g_strdup(A.filt->pdata[i]), g_free);
        g_signal_connect(b, "clicked", G_CALLBACK(on_fchip), NULL);
        gtk_box_pack_start(GTK_BOX(A.fchips), b, FALSE, FALSE, 0);
    }
    gtk_widget_show_all(A.fchips);
}

/* match all / match any. */
static void on_fany(GtkToggleButton* b, gpointer d) {
    A.filt_any = gtk_toggle_button_get_active(b);
    gtk_button_set_label(GTK_BUTTON(b), A.filt_any ? "any" : "all");
    if (A.filt && A.filt->len + (A.filt_untagged ? 1 : 0) > 1)
        filter_changed();
}

/* The "untagged" criterion. */
static void on_funt(GtkToggleButton* b, gpointer d) {
    gboolean on = gtk_toggle_button_get_active(b);
    if (on == A.filt_untagged)
        return;
    A.filt_untagged = on;
    filter_changed();
}

/* The stills / videos choice: both, then stills only, then videos only. */
static void filter_kind_next(void) {
    A.filt_kind = (A.filt_kind + 1) % 3;
    gtk_button_set_label(GTK_BUTTON(A.btn_fkind),
                         (const char*[]){"stills + videos", "stills only", "videos only"}[A.filt_kind]);
    filter_changed();
}

/* The rating choice: any, liked, disliked, not disliked. */
static void filter_rate_next(void) {
    A.filt_rate = (A.filt_rate + 1) % 4;
    gtk_button_set_label(GTK_BUTTON(A.btn_frate),
                         (const char*[]){"any rating", "\u2605 liked", "disliked", "not disliked"}[A.filt_rate]);
    filter_changed();
}

/* Sort button: cycles the grid order. */
static void on_btn_sort(GtkButton* b, gpointer d) {
    sort_next();
}

/* Grid resized: refit the scroll range. */
static void on_grid_size(GtkWidget* w, GdkRectangle* r, gpointer d) {
    grid_adjust();
    if (grid_pending >= 0 && r->width > 50) {
        grid_center(grid_pending);
        grid_pending = -1;
    }
}

/* Wheel scrolls; Ctrl+wheel changes the thumbnail size. */
static gboolean on_grid_scroll(GtkWidget* w, GdkEventScroll* e, gpointer d) {
    double dy;
    if (e->direction == GDK_SCROLL_UP)
        dy = -1;
    else if (e->direction == GDK_SCROLL_DOWN)
        dy = 1;
    else if (e->direction == GDK_SCROLL_SMOOTH)
        dy = e->delta_y;
    else
        return FALSE;
    if (e->state & GDK_CONTROL_MASK) {
        gtk_range_set_value(GTK_RANGE(A.grid_scale), A.gsize - dy * 24);
        return TRUE;
    }
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    gtk_adjustment_set_value(A.gadj, gtk_adjustment_get_value(A.gadj) + dy * ch * 0.8);
    return TRUE;
}

/* Click, Shift-click (range), Ctrl-click (toggle), double-click. */
static gboolean on_grid_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->button == 1 && e->type == GDK_BUTTON_PRESS && !commit_add_box())
        return TRUE;
    gtk_widget_grab_focus(w);
    if (e->button != 1)
        return TRUE;
    long idx = grid_hit(e->x, e->y);
    if (e->type == GDK_2BUTTON_PRESS) {
        if (A.coll_timer) {
            g_source_remove(A.coll_timer);
            A.coll_timer = 0;
        }
        if (idx < 0)
            return TRUE;
        if (A.sel_n >= 2 && A.sel[idx]) { /* a set: open the tag panel to edit all of them */
            show_panel(TRUE);
            gtk_widget_grab_focus(A.entry);
            if (!A.read_only)
                status("editing %ld photos together", A.sel_n);
        }
        else {
            if (!A.sel[idx] || A.sel_n != 1)
                sel_only(idx);
            set_grid_mode(FALSE);
        }
        return TRUE;
    }
    if (e->type != GDK_BUTTON_PRESS || idx < 0)
        return TRUE;
    A.drag_idx = idx; /* may turn into a drag out of the window (on_grid_motion) */
    A.drag_x   = e->x;
    A.drag_y   = e->y;
    A.rel_sel  = 0;
    if (e->state & GDK_SHIFT_MASK) {
        sel_range(A.anchor >= 0 ? A.anchor : idx, idx, idx);
    }
    else if (e->state & GDK_CONTROL_MASK) {
        sel_toggle(idx);
    }
    else if (A.sel_n >= 2 && A.sel[idx]) {
        if (idx != A.cur) {
            focus_photo(idx);
            refresh_tag_ui();
            gtk_widget_queue_draw(A.grid_area);
        }
        if (A.coll_timer)
            g_source_remove(A.coll_timer);
        guint ms = 400;
        g_object_get(gtk_settings_get_default(), "gtk-double-click-time", &ms, NULL);
        A.coll_timer = g_timeout_add(ms + 60, coll_cb, GSIZE_TO_POINTER(idx + 1));
    }
    else if (A.sel_n >= 2) { /* a drag from here takes the set and this photo; only a plain click replaces the set */
        A.rel_sel = idx + 1;
    }
    else {
        sel_only(idx);
    }
    return TRUE;
}

/* Button up: a press that did not become a drag selects just that photo (when the set was kept for a drag). */
static gboolean on_grid_release(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->button != 1)
        return FALSE;
    long rs   = A.rel_sel;
    A.rel_sel = 0;
    if (A.drag_idx >= 0 && rs > 0 && A.grid_mode)
        sel_only(rs - 1);
    A.drag_idx = -1;
    return TRUE;
}

/* Pointer moved with the button down on a photo: far enough, and it is a drag of that photo (or of the set). */
static gboolean on_grid_motion(GtkWidget* w, GdkEventMotion* e, gpointer d) {
    if (A.drag_idx >= 0 && (e->state & GDK_BUTTON1_MASK) && gtk_drag_check_threshold(w, A.drag_x, A.drag_y, e->x, e->y))
        drag_files_start(w, e, A.drag_idx, TRUE);
    return FALSE;
}

/* Thumbnail size slider (or Ctrl+wheel): keep the same photos in view. */
static void on_gsize(GtkRange* r, gpointer d) {
    int ns = (int)(gtk_range_get_value(r) + 0.5);
    if (ns == A.gsize)
        return;
    long lo;
    long hi;
    grid_range(&lo, &hi);
    long target;
    if (A.cur >= 0 && A.L.pos[A.cur] >= 0 && A.L.pos[A.cur] >= lo && A.L.pos[A.cur] <= hi) {
        target = A.cur;
    }
    else {
        int cols;
        int cw;
        int ch;
        int lab;
        grid_geom(&cols, &cw, &ch, &lab);
        double mid = gtk_adjustment_get_value(A.gadj) + gtk_widget_get_allocated_height(A.grid_area) / 2.0;
        long   l2;
        long   h2;
        layout_visible(&A.L, ch, mid, mid + ch, &l2, &h2);
        target = A.L.n ? A.L.ord[l2 <= h2 ? l2 : (lo <= hi ? lo : 0)] : A.cur;
    }
    A.gsize = ns;
    grid_adjust();
    grid_center(target);
    gtk_widget_queue_draw(A.grid_area);
}

/* Keys in the grid; TRUE if used. */
static gboolean grid_key(guint k, GdkModifierType m) {
    int cols;
    int cw;
    int ch;
    int lab;
    grid_geom(&cols, &cw, &ch, &lab);
    gboolean sh   = m & GDK_SHIFT_MASK;
    long     page = gtk_widget_get_allocated_height(A.grid_area) / ch; /* rows */
    if (page < 1)
        page = 1;
    lay_ensure();
    switch (k) { /* filter keys work even when nothing is shown */
        case GDK_KEY_f:
            if (!(m & GDK_CONTROL_MASK)) {
                gtk_widget_grab_focus(A.fentry);
                return TRUE;
            }
            break;
        case GDK_KEY_a:
            if (!(m & GDK_CONTROL_MASK)) {
                gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_fany), !A.filt_any);
                return TRUE;
            }
            break;
        case GDK_KEY_u:
            gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_funt), !A.filt_untagged);
            return TRUE;
        case GDK_KEY_v:
            filter_kind_next();
            return TRUE;
        case GDK_KEY_H:
            filter_rate_next();
            return TRUE;
        case GDK_KEY_x:
            filter_clear();
            return TRUE;
        case GDK_KEY_r:
            filter_refresh();
            return TRUE;
        case GDK_KEY_s:
            sort_next();
            return TRUE;
    }
    if (!A.L.n && !(m & GDK_CONTROL_MASK) && k != GDK_KEY_Return && k != GDK_KEY_KP_Enter && k != GDK_KEY_Escape)
        return k != GDK_KEY_q && k != GDK_KEY_g && k != GDK_KEY_e && k != GDK_KEY_c; /* nothing to move over */
    if (m & GDK_CONTROL_MASK) {
        if (k == GDK_KEY_a) {
            lay_ensure();
            sel_clear();
            for (long p = 0; p < A.L.n; p++)
                A.sel[A.L.ord[p]] = 1;
            A.sel_n = A.L.n;
            selection_changed();
            return TRUE;
        }
        return FALSE;
    }
    switch (k) {
        case GDK_KEY_Left:
            grid_move(neigh(A.cur, -1), sh);
            return TRUE;
        case GDK_KEY_Right:
            grid_move(neigh(A.cur, 1), sh);
            return TRUE;
        case GDK_KEY_Up:
            grid_move(vneigh(A.cur, -1), sh);
            return TRUE;
        case GDK_KEY_Down:
            grid_move(vneigh(A.cur, 1), sh);
            return TRUE;
        case GDK_KEY_Page_Up:
            grid_move(vneigh(A.cur, -page), sh);
            return TRUE;
        case GDK_KEY_Page_Down:
            grid_move(vneigh(A.cur, page), sh);
            return TRUE;
        case GDK_KEY_Home:
            grid_move(A.L.ord[0], sh);
            return TRUE;
        case GDK_KEY_End:
            grid_move(A.L.ord[A.L.n - 1], sh);
            return TRUE;
        case GDK_KEY_space:
            sel_toggle(A.cur);
            return TRUE;
        case GDK_KEY_Escape:
            if (A.sel_n >= 2)
                sel_only(A.cur);
            return TRUE;
        case GDK_KEY_Return:
        case GDK_KEY_KP_Enter:
            if (A.sel_n >= 2) {
                show_panel(TRUE);
                gtk_widget_grab_focus(A.entry);
            }
            else
                set_grid_mode(FALSE);
            return TRUE;
        case GDK_KEY_plus:
        case GDK_KEY_equal:
        case GDK_KEY_KP_Add:
            gtk_range_set_value(GTK_RANGE(A.grid_scale), A.gsize + 24);
            return TRUE;
        case GDK_KEY_minus:
        case GDK_KEY_KP_Subtract:
            gtk_range_set_value(GTK_RANGE(A.grid_scale), A.gsize - 24);
            return TRUE;
        case GDK_KEY_p:
        case GDK_KEY_z:
        case GDK_KEY_BackSpace:
        case GDK_KEY_n:
        case GDK_KEY_b:
            return TRUE; /* single-photo keys: nothing to do here */
    }
    return FALSE;
}

/* Grid toggle button. */
static void on_btn_grid(GtkToggleButton* b, gpointer d) {
    set_grid_mode(gtk_toggle_button_get_active(b));
}

/* Move the photo (or every selected photo) to the Trash. */
static void delete_photos(void) {
    video_stop();
    if (ro_refuse())
        return;
    if (A.cur < 0)
        return;
    if (A.restoring) {
        status("wait for the restore to finish");
        return;
    }
    GArray* tg = g_array_new(FALSE, FALSE, sizeof(long));
    if (A.grid_mode && A.sel_n >= 1) {
        for (long i = 0; i < (long)A.pl->n; i++)
            if (A.sel[i])
                g_array_append_val(tg, i);
    }
    else {
        g_array_append_val(tg, A.cur);
    }
    char*      base = g_path_get_basename(A.pl->paths[g_array_index(tg, long, 0)]);
    char*      msg  = tg->len == 1 ? g_strdup_printf("Move \"%s\" to the Trash?", base)
                                   : g_strdup_printf("Move %u selected photos to the Trash?", tg->len);
    GtkWidget* q =
        gtk_message_dialog_new(GTK_WINDOW(A.win), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s", msg);
    g_free(msg);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(q),
                                             "They go to the Trash, not away for good. Restore (N) in qtag, or the "
                                             "file manager, puts them back.");
    gtk_dialog_add_button(GTK_DIALOG(q), "Cancel", GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(q), "Move to Trash", GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(q), GTK_RESPONSE_CANCEL);
    int resp = gtk_dialog_run(GTK_DIALOG(q));
    gtk_widget_destroy(q);
    g_free(base);
    if (resp != GTK_RESPONSE_OK) {
        g_array_free(tg, TRUE);
        return;
    }

    flush();
    Job* j   = g_new0(Job, 1);
    j->kind  = JOB_DELETE;
    j->paths = g_ptr_array_new_with_free_func(g_free);
    for (guint k = 0; k < tg->len; k++) {
        const char* p = A.pl->paths[g_array_index(tg, long, k)];
        if (g_hash_table_contains(A.pending_del, p))
            continue;
        g_ptr_array_add(j->paths, g_strdup(p));
        g_hash_table_add(A.pending_del, g_strdup(p));
    }
    g_array_free(tg, TRUE);
    j->total = j->paths->len;
    if (!j->total) {
        g_ptr_array_free(j->paths, TRUE);
        g_free(j);
        status("already queued for the Trash");
        return;
    }
    char* b0 = g_path_get_basename(j->paths->pdata[0]);
    j->desc  = j->total == 1 ? g_strdup_printf("move \"%s\" to the Trash", b0)
                             : g_strdup_printf("move %ld photos to the Trash", j->total);
    g_free(b0);
    j->ok = g_malloc0(j->total);
    update_name_label();
    gtk_widget_queue_draw(A.canvas);
    gtk_widget_queue_draw(A.grid_area);
    queue_add(j);
}

/* The sidecar of a file just moved to the Trash goes after it (any thread; nothing to do for a JPEG). */
static void trash_sidecar(const char* path) {
    if (!media_uses_sidecar(path))
        return;
    char* side = media_sidecar(path);
    if (g_file_test(side, G_FILE_TEST_EXISTS)) {
        GFile* f = g_file_new_for_path(side);
        g_file_trash(f, NULL, NULL);
        g_object_unref(f);
    }
    g_free(side);
}

/* Background: move each file of a delete job to the Trash. No UI or photo-list access here. */
static gpointer delete_thread(gpointer p) {
    Job* j = p;
    for (guint k = 0; k < j->paths->len; k++) {
        GFile*  f   = g_file_new_for_path(j->paths->pdata[k]);
        GError* err = NULL;
        g_mutex_lock(&write_lock);
        gboolean ok = g_file_trash(f, NULL, &err);
        g_mutex_unlock(&write_lock);
        if (ok) {
            j->ok[k] = 1;
            g_atomic_int_inc(&j->changed);
            trash_sidecar(j->paths->pdata[k]);
        }
        else {
            g_atomic_int_inc(&j->failed);
            if (!j->first_err)
                j->first_err = g_strdup(err->message);
            g_error_free(err);
        }
        g_object_unref(f);
        g_atomic_int_set(&j->done, (gint)k + 1);
    }
    g_atomic_int_set(&j->finished, TRUE);
    return NULL;
}

/* Main loop, after a delete job: take the trashed photos out of the list. */
static void delete_finish(Job* j) {
    GHashTable* gone_set = g_hash_table_new(g_str_hash, g_str_equal);
    for (guint k = 0; k < j->paths->len; k++) {
        g_hash_table_remove(A.pending_del, j->paths->pdata[k]);
        if (j->ok[k])
            g_hash_table_add(gone_set, j->paths->pdata[k]);
    }
    int    ok    = j->changed;
    int    bad   = j->failed;
    size_t n     = A.pl->n;
    char*  curp  = A.cur >= 0 ? A.pl->paths[A.cur] : NULL;
    long   first = -1;
    if (curp && g_hash_table_contains(gone_set, curp)) { /* its edits are moot */
        A.dirty      = FALSE;
        A.meta_dirty = FALSE;
        A.rate_dirty = FALSE;
    }
    size_t w = 0;
    for (size_t r = 0; r < n; r++) {
        char* p = A.pl->paths[r];
        if (!g_hash_table_contains(gone_set, p)) {
            A.pl->paths[w++] = p;
            continue;
        }
        if (first < 0)
            first = (long)w;
        g_mutex_lock(&A.info_lock);
        Info* in = g_hash_table_lookup(A.info, p);
        for (int t = 0; in && t < in->nt; t++)
            vocab_remove(in->tags[t]);
        g_hash_table_remove(A.info, p);
        g_mutex_unlock(&A.info_lock);
        g_ptr_array_add(A.trashed, p); /* the string stays alive */
    }
    g_hash_table_destroy(gone_set);
    if (ok) {
        A.pl->n = w;
        lay_invalidate();
        cache_clear(A.cache);
        thumbs_reset(A.thumbs);
        tagcache_clear();
        sel_clear();
        A.anchor  = -1;
        long keep = -1;
        for (size_t i = 0; curp && i < w; i++)
            if (A.pl->paths[i] == curp)
                keep = (long)i;
        A.cur = -1;
        if (w == 0) { /* nothing left: an empty black window */
            if (A.pb) {
                g_object_unref(A.pb);
                A.pb = NULL;
            }
            A.ow = A.oh = 0;
            g_ptr_array_set_size(A.tags, 0);
            A.dirty = FALSE;
            if (A.orig_tags) {
                g_ptr_array_free(A.orig_tags, TRUE);
                A.orig_tags = NULL;
            }
            if (A.undo_tags) {
                g_ptr_array_free(A.undo_tags, TRUE);
                A.undo_tags = NULL;
            }
            A.meta_updating = TRUE;
            gtk_entry_set_text(GTK_ENTRY(A.date_entry), "");
            gtk_text_buffer_set_text(A.comment_buf, "", -1);
            gtk_label_set_text(GTK_LABEL(A.lbl_taken), "");
            A.meta_updating = FALSE;
            A.meta_dirty    = FALSE;
            A.rate_dirty    = FALSE;
            A.rating        = 0;
            gtk_widget_queue_draw(A.btn_rate);
            gtk_widget_queue_draw(A.canvas);
            gtk_widget_queue_draw(A.grid_area);
            grid_adjust();
            selection_changed();
            update_name_label();
            update_info_label();
            update_trash_buttons();
            status("no photos left");
            return;
        }
        long nc = keep >= 0 ? keep : (first < (long)w ? first : (long)w - 1);
        if (A.grid_mode) {
            grid_adjust();
            nc = shown_or_first(nc);
            sel_only(nc);
            grid_ensure_visible(nc);
        }
        else {
            show_photo(nc);
        }
        selection_changed();
    }
    else {
        update_name_label();
        gtk_widget_queue_draw(A.grid_area);
        gtk_widget_queue_draw(A.canvas);
    }
    if (bad) {
        status("%d moved to the Trash, %d FAILED: %s", ok, bad, j->first_err);
        GtkWidget* m = gtk_message_dialog_new(GTK_WINDOW(A.win),
                                              GTK_DIALOG_MODAL,
                                              GTK_MESSAGE_ERROR,
                                              GTK_BUTTONS_CLOSE,
                                              "%d photo(s) could not be moved to the Trash.",
                                              bad);
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m), "%s", j->first_err);
        gtk_dialog_run(GTK_DIALOG(m));
        gtk_widget_destroy(m);
    }
    else {
        status("%d moved to the Trash", ok);
    }
    update_trash_buttons();
}

/* Restore (N): light up only when something deleted in this run can be restored. */
static void update_trash_buttons(void) {
    if (!A.btn_restore)
        return;
    char* l = g_strdup_printf("Restore (%u)", A.trashed->len);
    gtk_button_set_label(GTK_BUTTON(A.btn_restore), l);
    g_free(l);
    gtk_widget_set_sensitive(A.btn_restore, A.trashed->len > 0 && !A.read_only);
}

typedef struct {
    GPtrArray* paths; /* what to restore (strings are never freed, except fixed ones) */
    guint8*    fixed; /* this one was fixed, not deleted: the fixed version goes to the Trash first */
    guint8*    ok;
    char*      first_err;
} RestoreJob;

/* Quick look-up in the home Trash: the .trashinfo whose Path= is orig, newest copy. Returns the
 * trashed file's path (g_free) and its info file; NULL if not there (other drives, emptied...). */
static char* trash_find_home(const char* orig, char** info_out) {
    char* base      = g_path_get_basename(orig);
    char* tdir      = g_build_filename(g_get_user_data_dir(), "Trash", NULL);
    char* best      = NULL;
    char* best_info = NULL;
    char* best_date = NULL;
    for (int n = 1; n <= 40; n++) {
        char* name = n == 1 ? g_strdup(base) : g_strdup_printf("%s.%d", base, n);
        char* fn   = g_strconcat(name, ".trashinfo", NULL);
        char* info = g_build_filename(tdir, "info", fn, NULL);
        char* txt  = NULL;
        if (g_file_get_contents(info, &txt, NULL, NULL)) {
            char*  path  = NULL;
            char*  date  = NULL;
            char** lines = g_strsplit(txt, "\n", -1);
            for (char** l = lines; *l; l++) {
                if (g_str_has_prefix(*l, "Path="))
                    path = g_uri_unescape_string(*l + 5, NULL);
                else if (g_str_has_prefix(*l, "DeletionDate="))
                    date = g_strdup(*l + 13);
            }
            g_strfreev(lines);
            char* file = g_build_filename(tdir, "files", name, NULL);
            if (path && !strcmp(path, orig) && g_file_test(file, G_FILE_TEST_EXISTS) &&
                (!best || (date && strcmp(date, best_date ? best_date : "") > 0))) {
                g_free(best);
                g_free(best_info);
                g_free(best_date);
                best      = file;
                best_info = g_strdup(info);
                best_date = g_strdup(date);
                file      = NULL;
            }
            g_free(file);
            g_free(path);
            g_free(date);
            g_free(txt);
        }
        g_free(name);
        g_free(fn);
        g_free(info);
    }
    g_free(base);
    g_free(tdir);
    g_free(best_date);
    *info_out = best_info;
    return best;
}

/* Slow path (files trashed on other drives): ask GIO to list the whole Trash once. */
static GHashTable* trash_enumerate(void) {
    GHashTable* found =
        g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref); /* orig path -> trash file */
    GHashTable*      when  = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GFile*           trash = g_file_new_for_uri("trash:///");
    GFileEnumerator* en    = g_file_enumerate_children(trash,
                                                    "standard::name,trash::orig-path,trash::deletion-date",
                                                    G_FILE_QUERY_INFO_NONE,
                                                    NULL,
                                                    NULL);
    if (en) {
        GFileInfo* fi;
        while ((fi = g_file_enumerator_next_file(en, NULL, NULL))) {
            const char* op = g_file_info_get_attribute_byte_string(fi, "trash::orig-path");
            const char* dd = g_file_info_get_attribute_string(fi, "trash::deletion-date");
            if (op) {
                const char* prev = g_hash_table_lookup(when, op);
                if (!prev || (dd && strcmp(dd, prev) > 0)) {
                    g_hash_table_insert(found, g_strdup(op), g_file_get_child(trash, g_file_info_get_name(fi)));
                    g_hash_table_insert(when, g_strdup(op), g_strdup(dd ? dd : ""));
                }
            }
            g_object_unref(fi);
        }
        g_object_unref(en);
    }
    g_object_unref(trash);
    g_hash_table_destroy(when);
    return found;
}

static gboolean restore_done(gpointer p);

/* Bring back the sidecar of a file just restored, if it went to the home Trash with it (any thread). */
static void restore_sidecar(const char* path) {
    if (!media_uses_sidecar(path))
        return;
    char* side = media_sidecar(path);
    char* info = NULL;
    char* file = g_file_test(side, G_FILE_TEST_EXISTS) ? NULL : trash_find_home(side, &info);
    if (file && g_rename(file, side) == 0)
        g_unlink(info);
    g_free(file);
    g_free(info);
    g_free(side);
}

/* Background: move each file back out of the Trash. No UI or photo-list access here. */
static gpointer restore_thread(gpointer p) {
    RestoreJob* j    = p;
    GHashTable* slow = NULL;
    for (guint k = 0; k < j->paths->len; k++) {
        const char* path = j->paths->pdata[k];
        char*       info = NULL;
        char*       file = trash_find_home(path, &info);
        GError*     err  = NULL;
        gboolean    done = FALSE;
        if (j->fixed[k] && g_file_test(path, G_FILE_TEST_EXISTS)) { /* undo a fix: swap the versions */
            GFile* cur = file ? g_file_new_for_path(path) : NULL;   /* file: the original, found before this */
            if (!cur || !g_file_trash(cur, NULL, &err)) {
                if (!j->first_err)
                    j->first_err = g_strdup_printf("cannot swap the fixed version for the original: %s",
                                                   err ? err->message : "original not found in the home Trash");
                g_clear_error(&err);
                if (cur)
                    g_object_unref(cur);
                g_free(file);
                g_free(info);
                continue;
            }
            g_object_unref(cur);
        }
        if (g_file_test(path, G_FILE_TEST_EXISTS)) {
            if (!j->first_err)
                j->first_err = g_strdup("a file with that name already exists there");
            g_free(file);
            g_free(info);
            continue;
        }
        if (file) {
            if (g_rename(file, path) == 0) {
                done = TRUE;
            }
            else {
                GFile* s = g_file_new_for_path(file);
                GFile* d = g_file_new_for_path(path);
                done     = g_file_move(s, d, G_FILE_COPY_NONE, NULL, NULL, NULL, &err);
                g_object_unref(s);
                g_object_unref(d);
            }
            if (done)
                g_unlink(info);
        }
        else {
            if (!slow)
                slow = trash_enumerate();
            GFile* src = g_hash_table_lookup(slow, path);
            if (src) {
                GFile* d = g_file_new_for_path(path);
                done     = g_file_move(src, d, G_FILE_COPY_NONE, NULL, NULL, NULL, &err);
                g_object_unref(d);
            }
            else if (!j->first_err) {
                j->first_err = g_strdup("not found in the Trash (already restored or emptied?)");
            }
        }
        if (done)
            restore_sidecar(path);
        if (done)
            j->ok[k] = 1;
        else if (err) {
            if (!j->first_err)
                j->first_err = g_strdup(err->message);
            g_error_free(err);
        }
        g_free(file);
        g_free(info);
    }
    if (slow)
        g_hash_table_destroy(slow);
    g_idle_add(restore_done, j);
    return NULL;
}

/* Main loop: put the restored photos back into the list and show them. */
static gboolean restore_done(gpointer p) {
    RestoreJob* j = p;
    if (A.restore_timer) {
        g_source_remove(A.restore_timer);
        A.restore_timer = 0;
    }
    if (A.restore_dlg) {
        gtk_widget_destroy(A.restore_dlg);
        A.restore_dlg = NULL;
    }
    A.restoring      = FALSE;
    char*    curp    = A.cur >= 0 ? A.pl->paths[A.cur] : NULL;
    int      ok      = 0;
    int      bad     = 0;
    gboolean unfixed = FALSE;
    for (guint k = 0; k < j->paths->len; k++) {
        char* path = j->paths->pdata[k];
        if (!j->ok[k]) {
            bad++;
            continue;
        }
        if (j->fixed[k]) { /* still in the list: only its pixels changed back */
            g_ptr_array_remove(A.trashed, path);
            g_hash_table_remove(A.fixed, path);
            info_refresh(path);
            unfixed = TRUE;
            ok++;
            continue;
        }
        /* back in natural order */
        size_t lo = 0;
        size_t hi = A.pl->n;
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if (strverscmp(A.pl->paths[mid], path) < 0)
                lo = mid + 1;
            else
                hi = mid;
        }
        memmove(A.pl->paths + lo + 1, A.pl->paths + lo, (A.pl->n - lo) * sizeof(char*));
        A.pl->paths[lo] = path;
        A.pl->n++;
        g_ptr_array_remove(A.trashed, path);
        ok++;
    }
    if (ok) {
        lay_invalidate();
        cache_clear(A.cache);
        thumbs_reset(A.thumbs);
        tagcache_clear();
        A.cur = -1;
        for (size_t i = 0; curp && i < A.pl->n; i++)
            if (A.pl->paths[i] == curp)
                A.cur = (long)i;
        sel_clear();
        if (A.cur < 0) { /* the list was empty: go to the first photo */
            if (A.grid_mode) {
                grid_adjust();
                sel_only(shown_or_first(0));
            }
            else
                show_photo(0);
        }
        else {
            A.sel[A.cur] = 1;
            A.sel_n      = 1;
            A.anchor     = A.cur;
            if (A.grid_mode) {
                grid_adjust();
                grid_ensure_visible(A.cur);
            }
            else
                cache_trim(A.cache, A.cur, 8);
        }
        selection_changed();
    }
    if (unfixed) {
        cache_clear(A.cache);
        thumbs_reset(A.thumbs);
        if (!A.grid_mode && A.cur >= 0) {
            int bw = gtk_widget_get_allocated_width(A.canvas);
            int bh = gtk_widget_get_allocated_height(A.canvas);
            int fw = 0;
            int fh = 0;
            load_image(A.cur, bw, bh, &fw, &fh);
        }
        gtk_widget_queue_draw(A.grid_area);
    }
    if (bad)
        status("%d restored, %d FAILED: %s", ok, bad, j->first_err ? j->first_err : "unknown error");
    else
        status("%d photos restored", ok);
    for (guint k = 0; k < j->paths->len; k++)
        if (j->fixed[k] && j->ok[k])
            g_free(j->paths->pdata[k]);
    g_free(j->fixed);
    g_ptr_array_free(j->paths, TRUE);
    g_free(j->ok);
    g_free(j->first_err);
    g_free(j);
    update_trash_buttons();
    return G_SOURCE_REMOVE;
}

/* Still busy after half a second: tell the user. */
static gboolean restore_dlg_cb(gpointer d) {
    A.restore_timer = 0;
    GtkWidget* w    = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_transient_for(GTK_WINDOW(w), GTK_WINDOW(A.win));
    gtk_window_set_modal(GTK_WINDOW(w), TRUE);
    gtk_window_set_title(GTK_WINDOW(w), "qtag");
    gtk_window_set_deletable(GTK_WINDOW(w), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(w), FALSE);
    gtk_window_set_position(GTK_WINDOW(w), GTK_WIN_POS_CENTER_ON_PARENT);
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(box), 20);
    GtkWidget* sp = gtk_spinner_new();
    gtk_spinner_start(GTK_SPINNER(sp));
    gtk_box_pack_start(GTK_BOX(box), sp, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), gtk_label_new("Restoring…"), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(w), box);
    gtk_widget_show_all(w);
    A.restore_dlg = w;
    return G_SOURCE_REMOVE;
}

/* Put every photo deleted during this run back where it was. */
static void restore_photos(void) {
    if (ro_refuse())
        return;
    if (!A.trashed->len || A.restoring)
        return;
    if (A.job || !g_queue_is_empty(A.queue)) {
        status("wait for the queued operations to finish before restoring");
        return;
    }
    flush();
    RestoreJob* j = g_new0(RestoreJob, 1);
    j->paths      = g_ptr_array_new();
    for (guint k = A.trashed->len; k-- > 0;)
        g_ptr_array_add(j->paths, A.trashed->pdata[k]); /* newest first */
    j->ok    = g_malloc0(j->paths->len);
    j->fixed = g_malloc0(j->paths->len);
    for (guint k = 0; k < j->paths->len; k++)
        j->fixed[k] = g_hash_table_contains(A.fixed, j->paths->pdata[k]);
    A.restoring = TRUE;
    status("restoring %u photos…", j->paths->len);
    A.restore_timer = g_timeout_add(500, restore_dlg_cb, NULL);
    g_thread_unref(g_thread_new("restore", restore_thread, j));
}

/* Jump forward to the next photo that has no tags. */
static void next_untagged(void) {
    flush();
    GPtrArray* t = g_ptr_array_new_with_free_func(g_free);
    for (long i = A.cur + 1; i < (long)A.pl->n; i++) {
        g_ptr_array_set_size(t, 0);
        if (xmp_read_tags(A.pl->paths[i], t) == 0 && t->len == 0) {
            g_ptr_array_free(t, TRUE);
            show_photo(i);
            return;
        }
    }
    g_ptr_array_free(t, TRUE);
    status("no untagged photo after this one");
}

/* Copy the previous photo's tags onto this one. */
static void paste_previous(void) {
    if (ro_refuse())
        return;
    if (!A.prev_tags)
        return;
    for (guint i = 0; i < A.prev_tags->len; i++)
        tag_add(A.prev_tags->pdata[i]);
}

/* Keys that apply whatever has focus. */
static gboolean nav_key(guint k, GdkModifierType m) {
    switch (k) {
        case GDK_KEY_Page_Down:
            if (A.grid_mode)
                grid_move(neigh(A.cur, 1), FALSE);
            else
                show_photo(step(A.cur, 1));
            return TRUE;
        case GDK_KEY_Page_Up:
            if (A.grid_mode)
                grid_move(neigh(A.cur, -1), FALSE);
            else
                show_photo(step(A.cur, -1));
            return TRUE;
    }
    return FALSE;
}

static void     entry_tab(void);
static void     pop_move(int d);
static gboolean entry_accept(gboolean as_typed);

/* Hotkeys. */
static gboolean on_key(GtkWidget* w, GdkEventKey* e, gpointer d) {
    GtkWidget*      focus = gtk_window_get_focus(GTK_WINDOW(A.win));
    guint           k     = e->keyval;
    GdkModifierType m     = e->state & gtk_accelerator_get_default_mod_mask();

    if (A.fix_orig) { /* fix preview: Enter accepts, Esc rejects, l compares; anything else rejects first */
        if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) {
            fix_accept();
            return TRUE;
        }
        if (k == GDK_KEY_l) {
            fix_compare();
            return TRUE;
        }
        if (k == GDK_KEY_Shift_L || k == GDK_KEY_Shift_R || k == GDK_KEY_Control_L || k == GDK_KEY_Control_R ||
            k == GDK_KEY_Alt_L || k == GDK_KEY_Alt_R)
            return FALSE;
        fix_reject();
        if (k == GDK_KEY_Escape)
            return TRUE;
    }

    if (focus == A.date_entry || focus == A.comment_view) {
        if (k == GDK_KEY_Escape) {
            focus_main();
            return TRUE;
        }
        return nav_key(k, m);
    }
    if (focus == A.entry || (focus && focus == A.fentry)) {
        if (focus == A.fentry && k == GDK_KEY_BackSpace && !*gtk_entry_get_text(GTK_ENTRY(A.fentry)) && A.filt->len) {
            g_ptr_array_remove_index(A.filt, A.filt->len - 1);
            filter_changed();
            return TRUE;
        }
        if (k == GDK_KEY_Tab && !(m & GDK_SHIFT_MASK)) {
            entry_tab();
            return TRUE;
        }
        if (k == GDK_KEY_Down) {
            pop_move(1);
            return TRUE;
        }
        if (k == GDK_KEY_Up) {
            pop_move(-1);
            return TRUE;
        }
        if ((k == GDK_KEY_Return || k == GDK_KEY_KP_Enter) && (m & GDK_SHIFT_MASK)) {
            entry_accept(TRUE);
            return TRUE;
        }
        if (k ==
            GDK_KEY_Escape) { /* first Esc closes the list (Enter then adds what is typed), the next leaves the box */
            if (A.m_names) {
                pop_close();
                gtk_label_set_text(GTK_LABEL(A.pe_lbl), "");
                return TRUE;
            }
            focus_main();
            return TRUE;
        }
        return nav_key(k, m); /* Shift+Tab falls through to normal focus traversal */
    }
    if (focus && GTK_IS_BUTTON(focus)) { /* a tag button has focus: Enter / Space click it, Tab walks */
        if (k == GDK_KEY_Escape) {
            focus_main();
            return TRUE;
        }
        if (k == GDK_KEY_Return || k == GDK_KEY_KP_Enter || k == GDK_KEY_space || k == GDK_KEY_Tab ||
            k == GDK_KEY_ISO_Left_Tab)
            return FALSE;
    }
    if (!A.pl->n) { /* empty: only quit does anything */
        if (k == GDK_KEY_q || ((m & GDK_CONTROL_MASK) && k == GDK_KEY_q))
            request_quit();
        return TRUE;
    }
    if ((m & GDK_CONTROL_MASK) && (k == GDK_KEY_h || k == GDK_KEY_H)) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_hidden), !A.show_hidden);
        return TRUE;
    }
    if (A.grid_mode && grid_key(k, m))
        return TRUE;
    if (m & GDK_CONTROL_MASK) {
        if (k == GDK_KEY_q) {
            request_quit();
            return TRUE;
        }
        if (k == GDK_KEY_l) {
            if (!ro_refuse())
                gtk_widget_grab_focus(A.entry);
            return TRUE;
        }
        return FALSE;
    }
    if (nav_key(k, m))
        return TRUE;
    switch (k) {
        case GDK_KEY_Right:
        case GDK_KEY_space:
        case GDK_KEY_n:
            show_photo(step(A.cur, 1));
            return TRUE;
        case GDK_KEY_Left:
        case GDK_KEY_BackSpace:
        case GDK_KEY_b:
            show_photo(step(A.cur, -1));
            return TRUE;
        case GDK_KEY_Home:
            show_photo(step(-1, 1));
            return TRUE;
        case GDK_KEY_End:
            show_photo(step((long)A.pl->n, -1));
            return TRUE;
        case GDK_KEY_Down:
            show_photo(step(A.cur, 10));
            return TRUE;
        case GDK_KEY_Up:
            show_photo(step(A.cur, -10));
            return TRUE;
        case GDK_KEY_slash:
        case GDK_KEY_t:
        case GDK_KEY_Tab:
        case GDK_KEY_Return:
            if (!ro_refuse())
                gtk_widget_grab_focus(A.entry);
            return TRUE;
        case GDK_KEY_f:
            A.fit_mode = TRUE;
            A.z        = A.fit;
            clamp_view();
            gtk_widget_queue_draw(A.canvas);
            return TRUE;
        case GDK_KEY_z:
            zoom_center(1.0 / A.z);
            return TRUE;
        case GDK_KEY_bracketleft:
            rotate_photo(-1);
            return TRUE;
        case GDK_KEY_l:
            fix_start();
            return TRUE;
        case GDK_KEY_bracketright:
            rotate_photo(1);
            return TRUE;
        case GDK_KEY_plus:
        case GDK_KEY_equal:
        case GDK_KEY_KP_Add:
            zoom_center(1.25);
            return TRUE;
        case GDK_KEY_minus:
        case GDK_KEY_KP_Subtract:
            zoom_center(0.8);
            return TRUE;
        case GDK_KEY_g:
            set_grid_mode(!A.grid_mode);
            return TRUE;
        case GDK_KEY_e:
            show_panel(!A.panel_open);
            return TRUE;
        case GDK_KEY_Delete:
            delete_photos();
            return TRUE;
        case GDK_KEY_d:
            gtk_widget_grab_focus(A.date_entry);
            return TRUE;
        case GDK_KEY_m:
            gtk_widget_grab_focus(A.comment_view);
            return TRUE;
        case GDK_KEY_p:
            paste_previous();
            return TRUE;
        case GDK_KEY_u:
            next_untagged();
            return TRUE;
        case GDK_KEY_v:
            video_play();
            return TRUE;
        case GDK_KEY_q:
            request_quit();
            return TRUE;
        case GDK_KEY_o:
            queue_dialog();
            return TRUE;
        case GDK_KEY_h:
            rate_toggle(1);
            return TRUE;
        case GDK_KEY_y:
            rate_toggle(-1);
            return TRUE;
    }
    if (k >= GDK_KEY_0 && k <= GDK_KEY_9 && (m & GDK_MOD1_MASK)) { /* Alt+digit: suggestions */
        int i = k == GDK_KEY_0 ? 9 : k - GDK_KEY_1;
        if (i < (int)(A.sug ? A.sug->len : 0))
            tag_toggle(A.sug->pdata[i]);
        return TRUE;
    }
    if (k >= GDK_KEY_0 && k <= GDK_KEY_9) { /* digit: the recent tag on that key */
        int i = k == GDK_KEY_0 ? 9 : k - GDK_KEY_1;
        if (A.rec_kbtn[i])
            tag_toggle(g_object_get_data(G_OBJECT(A.rec_kbtn[i]), "tag"));
        else
            status("no recent tag on key %d yet", (i + 1) % 10);
        return TRUE;
    }
    return FALSE;
}

/* Start of the last comma-separated piece of the entry text (leading spaces skipped). */
static const char* entry_segment(const char* txt) {
    const char* comma = strrchr(txt, ',');
    const char* seg   = comma ? comma + 1 : txt;
    while (*seg == ' ')
        seg++;
    return seg;
}

/*
 *  -- Add Tags matching: how a typed piece is matched against known tags --
 */

/* Match levels, best first. */
enum { M_EXACT, M_LEAF, M_LEAFPRE, M_WORDPRE, M_PATHPRE, M_SUBSTR };
#define POP_ROWS 10

static const char* leaf_of(const char* s) {
    const char* sl = strrchr(s, '/');
    return sl ? sl + 1 : s;
}

/* Drop the match list and close the drop-down. */
static void pop_close(void) {
    if (A.pop)
        gtk_widget_hide(A.pop);
    if (A.m_names) {
        g_ptr_array_free(A.m_names, TRUE);
        A.m_names = NULL;
    }
    g_free(A.m_lev);
    A.m_lev = NULL;
    A.m_sel = -1;
}

/* Add the parent groups of the tags in names (People for People/Jane Doe) that are not tags themselves, at the
 * end: the filter can pick a whole group. */
static void add_parents(GPtrArray* names) {
    GHashTable* seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (guint i = 0; i < names->len; i++)
        g_hash_table_add(seen, tag_fold(names->pdata[i]));
    guint n = names->len;
    for (guint i = 0; i < n; i++) {
        const char* t = names->pdata[i];
        for (const char* sl = strchr(t, '/'); sl; sl = strchr(sl + 1, '/')) {
            char* par = g_strndup(t, sl - t);
            char* f   = tag_fold(par);
            if (g_hash_table_contains(seen, f)) {
                g_free(par);
                g_free(f);
                continue;
            }
            g_hash_table_add(seen, f);
            g_ptr_array_add(names, par);
        }
    }
    g_hash_table_destroy(seen);
}

/* Known tags matching seg, best level first; within a level, most used first (so the order is repeatable).
 * *lev gets each one's level (g_free); dups collects other-path tags sharing the typed leaf. */
static GPtrArray* match_tags(const char* seg, int** lev, GString* dups) {
    char*      fseg       = tag_fold(seg);
    char*      fleaf      = g_strdup(leaf_of(fseg));
    size_t     fl         = strlen(fseg);
    gboolean   has_slash  = strchr(fseg, '/') != NULL;
    gboolean   exact_seen = FALSE;
    GPtrArray* names      = vocab_sorted(-1);
    if (A.pe && A.pe == A.fentry)
        add_parents(names);
    int* lv = g_new(int, names->len + 1);
    for (guint i = 0; i < names->len; i++) {
        char*       fn   = tag_fold(names->pdata[i]);
        const char* leaf = leaf_of(fn);
        int         l    = -1;
        if (!strcmp(fn, fseg)) {
            l          = M_EXACT;
            exact_seen = TRUE;
        }
        else if (!strcmp(leaf, fseg))
            l = M_LEAF;
        else if (g_str_has_prefix(leaf, fseg))
            l = M_LEAFPRE;
        else {
            gunichar prev = g_utf8_get_char(leaf);
            for (const char* q = g_utf8_next_char(leaf); *q; q = g_utf8_next_char(q)) {
                if (!g_unichar_isalnum(prev) && g_str_has_prefix(q, fseg)) {
                    l = M_WORDPRE;
                    break;
                }
                prev = g_utf8_get_char(q);
            }
            if (l < 0 && g_str_has_prefix(fn, fseg) && strlen(fn) > fl)
                l = M_PATHPRE;
            if (l < 0 && strstr(fn, fseg))
                l = M_SUBSTR;
        }
        if (has_slash && dups && strcmp(fn, fseg) && !strcmp(leaf, fleaf)) {
            if (dups->len)
                g_string_append(dups, ", ");
            g_string_append(dups, names->pdata[i]);
        }
        lv[i] = l;
        g_free(fn);
    }
    if (exact_seen && dups)
        g_string_truncate(dups, 0);
    GPtrArray* out = g_ptr_array_new_with_free_func(g_free);
    int*       ol  = g_new(int, names->len + 1);
    int        n   = 0;
    for (int L = M_EXACT; L <= M_SUBSTR; L++)
        for (guint i = 0; i < names->len; i++)
            if (lv[i] == L) {
                g_ptr_array_add(out, g_strdup(names->pdata[i]));
                ol[n++] = L;
            }
    g_ptr_array_free(names, TRUE);
    g_free(lv);
    g_free(fseg);
    g_free(fleaf);
    *lev = ol;
    return out;
}

/* Highlight row sel (-1 none) in the drop-down. */
static void pop_select(int sel) {
    A.m_sel = sel;
    if (sel < 0) {
        gtk_list_box_unselect_all(GTK_LIST_BOX(A.pop_list));
        return;
    }
    GtkListBoxRow* r = gtk_list_box_get_row_at_index(GTK_LIST_BOX(A.pop_list), sel);
    if (r)
        gtk_list_box_select_row(GTK_LIST_BOX(A.pop_list), r);
}

/* Match the typed piece (the text after the last comma) and refresh the drop-down and the hint line. */
static void update_matches(const char* txt) {
    pop_close();
    const char* seg = entry_segment(txt);
    if (!*seg) {
        gtk_label_set_text(GTK_LABEL(A.pe_lbl), "");
        return;
    }
    GString* dups     = g_string_new(NULL);
    A.m_names         = match_tags(seg, &A.m_lev, dups);
    const char* whole = tag_same(seg, "Hide") ? "Hide" : tag_same(seg, "Hidden") ? "Hidden" : NULL;
    if (whole && A.m_names->len && !tag_same(A.m_names->pdata[0], whole)) {
        /* a tag of its own even while only Hide/... is in use: Enter must not turn it into one of those */
        int* lev = g_new(int, A.m_names->len + 1);
        lev[0]   = M_EXACT - 1;
        for (guint i = 0; i < A.m_names->len; i++)
            lev[i + 1] = A.m_lev[i];
        g_free(A.m_lev);
        A.m_lev = lev;
        g_ptr_array_insert(A.m_names, 0, g_strdup(whole));
    }
    guint n = A.m_names->len;
    char* hint;
    if (!n) {
        hint = dups->len ? g_strdup_printf("new tag  ·  same name already under: %s", dups->str) : g_strdup("new tag");
        g_ptr_array_free(A.m_names, TRUE);
        A.m_names = NULL;
        g_free(A.m_lev);
        A.m_lev = NULL;
        gtk_label_set_text(GTK_LABEL(A.pe_lbl), hint);
        g_free(hint);
        g_string_free(dups, TRUE);
        return;
    }
    guint nbest = 0;
    while (nbest < n && A.m_lev[nbest] == A.m_lev[0])
        nbest++;
    clear_children(A.pop_list);
    guint shown = n < POP_ROWS ? n : POP_ROWS;
    for (guint i = 0; i < shown; i++) {
        const char* nm  = A.m_names->pdata[i];
        const char* lf  = leaf_of(nm);
        char*       dir = g_markup_escape_text(nm, lf - nm);
        char*       lfe = g_markup_escape_text(lf, -1);
        char*       mk  = g_strdup_printf("%s<b>%s</b>", dir, lfe);
        GtkWidget*  l   = gtk_label_new(NULL);
        gtk_label_set_markup(GTK_LABEL(l), mk);
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_widget_set_margin_start(l, 4);
        gtk_widget_set_margin_end(l, 4);
        GtkWidget* row = gtk_list_box_row_new();
        gtk_widget_set_can_focus(row, FALSE);
        gtk_container_add(GTK_CONTAINER(row), l);
        gtk_list_box_insert(GTK_LIST_BOX(A.pop_list), row, -1);
        g_free(dir);
        g_free(lfe);
        g_free(mk);
    }
    int ew = gtk_widget_get_allocated_width(A.pe);
    gtk_widget_set_size_request(A.pop_list, ew > 40 ? ew - 20 : -1, -1);
    gtk_widget_show_all(A.pop_list);
    gtk_widget_show(A.pop);
    pop_select(nbest == 1 ? 0 : -1);
    if (nbest == 1)
        hint = g_strdup("Enter adds the highlighted tag  ·  Tab shows its full path  ·  Shift+Enter adds as typed");
    else
        hint = g_strdup_printf("%u matches: pick one with ↓ or a click  ·  Shift+Enter adds as typed", n);
    if (n > shown) {
        char* h2 = g_strdup_printf("%s  (%u more not shown)", hint, n - shown);
        g_free(hint);
        hint = h2;
    }
    if (dups->len) {
        char* h2 = g_strdup_printf(
            "%s\n"
            "\"%s\" also exists under: %s",
            hint,
            leaf_of(seg),
            dups->str);
        g_free(hint);
        hint = h2;
    }
    gtk_label_set_text(GTK_LABEL(A.pe_lbl), hint);
    g_free(hint);
    g_string_free(dups, TRUE);
}

/* Up / Down in the entry: move the highlight (opening the list if it was closed). */
static void pop_move(int d) {
    if (!A.m_names)
        update_matches(gtk_entry_get_text(GTK_ENTRY(A.pe)));
    if (!A.m_names)
        return;
    int shown = (int)(A.m_names->len < POP_ROWS ? A.m_names->len : POP_ROWS);
    int ns    = A.m_sel + d;
    if (ns < -1)
        ns = -1;
    if (ns >= shown)
        ns = shown - 1;
    pop_select(ns);
}

/* What the inline fill should add: the part every path-prefix match has in common, but only when
 * path-prefix matching is the best there is; g_free it. NULL for nothing to add. */
static char* common_fill(const char* seg) {
    if (!A.m_names || !A.m_names->len || A.m_lev[0] != M_PATHPRE)
        return NULL;
    guint n = 0;
    while (n < A.m_names->len && A.m_lev[n] == M_PATHPRE)
        n++;
    const char* first = A.m_names->pdata[0];
    char*       f0    = tag_fold(first);
    glong       cl    = g_utf8_strlen(first, -1);
    glong       c0    = g_utf8_strlen(f0, -1);
    if (c0 < cl)
        cl = c0;
    for (guint i = 1; i < n; i++) {
        char*       fk = tag_fold(A.m_names->pdata[i]);
        const char* a  = f0;
        const char* b  = fk;
        glong       k  = 0;
        while (*a && *b && g_utf8_get_char(a) == g_utf8_get_char(b)) {
            a = g_utf8_next_char(a);
            b = g_utf8_next_char(b);
            k++;
        }
        if (k < cl)
            cl = k;
        g_free(fk);
    }
    g_free(f0);
    if (cl <= g_utf8_strlen(seg, -1))
        return NULL;
    return g_utf8_substring(first, 0, cl);
}

/* After the keystroke has settled (cursor at the end): fill in the rest with the suffix selected. */
static gboolean complete_idle(gpointer d) {
    A.complete_pending = FALSE;
    GtkEditable* e     = GTK_EDITABLE(A.pe);
    const char*  txt   = gtk_entry_get_text(GTK_ENTRY(e));
    int          len   = (int)g_utf8_strlen(txt, -1);
    gint         s0;
    gint         s1;
    if (gtk_editable_get_selection_bounds(e, &s0, &s1) || gtk_editable_get_position(e) != len)
        return G_SOURCE_REMOVE;
    const char* seg = entry_segment(txt);
    if (!*seg)
        return G_SOURCE_REMOVE;
    char* hit = common_fill(seg);
    if (hit) {
        char* head      = g_strndup(txt, seg - txt);
        glong typed_end = g_utf8_strlen(head, -1) + g_utf8_strlen(seg, -1);
        char* full      = g_strconcat(head, hit, NULL);
        A.entry_guard   = TRUE;
        gtk_entry_set_text(GTK_ENTRY(e), full);
        gtk_editable_select_region(e, typed_end, -1);
        A.entry_guard    = FALSE;
        A.entry_prev_len = (int)g_utf8_strlen(full, -1);
        g_free(full);
        g_free(head);
        g_free(hit);
    }
    return G_SOURCE_REMOVE;
}

/* Add what is in the box. The highlighted match replaces the typed piece; with several matches and none
 * highlighted nothing is added (the hint says so); as_typed skips matching. FALSE if nothing was added. */
static gboolean entry_accept(gboolean as_typed) {
    GtkEditable* e   = GTK_EDITABLE(A.pe);
    const char*  txt = gtk_entry_get_text(GTK_ENTRY(e));
    if (!*txt)
        return TRUE;
    gint  s0;
    gint  s1;
    char* base  = gtk_editable_get_selection_bounds(e, &s0, &s1)
                      ? g_strndup(txt, g_utf8_offset_to_pointer(txt, s0) - txt) /* drop the unaccepted inline fill */
                      : g_strdup(txt);
    char* final = NULL;
    if (!as_typed && A.m_names && A.m_names->len && A.m_sel < 0 && A.pe == A.entry && !strchr(base, ',')) {
        char*    b2  = g_strstrip(g_strdup(base)); /* a group typed in full, nothing picked: treat as typed */
        char*    s2  = policy_synonym(A.policy, b2, NULL);
        gboolean isg = policy_bare_group(A.policy, s2) != NULL;
        g_free(s2);
        if (isg)
            final = b2;
        else
            g_free(b2);
    }
    if (!final && !as_typed && A.m_names && A.m_names->len) {
        if (A.m_sel < 0) {
            gtk_label_set_text(GTK_LABEL(A.pe_lbl),
                               "several tags match: pick one with ↓ or a click, or Shift+Enter to add as typed");
            g_free(base);
            return FALSE;
        }
        char* head = g_strndup(base, entry_segment(base) - base);
        final      = g_strconcat(head, A.m_names->pdata[A.m_sel], NULL);
        g_free(head);
    }
    if (!final)
        final = g_strdup(base);
    char*       fsyn = policy_synonym(A.policy, g_strstrip(final), NULL);
    const char* grp  = A.pe == A.entry && !strchr(final, ',') ? policy_bare_group(A.policy, fsyn) : NULL;
    g_free(fsyn);
    if (grp) { /* a group on its own: leave "Group/" in the box to type the rest */
        char* more    = g_strconcat(grp, "/", NULL);
        A.entry_guard = TRUE;
        gtk_entry_set_text(GTK_ENTRY(e), more);
        gtk_editable_set_position(e, -1);
        A.entry_guard    = FALSE;
        A.entry_prev_len = (int)g_utf8_strlen(more, -1);
        update_matches(more);
        gtk_label_set_text(GTK_LABEL(A.pe_lbl), "that is a group (tagging policy): type or pick the tag under it");
        g_free(more);
        g_free(final);
        g_free(base);
        return FALSE;
    }
    A.entry_guard = TRUE;
    gtk_entry_set_text(GTK_ENTRY(e), "");
    A.entry_guard    = FALSE;
    A.entry_prev_len = 0;
    pop_close();
    gtk_label_set_text(GTK_LABEL(A.pe_lbl), "");
    if (A.pe == A.fentry)
        filter_add_list(final);
    else
        tags_add_list(final);
    g_free(final);
    g_free(base);
    return TRUE;
}

/* Tab in the entry: accept an inline fill one hierarchy part at a time; else expand the highlighted match to its
 * full path; else add the tag and move focus on. */
static void entry_tab(void) {
    GtkEditable* e   = GTK_EDITABLE(A.pe);
    const char*  txt = gtk_entry_get_text(GTK_ENTRY(e));
    gint         s0;
    gint         s1;
    if (!gtk_editable_get_selection_bounds(e, &s0, &s1)) {
        if (A.m_names && A.m_sel >= 0) {
            const char* cand = A.m_names->pdata[A.m_sel];
            const char* seg  = entry_segment(txt);
            if (!tag_same(seg, cand)) { /* show the full path in the box first */
                char* head    = g_strndup(txt, seg - txt);
                char* full    = g_strconcat(head, cand, NULL);
                A.entry_guard = TRUE;
                gtk_entry_set_text(GTK_ENTRY(e), full);
                gtk_editable_set_position(e, -1);
                A.entry_guard    = FALSE;
                A.entry_prev_len = (int)g_utf8_strlen(full, -1);
                update_matches(full);
                g_free(head);
                g_free(full);
                return;
            }
        }
        if (*txt && !entry_accept(FALSE))
            return;
        if (A.pe == A.fentry)
            focus_main();
        else
            gtk_widget_child_focus(A.win, GTK_DIR_TAB_FORWARD);
        return;
    }
    glong       off   = s0;
    const char* sel   = g_utf8_offset_to_pointer(txt, s0);
    const char* slash = strchr(sel, '/');
    glong       stop  = slash ? off + g_utf8_strlen(sel, slash - sel + 1) : g_utf8_strlen(txt, -1);
    char*       kept  = g_strndup(txt, g_utf8_offset_to_pointer(txt, stop) - txt);
    A.entry_guard     = TRUE;
    gtk_entry_set_text(GTK_ENTRY(e), kept);
    gtk_editable_set_position(e, -1);
    A.entry_guard    = FALSE;
    A.entry_prev_len = (int)g_utf8_strlen(kept, -1);
    update_matches(kept);
    g_free(kept);
    if (slash && !A.complete_pending) {
        A.complete_pending = TRUE;
        g_idle_add(complete_idle, NULL);
    }
}

/* An entry with the tag drop-down got focus: the drop-down now serves it. */
static gboolean on_entry_focus_in(GtkWidget* w, GdkEvent* ev, gpointer d) {
    if (A.pe != w) {
        pop_close();
        A.pe     = w;
        A.pe_lbl = d;
        gtk_popover_set_relative_to(GTK_POPOVER(A.pop), w);
    }
    A.entry_prev_len = (int)g_utf8_strlen(gtk_entry_get_text(GTK_ENTRY(w)), -1);
    return FALSE;
}

/* Typing: match the piece being typed; when text was added, schedule the inline fill. */
static void on_entry_changed(GtkEditable* e, gpointer d) {
    if (A.entry_guard || GTK_WIDGET(e) != A.pe)
        return;
    const char* txt  = gtk_entry_get_text(GTK_ENTRY(e));
    int         len  = (int)g_utf8_strlen(txt, -1);
    gboolean    grew = len > A.entry_prev_len;
    A.entry_prev_len = len;
    update_matches(txt);
    if (grew && A.m_names && !A.complete_pending) {
        A.complete_pending = TRUE;
        g_idle_add(complete_idle, NULL);
    }
}

/* Enter in the entry box. */
static void on_entry_activate(GtkEntry* e, gpointer d) {
    entry_accept(FALSE);
}

/* Leaving the box closes the drop-down. */
static gboolean on_entry_focus_out(GtkWidget* w, GdkEvent* ev, gpointer d) {
    pop_close();
    return FALSE;
}

/* A click on a drop-down row adds that tag. */
static void on_pop_row(GtkListBox* l, GtkListBoxRow* row, gpointer d) {
    if (!A.m_names)
        return;
    A.m_sel = gtk_list_box_row_get_index(row);
    entry_accept(FALSE);
    gtk_widget_grab_focus(A.pe);
}

/* Prev / Next buttons. */
static void on_prev(GtkButton* b, gpointer d) {
    if (A.grid_mode)
        grid_move(neigh(A.cur, -1), FALSE);
    else
        show_photo(step(A.cur, -1));
}
static void on_next(GtkButton* b, gpointer d) {
    if (A.grid_mode)
        grid_move(neigh(A.cur, 1), FALSE);
    else
        show_photo(step(A.cur, 1));
}

/* A row for the index file (a copy). */
static IndexRow* row_of(const char* rel, const Info* in) {
    IndexRow* r = g_new0(IndexRow, 1);
    r->path     = g_strdup(rel);
    r->size     = in->size;
    r->stamp    = g_strdup(in->stamp);
    r->date     = g_strdup(in->date);
    r->rating   = in->rating;
    r->type     = g_strdup(in->type ? in->type : "");
    r->tags     = g_strdupv(in->tags);
    return r;
}

/* Copy of a loaded row. */
static IndexRow* row_copy(const IndexRow* s) {
    IndexRow* r = g_new0(IndexRow, 1);
    r->path     = g_strdup(s->path);
    r->size     = s->size;
    r->stamp    = g_strdup(s->stamp);
    r->date     = g_strdup(s->date);
    r->rating   = s->rating;
    r->type     = g_strdup(s->type ? s->type : "");
    r->tags     = g_strdupv(s->tags);
    return r;
}

/* Index rows in natural path order. */
static int row_order(gconstpointer a, gconstpointer b) {
    return strverscmp((*(IndexRow* const*)a)->path, (*(IndexRow* const*)b)->path);
}

/* Write the index file: every photo we know (lines not re-checked yet are kept as loaded). A session over part of
 * the library (some files or folders, or --no-recurse) keeps the lines of the rest whose files still exist, so the
 * next full run does not have to read them. Main thread only. */
static void save_cache_ui(void) {
    if (!A.cache_path || A.read_only)
        return;
    GPtrArray*  rows = g_ptr_array_new_with_free_func(index_row_free);
    GHashTable* seen = g_hash_table_new(g_str_hash, g_str_equal);
    g_mutex_lock(&A.info_lock);
    for (size_t i = 0; i < A.pl->n; i++) {
        const char* rel = relpath(A.pl->paths[i]);
        Info*       in  = g_hash_table_lookup(A.info, A.pl->paths[i]);
        IndexRow*   lr  = A.irows ? g_hash_table_lookup(A.irows, rel) : NULL;
        if (in && in->size >= 0)
            g_ptr_array_add(rows, row_of(rel, in));
        else if (lr)
            g_ptr_array_add(rows, row_copy(lr));
        g_hash_table_add(seen, (gpointer)rel);
    }
    g_mutex_unlock(&A.info_lock);
    if (!A.whole && A.irows) {
        GHashTableIter it;
        gpointer       k;
        gpointer       v;
        g_hash_table_iter_init(&it, A.irows);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            if (g_hash_table_contains(seen, k))
                continue;
            char* full = g_build_filename(A.root, k, NULL);
            if (g_file_test(full, G_FILE_TEST_EXISTS))
                g_ptr_array_add(rows, row_copy(v));
            g_free(full);
        }
        g_ptr_array_sort(rows, row_order);
    }
    char err[160] = "";
    if (index_save(A.cache_path, rows, err, sizeof err) != 0)
        status("index file %s: %s", A.cache_path, err);
    g_hash_table_destroy(seen);
    g_ptr_array_free(rows, TRUE);
}

/* Background thread: read every photo's tags and date (vocabulary, filter, date grouping); lowest priority. */
static gpointer scan_thread(gpointer d) {
    lowprio_thread(1);
    GPtrArray* t        = g_ptr_array_new_with_free_func(g_free);
    gboolean   complete = TRUE;
    for (size_t i = 0; i < A.pl->n; i++) {
        if (g_atomic_int_get(&A.scan_cancel)) {
            complete = FALSE;
            break;
        }
        g_ptr_array_set_size(t, 0);
        const char* path = A.pl->paths[i];
        Info*       in   = info_from_index(path, t);
        if (!in) {
            in = info_read(path, t);
            g_atomic_int_inc(&A.scan_read);
        }
        g_mutex_lock(&A.info_lock);
        gboolean newer  = g_hash_table_contains(A.info, path);         /* saved meanwhile: that entry is fresher */
        gboolean change = !newer && hidden_locked(path) != in->hidden; /* not what the index file said */
        if (!newer)
            g_hash_table_replace(A.info, g_strdup(path), in);
        g_mutex_unlock(&A.info_lock);
        if (newer)
            info_free(in);
        if (change)
            hidden_changed();
        for (guint j = 0; j < t->len; j++)
            vocab_add(t->pdata[j]);
        g_atomic_int_set(&A.scan_pos, (gint)i + 1);
    }
    g_ptr_array_free(t, TRUE);
    if (complete) {
        vocab_prune_zero();
        g_atomic_int_set(&A.scan_done, TRUE); /* the main loop saves the index file */
    }
    return NULL;
}

/*
 *  -- File names and folders kept in step with dates ([naming]) --
 */

/* Background: move each photo of a move job (and its sidecar) to its new name. No UI or photo-list access. */
static gpointer move_thread(gpointer p) {
    Job* j = p;
    lowprio_thread(0);
    for (long k = 0; k < j->total; k++) {
        if (g_atomic_int_get(&j->cancel))
            break;
        char        err[200] = "";
        const char* to       = j->targets->pdata[k];
        g_mutex_lock(&write_lock);
        char* from = g_strdup(moved_to(j->paths->pdata[k])); /* an earlier move may have taken it already */
        int   rc   = j->conv && j->conv[k]
                         ? pathfix_convert(A.root,
                                       from,
                                       to,
                                       naming_quality_for(A.naming, strrchr(from, '.') ? strrchr(from, '.') + 1 : ""),
                                       err,
                                       sizeof err)
                         : pathfix_move(A.root, from, to, err, sizeof err);
        if (rc == 0) {
            g_hash_table_remove(moved, to); /* a real file again */
            g_hash_table_replace(moved, g_strdup(from), g_strdup(to));
        }
        g_mutex_unlock(&write_lock);
        if (rc == 0) {
            j->ok[k]    = 1;
            j->infos[k] = info_read(to, NULL);
            g_atomic_int_inc(&j->changed);
        }
        else {
            g_atomic_int_inc(&j->failed);
            if (!j->first_err) {
                char* b      = g_path_get_basename(from);
                j->first_err = g_strdup_printf("%s: %s", b, err);
                g_free(b);
            }
        }
        g_free(from);
        g_atomic_int_set(&j->done, (gint)k + 1);
    }
    g_atomic_int_set(&j->finished, TRUE);
    return NULL;
}

/* Replace the strings of a that map has new names for. */
static void remap_paths(GPtrArray* a, GHashTable* map) {
    for (guint i = 0; a && i < a->len; i++) {
        const char* n = g_hash_table_lookup(map, a->pdata[i]);
        if (n) {
            g_free(a->pdata[i]);
            a->pdata[i] = g_strdup(n);
        }
    }
}

/* Re-key a path set (keys owned, g_free) through map. */
static void remap_set(GHashTable* set, GHashTable* map) {
    GHashTableIter it;
    gpointer       k;
    GPtrArray*     add = g_ptr_array_new_with_free_func(g_free);
    g_hash_table_iter_init(&it, map);
    while (g_hash_table_iter_next(&it, &k, NULL))
        if (g_hash_table_remove(set, k))
            g_ptr_array_add(add, g_strdup(g_hash_table_lookup(map, k)));
    for (guint i = 0; i < add->len; i++)
        g_hash_table_add(set, g_strdup(add->pdata[i]));
    g_ptr_array_free(add, TRUE);
}

static int path_cmp(const void* a, const void* b) {
    return strverscmp(*(char* const*)a, *(char* const*)b);
}

/* Main loop, after a move job: the moved photos take their new names and places in the list. */
static void move_finish(Job* j) {
    GHashTable* map = g_hash_table_new(g_str_hash, g_str_equal); /* old -> new (strings of j) */
    g_mutex_lock(&A.info_lock);
    for (long k = 0; k < j->total; k++) {
        if (!j->ok[k])
            continue;
        g_hash_table_insert(map, j->paths->pdata[k], j->targets->pdata[k]);
        g_hash_table_remove(A.info, j->paths->pdata[k]);
        g_hash_table_replace(A.info, g_strdup(j->targets->pdata[k]), j->infos[k]);
        j->infos[k] = NULL;
    }
    g_mutex_unlock(&A.info_lock);
    char* curp   = A.cur >= 0 ? A.pl->paths[A.cur] : NULL;
    char* newcur = curp;
    int   hit    = 0;
    for (size_t i = 0; i < A.pl->n; i++) {
        const char* n = g_hash_table_lookup(map, A.pl->paths[i]);
        if (!n)
            continue;
        char* np = g_strdup(n);
        if (A.pl->paths[i] == curp)
            newcur = np;
        g_free(A.pl->paths[i]);
        A.pl->paths[i] = np;
        hit++;
    }
    if (hit) {
        qsort(A.pl->paths, A.pl->n, sizeof(char*), path_cmp);
        GHashTable* pd = A.pending_del;
        remap_set(pd, map);
        remap_set(A.fixed, map);
        for (GList* l = A.queue->head; l; l = l->next)
            remap_paths(((Job*)l->data)->paths, map);
        A.cur = -1;
        for (size_t i = 0; newcur && i < A.pl->n; i++)
            if (A.pl->paths[i] == newcur)
                A.cur = (long)i;
        if (A.cur >= 0 && newcur != curp)
            info_refresh(newcur); /* anything saved to it while it moved */
        lay_invalidate();
        cache_clear(A.cache);
        thumbs_reset(A.thumbs);
        tagcache_clear();
        sel_clear();
        if (A.cur >= 0) {
            A.sel[A.cur] = 1;
            A.sel_n      = 1;
            A.anchor     = A.cur;
        }
        if (A.grid_mode) {
            grid_adjust();
            if (A.cur >= 0)
                grid_ensure_visible(A.cur);
        }
        selection_changed();
        update_name_label();
        update_info_label();
        gtk_widget_queue_draw(A.grid_area);
        gtk_widget_queue_draw(A.canvas);
    }
    g_hash_table_destroy(map);
    if (j->failed) {
        status("%d renamed or moved, %d FAILED: %s", j->changed, j->failed, j->first_err);
        GtkWidget* m = gtk_message_dialog_new(GTK_WINDOW(A.win),
                                              GTK_DIALOG_MODAL,
                                              GTK_MESSAGE_WARNING,
                                              GTK_BUTTONS_CLOSE,
                                              "%d photo(s) could not be renamed or moved.",
                                              j->failed);
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m), "%s", j->first_err);
        gtk_dialog_run(GTK_DIALOG(m));
        gtk_widget_destroy(m);
    }
    else if (j->total == 1 && j->changed == 1) {
        status("now %s", relpath(j->targets->pdata[0]));
    }
    else
        status("%d photos renamed or moved", j->changed);
}

/* Queue moving photos (absolute paths; the arrays are taken). conv (may be NULL; taken): 1 where the photo is
 * converted to JPEG rather than moved. */
static void queue_move(GPtrArray* from, GPtrArray* to, guint8* conv) {
    Job* j     = g_new0(Job, 1);
    j->kind    = JOB_MOVE;
    j->paths   = from;
    j->targets = to;
    j->conv    = conv;
    j->total   = from->len;
    j->ok      = g_malloc0(j->total + 1);
    j->infos   = g_new0(gpointer, j->total + 1);
    if (j->total == 1)
        j->desc = g_strdup_printf("rename \"%s\" to \"%s\"", relpath(from->pdata[0]), relpath(to->pdata[0]));
    else
        j->desc = g_strdup_printf("rename or move %ld photos to match their dates", j->total);
    queue_add(j);
}

/*
 *  -- Photos dropped on the window: copied (Shift: moved) into the library, filed by the [naming] pattern --
 */

/* Background: copy or move each dropped photo (and its sidecar) to its place. */
/* Import thread, --move: a source not brought in itself goes to the Trash; when it cannot, say so once. */
static void job_trash(Job* j, const char* src, const char* kept) {
    char err[200] = "";
    if (import_trash(src, kept, err, sizeof err) < 0) {
        g_atomic_int_inc(&j->nkept);
        if (!j->first_err) {
            char* b      = g_path_get_basename(src);
            j->first_err = g_strdup_printf("%s was left where it is: %s", b, err);
            g_free(b);
        }
    }
}

static gpointer import_thread(gpointer p) {
    Job* j = p;
    lowprio_thread(0);
    for (long k = 0; k < j->total; k++) {
        if (g_atomic_int_get(&j->cancel))
            break;
        char        err[200] = "";
        const char* src      = j->paths->pdata[k];
        gboolean    conv     = j->conv && j->conv[k]; /* HEIC, AVIF ...: brought in as a JPEG */
        char*       tdir     = NULL;
        char*       work     = NULL; /* what is brought in: src, or its JPEG */
        gboolean    failed   = FALSE;
        if (conv) {
            work   = import_convert(A.naming, A.root, src, &tdir, err, sizeof err);
            failed = !work;
        }
        else
            work = g_strdup(src);
        if (!failed) {
            char* into = j->dd ? dedupe_find(j->dd, work, NULL) : NULL;
            if (into && j->merge) { /* the picture is already in the library: its tags and the rest go into that one */
                g_mutex_lock(&write_lock);
                int mr = dedupe_merge(j->dd, work, into, 0, NULL, err, sizeof err);
                if (mr >= 0 && j->move)
                    job_trash(j, src, into);
                if (mr >= 0) {
                    g_atomic_int_inc(&j->nmerged);
                    g_ptr_array_add(j->merged, g_strdup(into));
                }
                g_mutex_unlock(&write_lock);
                failed = mr < 0;
            }
            else if (into) { /* a converted photo whose picture is there already */
                if (j->move)
                    job_trash(j, src, into);
                g_atomic_int_inc(&j->nthere);
            }
            else {
                const char* to  = j->targets->pdata[k];
                char*       cto = NULL;
                int         dup = 0;
                if (conv) { /* its name comes from the JPEG, which is not made until now */
                    cto = import_target(A.naming, A.root, work, NULL, &dup);
                    to  = cto;
                    if (!dup) { /* the same picture where it would go: there already */
                        char* dir = g_path_get_dirname(to);
                        char* hit = dedupe_same_in(dir, work);
                        dup       = hit != NULL;
                        g_free(hit);
                        g_free(dir);
                    }
                }
                if (dup) {
                    if (j->move)
                        job_trash(j, src, to);
                    g_atomic_int_inc(&j->nthere);
                }
                else {
                    g_mutex_lock(&write_lock);
                    int rc = import_file(work, to, conv ? 1 : j->move, err, sizeof err);
                    if (rc == 0 && conv && j->move)
                        job_trash(j, src, to);
                    g_mutex_unlock(&write_lock);
                    if (rc == 0 && j->dd)
                        dedupe_add(j->dd, to);
                    if (rc == 0) {
                        if (cto) {
                            g_free(j->targets->pdata[k]);
                            j->targets->pdata[k] = cto;
                            cto                  = NULL;
                            to                   = j->targets->pdata[k];
                        }
                        j->ok[k]    = 1;
                        j->infos[k] = info_read(to, NULL);
                        g_atomic_int_inc(&j->changed);
                    }
                    else
                        failed = TRUE;
                }
                g_free(cto);
            }
            g_free(into);
        }
        if (failed) {
            g_atomic_int_inc(&j->failed);
            if (!j->first_err) {
                char* b      = g_path_get_basename(src);
                j->first_err = g_strdup_printf("%s: %s", b, err);
                g_free(b);
            }
        }
        g_free(work);
        import_tmp_clear(tdir);
        g_atomic_int_set(&j->done, (gint)k + 1);
    }
    g_atomic_int_set(&j->finished, TRUE);
    return NULL;
}

/* Main loop, after an import: the new photos join the list and are the selection. */
static void import_finish(Job* j) {
    flush(); /* edits to the photo shown go out while the list is as they expect it */
    GPtrArray* added = g_ptr_array_new_with_free_func(g_free);
    g_mutex_lock(&A.info_lock);
    for (long k = 0; k < j->total; k++) {
        if (!j->ok[k])
            continue;
        g_hash_table_replace(A.info, g_strdup(j->targets->pdata[k]), j->infos[k]);
        for (int t = 0; j->infos[k] && t < ((Info*)j->infos[k])->nt; t++)
            vocab_add(((Info*)j->infos[k])->tags[t]);
        j->infos[k] = NULL;
        g_ptr_array_add(added, g_strdup(j->targets->pdata[k]));
    }
    g_mutex_unlock(&A.info_lock);
    if (added->len) {
        for (guint i = 0; i < added->len; i++)
            photolist_add(A.pl, added->pdata[i]);
        photolist_sort(A.pl);
        g_free(A.sel);
        A.sel      = g_malloc0(A.pl->n + 1);
        A.sel_n    = 0;
        A.cur      = -1;
        long first = -1;
        for (guint i = 0; i < added->len; i++) {
            long x = photolist_find(A.pl, added->pdata[i]);
            if (x < 0)
                continue;
            A.sel[x] = 1;
            A.sel_n++;
            if (first < 0 || x < first)
                first = x;
        }
        lay_invalidate();
        cache_clear(A.cache);
        thumbs_reset(A.thumbs);
        tagcache_clear();
        A.anchor = first;
        if (A.grid_mode)
            grid_adjust();
        if (first >= 0) {
            if (A.grid_mode) {
                focus_photo(first);
                grid_ensure_visible(first);
            }
            else
                show_photo(first); /* the single view moves to the first of the new photos */
        }
        selection_changed();
        update_name_label();
        update_info_label();
        gtk_widget_queue_draw(A.grid_area);
        gtk_widget_queue_draw(A.canvas);
    }
    g_ptr_array_free(added, TRUE);
    if (j->nmerged) { /* photos already in the library that got a copy's tags: show them as they are now */
        gboolean cur_hit = FALSE;
        for (guint i = 0; j->merged && i < j->merged->len; i++) {
            info_refresh(j->merged->pdata[i]);
            if (A.cur >= 0 && !strcmp(j->merged->pdata[i], A.pl->paths[A.cur]))
                cur_hit = TRUE;
        }
        tagcache_clear();
        if (cur_hit && !A.dirty && !A.meta_dirty) {
            load_photo_data(A.cur);
            load_meta(A.cur);
            refresh_tag_ui();
        }
        gtk_widget_queue_draw(A.grid_area);
    }
    if (j->failed) {
        toast_error("%d photo(s) could not be brought in (%d %s): %s",
                    j->failed,
                    j->changed,
                    j->move ? "moved in" : "copied in",
                    j->first_err);
    }
    else if (j->nkept)
        toast_error("%d photo(s) %s, but %d original(s) could not go to the Trash: %s",
                    j->changed + j->nmerged + j->nthere,
                    j->move ? "moved in" : "copied in",
                    j->nkept,
                    j->first_err);
    else if (j->nmerged || j->nthere)
        status("%d %s, %d merged into photos already there, %d already there",
               j->changed,
               j->move ? "moved in" : "copied in",
               j->nmerged,
               j->nthere);
    else
        status("%d %s, now selected", j->changed, j->move ? "moved in" : "copied in");
}

/* Queue bringing in the photos among srcs (files and folders); move: the originals go. */
static void import_queue(GPtrArray* srcs, gboolean move) {
    PhotoList   pl    = {0};
    GHashTable* cl    = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray*  f     = g_ptr_array_new_with_free_func(g_free);
    GPtrArray*  t     = g_ptr_array_new_with_free_func(g_free);
    long        du    = 0;
    int         pn    = 0;
    int         merge = A.policy && policy_import_dedupe(A.policy, &pn);
    Dedupe*     dd    = NULL;
    GByteArray* cvf   = g_byte_array_new(); /* 1 for each photo to be converted to a JPEG on the way in */
    gboolean    anyc  = FALSE;
    import_collect(srcs, &pl);
    for (size_t i = 0; i < pl.n; i++) {
        int   dup = 0;
        char* to  = import_target(A.naming, A.root, pl.paths[i], cl, &dup);
        if ((dup && !merge) || !strcmp(to, pl.paths[i])) { /* with dedupe an identical one is merged in the job */
            char terr[200] = "";
            if (dup && move && import_trash(pl.paths[i], to, terr, sizeof terr) < 0) /* the move leaves just that one */
                toast_error("%s was left where it is: %s", pl.paths[i], terr);
            du++;
            g_free(to);
            continue;
        }
        g_ptr_array_add(f, g_strdup(pl.paths[i]));
        g_ptr_array_add(t, to);
        guint8 c = (guint8)import_converts(A.naming, FALSE, pl.paths[i]);
        g_byte_array_append(cvf, &c, 1);
        anyc = anyc || c;
    }
    photolist_free(&pl);
    g_hash_table_destroy(cl);
    if (!f->len) {
        if (du)
            status("nothing to bring in: %ld already there", du);
        else
            toast_error("Nothing was brought in: none of the dropped files is a photo or video qtag can read.");
        g_ptr_array_free(f, TRUE);
        g_ptr_array_free(t, TRUE);
        g_byte_array_free(cvf, TRUE);
        return;
    }
    if (anyc)
        import_clear_stale(A.root);
    if (merge) {
        char* cp = A.cache_path ? g_build_filename(A.root, "qtag-content.csv", NULL) : NULL;
        dd       = dedupe_open(A.root, cp, A.policy, pn);
        g_free(cp);
    }
    Job* j    = g_new0(Job, 1);
    j->dd     = dd;
    j->merge  = merge;
    j->merged = dd ? g_ptr_array_new_with_free_func(g_free) : NULL;
    if (anyc) {
        j->conv = g_malloc0(f->len + 1);
        memcpy(j->conv, cvf->data, f->len);
    }
    g_byte_array_free(cvf, TRUE);
    j->kind    = JOB_IMPORT;
    j->paths   = f;
    j->targets = t;
    j->move    = move;
    j->total   = f->len;
    j->ok      = g_malloc0(j->total + 1);
    j->infos   = g_new0(gpointer, j->total + 1);
    j->desc    = g_strdup_printf("%s %ld photo%s in", move ? "move" : "copy", j->total, j->total == 1 ? "" : "s");
    queue_add(j);
}

/* Is Shift down now? (Dropping with it moves instead of copying.) */
static gboolean shift_down(GtkWidget* w) {
    GdkWindow*      gw = gtk_widget_get_window(w);
    GdkDevice*      dv = gdk_seat_get_pointer(gdk_display_get_default_seat(gtk_widget_get_display(w)));
    GdkModifierType m  = 0;
    if (gw && dv)
        gdk_window_get_device_position(gw, dv, NULL, NULL, &m);
    return (m & GDK_SHIFT_MASK) != 0;
}

/* Something is dragged over the window: copy, or move with Shift; our own photos are not welcome. */
static gboolean on_drop_motion(GtkWidget* w, GdkDragContext* c, gint x, gint y, guint t, gpointer d) {
    GdkDragAction a = 0;
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr,
                "qtag dnd: drop-motion actions=%d own=%d\n",
                (int)gdk_drag_context_get_actions(c),
                gtk_drag_get_source_widget(c) != NULL);
    if (!A.read_only && !gtk_drag_get_source_widget(c)) {
        GdkDragAction have = gdk_drag_context_get_actions(c);
        a                  = shift_down(w) && (have & GDK_ACTION_MOVE) ? GDK_ACTION_MOVE : (have & GDK_ACTION_COPY);
    }
    if (g_getenv("QTAG_DND_DEBUG")) {
        GdkAtom ta = gtk_drag_dest_find_target(w, c, NULL);
        fprintf(stderr,
                "qtag dnd: status %d target=%s at %d,%d widget=%s\n",
                (int)a,
                ta ? gdk_atom_name(ta) : "none",
                x,
                y,
                G_OBJECT_TYPE_NAME(w));
    }
    gdk_drag_status(c, a, t);
    return TRUE;
}

/* Dropped: ask for the file list. */
static gboolean on_drop(GtkWidget* w, GdkDragContext* c, gint x, gint y, guint t, gpointer d) {
    if (g_getenv("QTAG_DND_DEBUG"))
        fprintf(stderr, "qtag dnd: drop action=%d\n", (int)gdk_drag_context_get_selected_action(c));
    if (A.read_only || gtk_drag_get_source_widget(c) || !gdk_drag_context_get_selected_action(c))
        return FALSE;
    gtk_drag_get_data(w, c, gdk_atom_intern_static_string("text/uri-list"), t);
    return TRUE;
}

/* The file list arrived. */
static void
on_drop_data(GtkWidget* w, GdkDragContext* c, gint x, gint y, GtkSelectionData* sd, guint info, guint t, gpointer d) {
    gboolean ok   = FALSE;
    gboolean move = gdk_drag_context_get_selected_action(c) == GDK_ACTION_MOVE;
    char**   uris = gtk_selection_data_get_uris(sd);
    if (uris && !A.read_only) {
        GPtrArray* srcs = g_ptr_array_new_with_free_func(g_free);
        for (char** u = uris; *u; u++) {
            char* f = g_filename_from_uri(*u, NULL, NULL);
            if (f)
                g_ptr_array_add(srcs, f);
        }
        if (srcs->len) {
            ok = TRUE;
            import_queue(srcs, move);
        }
        g_ptr_array_free(srcs, TRUE);
    }
    g_strfreev(uris);
    gtk_drag_finish(c, ok, FALSE, t); /* the originals are never deleted by the source: a move is ours to do */
}

/* Make w accept dropped photos. */
static void drop_target(GtkWidget* w) {
    GtkTargetEntry tg[1] = {{"text/uri-list", 0, 0}};
    gtk_drag_dest_set(w, 0, tg, 1, GDK_ACTION_COPY | GDK_ACTION_MOVE);
    g_signal_connect(w, "drag-motion", G_CALLBACK(on_drop_motion), NULL);
    g_signal_connect(w, "drag-drop", G_CALLBACK(on_drop), NULL);
    g_signal_connect(w, "drag-data-received", G_CALLBACK(on_drop_data), NULL);
}

/* The photo's date as indexed (g_free; NULL if none). */
/* What path's contents are, as the index scan found (g_free; NULL when not known yet). Any thread. */
static char* info_type(const char* path) {
    g_mutex_lock(&A.info_lock);
    Info* in = g_hash_table_lookup(A.info, path);
    char* t  = in && in->type ? g_strdup(in->type) : NULL;
    g_mutex_unlock(&A.info_lock);
    return t;
}

static char* info_date(const char* path) {
    g_mutex_lock(&A.info_lock);
    Info* in = g_hash_table_lookup(A.info, path);
    char* d  = in && *in->date ? g_strdup(in->date) : NULL;
    g_mutex_unlock(&A.info_lock);
    return d;
}

/* The photo's date was just saved: rename and move it to match, as the two check boxes say. typed: a date was
 * typed (it wins over any date in the path); otherwise the date read back (EXIF, the path) is used. */
static void name_sync(long idx, gboolean typed) {
    if (A.read_only || !naming_on(A.naming) || idx < 0)
        return;
    gboolean ud = naming_dir_dated(A.naming) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_dir));
    gboolean uf = naming_file_dated(A.naming) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_name));
    if (!ud && !uf)
        return;
    const char* path = A.pl->paths[idx];
    const char* rel  = relpath(path);
    if (rel == path)
        return;
    char*     date = info_date(path);
    char*     to   = NULL;
    char*     why  = NULL;
    NameCheck st   = naming_check(A.naming, rel, date, typed, ud, uf, NULL, &to, &why);
    if (st == NC_UNKNOWN)
        status("date saved; \"%s\" does not fit the naming pattern, so it keeps its name", rel);
    else if (st == NC_CONFLICT)
        status("date saved; not renamed: %s", why);
    else if (st == NC_FIX) {
        char* abs = g_build_filename(A.root, to, NULL);
        if (g_file_test(abs, G_FILE_TEST_EXISTS)) {
            status("date saved; not renamed: %s is already there", to);
            g_free(abs);
        }
        else {
            GPtrArray* f = g_ptr_array_new_with_free_func(g_free);
            GPtrArray* t = g_ptr_array_new_with_free_func(g_free);
            g_ptr_array_add(f, g_strdup(path));
            g_ptr_array_add(t, abs);
            queue_move(f, t, NULL);
        }
    }
    g_free(date);
    g_free(to);
    g_free(why);
}

/* A sync check box was clicked: remember it for next time. */
static void on_sync_toggled(GtkToggleButton* b, gpointer key) {
    if (!A.read_only && gtk_widget_get_sensitive(GTK_WIDGET(b)))
        state_set_flag(key, gtk_toggle_button_get_active(b));
}

/* The check boxes: on by default, dimmed when the pattern has no date in that part (or nothing may change). */
static void sync_boxes_init(void) {
    gboolean dn = !A.read_only && naming_file_dated(A.naming);
    gboolean dd = !A.read_only && naming_dir_dated(A.naming);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.chk_name), dn && state_get_flag("sync-name", 1));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.chk_dir), dd && state_get_flag("sync-dir", 1));
    gtk_widget_set_sensitive(A.chk_name, dn);
    gtk_widget_set_sensitive(A.chk_dir, dd);
    const char* off = A.read_only ? "Read-only: nothing is renamed"
                      : !A.naming ? "The [naming] section of the config file is wrong (see the message at start-up)"
                                  : NULL;
    gtk_widget_set_tooltip_text(A.chk_name,
                                off  ? off
                                : dn ? "When the date is changed, rename the file to match it (the [naming] pattern)"
                                     : "The [naming] pattern has no date in the file name");
    gtk_widget_set_tooltip_text(A.chk_dir,
                                off  ? off
                                : dd ? "When the date is changed, move the file to the folder for it (the [naming] "
                                       "pattern)"
                                     : "The [naming] pattern has no date in the folders");
    g_signal_connect(A.chk_name, "toggled", G_CALLBACK(on_sync_toggled), "sync-name");
    g_signal_connect(A.chk_dir, "toggled", G_CALLBACK(on_sync_toggled), "sync-dir");
}

/* Tools dialog columns. */
enum {
    TC_TICK,
    TC_CAN,
    TC_KIND,
    TC_FROM,
    TC_TO,
    TC_WHY,
    TC_CONV,
    TC_DATE,
    TC_STATE,  /* a date conflict's choice: -1 not a conflict, 0 leave it, 1 the photo's date, 2 the name's */
    TC_INCON,  /* the tick shows a dash (the name's date) */
    TC_TAGTO,  /* a conflict's new name with the photo's date */
    TC_NAMETO, /* with the name's date ("": it stays) */
    TC_NAMEDATE /* the name's date ("": cannot be used) */,
    TC_N
};

/* A date conflict's row shown as choice st (0 leave it, 1 use the photo's date, 2 use the name's). */
static void tools_conflict_set(GtkTreeIter* it, int st) {
    char* from;
    char* tagto;
    char* nameto;
    char* nd;
    gtk_tree_model_get(GTK_TREE_MODEL(A.tools_store),
                       it,
                       TC_FROM,
                       &from,
                       TC_TAGTO,
                       &tagto,
                       TC_NAMETO,
                       &nameto,
                       TC_NAMEDATE,
                       &nd,
                       -1);
    if (st == 2 && !*nd)
        st = 0;
    gtk_list_store_set(A.tools_store,
                       it,
                       TC_STATE,
                       st,
                       TC_TICK,
                       st > 0,
                       TC_INCON,
                       st == 2,
                       TC_KIND,
                       st == 1   ? "use tag date"
                       : st == 2 ? "use name date"
                                 : "date conflict",
                       TC_TO,
                       st == 1   ? tagto
                       : st == 2 ? (*nameto ? nameto : from)
                                 : "",
                       -1);
    g_free(from);
    g_free(tagto);
    g_free(nameto);
    g_free(nd);
}

/* How many rows are ticked. */
static int tools_ticked(void) {
    GtkTreeIter it;
    int         n  = 0;
    gboolean    ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(A.tools_store), &it);
    while (ok) {
        gboolean t;
        gtk_tree_model_get(GTK_TREE_MODEL(A.tools_store), &it, TC_TICK, &t, -1);
        n += t;
        ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(A.tools_store), &it);
    }
    return n;
}

static void tools_fix_label(void) {
    int   n = tools_ticked();
    char* l = g_strdup_printf("Fix %d ticked", n);
    gtk_button_set_label(GTK_BUTTON(A.tools_fix), l);
    g_free(l);
    gtk_widget_set_sensitive(A.tools_fix, n > 0 && !A.read_only);
}

static void on_tools_tick(GtkCellRendererToggle* r, char* path, gpointer d) {
    GtkTreeIter it;
    if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(A.tools_store), &it, path))
        return;
    gboolean t;
    gboolean can;
    int      st;
    gtk_tree_model_get(GTK_TREE_MODEL(A.tools_store), &it, TC_TICK, &t, TC_CAN, &can, TC_STATE, &st, -1);
    if (st >= 0) /* a date conflict: leave it, use the photo's date, use the name's, round again */
        tools_conflict_set(&it, (st + 1) % 3);
    else if (can)
        gtk_list_store_set(A.tools_store, &it, TC_TICK, !t, -1);
    tools_fix_label();
}

/* A Check running in the background: what it reads, how far it is, and what it found. */
typedef struct {
    GPtrArray* paths; /* the photos, relative to root (copies: the list may change meanwhile) */
    char*      root;
    gboolean   conv;
    gint       pos;  /* photos done (atomic) */
    gint       stop; /* asked to stop (atomic) */
    GPtrArray* rows[PF_N];
    long       cnt[PF_N];
} ToolsScan;

static ToolsScan* tools_scan; /* the Check running, if any */
static guint      tools_tick; /* its progress timer */

static void tools_scan_free(ToolsScan* ts) {
    g_ptr_array_free(ts->paths, TRUE);
    g_free(ts->root);
    for (int r = 0; r < PF_N; r++)
        if (ts->rows[r])
            g_ptr_array_free(ts->rows[r], TRUE);
    g_free(ts);
}

/* Show the Check's progress in the summary line. */
static gboolean tools_progress(gpointer d) {
    if (!tools_scan || !A.tools_sum) {
        tools_tick = 0;
        return G_SOURCE_REMOVE;
    }
    char* t = g_strdup_printf("Checking: %d of %u photos read (Stop to give up)…",
                              g_atomic_int_get(&tools_scan->pos),
                              tools_scan->paths->len);
    gtk_label_set_text(GTK_LABEL(A.tools_sum), t);
    g_free(t);
    return G_SOURCE_CONTINUE;
}

/* The Check is over: list what it found (unless it was stopped, or the window is gone). */
static gboolean tools_check_done(gpointer d) {
    ToolsScan* ts = d;
    if (tools_scan != ts || !A.tools_dlg) { /* its window was closed */
        tools_scan_free(ts);
        return G_SOURCE_REMOVE;
    }
    tools_scan = NULL;
    if (tools_tick) {
        g_source_remove(tools_tick);
        tools_tick = 0;
    }
    gtk_button_set_label(GTK_BUTTON(gtk_dialog_get_widget_for_response(GTK_DIALOG(A.tools_dlg), 1)), "Check");
    if (g_atomic_int_get(&ts->stop)) {
        gtk_label_set_text(GTK_LABEL(A.tools_sum), "Stopped. Press Check to start again.");
        tools_scan_free(ts);
        return G_SOURCE_REMOVE;
    }
    gboolean    conv = ts->conv;
    GPtrArray** rows = ts->rows;
    long*       cnt  = ts->cnt;
    /* list order: fix, convert, date from the path, conflict, taken, not in the pattern, animated kept */
    static const int         order[] = {PF_FIX, PF_CONVERT, PF_DATE, PF_CONFLICT, PF_TAKEN, PF_UNKNOWN, PF_KEPT};
    static const char* const kname[PF_N] =
        {"", "fix", "convert", "date conflict", "name taken", "not in pattern", "", "animated, kept", "set date"};
    g_object_ref(A.tools_store); /* filled while off the view: far quicker for a long list */
    gtk_tree_view_set_model(GTK_TREE_VIEW(A.tools_tv), NULL);
    for (guint o = 0; o < G_N_ELEMENTS(order); o++) {
        int r = order[o];
        for (guint i = 0; i + 5 < rows[r]->len; i += 6) {
            const char* rel = rows[r]->pdata[i];
            const char* dot = strrchr(rel, '.');
            gboolean    cv = media_kind(rel) == MEDIA_IMAGE && naming_wants_convert(A.naming, conv, dot ? dot + 1 : "");
            GtkTreeIter it;
            gtk_list_store_append(A.tools_store, &it);
            gtk_list_store_set(A.tools_store,
                               &it,
                               TC_TICK,
                               r == PF_FIX || r == PF_CONVERT || r == PF_DATE,
                               TC_CAN,
                               r == PF_FIX || r == PF_CONVERT || r == PF_DATE || r == PF_CONFLICT,
                               TC_KIND,
                               kname[r],
                               TC_FROM,
                               rel,
                               TC_TO,
                               rows[r]->pdata[i + 1],
                               TC_WHY,
                               rows[r]->pdata[i + 2],
                               TC_CONV,
                               cv && r != PF_KEPT,
                               TC_DATE,
                               rows[r]->pdata[i + 3],
                               TC_STATE,
                               r == PF_CONFLICT ? 0 : -1,
                               TC_INCON,
                               FALSE,
                               TC_TAGTO,
                               rows[r]->pdata[i + 1],
                               TC_NAMETO,
                               rows[r]->pdata[i + 4],
                               TC_NAMEDATE,
                               rows[r]->pdata[i + 5],
                               -1);
            if (r == PF_CONFLICT)
                tools_conflict_set(&it, 0);
            for (int k = 0; k < 6; k++)
                g_free(rows[r]->pdata[i + k]);
        }
    }
    GString* t = g_string_new(NULL);
    g_string_printf(t,
                    "%zu photos: %ld fine, %ld to fix, %ld to date from their paths, ",
                    (size_t)ts->paths->len,
                    cnt[PF_OK],
                    cnt[PF_FIX],
                    cnt[PF_DATE]);
    if (conv || cnt[PF_CONVERT] || cnt[PF_KEPT])
        g_string_append_printf(t, "%ld to convert, %ld animated kept, ", cnt[PF_CONVERT], cnt[PF_KEPT]);
    g_string_append_printf(
        t,
        "%ld date conflicts (click the box: use the tag's date, then the name's; right-click for many), "
        "%ld names taken, %ld not in the pattern",
        cnt[PF_CONFLICT],
        cnt[PF_TAKEN],
        cnt[PF_UNKNOWN]);
    if (cnt[PF_LEFT])
        g_string_append_printf(t, ", %ld left alone", cnt[PF_LEFT]);
    g_string_append_c(t, '.');
    gtk_label_set_text(GTK_LABEL(A.tools_sum), t->str);
    g_string_free(t, TRUE);
    gtk_tree_view_set_model(GTK_TREE_VIEW(A.tools_tv), GTK_TREE_MODEL(A.tools_store));
    g_object_unref(A.tools_store);
    tools_scan_free(ts);
    tools_fix_label();
    return G_SOURCE_REMOVE;
}

/* The Check itself, off the window's thread: it reads the start of every photo. */
static gpointer tools_check_thread(gpointer d) {
    ToolsScan*  ts      = d;
    GHashTable* claimed = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    for (int r = 0; r < PF_N; r++)
        ts->rows[r] = g_ptr_array_new();
    for (guint i = 0; i < ts->paths->len && !g_atomic_int_get(&ts->stop); i++) {
        const char* rel  = ts->paths->pdata[i];
        char*       path = g_build_filename(ts->root, rel, NULL);
        char*       date = info_date(path);
        char*       to   = NULL;
        char*       why  = NULL;
        char*       sd   = NULL;
        char*       ty   = info_type(path);
        PfKind      k    = pathfix_plan(A.naming, ts->root, rel, date, ts->conv, claimed, &to, &why, &sd, ty);
        ts->cnt[k]++;
        if (k != PF_OK && k != PF_LEFT) {
            char* nto = NULL;
            char* nd  = NULL;
            if (k == PF_CONFLICT)
                pathfix_name_date(A.naming, ts->root, rel, ts->conv, NULL, &nto, &nd, ty);
            g_ptr_array_add(ts->rows[k], g_strdup(rel));
            g_ptr_array_add(ts->rows[k], to ? to : g_strdup(""));
            g_ptr_array_add(ts->rows[k], why ? why : g_strdup(""));
            g_ptr_array_add(ts->rows[k], sd ? sd : g_strdup(""));
            g_ptr_array_add(ts->rows[k], nto ? nto : g_strdup(""));
            g_ptr_array_add(ts->rows[k], nd ? nd : g_strdup(""));
            to  = NULL;
            why = NULL;
            sd  = NULL;
        }
        g_free(to);
        g_free(why);
        g_free(sd);
        g_free(date);
        g_free(ty);
        g_free(path);
        g_atomic_int_inc(&ts->pos);
    }
    g_hash_table_destroy(claimed);
    g_idle_add(tools_check_done, ts);
    return NULL;
}

/* Check every photo against the pattern, in the background; list the ones that are not where it says. Pressed
 * while a Check runs, it stops it. */
static void tools_check(void) {
    if (tools_scan) {
        g_atomic_int_set(&tools_scan->stop, 1);
        return;
    }
    gtk_list_store_clear(A.tools_store);
    gtk_widget_set_sensitive(A.tools_fix, FALSE);
    if (!g_atomic_int_get(&A.scan_done)) {
        char* t = g_strdup_printf("Still indexing (%d of %zu photos): Check when it is done.",
                                  g_atomic_int_get(&A.scan_pos),
                                  A.pl->n);
        gtk_label_set_text(GTK_LABEL(A.tools_sum), t);
        g_free(t);
        return;
    }
    flush();
    ToolsScan* ts = g_new0(ToolsScan, 1);
    ts->conv      = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.tools_conv));
    ts->root      = g_strdup(A.root);
    ts->paths     = g_ptr_array_new_full((guint)A.pl->n, g_free);
    for (size_t i = 0; i < A.pl->n; i++)
        g_ptr_array_add(ts->paths, g_strdup(relpath(A.pl->paths[i])));
    tools_scan = ts;
    gtk_button_set_label(GTK_BUTTON(gtk_dialog_get_widget_for_response(GTK_DIALOG(A.tools_dlg), 1)), "Stop");
    tools_progress(NULL);
    tools_tick = g_timeout_add(250, tools_progress, NULL);
    g_thread_unref(g_thread_new("check", tools_check_thread, ts));
}

/* Fix the ticked rows: queue one move job. */
static void tools_fix_run(void) {
    if (ro_refuse())
        return;
    int n = tools_ticked();
    if (!n)
        return;
    GtkWidget* q = gtk_message_dialog_new(GTK_WINDOW(A.tools_dlg),
                                          GTK_DIALOG_MODAL,
                                          GTK_MESSAGE_QUESTION,
                                          GTK_BUTTONS_NONE,
                                          "Fix %d photos?",
                                          n);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(q),
                                             "Each goes to the name and folder shown, with its sidecar. Folders are "
                                             "made as needed, and folders left empty are removed. A photo with no "
                                             "date of its own, or a date conflict set to use its name's date, gets "
                                             "the date its path shows, in its Date field. qtag has no undo for this.");
    gtk_dialog_add_button(GTK_DIALOG(q), "Cancel", GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(q), "Fix", GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(q), GTK_RESPONSE_CANCEL);
    int resp = gtk_dialog_run(GTK_DIALOG(q));
    gtk_widget_destroy(q);
    if (resp != GTK_RESPONSE_OK)
        return;
    flush();
    GPtrArray*  f  = g_ptr_array_new_with_free_func(g_free);
    GPtrArray*  t  = g_ptr_array_new_with_free_func(g_free);
    GByteArray* cv = g_byte_array_new();
    GPtrArray*  dp = g_ptr_array_new_with_free_func(g_free); /* photos to date, at the paths they will have */
    GPtrArray*  dd = g_ptr_array_new_with_free_func(g_free); /* and their dates */
    GPtrArray*  fp = g_ptr_array_new_with_free_func(g_free); /* conflicts taking the name's date, at their new paths */
    GPtrArray*  fd = g_ptr_array_new_with_free_func(g_free); /* and those dates */
    GtkTreeIter it;
    gboolean    ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(A.tools_store), &it);
    while (ok) {
        gboolean tick;
        gboolean c;
        char*    from;
        char*    to;
        char*    date;
        char*    nameto;
        char*    nd;
        int      st;
        gtk_tree_model_get(GTK_TREE_MODEL(A.tools_store),
                           &it,
                           TC_STATE,
                           &st,
                           TC_NAMETO,
                           &nameto,
                           TC_NAMEDATE,
                           &nd,
                           TC_TICK,
                           &tick,
                           TC_FROM,
                           &from,
                           TC_TO,
                           &to,
                           TC_CONV,
                           &c,
                           TC_DATE,
                           &date,
                           -1);
        if (st == 2) { /* the name's date wins: written into the photo, which moves if its name needs it */
            g_free(to);
            to = g_strdup(nameto);
            g_ptr_array_add(fp, g_build_filename(A.root, *to ? to : from, NULL));
            g_ptr_array_add(fd, g_strdup(nd));
        }
        if (tick && *to) {
            guint8 b = c ? 1 : 0;
            g_ptr_array_add(f, g_build_filename(A.root, from, NULL));
            g_ptr_array_add(t, g_build_filename(A.root, to, NULL));
            g_byte_array_append(cv, &b, 1);
        }
        if (tick && st < 0 && date && *date) { /* after any move, so at its new path */
            g_ptr_array_add(dp, g_build_filename(A.root, *to ? to : from, NULL));
            g_ptr_array_add(dd, g_strdup(date));
        }
        g_free(from);
        g_free(to);
        g_free(date);
        g_free(nameto);
        g_free(nd);
        ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(A.tools_store), &it);
    }
    gtk_list_store_clear(A.tools_store);
    char* s = g_strdup_printf(
        "Queued: %u photos to rename or move, %u to date (o shows the queue). Check again when it is done.",
        f->len,
        dp->len + fp->len);
    gtk_label_set_text(GTK_LABEL(A.tools_sum), s);
    g_free(s);
    tools_fix_label();
    if (f->len)
        queue_move(f, t, g_byte_array_free(cv, FALSE));
    else {
        g_ptr_array_free(f, TRUE);
        g_ptr_array_free(t, TRUE);
        g_byte_array_free(cv, TRUE);
    }
    if (dp->len) {
        Job* j   = g_new0(Job, 1);
        j->kind  = JOB_DATE;
        j->paths = dp;
        j->dates = dd;
        j->total = dp->len;
        j->ok    = g_malloc0(j->total + 1);
        j->desc  = g_strdup_printf("set the date of %ld photos from their paths", j->total);
        queue_add(j);
    }
    else {
        g_ptr_array_free(dp, TRUE);
        g_ptr_array_free(dd, TRUE);
    }
    if (fp->len) {
        Job* j   = g_new0(Job, 1);
        j->kind  = JOB_DATE;
        j->paths = fp;
        j->dates = fd;
        j->force = 1;
        j->total = fp->len;
        j->ok    = g_malloc0(j->total + 1);
        j->desc  = g_strdup_printf("set the date of %ld photos from their names", j->total);
        queue_add(j);
    }
    else {
        g_ptr_array_free(fp, TRUE);
        g_ptr_array_free(fd, TRUE);
    }
}

static void on_tools_response(GtkDialog* d, int resp, gpointer x) {
    if (resp == 1)
        tools_check();
    else if (resp == 2)
        tools_fix_run();
    else {
        if (tools_scan) { /* stopped; it frees itself when it ends */
            g_atomic_int_set(&tools_scan->stop, 1);
            tools_scan = NULL;
        }
        if (tools_tick) {
            g_source_remove(tools_tick);
            tools_tick = 0;
        }
        gtk_widget_destroy(GTK_WIDGET(d));
        A.tools_dlg   = NULL;
        A.tools_store = NULL;
        A.tools_tv    = NULL;
        A.tools_sum   = NULL;
    }
}

/* Right-click menu: set the selected rows (0 untick, 1 tick: a conflict uses its tag's date, 2 a conflict uses its
 * name's date; other rows are left as they are). */
static void on_tools_menu(GtkMenuItem* mi, gpointer d) {
    int          want = GPOINTER_TO_INT(d);
    GtkTreeView* tv   = g_object_get_data(G_OBJECT(mi), "tv");
    GList*       sel  = gtk_tree_selection_get_selected_rows(gtk_tree_view_get_selection(tv), NULL);
    for (GList* l = sel; l; l = l->next) {
        GtkTreeIter it;
        if (!gtk_tree_model_get_iter(GTK_TREE_MODEL(A.tools_store), &it, l->data))
            continue;
        gboolean can;
        int      st;
        gtk_tree_model_get(GTK_TREE_MODEL(A.tools_store), &it, TC_CAN, &can, TC_STATE, &st, -1);
        if (st >= 0)
            tools_conflict_set(&it, want);
        else if (can && want < 2)
            gtk_list_store_set(A.tools_store, &it, TC_TICK, want, -1);
    }
    g_list_free_full(sel, (GDestroyNotify)gtk_tree_path_free);
    tools_fix_label();
}

/* Right-click in the Tools list: the clicked row joins the selection (alone, if it was not in it), then the menu. */
static gboolean on_tools_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    if (e->type != GDK_BUTTON_PRESS || e->button != 3)
        return FALSE;
    GtkTreeView*      tv  = GTK_TREE_VIEW(w);
    GtkTreeSelection* sel = gtk_tree_view_get_selection(tv);
    GtkTreePath*      p   = NULL;
    if (gtk_tree_view_get_path_at_pos(tv, (int)e->x, (int)e->y, &p, NULL, NULL, NULL)) {
        if (!gtk_tree_selection_path_is_selected(sel, p)) {
            gtk_tree_selection_unselect_all(sel);
            gtk_tree_selection_select_path(sel, p);
        }
        gtk_tree_path_free(p);
    }
    static const char* const lab[] = {"Untick (date conflicts: leave them)",
                                      "Tick (date conflicts: use the tag's date)",
                                      "Date conflicts: use the name's date"};
    GtkWidget*               m     = gtk_menu_new();
    for (int i = 0; i < 3; i++) {
        GtkWidget* it = gtk_menu_item_new_with_label(lab[(i + 1) % 3]);
        g_object_set_data(G_OBJECT(it), "tv", tv);
        g_signal_connect(it, "activate", G_CALLBACK(on_tools_menu), GINT_TO_POINTER((i + 1) % 3));
        gtk_menu_shell_append(GTK_MENU_SHELL(m), it);
    }
    GtkWidget* all = gtk_menu_item_new_with_label("Select all (Ctrl+A)");
    g_signal_connect_swapped(all, "activate", G_CALLBACK(gtk_tree_selection_select_all), sel);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    gtk_menu_shell_append(GTK_MENU_SHELL(m), all);
    gtk_widget_show_all(m);
    gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent*)e);
    return TRUE;
}

/* Tools: check the names and folders against the pattern, then fix them. */
static void tools_dialog(void) {
    if (A.tools_dlg) {
        gtk_window_present(GTK_WINDOW(A.tools_dlg));
        return;
    }
    if (!naming_on(A.naming)) {
        status(A.naming ? "the [naming] pattern is empty: nothing to check"
                        : "the [naming] section of the config file is wrong: nothing to check");
        return;
    }
    GtkWidget* d = gtk_dialog_new_with_buttons("qtag tools: names and folders",
                                               GTK_WINDOW(A.win),
                                               GTK_DIALOG_DESTROY_WITH_PARENT,
                                               "Close",
                                               GTK_RESPONSE_CLOSE,
                                               "Check",
                                               1,
                                               "Fix 0 ticked",
                                               2,
                                               NULL);
    A.tools_dlg  = d;
    A.tools_fix  = gtk_dialog_get_widget_for_response(GTK_DIALOG(d), 2);
    gtk_widget_set_sensitive(A.tools_fix, FALSE);
    gtk_window_set_default_size(GTK_WINDOW(d), 1000, 560);
    GtkWidget* box = gtk_dialog_get_content_area(GTK_DIALOG(d));
    gtk_container_set_border_width(GTK_CONTAINER(box), 8);
    gtk_box_set_spacing(GTK_BOX(box), 6);
    char* intro = g_strdup_printf(
        "Pattern: %s     undated: %s\n"
        "Check lists every photo whose file name or folder does not match its date (its Date field, else EXIF, "
        "else the date in its path), and what it would become, and every photo with no date of its own whose path has "
        "one. Fix renames and moves the ticked ones, and writes the date from the path into their Date fields.",
        naming_pattern(A.naming),
        naming_undated(A.naming));
    GtkWidget* l = gtk_label_new(intro);
    g_free(intro);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    char* allowed = naming_allowed_text(A.naming);
    char* cl      = g_strdup_printf(
        "Also convert stills that are not %s to %s (the original goes to the Trash; "
             "animations are kept)",
        allowed,
        naming_preferred_format(A.naming));
    A.tools_conv = gtk_check_button_new_with_label(cl);
    g_free(cl);
    g_free(allowed);
    gtk_box_pack_start(GTK_BOX(box), A.tools_conv, FALSE, FALSE, 0);
    A.tools_sum = gtk_label_new("Press Check.");
    gtk_label_set_xalign(GTK_LABEL(A.tools_sum), 0);
    gtk_label_set_line_wrap(GTK_LABEL(A.tools_sum), TRUE);
    gtk_box_pack_start(GTK_BOX(box), A.tools_sum, FALSE, FALSE, 0);
    A.tools_store = gtk_list_store_new(TC_N,
                                       G_TYPE_BOOLEAN,
                                       G_TYPE_BOOLEAN,
                                       G_TYPE_STRING,
                                       G_TYPE_STRING,
                                       G_TYPE_STRING,
                                       G_TYPE_STRING,
                                       G_TYPE_BOOLEAN,
                                       G_TYPE_STRING,
                                       G_TYPE_INT,
                                       G_TYPE_BOOLEAN,
                                       G_TYPE_STRING,
                                       G_TYPE_STRING,
                                       G_TYPE_STRING);
    GtkWidget* tv = gtk_tree_view_new_with_model(GTK_TREE_MODEL(A.tools_store));
    A.tools_tv    = tv;
    g_object_unref(A.tools_store);
    GtkCellRenderer* tr = gtk_cell_renderer_toggle_new();
    g_signal_connect(tr, "toggled", G_CALLBACK(on_tools_tick), NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(tv),
                                gtk_tree_view_column_new_with_attributes("",
                                                                         tr,
                                                                         "active",
                                                                         TC_TICK,
                                                                         "activatable",
                                                                         TC_CAN,
                                                                         "visible",
                                                                         TC_CAN,
                                                                         "inconsistent",
                                                                         TC_INCON,
                                                                         NULL));
    gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(tv)), GTK_SELECTION_MULTIPLE);
    g_signal_connect(tv, "button-press-event", G_CALLBACK(on_tools_press), NULL);
    static const char* const head[] = {"", "", "", "Status", "Photo", "Would become", "Why"};
    for (int c = TC_KIND; c <= TC_WHY; c++) {
        GtkCellRenderer*   r   = gtk_cell_renderer_text_new();
        GtkTreeViewColumn* col = gtk_tree_view_column_new_with_attributes(head[c + 1], r, "text", c, NULL);
        gtk_tree_view_column_set_resizable(col, TRUE);
        gtk_tree_view_column_set_sort_column_id(col, c);
        gtk_tree_view_append_column(GTK_TREE_VIEW(tv), col);
    }
    GtkWidget* sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sc), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sc), tv);
    gtk_box_pack_start(GTK_BOX(box), sc, TRUE, TRUE, 0);
    g_signal_connect(d, "response", G_CALLBACK(on_tools_response), NULL);
    gtk_widget_show_all(d);
}

/* Problems in the config file: say so once the window is up; quit or go on without the broken parts. */
static gboolean cfg_warning_idle(gpointer x) {
    GtkWidget* m = gtk_message_dialog_new(GTK_WINDOW(A.win),
                                          GTK_DIALOG_MODAL,
                                          GTK_MESSAGE_WARNING,
                                          GTK_BUTTONS_NONE,
                                          "The qtag config file has a problem");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(m), "%s", A.cfg_warning);
    gtk_dialog_add_button(GTK_DIALOG(m), "Quit", GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(m), "Continue", GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(m), GTK_RESPONSE_OK);
    int r = gtk_dialog_run(GTK_DIALOG(m));
    gtk_widget_destroy(m);
    if (r != GTK_RESPONSE_OK)
        do_quit();
    return G_SOURCE_REMOVE;
}

/* Background thread: rename a tag in every photo, or edit tags on the selected photos; lowest priority. */
static gpointer job_thread(gpointer p) {
    Job* j = p;
    lowprio_thread(0);
    for (long k = 0; k < j->total; k++) {
        if (g_atomic_int_get(&j->cancel))
            break;
        char        err[100] = "";
        int         rc;
        const char* path = j->paths->pdata[k];
        if (j->kind == JOB_RENAME) {
            g_mutex_lock(&write_lock);
            rc = retag_file(path, j->old, j->new_name, err, sizeof err);
            g_mutex_unlock(&write_lock);
        }
        else if (j->kind == JOB_DATE) {
            const char* now = moved_to(path);
            char*       cur = info_date(path);
            char*       nd  = j->dates ? (cur && !j->force ? g_strdup(cur) : g_strdup(j->dates->pdata[k]))
                                       : date_merge(j->typed, cur);
            XmpMeta     m   = {0};
            if (!nd) {
                snprintf(err, sizeof err, "the day does not fit the new month");
                rc = -1;
            }
            else if (cur && !strcmp(cur, nd)) {
                rc = 0;
            }
            else if (xmp_read_meta(now, &m) != 0) {
                snprintf(err, sizeof err, "cannot read the file");
                rc = -1;
            }
            else {
                g_mutex_lock(&write_lock);
                rc =
                    xmp_write_rated(now, NULL, -1, m.comment, nd, TRUE, XMP_RATING_KEEP, err, sizeof err) == 0 ? 1 : -1;
                g_mutex_unlock(&write_lock);
                if (rc > 0)
                    j->ok[k] = 1;
            }
            xmp_meta_clear(&m);
            g_free(cur);
            g_free(nd);
        }
        else if (j->kind == JOB_COMMENT) {
            const char* now = moved_to(path);
            XmpMeta     m   = {0};
            if (xmp_read_meta(now, &m) != 0) {
                snprintf(err, sizeof err, "cannot read the file");
                rc = -1;
            }
            else {
                char* nc = m.comment && *m.comment ? g_strconcat(m.comment, " | ", j->typed, NULL) : g_strdup(j->typed);
                g_mutex_lock(&write_lock);
                rc = xmp_write_rated(now, NULL, -1, nc, m.date, TRUE, XMP_RATING_KEEP, err, sizeof err) == 0 ? 1 : -1;
                g_mutex_unlock(&write_lock);
                if (rc > 0)
                    j->ok[k] = 1;
                g_free(nc);
            }
            xmp_meta_clear(&m);
        }
        else if (j->kind == JOB_ROTATE) {
            const char* now = moved_to(path);
            if (media_kind(now) != MEDIA_JPEG) {
                snprintf(err, sizeof err, "only JPEG photos can be rotated");
                rc = -1;
            }
            else {
                g_mutex_lock(&write_lock);
                rc = orient_rotate(now, j->dir, err, sizeof err) == 0 ? 1 : -1;
                g_mutex_unlock(&write_lock);
            }
        }
        else if (j->kind == JOB_RATE) {
            g_mutex_lock(&write_lock);
            rc = xmp_write_rated(moved_to(path), NULL, -1, NULL, NULL, 0, j->rate, err, sizeof err) == 0 ? 1 : -1;
            g_mutex_unlock(&write_lock);
        }
        else {
            long       i     = photolist_find(A.pl, path); /* the list does not change while a job runs */
            unsigned   am    = 0;
            unsigned   rm    = 0;
            GPtrArray* padds = g_ptr_array_new_with_free_func(g_free); /* rewrite rules use this photo's year */
            int        year  = (int)(date_key_of(path) / 10000000000LL);
            for (guint b = 0; b < j->adds->len; b++)
                g_ptr_array_add(padds, policy_rewrite(A.policy, j->adds->pdata[b], year, NULL));
            GPtrArray* prem = g_ptr_array_new_with_free_func(g_free);
            for (guint b = 0; b < j->removes->len; b++)
                g_ptr_array_add(prem, g_strdup(j->removes->pdata[b]));
            g_mutex_lock(&write_lock);
            if (j->hide) { /* one reason at a time: the others this photo has go */
                GPtrArray* t = g_ptr_array_new_with_free_func(g_free);
                xmp_read_full(path, t, NULL, NULL, NULL);
                for (guint a = 0; a < t->len; a++) {
                    gboolean keep = !tag_hide_reason(t->pdata[a]);
                    for (guint b = 0; b < padds->len && !keep; b++)
                        keep = tag_same(t->pdata[a], padds->pdata[b]);
                    if (!keep)
                        g_ptr_array_add(prem, g_strdup(t->pdata[a]));
                }
                g_ptr_array_free(t, TRUE);
            }
            rc = retag_apply(path,
                             (char**)padds->pdata,
                             padds->len,
                             (char**)prem->pdata,
                             prem->len,
                             &am,
                             &rm,
                             err,
                             sizeof err);
            g_mutex_unlock(&write_lock);
            if (rc >= 0 && i >= 0) {
                tagcache_drop(i);
                gboolean cnt = g_atomic_int_get(&A.scan_done) || i < g_atomic_int_get(&A.scan_pos);
                for (guint b = 0; b < padds->len && b < 32; b++)
                    if (am & (1u << b)) {
                        if (cnt)
                            vocab_add(padds->pdata[b]);
                        else
                            vocab_touch(padds->pdata[b]);
                    }
                for (guint b = 0; b < prem->len && b < 32; b++)
                    if ((rm & (1u << b)) && cnt)
                        vocab_remove(prem->pdata[b]);
            }
            g_ptr_array_free(padds, TRUE);
            g_ptr_array_free(prem, TRUE);
        }
        if (rc > 0) {
            g_atomic_int_inc(&j->changed);
            info_refresh(path);
        }
        if (rc < 0)
            g_atomic_int_inc(&j->failed);
        g_atomic_int_set(&j->done, (gint)k + 1);
    }
    g_atomic_int_set(&j->finished, TRUE);
    return NULL;
}

/* Free a job. */
static void job_free(Job* j) {
    g_free(j->old);
    g_free(j->new_name);
    g_free(j->typed);
    if (j->dates)
        g_ptr_array_free(j->dates, TRUE);
    g_free(j->desc);
    g_free(j->ok);
    g_free(j->first_err);
    if (j->paths)
        g_ptr_array_free(j->paths, TRUE);
    if (j->adds)
        g_ptr_array_free(j->adds, TRUE);
    if (j->removes)
        g_ptr_array_free(j->removes, TRUE);
    if (j->targets)
        g_ptr_array_free(j->targets, TRUE);
    g_free(j->conv);
    dedupe_free(j->dd);
    if (j->merged)
        g_ptr_array_free(j->merged, TRUE);
    for (long k = 0; j->infos && k < j->total; k++)
        info_free(j->infos[k]);
    g_free(j->infos);
    g_free(j);
}

/* A date job is done: say how it went, redraw the date groups, and rename and move the photos to match (the two check
 * boxes), leaving alone the ones that do not fit the pattern or whose new name is taken. */
static void date_finish(Job* j) {
    A.lay_ok = FALSE;
    lay_invalidate();
    GPtrArray* f    = g_ptr_array_new_with_free_func(g_free);
    GPtrArray* t    = g_ptr_array_new_with_free_func(g_free);
    int        left = 0;
    gboolean   ud   = !A.read_only && A.naming && naming_on(A.naming) && naming_dir_dated(A.naming) &&
                  gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_dir));
    gboolean uf = !A.read_only && A.naming && naming_on(A.naming) && naming_file_dated(A.naming) &&
                  gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(A.chk_name));
    for (guint k = 0; (ud || uf) && k < j->paths->len; k++) {
        if (!j->ok[k])
            continue;
        const char* path = j->paths->pdata[k];
        const char* rel  = relpath(path);
        if (rel == path)
            continue;
        char*     date = info_date(path);
        char*     to   = NULL;
        char*     why  = NULL;
        NameCheck st   = naming_check(A.naming, rel, date, TRUE, ud, uf, NULL, &to, &why);
        if (st == NC_FIX) {
            char* abs = g_build_filename(A.root, to, NULL);
            if (g_file_test(abs, G_FILE_TEST_EXISTS)) {
                left++;
                g_free(abs);
            }
            else {
                g_ptr_array_add(f, g_strdup(path));
                g_ptr_array_add(t, abs);
            }
        }
        else if (st == NC_UNKNOWN || st == NC_CONFLICT) {
            left++;
        }
        g_free(date);
        g_free(to);
        g_free(why);
    }
    if (A.cur >= 0 && !set_mode() && !A.meta_dirty && !A.rate_dirty)
        load_meta(A.cur); /* the photo shown may be one of them: its Date box shows the new date */
    char* msg = g_strdup_printf("date set on %d of %ld photos", j->changed, j->total);
    if (j->failed)
        status("%s, %d FAILED (the kept day does not fit the new month, or the file cannot be written)",
               msg,
               j->failed);
    else if (f->len || left)
        status("%s; %u to rename or move, %d left where they are", msg, f->len, left);
    else
        status("%s", msg);
    g_free(msg);
    if (f->len)
        queue_move(f, t, NULL);
    else {
        g_ptr_array_free(f, TRUE);
        g_ptr_array_free(t, TRUE);
    }
    gtk_widget_queue_draw(A.grid_area);
}

/* Collect the job thread and drop the job. */
static void job_finish(void) {
    Job* j = A.job;
    if (!j)
        return;
    g_thread_join(j->th);
    A.job = NULL;
    A.queue_gen++;
    if (j->kind == JOB_RENAME) {
        A.renames_pending--;
        A.rename_done_gen = j->gen;
    }
    if (j->kind == JOB_DELETE) {
        delete_finish(j);
    }
    else if (j->kind == JOB_MOVE) {
        move_finish(j);
    }
    else if (j->kind == JOB_IMPORT) {
        import_finish(j);
    }
    else if (j->kind == JOB_DATE) {
        date_finish(j);
    }
    else if (j->kind == JOB_COMMENT) {
        if (j->failed)
            status("comment added to %d of %ld photos, %d FAILED", j->changed, j->total, j->failed);
        else
            status("comment added to %d photos", j->changed);
    }
    else if (j->kind == JOB_ROTATE) {
        if (j->failed)
            status("rotated %d photos, %d could not be (only JPEG photos can be rotated)", j->changed, j->failed);
        else
            status("rotated %d photos %s", j->changed, j->dir > 0 ? "right" : "left");
        cache_clear(A.cache);
        if (A.thumbs)
            thumbs_reset(A.thumbs);
        gtk_widget_queue_draw(A.grid_area);
    }
    else if (j->kind == JOB_RATE) {
        if (j->failed)
            status("%d photos changed, %d FAILED", j->changed, j->failed);
        else
            status("%d of %ld selected photos changed", j->changed, j->total);
        if (A.cur >= 0 && !A.rate_dirty) {
            A.rating = info_rating(A.pl->paths[A.cur]);
            gtk_widget_queue_draw(A.btn_rate);
        }
        gtk_widget_queue_draw(A.grid_area);
    }
    else if (j->kind == JOB_SET) {
        A.set_jobs--;
        if (g_atomic_int_get(&j->cancel))
            status("stopped early: %d of %ld photos changed", j->changed, j->total);
        else if (j->failed)
            status("%d photos changed, %d FAILED", j->changed, j->failed);
        else
            status("%d of %ld selected photos changed", j->changed, j->total);
        for (guint i = 0; i < j->adds->len; i++)
            suggest_new(j->adds->pdata[i]);
        tagcache_clear();
        if (A.cur >= 0 && !A.dirty && !A.meta_dirty && !A.rate_dirty)
            load_photo_data(A.cur);
        refresh_tag_ui();
        selection_changed();
    }
    else if (g_atomic_int_get(&j->cancel)) {
        status("edit of \"%s\" stopped early: %d photos changed; run it again to finish", j->old, j->changed);
    }
    else if (j->failed) {
        status("\"%s\" → \"%s\": %d photos changed, %d FAILED", j->old, j->new_name, j->changed, j->failed);
    }
    else {
        status("\"%s\" → \"%s\": %d photos changed", j->old, j->new_name, j->changed);
        tagcache_clear();
    }
    if (j->kind == JOB_RENAME) { /* the files are final: show them as they are on disk */
        if (A.cur >= 0 && !A.dirty && !A.meta_dirty && !A.rate_dirty)
            load_photo_data(A.cur);
        refresh_tag_ui();
        if (set_mode())
            selection_changed();
    }
    job_free(j);
}

/* Rename inside a plain tag array (orig/undo snapshots), carrying descendants, deduping. */
static void remap_array(GPtrArray* a, const char* oldname, const char* newname) {
    if (!a)
        return;
    for (guint i = 0; i < a->len; i++) {
        const char* t    = a->pdata[i];
        const char* rest = tag_same(t, oldname) ? "" : tag_under(t, oldname);
        if (!rest)
            continue;
        char* nn = g_strconcat(newname, rest, NULL);
        g_free(a->pdata[i]);
        a->pdata[i] = nn;
    }
    for (guint i = 0; i < a->len; i++)
        for (guint j = i + 1; j < a->len;)
            if (tag_same(a->pdata[i], a->pdata[j]))
                g_ptr_array_remove_index(a, j);
            else
                j++;
}

/* Rename \"oldname\" to \"newname\" in every photo, in the background. */
static void start_rename(const char* oldname, const char* newname) {
    if (ro_refuse())
        return;
    flush();

    tagcache_clear();
    RenameRec rr = {g_strdup(oldname), g_strdup(newname), ++A.rename_gen};
    g_array_append_val(A.renames, rr);
    if (apply_renames(rr.gen - 1)) {
        A.dirty = TRUE;
        flush();
    }
    A.loaded_gen = A.rename_gen;
    {
        GPtrArray* names = vocab_sorted(-1);
        for (guint i = 0; i < names->len; i++) {
            const char* t    = names->pdata[i];
            const char* rest = tag_same(t, oldname) ? "" : tag_under(t, oldname);
            if (!rest)
                continue;
            char* nn = g_strconcat(newname, rest, NULL);
            vocab_rename(t, nn);
            g_free(nn);
        }
        g_ptr_array_free(names, TRUE);
    }
    build_suggestions();
    remap_array(A.orig_tags, oldname, newname);
    remap_array(A.undo_tags, oldname, newname);
    refresh_tag_ui(); /* the chips and groups on screen show the new names at once */
    if (set_mode())
        selection_changed();

    Job* j      = g_new0(Job, 1);
    j->kind     = JOB_RENAME;
    j->gen      = rr.gen;
    j->old      = g_strdup(oldname);
    j->new_name = g_strdup(newname);
    j->desc     = g_strdup_printf("rename tag \"%s\" → \"%s\" in all photos", oldname, newname);
    A.renames_pending++;
    queue_add(j);
}

/*
 *  -- Operations queue --
 */

/* Is anything running or waiting? */
static gboolean queue_busy(void) {
    return A.job || !g_queue_is_empty(A.queue);
}

/* Why the first waiting job has not started, or NULL. */
static const char* queue_blocked(void) {
    Job* h = g_queue_peek_head(A.queue);
    if (!h || A.job)
        return NULL;
    if (A.restoring)
        return "waits for the restore to finish";
    if (h->kind == JOB_DELETE && !g_atomic_int_get(&A.scan_done))
        return "waits for indexing to finish";
    return NULL;
}

/* Start the next job if nothing runs. */
static void queue_pump(void) {
    if (A.job || g_queue_is_empty(A.queue) || queue_blocked())
        return;
    Job* j = g_queue_pop_head(A.queue);
    A.queue_gen++;
    if (j->kind == JOB_RENAME) { /* the photos that carry the tag, as the list is now */
        j->paths = g_ptr_array_new_with_free_func(g_free);
        for (size_t i = 0; i < A.pl->n; i++)
            if (info_may_have_tag(A.pl->paths[i], j->old))
                g_ptr_array_add(j->paths, g_strdup(A.pl->paths[i]));
        j->total = j->paths->len;
    }
    A.job = j;
    j->th = g_thread_new("job",
                         j->kind == JOB_DELETE   ? delete_thread
                         : j->kind == JOB_MOVE   ? move_thread
                         : j->kind == JOB_IMPORT ? import_thread
                                                 : job_thread,
                         j);
    status("%s…", j->desc);
}

/* Queue an operation; it starts at once when nothing else is running. */
static void queue_add(Job* j) {
    g_queue_push_tail(A.queue, j);
    A.queue_gen++;
    queue_pump();
    if (A.job != j)
        status("queued: %s  (%u waiting)", j->desc, g_queue_get_length(A.queue));
}

/* Take a waiting job off the queue (not renames: the new name is already in use on screen). */
static gboolean queue_cancel(Job* j) {
    if (j->kind == JOB_RENAME || !g_queue_remove(A.queue, j))
        return FALSE;
    if (j->kind == JOB_DELETE) {
        for (guint k = 0; k < j->paths->len; k++)
            g_hash_table_remove(A.pending_del, j->paths->pdata[k]);
        update_name_label();
        gtk_widget_queue_draw(A.canvas);
        gtk_widget_queue_draw(A.grid_area);
    }
    else if (j->kind == JOB_SET)
        A.set_jobs--;
    status("cancelled: %s", j->desc);
    job_free(j);
    A.queue_gen++;
    return TRUE;
}

/* Drop everything still waiting (quit now). Returns how many were dropped. */
static guint queue_drop_all(void) {
    guint n = 0;
    Job*  j;
    while ((j = g_queue_pop_head(A.queue))) {
        if (j->kind == JOB_DELETE)
            for (guint k = 0; k < j->paths->len; k++)
                g_hash_table_remove(A.pending_del, j->paths->pdata[k]);
        else if (j->kind == JOB_SET)
            A.set_jobs--;
        else if (j->kind == JOB_RENAME)
            A.renames_pending--;
        job_free(j);
        n++;
    }
    A.queue_gen++;
    return n;
}

/* Progress text of the running job. */
static char* job_progress(void) {
    if (!A.job)
        return g_strdup("");
    return g_strdup_printf("%s: %d / %ld", A.job->desc, g_atomic_int_get(&A.job->done), A.job->total);
}

/* A Cancel button in the queue window. */
static void on_queue_cancel(GtkButton* b, gpointer j) {
    queue_cancel(j);
}

/* Fill the queue window. */
static void queue_dlg_fill(void) {
    if (!A.queue_dlg)
        return;
    A.queue_dlg_gen = A.queue_gen;
    GList* l        = gtk_container_get_children(GTK_CONTAINER(A.queue_box));
    for (GList* i = l; i; i = i->next)
        gtk_widget_destroy(i->data);
    g_list_free(l);
    A.queue_prog = NULL;
    if (!queue_busy()) {
        GtkWidget* e = gtk_label_new("Nothing queued.");
        gtk_widget_set_halign(e, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(A.queue_box), e, FALSE, FALSE, 0);
    }
    if (A.job) {
        GtkWidget* h = gtk_label_new("Running");
        gtk_style_context_add_class(gtk_widget_get_style_context(h), "head");
        gtk_widget_set_halign(h, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(A.queue_box), h, FALSE, FALSE, 0);
        char* t      = job_progress();
        A.queue_prog = gtk_label_new(t);
        g_free(t);
        gtk_widget_set_halign(A.queue_prog, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(A.queue_box), A.queue_prog, FALSE, FALSE, 0);
    }
    if (!g_queue_is_empty(A.queue)) {
        GtkWidget* h = gtk_label_new("Waiting, in order");
        gtk_style_context_add_class(gtk_widget_get_style_context(h), "head");
        gtk_widget_set_halign(h, GTK_ALIGN_START);
        gtk_box_pack_start(GTK_BOX(A.queue_box), h, FALSE, FALSE, 0);
        int k = 0;
        for (GList* i = A.queue->head; i; i = i->next, k++) {
            Job*        j   = i->data;
            GtkWidget*  row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
            const char* why = k == 0 ? queue_blocked() : NULL;
            char*       t   = g_strdup_printf("%d.  %s%s%s", k + 1, j->desc, why ? "  \u2014 " : "", why ? why : "");
            GtkWidget*  lab = gtk_label_new(t);
            g_free(t);
            gtk_label_set_xalign(GTK_LABEL(lab), 0);
            gtk_label_set_line_wrap(GTK_LABEL(lab), TRUE);
            gtk_box_pack_start(GTK_BOX(row), lab, TRUE, TRUE, 0);
            if (j->kind != JOB_RENAME) {
                GtkWidget* c = gtk_button_new_with_label("Cancel");
                gtk_style_context_add_class(gtk_widget_get_style_context(c), "tiny");
                g_signal_connect(c, "clicked", G_CALLBACK(on_queue_cancel), j);
                gtk_box_pack_end(GTK_BOX(row), c, FALSE, FALSE, 0);
            }
            else
                gtk_widget_set_tooltip_text(lab,
                                            "A queued tag rename cannot be cancelled: the new name is already in use");
            gtk_box_pack_start(GTK_BOX(A.queue_box), row, FALSE, FALSE, 0);
        }
    }
    gtk_widget_show_all(A.queue_box);
}

/* The queue window was closed. */
static void on_queue_dlg_destroy(GtkWidget* w, gpointer d) {
    A.queue_dlg  = NULL;
    A.queue_prog = NULL;
}

/* Open (or raise) the queue window: what runs and what waits. */
static void queue_dialog(void) {
    if (A.queue_dlg) {
        gtk_window_present(GTK_WINDOW(A.queue_dlg));
        return;
    }
    A.queue_dlg =
        gtk_dialog_new_with_buttons("qtag: operations queue", GTK_WINDOW(A.win), 0, "Close", GTK_RESPONSE_CLOSE, NULL);
    gtk_window_set_default_size(GTK_WINDOW(A.queue_dlg), 520, 220);
    GtkWidget* ca = gtk_dialog_get_content_area(GTK_DIALOG(A.queue_dlg));
    gtk_container_set_border_width(GTK_CONTAINER(ca), 10);
    GtkWidget* sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(sc), 160);
    A.queue_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_add(GTK_CONTAINER(sc), A.queue_box);
    gtk_box_pack_start(GTK_BOX(ca), sc, TRUE, TRUE, 0);
    g_signal_connect(A.queue_dlg, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    g_signal_connect(A.queue_dlg, "destroy", G_CALLBACK(on_queue_dlg_destroy), NULL);
    queue_dlg_fill();
    gtk_widget_show_all(A.queue_dlg);
}

/* Status bar: queue depth, and the window kept current. */
static void queue_ui(void) {
    guint n = (A.job ? 1 : 0) + g_queue_get_length(A.queue);
    if (A.btn_queue) {
        char* t = g_strdup_printf("queue: %u", n);
        gtk_button_set_label(GTK_BUTTON(A.btn_queue), t);
        g_free(t);
        gtk_widget_set_visible(A.btn_queue, n > 0);
    }
    if (A.queue_dlg && A.queue_dlg_gen != A.queue_gen)
        queue_dlg_fill();
    else if (A.queue_prog) {
        char* t = job_progress();
        gtk_label_set_text(GTK_LABEL(A.queue_prog), t);
        g_free(t);
    }
}

/* Write the state file if the photo or the view changed since it was last written. */
static void state_remember(void) {
    if (A.save_state && !A.read_only && A.gsize != A.state_gsize) {
        state_set_int("grid-size", A.gsize);
        A.state_gsize = A.gsize;
    }
    if (!A.save_state || A.read_only || A.cur < 0 || A.cur >= (long)A.pl->n)
        return;
    const char* p   = A.pl->paths[A.cur];
    const char* rel = !strncmp(p, A.root, A.rootlen) && p[A.rootlen] == '/' ? p + A.rootlen + 1 : NULL;
    if (!rel || (A.state_photo && !strcmp(A.state_photo, rel) && A.state_grid == A.grid_mode))
        return;
    state_save(A.root, rel, A.grid_mode);
    g_free(A.state_photo);
    A.state_photo = g_strdup(rel);
    A.state_grid  = A.grid_mode;
}

/* Every few seconds: remember where you are, so a crash or a kill loses little. */
static gboolean state_tick(gpointer d) {
    state_remember();
    return G_SOURCE_CONTINUE;
}

/* Stop background work, save the cache, leave. */
static void do_quit(void) {
    player_stop(A.player);
    flush();
    state_remember();
    g_atomic_int_set(&A.scan_cancel, 1);
    if (A.scan_thr) {
        g_thread_join(A.scan_thr);
        A.scan_thr = NULL;
    }
    save_cache_ui();
    gtk_main_quit();
}

/* Quit now: the running operation finishes, the waiting ones are dropped. Returns how many were dropped. */
static guint quit_now(void) {
    guint n        = queue_drop_all();
    A.quit_pending = TRUE;
    if (!A.job)
        do_quit();
    return n;
}

/* Quit dialog buttons: 1 don't quit, 2 quit now. Closing the window means don't quit. */
static void on_quit_response(GtkDialog* dlg, int resp, gpointer d) {
    if (resp == 2) {
        gtk_widget_set_sensitive(gtk_dialog_get_widget_for_response(dlg, 2), FALSE);
        quit_now();
        return;
    }
    A.quit_pending = FALSE;
    gtk_widget_destroy(A.quit_dlg);
    A.quit_dlg = NULL;
    status("not quitting");
}

/* SIGHUP, SIGINT, SIGTERM: quit now (the running operation finishes first). A second one exits at once. */
static gboolean on_signal(gpointer d) {
    int         sig  = GPOINTER_TO_INT(d);
    const char* name = sig == SIGHUP ? "SIGHUP" : sig == SIGINT ? "SIGINT" : "SIGTERM";
    if (A.sigs++) {
        printf("qtag: %s again: exiting now\n", name);
        fflush(stdout);
        _exit(128 + sig);
    }
    guint waiting = g_queue_get_length(A.queue);
    if (A.job) {
        char* p = job_progress();
        printf("qtag: caught %s: finishing the current operation (%s); %u queued operation%s will not be processed\n",
               name,
               p,
               waiting,
               waiting == 1 ? "" : "s");
        g_free(p);
    }
    else
        printf("qtag: caught %s: no operation running; %u queued operation%s will not be processed; quitting\n",
               name,
               waiting,
               waiting == 1 ? "" : "s");
    fflush(stdout);
    flush();
    quit_now();
    return G_SOURCE_CONTINUE;
}

/* Leave; with operations queued, wait for them in a dialog (Don't quit / Quit now). */
static void request_quit(void) {
    if (A.restoring) {
        status("wait for the restore to finish");
        return;
    }
    flush();
    if (queue_busy()) {
        if (A.quit_dlg) {
            gtk_window_present(GTK_WINDOW(A.quit_dlg));
            return;
        }
        A.quit_pending = TRUE; /* waiting is the default: qtag quits as soon as the queue is empty */
        A.quit_dlg     = gtk_dialog_new_with_buttons("qtag: operations still queued",
                                                 GTK_WINDOW(A.win),
                                                 GTK_DIALOG_MODAL,
                                                 "Don't quit",
                                                 1,
                                                 "Quit now",
                                                 2,
                                                 NULL);
        A.quit_lbl     = gtk_label_new("");
        gtk_container_set_border_width(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(A.quit_dlg))), 12);
        gtk_container_add(GTK_CONTAINER(gtk_dialog_get_content_area(GTK_DIALOG(A.quit_dlg))), A.quit_lbl);
        g_signal_connect(A.quit_dlg, "response", G_CALLBACK(on_quit_response), NULL);
        gtk_widget_show_all(A.quit_dlg);
        return;
    }
    do_quit();
}

/* A click that nothing else took (the window's background, a label, an empty part of a bar): keyboard focus
 * leaves a text box and goes back to the photo or grid, so the single-key shortcuts work again. */
static gboolean on_win_press(GtkWidget* w, GdkEventButton* e, gpointer d) {
    GtkWidget* f       = gtk_window_get_focus(GTK_WINDOW(A.win));
    GtkWidget* hit     = gtk_get_event_widget((GdkEvent*)e);
    GtkWidget* boxes[] = {A.comment_view, A.date_entry, A.entry, A.fentry};
    if (!f)
        return FALSE;
    if (hit && A.pop && (hit == A.pop || gtk_widget_is_ancestor(hit, A.pop)))
        return FALSE; /* a click in the tag drop-down: its row is being picked, the box keeps the focus */
    for (guint i = 0; i < G_N_ELEMENTS(boxes); i++)
        if (boxes[i] && hit && (hit == boxes[i] || gtk_widget_is_ancestor(hit, boxes[i])))
            return FALSE; /* the click was in a text box: it keeps (or takes) the focus */
    for (guint i = 0; i < G_N_ELEMENTS(boxes); i++)
        if (f == boxes[i])
            focus_main();
    return FALSE;
}

/* Window close button. */
static gboolean on_delete(GtkWidget* w, GdkEvent* e, gpointer d) {
    request_quit();
    return TRUE;
}

/* UI timer: progress text, edit-job completion, suggestions once there is something to show. */
static gboolean tick(gpointer d) {
    static int built_early = 0;
    static int built_final = 0;
    char*      s;

    if (A.job && g_atomic_int_get(&A.job->finished))
        job_finish();
    queue_pump();
    queue_ui();
    if (A.quit_pending && !queue_busy()) {
        do_quit();
        return G_SOURCE_REMOVE;
    }
    if (A.quit_dlg) {
        char*       p   = job_progress();
        guint       w   = g_queue_get_length(A.queue);
        const char* why = queue_blocked();
        char*       t   = g_strdup_printf(
            "%s%s%u more waiting%s%s%s.\n"
                    "qtag quits as soon as the queue is empty.",
            p,
            *p ? "\n" : "",
            w,
            why ? " (" : "",
            why ? why : "",
            why ? ")" : "");
        gtk_label_set_text(GTK_LABEL(A.quit_lbl), t);
        g_free(t);
        g_free(p);
    }
    if (A.job) {
        char* p = job_progress();
        guint w = g_queue_get_length(A.queue);
        s       = w ? g_strdup_printf("%s  \u00B7  %u waiting", p, w) : g_strdup(p);
        g_free(p);
        gtk_label_set_text(GTK_LABEL(A.lbl_scan), s);
        g_free(s);
        return G_SOURCE_CONTINUE;
    }

    if (g_atomic_int_get(&A.scan_done) && !A.index_applied) {
        A.index_applied = TRUE;
        save_cache_ui();
        status("indexed %zu photos: %d read from the files, the rest from the index file",
               A.pl->n,
               g_atomic_int_get(&A.scan_read));
        if (A.date_sort || filter_on() || !A.show_hidden) {
            A.filt_dirty = TRUE;
            regroup();
            if (A.grid_mode && filter_on())
                grid_fix_cursor();
            filter_count();
        }
    }
    int pos = g_atomic_int_get(&A.scan_pos);
    int nt  = vocab_used();
    if (g_atomic_int_get(&A.scan_done)) {
        if (!built_final) {
            built_final = 1;
            build_suggestions();
        }
        s = g_strdup_printf("%zu photos indexed  \u00B7  %d tag%s cached", A.pl->n, nt, nt == 1 ? "" : "s");
    }
    else {
        s = g_strdup_printf("indexing %d / %zu (%d read from files)  \u00B7  %d tag%s so far\u2026",
                            pos,
                            A.pl->n,
                            g_atomic_int_get(&A.scan_read),
                            nt,
                            nt == 1 ? "" : "s");
        if (!built_early && pos > 300) {
            built_early = 1;
            build_suggestions();
        }
    }
    if (A.date_sort && A.grid_mode && !g_atomic_int_get(&A.scan_done)) {
        char* t = g_strdup_printf("The grid groups by date when indexing is done  \u00B7  %s", s);
        g_free(s);
        s = t;
    }
    gtk_label_set_text(GTK_LABEL(A.lbl_scan), s);
    g_free(s);
    return G_SOURCE_CONTINUE;
}

/* First paint: choose the starting photo once the canvas has a size. */
static gboolean first_show(gpointer start) {
    if (gtk_widget_get_allocated_width(A.canvas) < 50)
        return G_SOURCE_CONTINUE;
    gtk_widget_grab_focus(A.canvas);
    long s0 = GPOINTER_TO_SIZE(start);
    long s  = shown_near(s0); /* the photo to start on may be hidden */
    show_photo(s >= 0 ? s : s0);
    if (A.start_grid)
        set_grid_mode(TRUE);
    if (s < 0)
        hidden_sync(NULL);
    if (A.cfg_warning)
        g_idle_add(cfg_warning_idle, NULL);
    return G_SOURCE_REMOVE;
}

/* A line between sections of the tag panel; thick makes it stand out more. */
static GtkWidget* divider(gboolean thick) {
    GtkWidget* d = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    if (thick)
        gtk_style_context_add_class(gtk_widget_get_style_context(d), "thick");
    gtk_widget_set_margin_top(d, 4);
    gtk_widget_set_margin_bottom(d, 4);
    return d;
}

/* Section heading label. */
static GtkWidget* heading(const char* t) {
    GtkWidget* l = gtk_label_new(t);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_halign(l, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(l), "head");
    return l;
}

/* A bar of button groups that wraps onto more rows when the window is narrow. */
static GtkWidget* wrap_bar(void) {
    GtkWidget* f = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(f), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(f), FALSE);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(f), 1);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(f), 3);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(f), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(f), 2);
    gtk_widget_set_can_focus(f, FALSE);
    return f;
}

/* Add a group to a wrap_bar, aligned within its share of the row (it takes spare room when expand). */
static void wrap_add(GtkWidget* bar, GtkWidget* group, GtkAlign align, gboolean expand) {
    gtk_container_add(GTK_CONTAINER(bar), group);
    GtkWidget* c = gtk_widget_get_parent(group);
    gtk_widget_set_can_focus(c, FALSE);
    gtk_widget_set_halign(c, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(c, expand);
    gtk_widget_set_halign(group, align);
}

/* A flow box for chips or suggestion buttons. */
static GtkWidget* flow(void) {
    GtkWidget* f = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(f), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(f), FALSE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(f), 3);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(f), 2);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(f), 12);
    gtk_widget_set_can_focus(f, FALSE);
    gtk_widget_set_valign(f, GTK_ALIGN_START);
    return f;
}

/* Rebuild the tag groups for a new column count. */
static gboolean recolumn_idle(gpointer d) {
    layout_chips();
    layout_sug();
    return G_SOURCE_REMOVE;
}

/* The panel was resized: as many tag columns as fit (at least MINCOLS). */
static void on_sug_size(GtkWidget* w, GdkRectangle* r, gpointer d) {
    int n = r->width / COLW;
    if (n < MINCOLS)
        n = MINCOLS;
    if (n > 8)
        n = 8;
    int cc = r->width / (COLW * 3 / 2);
    cc     = cc < 2 ? 2 : cc > 6 ? 6 : cc;
    if (n != A.ncols || cc != A.ccols) {
        A.ncols = n;
        A.ccols = cc;
        g_idle_add(recolumn_idle, NULL);
    }
}

/* Look and feel. */
static void load_css(void) {
    static const char css[] =
        "button.chip, button.sug, button.grp { min-height: 0; min-width: 0; margin: 0; }"
        ".chip { background: #2f6fb0; color: #fff; border-radius: 10px; padding: 0 7px; }"
        ".chip:hover { background: #c0392b; }"
        ".chip.ro:hover { background: #2f6fb0; }"
        ".chip.part.ro:hover { background: #b8751f; }"
        ".chip.warn { background: #b8751f; border: 2px dashed rgba(255,255,255,0.35); }"
        ".sug { border-radius: 10px; padding: 0 6px; }"
        ".sug:checked { background: #2f6fb0; color: #fff; }"
        "paned > separator { background-image: none; background-color: #c9ced6; min-width: 6px; min-height: 6px; }"
        "paned > separator:hover { background-color: #2f6fb0; }"
        "button.chip:focus, button.sug:focus, button.grp:focus, button.tiny:focus { outline-color: #f5a623; "
        "outline-style: solid; outline-width: 2px; outline-offset: 1px; }"
        "button.tiny.zoomed { background: #f0d29a; }"
        "button.why.on { background: #2f6fb0; }"
        "button.why.part { background: #b8751f; }"
        ".danger { color: #c0392b; }"
        ".danger:disabled, .head:disabled, .dim:disabled { opacity: 0.45; }"
        "separator.thick { min-height: 4px; background-color: rgba(128, 128, 128, 0.55); border: none; }"
        ".paneltab { min-height: 0; min-width: 0; padding: 14px 3px; margin: 0; border-radius: 6px 0 0 6px; "
        "background: #d6d6d6; }"
        ".paneltab-h { min-height: 0; min-width: 0; padding: 1px 16px; margin: 0; border-radius: 0 0 6px 6px; "
        "background: #d6d6d6; }"
        ".paneltab-h:hover { background: #b9c9dd; }"
        ".paneltab:hover { background: #b9c9dd; }"
        ".chip.part { background: #b8751f; }"
        ".sug.part { background: #f0d29a; color: #222; }"
        ".grp { background: none; border: none; box-shadow: none; font-weight: bold; color: #666; padding: 0 2px; }"
        ".grp:hover { color: #2f6fb0; }"
        "entry.bad { border-color: #c0392b; color: #c0392b; }"
        ".head { font-weight: bold; color: #888; margin-top: 4px; }"
        ".dim { color: #888; }"
        ".big { font-size: 14px; font-weight: bold; }"
        ".tiny { min-height: 0; min-width: 0; padding: 0 6px; }"
        ".bar { padding: 2px 6px; }";
    GtkCssProvider* p = gtk_css_provider_new();
    gtk_css_provider_load_from_data(p, css, -1, NULL);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
                                              GTK_STYLE_PROVIDER(p),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

/* Build the window and run. */
int ui_run(PhotoList*  pl,
           long        start,
           const char* cache_path,
           const char* root,
           int         whole,
           Policy*     policy,
           const char* policy_path,
           Naming*     naming,
           const char* cfg_warning,
           int         read_only,
           int         start_grid,
           int         save_state) {
    memset(&A, 0, sizeof A);
    A.naming      = naming;
    A.cfg_warning = cfg_warning;
    moved         = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    A.read_only   = read_only;
    A.start_grid  = start_grid;
    A.save_state  = save_state && !read_only;
    A.pl          = pl;
    A.cur         = -1;
    A.cache_path  = cache_path;
    A.root        = root;
    A.rootlen     = strlen(root);
    A.whole       = whole;
    A.policy      = policy;
    A.policy_path = policy_path;
    A.tags        = g_ptr_array_new_with_free_func(g_free);
    A.renames     = g_array_new(FALSE, TRUE, sizeof(RenameRec));
    A.ncols       = MINCOLS;
    A.ccols       = 2;
    A.trashed     = g_ptr_array_new();
    A.gsize       = 140;
    if (A.save_state) {
        int g   = state_get_int("grid-size", 140);
        A.gsize = g < 64 ? 64 : g > 512 ? 512 : g;
    }
    A.show_hidden = A.save_state && state_get_flag("show-hidden", 0);
    A.filt_dirty  = TRUE;
    A.state_gsize = A.gsize;
    A.anchor      = -1;
    A.drag_idx    = -1;
    A.drag_icon   = -1;
    A.sel         = g_malloc0(pl->n);
    A.info        = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, info_free);
    g_mutex_init(&A.info_lock);
    A.filt        = g_ptr_array_new_with_free_func(g_free);
    A.recent      = g_ptr_array_new_with_free_func(g_free);
    A.queue       = g_queue_new();
    A.fixed       = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    A.pending_del = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    A.rec_cur     = -2;
    A.date_sort   = TRUE;
    tagcache      = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, (GDestroyNotify)g_ptr_array_unref);
    A.collapsed   = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    A.cache       = cache_new(pl);
    if (cache_path) {
        int bad = 0;
        A.irows = index_load(cache_path, &bad);
        if (bad)
            fprintf(stderr, "qtag: %s: %d malformed line(s) ignored\n", cache_path, bad);
    }
    if (A.irows) { /* tag names for completion at once; counts come from the scan */
        GHashTableIter it;
        gpointer       k;
        gpointer       v;
        g_hash_table_iter_init(&it, A.irows);
        while (g_hash_table_iter_next(&it, &k, &v))
            for (char** t = ((IndexRow*)v)->tags; *t; t++)
                vocab_touch(*t);
    }
    load_css();

    A.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(A.win), A.read_only ? "qtag " QTAG_VERSION " (read-only)" : "qtag " QTAG_VERSION);
    gtk_window_set_default_size(GTK_WINDOW(A.win), 1400, 900);
    g_signal_connect(A.win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    drop_target(A.win);
    g_signal_connect(A.win, "delete-event", G_CALLBACK(on_delete), NULL);
    g_signal_connect(A.win, "key-press-event", G_CALLBACK(on_key), NULL);
    gtk_widget_add_events(A.win, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(A.win, "button-press-event", G_CALLBACK(on_win_press), NULL);
    gtk_widget_set_size_request(A.win, 640, -1); /* the narrowest window; the panels wrap to fit */

    GtkWidget* outer = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    A.paned          = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
    GtkWidget* paned = A.paned;
    gtk_widget_set_can_focus(paned, FALSE);
    gtk_paned_set_wide_handle(GTK_PANED(paned), TRUE);
    gtk_container_add(GTK_CONTAINER(A.win), outer);
    gtk_box_pack_start(GTK_BOX(outer), paned, TRUE, TRUE, 0);

    /* left: file name bar, image or grid, buttons */
    GtkWidget* left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    GtkWidget* top  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(top), 3);
    A.lbl_file = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(A.lbl_file), PANGO_ELLIPSIZE_START);
    gtk_widget_set_halign(A.lbl_file, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.lbl_file), "big");
    GtkWidget* bcopy = nofocus(gtk_button_new_with_label("⧉"));
    gtk_widget_set_tooltip_text(bcopy, "Copy the name shown (full path when shown, else file name)");
    gtk_style_context_add_class(gtk_widget_get_style_context(bcopy), "tiny");
    g_signal_connect(bcopy, "clicked", G_CALLBACK(on_copy_name), NULL);
    A.btn_path = nofocus(gtk_toggle_button_new_with_label("/.../..."));
    gtk_widget_set_tooltip_text(A.btn_path, "Show the full path instead of the file name");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_path), "tiny");
    g_signal_connect(A.btn_path, "toggled", G_CALLBACK(on_toggle_path), NULL);
    A.btn_grid = nofocus(gtk_toggle_button_new_with_label("▦ grid"));
    gtk_widget_set_tooltip_text(A.btn_grid, "Thumbnail grid  (g)");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_grid), "tiny");
    g_signal_connect(A.btn_grid, "toggled", G_CALLBACK(on_btn_grid), NULL);
    A.btn_hidden = nofocus(gtk_toggle_button_new_with_label("hidden"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(A.btn_hidden), A.show_hidden);
    gtk_widget_set_tooltip_text(A.btn_hidden,
                                "Show hidden photos too: the ones tagged Hide, or Hide/anything  (Ctrl+H)");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_hidden), "tiny");
    g_signal_connect(A.btn_hidden, "toggled", G_CALLBACK(on_hidden), NULL);
    gtk_box_pack_start(GTK_BOX(top), A.lbl_file, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(top), A.btn_grid, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), A.btn_hidden, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), gtk_label_new("      "), FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), bcopy, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), A.btn_path, FALSE, FALSE, 0);
    A.lbl_lib = gtk_label_new(root);
    gtk_label_set_ellipsize(GTK_LABEL(A.lbl_lib), PANGO_ELLIPSIZE_START);
    gtk_label_set_max_width_chars(GTK_LABEL(A.lbl_lib), 48);
    gtk_label_set_xalign(GTK_LABEL(A.lbl_lib), 1);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.lbl_lib), "dim");
    {
        char* tip = g_strdup_printf(whole ? "The library: %s"
                                          : "The library: %s\n"
                                            "(this session shows only part of it: %zu photos)",
                                    root,
                                    pl->n);
        gtk_widget_set_tooltip_text(A.lbl_lib, tip);
        g_free(tip);
    }
    gtk_box_pack_end(GTK_BOX(top), A.lbl_lib, FALSE, FALSE, 8);
    gtk_box_pack_start(GTK_BOX(left), top, FALSE, FALSE, 0);

    A.canvas = gtk_drawing_area_new();
    gtk_widget_set_can_focus(A.canvas, TRUE);
    gtk_widget_add_events(A.canvas,
                          GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                              GDK_POINTER_MOTION_MASK);
    g_signal_connect(A.canvas, "draw", G_CALLBACK(on_draw), NULL);
    g_signal_connect(A.canvas, "size-allocate", G_CALLBACK(on_size), NULL);
    g_signal_connect(A.canvas, "scroll-event", G_CALLBACK(on_scroll), NULL);
    g_signal_connect(A.canvas, "button-press-event", G_CALLBACK(on_press), NULL);
    g_signal_connect(A.canvas, "button-release-event", G_CALLBACK(on_release), NULL);
    g_signal_connect(A.canvas, "motion-notify-event", G_CALLBACK(on_motion), NULL);
    g_signal_connect(A.canvas, "drag-data-get", G_CALLBACK(on_drag_data_get), NULL);
    g_signal_connect(A.canvas, "drag-begin", G_CALLBACK(on_drag_begin), NULL);
    g_signal_connect(A.canvas, "drag-end", G_CALLBACK(on_drag_end), NULL);
    g_signal_connect(A.canvas, "drag-failed", G_CALLBACK(on_drag_failed), NULL);
    A.stack = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(A.stack), A.canvas, "single");
    A.player = player_new(player_msg);
    if (A.player)
        gtk_stack_add_named(GTK_STACK(A.stack), player_widget(A.player), "video");
    GtkWidget* gbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    A.grid_area     = gtk_drawing_area_new();
    gtk_widget_set_can_focus(A.grid_area, TRUE);
    gtk_widget_add_events(A.grid_area,
                          GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK |
                              GDK_BUTTON1_MOTION_MASK);
    g_signal_connect(A.grid_area, "draw", G_CALLBACK(on_grid_draw), NULL);
    g_signal_connect(A.grid_area, "size-allocate", G_CALLBACK(on_grid_size), NULL);
    g_signal_connect(A.grid_area, "scroll-event", G_CALLBACK(on_grid_scroll), NULL);
    g_signal_connect(A.grid_area, "button-press-event", G_CALLBACK(on_grid_press), NULL);
    g_signal_connect(A.grid_area, "button-release-event", G_CALLBACK(on_grid_release), NULL);
    g_signal_connect(A.grid_area, "motion-notify-event", G_CALLBACK(on_grid_motion), NULL);
    g_signal_connect(A.grid_area, "drag-data-get", G_CALLBACK(on_drag_data_get), NULL);
    g_signal_connect(A.grid_area, "drag-begin", G_CALLBACK(on_drag_begin), NULL);
    g_signal_connect(A.grid_area, "drag-end", G_CALLBACK(on_drag_end), NULL);
    g_signal_connect(A.grid_area, "drag-failed", G_CALLBACK(on_drag_failed), NULL);
    A.gadj = gtk_adjustment_new(0, 0, 1, 1, 1, 1);
    g_signal_connect_swapped(A.gadj, "value-changed", G_CALLBACK(gtk_widget_queue_draw), A.grid_area);
    gtk_box_pack_start(GTK_BOX(gbox), A.grid_area, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gbox), gtk_scrollbar_new(GTK_ORIENTATION_VERTICAL, A.gadj), FALSE, FALSE, 0);
    GtkWidget* gv  = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* fb  = wrap_bar();
    GtkWidget* fb1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6); /* label, box, chips */
    GtkWidget* fb2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6); /* count and buttons */
    gtk_container_set_border_width(GTK_CONTAINER(fb), 3);
    GtkWidget* fl = gtk_label_new("Filter");
    gtk_style_context_add_class(gtk_widget_get_style_context(fl), "head");
    g_object_ref_sink(fl); /* not shown: the box says what it is */
    g_object_unref(fl);
    A.fentry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(A.fentry), 10);
    gtk_entry_set_placeholder_text(GTK_ENTRY(A.fentry), "filter by tag  (f)");
    gtk_widget_set_tooltip_text(
        A.fentry,
        "Type a tag and press Enter to filter the grid by it; a parent such as People also "
        "matches People/anything. Backspace in the empty box removes the last chip, Esc leaves.");
    gtk_box_pack_start(GTK_BOX(fb1), A.fentry, FALSE, FALSE, 0);
    A.fchips        = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* fcsc = gtk_scrolled_window_new(NULL, NULL); /* many chips scroll instead of widening the window */
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(fcsc), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_width(GTK_SCROLLED_WINDOW(fcsc), TRUE);
    gtk_widget_set_can_focus(fcsc, FALSE);
    gtk_container_add(GTK_CONTAINER(fcsc), A.fchips);
    gtk_box_pack_start(GTK_BOX(fb1), fcsc, TRUE, TRUE, 0);
    GtkWidget* fclr = nofocus(gtk_button_new_with_label("Clear"));
    gtk_widget_set_tooltip_text(fclr, "Show all photos again  (x)");
    g_signal_connect_swapped(fclr, "clicked", G_CALLBACK(filter_clear), NULL);
    GtkWidget* fref = nofocus(gtk_button_new_with_label("\u21BB"));
    gtk_widget_set_tooltip_text(
        fref,
        "Apply the filter again: photos whose tags you changed since may drop out or come in  (r)");
    g_signal_connect_swapped(fref, "clicked", G_CALLBACK(filter_refresh), NULL);
    A.btn_fany = nofocus(gtk_toggle_button_new_with_label("all"));
    gtk_widget_set_tooltip_text(A.btn_fany, "Show photos with all of the filter tags, or with any of them  (a)");
    g_signal_connect(A.btn_fany, "toggled", G_CALLBACK(on_fany), NULL);
    A.btn_funt = nofocus(gtk_toggle_button_new_with_label("untagged"));
    gtk_widget_set_tooltip_text(A.btn_funt, "Photos with no tags at all  (u)");
    g_signal_connect(A.btn_funt, "toggled", G_CALLBACK(on_funt), NULL);
    A.btn_fkind = nofocus(gtk_button_new_with_label("stills + videos"));
    gtk_widget_set_tooltip_text(A.btn_fkind, "Show stills and videos, only stills, or only videos  (v)");
    g_signal_connect_swapped(A.btn_fkind, "clicked", G_CALLBACK(filter_kind_next), NULL);
    A.btn_frate = nofocus(gtk_button_new_with_label("any rating"));
    gtk_widget_set_tooltip_text(A.btn_frate,
                                "Show all photos, only the liked ones (\u2605), only the disliked ones, or all but "
                                "the disliked  (Shift+H)");
    g_signal_connect_swapped(A.btn_frate, "clicked", G_CALLBACK(filter_rate_next), NULL);
    A.fcount = gtk_label_new("");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.fcount), "dim");
    for (GtkWidget** w = (GtkWidget*[]){fclr, fref, A.btn_fany, A.btn_funt, A.btn_fkind, A.btn_frate, NULL}; *w; w++)
        gtk_style_context_add_class(gtk_widget_get_style_context(*w), "tiny");
    gtk_label_set_ellipsize(GTK_LABEL(A.fcount), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(fb2), A.fcount, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), A.btn_frate, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), A.btn_fkind, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), A.btn_funt, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), A.btn_fany, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), fref, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(fb2), fclr, FALSE, FALSE, 0);
    wrap_add(fb, fb1, GTK_ALIGN_FILL, TRUE);
    wrap_add(fb, fb2, GTK_ALIGN_END, FALSE);
    A.fhint = gtk_label_new(" ");
    gtk_label_set_xalign(GTK_LABEL(A.fhint), 0);
    gtk_label_set_ellipsize(GTK_LABEL(A.fhint), PANGO_ELLIPSIZE_END);
    gtk_widget_set_margin_start(A.fhint, 6);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.fhint), "dim");
    g_signal_connect(A.fentry, "changed", G_CALLBACK(on_entry_changed), NULL);
    g_signal_connect(A.fentry, "activate", G_CALLBACK(on_entry_activate), NULL);
    g_signal_connect(A.fentry, "focus-out-event", G_CALLBACK(on_entry_focus_out), NULL);
    g_signal_connect(A.fentry, "focus-in-event", G_CALLBACK(on_entry_focus_in), A.fhint);
    gtk_box_pack_start(GTK_BOX(gv), fb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gv), A.fhint, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gv), gbox, TRUE, TRUE, 0);
    gtk_stack_add_named(GTK_STACK(A.stack), gv, "grid");
    A.thumbs = thumbs_new(pl, grid_ready, NULL);
    gtk_box_pack_start(GTK_BOX(left), A.stack, TRUE, TRUE, 0);

    /* bottom row: position + size slider | Prev Next centred | Restore, Delete */
    GtkWidget* nav = wrap_bar();
    gtk_container_set_border_width(GTK_CONTAINER(nav), 3);
    GtkWidget* navl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    A.lbl_info      = gtk_label_new("");
    gtk_box_pack_start(GTK_BOX(navl), A.lbl_info, FALSE, FALSE, 0);
    A.btn_zoom = nofocus(gtk_button_new_with_label("100%"));
    gtk_widget_set_tooltip_text(A.btn_zoom, "Zoom: 100% is the whole image in the window. Click to reset  (f)");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_zoom), "tiny");
    g_signal_connect(A.btn_zoom, "clicked", G_CALLBACK(on_zoom_reset), NULL);
    gtk_box_pack_start(GTK_BOX(navl), A.btn_zoom, FALSE, FALSE, 0);
    A.rot_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    ro_dim(A.rot_box);
    A.btn_fix = nofocus(gtk_button_new_with_label("Fix"));
    gtk_widget_set_tooltip_text(A.btn_fix,
                                "Levels + white balance: stretch each colour channel to full range (more contrast, "
                                "colour cast removed). Shows a preview to accept or reject  (l)");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_fix), "tiny");
    g_signal_connect(A.btn_fix, "clicked", G_CALLBACK(on_fix_btn), NULL);
    gtk_box_pack_start(GTK_BOX(A.rot_box), A.btn_fix, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(navl), A.rot_box, FALSE, FALSE, 0);
    A.fix_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    {
        const char* fxl[3] = {"Accept  (Enter)", "Reject  (Esc)", "Compare  (l)"};
        GCallback   fc[3]  = {G_CALLBACK(fix_accept), G_CALLBACK(fix_reject), G_CALLBACK(fix_compare)};
        for (int i = 0; i < 3; i++) {
            GtkWidget* b = nofocus(gtk_button_new_with_label(fxl[i]));
            gtk_style_context_add_class(gtk_widget_get_style_context(b), "tiny");
            g_signal_connect_swapped(b, "clicked", fc[i], NULL);
            gtk_box_pack_start(GTK_BOX(A.fix_box), b, FALSE, FALSE, 0);
            gtk_widget_show(b);
        }
    }
    gtk_widget_set_no_show_all(A.fix_box, TRUE);
    gtk_box_pack_start(GTK_BOX(navl), A.fix_box, FALSE, FALSE, 0);
    A.grid_scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 64, 512, 8);
    gtk_scale_set_draw_value(GTK_SCALE(A.grid_scale), FALSE);
    gtk_range_set_value(GTK_RANGE(A.grid_scale), A.gsize);
    gtk_widget_set_size_request(A.grid_scale, 110, -1);
    gtk_widget_set_can_focus(A.grid_scale, FALSE);
    gtk_widget_set_tooltip_text(A.grid_scale, "Thumbnail size  (Ctrl+wheel, + -)");
    g_signal_connect(A.grid_scale, "value-changed", G_CALLBACK(on_gsize), NULL);
    gtk_widget_set_no_show_all(A.grid_scale, TRUE);
    gtk_box_pack_start(GTK_BOX(navl), A.grid_scale, FALSE, FALSE, 0);
    A.btn_sort = nofocus(gtk_button_new_with_label("by date \u2191"));
    gtk_widget_set_tooltip_text(A.btn_sort, "Grid order: by date oldest first, newest first, or by file name  (s)");
    gtk_label_set_width_chars(GTK_LABEL(gtk_bin_get_child(GTK_BIN(A.btn_sort))),
                              9); /* same width in all three states */
    g_signal_connect(A.btn_sort, "clicked", G_CALLBACK(on_btn_sort), NULL);
    gtk_widget_set_no_show_all(A.btn_sort, TRUE);
    gtk_box_pack_start(GTK_BOX(navl), A.btn_sort, FALSE, FALSE, 0);
    A.btn_tools = nofocus(gtk_button_new_with_label("Tools"));
    gtk_widget_set_tooltip_text(A.btn_tools,
                                "Check every photo's file name and folder against its date (the [naming] pattern), "
                                "then fix them");
    g_signal_connect_swapped(A.btn_tools, "clicked", G_CALLBACK(tools_dialog), NULL);
    gtk_widget_set_no_show_all(A.btn_tools, TRUE);
    gtk_box_pack_start(GTK_BOX(navl), A.btn_tools, FALSE, FALSE, 0);
    wrap_add(nav, navl, GTK_ALIGN_START, TRUE);
    GtkWidget* navc = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget* bp = A.btn_prev = nofocus(gtk_button_new_with_label("◀ Prev"));
    GtkWidget* bn = A.btn_next = nofocus(gtk_button_new_with_label("Next ▶"));
    g_signal_connect(bp, "clicked", G_CALLBACK(on_prev), NULL);
    g_signal_connect(bn, "clicked", G_CALLBACK(on_next), NULL);
    gtk_box_pack_start(GTK_BOX(navc), bp, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(navc), bn, FALSE, FALSE, 0);
    wrap_add(nav, navc, GTK_ALIGN_CENTER, TRUE);
    GtkWidget* navr = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    A.btn_restore   = nofocus(gtk_button_new_with_label("Restore (0)"));
    ro_dim(A.btn_restore);
    gtk_widget_set_tooltip_text(A.btn_restore, "Put back every photo deleted during this run");
    g_signal_connect_swapped(A.btn_restore, "clicked", G_CALLBACK(restore_photos), NULL);
    gtk_widget_set_sensitive(A.btn_restore, FALSE);
    A.btn_delete = nofocus(gtk_button_new_with_label("Delete"));
    ro_dim(A.btn_delete);
    gtk_widget_set_tooltip_text(A.btn_delete, "Move this photo (or the selected photos) to the Trash  (Delete key)");
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_delete), "danger");
    g_signal_connect_swapped(A.btn_delete, "clicked", G_CALLBACK(delete_photos), NULL);
    gtk_box_pack_start(GTK_BOX(navr), A.btn_restore, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(navr), A.btn_delete, FALSE, FALSE, 0);
    wrap_add(nav, navr, GTK_ALIGN_END, TRUE);
    gtk_box_pack_start(GTK_BOX(left), nav, FALSE, FALSE, 0);

    /* right: collapse tab on the divider, then tags pane over details pane */
    GtkWidget* right = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget* strip = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(strip), "tabstrip");
    A.tab_btn = nofocus(gtk_button_new_with_label("⋮"));
    gtk_style_context_add_class(gtk_widget_get_style_context(A.tab_btn), "paneltab");
    gtk_widget_set_tooltip_text(A.tab_btn, "Collapse the tag panel  (e)");
    gtk_widget_set_margin_start(A.tab_btn, 6); /* clear of the divider's own grab area */
    g_signal_connect(A.tab_btn, "clicked", G_CALLBACK(on_tab), NULL);
    gtk_box_pack_start(GTK_BOX(strip), gtk_label_new(""), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(strip), A.tab_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(strip), gtk_label_new(""), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(right), strip, FALSE, FALSE, 0);

    GtkWidget* vp = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_paned_set_wide_handle(GTK_PANED(vp), TRUE);
    A.panel = vp;
    gtk_widget_set_size_request(vp, 300, -1);
    A.panel_open = TRUE;
    gtk_box_pack_start(GTK_BOX(right), vp, TRUE, TRUE, 0);
    gtk_paned_pack1(GTK_PANED(paned), left, TRUE, FALSE);
    gtk_paned_pack2(GTK_PANED(paned), right, FALSE, FALSE);
    gtk_paned_set_position(GTK_PANED(paned), 1400 - PANEL_W - 24);

    GtkWidget* panel = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3); /* tags pane */
    gtk_container_set_border_width(GTK_CONTAINER(panel), 8);
    gtk_paned_pack1(GTK_PANED(vp), panel, TRUE, FALSE);

    GtkWidget* hrow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    A.lbl_tags_head = heading("TAGS ON THIS PHOTO");
    gtk_box_pack_start(GTK_BOX(hrow), A.lbl_tags_head, TRUE, TRUE, 0);
    A.btn_reset = focusable(gtk_button_new_with_label("Reset"));
    A.btn_undo  = focusable(gtk_button_new_with_label("Undo"));
    A.btn_clear = focusable(gtk_button_new_with_label("Clear all"));
    gtk_widget_set_tooltip_text(A.btn_reset, "Tags back to how they were when this photo was shown");
    gtk_widget_set_tooltip_text(A.btn_undo, "Bring back the tags Clear all removed");
    gtk_widget_set_tooltip_text(A.btn_clear, "Remove every tag from this photo");
    GtkWidget* bs[3] = {A.btn_reset, A.btn_undo, A.btn_clear};
    for (int i = 0; i < 3; i++)
        gtk_style_context_add_class(gtk_widget_get_style_context(bs[i]), "tiny");
    g_signal_connect_swapped(A.btn_clear, "clicked", G_CALLBACK(clear_all_tags), NULL);
    g_signal_connect_swapped(A.btn_undo, "clicked", G_CALLBACK(undo_clear), NULL);
    g_signal_connect_swapped(A.btn_reset, "clicked", G_CALLBACK(reset_tags), NULL);
    GtkWidget* tbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3); /* children in visual order = Tab order */
    gtk_box_pack_start(GTK_BOX(tbox), A.btn_clear, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tbox), A.btn_undo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(tbox), A.btn_reset, FALSE, FALSE, 0);
    gtk_widget_set_valign(tbox, GTK_ALIGN_START);
    gtk_box_pack_end(GTK_BOX(hrow), tbox, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(panel), hrow, FALSE, FALSE, 0);
    A.cur_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_box_pack_start(GTK_BOX(panel), A.cur_box, FALSE, FALSE, 0);
    g_signal_connect(vp, "size-allocate", G_CALLBACK(on_tagspane_size), NULL);
    gtk_box_pack_start(GTK_BOX(panel), divider(TRUE), FALSE, FALSE, 0); /* what is on the photo ends here */

    GtkWidget* add_head = heading("ADD TAGS  ( / or t or Enter to focus; Tab completes one part )");
    ro_dim(add_head);
    gtk_box_pack_start(GTK_BOX(panel), add_head, FALSE, FALSE, 0);
    A.lbl_match = gtk_label_new(" "); /* a blank line keeps the layout still while typing */
    gtk_label_set_xalign(GTK_LABEL(A.lbl_match), 0);
    gtk_label_set_line_wrap(GTK_LABEL(A.lbl_match), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.lbl_match), "dim");
    ro_dim(A.lbl_match);
    gtk_box_pack_start(GTK_BOX(panel), A.lbl_match, FALSE, FALSE, 0);
    A.entry = gtk_entry_new();
    ro_dim(A.entry);
    gtk_entry_set_width_chars(GTK_ENTRY(A.entry), 8); /* grows with the panel; small minimum */
    gtk_entry_set_placeholder_text(GTK_ENTRY(A.entry), "tag, Group/Sub/Tag, or several separated by commas");
    g_signal_connect(A.entry, "changed", G_CALLBACK(on_entry_changed), NULL);
    g_signal_connect(A.entry, "activate", G_CALLBACK(on_entry_activate), NULL);
    gtk_box_pack_start(GTK_BOX(panel), A.entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(panel), divider(FALSE), FALSE, FALSE, 0); /* what you can add starts below */
    A.m_sel = -1;
    A.pop   = gtk_popover_new(A.entry);
    gtk_popover_set_modal(GTK_POPOVER(A.pop), FALSE);
    gtk_popover_set_position(GTK_POPOVER(A.pop), GTK_POS_BOTTOM);
    gtk_widget_set_can_focus(A.pop, FALSE);
    A.pop_list = gtk_list_box_new();
    gtk_widget_set_can_focus(A.pop_list, FALSE);
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(A.pop_list), GTK_SELECTION_SINGLE);
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(A.pop_list), TRUE);
    g_signal_connect(A.pop_list, "row-activated", G_CALLBACK(on_pop_row), NULL);
    gtk_container_add(GTK_CONTAINER(A.pop), A.pop_list);
    g_signal_connect(A.entry, "focus-out-event", G_CALLBACK(on_entry_focus_out), NULL);
    g_signal_connect(A.entry, "focus-in-event", G_CALLBACK(on_entry_focus_in), A.lbl_match);
    A.pe     = A.entry;
    A.pe_lbl = A.lbl_match;

    GtkWidget* rv = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_box_pack_start(GTK_BOX(rv), heading("RECENT  (keys 1-9, 0; a key stays with its tag)"), FALSE, FALSE, 0);
    A.rec_box = flow();
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(A.rec_box), MINCOLS);
    gtk_box_pack_start(GTK_BOX(rv), A.rec_box, FALSE, FALSE, 0);
    ro_dim(rv);
    gtk_box_pack_start(GTK_BOX(panel), rv, FALSE, FALSE, 0);

    GtkWidget* sh = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    gtk_box_pack_start(GTK_BOX(sh), heading("SUGGESTED  (Alt+1-9, 0)"), FALSE, FALSE, 0);
    ro_dim(sh);
    gtk_box_pack_start(GTK_BOX(panel), sh, FALSE, FALSE, 0);
    GtkWidget* sc = gtk_scrolled_window_new(NULL, NULL);
    ro_dim(sc);
    gtk_widget_set_can_focus(sc, FALSE); /* Tab goes to the buttons inside, not the scroller */
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    A.sug_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_container_add(GTK_CONTAINER(sc), A.sug_box);
    gtk_container_set_focus_vadjustment(GTK_CONTAINER(A.sug_box),
                                        gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(sc)));
    gtk_box_pack_start(GTK_BOX(panel), sc, TRUE, TRUE, 0);
    g_signal_connect(sc, "size-allocate", G_CALLBACK(on_sug_size), NULL);

    GtkWidget* detwrap = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0); /* details pane: tab strip + content */
    GtkWidget* dstrip  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    A.det_tab          = nofocus(gtk_button_new_with_label("⋯"));
    gtk_style_context_add_class(gtk_widget_get_style_context(A.det_tab), "paneltab-h");
    gtk_widget_set_tooltip_text(A.det_tab, "Collapse the details pane");
    gtk_widget_set_margin_top(A.det_tab, 6); /* clear of the divider's own grab area */
    g_signal_connect(A.det_tab, "clicked", G_CALLBACK(on_det_tab), NULL);
    gtk_box_pack_start(GTK_BOX(dstrip), gtk_label_new(""), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(dstrip), A.det_tab, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(dstrip), gtk_label_new(""), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(detwrap), dstrip, FALSE, FALSE, 0);
    GtkWidget* det = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    A.det_content  = det;
    A.det_open     = TRUE;
    gtk_container_set_border_width(GTK_CONTAINER(det), 8);
    gtk_box_pack_start(GTK_BOX(detwrap), det, TRUE, TRUE, 0);
    gtk_paned_pack2(GTK_PANED(vp), detwrap, FALSE, FALSE);
    gtk_paned_set_position(GTK_PANED(vp), 560);
    /* left: the heading, the camera date and the row of buttons and Date; right: the file's sizes over the boxes */
    GtkWidget* dtop  = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* dleft = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    gtk_box_pack_start(GTK_BOX(dtop), dleft, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(det), dtop, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(dleft), heading("DETAILS  (d: date, m: comment)"), FALSE, FALSE, 0);
    A.lbl_taken = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(A.lbl_taken), TRUE);
    gtk_label_set_xalign(GTK_LABEL(A.lbl_taken), 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.lbl_taken), "dim");
    gtk_box_pack_start(GTK_BOX(dleft), A.lbl_taken, FALSE, FALSE, 0);
    GtkWidget* drow   = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    A.rot_pair        = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    const char* rl[2] = {"\u21BA", "\u21BB"};
    const char* rt[2] = {
        "Rotate left 90\u00B0: rewrites the photo file, losslessly  ( [ ). In the grid: every selected photo",
        "Rotate right 90\u00B0: rewrites the photo file, losslessly  ( ] ). In the grid: every selected photo"};
    for (int i = 0; i < 2; i++) {
        GtkWidget* b = nofocus(gtk_button_new_with_label(rl[i]));
        gtk_widget_set_tooltip_text(b, rt[i]);
        gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
        ro_dim(b);
        g_object_set_data(G_OBJECT(b), "dir", GINT_TO_POINTER(i ? 1 : -1));
        g_signal_connect(b, "clicked", G_CALLBACK(on_rotate_btn), NULL);
        gtk_box_pack_start(GTK_BOX(A.rot_pair), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(drow), A.rot_pair, FALSE, FALSE, 0);
    A.btn_rate    = nofocus(gtk_button_new());
    GtkWidget* ra = gtk_drawing_area_new();
    gtk_widget_set_size_request(ra, 22, 20);
    g_signal_connect(ra, "draw", G_CALLBACK(on_rate_draw), NULL);
    gtk_container_add(GTK_CONTAINER(A.btn_rate), ra);
    gtk_widget_set_tooltip_text(A.btn_rate,
                                "Rating: like or dislike this photo (saved as xmp:Rating, which other photo programs "
                                "read)\n"
                                "\u2606  grey outline star: not rated\n"
                                "\u2605  gold star: liked (4 stars)\n"
                                "sick green face: disliked (rejected), a photo to remove\n"
                                "Click to go to the next one; keys h (like) and y (dislike) toggle.\n"
                                "In the grid it applies to every selected photo.");
    gtk_widget_set_valign(A.btn_rate, GTK_ALIGN_CENTER);
    g_signal_connect(A.btn_rate, "clicked", G_CALLBACK(on_rate_click), NULL);
    ro_dim(A.btn_rate);
    gtk_box_pack_start(GTK_BOX(drow), A.btn_rate, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(drow), gtk_label_new("Date"), FALSE, FALSE, 0);
    A.date_entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(A.date_entry), 16);
    gtk_entry_set_max_width_chars(GTK_ENTRY(A.date_entry), 19);
    gtk_entry_set_placeholder_text(GTK_ENTRY(A.date_entry), "YYYY-MM-DD");
    gtk_widget_set_tooltip_text(A.date_entry,
                                "YYYY, YYYY-MM or YYYY-MM-DD, or 1/2/26, Mar 13 1961 and the like (month/day/year; "
                                "13/1/26 is day first), with an optional time");
    gtk_widget_set_valign(A.date_entry, GTK_ALIGN_CENTER);
    g_signal_connect(A.date_entry, "changed", G_CALLBACK(on_meta_changed), NULL);
    g_signal_connect(A.date_entry, "activate", G_CALLBACK(on_date_activate), NULL);
    g_signal_connect(A.date_entry, "focus-out-event", G_CALLBACK(on_date_focus_out), NULL);
    gtk_box_pack_start(GTK_BOX(drow), A.date_entry, FALSE, FALSE, 0);
    GtkWidget* syncs = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(syncs, GTK_ALIGN_END);
    A.lbl_px    = gtk_label_new("Pixel Size:");
    A.lbl_fsize = gtk_label_new("File Size:");
    for (int i = 0; i < 2; i++) {
        GtkWidget* l = i ? A.lbl_fsize : A.lbl_px;
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_label_set_selectable(GTK_LABEL(l), TRUE);
        gtk_widget_set_can_focus(l, FALSE);
        gtk_widget_set_margin_start(l, 4);
        gtk_box_pack_start(GTK_BOX(syncs), l, FALSE, FALSE, 0);
    }
    A.chk_name = nofocus(gtk_check_button_new_with_label("keep filename in sync with date"));
    A.chk_dir  = nofocus(gtk_check_button_new_with_label("keep directory path in sync with date"));
    gtk_box_pack_start(GTK_BOX(syncs), A.chk_name, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(syncs), A.chk_dir, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(dtop), syncs, FALSE, FALSE, 0);
    sync_boxes_init();
    gtk_box_pack_start(GTK_BOX(dleft), drow, FALSE, FALSE, 0);
    GtkWidget* why = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 3); /* why the photo is hidden */
    gtk_box_pack_start(GTK_BOX(why), gtk_label_new("Hide"), FALSE, FALSE, 0);
    for (int i = 0; i < NHIDE; i++) {
        GtkWidget* b  = nofocus(gtk_button_new());
        GtkWidget* ic = gtk_drawing_area_new();
        gtk_widget_set_size_request(ic, 24, 20);
        g_signal_connect(ic, "draw", G_CALLBACK(on_hide_draw), GINT_TO_POINTER(i));
        gtk_container_add(GTK_CONTAINER(b), ic);
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "tiny");
        gtk_style_context_add_class(gtk_widget_get_style_context(b), "why");
        char* tip = g_strdup_printf(
            "%s  (tag %s)\n"
            "Hides the photo; nothing is deleted. One reason at a time: another replaces it, the "
            "same one again takes it off.\n"
            "In the grid it applies to every selected photo. Ctrl+H shows hidden photos.",
            HIDES[i].tip,
            HIDES[i].tag);
        gtk_widget_set_tooltip_text(b, tip);
        g_free(tip);
        g_signal_connect(b, "clicked", G_CALLBACK(on_hide_reason), GINT_TO_POINTER(i));
        ro_dim(b);
        A.btn_hide[i] = b;
        gtk_box_pack_start(GTK_BOX(why), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(dleft), why, FALSE, FALSE, 0);
    GtkWidget* csc = gtk_scrolled_window_new(NULL, NULL);
    gtk_widget_set_can_focus(csc, FALSE);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(csc), GTK_POLICY_EXTERNAL, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(csc), 48);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(csc), GTK_SHADOW_IN);
    A.comment_view = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(A.comment_view), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(A.comment_view), FALSE);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(A.comment_view), 4);
    if (A.read_only) { /* readable and selectable, not editable */
        gtk_text_view_set_editable(GTK_TEXT_VIEW(A.comment_view), FALSE);
        gtk_editable_set_editable(GTK_EDITABLE(A.date_entry), FALSE);
    }
    A.comment_buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(A.comment_view));
    g_signal_connect(A.comment_buf, "changed", G_CALLBACK(on_comment_changed), NULL);
    g_signal_connect(A.comment_view, "focus-out-event", G_CALLBACK(on_comment_focus_out), NULL);
    gtk_container_add(GTK_CONTAINER(csc), A.comment_view);
    GtkWidget* cbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    A.lbl_cmt_set   = gtk_label_new("Multiple images selected. Comments here are APPENDED to existing ones.");
    gtk_label_set_xalign(GTK_LABEL(A.lbl_cmt_set), 0);
    gtk_label_set_line_wrap(GTK_LABEL(A.lbl_cmt_set), TRUE);
    gtk_widget_set_no_show_all(A.lbl_cmt_set, TRUE);
    gtk_widget_set_tooltip_text(A.lbl_cmt_set,
                                "Type the text, then leave the box (Tab, Esc or click elsewhere). Each selected photo "
                                "that has a comment gets \" | \" and the new text after it; one without a comment gets "
                                "the text as its comment.");
    gtk_box_pack_start(GTK_BOX(cbox), A.lbl_cmt_set, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(cbox), csc, TRUE, TRUE, 0);
    /* the comment box and the key help share the rest of the pane; drag the divider between them */
    GtkWidget* cpane = gtk_paned_new(GTK_ORIENTATION_VERTICAL);
    gtk_paned_set_wide_handle(GTK_PANED(cpane), TRUE);
    gtk_widget_set_can_focus(cpane, FALSE);
    gtk_paned_pack1(GTK_PANED(cpane), cbox, TRUE, FALSE);
    gtk_box_pack_start(GTK_BOX(det), cpane, TRUE, TRUE, 0);

    GtkWidget* help = gtk_label_new(
        "← → Space  prev/next   PgUp PgDn  even while typing   ↑ ↓  jump 10   Home End\n"
        "g grid   Ctrl+H show hidden   in the grid: s date up/down/filename, f filter, a all/any, u untagged, H "
        "rating, x clear, r "
        "refilter\n"
        "1-9 0 recent tags   Alt+1-9 0 suggested   o operations queue   e panel\n"
        "h like  y dislike  (star)   p copy previous tags   u next untagged   v play video   Del trash   "
        "l fix (levels + white balance)   [ ] rotate file   wheel zoom   MB2 or drag  pan   dbl-click  fit / 1:1   f "
        "fit   z 1:1   q  save and quit");
    gtk_widget_set_halign(help, GTK_ALIGN_START);
    gtk_label_set_line_wrap(GTK_LABEL(help), TRUE);
    gtk_style_context_add_class(gtk_widget_get_style_context(help), "dim");
    gtk_widget_set_valign(help, GTK_ALIGN_START);
    GtkWidget* hsc = gtk_scrolled_window_new(NULL, NULL); /* scrolls when the comment box is dragged larger */
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(hsc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(hsc), TRUE);
    gtk_widget_set_can_focus(hsc, FALSE);
    gtk_container_add(GTK_CONTAINER(hsc), help);
    gtk_paned_pack2(GTK_PANED(cpane), hsc, FALSE, TRUE);

    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_style_context_add_class(gtk_widget_get_style_context(bar), "bar");
    A.lbl_status = gtk_label_new("");
    A.lbl_scan   = gtk_label_new("");
    gtk_label_set_ellipsize(GTK_LABEL(A.lbl_status), PANGO_ELLIPSIZE_END); /* long messages never widen the window */
    gtk_label_set_ellipsize(GTK_LABEL(A.lbl_scan), PANGO_ELLIPSIZE_START);
    gtk_label_set_xalign(GTK_LABEL(A.lbl_status), 0);
    gtk_box_pack_start(GTK_BOX(bar), A.lbl_status, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(bar), A.lbl_scan, FALSE, FALSE, 0);
    A.btn_queue = nofocus(gtk_button_new_with_label("queue: 0"));
    gtk_button_set_relief(GTK_BUTTON(A.btn_queue), GTK_RELIEF_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(A.btn_queue), "tiny");
    gtk_widget_set_tooltip_text(A.btn_queue, "Operations running and waiting: click to see them  (o)");
    g_signal_connect_swapped(A.btn_queue, "clicked", G_CALLBACK(queue_dialog), NULL);
    gtk_widget_set_no_show_all(A.btn_queue, TRUE);
    gtk_box_pack_end(GTK_BOX(bar), A.btn_queue, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(outer), bar, FALSE, FALSE, 0);

    gtk_widget_show_all(A.win);
    gtk_widget_hide(gtk_widget_get_parent(A.rec_box)); /* until a tag is used */
    build_suggestions();                               /* from the cache file, until the scan has counts */
    if (A.read_only)
        status("read-only: a viewer; nothing will be changed or written");
    else if (A.policy)
        status("tagging policy: %s  (%d group tags, %d synonyms, %d rewrite rules)",
               A.policy_path,
               policy_ngroups(A.policy),
               policy_nsynonyms(A.policy),
               policy_nrules(A.policy));
    else
        status("tagging policy off (--no-policy)");
    g_idle_add(first_show, GSIZE_TO_POINTER(start));
    if (A.save_state)
        g_timeout_add_seconds(5, state_tick, NULL);
    A.scan_thr = g_thread_new("scan", scan_thread, NULL);
    g_timeout_add(250, tick, NULL);
    g_unix_signal_add(SIGHUP, on_signal, GINT_TO_POINTER(SIGHUP));
    g_unix_signal_add(SIGINT, on_signal, GINT_TO_POINTER(SIGINT));
    g_unix_signal_add(SIGTERM, on_signal, GINT_TO_POINTER(SIGTERM));
    gtk_main();
    return 0;
}
