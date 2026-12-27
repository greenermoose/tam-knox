/* The one table of tam-knox's keys: libtam-tui turns it into the keys, the
 * hints, the menus, the help and --binds. */
#ifndef KNOX_BINDS_H
#define KNOX_BINDS_H

#include "knox.h"

#include <stdio.h>

/* What has the keys. Each has its own menu and hints; the keys that are not
 * its own are those of view "default". */
#define VIEW_REPOS    "repos"
#define VIEW_CHANGES  "changes"
#define VIEW_EXPLORER "explorer"
#define VIEW_GRAPH    "graph"
#define VIEW_COMMIT   "commit"
#define VIEW_FILE     "file"
#define VIEW_BRANCHES "branches"
#define VIEW_STASHES  "stashes"

/* The keys in effect: the table, then keymap.ini (`km`, which must outlive
 * the result), then with `user` the shared action files. NULL on failure,
 * with the reason in err. When only the action files are at fault the other
 * keys stand, again with the reason in err. */
tam_tui_actions_t *knox_actions_new(const knox_keymap_t *km, bool user,
                                    char *err, size_t cap);

/* One "view<TAB>key<TAB>action<TAB>title" line for each key. -1 when writing
 * fails. */
int knox_binds_print(const tam_tui_actions_t *actions, FILE *out);

#endif
