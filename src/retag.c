/* retag.c: per-file tag rename. */
#include "retag.h"

#include <glib.h>
#include <string.h>

#include "tagname.h"
#include "xmp.h"

/* Is s already in out (ignoring case)? */
static int has(GPtrArray *out, const char *s) {
    for (guint i = 0; i < out->len; i++)
        if (tag_same(out->pdata[i], s))
            return 1;
    return 0;
}

/* Rename in one file. */
int retag_file(const char *path, const char *oldname, const char *newname, char *err, size_t errlen) {
    GPtrArray *in  = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    int        rc  = 0;
    if (xmp_read_tags(path, in) != 0) {
        g_strlcpy(err, "cannot read file", errlen);
        rc = -1;
        goto done;
    }

    int hit = 0;
    for (guint i = 0; i < in->len; i++) {
        const char *t = in->pdata[i];
        const char *rest =
            tag_same(t, oldname) ? "" : tag_under(t, oldname); /* the tag itself or anything beneath it */
        if (rest) {
            hit      = 1;
            char *nn = g_strconcat(newname, rest, NULL);
            if (!has(out, nn))
                g_ptr_array_add(out, nn);
            else
                g_free(nn);
        }
        else if (!has(out, t)) {
            g_ptr_array_add(out, g_strdup(t));
        }
    }
    if (!hit)
        goto done;
    /* nothing really changed (same spelling already)? */
    if (out->len == in->len) {
        int same = 1;
        for (guint i = 0; i < in->len && same; i++)
            same = strcmp(in->pdata[i], out->pdata[i]) == 0;
        if (same)
            goto done;
    }
    rc = xmp_write_tags(path, (char **)out->pdata, out->len, err, errlen) == 0 ? 1 : -1;
done:
    g_ptr_array_free(in, TRUE);
    g_ptr_array_free(out, TRUE);
    return rc;
}

/* Split comma tags in one file. */
int retag_split_file(const char *path, char *err, size_t errlen) {
    GPtrArray *t  = g_ptr_array_new_with_free_func(g_free);
    int        rc = 0;
    if (xmp_read_tags(path, t) != 0) {
        g_strlcpy(err, "cannot read file", errlen);
        rc = -1;
    }
    else if (tags_split_commas(t))
        rc = xmp_write_tags(path, (char **)t->pdata, t->len, err, errlen) == 0 ? 1 : -1;
    g_ptr_array_free(t, TRUE);
    return rc;
}

/* Add and remove tags in one file (exact names, ignoring case). Masks get a bit per add/remove that took effect. */
int retag_apply(const char *path,
                char      **adds,
                int         na,
                char      **removes,
                int         nr,
                unsigned   *add_mask,
                unsigned   *rem_mask,
                char       *err,
                size_t      errlen) {
    GPtrArray *in  = g_ptr_array_new_with_free_func(g_free);
    GPtrArray *out = g_ptr_array_new_with_free_func(g_free);
    int        rc  = 0;
    *add_mask = *rem_mask = 0;
    if (xmp_read_tags(path, in) != 0) {
        g_strlcpy(err, "cannot read file", errlen);
        rc = -1;
        goto done;
    }
    for (guint i = 0; i < in->len; i++) {
        int drop = 0;
        for (int k = 0; k < nr; k++)
            if (tag_same(in->pdata[i], removes[k])) {
                drop = 1;
                if (k < 32)
                    *rem_mask |= 1u << k;
            }
        if (!drop)
            g_ptr_array_add(out, g_strdup(in->pdata[i]));
    }
    for (int k = 0; k < na; k++)
        if (!has(out, adds[k])) {
            g_ptr_array_add(out, g_strdup(adds[k]));
            if (k < 32)
                *add_mask |= 1u << k;
        }
    if (!*add_mask && !*rem_mask)
        goto done;
    rc = xmp_write_tags(path, (char **)out->pdata, out->len, err, errlen) == 0 ? 1 : -1;
done:
    g_ptr_array_free(in, TRUE);
    g_ptr_array_free(out, TRUE);
    return rc;
}
