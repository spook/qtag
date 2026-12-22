/* heif.h: reading what qtag needs from a HEIC, HEIF or AVIF file (an ISO base media file): its EXIF block and its
 * colour profile. The picture itself is decoded by gdk-pixbuf's HEIF loader (heif-gdk-pixbuf). */
#ifndef QTAG_HEIF_H
#define QTAG_HEIF_H

#include <glib.h>

/* Is path named like one (.heic, .heif, .hif, .avif)? */
int heif_named(const char* path);

/* Is it one: named like one, or its first bytes (the ftyp brand) say so? */
int heif_is(const char* path);

/* The EXIF of the primary image as TIFF bytes (starting at "II" or "MM"), g_free; *len gets the size. NULL when there
 * is none or the file is not readable. */
guint8* heif_exif(const char* path, size_t* len);

/* The ICC colour profile of the primary image, g_free; *len gets the size. NULL when it has none (or only an nclx
 * colour description, which the picture carries in its own pixels). */
guint8* heif_icc(const char* path, size_t* len);

/* The date taken from the EXIF block, as "YYYY-MM-DD HH:MM:SS" (g_free), or NULL. */
char* heif_date(const char* path);

#endif
