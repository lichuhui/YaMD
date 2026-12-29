/* M6 table editing (docs/06 §6.5.7, TC-TBL-001..006): creating a table from a
 * pipe header row or the Ctrl+T size dialog, walking its cells with Tab and
 * Shift+Tab (a new row at the end of the walk), typing inside one cell without
 * touching the rest of the table's source, adding/deleting rows and columns,
 * dragging a column boundary to change the delimiter dashes, and moving a body
 * row with Alt+Up/Down. */
#include "test.h"

#include "core/cmd.h"
#include "core/doc.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/table.h"
#include "core/utf8.h"
#include "shell/app.h"
#include "shell/ui_cui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static yamd_shell_command table_frame(yamd_app *app, yamd_ui *ui) {
    yamd_shell_command cmd;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    cmd = yamd_app_frame(app, ui);
    yamd_ui_end(ui);
    return cmd;
}

static void table_frame_n(yamd_app *app, yamd_ui *ui, int n) {
    int i;
    for (i = 0; i < n; i++) table_frame(app, ui);
}

static void table_tap(yamd_ui *ui, yamd_ui_key key, int shift) {
    yamd_ui_push_key(ui, key, 0, shift, 0);
}

/* Resolves a control id inside the modal dialog titled `title`: the dialog's
 * id scope plus CUI's modal layer id. */
static cui_rect table_dialog_rect(yamd_ui *ui, const char *title, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r;
    cui_push_id_int(ctx, (int)(cui_make_id(ctx, title) ^ 0xD1A106u));
    r = cui_get_rect(ctx, cui_make_id(ctx, id_str));
    cui_pop_id(ctx);
    return r;
}

static void table_click(yamd_app *app, yamd_ui *ui, float x, float y) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, x, y);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    table_frame_n(app, ui, 2);
}

/* Parses `src` and reports the first top-level block: its type (or -1), the
 * table column count and how many TABLE_ROW children it has. */
static int table_shape(const char *src, int *columns, int *rows) {
    yamd_md_options options;
    yamd_md_document *md;
    yamd_md_node *block, *child;
    size_t s = 0, e = 0;
    int type = -1, cols = 0, count = 0;

    yamd_md_options_typora(&options);
    options.defer_inlines = 1;
    md = yamd_md_parse(src, strlen(src), &options);
    if (!md) return -1;
    block = yamd_md_block_at(md, 0, &s, &e);
    if (block) {
        type = (int)block->type;
        if (block->type == YAMD_MD_TABLE) {
            cols = block->columns;
            for (child = block->first_child; child; child = child->next)
                if (child->type == YAMD_MD_TABLE_ROW) count++;
        }
    }
    yamd_md_free(md);
    if (columns) *columns = cols;
    if (rows) *rows = count;
    return type;
}

/* TC-TBL-001: creating a table.
 *
 * Enter on a single-line pipe header row ("| a | b |") converts the paragraph
 * into a GFM table: the header row, a delimiter row with the same columns,
 * and one empty body row, with the caret in the first cell of the body row.
 * The shortcut Ctrl+T opens the Insert Table dialog (rows and columns, default
 * 3 x 3): confirming inserts the table's source at the caret with the caret in
 * the header's first cell, Enter or the Insert button confirms, Esc or Cancel
 * inserts nothing. All of it is one undo step, and read-only documents refuse
 * the command. */
static void case_table_create(void) {
    /* FR-TBL-001 */
#if defined(__APPLE__)
    const int t_mods = CUI_MOD_PRIMARY | CUI_MOD_ALT;
#else
    const int t_mods = CUI_MOD_PRIMARY;
#endif

    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    cui_ctx *ctx;
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    ctx = yamd_ui_ctx(ui);
    yamd_app_init(&app);

    /* Enter on a pipe header line: header + delimiter + one empty body row. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| a | b |", 9), 1);
    app.doc.caret = app.doc.anchor = 9;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n|  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    YAMD_CHECK_INT((int)app.doc.anchor, 26);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);

    /* One undo step restores the paragraph and the caret before Enter. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |");
    YAMD_CHECK_INT((int)app.doc.caret, 9);

    /* A trailing line break and leading/trailing spaces are handled; the
     * table keeps the document's line break style. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "  | a | b |  ", 13), 1);
    app.doc.caret = app.doc.anchor = 13;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n|  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| a | b |\r\n", 11), 1);
    app.doc.eol = YAMD_EOL_CRLF;
    app.doc.caret = app.doc.anchor = 9;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\r\n| --- | --- |\r\n|  |  |\r\n");
    YAMD_CHECK_INT((int)app.doc.caret, 28);
    app.doc.eol = YAMD_EOL_LF;

    /* Lines that are not a multi-column pipe header fall back to the ordinary
     * paragraph split: plain text, a single column, and a two-line paragraph
     * (only a single-line paragraph is converted). */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "a", 1), 1);
    app.doc.caret = app.doc.anchor = 1;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "a\n\n");
    YAMD_CHECK(table_shape(yamd_doc_text(&app.doc), &cols, &rows) != YAMD_MD_TABLE);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| a |", 5), 1);
    app.doc.caret = app.doc.anchor = 5;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a |\n\n");
    YAMD_CHECK(table_shape(yamd_doc_text(&app.doc), &cols, &rows) != YAMD_MD_TABLE);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "| a | b |\nnext\n", 15), 1);
    app.doc.caret = app.doc.anchor = 9;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n\nnext\n");
    YAMD_CHECK(table_shape(yamd_doc_text(&app.doc), &cols, &rows) != YAMD_MD_TABLE);

    /* Ctrl+T on an empty document opens the Insert Table dialog; Enter on the
     * focused Rows field confirms the default 3 x 3 size. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "", 0), 1);
    app.doc.caret = app.doc.anchor = 0;
    table_frame_n(&app, ui, 2);
    {
        yamd_shell_command cmd;
        cui_input_key(ctx, CUI_KEY_T, true, t_mods);
        cmd = table_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_T, false, t_mods);
        cui_input_key(ctx, CUI_KEY_NONE, false, 0);
        YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE);
        YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    }
    YAMD_CHECK_INT(app.shell.table_dialog_open, 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  |  |  |\n| --- | --- | --- |\n|  |  |  |\n|  |  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 3);
    YAMD_CHECK_INT(rows, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");

    /* Ctrl+T again, then type 2 rows and 4 columns into the two fields and
     * confirm with Enter: the inserted table has that size. */
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 1);
    table_frame_n(&app, ui, 3);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, "2");
    table_frame(&app, ui);
    {
        cui_rect r = table_dialog_rect(ui, "Insert Table", "table-cols");
        YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
        if (r.w > 0.0f && r.h > 0.0f)
            table_click(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    }
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, "4");
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  |  |  |  |\n| --- | --- | --- | --- |\n|  |  |  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 4);
    YAMD_CHECK_INT(rows, 2);

    /* Ctrl+T inside a text block inserts the table after that block with
     * blank-line separation and puts the caret in the header's first cell. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "text\n", 5), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 1);
    table_frame_n(&app, ui, 3);
    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "text\n\n|  |  |  |\n| --- | --- | --- |\n|  |  |  |\n|  |  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);

    /* The same at the end of a block with no trailing line break: two breaks
     * are needed to start a separate block below it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "word", 4), 1);
    app.doc.caret = app.doc.anchor = 4;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 1);
    table_frame_n(&app, ui, 3);
    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "word\n\n|  |  |  |\n| --- | --- | --- |\n|  |  |  |\n|  |  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);

    /* Esc closes the dialog without touching the document. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "keep\n", 5), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 1);
    table_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 1);
    cui_input_key(ctx, CUI_KEY_ESCAPE, true, 0);
    table_frame(&app, ui);
    cui_input_key(ctx, CUI_KEY_ESCAPE, false, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "keep\n");

    /* Read-only: the command is refused and no dialog opens. */
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 0);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
    YAMD_CHECK(strstr(app.message, "Read-only") != NULL);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-002: Tab walks the cells in order and adds a row from the last cell,
 * landing in the first cell of the new row; Shift+Tab walks back to the end of
 * the previous cell and stops in the first cell. Moving never edits the
 * source; adding the row is one undo step. */
static void case_table_navigation(void) {
    /* FR-TBL-002 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2; /* in "a" */
    table_frame_n(&app, ui, 2);

    table_tap(ui, YAMD_UI_KEY_TAB, 0);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 6); /* in "b" */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    table_tap(ui, YAMD_UI_KEY_TAB, 0);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 26); /* in "c" */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    table_tap(ui, YAMD_UI_KEY_TAB, 0);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 30); /* in "d" */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* From the last cell Tab appends an empty row and lands in its first
     * cell. */
    table_tap(ui, YAMD_UI_KEY_TAB, 0);
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 36);
    YAMD_CHECK_INT((int)app.doc.anchor, 36);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 3);

    /* The added row is one undo step. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 30);
    table_frame_n(&app, ui, 2);

    /* Shift+Tab walks back to the end of the previous cell's text. */
    table_tap(ui, YAMD_UI_KEY_TAB, 1);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 27); /* end of "c" */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_tap(ui, YAMD_UI_KEY_TAB, 1);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 7); /* end of "b" */
    table_tap(ui, YAMD_UI_KEY_TAB, 1);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 3); /* end of "a" */
    /* In the first cell there is no previous cell: the caret stays put. */
    table_tap(ui, YAMD_UI_KEY_TAB, 1);
    table_frame(&app, ui);
    YAMD_CHECK_INT((int)app.doc.caret, 3);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* Tab lands on the cell's first non-space character, not one byte after
     * the pipe: a cell with extra leading spaces tells the two apart. */
    {
        const char *padded = "| a |  b |\n| --- | --- |\n| c | d |\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, padded, strlen(padded)), 1);
        app.doc.caret = app.doc.anchor = 2; /* in "a" */
        table_frame_n(&app, ui, 2);
        table_tap(ui, YAMD_UI_KEY_TAB, 0);
        table_frame(&app, ui);
        YAMD_CHECK_INT((int)app.doc.caret, 7); /* the "b" past two spaces */
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), padded);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-003: typing inside a cell changes only that cell's source; the other
 * cells and the delimiter row stay byte for byte, the table keeps its shape,
 * and undo restores the original cell. */
static void case_table_cell_edit(void) {
    /* FR-TBL-002 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    const char *head = "| a | b |\n| --- | --- |\n";
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Type "X" after "c": only the body's first cell grows. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 27; /* after "c" */
    table_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "X");
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| cX | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 28);
    YAMD_CHECK_INT((int)app.doc.anchor, 28);
    YAMD_CHECK(memcmp(yamd_doc_text(&app.doc), head, strlen(head)) == 0);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "| cX | d |\n") != NULL);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);

    /* Undo puts the cell back and the caret returns. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 27);
    table_frame_n(&app, ui, 2);

    /* Type "2" after "b" in the header cell: only the header cell changes. */
    app.doc.caret = app.doc.anchor = 7;
    table_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "2");
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b2 |\n| --- | --- |\n| c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 8);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "\n| --- | --- |\n| c | d |\n") != NULL);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);

    /* A selection inside one cell is replaced inside that cell only. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.anchor = 26;
    app.doc.caret = 27; /* select "c" */
    table_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "z");
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| z | d |\n");
    YAMD_CHECK(memcmp(yamd_doc_text(&app.doc), head, strlen(head)) == 0);
    YAMD_CHECK_INT((int)app.doc.caret, 27);

    /* Multi-byte text inside a cell: UTF-8 stays valid and the table shape
     * is unchanged. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "中");
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| 中c | d |\n");
    YAMD_CHECK_INT(yamd_utf8_valid(yamd_doc_text(&app.doc), app.doc.len), 1);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}


static yamd_shell_command table_shortcut(yamd_app *app, yamd_ui *ui, cui_key key, int mods) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    yamd_shell_command cmd;
    cui_input_key(ctx, key, true, mods);
    cmd = table_frame(app, ui);
    cui_input_key(ctx, key, false, mods);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    return cmd;
}

static void table_cui_key(yamd_ui *ui, cui_key key) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, key, true, 0);
    cui_input_key(ctx, key, false, 0);
}

/* The ordinal of a table context-menu item among the rows the table's menu
 * shows, in command-table order. */
static int table_ctx_ordinal(yamd_command want) {
    size_t i;
    int n = 0;
    for (i = 0; i < yamd_cmd_table_count; i++) {
        const yamd_cmd_entry *e = &yamd_cmd_table[i];
        if (e->id == want) break;
        if (yamd_cmd_in_context(e, YAMD_CMD_CTX_TABLE)) n++;
    }
    return n;
}

/* Opens the real right-click menu on the table at `offset` and picks the row
 * for `want` with Down/Enter; returns the command the menu reports. */
static yamd_shell_command table_context_pick(yamd_app *app, yamd_ui *ui, size_t offset,
                                             yamd_command want) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    double x = 0.0, y = 0.0, h = 0.0;
    float wx, wy;
    int ordinal = table_ctx_ordinal(want), i;

    if (yamd_doc_view_caret(&app->shell.view, offset, &x, &y, &h) != 0) return YAMD_CMD_NONE;
    wx = app->shell.canvas_x + (float)x;
    wy = app->shell.canvas_y +
         (float)(y - yamd_doc_view_scroll_y(&app->shell.view) + h * 0.5);
    cui_input_mouse_move(ctx, wx, wy);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_RIGHT, true);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_RIGHT, false);
    for (i = 0; i < ordinal + 1; i++) {
        table_cui_key(ui, CUI_KEY_DOWN);
        table_frame(app, ui);
    }
    table_cui_key(ui, CUI_KEY_ENTER);
    return table_frame(app, ui);
}

/* TC-TBL-004: adding and deleting rows and columns.
 *
 * Ctrl+Enter inserts a row below the caret's row (below the header it becomes
 * the first body row), Ctrl+Shift+Backspace deletes the caret's row (deleting
 * the header promotes the first body row; the last header row cannot be
 * deleted), and the table's right-click menu offers Insert column right and
 * Delete column, both reachable through the real menu. Every rebuild keeps the
 * table valid: the delimiter row has one cell per column, alignment colons are
 * preserved, each edit is one undo step, and the caret lands in the affected
 * row's cell. */
static void case_table_row_col_ops(void) {
    /* FR-TBL-004 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    const char *two_body = "| a | b |\n| --- | --- |\n| c | d |\n| e | f |\n";
    const char *aligned = "| a | b | c |\n| :--- | :---: | ---: |\n| 1 | 2 | 3 |\n";
    yamd_shell_command cmd;
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Ctrl+Enter in the body's first cell inserts a row below it; the caret
     * lands in the same column of the new empty row, and undo restores. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 2);
    cmd = table_shortcut(&app, ui, CUI_KEY_ENTER, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_INSERT_ROW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 36);
    YAMD_CHECK_INT((int)app.doc.anchor, 36);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 3);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 26);

    /* Ctrl+Enter in the header row inserts a new first body row: the header
     * stays the header and the old body follows the new row. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 2);
    cmd = table_shortcut(&app, ui, CUI_KEY_ENTER, CUI_MOD_PRIMARY);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_INSERT_ROW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n|  |  |\n| c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 3);

    /* Insert row above goes before the caret's body row (direct core call). */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_insert_row(&app.doc, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n|  |  |\n| c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26);

    /* Insert row above the header: the new empty row becomes the header and
     * the old header moves to the first body row. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_table_insert_row(&app.doc, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  |  |\n| --- | --- |\n| a | b |\n| c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);

    /* Ctrl+Shift+Backspace deletes the caret's body row; with only the header
     * left the table is still one valid row and the caret returns to the
     * header cell. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 2);
    cmd = table_shortcut(&app, ui, CUI_KEY_BACKSPACE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_DELETE_ROW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 1);

    /* Deleting the header row promotes the first body row to header. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 2);
    cmd = table_shortcut(&app, ui, CUI_KEY_BACKSPACE, CUI_MOD_PRIMARY | CUI_MOD_SHIFT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_DELETE_ROW);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| c | d |\n| --- | --- |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 1);

    /* Deleting the only (header) row is refused: the table keeps its row. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_delete_row(&app.doc), 1); /* body row gone */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_table_delete_row(&app.doc), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");

    /* Deleting a middle body row keeps the other rows and returns the caret
     * to the previous row's same column. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, two_body, strlen(two_body)), 1);
    app.doc.caret = app.doc.anchor = 36; /* "e" in the second body row */
    YAMD_CHECK_INT(yamd_edit_table_delete_row(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), two_body);

    /* Right-click menu: Insert column right adds an empty column after the
     * caret's column in every row, including the delimiter. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26; /* "c", column 0 */
    table_frame_n(&app, ui, 3);
    cmd = table_context_pick(&app, ui, 26, YAMD_CMD_TABLE_INSERT_COL);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_INSERT_COL);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a |  | b |\n| --- | --- | --- |\n| c |  | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 35);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 3);
    YAMD_CHECK_INT(rows, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* Inserting a column into an aligned table keeps the existing alignment
     * colons and gives the new column a plain `---`. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, aligned, strlen(aligned)), 1);
    {
        const char *at = strstr(aligned, "\n| 1 | 2 | 3 |\n");
        size_t cpos = (size_t)(at - aligned) + 7; /* the "2" cell, column 1 */
        YAMD_CHECK(cpos < strlen(aligned));
        app.doc.caret = app.doc.anchor = cpos;
        table_frame_n(&app, ui, 3);
        cmd = table_context_pick(&app, ui, cpos, YAMD_CMD_TABLE_INSERT_COL);
        YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_INSERT_COL);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        table_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | b |  | c |\n| :--- | :---: | --- | ---: |\n| 1 | 2 |  | 3 |\n");
        YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
        YAMD_CHECK_INT(cols, 4);
        YAMD_CHECK_INT(rows, 2);
    }

    /* Right-click menu: Delete column removes the caret's column from every
     * row; alignment colons on the remaining columns stay. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, aligned, strlen(aligned)), 1);
    {
        const char *at = strstr(aligned, "\n| 1 | 2 | 3 |\n");
        size_t cpos = (size_t)(at - aligned) + 7; /* the "2" cell, column 1 */
        app.doc.caret = app.doc.anchor = cpos;
        table_frame_n(&app, ui, 3);
        cmd = table_context_pick(&app, ui, cpos, YAMD_CMD_TABLE_DELETE_COL);
        YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_DELETE_COL);
        YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
        table_frame_n(&app, ui, 2);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | c |\n| :--- | ---: |\n| 1 | 3 |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 28);
        YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
        YAMD_CHECK_INT(cols, 2);
        YAMD_CHECK_INT(rows, 2);
    }

    /* Deleting a column through the shortcutless command on a two-column
     * table leaves one column and keeps the neighboring cell. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26; /* column 0 */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_DELETE_COL), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| b |\n| --- |\n| d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 16);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 1);
    YAMD_CHECK_INT(rows, 2);

    /* The last remaining column cannot be deleted. */
    app.doc.caret = app.doc.anchor = 16;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_DELETE_COL), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| b |\n| --- |\n| d |\n");

    /* Insert column left (direct core call) adds the column before the
     * caret's column and keeps the caret in its original cell. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26; /* "c", column 0 */
    YAMD_CHECK_INT(yamd_edit_table_insert_col(&app.doc, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  | a | b |\n| --- | --- | --- |\n|  | c | d |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 38); /* "c" shifted one column right */

    /* CRLF documents keep their line breaks through a table rebuild. */
    {
        const char *crlf = "| a | b |\r\n| --- | --- |\r\n| c | d |\r\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, crlf, strlen(crlf)), 1);
        app.doc.eol = YAMD_EOL_CRLF;
        app.doc.caret = app.doc.anchor = 28;
        YAMD_CHECK_INT(yamd_edit_table_insert_row(&app.doc, 0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | b |\r\n| --- | --- |\r\n| c | d |\r\n|  |  |\r\n");
        YAMD_CHECK_INT((int)app.doc.caret, 39);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), crlf);
        app.doc.eol = YAMD_EOL_LF;
    }

    /* Read-only refuses the table editing commands. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_INSERT_ROW), 0);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_DELETE_COL), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Cell geometry of a laid-out two-column table for the column drag: the
 * boundary between column 0 and column 1 in canvas-local points, the table's
 * layout width and a point inside the table. */
static int table_boundary_point(yamd_app *app, double *bx, double *by, double *width) {
    const yamd_box *box = yamd_doc_view_block_box(&app->shell.view, 0);
    const yamd_box *row, *cell;
    double pad, top, scroll;
    if (!box || box->role != YAMD_BOX_ROLE_TABLE) return 0;
    row = box->first_child;
    if (!row) return 0;
    cell = row->first_child;
    if (!cell || !cell->next) return 0;
    pad = ((double)app->shell.canvas_w - box->w) / 2.0;
    if (pad < 0.0) pad = 0.0;
    *bx = pad + box->x + row->x + cell->x + cell->w;
    top = yamd_doc_view_block_top(&app->shell.view, 0);
    scroll = yamd_doc_view_scroll_y(&app->shell.view);
    *by = top + box->h * 0.5 - scroll;
    *width = box->w;
    return 1;
}

static void table_drag_mouse(yamd_app *app, yamd_ui *ui, float wx, float wy, float dx) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, wx, wy);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    table_frame(app, ui);
    cui_input_mouse_move(ctx, wx + dx, wy);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    table_frame_n(app, ui, 3);
}

/* TC-TBL-005: dragging a column boundary changes the delimiter row's dash
 * counts; the other lines stay byte for byte, the columns' laid-out widths
 * follow the new ratio, the pair's total dash count is kept, drags clamp at
 * one dash per column, a click without travel changes nothing, alignment
 * colons survive, and the edit is one undo step. Read-only refuses. */
static void case_table_col_resize(void) {
    /* FR-TBL-003, FR-TBL-005 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    double bx = 0.0, by = 0.0, width = 0.0, old_w0 = 0.0, old_dx = 0.0;
    const yamd_box *box, *row, *cell;
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    YAMD_CHECK(table_boundary_point(&app, &bx, &by, &width));
    YAMD_CHECK(width > 100.0);
    box = yamd_doc_view_block_box(&app.shell.view, 0);
    row = box ? box->first_child : NULL;
    cell = row ? row->first_child : NULL;
    YAMD_CHECK(cell != NULL);
    if (cell) {
        old_w0 = cell->w;
        old_dx = width / 6.0; /* one dash unit of a 6-dash delimiter */
        table_drag_mouse(&app, ui,
                         app.shell.canvas_x + (float)bx,
                         app.shell.canvas_y + (float)by,
                         (float)old_dx);
    }
    /* Column 0 grew by one dash (3 -> 4), column 1 shrank (3 -> 2); only the
     * delimiter row was rewritten. */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| ---- | -- |\n| c | d |\n");
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);
    box = yamd_doc_view_block_box(&app.shell.view, 0);
    row = box ? box->first_child : NULL;
    cell = row ? row->first_child : NULL;
    YAMD_CHECK(cell != NULL && cell->next != NULL);
    if (cell && cell->next) {
        YAMD_CHECK_NEAR(cell->w / cell->next->w, 2.0, 0.02);
        YAMD_CHECK(cell->w > old_w0);
    }

    /* One undo step restores the original delimiter. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Dragging far left clamps at one dash for the first column. */
    YAMD_CHECK(table_boundary_point(&app, &bx, &by, &width));
    table_drag_mouse(&app, ui,
                     app.shell.canvas_x + (float)bx,
                     app.shell.canvas_y + (float)by,
                     (float)(-2.0 * width));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| - | ----- |\n| c | d |\n");
    box = yamd_doc_view_block_box(&app.shell.view, 0);
    row = box ? box->first_child : NULL;
    cell = row ? row->first_child : NULL;
    if (cell && cell->next) YAMD_CHECK_NEAR(cell->w / cell->next->w, 0.2, 0.02);

    /* Dragging far right clamps at one dash for the second column. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    YAMD_CHECK(table_boundary_point(&app, &bx, &by, &width));
    table_drag_mouse(&app, ui,
                     app.shell.canvas_x + (float)bx,
                     app.shell.canvas_y + (float)by,
                     (float)(2.0 * width));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| ----- | - |\n| c | d |\n");
    box = yamd_doc_view_block_box(&app.shell.view, 0);
    row = box ? box->first_child : NULL;
    cell = row ? row->first_child : NULL;
    if (cell && cell->next) YAMD_CHECK_NEAR(cell->w / cell->next->w, 5.0, 0.05);

    /* A press and release on the boundary without moving changes nothing. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    YAMD_CHECK(table_boundary_point(&app, &bx, &by, &width));
    table_drag_mouse(&app, ui,
                     app.shell.canvas_x + (float)bx,
                     app.shell.canvas_y + (float)by, 0.0f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* Read-only refuses the drag. */
    app.doc.readonly_user = 1;
    YAMD_CHECK(table_boundary_point(&app, &bx, &by, &width));
    table_drag_mouse(&app, ui,
                     app.shell.canvas_x + (float)bx,
                     app.shell.canvas_y + (float)by,
                     (float)(width / 6.0));
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    app.doc.readonly_user = 0;

    /* Alignment colons on the delimiter survive a resync of the two columns
     * (direct core call): 3/3 -> 4/2 with the outer colons kept. */
    {
        const char *aligned = "| a | b |\n| :--- | ---: |\n| c | d |\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, aligned, strlen(aligned)), 1);
        app.doc.caret = app.doc.anchor = 28; /* "c" in the body */
        YAMD_CHECK_INT(yamd_edit_table_resize_col(&app.doc, 0, 0, 500.0 / 6.0, 500.0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | b |\n| :---- | --: |\n| c | d |\n");
        YAMD_CHECK_INT((int)app.doc.caret, 28);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), aligned);
        /* No change on a zero drag or a bad column. */
        YAMD_CHECK_INT(yamd_edit_table_resize_col(&app.doc, 0, 0, 0.0, 500.0), 0);
        YAMD_CHECK_INT(yamd_edit_table_resize_col(&app.doc, 0, 1, 50.0, 500.0), 0);
    }

    /* Rewriting a delimiter with extra spaces shrinks it; the caret in the
     * body follows the length change and still sits in its cell. */
    {
        const char *spaced = "| a | b |\n|  ---  |  --- |\n| c | d |\n";
        const char *want = "| a | b |\n| ---- | -- |\n| c | d |\n";
        size_t cpos = (size_t)(strstr(spaced, "| c |") - spaced) + 2;
        size_t wpos = (size_t)(strstr(want, "| c |") - want) + 2;
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, spaced, strlen(spaced)), 1);
        app.doc.caret = app.doc.anchor = cpos;
        YAMD_CHECK_INT(yamd_edit_table_resize_col(&app.doc, 0, 0, 500.0 / 6.0, 500.0), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), want);
        YAMD_CHECK_INT((int)app.doc.caret, (int)wpos);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), spaced);
        YAMD_CHECK_INT((int)app.doc.caret, (int)cpos);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-006: Alt+Down moves the caret's body row one row down (swapping
 * with the next body row) and Alt+Up moves it back; the caret follows its cell
 * (same column, same offset in the cell text), the header stays the header,
 * moving past the first/last body row is a no-op, and each move is one undo
 * step. */
static void case_table_move_row(void) {
    /* FR-TBL-006 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n| e | f |\n| g | h |\n";
    const char *moved = "| a | b |\n| --- | --- |\n| c | d |\n| g | h |\n| e | f |\n";
    yamd_shell_command cmd;
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 37; /* just after "e" in the second body row */
    table_frame_n(&app, ui, 2);

    cmd = table_shortcut(&app, ui, CUI_KEY_DOWN, CUI_MOD_ALT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_MOVE_ROW_DOWN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), moved);
    YAMD_CHECK_INT((int)app.doc.caret, 47); /* after "e" in its moved row */
    YAMD_CHECK_INT((int)app.doc.anchor, 47);
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 4);

    /* Undo returns the row order and the caret. */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 37);
    table_frame_n(&app, ui, 2);

    /* Alt+Up moves it back up again. */
    cmd = table_shortcut(&app, ui, CUI_KEY_DOWN, CUI_MOD_ALT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_MOVE_ROW_DOWN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), moved);
    cmd = table_shortcut(&app, ui, CUI_KEY_UP, CUI_MOD_ALT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_MOVE_ROW_UP);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 1);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 37);

    /* At the first body row Alt+Up does nothing; at the last body row
     * Alt+Down does nothing; the header row is never moved. */
    app.doc.caret = app.doc.anchor = 27; /* "c" first body row */
    cmd = table_shortcut(&app, ui, CUI_KEY_UP, CUI_MOD_ALT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_MOVE_ROW_UP);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    app.doc.caret = app.doc.anchor = 47; /* "g" last body row */
    cmd = table_shortcut(&app, ui, CUI_KEY_DOWN, CUI_MOD_ALT);
    YAMD_CHECK_INT(cmd, YAMD_CMD_TABLE_MOVE_ROW_DOWN);
    YAMD_CHECK_INT(yamd_app_command(&app, cmd), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    app.doc.caret = app.doc.anchor = 2; /* header row */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_MOVE_ROW_DOWN), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

    /* Read-only refuses the move even when the shortcut reports the command. */
    app.doc.caret = app.doc.anchor = 37;
    app.doc.readonly_user = 1;
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE_MOVE_ROW_DOWN), 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}


/* ---- hover toolbar and drag reorder helpers (TC-TBL-007 / TC-TBL-008) ---- */

/* The window coordinates of the centre of a table cell, and the table's
 * window rectangle; the table is the first top-level block with role TABLE. */
static int table_cell_center(yamd_app *app, int row, int col, float *wx, float *wy) {
    int bi = -1, i, count = yamd_doc_view_block_count(&app->shell.view);
    const yamd_box *box = NULL, *rb, *cell;
    double pad, top, scroll;
    for (i = 0; i < count; i++) {
        const yamd_box *b = yamd_doc_view_block_box(&app->shell.view, i);
        if (b && b->role == YAMD_BOX_ROLE_TABLE) {
            bi = i;
            box = b;
            break;
        }
    }
    if (!box) return 0;
    rb = box->first_child;
    for (i = 0; i < row && rb; i++) rb = rb->next;
    if (!rb) return 0;
    cell = rb->first_child;
    for (i = 0; i < col && cell; i++) cell = cell->next;
    if (!cell) return 0;
    pad = ((double)app->shell.canvas_w - box->w) / 2.0;
    if (pad < 0.0) pad = 0.0;
    top = yamd_doc_view_block_top(&app->shell.view, bi);
    scroll = yamd_doc_view_scroll_y(&app->shell.view);
    if (wx) *wx = app->shell.canvas_x + (float)(pad + box->x + rb->x + cell->x + cell->w * 0.5);
    if (wy) *wy = app->shell.canvas_y + (float)(top + rb->y + rb->h * 0.5 - scroll);
    return 1;
}

static int table_window_rect(yamd_app *app, float *left, float *top, float *width,
                             float *height) {
    int i, count = yamd_doc_view_block_count(&app->shell.view);
    for (i = 0; i < count; i++) {
        const yamd_box *b = yamd_doc_view_block_box(&app->shell.view, i);
        double pad, t, scroll;
        if (!b || b->role != YAMD_BOX_ROLE_TABLE) continue;
        pad = ((double)app->shell.canvas_w - b->w) / 2.0;
        if (pad < 0.0) pad = 0.0;
        t = yamd_doc_view_block_top(&app->shell.view, i);
        scroll = yamd_doc_view_scroll_y(&app->shell.view);
        if (left) *left = app->shell.canvas_x + (float)pad;
        if (top) *top = app->shell.canvas_y + (float)(t - scroll);
        if (width) *width = (float)b->w;
        if (height) *height = (float)b->h;
        return 1;
    }
    return 0;
}

static cui_rect table_toolbar_button(yamd_ui *ui, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = { 0, 0, 0, 0 };
    cui_push_id(ctx, "table-toolbar-bar");
    cui_widget_rect(ctx, cui_make_id(ctx, label), &r);
    cui_pop_id(ctx);
    return r;
}

static void table_click_at(yamd_app *app, yamd_ui *ui, float wx, float wy) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_mouse_move(ctx, wx, wy);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    table_frame_n(app, ui, 3);
}

static void table_hover_cell(yamd_app *app, yamd_ui *ui, int row, int col) {
    float wx = 0.0f, wy = 0.0f;
    YAMD_CHECK(table_cell_center(app, row, col, &wx, &wy));
    cui_input_mouse_move(yamd_ui_ctx(ui), wx, wy);
    table_frame_n(app, ui, 2);
}

/* TC-TBL-007: the hover toolbar (FR-TBL-003, docs/03 §3.9.3). Hovering a
 * rendered table shows the toolbar above it (below it when there is no room
 * above) and remembers the hovered cell; clicking Left/Center/Right aligns the
 * hovered column (`:---`, `:---:`, `---:`), Add/Delete row and column act on
 * the hovered cell, and Delete table removes the table. Every action is one
 * undo step; leaving the table hides the toolbar; read-only hides it. */
static void case_table_hover_toolbar(void) {
    /* FR-TBL-003 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    cui_rect r;
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);

    /* Hover the body's first cell: toolbar appears and remembers row 1, col 0. */
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);

    /* Left aligns the hovered column with `:---`. */
    r = table_toolbar_button(ui, "Left");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| :--- | --- |\n| c | d |\n");
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Center and Right on the same hovered column; divider source -> yamd_table_col_align. */
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, 0), 0);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, 1), 0);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, 2), -1);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, -1), -1);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, 99), -1);
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Center");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| :---: | --- |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Right");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| ---: | --- |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Alignment follows the hovered column: hovering the second column's
     * cell and clicking Center aligns column 1. */
    table_hover_cell(&app, ui, 1, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 1);
    r = table_toolbar_button(ui, "Center");
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | :---: |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Add row inserts below the hovered row; Delete row removes it. */
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add row");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Delete row");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Add column inserts after the hovered column; Delete column removes the
     * hovered column. */
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add column");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a |  | b |\n| --- | --- | --- |\n| c |  | d |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    table_hover_cell(&app, ui, 1, 1);
    r = table_toolbar_button(ui, "Delete column");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a |\n| --- |\n| c |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Delete table removes the whole block; undo restores it. */
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Delete table");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 2);

    /* Moving the pointer away from the table and its toolbar hides both. */
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
    cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + 30.0f,
                         app.shell.canvas_y + app.shell.canvas_h - 10.0f);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);

    /* Read-only: no hover state and no toolbar. */
    app.doc.readonly_user = 1;
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
    app.doc.readonly_user = 0;

    /* Core alignment: idempotent repeat returns 0, align 0 clears the colons. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    YAMD_CHECK_INT(yamd_edit_table_set_align(&app.doc, 0, 0, 1), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| :--- | --- |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_edit_table_set_align(&app.doc, 0, 0, 1), 0);
    YAMD_CHECK_INT(yamd_edit_table_set_align(&app.doc, 0, 0, 0), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT(yamd_edit_table_set_align(&app.doc, 0, 2, 1), 0);

    /* Toolbar placement: a table with a paragraph above has room and gets the
     * toolbar above it; a table at the top of the document gets it below. */
    {
        const char *with_intro = "text\n\n| a | b |\n| --- | --- |\n| c | d |\n";
        float tl = 0.0f, tt = 0.0f;
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, with_intro, strlen(with_intro)), 1);
        app.doc.caret = app.doc.anchor = 36;
        table_frame_n(&app, ui, 3);
        table_hover_cell(&app, ui, 1, 0);
        YAMD_CHECK(table_window_rect(&app, &tl, &tt, NULL, NULL));
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
        {
            float th = 0.0f, tby0 = (float)app.shell.table_toolbar_y;
            float tby1 = tby0 + (float)app.shell.table_toolbar_h;
            table_window_rect(&app, NULL, &tt, NULL, &th);
            YAMD_CHECK(tby1 <= tt + 0.5f || tby0 >= tt + th - 0.5f);
            YAMD_CHECK(tby0 >= (float)app.shell.canvas_y + 1.0f);
            YAMD_CHECK(tby1 <= (float)(app.shell.canvas_y + app.shell.canvas_h) - 1.0f);
        }
        cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + 10.0f,
                             app.shell.canvas_y + 5.0f);
        table_frame_n(&app, ui, 2);
    }

    /* Toolbar row/column edits keep the caret inside the table even when it
     * is not at the start of the document (regression: relative buffer offset
     * was stored as an absolute document offset). */
    {
        const char *prefixed = "before\n\n| a | b |\n| --- | --- |\n| c | d |\n";
        size_t start = strlen("before\n\n");
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, prefixed, strlen(prefixed)), 1);
        app.doc.caret = app.doc.anchor = start + 26;
        table_frame_n(&app, ui, 3);
        table_hover_cell(&app, ui, 1, 0);
        r = table_toolbar_button(ui, "Add row");
        if (r.w > 0.0f) table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "before\n\n| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
        YAMD_CHECK_INT((int)app.doc.caret, (int)start + 36);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), prefixed);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Drag the row grip (the first column's left padding strip) from row `from`
 * to row `to`, or a column's header top strip from `from` to `to`. */
static void table_drag_row(yamd_app *app, yamd_ui *ui, int from_row, int to_row) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    float fx = 0.0f, fy = 0.0f, tx = 0.0f, ty = 0.0f;
    float left = 0.0f;
    YAMD_CHECK(table_cell_center(app, from_row, 0, &fx, &fy));
    YAMD_CHECK(table_cell_center(app, to_row, 0, &tx, &ty));
    YAMD_CHECK(table_window_rect(app, &left, NULL, NULL, NULL));
    fx = left + 3.0f;
    tx = left + 3.0f;
    cui_input_mouse_move(ctx, fx, fy);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    table_frame(app, ui);
    cui_input_mouse_move(ctx, (fx + tx) * 0.5f, (fy + ty) * 0.5f);
    table_frame(app, ui);
    cui_input_mouse_move(ctx, tx, ty);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    table_frame_n(app, ui, 3);
}

static void table_drag_col(yamd_app *app, yamd_ui *ui, int from_col, int to_col) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    float fx = 0.0f, fy = 0.0f, tx = 0.0f, ty = 0.0f;
    float top = 0.0f;
    YAMD_CHECK(table_cell_center(app, 0, from_col, &fx, &fy));
    YAMD_CHECK(table_cell_center(app, 0, to_col, &tx, &ty));
    YAMD_CHECK(table_window_rect(app, NULL, &top, NULL, NULL));
    fy = top + 2.0f;
    ty = top + 2.0f;
    cui_input_mouse_move(ctx, fx, fy);
    table_frame_n(app, ui, 2);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
    table_frame(app, ui);
    cui_input_mouse_move(ctx, (fx + tx) * 0.5f, fy);
    table_frame(app, ui);
    cui_input_mouse_move(ctx, tx, ty);
    table_frame(app, ui);
    cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
    table_frame_n(app, ui, 3);
}

/* TC-TBL-008: dragging rows and columns (FR-TBL-006). Dragging a body row by
 * the left padding strip moves it to the row under the pointer; dragging a
 * column header by its top strip moves the whole column (delimiter alignment
 * included). Each drag is one undo step and puts the caret in the moved cell;
 * a press without travel, a header-row row drag, and read-only change nothing. */
static void case_table_drag_reorder(void) {
    /* FR-TBL-006 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n| e | f |\n| g | h |\n";
    const char *aligned = "| a | b | c |\n| :--- | ---: | :---: |\n| 1 | 2 | 3 |\n";
    int cols = 0, rows = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Row drag down: body row 1 (c d) past body row 2 (e f). */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 3);
    table_drag_row(&app, ui, 1, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| e | f |\n| c | d |\n| g | h |\n");
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(rows, 4);
    YAMD_CHECK_INT((int)app.doc.caret, 36); /* moved row's first cell */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    table_frame_n(&app, ui, 3);

    /* Row drag up: the last body row (g h) to the first body row. */
    app.doc.caret = app.doc.anchor = 2;
    table_drag_row(&app, ui, 3, 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| g | h |\n| c | d |\n| e | f |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    table_frame_n(&app, ui, 3);

    /* Dragging the header row's strip does nothing; a small move under the
     * drag threshold does nothing either. */
    {
        float left = 0.0f, fx = 0.0f, fy = 0.0f, tx = 0.0f, ty = 0.0f;
        cui_ctx *ctx = yamd_ui_ctx(ui);
        YAMD_CHECK(table_cell_center(&app, 0, 0, &fx, &fy));
        YAMD_CHECK(table_window_rect(&app, &left, NULL, NULL, NULL));
        cui_input_mouse_move(ctx, left + 3.0f, fy);
        table_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        table_frame(&app, ui);
        YAMD_CHECK(table_cell_center(&app, 1, 0, &tx, &ty));
        cui_input_mouse_move(ctx, left + 3.0f, ty);
        table_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        table_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);

        YAMD_CHECK(table_cell_center(&app, 1, 0, &fx, &fy));
        YAMD_CHECK(table_window_rect(&app, &left, NULL, NULL, NULL));
        cui_input_mouse_move(ctx, left + 3.0f, fy);
        table_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        table_frame(&app, ui);
        cui_input_mouse_move(ctx, left + 3.0f, fy + 2.0f);
        table_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        table_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    }

    /* Column drag right: move column 1 (b, right-aligned) past column 2
     * (c, centered). Every row and the delimiter's alignment move with it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, aligned, strlen(aligned)), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 3);
    table_drag_col(&app, ui, 1, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | c | b |\n| :--- | :---: | ---: |\n| 1 | 3 | 2 |\n");
    YAMD_CHECK_INT(table_shape(yamd_doc_text(&app.doc), &cols, &rows), YAMD_MD_TABLE);
    YAMD_CHECK_INT(cols, 3);
    YAMD_CHECK_INT(rows, 2);
    YAMD_CHECK_INT((int)app.doc.caret, 10); /* header cell of moved column "b" */
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), aligned);
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    table_frame_n(&app, ui, 3);

    /* Column drag left: column 2 (c, centered) to the first column. */
    table_drag_col(&app, ui, 2, 0);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| c | a | b |\n| :---: | :--- | ---: |\n| 3 | 1 | 2 |\n");
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), aligned);
    table_frame_n(&app, ui, 3);

    /* A click on the column strip without moving changes nothing. */
    {
        float top = 0.0f, fx = 0.0f, fy = 0.0f;
        cui_ctx *ctx = yamd_ui_ctx(ui);
        YAMD_CHECK(table_cell_center(&app, 0, 1, &fx, &fy));
        YAMD_CHECK(table_window_rect(&app, NULL, &top, NULL, NULL));
        cui_input_mouse_move(ctx, fx, top + 2.0f);
        table_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        table_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        table_frame_n(&app, ui, 3);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), aligned);
    }

    /* Read-only: the drag does not move anything. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 2;
    table_frame_n(&app, ui, 3);
    app.doc.readonly_user = 1;
    table_drag_row(&app, ui, 1, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), table);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* ---- row/column head buttons and over-limit insertion count (TC-TBL-009 / 010) ---- */

static cui_rect table_head_button(yamd_ui *ui, const char *scope, const char *id_str) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id id;
    cui_push_id(ctx, scope);
    id = cui_make_id(ctx, id_str);
    cui_pop_id(ctx);
    return cui_get_rect(ctx, id);
}

/* Generates a `rows`-row (header included), `cols`-column GFM table. */
static void table_generate(char *out, size_t cap, int rows, int cols) {
    size_t used = 0;
    int r, c;
    out[0] = '\0';
    for (r = 0; r < rows; r++) {
        if (used >= cap) break;
        used += (size_t)snprintf(out + used, cap - used, "|");
        for (c = 0; c < cols; c++) {
            if (used >= cap) break;
            if (r == 0)
                used += (size_t)snprintf(out + used, cap - used, " h%d ", c);
            else
                used += (size_t)snprintf(out + used, cap - used, " r%dc%d ", r, c);
            if (used >= cap) break;
            used += (size_t)snprintf(out + used, cap - used, "|");
        }
        if (used >= cap) break;
        used += (size_t)snprintf(out + used, cap - used, "\n");
        if (r == 0) {
            if (used >= cap) break;
            used += (size_t)snprintf(out + used, cap - used, "|");
            for (c = 0; c < cols; c++) {
                if (used >= cap) break;
                used += (size_t)snprintf(out + used, cap - used, " --- |");
            }
            if (used >= cap) break;
            used += (size_t)snprintf(out + used, cap - used, "\n");
        }
    }
}

static void table_dialog_type_number(yamd_app *app, yamd_ui *ui, const char *text) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, CUI_KEY_A, true, CUI_MOD_PRIMARY);
    cui_input_key(ctx, CUI_KEY_A, false, CUI_MOD_PRIMARY);
    table_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_NONE, false, 0);
    cui_input_text(ctx, text);
    table_frame(app, ui);
}

static void table_dialog_confirm(yamd_app *app, yamd_ui *ui) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_input_key(ctx, CUI_KEY_ENTER, true, 0);
    table_frame(app, ui);
    cui_input_key(ctx, CUI_KEY_ENTER, false, 0);
    table_frame_n(app, ui, 2);
}

/* TC-TBL-009: row/column head add/delete buttons (FR-TBL-004, docs/03
 * §3.9.3) and the multi-insert core operations. Hovering a table cell shows a
 * vertical add/delete pair in the left gutter beside the hovered row and a
 * horizontal pair at the hovered column's head; they add or delete that row or
 * column, the pointer can move from the cell onto the buttons without losing
 * the hovered target, the buttons stay clear of the table and toolbar (above
 * the table with enough room, otherwise below it), and read-only hides them. */
static void case_table_head_buttons(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *base = "| a | b |\n| --- | --- |\n| c | d |\n";
    cui_rect add, del, tb, ch;
    int rows = 0, cols = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Core multi-row/multi-column insertion and the shape query. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, base, strlen(base)), 1);
    app.doc.caret = app.doc.anchor = 26; /* body row 1, column 0 */
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 2);
    YAMD_CHECK_INT(cols, 2);

    YAMD_CHECK_INT(yamd_edit_table_insert_rows(&app.doc, 0, 2), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n|  |  |\n");
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 4);
    YAMD_CHECK_INT(cols, 2);
    {
        const char *txt = yamd_doc_text(&app.doc);
        const char *blank = strstr(txt, "|  |  |");
        YAMD_CHECK(blank != NULL);
        if (blank) YAMD_CHECK_INT((int)app.doc.caret, (int)(blank - txt) + 2);
    }
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 1, 2), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a |  |  | b |\n| --- | --- | --- | --- |\n| c |  |  | d |\n");
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 2);
    YAMD_CHECK_INT(cols, 4);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 0, 2), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  |  | a | b |\n| --- | --- | --- | --- |\n|  |  | c | d |\n");
    {
        const char *txt = yamd_doc_text(&app.doc);
        const char *cell = strstr(txt, "c | d");
        YAMD_CHECK(cell != NULL);
        if (cell) YAMD_CHECK_INT((int)app.doc.caret, (int)(cell - txt));
    }
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_insert_rows(&app.doc, 1, 2), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n|  |  |\n|  |  |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 4);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT((int)app.doc.caret, 26);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    /* Two rows above the header: the first becomes the new header, the other
     * falls into the body above the old header. */
    app.doc.caret = app.doc.anchor = 2;
    YAMD_CHECK_INT(yamd_edit_table_insert_rows(&app.doc, 1, 2), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "|  |  |\n| --- | --- |\n|  |  |\n| a | b |\n| c | d |\n");
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 4);
    YAMD_CHECK_INT((int)app.doc.caret, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    app.doc.caret = app.doc.anchor = 26;
    YAMD_CHECK_INT(yamd_edit_table_insert_rows(&app.doc, 0, 0), 0);
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 1, -1), 0);
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 1, 63), 0); /* 2 + 63 > 64 */
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 1, 62), 1); /* 64 columns is accepted */
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(cols, 64);
    YAMD_CHECK_INT(yamd_edit_table_insert_cols(&app.doc, 1, 1), 0);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, "plain text", 10), 1);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 0);

    /* UI: a table at the top of the document gets its column head pair below
     * the table (and the toolbar follows below it), the row pair in the left
     * gutter. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, base, strlen(base)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);

    add = table_head_button(ui, "table-row-head", "###row-add");
    del = table_head_button(ui, "table-row-head", "###row-delete");
    YAMD_CHECK(add.w > 0.0f && add.h > 0.0f);
    YAMD_CHECK(del.w > 0.0f && del.h > 0.0f);
    YAMD_CHECK(add.x + add.w <= (float)app.shell.table_hover_x + 0.5f);
    YAMD_CHECK(del.y > add.y);
    {
        /* The pair is a compact floating card centred on the hovered row,
         * wholly in the left gutter (never over the table's drag strip), with
         * equal square buttons and only a small overhang past a short
         * single-line row's text band. */
        double rl = 0.0, rt = 0.0, rw = 0.0, rh = 0.0;
        double row_top, row_bottom, pair_mid, row_mid;
        YAMD_CHECK(yamd_doc_view_table_cell_rect(&app.shell.view, app.shell.table_hover_block,
                                                 app.shell.table_hover_row, 0, &rl, &rt, &rw,
                                                 &rh));
        row_top = (double)app.shell.canvas_y + rt;
        row_bottom = row_top + rh;
        pair_mid = ((double)add.y + (double)del.y + (double)del.h) * 0.5;
        row_mid = (row_top + row_bottom) * 0.5;
        YAMD_CHECK(fabs(pair_mid - row_mid) <= 1.0);
        YAMD_CHECK((double)add.y >= row_top - 8.5);
        YAMD_CHECK((double)del.y + (double)del.h <= row_bottom + 8.5);
        YAMD_CHECK(del.y >= add.y + add.h - 0.5f);
        YAMD_CHECK(add.w > 19.5f && add.w < 20.5f);
        YAMD_CHECK(add.h > 19.5f && add.h < 20.5f);
        YAMD_CHECK(del.w > 19.5f && del.w < 20.5f);
        YAMD_CHECK(del.h > 19.5f && del.h < 20.5f);
    }
    ch = table_head_button(ui, "table-column-head", "###col-add");
    YAMD_CHECK(ch.w > 0.0f && ch.h > 0.0f);
    YAMD_CHECK(ch.y >= (float)(app.shell.table_hover_y + app.shell.table_hover_h) - 0.5f);
    tb.x = (float)app.shell.table_toolbar_x;
    tb.y = (float)app.shell.table_toolbar_y;
    tb.w = (float)app.shell.table_toolbar_w;
    tb.h = (float)app.shell.table_toolbar_h;
    YAMD_CHECK(tb.y >= ch.y + ch.h - 0.5f);

    /* Moving from the cell onto the row head buttons keeps the hover target. */
    cui_input_mouse_move(yamd_ui_ctx(ui), add.x + add.w * 0.5f, add.y + add.h * 0.5f);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);

    /* Row head add inserts below the hovered row; delete removes it. */
    table_click_at(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
    table_frame_n(&app, ui, 2);

    table_hover_cell(&app, ui, 1, 0);
    del = table_head_button(ui, "table-row-head", "###row-delete");
    YAMD_CHECK(del.w > 0.0f && del.h > 0.0f);
    table_click_at(&app, ui, del.x + del.w * 0.5f, del.y + del.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
    table_frame_n(&app, ui, 2);

    /* Column head add inserts right of the hovered column; delete removes it. */
    table_hover_cell(&app, ui, 1, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 1);
    add = table_head_button(ui, "table-column-head", "###col-add");
    YAMD_CHECK(add.w > 0.0f && add.h > 0.0f);
    {
        cui_rect cdel = table_head_button(ui, "table-column-head", "###col-delete");
        float cx = 0.0f, cy = 0.0f;
        double lo = add.x < cdel.x ? add.x : cdel.x;
        double hi = add.x + add.w > cdel.x + cdel.w ? add.x + add.w : cdel.x + cdel.w;
        YAMD_CHECK(table_cell_center(&app, 0, 1, &cx, &cy));
        YAMD_CHECK(fabs((lo + hi) * 0.5 - (double)cx) < 4.0);
        YAMD_CHECK(cdel.w > 0.0f && cdel.h > 0.0f);
    }
    table_click_at(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                   "| a | b |  |\n| --- | --- | --- |\n| c | d |  |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
    table_frame_n(&app, ui, 2);

    table_hover_cell(&app, ui, 1, 0);
    del = table_head_button(ui, "table-column-head", "###col-delete");
    YAMD_CHECK(del.w > 0.0f && del.h > 0.0f);
    table_click_at(&app, ui, del.x + del.w * 0.5f, del.y + del.h * 0.5f);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| b |\n| --- |\n| d |\n");
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
    table_frame_n(&app, ui, 2);

    /* With room above the table the column head pair sits above the table and
     * the toolbar stacks above the pair, without overlapping either. */
    {
        const char *pushed =
            "one\n\ntwo\n\nthree\n\nfour\n\nfive\n\n| a | b |\n| --- | --- |\n| c | d |\n";
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, pushed, strlen(pushed)), 1);
        app.doc.caret = app.doc.anchor = 62;
        table_frame_n(&app, ui, 3);
        table_hover_cell(&app, ui, 1, 0);
        YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);
        ch = table_head_button(ui, "table-column-head", "###col-add");
        YAMD_CHECK(ch.w > 0.0f && ch.h > 0.0f);
        YAMD_CHECK(ch.y + ch.h <= (float)app.shell.table_hover_y + 0.5f);
        YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <=
                   app.shell.table_column_head_y + 0.5);
        {
            float tx = (float)app.shell.table_toolbar_x, ty = (float)app.shell.table_toolbar_y;
            float tw = (float)app.shell.table_toolbar_w, th = (float)app.shell.table_toolbar_h;
            int overlap = !(tx + tw <= ch.x || ch.x + ch.w <= tx || ty + th <= ch.y ||
                            ch.y + ch.h <= ty);
            YAMD_CHECK(!overlap);
        }
    }

    /* Leaving the table and its controls hides both pairs. */
    table_frame_n(&app, ui, 2);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
    cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + 30.0f,
                         app.shell.canvas_y + app.shell.canvas_h - 10.0f);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);

    /* Read-only: no hover, no head buttons. */
    app.doc.readonly_user = 1;
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);
    app.doc.readonly_user = 0;

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-010: over-limit insertion count (FR-TBL-004). Adding one row to a
 * table that already has 10 rows, or one column to a table with 6 columns,
 * opens an "Insert Rows"/"Insert Columns" dialog asking how many to add
 * (default 1, Enter inserts, Esc/Cancel cancels, one undo step); smaller
 * tables still add one directly, the two limits are independent, and other
 * commands are blocked while the dialog is open. */
static void case_table_count_dialog(void) {
    /* FR-TBL-004 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char src[4096], original[4096];
    cui_rect r, add;
    int rows = 0, cols = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* 9 rows: Add row still inserts one immediately (10 rows is the boundary;
     * the table is allowed to reach 10 without asking). */
    table_generate(src, sizeof src, 9, 2);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add row");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 10);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* 10 rows: clicking Add row opens the count dialog instead. Enter with
     * the default 1 would add one; we enter 3 and confirm. */
    table_generate(src, sizeof src, 10, 2);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add row");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 1);
    YAMD_CHECK_INT(app.shell.table_count_kind, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 10);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_TABLE), 0);
    YAMD_CHECK_INT(app.shell.table_dialog_open, 0);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);
    r = table_dialog_rect(ui, "Insert Rows", "table-count");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    YAMD_CHECK(app.shell.table_count_value == 1.0);
    table_dialog_type_number(&app, ui, "3");
    table_dialog_confirm(&app, ui);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 13);
    YAMD_CHECK_INT(cols, 2);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* Esc closes the dialog without changing the table; the row count stays
     * at 10. */
    table_frame_n(&app, ui, 2);
    table_hover_cell(&app, ui, 1, 0);
    add = table_head_button(ui, "table-row-head", "###row-add");
    YAMD_CHECK(add.w > 0.0f && add.h > 0.0f);
    table_click_at(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 1);
    table_frame_n(&app, ui, 2);
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_input_key(ctx, CUI_KEY_ESCAPE, true, 0);
        table_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_ESCAPE, false, 0);
        table_frame_n(&app, ui, 2);
    }
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 10);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), src);

    /* 6 rows x 6 columns: Add row is still immediate (only 6 rows), while
     * Add column opens the column count dialog; Cancel adds nothing. */
    table_generate(src, sizeof src, 6, 6);
    do { char *dst_p = original; size_t mn = strlen(src); if (mn >= sizeof original) mn = sizeof original - 1; memcpy(dst_p, src, mn); dst_p[mn] = '\0'; } while (0);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add row");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 7);
    YAMD_CHECK_INT(cols, 6);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), original);
    table_frame_n(&app, ui, 2);

    table_hover_cell(&app, ui, 1, 0);
    r = table_toolbar_button(ui, "Add column");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    table_click_at(&app, ui, r.x + r.w * 0.5f, r.y + r.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 1);
    YAMD_CHECK_INT(app.shell.table_count_kind, 1);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(cols, 6);
    table_frame_n(&app, ui, 2);
    r = table_dialog_rect(ui, "Insert Columns", "table-count");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    {
        cui_rect cancel;
        cancel = table_dialog_rect(ui, "Insert Columns", "Cancel");
        YAMD_CHECK(cancel.w > 0.0f && cancel.h > 0.0f);
        if (cancel.w > 0.0f && cancel.h > 0.0f)
            table_click(&app, ui, cancel.x + cancel.w * 0.5f, cancel.y + cancel.h * 0.5f);
    }
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 6);
    YAMD_CHECK_INT(cols, 6);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), original);

    /* Confirm 2 columns through the column head plus button (column 1):
     * adds 2 columns right of the hovered column in one undo step. */
    table_frame_n(&app, ui, 2);
    table_hover_cell(&app, ui, 1, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 1);
    add = table_head_button(ui, "table-column-head", "###col-add");
    YAMD_CHECK(add.w > 0.0f && add.h > 0.0f);
    table_click_at(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 1);
    YAMD_CHECK_INT(app.shell.table_count_kind, 1);
    table_frame_n(&app, ui, 2);
    r = table_dialog_rect(ui, "Insert Columns", "table-count");
    YAMD_CHECK(r.w > 0.0f && r.h > 0.0f);
    table_dialog_type_number(&app, ui, "2");
    table_dialog_confirm(&app, ui);
    YAMD_CHECK_INT(app.shell.table_count_dialog_open, 0);
    YAMD_CHECK_INT(yamd_table_shape_at(&app.doc, 0, &rows, &cols), 1);
    YAMD_CHECK_INT(rows, 6);
    YAMD_CHECK_INT(cols, 8);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), original);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}


/* TC-TBL-011: high-DPI button hit areas. The platform backend converts
 * physical pointer coordinates to CUI's logical points by dividing by the DPI
 * scale, so a 2x window keeps the same 20pt-wide head buttons and their whole
 * rectangles stay clickable. Run the hover/click flow at 1.0, 1.25, 1.5 and
 * 2.0: logical button rectangles keep their sizes, clicks near each button's
 * inner edges trigger add/delete, and a click in the gap between the two
 * column head buttons does nothing. */
static void case_table_head_hidpi(void) {
    static const float scales[] = {1.0f, 1.25f, 1.5f, 2.0f};
    const char *base = "| a | b |\n| --- | --- |\n| c | d |\n";
    int si;

    for (si = 0; si < (int)(sizeof scales / sizeof scales[0]); si++) {
        float scale = scales[si];
        yamd_ui *ui = yamd_ui_create(800, 600, scale);
        yamd_app app;
        cui_rect add, del;

        YAMD_CHECK(ui != NULL);
        if (!ui) return;
        yamd_app_init(&app);
        YAMD_CHECK(fabs((double)yamd_ui_scale(ui) - (double)scale) < 0.001);

        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, base, strlen(base)), 1);
        app.doc.caret = app.doc.anchor = 26;
        table_frame_n(&app, ui, 3);
        table_hover_cell(&app, ui, 1, 0);
        YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
        YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
        YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);

        /* Logical geometry is DPI-independent: 20pt square buttons in both
         * the row card and the column card. */
        add = table_head_button(ui, "table-row-head", "###row-add");
        del = table_head_button(ui, "table-row-head", "###row-delete");
        YAMD_CHECK(add.w > 19.5f && add.w < 20.5f);
        YAMD_CHECK(del.w > 19.5f && del.w < 20.5f);
        YAMD_CHECK(add.h > 19.5f && add.h < 20.5f);
        YAMD_CHECK(del.h > 19.5f && del.h < 20.5f);
        YAMD_CHECK(del.y >= add.y + add.h - 0.5f);
        {
            cui_rect ca = table_head_button(ui, "table-column-head", "###col-add");
            cui_rect cd = table_head_button(ui, "table-column-head", "###col-delete");
            YAMD_CHECK(ca.w > 19.5f && ca.w < 20.5f);
            YAMD_CHECK(ca.h > 19.5f && ca.h < 20.5f);
            YAMD_CHECK(cd.w > 19.5f && cd.w < 20.5f);
            YAMD_CHECK(cd.h > 19.5f && cd.h < 20.5f);
            YAMD_CHECK(fabs((double)(cd.x - (ca.x + ca.w))) <= 3.0);

            /* Click inside the far corner of the column head add button. */
            table_click_at(&app, ui, ca.x + ca.w - 2.0f, ca.y + ca.h - 2.0f);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                           "| a |  | b |\n| --- | --- | --- |\n| c |  | d |\n");
            YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
            table_frame_n(&app, ui, 2);

            /* A click in the gap between the two column head buttons is
             * caught by the overlay and changes nothing. */
            table_hover_cell(&app, ui, 1, 0);
            ca = table_head_button(ui, "table-column-head", "###col-add");
            cd = table_head_button(ui, "table-column-head", "###col-delete");
            YAMD_CHECK(cd.x >= ca.x + ca.w);
            table_click_at(&app, ui, (ca.x + ca.w + cd.x) * 0.5f, ca.y + ca.h * 0.5f);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
            table_frame_n(&app, ui, 2);

            /* Click inside the opposite corner of the column delete button. */
            table_hover_cell(&app, ui, 1, 0);
            cd = table_head_button(ui, "table-column-head", "###col-delete");
            table_click_at(&app, ui, cd.x + 2.0f, cd.y + 2.0f);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| b |\n| --- |\n| d |\n");
            YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
            YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
            table_frame_n(&app, ui, 2);
        }

        /* Row head edges: `-` near its top-right, then `+` near bottom-left. */
        table_hover_cell(&app, ui, 1, 0);
        del = table_head_button(ui, "table-row-head", "###row-delete");
        table_click_at(&app, ui, del.x + del.w - 2.0f, del.y + 2.0f);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n");
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);
        table_frame_n(&app, ui, 2);

        table_hover_cell(&app, ui, 1, 0);
        add = table_head_button(ui, "table-row-head", "###row-add");
        table_click_at(&app, ui, add.x + 2.0f, add.y + add.h - 2.0f);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc),
                       "| a | b |\n| --- | --- |\n| c | d |\n|  |  |\n");
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), base);

        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }
}

/* ---- hover bridge and floating control styling (TC-TBL-012) ---- */

static unsigned int table_pixel(const unsigned char *rgba, int width, int x, int y) {
    const unsigned char *p = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) |
           ((unsigned int)p[3] << 24);
}

static int table_pixel_red(unsigned int px) {
    int r = (int)(px & 255u), g = (int)((px >> 8) & 255u), b = (int)((px >> 16) & 255u);
    /* includes the anti-aliased edge of a red glyph blended into a light card */
    return r > 150 && r - g > 55 && r - b > 55;
}

/* Counts strongly red pixels in a window rectangle (the red icon or label of
 * a ghost danger button, which must be a small part of the button). */
static int table_red_pixels(const unsigned char *rgba, int width, cui_rect r) {
    int x, y, n = 0;
    int x0 = (int)r.x, y0 = (int)r.y, x1 = (int)(r.x + r.w + 0.5f), y1 = (int)(r.y + r.h + 0.5f);
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++)
            if (table_pixel_red(table_pixel(rgba, width, x, y))) n++;
    return n;
}

/* Moves the pointer in one-point steps from (x0,y0) to (x1,y1), advancing one
 * frame per step (as a real pointer crossing the gap would), and counts the
 * steps on which the hovered table or one of its three controls was lost. */
static int table_glide_lost(yamd_app *app, yamd_ui *ui, float x0, float y0, float x1, float y1) {
    float dx = x1 - x0, dy = y1 - y0;
    float adx = dx < 0.0f ? -dx : dx, ady = dy < 0.0f ? -dy : dy;
    int steps = (int)ceilf(adx > ady ? adx : ady);
    int i, lost = 0;
    if (steps < 1) steps = 1;
    for (i = 1; i <= steps; i++) {
        float t = (float)i / (float)steps;
        cui_input_mouse_move(yamd_ui_ctx(ui), x0 + dx * t, y0 + dy * t);
        table_frame(app, ui);
        if (app->shell.table_hover_valid != 1 || app->shell.table_toolbar_shown != 1 ||
            app->shell.table_row_head_shown != 1 || app->shell.table_column_head_shown != 1)
            lost++;
    }
    return lost;
}

/* TC-TBL-012: table hover controls (FR-TBL-003/004): the cards stay up while
 * the pointer glides in one-point steps from a cell across the gaps to the
 * row head, column head and toolbar buttons (the target cell never changes on
 * the way), moving away hides them at once, all controls sit inside their
 * floating cards with equal square head buttons, and the delete actions are
 * ghost buttons with a red icon/label rather than solid red blocks. */
static void case_table_hover_controls(void) {
    /* FR-TBL-003 */
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c | d |\n";
    const char *pushed =
        "one\n\ntwo\n\nthree\n\nfour\n\nfive\n\n| a | b |\n| --- | --- |\n| c | d |\n";
    static const char *const labels[8] = { "Left",     "Center",       "Right",
                                           "Add row",  "Delete row",   "Add column",
                                           "Delete column", "Delete table" };
    unsigned char *fb;
    cui_rect btns[8], add, del, ca, cd;
    float cx = 0.0f, cy = 0.0f, tl = 0.0f, tt = 0.0f;
    int i;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    fb = (unsigned char *)malloc(800u * 600u * 4u);
    YAMD_CHECK(fb != NULL);
    if (!fb) {
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
        return;
    }

    /* 1. Table at the top: the row card is in the left gutter, the column
     * card and toolbar sit below the table. Glide from the hovered cell to
     * every head/toolbar button through the gaps; no frame may lose them. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 26;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    YAMD_CHECK(table_cell_center(&app, 1, 0, &cx, &cy));

    add = table_head_button(ui, "table-row-head", "###row-add");
    del = table_head_button(ui, "table-row-head", "###row-delete");
    ca = table_head_button(ui, "table-column-head", "###col-add");
    cd = table_head_button(ui, "table-column-head", "###col-delete");
    YAMD_CHECK(add.w > 0.0f && add.h > 0.0f && del.w > 0.0f && del.h > 0.0f);
    YAMD_CHECK(ca.w > 0.0f && ca.h > 0.0f && cd.w > 0.0f && cd.h > 0.0f);

    /* Equal square buttons in both cards, laid out along the card's axis. */
    YAMD_CHECK(fabsf(add.w - del.w) < 0.5f && fabsf(add.h - del.h) < 0.5f);
    YAMD_CHECK(fabsf(add.w - add.h) < 0.5f);
    YAMD_CHECK(fabsf(ca.w - add.w) < 0.5f && fabsf(ca.h - add.h) < 0.5f);
    YAMD_CHECK(del.y >= add.y + add.h - 0.5f);
    YAMD_CHECK(cd.x >= ca.x + ca.w - 0.5f);
    /* Cards wrap their buttons with a small inset and stay off the table. */
    YAMD_CHECK((float)app.shell.table_row_head_x <= add.x + 0.5f);
    YAMD_CHECK(add.x + add.w <= (float)app.shell.table_row_head_x +
                                      (float)app.shell.table_row_head_w + 0.5f);
    YAMD_CHECK((float)app.shell.table_row_head_y <= add.y + 0.5f);
    YAMD_CHECK(del.y + del.h <= (float)app.shell.table_row_head_y +
                                    (float)app.shell.table_row_head_h + 0.5f);
    YAMD_CHECK(add.x + add.w <= (float)app.shell.table_hover_x + 0.5f);
    YAMD_CHECK((float)app.shell.table_column_head_x <= ca.x + 0.5f);
    YAMD_CHECK(cd.x + cd.w <= (float)app.shell.table_column_head_x +
                                  (float)app.shell.table_column_head_w + 0.5f);
    YAMD_CHECK((float)app.shell.table_column_head_y <= ca.y + 0.5f);
    YAMD_CHECK(ca.y + ca.h <= (float)app.shell.table_column_head_y +
                                  (float)app.shell.table_column_head_h + 0.5f);

    /* Every toolbar button lives inside the toolbar card with room to spare;
     * the overlay rectangle reported for hover retention is the same card. */
    YAMD_CHECK(app.shell.table_toolbar_h >= 24.0f + 2.0f);
    for (i = 0; i < 8; i++) {
        btns[i] = table_toolbar_button(ui, labels[i]);
        YAMD_CHECK(btns[i].w > 0.0f && btns[i].h > 0.0f);
        YAMD_CHECK(btns[i].h <= (float)app.shell.table_toolbar_h - 2.0f);
        YAMD_CHECK(btns[i].x >= app.shell.table_toolbar_x - 0.5f);
        YAMD_CHECK(btns[i].y >= app.shell.table_toolbar_y - 0.5f);
        YAMD_CHECK(btns[i].x + btns[i].w <=
                   app.shell.table_toolbar_x + app.shell.table_toolbar_w + 0.5f);
        YAMD_CHECK(btns[i].y + btns[i].h <=
                   app.shell.table_toolbar_y + app.shell.table_toolbar_h + 0.5f);
        /* Compact icon-only buttons are square 30pt targets. */
        YAMD_CHECK_NEAR(btns[i].w, 30.0, 0.6);
        YAMD_CHECK_NEAR(btns[i].h, 30.0, 0.6);
        YAMD_CHECK_NEAR(btns[i].w, btns[i].h, 0.1);
    }
    /* Four raised groups: inner steps are tighter than the gaps between groups. */
    YAMD_CHECK(btns[1].x - btns[0].x < btns[3].x - btns[2].x - 5.0f);
    YAMD_CHECK(btns[4].x - btns[3].x < btns[5].x - btns[4].x - 5.0f);
    YAMD_CHECK(btns[6].x - btns[5].x < btns[7].x - btns[6].x - 5.0f);
    /* The compact card hugs its content and is centred over the wider table. */
    YAMD_CHECK(app.shell.table_toolbar_w < app.shell.table_hover_w);
    YAMD_CHECK(fabs((app.shell.table_toolbar_x + app.shell.table_toolbar_w * 0.5) -
                    (app.shell.table_hover_x + app.shell.table_hover_w * 0.5)) <= 1.0);

    /* Glide from the cell to the row head add button, back, then to the
     * column head delete button, back, then to a toolbar button. */
    YAMD_CHECK_INT(table_glide_lost(&app, ui, cx, cy, add.x + add.w * 0.5f,
                                    add.y + add.h * 0.5f),
                   0);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    add = table_head_button(ui, "table-row-head", "###row-add");
    YAMD_CHECK_INT(table_glide_lost(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f, cx,
                                    cy),
                   0);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    cd = table_head_button(ui, "table-column-head", "###col-delete");
    YAMD_CHECK_INT(table_glide_lost(&app, ui, cx, cy, cd.x + cd.w * 0.5f,
                                    cd.y + cd.h * 0.5f),
                   0);
    YAMD_CHECK_INT(app.shell.table_hover_row, 1);
    YAMD_CHECK_INT(app.shell.table_hover_col, 0);
    cd = table_head_button(ui, "table-column-head", "###col-delete");
    YAMD_CHECK_INT(table_glide_lost(&app, ui, cd.x + cd.w * 0.5f, cd.y + cd.h * 0.5f, cx,
                                    cy),
                   0);
    btns[6] = table_toolbar_button(ui, "Delete column");
    YAMD_CHECK_INT(table_glide_lost(&app, ui, cx, cy, btns[6].x + btns[6].w * 0.5f,
                                    btns[6].y + btns[6].h * 0.5f),
                   0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    btns[6] = table_toolbar_button(ui, "Delete column");
    YAMD_CHECK_INT(table_glide_lost(&app, ui, btns[6].x + btns[6].w * 0.5f,
                                    btns[6].y + btns[6].h * 0.5f, cx, cy),
                   0);

    /* 2. Styling at rest: render the frame with the pointer back on the cell
     * (no button hovered). A ghost delete button shows the same card/surface
     * background as its add sibling; only its glyph is red, not a solid red
     * pill or block. */
    table_hover_cell(&app, ui, 1, 0);
    memset(fb, 0, 800u * 600u * 4u);
    yamd_ui_render(ui, fb, 800, 600);
    add = table_head_button(ui, "table-row-head", "###row-add");
    del = table_head_button(ui, "table-row-head", "###row-delete");
    {
        unsigned int a_bg = table_pixel(fb, 800, (int)(add.x + 5.0f), (int)(add.y + 5.0f));
        unsigned int d_bg = table_pixel(fb, 800, (int)(del.x + 5.0f), (int)(del.y + 5.0f));
        unsigned int l_bg = table_pixel(fb, 800, (int)(btns[0].x + 4.0f),
                                        (int)(btns[0].y + 3.0f));
        unsigned int t_bg = table_pixel(fb, 800, (int)(btns[7].x + 4.0f),
                                        (int)(btns[7].y + 3.0f));
        unsigned int card_bg = table_pixel(fb, 800,
                                           (int)((btns[0].x + btns[0].w + btns[1].x) * 0.5f),
                                           (int)(btns[0].y + btns[0].h * 0.5f));
        YAMD_CHECK(!table_pixel_red(a_bg));
        YAMD_CHECK(!table_pixel_red(d_bg));
        YAMD_CHECK(a_bg == d_bg);
        YAMD_CHECK(!table_pixel_red(l_bg));
        YAMD_CHECK(!table_pixel_red(t_bg));
        YAMD_CHECK(l_bg == t_bg);
        /* Toolbar buttons are ghosts on the card surface, not filled chips. */
        YAMD_CHECK(l_bg == card_bg);
        /* Only the delete controls carry red, and only in a small glyph/label
         * area rather than a solid red block. */
        YAMD_CHECK_INT(table_red_pixels(fb, 800, add), 0);
        YAMD_CHECK_INT(table_red_pixels(fb, 800, ca), 0);
        YAMD_CHECK_INT(table_red_pixels(fb, 800, btns[0]), 0);
        YAMD_CHECK_INT(table_red_pixels(fb, 800, btns[1]), 0);
        YAMD_CHECK_INT(table_red_pixels(fb, 800, btns[2]), 0);
        YAMD_CHECK(table_red_pixels(fb, 800, del) > 0);
        YAMD_CHECK(table_red_pixels(fb, 800, cd) > 0);
        YAMD_CHECK(table_red_pixels(fb, 800, btns[4]) > 0);
        YAMD_CHECK(table_red_pixels(fb, 800, btns[6]) > 0);
        YAMD_CHECK(table_red_pixels(fb, 800, btns[7]) > 0);
        YAMD_CHECK(table_red_pixels(fb, 800, btns[7]) <
                   (int)(btns[7].w * btns[7].h * 0.35f));
    }

    /* 3. Moving away from the table and its cards hides them at once. */
    cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + 30.0f,
                         app.shell.canvas_y + app.shell.canvas_h - 10.0f);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);

    /* 4. With paragraphs above the table the toolbar sits above the column
     * card, which sits above the table; gliding from the cell up to the
     * toolbar's Delete table button through both gaps never loses it. */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, pushed, strlen(pushed)), 1);
    app.doc.caret = app.doc.anchor = 62;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);
    YAMD_CHECK(table_cell_center(&app, 1, 0, &cx, &cy));
    YAMD_CHECK(table_window_rect(&app, &tl, &tt, NULL, NULL));
    YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5);
    YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <=
               app.shell.table_column_head_y + 0.5);
    YAMD_CHECK(app.shell.table_column_head_y + app.shell.table_column_head_h <= (double)tt + 0.5);
    btns[7] = table_toolbar_button(ui, "Delete table");
    YAMD_CHECK(btns[7].w > 0.0f && btns[7].h > 0.0f);
    YAMD_CHECK_INT(table_glide_lost(&app, ui, cx, cy, btns[7].x + btns[7].w * 0.5f,
                                    btns[7].y + btns[7].h * 0.5f),
                   0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    /* Crossing cells on the diagonal updates the target; what matters is a
     * live cell target and every control still up. */
    YAMD_CHECK(app.shell.table_hover_row >= 0 && app.shell.table_hover_row <= 1);
    YAMD_CHECK(app.shell.table_hover_col >= 0 && app.shell.table_hover_col <= 1);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);
    /* And the arrived-at Delete table button actually receives the click. */
    table_click_at(&app, ui, btns[7].x + btns[7].w * 0.5f, btns[7].y + btns[7].h * 0.5f);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "| a |") == NULL);
    YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "five") != NULL);
    YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), pushed);

    /* 5. An eight-column table: hover the rightmost cell and glide to its
     * column head delete button near the right edge; the bridge box must span
     * the table's full width, not only the toolbar's span. */
    {
        char wide[2048];
        float wcx = 0.0f, wcy = 0.0f;
        cui_rect wdel;
        table_generate(wide, sizeof wide, 3, 8);
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, wide, strlen(wide)), 1);
        app.doc.caret = app.doc.anchor = 26;
        table_frame_n(&app, ui, 3);
        table_hover_cell(&app, ui, 1, 7);
        YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
        YAMD_CHECK_INT(app.shell.table_hover_col, 7);
        YAMD_CHECK(table_cell_center(&app, 1, 7, &wcx, &wcy));
        wdel = table_head_button(ui, "table-column-head", "###col-delete");
        YAMD_CHECK(wdel.w > 0.0f && wdel.h > 0.0f);
        YAMD_CHECK_INT(table_glide_lost(&app, ui, wcx, wcy, wdel.x + wdel.w * 0.5f,
                                        wdel.y + wdel.h * 0.5f),
                       0);
        YAMD_CHECK_INT(app.shell.table_hover_col, 7);
    }

    free(fb);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-013: the hover controls follow the table's document geometry, not a
 * cached screen rectangle. Scrolling the table away from a stationary pointer
 * hides the toolbar and head cards instead of leaving them floating at their
 * old window position over unrelated text; scrolling a long table under the
 * pointer keeps the controls attached to the newly hovered row (the row card
 * centres on it and Delete row removes it); editing from the toolbar keeps
 * them anchored to the table, and deleting the table removes them. */
static void table_wheel(yamd_app *app, yamd_ui *ui, float x, float y, float dy) {
    yamd_ui_push_scroll(ui, x, y, 0.0f, dy);
    table_frame_n(app, ui, 3);
}

static void case_table_hover_scroll(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    char doc[24576];
    char saved[24576];
    size_t used = 0;
    int k, n;
    float mx = 0.0f, my = 0.0f, tl = 0.0f, tt = 0.0f, tw = 0.0f, th = 0.0f;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* 1. Scroll the table away from the stationary pointer. The pointer was
     * on a cell, so the toolbar/head cards were up; moving the document far
     * enough that the table sits above the pointer must hide them rather
     * than leave them at the old window coordinates over the tail text. */
    used += (size_t)snprintf(doc + used, sizeof doc - used, "intro one\n\nintro two\n\n");
    table_generate(doc + used, sizeof doc - used, 3, 2);
    used = strlen(doc);
    used += (size_t)snprintf(doc + used, sizeof doc - used, "\n");
    for (k = 0; k < 45 && used + 64 < sizeof doc; k++)
        used += (size_t)snprintf(doc + used, sizeof doc - used, "tail paragraph %d\n\n", k);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, used), 1);
    app.doc.caret = app.doc.anchor = 0;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);
    YAMD_CHECK(table_cell_center(&app, 1, 0, &mx, &my));
    YAMD_CHECK(table_window_rect(&app, &tl, &tt, &tw, &th));
    /* One notch with the pointer held still: the first frame that measures
     * the new offset must not keep the cards at their old screen rectangle. */
    yamd_ui_push_scroll(ui, mx, my, 0.0f, -1.0f);
    table_frame(&app, ui);
    table_frame(&app, ui);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 0.0);
    YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
    YAMD_CHECK((double)tt + (double)th < (double)my - 5.0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);
    for (n = 0; n < 40; n++) {
        YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
        if ((double)tt + (double)th < (double)my - 10.0) break;
        table_wheel(&app, ui, mx, my, -1.0f);
    }
    YAMD_CHECK(n < 40);
    YAMD_CHECK(yamd_doc_view_scroll_y(&app.shell.view) > 0.0);
    YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
    YAMD_CHECK((double)tt + (double)th < (double)my - 10.0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
    YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
    YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);

    /* Moving the pointer back onto the scrolled table brings the controls
     * back at the table's new position. */
    YAMD_CHECK(table_cell_center(&app, 1, 0, &mx, &my));
    cui_input_mouse_move(yamd_ui_ctx(ui), mx, my);
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
    YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
    YAMD_CHECK(fabs(app.shell.table_hover_y - (double)tt) <= 0.5);
    YAMD_CHECK(fabs(app.shell.table_hover_h - (double)th) <= 0.5);
    YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5 ||
               app.shell.table_toolbar_y >= (double)tt + (double)th - 0.5);
    /* Moving onto the toolbar at this scroll offset keeps the refreshed
     * table rectangle (with the scroll already subtracted) anchored. */
    {
        cui_rect tb = table_toolbar_button(ui, "Delete table");
        YAMD_CHECK(tb.w > 0.0f && tb.h > 0.0f);
        cui_input_mouse_move(yamd_ui_ctx(ui), tb.x + tb.w * 0.5f, tb.y + tb.h * 0.5f);
        table_frame_n(&app, ui, 3);
        YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
        YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
        YAMD_CHECK(fabs(app.shell.table_hover_y - (double)tt) <= 0.5);
        YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5 ||
                   app.shell.table_toolbar_y >= (double)tt + (double)th - 0.5);
    }

    /* 2. A long table that still covers the pointer after a notch: the hover
     * hit is recomputed at the new scroll, so the row target advances and the
     * cards move up with the table instead of staying behind. */
    used = 0;
    used += (size_t)snprintf(doc + used, sizeof doc - used, "intro one\n\nintro two\n\n");
    table_generate(doc + used, sizeof doc - used, 14, 3);
    used = strlen(doc);
    used += (size_t)snprintf(doc + used, sizeof doc - used, "\n");
    for (k = 0; k < 35 && used + 64 < sizeof doc; k++)
        used += (size_t)snprintf(doc + used, sizeof doc - used, "trail %d\n\n", k);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, used), 1);
    app.doc.caret = app.doc.anchor = 0;
    table_frame_n(&app, ui, 3);
    table_hover_cell(&app, ui, 5, 1);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    YAMD_CHECK_INT(app.shell.table_hover_row, 5);
    YAMD_CHECK_INT(app.shell.table_hover_col, 1);
    YAMD_CHECK(table_cell_center(&app, 5, 1, &mx, &my));
    {
        double old_scroll = yamd_doc_view_scroll_y(&app.shell.view);
        double old_y = app.shell.table_hover_y;
        double old_x = app.shell.table_hover_x;
        double old_toolbar_y = app.shell.table_toolbar_y;
        double new_scroll;
        int row;
        char label[32];
        cui_rect del;
        float cx = 0.0f, cy = 0.0f, card_cy = 0.0f;

        table_wheel(&app, ui, mx, my, -1.0f);
        new_scroll = yamd_doc_view_scroll_y(&app.shell.view);
        row = app.shell.table_hover_row;
        YAMD_CHECK(new_scroll > old_scroll + 1.0);
        YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
        YAMD_CHECK_INT(app.shell.table_hover_col, 1);
        YAMD_CHECK(row > 5 && row < 14);
        YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
        YAMD_CHECK(fabs(app.shell.table_hover_y - (double)tt) <= 0.5);
        YAMD_CHECK(fabs(app.shell.table_hover_h - (double)th) <= 0.5);
        YAMD_CHECK(fabs(app.shell.table_hover_x - old_x) <= 0.5);
        YAMD_CHECK(fabs((old_y - app.shell.table_hover_y) - (new_scroll - old_scroll)) <= 0.5);
        YAMD_CHECK(app.shell.table_toolbar_y < old_toolbar_y - 10.0);
        YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5 ||
                   app.shell.table_toolbar_y >= (double)tt + (double)th - 0.5);
        /* The row card centres on the newly hovered row, not the old one. */
        YAMD_CHECK(table_cell_center(&app, row, 1, &cx, &cy));
        YAMD_CHECK(fabsf(cx - mx) <= 0.5f);
        YAMD_CHECK(fabsf(cy - my) < 40.0f);
        card_cy = (float)(app.shell.table_row_head_y + app.shell.table_row_head_h * 0.5);
        YAMD_CHECK(fabsf(card_cy - cy) <= 0.5f);
        {
            double want_x =
                app.shell.table_hover_x - 2.0 - app.shell.table_row_head_w;
            if (want_x < (double)app.shell.canvas_x + 2.0)
                want_x = (double)app.shell.canvas_x + 2.0;
            YAMD_CHECK(fabs(app.shell.table_row_head_x - want_x) <= 0.5);
        }

        /* Delete row acts on that newly hovered row. */
        snprintf(label, sizeof label, "r%dc1", row);
        do { char *dst_p = saved; size_t mn = strlen(yamd_doc_text(&app.doc)); if (mn >= sizeof saved) mn = sizeof saved - 1; memcpy(dst_p, yamd_doc_text(&app.doc), mn); dst_p[mn] = '\0'; } while (0);
        YAMD_CHECK(strstr(saved, label) != NULL);
        del = table_head_button(ui, "table-row-head", "###row-delete");
        YAMD_CHECK(del.w > 0.0f && del.h > 0.0f);
        table_click_at(&app, ui, del.x + del.w * 0.5f, del.y + del.h * 0.5f);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), label) == NULL);
        YAMD_CHECK_INT(yamd_doc_undo(&app.doc), 1);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), saved);
    }

    /* 3. Editing from the toolbar keeps the controls anchored to the table;
     * deleting the table hides them instead of leaving the card over the
     * paragraphs that replace it. */
    used = 0;
    used += (size_t)snprintf(doc + used, sizeof doc - used, "intro one\n\nintro two\n\n");
    table_generate(doc + used, sizeof doc - used, 3, 2);
    used = strlen(doc);
    used += (size_t)snprintf(doc + used, sizeof doc - used, "\ntail after\n");
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, doc, used), 1);
    app.doc.caret = app.doc.anchor = 0;
    table_frame_n(&app, ui, 3);
    /* The table-rectangle query only answers for table blocks, never for the
     * paragraph that stands first in the document. */
    YAMD_CHECK_INT(yamd_doc_view_table_rect(&app.shell.view, 0, NULL, NULL, NULL, NULL), 0);
    YAMD_CHECK_INT(yamd_doc_view_table_rect(&app.shell.view, 2, NULL, NULL, NULL, NULL), 1);
    table_hover_cell(&app, ui, 1, 0);
    YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
    {
        cui_rect add = table_toolbar_button(ui, "Add row");
        int rows = 0, cols = 0;
        YAMD_CHECK(add.w > 0.0f && add.h > 0.0f);
        table_click_at(&app, ui, add.x + add.w * 0.5f, add.y + add.h * 0.5f);
        {
            const char *txt = yamd_doc_text(&app.doc);
            const char *at = strstr(txt, "| h0 |");
            YAMD_CHECK(at != NULL);
            if (at) {
                YAMD_CHECK_INT(table_shape(at, &cols, &rows), YAMD_MD_TABLE);
                YAMD_CHECK_INT(cols, 2);
                YAMD_CHECK_INT(rows, 4);
            }
        }
        YAMD_CHECK_INT(app.shell.table_hover_valid, 1);
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
        YAMD_CHECK_INT(app.shell.table_row_head_shown, 1);
        YAMD_CHECK_INT(app.shell.table_column_head_shown, 1);
        YAMD_CHECK(table_window_rect(&app, NULL, &tt, NULL, &th));
        YAMD_CHECK(fabs(app.shell.table_hover_y - (double)tt) <= 0.5);
        YAMD_CHECK(fabs(app.shell.table_hover_h - (double)th) <= 0.5);
        YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5 ||
                   app.shell.table_toolbar_y >= (double)tt + (double)th - 0.5);
    }
    {
        cui_rect deltab = table_toolbar_button(ui, "Delete table");
        cui_ctx *ctx = yamd_ui_ctx(ui);
        YAMD_CHECK(deltab.w > 0.0f && deltab.h > 0.0f);
        cui_input_mouse_move(ctx, deltab.x + deltab.w * 0.5f, deltab.y + deltab.h * 0.5f);
        table_frame_n(&app, ui, 2);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, true);
        table_frame(&app, ui);
        cui_input_mouse_button(ctx, CUI_MOUSE_LEFT, false);
        /* The edit lands at the end of the press frame. The following frame
         * may still be waiting for the lazy index to be laid out again, but
         * once it is, the table is gone and the hover must not survive on
         * the paragraphs that replaced it (nor keep an old screen card). */
        table_frame(&app, ui);
        table_frame(&app, ui);
        YAMD_CHECK_STR(yamd_doc_text(&app.doc), "intro one\n\nintro two\n\n\ntail after\n");
        YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
        YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
        YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);
        table_frame(&app, ui);
        YAMD_CHECK_INT(app.shell.table_hover_valid, 0);
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 0);
        YAMD_CHECK_INT(app.shell.table_row_head_shown, 0);
        YAMD_CHECK_INT(app.shell.table_column_head_shown, 0);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-014: clicking an empty table cell puts the caret in that cell. An
 * empty cell has no run box to hit, and the nearest-run walk used to file the
 * caret at the end of the neighbouring cell, so an empty cell could not be
 * clicked into (only reached with Tab). The click must land between the
 * cell's pipes and typing must fill that cell without touching the rest. */
static void case_table_empty_cell_click(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    const char *table = "| a | b |\n| --- | --- |\n| c |  |\n";
    double left = 0, top = 0, w = 0, h = 0;
    double cell_l = 0, cell_t = 0, cell_w = 0, cell_h = 0;
    double scroll = 0, cx = 0, cy = 0, ch = 0;
    size_t off = 0;
    int index = -1, row = -1, col = -1;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, table, strlen(table)), 1);
    app.doc.caret = app.doc.anchor = 0;
    table_frame_n(&app, ui, 2);

    /* The table block's rectangle, then the empty bottom-right cell inside it. */
    YAMD_CHECK_INT(yamd_doc_view_table_rect(&app.shell.view, 0, &left, &top, &w, &h), 1);
    scroll = yamd_doc_view_scroll_y(&app.shell.view);
    YAMD_CHECK_INT(yamd_doc_view_table_hit(&app.shell.view, left + w * 0.8,
                                           top + h * 0.85 + scroll, &index, &row, &col, NULL,
                                           NULL, NULL, NULL),
                   1);
    /* The empty bottom-right cell is the body row's (row 1's) second cell. */
    YAMD_CHECK_INT(row, 1);
    YAMD_CHECK_INT(col, 1);
    YAMD_CHECK_INT(yamd_doc_view_table_cell_rect(&app.shell.view, index, row, col, &cell_l,
                                                 &cell_t, &cell_w, &cell_h),
                   1);
    YAMD_CHECK(cell_w > 10.0 && cell_h > 5.0);

    /* Click in the middle of the empty cell: the caret goes between the two
     * spaces of "|  |" (offset 30), not into "c" (offsets 25..28). */
    off = 0;
    YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, cell_l + cell_w * 0.5,
                                     cell_t + cell_h * 0.5 + scroll, &off),
                   0);
    YAMD_CHECK_INT((int)off, 30);

    /* The caret itself must be drawn inside the empty cell, not borrowed from
     * the neighbouring run by the nearest-run fallback. */
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, off, &cx, &cy, &ch), 0);
    YAMD_CHECK(cx >= cell_l && cx <= cell_l + cell_w);
    YAMD_CHECK(cy + scroll >= cell_t && cy + scroll < cell_t + cell_h);
    YAMD_CHECK(ch > 0.0);

    /* Typing there fills the cell and leaves the rest of the table alone. */
    app.doc.caret = app.doc.anchor = off;
    table_frame_n(&app, ui, 2);
    yamd_ui_push_text(ui, "X");
    table_frame(&app, ui);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n| c | X |\n");

    /* A click in the filled cell stays inside that cell. */
    off = 0;
    YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, cell_l + cell_w * 0.5,
                                     cell_t + cell_h * 0.5 + scroll, &off),
                   0);
    YAMD_CHECK(off >= 29 && off <= 31);

    /* A click in the neighbouring non-empty cell still lands in it. */
    YAMD_CHECK_INT(yamd_doc_view_table_cell_rect(&app.shell.view, index, row, 0, &cell_l,
                                                 &cell_t, &cell_w, &cell_h),
                   1);
    off = 0;
    YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, cell_l + cell_w * 0.5,
                                     cell_t + cell_h * 0.5 + scroll, &off),
                   0);
    YAMD_CHECK(off >= 25 && off <= 28);

    /* Adjacent pipes ("||") have no padding bytes at all: clicking that empty
     * cell must still land between the two pipes and draw the caret there,
     * never step past the closing pipe. */
    {
        const char *tight = "| a | b |\n| - | - |\n| c ||\n";
        const char *src;
        size_t expect;
        YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, tight, strlen(tight)), 1);
        app.doc.caret = app.doc.anchor = 0;
        table_frame_n(&app, ui, 2);
        YAMD_CHECK_INT(yamd_doc_view_table_rect(&app.shell.view, 0, &left, &top, &w, &h), 1);
        scroll = yamd_doc_view_scroll_y(&app.shell.view);
        YAMD_CHECK_INT(yamd_doc_view_table_hit(&app.shell.view, left + w * 0.8,
                                               top + h * 0.85 + scroll, &index, &row, &col, NULL,
                                               NULL, NULL, NULL),
                       1);
        YAMD_CHECK_INT(row, 1);
        YAMD_CHECK_INT(col, 1);
        YAMD_CHECK_INT(yamd_doc_view_table_cell_rect(&app.shell.view, index, row, col, &cell_l,
                                                     &cell_t, &cell_w, &cell_h),
                       1);
        off = 0;
        YAMD_CHECK_INT(yamd_doc_view_hit(&app.shell.view, cell_l + cell_w * 0.5,
                                         cell_t + cell_h * 0.5 + scroll, &off),
                       0);
        src = yamd_doc_text(&app.doc);
        expect = (size_t)(strstr(src, "||") - src) + 1;
        YAMD_CHECK_INT((int)off, (int)expect);
        YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, off, &cx, &cy, &ch), 0);
        YAMD_CHECK(cx >= cell_l && cx <= cell_l + cell_w);
        YAMD_CHECK(cy + scroll >= cell_t && cy + scroll < cell_t + cell_h);
    }

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* TC-TBL-015: pressing Space at the end of table cell text (or in an empty
 * cell) moves the caret by a space width even though the table trims trailing
 * whitespace from laid-out cell runs. */
static void case_table_cell_space_caret(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    double bx = 0, by = 0, bh = 0, ax = 0, ay = 0, ah = 0;
    const char *src;
    size_t off;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);

    /* Standard empty cell "|  |": the caret sits after the leading pad. */
    src = "| a | b |\n| --- | --- |\n| c |  |\n";
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    off = (size_t)(strstr(src, "|  |\n") - src) + 2;
    app.doc.caret = app.doc.anchor = off;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh), 0);
    yamd_ui_push_text(ui, " ");
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n| c |   |\n");
    YAMD_CHECK_INT((int)app.doc.caret, (int)off + 1);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah), 0);
    YAMD_CHECK(ax > bx + 0.01);
    YAMD_CHECK(fabs(ay - by) < 0.01);

    /* Adjacent pipes have no padding: the first typed space still moves. */
    src = "| a | b |\n| - | - |\n| c ||\n";
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    off = (size_t)(strstr(src, "||") - src) + 1;
    app.doc.caret = app.doc.anchor = off;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh), 0);
    yamd_ui_push_text(ui, " ");
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| - | - |\n| c | |\n");
    YAMD_CHECK_INT((int)app.doc.caret, (int)off + 1);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah), 0);
    YAMD_CHECK(ax > bx + 0.01);

    /* Text cell: the trailing space is trimmed before the cell's padding. */
    src = "| a | b |\n| --- | --- |\n| c | d |\n";
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, strlen(src)), 1);
    off = (size_t)(strstr(src, "d |") - src) + 1;
    app.doc.caret = app.doc.anchor = off;
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &bx, &by, &bh), 0);
    yamd_ui_push_text(ui, " ");
    table_frame_n(&app, ui, 2);
    YAMD_CHECK_STR(yamd_doc_text(&app.doc), "| a | b |\n| --- | --- |\n| c | d  |\n");
    YAMD_CHECK_INT((int)app.doc.caret, (int)off + 1);
    YAMD_CHECK_INT(yamd_doc_view_caret(&app.shell.view, app.doc.caret, &ax, &ay, &ah), 0);
    YAMD_CHECK(ax > bx + 0.01);
    YAMD_CHECK(fabs(ay - by) < 0.01);

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static void case_table_pipe_enter_nonzero_offset(void) {
    /* FR-TBL-001 */
    /* Enter on a pipe header that is NOT at byte 0, preceded by multi-byte emoji:
     * the caret after conversion must land inside the first body cell, on a
     * grapheme boundary, not at a buffer-relative offset. */
    const char *src = "# 前文👍🏽\n\nlead paragraph\n\n| ] | a | b | ， |";
    size_t len = strlen(src);
    size_t pipe_ls = (size_t)(strstr(src, "| ]") - src);
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, src, len), 1);
    app.doc.caret = app.doc.anchor = len;
    table_frame(&app, ui);
    table_tap(ui, YAMD_UI_KEY_ENTER, 0);
    table_frame(&app, ui);
    {
        const char *txt = yamd_doc_text(&app.doc);
        const char *body = strstr(txt, "\n|  |");
        YAMD_CHECK(body != NULL);
        if (body) {
            size_t expect_caret = (size_t)(body - txt) + 1 + 2;
            YAMD_CHECK(app.doc.caret > pipe_ls);
            YAMD_CHECK_INT((int)app.doc.caret, (int)expect_caret);
            YAMD_CHECK_INT((int)app.doc.anchor, (int)expect_caret);
            YAMD_CHECK(yamd_grapheme_is_boundary(txt, app.doc.len, app.doc.caret));
            YAMD_CHECK_INT(yamd_doc_insert(&app.doc, "x", 1), 1);
            YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "| x |") != NULL);
        }
    }
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* SA regression (table.c yamd_edit_table_resize_col): col = INT_MAX overflowed
 * `col + 1` so the range check passed and dashes[col] read far out of bounds. */
static void case_table_resize_col_int_max(void) {
    static const char k_md[] = "| a | b |\n| --- | --- |\n| c | d |\n";
    yamd_doc doc;
    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, k_md, strlen(k_md)), 1);
    doc.caret = doc.anchor = 18;
    YAMD_CHECK_INT(yamd_edit_table_resize_col(&doc, 0, 2147483647, 10.0, 500.0), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), k_md);
    YAMD_CHECK_INT(yamd_edit_table_resize_col(&doc, 0, -1, 10.0, 500.0), 0);
    YAMD_CHECK_STR(yamd_doc_text(&doc), k_md);
    yamd_doc_free(&doc);
}

/* Grouped-toolbar icon actions, current-column alignment highlight from the
 * delimiter row, and narrow-window folding into the overflow menu. */
static cui_id table_overflow_id(yamd_ui *ui, int index, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_id bar_id, pid, id;
    bar_id = cui_make_id(ctx, "table-toolbar-bar");
    pid = bar_id ^ (cui_id)0x0F10Fu;
    cui_push_id(ctx, "table-toolbar-bar");
    cui_push_id_int(ctx, (int)pid);
    cui_push_id_int(ctx, index);
    id = cui_make_id(ctx, label);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    cui_pop_id(ctx);
    return id;
}

static cui_rect table_overflow_item(yamd_ui *ui, int index, const char *label) {
    cui_ctx *ctx = yamd_ui_ctx(ui);
    cui_rect r = { 0, 0, 0, 0 };
    cui_widget_rect(ctx, table_overflow_id(ui, index, label), &r);
    return r;
}

static void case_table_grouped_toolbar(void) {
    static const char *const k_align_labels[3] = { "Left", "Center", "Right" };
    static const char k_md[] =
        "| a | b | c | d |\n"
        "| :--- | :---: | ---: | --- |\n"
        "| e | f | g | h |\n";
    yamd_app app;
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    unsigned char *fb = (unsigned char *)malloc(800 * 600 * 4);
    int col, i;
    YAMD_CHECK(ui != NULL && fb != NULL);
    if (!ui || !fb) {
        if (fb) free(fb);
        if (ui) yamd_ui_destroy(ui);
        return;
    }
    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, k_md, strlen(k_md)), 1);
    app.doc.caret = app.doc.anchor = 40;
    table_frame_n(&app, ui, 3);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, 0, 0), 1);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, 0, 1), 2);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, 0, 2), 3);
    YAMD_CHECK_INT(yamd_table_col_align(&app.doc, 0, 3), 0);

    /* Hovering each column highlights its alignment toggle and only that one.
     * Alignment 0 (plain `---`) leaves all three toggles unlit. */
    for (col = 0; col < 4; col++) {
        uint32_t bg[3];
        int expect = col < 3 ? col : -1;
        table_hover_cell(&app, ui, 1, col);
        table_frame_n(&app, ui, 18);
        yamd_ui_render(ui, fb, 800, 600);
        for (i = 0; i < 3; i++) {
            cui_rect r = table_toolbar_button(ui, k_align_labels[i]);
            YAMD_CHECK(r.w > 0.0f);
            bg[i] = table_pixel(fb, 800, (int)(r.x + 5), (int)(r.y + 5));
        }
        if (expect < 0) {
            YAMD_CHECK(bg[0] == bg[1] && bg[1] == bg[2]);
        } else {
            for (i = 0; i < 3; i++)
                YAMD_CHECK(i == expect ? bg[i] != bg[(expect + 1) % 3]
                                       : bg[i] == bg[(expect + 1) % 3]);
        }
        YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, col),
                       expect + 1);
    }

    /* Clicking Center on the plain `---` fourth column updates the delimiter
     * and moves the highlight to Center on the next settled frames. */
    {
        cui_rect rc = table_toolbar_button(ui, "Center");
        YAMD_CHECK(rc.w > 0.0f);
        if (rc.w > 0.0f)
            table_click_at(&app, ui, rc.x + rc.w * 0.5f, rc.y + rc.h * 0.5f);
        table_hover_cell(&app, ui, 1, 3);
        table_frame_n(&app, ui, 18);
        {
            uint32_t l_bg, c_bg, r_bg;
            cui_rect rl = table_toolbar_button(ui, "Left");
            cui_rect rr = table_toolbar_button(ui, "Right");
            yamd_ui_render(ui, fb, 800, 600);
            l_bg = table_pixel(fb, 800, (int)(rl.x + 5), (int)(rl.y + 5));
            c_bg = table_pixel(fb, 800, (int)(rc.x + 5), (int)(rc.y + 5));
            r_bg = table_pixel(fb, 800, (int)(rr.x + 5), (int)(rr.y + 5));
            YAMD_CHECK(c_bg != l_bg && c_bg != r_bg && l_bg == r_bg);
        }
        YAMD_CHECK_INT(yamd_table_col_align(&app.doc, app.shell.table_hover_start, 3), 2);
        YAMD_CHECK(strstr(yamd_doc_text(&app.doc), "| :---: |") != NULL);
    }

    /* At 350pt viewport width — inside the real desktop reachable range
     * (sidebar min_second = 320pt) — only the trailing destructive group folds
     * while alignment and row/column groups stay intact. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_rect last, add_col;
        cui_set_viewport(ctx, 350.0f, 600.0f, 1.0f);
        yamd_ui_render(ui, fb, 800, 600);
        table_frame_n(&app, ui, 4);
        table_hover_cell(&app, ui, 1, 0);
        table_frame_n(&app, ui, 6);
        YAMD_CHECK(app.shell.table_toolbar_shown == 1);
        last = table_toolbar_button(ui, "Delete table");
        add_col = table_toolbar_button(ui, "Add column");
        YAMD_CHECK(last.w == 0.0f);    /* trailing group folded at 350pt */
        YAMD_CHECK(add_col.w > 0.0f);  /* column group still fully visible */
    }

    /* Narrow viewport folds trailing buttons into More; the popup renders
     * outside (below) the toolbar card without clipping and preserves the
     * red danger tone of destructive entries, and an overflow click edits. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        cui_rect pill, item;
        cui_id pill_id;
        float mx, my;
        cui_set_viewport(ctx, 272.0f, 600.0f, 1.0f);
        yamd_ui_render(ui, fb, 800, 600); /* paint_document updates canvas_w */
        table_frame_n(&app, ui, 4);
        table_hover_cell(&app, ui, 1, 0);
        table_frame_n(&app, ui, 6);
        YAMD_CHECK(app.shell.table_toolbar_shown == 1);
        YAMD_CHECK(app.shell.table_toolbar_w < 299.0);
        {
            cui_rect last = table_toolbar_button(ui, "Delete table");
            cui_rect first = table_toolbar_button(ui, "Left");
            YAMD_CHECK(last.w == 0.0f);   /* folded: not in the current frame */
            YAMD_CHECK(first.w > 0.0f);   /* leading buttons stay visible */
        }
        pill_id = cui_make_id(ctx, "table-toolbar-bar");
        pill = cui_get_rect(ctx, pill_id);
        YAMD_CHECK(pill.w > 100.0f && pill.w < 299.0f);
        mx = pill.x + pill.w - 23.0f;
        my = pill.y + pill.h * 0.5f;
        table_click_at(&app, ui, mx, my);
        table_frame_n(&app, ui, 12);

        item = table_overflow_item(ui, 7, "Delete table");
        YAMD_CHECK(item.w > 0.0f && item.h > 0.0f);
        YAMD_CHECK(item.y >= pill.y + pill.h - 1.0f); /* menu not clipped to 46pt card */
        YAMD_CHECK(item.x >= 0.0f && item.x + item.w <= 272.0f);
        if (item.w > 0.0f) {
            yamd_ui_render(ui, fb, 800, 600);
            YAMD_CHECK(table_red_pixels(fb, 800, item) > 0); /* danger stays red */
        }

        /* Trigger "Add column right" (index 5) from the overflow menu. */
        item = table_overflow_item(ui, 5, "Add column right");
        YAMD_CHECK(item.w > 0.0f);
        {
            const char *before = yamd_doc_text(&app.doc);
            int before_pipes = 0;
            size_t k;
            for (k = 0; before[k]; k++) if (before[k] == '|') before_pipes++;
            if (item.w > 0.0f)
                table_click_at(&app, ui, item.x + item.w * 0.5f, item.y + item.h * 0.5f);
            table_frame_n(&app, ui, 12);
            {
                const char *after = yamd_doc_text(&app.doc);
                int after_pipes = 0;
                for (k = 0; after[k]; k++) if (after[k] == '|') after_pipes++;
                YAMD_CHECK_INT(after_pipes, before_pipes + 3); /* one extra pipe on each of the 3 table lines */
            }
        }
    }

    /* Overlay sidebar (viewport < 900pt) covers the left strip of the full-window
     * canvas: toolbar must sit to the right of the sidebar and still fold its
     * trailing group rather than centering beneath the sidebar. */
    {
        cui_ctx *ctx = yamd_ui_ctx(ui);
        float side_w;
        cui_set_viewport(ctx, 800.0f, 600.0f, 1.0f);
        yamd_ui_render(ui, fb, 800, 600);
        app.sidebar.ratio = 0.60f;
        yamd_app_command(&app, YAMD_CMD_SIDEBAR_TOGGLE);
        table_frame_n(&app, ui, 4);
        table_hover_cell(&app, ui, 1, 0);
        table_frame_n(&app, ui, 6);
        side_w = 0.60f * 799.0f;
        YAMD_CHECK_INT(app.shell.table_toolbar_shown, 1);
        YAMD_CHECK(app.shell.table_toolbar_x >= (double)app.shell.canvas_x + (double)side_w - 2.0);
        YAMD_CHECK(app.shell.table_toolbar_x + app.shell.table_toolbar_w <=
                   (double)app.shell.canvas_x + (double)app.shell.canvas_w + 0.5);
        YAMD_CHECK(table_toolbar_button(ui, "Delete table").w == 0.0f);
        YAMD_CHECK(table_toolbar_button(ui, "Left").w > 0.0f);
        yamd_app_command(&app, YAMD_CMD_SIDEBAR_TOGGLE);
        table_frame_n(&app, ui, 4);
    }

    free(fb);
    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

static const yamd_test_case k_cases[] = {
    { "TC-TBL-RESIZE-INTMAX", "表格列宽调整边界：col=INT_MAX 不触发整数溢出与 dashes 越界读、负列拒绝且源码不变", 1,
      case_table_resize_col_int_max },
    { "TC-TBL-001", "创建表格：管道行回车转表格、Ctrl+T 行列对话框、光标在第一格、单步撤销", 5,
      case_table_create },
    { "TC-TBL-001-PIPEPOS", "管道行回车转表格：表头不在文件开头且前文含多字节 emoji 时光标落在首个正文格", 5,
      case_table_pipe_enter_nonzero_offset },
    { "TC-TBL-002", "单元格导航：Tab 依次经过全部单元格并在末尾新增一行，Shift+Tab 反向", 5,
      case_table_navigation },
    { "TC-TBL-003", "单元格编辑：输入只改该单元格源码，其余单元格与分隔行不变", 5,
      case_table_cell_edit },
    { "TC-TBL-004", "行列增删：Ctrl+Enter 增行、Ctrl+Shift+Backspace 删行、右键菜单增删列、对齐保留、单步撤销", 5,
      case_table_row_col_ops },
    { "TC-TBL-005", "列宽拖动：拖动列边界改分隔行破折号个数、列宽按比例变化、点击不动、只读拒绝", 5,
      case_table_col_resize },
    { "TC-TBL-006", "移动行：Alt+上下交换正文行、光标跟随单元格、首末行与表头不动、单步撤销", 5,
      case_table_move_row },
    { "TC-TBL-007", "悬停工具栏：对齐当前列、行列增删、删除表格、离开隐藏与只读隐藏", 5,
      case_table_hover_toolbar },
    { "TC-TBL-008", "拖动排序：拖动行左侧把手与表头列顶部把手重排、对齐随列移动、单步撤销", 5,
      case_table_drag_reorder },
    { "TC-TBL-009", "行列头悬浮按钮：左侧行增删、列头增删、悬停保持、位置与工具栏不重叠、多行多列核心与形状查询", 4,
      case_table_head_buttons },
    { "TC-TBL-010", "超限插入数量：10 行后增行/6 列后增列弹数量框、默认 1 与输入 3/2、取消与 Esc、阈值边界、单步撤销", 4,
      case_table_count_dialog },
    { "TC-TBL-011", "高 DPI 按钮点击区域：1.0/1.25/1.5/2.0 缩放下按钮逻辑尺寸不变、边缘点击命中、间隙不触发", 4,
      case_table_head_hidpi },
    { "TC-TBL-012", "表格悬停控件：逐点滑过间隙到行列头/工具栏不消失离开即隐藏、20pt 方形按钮装在浮动卡片内、工具栏按钮不溢出、删除为幽灵红字而非实心红块", 4,
      case_table_hover_controls },
    { "TC-TBL-013", "表格悬停随滚动：滚离表格隐藏不滞留旧屏位、长表滚到新行重定位行列头与工具栏并删新目标行、工具栏编辑保持锚定、删表即隐藏", 4,
      case_table_hover_scroll },
    { "TC-TBL-014", "点击空单元格：光标落在该格管道之间而非相邻格，可直接输入且不影响其余单元格，非空格仍按格内边界", 4,
      case_table_empty_cell_click },
    { "TC-TBL-015", "单元格空格：空格键在单元格正文末尾与空白格内都按一个空格宽度推进光标", 4,
      case_table_cell_space_caret },
    { "TC-TBL-016", "分组图标工具栏：列对齐高亮随分隔行同步、窄窗折叠进溢出菜单且保留危险红色、菜单项触发编辑", 4,
      case_table_grouped_toolbar }
};

const yamd_test_suite yamd_suite_table = { "table", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
