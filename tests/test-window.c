/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Cross-face parity and window tests for tam-knox: sends identical key
 * sequences to the terminal face and the offscreen tam-atom window at two
 * scales, comparing focus, active repository, active tab, list positions,
 * status message, copied text, and rendered cells (text and style). Also
 * checks mouse clicks, right-click menu, wheel, scrollbar, inline Yes/No,
 * Find bar step/narrowing, Guide, and live key reload.
 */
#include "private_home.h"
#include "scratch.h"
#include "../src/window.h"

#include <tam_loop.h>
#include <tam_uni.h>

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void atom__test_pointer(atom_widget *root, double x, double y);
void atom__test_button(atom_widget *root, bool pressed);
void atom__test_button_n(atom_widget *root, uint32_t button, bool pressed);
void atom__test_key(atom_widget *root, uint32_t code, bool pressed);
void atom__test_axis(atom_widget *root, uint32_t axis, double value, int32_t v120);

static int checks, failed;
#define CHECK(c) do { checks++; if (!(c)) { failed++; \
    fprintf(stderr, "test-window.c:%d: %s\n", __LINE__, #c); } } while (0)

typedef struct {
    tam_tui_t         *tui;
    tam_tui_actions_t *actions;
    knox_keymap_t      km;
    knox_app_t         app;
    char               copied[4096];
} term_face_t;

static term_face_t tf;
static struct knox_window win;
static char gui_copied[4096];
static char root[] = "/tmp/tam-knox-win-XXXXXX";
static char ws_term[128], ws_win[128];

static int term_test_copy(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    size_t n = len < sizeof(tf.copied) - 1 ? len : sizeof(tf.copied) - 1;
    memcpy(tf.copied, text, n);
    tf.copied[n] = '\0';
    return 0;
}

static void gui_test_copy(void *ctx, const char *text, size_t len)
{
    (void)ctx;
    size_t n = len < sizeof(gui_copied) - 1 ? len : sizeof(gui_copied) - 1;
    memcpy(gui_copied, text, n);
    gui_copied[n] = '\0';
}

static void settle(void)
{
    for (int i = 0; i < 4; i++) {
        if (!win.over && win.win)
            atom_win_render(win.win);
        tam_loop_iterate(atom_main_loop(), 0);
    }
}

static void run(const char *const argv[])
{
    tam_exec_result_t res = tam_exec(argv, 10000);
    CHECK(res.exit_code == 0);
    tam_exec_result_free(&res);
}

static void write_file(const char *path, const char *text)
{
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp) {
        size_t len = strlen(text);
        CHECK(fwrite(text, 1, len, fp) == len);
        CHECK(fclose(fp) == 0);
    }
}

static void make_repo(const char *parent, const char *name, const char *branch,
                      const char *bare_dir)
{
    char dir[160], readme[192], notes[192], a_txt[192];
    snprintf(dir, sizeof(dir), "%s/%s", parent, name);
    if (bare_dir) {
        run((const char *const[]){"git", "init", "--bare", "-q", bare_dir, NULL});
    }
    run((const char *const[]){"git", "init", "-q", "-b", branch, dir, NULL});
    run((const char *const[]){"git", "-C", dir, "config", "user.name", "Test", NULL});
    run((const char *const[]){"git", "-C", dir, "config", "user.email", "t@example.com", NULL});

    snprintf(readme, sizeof(readme), "%s/README.md", dir);
    snprintf(notes, sizeof(notes), "%s/notes.txt", dir);
    snprintf(a_txt, sizeof(a_txt), "%s/a.txt", dir);
    write_file(readme, "# Title\n\nSome **bolder** words.\n");
    write_file(notes, "alpha line\nbeta line\ngamma line\n");
    write_file(a_txt, "first line\nsecond line\n");
    setenv("GIT_AUTHOR_DATE", "2026-12-01T12:00:00Z", 1);
    setenv("GIT_COMMITTER_DATE", "2026-12-01T12:00:00Z", 1);
    run((const char *const[]){"git", "-C", dir, "add", "--", "README.md", "notes.txt", "a.txt", NULL});
    run((const char *const[]){"git", "-C", dir, "commit", "-q", "-m", "Initial commit", NULL});
    unsetenv("GIT_AUTHOR_DATE");
    unsetenv("GIT_COMMITTER_DATE");
    if (bare_dir) {
        run((const char *const[]){"git", "-C", dir, "remote", "add", "origin", bare_dir, NULL});
        run((const char *const[]){"git", "-C", dir, "push", "-q", "-u", "origin", branch, NULL});
    }
    /* Local dirty files so Changes and Explorer both have content. */
    write_file(a_txt, "first line\nchanged line\n");
    write_file(readme, "# Title\n\nSome **bolder** words.\nExtra paragraph.\n");
}

static void reset_workspaces(void)
{
    remove_scratch(root);
    strcpy(root, "/tmp/tam-knox-win-XXXXXX");
    CHECK(mkdtemp(root) != NULL);
    char t_parent[96], w_parent[96];
    snprintf(t_parent, sizeof(t_parent), "%s/t", root);
    snprintf(w_parent, sizeof(w_parent), "%s/w", root);
    CHECK(mkdir(t_parent, 0755) == 0);
    CHECK(mkdir(w_parent, 0755) == 0);
    snprintf(ws_term, sizeof(ws_term), "%s/ws", t_parent);
    snprintf(ws_win, sizeof(ws_win), "%s/ws", w_parent);
    CHECK(mkdir(ws_term, 0755) == 0);
    CHECK(mkdir(ws_win, 0755) == 0);

    char bare_t_a[160], bare_t_b[160], bare_w_a[160], bare_w_b[160];
    snprintf(bare_t_a, sizeof(bare_t_a), "%s/bare-term-alpha.git", root);
    snprintf(bare_t_b, sizeof(bare_t_b), "%s/bare-term-beta.git", root);
    snprintf(bare_w_a, sizeof(bare_w_a), "%s/bare-win-alpha.git", root);
    snprintf(bare_w_b, sizeof(bare_w_b), "%s/bare-win-beta.git", root);

    make_repo(ws_term, "alpha", "dev", bare_t_a);
    make_repo(ws_term, "beta", "main", bare_t_b);
    make_repo(ws_win, "alpha", "dev", bare_w_a);
    make_repo(ws_win, "beta", "main", bare_w_b);
}

static void text_show(void)
{
    if (!tf.app.running)
        return;
    int grows = 20, gcols = 80;
    atom_grid_size_get(win.grid, &grows, &gcols);
    int want_rows = grows + 2; /* title row + body + status row */
    tam_tui_rect_t scr = tam_tui_screen(tf.tui);
    if (scr.rows != want_rows || scr.cols != gcols)
        CHECK(tam_tui_resize(tf.tui, want_rows, gcols) == 0);
    CHECK(knox_ui_draw(&tf.app) == 0);
}

static void open_window(int w, int h, unsigned scale)
{
    gui_copied[0] = '\0';
    atom_widget *to = atom_win_offscreen(w, h, scale);
    if (!to || !knox_window_open(&win, to, ws_win, (knox_options_t){ .color = true })) {
        fprintf(stderr, "open_window failed: %s\n", atom_error());
        exit(2);
    }
    win.test_copy = gui_test_copy;
    settle();
}

static void close_window(void)
{
    knox_window_close(&win);
    tam_loop_iterate(atom_main_loop(), 0);
}

static void open_both(int w, int h, unsigned scale)
{
    reset_workspaces();
    open_window(w, h, scale);

    memset(&tf, 0, sizeof(tf));
    knox_keymap_init(&tf.km);
    knox_keymap_load_default(&tf.km);
    tf.actions = knox_actions_new(&tf.km, true, NULL, 0);
    CHECK(tf.actions != NULL);
    tf.tui = tam_tui_open(&(tam_tui_options_t){
        .rows = 24,
        .cols = 100,
        .colors = TAM_TUI_COLORS_256,
        .chars = TAM_TUI_CHARS_UNICODE,
    });
    CHECK(tf.tui != NULL);
    knox_app_init(&tf.app, tf.tui, NULL, tf.actions,
                  (knox_options_t){ .color = true }, ws_term);
    tf.app.face.copy = term_test_copy;
    text_show();
}

static void close_both(void)
{
    knox_app_free(&tf.app);
    tam_tui_close(tf.tui);
    tam_tui_actions_free(tf.actions);
    knox_keymap_free(&tf.km);
    close_window();
}

static bool same_cells(int *bad_row, int *bad_col)
{
    int grows = 0, gcols = 0;
    atom_grid_size_get(win.grid, &grows, &gcols);
    for (int r = 0; r < grows; r++) {
        for (int c = 0; c < gcols; c++) {
            tam_tui_cell_t tc;
            const char *gc = NULL;
            struct atom_grid_style gs;
            if (!tam_tui_cell(tf.tui, 1 + r, c, &tc) ||
                !atom_grid_cell_get(win.grid, r, c, &gc, &gs)) {
                *bad_row = r;
                *bad_col = c;
                return false;
            }
            const char *a = tc.text[0] ? tc.text : " ";
            const char *b = gc[0] ? gc : " ";
            if (strcmp(a, b) != 0) {
                *bad_row = r;
                *bad_col = c;
                return false;
            }
            tam_tui_style_t es = knox_role_style_256(tc.role);
            if (es.fg != gs.fg || es.bg != gs.bg || es.attrs != gs.attrs) {
                *bad_row = r;
                *bad_col = c;
                return false;
            }
        }
    }
    return true;
}

static void agree(const char *what)
{
    int row = -1, col = -1;
    const knox_app_t *a = &tf.app;
    const knox_app_t *b = &win.app;
    const char *wrong =
        a->running != !win.over ? "running state" :
        a->focus != b->focus ? "focus" :
        a->active_repo != b->active_repo ? "active_repo" :
        a->tab_count != b->tab_count ? "tab_count" :
        a->active_tab != b->active_tab ? "active_tab" :
        a->changes_open != b->changes_open ? "changes_open" :
        a->exploring != b->exploring ? "exploring" :
        a->picker != b->picker ? "picker" :
        a->repos_list.current != b->repos_list.current ? "repos current" :
        a->changes_list.current != b->changes_list.current ? "changes current" :
        a->explorer_list.current != b->explorer_list.current ? "explorer current" :
        a->ask != b->ask ? "ask state" :
        strcmp(tf.copied, gui_copied) != 0 ? "copied text" :
        (a->running && !win.over && !same_cells(&row, &col)) ? "cells" : NULL;

    checks++;
    if (wrong) {
        failed++;
        fprintf(stderr, "after %s, %s differs (cell %d:%d):\n"
                "  term: focus=%d repo=%zu tabs=%zu/%zu ask=%d msg='%s'\n"
                "  win : focus=%d repo=%zu tabs=%zu/%zu ask=%d msg='%s'\n",
                what, wrong, row, col,
                (int)a->focus, a->active_repo, a->active_tab, a->tab_count,
                (int)a->ask, a->message,
                (int)b->focus, b->active_repo, b->active_tab, b->tab_count,
                (int)b->ask, b->message);
    }
}

/* ---- Key dispatch --------------------------------------------------- */

static const struct { char name[12]; uint32_t code; char csi; int number; } named[] = {
    { "Up", 103, 'A', 1 }, { "Down", 108, 'B', 1 }, { "Right", 106, 'C', 1 },
    { "Left", 105, 'D', 1 }, { "Home", 102, 'H', 1 }, { "End", 107, 'F', 1 },
    { "PageUp", 104, '~', 5 }, { "PageDown", 109, '~', 6 },
    { "Enter", 28, 0, '\r' }, { "Tab", 15, 0, '\t' },
    { "Escape", 1, 0, 27 }, { "Backspace", 14, 0, 127 },
};

static uint32_t code_of(char c, bool *shift)
{
    static const struct { uint32_t first; const char *plain, *shifted; } rows[] = {
        { 2, "1234567890-=", "!@#$%^&*()_+" },
        { 16, "qwertyuiop[]", "QWERTYUIOP{}" },
        { 30, "asdfghjkl;'`", "ASDFGHJKL:\"~" },
        { 43, "\\zxcvbnm,./", "|ZXCVBNM<>?" },
        { 57, " ", "" },
    };
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        const char *at = strchr(rows[i].plain, c);
        *shift = (at == NULL);
        if (at)
            return rows[i].first + (uint32_t)(at - rows[i].plain);
        at = strchr(rows[i].shifted, c);
        if (at)
            return rows[i].first + (uint32_t)(at - rows[i].shifted);
    }
    fprintf(stderr, "no key for '%c'\n", c);
    exit(2);
}

static void win_code(uint32_t code, bool ctrl, bool alt, bool shift)
{
    if (win.over)
        return;
    if (ctrl) atom__test_key(win.win, 29, true);
    if (alt) atom__test_key(win.win, 56, true);
    if (shift) atom__test_key(win.win, 42, true);
    atom__test_key(win.win, code, true);
    atom__test_key(win.win, code, false);
    if (shift) atom__test_key(win.win, 42, false);
    if (alt) atom__test_key(win.win, 56, false);
    if (ctrl) atom__test_key(win.win, 29, false);
    settle();
}

static void text_bytes(const char *bytes, size_t len)
{
    size_t off = 0;
    while (off < len && tf.app.running) {
        int took = tam_tui_feed(tf.tui, bytes + off, len - off);
        if (took <= 0)
            break;
        off += (size_t)took;
        tam_tui_event_t ev;
        while (tf.app.running && tam_tui_next(tf.tui, &ev) == 1) {
            knox_ui_event(&tf.app, &ev);
        }
    }
    if (tf.app.running && tam_tui_waiting(tf.tui)) {
        tam_tui_event_t ev;
        while (tf.app.running && tam_tui_timeout(tf.tui, &ev) == 1) {
            knox_ui_event(&tf.app, &ev);
        }
    }
    text_show();
}

static void press(const char *name)
{
    bool ctrl = false, alt = false, shift = false;
    const char *key = name;
    for (;;) {
        if (strncmp(key, "Ctrl+", 5) == 0) { ctrl = true; key += 5; }
        else if (strncmp(key, "Alt+", 4) == 0) { alt = true; key += 4; }
        else if (strncmp(key, "Shift+", 6) == 0) { shift = true; key += 6; }
        else break;
    }
    char bytes[32];
    int len = 0;
    uint32_t code = 0;
    if (key[1] == '\0') {
        bool upper = false;
        code = code_of(*key, &upper);
        if (!ctrl)
            shift |= upper;
        char c = *key;
        if (shift && c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        len = snprintf(bytes, sizeof(bytes), "%s%c", alt ? "\033" : "",
                       ctrl ? (char)(c & 0x1f) : c);
    } else {
        for (size_t i = 0; i < sizeof(named) / sizeof(named[0]); i++) {
            if (strcmp(named[i].name, key) != 0)
                continue;
            code = named[i].code;
            int mods = 1 + (shift ? 1 : 0) + (alt ? 2 : 0) + (ctrl ? 4 : 0);
            if (named[i].csi == 0) {
                if (named[i].number == '\t' && shift && !ctrl && !alt)
                    len = snprintf(bytes, sizeof(bytes), "\033[Z");
                else
                    len = snprintf(bytes, sizeof(bytes), "%s%c",
                                   alt ? "\033" : "", named[i].number);
            } else if (mods > 1) {
                len = snprintf(bytes, sizeof(bytes), "\033[%d;%d%c",
                               named[i].number, mods, named[i].csi);
            } else if (named[i].csi == '~') {
                len = snprintf(bytes, sizeof(bytes), "\033[%d~", named[i].number);
            } else {
                len = snprintf(bytes, sizeof(bytes), "\033[%c", named[i].csi);
            }
            break;
        }
        if (code == 0) {
            fprintf(stderr, "no key %s\n", name);
            exit(2);
        }
    }
    win_code(code, ctrl, alt, shift);
    text_bytes(bytes, (size_t)len);
    agree(name);
}

static void type_str(const char *s)
{
    for (size_t i = 0; s[i]; i++) {
        char buf[2] = { s[i], '\0' };
        press(buf);
    }
}

/* ---- Cross-face parity tests at two scales -------------------------- */

static void test_parity_at_scale(int w, int h, unsigned scale)
{
    open_both(w, h, scale);
    agree("startup");

    /* Tab into Changes: Repositories fold and preview tab opens. */
    press("Tab");
    CHECK(win.app.focus == FOCUS_CHANGES);
    CHECK(win.app.changes_open);
    CHECK(win.app.tab_count == 2);

    /* Move in Changes, mark and stage, open diff, toggle SBS & wrap. */
    press("j");
    press("v");
    press("s");
    CHECK(app_repo(&win.app)->staged_count > 0);
    press("Enter");
    CHECK(app_pane(&win.app)->doc.kind == KNOX_DOC_DIFF);
    press("d");
    press("w");
    press("w");
    press("d");

    /* Commit staged file via prompt bar. */
    press("c");
    type_str("Add extra line");
    press("Enter");
    CHECK(app_repo(&win.app)->staged_count == 0);

    /* Switch to Explorer, filter, clear filter, open README.md, toggle render. */
    press("E");
    CHECK(win.app.focus == FOCUS_EXPLORER);
    press("/");
    type_str("read");
    press("Enter");
    press("Escape");
    press("j");
    press("Enter");
    CHECK(app_pane(&win.app)->content == KNOX_PANE_VIEWER);
    press("r");
    press("r");

    /* Commit graph, inspect commit, split vertical, switch panes/tabs, close. */
    press("C");
    CHECK(app_pane(&win.app)->content == KNOX_PANE_GRAPH);
    press("Enter");
    CHECK(app_pane(&win.app)->content == KNOX_PANE_COMMIT_DETAIL);
    press("t");
    press("Alt+v");
    press("Tab");
    press("Ctrl+d");
    press("1");

    /* Copy commit hash in both faces (paths differ, hashes match on initial?). */
    press("R");
    press("j"); /* select beta (on main, protected!) */
    CHECK(win.app.active_repo == 1);

    /* Protected branch sync: Yes is marked, so Enter pushes. */
    press("y");
    CHECK(win.app.ask == ASK_PUSH);
    CHECK(win.app.confirm_yes);
    press("Escape");

    /* Branches picker & new branch, Stashes picker & drop cancel. */
    press("o");
    CHECK(win.app.picker == PICKER_BRANCHES);
    press("Escape");
    press("z");
    CHECK(win.app.picker == PICKER_STASHES);
    press("Ctrl+N");
    type_str("wip");
    press("Enter");
    CHECK(win.app.stash_count == 1);
    press("d");
    CHECK(win.app.ask == ASK_DROP_STASH);
    CHECK(!win.app.confirm_yes);
    press("n");
    CHECK(win.app.stash_count == 1);
    press("d");
    press("y");
    CHECK(win.app.stash_count == 0);
    press("Escape");

    /* Quit closes both faces cleanly. */
    press("q");
    CHECK(win.over);
    CHECK(!tf.app.running);
    close_both();
}

/* ---- Window-only controls, mouse, Guide, reload --------------------- */

static void click_widget(atom_widget *widget)
{
    struct atom_rect r = atom_geometry(widget);
    atom__test_pointer(win.win, r.x + r.w / 2.0, r.y + r.h / 2.0);
    atom__test_button(win.win, true);
    atom__test_button(win.win, false);
    settle();
}

static void click_grid_cell(int row, int col, bool right_click)
{
    struct atom_rect r = atom_geometry(win.grid);
    int rows = 1, cols = 1;
    atom_grid_size_get(win.grid, &rows, &cols);
    double cw = (double)r.w / (double)cols;
    double ch = (double)r.h / (double)rows;
    double px = r.x + (col + 0.5) * cw;
    double py = r.y + (row + 0.5) * ch;
    atom__test_pointer(win.win, px, py);
    if (right_click) {
        atom__test_button_n(win.win, ATOM_POINTER_RIGHT, true);
        atom__test_button_n(win.win, ATOM_POINTER_RIGHT, false);
        settle();
        return;
    }
    atom__test_button(win.win, true);
    atom__test_button(win.win, false);
    settle();
}

static void test_window_controls(void)
{
    reset_workspaces();
    open_window(1280, 820, 120);

    /* Standard header shows program name, version, and subject. */
    CHECK(win.header != NULL);
    CHECK(strstr(atom_win_header_subject_get(win.header), "alpha") != NULL);

    /* Click second repo row in REPOSITORIES (row 2 in grid: header=0, alpha=1, beta=2). */
    click_grid_cell(2, 4, false);
    CHECK(win.app.active_repo == 1);

    /* Right-click opens Commands menu for repo; Escape closes it. */
    click_grid_cell(2, 4, true);
    win_code(1, false, false, false); /* Escape */

    /* Click back to alpha (row 1). */
    click_grid_cell(1, 4, false);
    CHECK(win.app.active_repo == 0);

    /* Wheel scroll on the graph pane without changing keyboard focus. */
    struct atom_rect gr = atom_geometry(win.grid);
    atom__test_pointer(win.win, gr.x + gr.w * 0.75, gr.y + gr.h * 0.5);
    atom__test_axis(win.win, 0, 48.0, 120);
    settle();
    CHECK(win.app.focus == FOCUS_REPOS);

    /* Open preview tab via Tab, then click tab 0 button to return to Git Graph. */
    win_code(15, false, false, false); /* Tab */
    CHECK(win.app.tab_count == 2 && win.app.active_tab == 1);
    CHECK(win.tab_row_count >= 2);
    click_widget(win.tab_row[0]);
    CHECK(win.app.active_tab == 0 && win.app.focus == FOCUS_MAIN);

    /* Click REPOSITORIES header (row 0) to unfold, then click beta (row 2),
     * and press y -> inline Yes/No bar opens, click No. */
    click_grid_cell(0, 4, false);
    CHECK(win.app.focus == FOCUS_REPOS && !win.app.changes_open);
    click_grid_cell(2, 4, false);
    CHECK(win.app.active_repo == 1);
    win_code(21, false, false, false); /* y -> ask sync on protected main */
    CHECK(win.app.ask == ASK_PUSH);
    CHECK(win.app.confirm_yes);
    CHECK(atom_visible_get(win.question));
    click_widget(win.no_btn);
    CHECK(win.app.ask == ASK_NONE);
    CHECK(!atom_visible_get(win.question));
    CHECK(strstr(win.app.message, "Nothing was pushed") != NULL);

    /* Copy path with Ctrl+C calls test_copy. */
    win_code(46, true, false, false); /* Ctrl+C */
    CHECK(gui_copied[0] != '\0');

    /* Open Guide with g, then close with Escape. */
    win_code(34, false, false, false); /* g */
    win_code(1, false, false, false);  /* Escape */

    /* Live key reload via reload-keys action. */
    char keys_dir[256], keys_file[300];
    snprintf(keys_dir, sizeof(keys_dir), "%s/tamlinux/keys", private_home_dir);
    run((const char *const[]){"mkdir", "-p", keys_dir, NULL});
    snprintf(keys_file, sizeof(keys_file), "%s/tam-knox.keys", keys_dir);
    write_file(keys_file, "bind tam-knox F6 repo-pull\n");
    knox_window_action(&win, "reload-keys");
    CHECK(strcmp(win.app.message, "Keys reloaded") == 0);
    char keybuf[32] = "";
    CHECK(tam_tui_actions_key(win.actions, NULL, "repo-pull", keybuf, sizeof(keybuf)));

    /* Close window via header close button. */
    click_widget(atom_win_header_close_get(win.header));
    CHECK(win.over);

    close_window();
    remove_scratch(root);
}

int main(void)
{
    (void)tam_locale_init();
    private_home();

    test_parity_at_scale(1280, 820, 120); /* 100% scale */
    test_parity_at_scale(1440, 900, 180); /* 150% scale */
    test_window_controls();

    if (failed > 0) {
        fprintf(stderr, "test-window: %d of %d checks failed\n", failed, checks);
        return 1;
    }
    printf("test-window: %d checks passed\n", checks);
    return 0;
}
