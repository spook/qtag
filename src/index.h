/* index.h: the photo index cache file: one CSV line per photo (path, size, change time, date, tags). */
#ifndef QTAG_INDEX_H
#define QTAG_INDEX_H

#include <glib.h>
#include <sys/stat.h>

/*
 * File format (plain text, UTF-8, one photo per line; lines starting with # are comments):
 *
 *     path,size,changed,date,rating,tag,tag,...
 *
 * path is relative to the browsed directory; size in bytes; changed is the file's status-change time as
 * seconds.nanoseconds (it changes on every write, even when the modification time is kept); date is the
 * photo's date as written in it ("" if none); rating is its xmp:Rating (-1 to 5; "" or 0 if none); then one field
 * per tag (tags never contain commas). A file whose header comment does not mention the rating (written by qtag 0.22
 * or older) is read as empty, so every photo is read again once. A field is
 * quoted ("...", with "" for a quote) only if it contains a comma, quote, newline or leading/trailing space.
 * A line whose size and change time still match the file is trusted; anything else is read from the photo.
 */
typedef struct {
    char*  path; /* relative */
    gint64 size;
    char*  stamp;  /* change time, "sec.nsec" */
    char*  date;   /* "" when none */
    int    rating; /* xmp:Rating, 0 when none */
    char** tags;   /* NULL-terminated */
} IndexRow;

/* Load file into a table relpath -> IndexRow (index_row_free). NULL if the file cannot be read. *bad gets the
 * number of lines skipped as malformed. */
GHashTable* index_load(const char* file, int* bad);

/* Write rows (IndexRow *) atomically, sorted as given; leaves the file alone if the content is the same. */
int index_save(const char* file, GPtrArray* rows, char* err, size_t errlen);

void index_row_free(gpointer p);

/* "sec.nsec" change time of st (g_free). */
char* index_stamp(const struct stat* st);

/* CSV helpers (exposed for tests): append one field, quoting it when needed; split one line (NULL if malformed). */
void       index_csv_put(GString* g, const char* field);
GPtrArray* index_csv_split(const char* line);

#endif
