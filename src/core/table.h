/* Table editing operations (docs/06 §6.5.7, FR-TBL-004..006).
 *
 * Every operation reads the top-level GFM table under the caret from the
 * document's source, edits a model of its header / delimiter / body rows, and
 * writes the table back in one undo transaction with the caret placed in the
 * cell the next keystroke belongs to. A row is one source line; the cells of
 * each line are split with the same rules the parser uses (escaped pipes and
 * pipes inside code spans do not split a cell).
 */
#ifndef YAMD_CORE_TABLE_H
#define YAMD_CORE_TABLE_H

#include <stddef.h>

#include "core/doc.h"

/* Inserts an empty row next to the data row holding the caret: `above` != 0
 * puts it before that row, 0 after it. The delimiter stays where it is; a row
 * inserted above the header becomes the new (empty) header and the old header
 * moves to the first body row. The caret lands in the same column of the new
 * row. Returns 1 when the document changed. */
int yamd_edit_table_insert_row(yamd_doc *doc, int above);

/* Inserts `count` empty rows next to the data row holding the caret: `above`
 * != 0 inserts before it, 0 after it. The delimiter stays where it is; rows
 * inserted above the header make the first new row the header and move the old
 * header (and the remaining new rows) into the body. The caret lands in the
 * first inserted row. Returns 1 when the document changed. */
int yamd_edit_table_insert_rows(yamd_doc *doc, int above, int count);

/* Convenience for inserting a single row (see above). */
int yamd_edit_table_insert_row(yamd_doc *doc, int above);

/* Deletes the data row holding the caret. Deleting the header promotes the
 * first body row to header; a table whose only row is the header cannot lose
 * it (returns 0). The caret moves to the same column of the row that takes the
 * deleted row's place. One undo transaction. */
int yamd_edit_table_delete_row(yamd_doc *doc);

/* Inserts an empty column next to the caret's column: `right` != 0 after it,
 * 0 before it. Every row (delimiter included) gains a cell; the new delimiter
 * cell is `---`. The caret stays in its cell. */
int yamd_edit_table_insert_col(yamd_doc *doc, int right);

/* Inserts `count` empty columns next to the caret's column: `right` != 0 after
 * it, 0 before it. Every row (delimiter included) gains the cells; the new
 * delimiter cells are `---`. The caret stays in its cell (shifted when the new
 * columns go before it). Returns 0 when the table is already at the column
 * limit or `count` is not positive. */
int yamd_edit_table_insert_cols(yamd_doc *doc, int right, int count);


/* Deletes the caret's column from every row and the delimiter. The last
 * remaining column cannot be deleted (returns 0). The caret moves to the
 * neighbouring cell. */
int yamd_edit_table_delete_col(yamd_doc *doc);

/* Moves the caret's body row one step up (`dir` < 0) or down (`dir` > 0),
 * swapping it with the adjacent body row. The header row cannot be moved. The
 * caret follows its cell (same column, same offset inside the cell text). */
int yamd_edit_table_move_row(yamd_doc *doc, int dir);

/* Sets the dash counts of the delimiter row from a column-boundary drag:
 * the boundary after column `col` moved by `dx` points on a table laid out
 * `width` points wide. The two columns that meet at the boundary share their
 * combined dash count, so the other columns' widths stay put; the drag delta
 * is converted to dash units by the current ratio, each column keeps at least
 * one dash. Only the delimiter row is rewritten, preserving alignment colons;
 * the caret and anchor shift by the length change when they follow the row.
 * `table_pos` is any offset inside the table (the block's start). Returns 1
 * when the dashes changed. */
int yamd_edit_table_resize_col(yamd_doc *doc, size_t table_pos, int col, double dx,
                               double width);

/* Sets one column's alignment in the delimiter row: 1 left (`:---`), 2 center
 * (`:---:`), 3 right (`---:`), 0 none (`---`). Dash counts and the other
 * columns' alignment are preserved; only the delimiter row is rewritten, in
 * one transaction (the caret follows by the same offset mapping as a resize).
 * Returns 1 when the alignment changed. */
int yamd_edit_table_set_align(yamd_doc *doc, size_t table_pos, int col, int align);

/* Reads the delimiter row's explicit alignment for column `col` (0 none/`---`,
 * 1 left, 2 center, 3 right). Returns -1 when unavailable. Pure read. */
int yamd_table_col_align(const yamd_doc *doc, size_t table_pos, int col);

/* Deletes the whole table block at `table_pos` in one transaction; the caret
 * stays at the table's old start (clamped to the new document length).
 * Returns 1 when the table was removed. */
int yamd_edit_table_delete_table(yamd_doc *doc, size_t table_pos);

/* Moves the body row currently at `from_body` (0-based among the body rows,
 * the header excluded) to final body position `to_body`. The header and
 * delimiter stay; the moved row's cells move with it (including alignment).
 * The caret lands in the moved row's first cell. One undo transaction. */
int yamd_edit_table_move_body_row(yamd_doc *doc, size_t table_pos, int from_body, int to_body);

/* Moves column `from_col` to final position `to_col` across every row and the
 * delimiter (alignment cells move with their column). The caret lands in the
 * moved column's header cell. One undo transaction. */
int yamd_edit_table_move_col(yamd_doc *doc, size_t table_pos, int from_col, int to_col);

/* Places the caret on the content start of the cell at data `row` (0 header,
 * 1.. body) and `col` of the table at `table_pos` without editing. Returns 1
 * when the cell exists. */
int yamd_table_cell_position(const yamd_doc *doc, size_t table_pos, int row, int col,
                             size_t *out);

/* Reports the table containing `table_pos`: `rows` counts the header plus
 * every body row (so two lines, header and delimiter, report 1), `cols` the
 * column count. Returns 0 when `table_pos` is not inside a top-level table. */
int yamd_table_shape_at(const yamd_doc *doc, size_t table_pos, int *rows, int *cols);

/* FR-TBL-008 (Ctrl+L): range of the header or body source row containing `pos`
 * in a top-level GFM table. The range is [line_start, line_end), i.e. the whole
 * physical source line including outer pipes and surrounding spaces but
 * excluding CR/LF. Byte offset `pos` in [line_start, line_end] (so the caret at
 * line end right before the break) belongs to that row; an offset between CR
 * and LF of a CRLF pair, outside a table, or on the delimiter row (| --- |)
 * returns 0. On failure returns 0 and writes 0 to both outputs (nothing
 * written when a pointer is NULL). */
int yamd_table_row_range(const yamd_doc *doc, size_t pos, size_t *start, size_t *end);

/* FR-TBL-008 (Ctrl+E): range of the trimmed content of the cell containing
 * `pos` on a header or body row of a top-level GFM table: outer pipes and
 * surrounding padding spaces/tabs are excluded. Escaped pipes (`\|`) and pipes
 * inside code spans (`` `a|b` ``) do not split cells. A cell is chosen by its
 * raw segment between delimiters; `pos` on a delimiter pipe selects the cell
 * to its left (a leading pipe selects the first cell). An empty cell yields
 * start == end just before its closing `|`. The delimiter row and positions not
 * on a header/body row return 0 and write 0 to both outputs (NULL pointers
 * return 0 with no write). */
int yamd_table_cell_range(const yamd_doc *doc, size_t pos, size_t *start, size_t *end);

#endif /* YAMD_CORE_TABLE_H */
