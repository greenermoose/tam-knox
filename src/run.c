/* The terminal: open it, feed what it sends to the workbench, close it. */
#include "ui.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void reload_keys(knox_app_t *app, tam_tui_actions_t *actions)
{
    char err[256];
    if (tam_tui_actions_reload(actions, err, sizeof(err)) < 0)
        app_fail(app, "%s", err[0] ? err : strerror(errno));
    else
        app_say(app, "Keys reloaded");
}

/* One event, then the screen it leaves, before any more input: clicks and
 * questions are read against what is shown. */
static void handle(knox_app_t *app, tam_tui_actions_t *actions,
                   const tam_tui_event_t *ev)
{
    if (ev->type == TAM_TUI_EVENT_ACTION &&
        strcmp(ev->action, "reload-keys") == 0)
        reload_keys(app, actions);
    else
        knox_ui_event(app, ev);
    if (app->running)
        (void)knox_ui_draw(app);
}

static int run(knox_app_t *app, tam_tty_t *tty, tam_tui_actions_t *actions,
               int keys_fd)
{
    unsigned char buf[512];
    tam_tui_event_t ev;
    while (app->running) {
        /* 50 ms tells a lone Escape from the start of a key's sequence. */
        int timeout = tam_tui_waiting(app->tui) ? 50 : -1;
        int n = tam_tty_read(tty, buf, sizeof(buf), timeout);
        if (n == 0) {
            while (timeout > 0 && app->running && tam_tui_timeout(app->tui, &ev) == 1)
                handle(app, actions, &ev);
            continue;
        }
        if (n == TAM_TTY_EOF)
            break;
        if (n == TAM_TTY_WOKEN) {
            if (tam_tui_keys_signaled(actions, keys_fd)) {
                reload_keys(app, actions);
                (void)knox_ui_draw(app);
            }
            continue;
        }
        if (n == TAM_TTY_RESIZED) {
            int rows, cols;
            (void)tam_tty_size(tty, &rows, &cols);
            (void)tam_tui_resize(app->tui, rows, cols);
            (void)knox_ui_draw(app);
            continue;
        }
        if (n < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "tam-knox: terminal read: %s\n", strerror(errno));
            return 1;
        }
        for (size_t off = 0; off < (size_t)n && app->running;) {
            int took = tam_tui_feed(app->tui, buf + off, (size_t)n - off);
            if (took <= 0)
                break;
            off += (size_t)took;
            while (app->running && tam_tui_next(app->tui, &ev) == 1)
                handle(app, actions, &ev);
        }
    }
    return 0;
}

static tam_tui_colors_t color_set(knox_options_t opts)
{
    if (!opts.color)
        return TAM_TUI_COLORS_NONE;
    if (!opts.force_color)
        return TAM_TUI_COLORS_AUTO;
    return opts.linux_vt ? TAM_TUI_COLORS_8 : TAM_TUI_COLORS_256;
}

/* The keys in effect, with the first problem in the user's files in err. */
static tam_tui_actions_t *load_keys(knox_keymap_t *km, char *err, size_t cap)
{
    knox_keymap_init(km);
    knox_keymap_load_default(km);
    tam_tui_actions_t *actions = knox_actions_new(km, true, err, cap);
    if (actions && !err[0] && km->warning_count > 0)
        snprintf(err, cap, "%s", km->last_warning);
    if (!actions)
        fprintf(stderr, "tam-knox: %s\n", err);
    return actions;
}

int knox_print_binds(void)
{
    knox_keymap_t km;
    char err[256] = "";
    tam_tui_actions_t *actions = load_keys(&km, err, sizeof(err));
    int status = 1;
    if (actions) {
        if (err[0])
            fprintf(stderr, "tam-knox: %s\n", err);
        status = knox_binds_print(actions, stdout) < 0 || fflush(stdout) != 0;
    }
    tam_tui_actions_free(actions);
    knox_keymap_free(&km);
    return status;
}

int knox_run_workbench(const char *workspace_dir, knox_options_t opts)
{
    knox_keymap_t km;
    char err[256] = "";
    tam_tui_actions_t *actions = load_keys(&km, err, sizeof(err));
    if (!actions) {
        knox_keymap_free(&km);
        return 1;
    }

    tam_tty_t tty;
    tam_tui_t *tui = NULL;
    if (tam_tty_open(&tty, STDIN_FILENO, STDOUT_FILENO) == 0 && tty.interactive) {
        (void)tam_tty_watch_resize(&tty);
        const tam_tui_options_t options = {
            .tty = &tty,
            .colors = color_set(opts),
            .chars = opts.ascii_text ? TAM_TUI_CHARS_ASCII : TAM_TUI_CHARS_UNICODE,
        };
        tui = tam_tui_open(&options);
        tam_tui_guide_context(tui, "Your repositories",
            "Move to a repository and open it. Ctrl+E lists every command.");
    }
    if (!tui) {
        fprintf(stderr, "tam-knox: standard input and output must be a terminal\n");
        tam_tui_actions_free(actions);
        knox_keymap_free(&km);
        return 1;
    }

    static knox_app_t app;
    knox_app_init(&app, tui, &tty, actions, opts, workspace_dir);
    if (err[0])
        app_fail(&app, "%s", err);
    int keys_fd = tam_tui_keys_watch(actions);
    tam_tty_watch_fd(&tty, keys_fd);
    (void)knox_ui_draw(&app);
    int status = run(&app, &tty, actions, keys_fd);
    tam_tty_watch_fd(&tty, -1);
    if (keys_fd >= 0)
        close(keys_fd);

    knox_app_free(&app);
    tam_tui_close(tui);
    tam_tui_actions_free(actions);
    knox_keymap_free(&km);
    return status;
}
