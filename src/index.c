/* index.c: the photo index cache file. */
#define _GNU_SOURCE
#include "index.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Free a row. */
void index_row_free(gpointer p) {
    IndexRow* r = p;
    if (!r)
        return;
    g_free(r->path);
    g_free(r->stamp);
    g_free(r->date);
    g_free(r->type);
    g_strfreev(r->tags);
    g_free(r);
}

/* Change time as text. */
char* index_stamp(const struct stat* st) {
    return g_strdup_printf("%lld.%09ld", (long long)st->st_ctim.tv_sec, (long)st->st_ctim.tv_nsec);
}

/* Append a field, quoted only when it has to be. */
void index_csv_put(GString* g, const char* f) {
    size_t n     = strlen(f);
    int    quote = n && (f[0] == ' ' || f[n - 1] == ' ');
    for (const char* p = f; *p && !quote; p++)
        quote = *p == ',' || *p == '"' || *p == '\n' || *p == '\r';
    if (!quote) {
        g_string_append(g, f);
        return;
    }
    g_string_append_c(g, '"');
    for (const char* p = f; *p; p++) {
        if (*p == '"')
            g_string_append_c(g, '"');
        g_string_append_c(g, *p);
    }
    g_string_append_c(g, '"');
}

/* Split a CSV line into fields; NULL if a quote is not closed properly. */
GPtrArray* index_csv_split(const char* line) {
    GPtrArray*  out = g_ptr_array_new_with_free_func(g_free);
    const char* p   = line;
    for (;;) {
        GString* f = g_string_new(NULL);
        if (*p == '"') {
            p++;
            for (;;) {
                if (!*p) {
                    g_string_free(f, TRUE);
                    g_ptr_array_free(out, TRUE);
                    return NULL;
                }
                if (*p == '"') {
                    if (p[1] == '"') {
                        g_string_append_c(f, '"');
                        p += 2;
                        continue;
                    }
                    p++;
                    break;
                }
                g_string_append_c(f, *p++);
            }
            if (*p && *p != ',') {
                g_string_free(f, TRUE);
                g_ptr_array_free(out, TRUE);
                return NULL;
            }
        }
        else {
            while (*p && *p != ',')
                g_string_append_c(f, *p++);
        }
        g_ptr_array_add(out, g_string_free(f, FALSE));
        if (*p != ',')
            break;
        p++;
    }
    return out;
}

/* Load the file. Quoted fields with newlines are not supported across lines (photo paths never need it). */
GHashTable* index_load(const char* file, int* bad) {
    char* txt = NULL;
    if (bad)
        *bad = 0;
    if (!g_file_get_contents(file, &txt, NULL, NULL))
        return NULL;
    GHashTable* t     = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, index_row_free);
    const char* h     = strstr(txt, "# qtag photo index:");
    int         typed = 0; /* the lines have the type column */
    if (h) {               /* a file from before the rating column: nothing in it can be trusted */
        const char* e   = strchr(h, '\n');
        char*       l   = e ? g_strndup(h, (gsize)(e - h)) : g_strdup(h);
        int         old = !strstr(l, "rating");
        typed           = strstr(l, "rating,type") != NULL;
        g_free(l);
        if (old) {
            g_free(txt);
            return t;
        }
    }
    char** lines = g_strsplit(txt, "\n", -1);
    g_free(txt);
    for (char** l = lines; *l; l++) {
        char*  s = *l;
        size_t n = strlen(s);
        if (n && s[n - 1] == '\r')
            s[n - 1] = 0;
        if (!*s || *s == '#')
            continue;
        GPtrArray* f    = g_utf8_validate(s, -1, NULL) ? index_csv_split(s) : NULL;
        char*      end  = NULL;
        guint      nf   = typed ? 6 : 5; /* fields before the tags */
        gint64     size = f && f->len >= nf ? g_ascii_strtoll(f->pdata[1], &end, 10) : -1;
        if (!f || f->len < nf || !*(char*)f->pdata[0] || size < 0 || (end && *end)) {
            if (bad)
                (*bad)++;
            if (f)
                g_ptr_array_free(f, TRUE);
            continue;
        }
        IndexRow* r = g_new0(IndexRow, 1);
        r->path     = g_strdup(f->pdata[0]);
        r->size     = size;
        r->stamp    = g_strdup(f->pdata[2]);
        r->date     = g_strdup(f->pdata[3]);
        r->rating   = (int)g_ascii_strtoll(f->pdata[4], NULL, 10);
        r->rating   = r->rating < -1 ? -1 : r->rating > 5 ? 5 : r->rating;
        r->type     = g_strdup(typed ? f->pdata[5] : "");
        r->tags     = g_new0(char*, f->len - nf + 1);
        int k       = 0;
        for (guint i = nf; i < f->len; i++)
            if (*(char*)f->pdata[i])
                r->tags[k++] = g_strdup(f->pdata[i]);
        g_ptr_array_free(f, TRUE);
        g_hash_table_replace(t, r->path, r);
    }
    g_strfreev(lines);
    return t;
}

/* Save atomically; unchanged content leaves the file (and its time) alone. */
int index_save(const char* file, GPtrArray* rows, char* err, size_t errlen) {
    GString* g = g_string_new(
        "# qtag photo index: path,size,changed,date,rating,type,tag,tag,...\n"
        "# A cache, rebuilt from the photos when missing or out of date; safe to delete.\n");
    for (guint i = 0; i < rows->len; i++) {
        IndexRow* r = rows->pdata[i];
        index_csv_put(g, r->path);
        g_string_append_printf(g, ",%" G_GINT64_FORMAT ",", r->size);
        index_csv_put(g, r->stamp ? r->stamp : "");
        g_string_append_c(g, ',');
        index_csv_put(g, r->date ? r->date : "");
        if (r->rating)
            g_string_append_printf(g, ",%d", r->rating);
        else
            g_string_append_c(g, ',');
        g_string_append_c(g, ',');
        index_csv_put(g, r->type ? r->type : "");
        for (char** t = r->tags; t && *t; t++) {
            g_string_append_c(g, ',');
            index_csv_put(g, *t);
        }
        g_string_append_c(g, '\n');
    }
    int   rc  = 0;
    char* old = NULL;
    gsize ol  = 0;
    if (!(g_file_get_contents(file, &old, &ol, NULL) && ol == g->len && !memcmp(old, g->str, ol))) {
        GError* e = NULL;
        if (!g_file_set_contents(file, g->str, (gssize)g->len, &e)) {
            snprintf(err, errlen, "%s", e->message);
            g_error_free(e);
            rc = -1;
        }
    }
    g_free(old);
    g_string_free(g, TRUE);
    return rc;
}
