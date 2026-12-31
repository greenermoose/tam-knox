/*
 * Every key of plans/P04 and every control by mouse: terminal bytes go into a
 * screen drawn in memory, and the checks read its cells. The repositories are
 * made here and thrown away; pushes reach only the bare ones beside them.
 */
#include "ui.h"
#include "scratch.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define ROWS 30
#define COLS 130

static knox_app_t app;
static tam_tui_actions_t *actions;
static tam_tui_t *tui;
static char root[] = "/tmp/tam-knox-ui-XXXXXX";
static char ws[64], alpha[80], beta[80], other[80];

#define check(ok) check_at((ok), __LINE__, #ok)

static void row_text(int row, char *out, size_t cap)
{
    size_t len = 0;
    out[0] = '\0';
    tam_tui_cell_t cell;
    for (int col = 0; tam_tui_cell(tui, row, col, &cell) && len < cap; col++)
        len += (size_t)snprintf(out + len, cap - len, "%s", cell.text);
}

static void check_at(bool ok, int line, const char *what)
{
    if (ok)
        return;
    fprintf(stderr, "test-ui: line %d: %s\n", line, what);
    for (int r = 0; tui && r < tam_tui_screen(tui).rows; r++) {
        char text[COLS * 4 + 1];
        row_text(r, text, sizeof(text));
        fprintf(stderr, "|%s|\n", text);
    }
    fprintf(stderr, "(kept: %s)\n", root);
    exit(1);
}

/* The column of `want` on a row, counting cells, from `col` on, or -1. */
static int column_from(int row, int col, const char *want)
{
    tam_tui_cell_t cell;
    for (; tam_tui_cell(tui, row, col, &cell); col++) {
        size_t n = 0;
        for (int c = col; want[n] && tam_tui_cell(tui, row, c, &cell); c++) {
            size_t len = strlen(cell.text);
            if (len == 0 || strncmp(want + n, cell.text, len) != 0)
                break;
            n += len;
        }
        if (!want[n])
            return col;
    }
    return -1;
}

static int column(int row, const char *want)
{
    return column_from(row, 0, want);
}

static int row_of(const char *want)
{
    for (int row = 0; row < tam_tui_screen(tui).rows; row++)
        if (column(row, want) >= 0)
            return row;
    return -1;
}

static bool shown(const char *want)
{
    return row_of(want) >= 0;
}

/* The header that has the keys. */
static bool at(const char *header)
{
    tam_tui_cell_t cell;
    for (int row = 1; row < tam_tui_screen(tui).rows; row++)
        for (int col = -1; (col = column_from(row, col + 1, header)) >= 0;)
            if (tam_tui_cell(tui, row, col, &cell) && cell.role == ROLE_HEADER_ON)
                return true;
    return false;
}

static void deliver(const tam_tui_event_t *ev)
{
    knox_ui_event(&app, ev);
    if (app.running)
        check(knox_ui_draw(&app) == 0);
}

static void keys(const char *in)
{
    size_t n = strlen(in), off = 0;
    tam_tui_event_t ev;
    while (off < n) {
        int took = tam_tui_feed(tui, in + off, n - off);
        check(took > 0);
        off += (size_t)took;
        while (tam_tui_next(tui, &ev) == 1)
            deliver(&ev);
    }
    while (tam_tui_waiting(tui) && tam_tui_timeout(tui, &ev) == 1)
        deliver(&ev);
}

#define ESC "\033"
#define ENTER "\r"
#define CTL(c) ((char[]){ (char)((c) & 0x1f), '\0' })
#define LEFT ESC "[D"
#define RIGHT ESC "[C"
#define SHIFT_TAB ESC "[Z"
#define LEFT_CLICK 0
#define RIGHT_CLICK 2
#define WHEEL_UP 64
#define WHEEL_DOWN 65
/* A capital opens the view with that name. */
#define REPOS "R"
#define EXPLORER "E"
#define GRAPH "C"

static void mouse(int button, int row, int col)
{
    char seq[80];
    snprintf(seq, sizeof(seq), "\033[<%d;%d;%dM\033[<%d;%d;%dm", button, col + 1,
             row + 1, button, col + 1, row + 1);
    keys(seq);
}

static void click(const char *want, int button)
{
    int row = row_of(want);
    check_at(row >= 0, __LINE__, want);
    mouse(button, row, column(row, want));
}

/* ---- Repositories to work on ----------------------------------------- */

static void run(const char *const *argv)
{
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_WRONLY);
        dup2(null, STDOUT_FILENO);
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    int status = 0;
    check(pid > 0 && waitpid(pid, &status, 0) == pid);
    check_at(WIFEXITED(status) && WEXITSTATUS(status) == 0, __LINE__,
             argv[3] ? argv[3] : argv[0]);
}

#define git(repo, ...) run((const char *const[]){"git", "-C", repo, __VA_ARGS__, NULL})

/* What `git -C repo ...` prints, without the last newline. */
static const char *git_says(const char *repo, const char *what)
{
    static char out[512];
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "git -C %s %s", repo, what);
    FILE *p = popen(cmd, "r");
    size_t n = p ? fread(out, 1, sizeof(out) - 1, p) : 0;
    out[n] = '\0';
    if (p)
        pclose(p);
    while (n > 0 && out[n - 1] == '\n')
        out[--n] = '\0';
    return out;
}

static void put_file(const char *dir, const char *name, const char *text)
{
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    check(f && fputs(text, f) >= 0 && fclose(f) == 0);
}

/* A repository with a bare one as its remote. */
static void make_repo(const char *dir, const char *name, const char *branch)
{
    char bare[128];
    snprintf(bare, sizeof(bare), "%s/%s.git", root, name);
    run((const char *const[]){"git", "init", "-q", "--bare", "-b", branch, bare, NULL});
    run((const char *const[]){"git", "init", "-q", "-b", branch, dir, NULL});
    put_file(dir, "README.md", "# Title\n\nSome **bold** words.\n");
    char big[4096] = "";
    for (int i = 1; i <= 60; i++)
        snprintf(big + strlen(big), sizeof(big) - strlen(big), "line %d of the list\n", i);
    put_file(dir, "list.txt", big);
    git(dir, "add", "--", "README.md");
    git(dir, "commit", "-q", "-m", "Start");
    git(dir, "tag", "v1");
    git(dir, "add", "--", "list.txt");
    git(dir, "commit", "-q", "-m", "First commit");
    git(dir, "remote", "add", "origin", bare);
    git(dir, "push", "-q", "-u", "origin", branch);
}

static void make_workspace(void)
{
    setenv("GIT_CONFIG_GLOBAL", "/dev/null", 1);
    setenv("GIT_CONFIG_NOSYSTEM", "1", 1);
    static const char *const WHO[] = { "GIT_AUTHOR_NAME", "GIT_COMMITTER_NAME" };
    static const char *const MAIL[] = { "GIT_AUTHOR_EMAIL", "GIT_COMMITTER_EMAIL" };
    for (int i = 0; i < 2; i++) {
        setenv(WHO[i], "Test", 1);
        setenv(MAIL[i], "test@example.com", 1);
    }
    check(mkdtemp(root) != NULL);
    snprintf(ws, sizeof(ws), "%s/ws", root);
    snprintf(alpha, sizeof(alpha), "%s/alpha", ws);
    snprintf(beta, sizeof(beta), "%s/beta", ws);
    snprintf(other, sizeof(other), "%s/other", root);
    check(mkdir(ws, 0755) == 0);
    make_repo(alpha, "alpha", "dev");
    make_repo(beta, "beta", "main");
    git(alpha, "branch", "side");
    put_file(alpha, "a.txt", "a\n");
    put_file(alpha, "b.txt", "b\n");
    put_file(alpha, "README.md", "# Title\n\nSome **bolder** words.\n");
    check(mkdir(strcat(strcpy((char[128]){0}, alpha), "/sub"), 0755) == 0);
    put_file(alpha, "sub/nested.txt", "nested contents\n");
}

static knox_keymap_t km;

static void open_app(const char *keymap)
{
    char err[256] = "";
    knox_keymap_init(&km);
    if (keymap)
        knox_keymap_load_string(&km, keymap);
    actions = knox_actions_new(&km, false, err, sizeof(err));
    check_at(actions && !err[0], __LINE__, err);
    const tam_tui_options_t options = {
        .rows = ROWS, .cols = COLS, .colors = TAM_TUI_COLORS_256,
        .chars = TAM_TUI_CHARS_UNICODE
    };
    tui = tam_tui_open(&options);
    check(tui != NULL);
    knox_app_init(&app, tui, NULL, actions, (knox_options_t){ .color = true }, ws);
    check(knox_ui_draw(&app) == 0);
}

static void close_app(void)
{
    knox_app_free(&app);
    tam_tui_close(tui);
    tam_tui_actions_free(actions);
    knox_keymap_free(&km);
    tui = NULL;
}

/* ---- Tests ------------------------------------------------------------- */

static void test_start_and_leave(void)
{
    open_app(NULL);
    check(shown("REPOSITORIES (2)") && shown("alpha") && shown("beta"));
    check(shown("CHANGES: alpha (4)") && shown("[ ] M README.md"));
    check(shown("Git Graph | alpha (dev)") && shown("First comm"));
    check(shown("[* dev]") && shown("[origin/dev]") && shown("[tag: v1]"));
    check(at("REPOSITORIES"));

    /* Nothing to push and no question yet. */
    keys("g");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_HELP && shown("Stage or unstage"));
    keys("q");
    check(app.running && tam_tui_modal(tui) == TAM_TUI_MODAL_NONE);
    keys(CTL('g'));
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_HELP);
    keys(ESC);
    keys("/");
    keys("g");
    check(strcmp(tam_tui_prompt_text(tui), "g") == 0);
    keys(CTL('g'));
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_HELP);
    keys(ESC);
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_PROMPT);
    keys(ESC);

    /* Dropped keys do nothing. */
    static const char *const DROPPED[] = {
        "G", "Q", "S", "Z", "B", "W", "D", ESC "a", ESC "s", ESC "c",
        ESC "k", ESC "z", ESC "d", ESC "e", ESC "w", ESC "r", ESC "f", "\x13", "\x1c"
    };
    for (size_t i = 0; i < sizeof(DROPPED) / sizeof(DROPPED[0]); i++) {
        keys(DROPPED[i]);
        check_at(app.running && at("REPOSITORIES") && !app.message[0] && !app.picker &&
                 tam_tui_modal(tui) == TAM_TUI_MODAL_NONE, __LINE__, DROPPED[i]);
    }
    /* Pasted text runs nothing. */
    keys("\033[200~q\033[201~");
    check(app.running);
    keys("q");
    check(!app.running);
    app.running = true;
    keys(CTL('q'));
    check(!app.running);
    close_app();
}

static void test_panes_and_tabs(void)
{
    open_app(NULL);
    keys("\t");
    check(at("CHANGES"));
    /* Past Changes, the main part shows the chosen file. */
    keys("\t");
    check(at("alpha > README.md"));
    keys("\t");
    check(at("REPOSITORIES"));
    keys(SHIFT_TAB);
    check(at("alpha > README.md"));
    keys(ESC "i");
    check(at("CHANGES"));
    keys("2");
    keys(CTL('d'));
    check(app.tab_count == 1);
    keys(EXPLORER);
    check(at("EXPLORER") && !shown("REPOSITORIES"));
    keys(GRAPH);
    check(at("Git Graph"));
    keys(REPOS);
    check(at("REPOSITORIES"));

    /* From every view to every other, and the small letters keep their own. */
    static const char *const VIEWS[][2] = {
        { REPOS, "REPOSITORIES" }, { EXPLORER, "EXPLORER" }, { GRAPH, "Git Graph" }
    };
    for (int from = 0; from < 3; from++)
        for (int to = 0; to < 3; to++) {
            keys(VIEWS[from][0]);
            keys(VIEWS[to][0]);
            check(at(VIEWS[to][1]));
        }
    keys("r");
    check(at("Git Graph"));
    /* In a prompt a capital is text. */
    keys("/REC");
    check(strcmp(tam_tui_prompt_text(tui), "REC") == 0);
    keys(ESC ESC);
    keys(REPOS);

    /* Tab and Shift+Tab go through every split too. */
    keys(GRAPH);
    keys(ESC "v");
    check(app.focus == FOCUS_MAIN && shown("Split side by side"));
    knox_pane_t *right = app_pane(&app);
    keys("\t");
    check(at("REPOSITORIES"));
    keys(SHIFT_TAB);
    check(app.focus == FOCUS_MAIN && app_pane(&app) == right);
    keys(SHIFT_TAB);
    check(app.focus == FOCUS_MAIN && app_pane(&app) != right);
    keys("\t");
    check(app_pane(&app) == right);
    keys(ESC "h");
    check(knox_split_count_leaves(app_tab(&app)->root) == 3);
    keys(CTL('d') );
    keys(CTL('d'));
    check(knox_split_count_leaves(app_tab(&app)->root) == 1);
    keys(CTL('d'));
    check(shown("Cannot close the last open tab"));

    for (int i = 0; i < 9; i++)
        keys(CTL('n'));
    check(app.tab_count == 10 && app.active_tab == 9);
    keys(ESC "1");
    check(app.active_tab == 0);
    keys(ESC "0");
    check(app.active_tab == 9);
    keys(ESC "n");
    check(app.active_tab == 0);
    keys(ESC "p");
    check(app.active_tab == 9);
    keys(ESC "2");
    check(app.active_tab == 1);

    /* The number on a tab is its key, from the sidebar too. */
    for (int i = 0; i < 10; i++) {
        keys(REPOS);
        check(at("REPOSITORIES"));
        keys((char[]){ (char)('0' + (i + 1) % 10), '\0' });
        check(app.active_tab == (size_t)i && app.focus == FOCUS_MAIN);
    }
    /* In a prompt a number is text. */
    keys("1/2");
    check(app.active_tab == 0 && tam_tui_modal(tui) == TAM_TUI_MODAL_PROMPT);
    keys(ESC);
    keys(REPOS);
    click("3:Graph", LEFT_CLICK);
    check(app.active_tab == 2 && app.focus == FOCUS_MAIN);
    keys(CTL('d'));
    check(app.tab_count == 9 && shown("Closed tab"));

    keys(REPOS);
    keys(ESC "b");
    check(!shown("REPOSITORIES") && app.focus == FOCUS_MAIN);
    keys(ESC "b");
    check(shown("REPOSITORIES"));
    for (int i = 0; i < 20; i++)
        keys(CTL('n'));
    check(app.tab_count == MAX_TABS && shown("close one first"));
    close_app();
}

static void test_changes(void)
{
    open_app(NULL);
    keys("s");
    check(shown("Choose a file in Changes") && app_repo(&app)->staged_count == 0);
    keys("c");
    check(shown("no staged files (s on a file in Changes stages it)"));

    keys("\ts");
    check(shown("[+] M README.md") && app_repo(&app)->staged_count == 1);
    keys("s");
    check(shown("[ ] M README.md") && app_repo(&app)->staged_count == 0);

    /* v marks, and s takes all marked files. */
    keys("jvjv");
    check(app.mark_count == 2 && shown("2 marked"));
    keys("v");
    check(app.mark_count == 1);
    keys("v");
    keys("s");
    check(app_repo(&app)->staged_count == 2 && app.mark_count == 0);
    check(shown("Staged 2 files in alpha"));
    keys("v" ESC);
    check(app.mark_count == 0);

    keys("c");
    check(shown("Commit 2 staged in alpha"));
    keys(ESC);
    check(app_repo(&app)->staged_count == 2);
    keys("cAdd two files" ENTER);
    check(app_repo(&app)->staged_count == 0 && app_repo(&app)->ahead == 1);
    check(shown("CHANGES: alpha (2)"));
    check(strcmp(git_says(alpha, "log -1 --format=%s"), "Add two files") == 0);
    keys("1");
    check(column(3, "Uncommitted") >= 0 && shown("Add two files"));
    keys(REPOS);
    keys("\t");

    /* Enter shows the diff; d and w change how. */
    keys("k" "k" "k" ENTER);
    check(at("alpha > README.md") && shown("Unified diff") && shown("+Some **bolder**"));
    keys("d");
    check(shown("Side-by-side diff") && shown("3-Some **bold**") && shown("3+Some **bolder**"));
    keys("d");
    check(shown("Unified diff"));
    check(shown("wrapped"));
    keys("w");
    check(!shown("wrapped") && shown("Word wrap off"));
    keys(RIGHT);
    check(app_pane(&app)->doc.left_col == 4 && !shown("+Some **bolder**"));
    keys(LEFT);
    check(app_pane(&app)->doc.left_col == 0 && shown("+Some **bolder**"));
    keys("w");
    check(shown("wrapped"));
    close_app();
}

static void test_explorer_and_files(void)
{
    open_app(NULL);
    keys(ENTER);
    check(at("EXPLORER") && shown("Exploring alpha") && shown("- alpha/"));
    keys("jj");
    check(!shown("nested.txt"));
    while (strcmp(app.explorer.flat[app.explorer_list.current]->name, "sub") != 0)
        keys("k");
    keys(RIGHT);
    check(shown("nested.txt"));
    keys("j" RIGHT);
    check(at("alpha > nested.txt") && shown("nested contents"));
    keys(LEFT);
    check(at("EXPLORER"));
    keys("k" LEFT);
    check(!shown("  nested.txt"));

    /* Find narrows the tree as it is typed; Escape goes back. */
    keys("/readme");
    check(shown("find \"readme\"") && !shown("list.txt"));
    keys(ESC);
    check(shown("list.txt") && !app.explorer.filter[0]);
    keys("/list" ENTER);
    check(shown("list.txt") && !shown("README.md"));
    keys(ESC);
    check(shown("README.md"));

    /* A long file: pages, ends, find. */
    keys("/list" ENTER);
    while (strcmp(app.explorer.flat[app.explorer_list.current]->name, "list.txt") != 0)
        keys("j");
    keys(ENTER);
    check(at("alpha > list.txt") && shown("Line 1/60"));
    keys(" ");
    check(!shown("Line 1/60") && app_pane(&app)->list.current > 10);
    keys("b");
    check(shown("Line 1/60"));
    keys(ESC "[F");
    check(shown("Line 60/60") && shown("line 60 of the list"));
    keys(ESC "[H");
    check(shown("Line 1/60"));
    keys("jjk");
    check(shown("Line 2/60"));
    keys("/line 3" ENTER);
    check(shown("Line 3/60"));
    keys("n");
    check(shown("Line 30/60"));
    keys("N");
    check(shown("Line 3/60"));
    keys("/no such line" ENTER);
    check(shown("No match for"));

    /* Splitting keeps the place. */
    keys(ESC "v");
    check(app_pane(&app)->doc.cursor_line == 2);
    keys(CTL('d'));

    /* Rendered and plain Markdown. */
    app_open_file(&app, strcat(strcpy((char[128]){0}, alpha), "/README.md"));
    check(knox_ui_draw(&app) == 0);
    check(shown("Rendered") && !shown("**bolder**"));
    keys("r");
    check(shown("**bolder**"));
    keys("r");
    check(shown("Rendered"));

    /* A file that goes away stays on show, marked. */
    keys(CTL('u'));
    check(shown("Refreshed 2 repositories"));
    git(alpha, "mv", "-f", "README.md", "gone.md");
    keys(CTL('u'));
    check(shown("[Stale] alpha > README.md"));
    git(alpha, "mv", "-f", "gone.md", "README.md");
    keys(CTL('u'));
    check(!shown("[Stale]"));
    git(alpha, "reset", "-q");

    /* The editor gets the file, and e says which one ran. */
    setenv("VISUAL", "true", 1);
    keys("e");
    check(shown("Returned from true"));
    unsetenv("VISUAL");
    keys(CTL('c'));
    check(strstr(app.clipboard, "/alpha/README.md") != NULL);

    /* Backspace goes back to the file's repository. */
    keys(EXPLORER);
    keys("\x7f");
    check(at("REPOSITORIES") && shown("CHANGES: alpha"));
    close_app();
}

static void test_graph(void)
{
    git(alpha, "checkout", "-q", "side");
    git(alpha, "commit", "-q", "--allow-empty", "-m", "On the side");
    git(alpha, "checkout", "-q", "dev");
    open_app(NULL);
    keys(GRAPH);
    check(shown("all branches") && shown("On the side"));
    keys("a");
    check(shown("this branch") && !shown("On the side"));
    keys("a");
    check(shown("On the side"));

    keys("/add two" ENTER);
    keys(CTL('c'));
    check(strcmp(app.clipboard, git_says(alpha, "rev-parse dev")) == 0);
    keys(ENTER);
    check(at("Commit Details") && shown("[A] a.txt") && shown("+1"));
    /* The details stay on their commit when the graph changes. */
    char commit[41];
    snprintf(commit, sizeof(commit), "%s", app_pane(&app)->commit);
    keys(GRAPH);
    keys("a");
    check(shown("[A] a.txt") && strcmp(app.details_hash, commit) == 0);
    keys("a\t");
    check(at("Commit Details"));
    keys("t");
    check(shown("alpha > a.txt (at ") && shown("1 a"));
    keys(CTL('d'));
    keys(GRAPH);
    keys("\t" ENTER);
    check(shown("alpha > commit ") && shown("+a"));
    keys(CTL('d'));

    keys(GRAPH);
    keys(REPOS);
    keys("j");
    check(shown("Git Graph | beta") && shown("CHANGES: beta (0)") && shown("working tree clean"));
    keys("t");
    check(shown("Choose a file of a commit first"));
    keys("a");
    check(!shown("this branch") || shown("Git Graph"));
    close_app();
}

/* Another clone pushes, so that alpha is behind. */
static void push_from_elsewhere(const char *message)
{
    char bare[128];
    snprintf(bare, sizeof(bare), "%s/alpha.git", root);
    if (access(other, F_OK) != 0)
        run((const char *const[]){"git", "clone", "-q", bare, other, NULL});
    git(other, "pull", "-q", "--ff-only");
    git(other, "commit", "-q", "--allow-empty", "-m", message);
    git(other, "push", "-q");
}

static void remote_is(const char *repo, const char *name, const char *branch)
{
    char want[64], bare[128], what[64];
    snprintf(want, sizeof(want), "%s", git_says(repo, "rev-parse HEAD"));
    snprintf(bare, sizeof(bare), "%s/%s.git", root, name);
    snprintf(what, sizeof(what), "rev-parse %s", branch);
    check_at(strcmp(want, git_says(bare, what)) == 0, __LINE__, name);
}

static bool remote_has(const char *name, const char *branch, const char *subject)
{
    char bare[128], what[64];
    snprintf(bare, sizeof(bare), "%s/%s.git", root, name);
    snprintf(what, sizeof(what), "log -1 --format=%%s %s", branch);
    return strcmp(git_says(bare, what), subject) == 0;
}

static void test_push_pull_sync(void)
{
    open_app(NULL);
    check(app_repo(&app)->ahead == 1);

    /* Push asks, and only a plain yes answers. */
    keys("p");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_CONFIRM &&
          shown("Push 1 commit(s) of alpha to origin/dev?"));
    keys("p" "x" "\033[200~y\033[201~");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_CONFIRM);
    keys(ENTER);
    check(shown("Nothing was pushed") && remote_has("alpha", "dev", "First commit"));
    keys("p" "n");
    check(shown("Nothing was pushed") && remote_has("alpha", "dev", "First commit"));
    keys("p" ESC);
    check(shown("Nothing was pushed") && remote_has("alpha", "dev", "First commit"));
    keys("py");
    check(shown("alpha (dev): pushed 1 commit(s)"));
    remote_is(alpha, "alpha", "dev");
    keys("p");
    check(shown("nothing to push") && tam_tui_modal(tui) == TAM_TUI_MODAL_NONE);

    /* Fetch looks, pull takes. */
    push_from_elsewhere("From elsewhere");
    keys("f");
    check(app_repo(&app)->behind == 1 && shown("fetched (+0/-1)"));
    check(strcmp(git_says(alpha, "log -1 --format=%s"), "Add two files") == 0);
    keys("l");
    check(shown("pulled 1 commit(s)") && app_repo(&app)->behind == 0);
    remote_is(alpha, "alpha", "dev");
    keys("l");
    check(shown("nothing to pull"));
    keys("F");
    check(shown("Fetched 2/2"));

    /* Sync of an unprotected branch does not ask. */
    push_from_elsewhere("Again");
    keys("y");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE &&
          shown("pulled 1 commit(s)"));

    /* A branch that has diverged is left as it is. */
    push_from_elsewhere("Theirs");
    git(alpha, "commit", "-q", "--allow-empty", "-m", "Ours");
    keys("l");
    check(shown("1 ahead and 1 behind") && !remote_has("alpha", "dev", "Ours"));
    keys("y");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE &&
          !remote_has("alpha", "dev", "Ours"));
    git(alpha, "reset", "-q", "--hard", "origin/dev");

    /* u updates, as Ctrl+U does. */
    put_file(alpha, "new.txt", "new\n");
    check(!shown("new.txt"));
    keys("u");
    check(shown("Refreshed 2 repositories") && shown("new.txt"));
    git(alpha, "clean", "-q", "-f");
    keys("u");

    /* main asks Yes or No, with Yes marked. */
    git(beta, "commit", "-q", "--allow-empty", "-m", "For main");
    keys(CTL('u'));
    keys("j");
    check(shown("CHANGES: beta"));
    keys("p");
    check(shown("Push 1 commit(s) of beta to origin/main?") && shown("[>Yes<]"));
    keys("n");
    check(shown("Nothing was pushed"));
    keys("y");
    check(shown("Sync beta: pull, then push 1 commit(s)") && shown("[>Yes<]"));
    keys("\t" ENTER);
    check(shown("Nothing was pushed"));
    keys("y\033[D");
    check(shown("[>No<]"));
    keys(ESC);
    check(remote_has("beta", "main", "First commit"));
    /* The branch changed under the question. */
    keys("p");
    git(beta, "checkout", "-q", "-b", "test");
    keys(ENTER);
    check(shown("no longer on main") && remote_has("beta", "main", "First commit"));
    git(beta, "checkout", "-q", "main");
    /* A branch of another name that tracks main is asked about too. */
    git(beta, "checkout", "-q", "-b", "work", "--track", "origin/main");
    git(beta, "merge", "-q", "--ff-only", "main");
    keys("p");
    check(shown("to origin/main?") && shown("[>Yes<]"));
    keys(ESC);
    git(beta, "checkout", "-q", "main");
    keys("y" ENTER);
    check(shown("beta (main): pushed 1 commit(s)") && remote_has("beta", "main", "For main"));
    /* With nothing to push it still asks. */
    keys("y");
    check(shown("Sync beta: pull, then push 0 commit(s)") && shown("[>Yes<]"));
    keys("\033[C\t" ENTER);
    check(shown("up to date with remote"));
    close_app();
}

static void test_branches_and_stashes(void)
{
    open_app(NULL);
    keys("o");
    check(at("Branches: alpha") && shown("* dev") && shown("side"));
    keys("/side" ENTER);
    check(shown("find \"side\"") && app_picker_count(&app) == 1);
    keys(ENTER);
    check(!app.picker && shown("alpha (side)") &&
          strcmp(git_says(alpha, "branch --show-current"), "side") == 0);
    keys("o");
    keys(CTL('n'));
    check(shown("New branch"));
    keys("fresh" ENTER);
    check(!app.picker && strcmp(git_says(alpha, "branch --show-current"), "fresh") == 0);
    keys("o" ESC);
    check(!app.picker);
    git(alpha, "checkout", "-q", "dev");

    put_file(alpha, "a.txt", "changed\n");
    keys(CTL('u'));
    keys("z");
    check(at("Stashes: alpha (0)") && shown("(no stashes)"));
    keys(CTL('n'));
    keys("Half done" ENTER);
    check(shown("Stashes: alpha (1)") && shown("Half done") && shown("CHANGES: alpha (0)"));
    keys("a");
    check(shown("Stashes: alpha (1)") && shown("M a.txt"));
    git(alpha, "checkout", "-q", "--", "a.txt");
    git(alpha, "clean", "-q", "-f", "-d");
    keys(ENTER);
    check(shown("Stash stash@{0}") && shown("+changed"));
    keys("zp");
    check(shown("Stashes: alpha (0)") && shown("M a.txt"));
    keys(CTL('n'));
    keys(ENTER);
    check(shown("Stashes: alpha (1)"));
    keys("d");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_CONFIRM && shown("for good?"));
    keys(ENTER);
    check(shown("The stash was kept") && shown("Stashes: alpha (1)"));
    keys("dy");
    check(shown("Stashes: alpha (0)"));
    keys("\t");
    check(at("REPOSITORIES") && app.picker);
    keys(SHIFT_TAB);
    check(at("Stashes"));
    close_app();
}

/* Each status hint, by a click on it. */
static void click_hint(const char *hint)
{
    int col = column(ROWS - 1, hint);
    check_at(col >= 0, __LINE__, hint);
    mouse(LEFT_CLICK, ROWS - 1, col);
}

static void test_mouse(void)
{
    put_file(alpha, "a.txt", "changed\n");
    put_file(alpha, "b.txt", "changed\n");
    open_app(NULL);
    /* The keys start the bottom row; the name and version end it. */
    char bottom[1024];
    row_text(ROWS - 1, bottom, sizeof(bottom));
    const char *end = "tam-knox v" KNOX_VERSION " ";
    check(strncmp(bottom, " y Sync", 7) == 0);
    check(strlen(bottom) > strlen(end) &&
          strcmp(bottom + strlen(bottom) - strlen(end), end) == 0);
    /* The pointer alone changes nothing. */
    int row = row_of("  beta");
    char seq[32];
    snprintf(seq, sizeof(seq), "\033[<35;5;%dM", row + 1);
    keys(seq);
    check(app.active_repo == 0);
    mouse(LEFT_CLICK, row, 4);
    check(app.active_repo == 1 && shown("CHANGES: beta"));
    mouse(LEFT_CLICK, row, 4); /* the current row again opens it */
    check(at("EXPLORER"));
    keys(REPOS);
    keys("k");

    click("[ ] M b.txt", LEFT_CLICK);
    check(at("CHANGES") && strcmp(app_change(&app)->path, "b.txt") == 0);
    click_hint("s Stage");
    check(shown("[+] M b.txt"));
    click_hint("c Commit");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_PROMPT);
    keys(ESC);
    click_hint("g Guide");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_HELP);
    keys(ESC);
    click_hint("Ctrl+E Commands");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_MENU);
    keys("refresh" ENTER);
    check(shown("Refreshed 2 repositories"));

    /* The right button: the row's own menu, whatever had the keys. */
    keys(REPOS);
    click("[ ] M a.txt", RIGHT_CLICK);
    check(at("CHANGES") && tam_tui_modal(tui) == TAM_TUI_MODAL_MENU);
    check(shown(" a.txt ") && shown("Show the diff"));
    click("Show the diff", LEFT_CLICK);
    check(at("alpha > a.txt") && shown("+changed"));
    keys(GRAPH);
    click("First commit", RIGHT_CLICK);
    check(shown("Show the commit"));
    click("Show the commit", LEFT_CLICK);
    check(at("Commit Details"));
    click_hint("t Whole file");
    check(shown("(at "));
    keys(CTL('d'));
    keys(GRAPH);
    keys("\t");
    check(at("Commit Details"));
    click("First commit", LEFT_CLICK);
    check(at("Git Graph"));

    /* The wheel scrolls the list under it. */
    keys(EXPLORER);
    app_open_file(&app, strcat(strcpy((char[128]){0}, alpha), "/list.txt"));
    check(knox_ui_draw(&app) == 0);
    mouse(WHEEL_DOWN, 10, COLS - 10);
    check(app_pane(&app)->list.top == 3 && !shown("line 1 of"));
    mouse(WHEEL_UP, 10, COLS - 10);
    check(shown("line 1 of"));
    click("line 9 of", LEFT_CLICK);
    check(shown("Line 9/60"));

    /* Explorer row clicks, double-click open, and right-click menu. */
    keys(REPOS);
    keys(ENTER);
    check(at("EXPLORER") && shown("+ beta/"));
    click("+ beta/", LEFT_CLICK);
    check(strcmp(app.explorer.flat[app.explorer_list.current]->name, "beta") == 0);
    click("+ beta/", LEFT_CLICK); /* second click expands the folder */
    check(shown("- beta/"));
    click("list.txt", LEFT_CLICK);
    click("list.txt", LEFT_CLICK); /* second click opens the file */
    check(at("alpha > list.txt") && shown("line 1 of the list"));
    keys(EXPLORER);
    click("README.md", RIGHT_CLICK);
    check(at("EXPLORER") && tam_tui_modal(tui) == TAM_TUI_MODAL_MENU &&
          shown("Open in tam-edit"));
    keys(ESC);

    /* Stash row clicks, right-click menu, and confirm-dialog buttons. */
    keys(REPOS);
    click_hint("y Sync");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE);
    keys("o");
    click_hint("Ctrl+N New branch");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_PROMPT);
    keys(ESC);
    click("fresh", LEFT_CLICK);
    click("* dev", LEFT_CLICK);
    click_hint("Enter Check out");
    check(!app.picker);
    keys("z");
    click_hint("Ctrl+N New stash");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_PROMPT);
    keys("Mouse stash" ENTER);
    check(shown("Stashes: alpha (1)") && shown("Mouse stash"));
    /* Clicking the already-selected stash row opens its diff. */
    click("Mouse stash", LEFT_CLICK);
    check(shown("Stash stash@{0}"));
    keys(CTL('d'));
    keys("z");
    click("Mouse stash", RIGHT_CLICK);
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_MENU &&
          shown("Show the diff") && shown("Apply, keeping it"));
    click("Apply, keeping it", LEFT_CLICK);
    check(shown("Stashes: alpha (1)") && shown("M a.txt"));
    keys("d");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_CONFIRM && shown("[>No<]"));
    click("No", LEFT_CLICK);
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE &&
          shown("The stash was kept") && shown("Stashes: alpha (1)"));
    keys("d");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_CONFIRM && shown("Yes"));
    click("Yes", LEFT_CLICK);
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE && shown("Stashes: alpha (0)"));
    click_hint("q Quit");
    check(!app.running);
    close_app();
}

/* Long lines of a diff wrap, one or two sides, until w stops it. */
static void test_long_lines(void)
{
    char text[512] = "START";
    for (int i = 0; i < 25; i++)
        strcat(text, " several words");
    put_file(alpha, "a.txt", strcat(text, " END\n"));
    open_app(NULL);
    keys("\t" ENTER);
    check(shown("+START several") && shown("words END"));
    int rows = (int)doc_rows(&app_pane(&app)->doc);
    keys("d");
    check(shown("Side-by-side") && shown("+START several") && shown("words END"));
    keys("w");
    check(shown("+START several") && !shown("words END"));
    keys("d");
    check(shown("+START several") && !shown("words END"));
    keys("w");
    check(shown("words END") && (int)doc_rows(&app_pane(&app)->doc) == rows);
    /* The row chosen stays on its line through each of them. */
    keys(ESC "[F");
    size_t line = app_pane(&app)->doc.cursor_line;
    keys("w");
    check(app_pane(&app)->doc.cursor_line == line);
    keys("w");
    check(app_pane(&app)->doc.cursor_line == line);
    close_app();
}

/* Changes unfolds and the chosen file shows in one tab, without the keys. */
static void test_preview(void)
{
    open_app(NULL);
    int folded = row_of("CHANGES: alpha");
    check(app.tab_count == 1 && folded > 4 && shown("beta"));

    keys("\t");
    check(at("CHANGES: alpha") && row_of("CHANGES: alpha") == 3 && !shown("beta"));
    check(app.tab_count == 2 && app.active_tab == 1 && shown("Some bolder words"));
    keys("j");
    check(at("CHANGES: alpha") && app.tab_count == 2 && shown("alpha > a.txt"));
    keys("j");
    check(app.tab_count == 2 && shown("alpha > b.txt"));

    /* The next Tab goes into the file; the list stays unfolded. */
    keys("\t");
    check(app.focus == FOCUS_MAIN && row_of("CHANGES: alpha") == 3);
    keys(SHIFT_TAB);
    check(at("CHANGES: alpha") && app.tab_count == 2);
    keys("\t\t");
    check(at("REPOSITORIES") && row_of("CHANGES: alpha") == folded && shown("beta"));

    /* Another repository: its graph takes the place of the file. */
    keys(ESC "[B");
    check(app.active_tab == 0 && shown("Git Graph | beta (main)"));
    keys(ESC "[A");
    check(shown("Git Graph | alpha (dev)"));

    /* Enter still shows the diff, in a tab of its own. */
    keys("\t" ENTER);
    check(shown("Unified diff") && app.tab_count == 3);

    /* A closed preview stays closed until another file is chosen. */
    keys(SHIFT_TAB);
    check(at("CHANGES: alpha") && app.active_tab == 1);
    keys(CTL('d'));
    check(app.tab_count == 2);
    keys("j");
    check(app.tab_count == 3 && shown("alpha > a.txt"));

    /* A split preview is kept, and the next file gets a new tab. */
    keys(ESC "v");
    keys(SHIFT_TAB SHIFT_TAB);
    check(at("CHANGES: alpha") && app.tab_count == 4);
    close_app();

    /* No changes: Tab goes past Changes, both ways. */
    open_app(NULL);
    keys(ESC "[B");
    check(shown("CHANGES: beta (0)"));
    int split = row_of("CHANGES: beta");
    keys("\t");
    check(app.focus == FOCUS_MAIN && app.tab_count == 1);
    check(row_of("CHANGES: beta") == split);
    keys("\t");
    check(at("REPOSITORIES"));
    keys(SHIFT_TAB);
    check(app.focus == FOCUS_MAIN);

    /* A click on a changed file does what Tab does; a gone file still shows. */
    char gone[128];
    snprintf(gone, sizeof(gone), "%s/list.txt", beta);
    check(unlink(gone) == 0);
    keys(REPOS "u");
    click("D list.txt", LEFT_CLICK);
    check(at("CHANGES: beta") && row_of("CHANGES: beta") == 3);
    check(shown("deleted; last committed") && shown("line 1 of the list"));

    /* A link is named, not followed. */
    check(symlink("/etc/hostname", gone) == 0);
    keys("u");
    check(shown("(symbolic link to /etc/hostname)") && app.tab_count == 2);

    /* The last change goes away: back to the repositories. */
    check(unlink(gone) == 0);
    git(beta, "checkout", "-q", "--", "list.txt");
    keys("u");
    check(at("REPOSITORIES") && row_of("CHANGES: beta (0)") == split);
    close_app();
}

/* The sidebar gives the repositories the rows they need. */
static void test_many_repos(void)
{
    char dir[96];
    for (int i = 0; i < 18; i++) {
        snprintf(dir, sizeof(dir), "%s/repo-%02d", ws, i);
        run((const char *const[]){"git", "init", "-q", dir, NULL});
    }
    open_app(NULL);
    check(shown("REPOSITORIES (20)") && shown("> alpha"));
    check(shown("repo-17") && row_of("repo-17") < row_of("CHANGES: alpha"));
    check(shown("[ ] M a.txt"));
    keys(ESC "[F");
    check(shown("CHANGES: repo-17"));
    close_app();
}

/* A window of any size draws, and shows the part with the keys. */
static void test_sizes(void)
{
    open_app(NULL);
    keys(GRAPH);
    keys(ENTER ESC "v");
    for (int rows = 1; rows <= 40; rows += 3)
        for (int cols = 1; cols <= 130; cols += 7) {
            check(tam_tui_resize(tui, rows, cols) == 0);
            check(knox_ui_draw(&app) == 0);
        }
    check(tam_tui_resize(tui, 20, 60) == 0 && knox_ui_draw(&app) == 0);
    check(at("Commit Details") && !shown("REPOSITORIES"));
    keys(REPOS);
    check(at("REPOSITORIES") && !shown("Commit Details"));
    close_app();
}

static void test_keymap(void)
{
    /* Names of 1.1 still work, and a key moves from what had it. */
    open_app("[keymap]\nSpace = stage-or-page-down\nF5 = guidance\ns = repo-sync\n"
             "F6 = unbind\nq = none\n");
    keys("\t ");
    check(app_repo(&app)->staged_count > 0);
    keys(" ");
    keys(ESC "[15~");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_HELP);
    keys(ESC);
    keys("s");
    check(tam_tui_modal(tui) == TAM_TUI_MODAL_NONE && shown("alpha (dev): "));
    keys("q");
    check(app.running);
    close_app();

    open_app("[keymap]\nF5 = explore-repo\nF6 = focus-other-pane\nF7 = stage-or-page-down\n");
    keys(ESC "[15~");
    check(app.focus == FOCUS_EXPLORER);
    keys(REPOS);
    size_t staged = app_repo(&app)->staged_count;
    keys("\t" ESC "[18~");
    check(app_repo(&app)->staged_count != staged);
    keys(ESC "[18~");
    check(app_repo(&app)->staged_count == staged);
    keys(GRAPH);
    keys(ESC "v");
    const knox_pane_t *right = app_pane(&app);
    keys(ESC "[17~");
    check(app.focus == FOCUS_MAIN && app_pane(&app) != right);
    close_app();
}

int main(void)
{
    (void)tam_locale_init();
    make_workspace();
    test_start_and_leave();
    test_preview();
    test_panes_and_tabs();
    test_changes();
    test_explorer_and_files();
    test_graph();
    test_push_pull_sync();
    test_branches_and_stashes();
    test_mouse();
    test_sizes();
    test_keymap();
    test_long_lines();
    test_many_repos();
    remove_scratch(root);
    printf("test-ui: all tests passed\n");
    return 0;
}
