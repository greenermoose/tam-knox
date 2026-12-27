#include "binds.h"

#include <stdio.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define HINT TAM_TUI_HINT
#define MENU TAM_TUI_MENU

/* Work everywhere, except where a view below has its own use for a key. */
static const tam_tui_action_t EVERYWHERE[] = {
    { "guidance",            "Guide",                             { "g", "Ctrl+G" }, HINT },
    { "quit",                "Quit",                              { "q", "Ctrl+Q" }, HINT },
    { "execute",             "Commands",                          { "Ctrl+E" }, HINT },
    { "stage",               "Stage or unstage",                  { "s" }, 0 },
    { "mark",                "Mark or unmark",                    { "v" }, 0 },
    { "commit-prompt",       "Commit the staged files",           { "c" }, 0 },
    { "repo-fetch",          "Fetch this repository",             { "f" }, 0 },
    { "fetch-all",           "Fetch all repositories",            { "F" }, 0 },
    { "repo-pull",           "Pull, fast-forward only",           { "l" }, 0 },
    { "repo-push",           "Push, after asking",                { "p" }, 0 },
    { "repo-sync",           "Sync: fetch, pull and push",        { "y" }, 0 },
    { "branch-modal",        "Branches",                          { "o" }, 0 },
    { "stash-modal",         "Stashes",                           { "z" }, 0 },
    { "view-source-control", "Repositories and changes",          { NULL }, 0 },
    { "view-explorer",       "Explorer",                          { NULL }, 0 },
    { "view-graph",          "Commit graph",                      { NULL }, 0 },
    { "open-or-inspect",     "Open",                              { "Enter" }, 0 },
    { "move-up",             "Move up",                           { "Up", "k" }, 0 },
    { "move-down",           "Move down",                         { "Down", "j" }, 0 },
    { "page-up",             "Move up a page",                    { "PageUp", "b" }, 0 },
    { "page-down",           "Move down a page",                  { "PageDown", "Space" }, 0 },
    { "jump-top",            "Go to the first row",               { "Home" }, 0 },
    { "jump-bottom",         "Go to the last row",                { "End" }, 0 },
    { "scroll-left",         "Close folder, scroll left",         { "Left" }, 0 },
    { "scroll-right",        "Open folder, scroll right",         { "Right" }, 0 },
    { "focus-next",          "Next pane",                         { "Tab" }, 0 },
    { "focus-prev",          "Previous pane",                     { "Shift+Tab", "Alt+i" }, 0 },
    { "find",                "Find",                              { "Ctrl+F", "/" }, 0 },
    { "find-next",           "Find next",                         { "n" }, 0 },
    { "find-prev",           "Find previous",                     { "N" }, 0 },
    { "toggle-wrap",         "Wrap long lines or not",            { "w" }, 0 },
    { "toggle-render-mode",  "Rendered or plain text",            { "r" }, 0 },
    { "toggle-diff-split",   "Diff side by side or not",          { "d" }, 0 },
    { "open-in-editor",      "Open in tam-edit",                  { "e" }, 0 },
    { "cycle-branch-filter", "Graph: all or this branch",         { "a" }, 0 },
    { "view-commit-file",    "Whole file at this commit",         { "t" }, 0 },
    { "toggle-sidebar",      "Show or hide the sidebar",          { "Alt+b" }, 0 },
    { "split-vertical",      "Split side by side",                { "Alt+v" }, 0 },
    { "split-horizontal",    "Split one above the other",         { "Alt+h" }, 0 },
    { "tab-prev",            "Previous tab",                      { "Alt+p" }, 0 },
    { "tab-next",            "Next tab",                          { "Alt+n" }, 0 },
    { "tab-1",               "Tab 1",                             { "1", "Alt+1" }, 0 },
    { "tab-2",               "Tab 2",                             { "2", "Alt+2" }, 0 },
    { "tab-3",               "Tab 3",                             { "3", "Alt+3" }, 0 },
    { "tab-4",               "Tab 4",                             { "4", "Alt+4" }, 0 },
    { "tab-5",               "Tab 5",                             { "5", "Alt+5" }, 0 },
    { "tab-6",               "Tab 6",                             { "6", "Alt+6" }, 0 },
    { "tab-7",               "Tab 7",                             { "7", "Alt+7" }, 0 },
    { "tab-8",               "Tab 8",                             { "8", "Alt+8" }, 0 },
    { "tab-9",               "Tab 9",                             { "9", "Alt+9" }, 0 },
    { "tab-0",               "Tab 10",                            { "0", "Alt+0" }, 0 },
    { "new",                 "New tab",                           { "Ctrl+N" }, 0 },
    { "close",               "Close the split or tab",            { "Ctrl+D" }, 0 },
    { "copy",                "Copy the path or commit",           { "Ctrl+C" }, 0 },
    { "update",              "Refresh everything",                { "u", "Ctrl+U" }, 0 },
    { "clear-screen",        "Redraw the screen",                 { "Ctrl+L" }, 0 },
    { "cancel-mode",         "Close, cancel or clear",            { "Escape" }, 0 },
    { "pause",               "Pause tam-knox",                    { "Ctrl+P" }, 0 },
};

/* Without a key of their own; only a keymap.ini brings these in. */
static const tam_tui_action_t KEYLESS[] = {
    { "explore-repo",        "Explore this repository",           { NULL }, 0 },
    { "focus-other-pane",    "Next split in this tab",            { NULL }, 0 },
    { "stage-or-page-down",  "Stage, or go down a page",          { NULL }, 0 },
};

/* Each view's menu and hints. An action without a key here has the key it
 * has everywhere. */
static const tam_tui_action_t REPOS[] = {
    { "repo-sync",       "Sync",                      { NULL }, HINT | MENU },
    { "open-or-inspect", "Explore",                   { NULL }, MENU },
    { "repo-fetch",      "Fetch",                     { NULL }, MENU },
    { "repo-pull",       "Pull, fast-forward only",   { NULL }, MENU },
    { "repo-push",       "Push, after asking",        { NULL }, MENU },
    { "branch-modal",    "Branches",                  { NULL }, MENU },
    { "stash-modal",     "Stashes",                   { NULL }, MENU },
    { "view-graph",      "Commit graph",              { NULL }, MENU },
    { "copy",            "Copy the path",             { NULL }, MENU },
};
static const tam_tui_action_t CHANGES[] = {
    { "stage",           "Stage",                     { NULL }, HINT | MENU },
    { "commit-prompt",   "Commit",                    { NULL }, HINT | MENU },
    { "open-or-inspect", "Show the diff",             { NULL }, MENU },
    { "mark",            "Mark or unmark",            { NULL }, MENU },
    { "open-in-editor",  "Open in tam-edit",          { NULL }, MENU },
};
static const tam_tui_action_t EXPLORER[] = {
    { "open-or-inspect", "Open",                      { NULL }, MENU },
    { "open-in-editor",  "Open in tam-edit",          { NULL }, MENU },
    { "find",            "Find, narrowing the tree",  { NULL }, MENU },
    { "view-source-control", "Repositories and changes", { "Backspace" }, MENU },
};
static const tam_tui_action_t GRAPH[] = {
    { "open-or-inspect", "Show the commit",           { NULL }, MENU },
    { "cycle-branch-filter", "All branches or this one", { NULL }, MENU },
    { "copy",            "Copy the commit",           { NULL }, MENU },
    { "find",            "Find a commit",             { NULL }, MENU },
};
static const tam_tui_action_t COMMIT[] = {
    { "open-or-inspect", "Show the diff",             { NULL }, MENU },
    { "view-commit-file", "Whole file",               { NULL }, HINT | MENU },
    { "close",           "Close these details",       { NULL }, MENU },
};
static const tam_tui_action_t FILE_VIEW[] = {
    { "toggle-render-mode", "Rendered or plain text", { NULL }, MENU },
    { "toggle-diff-split", "Diff side by side or not", { NULL }, MENU },
    { "toggle-wrap",     "Wrap long lines or not",    { NULL }, MENU },
    { "find",            "Find",                      { NULL }, MENU },
    { "open-in-editor",  "Open in tam-edit",          { NULL }, MENU },
    { "close",           "Close the split or tab",    { NULL }, MENU },
};
static const tam_tui_action_t BRANCHES[] = {
    { "open-or-inspect", "Check out",                 { NULL }, HINT | MENU },
    { "branch-new",      "New branch",                { "Ctrl+N" }, HINT | MENU },
    { "find",            "Find, narrowing the list",  { NULL }, MENU },
};
static const tam_tui_action_t STASHES[] = {
    { "open-or-inspect", "Show the diff",             { NULL }, MENU },
    { "stash-new",       "New stash",                 { "Ctrl+N" }, HINT | MENU },
    { "stash-apply",     "Apply, keeping it",         { "a" }, MENU },
    { "stash-pop",       "Apply and remove",          { "p" }, MENU },
    { "stash-drop",      "Drop, after asking",        { "d" }, MENU },
};

static bool same_key(const char *name, const knox_keybind_t *bind)
{
    tam_key_type_t type;
    uint32_t cp;
    unsigned mods;
    return knox_keymap_parse_key(name, &type, &cp, &mods) &&
           type == bind->type && cp == bind->codepoint && mods == bind->mods;
}

static void drop_key(tam_tui_action_t *action, const knox_keybind_t *bind)
{
    int n = 0;
    for (int i = 0; i < TAM_TUI_KEYS_MAX && action->keys[i]; i++)
        if (!same_key(action->keys[i], bind))
            action->keys[n++] = action->keys[i];
    while (n < TAM_TUI_KEYS_MAX)
        action->keys[n++] = NULL;
}

static bool has_action(const tam_tui_action_t *table, size_t count, const char *id)
{
    for (size_t i = 0; i < count; i++)
        if (strcmp(table[i].id, id) == 0)
            return true;
    return false;
}

/* A key from keymap.ini comes first, and leaves whatever had it. */
static void apply_keymap(tam_tui_action_t *table, size_t *count,
                         const knox_keymap_t *km)
{
    for (size_t b = 0; km && b < km->count; b++) {
        const knox_keybind_t *bind = &km->entries[b];
        for (size_t k = 0; k < COUNT(KEYLESS); k++)
            if (strcmp(bind->widget, KEYLESS[k].id) == 0 &&
                !has_action(table, *count, bind->widget))
                table[(*count)++] = KEYLESS[k];
        for (size_t i = 0; i < *count; i++) {
            drop_key(&table[i], bind);
            if (strcmp(table[i].id, bind->widget) != 0)
                continue;
            memmove(&table[i].keys[1], &table[i].keys[0],
                    (TAM_TUI_KEYS_MAX - 1) * sizeof(table[i].keys[0]));
            table[i].keys[0] = bind->key_label;
        }
    }
}

tam_tui_actions_t *knox_actions_new(const knox_keymap_t *km, bool user,
                                    char *err, size_t cap)
{
    static tam_tui_action_t table[COUNT(EVERYWHERE) + COUNT(KEYLESS)];
    static tam_tui_action_t explorer[COUNT(EXPLORER)];
    size_t count = COUNT(EVERYWHERE);
    memcpy(table, EVERYWHERE, sizeof(EVERYWHERE));
    memcpy(explorer, EXPLORER, sizeof(EXPLORER));
    apply_keymap(table, &count, km);
    for (size_t b = 0; km && b < km->count; b++)
        for (size_t i = 0; i < COUNT(explorer); i++)
            drop_key(&explorer[i], &km->entries[b]);

    const struct {
        const char *view;
        const tam_tui_action_t *table;
        size_t count;
    } views[] = {
        { NULL,          table,     count },
        { VIEW_REPOS,    REPOS,     COUNT(REPOS) },
        { VIEW_CHANGES,  CHANGES,   COUNT(CHANGES) },
        { VIEW_EXPLORER, explorer,  COUNT(explorer) },
        { VIEW_GRAPH,    GRAPH,     COUNT(GRAPH) },
        { VIEW_COMMIT,   COMMIT,    COUNT(COMMIT) },
        { VIEW_FILE,     FILE_VIEW, COUNT(FILE_VIEW) },
        { VIEW_BRANCHES, BRANCHES,  COUNT(BRANCHES) },
        { VIEW_STASHES,  STASHES,   COUNT(STASHES) },
    };
    tam_tui_actions_t *a = tam_tui_actions_new("tam-knox");
    bool ok = a != NULL;
    for (size_t i = 0; ok && i < COUNT(views); i++)
        ok = tam_tui_actions_add(a, views[i].view, views[i].table,
                                 views[i].count) == 0;
    if (!ok) {
        snprintf(err, cap, "out of memory");
        tam_tui_actions_free(a);
        return NULL;
    }
    if (tam_tui_actions_load(a, user, NULL, err, cap) < 0) {
        /* The built-in keys stand when only a user file is wrong. */
        char key[64];
        if (!tam_tui_actions_key(a, NULL, "cancel-mode", key, sizeof(key))) {
            tam_tui_actions_free(a);
            return NULL;
        }
    }
    return a;
}

static int write_line(void *ctx, const char *line, size_t len)
{
    return fwrite(line, 1, len, ctx) == len ? 0 : -1;
}

int knox_binds_print(const tam_tui_actions_t *actions, FILE *out)
{
    return tam_tui_actions_binds(actions, write_line, out);
}
