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

/* Deletes the data row holding the caret. Deleting the header promotes the
 * first body row to header; a table whose only row is the header cannot lose
 * it (returns 0). The caret moves to the same column of the row that takes the
 * deleted row's place. One undo transaction. */
int yamd_edit_table_delete_row(yamd_doc *doc);

/* Inserts an empty column next to the caret's column: `right` != 0 after it,
 * 0 before it. Every row (delimiter included) gains a cell; the new delimiter
 * cell is `---`. The caret stays in its cell. */
int yamd_edit_table_insert_col(yamd_doc *doc, int right);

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

#endif /* YAMD_CORE_TABLE_H */
