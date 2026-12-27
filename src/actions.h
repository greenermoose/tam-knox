/* What the actions share: actions.c moves around and opens things,
 * git_actions.c changes repositories and asks first where it must. */
#ifndef KNOX_ACTIONS_H
#define KNOX_ACTIONS_H

#include "ui.h"

typedef struct {
    const char *id;
    void (*run)(knox_app_t *app);
} knox_action_t;

extern const knox_action_t KNOX_GIT_ACTIONS[];
extern const size_t KNOX_GIT_ACTION_COUNT;

/* A prompt on the bottom row; its answer comes back for `ask`. */
void app_ask(knox_app_t *app, knox_ask_t ask, const char *label,
             const char *initial, const char *submit);
/* The answer to a Git question: a typed line, or yes. */
void git_submit(knox_app_t *app, knox_ask_t ask, const char *text);
void git_answer(knox_app_t *app, knox_ask_t ask, bool yes);

void act_stage(knox_app_t *app);
/* Enter in the list of branches or stashes. */
void act_check_out(knox_app_t *app);
void act_show_stash(knox_app_t *app);

#endif
