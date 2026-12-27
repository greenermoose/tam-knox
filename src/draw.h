/* Writing colored text along one row of a list or header. */
#ifndef KNOX_DRAW_H
#define KNOX_DRAW_H

#include "ui.h"

typedef struct {
    knox_app_t    *app;
    tam_tui_rect_t at;
    int            row, col;
    int            forced; /* one role for the whole row, or -1 */
} knox_pen_t;

/* Text cut at the edge ends in a mark, and nothing is written after it. */
void pen_put(knox_pen_t *pen, const char *text, size_t len, int role);
void pen_printf(knox_pen_t *pen, int role, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));
/* A column of its own width. */
void pen_field(knox_pen_t *pen, int width, const char *text, int role);

/* The header row of an area, in a color that shows whether it has the keys.
 * Returns the area below it. */
tam_tui_rect_t draw_header(knox_app_t *app, tam_tui_rect_t area, bool focused,
                           const char *fmt, ...)
    __attribute__((format(printf, 4, 5)));

typedef struct {
    size_t      count;
    const void *data;
    /* Tree signs and marks; may be NULL. */
    void (*row)(knox_app_t *app, const void *data, size_t index,
                tam_tui_row_t *out);
    void (*draw)(knox_pen_t *pen, const void *data, size_t index);
} knox_rows_t;

/* A list whose rows are written with a pen, so that they can have several
 * colors. The current row has one. */
void draw_rows(knox_app_t *app, tam_tui_rect_t area, tam_tui_list_t *list,
               const knox_rows_t *rows, bool focused);

/* draw_doc.c: a file or diff, with its header. */
void draw_doc(knox_app_t *app, knox_pane_t *pane, tam_tui_rect_t area,
              bool focused);

#endif
