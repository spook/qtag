/* policy.c: tagging policy (INI file via GKeyFile). */
#include "policy.h"

#include <string.h>

#include "tagname.h"

struct Policy {
    GPtrArray *groups; /* normalized tag names */
    GPtrArray *from, *to;
};

static const char DEFAULT_TEXT[] =
    "# qtag tagging policy (INI). Lines starting with # are comments; names are matched ignoring case.\n"
    "# Run qtag with --no-policy to switch all of this off for a session.\n"
    "\n"
    "[groups]\n"
    "# Tags that only group others: a photo gets People/Jane Doe, never plain People.\n"
    "# qtag refuses to add one of these on its own (photos that already have one keep it until you edit it).\n"
    "# One per line, with nothing after the =.\n"
    "People =\n"
    "Animals =\n"
    "Critters =\n"
    "Events =\n"
    "Events/Holidays =\n"
    "Places =\n"
    "Things =\n"
    "\n"
    "[rewrite]\n"
    "# typed tag = the tag stored instead. Anything under the typed tag moves along\n"
    "# (Events/Christmas/Morning -> Events/Holidays/Christmas/2026/Morning).\n"
    "# A YYYY part becomes the photo's year (from its date); it is left out when the photo has no date.\n"
    "Events/Christmas = Events/Holidays/Christmas/YYYY\n";

/* Default text. */
const char *policy_default_text(void) {
    return DEFAULT_TEXT;
}

/* Free. */
void policy_free(Policy *p) {
    if (!p)
        return;
    g_ptr_array_free(p->groups, TRUE);
    g_ptr_array_free(p->from, TRUE);
    g_ptr_array_free(p->to, TRUE);
    g_free(p);
}

/* Build from a GKeyFile. */
static Policy *from_keyfile(GKeyFile *kf, char *err, size_t errlen) {
    Policy *p = g_new0(Policy, 1);
    p->groups = g_ptr_array_new_with_free_func(g_free);
    p->from   = g_ptr_array_new_with_free_func(g_free);
    p->to     = g_ptr_array_new_with_free_func(g_free);
    gsize  ng;
    char **secs = g_key_file_get_groups(kf, &ng);
    for (gsize s = 0; s < ng; s++) {
        gboolean grp = !g_ascii_strcasecmp(secs[s], "groups"), rw = !g_ascii_strcasecmp(secs[s], "rewrite");
        if (!grp && !rw) {
            g_snprintf(err, errlen, "unknown section [%s] (known: [groups], [rewrite])", secs[s]);
            g_strfreev(secs);
            policy_free(p);
            return NULL;
        }
        gsize  nk;
        char **keys = g_key_file_get_keys(kf, secs[s], &nk, NULL);
        for (gsize k = 0; k < nk; k++) {
            char *t = tag_normalize(keys[k]);
            if (!t) {
                g_snprintf(err, errlen, "[%s]: \"%s\" is not a valid tag", secs[s], keys[k]);
                g_strfreev(keys);
                g_strfreev(secs);
                policy_free(p);
                return NULL;
            }
            if (grp) {
                g_ptr_array_add(p->groups, t);
                continue;
            }
            char *v  = g_key_file_get_string(kf, secs[s], keys[k], NULL);
            char *to = v ? tag_normalize(v) : NULL;
            g_free(v);
            if (!to) {
                g_snprintf(err, errlen, "[rewrite] %s: the target is not a valid tag", t);
                g_free(t);
                g_strfreev(keys);
                g_strfreev(secs);
                policy_free(p);
                return NULL;
            }
            g_ptr_array_add(p->from, t);
            g_ptr_array_add(p->to, to);
        }
        g_strfreev(keys);
    }
    g_strfreev(secs);
    /* the most specific rule first: longest "from" (stable, so equal lengths keep file order) */
    for (guint i = 1; i < p->from->len; i++)
        for (guint j = i; j > 0 && strlen(p->from->pdata[j]) > strlen(p->from->pdata[j - 1]); j--) {
            gpointer t            = p->from->pdata[j];
            p->from->pdata[j]     = p->from->pdata[j - 1];
            p->from->pdata[j - 1] = t;
            t                     = p->to->pdata[j];
            p->to->pdata[j]       = p->to->pdata[j - 1];
            p->to->pdata[j - 1]   = t;
        }
    return p;
}

/* Parse text. */
Policy *policy_parse(const char *text, char *err, size_t errlen) {
    GKeyFile *kf = g_key_file_new();
    GError   *e  = NULL;
    Policy   *p  = NULL;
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
Policy *policy_load(const char *file, char *err, size_t errlen) {
    char *txt = NULL;
    if (!g_file_get_contents(file, &txt, NULL, NULL)) {
        g_snprintf(err, errlen, "cannot read %s", file);
        return NULL;
    }
    Policy *p = policy_parse(txt, err, errlen);
    g_free(txt);
    return p;
}

/* Bare group tag? */
const char *policy_bare_group(const Policy *p, const char *tag) {
    for (guint i = 0; p && i < p->groups->len; i++)
        if (tag_same(tag, p->groups->pdata[i]))
            return p->groups->pdata[i];
    return NULL;
}

/* Apply the first matching rule, then fill in YYYY. */
char *policy_rewrite(const Policy *p, const char *tag, int year, const char **rule) {
    if (rule)
        *rule = NULL;
    for (guint i = 0; p && i < p->from->len; i++) {
        const char *f    = p->from->pdata[i];
        const char *rest = tag_same(tag, f) ? "" : tag_under(tag, f);
        if (!rest)
            continue;
        if (rule)
            *rule = f;
        char   **parts = g_strsplit(p->to->pdata[i], "/", -1);
        GString *g     = g_string_new(NULL);
        for (char **q = parts; *q; q++) {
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
        return g_string_free(g, FALSE);
    }
    return g_strdup(tag);
}

/* Counts. */
int policy_ngroups(const Policy *p) {
    return p ? (int)p->groups->len : 0;
}
int policy_nrules(const Policy *p) {
    return p ? (int)p->from->len : 0;
}
