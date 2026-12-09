/* xmp.h: read and write dc:subject tags, comment and date in the XMP packet of a JPEG. */
#ifndef QTAG_XMP_H
#define QTAG_XMP_H

#include <glib.h>

/* Read tags into out (g_malloc'd strings, g_free_func set by caller). 0 ok, -1 error. */
int xmp_read_tags(const char* path, GPtrArray* out);

/* Like xmp_read_tags, also reading photoshop:DateCreated into *date and the EXIF date taken (as in XmpMeta) into
 * *taken in the same pass (either may be NULL; results are g_malloc'd or stay NULL). 0 ok, -1 error. */
int xmp_read_index(const char* path, GPtrArray* out, char** date, char** taken);

/* Date taken from a file that is a TIFF structure (a TIFF image, a raw file): "YYYY-MM-DD HH:MM:SS" (g_free), or
 * NULL. */
char* xmp_tiff_file_date(const char* path);

/* Rewrite the file with exactly these tags (n may be 0). Atomic. 0 ok, -1 error. */
int xmp_write_tags(const char* path, char** tags, int n, char* err, size_t errlen);

/* Other metadata. comment = dc:description, date = photoshop:DateCreated (editable);
 * taken = EXIF DateTimeOriginal as "YYYY-MM-DD HH:MM:SS" (read only). NULL when absent. */
typedef struct {
    char* comment;
    char* date;
    char* taken;
} XmpMeta;

/* Fill m (zeroed first). 0 ok, -1 error. */
int  xmp_read_meta(const char* path, XmpMeta* m);
void xmp_meta_clear(XmpMeta* m);

/* Like xmp_write_tags (n < 0 leaves the tags untouched); when set_meta, comment and date (NULL or "" removes) are
 * written too. */
int xmp_write_all(const char* path,
                  char**      tags,
                  int         n,
                  const char* comment,
                  const char* date,
                  int         set_meta,
                  char*       err,
                  size_t      errlen);

#endif
