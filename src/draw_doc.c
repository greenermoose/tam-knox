#include "draw.h"

#include <string.h>

#define TAB_COLS 4 /* as knox_viewer_ensure_wrapped counts them */

/* Write a piece of a line, a tab as four blanks. */
static void put_text(knox_pen_t *pen, const char *text, size_t len, int role)
{
    while (len > 0) {
        const char *tab = memchr(text, '\t', len);
        size_t part = tab ? (size_t)(tab - text) : len;
        if (part > 0)
            pen_put(pen, text, part, role);
        if (!tab)
            return;
        pen_put(pen, "    ", TAB_COLS, role);
        text += part + 1;
        len -= part + 1;
    }
}

/* Bytes of a line that `cols` columns of sideways scrolling hide. */
static size_t hidden_bytes(const char *text, size_t len, int cols)
{
    size_t at = 0;
    while (at < len && cols > 0) {
        uint32_t cp = 0;
        size_t n = tam_utf8_decode(text + at, len - at, &cp);
        cols -= cp == '\t' ? TAB_COLS : tam_uni_width(cp);
        at += n > 0 ? n : 1;
    }
    /* What combines with a hidden character goes with it. */
    while (at < len) {
        uint32_t cp = 0;
        size_t n = tam_utf8_decode(text + at, len - at, &cp);
        if (n == 0 || cp == '\t' || tam_uni_width(cp) != 0)
            break;
        at += n;
    }
    return at;
}

static int token_role(uint8_t token)
{
    switch ((knox_token_kind_t)token) {
    case KNOX_TOK_KEYWORD:   return ROLE_MAGENTA;
    case KNOX_TOK_TYPE:
    case KNOX_TOK_HEADING:
    case KNOX_TOK_KEY:
    case KNOX_TOK_DIFF_HUNK: return ROLE_CYAN;
    case KNOX_TOK_STRING:    return ROLE_STRING;
    case KNOX_TOK_NUMBER:
    case KNOX_TOK_DIFF_HDR:  return ROLE_YELLOW;
    case KNOX_TOK_COMMENT:   return TAM_TUI_ROLE_DIM;
    case KNOX_TOK_PREPROC:   return ROLE_BLUE;
    case KNOX_TOK_DIFF_ADD:  return ROLE_GREEN;
    case KNOX_TOK_DIFF_DEL:  return ROLE_RED;
    default:                 return TAM_TUI_ROLE_TEXT;
    }
}

static int render_role(unsigned char style)
{
    switch (style) {
    case TAM_RENDER_STYLE_H1:        return ROLE_H1;
    case TAM_RENDER_STYLE_H2:
    case TAM_RENDER_STYLE_TABLE_HDR:
    case TAM_RENDER_STYLE_NODE:      return ROLE_CYAN;
    case TAM_RENDER_STYLE_H3:        return ROLE_BLUE;
    case TAM_RENDER_STYLE_BOLD:      return ROLE_BOLD;
    case TAM_RENDER_STYLE_CODE:
    case TAM_RENDER_STYLE_EDGE:      return ROLE_YELLOW;
    case TAM_RENDER_STYLE_LINK:
    case TAM_RENDER_STYLE_LINK_CUR:  return ROLE_LINK;
    case TAM_RENDER_STYLE_QUOTE:     return ROLE_STRING;
    case TAM_RENDER_STYLE_LINK_URL:
    case TAM_RENDER_STYLE_RULE:      return TAM_TUI_ROLE_DIM;
    default:                         return TAM_TUI_ROLE_TEXT;
    }
}

/* One rendered line: the styled spans are in order and do not overlap. */
static void draw_rendered(knox_pen_t *pen, const knox_viewer_doc_t *doc,
                          size_t line)
{
    size_t at = doc->rend_offsets[line], end = at + doc->rend_lengths[line];
    const char *text = doc->rendered_buf.data ? doc->rendered_buf.data : "";
    const struct tam_render_styles *st = &doc->rendered_buf.styles;
    for (size_t i = 0; i < st->count && at < end; i++) {
        size_t from = (size_t)st->spans[i].start, to = (size_t)st->spans[i].end;
        if (to <= at)
            continue;
        if (from >= end)
            break;
        if (from > at) {
            put_text(pen, text + at, from - at, TAM_TUI_ROLE_TEXT);
            at = from;
        }
        if (to > end)
            to = end;
        put_text(pen, text + at, to - at, render_role(st->spans[i].style));
        at = to;
    }
    if (at < end)
        put_text(pen, text + at, end - at, TAM_TUI_ROLE_TEXT);
}

static void draw_source(knox_pen_t *pen, const knox_viewer_doc_t *doc,
                        const knox_wrap_row_t *wr, size_t line)
{
    bool first = !wr || wr->sub_row == 0;
    if (doc->kind == KNOX_DOC_FILE && first)
        pen_printf(pen, TAM_TUI_ROLE_DIM, "%4zu ", line + 1);
    else
        pen_put(pen, "     ", doc->kind == KNOX_DOC_FILE ? 5 : first ? 1 : 2,
                TAM_TUI_ROLE_TEXT);

    const char *text = doc->raw_text + doc->line_offsets[line];
    size_t len = doc->line_lengths[line];
    size_t at = wr ? wr->byte_off - doc->line_offsets[line]
                   : hidden_bytes(text, len, doc->left_col);
    size_t end = wr ? at + wr->byte_len : len;

    uint8_t tokens[4096];
    size_t known = len < sizeof(tokens) ? len : sizeof(tokens);
    memset(tokens, 0, known);
    knox_syntax_highlight_line(doc->lang, doc->line_states
                               ? (knox_lex_state_t)doc->line_states[line]
                               : KNOX_LEX_NORMAL, text, known, tokens);
    if (doc->lang == KNOX_LANG_DIFF && known > 0)
        known = 1; /* the first byte colors the line */
    while (at < end) {
        size_t to;
        uint8_t token;
        if (doc->lang == KNOX_LANG_DIFF) {
            token = known ? tokens[0] : KNOX_TOK_NORMAL;
            to = end;
        } else {
            token = at < known ? tokens[at] : KNOX_TOK_NORMAL;
            for (to = at + 1; to < end; to++)
                if ((to < known ? tokens[to] : KNOX_TOK_NORMAL) != token)
                    break;
        }
        put_text(pen, text + at, to - at, token_role(token));
        at = to;
    }
}

/* One side of a side by side diff. */
static void draw_side(knox_pen_t *row, int col, int width,
                      const knox_viewer_doc_t *doc, int lineno, bool changed,
                      char mark, int role, size_t off, size_t len, bool first)
{
    knox_pen_t pen = *row;
    pen.at.col += col;
    pen.at.cols = width;
    pen.col = 0;
    if (changed && pen.forced < 0) {
        pen.paint->fill(pen.paint->ctx, (tam_tui_rect_t){pen.at.row + pen.row,
                        pen.at.col, 1, width}, role);
        pen.forced = role;
    }
    if (lineno <= 0)
        return;
    if (first)
        pen_printf(&pen, TAM_TUI_ROLE_DIM, "%4d%c", lineno, changed ? mark : ' ');
    else
        pen_put(&pen, "     ", 5, TAM_TUI_ROLE_TEXT);
    put_text(&pen, doc->raw_text + off, len, TAM_TUI_ROLE_TEXT);
}

static void draw_side_by_side(knox_pen_t *pen, const knox_viewer_doc_t *doc,
                              const knox_wrap_row_t *wr, size_t line)
{
    const knox_sbs_row_t *sr = &doc->sbs_rows[line];
    bool first = !wr || wr->sub_row == 0;
    if (sr->kind == KNOX_SBS_HEADER || sr->kind == KNOX_SBS_HUNK) {
        int role = sr->kind == KNOX_SBS_HUNK ? ROLE_HUNK : ROLE_YELLOW;
        pen_put(pen, "  ", first ? 1 : 2, role);
        put_text(pen, doc->raw_text + (wr ? wr->byte_off : sr->old_off),
                 wr ? wr->byte_len : sr->old_len, role);
        return;
    }

    /* The same widths as knox_viewer_ensure_wrapped. */
    int width = pen->at.cols - pen->col;
    int left = (width - 1) / 2 < 10 ? 10 : (width - 1) / 2;
    int right = width - 1 - left < 10 ? 10 : width - 1 - left;
    size_t old_off = wr ? wr->old_off : sr->old_off;
    size_t old_len = wr ? wr->old_len : sr->old_len;
    size_t new_off = wr ? wr->new_off : sr->new_off;
    size_t new_len = wr ? wr->new_len : sr->new_len;
    if (!wr) {
        size_t skip = hidden_bytes(doc->raw_text + old_off, old_len, doc->left_col);
        old_off += skip;
        old_len -= skip;
        skip = hidden_bytes(doc->raw_text + new_off, new_len, doc->left_col);
        new_off += skip;
        new_len -= skip;
    }
    draw_side(pen, pen->col, left, doc, sr->old_lineno, sr->old_changed, '-',
              ROLE_DELETED, old_off, old_len, first);
    draw_side(pen, pen->col + left + 1, right, doc, sr->new_lineno,
              sr->new_changed, '+', ROLE_ADDED, new_off, new_len, first);
    pen->col += left;
    pen_put(pen, pen->app->opts.ascii ? "|" : "\xe2\x94\x82", TAM_TUI_NUL,
            TAM_TUI_ROLE_BORDER);
}

static void draw_line(void *pen_ptr, const void *data, size_t index)
{
    knox_pen_t *pen = pen_ptr;
    const knox_viewer_doc_t *doc = data;
    const knox_wrap_row_t *wr = doc_wrapped(doc) ? &doc->wrap_rows[index] : NULL;
    size_t line = wr ? wr->logical_idx : index;
    if (doc->render_mode)
        draw_rendered(pen, doc, line);
    else if (doc->kind == KNOX_DOC_DIFF && doc->side_by_side)
        draw_side_by_side(pen, doc, wr, line);
    else
        draw_source(pen, doc, wr, line);
}

/* Render and wrap for this width, and keep the same line chosen. */
static void lay_out(knox_app_t *app, knox_pane_t *pane, int cols)
{
    knox_viewer_doc_t *doc = &pane->doc;
    bool moved = pane->show_line || pane->cols != cols;
    pane->cols = cols;
    pane->show_line = false;
    if (doc->render_mode &&
        knox_viewer_ensure_rendered(doc, cols, app->opts.ascii) != 0)
        doc->render_mode = false;
    if (doc->kind == KNOX_DOC_DIFF && doc->side_by_side)
        (void)knox_viewer_build_sbs(doc);
    if (doc->wrap_lines && !doc->render_mode)
        (void)knox_viewer_ensure_wrapped(doc, cols);
    if (moved)
        pane->list.current = doc_row_of(doc, doc->cursor_line);
    tam_tui_list_set(&pane->list, doc_rows(doc), pane->list.current);
    doc->cursor_line = doc_line_of(doc, pane->list.current);
}

tam_tui_rect_t draw_doc(knox_app_t *app, const knox_paint_t *paint,
                        knox_pane_t *pane, tam_tui_rect_t area, bool focused)
{
    knox_viewer_doc_t *doc = &pane->doc;
    lay_out(app, pane, area.cols > 2 ? area.cols - 2 : 1);

    const char *mode = doc->kind == KNOX_DOC_DIFF
        ? (doc->side_by_side ? "Side-by-side diff" : "Unified diff")
        : (doc->render_mode ? "Rendered" : knox_syntax_lang_name(doc->lang));
    size_t lines = doc_lines(doc);
    tam_tui_rect_t body = draw_header(app, paint, area, focused,
        "%s%s | %s%s | Line %zu/%zu", pane->file_stale ? "[Stale] " : "",
        doc->breadcrumb ? doc->breadcrumb : doc->title ? doc->title : "File",
        mode, doc_wrapped(doc) ? ", wrapped" : "",
        lines ? doc->cursor_line + 1 : 0, lines);
    const knox_rows_t rows = {
        .count = doc_rows(doc), .data = doc, .draw = draw_line
    };
    draw_rows(app, paint, body, &pane->list, &rows, focused);
    return body;
}
