/* qtag: quick photo tagger. Plain C, GTK3. */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "check.h"
#include "media.h"
#include "naming.h"
#include "pathfix.h"
#include "policy.h"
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

/* Usage text, in the style of GNU --help. */
static void usage(void) {
    fputs(
        "Usage: qtag [OPTION]... [DIR | PHOTO]\n"
        "Tag the photos and videos under DIR, recursively. Without a DIR, qtag opens the first of\n"
        "~/Pictures/library, ~/Pictures, ~/Photos/library, ~/Photos, ~/Pics/library, ~/Pics and a few\n"
        "more that has photos (the [places] list in ~/.config/qtag/qtag.cfg; see qtag.cfg(5)),\n"
        "else the current directory.\n"
        "Given a PHOTO, browse its directory and start on that photo.\n"
        "Tags are stored in each photo's own XMP metadata (dc:subject), or for videos, raw\n"
        "and other images in an XMP sidecar beside the file (clip.mp4.xmp); there is no database.\n"
        "\n"
        "Mandatory arguments to long options are mandatory for short options too.\n"
        "  -n, --no-recurse      browse only the photos in DIR itself, not its subdirectories\n"
        "  -r, --read-only       view only: nothing is changed or written (no tags, photos, trash,\n"
        "                          index file or default config); what cannot be used is dimmed\n"
        "  -k, --cache=FILE      keep the photo index in FILE instead of DIR/qtag-index.csv\n"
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
        "      --split-commas    rewrite tags like \"Dogs, cats\" as separate tags, then exit\n"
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
    const char* arg        = NULL;
    const char* cache_opt  = NULL;
    const char* config_opt = NULL;
    const char* v;
    int         no_policy = 0;
    int         no_cache  = 0;
    int         split     = 0;
    int         recurse   = 1;
    int         only_args = 0;
    int         check     = 0;
    int         read_only = 0;
    int         no_state  = 0;
    int         chk_paths = 0;
    int         fix_paths = 0;
    for (int i = 1; i < argc; i++) {
        const char* a = argv[i];
        if (only_args || a[0] != '-' || !a[1]) {
            if (arg) {
                fprintf(stderr, "qtag: one DIR or PHOTO only ('%s' and '%s')\n", arg, a);
                return 2;
            }
            arg = a;
        }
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
    if (read_only && (split || fix_paths)) {
        fprintf(stderr,
                "qtag: %s changes photos, so it cannot be used with --read-only\n"
                "Try 'qtag --help' for more information.\n",
                split ? "--split-commas" : "--fix-paths");
        return 2;
    }
    if (split + check + chk_paths + fix_paths > 1) {
        fprintf(stderr,
                "qtag: use only one of --split-commas, --check, --check-paths and --fix-paths\n"
                "Try 'qtag --help' for more information.\n");
        return 2;
    }
    int      cli    = split || check || chk_paths || fix_paths; /* no window */
    GString* warn   = g_string_new(NULL);                       /* config problems to show in the window */
    char*    warned = NULL;                                     /* the file already warned about */

    PhotoList pl   = {0};
    char*     root = NULL;
    if (!arg &&
        !no_policy) { /* the places come from the user's config (or --config), read before any folder is known */
        char* ucfg =
            config_opt ? g_strdup(config_opt) : g_build_filename(g_get_user_config_dir(), "qtag", "qtag.cfg", NULL);
        char    perr[300] = "";
        Policy* up        = g_file_test(ucfg, G_FILE_TEST_EXISTS) ? policy_load(ucfg, perr, sizeof perr) : NULL;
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
        root = default_root(&pl, recurse, up);
        policy_free(up);
        g_free(ucfg);
    }
    else if (!arg) {
        root = default_root(&pl, recurse, NULL);
    }
    char*       real = root ? g_strdup(root) : NULL;
    struct stat st;
    if (root) {
        stat(root, &st);
    }
    else {
        if (!arg)
            arg = ".";
        if (stat(arg, &st) != 0) {
            fprintf(stderr, "qtag: cannot open %s\n", arg);
            return 1;
        }
        real = realpath(arg, NULL);
        root = S_ISDIR(st.st_mode) ? g_strdup(real) : g_path_get_dirname(real);
        photolist_scan(&pl, root, recurse);
    }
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
    long start      = S_ISDIR(st.st_mode) ? 0 : photolist_find(&pl, real);
    int  start_grid = 0;
    if (start < 0)
        start = 0;
    if (S_ISDIR(st.st_mode) && !no_state && !cli) { /* a folder: go back to where you were in it */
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
    g_free(real);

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

    if (check)
        return check_run(&pl, root, policy, stdout) ? 1 : 0;
    if (chk_paths || fix_paths) {
        if (!naming_on(naming)) {
            fprintf(stderr, "qtag: %s has an empty [naming] pattern: nothing to check\n", cfg ? cfg : "the config");
            return 1;
        }
        return pathfix_run(&pl, root, naming, cache, fix_paths, stdout) ? 1 : 0;
    }

    gtk_init(&argc, &argv);
    if (!media_init(&argc, &argv))
        fprintf(stderr, "qtag: GStreamer did not start: videos show no picture and do not play\n");
    return ui_run(&pl,
                  start,
                  cache,
                  root,
                  recurse,
                  policy,
                  cfg,
                  naming,
                  warn->len ? warn->str : NULL,
                  read_only,
                  start_grid,
                  !no_state);
}
