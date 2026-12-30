/* policy.c: tagging policy (INI file via GKeyFile). */
#include "policy.h"

#include <string.h>

#include "tagname.h"

struct Policy {
    GPtrArray* groups; /* normalized tag names */
    /* [synonyms] */
    GPtrArray* syn_from;
    GPtrArray* syn_to;
    /* [rewrite] */
    GPtrArray* from;
    GPtrArray* to;
    /* [places]: where to look for photos when no path is given; NULL when the file has no such section */
    GPtrArray* places;
    /* [import] */
    int imp_dedupe;
    int imp_prefer_new;
};

static const char DEFAULT_TEXT[] =
    "# qtag tagging policy (INI). Lines starting with # are comments; names are matched ignoring case.\n"
    "# Run qtag with --no-policy to switch all of this off for a session. See qtag.cfg(5).\n"
    "\n"
    "[groups]\n"
    "# Tags that only group others: a photo gets People/Jane Doe, never plain People.\n"
    "# qtag refuses to add one of these on its own (photos that already have one keep it until you edit it).\n"
    "# One per line, with nothing after the =.\n"
    "People =\n"
    "Animals =\n"
    "Events =\n"
    "Events/Holidays =\n"
    "Places =\n"
    "Things =\n"
    "\n"
    "[synonyms]\n"
    "# other name = the name written. Anything under it moves along (Critters/Dogs -> Animals/Dogs).\n"
    "# Applies to tags you add, rename to and filter by.\n"
    "Critters = Animals\n"
    "\n"
    "[rewrite]\n"
    "# typed tag = the tag stored instead. Anything under the typed tag moves along\n"
    "# (Events/Christmas/Morning -> Events/Holidays/Christmas/2026/Morning).\n"
    "# A YYYY part becomes the photo's year (from its date); it is left out when the photo has no date.\n"
    "Events/Christmas = Events/Holidays/Christmas/YYYY\n"
    "\n"
    "[places]\n"
    "# Where qtag looks for your photos when it is started without a folder: the first of these that has\n"
    "# photos or videos is opened (else the current directory). ~ is your home folder. Read from this file\n"
    "# in ~/.config/qtag (or the one given with --config), never from a library's own qtag.cfg.\n"
    "~/Pictures/library =\n"
    "~/Pictures =\n"
    "~/Photos/library =\n"
    "~/Photos =\n"
    "~/Pics/library =\n"
    "~/Pics =\n"
    "~/Pictures/Photos =\n"
    "~/Documents/Pictures =\n"
    "~/Documents/Photos =\n"
    "~/DCIM =\n"
    "~/Dropbox/Camera Uploads =\n"
    "~/Nextcloud/Photos =\n"
    "~/Images =\n"
    "~/Camera =\n"
    "~/Phone =\n"
    "\n"
    "[import]\n"
    "# dedupe = yes: a photo brought in (qtag --import, or dropped on the window) whose picture is already in the\n"
    "# library, under any name, is not copied again; its tags, comment, date and rating are merged into the one\n"
    "# there. The picture is compared, not the tags. qtag --dedupe on the command line does the same for that run.\n"
    "dedupe = no\n"
    "# prefer = existing or new: whose date and rating win when the two copies disagree.\n"
    "prefer = existing\n"
    "\n"
    "[naming]\n"
    "# How photos are named and filed by date: used by \"keep filename / directory path in sync with date\"\n"
    "# and by Tools > Check / Fix (qtag --check-paths, --fix-paths). strftime tokens %Y %m %d %H %M %S\n"
    "# (time tokens need a separator, else they read as a serial number), {serial} (a camera's number),\n"
    "# {slug} (the rest of the name) and {ext}. A part the photo has no value for falls out with one\n"
    "# separator; a folder whose date is only partly known is YEAR-undated (or undated), one with none undated.\n"
    "# Names written otherwise (older folders, IMG_20190511_125331.JPG) are read by their first plausible date.\n"
    "# An empty pattern switches all this off. See qtag.cfg(5).\n"
    "pattern = %Y/%m%d/%Y%m%d-{serial}-{slug}.{ext}\n"
    "undated-string = undated\n"
    "# Folders never renamed, moved or converted, comma separated (globs allowed), such as: misc, screenshots\n"
    "leave-alone =\n"
    "# Extensions: canonical (lower case; .jpeg -> .jpg, .mpeg -> .mpg, .tiff -> .tif), lower or keep.\n"
    "ext-style = canonical\n"
    "# The slug's letter case: lower, upper, title or keep.\n"
    "slug-case = lower\n"
    "# With --convert (or Tools: Also convert stills), stills not in allowed-formats are converted to\n"
    "# preferred-format: jpg (small, tags inside), or png / tif (lossless, tags in a sidecar). The original goes\n"
    "# to the Trash. JPEGs, animated GIFs and WebPs, raw files and videos are never converted.\n"
    "preferred-format = jpg\n"
    "allowed-formats = jpg\n"
    "jpeg-quality = 92\n"
    "# iPhone and Android photos (HEIC, AVIF) are converted to JPEG whenever qtag files them, on import and by\n"
    "# Tools > Check / Fix, without --convert: JPEGs show everywhere and carry their tags. EXIF (date, GPS, camera)\n"
    "# and the colour profile are kept. heif-jpeg-quality is the JPEG quality for these (higher keeps more of the\n"
    "# original, at a bigger size). Empty always-convert keeps them as they are, with tags in a sidecar file.\n"
    "always-convert = heic, avif\n"
    "heif-jpeg-quality = 97\n";

/* Default text. */
const char* policy_default_text(void) {
    return DEFAULT_TEXT;
}

/* Free. */
void policy_free(Policy* p) {
    if (!p)
        return;
    g_ptr_array_free(p->groups, TRUE);
    g_ptr_array_free(p->syn_from, TRUE);
    g_ptr_array_free(p->syn_to, TRUE);
    g_ptr_array_free(p->from, TRUE);
    g_ptr_array_free(p->to, TRUE);
    if (p->places)
        g_ptr_array_free(p->places, TRUE);
    g_free(p);
}

/* Sort from/to pairs longest "from" first, so the most specific wins; stable (equal lengths keep file order). */
static void most_specific_first(GPtrArray* from, GPtrArray* to) {
    for (guint i = 1; i < from->len; i++)
        for (guint j = i; j > 0 && strlen(from->pdata[j]) > strlen(from->pdata[j - 1]); j--) {
            gpointer t         = from->pdata[j];
            from->pdata[j]     = from->pdata[j - 1];
            from->pdata[j - 1] = t;
            t                  = to->pdata[j];
            to->pdata[j]       = to->pdata[j - 1];
            to->pdata[j - 1]   = t;
        }
}

/* Build from a GKeyFile; NULL (err set) on a problem. */
static Policy* from_keyfile(GKeyFile* kf, char* err, size_t errlen) {
    Policy* p   = g_new0(Policy, 1);
    p->groups   = g_ptr_array_new_with_free_func(g_free);
    p->syn_from = g_ptr_array_new_with_free_func(g_free);
    p->syn_to   = g_ptr_array_new_with_free_func(g_free);
    p->from     = g_ptr_array_new_with_free_func(g_free);
    p->to       = g_ptr_array_new_with_free_func(g_free);
    gsize  ng;
    char** secs = g_key_file_get_groups(kf, &ng);
    for (gsize s = 0; s < ng && p; s++) {
        gboolean grp = !g_ascii_strcasecmp(secs[s], "groups");
        gboolean syn = !g_ascii_strcasecmp(secs[s], "synonyms");
        gboolean rw  = !g_ascii_strcasecmp(secs[s], "rewrite");
        gboolean pls = !g_ascii_strcasecmp(secs[s], "places");
        if (!g_ascii_strcasecmp(secs[s], "naming")) /* read by naming_load */
            continue;
        if (!g_ascii_strcasecmp(secs[s], "import")) {
            gsize  nk;
            char** keys = g_key_file_get_keys(kf, secs[s], &nk, NULL);
            for (gsize k = 0; k < nk && p; k++) {
                char* v = g_strstrip(g_key_file_get_string(kf, secs[s], keys[k], NULL));
                if (!g_ascii_strcasecmp(keys[k], "dedupe")) {
                    if (!g_ascii_strcasecmp(v, "yes") || !g_ascii_strcasecmp(v, "true") || !strcmp(v, "1") ||
                        !g_ascii_strcasecmp(v, "on"))
                        p->imp_dedupe = 1;
                    else if (!g_ascii_strcasecmp(v, "no") || !g_ascii_strcasecmp(v, "false") || !strcmp(v, "0") ||
                             !g_ascii_strcasecmp(v, "off") || !*v)
                        p->imp_dedupe = 0;
                    else {
                        g_snprintf(err, errlen, "[import] dedupe: \"%s\" is not yes or no", v);
                        policy_free(p);
                        p = NULL;
                    }
                }
                else if (!g_ascii_strcasecmp(keys[k], "prefer")) {
                    if (!g_ascii_strcasecmp(v, "new") || !g_ascii_strcasecmp(v, "incoming"))
                        p->imp_prefer_new = 1;
                    else if (!g_ascii_strcasecmp(v, "existing") || !g_ascii_strcasecmp(v, "old") || !*v)
                        p->imp_prefer_new = 0;
                    else {
                        g_snprintf(err, errlen, "[import] prefer: \"%s\" is not existing or new", v);
                        policy_free(p);
                        p = NULL;
                    }
                }
                else {
                    g_snprintf(err, errlen, "[import]: unknown key \"%s\" (known: dedupe, prefer)", keys[k]);
                    policy_free(p);
                    p = NULL;
                }
                g_free(v);
            }
            g_strfreev(keys);
            continue;
        }
        if (!grp && !syn && !rw && !pls) {
            g_snprintf(err,
                       errlen,
                       "unknown section [%s] (known: [groups], [synonyms], [rewrite], [places], [import], [naming])",
                       secs[s]);
            policy_free(p);
            p = NULL;
            break;
        }
        gsize  nk;
        char** keys = g_key_file_get_keys(kf, secs[s], &nk, NULL);
        if (pls && !p->places)
            p->places = g_ptr_array_new_with_free_func(g_free);
        for (gsize k = 0; k < nk; k++) {
            if (pls) { /* a folder, not a tag: kept as written */
                char* d = g_strstrip(g_strdup(keys[k]));
                if (*d)
                    g_ptr_array_add(p->places, d);
                else
                    g_free(d);
                continue;
            }
            char* t = tag_normalize(keys[k]);
            if (!t) {
                g_snprintf(err, errlen, "[%s]: \"%s\" is not a valid tag", secs[s], keys[k]);
                policy_free(p);
                p = NULL;
                break;
            }
            if (grp) {
                g_ptr_array_add(p->groups, t);
                continue;
            }
            char* v  = g_key_file_get_string(kf, secs[s], keys[k], NULL);
            char* to = v ? tag_normalize(v) : NULL;
            g_free(v);
            if (!to) {
                g_snprintf(err, errlen, "[%s] %s: the target is not a valid tag", secs[s], t);
                g_free(t);
                policy_free(p);
                p = NULL;
                break;
            }
            g_ptr_array_add(syn ? p->syn_from : p->from, t);
            g_ptr_array_add(syn ? p->syn_to : p->to, to);
        }
        g_strfreev(keys);
    }
    g_strfreev(secs);
    if (p) {
        most_specific_first(p->syn_from, p->syn_to);
        most_specific_first(p->from, p->to);
    }
    return p;
}

/* Parse text. */
Policy* policy_parse(const char* text, char* err, size_t errlen) {
    GKeyFile* kf = g_key_file_new();
    GError*   e  = NULL;
    Policy*   p  = NULL;
    if (g_key_file_load_from_data(kf, text, (gsize)-1, G_KEY_FILE_NONE, &e))
        p = from_keyfile(kf, err, errlen);
    else {
        g_snprintf(err, errlen, "%s", e->message);
        g_error_free(e);
    }
    g_key_file_free(kf);
    return p;
}

/* Load a file. */
Policy* policy_load(const char* file, char* err, size_t errlen) {
    char* txt = NULL;
    if (!g_file_get_contents(file, &txt, NULL, NULL)) {
        g_snprintf(err, errlen, "cannot read %s", file);
        return NULL;
    }
    Policy* p = policy_parse(txt, err, errlen);
    g_free(txt);
    return p;
}

/* Bare group tag? */
const char* policy_bare_group(const Policy* p, const char* tag) {
    if (tag_same(tag, "Hide") || tag_same(tag, "Hidden")) /* complete as they are, even where Hide/... is used too */
        return NULL;
    for (guint i = 0; p && i < p->groups->len; i++)
        if (tag_same(tag, p->groups->pdata[i]))
            return p->groups->pdata[i];
    return NULL;
}

/* First matching synonym. */
char* policy_synonym(const Policy* p, const char* tag, const char** rule) {
    if (rule)
        *rule = NULL;
    for (guint i = 0; p && i < p->syn_from->len; i++) {
        const char* f    = p->syn_from->pdata[i];
        const char* rest = tag_same(tag, f) ? "" : tag_under(tag, f);
        if (!rest)
            continue;
        if (rule)
            *rule = f;
        return g_strconcat(p->syn_to->pdata[i], rest, NULL);
    }
    return g_strdup(tag);
}

/* Synonyms, then the first matching rewrite rule, then YYYY. */
char* policy_rewrite(const Policy* p, const char* tag_in, int year, const char** rule) {
    const char* srule = NULL;
    char*       tag   = policy_synonym(p, tag_in, &srule);
    if (rule)
        *rule = srule;
    for (guint i = 0; p && i < p->from->len; i++) {
        const char* f    = p->from->pdata[i];
        const char* rest = tag_same(tag, f) ? "" : tag_under(tag, f);
        if (!rest)
            continue;
        if (rule)
            *rule = f;
        char**   parts = g_strsplit(p->to->pdata[i], "/", -1);
        GString* g     = g_string_new(NULL);
        for (char** q = parts; *q; q++) {
            if (!strcmp(*q, "YYYY")) {
                if (!year)
                    continue;
                if (g->len)
                    g_string_append_c(g, '/');
                g_string_append_printf(g, "%04d", year);
                continue;
            }
            if (g->len)
                g_string_append_c(g, '/');
            g_string_append(g, *q);
        }
        g_strfreev(parts);
        g_string_append(g, rest);
        g_free(tag);
        return g_string_free(g, FALSE);
    }
    return tag;
}

/* Counts. */
int policy_ngroups(const Policy* p) {
    return p ? (int)p->groups->len : 0;
}
int policy_nrules(const Policy* p) {
    return p ? (int)p->from->len : 0;
}
int policy_nsynonyms(const Policy* p) {
    return p ? (int)p->syn_from->len : 0;
}

/* As read. */
void policy_dump(const Policy* p, FILE* out) {
    fprintf(out, "[groups]\n");
    for (guint i = 0; p && i < p->groups->len; i++)
        fprintf(out, "%s =\n", (char*)p->groups->pdata[i]);
    fprintf(out, "[synonyms]\n");
    for (guint i = 0; p && i < p->syn_from->len; i++)
        fprintf(out, "%s = %s\n", (char*)p->syn_from->pdata[i], (char*)p->syn_to->pdata[i]);
    fprintf(out, "[import]\n");
    fprintf(out,
            "dedupe = %s\n"
            "prefer = %s\n",
            p && p->imp_dedupe ? "yes" : "no",
            p && p->imp_prefer_new ? "new" : "existing");
    fprintf(out, "[rewrite]  (most specific first)\n");
    for (guint i = 0; p && i < p->from->len; i++)
        fprintf(out, "%s = %s\n", (char*)p->from->pdata[i], (char*)p->to->pdata[i]);
}

/* The [places] folders. */
const GPtrArray* policy_places(const Policy* p) {
    return p ? p->places : NULL;
}

/* The [import] section: is dedupe on, and (*prefer_new) does the imported copy win a disagreement? */
int policy_import_dedupe(const Policy* p, int* prefer_new) {
    if (prefer_new)
        *prefer_new = p ? p->imp_prefer_new : 0;
    return p ? p->imp_dedupe : 0;
}
