/* qtag: quick photo tagger. Plain C, GTK3. */
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "policy.h"
#include "retag.h"
#include "scan.h"
#include "ui.h"
#include "version.h"

/* Usage text. */
static void usage(void) {
    puts(
        "usage: qtag [--no-recurse] [--cache FILE | --no-cache] [--config FILE | --no-policy] [--split-commas]\n"
        "            [--version] [DIR | PHOTO.jpg]\n"
        "  Browses every JPEG under DIR (default: current directory), recursively.\n"
        "  --no-recurse (-n): browse only the JPEGs in DIR itself, not its subdirectories.\n"
        "  Given a PHOTO, browses its directory and starts on that photo.\n"
        "  Tagging policy (group tags that need a subtag, rewrite rules) is read from DIR/qtag.cfg,\n"
        "  else ~/.config/qtag/qtag.cfg (created with the defaults if missing), or --config FILE.\n"
        "  --no-policy: do not enforce it this session.\n"
        "  --split-commas: rewrite tags like \"Dogs, cats\" as separate tags, then exit.\n"
        "  A slash makes a hierarchy: Critters/Dogs/Tyler (Tab completes one part at a time).\n"
        "  Tags are stored in each photo's embedded XMP dc:subject.\n"
        "  An index (one CSV line per photo: path, size, change time, date, tags) is kept in\n"
        "  DIR/qtag-index.csv (or FILE); it is only a speed-up: photos whose line is missing or\n"
        "  out of date are read again by the background scan.");
}

/* Entry point. */
int main(int argc, char **argv) {
    const char *arg       = ".";
    const char *cache_opt = NULL, *config_opt = NULL;
    int         no_policy = 0;
    int         no_cache = 0, split = 0, recurse = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--cache") && i + 1 < argc) {
            cache_opt = argv[++i];
            continue;
        }
        if (!strcmp(argv[i], "--config") && i + 1 < argc) {
            config_opt = argv[++i];
            continue;
        }
        if (!strcmp(argv[i], "--no-policy")) {
            no_policy = 1;
            continue;
        }
        if (!strcmp(argv[i], "--no-cache")) {
            no_cache = 1;
            continue;
        }
        if (!strcmp(argv[i], "--no-recurse") || !strcmp(argv[i], "-n")) {
            recurse = 0;
            continue;
        }
        if (!strcmp(argv[i], "--split-commas")) {
            split = 1;
            continue;
        }
        if (!strcmp(argv[i], "--version")) {
            printf("qtag %s\n", QTAG_VERSION);
            return 0;
        }
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            usage();
            return 0;
        }
        arg = argv[i];
    }

    struct stat st;
    if (stat(arg, &st) != 0) {
        fprintf(stderr, "qtag: cannot open %s\n", arg);
        return 1;
    }
    char *real = realpath(arg, NULL);
    char *root = S_ISDIR(st.st_mode) ? g_strdup(real) : g_path_get_dirname(real);

    PhotoList pl;
    photolist_scan(&pl, root, recurse);
    if (pl.n == 0) {
        fprintf(stderr, "qtag: no JPEG files %s %s\n", recurse ? "under" : "in", root);
        return 1;
    }
    if (split) {
        int changed = 0, bad = 0;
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
    long start = S_ISDIR(st.st_mode) ? 0 : photolist_find(&pl, real);
    if (start < 0)
        start = 0;
    char *cache = no_cache ? NULL : cache_opt ? g_strdup(cache_opt) : g_build_filename(root, "qtag-index.csv", NULL);
    free(real);

    Policy *policy = NULL;
    char   *cfg    = NULL;
    if (!no_policy) {
        char *here = g_build_filename(root, "qtag.cfg", NULL);
        if (config_opt)
            cfg = g_strdup(config_opt);
        else if (g_file_test(here, G_FILE_TEST_EXISTS))
            cfg = g_strdup(here);
        else {
            cfg = g_build_filename(g_get_user_config_dir(), "qtag", "qtag.cfg", NULL);
            if (!g_file_test(cfg, G_FILE_TEST_EXISTS)) {
                char *dir = g_path_get_dirname(cfg);
                g_mkdir_with_parents(dir, 0755);
                g_free(dir);
                if (g_file_set_contents(cfg, policy_default_text(), -1, NULL))
                    fprintf(stderr, "qtag: wrote the default tagging policy to %s\n", cfg);
            }
        }
        g_free(here);
        char perr[300] = "";
        policy         = policy_load(cfg, perr, sizeof perr);
        if (!policy) {
            fprintf(stderr, "qtag: %s: %s\n  (fix it, or run with --no-policy)\n", cfg, perr);
            return 1;
        }
    }

    gtk_init(&argc, &argv);
    return ui_run(&pl, start, cache, root, recurse, policy, cfg);
}
