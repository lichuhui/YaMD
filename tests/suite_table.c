/* M6 table editing (docs/06 §6.5.7, TC-TBL-001..003): creating a table from a
 * pipe header row or the Ctrl+T size dialog, walking its cells with Tab and
 * Shift+Tab (a new row at the end of the walk), and typing inside one cell
 * without touching the rest of the table's source. */
#include "test.h"

#include "core/cmd.h"
#include "core/doc.h"
#include "core/md.h"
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

static const yamd_test_case k_cases[] = {
    { "TC-TBL-001", "创建表格：管道行回车转表格、Ctrl+T 行列对话框、光标在第一格、单步撤销", 5,
      case_table_create },
    { "TC-TBL-002", "单元格导航：Tab 依次经过全部单元格并在末尾新增一行，Shift+Tab 反向", 5,
      case_table_navigation },
    { "TC-TBL-003", "单元格编辑：输入只改该单元格源码，其余单元格与分隔行不变", 5,
      case_table_cell_edit }
};

const yamd_test_suite yamd_suite_table = { "table", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
