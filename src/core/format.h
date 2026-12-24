/* Formatting commands: the Markdown a command writes for the reader.
 *
 * A command edits the source bytes the way the rendered view shows them. The
 * toggle finds the inline node that encloses the selection (or the caret) by
 * parsing the source with the same Typora reader the view uses, so what counts
 * as "already bold" is the tree's answer and not a guess from adjacent `*`s.
 * Header commands rewrite the marker of the block holding the caret.
 *
 * Both functions are one undo transaction per invocation and return 1 only
 * when the document changed.
 */
#ifndef YAMD_CORE_FORMAT_H
#define YAMD_CORE_FORMAT_H

#include "core/doc.h"

typedef enum yamd_format_inline {
    YAMD_FORMAT_BOLD = 1,
    YAMD_FORMAT_ITALIC,
    YAMD_FORMAT_STRIKE,
    YAMD_FORMAT_CODE,
    YAMD_FORMAT_UNDERLINE
} yamd_format_inline;

/* Typora block/inline defaults (FR-CMD-001, docs/03 §3.8.1). Each returns 1
 * when it changed the document (or selection for style_range) and uses one
 * undo transaction. */
int yamd_format_quote(yamd_doc *doc);
int yamd_format_math_block(yamd_doc *doc);
int yamd_format_list(yamd_doc *doc, int ordered);
int yamd_format_heading_step(yamd_doc *doc, int promote);
int yamd_format_clear_inline(yamd_doc *doc);
int yamd_format_style_range(const yamd_doc *doc, size_t *start, size_t *end);

/* Toggles bold, italic, strikethrough or inline code on the selection, or at
 * the caret:
 *   - the selection or caret lies in a node of that style: the node's
 *     delimiters are removed (the caret and selection are mapped back onto the
 *     remaining content);
 *   - otherwise a selection is wrapped in the delimiters, or an empty pair is
 *     inserted at the caret with the caret between the two halves.
 * A selection that spans blocks is left alone. */
int yamd_format_toggle_inline(yamd_doc *doc, yamd_format_inline kind);

/* Inserts typed text after Ctrl+B armed the collapsed bold-input state
 * (doc->pending_bold): the first text is wrapped as `**text**` and the caret is
 * left inside the bold content (before the closing `**`), so following ordinary
 * inserts keep extending bold. When `pending_bold` is not set this is a plain
 * yamd_doc_insert. Returns 1 on success. */
int yamd_format_insert_text(yamd_doc *doc, const char *text, size_t len);

/* Sets the heading level of the block holding the caret: 0 removes the heading
 * marker, 1..6 sets it. Returns 1 when the source changed. A block that is not
 * a paragraph or a heading (a code block, a table, ...) is left alone. */
int yamd_format_heading(yamd_doc *doc, int level);

/* Link (Ctrl+K): with a selection, wraps it as `[text]()` and puts the caret
 * in the address part (between the parentheses) so the next keystrokes are the
 * URL; with no selection, inserts `[]()` and puts the caret between the
 * brackets so the next keystrokes are the label. When the caret or selection
 * is already inside a link `[text](url)`, selects the address part instead.
 * Returns 1 when the source or the selection changed; only a source edit marks
 * the document modified. */
int yamd_format_link(yamd_doc *doc);

#endif /* YAMD_CORE_FORMAT_H */
