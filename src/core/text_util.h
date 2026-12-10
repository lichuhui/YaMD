/* Text helpers the M0 flow needs: line counting, newline style detection and
 * column reporting for the status bar. The full line index is M1's work
 * (docs/06 §6.5.2), so these stay linear and are replaced there.
 */
#ifndef YAMD_CORE_TEXT_UTIL_H
#define YAMD_CORE_TEXT_UTIL_H

#include <stddef.h>

#include "core/doc.h"

/* Counts lines as an editor shows them: a final newline does not open a new
 * line, so "a\n" is 1 line and "" is 1 line. */
int yamd_text_line_count(const char *text, size_t len);

/* The style that appears most often in the text; LF on a tie or no newline. */
yamd_eol yamd_text_detect_eol(const char *text, size_t len);

/* 1-based line and column of a byte offset; the column counts characters. */
void yamd_text_line_col(const char *text, size_t len, size_t offset, int *line, int *col);

#endif /* YAMD_CORE_TEXT_UTIL_H */
