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

/* Enter (shift == 0) or Shift+Enter (shift != 0) in the rendered view.
 * Returns 1 when the document changed, 0 when it did not (including when the
 * caret moved to the next table cell). */
int yamd_edit_enter(yamd_doc *doc, int shift);

/* Backspace in the rendered view. Returns 1 when the document changed, 0 when
 * the key was consumed without changing it (an empty table cell). */
int yamd_edit_backspace(yamd_doc *doc);

#endif /* YAMD_CORE_EDIT_RULES_H */
