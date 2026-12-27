#include "actions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Say what is about to take a while, on the screen, before it starts. */
static void progress(knox_app_t *app, const char *verb, const knox_repo_t *repo)
{
    app_say(app, "%s %s (%s)...", verb, repo->name, repo->branch ? repo->branch : "?");
    (void)knox_ui_draw(app);
}

/* The repository, or NULL with the reason on the status line. */
static knox_repo_t *need_repo(knox_app_t *app)
{
    knox_repo_t *repo = app_repo(app);
    if (!repo)
        app_fail(app, "No Git repository is chosen");
    return repo;
}

/* ---- Stage and commit ------------------------------------------------ */

static bool fully_staged(const knox_file_change_t *c)
{
    return c->staged && !c->unstaged;
}

/* Every marked file, or the current one. Files that are all staged are
 * unstaged; otherwise all become staged. */
void act_stage(knox_app_t *app)
{
    knox_repo_t *repo = need_repo(app);
    knox_file_change_t *current = app_change(app);
    if (!repo)
        return;
    if (app->focus != FOCUS_CHANGES || !current) {
        app_say(app, "Choose a file in Changes to stage it");
        return;
    }

    /* Each step reads the changes again, so keep the names. */
    char **paths = calloc(repo->change_count, sizeof(*paths));
    size_t count = 0;
    bool unstage = true;
    for (size_t i = 0; paths && i < repo->change_count; i++) {
        const knox_file_change_t *c = &repo->changes[i];
        if (app->mark_count > 0 ? !app_is_marked(app, c->path) : c != current)
            continue;
        paths[count] = strdup(c->path);
        if (!paths[count])
            break;
        count++;
        unstage = unstage && fully_staged(c);
    }

    char err[256] = "";
    size_t done = 0;
    while (done < count &&
           (unstage ? knox_repo_unstage_file(repo, paths[done], err, sizeof(err))
                    : knox_repo_stage_file(repo, paths[done], err, sizeof(err))) == 0)
        done++;
    const char *verb = unstage ? "Unstaged" : "Staged";
    if (done < count)
        app_fail(app, "%s: %s", paths[done], err[0] ? err : "Git refused");
    else if (count == 1)
        app_say(app, "%s %s in %s", verb, paths[0], repo->name);
    else if (count > 1)
        app_say(app, "%s %zu files in %s", verb, count, repo->name);
    else
        app_fail(app, "Out of memory");
    for (size_t i = 0; i < count; i++)
        free(paths[i]);
    free(paths);
    if (done == count)
        app_clear_marks(app);
    app->details_hash[0] = '\0';
    knox_explorer_refresh_git_status(&app->explorer, &app->ws);
}

static void act_commit(knox_app_t *app)
{
    knox_repo_t *repo = need_repo(app);
    if (!repo)
        return;
    if (repo->staged_count == 0) {
        char key[64];
        if (!tam_tui_actions_key(app->actions, VIEW_CHANGES, "stage", key, sizeof(key)))
            snprintf(key, sizeof(key), "Stage");
        app_fail(app, "%s: no staged files (%s on a file in Changes stages it)",
                 repo->name, key);
        return;
    }
    char label[128];
    snprintf(label, sizeof(label), "Commit %zu staged in %.60s",
             repo->staged_count, repo->name);
    app_ask(app, ASK_COMMIT, label, NULL, "Commit");
}

/* ---- Fetch, pull, push and sync -------------------------------------- */

static void act_fetch(knox_app_t *app)
{
    knox_repo_t *repo = need_repo(app);
    if (!repo)
        return;
    progress(app, "Fetching", repo);
    char summary[256] = "";
    int rc = knox_repo_fetch(repo, summary, sizeof(summary));
    app_report(app, rc, summary);
    app_git_changed(app);
}

static void fetch_progress(size_t index, size_t total, const knox_repo_t *repo,
                           void *user)
{
    knox_app_t *app = user;
    app_say(app, "Fetching [%zu/%zu] %s...", index + 1, total, repo->name);
    (void)knox_ui_draw(app);
}

static void act_fetch_all(knox_app_t *app)
{
    knox_batch_fetch_result_t result = {0};
    char summary[256] = "";
    (void)knox_workspace_fetch_all(&app->ws, fetch_progress, app, &result,
                                   summary, sizeof(summary));
    app_report(app, result.failed > 0 ? -1 : 0, summary);
    app_git_changed(app);
}

static void act_pull(knox_app_t *app)
{
    knox_repo_t *repo = need_repo(app);
    if (!repo)
        return;
    progress(app, "Pulling", repo);
    char summary[256] = "";
    int rc = knox_repo_pull(repo, summary, sizeof(summary));
    app_report(app, rc, summary);
    app_git_changed(app);
}

static void push_now(knox_app_t *app, bool typed);

/* A push asks first. A sync asks only on a protected branch. The key that
 * starts a sync also answers Yes, so a push to such a branch wants its name
 * typed instead. */
static void ask_push(knox_app_t *app, bool sync)
{
    knox_repo_t *repo = need_repo(app);
    if (!repo)
        return;
    knox_repo_refresh_status(repo);
    const char *branch = repo->branch ? repo->branch : "?";
    if (!sync && repo->ahead == 0 && repo->upstream) {
        app_say(app, "%s (%s): nothing to push", repo->name, branch);
        return;
    }
    app->ask_repo = app->active_repo;
    app->ask_sync = sync;
    snprintf(app->ask_branch, sizeof(app->ask_branch), "%s", branch);

    const char *protected_branch = knox_repo_protected_branch(repo);
    char text[512];
    if (protected_branch && (!sync || repo->ahead > 0)) {
        snprintf(app->ask_name, sizeof(app->ask_name), "%s", protected_branch);
        snprintf(text, sizeof(text), "Type %.60s to push %d commit(s) of %.60s",
                 protected_branch, repo->ahead, repo->name);
        app_ask(app, ASK_PUSH_NAME, text, NULL, sync ? "Sync" : "Push");
        return;
    }
    if (sync && !protected_branch) {
        push_now(app, false);
        return;
    }
    const char *to = repo->upstream ? repo->upstream : "its remote";
    if (sync)
        snprintf(text, sizeof(text), "Sync %.60s: pull, then push %d commit(s) to %.60s?",
                 repo->name, repo->ahead, to);
    else
        snprintf(text, sizeof(text), "Push %d commit(s) of %.60s to %.60s?",
                 repo->ahead, repo->name, to);
    if (tam_tui_confirm(app->tui, text, false) == 0)
        app->ask = ASK_PUSH;
}

static void act_push(knox_app_t *app)
{
    ask_push(app, false);
}

static void act_sync(knox_app_t *app)
{
    ask_push(app, true);
}

/* `typed`: the user typed the protected branch's name. */
static void push_now(knox_app_t *app, bool typed)
{
    if (app->ask_repo >= app->ws.count)
        return;
    knox_repo_t *repo = &app->ws.repos[app->ask_repo];
    /* Another program may have changed the branch since the question. */
    knox_repo_refresh_status(repo);
    if (!repo->branch || strcmp(repo->branch, app->ask_branch) != 0) {
        app_fail(app, "%s is no longer on %s; nothing was pushed", repo->name,
                 app->ask_branch);
        return;
    }
    progress(app, app->ask_sync ? "Syncing" : "Pushing", repo);
    char summary[256] = "";
    int rc = app->ask_sync
             ? knox_repo_sync(repo, typed, summary, sizeof(summary))
             : knox_repo_push(repo, typed, summary, sizeof(summary));
    app_report(app, rc, summary);
    app_git_changed(app);
    if (rc == 1)
        ask_push(app, app->ask_sync);
}

/* ---- Branches and stashes -------------------------------------------- */

static void act_branches(knox_app_t *app)
{
    if (need_repo(app))
        app_open_picker(app, PICKER_BRANCHES);
}

static void act_stashes(knox_app_t *app)
{
    if (need_repo(app))
        app_open_picker(app, PICKER_STASHES);
}

void act_check_out(knox_app_t *app)
{
    knox_repo_t *repo = need_repo(app);
    const knox_branch_info_t *b = app_branch(app, app->picker_list.current);
    if (!repo || !b || !b->name)
        return;
    char summary[256] = "";
    int rc = knox_repo_checkout_branch(repo, b->name, b->is_remote, summary,
                                       sizeof(summary));
    app_report(app, rc, summary);
    if (rc == 0)
        app_close_picker(app);
    app_git_changed(app);
}

static void act_new_branch(knox_app_t *app)
{
    if (need_repo(app))
        app_ask(app, ASK_NEW_BRANCH, "New branch", app->branch_filter, "Create");
}

static const knox_stash_entry_t *current_stash(knox_app_t *app)
{
    size_t row = app->picker_list.current;
    return app->picker == PICKER_STASHES && row < app->stash_count &&
           app->stashes[row].ref ? &app->stashes[row] : NULL;
}

void act_show_stash(knox_app_t *app)
{
    const knox_repo_t *repo = app_repo(app);
    const knox_stash_entry_t *s = current_stash(app);
    if (!repo || !s)
        return;
    char title[64], where[256];
    snprintf(title, sizeof(title), "Stash %s", s->ref);
    snprintf(where, sizeof(where), "%s > %s (%s)", repo->name, s->ref,
             s->message ? s->message : "");
    app_open_diff(app, title, where, knox_repo_diff_stash(repo, s->ref));
}

static void act_new_stash(knox_app_t *app)
{
    if (need_repo(app))
        app_ask(app, ASK_NEW_STASH, "Stash message, or empty", NULL, "Stash");
}

static void apply_stash(knox_app_t *app, bool pop)
{
    knox_repo_t *repo = need_repo(app);
    const knox_stash_entry_t *s = current_stash(app);
    if (!repo || !s)
        return;
    char summary[256] = "";
    int rc = knox_repo_stash_apply(repo, s->ref, pop, summary, sizeof(summary));
    app_open_picker(app, PICKER_STASHES);
    app_report(app, rc, summary);
    app_git_changed(app);
}

static void act_apply_stash(knox_app_t *app)
{
    apply_stash(app, false);
}

static void act_pop_stash(knox_app_t *app)
{
    apply_stash(app, true);
}

static void act_drop_stash(knox_app_t *app)
{
    const knox_stash_entry_t *s = current_stash(app);
    if (!s)
        return;
    /* The number may name another stash by then; the commit does not. */
    snprintf(app->ask_name, sizeof(app->ask_name), "%s", s->hash);
    app->ask_repo = app->active_repo;
    char text[512];
    snprintf(text, sizeof(text), "Drop %s (%.120s) for good?", s->ref,
             s->message ? s->message : "");
    if (tam_tui_confirm(app->tui, text, false) == 0)
        app->ask = ASK_DROP_STASH;
}

static void drop_stash(knox_app_t *app)
{
    if (app->ask_repo >= app->ws.count || app->ask_repo != app->active_repo)
        return;
    knox_repo_t *repo = &app->ws.repos[app->ask_repo];
    app_open_picker(app, PICKER_STASHES);
    for (size_t i = 0; i < app->stash_count; i++) {
        if (strcmp(app->stashes[i].hash, app->ask_name) != 0)
            continue;
        char summary[256] = "";
        int rc = knox_repo_stash_drop(repo, app->stashes[i].ref, summary, sizeof(summary));
        app_open_picker(app, PICKER_STASHES);
        app_report(app, rc, summary);
        app_git_changed(app);
        return;
    }
    app_fail(app, "That stash is gone already");
}

/* ---- Answers --------------------------------------------------------- */

void git_submit(knox_app_t *app, knox_ask_t ask, const char *text)
{
    knox_repo_t *repo = need_repo(app);
    if (!repo)
        return;
    char summary[256] = "";
    int rc;
    switch (ask) {
    case ASK_COMMIT:
        rc = knox_repo_commit_staged(repo, text, summary, sizeof(summary));
        if (rc == 0)
            app_clear_marks(app);
        break;
    case ASK_NEW_BRANCH:
        if (!text[0]) {
            app_say(app, "No branch was created");
            return;
        }
        rc = knox_repo_create_branch(repo, text, NULL, summary, sizeof(summary));
        if (rc == 0)
            app_close_picker(app);
        break;
    case ASK_NEW_STASH:
        rc = knox_repo_stash_push(repo, text[0] ? text : NULL, true, summary,
                                  sizeof(summary));
        app_open_picker(app, PICKER_STASHES);
        break;
    case ASK_PUSH_NAME:
        if (strcmp(text, app->ask_name) == 0)
            push_now(app, true);
        else
            app_fail(app, "That is not %s; nothing was pushed", app->ask_name);
        return;
    default:
        return;
    }
    app_report(app, rc, summary);
    app_git_changed(app);
}

void git_answer(knox_app_t *app, knox_ask_t ask, bool yes)
{
    if (ask == ASK_PUSH || ask == ASK_PUSH_NAME) {
        if (yes)
            push_now(app, false);
        else
            app_say(app, "Nothing was pushed");
    } else if (ask == ASK_DROP_STASH) {
        if (yes)
            drop_stash(app);
        else
            app_say(app, "The stash was kept");
    }
}

const knox_action_t KNOX_GIT_ACTIONS[] = {
    { "stage",         act_stage },
    { "commit-prompt", act_commit },
    { "repo-fetch",    act_fetch },
    { "fetch-all",     act_fetch_all },
    { "repo-pull",     act_pull },
    { "repo-push",     act_push },
    { "repo-sync",     act_sync },
    { "branch-modal",  act_branches },
    { "branch-new",    act_new_branch },
    { "stash-modal",   act_stashes },
    { "stash-new",     act_new_stash },
    { "stash-apply",   act_apply_stash },
    { "stash-pop",     act_pop_stash },
    { "stash-drop",    act_drop_stash },
};
const size_t KNOX_GIT_ACTION_COUNT =
    sizeof(KNOX_GIT_ACTIONS) / sizeof(KNOX_GIT_ACTIONS[0]);
