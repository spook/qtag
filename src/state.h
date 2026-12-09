/* state.h: what qtag remembers between runs (the last photo and view of each library), in the XDG state folder. */
#ifndef QTAG_STATE_H
#define QTAG_STATE_H

/* The state file: $XDG_STATE_HOME/qtag/state.ini (~/.local/state/qtag/state.ini) (g_free). */
char* state_path(void);

/* What was remembered for the library at root: the last photo (relative to root, g_free) and whether the grid was
 * showing. 1 if there is something, else 0 and nothing is set. */
int state_load(const char* root, char** photo, int* grid);

/* Remember photo (relative to root) and the view for the library at root; other libraries' entries are kept.
 * The file is replaced atomically. */
void state_save(const char* root, const char* photo, int grid);

/* A yes/no setting kept for every library (section [options]); dflt when it was never set. */
int  state_get_flag(const char* key, int dflt);
void state_set_flag(const char* key, int on);

/* A whole-number setting kept for every library (section [options]); dflt when it was never set. */
int  state_get_int(const char* key, int dflt);
void state_set_int(const char* key, int v);

#endif
