/* tagfile.c: tag cache text file. */
#include "tagfile.h"

#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tagname.h"
#include "vocab.h"

/* Load tags from the file into the vocabulary (count unchanged). */
int tagfile_load(const char* path) {
    char* txt = NULL;
    if (!g_file_get_contents(path, &txt, NULL, NULL))
        return -1;
    char** lines = g_strsplit(txt, "\n", -1);
    int    n     = 0;
    for (char** l = lines; *l; l++) {
        char** bits = g_strsplit(*l, ",", -1);
        for (char** b = bits; *b; b++) {
            char* t = tag_normalize(*b);
            if (t) {
                vocab_touch(t);
                n++;
            }
            g_free(t);
        }
        g_strfreev(bits);
    }
    g_strfreev(lines);
    g_free(txt);
    return n;
}

/* Case-insensitive alphabetical order. */
static int by_name(gconstpointer a, gconstpointer b) {
    char* x = g_utf8_casefold(*(char* const*)a, -1);
    char* y = g_utf8_casefold(*(char* const*)b, -1);
    int   r = g_utf8_collate(x, y);
    g_free(x);
    g_free(y);
    return r;
}

/* Save sorted, atomically, only if changed. */
int tagfile_save(const char* path, char* err, size_t errlen) {
    GPtrArray* names = vocab_sorted(-1);
    g_ptr_array_sort(names, by_name);
    GString* out = g_string_new(NULL);
    for (guint i = 0; i < names->len; i++) {
        g_string_append(out, names->pdata[i]);
        g_string_append_c(out, '\n');
    }
    g_ptr_array_free(names, TRUE);

    int   rc  = -1;
    char* old = NULL;
    if (g_file_get_contents(path, &old, NULL, NULL) && strcmp(old, out->str) == 0) {
        rc = 0;
        goto done;
    }

    char* dir = g_path_get_dirname(path);
    char* tmp = g_build_filename(dir, ".qtag-cache-XXXXXX", NULL);
    int   fd  = g_mkstemp(tmp);
    if (fd < 0) {
        g_strlcpy(err, "cannot create cache file (directory not writable?)", errlen);
    }
    else {
        ssize_t w = write(fd, out->str, out->len);
        if (w != (ssize_t)out->len || fchmod(fd, 0644) != 0 || fsync(fd) != 0) {
            g_strlcpy(err, "cache write failed", errlen);
            close(fd);
            unlink(tmp);
        }
        else {
            close(fd);
            if (rename(tmp, path) == 0)
                rc = 0;
            else {
                g_strlcpy(err, "cache rename failed", errlen);
                unlink(tmp);
            }
        }
    }
    g_free(dir);
    g_free(tmp);
done:
    g_free(old);
    g_string_free(out, TRUE);
    return rc;
}
