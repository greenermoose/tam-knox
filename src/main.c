#include "knox.h"

#include <tam_ui.h>
#include <tam_uni.h>
#include <tam.h>
#if TAM_VERSION_MAJOR == 0 && TAM_VERSION_MINOR < 64
#error "tam-knox needs libtam 0.64.0 or later"
#endif

#include <langinfo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static void print_usage(FILE *out)
{
    fprintf(out,
        "Usage: tam-knox [options] [directory]\n"
        "\n"
        "Multi-repository Git workbench, commit graph, explorer, and file viewer.\n"
        "Typed in tam-last, it opens a window. Use --tui for text in the terminal,\n"
        "--gui for a window anywhere, or set tam-knox = tui in\n"
        "~/.config/tamlinux/interface.ini.\n"
        "\n"
        "Options:\n"
        "  -s, --status        Print multi-repository status table and exit\n"
        "  -g, --graph [N]     Print commit graph for repository and exit\n"
        "  -a, --ascii         Use ASCII characters only\n"
        "      --gui           Open a window\n"
        "      --tui           Use the terminal interface\n"
        "      --binds         Print the keys in effect, tab-separated, and exit\n"
        "      --color         Force ANSI color output\n"
        "      --no-color      Disable ANSI color output\n"
        "  -v, --version       Print version and exit\n"
        "  -h, --help          Print this help and exit\n");
}

int main(int argc, char **argv)
{
    tam_locale_init();
    bool mode_status = false;
    bool mode_graph = false;
    size_t graph_limit = 30;
    int color_opt = 0; /* 0 = auto, 1 = always, -1 = never */
    bool force_ascii = false;
    tam_ui_t ui_ask = TAM_UI_AUTO;
    const char *target_dir = ".";

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(arg, "-v") == 0 || strcmp(arg, "--version") == 0) {
            printf("tam-knox %s\n", KNOX_VERSION);
            return 0;
        } else if (strcmp(arg, "--binds") == 0) {
            return knox_print_binds();
        } else if (strcmp(arg, "-s") == 0 || strcmp(arg, "--status") == 0) {
            mode_status = true;
        } else if (strcmp(arg, "-g") == 0 || strcmp(arg, "--graph") == 0) {
            mode_graph = true;
            /* An optional commit limit follows when it is a whole number. */
            uint64_t lim = 0;
            if (i + 1 < argc &&
                tam_parse_u64(argv[i + 1], strlen(argv[i + 1]), 10, 0, &lim) == 0 &&
                lim > 0 && lim <= SIZE_MAX) {
                graph_limit = (size_t)lim;
                i++;
            }
        } else if (strcmp(arg, "-a") == 0 || strcmp(arg, "--ascii") == 0) {
            force_ascii = true;
        } else if (strcmp(arg, "--color") == 0 || strcmp(arg, "--color=always") == 0) {
            color_opt = 1;
        } else if (strcmp(arg, "--no-color") == 0 || strcmp(arg, "--color=never") == 0) {
            color_opt = -1;
        } else if (tam_ui_option(arg, &ui_ask)) {
            /* --gui or --tui recorded in ui_ask */
        } else if (strcmp(arg, "--") == 0) {
            if (i + 1 < argc)
                target_dir = argv[++i];
            break;
        } else if (arg[0] == '-') {
            fprintf(stderr, "tam-knox: unknown option: %s\n", arg);
            print_usage(stderr);
            return 2;
        } else {
            target_dir = arg;
        }
    }

    const char *term = getenv("TERM");
    bool linux_vt = (term && strcmp(term, "linux") == 0);
    bool dumb = (!term || strcmp(term, "dumb") == 0);
    bool ascii_text = force_ascii || dumb ||
                      strcmp(nl_langinfo(CODESET), "UTF-8") != 0;
    bool no_color_env = (getenv("NO_COLOR") != NULL);

    bool use_color;
    if (color_opt == 1)
        use_color = true;
    else if (color_opt == -1 || no_color_env || dumb)
        use_color = false;
    else
        use_color = isatty(STDOUT_FILENO);

    knox_options_t opts = {
        .ascii = ascii_text || linux_vt,
        .ascii_text = ascii_text,
        .color = use_color,
        .force_color = color_opt == 1,
        .linux_vt = linux_vt
    };

    if (mode_status)
        return knox_print_status_table(target_dir, opts);
    if (mode_graph)
        return knox_print_repo_graph(target_dir, graph_limit, opts);

    bool in_tty = isatty(STDIN_FILENO) != 0;
    bool out_tty = isatty(STDOUT_FILENO) != 0;
    const tam_ui_where_t where = {
        .program = "tam-knox",
        .ask = ui_ask,
        .in_tty = in_tty,
        .out_tty = out_tty,
    };
    char problem[256] = "";
    tam_ui_t chosen = tam_ui_choose(&where, NULL, problem, sizeof(problem));
    if (problem[0] != '\0')
        fprintf(stderr, "tam-knox: %s\n", problem);

    if (chosen == TAM_UI_GUI) {
        char why[256] = "";
        int rc = knox_window_run(target_dir, opts, why, sizeof(why));
        if (rc != KNOX_WINDOW_NONE)
            return rc == 0 ? 0 : 1;
        if (!in_tty || !out_tty) {
            fprintf(stderr, "tam-knox: cannot open a window: %s\n", why);
            return 1;
        }
        fprintf(stderr, "tam-knox: no window: %s\n", why);
    }

    return knox_run_workbench(target_dir, opts);
}
