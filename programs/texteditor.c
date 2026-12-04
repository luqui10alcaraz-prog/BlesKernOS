#include "../sdk/include/bleskernos_theme.h"
#include "../kernel/include/api.h"
#include "../sdk/include/bleskernos_print.h"
#include <string.h>

#define EDIT_CAPACITY      4096
#define EDIT_LINE_HEIGHT     10
#define EDIT_CHAR_ADVANCE     7
#define EDIT_TEXT_PAD_X       4
#define EDIT_TEXT_PAD_Y       4
#define EDIT_TOOLBAR_H       28

typedef struct {
    gui_rect_t text_rect;
    gui_rect_t scroll_rect;
    gui_rect_t status_rect;
    int text_x;
    int text_y;
    int visible_rows;
    int visible_cols;
} editor_layout_t;

typedef struct {
    gui_desktop_t *desktop;
    gui_window_t *window;
    char path[VFS_MAX_PATH];
    char *text;
    uint32_t length;
    uint32_t cursor;
    uint32_t selection_anchor;
    int scroll_row;
    gui_scrollbar_drag_t scrollbar_drag;
    bool mouse_selecting;
    uint32_t toolbar_ids[4];
    char status[48];
} editor_state_t;

static editor_state_t *g_editor;
static void editor_main(void *argument);
static void editor_row_col_for_index(const editor_state_t *st, uint32_t index,
                                     int *row_out, uint32_t *col_out);

static void editor_status(editor_state_t *st, const char *text) {
    if (!st) return;
    bk_runtime_strncpy(st->status, text ? text : "", sizeof(st->status) - 1);
    st->status[sizeof(st->status) - 1] = '\0';
}

static void editor_title(editor_state_t *st) {
    const char *name = st->path;

    if (!st || !st->window) return;
    for (const char *p = st->path; *p; p++) if (*p == '/') name = p + 1;
    bk_runtime_strcpy(st->window->title, "Editor: ");
    bk_runtime_strncpy(st->window->title + 8, name, sizeof(st->window->title) - 9);
    st->window->title[sizeof(st->window->title) - 1] = '\0';
}

static void editor_build_layout(const editor_state_t *st,
                                editor_layout_t *layout) {
    int x;
    int y;
    int w;
    int bottom;
    int status_h = 16;
    int h;

    if (!st || !st->window || !layout) return;

    x = st->window->bounds.x + 7;
    y = st->window->bounds.y + bk_gui_window_content_top(st->window) +
        EDIT_TOOLBAR_H + 6;
    w = st->window->bounds.w - 14;
    bottom = st->window->bounds.y + st->window->bounds.h - GUI_BORDER_SIZE;
    h = bottom - y - status_h;
    if (h < 16) h = 16;

    layout->text_rect = (gui_rect_t){x, y, w - GUI_SCROLLBAR_SIZE, h};
    layout->scroll_rect = (gui_rect_t){x + w - GUI_SCROLLBAR_SIZE, y,
                                       GUI_SCROLLBAR_SIZE, h};
    layout->status_rect = (gui_rect_t){x, y + h, w, status_h};
    layout->text_x = x + EDIT_TEXT_PAD_X;
    layout->text_y = y + EDIT_TEXT_PAD_Y;
    layout->visible_rows = (h - EDIT_TEXT_PAD_Y * 2) / EDIT_LINE_HEIGHT;
    layout->visible_cols = (layout->text_rect.w - EDIT_TEXT_PAD_X * 2) / EDIT_CHAR_ADVANCE;
    if (layout->visible_rows < 1) layout->visible_rows = 1;
    if (layout->visible_cols < 1) layout->visible_cols = 1;
}

static bool editor_has_selection(const editor_state_t *st) {
    return st && st->cursor != st->selection_anchor;
}

static void editor_selection_bounds(const editor_state_t *st,
                                    uint32_t *start_out,
                                    uint32_t *end_out) {
    uint32_t start;
    uint32_t end;

    if (!st) return;
    start = st->cursor < st->selection_anchor ? st->cursor
                                              : st->selection_anchor;
    end = st->cursor > st->selection_anchor ? st->cursor
                                            : st->selection_anchor;
    if (start_out) *start_out = start;
    if (end_out) *end_out = end;
}

static void editor_set_cursor(editor_state_t *st, uint32_t cursor,
                              bool extend_selection) {
    if (!st) return;
    if (cursor > st->length) cursor = st->length;
    st->cursor = cursor;
    if (!extend_selection) st->selection_anchor = cursor;
}

static bool editor_line_span(const editor_state_t *st, int target_row,
                             uint32_t *start_out, uint32_t *end_out,
                             uint32_t *next_out) {
    uint32_t pos = 0;
    int row = 0;

    if (!st || target_row < 0) return false;

    while (true) {
        uint32_t start = pos;
        uint32_t end = pos;
        uint32_t next;

        while (end < st->length &&
               st->text[end] != '\r' &&
               st->text[end] != '\n') {
            end++;
        }
        next = end;
        while (next < st->length &&
               (st->text[next] == '\r' || st->text[next] == '\n')) {
            next++;
        }

        if (row == target_row) {
            if (start_out) *start_out = start;
            if (end_out) *end_out = end;
            if (next_out) *next_out = next;
            return true;
        }

        if (next == pos && pos >= st->length) break;
        pos = next;
        row++;
    }

    return false;
}

static int editor_line_count(const editor_state_t *st) {
    int rows = 1;

    if (!st) return 1;
    for (uint32_t i = 0; i < st->length; i++) {
        if (st->text[i] == '\n') rows++;
    }
    return rows < 1 ? 1 : rows;
}

static void editor_clamp_scroll(editor_state_t *st,
                                const editor_layout_t *layout) {
    int max_scroll;

    if (!st || !layout) return;
    max_scroll = editor_line_count(st) > layout->visible_rows
        ? editor_line_count(st) - layout->visible_rows
        : 0;
    if (st->scroll_row > max_scroll) st->scroll_row = max_scroll;
    if (st->scroll_row < 0) st->scroll_row = 0;
}

static void editor_ensure_cursor_visible(editor_state_t *st) {
    editor_layout_t layout;
    int row;
    uint32_t col;

    if (!st || !st->window) return;
    editor_build_layout(st, &layout);
    editor_row_col_for_index(st, st->cursor, &row, &col);
    if (row < st->scroll_row) st->scroll_row = row;
    if (row >= st->scroll_row + layout.visible_rows)
        st->scroll_row = row - layout.visible_rows + 1;
    editor_clamp_scroll(st, &layout);
}

static void editor_row_col_for_index(const editor_state_t *st, uint32_t index,
                                     int *row_out, uint32_t *col_out) {
    uint32_t pos = 0;
    int row = 0;
    uint32_t col = 0;

    if (!st) return;
    if (index > st->length) index = st->length;

    while (pos < index) {
        char ch = st->text[pos++];
        if (ch == '\r') continue;
        if (ch == '\n') {
            row++;
            col = 0;
            continue;
        }
        col++;
    }

    if (row_out) *row_out = row;
    if (col_out) *col_out = col;
}

static uint32_t editor_index_for_row_col(const editor_state_t *st,
                                         int row, uint32_t col) {
    uint32_t start;
    uint32_t end;
    uint32_t index;

    if (!st) return 0;
    if (!editor_line_span(st, row, &start, &end, NULL)) return st->length;

    index = start + col;
    if (index > end) index = end;
    return index;
}

static uint32_t editor_hit_test(const editor_state_t *st,
                                const editor_layout_t *layout,
                                int x, int y) {
    int rel_x;
    int rel_y;
    int row;
    int col;

    if (!st || !layout) return 0;

    rel_x = x - layout->text_x;
    rel_y = y - layout->text_y;
    if (rel_x < 0) rel_x = 0;
    if (rel_y < 0) rel_y = 0;

    row = rel_y / EDIT_LINE_HEIGHT;
    col = (rel_x + (EDIT_CHAR_ADVANCE / 2)) / EDIT_CHAR_ADVANCE;

    if (row >= layout->visible_rows) row = layout->visible_rows - 1;
    if (col >= layout->visible_cols) col = layout->visible_cols;

    return editor_index_for_row_col(st, st->scroll_row + row, (uint32_t)col);
}

static void editor_delete_range(editor_state_t *st,
                                uint32_t start, uint32_t end) {
    if (!st) return;
    if (start > end) {
        uint32_t swap = start;
        start = end;
        end = swap;
    }
    if (end > st->length) end = st->length;
    if (start >= end) {
        editor_set_cursor(st, start, false);
        return;
    }

    memmove(st->text + start, st->text + end, st->length - end + 1);
    st->length -= end - start;
    editor_set_cursor(st, start, false);
}

static bool editor_delete_selection(editor_state_t *st) {
    uint32_t start;
    uint32_t end;

    if (!editor_has_selection(st)) return false;
    editor_selection_bounds(st, &start, &end);
    editor_delete_range(st, start, end);
    return true;
}

static bool editor_insert_bytes(editor_state_t *st,
                                const char *text, uint32_t length) {
    if (!st || !text) return false;
    if (editor_has_selection(st)) editor_delete_selection(st);
    if (st->length >= EDIT_CAPACITY - 1) return false;
    if (length > (EDIT_CAPACITY - 1) - st->length)
        length = (EDIT_CAPACITY - 1) - st->length;
    if (!length) return false;

    memmove(st->text + st->cursor + length,
            st->text + st->cursor,
            st->length - st->cursor + 1);
    memcpy(st->text + st->cursor, text, length);
    st->cursor += length;
    st->length += length;
    st->selection_anchor = st->cursor;
    return true;
}

static void editor_backspace(editor_state_t *st) {
    if (!st) return;
    if (editor_delete_selection(st)) return;
    if (!st->cursor) return;
    editor_delete_range(st, st->cursor - 1, st->cursor);
}

static void editor_delete_forward(editor_state_t *st) {
    if (!st) return;
    if (editor_delete_selection(st)) return;
    if (st->cursor >= st->length) return;
    editor_delete_range(st, st->cursor, st->cursor + 1);
}

static bool editor_copy_selection(editor_state_t *st) {
    uint32_t start;
    uint32_t end;
    uint32_t size;

    if (!st) return false;
    if (!editor_has_selection(st)) {
        editor_status(st, "@H7A65B595");
        return false;
    }

    editor_selection_bounds(st, &start, &end);
    size = end - start;
    if (size >= EDIT_CAPACITY) size = EDIT_CAPACITY - 1;
    {
        char copy[EDIT_CAPACITY];
        memcpy(copy, st->text + start, size);
        copy[size] = '\0';
        if (!bk_clipboard_set_text(copy)) {
            editor_status(st, "No se pudo copiar");
            return false;
        }
    }
    editor_status(st, "@HAD5496C9");
    return true;
}

static void editor_paste_clipboard(editor_state_t *st) {
    char text[EDIT_CAPACITY];
    uint32_t size;

    if (!st) return;
    size = bk_clipboard_get_text(text, sizeof(text));
    if (!size) {
        editor_status(st, "@H16A2037D");
        return;
    }
    if (editor_insert_bytes(st, text, size))
        editor_status(st, "@H0F9EDBC3");
    else
        editor_status(st, "@H1CDEEEA1");
}

static void editor_select_all(editor_state_t *st) {
    if (!st) return;
    st->selection_anchor = 0;
    st->cursor = st->length;
    editor_status(st, "@HAFB3FA6E");
}

enum {
    EDITOR_CUT = 10, EDITOR_COPY, EDITOR_PASTE, EDITOR_DELETE, EDITOR_SELECT_ALL
};

static void editor_edit_menu(gui_window_t *window UNUSED, uint32_t item_id,
                             void *context) {
    editor_state_t *st = (editor_state_t *)context;
    if (!st) return;
    switch (item_id) {
        case EDITOR_CUT:
            if (editor_copy_selection(st)) {
                editor_delete_selection(st);
                editor_status(st, "Texto cortado");
            }
            break;
        case EDITOR_COPY: editor_copy_selection(st); break;
        case EDITOR_PASTE: editor_paste_clipboard(st); break;
        case EDITOR_DELETE: editor_delete_forward(st); break;
        case EDITOR_SELECT_ALL: editor_select_all(st); break;
        default: return;
    }
    editor_ensure_cursor_visible(st);
    if (st->window) st->window->dirty = true;
}

static void editor_move_vertical(editor_state_t *st, int delta,
                                 bool extend_selection) {
    int row;
    uint32_t col;
    int target_row;

    if (!st) return;
    editor_row_col_for_index(st, st->cursor, &row, &col);
    target_row = row + delta;
    if (target_row < 0) target_row = 0;
    if (!editor_line_span(st, target_row, NULL, NULL, NULL)) return;
    editor_set_cursor(st, editor_index_for_row_col(st, target_row, col),
                      extend_selection);
}

static void editor_content(gui_window_t *window UNUSED,
                           gui_surface_t *surface, void *context) {
    editor_state_t *st = (editor_state_t *)context;
    editor_layout_t layout;
    uint32_t sel_start = 0;
    uint32_t sel_end = 0;
    bool has_selection;

    if (!st || !st->window || !st->window->visible) return;

    editor_build_layout(st, &layout);
    editor_clamp_scroll(st, &layout);
    has_selection = editor_has_selection(st);
    if (has_selection) editor_selection_bounds(st, &sel_start, &sel_end);

    bk_gui_gfx_fill_rect(surface, layout.text_rect, 0x00FFFDF4);
    bk_gui_gfx_draw_rect(surface, layout.text_rect, BK_THEME_SHADOW);

    for (int row = 0; row < layout.visible_rows; row++) {
        uint32_t start;
        uint32_t end;
        int line_y = layout.text_y + row * EDIT_LINE_HEIGHT;
        int doc_row = st->scroll_row + row;

        if (!editor_line_span(st, doc_row, &start, &end, NULL)) break;

        for (uint32_t index = start; index < end; index++) {
            int col = (int)(index - start);
            int cell_x;
            bool selected;

            if (col >= layout.visible_cols) break;
            cell_x = layout.text_x + col * EDIT_CHAR_ADVANCE;
            selected = has_selection &&
                       index >= sel_start &&
                       index < sel_end;

            if (selected) {
                bk_gui_gfx_fill_rect(surface,
                                  (gui_rect_t){cell_x, line_y,
                                               EDIT_CHAR_ADVANCE, 9},
                                  BK_THEME_SELECTION);
            }

            bk_gui_font_draw_char(surface, cell_x, line_y, st->text[index],
                               selected ? 0x00FFFFFF : 0x00202020,
                               0, false);
        }

        if (st->cursor >= start && st->cursor <= end) {
            int caret_col = (int)(st->cursor - start);
            int caret_x = layout.text_x + caret_col * EDIT_CHAR_ADVANCE;

            if (caret_col <= layout.visible_cols &&
                caret_x < layout.text_rect.x + layout.text_rect.w - 1) {
                bk_gui_gfx_fill_rect(surface,
                                  (gui_rect_t){caret_x, line_y, 1, 8},
                                  has_selection ? 0x00FFFFFF : 0x00203050);
            }
        }
    }
    {
        gui_scrollbar_t scrollbar;
        bk_gui_scrollbar_init_vertical(&scrollbar, layout.scroll_rect,
                                    (uint32_t)st->scroll_row,
                                    (uint32_t)layout.visible_rows,
                                    (uint32_t)editor_line_count(st));
        bk_gui_scrollbar_paint_vertical(surface, &scrollbar);
    }

    bk_gui_gfx_fill_rect(surface, layout.status_rect, BK_THEME_FACE);
    bk_gui_gfx_fill_rect(surface,
                      (gui_rect_t){layout.status_rect.x, layout.status_rect.y,
                                   layout.status_rect.w, 1},
                      BK_THEME_SHADOW);
    bk_gui_font_draw_string_clipped(surface,
                                 layout.status_rect.x + 4,
                                 layout.status_rect.y + 4,
                                 st->status, 0x00506070,
                                 (gui_rect_t){layout.status_rect.x + 2,
                                              layout.status_rect.y + 1,
                                              layout.status_rect.w - 4,
                                              layout.status_rect.h - 2});
}

/* Monospaced A4 output; wrapping also fits the HP1020 bitmap font. */
static bool editor_print_line(bk_print_job_t *job, char *line, uint32_t count,
                              uint32_t *y) {
    if (*y > 756U) {
        if (!print_end_page(job) ||
            !print_begin_page(job, BK_PRINT_A4_WIDTH_POINTS,
                              BK_PRINT_A4_HEIGHT_POINTS, 300U) ||
            !print_set_font(job, BK_PRINT_FONT_MONO, 10U, 0U)) return false;
        *y = 72U;
    }
    line[count] = '\0';
    if (count && !print_text(job, 72, (int32_t)*y, line)) return false;
    *y += 14U;
    return true;
}

static void editor_print(editor_state_t *st) {
    if (!st || !st->text) return;
    if (!st->length) {editor_status(st, "Documento vacio");return;}
    if (!(bk_sys_capabilities() & BK_API_CAP_PRINT)) {
        editor_status(st, "Impresion no disponible");return;
    }
    bk_print_job_t *job = print_begin(st->path, NULL);
    if (!job) {editor_status(st, "No se pudo crear la impresion");return;}
    char line[46];
    uint32_t used = 0, y = 72U;
    if (!print_set_font(job, BK_PRINT_FONT_MONO, 10U, 0U)) goto failed;
    for (uint32_t i = 0; i < st->length; i++) {
        uint8_t c = (uint8_t)st->text[i];
        if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1U < st->length && st->text[i + 1U] == '\n') i++;
            if (!editor_print_line(job, line, used, &y)) goto failed;
            used = 0;
            continue;
        }
        uint32_t repeat = c == '\t' ? 4U - (used & 3U) : 1U;
        if (c == '\t' || c < 32U) c = ' ';
        while (repeat--) {
            if (used == 45U) {
                if (!editor_print_line(job, line, used, &y)) goto failed;
                used = 0;
            }
            line[used++] = (char)c;
        }
    }
    if (used && !editor_print_line(job, line, used, &y)) goto failed;
    /* Submission consumes job, including on failure. */
    editor_status(st, print_submit(job) ? "Impresion enviada a la cola" :
                                        "No se pudo enviar a la cola");
    return;
failed:
    print_cancel(job);
    editor_status(st, "No se pudo preparar la impresion");
}

static void editor_file_menu(gui_window_t *window UNUSED, uint32_t item_id,
                             void *context) {
    editor_state_t *st = (editor_state_t *)context;

    if (!st) return;
    if (item_id == 1) {
        st->length = 0;
        st->cursor = 0;
        st->selection_anchor = 0;
        st->mouse_selecting = false;
        st->text[0] = '\0';
        bk_runtime_strcpy(st->path, "/NEWTEXT.TXT");
        editor_status(st, "@H6CFE17B8");
        editor_title(st);
    } else if (item_id == 2) {
        if (bk_file_write_all(st->path, st->text, st->length))
            editor_status(st, "@H61578F1C");
        else
            editor_status(st, "@H2E377FEC");
    } else if (item_id == 3) {
        editor_print(st);
    }
    if (st->window) st->window->dirty = true;
}

static void editor_toolbar_button(gui_window_t *window, uint32_t item_id) {
    editor_state_t *st = window
        ? (editor_state_t *)window->content_context : NULL;
    if (!st) return;
    if (item_id == st->toolbar_ids[0])
        editor_file_menu(window, 1, st);
    else if (item_id == st->toolbar_ids[1])
        editor_file_menu(window, 2, st);
    else if (item_id == st->toolbar_ids[2]) {
        editor_copy_selection(st);
        window->dirty = true;
    } else if (item_id == st->toolbar_ids[3]) {
        editor_paste_clipboard(st);
        editor_ensure_cursor_visible(st);
        window->dirty = true;
    }
}

static bool editor_event(gui_window_t *window UNUSED,
                         const gui_event_t *event, void *context) {
    editor_state_t *st = (editor_state_t *)context;
    editor_layout_t layout;
    uint8_t key;

    if (!st || !st->window || !st->window->visible || !event)
        return false;

    editor_build_layout(st, &layout);
    key = (uint8_t)event->key;

    {
        gui_scrollbar_t scrollbar;
        uint32_t new_scroll;
        bk_gui_scrollbar_init_vertical(&scrollbar, layout.scroll_rect,
                                    (uint32_t)st->scroll_row,
                                    (uint32_t)layout.visible_rows,
                                    (uint32_t)editor_line_count(st));
        if ((st->scrollbar_drag.active ||
             bk_gui_rect_contains((gui_rect_t){layout.text_rect.x,
                                             layout.text_rect.y,
                                             layout.text_rect.w + layout.scroll_rect.w,
                                             layout.text_rect.h},
                               event->x, event->y)) &&
            bk_gui_scrollbar_handle_event_vertical(&scrollbar,
                &st->scrollbar_drag, event, 3, &new_scroll)) {
            st->scroll_row = (int)new_scroll;
            editor_clamp_scroll(st, &layout);
            st->window->dirty = true;
            return true;
        }
    }

    if (event->type == GUI_EVENT_MOUSE_DOWN) {
        if (event->button != MOUSE_LEFT_BUTTON ||
            !bk_gui_rect_contains(layout.text_rect, event->x, event->y))
            return false;
        editor_set_cursor(st, editor_hit_test(st, &layout, event->x, event->y),
                          false);
        st->mouse_selecting = true;
        st->window->dirty = true;
        return true;
    }

    if (event->type == GUI_EVENT_MOUSE_MOVE) {
        if (!st->mouse_selecting || !(event->buttons & MOUSE_LEFT_BUTTON))
            return false;
        editor_set_cursor(st, editor_hit_test(st, &layout, event->x, event->y),
                          true);
        st->window->dirty = true;
        return true;
    }

    if (event->type == GUI_EVENT_MOUSE_UP) {
        if (!st->mouse_selecting || event->button != MOUSE_LEFT_BUTTON)
            return false;
        editor_set_cursor(st, editor_hit_test(st, &layout, event->x, event->y),
                          true);
        st->mouse_selecting = false;
        st->window->dirty = true;
        return true;
    }

    if (event->type != GUI_EVENT_KEY) return false;

    if ((event->ctrl || event->alt) && (key == 'a' || key == 'A')) {
        editor_select_all(st);
    } else if ((event->ctrl || event->alt) && (key == 'c' || key == 'C')) {
        editor_copy_selection(st);
    } else if ((event->ctrl || event->alt) && (key == 'v' || key == 'V')) {
        editor_paste_clipboard(st);
    } else if (event->ctrl && (key == 'x' || key == 'X')) {
        editor_edit_menu(st->window, EDITOR_CUT, st);
    } else if (key == KEY_LEFT) {
        if (st->cursor > 0) editor_set_cursor(st, st->cursor - 1, event->shift);
        else if (!event->shift) st->selection_anchor = st->cursor;
    } else if (key == KEY_RIGHT) {
        if (st->cursor < st->length)
            editor_set_cursor(st, st->cursor + 1, event->shift);
        else if (!event->shift) st->selection_anchor = st->cursor;
    } else if (key == KEY_UP) {
        editor_move_vertical(st, -1, event->shift);
    } else if (key == KEY_DOWN) {
        editor_move_vertical(st, 1, event->shift);
    } else if (key == KEY_PGUP) {
        st->scroll_row -= layout.visible_rows;
        editor_clamp_scroll(st, &layout);
        editor_set_cursor(st,
                          editor_index_for_row_col(st, st->scroll_row, 0),
                          event->shift);
    } else if (key == KEY_PGDN) {
        st->scroll_row += layout.visible_rows;
        editor_clamp_scroll(st, &layout);
        editor_set_cursor(st,
                          editor_index_for_row_col(st, st->scroll_row, 0),
                          event->shift);
    } else if (key == KEY_BACKSPACE) {
        editor_backspace(st);
    } else if (key == KEY_DELETE) {
        editor_delete_forward(st);
    } else if ((key == KEY_ENTER || (key >= 32 && key < 127))) {
        char ch = (char)key;
        if (editor_insert_bytes(st, &ch, 1))
            editor_status(st, "@H05E2D94A");
        else
            editor_status(st, "@H1CDEEEA1");
    } else {
        return false;
    }

    editor_ensure_cursor_visible(st);
    if (st->window) st->window->dirty = true;
    return true;
}

static bool editor_load_path(editor_state_t *st, const char *path) {
    void *data = NULL;
    uint32_t size = 0;

    if (!st || !path) return false;
    if (!bk_file_read_all(path, &data, &size)) return false;
    if (size >= EDIT_CAPACITY) size = EDIT_CAPACITY - 1;
    if (size && !data) return false;
    if (size) memcpy(st->text, data, size);
    st->text[size] = '\0';
    st->length = size;
    st->cursor = size;
    st->selection_anchor = size;
    st->mouse_selecting = false;
    editor_status(st, "@H05E2D94A");
    bk_runtime_strncpy(st->path, path, sizeof(st->path) - 1);
    st->path[sizeof(st->path) - 1] = '\0';
    bk_sys_free(data);

    if (st->window) {
        editor_title(st);
        st->window->dirty = true;
    }
    return true;
}

static void editor_cleanup(editor_state_t *st) {
    if (!st) return;
    if (st->window) {
        bk_gui_desktop_remove_window(st->desktop, st->window);
        bk_gui_window_destroy_raw(st->window);
        bk_proc_bind_window(NULL);
    }
    if (st->text) bk_sys_free(st->text);
    if (g_editor == st) g_editor = NULL;
    bk_sys_free(st);
}

bool texteditor_get_runtime_info(program_runtime_info_t *info) {
    if (!info || !g_editor) return false;
    info->window = g_editor->window;
    info->memory_bytes = (uint32_t)sizeof(*g_editor) + EDIT_CAPACITY;
    if (g_editor->window)
        info->memory_bytes += (uint32_t)sizeof(gui_window_t);
    return true;
}

void texteditor_open(gui_desktop_t *desktop, const char *path) {
    editor_state_t *st;

    if (!desktop || !path) return;

    st = (editor_state_t *)bk_sys_alloc_zero(sizeof(*st));
    if (!st) return;

    st->desktop = desktop;
    st->text = (char *)bk_sys_alloc_zero(EDIT_CAPACITY);
    if (!st->text) {
        bk_sys_free(st);
        return;
    }

    g_editor = st;
    bk_runtime_strcpy(st->path, "/NEWTEXT.TXT");
    editor_status(st, "@H05E2D94A");

    if (!editor_load_path(st, path)) {
        editor_cleanup(st);
        return;
    }
    if (bk_proc_spawn_thread("texteditor", editor_main, st) < 0) {
        editor_cleanup(st);
    }
}

void texteditor_open_from_desktop(gui_desktop_t *desktop) {
    texteditor_open(desktop, "/README.TXT");
}

static void editor_main(void *argument) {
    editor_state_t *st = (editor_state_t *)argument;

    if (!st || !st->desktop) {
        editor_cleanup(st);
        bk_proc_exit();
    }

    bk_proc_set_memory_hint(sizeof(*st) + EDIT_CAPACITY);
    st->window = bk_gui_create_window(st->desktop, 110, 45, 460, 250,
                                           "@H4968BF98");
    if (st->window) {
        gui_widget_t *button;
        static const char *labels[4] = {
            "Nuevo", "Guardar", "Copiar", "Pegar"
        };
        static const char *icons[4] = {
            "New", "Save", "Copy", "Paste"
        };
        static const int widths[4] = {66, 76, 68, 66};
        int toolbar_x = 7;
        int file_menu = bk_gui_add_menu(st->window, "@H2B183663");
        bk_gui_add_menu_item(st->window, file_menu, 1, "@HA4C4AF58",
                                 editor_file_menu, st);
        bk_gui_add_menu_item(st->window, file_menu, 2, "@H291705DD",
                                 editor_file_menu, st);
        bk_gui_add_menu_item(st->window, file_menu, 3, "Imprimir",
                                 editor_file_menu, st);
        int edit_menu = bk_gui_add_menu(st->window, "@HC2C76CB1");
        bk_gui_add_menu_item(st->window, edit_menu, EDITOR_CUT,
                            "@H79C25276", editor_edit_menu, st);
        bk_gui_add_menu_item(st->window, edit_menu, EDITOR_COPY,
                            "@HAFCCD5E7", editor_edit_menu, st);
        bk_gui_add_menu_item(st->window, edit_menu, EDITOR_PASTE,
                            "@H0362F7D4", editor_edit_menu, st);
        bk_gui_add_menu_item(st->window, edit_menu, EDITOR_DELETE,
                            "@H79252B86", editor_edit_menu, st);
        bk_gui_add_menu_item(st->window, edit_menu, EDITOR_SELECT_ALL,
                            "Seleccionar todo", editor_edit_menu, st);
        (void)bk_about_attach(st->window, st->desktop, &(bk_about_info_t){
            "@H4968BF98", "@H1C1E4EC2", "@H6F966C44",
            "@H7A28E1E5", "/ICONS/EDITOR.BMP"});
        system_memory_info_t memory;
        if (bk_sys_memory_info(&memory) && memory.total_bytes > 16U * 1024U * 1024U)
            bk_gui_window_set_compact_content(st->window, true);
        bk_gui_set_window_content(st->window, editor_content, st);
        bk_gui_set_window_event_handler(st->window, editor_event, st);
        bk_gui_set_window_min_size(st->window, 320, 160);
        st->window->owner_pid = bk_sys_getpid();
        bk_proc_bind_window(st->window);
        for (int i = 0; i < 4; i++) {
            button = bk_gui_widget_create(st->desktop, st->window,
                GUI_WIDGET_BUTTON,
                (gui_rect_t){toolbar_x, 5, widths[i], 22},
                labels[i], editor_toolbar_button);
            if (button) {
                st->toolbar_ids[i] = button->id;
                (void)bk_gui_widget_set_icon(button, icons[i]);
            }
            toolbar_x += widths[i] + 5;
        }
        editor_title(st);
    }

    while (!bk_proc_exit_requested()) {
        if (!st->window || !st->window->listed) break;
        bk_sys_sleep_ticks(4);
    }

    editor_cleanup(st);
    bk_proc_exit();
}

void texteditor_install(gui_desktop_t *desktop UNUSED) {}

void bleskernos_program_main(gui_desktop_t *desktop) {
    const char *path = bk_app_launch_argument();

    texteditor_open(desktop, (path && path[0]) ? path : "/README.TXT");
}
