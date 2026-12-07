/* player.c: video playback for the photo view. */
#include "player.h"

#include <gst/gst.h>

struct Player {
    GstElement* play;
    GtkWidget*  box;
    GtkWidget*  btn;
    GtkWidget*  scale;
    GtkWidget*  time;
    guint       timer;
    gboolean    active;
    gboolean    at_end;
    void (*msg)(const char*);
};

/* "m:ss", or "h:mm:ss" from an hour on (g_free). */
static char* clock_text(gint64 ns) {
    gint64 s = ns < 0 ? 0 : ns / GST_SECOND;
    if (s >= 3600)
        return g_strdup_printf("%d:%02d:%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    return g_strdup_printf("%d:%02d", (int)(s / 60), (int)(s % 60));
}

/* Is the pipeline playing (rather than paused)? */
static gboolean playing(Player* p) {
    GstState st = GST_STATE_NULL;
    gst_element_get_state(p->play, &st, NULL, 0);
    return st == GST_STATE_PLAYING;
}

/* Bring the button, seek bar and clock up to date. */
static gboolean tick(gpointer d) {
    Player* p   = d;
    gint64  pos = 0;
    gint64  dur = 0;
    if (!p->active)
        return G_SOURCE_CONTINUE;
    gtk_button_set_label(GTK_BUTTON(p->btn), playing(p) ? "⏸" : "▶");
    if (gst_element_query_position(p->play, GST_FORMAT_TIME, &pos) &&
        gst_element_query_duration(p->play, GST_FORMAT_TIME, &dur) && dur > 0) {
        gtk_range_set_range(GTK_RANGE(p->scale), 0, (double)dur / GST_SECOND);
        gtk_range_set_value(GTK_RANGE(p->scale), (double)pos / GST_SECOND);
        char* a = clock_text(pos);
        char* b = clock_text(dur);
        char* t = g_strdup_printf("%s / %s", a, b);
        gtk_label_set_text(GTK_LABEL(p->time), t);
        g_free(a);
        g_free(b);
        g_free(t);
    }
    return G_SOURCE_CONTINUE;
}

/* Seek bar dragged or clicked: go there. */
static gboolean on_change_value(GtkRange* r, GtkScrollType s, double v, gpointer d) {
    Player* p = d;
    if (p->active) {
        p->at_end = FALSE;
        gst_element_seek_simple(p->play,
                                GST_FORMAT_TIME,
                                GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT,
                                (gint64)(MAX(v, 0) * GST_SECOND));
    }
    return FALSE;
}

/* Play/pause button. */
static void on_btn(GtkButton* b, gpointer d) {
    player_toggle(d);
}

/* Bus messages: stop at the end (paused on the last frame); report errors. */
static gboolean on_bus(GstBus* bus, GstMessage* m, gpointer d) {
    Player* p = d;
    if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_EOS) {
        gst_element_set_state(p->play, GST_STATE_PAUSED);
        p->at_end = TRUE;
        tick(p);
    }
    else if (GST_MESSAGE_TYPE(m) == GST_MESSAGE_ERROR) {
        GError* err = NULL;
        gst_message_parse_error(m, &err, NULL);
        char* t = g_strdup_printf("video: %s", err ? err->message : "cannot play");
        if (p->msg)
            p->msg(t);
        g_free(t);
        g_clear_error(&err);
        player_stop(p);
    }
    return G_SOURCE_CONTINUE;
}

/* A widget that takes no keyboard focus, so the window's keys keep working. */
static GtkWidget* nofocus(GtkWidget* w) {
    gtk_widget_set_can_focus(w, FALSE);
    return w;
}

/* Build the pipeline and the widgets. */
Player* player_new(void (*msg)(const char* text)) {
    GstElement* sink = gst_element_factory_make("gtksink", NULL);
    GstElement* play = sink ? gst_element_factory_make("playbin", NULL) : NULL;
    if (!play) {
        if (sink)
            gst_object_unref(sink);
        return NULL;
    }
    Player* p = g_new0(Player, 1);
    p->msg    = msg;
    p->play   = play;
    g_object_set(play, "video-sink", sink, NULL);
    GstElement* flip = gst_element_factory_make("videoflip", NULL); /* phone videos: follow their rotation tag */
    if (flip) {
        gst_util_set_object_arg(G_OBJECT(flip), "video-direction", "auto");
        g_object_set(play, "video-filter", flip, NULL);
    }
    GtkWidget* video = NULL;
    g_object_get(sink, "widget", &video, NULL);
    GstBus* bus = gst_element_get_bus(play);
    gst_bus_add_watch(bus, on_bus, p);
    gst_object_unref(bus);

    p->box       = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    GtkWidget* c = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    p->btn       = nofocus(gtk_button_new_with_label("▶"));
    gtk_widget_set_tooltip_text(p->btn, "Play / pause  (v)");
    g_signal_connect(p->btn, "clicked", G_CALLBACK(on_btn), p);
    p->scale = nofocus(gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 1, 1));
    gtk_scale_set_draw_value(GTK_SCALE(p->scale), FALSE);
    g_signal_connect(p->scale, "change-value", G_CALLBACK(on_change_value), p);
    p->time = gtk_label_new("0:00 / 0:00");
    gtk_box_pack_start(GTK_BOX(c), p->btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(c), p->scale, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(c), p->time, FALSE, FALSE, 4);
    gtk_widget_set_vexpand(video, TRUE);
    gtk_widget_set_hexpand(video, TRUE);
    gtk_box_pack_start(GTK_BOX(p->box), video, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(p->box), c, FALSE, FALSE, 2);
    g_object_unref(video);
    gtk_widget_set_can_focus(p->box, TRUE); /* holds the keyboard focus while a video plays */
    p->timer = g_timeout_add(200, tick, p);
    return p;
}

/* The video and its controls. */
GtkWidget* player_widget(Player* p) {
    return p->box;
}

/* Play path from the start. */
void player_play(Player* p, const char* path) {
    char* uri = g_filename_to_uri(path, NULL, NULL);
    if (!uri)
        return;
    gst_element_set_state(p->play, GST_STATE_NULL);
    g_object_set(p->play, "uri", uri, NULL);
    g_free(uri);
    gtk_range_set_value(GTK_RANGE(p->scale), 0);
    gtk_label_set_text(GTK_LABEL(p->time), "0:00");
    p->active = TRUE;
    p->at_end = FALSE;
    gst_element_set_state(p->play, GST_STATE_PLAYING);
}

/* Pause or carry on; after the end, from the start. */
void player_toggle(Player* p) {
    if (!p->active)
        return;
    if (playing(p)) {
        gst_element_set_state(p->play, GST_STATE_PAUSED);
    }
    else {
        if (p->at_end)
            gst_element_seek_simple(p->play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, 0);
        p->at_end = FALSE;
        gst_element_set_state(p->play, GST_STATE_PLAYING);
    }
    tick(p);
}

/* Jump by secs. */
void player_skip(Player* p, double secs) {
    gint64 pos = 0;
    if (!p->active || !gst_element_query_position(p->play, GST_FORMAT_TIME, &pos))
        return;
    pos += (gint64)(secs * GST_SECOND);
    p->at_end = FALSE;
    gst_element_seek_simple(p->play, GST_FORMAT_TIME, GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_KEY_UNIT, MAX(pos, 0));
}

/* Stop; the file is closed. */
void player_stop(Player* p) {
    if (!p || !p->active)
        return;
    gst_element_set_state(p->play, GST_STATE_NULL);
    p->active = FALSE;
}

/* Loaded? */
gboolean player_active(Player* p) {
    return p && p->active;
}
