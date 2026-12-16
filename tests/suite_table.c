/* M6 table editing (docs/06 §6.5.7, TC-TBL-001..006): creating a table from a
 * pipe header row or the Ctrl+T size dialog, walking its cells with Tab and
 * Shift+Tab (a new row at the end of the walk), typing inside one cell without
 * touching the rest of the table's source, adding/deleting rows and columns,
 * dragging a column boundary to change the delimiter dashes, and moving a body
 * row with Alt+Up/Down. */
#include "test.h"

#include "core/cmd.h"
#include "core/doc.h"
#include "core/md.h"
#include "core/table.h"
#include "core/utf8.h"
#include "shell/app.h"
#include "shell/ui_cui.h"

#include <stdio.h>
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
        cui_input_key(ctx, CUI_KEY_T, true, CUI_MOD_PRIMARY);
        cmd = table_frame(&app, ui);
        cui_input_key(ctx, CUI_KEY_T, false, CUI_MOD_PRIMARY);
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
    cui_id id;
    cui_push_id(ctx, "table-toolbar");
    id = cui_make_id(ctx, label);
    cui_pop_id(ctx);
    return cui_get_rect(ctx, id);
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

    /* Center and Right on the same hovered column. */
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
        YAMD_CHECK(app.shell.table_toolbar_y + app.shell.table_toolbar_h <= (double)tt + 0.5);
        cui_input_mouse_move(yamd_ui_ctx(ui), app.shell.canvas_x + 10.0f,
                             app.shell.canvas_y + 5.0f);
        table_frame_n(&app, ui, 2);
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

static const yamd_test_case k_cases[] = {
    { "TC-TBL-001", "创建表格：管道行回车转表格、Ctrl+T 行列对话框、光标在第一格、单步撤销", 5,
      case_table_create },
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
      case_table_drag_reorder }
};

const yamd_test_suite yamd_suite_table = { "table", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
