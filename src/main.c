/* qtag: quick photo tagger. Plain C, GTK3. */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "check.h"
#include "import.h"
#include "media.h"
#include "naming.h"
#include "pathfix.h"
#include "policy.h"
#include "reindex.h"
#include "retag.h"
#include "scan.h"
#include "state.h"
#include "ui.h"
#include "version.h"

/* Where qtag looks for the photos when no path is given, unless the config file has a [places] section. */
static const char* const default_places[] = {
    "~/Pictures/library",
    "~/Pictures",
    "~/Photos/library",
    "~/Photos",
    "~/Pics/library",
    "~/Pics",
    "~/Pictures/Photos",
    "~/Documents/Pictures",
    "~/Documents/Photos",
    "~/DCIM",
    "~/Dropbox/Camera Uploads",
    "~/Nextcloud/Photos",
    "~/Images",
    "~/Camera",
    "~/Phone",
    NULL,
};

/* A place as a path: ~ is the home folder, a relative one is under it. */
static char* place_path(const char* place) {
    if (place[0] == '~' && (place[1] == '/' || !place[1]))
        return g_build_filename(g_get_home_dir(), place + 1, NULL);
    if (place[0] == '/')
        return g_strdup(place);
    return g_build_filename(g_get_home_dir(), place, NULL);
}

/* Scan the places in order (the policy's [places], else the built-in list); the first with media is left in pl and
 * its real path returned (g_free). NULL when none has any. */
static char* default_root(PhotoList* pl, int recurse, const Policy* policy) {
    GPtrArray*       cand   = g_ptr_array_new_with_free_func(g_free);
    const GPtrArray* places = policy_places(policy);
    if (places) {
        for (guint i = 0; i < places->len; i++)
            g_ptr_array_add(cand, place_path(places->pdata[i]));
    }
    else {
        for (const char* const* d = default_places; *d; d++)
            g_ptr_array_add(cand, place_path(*d));
    }
    char* found = NULL;
    for (guint i = 0; i < cand->len && !found; i++) {
        char* real = realpath(cand->pdata[i], NULL);
        if (!real)
            continue;
        struct stat st;
        if (stat(real, &st) == 0 && S_ISDIR(st.st_mode) && photolist_scan(pl, real, recurse) > 0)
            found = g_strdup(real);
        else
            photolist_free(pl);
        free(real);
    }
    g_ptr_array_free(cand, TRUE);
    return found;
}

/* Is path dir itself, or inside it? */
static int is_under(const char* path, const char* dir) {
    size_t n = strlen(dir);
    if (!strcmp(dir, "/"))
        return path[0] == '/';
    return !strncmp(path, dir, n) && (path[n] == 0 || path[n] == '/');
}

/* The folder above dir (g_free); NULL at /. */
static char* up_one(const char* dir) {
    return strcmp(dir, "/") ? g_path_get_dirname(dir) : NULL;
}

/*
 * The top folder of the library that base (a real path) is in: the nearest folder above it from which base's
 * path fits the naming pattern; else the nearest [places] folder it is in; else the nearest folder holding
 * qtag-index.csv or qtag.cfg; else base itself. g_free.
 */
static char* root_of(const char* base, GPtrArray* places, const Naming* n) {
    for (char* a = naming_on(n) ? up_one(base) : NULL; a;) {
        const char* rel = base + strlen(a) + (strcmp(a, "/") ? 1 : 0);
        if (naming_dir_fits(n, rel))
            return a;
        char* u = up_one(a);
        g_free(a);
        a = u;
    }
    for (char* a = g_strdup(base); a;) {
        for (guint i = 0; i < places->len; i++)
            if (!strcmp(a, places->pdata[i]))
                return a;
        char* u = up_one(a);
        g_free(a);
        a = u;
    }
    for (char* a = g_strdup(base); a;) {
        char* ix  = g_build_filename(a, "qtag-index.csv", NULL);
        char* cf  = g_build_filename(a, "qtag.cfg", NULL);
        int   hit = g_file_test(ix, G_FILE_TEST_EXISTS) || g_file_test(cf, G_FILE_TEST_EXISTS);
        g_free(ix);
        g_free(cf);
        if (hit)
            return a;
        char* u = up_one(a);
        g_free(a);
        a = u;
    }
    return g_strdup(base);
}

/* The one library all bases (real folders) are in, or NULL with *why saying which differ. g_free. */
static char* library_root(GPtrArray*         bases,
                          const GPtrArray*   places,
                          const char* const* defaults,
                          const Naming*      n,
                          char**             why) {
    GPtrArray* preal = g_ptr_array_new_with_free_func(free);
    if (places) {
        for (guint i = 0; i < places->len; i++) {
            char* p = place_path(places->pdata[i]);
            char* r = realpath(p, NULL);
            if (r)
                g_ptr_array_add(preal, r);
            g_free(p);
        }
    }
    else {
        for (const char* const* d = defaults; *d; d++) {
            char* p = place_path(*d);
            char* r = realpath(p, NULL);
            if (r)
                g_ptr_array_add(preal, r);
            g_free(p);
        }
    }
    GPtrArray* roots = g_ptr_array_new_with_free_func(g_free);
    for (guint i = 0; i < bases->len; i++)
        g_ptr_array_add(roots, root_of(bases->pdata[i], preal, n));
    char* found = NULL;
    for (guint r = 0; r < roots->len && !found; r++) {
        int all = 1;
        for (guint i = 0; i < bases->len && all; i++)
            all = is_under(bases->pdata[i], roots->pdata[r]);
        if (all)
            found = g_strdup(roots->pdata[r]);
    }
    if (!found) {
        guint j = 1;
        while (j < roots->len && !strcmp(roots->pdata[j], roots->pdata[0]))
            j++;
        *why = g_strdup_printf("%s and %s are in different libraries (%s and %s)",
                               (char*)bases->pdata[0],
                               (char*)bases->pdata[j < roots->len ? j : 0],
                               (char*)roots->pdata[0],
                               (char*)roots->pdata[j < roots->len ? j : 0]);
    }
    g_ptr_array_free(roots, TRUE);
    g_ptr_array_free(preal, TRUE);
    return found;
}

/* Usage text, in the style of GNU --help. */
static void usage(void) {
    fputs(
        "Usage: qtag [OPTION]... [DIR | PHOTO]...\n"
        "Tag the photos and videos under each DIR, recursively, and each PHOTO named (only those:\n"
        "qtag wedding-*.jpg shows just the wedding photos). Without one, qtag opens the first of\n"
        "~/Pictures/library, ~/Pictures, ~/Photos/library, ~/Photos, ~/Pics/library, ~/Pics and a few\n"
        "more that has photos (the [places] list in ~/.config/qtag/qtag.cfg; see qtag.cfg(5)),\n"
        "else the current directory.\n"
        "Everything named must be in one library: qtag looks up from them for its top folder (a\n"
        "[places] folder, else where the [naming] pattern fits, else one holding qtag-index.csv\n"
        "or qtag.cfg), which holds the index file and anchors the naming pattern.\n"
        "Tags are stored in each photo's own XMP metadata (dc:subject), or for videos, raw\n"
        "and other images in an XMP sidecar beside the file (clip.mp4.xmp); there is no database.\n"
        "\n"
        "Mandatory arguments to long options are mandatory for short options too.\n"
        "  -n, --no-recurse      browse only the photos in DIR itself, not its subdirectories\n"
        "  -r, --read-only       view only: nothing is changed or written (no tags, photos, trash,\n"
        "                          index file or default config); what cannot be used is dimmed\n"
        "  -k, --cache=FILE      keep the photo index in FILE instead of LIBRARY/qtag-index.csv\n"
        "      --no-cache        do not read or write a photo index\n"
        "      --no-state        do not remember the last photo and view (grid or photo) for next time\n"
        "  -c, --config=FILE     read the tagging policy from FILE\n"
        "      --no-policy       do not enforce the tagging policy this session\n"
        "      --check           report tags that break the tagging policy or are untidy,\n"
        "                          then exit (nothing is changed)\n"
        "      --check-paths     report photos whose file name or folder does not match their date\n"
        "                          under the [naming] pattern, and what each would become; then exit\n"
        "                          (nothing is changed)\n"
        "      --fix-paths       rename and move those photos, then exit; date conflicts and names\n"
        "                          already in use are reported and left alone\n"
        "      --convert         with --check-paths, --fix-paths or --import: also convert stills whose\n"
        "                          format is not in allowed-formats to preferred-format (JPEG). HEIC and\n"
        "                          AVIF are converted anyway (always-convert in qtag.cfg)\n"
        "      --reindex[=auto|all]  bring the index file up to date without opening a window, then\n"
        "                          exit: auto (the default) reads only photos that changed, all reads\n"
        "                          every photo again (the value must be attached with '=')\n"
        "      --import=PATH     copy the photos in PATH (a file or a folder; repeat the option) into the\n"
        "                          library, filed as the [naming] pattern says, then exit; one with the\n"
        "                          same name and contents is skipped, one with the same name only gets -2\n"
        "      --move            with --import: move them in instead (the originals are removed)\n"
        "      --dedupe[=PREFER] with --import: a photo whose picture (not its tags) is already in the\n"
        "                          library, under any name, is not brought in again; its tags, comment,\n"
        "                          date and rating are merged into the one there. PREFER is existing\n"
        "                          (the default) or new: whose date and rating win when they differ.\n"
        "                          The value must be attached with '='. [import] in the config file\n"
        "                          can turn this on for every import\n"
        "      --no-dedupe       with --import: do not, whatever the config file says\n"
        "      --dry-run         with --import: say what would be brought in or merged; change nothing\n"
        "      --split-commas    rewrite tags like \"Dogs, cats\" as separate tags, then exit\n"
        "      --test-only=WHAT  print what qtag worked out, then exit (changes nothing):\n"
        "                          ARGS   : the library, index file and photos the arguments came to\n"
        "                          NAMES  : each file name, how its path reads under [naming] and\n"
        "                                   what would happen to it\n"
        "                          CONFIG : the config values as qtag interpreted them\n"
        "                          TAGS   : the tags on every photo\n"
        "  -h, --help            display this help and exit\n"
        "      --version         output version information and exit\n"
        "\n"
        "The tagging policy (group tags that need a subtag, synonyms, rewrite rules) is\n"
        "read from DIR/qtag.cfg, else ~/.config/qtag/qtag.cfg, which is created with the\n"
        "defaults when missing; see qtag.cfg(5).  The keys are listed in the window and in\n"
        "qtag(1).\n"
        "\n"
        "Exit status:\n"
        " 0  if OK,\n"
        " 1  if there are no photos, a file cannot be read, the policy file is wrong,\n"
        "    or --check, --check-paths or --fix-paths found problems,\n"
        " 2  if the command line is wrong.\n",
        stdout);
}

/* Value of --opt=VALUE, --opt VALUE, -o VALUE or -oVALUE (advancing *i); NULL if argv[*i] is not that option. */
static const char* opt_value(int argc, char** argv, int* i, const char* opt) {
    size_t n = strlen(opt);
    if (strncmp(argv[*i], opt, n))
        return NULL;
    if (opt[1] != '-' && argv[*i][n]) /* short option with the value attached: -kFILE */
        return argv[*i] + n;
    if (argv[*i][n] == '=')
        return argv[*i] + n + 1;
    if (argv[*i][n] == 0 && *i + 1 < argc)
        return argv[++*i];
    if (argv[*i][n] == 0) {
        fprintf(stderr,
                "qtag: option '%s' requires an argument\n"
                "Try 'qtag --help' for more information.\n",
                opt);
        exit(2);
    }
    return NULL;
}

/* Entry point. */
int main(int argc, char** argv) {
    GPtrArray*  args       = g_ptr_array_new(); /* the DIR and PHOTO arguments */
    const char* cache_opt  = NULL;
    const char* config_opt = NULL;
    const char* v;
    int         no_policy =  0;
    int         no_cache  =  0;
    int         split     =  0;
    int         recurse   =  1;
    int         only_args =  0;
    int         check     =  0;
    int         read_only =  0;
    int         no_state  =  0;
    int         chk_paths =  0;
    int         fix_paths =  0;
    int         convert   =  0;
    int         reindex   =  0; /* 1 auto, 2 all */
    const char* test_only = NULL;
    GPtrArray*  imports   = g_ptr_array_new();
    int         move_in   =  0;
    int         dedupe    = -1; /* -1: as the config says, 0 off, 1 on */
    int         prefer    = -1; /* -1: as the config says, 0 existing, 1 new */
    int         dry_run   =  0;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (only_args || a[0] != '-' || !a[1])
            g_ptr_array_add(args, (gpointer)a);
        else if (!strcmp(a, "--"))
            only_args = 1;
        else if ((v = opt_value(argc, argv, &i, "--cache")) || (v = opt_value(argc, argv, &i, "-k")))
            cache_opt = v;
        else if ((v = opt_value(argc, argv, &i, "--config")) || (v = opt_value(argc, argv, &i, "-c")))
            config_opt = v;
        else if (!strcmp(a, "--no-policy"))
            no_policy = 1;
        else if (!strcmp(a, "--no-state"))
            no_state = 1;
        else if (!strcmp(a, "--no-cache"))
            no_cache = 1;
        else if (!strcmp(a, "--no-recurse") || !strcmp(a, "-n"))
            recurse = 0;
        else if (!strcmp(a, "--read-only") || !strcmp(a, "-r"))
            read_only = 1;
        else if (!strcmp(a, "--split-commas"))
            split = 1;
        else if (!strcmp(a, "--check"))
            check = 1;
        else if (!strcmp(a, "--check-paths"))
            chk_paths = 1;
        else if (!strcmp(a, "--fix-paths"))
            fix_paths = 1;
        else if (!strcmp(a, "--convert"))
            convert = 1;
        else if (!strcmp(a, "--move"))
            move_in = 1;
        else if (!strcmp(a, "--dedupe") || !strncmp(a, "--dedupe=", 9)) {
            dedupe = 1;
            if (a[8] == '=') {
                if (!strcmp(a + 9, "existing") || !strcmp(a + 9, "old"))
                    prefer = 0;
                else if (!strcmp(a + 9, "new") || !strcmp(a + 9, "incoming"))
                    prefer = 1;
                else {
                    fprintf(stderr,
                            "qtag: --dedupe=%s: use existing or new\n"
                            "Try 'qtag --help' for more information.\n",
                            a + 9);
                    return 2;
                }
            }
        }
        else if (!strcmp(a, "--no-dedupe"))
            dedupe = 0;
        else if (!strcmp(a, "--dry-run"))
            dry_run = 1;
        else if ((v = opt_value(argc, argv, &i, "--import")))
            g_ptr_array_add(imports, (gpointer)v);
        else if (!strcmp(a, "--reindex") || !strcmp(a, "--reindex=auto"))
            reindex = 1;
        else if (!strcmp(a, "--reindex=all") || !strcmp(a, "--reindex=force"))
            reindex = 2;
        else if (!strncmp(a, "--reindex=", 10)) {
            fprintf(stderr,
                    "qtag: --reindex=%s: use auto or all\n"
                    "Try 'qtag --help' for more information.\n",
                    a + 10);
            return 2;
        }
        else if ((v = opt_value(argc, argv, &i, "--test-only")))
            test_only = v;
        else if (!strcmp(a, "--version")) {
            printf(
                "qtag %s\n"
                "Copyright (c) 2026 Uncle Spook.\n"
                "License MIT: <https://opensource.org/licenses/MIT>.\n",
                QTAG_VERSION);
            return 0;
        }
        else if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage();
            return 0;
        }
        else {
            fprintf(stderr,
                    "qtag: unrecognized option '%s'\n"
                    "Try 'qtag --help' for more information.\n",
                    a);
            return 2;
        }
    }
    if (move_in && !imports->len) {
        fprintf(stderr,
                "qtag: --move goes with --import\n"
                "Try 'qtag --help' for more information.\n");
        return 2;
    }
    if ((dedupe >= 0 || dry_run) && !imports->len) {
        fprintf(stderr,
                "qtag: %s goes with --import\n"
                "Try 'qtag --help' for more information.\n",
                dry_run  ? "--dry-run"
                : dedupe ? "--dedupe"
                         : "--no-dedupe");
        return 2;
    }
    if (imports->len && (read_only || split || check || chk_paths || fix_paths || reindex || test_only)) {
        fprintf(stderr,
                "qtag: --import cannot be used with --read-only or the other checking and fixing modes\n"
                "Try 'qtag --help' for more information.\n");
        return 2;
    }
    if (read_only && (split || fix_paths)) {
        fprintf(stderr,
                "qtag: %s changes photos, so it cannot be used with --read-only\n"
                "Try 'qtag --help' for more information.\n",
                split ? "--split-commas" : "--fix-paths");
        return 2;
    }
    if (reindex && (read_only || no_cache)) {
        fprintf(stderr,
                "qtag: --reindex writes the index file, so it cannot be used with %s\n"
                "Try 'qtag --help' for more information.\n",
                read_only ? "--read-only" : "--no-cache");
        return 2;
    }
    if (split + check + chk_paths + fix_paths + (reindex ? 1 : 0) > 1) {
        fprintf(stderr,
                "qtag: use only one of --split-commas, --check, --check-paths, --fix-paths and --reindex\n"
                "Try 'qtag --help' for more information.\n");
        return 2;
    }
    if (test_only && g_ascii_strcasecmp(test_only, "args") && g_ascii_strcasecmp(test_only, "names") &&
        g_ascii_strcasecmp(test_only, "config") && g_ascii_strcasecmp(test_only, "tags")) {
        fprintf(stderr,
                "qtag: --test-only=%s: use ARGS, NAMES, CONFIG or TAGS\n"
                "Try 'qtag --help' for more information.\n",
                test_only);
        return 2;
    }
    if (convert && !imports->len && !chk_paths && !fix_paths &&
        !(test_only && !g_ascii_strcasecmp(test_only, "names"))) {
        fprintf(stderr,
                "qtag: --convert goes with --import, --check-paths or --fix-paths\n"
                "Try 'qtag --help' for more information.\n");
        return 2;
    }
    int      cli    = split || check || chk_paths || fix_paths || reindex || test_only || imports->len; /* no window */
    GString* warn   = g_string_new(NULL); /* config problems to show in the window */
    char*    warned = NULL;               /* the file already warned about */

    /* The user's config (or --config): the [places] list, and the naming pattern for finding the library's root,
     * before the library (and so its own qtag.cfg) is known. */
    Policy* up = NULL;
    Naming* un = NULL;
    char*   ucfg =
        config_opt ? g_strdup(config_opt) : g_build_filename(g_get_user_config_dir(), "qtag", "qtag.cfg", NULL);
    if (!no_policy) {
        char perr[300] = "";
        up             = g_file_test(ucfg, G_FILE_TEST_EXISTS) ? policy_load(ucfg, perr, sizeof perr) : NULL;
        if (*perr && cli) {
            fprintf(stderr,
                    "qtag: %s: %s\n"
                    "  (fix it, or run with --no-policy)\n",
                    ucfg,
                    perr);
            return 1;
        }
        if (*perr) { /* the window says so; the built-in places are used */
            fprintf(stderr, "qtag: %s: %s\n", ucfg, perr);
            g_string_append_printf(warn,
                                   "%s:\n"
                                   "%s\n"
                                   "\n"
                                   "The built-in folder list, tagging policy and naming pattern are not "
                                   "used from it this session.\n",
                                   ucfg,
                                   perr);
            warned = g_strdup(ucfg);
        }
    }
    if (!warned) {
        char e2[300] = "";
        un           = naming_load(g_file_test(ucfg, G_FILE_TEST_EXISTS) ? ucfg : NULL, e2, sizeof e2);
    }
    g_free(ucfg);

    PhotoList pl         = {0};
    char*     root       = NULL;
    int       whole      = 1;    /* the whole library, not some of its files or folders */
    char*     first_file = NULL; /* the first PHOTO argument: the session starts there */
    if (!args->len) {
        root = default_root(&pl, recurse, up);
        if (!root) {
            root = realpath(".", NULL);
            photolist_scan(&pl, root, recurse);
        }
        whole = recurse;
    }
    else {
        GPtrArray* bases = g_ptr_array_new_with_free_func(free); /* each argument's folder */
        for (guint i = 0; i < args->len; i++) {
            const char* a    = args->pdata[i];
            char*       real = realpath(a, NULL);
            struct stat st;
            if (!real || stat(real, &st) != 0) {
                fprintf(stderr, "qtag: cannot open %s\n", a);
                return 1;
            }
            if (S_ISDIR(st.st_mode)) {
                photolist_add_dir(&pl, real, recurse);
                g_ptr_array_add(bases, real);
            }
            else if (S_ISREG(st.st_mode) && media_kind(real) != MEDIA_NONE) {
                photolist_add(&pl, real);
                if (!first_file)
                    first_file = g_strdup(real);
                char* d = g_path_get_dirname(real);
                g_ptr_array_add(bases, strdup(d));
                g_free(d);
                free(real);
            }
            else {
                fprintf(stderr, "qtag: %s is not a photo, video or folder\n", a);
                return 1;
            }
        }
        photolist_sort(&pl);
        const GPtrArray* places = policy_places(up);
        char*            why    = NULL;
        root                    = library_root(bases, places ? places : NULL, default_places, un, &why);
        if (!root) {
            fprintf(stderr,
                    "qtag: %s\n"
                    "Open one library at a time.\n",
                    why);
            return 2;
        }
        whole = recurse && bases->len == 1 && !first_file && !strcmp(bases->pdata[0], root);
        g_ptr_array_free(bases, TRUE);
    }
    naming_free(un); /* up stays: --test-only=CONFIG shows its places */
    if (pl.n == 0) {
        fprintf(stderr, "qtag: no photos or videos %s %s\n", recurse ? "under" : "in", root);
        return 1;
    }
    if (split) {
        int changed = 0;
        int bad     = 0;
        for (size_t i = 0; i < pl.n; i++) {
            char err[160] = "";
            int  r        = retag_split_file(pl.paths[i], err, sizeof err);
            if (r > 0)
                changed++;
            if (r < 0) {
                bad++;
                fprintf(stderr, "%s: %s\n", pl.paths[i], err);
            }
        }
        printf("split commas: %d files changed, %d errors\n", changed, bad);
        return bad ? 1 : 0;
    }
    long start      = first_file ? photolist_find(&pl, first_file) : 0;
    int  start_grid = 0;
    if (start < 0)
        start = 0;
    if (!first_file && !no_state && !cli) { /* folders: go back to where you were */
        char* rel = NULL;
        int   gr  = 0;
        if (state_load(root, &rel, &gr)) {
            char* full = g_build_filename(root, rel, NULL);
            long  at   = photolist_find(&pl, full);
            if (at >= 0) {
                start      = at;
                start_grid = gr;
            }
            g_free(full);
            g_free(rel);
        }
    }
    char* cache = no_cache ? NULL : cache_opt ? g_strdup(cache_opt) : g_build_filename(root, "qtag-index.csv", NULL);
    if (test_only && !g_ascii_strcasecmp(test_only, "args")) { /* what the arguments came to, then stop */
        printf(
            "library: %s\n"
            "whole: %s\n"
            "index: %s\n"
            "start: %s\n"
            "photos: %zu\n",
            root,
            whole ? "yes" : "no",
            cache ? cache : "-",
            pl.n ? pl.paths[start] : "-",
            pl.n);
        for (size_t i = 0; i < pl.n; i++)
            printf("%s\n", pl.paths[i]);
        return 0;
    }
    g_free(first_file);
    if (reindex)
        return reindex_run(&pl, root, cache, reindex == 2, whole, stdout);

    /* The config file: --config, else the library's own, else the user's (written with the defaults when missing,
     * unless nothing may be written or the policy is off). */
    Policy* policy = NULL;
    char*   cfg    = NULL;
    {
        char* here = g_build_filename(root, "qtag.cfg", NULL);
        if (config_opt)
            cfg = g_strdup(config_opt);
        else if (g_file_test(here, G_FILE_TEST_EXISTS))
            cfg = g_strdup(here);
        else {
            cfg = g_build_filename(g_get_user_config_dir(), "qtag", "qtag.cfg", NULL);
            if (!g_file_test(cfg, G_FILE_TEST_EXISTS) && (read_only || no_policy)) {
                g_free(cfg); /* a viewer writes nothing, not even the default policy */
                cfg = NULL;
            }
            else if (!g_file_test(cfg, G_FILE_TEST_EXISTS)) {
                char* dir = g_path_get_dirname(cfg);
                g_mkdir_with_parents(dir, 0755);
                g_free(dir);
                if (g_file_set_contents(cfg, policy_default_text(), -1, NULL))
                    fprintf(stderr, "qtag: wrote the default tagging policy to %s\n", cfg);
            }
        }
        g_free(here);
    }
    int same_file = cfg && warned && !strcmp(cfg, warned); /* its problem is already in warn */
    if (!no_policy && cfg && !chk_paths && !fix_paths) {
        char perr[300] = "";
        policy         = policy_load(cfg, perr, sizeof perr);
        if (!policy && cli) {
            fprintf(stderr,
                    "qtag: %s: %s\n"
                    "  (fix it, or run with --no-policy)\n",
                    cfg,
                    perr);
            return 1;
        }
        if (!policy && !same_file) {
            fprintf(stderr, "qtag: %s: %s\n", cfg, perr);
            g_string_append_printf(warn,
                                   "%s:\n"
                                   "%s\n"
                                   "\n"
                                   "The tagging policy is off this session.\n",
                                   cfg,
                                   perr);
        }
    }
    Naming* naming = NULL;
    if (!check) {
        char nerr[300] = "";
        naming         = naming_load(cfg, nerr, sizeof nerr);
        if (!naming && cli) {
            fprintf(stderr, "qtag: %s: %s\n", cfg, nerr);
            return 1;
        }
        if (!naming && !same_file) {
            fprintf(stderr, "qtag: %s: %s\n", cfg, nerr);
            g_string_append_printf(warn,
                                   "%s%s:\n"
                                   "%s\n"
                                   "\n"
                                   "Keeping file names and folders in step with dates is off this "
                                   "session.\n",
                                   warn->len ? "\n" : "",
                                   cfg,
                                   nerr);
        }
    }
    g_free(warned);

    if (imports->len) {
        int missing = 0;
        for (guint i = 0; i < imports->len; i++) {
            const char* ip = imports->pdata[i];
            if (g_file_test(ip, G_FILE_TEST_EXISTS))
                continue;
            fprintf(stderr,
                    "qtag: --import: %s: no such file or folder%s\n",
                    ip,
                    ip[0] == '~' ? " (the shell expands ~ only at the start of a word: write --import ~/dir, or "
                                   "--import \"$HOME/dir\", not --import=~/dir)"
                                 : "");
            missing++;
        }
        if (missing)
            return 2;
        int        pnew  = 0;
        int        cfgd  = policy_import_dedupe(policy, &pnew);
        ImportOpts io    = {.move       = move_in,
                            .dry_run    = dry_run,
                            .convert    = convert,
                            .dedupe     = dedupe >= 0 ? dedupe : cfgd,
                            .prefer_new = prefer >= 0 ? prefer : pnew,
                            .policy     = policy};
        char*      cpath = no_cache ? NULL : g_build_filename(root, "qtag-content.csv", NULL);
        io.cache         = cpath;
        long bad         = import_run(imports, root, naming, &io, stdout);
        g_free(cpath);
        return bad ? 1 : 0;
    }
    if (check)
        return check_run(&pl, root, policy, stdout) ? 1 : 0;
    if (test_only && !g_ascii_strcasecmp(test_only, "names")) {
        if (!naming_on(naming)) {
            fprintf(stderr, "qtag: the [naming] pattern is empty\n");
            return 1;
        }
        printf("# pattern: %s\n", naming_pattern(naming));
        pathfix_dump(&pl, root, naming, cache, convert, stdout);
        return 0;
    }
    if (test_only && !g_ascii_strcasecmp(test_only, "tags")) {
        pathfix_dump_tags(&pl, root, cache, stdout);
        return 0;
    }
    if (test_only && !g_ascii_strcasecmp(test_only, "config")) {
        const GPtrArray* pls = policy_places(up);
        printf(
            "# library: %s\n"
            "# config file: %s\n"
            "# index file: %s\n"
            "# tagging policy: %s\n",
            root,
            cfg ? cfg : "none (built-in defaults)",
            cache ? cache : "none",
            no_policy ? "off (--no-policy)"
            : policy  ? "on"
                      : "none");
        policy_dump(policy, stdout);
        printf("[places]  (%s)\n", pls ? "from the user's config file" : "built-in");
        if (pls)
            for (guint i = 0; i < pls->len; i++)
                printf("%s =\n", (char*)pls->pdata[i]);
        else
            for (const char* const* d = default_places; *d; d++)
                printf("%s =\n", *d);
        naming_dump(naming, stdout);
        return 0;
    }
    if (chk_paths || fix_paths) {
        if (!naming_on(naming)) {
            fprintf(stderr, "qtag: %s has an empty [naming] pattern: nothing to check\n", cfg ? cfg : "the config");
            return 1;
        }
        return pathfix_run(&pl, root, naming, cache, fix_paths, convert, stdout) ? 1 : 0;
    }

    gtk_init(&argc, &argv);
    if (!media_init(&argc, &argv))
        fprintf(stderr, "qtag: GStreamer did not start: videos show no picture and do not play\n");
    return ui_run(&pl,
                  start,
                  cache,
                  root,
                  whole,
                  policy,
                  cfg,
                  naming,
                  warn->len ? warn->str : NULL,
                  read_only,
                  start_grid,
                  !no_state);
}
