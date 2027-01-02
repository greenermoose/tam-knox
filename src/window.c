/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tam-knox: graphical window built on tam-atom. Shares knox_app_t, all Git/
 * explorer/graph/viewer actions, and draw.c/draw_doc.c with the terminal face,
 * adding the standard header, clickable tabs, inline Yes/No bar, find/prompt
 * bar, Commands menu, Guide, and status bar.
 */
#include "window.h"

#include <atom/keys.h>
#include <tam_loop.h>
#include <tam_proc.h>
#include <tam_ui.h>
#include <tam_uni.h>

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define APP_ID "org.tamlinux.Knox"
#define WIDTH 1280
#define HEIGHT 820
#define COMMANDS_MAX 96
#define TAB_CELLS 24
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void after(struct knox_window *w);

/* ---- Grid painting backend ------------------------------------------ */

static struct atom_grid_style grid_style(tam_tui_style_t s)
{
    return (struct atom_grid_style){ s.fg, s.bg, s.attrs };
}

static void grid_fill(void *ctx, tam_tui_rect_t area, int role)
{
    atom_widget *grid = ctx;
    if (area.rows <= 0 || area.cols <= 0)
        return;
    atom_grid_fill(grid, area.row, area.col, area.rows, area.cols,
                   grid_style(knox_role_style_256(role)));
}

static int grid_put(void *ctx, tam_tui_rect_t area, int row, int col,
                    const char *text, size_t len, int role)
{
    atom_widget *grid = ctx;
    if (!text || row < 0 || row >= area.rows || col < 0 || col >= area.cols)
        return 0;
    if (len == TAM_TUI_NUL)
        len = strlen(text);
    struct atom_grid_style st = grid_style(knox_role_style_256(role));
    int x = 0;
    size_t i = 0;
    while (i < len && col + x < area.cols) {
        if (text[i] == '\t') {
            int spaces = 8 - (x % 8);
            for (int k = 0; k < spaces && col + x < area.cols; k++, x++)
                atom_grid_put(grid, area.row + row, area.col + col + x, 1, " ", 1, st);
            i++;
            continue;
        }
        uint32_t cp = 0;
        size_t n = tam_utf8_decode(text + i, len - i, &cp);
        if (n == 0) {
            atom_grid_put(grid, area.row + row, area.col + col + x, 1, "?", 1, st);
            x += 1;
            i += 1;
            continue;
        }
        if (cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp <= 0x9f)) {
            atom_grid_put(grid, area.row + row, area.col + col + x, 1, "?", 1, st);
            x += 1;
            i += n;
            continue;
        }
        size_t start = i;
        i += n;
        while (i < len) {
            uint32_t next_cp = 0;
            size_t m = tam_utf8_decode(text + i, len - i, &next_cp);
            if (m == 0 || next_cp == '\t' || tam_uni_width(next_cp) != 0)
                break;
            i += m;
        }
        int w = tam_uni_width(cp);
        if (w <= 0)
            w = 1;
        if (col + x + w > area.cols)
            break;
        atom_grid_put(grid, area.row + row, area.col + col + x, w,
                      text + start, i - start, st);
        x += w;
    }
    return x;
}

static void grid_list_draw(knox_app_t *app, void *ctx, tam_tui_rect_t area,
                           tam_tui_list_t *list, const knox_rows_t *rows,
                           bool focused)
{
    if (!ctx || !list || !rows || area.rows <= 0 || area.cols <= 0)
        return;
    size_t count = rows->count;
    size_t fixed = list->fixed < count ? list->fixed : count;
    if (fixed >= (size_t)area.rows)
        fixed = (size_t)area.rows - 1;
    size_t vrows = (size_t)area.rows - fixed;
    list->page = (int)vrows;
    tam_tui_list_set(list, count, list->current);
    if (list->top < fixed)
        list->top = fixed;
    if (list->current >= fixed) {
        if (list->current < list->top)
            list->top = list->current;
        if (list->current - list->top >= vrows)
            list->top = list->current - vrows + 1;
    }
    size_t max_top = count - fixed > vrows ? count - fixed - vrows : 0;
    if (list->top > fixed + max_top)
        list->top = fixed + max_top;

    for (size_t y = 0; y < (size_t)area.rows; y++) {
        size_t index = y < fixed ? y : list->top + y - fixed;
        if (index >= count)
            break;
        tam_tui_row_t row = {0};
        if (rows->row)
            rows->row(app, rows->data, index, &row);
        bool current = (index == list->current);
        int role = row.role;
        if (current && focused)
            role = TAM_TUI_ROLE_CURRENT;
        else if (row.marked)
            role = TAM_TUI_ROLE_MARKED;
        tam_tui_rect_t line = { area.row + (int)y, area.col, 1, area.cols };
        grid_fill(ctx, line, role);
        const char *first = current ? ">" : row.marked ? "*" : " ";
        grid_put(ctx, line, 0, 0, first, 1, role);
        if (current && row.marked)
            grid_put(ctx, line, 0, 1, "*", 1, role);
        int depth = row.depth < 0 ? 0 : row.depth > 64 ? 64 : row.depth;
        int x = 2 + depth * 2;
        if (row.branch != TAM_TUI_NOT_A_TREE) {
            const char *sign = row.branch == TAM_TUI_BRANCH_CLOSED ? "+"
                             : row.branch == TAM_TUI_BRANCH_OPEN ? "-" : " ";
            grid_put(ctx, line, 0, x, sign, 1, role);
        }
    }
}

static void paint(atom_widget *grid, int rows, int cols, void *data)
{
    struct knox_window *w = data;
    if (w->over || rows <= 0 || cols <= 0)
        return;
    w->app.screen_cols = cols;
    w->hit_count = 0;
    knox_paint_t p = {
        .fill = grid_fill,
        .put = grid_put,
        .list_draw = grid_list_draw,
        .ctx = grid,
        .hits = w->hits,
        .hit_count = 0,
        .hit_cap = KNOX_MAX_HITS,
    };
    tam_tui_rect_t body = { 0, 0, rows, cols };
    knox_ui_paint_body(&w->app, &p, body);
    w->hit_count = p.hit_count;
    w->hits_valid = true;

    size_t count = 0;
    tam_tui_list_t *list = app_list(&w->app, &count);
    if (list && list->page > 0) {
        size_t page = (size_t)list->page;
        size_t last = count > page ? count - page : 0;
        atom_grid_bar_set(grid, list->top, last);
    } else {
        atom_grid_bar_set(grid, 0, 0);
    }
}

/* ---- Tabs, header, question bar, status ----------------------------- */

static int tab_label(const struct knox_window *w, size_t idx, char *out,
                     size_t cap)
{
    char raw[96];
    if (idx < 10)
        snprintf(raw, sizeof(raw), "%zu:%s", (idx + 1) % 10, w->app.tabs[idx].title);
    else
        snprintf(raw, sizeof(raw), "%s", w->app.tabs[idx].title);
    size_t len = strlen(raw), at = 0;
    while (tam_uni_str_width(raw + at, len - at) > TAB_CELLS - 1)
        at += tam_uni_grapheme_next(raw + at, len - at);
    snprintf(out, cap, "%s%s", at > 0 ? "\xe2\x80\xa6" : "", raw + at);
    return tam_uni_str_width(out, strlen(out));
}

static void on_tab(atom_widget *button, void *data)
{
    struct knox_window *w = data;
    if (w->over)
        return;
    size_t idx = (size_t)(uintptr_t)atom_data_get(button);
    if (idx < w->app.tab_count) {
        app_close_picker(&w->app);
        w->app.active_tab = idx;
        w->app.focus = FOCUS_MAIN;
        app_follow_changes(&w->app);
    }
    atom_focus(w->grid);
    after(w);
}

static void add_count(struct knox_window *w, size_t count)
{
    char text[24];
    snprintf(text, sizeof(text), "+%zu", count);
    atom_widget *label = atom_label_add(w->tabs, text);
    if (label) {
        atom_style(label, "small");
        w->tab_row[w->tab_row_count++] = label;
    }
}

static void show_tabs(struct knox_window *w)
{
    knox_app_t *app = &w->app;
    int cols = 100;
    atom_grid_size_get(w->grid, NULL, &cols);
    if (cols <= 0)
        cols = 100;
    char label[128], all[sizeof(w->shown_tabs)] = "";
    size_t from = app->active_tab < app->tab_count ? app->active_tab : 0;
    size_t to = from;
    bool shown = app->tab_count > 0;
    if (shown) {
        int room = cols - 8 - tab_label(w, from, label, sizeof(label)) - 4;
        for (bool more = true; more && to - from + 1 < MAX_TABS;) {
            more = false;
            for (int side = 0; side < 2; side++) {
                if (side == 0 ? to + 1 >= app->tab_count : from == 0)
                    continue;
                size_t next = side == 0 ? to + 1 : from - 1;
                int cells = tab_label(w, next, label, sizeof(label)) + 4;
                if (cells > room)
                    continue;
                room -= cells;
                if (side == 0)
                    to++;
                else
                    from--;
                more = true;
            }
        }
        snprintf(all, sizeof(all), "%zu %zu %zu %zu", from, to,
                 app->active_tab, app->tab_count);
        for (size_t i = from; i <= to; i++) {
            size_t used = strlen(all);
            tab_label(w, i, label, sizeof(label));
            snprintf(all + used, sizeof(all) - used, "\n%s", label);
        }
    }
    if (strcmp(all, w->shown_tabs) == 0)
        return;
    memcpy(w->shown_tabs, all, sizeof(all));
    while (w->tab_row_count > 0)
        atom_del(w->tab_row[--w->tab_row_count]);
    atom_visible_set(w->tabs, shown);
    if (!shown)
        return;
    if (from > 0)
        add_count(w, from);
    for (size_t i = from; i <= to; i++) {
        tab_label(w, i, label, sizeof(label));
        atom_widget *button = atom_button_add(w->tabs, label);
        if (!button)
            continue;
        atom_style(button, i == app->active_tab ? "accent" : "flat");
        atom_data_set(button, (void *)(uintptr_t)i);
        atom_on(button, ATOM_CLICKED, on_tab, w);
        w->tab_row[w->tab_row_count++] = button;
    }
    if (to + 1 < app->tab_count)
        add_count(w, app->tab_count - 1 - to);
}

static void make_hints(struct knox_window *w)
{
    const char *view = app_view(&w->app);
    snprintf(w->last_view, sizeof(w->last_view), "%s", view);
    w->hints[0] = '\0';

    const tam_tui_action_t *list[COMMANDS_MAX];
    size_t n = tam_tui_actions_list(w->app.actions, view, list, COMMANDS_MAX);
    size_t added = 0;
    for (size_t i = 0; i < n && added < 5; i++) {
        if (!(list[i]->flags & TAM_TUI_HINT))
            continue;
        char key[32];
        if (!tam_tui_actions_key(w->app.actions, view, list[i]->id, key, sizeof(key)))
            continue;
        size_t used = strlen(w->hints);
        snprintf(w->hints + used, sizeof(w->hints) - used, "%s%s %s",
                 used > 0 ? "  " : "", key, list[i]->title);
        added++;
    }
}

static void show_words(struct knox_window *w)
{
    knox_app_t *app = &w->app;
    const knox_repo_t *repo = app_repo(app);
    const char *ws_path = app->ws.root_path ? app->ws.root_path : ".";
    const char *ws_base = strrchr(ws_path, '/');
    ws_base = (ws_base && ws_base[1]) ? ws_base + 1 : ws_path;

    char subject[512], title[256];
    if (repo) {
        snprintf(subject, sizeof(subject), "%.320s (%.120s)",
                 repo->root_path ? repo->root_path : repo->name,
                 repo->branch ? repo->branch : "?");
        snprintf(title, sizeof(title), "%.120s (%.80s) - tam-knox",
                 repo->name, repo->branch ? repo->branch : "?");
    } else {
        snprintf(subject, sizeof(subject), "%.480s", ws_path);
        snprintf(title, sizeof(title), "%.200s - tam-knox", ws_base);
    }
    atom_win_header_subject_set(w->header, subject);
    atom_win_title_set(w->win, title);

    show_tabs(w);

    bool ask_bool = (app->ask == ASK_PUSH || app->ask == ASK_DROP_STASH);
    if (atom_visible_get(w->question) != ask_bool)
        atom_visible_set(w->question, ask_bool);
    if (ask_bool) {
        atom_style(w->yes_btn, app->confirm_yes ? "accent" : "flat");
        atom_style(w->no_btn, !app->confirm_yes ? "accent" : "flat");
    }

    const char *view = app_view(app);
    if (strcmp(view, w->last_view) != 0)
        make_hints(w);

    char state[512];
    if (app->message[0]) {
        snprintf(state, sizeof(state), "%s", app->message);
    } else if (repo) {
        snprintf(state, sizeof(state), "%s (%s)  %s",
                 repo->name, repo->branch ? repo->branch : "?", view);
    } else {
        snprintf(state, sizeof(state), "%s", ws_base);
    }
    const char *left = tam_tui_press_waiting(&w->press) ? w->press.first : state;
    atom_status_set(w->status, left, w->hints);
    if (atom_find_bar_is_open(w->bar) && app->message[0])
        atom_find_bar_note_set(w->bar, app->message);
}

/* ---- Face hooks ----------------------------------------------------- */

static void win_draw(void *ctx)
{
    struct knox_window *w = ctx;
    if (w->over)
        return;
    atom_grid_refresh(w->grid);
    show_words(w);
}

static void ask_guide(void *ctx)
{
    struct knox_window *w = ctx;
    if (w->over || !w->app.actions)
        return;
    atom_guide_open(w->grid, &(tam_guide_t){
        .program = "tam-knox",
        .version = KNOX_VERSION,
        .context = "Your repositories",
        .intro = "Move to a repository and open it. Ctrl+E lists every command.",
        .actions = w->app.actions,
        .view = app_view(&w->app),
    });
}

static void win_guide(void *ctx)
{
    ask_guide(ctx);
}

static void win_commands(void *ctx)
{
    struct knox_window *w = ctx;
    w->menu_wanted = true;
}

static int win_prompt(void *ctx, knox_ask_t ask, const char *label,
                      const char *initial, const char *submit)
{
    (void)submit;
    struct knox_window *w = ctx;
    w->want_prompt = true;
    w->prompt_ask = ask;
    snprintf(w->prompt_label, sizeof(w->prompt_label), "%s",
             label ? label : "");
    snprintf(w->prompt_initial, sizeof(w->prompt_initial), "%s",
             initial ? initial : "");
    return 0;
}

static int win_confirm(void *ctx, const char *text, bool default_yes)
{
    struct knox_window *w = ctx;
    w->app.confirm_yes = default_yes;
    atom_label_text_set(w->question_text, text ? text : "");
    atom_style(w->yes_btn, default_yes ? "accent" : "flat");
    atom_style(w->no_btn, !default_yes ? "accent" : "flat");
    atom_visible_set(w->question, true);
    return 0;
}

static int win_copy(void *ctx, const char *text, size_t len)
{
    struct knox_window *w = ctx;
    if (w->test_copy) {
        w->test_copy(w->test_copy_ctx, text, len);
        return 0;
    }
    return atom_grid_copy(w->grid, text, len) ? 0 : -1;
}

static int win_edit_file(void *ctx, const char *editor, const char *line,
                         const char *path)
{
    (void)ctx;
    const char *base = strrchr(editor, '/');
    base = (base && base[1]) ? base + 1 : editor;
    if (strcmp(base, "tam-edit") == 0) {
        const char *argv[] = { editor, "--gui", line, path, NULL };
        return tam_spawn_detached(argv);
    }
    char *tui_launcher = tam_which("tam-launch-tui");
    if (tui_launcher) {
        free(tui_launcher);
        const char *argv[] = { "tam-launch-tui", editor, line, path, NULL };
        return tam_spawn_detached(argv);
    }
    const char *argv[] = { editor, line, path, NULL };
    return tam_spawn_detached(argv);
}

static void win_redraw(void *ctx)
{
    struct knox_window *w = ctx;
    atom_grid_refresh(w->grid);
}

static void show_prompt(struct knox_window *w)
{
    if (!w->want_prompt)
        return;
    w->want_prompt = false;
    atom_find_bar_open(w->bar, w->prompt_label, w->prompt_initial,
                       w->prompt_ask == ASK_FIND);
}

static void chosen(atom_widget *owner, const char *id, void *data)
{
    (void)owner;
    knox_window_action(data, id);
}

static void open_menu(struct knox_window *w)
{
    if (!w->app.actions)
        return;
    const char *view = app_view(&w->app);
    const tam_tui_action_t *list[COMMANDS_MAX];
    size_t n = tam_tui_actions_list(w->app.actions, view, list, COMMANDS_MAX);
    struct atom_command commands[COMMANDS_MAX];
    char keys[COMMANDS_MAX][32];
    size_t count = 0;

    for (size_t i = 0; i < n && count < COMMANDS_MAX; i++) {
        const char *id = list[i]->id;
        if (strcmp(id, "execute") == 0 || strcmp(id, "guidance") == 0 ||
            strcmp(id, "pause") == 0) {
            continue;
        }
        bool bound = tam_tui_actions_key(w->app.actions, view, id,
                                         keys[count], sizeof(keys[count]));
        commands[count] = (struct atom_command){
            .id = id,
            .label = list[i]->title,
            .keys = bound ? keys[count] : NULL,
        };
        count++;
    }
    const char *heading = knox_ui_menu_title(&w->app);
    (void)atom_commands_open_for(w->grid, heading ? heading : "tam-knox commands",
                                 commands, count, chosen, w);
}

static void after(struct knox_window *w)
{
    if (w->over)
        return;
    if (!w->app.running) {
        w->over = true;
        atom_quit(0);
        return;
    }
    show_prompt(w);
    if (w->menu_wanted) {
        w->menu_wanted = false;
        open_menu(w);
    }
    atom_grid_refresh(w->grid);
    show_words(w);
}

/* ---- Find bar, question bar, actions, input ------------------------- */

static void bar_changed(atom_widget *bar, const char *text, void *data)
{
    (void)bar;
    struct knox_window *w = data;
    if (w->over || w->app.ask != ASK_FIND || !knox_ui_narrows(&w->app))
        return;
    knox_ui_narrow(&w->app, text);
    atom_grid_refresh(w->grid);
    show_words(w);
}

static void bar_done(atom_widget *bar, const char *text, void *data)
{
    (void)bar;
    struct knox_window *w = data;
    if (w->over)
        return;
    if (text == NULL) {
        knox_ui_cancel_ask(&w->app);
        atom_focus(w->grid);
        after(w);
        return;
    }
    knox_ui_submit(&w->app, text);
    atom_find_bar_close(w->bar);
    atom_focus(w->grid);
    after(w);
}

static void bar_step(atom_widget *bar, bool back, void *data)
{
    struct knox_window *w = data;
    if (w->over || w->app.ask != ASK_FIND)
        return;
    knox_ui_find_step(&w->app, atom_find_bar_text_get(bar), !back);
    after(w);
}

static void on_yes(atom_widget *button, void *data)
{
    (void)button;
    struct knox_window *w = data;
    if (w->over)
        return;
    knox_ui_answer(&w->app, true);
    atom_focus(w->grid);
    after(w);
}

static void on_no(atom_widget *button, void *data)
{
    (void)button;
    struct knox_window *w = data;
    if (w->over)
        return;
    knox_ui_answer(&w->app, false);
    atom_focus(w->grid);
    after(w);
}

void knox_window_action(struct knox_window *w, const char *id)
{
    if (w->over || !id)
        return;
    if (strcmp(id, "reload-keys") == 0 && w->actions) {
        char err[256] = "";
        if (tam_tui_actions_reload(w->actions, err, sizeof(err)) < 0) {
            app_fail(&w->app, "%s", err[0] ? err : "Key reload failed");
        } else {
            app_say(&w->app, "Keys reloaded");
            make_hints(w);
            atom_guide_refresh(w->grid);
        }
        after(w);
        return;
    }
    knox_ui_action(&w->app, id);
    after(w);
}

static bool asked(const struct knox_window *w)
{
    return w->app.ask == ASK_PUSH || w->app.ask == ASK_DROP_STASH;
}

static bool handle_question_key(struct knox_window *w, const tam_key_event_t *key)
{
    if (key->type == TAM_KEY_CHAR && key->mods == TAM_MOD_CTRL &&
        key->codepoint == 'g') {
        ask_guide(w);
        return true;
    }
    if (key->type == TAM_KEY_ESC) {
        knox_ui_cancel_ask(&w->app);
        after(w);
        return true;
    }
    if (key->type == TAM_KEY_ENTER) {
        knox_ui_answer(&w->app, w->app.confirm_yes);
        after(w);
        return true;
    }
    if (key->type == TAM_KEY_TAB || key->type == TAM_KEY_LEFT ||
        key->type == TAM_KEY_RIGHT) {
        w->app.confirm_yes = !w->app.confirm_yes;
        show_words(w);
        return true;
    }
    if (key->type == TAM_KEY_CHAR && key->mods == 0) {
        if (key->codepoint == 'y' || key->codepoint == 'Y') {
            knox_ui_answer(&w->app, true);
            after(w);
            return true;
        }
        if (key->codepoint == 'n' || key->codepoint == 'N') {
            knox_ui_answer(&w->app, false);
            after(w);
            return true;
        }
    }
    return true;
}

bool knox_window_key(struct knox_window *w, const tam_key_event_t *key)
{
    if (w->over || !w->app.actions)
        return true;
    if (asked(w))
        return handle_question_key(w, key);
    const char *view = app_view(&w->app);
    bool second = tam_tui_press_waiting(&w->press);
    const char *id = tam_tui_actions_press(w->app.actions, view, &w->press, key);
    if (id == NULL && (second || tam_tui_press_waiting(&w->press))) {
        show_words(w);
        return true;
    }
    if (id == NULL)
        return false;
    knox_window_action(w, id);
    return true;
}

static bool on_key(atom_widget *grid, const tam_key_event_t *key, void *data)
{
    (void)grid;
    return knox_window_key(data, key);
}

static bool in_rect(tam_tui_rect_t r, int row, int col)
{
    return row >= r.row && row < r.row + r.rows &&
           col >= r.col && col < r.col + r.cols;
}

static const knox_hit_t *hit_at(const struct knox_window *w, int row, int col)
{
    if (!w->hits_valid)
        return NULL;
    for (size_t i = 0; i < w->hit_count; i++) {
        if (in_rect(w->hits[i].area, row, col))
            return &w->hits[i];
    }
    return NULL;
}

static void on_mouse(atom_widget *grid, const tam_key_event_t *mouse, void *data)
{
    (void)grid;
    struct knox_window *w = data;
    if (w->over || mouse->motion || mouse->release)
        return;
    if (atom_find_bar_is_open(w->bar)) {
        atom_find_bar_close(w->bar);
        knox_ui_cancel_ask(&w->app);
    }
    if (asked(w))
        knox_ui_cancel_ask(&w->app);
    atom_focus(w->grid);

    if (mouse->row <= 0 || mouse->col <= 0)
        return;
    int r = mouse->row - 1;
    int c = mouse->col - 1;
    const knox_hit_t *hit = hit_at(w, r, c);
    if (!hit) {
        after(w);
        return;
    }

    size_t row = SIZE_MAX;
    if (hit->list && in_rect(hit->body, r, c)) {
        size_t idx = hit->list->top + (size_t)(r - hit->body.row);
        if (idx < hit->count)
            row = idx;
    }

    if (mouse->button == TAM_MOUSE_RIGHT) {
        knox_ui_click_row(&w->app, hit->focus, hit->pane, row, false);
        w->menu_wanted = true;
        after(w);
        return;
    }
    if (mouse->button == TAM_MOUSE_LEFT) {
        knox_ui_click_row(&w->app, hit->focus, hit->pane, row, row != SIZE_MAX);
        after(w);
    }
}

static void on_wheel(atom_widget *grid, int row, int col, int lines, void *data)
{
    (void)grid;
    struct knox_window *w = data;
    if (w->over || row <= 0 || col <= 0)
        return;
    const knox_hit_t *hit = hit_at(w, row - 1, col - 1);
    if (!hit)
        return;
    knox_ui_scroll_list(&w->app, hit->focus, hit->pane, lines);
    after(w);
}

static void on_scroll(atom_widget *grid, size_t first, void *data)
{
    (void)grid;
    struct knox_window *w = data;
    if (w->over)
        return;
    size_t count = 0;
    tam_tui_list_t *list = app_list(&w->app, &count);
    if (list && count > 0)
        tam_tui_list_scroll(list, count, (long)first - (long)list->top);
    after(w);
}

static void on_close(atom_widget *win, void *data)
{
    (void)win;
    knox_window_action(data, "quit");
}

static void on_signal(int signo, void *data)
{
    (void)signo;
    knox_window_action(data, "quit");
}

static void on_keys_file(int fd, unsigned events, void *data)
{
    (void)events;
    struct knox_window *w = data;
    if (w->app.actions && tam_tui_keys_signaled(w->app.actions, fd))
        knox_window_action(w, "reload-keys");
}

/* ---- Lifecycle ------------------------------------------------------ */

bool knox_window_open(struct knox_window *w, atom_widget *win,
                      const char *workspace_dir, knox_options_t opts)
{
    memset(w, 0, sizeof(*w));
    w->win = win;
    w->keys_fd = -1;

    knox_keymap_init(&w->km);
    knox_keymap_load_default(&w->km);
    char key_err[256] = "";
    w->actions = knox_actions_new(&w->km, true, key_err, sizeof(key_err));
    if (!w->actions) {
        knox_keymap_free(&w->km);
        return false;
    }
    if (!key_err[0] && w->km.warning_count > 0)
        snprintf(key_err, sizeof(key_err), "%s", w->km.last_warning);

    knox_app_init(&w->app, NULL, NULL, w->actions, opts, workspace_dir);
    knox_app_set_face(&w->app, (knox_face_t){
        .draw = win_draw,
        .guide = win_guide,
        .commands = win_commands,
        .prompt = win_prompt,
        .confirm = win_confirm,
        .copy = win_copy,
        .edit_file = win_edit_file,
        .pause = NULL,
        .redraw = win_redraw,
    }, w);
    if (key_err[0])
        app_fail(&w->app, "%s", key_err);

    const struct atom_grid_model grid = {
        .paint = paint,
        .key = on_key,
        .mouse = on_mouse,
        .wheel = on_wheel,
        .scroll = on_scroll,
        .data = w,
    };
    const struct atom_find_bar_model bar = {
        .changed = bar_changed,
        .done = bar_done,
        .step = bar_step,
        .data = w,
    };

    atom_style(win, "flush");
    atom_widget *box = atom_box_add(win, ATOM_VERTICAL);
    atom_expand(box, 1, 1);
    atom_box_padding_set(box, 0);
    atom_box_spacing_set(box, 0);

    w->header = atom_win_header_add(box, "tam-knox", KNOX_VERSION);
    w->tabs = atom_box_add(box, ATOM_HORIZONTAL);
    w->grid = atom_grid_add(box, &grid);
    atom_guide_bind(box, ask_guide, w);
    w->question = atom_box_add(box, ATOM_HORIZONTAL);
    w->bar = atom_find_bar_add(box, &bar);
    w->status = atom_status_add(box);

    bool ok = w->header && w->tabs && w->grid && w->question &&
              w->bar && w->status &&
              atom_on(win, ATOM_CLOSE, on_close, w) == 0;
    if (!ok) {
        knox_window_close(w);
        return false;
    }

    atom_box_padding_set(w->tabs, 4);
    atom_box_spacing_set(w->tabs, 4);

    atom_box_padding_set(w->question, 4);
    atom_box_spacing_set(w->question, 6);
    w->question_text = atom_label_add(w->question, "");
    w->yes_btn = atom_button_add(w->question, "Yes");
    w->no_btn = atom_button_add(w->question, "No");
    if (!w->question_text || !w->yes_btn || !w->no_btn ||
        atom_on(w->yes_btn, ATOM_CLICKED, on_yes, w) != 0 ||
        atom_on(w->no_btn, ATOM_CLICKED, on_no, w) != 0) {
        knox_window_close(w);
        return false;
    }
    atom_expand(w->question_text, 1, 0);
    atom_visible_set(w->question, false);

    make_hints(w);
    atom_focus(w->grid);

    w->keys_fd = tam_tui_keys_watch(w->actions);
    if (w->keys_fd >= 0) {
        atom_loop_watch(atom_main_loop(), w->keys_fd, ATOM_FD_READ,
                        on_keys_file, w);
    }

    after(w);
    return true;
}

void knox_window_close(struct knox_window *w)
{
    struct atom_loop *loop = atom_main_loop();
    w->over = true;
    if (w->keys_fd >= 0) {
        atom_loop_unwatch(loop, w->keys_fd);
        close(w->keys_fd);
        w->keys_fd = -1;
    }
    if (w->win)
        atom_del(w->win);
    w->win = NULL;
    knox_app_free(&w->app);
    if (w->actions) {
        tam_tui_actions_free(w->actions);
        w->actions = NULL;
    }
    knox_keymap_free(&w->km);
}

int knox_window_run(const char *workspace_dir, knox_options_t opts,
                    char *why, size_t why_cap)
{
    static struct knox_window w;
    atom_widget *win = atom_init() == 0
                       ? atom_win_add("tam-knox", APP_ID, WIDTH, HEIGHT)
                       : NULL;
    if (win == NULL) {
        if (why && why_cap > 0)
            snprintf(why, why_cap, "%s", atom_error());
        atom_shutdown();
        return KNOX_WINDOW_NONE;
    }

    static const int signals[] = { SIGINT, SIGHUP, SIGTERM };
    sigset_t set, old;
    sigemptyset(&set);
    for (size_t i = 0; i < COUNT(signals); i++)
        sigaddset(&set, signals[i]);
    sigprocmask(SIG_BLOCK, &set, &old);
    for (size_t i = 0; i < COUNT(signals); i++)
        tam_loop_add_signal(atom_main_loop(), signals[i], on_signal, &w);

    (void)tam_ui_pass_on(TAM_UI_GUI);
    int status = 1;
    if (!knox_window_open(&w, win, workspace_dir, opts)) {
        fprintf(stderr, "tam-knox: cannot initialize window\n");
    } else {
        status = atom_run();
        if (status != 0 && !w.over)
            fprintf(stderr, "tam-knox: %s\n", atom_error());
    }
    knox_window_close(&w);
    for (size_t i = 0; i < COUNT(signals); i++)
        tam_loop_remove_signal(atom_main_loop(), signals[i]);
    atom_shutdown();
    sigprocmask(SIG_SETMASK, &old, NULL);
    return status;
}
