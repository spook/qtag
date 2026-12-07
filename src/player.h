/* player.h: plays a video in a GTK widget (GStreamer playbin into gtksink), with play/pause and a seek bar. */
#ifndef QTAG_PLAYER_H
#define QTAG_PLAYER_H

#include <gtk/gtk.h>

typedef struct Player Player;

/* A player; msg(text) reports errors. NULL when GStreamer's GTK video sink (gstreamer1.0-gtk3) is missing. */
Player* player_new(void (*msg)(const char* text));

/* The widget to show: the video with its controls below. */
GtkWidget* player_widget(Player* p);

/* Load path and play it from the start. */
void player_play(Player* p, const char* path);

/* Pause, or carry on (from the start again after the end). */
void player_toggle(Player* p);

/* Move by secs (negative: back). */
void player_skip(Player* p, double secs);

/* Stop and let go of the file. */
void player_stop(Player* p);

/* Is a video loaded (playing or paused)? */
gboolean player_active(Player* p);

#endif
