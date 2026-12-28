/*
 * While the keys are in Changes, a tab in the main part shows the whole of
 * the chosen file. One tab is used over and over.
 */
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* A file is read as soon as the row is chosen, so a very large one is not. */
#define PREVIEW_MAX ((off_t)8 * 1024 * 1024)

/* The tab to show it in; a split one is the reader's to keep. */
static knox_tab_t *preview_tab(knox_app_t *app)
{
    for (size_t i = 0; i < app->tab_count; i++) {
        knox_tab_t *tab = &app->tabs[i];
        if (tab->preview && knox_split_count_leaves(tab->root) == 1)
            return tab;
        tab->preview = false;
    }
    return NULL;
}

/* What git holds of a file that is gone: as last committed, else as staged. */
static char *gone_text(const knox_repo_t *repo, const knox_file_change_t *c)
{
    char *text = knox_repo_show_commit_file(repo, "HEAD", c->path);
    if (!text && c->old_path)
        text = knox_repo_show_commit_file(repo, "HEAD", c->old_path);
    if (!text)
        text = knox_repo_show_commit_file(repo, "", c->path);
    return text;
}

/* Fills `doc` with the file, or with a line saying why there is none. */
static void load(knox_app_t *app, knox_viewer_doc_t *doc, const knox_repo_t *repo,
                 const knox_file_change_t *c, const char *path, const char *title,
                 int cols)
{
    char where[512], note[4352];
    snprintf(where, sizeof(where), "%s > %s", repo->name, c->path);
    note[0] = '\0';

    struct stat st;
    if (lstat(path, &st) != 0) {
        char *text = errno == ENOENT ? gone_text(repo, c) : NULL;
        if (text) {
            size_t len = strlen(text);
            snprintf(where, sizeof(where), "%s > %s (deleted; last committed)",
                     repo->name, c->path);
            (void)knox_viewer_open_buffer(doc, KNOX_DOC_FILE, title, repo->name, where,
                                          text, len,
                                          knox_syntax_detect(c->path, text, len));
            free(text);
            return;
        }
        snprintf(note, sizeof(note), "(cannot read this file)\n");
    } else if (S_ISLNK(st.st_mode)) {
        /* Say where it points; do not follow it. */
        char target[4096];
        ssize_t n = readlink(path, target, sizeof(target) - 1);
        target[n > 0 ? n : 0] = '\0';
        snprintf(note, sizeof(note), "(symbolic link to %s)\n", target);
    } else if (!S_ISREG(st.st_mode)) {
        snprintf(note, sizeof(note), "(not a regular file)\n");
    } else if (st.st_size > PREVIEW_MAX) {
        snprintf(note, sizeof(note), "(too large to show here; e opens it)\n");
    } else if (knox_viewer_open_file(doc, path, repo->name, true, cols,
                                     app->opts.ascii) != 0) {
        snprintf(note, sizeof(note), "(cannot read this file)\n");
    }
    if (note[0])
        (void)knox_viewer_open_buffer(doc, KNOX_DOC_FILE, title, repo->name, where,
                                      note, strlen(note), KNOX_LANG_PLAIN);
}

/* Brings the preview of the chosen change to the front; the keys stay. */
static void show(knox_app_t *app, const knox_repo_t *repo,
                 const knox_file_change_t *c, const char *path)
{
    char title[64];
    app_file_title(repo, path, title, sizeof(title));
    knox_focus_t focus = app->focus;
    knox_tab_t *tab = preview_tab(app);
    bool same = tab && strcmp(app->preview_path, path) == 0;
    if (!tab) {
        knox_pane_t *pane = knox_pane_new(KNOX_PANE_VIEWER, app->active_repo);
        tab = pane ? app_add_tab(app, title, pane) : NULL;
        if (!tab)
            return;
        tab->preview = true;
    }
    knox_pane_t *pane = tab->active_pane;
    int cols = pane->cols > 0 ? pane->cols : app_new_pane_cols(app);
    struct stat st;
    /* The same file again keeps its place. */
    if (!same || !pane->doc.abs_path || lstat(path, &st) != 0 ||
        !S_ISREG(st.st_mode) || st.st_size > PREVIEW_MAX ||
        !app_reload_file(app, pane)) {
        load(app, &pane->doc, repo, c, path, title, cols);
        pane->list = (tam_tui_list_t){0};
        pane->show_line = false;
        pane->file_stale = false;
    }
    pane->repo_idx = app->active_repo;
    snprintf(tab->title, sizeof(tab->title), "%s", title);
    snprintf(app->preview_path, sizeof(app->preview_path), "%s", path);
    app->active_tab = (size_t)(tab - app->tabs);
    app->focus = focus;
}

void app_follow_changes(knox_app_t *app)
{
    const knox_repo_t *repo = app_repo(app);
    size_t count = repo ? repo->change_count : 0;
    /* Nothing left to choose: the keys go back to the repositories. */
    if (app->focus == FOCUS_CHANGES && count == 0)
        app->focus = FOCUS_REPOS;

    bool in = app->focus == FOCUS_CHANGES;
    if (in)
        app->changes_open = true;
    else if (app->focus == FOCUS_REPOS || app->exploring || count == 0)
        app->changes_open = false;

    /* A list of branches or stashes is not covered. */
    if (!in || app->picker) {
        app->previewing = false;
        return;
    }
    tam_tui_list_set(&app->changes_list, count, app->changes_list.current);
    const knox_file_change_t *c = &repo->changes[app->changes_list.current];
    char path[sizeof(app->preview_path)];
    int len = snprintf(path, sizeof(path), "%s/%s", repo->root_path, c->path);
    if (len < 0 || (size_t)len >= sizeof(path))
        return;
    if (!app->previewing || app->preview_stale ||
        strcmp(path, app->preview_path) != 0)
        show(app, repo, c, path);
    app->previewing = true;
    app->preview_stale = false;
}
