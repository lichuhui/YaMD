/* Rendered-view editing rules: Enter and Backspace as a table per block type
 * (docs/03 §3.6.1, §3.6.3; docs/06 TC-WYS-006, TC-WYS-007).
 *
 * The source view is plain text: these rules run only when the rendered view
 * owns the key. Every rule edits the Markdown source in one undo transaction
 * and leaves the caret where the next keystroke belongs; a rule that has no
 * match falls back to the plain newline/character deletion, and a rule that
 * only moves the caret (Enter in a table cell) returns 0.
 */
#ifndef YAMD_CORE_EDIT_RULES_H
#define YAMD_CORE_EDIT_RULES_H

#include "core/doc.h"

struct yamd_md_document;

/* Enter (shift == 0) or Shift+Enter (shift != 0) in the rendered view.
 * Returns 1 when the document changed, 0 when it did not (including when the
 * caret moved to the next table cell). */
int yamd_edit_enter(yamd_doc *doc, int shift);
/* The same rules with a parse the caller already holds for this document (the
 * rendered view's tree, kept up to date incrementally). On a 10 MB document
 * re-parsing it for every Backspace or Enter is hundreds of milliseconds; the
 * rule only needs the tree, so the view lends it. The tree is read-only here
 * and must match `doc` before the key is applied. `md` may be NULL, which is
 * the same as calling the parsing form. */
int yamd_edit_enter_md(yamd_doc *doc, int shift, struct yamd_md_document *md);

/* Backspace in the rendered view. Returns 1 when the document changed, 0 when
 * the key was consumed without changing it (an empty table cell). */
int yamd_edit_backspace(yamd_doc *doc);
int yamd_edit_backspace_md(yamd_doc *doc, struct yamd_md_document *md);

/* Delete in the rendered view: the mirror image of Backspace (docs/03 §3.6.3).
 * At a block end it merges with the block after it; inside a list item it
 * merges the next item; inside a quote it joins the next quote line; inside a
 * table cell it never crosses the cell edge. Returns 1 when changed. */
int yamd_edit_delete(yamd_doc *doc);
int yamd_edit_delete_md(yamd_doc *doc, struct yamd_md_document *md);

/* Tab (outdent == 0) or Shift+Tab (outdent != 0) in the rendered view
 * (docs/03 §3.6.2): list items indent/outdent a level (outermost Shift+Tab
 * turns the item into a paragraph); paragraphs and headings insert a tab on
 * Tab and do nothing on Shift+Tab; code/math/diagram blocks insert two spaces
 * or remove the current line's indent. Exception (FR-WYS-022): a non-empty
 * multi-line selection lying entirely inside one fenced code block's content
 * indents every covered content line by 4 spaces (or outdents up to 4 leading
 * spaces) instead of touching fence lines. Returns 1 when changed, 0 when the key
 * is consumed with no edit, -1 when the caret is not in an editable block (the
 * caller may let the key move focus between widgets). */
int yamd_edit_tab(yamd_doc *doc, int outdent);
int yamd_edit_tab_md(yamd_doc *doc, int outdent, struct yamd_md_document *md);

/* Toggles the task marker `[ ]`/`[x]` whose `[` byte is at `marker_start` in
 * one undo transaction; the caret is left where it was. Returns 1 when the
 * document changed. */
int yamd_edit_toggle_task(yamd_doc *doc, size_t marker_start);

/* Inserts a GFM table with `rows` rows (a header row plus `rows - 1` empty
 * body rows) and `cols` columns at the caret (FR-TBL-001, Ctrl+T). An empty
 * paragraph slot under the caret is replaced; inside any other block the
 * table is placed after that block as its own block with blank-line
 * separation. The caret lands in the first cell of the header row. One undo
 * transaction. Returns 1 when the document changed. */
int yamd_edit_insert_table(yamd_doc *doc, int rows, int cols);

/* Sets the info string of the top-level fenced code block at `block_index`
 * (FR-CODE-001): trims surrounding spaces/tabs, rejects line breaks and a
 * backtick inside a backtick fence, and replaces the whole info part of the
 * opening fence line with " <language>" (or nothing for an empty language).
 * One undo transaction; returns 1 when the document changed, 0 when the block
 * is not a top-level fenced code block, the language is invalid, or it already
 * spells that value. */
int yamd_edit_set_code_language(yamd_doc *doc, int block_index, const char *language);

/* Inserts an empty fenced code block (FR-CODE-001, Ctrl+Shift+K) with the
 * optional `language` as its info string and puts the caret on the empty
 * content line. A blank document or blank paragraph is replaced; after any
 * other top-level block it is added with blank-line separation. Returns 0
 * when the caret is already inside a fenced block or the language is invalid
 * (control characters/newlines/backticks or too long). */
int yamd_edit_insert_code_block(yamd_doc *doc, const char *language);

/* Auto-pairing on text input (FR-WYS-017): a single ASCII character typed
 * into the document. With a non-empty selection the selection is wrapped by
 * the matching pair: `()[]{}` and quotes `"`/`'` when `brackets` is on, and
 * the symmetric Markdown symbols `* ~ ` _` (plus `= $ ^`) when `markdown` is
 * on; the original text stays selected inside the pair, in one undo step.
 * With an empty selection an opening bracket, quote or enabled Markdown
 * symbol inserts its matching pair and leaves the caret between the two;
 * typing a closing character when the next byte is the same character moves
 * past it without editing. Returns 1 when the input was consumed by one of
 * these rules, 0 when the caller should insert `text` normally (including
 * multi-byte text, multi-character input, unknown characters and closed
 * groups). */
int yamd_edit_auto_pair(yamd_doc *doc, const char *text, size_t len, int brackets,
                        int markdown);

/* Smart punctuation flags for yamd_edit_smart_punct (FR-WYS-021): curly
 * quotes, dashes (`--` en dash, `---` em dash) and `...` ellipsis can each be
 * enabled on their own. */
#define YAMD_SMART_QUOTES 1
#define YAMD_SMART_DASHES 2
#define YAMD_SMART_ELLIPSIS 4

/* Smart punctuation on text input (FR-WYS-021): a single ASCII character typed
 * into editable text. With YAMD_SMART_QUOTES, `"` and `'` become the curly
 * opening or closing quote chosen from the character before the caret (start
 * of text, whitespace and opening punctuation open; anything else closes); a
 * non-empty selection is wrapped in the curly pair and stays selected. With
 * `pair_quotes` on, an opening quote inserts both curly quotes with the caret
 * between them, and a closing quote typed before the matching closing curly
 * quote steps over it without an edit. A quote escaped by an odd number of
 * backslashes is inserted literally so auto-pairing does not turn it into a
 * pair. With YAMD_SMART_DASHES, `-` after an unescaped single `-` replaces the
 * pair with an en dash, and `-` after an en dash turns it into an em dash.
 * With YAMD_SMART_ELLIPSIS, `.` after two unescaped dots replaces them with
 * an ellipsis. Conversions are ignored inside code/math/diagram/front-matter
 * or HTML blocks and inline code/math/HTML, and for any input other than a
 * single ASCII byte. Returns 1 when the input was consumed (including a caret
 * step over a closing quote), 0 when the caller should insert `text`. */
int yamd_edit_smart_punct(yamd_doc *doc, const char *text, size_t len, int flags,
                          int pair_quotes);
/* The same with a parse the caller already holds for this document (the
 * rendered view's tree); `md` may be NULL, which parses internally. */
int yamd_edit_smart_punct_md(yamd_doc *doc, const char *text, size_t len, int flags,
                             int pair_quotes, struct yamd_md_document *md);

/* Indents (+4 leading spaces per content line) or, when `outdent` != 0, outdents
 * (removes up to 4 leading spaces, or one tab when there are no leading spaces;
 * an empty line removes nothing) lines of a fenced code block
 * (FR-WYS-022). Fence lines themselves are never modified and the document's
 * EOL style is preserved. When `whole_block` != 0 every content line of the
 * fenced code block holding the caret is processed, ignoring any selection.
 * Otherwise a non-empty selection whose start lies in the block processes the
 * content lines it covers (half-open line rule: a line whose very first byte
 * equals the selection end is not included; selection edges touching fence
 * lines are clipped to content lines), and a collapsed selection processes only
 * the caret's content line
 * (a caret on a fence line yields no content lines). Returns 1 when the text
 * changed, 0 when `doc` is NULL, no fenced code block matches, there are no
 * target content lines, or an outdent removed nothing; all edits form one undo
 * transaction and caret/anchor stay valid. */
int yamd_edit_code_autoindent(yamd_doc *doc, int outdent, int whole_block);

#endif /* YAMD_CORE_EDIT_RULES_H */
