/*
 * What only a real terminal shows: the modes tam-knox turns on and puts back,
 * a lone Escape, resizing, the editor, Pause and the color sets. The keys and
 * the mouse are tested in test-ui.c.
 */
#include <tam.h>
#include <tam_tui.h>

#include <assert.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "pty-settle.h"
#include "scratch.h"

static const char *bin;
static pid_t app;                 /* the tam-knox under test */
static unsigned long long target; /* what it must have read */
static int terminal;              /* our end of its terminal */
static char out[262144];          /* what it wrote since the last key */

static void run_git(const char *const argv[])
{
    tam_exec_result_t r = tam_exec(argv, 10000);
    if (r.exit_code != 0)
        fprintf(stderr, "git: %s\n", r.stderr_buf ? r.stderr_buf : "");
    assert(r.exit_code == 0);
    tam_exec_result_free(&r);
}

#define git(repo, ...) run_git((const char *const[]){"git", "-C", repo, __VA_ARGS__, NULL})

static void press(const char *keys)
{
    size_t len = strlen(keys);
    target = pty_bytes_read(app) + len;
    assert(write(terminal, keys, len) == (ssize_t)len);
}

/* Read until `needle` (if any) was written and tam-knox has finished its
 * input. The limit only ends a failed test. */
static bool read_until(const char *needle)
{
    size_t total = 0;
    out[0] = '\0';
    struct pollfd pfd = { .fd = terminal, .events = POLLIN };
    int64_t until = tam_monotonic_ms() + 10000;
    while (total + 1 < sizeof(out) && tam_monotonic_ms() < until) {
        bool done = (needle ? strstr(out, needle) != NULL : total > 0) &&
                    pty_settled(app, target);
        int rc = poll(&pfd, 1, done ? 0 : 20);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = read(terminal, out + total, sizeof(out) - total - 1);
            if (n <= 0)
                break;
            total += (size_t)n;
            out[total] = '\0';
        } else if (done || (rc > 0 && (pfd.revents & (POLLHUP | POLLERR)))) {
            break;
        }
    }
    return needle ? strstr(out, needle) != NULL : total > 0;
}

#define expect(needle) expect_at(needle, __LINE__)
static void expect_at(const char *needle, int line)
{
    if (read_until(needle))
        return;
    fprintf(stderr, "test-pty: line %d: no \"%s\" in:\n%s\n", line, needle, out);
    kill(app, SIGKILL);
    exit(1);
}

static bool raw_mode(void)
{
    struct termios t;
    assert(tcgetattr(terminal, &t) == 0);
    return (t.c_lflag & (ICANON | ECHO)) == 0;
}

static void start(const char *dir, const char *term, const char *option)
{
    terminal = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    assert(terminal >= 0 && grantpt(terminal) == 0 && unlockpt(terminal) == 0);
    const char *name = ptsname(terminal);
    assert(name != NULL);
    struct winsize size = { .ws_row = 30, .ws_col = 120 };
    target = 0;
    app = fork();
    assert(app >= 0);
    if (app == 0) {
        setsid();
        int fd = open(name, O_RDWR);
        if (fd < 0)
            _exit(127);
        ioctl(fd, TIOCSCTTY, 0);
        ioctl(fd, TIOCSWINSZ, &size);
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > 2)
            close(fd);
        setenv("TERM", term, 1);
        unsetenv("NO_COLOR");
        unsetenv("COLORTERM");
        unsetenv("TAM_UI");
        if (strcmp(term, "linux") != 0) {
            if (option)
                execl(bin, bin, "--tui", option, dir, (char *)NULL);
            else
                execl(bin, bin, "--tui", dir, (char *)NULL);
        } else if (option) {
            execl(bin, bin, option, dir, (char *)NULL);
        } else {
            execl(bin, bin, dir, (char *)NULL);
        }
        _exit(127);
    }
}

static void quit(void)
{
    press("q");
    int status = 0;
    char last[4096];
    size_t n = 0;
    /* Its last bytes, until the terminal has no program any more. */
    for (;;) {
        ssize_t got = read(terminal, last + n, sizeof(last) - n - 1);
        if (got <= 0)
            break;
        n += (size_t)got;
        if (n + 1 >= sizeof(last))
            break;
    }
    last[n] = '\0';
    assert(waitpid(app, &status, 0) == app);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(strstr(last, "\033[?1049l") != NULL); /* back to the main screen */
    assert(strstr(last, "\033[?25h") != NULL);   /* with its cursor */
    close(terminal);
}

/* The size of a window, and the redraw it causes. */
static void resize(int rows, int cols)
{
    struct winsize size = { .ws_row = (unsigned short)rows,
                            .ws_col = (unsigned short)cols };
    assert(ioctl(terminal, TIOCSWINSZ, &size) == 0);
}

int main(int argc, char **argv)
{
    bin = argc > 1 ? argv[1] : "build/tam-knox";
    char root[] = "/tmp/knox-pty-XXXXXX";
    assert(mkdtemp(root) != NULL);
    char *config = tam_path_join(root, "config");
    char *ws = tam_path_join(root, "ws");
    char *repo = tam_path_join(ws, "demo");
    char *note = tam_path_join(repo, "notes.txt");
    char *editor = tam_path_join(root, "editor");
    assert(tam_fs_mkdir_p(config, 0755) && tam_fs_mkdir_p(repo, 0755));
    /* No keys or settings of the user who runs the tests. */
    setenv("XDG_CONFIG_HOME", config, 1);
    setenv("HOME", root, 1);
    unsetenv("TAM_KNOX_KEYMAP");
    git(repo, "init", "-q", "-b", "dev");
    git(repo, "config", "user.name", "Test");
    git(repo, "config", "user.email", "test@example.com");
    assert(tam_fs_write_atomic(note, "one\n", 4, 0, 0644) == 0);
    git(repo, "add", "--", "notes.txt");
    git(repo, "commit", "-q", "-m", "First commit");
    assert(tam_fs_write_atomic(note, "one\ntwo\n", 8, 0, 0644) == 0);
    static const char SCRIPT[] = "#!/bin/sh\nstty -a | tr ' ;' '\\n\\n' | grep -x icanon\n"
                                 "echo \"edit $1 ${2##*/}\"\n";
    assert(tam_fs_write_atomic(editor, SCRIPT, sizeof(SCRIPT) - 1, 0, 0755) == 0);
    setenv("VISUAL", editor, 1);

    /* The modes, and a lone Escape. */
    start(ws, "xterm-256color", NULL);
    expect("First commit");
    assert(strstr(out, "\033[?1049h") && strstr(out, "\033[?2004h") &&
           strstr(out, "\033[?1006h"));
    assert(strstr(out, "38;5;231") || strstr(out, "48;5;24"));
    assert(raw_mode());
    press("g");
    expect("unstage");
    press("\033");
    expect("Git Graph | demo");
    press("E\f"); /* Ctrl+L writes the whole screen, not only what changed */
    expect("EXPLORER (");
    press("R\f");
    expect("REPOSITORIES (1)");

    /* A click, as a terminal sends it. */
    press("\033[<0;5;18M\033[<0;5;18m\f");
    expect("s Stage");

    resize(20, 60);
    expect("CHANGES: demo (1)");
    resize(30, 120);
    expect("Git Graph");

    /* The editor has the terminal to itself, and the screen comes back. */
    press("e");
    expect("Returned from");
    const char *cooked = strstr(out, "icanon");
    const char *edited = strstr(out, "edit +1 notes.txt");
    assert(cooked && edited && cooked < edited);
    assert(strstr(out, "\033[?1049l") < cooked);
    assert(strstr(edited, "\033[?1049h") && strstr(edited, "REPOSITORIES"));
    assert(raw_mode());

    /* Pause stops it with the terminal as it was, and it comes back. */
    int status = 0;
    press("\x10");
    assert(waitpid(app, &status, WUNTRACED) == app && WIFSTOPPED(status));
    assert(!raw_mode());
    assert(kill(app, SIGCONT) == 0);
    expect("REPOSITORIES (1)");
    assert(raw_mode());
    quit();

    /* The console: its own eight colors, and lines its font has. */
    start(ws, "linux", NULL);
    expect("First commit");
    assert(!strstr(out, "8;5;"));
    assert(strstr(out, "\033[") && !strstr(out, "\xe2\x97\x8f"));
    quit();

    /* A running app takes the last definition and rejects a bad reload. */
    char *keys_dir = tam_path_join(config, "tamlinux/keys");
    char *keys_path = tam_path_join(keys_dir, "tam-knox.keys");
    assert(tam_fs_mkdir_p(keys_dir, 0755));
    assert(setenv("XDG_RUNTIME_DIR", root, 1) == 0);
    start(ws, "xterm-256color", NULL);
    expect("First commit");
    static const char BAD_KEYS[] = "incorrect\n";
    assert(tam_fs_write_atomic(keys_path, BAD_KEYS, sizeof(BAD_KEYS) - 1, 0,
                               0644) == 0);
    press("\005reload\r"); /* Ctrl+E, filter the Commands list, Enter. */
    expect("expected: include NAME");
    static const char KEYS[] = "bind tam-knox F6 update\n"
                               "bind tam-knox F6 reload-keys\n";
    assert(tam_fs_write_atomic(keys_path, KEYS, sizeof(KEYS) - 1, 0, 0644) == 0);
    assert(tam_tui_keys_signal("tam-knox") == 0);
    expect("reloaded");
    assert(tam_fs_write_atomic(keys_path, BAD_KEYS, sizeof(BAD_KEYS) - 1, 0,
                               0644) == 0);
    press("\033[17~"); /* F6 still reloads, rather than updating Git and files. */
    expect("expected: include NAME");
    assert(unlink(keys_path) == 0);
    press("\033[17~"); /* The failed reload left F6 bound to reload-keys. */
    expect("reloaded");
    quit();
    free(keys_path);
    free(keys_dir);

    /* No colors at all when asked. */
    start(ws, "xterm-256color", "--no-color");
    expect("First commit");
    assert(!strstr(out, "8;5;") && !strstr(out, "\033[31m") && !strstr(out, ";36m"));
    quit();

    /* Nothing but ASCII when asked. */
    start(ws, "xterm-256color", "--ascii");
    expect("First commit");
    for (const char *c = out; *c; c++)
        assert((unsigned char)*c < 0x80);
    quit();

    remove_scratch(root);
    free(editor);
    free(note);
    free(repo);
    free(ws);
    free(config);
    printf("test-pty: all tests passed\n");
    return 0;
}
