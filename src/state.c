/* state.c: remembered view per library (INI file via GKeyFile). */
#include "state.h"

#include <glib.h>
#include <glib/gstdio.h>

/* The file. */
char* state_path(void) {
    return g_build_filename(g_get_user_state_dir(), "qtag", "state.ini", NULL);
}

/* Read what was saved for root. */
int state_load(const char* root, char** photo, int* grid) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    int       ok   = 0;
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        char* p = g_key_file_get_string(kf, root, "photo", NULL);
        if (p && *p) {
            *photo = p;
            *grid  = g_key_file_get_boolean(kf, root, "grid", NULL);
            ok     = 1;
        }
        else {
            g_free(p);
        }
    }
    g_key_file_free(kf);
    g_free(path);
    return ok;
}

/* Write the key file back. */
static void put(GKeyFile* kf, const char* path) {
    char* dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0700);
    char* data = g_key_file_to_data(kf, NULL, NULL);
    g_file_set_contents(path, data, -1, NULL);
    g_free(data);
    g_free(dir);
}

/* Write what is remembered for root, keeping the other libraries. */
void state_save(const char* root, const char* photo, int grid) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL); /* a missing or broken file starts afresh */
    g_key_file_set_string(kf, root, "photo", photo);
    g_key_file_set_boolean(kf, root, "grid", grid ? TRUE : FALSE);
    put(kf, path);
    g_key_file_free(kf);
    g_free(path);
}

/* A setting. */
int state_get_flag(const char* key, int dflt) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    GError*   e    = NULL;
    int       v    = dflt;
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        gboolean b = g_key_file_get_boolean(kf, "options", key, &e);
        if (!e)
            v = b;
        g_clear_error(&e);
    }
    g_key_file_free(kf);
    g_free(path);
    return v;
}

/* Change a setting. */
void state_set_flag(const char* key, int on) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL);
    g_key_file_set_boolean(kf, "options", key, on ? TRUE : FALSE);
    put(kf, path);
    g_key_file_free(kf);
    g_free(path);
}

/* A whole-number setting. */
int state_get_int(const char* key, int dflt) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    GError*   e    = NULL;
    int       v    = dflt;
    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        int n = g_key_file_get_integer(kf, "options", key, &e);
        if (!e)
            v = n;
        g_clear_error(&e);
    }
    g_key_file_free(kf);
    g_free(path);
    return v;
}

/* Change a whole-number setting. */
void state_set_int(const char* key, int v) {
    char*     path = state_path();
    GKeyFile* kf   = g_key_file_new();
    g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL);
    g_key_file_set_integer(kf, "options", key, v);
    put(kf, path);
    g_key_file_free(kf);
    g_free(path);
}
