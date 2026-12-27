#include "draw.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---- Colors --------------------------------------------------------- */

void knox_ui_styles(tam_tui_t *tui)
{
    enum { B = TAM_TUI_BOLD, U = TAM_TUI_UNDERLINE, R = TAM_TUI_REVERSE };
    static const struct {
        int role;
        tam_tui_style_t many, eight, none;
    } STYLES[] = {
        { ROLE_CYAN,      { 6, -1, B },     { 6, -1, B },      { -1, -1, 0 } },
        { ROLE_MAGENTA,   { 5, -1, B },     { 5, -1, B },      { -1, -1, 0 } },
        { ROLE_GREEN,     { 2, -1, B },     { 2, -1, B },      { -1, -1, 0 } },
        { ROLE_YELLOW,    { 3, -1, B },     { 3, -1, B },      { -1, -1, 0 } },
        { ROLE_BLUE,      { 4, -1, B },     { 4, -1, B },      { -1, -1, 0 } },
        { ROLE_RED,       { 1, -1, B },     { 1, -1, B },      { -1, -1, 0 } },
        { ROLE_STRING,    { 2, -1, 0 },     { 2, -1, 0 },      { -1, -1, 0 } },
        { ROLE_ADDED,     { 157, 22, 0 },   { 2, -1, B },      { -1, -1, 0 } },
        { ROLE_DELETED,   { 217, 52, 0 },   { 1, -1, B },      { -1, -1, 0 } },
        { ROLE_HUNK,      { 81, 236, B },   { 6, -1, B },      { -1, -1, B } },
        { ROLE_H1,        { 6, -1, B | U }, { 6, -1, B | U },  { -1, -1, B | U } },
        { ROLE_BOLD,      { -1, -1, B },    { -1, -1, B },     { -1, -1, B } },
        { ROLE_LINK,      { 4, -1, U },     { 4, -1, U },      { -1, -1, U } },
        { ROLE_HEADER,    { 253, 235, B },  { -1, -1, B | U }, { -1, -1, U } },
        { ROLE_HEADER_ON, { 231, 24, B },   { 7, 4, B },       { -1, -1, B | R } },
    };
    for (size_t i = 0; i < sizeof(STYLES) / sizeof(STYLES[0]); i++) {
        (void)tam_tui_style(tui, TAM_TUI_COLORS_256, STYLES[i].role, STYLES[i].many);
        (void)tam_tui_style(tui, TAM_TUI_COLORS_8, STYLES[i].role, STYLES[i].eight);
        (void)tam_tui_style(tui, TAM_TUI_COLORS_NONE, STYLES[i].role, STYLES[i].none);
    }
}

static int status_role(char status)
{
    return status == 'A' ? ROLE_GREEN :
           status == 'D' || status == '!' ? ROLE_RED :
           status == 'U' ? ROLE_CYAN : ROLE_YELLOW;
}

/* ---- Pens, headers and rows ----------------------------------------- */

void pen_put(knox_pen_t *pen, const char *text, size_t len, int role)
{
    int room = pen->at.cols - pen->col;
    if (!text || room <= 0)
        return;
    if (len == TAM_TUI_NUL)
        len = strlen(text);
    if (pen->forced >= 0)
        role = pen->forced;
    int used = tam_tui_put(pen->app->tui, pen->at, pen->row, pen->col, text, len, role);
    if (tam_uni_str_width(text, len) <= room) {
        pen->col += used;
        return;
    }
    tam_tui_put(pen->app->tui, pen->at, pen->row, pen->at.cols - 1,
                pen->app->opts.ascii_text ? "~" : "\xe2\x80\xa6", TAM_TUI_NUL, role);
    pen->col = pen->at.cols;
}

void pen_printf(knox_pen_t *pen, int role, const char *fmt, ...)
{
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    pen_put(pen, text, TAM_TUI_NUL, role);
}

void pen_field(knox_pen_t *pen, int width, const char *text, int role)
{
    knox_pen_t field = *pen;
    if (field.at.cols > pen->col + width)
        field.at.cols = pen->col + width;
    pen_put(&field, text, TAM_TUI_NUL, role);
    pen->col += width;
}

tam_tui_rect_t draw_header(knox_app_t *app, tam_tui_rect_t area, bool focused,
                           const char *fmt, ...)
{
    if (area.rows <= 0 || area.cols <= 0)
        return area;
    int role = focused ? ROLE_HEADER_ON : ROLE_HEADER;
    char text[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    tam_tui_fill(app->tui, (tam_tui_rect_t){area.row, area.col, 1, area.cols}, role);
    knox_pen_t pen = { .app = app, .at = area, .col = 1, .forced = role };
    pen_put(&pen, text, TAM_TUI_NUL, role);
    return (tam_tui_rect_t){area.row + 1, area.col, area.rows - 1, area.cols};
}

typedef struct {
    knox_app_t        *app;
    const knox_rows_t *rows;
} model_t;

static size_t model_count(void *ctx)
{
    return ((const model_t *)ctx)->rows->count;
}

static void model_row(void *ctx, size_t index, tam_tui_row_t *out)
{
    const model_t *m = ctx;
    if (m->rows->row)
        m->rows->row(m->app, m->rows->data, index, out);
}

void draw_rows(knox_app_t *app, tam_tui_rect_t area, tam_tui_list_t *list,
               const knox_rows_t *rows, bool focused)
{
    if (area.rows <= 0 || area.cols <= 0)
        return;
    /* The library draws the signs and takes the clicks. */
    model_t m = { app, rows };
    const tam_tui_list_model_t model = {
        .count = model_count, .row = model_row, .ctx = &m
    };
    tam_tui_list_draw(app->tui, area, list, &model, focused);
    for (int y = 0; y < area.rows; y++) {
        size_t index = list->top + (size_t)y;
        if (index >= rows->count)
            break;
        tam_tui_row_t row = {0};
        model_row(&m, index, &row);
        knox_pen_t pen = {
            .app = app, .at = area, .row = y,
            .col = 2 + row.depth * 2 + (row.branch != TAM_TUI_NOT_A_TREE ? 2 : 0),
            .forced = focused && index == list->current ? TAM_TUI_ROLE_CURRENT :
                      row.marked ? TAM_TUI_ROLE_MARKED : -1
        };
        rows->draw(&pen, rows->data, index);
    }
}

static void draw_note(knox_app_t *app, tam_tui_rect_t area, const char *text)
{
    tam_tui_put(app->tui, area, 0, 2, text, TAM_TUI_NUL, TAM_TUI_ROLE_DIM);
}

/* ---- Sidebar -------------------------------------------------------- */

static void draw_repo(knox_pen_t *pen, const void *data, size_t index)
{
    const knox_repo_t *repo = &pen->app->ws.repos[index];
    pen_field(pen, *(const int *)data, repo->name, TAM_TUI_ROLE_TEXT);
    pen->col++;
    pen_put(pen, repo->branch ? repo->branch : "?", TAM_TUI_NUL, ROLE_CYAN);
    if (repo->dirty)
        pen_printf(pen, ROLE_YELLOW, "* (%zu)", repo->change_count);
    bool ascii = pen->app->opts.ascii;
    if (repo->ahead > 0 || repo->behind > 0)
        pen_printf(pen, ROLE_MAGENTA, " %s%d %s%d",
                   ascii ? "^" : "\xe2\x86\x91", repo->ahead,
                   ascii ? "v" : "\xe2\x86\x93", repo->behind);
}

static void change_row(knox_app_t *app, const void *data, size_t index,
                       tam_tui_row_t *out)
{
    const knox_repo_t *repo = data;
    out->marked = app_is_marked(app, repo->changes[index].path);
}

static void draw_change(knox_pen_t *pen, const void *data, size_t index)
{
    const knox_repo_t *repo = data;
    const knox_file_change_t *c = &repo->changes[index];
    char status = (char)(c->worktree_status != KNOX_CHANGE_NONE
                         ? c->worktree_status : c->index_status);
    pen_put(pen, c->staged ? "[+] " : "[ ] ", 4, TAM_TUI_ROLE_TEXT);
    pen_put(pen, &status, 1, status_role(status));
    pen_put(pen, " ", 1, TAM_TUI_ROLE_TEXT);
    pen_put(pen, c->path, TAM_TUI_NUL, TAM_TUI_ROLE_TEXT);
}

/* Rows for the repositories: a bit over half, more when that shows them all,
 * and always a header and two rows for the changes. */
static int repos_rows(int rows, size_t count)
{
    int most = rows - 3 < 4 ? rows / 2 : rows - 3;
    int want = rows * 55 / 100;
    if (want < 4)
        want = rows / 2;
    int fit = count + 1 <= (size_t)most ? (int)count + 1 : most;
    if (fit > want)
        want = fit;
    return want > most ? most : want;
}

static void draw_source_control(knox_app_t *app, tam_tui_rect_t area)
{
    int top = repos_rows(area.rows, app->ws.count);
    tam_tui_rect_t repos = {area.row, area.col, top, area.cols};
    tam_tui_rect_t changes = {area.row + top, area.col, area.rows - top, area.cols};

    int name_cols = 14;
    for (size_t i = 0; i < app->ws.count; i++) {
        int w = tam_uni_str_width(app->ws.repos[i].name, strlen(app->ws.repos[i].name));
        if (w > name_cols)
            name_cols = w;
    }
    if (name_cols > area.cols - 14)
        name_cols = area.cols - 14 < 8 ? 8 : area.cols - 14;
    bool focused = app->focus == FOCUS_REPOS;
    repos = draw_header(app, repos, focused, "REPOSITORIES (%zu)", app->ws.count);
    const knox_rows_t repo_rows = {
        .count = app->ws.count, .data = &name_cols, .draw = draw_repo
    };
    draw_rows(app, repos, &app->repos_list, &repo_rows, focused);
    if (app->ws.count == 0)
        draw_note(app, repos, "(no Git repositories here)");

    const knox_repo_t *repo = app_repo(app);
    const knox_rows_t change_rows = {
        .count = repo ? repo->change_count : 0, .data = repo,
        .row = change_row, .draw = draw_change
    };
    focused = app->focus == FOCUS_CHANGES;
    if (app->mark_count > 0)
        changes = draw_header(app, changes, focused, "CHANGES: %s (%zu, %zu marked)",
                              repo ? repo->name : "-", change_rows.count,
                              app->mark_count);
    else
        changes = draw_header(app, changes, focused, "CHANGES: %s (%zu)",
                              repo ? repo->name : "-", change_rows.count);
    draw_rows(app, changes, &app->changes_list, &change_rows, focused);
    if (repo && change_rows.count == 0)
        draw_note(app, changes, "(working tree clean)");
}

static void node_row(knox_app_t *app, const void *data, size_t index,
                     tam_tui_row_t *out)
{
    (void)data;
    const knox_tree_node_t *n = app->explorer.flat[index];
    out->depth = n->depth > 16 ? 16 : n->depth;
    out->branch = !n->is_dir ? TAM_TUI_LEAF :
                  n->expanded ? TAM_TUI_BRANCH_OPEN : TAM_TUI_BRANCH_CLOSED;
}

static void draw_node(knox_pen_t *pen, const void *data, size_t index)
{
    (void)data;
    const knox_tree_node_t *n = pen->app->explorer.flat[index];
    pen_printf(pen, n->is_dir ? ROLE_CYAN : TAM_TUI_ROLE_TEXT, "%s%s", n->name,
               n->is_dir ? "/" : "");
    if (!n->is_dir && n->git_status != KNOX_CHANGE_NONE)
        pen_printf(pen, status_role((char)n->git_status), " [%c]", (char)n->git_status);
    else if (n->is_dir && n->has_dirty_desc)
        pen_put(pen, " *", 2, ROLE_YELLOW);
}

static void draw_explorer(knox_app_t *app, tam_tui_rect_t area)
{
    bool focused = app->focus == FOCUS_EXPLORER;
    size_t count = app->explorer.flat_count;
    if (app->explorer.filter[0])
        area = draw_header(app, area, focused, "EXPLORER: find \"%s\" (%zu)",
                           app->explorer.filter, count > 0 ? count - 1 : 0);
    else
        area = draw_header(app, area, focused, "EXPLORER (%zu)", count);
    const knox_rows_t rows = { .count = count, .row = node_row, .draw = draw_node };
    draw_rows(app, area, &app->explorer_list, &rows, focused);
}

/* ---- Graph and commit ----------------------------------------------- */

void format_commit_date(int64_t ts, char *out, size_t cap)
{
    time_t t = (time_t)ts;
    struct tm tm_val;
    if (ts <= 0 || !localtime_r(&t, &tm_val)) {
        snprintf(out, cap, "-");
        return;
    }
    strftime(out, cap, "%d %b %Y %H:%M", &tm_val);
}

#define LANES_MAX 24
#define DATE_COLS 17
#define AUTHOR_COLS 14
#define HASH_COLS 8
#define WIDE_COLS 72 /* from here on the graph has date, author and hash */

static int lane_role(const knox_graph_cell_t *cell)
{
    static const int ROLES[] = {
        ROLE_CYAN, ROLE_MAGENTA, ROLE_GREEN, ROLE_YELLOW, ROLE_BLUE, ROLE_RED
    };
    return cell->is_uncommitted ? TAM_TUI_ROLE_DIM : ROLES[cell->colour % 6];
}

static void draw_commit_row(knox_pen_t *pen, const void *data, size_t index)
{
    const knox_repo_t *repo = data;
    const knox_graph_t *g = &pen->app->graph;
    const knox_commit_t *c = &g->commits[index];

    knox_pen_t right = *pen;
    if (pen->at.cols >= WIDE_COLS) {
        char date[32];
        format_commit_date(c->timestamp, date, sizeof(date));
        pen->at.cols -= DATE_COLS + AUTHOR_COLS + HASH_COLS + 3;
        right.col = pen->at.cols + 1;
        pen_field(&right, DATE_COLS, date, TAM_TUI_ROLE_DIM);
        right.col++;
        pen_field(&right, AUTHOR_COLS, c->author ? c->author : "", ROLE_STRING);
        right.col++;
        pen_put(&right, c->hash, strlen(c->hash) < HASH_COLS ? strlen(c->hash)
                                                             : HASH_COLS, ROLE_YELLOW);
    }

    if (index < g->row_count)
        for (int i = 0; i < g->rows[index].width && i < LANES_MAX; i++) {
            const knox_graph_cell_t *cell = &g->rows[index].cells[i];
            pen_put(pen, cell->ch, TAM_TUI_NUL, lane_role(cell));
        }
    pen_put(pen, " ", 1, TAM_TUI_ROLE_TEXT);
    for (size_t i = 0; i < c->head_count; i++) {
        bool here = repo->branch && strcmp(c->heads[i], repo->branch) == 0;
        pen_printf(pen, ROLE_CYAN, "[%s%s] ", here ? "* " : "", c->heads[i]);
    }
    for (size_t i = 0; i < c->remote_count; i++)
        pen_printf(pen, ROLE_MAGENTA, "[%s] ", c->remotes[i]);
    for (size_t i = 0; i < c->tag_count; i++)
        pen_printf(pen, ROLE_YELLOW, "[tag: %s] ", c->tags[i]);
    pen_put(pen, c->subject, TAM_TUI_NUL, c->is_uncommitted ? ROLE_YELLOW :
            c->is_head ? ROLE_BOLD : TAM_TUI_ROLE_TEXT);
}

static void draw_graph(knox_app_t *app, knox_pane_t *pane, tam_tui_rect_t area,
                       bool focused)
{
    if (app->ws.count == 0) {
        draw_note(app, area, "No Git repositories here.");
        return;
    }
    size_t count = app_pane_rows(app, pane);
    const knox_repo_t *repo = &app->ws.repos[pane->repo_idx];
    area = draw_header(app, area, focused, "Git Graph | %s (%s) | %s | %zu commits",
                       repo->name, repo->branch ? repo->branch : "?",
                       pane->graph_all_branches ? "all branches" : "this branch",
                       count);
    if (area.rows > 1) {
        knox_pen_t pen = { .app = app, .at = area, .col = 2, .forced = -1 };
        int desc = area.cols >= WIDE_COLS
                   ? area.cols - DATE_COLS - AUTHOR_COLS - HASH_COLS - 4 : area.cols;
        pen_field(&pen, desc, "Graph and description", TAM_TUI_ROLE_DIM);
        if (area.cols >= WIDE_COLS) {
            pen.col = desc + 2;
            pen_printf(&pen, TAM_TUI_ROLE_DIM, "%-*s %-*s %s", DATE_COLS, "Date",
                       AUTHOR_COLS, "Author", "Commit");
        }
        area.row++;
        area.rows--;
    }
    const knox_rows_t rows = { .count = count, .data = repo, .draw = draw_commit_row };
    draw_rows(app, area, &pane->list, &rows, focused);
}

static void draw_file(knox_pen_t *pen, const void *data, size_t index)
{
    const knox_file_change_t *c = &((const knox_commit_details_t *)data)->files[index];
    char status = (char)(c->index_status != KNOX_CHANGE_NONE
                         ? c->index_status : c->worktree_status);
    pen_printf(pen, status_role(status), "[%c] ", status);
    if (c->old_path)
        pen_printf(pen, TAM_TUI_ROLE_TEXT, "%s -> ", c->old_path);
    pen_put(pen, c->path, TAM_TUI_NUL, TAM_TUI_ROLE_TEXT);
    if (c->additions >= 0 || c->deletions >= 0) {
        pen_printf(pen, ROLE_GREEN, " +%d", c->additions > 0 ? c->additions : 0);
        pen_printf(pen, ROLE_RED, " -%d", c->deletions > 0 ? c->deletions : 0);
    }
}

static void draw_commit(knox_app_t *app, knox_pane_t *pane, tam_tui_rect_t area,
                        bool focused)
{
    size_t count = app_pane_rows(app, pane);
    const knox_commit_details_t *d = &app->details;
    area = draw_header(app, area, focused, "Commit Details: %.8s (%s) | %zu files",
                       d->hash, app->ws.repos[pane->repo_idx].name, count);
    if (area.rows > 2) {
        char date[32];
        format_commit_date(d->author_date, date, sizeof(date));
        knox_pen_t pen = { .app = app, .at = area, .col = 2, .forced = -1 };
        pen_printf(&pen, TAM_TUI_ROLE_DIM, "%s <%s>, %s", d->author ? d->author : "",
                   d->author_email ? d->author_email : "", date);
        pen.row = 1;
        pen.col = 2;
        if (d->body)
            pen_put(&pen, d->body, strcspn(d->body, "\n"), ROLE_BOLD);
        area.row += 2;
        area.rows -= 2;
    }
    const knox_rows_t rows = { .count = count, .data = d, .draw = draw_file };
    draw_rows(app, area, &pane->list, &rows, focused);
}

/* ---- Branches and stashes ------------------------------------------- */

static void draw_branch(knox_pen_t *pen, const void *data, size_t index)
{
    (void)data;
    const knox_branch_info_t *b = app_branch(pen->app, index);
    if (!b)
        return;
    pen_put(pen, b->is_current ? "* " : "  ", 2, ROLE_GREEN);
    pen_field(pen, 28, b->name ? b->name : "", ROLE_CYAN);
    pen->col++;
    pen_field(pen, 7, b->is_remote ? "remote" : "local", TAM_TUI_ROLE_DIM);
    pen_printf(pen, ROLE_YELLOW, "%-9.8s", b->hash);
    pen_put(pen, b->subject, TAM_TUI_NUL, TAM_TUI_ROLE_TEXT);
}

static void draw_stash(knox_pen_t *pen, const void *data, size_t index)
{
    (void)data;
    const knox_stash_entry_t *s = &pen->app->stashes[index];
    char date[32];
    format_commit_date(s->timestamp, date, sizeof(date));
    pen_field(pen, 10, s->ref ? s->ref : "stash", ROLE_YELLOW);
    pen->col++;
    pen_field(pen, 12, s->branch && s->branch[0] ? s->branch : "-", ROLE_CYAN);
    pen->col++;
    pen_field(pen, DATE_COLS + 1, date, TAM_TUI_ROLE_DIM);
    pen_put(pen, s->message, TAM_TUI_NUL, TAM_TUI_ROLE_TEXT);
}

static void draw_picker(knox_app_t *app, tam_tui_rect_t area)
{
    const knox_repo_t *repo = app_repo(app);
    const char *name = repo ? repo->name : "-";
    bool focused = app->focus == FOCUS_PICKER;
    knox_rows_t rows = { .count = app_picker_count(app) };
    if (app->picker == PICKER_STASHES) {
        rows.draw = draw_stash;
        area = draw_header(app, area, focused, "Stashes: %s (%zu)", name, rows.count);
    } else {
        rows.draw = draw_branch;
        if (app->branch_filter[0])
            area = draw_header(app, area, focused, "Branches: %s, find \"%s\" (%zu)",
                               name, app->branch_filter, rows.count);
        else
            area = draw_header(app, area, focused, "Branches: %s (%zu)", name, rows.count);
    }
    draw_rows(app, area, &app->picker_list, &rows, focused);
    if (rows.count == 0)
        draw_note(app, area, app->picker == PICKER_STASHES ? "(no stashes)"
                                                           : "(no branch matches)");
}

/* ---- The whole screen ----------------------------------------------- */

static void draw_pane(knox_app_t *app, knox_pane_t *pane, tam_tui_rect_t area)
{
    bool focused = app->focus == FOCUS_MAIN && app_pane(app) == pane;
    if (pane->repo_idx >= app->ws.count)
        pane->repo_idx = app->active_repo;
    if (pane->content == KNOX_PANE_VIEWER)
        draw_doc(app, pane, area, focused);
    else if (pane->content == KNOX_PANE_COMMIT_DETAIL && app->ws.count > 0)
        draw_commit(app, pane, area, focused);
    else
        draw_graph(app, pane, area, focused);
}

#define PANE_MIN_COLS 20
#define PANE_MIN_ROWS 4

/* Two panes and the line between them; only the active one when there is no
 * room for both. */
static void draw_split(knox_app_t *app, knox_split_node_t *node, tam_tui_rect_t area)
{
    if (node->type == KNOX_NODE_LEAF) {
        if (node->pane)
            draw_pane(app, node->pane, area);
        return;
    }
    bool stacked = node->type == KNOX_NODE_SPLIT_H;
    int room = (stacked ? area.rows : area.cols) - 1;
    int least = stacked ? PANE_MIN_ROWS : PANE_MIN_COLS;
    if (room < 2 * least) {
        bool second = knox_split_find_pane(node->child2, app_pane(app)) != NULL;
        draw_split(app, second ? node->child2 : node->child1, area);
        return;
    }
    int first = room * node->percent / 100;
    first = first < least ? least : first > room - least ? room - least : first;

    tam_tui_rect_t a = area, b = area;
    if (stacked) {
        a.rows = first;
        b.row += first + 1;
        b.rows = room - first;
        for (int x = 0; x < area.cols; x++)
            tam_tui_put(app->tui, area, first, x, app->opts.ascii ? "-" : "\xe2\x94\x80",
                        TAM_TUI_NUL, TAM_TUI_ROLE_BORDER);
    } else {
        a.cols = first;
        b.col += first + 1;
        b.cols = room - first;
        for (int y = 0; y < area.rows; y++)
            tam_tui_put(app->tui, area, y, first, app->opts.ascii ? "|" : "\xe2\x94\x82",
                        TAM_TUI_NUL, TAM_TUI_ROLE_BORDER);
    }
    draw_split(app, node->child1, a);
    draw_split(app, node->child2, b);
}

static void draw_title(knox_app_t *app, int tabs_col)
{
    const char *base = strrchr(app->ws.root_path ? app->ws.root_path : "", '/');
    base = base && base[1] ? base + 1 : app->ws.root_path;
    tam_tui_rect_t rest = tam_tui_title(app->tui, "tam-knox", NULL);
    knox_pen_t pen = { .app = app, .at = rest, .forced = -1 };
    if (tabs_col > rest.col + 1)
        pen.at.cols = tabs_col - 1 - rest.col;
    else
        pen.at.cols = rest.cols / 4;
    pen_put(&pen, base, TAM_TUI_NUL, TAM_TUI_ROLE_TEXT);

    char text[MAX_TABS][80];
    const char *names[MAX_TABS];
    for (size_t i = 0; i < app->tab_count; i++) {
        /* The number is that of the tab's key; 0 is the tenth. */
        if (i < 10)
            snprintf(text[i], sizeof(text[i]), "%zu:%s", (i + 1) % 10, app->tabs[i].title);
        else
            snprintf(text[i], sizeof(text[i]), "%s", app->tabs[i].title);
        names[i] = text[i];
    }
    int col = rest.col + pen.col + 2;
    if (col < tabs_col)
        col = tabs_col;
    rest.cols -= col - rest.col;
    rest.col = col;
    tam_tui_tabs(app->tui, rest, names, app->tab_count, app->active_tab);
}

static void name_menu(knox_app_t *app)
{
    const knox_repo_t *repo = app_repo(app);
    const knox_pane_t *pane = app_pane(app);
    const knox_file_change_t *change = app_change(app);
    size_t row = app->picker_list.current;
    const char *title = NULL;
    switch (app->focus) {
    case FOCUS_REPOS:
        title = repo ? repo->name : NULL;
        break;
    case FOCUS_CHANGES:
        title = change ? change->path : NULL;
        break;
    case FOCUS_EXPLORER:
        if (app->explorer_list.current < app->explorer.flat_count)
            title = app->explorer.flat[app->explorer_list.current]->name;
        break;
    case FOCUS_PICKER:
        if (app->picker == PICKER_STASHES && row < app->stash_count)
            title = app->stashes[row].ref;
        else if (app->picker == PICKER_BRANCHES && app_branch(app, row))
            title = app_branch(app, row)->name;
        break;
    default:
        if (pane && pane->content == KNOX_PANE_VIEWER)
            title = pane->doc.title;
        else if (pane && pane->content == KNOX_PANE_COMMIT_DETAIL &&
                 pane->list.current < app->details.file_count)
            title = app->details.files[pane->list.current].path;
        else if (pane && pane->content == KNOX_PANE_GRAPH &&
                 pane->list.current < app->graph.commit_count)
            title = app->graph.commits[pane->list.current].subject;
        break;
    }
    tam_tui_menu_title(app->tui, title);
}

void knox_ui_use(knox_app_t *app)
{
    tam_tui_use(app->tui, app->actions, app_view(app));
    name_menu(app);
}

int knox_ui_draw(knox_app_t *app)
{
    tam_tui_t *t = app->tui;
    knox_ui_use(app);
    tam_tui_frame_begin(t);

    bool in_sidebar = app->focus != FOCUS_MAIN && app->focus != FOCUS_PICKER;
    tam_tui_rect_t body = tam_tui_body(t), side = {0}, rest = body;
    if (app->sidebar_visible) {
        /* In a narrow window the part with the keys stays. */
        const tam_tui_pane_t panes[] = {
            { .min = 36, .weight = 0, .keep = in_sidebar ? 2 : 1 },
            { .min = 40, .weight = 1, .keep = in_sidebar ? 1 : 2 },
        };
        tam_tui_rect_t out[2];
        (void)tam_tui_split(t, body, TAM_TUI_SIDE_BY_SIDE, panes, 2, out);
        side = out[0];
        rest = out[1];
    }
    draw_title(app, side.cols > 0 && rest.cols > 0 ? rest.col : 0);
    if (side.cols > 0) {
        if (app->exploring)
            draw_explorer(app, side);
        else
            draw_source_control(app, side);
    }
    knox_tab_t *tab = app_tab(app);
    if (rest.cols > 0) {
        if (app->picker)
            draw_picker(app, rest);
        else if (tab && tab->root)
            draw_split(app, tab->root, rest);
    }

    char where[256] = "";
    const knox_repo_t *repo = app_repo(app);
    if (repo)
        snprintf(where, sizeof(where), "%s (%s)", repo->name,
                 repo->branch ? repo->branch : "?");
    const tam_tui_status_t status = {
        .left = app->message[0] ? app->message : where,
        .left_role = app->message[0] && app->error ? TAM_TUI_ROLE_ERROR : 0,
        .hints = tam_tui_hints(t),
        .version = KNOX_VERSION,
    };
    tam_tui_status(t, &status);
    return tam_tui_frame_end(t);
}
