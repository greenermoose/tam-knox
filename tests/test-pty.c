#include <tam.h>

#include <assert.h>
#include <errno.h>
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

static void run_git(const char *const argv[])
{
    tam_exec_result_t r = tam_exec(argv, 10000);
    assert(r.exit_code == 0);
    tam_exec_result_free(&r);
}

static void get_git_rev(const char *repo_dir, const char *rev,
                        char *out, size_t cap)
{
    const char *argv[] = { "git", "-C", repo_dir, "rev-parse", rev, NULL };
    tam_exec_result_t r = tam_exec(argv, 10000);
    assert(r.exit_code == 0 && r.stdout_buf != NULL);
    snprintf(out, cap, "%s", r.stdout_buf);
    char *nl = strchr(out, '\n');
    if (nl)
        *nl = '\0';
    tam_exec_result_free(&r);
}

static size_t drain_pty(int mfd, char *buf, size_t cap, int wait_ms)
{
    size_t total = 0;
    struct pollfd pfd = { .fd = mfd, .events = POLLIN };
    while (total + 1 < cap && poll(&pfd, 1, wait_ms) > 0) {
        if (!(pfd.revents & POLLIN))
            break;
        ssize_t n = read(mfd, buf + total, cap - total - 1);
        if (n <= 0)
            break;
        total += (size_t)n;
        wait_ms = 30;
    }
    buf[total] = '\0';
    return total;
}

static bool wait_for_pty_text(int mfd, char *buf, size_t cap,
                              const char *needle, int max_wait_ms)
{
    size_t total = 0;
    buf[0] = '\0';
    int elapsed = 0;
    const int step_ms = 50;
    struct pollfd pfd = { .fd = mfd, .events = POLLIN };
    while (elapsed < max_wait_ms && total + 1 < cap) {
        int rc = poll(&pfd, 1, step_ms);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            ssize_t n = read(mfd, buf + total, cap - total - 1);
            if (n <= 0)
                break;
            total += (size_t)n;
            buf[total] = '\0';
            if (strstr(buf, needle) != NULL) {
                /* Drain any remaining bytes of the current frame */
                while (total + 1 < cap && poll(&pfd, 1, 30) > 0 &&
                       (pfd.revents & POLLIN)) {
                    n = read(mfd, buf + total, cap - total - 1);
                    if (n <= 0)
                        break;
                    total += (size_t)n;
                    buf[total] = '\0';
                }
                return true;
            }
        } else {
            elapsed += step_ms;
        }
    }
    return strstr(buf, needle) != NULL;
}

static bool has_guidance_columns(const char *frame, const char *left, const char *right)
{
    char prefix[64];
    snprintf(prefix, sizeof(prefix), "  %s ", left);
    const char *row = strstr(frame, prefix);
    if (!row)
        return false;
    row += strlen(prefix);
    row += strspn(row, " ");
    size_t len = strlen(right);
    return strncmp(row, right, len) == 0 && (row[len] == ' ' || row[len] == '\033');
}

static void test_pty_repo_sync(const char *bin)
{
    char tmp_tpl[] = "/tmp/knox-pty-sync-XXXXXX";
    char *ws_dir = mkdtemp(tmp_tpl);
    assert(ws_dir != NULL);

    char *remote_dir = tam_path_join(ws_dir, "remote.git");
    char *repo_ahead = tam_path_join(ws_dir, "repo-ahead");
    char *repo_behind = tam_path_join(ws_dir, "repo-behind");
    assert(tam_fs_mkdir_p(remote_dir, 0755));
    assert(tam_fs_mkdir_p(repo_ahead, 0755));

    /* 1. Bare remote + repo-ahead with initial commit pushed to origin/dev */
    run_git((const char *[]){"git", "-C", remote_dir, "init", "--bare", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "init", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "config", "user.email", "fred@example.com", NULL});

    char *file_a = tam_path_join(repo_ahead, "file.txt");
    assert(tam_fs_write_atomic(file_a, "v1\n", 3, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_ahead, "add", "--", "file.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "commit", "-m", "v1", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "remote", "add", "origin", remote_dir, NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "push", "-u", "origin", "dev", NULL});

    /* 2. Clone repo-behind at v1, then push v2 from repo-ahead and fetch in repo-behind */
    run_git((const char *[]){"git", "clone", remote_dir, repo_behind, NULL});
    run_git((const char *[]){"git", "-C", repo_behind, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo_behind, "config", "user.email", "fred@example.com", NULL});

    assert(tam_fs_write_atomic(file_a, "v2\n", 3, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_ahead, "add", "--", "file.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "commit", "-m", "v2", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "push", NULL});
    run_git((const char *[]){"git", "-C", repo_behind, "fetch", "--prune", NULL});

    /* 3. Make local commit v3 in repo-ahead (ahead 1) while repo-behind is behind 1 */
    assert(tam_fs_write_atomic(file_a, "v3\n", 3, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_ahead, "add", "--", "file.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "commit", "-m", "v3", NULL});

    int mfd = posix_openpt(O_RDWR | O_NOCTTY);
    assert(mfd >= 0);
    assert(grantpt(mfd) == 0);
    assert(unlockpt(mfd) == 0);
    char *sname = ptsname(mfd);
    assert(sname != NULL);

    struct winsize wsz = { .ws_row = 30, .ws_col = 110 };
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(mfd);
        setsid();
        int sfd = open(sname, O_RDWR);
        if (sfd < 0)
            _exit(127);
        ioctl(sfd, TIOCSCTTY, 0);
        ioctl(sfd, TIOCSWINSZ, &wsz);
        dup2(sfd, STDIN_FILENO);
        dup2(sfd, STDOUT_FILENO);
        dup2(sfd, STDERR_FILENO);
        if (sfd > 2)
            close(sfd);
        setenv("TERM", "xterm-256color", 1);
        unsetenv("TAM_KNOX_KEYMAP");
        execl(bin, bin, ws_dir, (char *)NULL);
        _exit(127);
    }

    char out[65536];
    size_t n = drain_pty(mfd, out, sizeof(out), 800);
    assert(n > 0);
    assert(strstr(out, "repo-ahead") != NULL);
    assert(strstr(out, "repo-behind") != NULL);
    assert(strstr(out, "\xe2\x86\x91" "1 " "\xe2\x86\x93" "0") != NULL);
    assert(strstr(out, "\xe2\x86\x91" "0 " "\xe2\x86\x93" "1") != NULL);

    /* 4. Press 's' on repo-ahead (selected by default) -> pushes v3 and clears badge */
    assert(write(mfd, "s", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "pushed 1 commit(s)", 5000));

    char ahead_head[64], ahead_up[64], remote_head[64];
    get_git_rev(repo_ahead, "HEAD", ahead_head, sizeof(ahead_head));
    get_git_rev(repo_ahead, "origin/dev", ahead_up, sizeof(ahead_up));
    get_git_rev(remote_dir, "refs/heads/dev", remote_head, sizeof(remote_head));
    assert(strcmp(ahead_head, ahead_up) == 0);
    assert(strcmp(ahead_head, remote_head) == 0);

    /* Redraw cleanly with Ctrl+L and confirm repo-ahead's ahead badge is gone */
    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "\xe2\x86\x91" "1 " "\xe2\x86\x93" "0") == NULL);

    /* 5. Move down to repo-behind ('j') and press 's' -> pulls v2+v3 and clears badge */
    assert(write(mfd, "js", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "pulled 2 commit(s)", 5000));

    char behind_head[64], behind_up[64];
    get_git_rev(repo_behind, "HEAD", behind_head, sizeof(behind_head));
    get_git_rev(repo_behind, "origin/dev", behind_up, sizeof(behind_up));
    assert(strcmp(behind_head, behind_up) == 0);
    assert(strcmp(behind_head, remote_head) == 0);

    /* Redraw cleanly with Ctrl+L and confirm neither repo has an ahead/behind badge */
    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "\xe2\x86\x91" "0 " "\xe2\x86\x93" "1") == NULL);
    assert(strstr(out, "\xe2\x86\x91" "0 " "\xe2\x86\x93" "2") == NULL);

    /* 6. Push v4 from repo-ahead directly to remote, then press 'f' on selected
     *    repo-behind in tam-knox -> fetches without pulling and shows ↓1 badge */
    assert(tam_fs_write_atomic(file_a, "v4\n", 3, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_ahead, "add", "--", "file.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "commit", "-m", "v4", NULL});
    run_git((const char *[]){"git", "-C", repo_ahead, "push", NULL});

    assert(write(mfd, "f", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "repo-behind (dev): fetched (+0/-1)", 5000));

    char behind_head_after_fetch[64], behind_up_after_fetch[64], remote_v4[64];
    get_git_rev(repo_behind, "HEAD", behind_head_after_fetch, sizeof(behind_head_after_fetch));
    get_git_rev(repo_behind, "origin/dev", behind_up_after_fetch, sizeof(behind_up_after_fetch));
    get_git_rev(remote_dir, "refs/heads/dev", remote_v4, sizeof(remote_v4));
    /* Working tree HEAD must remain at v3 while origin/dev moved to v4 */
    assert(strcmp(behind_head_after_fetch, behind_head) == 0);
    assert(strcmp(behind_up_after_fetch, remote_v4) == 0);
    assert(strcmp(behind_head_after_fetch, behind_up_after_fetch) != 0);

    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "\xe2\x86\x91" "0 " "\xe2\x86\x93" "1") != NULL);

    /* Quit cleanly */
    assert(write(mfd, "\x11", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);

    int status = 0;
    waitpid(pid, &status, 0);
    close(mfd);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    free(file_a);
    free(repo_behind);
    free(repo_ahead);
    free(remote_dir);
    tam_fs_remove_tree(-100, ws_dir);
}

static void test_pty_explore_repo(const char *bin)
{
    char tmp_tpl[] = "/tmp/knox-pty-exp-XXXXXX";
    char *ws_dir = mkdtemp(tmp_tpl);
    assert(ws_dir != NULL);

    char *repo_a = tam_path_join(ws_dir, "alpha-repo");
    char *repo_b = tam_path_join(ws_dir, "beta-repo");
    char *sub_dir = tam_path_join(repo_b, "sub");
    assert(tam_fs_mkdir_p(repo_a, 0755));
    assert(tam_fs_mkdir_p(sub_dir, 0755));

    run_git((const char *[]){"git", "-C", repo_a, "init", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo_a, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo_a, "config", "user.email", "fred@example.com", NULL});
    char *fa = tam_path_join(repo_a, "alpha_only.txt");
    assert(tam_fs_write_atomic(fa, "alpha\n", 6, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_a, "add", "--", "alpha_only.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_a, "commit", "-m", "alpha", NULL});

    run_git((const char *[]){"git", "-C", repo_b, "init", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo_b, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo_b, "config", "user.email", "fred@example.com", NULL});
    char *fb = tam_path_join(repo_b, "beta_only.txt");
    char *fn = tam_path_join(sub_dir, "nested.txt");
    assert(tam_fs_write_atomic(fb, "beta\n", 5, 0, 0644) == 0);
    assert(tam_fs_write_atomic(fn, "nested contents\n", 16, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo_b, "add", "--", "beta_only.txt", "sub/nested.txt", NULL});
    run_git((const char *[]){"git", "-C", repo_b, "commit", "-m", "beta", NULL});

    int mfd = posix_openpt(O_RDWR | O_NOCTTY);
    assert(mfd >= 0);
    assert(grantpt(mfd) == 0);
    assert(unlockpt(mfd) == 0);
    char *sname = ptsname(mfd);
    assert(sname != NULL);

    struct winsize wsz = { .ws_row = 30, .ws_col = 110 };
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(mfd);
        setsid();
        int sfd = open(sname, O_RDWR);
        if (sfd < 0)
            _exit(127);
        ioctl(sfd, TIOCSCTTY, 0);
        ioctl(sfd, TIOCSWINSZ, &wsz);
        dup2(sfd, STDIN_FILENO);
        dup2(sfd, STDOUT_FILENO);
        dup2(sfd, STDERR_FILENO);
        if (sfd > 2)
            close(sfd);
        setenv("TERM", "xterm-256color", 1);
        unsetenv("TAM_KNOX_KEYMAP");
        execl(bin, bin, ws_dir, (char *)NULL);
        _exit(127);
    }

    char out[65536];
    size_t n = drain_pty(mfd, out, sizeof(out), 800);
    assert(n > 0);
    assert(strstr(out, "alpha-repo") != NULL);
    assert(strstr(out, "beta-repo") != NULL);

    /* 1. Move to beta-repo ('j') and press Right Arrow -> switches to Explorer & expands beta-repo */
    assert(write(mfd, "j\033[C", 4) == 4);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "beta_only.txt", 3000));
    assert(strstr(out, "EXPLORER") != NULL);
    assert(strstr(out, "Exploring beta-repo") != NULL);
    assert(strstr(out, "nested.txt") == NULL);

    /* 2. Move to closed folder 'sub' ('j') and press Right Arrow -> opens folder & shows nested.txt */
    assert(write(mfd, "j\033[C", 4) == 4);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "nested.txt", 3000));

    /* 3. Move to 'nested.txt' ('j') and press Right Arrow -> opens in File Viewer & focuses [Workbench] */
    assert(write(mfd, "j\033[C", 4) == 4);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "nested contents", 3000));
    assert(strstr(out, "[Workbench]") != NULL);

    /* 4. Press Left Arrow in File Viewer -> moves focus back to [Explorer] */
    assert(write(mfd, "\033[D", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Explorer]", 3000));

    /* 5. Move up to open folder 'sub' ('k') and press Left Arrow -> closes folder & hides nested.txt */
    assert(write(mfd, "k\033[D", 4) == 4);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "beta_only.txt") != NULL);
    assert(strstr(out, "sub") != NULL);

    /* 6. Press Backspace (0x7f) -> returns to Source Control with beta-repo selected */
    assert(write(mfd, "\x7f", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "CHANGES: beta-repo", 3000));
    assert(strstr(out, "REPOSITORIES") != NULL);

    /* Quit cleanly */
    assert(write(mfd, "\x11", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);

    int status = 0;
    waitpid(pid, &status, 0);
    close(mfd);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    free(fn);
    free(fb);
    free(fa);
    free(sub_dir);
    free(repo_b);
    free(repo_a);
    tam_fs_remove_tree(-100, ws_dir);
}

static void test_pty_sidebar_repo_fit(const char *bin)
{
    char tmp_tpl[] = "/tmp/knox-pty-repos-XXXXXX";
    char *ws_dir = mkdtemp(tmp_tpl);
    assert(ws_dir != NULL);

    /* Twenty repos exceed the old 55% split's 14 rows on a 30-row TTY. */
    char *repos[20];
    for (size_t i = 0; i < 20; i++) {
        char name[32];
        snprintf(name, sizeof(name), "repo-%02zu", i);
        repos[i] = tam_path_join(ws_dir, name);
        assert(repos[i] != NULL);
        assert(tam_fs_mkdir_p(repos[i], 0755));
        run_git((const char *[]){"git", "-C", repos[i], "init", "-b", "dev", NULL});
        char *note = tam_path_join(repos[i], "notes.txt");
        assert(tam_fs_write_atomic(note, "dirty\n", 6, 0, 0644) == 0);
        free(note);
    }

    int mfd = posix_openpt(O_RDWR | O_NOCTTY);
    assert(mfd >= 0);
    assert(grantpt(mfd) == 0);
    assert(unlockpt(mfd) == 0);
    char *sname = ptsname(mfd);
    assert(sname != NULL);

    struct winsize wsz = { .ws_row = 30, .ws_col = 110 };
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(mfd);
        setsid();
        int sfd = open(sname, O_RDWR);
        if (sfd < 0)
            _exit(127);
        ioctl(sfd, TIOCSCTTY, 0);
        ioctl(sfd, TIOCSWINSZ, &wsz);
        dup2(sfd, STDIN_FILENO);
        dup2(sfd, STDOUT_FILENO);
        dup2(sfd, STDERR_FILENO);
        if (sfd > 2)
            close(sfd);
        setenv("TERM", "xterm-256color", 1);
        unsetenv("TAM_KNOX_KEYMAP");
        execl(bin, bin, ws_dir, (char *)NULL);
        _exit(127);
    }

    char out[65536];
    assert(drain_pty(mfd, out, sizeof(out), 800) > 0);
    assert(write(mfd, "\x0c", 1) == 1);
    assert(drain_pty(mfd, out, sizeof(out), 500) > 0);

    /* Every repo row appears before the CHANGES header in one frame. */
    char *repos_hdr = strstr(out, "REPOSITORIES (20)");
    char *first_repo = strstr(out, "repo-00");
    char *last_repo = strstr(out, "repo-19");
    char *changes_hdr = strstr(out, "CHANGES: ");
    assert(repos_hdr != NULL && first_repo != NULL && last_repo != NULL);
    assert(changes_hdr != NULL);
    assert(repos_hdr < first_repo && first_repo < last_repo);
    assert(last_repo < changes_hdr);
    assert(strstr(out, "notes.txt") != NULL);

    assert(write(mfd, "\x11", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);
    int status = 0;
    waitpid(pid, &status, 0);
    close(mfd);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    for (size_t i = 0; i < 20; i++)
        free(repos[i]);
    tam_fs_remove_tree(-100, ws_dir);
}

static void test_pty_tab_number_select(const char *bin)
{
    char tmp_tpl[] = "/tmp/knox-pty-tab-XXXXXX";
    char *ws_dir = mkdtemp(tmp_tpl);
    assert(ws_dir != NULL);

    char *repo = tam_path_join(ws_dir, "demo-repo");
    assert(tam_fs_mkdir_p(repo, 0755));
    run_git((const char *[]){"git", "-C", repo, "init", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo, "config", "user.email", "fred@example.com", NULL});

    char *f = tam_path_join(repo, "notes.txt");
    assert(tam_fs_write_atomic(f, "line1\n", 6, 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo, "add", "--", "notes.txt", NULL});
    run_git((const char *[]){"git", "-C", repo, "commit", "-m", "init notes", NULL});
    assert(tam_fs_write_atomic(f, "line1\nline2\n", 12, 0, 0644) == 0);

    int mfd = posix_openpt(O_RDWR | O_NOCTTY);
    assert(mfd >= 0);
    assert(grantpt(mfd) == 0);
    assert(unlockpt(mfd) == 0);
    char *sname = ptsname(mfd);
    assert(sname != NULL);

    struct winsize wsz = { .ws_row = 30, .ws_col = 110 };
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(mfd);
        setsid();
        int sfd = open(sname, O_RDWR);
        if (sfd < 0)
            _exit(127);
        ioctl(sfd, TIOCSCTTY, 0);
        ioctl(sfd, TIOCSWINSZ, &wsz);
        dup2(sfd, STDIN_FILENO);
        dup2(sfd, STDOUT_FILENO);
        dup2(sfd, STDERR_FILENO);
        if (sfd > 2)
            close(sfd);
        setenv("TERM", "xterm-256color", 1);
        unsetenv("TAM_KNOX_KEYMAP");
        execl(bin, bin, ws_dir, (char *)NULL);
        _exit(127);
    }

    char out[65536];
    size_t n = drain_pty(mfd, out, sizeof(out), 800);
    assert(n > 0);
    /* Top bar omits Alt+1/Alt+2 hints, aligns tab strip with main pane (col 38 on 110-col PTY),
     * and shows full 1:Git Graph title */
    assert(strstr(out, "[Alt+1 Source Control]") == NULL);
    assert(strstr(out, "[Alt+2 Explorer]") == NULL);
    assert(strstr(out, "\033[1;38H") != NULL);
    assert(strstr(out, "1:Git Graph") != NULL);

    /* Open tab 2 (Diff notes.txt) from Changes */
    assert(write(mfd, "\t\r", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "2:Diff notes.txt", 3000));
    assert(strstr(out, "Unified Diff") != NULL);

    /* Focus sidebar (Alt+1 -> [Repos]), then press '1' -> selects & focuses Git Graph */
    assert(write(mfd, "\0331", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Repos]", 3000));
    assert(write(mfd, "1", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Workbench]", 3000));
    assert(strstr(out, "Git Graph | Repo: demo-repo") != NULL);

    /* Focus sidebar (Alt+1 -> [Repos]), then press '2' -> selects & focuses Diff tab */
    assert(write(mfd, "\0331", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Repos]", 3000));
    assert(write(mfd, "2", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Workbench]", 3000));
    assert(strstr(out, "Unified Diff") != NULL);

    /* Focus sidebar, press '0' when only 2 tabs exist -> safe no-op, stays in [Repos] */
    assert(write(mfd, "\0331", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Repos]", 3000));
    assert(write(mfd, "0", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "[Repos]") != NULL);

    /* Open 8 more tabs (Ctrl+N x 8) to reach 10 tabs; all 10 (1..9, 0) must appear */
    for (int k = 0; k < 8; k++) {
        assert(write(mfd, "\x0e", 1) == 1);
        drain_pty(mfd, out, sizeof(out), 80);
    }
    assert(write(mfd, "\x0c", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "1:") != NULL);
    assert(strstr(out, "2:") != NULL);
    assert(strstr(out, "9:") != NULL);
    assert(strstr(out, "0:") != NULL);

    /* Focus sidebar, press '0' -> selects & focuses 10th tab ([Workbench]) */
    assert(write(mfd, "\0331", 2) == 2);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Repos]", 3000));
    assert(write(mfd, "0", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Workbench]", 3000));
    assert(strstr(out, "Git Graph | Repo: demo-repo") != NULL);

    /* Digits typed in search modal ('/1230') stay in prompt and don't switch tabs */
    assert(write(mfd, "/1230", 5) == 5);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Find: 1230", 3000));

    /* A bracketed paste lands in the prompt, lines joined by a space */
    static const char paste[] = "\033[200~qz\nx\033[201~";
    assert(write(mfd, paste, sizeof(paste) - 1) == (ssize_t)(sizeof(paste) - 1));
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Find: 1230qz x", 3000));
    assert(write(mfd, "\033", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 150);

    /* Pasted text outside a prompt never runs as commands: "q" would quit */
    static const char paste_q[] = "\033[200~q\033[201~";
    assert(write(mfd, paste_q, sizeof(paste_q) - 1) == (ssize_t)(sizeof(paste_q) - 1));
    drain_pty(mfd, out, sizeof(out), 200);
    assert(waitpid(pid, NULL, WNOHANG) == 0);

    /* Quit cleanly */
    assert(write(mfd, "\x11", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);

    int status = 0;
    waitpid(pid, &status, 0);
    close(mfd);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    free(f);
    free(repo);
    tam_fs_remove_tree(-100, ws_dir);
}

int main(int argc, char **argv)
{
    const char *bin = (argc > 1) ? argv[1] : "build/tam-knox";

    char tmp_tpl[] = "/tmp/knox-pty-XXXXXX";
    char *ws_dir = mkdtemp(tmp_tpl);
    assert(ws_dir != NULL);

    char *repo1 = tam_path_join(ws_dir, "demo-repo");
    assert(tam_fs_mkdir_p(repo1, 0755));
    run_git((const char *[]){"git", "-C", repo1, "init", "-b", "dev", NULL});
    run_git((const char *[]){"git", "-C", repo1, "config", "user.name", "Fred", NULL});
    run_git((const char *[]){"git", "-C", repo1, "config", "user.email", "fred@example.com", NULL});

    char *md_file = tam_path_join(repo1, "README.md");
    const char *md_content = "# Demo Repo\n\nWelcome to **tam-knox**.\n";
    assert(tam_fs_write_atomic(md_file, md_content, strlen(md_content), 0, 0644) == 0);
    run_git((const char *[]){"git", "-C", repo1, "add", "--", "README.md", NULL});
    run_git((const char *[]){"git", "-C", repo1, "commit", "-m", "Initial README", NULL});

    /* Dirty the repo so Changes list has an entry */
    const char *md_dirty = "# Demo Repo\n\nWelcome to **tam-knox** v0.1.0.\n";
    assert(tam_fs_write_atomic(md_file, md_dirty, strlen(md_dirty), 0, 0644) == 0);
    char *other_file = tam_path_join(repo1, "z-refresh.txt");
    const char other_initial[] = "Other before\nSecond line\nThird line\n";
    assert(tam_fs_write_atomic(other_file, other_initial, sizeof(other_initial) - 1,
                               0, 0644) == 0);

    /* Write a temporary keymap.ini to verify user keybinding overrides via TAM_KNOX_KEYMAP */
    char *km_file = tam_path_join(ws_dir, "keymap.ini");
    const char *km_ini = "[keymap]\nF5 = guidance\nF6 = fetch-all\n";
    assert(tam_fs_write_atomic(km_file, km_ini, strlen(km_ini), 0, 0644) == 0);

    int mfd = posix_openpt(O_RDWR | O_NOCTTY);
    assert(mfd >= 0);
    assert(grantpt(mfd) == 0);
    assert(unlockpt(mfd) == 0);
    char *sname = ptsname(mfd);
    assert(sname != NULL);

    struct winsize wsz = { .ws_row = 30, .ws_col = 110 };
    pid_t pid = fork();
    assert(pid >= 0);
    if (pid == 0) {
        close(mfd);
        setsid();
        int sfd = open(sname, O_RDWR);
        if (sfd < 0)
            _exit(127);
        ioctl(sfd, TIOCSCTTY, 0);
        ioctl(sfd, TIOCSWINSZ, &wsz);
        dup2(sfd, STDIN_FILENO);
        dup2(sfd, STDOUT_FILENO);
        dup2(sfd, STDERR_FILENO);
        if (sfd > 2)
            close(sfd);
        setenv("TERM", "xterm-256color", 1);
        setenv("TAM_KNOX_KEYMAP", km_file, 1);
        unsetenv("NO_COLOR");
        execl(bin, bin, ws_dir, (char *)NULL);
        _exit(127);
    }

    char out[65536];
    size_t n = drain_pty(mfd, out, sizeof(out), 800);
    assert(n > 0);
    assert(strstr(out, "tam-knox") != NULL);
    assert(strstr(out, "demo-repo") != NULL);
    assert(strstr(out, "Initial README") != NULL);

    /* 1. Focus Git Graph (Alt+3), then press Enter -> opens Commit Details split */
    assert(write(mfd, "\0333", 2) == 2);
    drain_pty(mfd, out, sizeof(out), 150);
    assert(write(mfd, "\r", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "Commit Details:") != NULL);

    /* Press Enter on the changed file in Commit Details -> opens Diff Viewer, then 'd' toggles Side-by-Side Diff */
    assert(write(mfd, "\r", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "Unified Diff") != NULL);

    assert(write(mfd, "d", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "Side-by-Side Diff") != NULL);

    /* Open Branch Modal (Alt+K) and close with Esc, then open Stash Modal (Alt+Z) and close with Esc */
    assert(write(mfd, "\033k", 2) == 2);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "Branches: demo-repo") != NULL);
    /* Centered modals (110x30 -> box 88x26 at x0=12, y0=3) draw a 1-row top/bottom
     * and 2-col left/right pure-black border (\033[48;5;16m) around the box. */
    assert(strstr(out, "\033[2;10H\033[48;5;16m") != NULL);
    assert(strstr(out, "\033[3;10H\033[48;5;16m  \033[0m") != NULL);
    assert(strstr(out, "\033[3;100H\033[48;5;16m  \033[0m") != NULL);
    assert(strstr(out, "\033[29;10H\033[48;5;16m") != NULL);
    assert(write(mfd, "\033", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 150);

    assert(write(mfd, "\033z", 2) == 2);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "Stashes: demo-repo") != NULL);
    assert(write(mfd, "\033", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 150);

    /* 2. Switch sidebar to Explorer (Alt+2), filter with '/', then clear with Esc */
    assert(write(mfd, "\0332", 2) == 2);
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "EXPLORER") != NULL);

    assert(write(mfd, "/readme\r", 8) == 8);
    drain_pty(mfd, out, sizeof(out), 200);
    assert(strstr(out, "filter: \"readme\"") != NULL);
    assert(strstr(out, "README.md") != NULL);

    assert(write(mfd, "\033", 1) == 1); /* Esc clears Explorer filter */
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "Cleared Explorer filter") != NULL);

    /* Expand demo-repo and open README.md */
    assert(write(mfd, "j\rj\r", 4) == 4);
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "Demo Repo") != NULL);

    /* 3. Toggle Raw Syntax mode ('R'), split vertically (Alt+V), test batch fetch (Alt+A),
     *    and test custom keymap.ini binding (F5 -> guidance), close, quit (Ctrl+Q) */
    assert(write(mfd, "R", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "Raw Syntax") != NULL);

    assert(write(mfd, "\033v", 2) == 2);
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "Split pane vertically") != NULL);

    assert(write(mfd, "\033a", 2) == 2); /* Alt+A runs multi-repo batch fetch */
    drain_pty(mfd, out, sizeof(out), 250);
    assert(strstr(out, "Fetched 0/1") != NULL);

    assert(write(mfd, "\033[15~", 5) == 5); /* F5 bound to guidance via keymap.ini */
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "Keybinding Guidance [Key] 1-") != NULL);
    const char *first_key = strstr(out, "cycle-branch-filter"); /* B */
    const char *next_key = strstr(out, "branch-modal");        /* c */
    assert(first_key && next_key && first_key < next_key);
    assert(has_guidance_columns(out, "B Alt+F", "cycle-branch-filter"));
    assert(strstr(out, "\033[2;10H\033[48;5;16m") != NULL);
    assert(strstr(out, "\033[3;10H\033[48;5;16m  \033[0m") != NULL);
    assert(strstr(out, "\033[3;100H\033[48;5;16m  \033[0m") != NULL);
    assert(strstr(out, "\033[29;10H\033[48;5;16m") != NULL);

    /* Switch to name order and back using the three guidance shortcuts. */
    assert(write(mfd, "\t", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Keybinding Guidance [Command] 1-", 3000));
    const char *branch = strstr(out, "branch-modal");
    const char *cancel = strstr(out, "cancel-mode");
    assert(branch && cancel && branch < cancel);
    assert(has_guidance_columns(out, "branch-modal", "c C Alt+K"));
    assert(has_guidance_columns(out, "find", "Ctrl+F /"));
    assert(strstr(out, "Ctrl+F / /") == NULL);
    assert(write(mfd, "\033[D", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Keybinding Guidance [Key] 1-", 3000));
    assert(write(mfd, "\033[C", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Keybinding Guidance [Command] 1-", 3000));

    /* Scroll to the contextual help, then switch order and check keymap placement. */
    assert(write(mfd, "\033[6~", 4) == 4); /* PageDown */
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "Keybinding Guidance [Command] 13-") != NULL);

    assert(write(mfd, "\033[F", 3) == 3); /* End jumps to bottom of guidance */
    drain_pty(mfd, out, sizeof(out), 150);
    assert(strstr(out, "(Guidance)") != NULL);
    assert(strstr(out, "Stash modal") != NULL);
    assert(strstr(out, "keymap.ini") != NULL);

    assert(write(mfd, "\033[H", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Keybinding Guidance [Command] 1-", 3000));
    assert(write(mfd, "\033[F", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "(Guidance)", 3000));
    assert(write(mfd, "\t", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Keybinding Guidance [Key] 1-", 3000));
    for (int page = 0; page < 5 && !strstr(out, "F6*"); page++) {
        assert(write(mfd, "\033[6~", 4) == 4);
        drain_pty(mfd, out, sizeof(out), 150);
    }
    const char *f5 = strstr(out, "F5*");
    const char *f6 = strstr(out, "F6*");
    const char *tabs = strstr(out, "tab-1..tab-0");
    const char *escape = strstr(out, "cancel-mode");
    assert(tabs && escape && f5 && f6 && tabs < escape && escape < f5 && f5 < f6);

    /* The compact layout also puts the selected sort field first. */
    struct winsize narrow = { .ws_row = 30, .ws_col = 52 };
    assert(ioctl(mfd, TIOCSWINSZ, &narrow) == 0);
    assert(write(mfd, "\t", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "  branch-modal  c C Alt+K", 3000));
    assert(strstr(out, "    Checkout or create a branch") != NULL);
    assert(write(mfd, "\033[D", 3) == 3);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "  B Alt+F  cycle-branch-filter", 3000));
    assert(ioctl(mfd, TIOCSWINSZ, &wsz) == 0);
    drain_pty(mfd, out, sizeof(out), 150);

    /* Leave the split README tab open and open a second file. */
    const char open_other[] = "g\033" "2/z-refresh\rjj\r";
    assert(write(mfd, open_other, sizeof(open_other) - 1) == (ssize_t)(sizeof(open_other) - 1));
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Other before", 3000));
    assert(write(mfd, "\033[F", 3) == 3); /* Move past the line count of the shorter replacement. */
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Line 3/3", 3000));
    assert(tam_fs_write_atomic(md_file, "Split fresh\n", 12, 0, 0644) == 0);
    assert(tam_fs_write_atomic(other_file, "Other fresh", 11, 0, 0644) == 0);
    assert(write(mfd, "u", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Other fresh", 3000));
    assert(strstr(out, "Line 1/1") != NULL);
    assert(strstr(out, "Refreshed 1 repositories and 3 file views") != NULL);
    assert(write(mfd, "3", 1) == 1); /* Show the inactive README split. */
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Split fresh", 3000));
    const char *first_split = strstr(out, "Split fresh");
    assert(first_split && strstr(first_split + strlen("Split fresh"), "Split fresh"));
    assert(write(mfd, "\033b", 2) == 2); /* Widen the split headers. */
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Raw Syntax", 3000));
    assert(write(mfd, "R", 1) == 1);
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Rendered [R]", 3000));

    assert(unlink(md_file) == 0);
    assert(write(mfd, "\x15", 1) == 1); /* Ctrl+U updates the same buffers. */
    assert(wait_for_pty_text(mfd, out, sizeof(out), "[Stale]", 3000));
    assert(strstr(out, "Split fresh") != NULL);
    assert(strstr(out, "2 stale") != NULL);
    assert(tam_fs_write_atomic(md_file, "Recovered\n", 10, 0, 0644) == 0);
    const char palette_update[] = "\x05" "update\r";
    assert(write(mfd, palette_update, sizeof(palette_update) - 1) ==
           (ssize_t)(sizeof(palette_update) - 1));
    assert(wait_for_pty_text(mfd, out, sizeof(out), "Recovered", 3000));
    assert(strstr(out, "[Stale]") == NULL);
    assert(strstr(out, "Rendered [R]") != NULL);

    assert(write(mfd, "\x11", 1) == 1);
    drain_pty(mfd, out, sizeof(out), 200);

    int status = 0;
    waitpid(pid, &status, 0);
    close(mfd);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    free(km_file);
    free(other_file);
    free(md_file);
    free(repo1);
    tam_fs_remove_tree(-100, ws_dir);

    test_pty_repo_sync(bin);
    test_pty_explore_repo(bin);
    test_pty_sidebar_repo_fit(bin);
    test_pty_tab_number_select(bin);

    /* End-to-end check: Working Tree Diff word-wraps long lines in Unified
     * and Side-by-Side modes, and 'w' toggles wrapping off and on. */
    {
        char wrap_tpl[] = "/tmp/knox-pty-wrap-XXXXXX";
        char *wrap_ws = mkdtemp(wrap_tpl);
        assert(wrap_ws != NULL);
        char *wrepo = tam_path_join(wrap_ws, "r");
        assert(tam_fs_mkdir_p(wrepo, 0755));
        run_git((const char *[]){"git", "-C", wrepo, "init", "-b", "dev", NULL});
        run_git((const char *[]){"git", "-C", wrepo, "config", "user.name", "Fred", NULL});
        run_git((const char *[]){"git", "-C", wrepo, "config", "user.email", "fred@example.com", NULL});

        char *wfile = tam_path_join(wrepo, "prose.html");
        const char *v1 = "<p>Initial short line.</p>\n";
        assert(tam_fs_write_atomic(wfile, v1, strlen(v1), 0, 0644) == 0);
        run_git((const char *[]){"git", "-C", wrepo, "add", "--", "prose.html", NULL});
        run_git((const char *[]){"git", "-C", wrepo, "commit", "-m", "init", NULL});

        const char *v2 =
            "<p>START_MARKER_ALPHA This path follows a piece of copied text from a keystroke to the program that holds it and then into the ring and ends with END_MARKER_OMEGA.</p>\n";
        assert(tam_fs_write_atomic(wfile, v2, strlen(v2), 0, 0644) == 0);

        int wmfd = posix_openpt(O_RDWR | O_NOCTTY);
        assert(wmfd >= 0);
        assert(grantpt(wmfd) == 0);
        assert(unlockpt(wmfd) == 0);
        char *wsname = ptsname(wmfd);
        assert(wsname != NULL);

        struct winsize wwsz = { .ws_row = 28, .ws_col = 140 };
        pid_t wpid = fork();
        assert(wpid >= 0);
        if (wpid == 0) {
            close(wmfd);
            setsid();
            int wsfd = open(wsname, O_RDWR);
            if (wsfd < 0)
                _exit(127);
            ioctl(wsfd, TIOCSCTTY, 0);
            ioctl(wsfd, TIOCSWINSZ, &wwsz);
            dup2(wsfd, STDIN_FILENO);
            dup2(wsfd, STDOUT_FILENO);
            dup2(wsfd, STDERR_FILENO);
            if (wsfd > 2)
                close(wsfd);
            setenv("TERM", "xterm-256color", 1);
            unsetenv("TAM_KNOX_KEYMAP");
            execl(bin, bin, wrap_ws, (char *)NULL);
            _exit(127);
        }

        char wout[65536];
        assert(wait_for_pty_text(wmfd, wout, sizeof(wout), "prose.html", 3000));

        /* Tab -> Changes, Enter -> open Working Tree Diff (wrapped by default) */
        assert(write(wmfd, "\t\r", 2) == 2);
        assert(wait_for_pty_text(wmfd, wout, sizeof(wout), "Unified Diff [d/R]", 3000));
        assert(strstr(wout, "Wrap [w]") != NULL);
        assert(strstr(wout, "START_MARKER_ALPHA") != NULL);
        assert(strstr(wout, "END_MARKER_OMEGA") != NULL);

        /* 'w' disables wrap: tail is now clipped off the right edge */
        assert(write(wmfd, "w", 1) == 1);
        assert(wait_for_pty_text(wmfd, wout, sizeof(wout), "Word wrap disabled", 3000));
        assert(strstr(wout, "START_MARKER_ALPHA") != NULL);
        assert(strstr(wout, "END_MARKER_OMEGA") == NULL);

        /* 'w' re-enables wrap: tail is visible again */
        assert(write(wmfd, "w", 1) == 1);
        assert(wait_for_pty_text(wmfd, wout, sizeof(wout), "Word wrap enabled", 3000));
        assert(strstr(wout, "END_MARKER_OMEGA") != NULL);

        /* 'd' switches to Side-by-Side Diff with wrap still active */
        assert(write(wmfd, "d", 1) == 1);
        assert(wait_for_pty_text(wmfd, wout, sizeof(wout), "Side-by-Side Diff [d/R]", 3000));
        assert(strstr(wout, "Wrap [w]") != NULL);
        assert(strstr(wout, "START_MARKER_ALPHA") != NULL);
        assert(strstr(wout, "END_MARKER_OMEGA") != NULL);

        assert(write(wmfd, "\x11", 1) == 1);
        drain_pty(wmfd, wout, sizeof(wout), 200);
        int wstatus = 0;
        waitpid(wpid, &wstatus, 0);
        close(wmfd);
        assert(WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0);

        free(wfile);
        free(wrepo);
        tam_fs_remove_tree(-100, wrap_ws);
    }

    printf("test-pty: all interactive TUI checks passed\n");
    return 0;
}
