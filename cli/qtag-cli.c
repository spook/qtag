/* qtag-cli: read and write the tags, dates and comments of photos for another program. No window, no GTK. */
#define _GNU_SOURCE
#include <errno.h>
#include <glib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "kind.h"
#include "tagname.h"
#include "version.h"
#include "xmp.h"

/* What is asked for one photo, gathered line by line until "end". */
typedef struct {
    char*      photo;       /* as it was named, below the root */
    GPtrArray* add;         /* tags to put on */
    GPtrArray* drop;        /* tags to take off */
    char*      date;        /* the new date, or NULL to leave it */
    char*      comment;     /* the new comment, or NULL to leave it */
    GPtrArray* was_date;    /* the date may only be replaced when it is one of these */
    GPtrArray* was_comment; /* the same for the comment */
    char*      wrong;       /* what was wrong with the lines themselves */
} Edit;

static char* root; /* the library, a real path */
static int   dry_run;
static int   failed;

/* Start with nothing asked for. */
static void edit_clear(Edit* e) {
    g_free(e->photo);
    g_free(e->date);
    g_free(e->comment);
    g_free(e->wrong);
    GPtrArray** lists[] = {&e->add, &e->drop, &e->was_date, &e->was_comment};
    for (size_t i = 0; i < G_N_ELEMENTS(lists); i++) {
        if (*lists[i])
            g_ptr_array_free(*lists[i], TRUE);
        *lists[i] = NULL;
    }
    memset(e, 0, sizeof *e);
    for (size_t i = 0; i < G_N_ELEMENTS(lists); i++)
        *lists[i] = g_ptr_array_new_with_free_func(g_free);
}

/* A text on one line: \n for a newline, \t for a tab and \\ for a backslash (g_free). */
static char* escape(const char* s) {
    GString* g = g_string_new(NULL);
    for (; s && *s; s++) {
        if (*s == '\n')
            g_string_append(g, "\\n");
        else if (*s == '\t')
            g_string_append(g, "\\t");
        else if (*s == '\\')
            g_string_append(g, "\\\\");
        else if (*s != '\r')
            g_string_append_c(g, *s);
    }
    return g_string_free(g, FALSE);
}

/* The way back (g_free); NULL when a backslash stands before anything else. */
static char* unescape(const char* s) {
    GString* g = g_string_new(NULL);
    for (; *s; s++) {
        if (*s != '\\') {
            g_string_append_c(g, *s);
            continue;
        }
        s++;
        if (*s != 'n' && *s != 't' && *s != '\\') {
            g_string_free(g, TRUE);
            return NULL;
        }
        g_string_append_c(g, *s == 'n' ? '\n' : *s == 't' ? '\t' : '\\');
    }
    return g_string_free(g, FALSE);
}

/* One line of the answer: what became of a photo, its name, and why. */
static void answer(const char* what, const char* photo, const char* why) {
    char* p = escape(photo);
    char* w = escape(why);
    printf(why ? "%s\t%s\t%s\n" : "%s\t%s\n", what, p, w);
    fflush(stdout);
    g_free(p);
    g_free(w);
    if (strcmp(what, "changed") && strcmp(what, "same"))
        failed = 1;
}

/* The real path of a photo of the library (free), or NULL with *why: names lead nowhere else, not even by a link. */
static char* find_photo(const char* name, const char** why) {
    *why = "the name must be below the library";
    if (!name[0] || name[0] == '/')
        return NULL;
    char*  path = g_build_filename(root, name, NULL);
    char*  real = realpath(path, NULL);
    size_t n    = strlen(root);
    g_free(path);
    if (!real) {
        *why = "it is not there";
        return NULL;
    }
    struct stat st;
    int         inside = !strncmp(real, root, n) && real[n] == '/';
    int         plain  = stat(real, &st) == 0 && S_ISREG(st.st_mode);
    if (inside && plain && media_kind(real) != MEDIA_NONE)
        return real;
    if (inside)
        *why = plain ? "it is no kind of photo or video that qtag knows" : "it is not a file";
    free(real);
    return NULL;
}

/* Is tag in the list, ignoring case? */
static int has_tag(const GPtrArray* l, const char* tag) {
    for (guint i = 0; i < l->len; i++)
        if (tag_same(l->pdata[i], tag))
            return 1;
    return 0;
}

/* May a text that is now "is" become "to"? Yes when it is that already, or one of the texts it was said to be. */
static int may_replace(const char* is, const char* to, const GPtrArray* was) {
    if (!was->len || !g_strcmp0(is ? is : "", to))
        return 1;
    for (guint i = 0; i < was->len; i++)
        if (!strcmp(is ? is : "", was->pdata[i]))
            return 1;
    return 0;
}

/* See that a photo says what it should after it was written. */
static int is_written(const char* path, const GPtrArray* tags, const char* date, const char* comment) {
    GPtrArray* now = g_ptr_array_new_with_free_func(g_free);
    XmpMeta    m;
    int        ok = xmp_read_tags(path, now) == 0 && now->len == tags->len;
    for (guint i = 0; ok && i < tags->len; i++)
        ok = has_tag(now, tags->pdata[i]);
    g_ptr_array_free(now, TRUE);
    if (xmp_read_meta(path, &m) != 0)
        return 0;
    ok = ok && !strcmp(m.date ? m.date : "", date ? date : "") &&
         !strcmp(m.comment ? m.comment : "", comment ? comment : "");
    xmp_meta_clear(&m);
    return ok;
}

/* Do what is asked for one photo, all of it or nothing. */
static void apply(Edit* e) {
    const char* why = e->wrong;
    char*       path;
    if (why || !(path = find_photo(e->photo, &why))) {
        answer("error", e->photo, why);
        return;
    }
    GPtrArray* in  = g_ptr_array_new_with_free_func(g_free);
    GPtrArray* out = g_ptr_array_new();
    XmpMeta    m;
    char       err[256] = "";
    memset(&m, 0, sizeof m);
    if (xmp_read_tags(path, in) != 0 || xmp_read_meta(path, &m) != 0) {
        answer("error", e->photo, "it cannot be read");
        goto done;
    }
    if (e->date && !may_replace(m.date, e->date, e->was_date)) {
        answer("conflict", e->photo, "its date has been changed");
        goto done;
    }
    if (e->comment && !may_replace(m.comment, e->comment, e->was_comment)) {
        answer("conflict", e->photo, "its comment has been changed");
        goto done;
    }

    int changed = 0;
    for (guint i = 0; i < in->len; i++) {
        if (has_tag(e->drop, in->pdata[i]))
            changed = 1;
        else
            g_ptr_array_add(out, in->pdata[i]);
    }
    for (guint i = 0; i < e->add->len; i++) {
        if (has_tag(out, e->add->pdata[i]))
            continue;
        g_ptr_array_add(out, e->add->pdata[i]);
        changed = 1;
    }
    const char* date    = e->date ? e->date : m.date;
    const char* comment = e->comment ? e->comment : m.comment;
    if (strcmp(date ? date : "", m.date ? m.date : "") || strcmp(comment ? comment : "", m.comment ? m.comment : ""))
        changed = 1;
    if (!changed)
        answer("same", e->photo, NULL);
    else if (dry_run)
        answer("changed", e->photo, "not written: --dry-run");
    else if (xmp_write_all(path, (char**)out->pdata, out->len, comment, date, 1, err, sizeof err) != 0)
        answer("error", e->photo, err);
    else if (!is_written(path, out, date, comment))
        answer("error", e->photo, "it was written, but does not read back the same");
    else
        answer("changed", e->photo, NULL);
done:
    xmp_meta_clear(&m);
    g_ptr_array_free(in, TRUE);
    g_ptr_array_free(out, TRUE);
    free(path);
}

/* Remember the first thing that is wrong with an edit. */
static void complain(Edit* e, const char* why, const char* what) {
    if (!e->wrong)
        e->wrong = g_strdup_printf("%s: %s", why, what);
}

/* Take a tag, which must be spelled the way qtag stores it. */
static void take_tag(Edit* e, GPtrArray* to, const char* text) {
    char* clean = tag_normalize(text);
    if (!clean || strcmp(clean, text) || strchr(text, ',')) /* a comma stands between tags */
        complain(e, "not a tag", text);
    else if (!has_tag(to, text))
        g_ptr_array_add(to, g_strdup(text));
    g_free(clean);
}

/* Take a date: empty to remove it. */
static void take_date(Edit* e, const char* text) {
    char* clean = *text ? date_normalize(text) : g_strdup("");
    if (!clean || strcmp(clean, text))
        complain(e, "not a date", text);
    g_free(e->date);
    e->date = g_strdup(text);
    g_free(clean);
}

/* Read edits from in and do them. Returns 0, or 2 when a line outside of an edit makes no sense. */
static int apply_all(FILE* in) {
    Edit    e;
    char*   line = NULL;
    size_t  room = 0;
    ssize_t n;
    memset(&e, 0, sizeof e);
    edit_clear(&e);
    while ((n = getline(&line, &room, in)) >= 0) {
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r'))
            line[--n] = 0;
        if (!n)
            continue;
        char* space = strchr(line, ' ');
        char* text  = unescape(space ? space + 1 : "");
        if (space)
            *space = 0;
        if (!e.photo && strcmp(line, "photo")) {
            fprintf(stderr, "qtag-cli: \"%s\" without a photo\n", line);
            g_free(text);
            free(line);
            edit_clear(&e);
            return 2;
        }
        if (!text || !g_utf8_validate(text, -1, NULL)) {
            if (!e.photo)
                e.photo = g_strdup("?");
            complain(&e, "a text that cannot be read", line);
        }
        else if (!strcmp(line, "photo") && !e.photo)
            e.photo = g_strdup(text);
        else if (!strcmp(line, "add"))
            take_tag(&e, e.add, text);
        else if (!strcmp(line, "remove"))
            take_tag(&e, e.drop, text);
        else if (!strcmp(line, "date"))
            take_date(&e, text);
        else if (!strcmp(line, "comment")) {
            g_free(e.comment);
            e.comment = g_strdup(text);
        }
        else if (!strcmp(line, "was-date"))
            g_ptr_array_add(e.was_date, g_strdup(text));
        else if (!strcmp(line, "was-comment"))
            g_ptr_array_add(e.was_comment, g_strdup(text));
        else if (!strcmp(line, "end")) {
            apply(&e);
            edit_clear(&e);
        }
        else
            complain(&e, "an unknown line", line);
        g_free(text);
    }
    if (e.photo) /* cut short: it may not be all */
        answer("error", e.photo, "no \"end\"");
    free(line);
    edit_clear(&e);
    return 0;
}

/* Say what one photo says, in the same words that --apply takes. */
static void show(const char* name) {
    const char* why  = NULL;
    char*       path = find_photo(name, &why);
    if (!path) {
        answer("error", name, why);
        return;
    }
    GPtrArray* tags = g_ptr_array_new_with_free_func(g_free);
    XmpMeta    m;
    memset(&m, 0, sizeof m);
    if (xmp_read_tags(path, tags) != 0 || xmp_read_meta(path, &m) != 0)
        answer("error", name, "it cannot be read");
    else {
        char* n = escape(name);
        char* c = escape(m.comment);
        printf("photo %s\n", n);
        for (guint i = 0; i < tags->len; i++) {
            char* t = escape(tags->pdata[i]);
            printf("tag %s\n", t);
            g_free(t);
        }
        if (m.date && *m.date)
            printf("date %s\n", m.date);
        if (m.taken && *m.taken)
            printf("taken %s\n", m.taken);
        if (*c)
            printf("comment %s\n", c);
        puts("end");
        g_free(n);
        g_free(c);
    }
    xmp_meta_clear(&m);
    g_ptr_array_free(tags, TRUE);
    free(path);
}

/* How to use it. */
static void usage(FILE* to) {
    fputs(
        "usage: qtag-cli --root DIR --apply [--dry-run] < EDITS\n"
        "       qtag-cli --root DIR --show PHOTO...\n"
        "\n"
        "Reads and writes the tags, dates and comments of photos, for other programs.\n"
        "\n"
        "  --root DIR   the library; every photo is named from here\n"
        "  --apply      do the edits on standard input, and say what became of each\n"
        "  --dry-run    say what --apply would do, and write nothing\n"
        "  --show       say what the photos named say\n"
        "  --version    print the version\n"
        "  --help       print this\n"
        "\n"
        "An edit is some lines: \"photo NAME\", then any of \"add TAG\", \"remove TAG\", \"date DATE\",\n"
        "\"comment TEXT\", \"was-date DATE\", \"was-comment TEXT\", and \"end\". See qtag-cli(1).\n",
        to);
}

/*
 *  -- Main --
 */
int main(int argc, char** argv) {
    int do_apply = 0;
    int do_show  = 0;
    int first    = argc;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--root") && i + 1 < argc) {
            free(root);
            root = realpath(argv[++i], NULL);
            if (!root) {
                fprintf(stderr, "qtag-cli: %s: %s\n", argv[i], strerror(errno));
                return 2;
            }
        }
        else if (!strcmp(argv[i], "--apply"))
            do_apply = 1;
        else if (!strcmp(argv[i], "--show"))
            do_show = 1;
        else if (!strcmp(argv[i], "--dry-run"))
            dry_run = 1;
        else if (!strcmp(argv[i], "--version")) {
            puts("qtag-cli " QTAG_VERSION);
            return 0;
        }
        else if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage(stdout);
            return 0;
        }
        else if (argv[i][0] == '-') {
            fprintf(stderr, "qtag-cli: unknown option %s\n", argv[i]);
            return 2;
        }
        else {
            first = i;
            break;
        }
    }
    if (!root || do_apply == do_show || (do_apply && first < argc) || (do_show && (first == argc || dry_run))) {
        usage(stderr);
        return 2;
    }
    if (do_apply) {
        int rc = apply_all(stdin);
        if (rc)
            return rc;
    }
    for (int i = first; i < argc; i++)
        show(argv[i]);
    free(root);
    return failed;
}
