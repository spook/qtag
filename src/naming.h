/* naming.h: the file naming pattern ([naming] in qtag.cfg): where a photo with a given date belongs, and reading
 * the date, serial number, slug and extension back out of a path. */
#ifndef QTAG_NAMING_H
#define QTAG_NAMING_H

#include <glib.h>
#include <stdio.h>

/* The built-in pattern and undated word, used when the config file does not set them. */
#define NAMING_DEFAULT_PATTERN "%Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}"
#define NAMING_DEFAULT_UNDATED "undated"

/* A date to some precision: 0 none, 1 year, 2 month, 3 day, 4 hour, 5 minute, 6 second. v[1..6] are year, month,
 * day, hour, minute, second; have has bit L set when v[L] is known. */
typedef struct {
    int      prec;
    int      v[7];
    unsigned have;
} NDate;

/* Parse a date as qtag writes or reads it: YYYY[-MM[-DD[(T| )HH:MM[:SS]]]] (EXIF's YYYY:MM:DD too); trailing time
 * zones and fractions are ignored. Stops at the first part that is missing or not valid. Returns d->prec. */
int ndate_parse(const char* s, NDate* d);

typedef struct Naming Naming;

/*
 * Compile a pattern: '/'-separated parts; strftime tokens %Y %m %d %H %M %S (%% is a %), and {serial}, {slug},
 * {ext}. Only date and time tokens may be in folder parts; the last part must have {slug} and {ext}. %H %M %S
 * need a separator from the next token, as do {serial}, {slug} and {ext}. An empty pattern gives a Naming that is
 * off (naming_on is 0). NULL on error (err says why).
 */
Naming* naming_new(const char* pattern, const char* undated, char* err, size_t errlen);
void    naming_free(Naming* n);

/* The [naming] section of an INI file (NULL file: the defaults). Missing keys take the defaults. NULL on error. */
Naming* naming_load(const char* file, char* err, size_t errlen);

int         naming_on(const Naming* n);         /* has a pattern */
int         naming_dir_dated(const Naming* n);  /* a folder part has a date token */
int         naming_file_dated(const Naming* n); /* the file name part has a date token */
const char* naming_pattern(const Naming* n);
const char* naming_undated(const Naming* n);
const char* naming_preferred_format(const Naming* n); /* preferred-format: what conversion writes (jpg) */
int         naming_jpeg_quality(const Naming* n);     /* jpeg-quality */
int         naming_format_allowed(const Naming* n, const char* ext); /* is ext one of allowed-formats? */
int         naming_always_convert(const Naming* n, const char* ext); /* is ext in always-convert (heic, avif)? */
int         naming_wants_convert(const Naming* n, int convert, const char* ext); /* convert it? */
int         naming_quality_for(const Naming* n, const char* ext); /* JPEG quality to convert a file of this type */
char*       naming_allowed_text(const Naming* n);                 /* "jpg or png", for messages (g_free) */
int         naming_left_alone(const Naming* n, const char* rel);  /* under a leave-alone folder or glob? */

/* Does a folder path (relative to a library) fit the folder part of the pattern exactly? Used to find a library's
 * top folder from a folder inside it. */
int naming_dir_fits(const Naming* n, const char* reldir);

/* Print the [naming] values as qtag uses them (defaults filled in), one key per line. */
void naming_dump(const Naming* n, FILE* out);

/* What a path says. */
typedef struct {
    NDate fdate; /* the date in the file name (prec 0 if none) */
    NDate ddate; /* the date in the folders */
    char* serial;
    char* slug;
    char* ext;
} NameParts;

/* Read rel (relative to the library) back: through the pattern, else with the smart reader (folders that are all
 * dates or the undated word; in the name, the first number if it is a plausible date, then a time and a serial
 * number). 1 if it can be read (p filled; naming_parts_clear it). */
int naming_match(const Naming* n, const char* rel, NameParts* p);

/* The date in rel's file name alone, whatever its folders are (the pattern's file part, else the smart reader), for
 * a photo whose path does not read as a whole. 1 if there is one (*d filled). */
int  naming_file_date(const Naming* n, const char* rel, NDate* d);
void naming_parts_clear(NameParts* p);

/* The relative path for date d and these parts (any may be NULL or ""). g_free. */
char* naming_render(const Naming* n, const NDate* d, const char* serial, const char* slug, const char* ext);

typedef enum {
    NC_OK,       /* already where it belongs */
    NC_FIX,      /* rename and/or move to target */
    NC_CONFLICT, /* the date in its path disagrees with its own date: target shown, not fixed by default */
    NC_UNKNOWN,  /* the path cannot be read: not dated folders, and not the pattern */
    NC_LEFT,     /* in a leave-alone folder: never touched */
} NameCheck;

/*
 * Where should rel go? date is the photo's own date (Date field, else EXIF, else sidecar; NULL or "" if none).
 * Unless explicit (the date was just typed), a date in the path that agrees with it and is more precise wins, and
 * with no own date the path's date is used. use_dir / use_file: change the folders / the file name (its date, slug
 * case and extension spelling). new_ext: the extension after a format conversion (NULL: none). *target (g_free)
 * gets the new relative path for NC_FIX and NC_CONFLICT, *why (g_free) a short reason (file name, case, extension,
 * format, folder). Either may be NULL.
 */
NameCheck naming_check(const Naming* n,
                       const char*   rel,
                       const char*   date,
                       int           explicit_date,
                       int           use_dir,
                       int           use_file,
                       const char*   new_ext,
                       char**        target,
                       char**        why);

#endif
