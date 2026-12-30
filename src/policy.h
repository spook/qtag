/* policy.h: the tagging policy from the INI config file: group tags that need a subtag, synonyms, rewrite rules. */
#ifndef QTAG_POLICY_H
#define QTAG_POLICY_H

#include <glib.h>
#include <stdio.h>

typedef struct Policy Policy;

/* The default config file text (static). */
const char* policy_default_text(void);

/* Load an INI file (or, with text, parse that). NULL on error (err says why). */
Policy* policy_load(const char* file, char* err, size_t errlen);
Policy* policy_parse(const char* text, char* err, size_t errlen);
void    policy_free(Policy* p);

/* The group tag that tag is (ignoring case), if it is a bare group tag that needs a subtag; NULL if it is fine. Hide
 * (and the older Hidden) is always fine: on its own it hides a photo. */
const char* policy_bare_group(const Policy* p, const char* tag);

/* The [synonyms] name for tag (anything under a synonym moves along), g_malloc'd; a copy when none applies. *rule
 * (may be NULL) gets the synonym matched or NULL. */
char* policy_synonym(const Policy* p, const char* tag, const char** rule);

/*
 * The tag to store for a typed or clicked tag: synonyms first, then the first matching [rewrite] rule (the longest
 * "from" wins) turns from, or anything under it, into its target; a YYYY part becomes year (or is dropped when year is
 * 0). g_malloc'd; a copy of tag when no rule matches. *rule (may be NULL) gets the rule's "from" or NULL.
 */
char* policy_rewrite(const Policy* p, const char* tag, int year, const char** rule);

/* The folders of the [places] section, in file order, as written (g_free'd with the policy); NULL when there is none.
 */
const GPtrArray* policy_places(const Policy* p);

/* The [import] section: 1 when dedupe is on; *prefer_new (may be NULL) is 1 when the imported copy wins a disagreement
 * about the date or rating. (0 and 0 with no policy.) */
int policy_import_dedupe(const Policy* p, int* prefer_new);

/* Print the groups, synonyms and rewrite rules as read, one per line under their section names. */
void policy_dump(const Policy* p, FILE* out);

/* Counts, for messages. */
int policy_ngroups(const Policy* p);
int policy_nrules(const Policy* p);
int policy_nsynonyms(const Policy* p);

#endif
