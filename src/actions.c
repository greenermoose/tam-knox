#include "actions.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* ---- Moving ----------------------------------------------------------- */

static void move(knox_app_t *app, const char *how)
{
    size_t count = 0;
    tam_tui_list_t *list = app_list(app, &count);
    if (list)
        (void)tam_tui_list_action(list, count, how);
}

static void act_up(knox_app_t *app)        { move(app, "up"); }
static void act_down(knox_app_t *app)      { move(app, "down"); }
static void act_page_up(knox_app_t *app)   { move(app, "page-up"); }
static void act_page_down(knox_app_t *app) { move(app, "page-down"); }
static void act_first(knox_app_t *app)     { move(app, "first"); }
static void act_last(knox_app_t *app)      { move(app, "last"); }

/* The keys to a stop of the Tab order: a sidebar list or a pane. */
typedef struct {
    knox_focus_t focus;
    knox_pane_t *pane;
} stop_t;

static size_t all_stops(knox_app_t *app, stop_t *stops)
{
    size_t n = 0;
    if (app->sidebar_visible && app->exploring) {
        stops[n++] = (stop_t){ FOCUS_EXPLORER, NULL };
    } else if (app->sidebar_visible) {
        stops[n++] = (stop_t){ FOCUS_REPOS, NULL };
        const knox_repo_t *repo = app_repo(app);
        if (repo && repo->change_count > 0)
            stops[n++] = (stop_t){ FOCUS_CHANGES, NULL };
    }
    knox_tab_t *tab = app_tab(app);
    if (app->picker) {
        stops[n++] = (stop_t){ FOCUS_PICKER, NULL };
    } else if (tab) {
        knox_pane_t *panes[MAX_PANES];
        size_t count = knox_split_leaves(tab->root, panes, MAX_PANES);
        for (size_t i = 0; i < count; i++)
            stops[n++] = (stop_t){ FOCUS_MAIN, panes[i] };
    }
    return n;
}

static void focus_step(knox_app_t *app, bool forward)
{
    stop_t stops[MAX_PANES + 2];
    size_t n = all_stops(app, stops), at = 0;
    if (n == 0)
        return;
    for (size_t i = 0; i < n; i++)
        if (stops[i].focus == app->focus &&
            (!stops[i].pane || stops[i].pane == app_pane(app)))
            at = i;
    at = (at + (forward ? 1 : n - 1)) % n;
    app->focus = stops[at].focus;
    if (stops[at].pane)
        app_tab(app)->active_pane = stops[at].pane;
}

static void act_focus_next(knox_app_t *app) { focus_step(app, true); }
static void act_focus_prev(knox_app_t *app) { focus_step(app, false); }

static void act_other_pane(knox_app_t *app)
{
    app_close_picker(app);
    knox_tab_t *tab = app_tab(app);
    if (!tab)
        return;
    knox_pane_t *panes[MAX_PANES];
    size_t n = knox_split_leaves(tab->root, panes, MAX_PANES);
    for (size_t i = 0; i < n; i++)
        if (panes[i] == tab->active_pane) {
            tab->active_pane = panes[(i + 1) % n];
            break;
        }
    app->focus = FOCUS_MAIN;
}

/* ---- Views ------------------------------------------------------------ */

static const knox_tree_node_t *current_node(const knox_app_t *app)
{
    size_t row = app->explorer_list.current;
    return row < app->explorer.flat_count ? app->explorer.flat[row] : NULL;
}

static void act_source_control(knox_app_t *app)
{
    /* From the explorer, to the repository of the file there. */
    const knox_tree_node_t *n = current_node(app);
    if (app->focus == FOCUS_EXPLORER && n) {
        const knox_repo_t *repo = knox_workspace_find_repo_for_path(&app->ws, n->abs_path);
        if (repo)
            app_select_repo(app, (size_t)(repo - app->ws.repos));
    }
    app->sidebar_visible = true;
    app->exploring = false;
    app->focus = FOCUS_REPOS;
}

static void act_explorer(knox_app_t *app)
{
    app->sidebar_visible = true;
    app->exploring = true;
    app->focus = FOCUS_EXPLORER;
}

static void act_explore_repo(knox_app_t *app)
{
    const knox_repo_t *repo = app_repo(app);
    size_t row = 0;
    act_explorer(app);
    if (repo && knox_explorer_reveal_path(&app->explorer, repo->root_path,
                                          &app->ws, &row) == 0) {
        app->explorer_list.current = app->explorer_list.top = row;
        app_say(app, "Exploring %s", repo->name);
    }
}

static void act_graph(knox_app_t *app)
{
    app_close_picker(app);
    /* A graph in this tab, else the first in another, else a new tab. */
    for (size_t i = 0; i < app->tab_count; i++) {
        size_t t = (app->active_tab + i) % app->tab_count;
        knox_pane_t *panes[MAX_PANES];
        size_t n = knox_split_leaves(app->tabs[t].root, panes, MAX_PANES);
        for (size_t p = 0; p < n; p++) {
            if (panes[p]->content != KNOX_PANE_GRAPH)
                continue;
            app->active_tab = t;
            app->tabs[t].active_pane = panes[p];
            app->focus = FOCUS_MAIN;
            if (panes[p]->repo_idx != app->active_repo) {
                panes[p]->repo_idx = app->active_repo;
                panes[p]->list = (tam_tui_list_t){0};
                app_ensure_graph(app, app->active_repo, panes[p]->graph_all_branches,
                                 panes[p]->graph_show_remotes, true);
            }
            return;
        }
    }
    knox_pane_t *pane = knox_pane_new(KNOX_PANE_GRAPH, app->active_repo);
    if (pane)
        (void)app_add_tab(app, "Git Graph", pane);
}

static void act_sidebar(knox_app_t *app)
{
    app->sidebar_visible = !app->sidebar_visible;
    if (!app->sidebar_visible)
        app->focus = app->picker ? FOCUS_PICKER : FOCUS_MAIN;
}

/* ---- Tabs and splits -------------------------------------------------- */

static void go_to_tab(knox_app_t *app, size_t index)
{
    if (index >= app->tab_count)
        return;
    app_close_picker(app);
    app->active_tab = index;
    app->focus = FOCUS_MAIN;
}

static void act_tab_prev(knox_app_t *app)
{
    go_to_tab(app, (app->active_tab + app->tab_count - 1) % app->tab_count);
}

static void act_tab_next(knox_app_t *app)
{
    go_to_tab(app, (app->active_tab + 1) % app->tab_count);
}

static void act_new_tab(knox_app_t *app)
{
    if (app->tab_count == MAX_TABS) {
        app_fail(app, "No more than %d tabs; close one first", MAX_TABS);
        return;
    }
    const knox_repo_t *repo = app_repo(app);
    knox_pane_t *pane = knox_pane_new(KNOX_PANE_GRAPH, app->active_repo);
    char title[64];
    snprintf(title, sizeof(title), "Graph %.50s", repo ? repo->name : "");
    if (pane)
        (void)app_add_tab(app, title, pane);
}

static void act_close(knox_app_t *app)
{
    if (app->picker) {
        app_close_picker(app);
        return;
    }
    knox_tab_t *tab = app_tab(app);
    if (!tab)
        return;
    if (knox_split_count_leaves(tab->root) > 1) {
        knox_split_node_t *leaf = knox_split_find_pane(tab->root, tab->active_pane);
        knox_split_node_t *root = tab->root;
        knox_pane_t *next = knox_split_close(tab->root, leaf, &root);
        tab->root = root;
        if (next)
            tab->active_pane = next;
        app_say(app, "Closed split pane");
    } else if (app->tab_count > 1) {
        knox_split_free_tree(tab->root);
        app->tab_count--;
        memmove(tab, tab + 1, (app->tab_count - app->active_tab) * sizeof(*tab));
        if (app->active_tab >= app->tab_count)
            app->active_tab = app->tab_count - 1;
        app_say(app, "Closed tab");
    } else {
        app_say(app, "Cannot close the last open tab");
    }
}

static void split(knox_app_t *app, knox_node_type_t type)
{
    app_close_picker(app);
    knox_tab_t *tab = app_tab(app);
    knox_split_node_t *leaf = tab ? knox_split_find_pane(tab->root, tab->active_pane) : NULL;
    if (!leaf)
        return;
    if (knox_split_count_leaves(tab->root) >= MAX_PANES) {
        app_fail(app, "No more than %d panes in a tab", MAX_PANES);
        return;
    }
    const knox_pane_t *from = tab->active_pane;
    const knox_viewer_doc_t *doc = &from->doc;
    knox_pane_t *pane = knox_pane_new(from->content, from->repo_idx);
    if (!pane)
        return;
    pane->graph_all_branches = from->graph_all_branches;
    memcpy(pane->commit, from->commit, sizeof(pane->commit));
    pane->list = from->list;
    if (from->content == KNOX_PANE_VIEWER) {
        int rc = doc->abs_path
            ? knox_viewer_open_file(&pane->doc, doc->abs_path, doc->repo_name,
                                    doc->render_mode, from->cols > 0 ? from->cols : 72,
                                    app->opts.ascii)
            : knox_viewer_open_buffer(&pane->doc, doc->kind, doc->title, doc->repo_name,
                                      doc->breadcrumb, doc->raw_text, doc->raw_len,
                                      doc->lang);
        if (rc != 0) {
            knox_pane_free(pane);
            app_fail(app, "Cannot open it a second time: %s", strerror(errno));
            return;
        }
        if (doc->side_by_side)
            (void)knox_viewer_toggle_side_by_side(&pane->doc);
        pane->doc.wrap_lines = doc->wrap_lines;
        pane->doc.cursor_line = doc->cursor_line;
        pane->show_line = true;
    }
    if (!knox_split_pane(leaf, type, pane)) {
        knox_pane_free(pane);
        app_fail(app, "Out of memory");
        return;
    }
    tab->active_pane = pane;
    tab->preview = false;
    app->focus = FOCUS_MAIN;
    app_say(app, type == KNOX_NODE_SPLIT_V ? "Split side by side"
                                           : "Split one above the other");
}

static void act_split_v(knox_app_t *app) { split(app, KNOX_NODE_SPLIT_V); }
static void act_split_h(knox_app_t *app) { split(app, KNOX_NODE_SPLIT_H); }

/* ---- Files and diffs --------------------------------------------------- */

static knox_pane_t *viewer(knox_app_t *app)
{
    knox_pane_t *pane = app_pane(app);
    if (pane && pane->content == KNOX_PANE_VIEWER)
        return pane;
    app_say(app, "Open a file or a diff first");
    return NULL;
}

static void act_wrap(knox_app_t *app)
{
    knox_pane_t *pane = viewer(app);
    if (!pane)
        return;
    if (pane->doc.render_mode) {
        app_say(app, "The rendered view always wraps");
        return;
    }
    knox_viewer_toggle_wrap(&pane->doc);
    pane->show_line = true;
    app_say(app, "Word wrap %s", pane->doc.wrap_lines ? "on" : "off");
}

static void act_side_by_side(knox_app_t *app)
{
    knox_pane_t *pane = viewer(app);
    if (!pane)
        return;
    if (pane->doc.kind != KNOX_DOC_DIFF) {
        app_say(app, "This is a file, not a diff");
        return;
    }
    knox_viewer_toggle_side_by_side(&pane->doc);
    pane->show_line = true;
}

static void act_render(knox_app_t *app)
{
    knox_pane_t *pane = viewer(app);
    if (!pane)
        return;
    if (pane->doc.kind == KNOX_DOC_DIFF) {
        app_say(app, "A diff has no rendered view");
        return;
    }
    (void)knox_viewer_toggle_render(&pane->doc, pane->cols > 0 ? pane->cols : 72,
                                    app->opts.ascii);
    pane->show_line = true;
}

static void act_branch_filter(knox_app_t *app)
{
    knox_pane_t *pane = app_pane(app);
    if (!pane || pane->content != KNOX_PANE_GRAPH) {
        app_say(app, "Go to the commit graph first");
        return;
    }
    pane->graph_all_branches = !pane->graph_all_branches;
    app_ensure_graph(app, pane->repo_idx, pane->graph_all_branches,
                     pane->graph_show_remotes, true);
}

static const knox_file_change_t *commit_file(knox_app_t *app, const knox_pane_t *pane)
{
    return pane && pane->content == KNOX_PANE_COMMIT_DETAIL &&
           pane->repo_idx < app->ws.count &&
           pane->list.current < app_pane_rows(app, pane)
           ? &app->details.files[pane->list.current] : NULL;
}

static void act_commit_file(knox_app_t *app)
{
    const knox_pane_t *pane = app_pane(app);
    const knox_file_change_t *c = app->focus == FOCUS_MAIN ? commit_file(app, pane) : NULL;
    if (!c) {
        app_say(app, "Choose a file of a commit first");
        return;
    }
    const knox_repo_t *repo = &app->ws.repos[pane->repo_idx];
    char *text = knox_repo_show_commit_file(repo, pane->commit, c->path);
    knox_pane_t *file = text ? knox_pane_new(KNOX_PANE_VIEWER, pane->repo_idx) : NULL;
    if (file) {
        char title[64], where[512];
        size_t len = strlen(text);
        snprintf(title, sizeof(title), "%.50s@%.7s", c->path, pane->commit);
        snprintf(where, sizeof(where), "%s > %s (at %.8s)", repo->name, c->path,
                 pane->commit);
        (void)knox_viewer_open_buffer(&file->doc, KNOX_DOC_FILE, title, repo->name, where,
                                      text, len, knox_syntax_detect(c->path, text, len));
        (void)app_add_tab(app, title, file);
    } else {
        app_fail(app, "%s is not in that commit", c->path);
    }
    free(text);
}

/* The commit under the cursor, in a pane below the graph. */
static void show_commit(knox_app_t *app, knox_pane_t *graph)
{
    knox_tab_t *tab = app_tab(app);
    if (graph->list.current >= app_pane_rows(app, graph))
        return;
    const char *hash = app->graph.commits[graph->list.current].hash;

    knox_pane_t *panes[MAX_PANES], *details = NULL;
    size_t n = knox_split_leaves(tab->root, panes, MAX_PANES);
    for (size_t i = 0; i < n && !details; i++)
        if (panes[i]->content == KNOX_PANE_COMMIT_DETAIL)
            details = panes[i];
    if (!details) {
        knox_split_node_t *leaf = knox_split_find_pane(tab->root, graph);
        details = knox_pane_new(KNOX_PANE_COMMIT_DETAIL, graph->repo_idx);
        if (!leaf || !details || !knox_split_pane(leaf, KNOX_NODE_SPLIT_H, details)) {
            knox_pane_free(details);
            return;
        }
        leaf->percent = 55;
    }
    details->repo_idx = graph->repo_idx;
    details->list = (tam_tui_list_t){0};
    snprintf(details->commit, sizeof(details->commit), "%s", hash);
    tab->active_pane = details;
}

static void show_commit_diff(knox_app_t *app, const knox_pane_t *pane)
{
    const knox_file_change_t *c = commit_file(app, pane);
    if (!c)
        return;
    const knox_repo_t *repo = &app->ws.repos[pane->repo_idx];
    char title[64], where[512];
    char *diff;
    if (strcmp(pane->commit, KNOX_UNCOMMITTED_HASH) == 0) {
        snprintf(title, sizeof(title), "Diff %.55s", c->path);
        snprintf(where, sizeof(where), "%s > %s (working tree)", repo->name, c->path);
        diff = knox_repo_diff_working_file(repo, c);
    } else {
        snprintf(title, sizeof(title), "%.7s:%.50s", pane->commit, c->path);
        snprintf(where, sizeof(where), "%s > commit %.8s > %s", repo->name,
                 pane->commit, c->path);
        diff = knox_repo_diff_commit_file(repo, pane->commit, c->path);
    }
    if (diff)
        app_open_diff(app, title, where, diff);
    else
        app_fail(app, "Git gave no diff of %s", c->path);
}

static void open_node(knox_app_t *app, bool toggle)
{
    const knox_tree_node_t *n = current_node(app);
    if (!n)
        return;
    if (!n->is_dir)
        app_open_file(app, n->abs_path);
    else if (toggle || !n->expanded)
        knox_explorer_toggle_node(&app->explorer, app->explorer_list.current, &app->ws);
}

static void act_open(knox_app_t *app)
{
    const knox_repo_t *repo = app_repo(app);
    const knox_file_change_t *c = app_change(app);
    knox_pane_t *pane = app_pane(app);
    switch (app->focus) {
    case FOCUS_REPOS:
        if (repo)
            act_explore_repo(app);
        break;
    case FOCUS_CHANGES:
        if (c) {
            char title[64], where[512];
            snprintf(title, sizeof(title), "Diff %.55s", c->path);
            snprintf(where, sizeof(where), "%s > %s (working tree)", repo->name, c->path);
            app_open_diff(app, title, where, knox_repo_diff_working_file(repo, c));
        }
        break;
    case FOCUS_EXPLORER:
        open_node(app, true);
        break;
    case FOCUS_PICKER:
        if (app->picker == PICKER_STASHES)
            act_show_stash(app);
        else
            act_check_out(app);
        break;
    default:
        if (pane && pane->content == KNOX_PANE_GRAPH)
            show_commit(app, pane);
        else if (pane && pane->content == KNOX_PANE_COMMIT_DETAIL)
            show_commit_diff(app, pane);
        break;
    }
}

#define SIDEWAYS 4

/* The file in front when it can scroll sideways. */
static knox_viewer_doc_t *wide_doc(knox_app_t *app)
{
    knox_pane_t *pane = app->focus == FOCUS_MAIN ? app_pane(app) : NULL;
    return pane && pane->content == KNOX_PANE_VIEWER && !pane->doc.render_mode &&
           !pane->doc.wrap_lines ? &pane->doc : NULL;
}

static void act_left(knox_app_t *app)
{
    knox_viewer_doc_t *doc = wide_doc(app);
    const knox_tree_node_t *n = current_node(app);
    if (app->focus == FOCUS_EXPLORER) {
        if (n && n->is_dir && n->expanded)
            knox_explorer_toggle_node(&app->explorer, app->explorer_list.current,
                                      &app->ws);
    } else if (doc && doc->left_col > 0) {
        doc->left_col = doc->left_col > SIDEWAYS ? doc->left_col - SIDEWAYS : 0;
    } else if (app->focus == FOCUS_MAIN && app->sidebar_visible && app->exploring) {
        app->focus = FOCUS_EXPLORER;
    }
}

static void act_right(knox_app_t *app)
{
    knox_viewer_doc_t *doc = wide_doc(app);
    if (app->focus == FOCUS_REPOS)
        act_open(app);
    else if (app->focus == FOCUS_EXPLORER)
        open_node(app, false);
    else if (doc && doc->left_col < 100000)
        doc->left_col += SIDEWAYS;
}

/* The path of the file with the keys, in `out`; false when there is none. */
static bool current_path(knox_app_t *app, char *out, size_t cap)
{
    const knox_repo_t *repo = app_repo(app);
    const knox_file_change_t *c = app_change(app);
    const knox_tree_node_t *n = current_node(app);
    const knox_pane_t *pane = app_pane(app);
    int len = 0;
    if (app->focus == FOCUS_CHANGES && c)
        len = snprintf(out, cap, "%s/%s", repo->root_path, c->path);
    else if (app->focus == FOCUS_EXPLORER && n)
        len = snprintf(out, cap, "%s", n->abs_path);
    else if (app->focus == FOCUS_MAIN && pane &&
             pane->content == KNOX_PANE_VIEWER && pane->doc.abs_path)
        len = snprintf(out, cap, "%s", pane->doc.abs_path);
    return len > 0 && (size_t)len < cap;
}

static void act_edit(knox_app_t *app)
{
    char path[4096];
    const knox_tree_node_t *n = current_node(app);
    if (!current_path(app, path, sizeof(path)) ||
        (app->focus == FOCUS_EXPLORER && n->is_dir)) {
        app_say(app, "Choose a file to edit in a file view, the explorer or Changes");
        return;
    }
    knox_pane_t *pane = app->focus == FOCUS_MAIN ? app_pane(app) : NULL;
    char line[32];
    snprintf(line, sizeof(line), "+%zu",
             pane && !pane->doc.render_mode ? pane->doc.cursor_line + 1 : (size_t)1);

    const char *editor = getenv("VISUAL");
    if (!editor || !*editor)
        editor = getenv("EDITOR");
    if (!editor || !*editor)
        editor = "tam-edit";
    if (!app->face.edit_file) {
        app_fail(app, "Cannot start %s here", editor);
        return;
    }
    int rc = app->face.edit_file(app->face_data, editor, line, path);
    if (rc < 0) {
        app_fail(app, "%s: %s", editor, strerror(errno));
        return;
    }

    if (app->tui) {
        knox_repo_t *repo = knox_workspace_find_repo_for_path(&app->ws, path);
        if (repo)
            knox_repo_refresh_status(repo);
        app_git_changed(app);
        if (pane)
            (void)app_reload_file(app, pane);
        app_say(app, "Returned from %s", editor);
    } else {
        app_say(app, "Opened %s in %s", path, editor);
    }
}

static void act_copy(knox_app_t *app)
{
    char text[4096] = "";
    const knox_repo_t *repo = app_repo(app);
    const knox_pane_t *pane = app->focus == FOCUS_MAIN ? app_pane(app) : NULL;
    size_t row = app->picker_list.current;
    if (app->focus == FOCUS_REPOS && repo)
        snprintf(text, sizeof(text), "%s", repo->root_path);
    else if (app->focus == FOCUS_PICKER && app->picker == PICKER_STASHES &&
             row < app->stash_count)
        snprintf(text, sizeof(text), "%s", app->stashes[row].ref);
    else if (app->focus == FOCUS_PICKER && app_branch(app, row))
        snprintf(text, sizeof(text), "%s", app_branch(app, row)->name);
    else if (pane && pane->content == KNOX_PANE_GRAPH &&
             pane->list.current < app->graph.commit_count)
        snprintf(text, sizeof(text), "%s", app->graph.commits[pane->list.current].hash);
    else if (pane && pane->content == KNOX_PANE_COMMIT_DETAIL)
        snprintf(text, sizeof(text), "%s", pane->commit);
    else if (!current_path(app, text, sizeof(text)))
        text[0] = '\0';
    if (!text[0]) {
        app_say(app, "Nothing to copy here");
        return;
    }
    snprintf(app->clipboard, sizeof(app->clipboard), "%s", text);
    if (app->face.copy && app->face.copy(app->face_data, text, strlen(text)) < 0)
        app_fail(app, "Cannot copy: %s", strerror(errno));
    else
        app_say(app, "Copied %s", text);
}

/* ---- Find -------------------------------------------------------------- */

static bool has(const char *text, const char *want)
{
    return text && strcasestr(text, want) != NULL;
}

static bool row_matches(knox_app_t *app, size_t row, const char *want)
{
    const knox_pane_t *pane = app_pane(app);
    switch (app->focus) {
    case FOCUS_REPOS:
        return has(app->ws.repos[row].name, want);
    case FOCUS_CHANGES:
        return has(app_repo(app)->changes[row].path, want);
    case FOCUS_EXPLORER:
        return has(app->explorer.flat[row]->name, want);
    case FOCUS_PICKER:
        return app->picker == PICKER_STASHES ? has(app->stashes[row].message, want)
                                             : has(app_branch(app, row)->name, want) ||
                                               has(app_branch(app, row)->subject, want);
    default:
        if (pane->content == KNOX_PANE_GRAPH) {
            const knox_commit_t *c = &app->graph.commits[row];
            return has(c->subject, want) || has(c->author, want) ||
                   strncasecmp(c->hash, want, strlen(want)) == 0;
        }
        return has(app->details.files[row].path, want);
    }
}

/* The next match, going round at the ends; `step` leaves this row. */
static void find(knox_app_t *app, bool forward, bool step)
{
    const char *want = app->focus == FOCUS_EXPLORER ? app->explorer.filter :
                       app->focus == FOCUS_PICKER && app->picker == PICKER_BRANCHES
                       ? app->branch_filter : app->find_text;
    if (!want[0]) {
        app_say(app, "Nothing to find yet");
        return;
    }
    knox_pane_t *pane = app->focus == FOCUS_MAIN ? app_pane(app) : NULL;
    if (pane && pane->content == KNOX_PANE_VIEWER) {
        if (knox_viewer_search(&pane->doc, want, forward, step))
            pane->show_line = true;
        else
            app_say(app, "No match for \"%s\"", want);
        return;
    }
    size_t count = 0;
    tam_tui_list_t *list = app_list(app, &count);
    for (size_t k = step ? 1 : 0; list && k <= count && count > 0; k++) {
        size_t row = (forward ? list->current + k
                              : list->current + count - k % count) % count;
        if (row_matches(app, row, want)) {
            list->current = row;
            return;
        }
    }
    app_say(app, "No match for \"%s\"", want);
}

static void act_find_next(knox_app_t *app) { find(app, true, true); }
static void act_find_prev(knox_app_t *app) { find(app, false, true); }

/* The explorer and the branches show only what matches, as it is typed. */
static bool narrows(const knox_app_t *app)
{
    return app->focus == FOCUS_EXPLORER ||
           (app->focus == FOCUS_PICKER && app->picker == PICKER_BRANCHES);
}

static void narrow(knox_app_t *app, const char *text)
{
    if (app->focus == FOCUS_EXPLORER) {
        knox_explorer_set_filter(&app->explorer, text, &app->ws);
        app->explorer_list = (tam_tui_list_t){0};
    } else {
        snprintf(app->branch_filter, sizeof(app->branch_filter), "%.127s", text);
        app->picker_list = (tam_tui_list_t){0};
    }
}

static void act_find(knox_app_t *app)
{
    const char *now = !narrows(app) ? app->find_text :
                      app->focus == FOCUS_EXPLORER ? app->explorer.filter
                                                   : app->branch_filter;
    size_t count = 0;
    const tam_tui_list_t *list = app_list(app, &count);
    snprintf(app->find_before, sizeof(app->find_before), "%s", now);
    app->find_row = list ? list->current : 0;
    app_ask(app, ASK_FIND, "Find", app->find_before, "Find");
}

/* Back to what showed before the prompt opened. */
static void cancel_find(knox_app_t *app)
{
    if (!narrows(app))
        return;
    narrow(app, app->find_before);
    size_t count = 0;
    tam_tui_list_t *list = app_list(app, &count);
    if (list)
        tam_tui_list_set(list, count, app->find_row);
}

static void submit_find(knox_app_t *app, const char *text)
{
    if (narrows(app)) {
        narrow(app, text);
        if (text[0])
            app_say(app, "Showing matches for \"%s\"; Escape shows all", text);
        return;
    }
    if (!text[0])
        return;
    snprintf(app->find_text, sizeof(app->find_text), "%.127s", text);
    find(app, true, false);
}

/* ---- The rest ---------------------------------------------------------- */

static void act_mark(knox_app_t *app)
{
    const knox_file_change_t *c = app_change(app);
    if (app->focus == FOCUS_CHANGES && c)
        app_toggle_mark(app, c->path);
    else
        app_say(app, "Only files in Changes can be marked");
}

static void act_stage_or_page(knox_app_t *app)
{
    if (app->focus == FOCUS_CHANGES)
        act_stage(app);
    else
        act_page_down(app);
}

static void act_cancel(knox_app_t *app)
{
    if (app->focus == FOCUS_EXPLORER && app->explorer.filter[0]) {
        narrow(app, "");
        app_say(app, "Showing all files");
    } else if (app->focus == FOCUS_PICKER && app->branch_filter[0]) {
        narrow(app, "");
    } else if (app->picker) {
        app_close_picker(app);
    } else if (app->focus == FOCUS_CHANGES) {
        app_clear_marks(app);
    }
}

static void act_redraw(knox_app_t *app)
{
    if (app->face.redraw)
        app->face.redraw(app->face_data);
}

static void act_pause(knox_app_t *app)
{
    if (app->face.pause)
        app->face.pause(app->face_data);
}

static void act_help(knox_app_t *app)
{
    if (app->face.guide)
        app->face.guide(app->face_data);
}

static void act_commands(knox_app_t *app)
{
    if (app->face.commands)
        app->face.commands(app->face_data);
}

static void act_quit(knox_app_t *app)     { app->running = false; }

static const knox_action_t ACTIONS[] = {
    { "guidance",            act_help },
    { "execute",             act_commands },
    { "quit",                act_quit },
    { "open",                act_open }, /* a click on the current row */
    { "open-or-inspect",     act_open },
    { "move-up",             act_up },
    { "move-down",           act_down },
    { "page-up",             act_page_up },
    { "page-down",           act_page_down },
    { "jump-top",            act_first },
    { "jump-bottom",         act_last },
    { "scroll-left",         act_left },
    { "scroll-right",        act_right },
    { "focus-next",          act_focus_next },
    { "focus-prev",          act_focus_prev },
    { "focus-other-pane",    act_other_pane },
    { "view-source-control", act_source_control },
    { "view-explorer",       act_explorer },
    { "explore-repo",        act_explore_repo },
    { "view-graph",          act_graph },
    { "toggle-sidebar",      act_sidebar },
    { "tab-prev",            act_tab_prev },
    { "tab-next",            act_tab_next },
    { "new",                 act_new_tab },
    { "close",               act_close },
    { "split-vertical",      act_split_v },
    { "split-horizontal",    act_split_h },
    { "toggle-wrap",         act_wrap },
    { "toggle-diff-split",   act_side_by_side },
    { "toggle-render-mode",  act_render },
    { "cycle-branch-filter", act_branch_filter },
    { "view-commit-file",    act_commit_file },
    { "open-in-editor",      act_edit },
    { "copy",                act_copy },
    { "find",                act_find },
    { "find-next",           act_find_next },
    { "find-prev",           act_find_prev },
    { "mark",                act_mark },
    { "stage-or-page-down",  act_stage_or_page },
    { "update",              app_update },
    { "clear-screen",        act_redraw },
    { "cancel-mode",         act_cancel },
    { "pause",               act_pause },
};

static bool run_from(const knox_action_t *table, size_t count, knox_app_t *app,
                     const char *id)
{
    for (size_t i = 0; i < count; i++)
        if (strcmp(table[i].id, id) == 0) {
            table[i].run(app);
            return true;
        }
    return false;
}

static void run_action(knox_app_t *app, const char *id)
{
    /* New creates an item in the active picker, or a tab in the workbench. */
    if (app->focus == FOCUS_PICKER && strcmp(id, "new") == 0) {
        if (app->picker == PICKER_BRANCHES)
            id = "branch-new";
        else if (app->picker == PICKER_STASHES)
            id = "stash-new";
    }
    if (strncmp(id, "tab-", 4) == 0 && id[4] >= '0' && id[4] <= '9' && !id[5]) {
        go_to_tab(app, id[4] == '0' ? 9 : (size_t)(id[4] - '1'));
        return;
    }
    if (!run_from(ACTIONS, sizeof(ACTIONS) / sizeof(ACTIONS[0]), app, id))
        (void)run_from(KNOX_GIT_ACTIONS, KNOX_GIT_ACTION_COUNT, app, id);
}

void app_ask(knox_app_t *app, knox_ask_t ask, const char *label,
             const char *initial, const char *submit)
{
    if (app->face.prompt &&
        app->face.prompt(app->face_data, ask, label, initial, submit) == 0)
        app->ask = ask;
    else
        app_fail(app, "Cannot ask: %s", strerror(errno));
}

/* A click or the wheel fell on this list. */
static void focus_target(knox_app_t *app, const void *target)
{
    if (target == &app->repos_list)
        app->focus = FOCUS_REPOS;
    else if (target == &app->changes_list)
        app->focus = FOCUS_CHANGES;
    else if (target == &app->explorer_list)
        app->focus = FOCUS_EXPLORER;
    else if (target == &app->picker_list)
        app->focus = FOCUS_PICKER;
    knox_tab_t *tab = app_tab(app);
    knox_pane_t *panes[MAX_PANES];
    size_t n = tab && !app->picker ? knox_split_leaves(tab->root, panes, MAX_PANES) : 0;
    for (size_t i = 0; i < n; i++)
        if (target == &panes[i]->list) {
            tab->active_pane = panes[i];
            app->focus = FOCUS_MAIN;
        }
}

/* What follows from a list's current row, however it moved. */
static void follow_lists(knox_app_t *app)
{
    if (app->repos_list.current != app->active_repo)
        app_select_repo(app, app->repos_list.current);
    app_follow_changes(app);
    knox_tab_t *tab = app_tab(app);
    knox_pane_t *panes[MAX_PANES];
    size_t n = tab ? knox_split_leaves(tab->root, panes, MAX_PANES) : 0;
    for (size_t i = 0; i < n; i++)
        if (panes[i]->content == KNOX_PANE_VIEWER && !panes[i]->show_line)
            panes[i]->doc.cursor_line = doc_line_of(&panes[i]->doc,
                                                    panes[i]->list.current);
}

void knox_ui_event(knox_app_t *app, const tam_tui_event_t *ev)
{
    /* The library's text is gone once it is called again. */
    char text[TAM_TUI_PROMPT_MAX + 1];
    knox_ask_t ask = app->ask;
    switch (ev->type) {
    case TAM_TUI_EVENT_ACTION:
        app->message[0] = '\0';
        run_action(app, ev->action);
        break;
    case TAM_TUI_EVENT_FOCUS:
        app->message[0] = '\0';
        focus_target(app, ev->target);
        /* A right click opened the menu of what had the keys before. */
        if (tam_tui_modal(app->tui) == TAM_TUI_MODAL_MENU) {
            follow_lists(app);
            knox_ui_use(app);
            (void)tam_tui_menu(app->tui, false);
        }
        break;
    case TAM_TUI_EVENT_TAB:
        app->message[0] = '\0';
        go_to_tab(app, ev->index);
        break;
    case TAM_TUI_EVENT_CHANGE:
        if (ask == ASK_FIND && narrows(app)) {
            snprintf(text, sizeof(text), "%s", ev->text);
            narrow(app, text);
        }
        break;
    case TAM_TUI_EVENT_SUBMIT:
        app->ask = ASK_NONE;
        app->message[0] = '\0';
        snprintf(text, sizeof(text), "%s", ev->text);
        if (ask == ASK_FIND)
            submit_find(app, text);
        else
            git_submit(app, ask, text);
        break;
    case TAM_TUI_EVENT_ANSWER:
        app->ask = ASK_NONE;
        git_answer(app, ask, ev->yes);
        break;
    case TAM_TUI_EVENT_CANCEL:
        app->ask = ASK_NONE;
        if (ask == ASK_FIND)
            cancel_find(app);
        else
            git_answer(app, ask, false);
        break;
    default:
        break;
    }
    if (app->running)
        follow_lists(app);
}

void knox_ui_action(knox_app_t *app, const char *id)
{
    if (!id || !app->running)
        return;
    app->message[0] = '\0';
    run_action(app, id);
    if (app->running)
        follow_lists(app);
}

bool knox_ui_narrows(const knox_app_t *app)
{
    return narrows(app);
}

void knox_ui_narrow(knox_app_t *app, const char *text)
{
    if (!narrows(app))
        return;
    narrow(app, text ? text : "");
    follow_lists(app);
}

void knox_ui_find_step(knox_app_t *app, const char *text, bool forward)
{
    if (!narrows(app) && text && text[0])
        snprintf(app->find_text, sizeof(app->find_text), "%.127s", text);
    app->message[0] = '\0';
    find(app, forward, true);
    if (app->running)
        follow_lists(app);
}

static tam_tui_list_t *list_for(knox_app_t *app, knox_focus_t focus,
                                knox_pane_t *pane, size_t *count)
{
    knox_repo_t *repo = app_repo(app);
    switch (focus) {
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
        *count = pane ? app_pane_rows(app, pane) : 0;
        return pane ? &pane->list : NULL;
    }
}

void knox_ui_click_row(knox_app_t *app, knox_focus_t focus, knox_pane_t *pane,
                       size_t row, bool allow_open)
{
    app->message[0] = '\0';
    size_t count = 0;
    tam_tui_list_t *list = list_for(app, focus, pane, &count);
    bool was_focused = (app->focus == focus) &&
                       (focus != FOCUS_MAIN || app_pane(app) == pane);
    bool again = allow_open && was_focused && list && row < count &&
                 list->current == row;
    app->focus = focus;
    if (focus == FOCUS_MAIN && pane) {
        knox_tab_t *tab = app_tab(app);
        if (tab)
            tab->active_pane = pane;
    }
    if (list && row < count)
        tam_tui_list_set(list, count, row);
    if (again)
        run_action(app, "open");
    if (app->running)
        follow_lists(app);
}

void knox_ui_scroll_list(knox_app_t *app, knox_focus_t focus, knox_pane_t *pane,
                         long delta)
{
    size_t count = 0;
    tam_tui_list_t *list = list_for(app, focus, pane, &count);
    if (list && count > 0)
        tam_tui_list_scroll(list, count, delta);
    if (app->running)
        follow_lists(app);
}

void knox_ui_submit(knox_app_t *app, const char *text)
{
    knox_ask_t ask = app->ask;
    app->ask = ASK_NONE;
    app->message[0] = '\0';
    if (ask == ASK_FIND)
        submit_find(app, text ? text : "");
    else
        git_submit(app, ask, text ? text : "");
    if (app->running)
        follow_lists(app);
}

void knox_ui_answer(knox_app_t *app, bool yes)
{
    knox_ask_t ask = app->ask;
    app->ask = ASK_NONE;
    app->message[0] = '\0';
    git_answer(app, ask, yes);
    if (app->running)
        follow_lists(app);
}

void knox_ui_cancel_ask(knox_app_t *app)
{
    knox_ask_t ask = app->ask;
    app->ask = ASK_NONE;
    if (ask == ASK_FIND)
        cancel_find(app);
    else if (ask != ASK_NONE)
        git_answer(app, ask, false);
    if (app->running)
        follow_lists(app);
}
