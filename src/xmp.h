/* xmp.h: read and write dc:subject tags, comment and date in the XMP packet of a JPEG. */
#ifndef QTAG_XMP_H
#define QTAG_XMP_H

#include <glib.h>

/* Read tags into out (g_malloc'd strings, g_free_func set by caller). 0 ok, -1 error. */
int xmp_read_tags(const char* path, GPtrArray* out);

/* The rating, as xmp:Rating (XMP Basic, read by Lightroom, darktable, digiKam and exiftool): -1 rejected, 0 none,
 * 1..5 stars. qtag's heart: liked is 4 or 5 stars, disliked is rejected; anything else is neither. */
#define XMP_RATING_KEEP (-2) /* for the rating argument of a write: leave it as it is */
#define XMP_LIKE_STARS  4    /* what liking a photo writes */

/* -1 disliked, 0 neither, 1 liked, for an xmp:Rating value. */
int xmp_rating_state(int rating);

/* The xmp:Rating that makes a photo liked (XMP_LIKE_STARS), disliked (-1) or neither (0: the field is removed). */
int xmp_rating_for(int state);

/* Like xmp_read_tags, also reading photoshop:DateCreated into *date and the EXIF date taken (as in XmpMeta) into
 * *taken in the same pass (either may be NULL; results are g_malloc'd or stay NULL). 0 ok, -1 error. */
int xmp_read_index(const char* path, GPtrArray* out, char** date, char** taken);

/* The same, also reading xmp:Rating into *rating (may be NULL; 0 when there is none). */
int xmp_read_full(const char* path, GPtrArray* out, char** date, char** taken, int* rating);

/* Date taken from a file that is a TIFF structure (a TIFF image, a raw file): "YYYY-MM-DD HH:MM:SS" (g_free), or
 * NULL. */
char* xmp_tiff_file_date(const char* path);

/* Date taken from the TIFF bytes of an EXIF block, as "YYYY-MM-DD HH:MM:SS" (g_free), or NULL. */
char* xmp_exif_date(const unsigned char* t, size_t n);

/* Rewrite the file with exactly these tags (n may be 0). Atomic. 0 ok, -1 error. */
int xmp_write_tags(const char* path, char** tags, int n, char* err, size_t errlen);

/* Other metadata. comment = dc:description, date = photoshop:DateCreated (editable);
 * taken = EXIF DateTimeOriginal as "YYYY-MM-DD HH:MM:SS" (read only). NULL when absent. */
typedef struct {
    char* comment;
    char* date;
    char* taken;
    int   rating; /* xmp:Rating, 0 when none */
} XmpMeta;

/* Fill m (zeroed first). 0 ok, -1 error. */
int  xmp_read_meta(const char* path, XmpMeta* m);
void xmp_meta_clear(XmpMeta* m);

/* Like xmp_write_tags (n < 0 leaves the tags untouched); when set_meta, comment and date (NULL or "" removes) are
 * written too. rating: XMP_RATING_KEEP to leave it, else the xmp:Rating to write (0 removes it). */
int xmp_write_rated(const char* path,
                    char**      tags,
                    int         n,
                    const char* comment,
                    const char* date,
                    int         set_meta,
                    int         rating,
                    char*       err,
                    size_t      errlen);

/* The same without the rating. */
int xmp_write_all(const char* path,
                  char**      tags,
                  int         n,
                  const char* comment,
                  const char* date,
                  int         set_meta,
                  char*       err,
                  size_t      errlen);

#endif
