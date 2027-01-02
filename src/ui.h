/*
 * The workbench, drawn and driven through libtam-tui:
 *
 *   sidebar    repositories over the changes of the chosen one, or the
 *              folder explorer
 *   main part  tabs of split panes (graph, commit details, files and diffs),
 *              or for a while the branches or stashes of the repository
 *
 * ui.c keeps the state, draw.c draws it, actions.c changes it.
 */
#ifndef KNOX_UI_H
#define KNOX_UI_H

#include "binds.h"

#define MAX_TABS 16
#define MAX_PANES 32

/* Colors of our own, after the library's roles. */
enum {
    ROLE_CYAN = TAM_TUI_ROLE_PROGRAM,
    ROLE_MAGENTA,
    ROLE_GREEN,
    ROLE_YELLOW,
    ROLE_BLUE,
    ROLE_RED,
    ROLE_STRING,
    ROLE_ADDED,     /* a changed line, side by side */
    ROLE_DELETED,
    ROLE_HUNK,
    ROLE_H1,
    ROLE_BOLD,
    ROLE_LINK,
    ROLE_HEADER,    /* the line above a list or pane */
    ROLE_HEADER_ON  /* the same, with the keys */
};

typedef enum {
    FOCUS_REPOS = 0,
    FOCUS_CHANGES,
    FOCUS_EXPLORER,
    FOCUS_MAIN,     /* the current tab's active pane */
    FOCUS_PICKER
} knox_focus_t;

typedef enum {
    PICKER_NONE = 0,
    PICKER_BRANCHES,
    PICKER_STASHES
} knox_picker_t;

/* What the prompt or question at the bottom is for. */
typedef enum {
    ASK_NONE = 0,
    ASK_FIND,
    ASK_COMMIT,
    ASK_NEW_BRANCH,
    ASK_NEW_STASH,
    ASK_DROP_STASH,
    ASK_PUSH        /* yes or no */
} knox_ask_t;

typedef struct {
    void (*draw)(void *ctx);
    void (*guide)(void *ctx);
    void (*commands)(void *ctx);
    int  (*prompt)(void *ctx, knox_ask_t ask, const char *label,
                   const char *initial, const char *submit);
    int  (*confirm)(void *ctx, const char *text, bool default_yes);
    int  (*copy)(void *ctx, const char *text, size_t len);
    int  (*edit_file)(void *ctx, const char *editor, const char *line,
                      const char *path);
    void (*pause)(void *ctx);
    void (*redraw)(void *ctx);
} knox_face_t;

typedef struct {
    knox_options_t       opts;
    tam_tty_t           *tty; /* NULL in tests and window */
    tam_tui_t           *tui; /* NULL in window */
    const tam_tui_actions_t *actions;
    bool                 running;
    int                  screen_cols;
    bool                 confirm_yes;
    knox_face_t          face;
    void                *face_data;

    knox_workspace_t     ws;
    size_t               active_repo;
    knox_explorer_t      explorer;
    /* The last graph and commit read; panes share them. */
    knox_graph_t         graph;
    size_t               graph_repo;
    bool                 graph_loaded;
    knox_commit_details_t details;
    char                 details_hash[41];
    size_t               details_repo;

    bool                 sidebar_visible;
    bool                 exploring; /* the sidebar shows the explorer */
    knox_focus_t         focus;
    tam_tui_list_t       repos_list, changes_list, explorer_list;
    bool                 changes_open; /* the repositories are folded away */
    bool                 previewing;   /* the keys were in Changes */
    bool                 preview_stale; /* Git or the files changed */
    char                 preview_path[4096];
    char               **marks; /* marked paths of the active repository */
    size_t               mark_count;

    knox_tab_t           tabs[MAX_TABS];
    size_t               tab_count;
    size_t               active_tab;

    knox_picker_t        picker;
    tam_tui_list_t       picker_list;
    knox_branch_info_t  *branches;
    size_t               branch_count;
    char                 branch_filter[128];
    knox_stash_entry_t  *stashes;
    size_t               stash_count;

    knox_ask_t           ask;
    size_t               ask_repo;
    bool                 ask_sync;       /* the push is part of a sync */
    bool                 ask_protected;  /* the question allows such a push */
    char                 ask_branch[256]; /* checked out when asked */
    char                 ask_name[256];  /* the stash */

    char                 find_text[128];
    char                 find_before[128]; /* the narrowing before this find */
    size_t               find_row;         /* and the row */

    char                 message[512];
    bool                 error;
    char                 clipboard[4096];
} knox_app_t;

/* ui.c */
void knox_app_init(knox_app_t *app, tam_tui_t *tui, tam_tty_t *tty,
                   const tam_tui_actions_t *actions, knox_options_t opts,
                   const char *workspace_dir);
void knox_app_set_face(knox_app_t *app, knox_face_t face, void *face_data);
void knox_app_free(knox_app_t *app);
void app_say(knox_app_t *app, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
void app_fail(knox_app_t *app, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
/* A Git step's own summary, as an error when rc is negative. */
void app_report(knox_app_t *app, int rc, const char *summary);

knox_repo_t *app_repo(knox_app_t *app);
void app_select_repo(knox_app_t *app, size_t index);
void app_ensure_graph(knox_app_t *app, size_t repo, bool all_branches,
                      bool remotes, bool reload);
void app_ensure_details(knox_app_t *app, size_t repo, const char *commit);
/* After Git changed something: read the graph and the badges again. */
void app_git_changed(knox_app_t *app);

knox_file_change_t *app_change(knox_app_t *app);
bool app_is_marked(const knox_app_t *app, const char *path);
void app_toggle_mark(knox_app_t *app, const char *path);
void app_clear_marks(knox_app_t *app);

knox_tab_t *app_tab(knox_app_t *app);
/* The current tab's active pane, or NULL while a picker covers it. */
knox_pane_t *app_pane(knox_app_t *app);
knox_tab_t *app_add_tab(knox_app_t *app, const char *title, knox_pane_t *pane);
void app_open_file(knox_app_t *app, const char *abs_path);
/* "name repository M", for a tab. */
void app_file_title(const knox_repo_t *repo, const char *abs_path, char *out,
                    size_t cap);
/* Columns to render a document at before its pane has been drawn. */
int app_new_pane_cols(const knox_app_t *app);
/* Takes diff_text. */
void app_open_diff(knox_app_t *app, const char *title, const char *breadcrumb,
                   char *diff_text);
void app_update(knox_app_t *app);
bool app_reload_file(knox_app_t *app, knox_pane_t *pane);

void app_open_picker(knox_app_t *app, knox_picker_t picker);
void app_close_picker(knox_app_t *app);
/* The picker's row, counting only the branches that the find leaves. */
size_t app_picker_count(const knox_app_t *app);
const knox_branch_info_t *app_branch(const knox_app_t *app, size_t row);

/* Rows of a file or diff: wrapped lines take several. */
bool doc_wrapped(const knox_viewer_doc_t *doc);
size_t doc_lines(const knox_viewer_doc_t *doc);
size_t doc_rows(const knox_viewer_doc_t *doc);
size_t doc_line_of(const knox_viewer_doc_t *doc, size_t row);
size_t doc_row_of(const knox_viewer_doc_t *doc, size_t line);

/* The list with the keys and how many rows it has; NULL without a pane. */
tam_tui_list_t *app_list(knox_app_t *app, size_t *count);
size_t app_pane_rows(knox_app_t *app, const knox_pane_t *pane);
const char *app_view(knox_app_t *app);

/* preview.c: folds and unfolds the sidebar and shows the chosen change. */
void app_follow_changes(knox_app_t *app);

/* draw.c */
tam_tui_style_t knox_role_style_256(int role);
void knox_ui_styles(tam_tui_t *tui);
int knox_ui_draw(knox_app_t *app);
/* Keys, hints and the menu's title for what has the focus. */
const char *knox_ui_menu_title(const knox_app_t *app);
void knox_ui_use(knox_app_t *app);
void format_commit_date(int64_t ts, char *out, size_t cap);

/* actions.c */
void knox_ui_event(knox_app_t *app, const tam_tui_event_t *ev);
void knox_ui_action(knox_app_t *app, const char *id);
bool knox_ui_narrows(const knox_app_t *app);
void knox_ui_narrow(knox_app_t *app, const char *text);
void knox_ui_find_step(knox_app_t *app, const char *text, bool forward);
void knox_ui_click_row(knox_app_t *app, knox_focus_t focus, knox_pane_t *pane,
                       size_t row, bool allow_open);
void knox_ui_scroll_list(knox_app_t *app, knox_focus_t focus, knox_pane_t *pane,
                         long delta);
void knox_ui_submit(knox_app_t *app, const char *text);
void knox_ui_answer(knox_app_t *app, bool yes);
void knox_ui_cancel_ask(knox_app_t *app);

#endif
