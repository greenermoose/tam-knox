/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tam-knox window face on tam-atom: shares knox_app_t and draw.c/draw_doc.c
 * with the terminal face while presenting the standard window header,
 * clickable tabs, inline confirmation/find bars, Commands menu, Guide, and
 * status bar.
 */
#ifndef KNOX_WINDOW_H
#define KNOX_WINDOW_H

#include "draw.h"

#include <atom/atom.h>
#include <atom/bars.h>
#include <atom/grid.h>
#include <atom/ui.h>

struct knox_window {
    atom_widget       *win;
    atom_widget       *header;
    atom_widget       *tabs;
    atom_widget       *tab_row[MAX_TABS + 2];
    size_t             tab_row_count;
    atom_widget       *grid;
    atom_widget       *question;
    atom_widget       *question_text;
    atom_widget       *yes_btn;
    atom_widget       *no_btn;
    atom_widget       *bar;
    atom_widget       *status;

    knox_keymap_t      km;
    tam_tui_actions_t *actions;
    knox_app_t         app;
    tam_tui_press_t    press;

    knox_hit_t         hits[KNOX_MAX_HITS];
    size_t             hit_count;
    bool               hits_valid;

    int                keys_fd;
    bool               over;
    bool               menu_wanted;
    bool               want_prompt;
    knox_ask_t         prompt_ask;
    char               prompt_label[128];
    char               prompt_initial[128];
    char               hints[256];
    char               shown_tabs[2048];
    char               last_view[32];

    /* Optional clipboard hook for offscreen tests. */
    void             (*test_copy)(void *ctx, const char *text, size_t len);
    void              *test_copy_ctx;
};

bool knox_window_open(struct knox_window *w, atom_widget *win,
                      const char *workspace_dir, knox_options_t opts);
void knox_window_close(struct knox_window *w);
bool knox_window_key(struct knox_window *w, const tam_key_event_t *key);
void knox_window_action(struct knox_window *w, const char *id);

#endif /* KNOX_WINDOW_H */
