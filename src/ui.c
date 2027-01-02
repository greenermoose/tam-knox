#include "ui.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- Messages ------------------------------------------------------- */

static void set_message(knox_app_t *app, bool error, const char *fmt, va_list ap)
{
    vsnprintf(app->message, sizeof(app->message), fmt, ap);
    app->error = error;
}

void app_say(knox_app_t *app, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    set_message(app, false, fmt, ap);
    va_end(ap);
}

void app_fail(knox_app_t *app, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    set_message(app, true, fmt, ap);
    va_end(ap);
}

void app_report(knox_app_t *app, int rc, const char *summary)
{
    if (rc < 0)
        app_fail(app, "%s", summary);
    else
        app_say(app, "%s", summary);
}

/* ---- Repositories, graph and commits -------------------------------- */

knox_repo_t *app_repo(knox_app_t *app)
{
    return app->active_repo < app->ws.count ? &app->ws.repos[app->active_repo] : NULL;
}

void app_ensure_graph(knox_app_t *app, size_t repo, bool all_branches,
                      bool remotes, bool reload)
{
    if (repo >= app->ws.count ||
        (!reload && app->graph_loaded && app->graph_repo == repo))
        return;
    knox_repo_load_graph(&app->ws.repos[repo], &app->graph, 250,
                         all_branches, remotes, app->opts.ascii);
    app->graph_repo = repo;
    app->graph_loaded = true;
}

void app_ensure_details(knox_app_t *app, size_t repo, const char *commit)
{
    if (repo >= app->ws.count || !commit[0] ||
        (app->details_repo == repo && strcmp(app->details_hash, commit) == 0))
        return;
    knox_commit_details_free(&app->details);
    knox_repo_load_commit_details(&app->ws.repos[repo], commit, &app->details);
    snprintf(app->details_hash, sizeof(app->details_hash), "%s", commit);
    app->details_repo = repo;
}

/* The first tab with the chosen repository's graph in front, or NULL. */
static knox_pane_t *graph_of_repo(knox_app_t *app)
{
    for (size_t i = 0; i < app->tab_count; i++) {
        knox_pane_t *p = app->tabs[i].active_pane;
        if (p && p->content == KNOX_PANE_GRAPH && p->repo_idx == app->active_repo)
            return p;
    }
    return NULL;
}

void app_git_changed(knox_app_t *app)
{
    knox_pane_t *pane = app_pane(app);
    bool own = pane && pane->content == KNOX_PANE_GRAPH &&
               pane->repo_idx == app->active_repo;
    if (!own) { /* a file may be covering it */
        pane = graph_of_repo(app);
        own = pane != NULL;
    }
    app_ensure_graph(app, app->active_repo,
                     own ? pane->graph_all_branches : true,
                     own ? pane->graph_show_remotes : true, true);
    app->details_hash[0] = '\0'; /* the working tree's may differ now */
    knox_explorer_refresh_git_status(&app->explorer, &app->ws);
    app->preview_stale = true;
}

void app_select_repo(knox_app_t *app, size_t index)
{
    if (index >= app->ws.count)
        return;
    app->repos_list.current = index;
    if (index == app->active_repo)
        return;
    app_close_picker(app);
    app_clear_marks(app);
    app->active_repo = index;
    app->changes_list = (tam_tui_list_t){0};
    /* The last repository's file makes way for a graph. */
    const knox_tab_t *tab = app_tab(app);
    if (tab && tab->preview)
        for (size_t i = 0; i < app->tab_count; i++)
            if (app->tabs[i].active_pane->content == KNOX_PANE_GRAPH) {
                app->active_tab = i;
                break;
            }
    /* A graph on show follows the repository. */
    knox_pane_t *pane = app_pane(app);
    if (pane && pane->content == KNOX_PANE_GRAPH) {
        pane->repo_idx = index;
        pane->list = (tam_tui_list_t){0};
        app_ensure_graph(app, index, pane->graph_all_branches,
                         pane->graph_show_remotes, true);
    }
}

/* ---- Changes and their marks ---------------------------------------- */

knox_file_change_t *app_change(knox_app_t *app)
{
    knox_repo_t *repo = app_repo(app);
    return repo && app->changes_list.current < repo->change_count
           ? &repo->changes[app->changes_list.current] : NULL;
}

static size_t find_mark(const knox_app_t *app, const char *path)
{
    size_t i = 0;
    while (i < app->mark_count && strcmp(app->marks[i], path) != 0)
        i++;
    return i;
}

bool app_is_marked(const knox_app_t *app, const char *path)
{
    return find_mark(app, path) < app->mark_count;
}

void app_toggle_mark(knox_app_t *app, const char *path)
{
    size_t i = find_mark(app, path);
    if (i < app->mark_count) {
        free(app->marks[i]);
        app->marks[i] = app->marks[--app->mark_count];
        return;
    }
    char **grown = realloc(app->marks, (app->mark_count + 1) * sizeof(*grown));
    if (!grown)
        return;
    app->marks = grown;
    grown[app->mark_count] = strdup(path);
    if (grown[app->mark_count])
        app->mark_count++;
}

void app_clear_marks(knox_app_t *app)
{
    for (size_t i = 0; i < app->mark_count; i++)
        free(app->marks[i]);
    free(app->marks);
    app->marks = NULL;
    app->mark_count = 0;
}

/* ---- Tabs and panes ------------------------------------------------- */

knox_tab_t *app_tab(knox_app_t *app)
{
    if (app->tab_count == 0)
        return NULL;
    if (app->active_tab >= app->tab_count)
        app->active_tab = app->tab_count - 1;
    return &app->tabs[app->active_tab];
}

knox_pane_t *app_pane(knox_app_t *app)
{
    knox_tab_t *tab = app->picker ? NULL : app_tab(app);
    return tab ? tab->active_pane : NULL;
}

knox_tab_t *app_add_tab(knox_app_t *app, const char *title, knox_pane_t *pane)
{
    knox_split_node_t *root = knox_split_create_leaf(pane);
    if (!root) {
        knox_pane_free(pane);
        app_fail(app, "Out of memory");
        return NULL;
    }
    app_close_picker(app);
    if (app->tab_count == MAX_TABS) /* the last one makes room */
        knox_split_free_tree(app->tabs[--app->tab_count].root);
    knox_tab_t *tab = &app->tabs[app->tab_count];
    snprintf(tab->title, sizeof(tab->title), "%s", title);
    tab->root = root;
    tab->active_pane = pane;
    tab->preview = false;
    app->active_tab = app->tab_count++;
    app->focus = FOCUS_MAIN;
    return tab;
}

/* The status letter of a file, as the changes list shows it, or a blank. */
static char file_badge(const knox_repo_t *repo, const char *abs_path)
{
    size_t len = strlen(repo->root_path);
    if (strncmp(abs_path, repo->root_path, len) != 0 || abs_path[len] != '/')
        return ' ';
    for (size_t i = 0; i < repo->change_count; i++) {
        const knox_file_change_t *c = &repo->changes[i];
        if (strcmp(c->path, abs_path + len + 1) == 0)
            return (char)(c->worktree_status != KNOX_CHANGE_NONE
                          ? c->worktree_status : c->index_status);
    }
    return ' ';
}

int app_new_pane_cols(const knox_app_t *app)
{
    int total = app->tui ? tam_tui_screen(app->tui).cols : app->screen_cols;
    int cols = (total > 0 ? total : 112) - (app->sidebar_visible ? 40 : 0) - 2;
    return cols < 40 ? 72 : cols;
}

void app_file_title(const knox_repo_t *repo, const char *abs_path, char *out,
                    size_t cap)
{
    const char *base = strrchr(abs_path, '/');
    base = (base && base[1]) ? base + 1 : abs_path;
    char badge = repo ? file_badge(repo, abs_path) : ' ';
    if (repo && badge != ' ')
        snprintf(out, cap, "%s %s %c", base, repo->name, badge);
    else if (repo)
        snprintf(out, cap, "%s %s", base, repo->name);
    else
        snprintf(out, cap, "%s", base);
}

void app_open_file(knox_app_t *app, const char *abs_path)
{
    if (!abs_path)
        return;
    for (size_t i = 0; i < app->tab_count; i++) {
        const knox_pane_t *p = app->tabs[i].active_pane;
        if (p && p->content == KNOX_PANE_VIEWER && p->doc.abs_path &&
            strcmp(p->doc.abs_path, abs_path) == 0) {
            app_close_picker(app);
            app->tabs[i].preview = false; /* opened by name: it stays */
            app->active_tab = i;
            app->focus = FOCUS_MAIN;
            return;
        }
    }

    const knox_repo_t *repo = knox_workspace_find_repo_for_path(&app->ws, abs_path);
    char title[64];
    app_file_title(repo, abs_path, title, sizeof(title));

    knox_pane_t *pane = knox_pane_new(KNOX_PANE_VIEWER, app->active_repo);
    if (!pane)
        return;
    if (knox_viewer_open_file(&pane->doc, abs_path, repo ? repo->name : NULL, true,
                              app_new_pane_cols(app), app->opts.ascii) != 0) {
        knox_pane_free(pane);
        app_fail(app, "Cannot read %s: %s", abs_path, strerror(errno));
        return;
    }
    (void)app_add_tab(app, title, pane);
}

void app_open_diff(knox_app_t *app, const char *title, const char *breadcrumb,
                   char *diff_text)
{
    if (!diff_text)
        return;
    const knox_repo_t *repo = app_repo(app);
    const char *repo_name = repo ? repo->name : NULL;
    app_close_picker(app);

    /* A diff takes the place of the one on show. */
    knox_tab_t *tab = app_tab(app);
    knox_pane_t *pane = tab ? tab->active_pane : NULL;
    bool reuse = pane && pane->content == KNOX_PANE_VIEWER &&
                 pane->doc.kind == KNOX_DOC_DIFF;
    if (!reuse)
        pane = knox_pane_new(KNOX_PANE_VIEWER, app->active_repo);
    if (pane) {
        (void)knox_viewer_open_buffer(&pane->doc, KNOX_DOC_DIFF, title, repo_name,
                                      breadcrumb, diff_text, strlen(diff_text),
                                      KNOX_LANG_DIFF);
        pane->list = (tam_tui_list_t){0};
        pane->file_stale = false;
        if (reuse) {
            snprintf(tab->title, sizeof(tab->title), "%s", title);
            app->focus = FOCUS_MAIN;
        } else {
            (void)app_add_tab(app, title, pane);
        }
    }
    free(diff_text);
}

bool app_reload_file(knox_app_t *app, knox_pane_t *pane)
{
    knox_viewer_doc_t *doc = &pane->doc;
    knox_viewer_doc_t fresh = {0};
    int width = pane->cols > 0 ? pane->cols : 72;
    if (knox_viewer_open_file(&fresh, doc->abs_path, doc->repo_name, false,
                              width, app->opts.ascii) != 0 || !fresh.abs_path) {
        knox_viewer_free(&fresh);
        pane->file_stale = true;
        return false;
    }
    fresh.markup_fmt = doc->markup_fmt;
    fresh.render_mode = doc->render_mode &&
        knox_viewer_ensure_rendered(&fresh, width, app->opts.ascii) == 0;
    size_t lines = fresh.render_mode ? fresh.rend_line_count : fresh.line_count;
    size_t last = lines > 0 ? lines - 1 : 0;
    fresh.cursor_line = doc->cursor_line < last ? doc->cursor_line : last;
    fresh.left_col = doc->left_col;
    fresh.wrap_lines = doc->wrap_lines;
    memcpy(fresh.search_query, doc->search_query, sizeof(fresh.search_query));
    knox_viewer_free(doc);
    *doc = fresh;
    pane->show_line = true;
    pane->file_stale = false;
    return true;
}

void app_update(knox_app_t *app)
{
    for (size_t i = 0; i < app->ws.count; i++)
        knox_repo_refresh_status(&app->ws.repos[i]);
    knox_explorer_rebuild(&app->explorer, &app->ws);
    app->graph_loaded = false;
    app->details_hash[0] = '\0';
    app->preview_stale = true;

    size_t reloaded = 0, stale = 0;
    for (size_t i = 0; i < app->tab_count; i++) {
        knox_pane_t *panes[MAX_PANES];
        size_t n = knox_split_leaves(app->tabs[i].root, panes, MAX_PANES);
        for (size_t p = 0; p < n; p++) {
            if (panes[p]->content != KNOX_PANE_VIEWER || !panes[p]->doc.abs_path)
                continue;
            if (app_reload_file(app, panes[p]))
                reloaded++;
            else
                stale++;
        }
    }
    if (stale)
        app_fail(app, "Reloaded %zu file views; %zu stale (could not be read)",
                 reloaded, stale);
    else
        app_say(app, "Refreshed %zu repositories and %zu file views",
                app->ws.count, reloaded);
}

/* ---- Branches and stashes ------------------------------------------- */

static void free_picker(knox_app_t *app)
{
    knox_branch_list_free(app->branches, app->branch_count);
    knox_stash_list_free(app->stashes, app->stash_count);
    app->branches = NULL;
    app->stashes = NULL;
    app->branch_count = app->stash_count = 0;
    app->branch_filter[0] = '\0';
    app->picker_list = (tam_tui_list_t){0};
}

void app_open_picker(knox_app_t *app, knox_picker_t picker)
{
    knox_repo_t *repo = app_repo(app);
    if (!repo)
        return;
    free_picker(app);
    if (picker == PICKER_BRANCHES)
        knox_repo_list_branches(repo, &app->branches, &app->branch_count);
    else
        knox_repo_list_stashes(repo, &app->stashes, &app->stash_count);
    app->picker = picker;
    app->focus = FOCUS_PICKER;
}

void app_close_picker(knox_app_t *app)
{
    if (!app->picker)
        return;
    free_picker(app);
    app->picker = PICKER_NONE;
    if (app->focus == FOCUS_PICKER)
        app->focus = FOCUS_MAIN;
}

static bool branch_shown(const knox_app_t *app, const knox_branch_info_t *b)
{
    return !app->branch_filter[0] ||
           (b->name && strcasestr(b->name, app->branch_filter)) ||
           (b->subject && strcasestr(b->subject, app->branch_filter));
}

size_t app_picker_count(const knox_app_t *app)
{
    if (app->picker == PICKER_STASHES)
        return app->stash_count;
    size_t n = 0;
    for (size_t i = 0; i < app->branch_count; i++)
        n += branch_shown(app, &app->branches[i]);
    return n;
}

const knox_branch_info_t *app_branch(const knox_app_t *app, size_t row)
{
    for (size_t i = 0; i < app->branch_count; i++)
        if (branch_shown(app, &app->branches[i]) && row-- == 0)
            return &app->branches[i];
    return NULL;
}

/* ---- Rows ----------------------------------------------------------- */

bool doc_wrapped(const knox_viewer_doc_t *doc)
{
    return doc->wrap_lines && !doc->render_mode && doc->wrap_rows &&
           doc->wrap_count > 0;
}

size_t doc_lines(const knox_viewer_doc_t *doc)
{
    if (doc->kind == KNOX_DOC_DIFF && doc->side_by_side)
        return doc->sbs_count;
    return doc->render_mode ? doc->rend_line_count : doc->line_count;
}

size_t doc_rows(const knox_viewer_doc_t *doc)
{
    return doc_wrapped(doc) ? doc->wrap_count : doc_lines(doc);
}

size_t doc_line_of(const knox_viewer_doc_t *doc, size_t row)
{
    if (!doc_wrapped(doc))
        return row;
    return doc->wrap_rows[row < doc->wrap_count ? row : doc->wrap_count - 1].logical_idx;
}

size_t doc_row_of(const knox_viewer_doc_t *doc, size_t line)
{
    size_t first = 0, last = 0;
    return doc_wrapped(doc) && knox_viewer_wrap_range(doc, line, &first, &last)
           ? first : line;
}

size_t app_pane_rows(knox_app_t *app, const knox_pane_t *pane)
{
    switch (pane->content) {
    case KNOX_PANE_GRAPH:
        app_ensure_graph(app, pane->repo_idx, pane->graph_all_branches,
                         pane->graph_show_remotes, false);
        return app->ws.count > 0 ? app->graph.commit_count : 0;
    case KNOX_PANE_COMMIT_DETAIL:
        app_ensure_details(app, pane->repo_idx, pane->commit);
        return app->details.file_count;
    default:
        return doc_rows(&pane->doc);
    }
}

tam_tui_list_t *app_list(knox_app_t *app, size_t *count)
{
    knox_repo_t *repo = app_repo(app);
    knox_pane_t *pane;
    switch (app->focus) {
    case FOCUS_REPOS:
        *count = app->ws.count;
        return &app->repos_list;
    case FOCUS_CHANGES:
        *count = repo ? repo->change_count : 0;
        return &app->changes_list;
    case FOCUS_EXPLORER:
        *count = app->explorer.flat_count;
        return &app->explorer_list;
    case FOCUS_PICKER:
        *count = app_picker_count(app);
        return &app->picker_list;
    default:
        pane = app_pane(app);
        *count = pane ? app_pane_rows(app, pane) : 0;
        return pane ? &pane->list : NULL;
    }
}

const char *app_view(knox_app_t *app)
{
    const knox_pane_t *pane;
    switch (app->focus) {
    case FOCUS_REPOS:
        return VIEW_REPOS;
    case FOCUS_CHANGES:
        return VIEW_CHANGES;
    case FOCUS_EXPLORER:
        return VIEW_EXPLORER;
    case FOCUS_PICKER:
        return app->picker == PICKER_STASHES ? VIEW_STASHES : VIEW_BRANCHES;
    default:
        pane = app_pane(app);
        if (pane && pane->content == KNOX_PANE_VIEWER)
            return VIEW_FILE;
        return pane && pane->content == KNOX_PANE_COMMIT_DETAIL
               ? VIEW_COMMIT : VIEW_GRAPH;
    }
}

/* ---- Terminal face defaults ----------------------------------------- */

static void term_draw(void *ctx)
{
    (void)knox_ui_draw(ctx);
}

static void term_guide(void *ctx)
{
    knox_app_t *app = ctx;
    if (app->tui)
        (void)tam_tui_help(app->tui);
}

static void term_commands(void *ctx)
{
    knox_app_t *app = ctx;
    if (app->tui)
        (void)tam_tui_menu(app->tui, true);
}

static int term_prompt(void *ctx, knox_ask_t ask, const char *label,
                       const char *initial, const char *submit)
{
    (void)ask;
    knox_app_t *app = ctx;
    if (!app->tui)
        return -1;
    const tam_tui_prompt_options_t options = {
        .label = label, .initial = initial, .submit = submit
    };
    return tam_tui_prompt(app->tui, &options);
}

static int term_confirm(void *ctx, const char *text, bool default_yes)
{
    knox_app_t *app = ctx;
    return app->tui ? tam_tui_confirm(app->tui, text, default_yes) : -1;
}

static int term_copy(void *ctx, const char *text, size_t len)
{
    knox_app_t *app = ctx;
    if (app->tty && tam_tty_osc52_copy(app->tty, text, len) < 0)
        return -1;
    return 0;
}

static int term_edit(void *ctx, const char *editor, const char *line,
                     const char *path)
{
    knox_app_t *app = ctx;
    if (!app->tui)
        return -1;
    (void)tam_tui_suspend(app->tui);
    const char *argv[] = { editor, line, path, NULL };
    int rc = tam_run_foreground(argv, NULL);
    if (rc < 0 && errno == ENOENT && strcmp(editor, "tam-edit") != 0) {
        argv[0] = "tam-edit";
        rc = tam_run_foreground(argv, NULL);
    }
    int problem = errno;
    (void)tam_tui_resume(app->tui);
    errno = problem;
    return rc;
}

static void term_pause(void *ctx)
{
    knox_app_t *app = ctx;
    if (!app->tui || !app->tty)
        return;
    (void)tam_tui_suspend(app->tui);
    (void)tam_tty_job_stop(app->tty); /* stops here until continued */
    (void)tam_tui_resume(app->tui);
}

static void term_redraw(void *ctx)
{
    knox_app_t *app = ctx;
    if (!app->tui)
        return;
    tam_tui_rect_t screen = tam_tui_screen(app->tui);
    (void)tam_tui_resize(app->tui, screen.rows, screen.cols);
}

/* ---- Start and stop ------------------------------------------------- */

void knox_app_set_face(knox_app_t *app, knox_face_t face, void *face_data)
{
    app->face = face;
    app->face_data = face_data;
}

void knox_app_init(knox_app_t *app, tam_tui_t *tui, tam_tty_t *tty,
                   const tam_tui_actions_t *actions, knox_options_t opts,
                   const char *workspace_dir)
{
    *app = (knox_app_t){
        .opts = opts,
        .tty = tty,
        .tui = tui,
        .actions = actions,
        .running = true,
        .sidebar_visible = true,
        .screen_cols = tui ? tam_tui_screen(tui).cols : 112,
    };
    if (tui) {
        knox_ui_styles(tui);
        knox_app_set_face(app, (knox_face_t){
            .draw = term_draw,
            .guide = term_guide,
            .commands = term_commands,
            .prompt = term_prompt,
            .confirm = term_confirm,
            .copy = term_copy,
            .edit_file = term_edit,
            .pause = term_pause,
            .redraw = term_redraw,
        }, app);
    }
    knox_workspace_init(&app->ws, workspace_dir);
    knox_discover_repos(&app->ws, 2);
    knox_explorer_init(&app->explorer, app->ws.root_path, false);
    knox_explorer_refresh_git_status(&app->explorer, &app->ws);
    knox_graph_init(&app->graph);
    knox_pane_t *graph = knox_pane_new(KNOX_PANE_GRAPH, 0);
    if (graph)
        (void)app_add_tab(app, "Git Graph", graph);
    app->focus = FOCUS_REPOS;
}

void knox_app_free(knox_app_t *app)
{
    free_picker(app);
    app_clear_marks(app);
    for (size_t i = 0; i < app->tab_count; i++)
        knox_split_free_tree(app->tabs[i].root);
    knox_commit_details_free(&app->details);
    knox_graph_free(&app->graph);
    knox_explorer_free(&app->explorer);
    knox_workspace_free(&app->ws);
}
